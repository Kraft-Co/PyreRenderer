// A two storey courtyard lit by the sun and hundreds of moving point lights.
//   sponza [--lights <n>] [--benchmark <frames>]
//   L toggles the lights.
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <random>
#include <vector>

#include "app.h"

namespace {
struct Orbiting {
    pyre::Vec3 center;
    float radius, speed, phase;
};
std::vector<Orbiting> paths;
std::vector<pyre::PointLight> saved;
} // namespace

int main(int argc, char** argv) {
    app::Demo demo;
    demo.title = "Courtyard";
    demo.setup = [](app::Context& c) {
        int count = 256;
        for (std::size_t i = 0; i + 1 < c.args.size(); ++i)
            if (c.args[i] == "--lights") count = std::clamp(std::atoi(c.args[i + 1].c_str()), 0, 2000);
        const pyre::MeshHandle hall = c.renderer.loadMesh(c.assets + "hall.glb");
        if (!hall.valid()) return false;
        c.scene.add(hall);
        c.scene.addLight(pyre::DirectionalLight{.direction = {-0.32f, -0.86f, -0.40f}, .color = {1.0f, 0.92f, 0.80f},
                                                .intensity = 6.0f, .castShadows = true});
        c.scene.setEnvironment(c.renderer.loadHDR(c.assets + "sky.hdr"));
        c.scene.environmentIntensity = 0.45f;

        std::mt19937 rng(5);
        const auto next = [&rng] { return static_cast<float>(rng() % 10000) / 10000.0f; };
        for (int i = 0; i < count; ++i) {
            const float hue = next() * 6.28318f;
            pyre::PointLight l;
            l.color = {0.55f + 0.45f * std::cos(hue), 0.55f + 0.45f * std::cos(hue - 2.094f),
                       0.55f + 0.45f * std::cos(hue + 2.094f)};
            l.intensity = 0.9f;
            l.range = 2.6f;
            paths.push_back({{next() * 27.0f - 13.5f, i % 3 == 0 ? 5.2f + next() * 2.5f : 0.35f + next() * 2.4f,
                              next() * 14.0f - 7.0f},
                             0.25f + next() * 0.9f, 0.2f + next() * 0.9f, next() * 6.28318f});
            c.scene.addLight(l);
        }
        c.camera.position = {9.8f, 3.6f, 1.2f};
        c.camera.target = {-4.0f, 2.4f, -0.3f};
        c.camera.fovY = pyre::radians(62.0f);
        c.camera.farPlane = 80.0f;
        return true;
    };
    demo.update = [](app::Context& c, float seconds, const platform::Input& input) {
        for (const int key : input.pressed)
            if (key == 'L') std::swap(saved, c.scene.pointLights);
        for (std::size_t i = 0; i < c.scene.pointLights.size() && i < paths.size(); ++i) {
            const Orbiting& p = paths[i];
            const float a = p.phase + seconds * p.speed;
            c.scene.pointLights[i].position = p.center + pyre::Vec3{std::cos(a), 0, std::sin(a)} * p.radius;
        }
    };
    return app::run(argc, argv, demo);
}
