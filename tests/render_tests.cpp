// Renders small scenes offscreen and compares them with saved images.
//   pyre_render_tests            compare with tests/refs
//   pyre_render_tests --update   write new references (look at them before committing)
// Exits with 77 ("skipped") when no OpenGL 3.3 context can be made.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include <pyre/renderer.h>

#include "core/file.h"
#include "image/image.h"
#include "image/png_write.h"
#include "platform.h"
#include "shapes.h"
#include "test.h"

using namespace pyre;

namespace {
constexpr int kWidth = 320, kHeight = 180;
bool g_update = false;
Renderer* g_renderer = nullptr;

struct View {
    Scene scene;
    Camera camera;
};

std::vector<std::uint8_t> render(const View& v) {
    Renderer& r = *g_renderer;
    r.resize(kWidth, kHeight);
    r.settings().autoExposure = false; // references must not depend on frame timing
    std::vector<std::uint8_t> pixels;
    CHECK(r.renderToImage(v.scene, v.camera, pixels));
    return pixels;
}

void compare(const std::string& name, const std::vector<std::uint8_t>& pixels) {
    if (pixels.size() != static_cast<std::size_t>(kWidth * kHeight * 4)) return;
    const std::string path = std::string(PYRE_TEST_REFS) + "/" + name + ".png";
    if (g_update) {
        CHECK(image::writePNG(path, kWidth, kHeight, pixels.data(), false));
        return;
    }
    std::vector<std::uint8_t> file;
    image::Image ref;
    std::string error;
    const bool loaded = detail::readFile(path, file, error) && image::decodePNG(file, ref, error) &&
                        ref.rgba.size() == pixels.size();
    CHECK(loaded);
    if (!loaded) return;
    double sum = 0;
    int far = 0;
    for (std::size_t i = 0; i < pixels.size(); i += 4) {
        int worst = 0;
        for (std::size_t c = 0; c < 3; ++c) {
            const int d = std::abs(int(pixels[i + c]) - int(ref.rgba[i + c]));
            sum += d;
            worst = std::max(worst, d);
        }
        far += worst > 24 ? 1 : 0;
    }
    const double mean = sum / (kWidth * kHeight * 3);
    const double share = 100.0 * far / (kWidth * kHeight);
    std::printf("  %s: mean difference %.3f, %.2f%% of pixels far off\n", name.c_str(), mean, share);
    const bool same = mean < 2.0 && share < 1.0; // room for driver differences
    CHECK(same);
    if (!same) image::writePNG(name + ".actual.png", kWidth, kHeight, pixels.data(), false);
}

View spheres() {
    Renderer& r = *g_renderer;
    View v;
    const MeshHandle sphere = shapes::sphere(r, 0.45f, 48, 24);
    for (int y = 0; y < 2; ++y)
        for (int x = 0; x < 5; ++x) {
            MaterialDesc m;
            m.baseColor = {0.9f, 0.55f, 0.25f, 1};
            m.metallic = static_cast<float>(y);
            m.roughness = 0.1f + 0.2f * static_cast<float>(x);
            v.scene.add(sphere, r.createMaterial(m),
                        Mat4::translate({static_cast<float>(x - 2), static_cast<float>(y) - 0.5f, 0}));
        }
    v.scene.addLight(DirectionalLight{.direction = {-0.4f, -0.6f, -0.7f}, .intensity = 3});
    v.camera.position = {0, 0, 5.2f};
    return v;
}

View shadowScene(bool castShadows) {
    Renderer& r = *g_renderer;
    View v;
    const MeshHandle floor = shapes::box(r, {10, 0.2f, 10}), box = shapes::box(r, {1, 1, 1});
    MaterialDesc m;
    m.baseColor = {0.6f, 0.6f, 0.62f, 1};
    m.roughness = 0.8f;
    const MaterialHandle mat = r.createMaterial(m);
    v.scene.add(floor, mat, Mat4::translate({0, -0.1f, 0}));
    v.scene.add(box, mat, Mat4::translate({-1.5f, 1.0f, 0}));
    v.scene.add(box, mat, Mat4::translate({1.5f, 0.5f, 0.5f}) * Mat4::rotate({0, 1, 0}, 0.6f));
    v.scene.addLight(DirectionalLight{.direction = {-0.4f, -1, -0.3f}, .intensity = 2, .castShadows = castShadows});
    v.scene.addLight(SpotLight{.position = {1, 3.5f, 3}, .direction = {0, -1, -0.8f}, .color = {0.3f, 0.5f, 1},
                               .intensity = 30, .range = 12, .castShadows = castShadows});
    v.scene.addLight(PointLight{.position = {0, 1.2f, 0.3f}, .color = {1, 0.5f, 0.2f}, .intensity = 5, .range = 8,
                                .castShadows = castShadows});
    v.camera.position = {0, 4.5f, 6.5f};
    v.camera.target = {0, 0.3f, 0};
    return v;
}

TEST(pbr_spheres) { compare("spheres", render(spheres())); }

TEST(shadows) {
    const auto with = render(shadowScene(true));
    compare("shadows", with);
    CHECK(with != render(shadowScene(false)));
}

TEST(environment_lighting) {
    // A sky that is blue above and brown below, with one bright patch.
    const int w = 128, h = 64;
    std::vector<float> hdr(static_cast<std::size_t>(w * h * 4), 1.0f);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            float* p = &hdr[static_cast<std::size_t>((y * w + x) * 4)];
            const bool up = y < h / 2, sun = x > 20 && x < 28 && y > 10 && y < 18;
            p[0] = sun ? 40.0f : up ? 0.2f : 0.25f;
            p[1] = sun ? 35.0f : up ? 0.4f : 0.18f;
            p[2] = sun ? 25.0f : up ? 0.9f : 0.1f;
        }
    View v = spheres();
    v.scene.directionalLights.clear();
    v.scene.environment = g_renderer->createEnvironment(w, h, hdr.data());
    CHECK(v.scene.environment.valid());
    compare("environment", render(v));
}

TEST(many_lights) {
    View v = shadowScene(false);
    v.scene.directionalLights.clear();
    v.scene.pointLights.clear();
    v.scene.spotLights.clear();
    for (int i = 0; i < 300; ++i) {
        const float a = static_cast<float>(i);
        v.scene.addLight(PointLight{.position = {std::fmod(a * 0.37f, 10.0f) - 5, 0.3f, std::fmod(a * 0.91f, 10.0f) - 5},
                                    .color = {i % 3 == 0 ? 1.0f : 0.1f, i % 3 == 1 ? 1.0f : 0.1f, i % 3 == 2 ? 1.0f : 0.1f},
                                    .intensity = 0.25f, .range = 1.2f});
    }
    compare("many_lights", render(v));
}

TEST(textured_model) {
    View v;
    const MeshHandle mesh = g_renderer->loadMesh(std::string(PYRE_ASSETS) + "/lantern.glb");
    CHECK(mesh.valid());
    v.scene.add(mesh);
    v.scene.addLight(DirectionalLight{.direction = {-0.4f, -1, -0.6f}, .intensity = 3, .castShadows = true});
    v.scene.ambient = {0.2f, 0.2f, 0.22f};
    v.camera.position = {2.5f, 2.3f, 4.5f};
    v.camera.target = {0, 1.3f, 0};
    compare("lantern", render(v));
}

TEST(missing_texture_is_pink) {
    Renderer& r = *g_renderer;
    View v;
    MaterialDesc m;
    m.baseColorMap = r.loadTexture("no/such/texture.png");
    CHECK(m.baseColorMap.valid());
    v.scene.add(shapes::box(r, {2, 2, 2}), r.createMaterial(m));
    v.scene.ambient = {1, 1, 1};
    const auto pixels = render(v);
    if (pixels.empty()) return;
    const std::uint8_t* c = &pixels[static_cast<std::size_t>((kHeight / 2 * kWidth + kWidth / 2) * 4)];
    CHECK(c[0] > 150 && c[2] > 120 && c[1] < c[0]);
}

TEST(bad_input_is_survived) {
    Renderer& r = *g_renderer;
    CHECK(!r.loadMesh("missing.gltf").valid());
    CHECK(!r.loadMesh("missing.stl").valid());
    CHECK(!r.loadHDR("missing.hdr").valid());
    CHECK(!r.createMesh({}, {}).valid());
    View v = spheres();
    v.scene.add(MeshHandle{9999}, MaterialHandle{9999});
    v.camera.position = v.camera.target; // degenerate
    v.camera.nearPlane = -1;
    v.camera.farPlane = std::nanf("");
    v.scene.addLight(PointLight{.position = {std::nanf(""), 0, 0}});
    render(v);
    r.resize(0, 0);
    r.render(v.scene, v.camera);
    std::vector<std::uint8_t> pixels;
    CHECK(!r.renderToImage(v.scene, v.camera, pixels));
    r.resize(1, 1);
    r.render(v.scene, v.camera);
    r.resize(kWidth, kHeight);
    r.render(v.scene, v.camera);
    const MeshHandle box = shapes::box(r, {1, 1, 1});
    r.destroy(box);
    r.destroy(box); // twice is harmless
    v.scene.add(box);
    render(v);
}
} // namespace

int main(int argc, char** argv) {
    const auto args = platform::arguments(argc, argv);
    g_update = !args.empty() && args[0] == "--update";
    platform::WindowDesc desc;
    desc.width = kWidth;
    desc.height = kHeight;
    desc.visible = false;
    auto window = platform::createWindow(desc);
    if (!window) {
        std::printf("no OpenGL 3.3 context: skipped\n");
        return 77;
    }
    Renderer renderer;
    if (!renderer.ok()) {
        std::printf("the renderer cannot use this context: skipped\n");
        return 77;
    }
    g_renderer = &renderer;
    return test::runAll();
}
