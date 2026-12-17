// Three scenes made to look good:  showcase [neon | knots | lanterns]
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

Vec3 neon(int k) {
    static const Vec3 colors[] = {{1.0f, 0.12f, 0.55f}, {0.1f, 0.85f, 1.0f}, {1.0f, 0.5f, 0.08f},
                                  {0.55f, 0.2f, 1.0f},  {0.2f, 1.0f, 0.5f}};
    return colors[k % 5];
}

// 4x4 windows, some lit in warm or cool colours: the emissive map of a facade.
TextureHandle windowTexture(Renderer& r) {
    const int size = 256, cell = size / 4;
    std::vector<std::uint8_t> px(static_cast<std::size_t>(size * size * 4), 255);
    for (int wy = 0; wy < 4; ++wy)
        for (int wx = 0; wx < 4; ++wx) {
            const float roll = rnd();
            const Vec3 c = roll < 0.76f ? Vec3{0, 0, 0}
                         : roll < 0.91f ? Vec3{1.0f, 0.72f, 0.4f}
                         : roll < 0.94f ? Vec3{0.45f, 0.75f, 1.0f}
                                        : neon(static_cast<int>(rnd() * 5));
            const float level = rnd(0.5f, 1.0f);
            for (int y = 0; y < cell; ++y)
                for (int x = 0; x < cell; ++x) {
                    const bool glass = x > 8 && x < cell - 8 && y > 10 && y < cell - 10;
                    std::uint8_t* p = &px[static_cast<std::size_t>(((wy * cell + y) * size + wx * cell + x) * 4)];
                    for (int k = 0; k < 3; ++k) p[k] = glass ? static_cast<std::uint8_t>(c[k] * level * 255) : 0;
                }
        }
    return r.createTexture(size, size, px.data(), ColorSpace::SRGB);
}

// ---------------------------------------------------------------- neon street

bool neonStreet(app::Context& c) {
    Renderer& r = c.renderer;
    Scene& s = c.scene;
    const TextureHandle windows = windowTexture(r);
    MaterialDesc facade;
    facade.baseColor = {0.035f, 0.04f, 0.05f, 1};
    facade.roughness = 0.35f;
    facade.metallic = 0.6f;
    facade.emissiveMap = windows;
    facade.emissive = {1.5f, 1.5f, 1.5f};
    const MaterialHandle facadeMat = r.createMaterial(facade);

    MaterialDesc wet;
    wet.baseColor = {0.03f, 0.03f, 0.035f, 1};
    wet.roughness = 0.12f;
    const MaterialHandle road = r.createMaterial(wet);
    s.add(shapes::box(r, {60, 0.2f, 160}), road, Mat4::translate({0, -0.1f, -50}));

    MaterialDesc kerbDesc;
    kerbDesc.baseColor = {0.1f, 0.1f, 0.11f, 1};
    kerbDesc.roughness = 0.5f;
    const MaterialHandle kerb = r.createMaterial(kerbDesc);

    for (int side = -1; side <= 1; side += 2) {
        s.add(shapes::box(r, {3.0f, 0.25f, 160}), kerb, Mat4::translate({side * 6.5f, 0.12f, -50}));
        float z = 20;
        while (z > -120) {
            const float w = rnd(7, 12), d = rnd(9, 15), h = rnd(14, 46);
            const float x = side * (8 + w * 0.5f);
            s.add(shapes::boxTiled(r, {w, h, d}, 7.0f), facadeMat, Mat4::translate({x, h * 0.5f, z - d * 0.5f}));
            // Neon signs on the street side.
            if (rnd() < 0.8f) {
                const Vec3 col = neon(static_cast<int>(rnd() * 5));
                MaterialDesc sign;
                sign.baseColor = {0, 0, 0, 1};
                sign.emissive = col * 7.0f;
                const bool vertical = rnd() < 0.5f;
                const Vec3 size = vertical ? Vec3{0.25f, rnd(3, 7), 0.35f} : Vec3{0.25f, 0.4f, rnd(3, 6)};
                const float y = rnd(3.5f, 11);
                const Vec3 at{side * (8 - 0.3f), y, z - d * 0.5f};
                s.add(shapes::box(r, size), r.createMaterial(sign), Mat4::translate(at));
                s.addLight(PointLight{.position = {side * 6.4f, y, z - d * 0.5f}, .color = col,
                                      .intensity = 70, .range = 14});
            }
            z -= d + rnd(0.5f, 2.5f);
        }
    }
    // Street lights and a few strings of coloured bulbs.
    for (float z = 10; z > -110; z -= 9) {
        for (int side = -1; side <= 1; side += 2) {
            const Vec3 col = rnd() < 0.5f ? Vec3{1.0f, 0.75f, 0.45f} : neon(static_cast<int>(rnd() * 5));
            s.add(shapes::box(r, {0.15f, 6.0f, 0.15f}), kerb, Mat4::translate({side * 5.3f, 3.0f, z}));
            MaterialDesc lamp;
            lamp.baseColor = {0, 0, 0, 1};
            lamp.emissive = col * 12.0f;
            s.add(shapes::box(r, {0.5f, 0.25f, 0.5f}), r.createMaterial(lamp), Mat4::translate({side * 5.3f, 6.1f, z}));
            s.addLight(PointLight{.position = {side * 5.3f, 5.8f, z}, .color = col, .intensity = 45, .range = 12});
        }
    }
    // A car-sized glowing drone hovering above the road.
    MaterialDesc drone;
    drone.baseColor = {0.02f, 0.02f, 0.02f, 1};
    drone.metallic = 1.0f;
    drone.roughness = 0.2f;
    s.add(shapes::sphere(r, 0.8f, 40, 20), r.createMaterial(drone), Mat4::translate({1.5f, 3.2f, -14}) * Mat4::scale({1.6f, 0.5f, 1.0f}));
    s.addLight(PointLight{.position = {1.5f, 2.6f, -14}, .color = {0.2f, 0.9f, 1}, .intensity = 120, .range = 14});

    s.addLight(DirectionalLight{.direction = {-0.3f, -1, -0.5f}, .color = {0.4f, 0.5f, 1.0f}, .intensity = 0.35f,
                                .castShadows = true});
    s.setEnvironment(r.loadHDR(c.assets + "sky.hdr"));
    s.environmentIntensity = 0.025f;
    s.drawSky = true;
    r.settings().bloomStrength = 0.2f;
    r.settings().exposure = 1.0f;
    r.settings().shadowDistance = 90;
    c.camera.position = {0.8f, 1.3f, 18};
    c.camera.target = {0, 5.0f, -40};
    c.camera.fovY = radians(62);
    c.camera.farPlane = 400;
    return true;
}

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
        const std::string which = c.args.empty() ? "neon" : c.args.front();
        if (which == "knots") return knots(c);
        if (which == "lanterns") return lanterns(c);
        return neonStreet(c);
    };
    return app::run(argc, argv, demo);
}
