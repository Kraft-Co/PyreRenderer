// Two scenes for showing off materials and light:  showcase [knots | lanterns]
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <random>
#include <string>
#include <vector>

#include "app.h"
#include "shapes.h"

using namespace pyre;

namespace {

std::mt19937 rng(2026);
float rnd() { return static_cast<float>(rng() % 100000) / 100000.0f; }
float rnd(float a, float b) { return a + (b - a) * rnd(); }

// ---------------------------------------------------------------- polished knots

bool knots(app::Context& c) {
    Renderer& r = c.renderer;
    Scene& s = c.scene;
    const MeshHandle knot = r.loadMesh(c.assets + "knot.obj");
    if (!knot.valid()) return false;

    struct Look {
        Vec4 color;
        float metal, rough;
    };
    const Look looks[] = {{{0.95f, 0.95f, 0.97f, 1}, 1.0f, 0.04f},  // chrome
                          {{1.0f, 0.72f, 0.25f, 1}, 1.0f, 0.12f},    // gold
                          {{0.95f, 0.45f, 0.32f, 1}, 1.0f, 0.38f},   // brushed copper
                          {{0.9f, 0.9f, 0.88f, 1}, 0.0f, 0.08f},     // glazed ceramic
                          {{0.75f, 0.03f, 0.05f, 1}, 0.0f, 0.15f}};  // red lacquer
    const int n = 5;
    for (int i = 0; i < n; ++i) {
        const float a = (static_cast<float>(i) / (n - 1) - 0.5f) * 2.6f;
        const Vec3 at{std::sin(a) * 8.2f, 1.7f, -std::cos(a) * 7.0f + 3.5f};
        MaterialDesc m;
        m.baseColor = looks[i].color;
        m.metallic = looks[i].metal;
        m.roughness = looks[i].rough;
        s.add(knot, r.createMaterial(m), Mat4::translate(at) * Mat4::rotate({0, 1, 0}, -a + 0.5f * static_cast<float>(i)) * Mat4::scale(1.3f));
    }
    // Polished dark floor and a ring of low plinths.
    MaterialDesc floor;
    floor.baseColor = {0.01f, 0.011f, 0.014f, 1};
    floor.roughness = 0.1f;
    floor.planarReflection = 1.0f;
    s.add(shapes::box(r, {400, 0.2f, 400}), r.createMaterial(floor), Mat4::translate({0, -0.1f, 0}));
    MaterialDesc ball;
    ball.baseColor = {1, 1, 1, 1};
    ball.metallic = 1.0f;
    ball.roughness = 0.02f;
    s.add(shapes::sphere(r, 1.0f, 64, 32), r.createMaterial(ball), Mat4::translate({0, 1.0f, 1.2f}));

    s.addLight(DirectionalLight{.direction = {-0.45f, -0.55f, -0.5f}, .color = {1.0f, 0.82f, 0.62f},
                                .intensity = 5.0f, .castShadows = true});
    s.setEnvironment(r.loadHDR(c.assets + "sky.hdr"));
    s.environmentIntensity = 1.0f;
    s.planarReflection = true;
    s.reflectionHeight = 0.0f;
    s.addLight(PointLight{.position = {-9, 2.0f, -3}, .color = {1.0f, 0.15f, 0.6f}, .intensity = 90, .range = 22});
    s.addLight(PointLight{.position = {9, 2.0f, -3}, .color = {0.1f, 0.7f, 1.0f}, .intensity = 90, .range = 22});
    r.settings().exposure = 1.1f;
    r.settings().bloomStrength = 0.08f;
    c.camera.position = {1.5f, 3.4f, 14.0f};
    c.camera.target = {0, 2.2f, 1.5f};
    c.camera.fovY = radians(50);
    return true;
}

// ---------------------------------------------------------------- lantern field

bool lanterns(app::Context& c) {
    Renderer& r = c.renderer;
    Scene& s = c.scene;
    const MeshHandle lantern = r.loadMesh(c.assets + "lantern.glb");
    if (!lantern.valid()) return false;
    MaterialDesc ground;
    ground.baseColor = {0.09f, 0.085f, 0.085f, 1};
    ground.roughness = 0.55f;
    s.add(shapes::box(r, {90, 0.2f, 90}), r.createMaterial(ground), Mat4::translate({0, -0.1f, 0}));
    for (int gz = 0; gz < 9; ++gz)
        for (int gx = 0; gx < 11; ++gx) {
            const float x = (static_cast<float>(gx) - 5.0f) * 4.2f + rnd(-0.6f, 0.6f);
            const float z = -static_cast<float>(gz) * 4.6f + rnd(-0.6f, 0.6f) + 4;
            const float scale = rnd(0.8f, 1.2f);
            s.add(lantern, Mat4::translate({x, 0, z}) * Mat4::rotate({0, 1, 0}, rnd(0, 6.28f)) * Mat4::scale(scale));
            const float warm = rnd();
            s.addLight(PointLight{.position = {x, 1.25f * scale, z},
                                  .color = {1.0f, 0.55f + 0.25f * warm, 0.2f + 0.3f * warm * warm},
                                  .intensity = 6.0f, .range = 6.5f});
        }
    s.addLight(DirectionalLight{.direction = {0.3f, -0.8f, -0.5f}, .color = {0.55f, 0.65f, 1.0f},
                                .intensity = 0.7f, .castShadows = true});
    s.setEnvironment(r.loadHDR(c.assets + "sky.hdr"));
    s.environmentIntensity = 0.07f;
    r.settings().exposure = 0.85f;
    r.settings().bloomStrength = 0.16f;
    r.settings().shadowDistance = 70;
    c.camera.position = {-3.5f, 1.5f, 9.0f};
    c.camera.target = {1.0f, 1.0f, -12.0f};
    c.camera.fovY = radians(55);
    c.camera.farPlane = 200;
    return true;
}

} // namespace

int main(int argc, char** argv) {
    app::Demo demo;
    demo.title = "Showcase";
    demo.setup = [](app::Context& c) {
        const std::string which = c.args.empty() ? "knots" : c.args.front();
        if (which == "knots") return knots(c);
        return lanterns(c);
    };
    return app::run(argc, argv, demo);
}
