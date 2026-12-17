#include "app.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>

namespace app {
namespace {

struct Orbit {
    float yaw = 0, pitch = 0, distance = 1;
    void from(const pyre::Camera& c) {
        const pyre::Vec3 d = c.position - c.target;
        distance = std::max(pyre::length(d), 0.001f);
        yaw = std::atan2(d.x, d.z);
        pitch = std::asin(std::clamp(d.y / distance, -1.0f, 1.0f));
    }
    void apply(pyre::Camera& c) const {
        const pyre::Vec3 dir{std::cos(pitch) * std::sin(yaw), std::sin(pitch), std::cos(pitch) * std::cos(yaw)};
        c.position = c.target + dir * distance;
    }
};

std::string findAssets() {
    std::string prefix = "assets/";
    for (int i = 0; i < 5; ++i, prefix = "../" + prefix)
        if (std::filesystem::is_directory(prefix)) return prefix;
    return "assets/";
}

struct State {
    std::unique_ptr<platform::Window> window;
    std::unique_ptr<pyre::Renderer> renderer;
    pyre::Scene scene;
    pyre::Camera camera, savedCamera;
    Orbit orbit;
    std::unique_ptr<Context> context;
    Demo demo;
    std::string screenshot, assets;
    std::vector<std::string> args;
    int benchmark = 0, frame = 0, exitCode = 0;
    double last = 0, clock = 0, benchStart = 0;
    float smoothMs = 16, cpuSum = 0, gpuSum = 0;
    int gpuSamples = 0;
    bool hud = true; // off in screenshots, so images carry no overlay text
};

// Static: on the web main() returns while the browser keeps calling the frame function.
State s;

bool makeRenderer() {
    s.renderer = std::make_unique<pyre::Renderer>();
    if (!s.renderer->ok()) return false;
    s.context = std::make_unique<Context>(Context{*s.renderer, s.scene, s.camera, s.assets, s.args});
    return s.demo.setup(*s.context);
}

// A lost context takes all GPU objects with it. Free the renderer while it is lost (deletes are
// then harmless) and make a new one when the context comes back.
void release() {
    if (!s.renderer) return;
    s.savedCamera = s.camera;
    s.context.reset();
    s.renderer.reset();
    s.scene.clear();
}

bool rebuild() {
    release();
    if (!makeRenderer()) return false;
    s.camera = s.savedCamera;
    return true;
}

bool frame() {
    platform::Input input;
    if (!s.window->poll(input)) return false;
    if (s.window->contextLost()) {
        release();
        return true;
    }
    if (s.window->takeContextRestored() && !rebuild()) return false;
    for (const int key : input.pressed) {
        if (key == 27) return false;
        if (key == 'H') s.hud = !s.hud;
    }
    const double now = platform::seconds();
    const float dt = static_cast<float>(now - s.last);
    s.last = now;
    // Screenshots and benchmarks use a fixed time step so runs are repeatable.
    const bool fixed = !s.screenshot.empty() || s.benchmark;
    s.clock += fixed ? 1.0 / 60.0 : static_cast<double>(dt);

    if (input.leftDown) {
        s.orbit.yaw -= input.mouseDX * 0.006f;
        s.orbit.pitch = std::clamp(s.orbit.pitch + input.mouseDY * 0.006f, -1.5f, 1.5f);
    }
    if (input.rightDown) {
        const pyre::Vec3 forward = pyre::normalize(s.camera.target - s.camera.position);
        const pyre::Vec3 right = pyre::normalize(pyre::cross(forward, s.camera.up));
        const pyre::Vec3 up = pyre::cross(right, forward);
        s.camera.target += (right * -input.mouseDX + up * input.mouseDY) * (s.orbit.distance * 0.0015f);
    }
    s.orbit.distance *= std::pow(0.9f, input.wheel);
    s.orbit.apply(s.camera);
    if (s.demo.update) s.demo.update(*s.context, static_cast<float>(s.clock), input);

    int w = 0, h = 0;
    s.window->size(w, h);
    s.renderer->resize(w, h);
    s.renderer->render(s.scene, s.camera);

    const pyre::FrameStats& st = s.renderer->stats();
    s.smoothMs += (dt * 1000.0f - s.smoothMs) * 0.05f;
    if (s.hud && !s.benchmark) {
        char text[200];
        if (!s.screenshot.empty())
            std::snprintf(text, sizeof text, "%s\n%d draws, %d triangles", s.demo.title.c_str(), st.drawCalls,
                          st.triangles);
        else
            std::snprintf(text, sizeof text, "%s\n%.2f ms (%.0f fps)  gpu %.2f ms\n%d draws, %d triangles",
                          s.demo.title.c_str(), static_cast<double>(s.smoothMs),
                          static_cast<double>(1000.0f / std::max(s.smoothMs, 0.001f)),
                          static_cast<double>(st.gpuMs), st.drawCalls, st.triangles);
        s.renderer->drawText(12, 12, text);
    }
    ++s.frame;
    if (!s.screenshot.empty() && s.frame >= 8) { // a few frames so adaptation settles
        if (!s.renderer->saveScreenshot(s.screenshot)) s.exitCode = 1;
        return false;
    }
    constexpr int kWarmup = 60;
    if (s.benchmark) {
        if (s.frame == kWarmup) s.benchStart = platform::seconds();
        if (s.frame > kWarmup) {
            s.cpuSum += st.cpuMs;
            if (st.gpuMs > 0) {
                s.gpuSum += st.gpuMs;
                ++s.gpuSamples;
            }
        }
    }
    s.window->swap();
    if (s.benchmark && s.frame >= kWarmup + s.benchmark) {
        const double total = (platform::seconds() - s.benchStart) * 1000.0 / s.benchmark;
        std::printf("%s %dx%d: frame %.2f ms (%.0f fps), cpu %.2f ms, gpu %.2f ms, %d draws, %d triangles\n",
                    s.demo.title.c_str(), w, h, total, 1000.0 / total,
                    static_cast<double>(s.cpuSum / static_cast<float>(s.benchmark)),
                    static_cast<double>(s.gpuSum / static_cast<float>(std::max(s.gpuSamples, 1))), st.drawCalls,
                    st.triangles);
        return false;
    }
    return true;
}

} // namespace

int run(int argc, char** argv, const Demo& demo) {
    std::vector<std::string> rest;
    std::string assets;
    platform::WindowDesc desc;
    desc.title = "Pyre - " + demo.title;
    const auto args = platform::arguments(argc, argv);
    for (std::size_t i = 0; i < args.size(); ++i) {
        const bool more = i + 1 < args.size();
        if (args[i] == "--screenshot" && more) s.screenshot = args[++i];
        else if (args[i] == "--benchmark" && more) s.benchmark = std::max(std::atoi(args[++i].c_str()), 1);
        else if (args[i] == "--assets" && more) assets = args[++i] + "/";
        else if (args[i] == "--size" && more) {
            const std::string v = args[++i];
            desc.width = std::max(std::atoi(v.c_str()), 16);
            desc.height = std::max(std::atoi(v.c_str() + std::min(v.size(), v.find('x') + 1)), 16);
        } else rest.push_back(args[i]);
    }
    s.hud = s.screenshot.empty();
    desc.visible = s.screenshot.empty();
    desc.vsync = s.screenshot.empty() && !s.benchmark;
    s.window = platform::createWindow(desc);
    if (!s.window) return 1;
    s.assets = assets.empty() ? findAssets() : assets;
    s.args = rest;
    s.demo = demo;
    if (!makeRenderer()) return 1; // render() resizes to the window before the first frame
    s.orbit.from(s.camera);
    s.last = platform::seconds();

    platform::runLoop(frame);
#if !defined(__EMSCRIPTEN__)
    s.context.reset();
    s.renderer.reset();
    s.window.reset();
#endif
    return s.exitCode;
}

} // namespace app
