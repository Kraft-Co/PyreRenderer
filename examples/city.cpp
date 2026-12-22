// A rainy cyberpunk street, built from code.  city [street | balcony]
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "app.h"
#include "shapes.h"
#include "textures.h"

using namespace pyre;
using textures::neonColor;

namespace {

textures::Random rnd(77);

struct Kit {
    Renderer& r;
    Scene& scene;
    MeshHandle unitBox, unitPlane, unitSphere, unitCylinder;
    MaterialHandle metal, trim, glass;
    textures::Facade facades[4];
    MaterialHandle facadeMats[4], distantMats[3];

    Kit(Renderer& renderer, Scene& s) : r(renderer), scene(s) {}

    MaterialHandle glow(Vec3 color, float strength) {
        MaterialDesc m;
        m.baseColor = {0.01f, 0.01f, 0.01f, 1};
        m.emissive = color * strength;
        return r.createMaterial(m);
    }
    void box(Vec3 centre, Vec3 size, MaterialHandle m, float yaw = 0) {
        scene.add(unitBox, m, Mat4::translate(centre) * Mat4::rotate({0, 1, 0}, yaw) * Mat4::scale(size));
    }
    void light(Vec3 at, Vec3 color, float intensity, float range) {
        scene.addLight(PointLight{.position = at, .color = color, .intensity = intensity, .range = range});
    }
};

// ------------------------------------------------------------------ buildings

void signs(Kit& k, float side, float z, float depth, float podium, float frontX) {
    // Blade signs stick out over the street and face the viewer.
    const int blades = 1 + rnd.index(2);
    for (int i = 0; i < blades; ++i) {
        const Vec3 colour = neonColor(rnd.index(6));
        const float h = rnd.range(3.2f, 6.2f), w = h * 0.3f;
        MaterialDesc m;
        m.baseColor = {0, 0, 0, 1};
        m.emissiveMap = textures::sign(k.r, 128, 512, colour, static_cast<unsigned>(rnd.index(100000)), true);
        m.emissive = {2.0f, 2.0f, 2.0f};
        m.doubleSided = true;
        const float y = rnd.range(4.5f, 17.0f);
        const float zz = z - rnd.range(0.5f, depth - 0.5f);
        k.scene.add(shapes::plane(k.r, w, h), k.r.createMaterial(m), Mat4::translate({side * (frontX - 1.1f), y, zz}));
        k.box({side * (frontX - 0.45f), y + h * 0.35f, zz}, {0.9f, 0.1f, 0.1f}, k.trim);
        k.light({side * (frontX - 2.2f), y, zz}, colour, 90, 15);
    }
    // A wide sign over the shop fronts, facing the street.
    {
        const Vec3 colour = neonColor(rnd.index(6) + 1);
        const float w = rnd.range(4.5f, std::min(depth - 1.0f, 8.5f)), h = w * 0.22f;
        MaterialDesc m;
        m.baseColor = {0, 0, 0, 1};
        m.emissiveMap = textures::sign(k.r, 512, 128, colour, static_cast<unsigned>(rnd.index(100000)), false);
        m.emissive = {2.0f, 2.0f, 2.0f};
        m.doubleSided = true;
        const float zz = z - depth * 0.5f;
        k.scene.add(shapes::plane(k.r, w, h), k.r.createMaterial(m),
                    Mat4::translate({side * (frontX - 0.2f), podium + 1.5f, zz}) * Mat4::rotate({0, 1, 0}, side * radians(-90.0f)));
        k.light({side * (frontX - 3.0f), podium + 1.5f, zz}, colour, 110, 16);
    }
}

void roofProps(Kit& k, Vec3 centre, float w, float d) {
    const int n = 2 + rnd.index(3);
    for (int i = 0; i < n; ++i) {
        const Vec3 size{rnd.range(1.2f, 3.0f), rnd.range(0.8f, 2.2f), rnd.range(1.2f, 3.0f)};
        const Vec3 at{centre.x + rnd.range(-w * 0.35f, w * 0.35f), centre.y + size.y * 0.5f,
                      centre.z + rnd.range(-d * 0.35f, d * 0.35f)};
        k.box(at, size, k.trim);
    }
    // A water tank on legs.
    const Vec3 tank{centre.x + rnd.range(-w * 0.25f, w * 0.25f), centre.y, centre.z + rnd.range(-d * 0.25f, d * 0.25f)};
    k.scene.add(k.unitCylinder, k.metal, Mat4::translate({tank.x, tank.y + 1.2f, tank.z}) * Mat4::scale({1.0f, 1.7f, 1.0f}));
    for (int leg = 0; leg < 4; ++leg)
        k.box({tank.x + (leg % 2 ? 0.8f : -0.8f), tank.y + 0.6f, tank.z + (leg / 2 ? 0.8f : -0.8f)}, {0.12f, 1.2f, 0.12f}, k.trim);
    // An antenna with a red warning light.
    if (rnd.next() < 0.75f) {
        const float h = rnd.range(7.0f, 18.0f);
        const Vec3 at{centre.x + rnd.range(-w * 0.3f, w * 0.3f), centre.y, centre.z + rnd.range(-d * 0.3f, d * 0.3f)};
        k.box({at.x, at.y + h * 0.5f, at.z}, {0.18f, h, 0.18f}, k.trim);
        k.box({at.x, at.y + h * 0.5f, at.z}, {1.6f, 0.1f, 0.1f}, k.trim);
        k.scene.add(k.unitSphere, k.glow({1, 0.05f, 0.05f}, 8), Mat4::translate({at.x, at.y + h, at.z}) * Mat4::scale(0.3f));
        k.light({at.x, at.y + h, at.z}, {1, 0.1f, 0.1f}, 30, 12);
    }
}

void building(Kit& k, float side, float z, float w, float d) {
    const float inner = 10.0f;
    const float podium = rnd.range(5.0f, 8.0f);
    const float total = rnd.range(30.0f, 78.0f);
    const int variant = rnd.index(3);
    const float outer = inner + w;
    // Podium with shop fronts.
    k.scene.add(shapes::boxTiled(k.r, {w, podium, d}, 8.0f), k.facadeMats[3],
                Mat4::translate({side * (inner + w * 0.5f), podium * 0.5f, z - d * 0.5f}));
    // Tower, narrowing in up to three steps. The back wall stays put and the front steps away.
    float base = podium, widthNow = w;
    const float shares[3] = {0.55f, 0.3f, 0.15f};
    const int tiers = 2 + rnd.index(2);
    Vec3 crown{};
    float crownW = w, crownD = d;
    for (int t = 0; t < tiers; ++t) {
        widthNow = w * (1.0f - 0.14f * static_cast<float>(t + 1));
        const float h = total * shares[t];
        const float depthNow = d * (1.0f - 0.06f * static_cast<float>(t));
        const Vec3 centre{side * (outer - widthNow * 0.5f), base + h * 0.5f, z - d * 0.5f};
        k.scene.add(shapes::boxTiled(k.r, {widthNow, h, depthNow}, 9.0f), k.facadeMats[variant],
                    Mat4::translate(centre));
        // A lit ledge where one tier meets the next.
        k.box({centre.x, base + 0.15f, centre.z}, {widthNow + 0.6f, 0.3f, depthNow + 0.6f}, k.trim);
        base += h;
        crown = {centre.x, base, centre.z};
        crownW = widthNow;
        crownD = depthNow;
    }
    k.box({crown.x, crown.y + 0.2f, crown.z}, {crownW + 0.4f, 0.4f, crownD + 0.4f}, k.trim);
    roofProps(k, {crown.x, crown.y + 0.4f, crown.z}, crownW, crownD);

    // Neon along the podium edge.
    const Vec3 edge = neonColor(rnd.index(6));
    k.box({side * (inner + 0.05f), podium + 0.1f, z - d * 0.5f}, {0.12f, 0.2f, d}, k.glow(edge, 6.0f));
    k.light({side * (inner - 1.0f), podium - 0.5f, z - d * 0.5f}, edge, 60, 12);
    signs(k, side, z, d, podium, inner);

    // A big advert on some towers.
    if (rnd.next() < 0.55f) {
        const float bw = rnd.range(6.0f, 9.0f), bh = bw * 1.6f;
        const float face = side * (outer - w * 0.86f);
        MaterialDesc m;
        m.baseColor = {0, 0, 0, 1};
        m.emissiveMap = textures::billboard(k.r, 128, 256, static_cast<unsigned>(rnd.index(100000)));
        m.emissive = {2.4f, 2.4f, 2.4f};
        const float y = podium + bh * 0.5f + rnd.range(2.0f, 8.0f);
        const float zz = z - d * 0.5f;
        k.scene.add(shapes::plane(k.r, bw, bh), k.r.createMaterial(m),
                    Mat4::translate({face - side * 0.06f, y, zz}) * Mat4::rotate({0, 1, 0}, side * radians(-90.0f)));
        k.light({face - side * 3.0f, y, zz}, neonColor(rnd.index(6)), 520, 30);
    }
}

// ------------------------------------------------------------------ street level

void car(Kit& k, float x, float z, float dir) {
    const Vec3 paint = neonColor(rnd.index(6)) * 0.35f;
    MaterialDesc body;
    body.baseColor = {paint.x, paint.y, paint.z, 1};
    body.metallic = 0.9f;
    body.roughness = 0.22f;
    const MaterialHandle bodyMat = k.r.createMaterial(body);
    const float len = rnd.range(4.2f, 5.2f);
    k.box({x, 0.55f, z}, {1.9f, 0.7f, len}, bodyMat);
    k.box({x, 1.1f, z - dir * len * 0.05f}, {1.6f, 0.55f, len * 0.5f}, k.glass);
    const MaterialHandle head = k.glow({1.0f, 0.95f, 0.85f}, 14), tail = k.glow({1.0f, 0.05f, 0.08f}, 10);
    for (int side = -1; side <= 1; side += 2) {
        k.box({x + side * 0.65f, 0.6f, z + dir * len * 0.5f}, {0.4f, 0.14f, 0.08f}, head);
        k.box({x + side * 0.65f, 0.6f, z - dir * len * 0.5f}, {0.4f, 0.14f, 0.08f}, tail);
    }
    k.light({x, 0.2f, z}, paint * 2.6f + Vec3{0.1f, 0.1f, 0.1f}, 18, 6);
    k.light({x, 0.6f, z + dir * (len * 0.5f + 1.5f)}, {1.0f, 0.95f, 0.85f}, 6, 8);
}

void streetFurniture(Kit& k, float z) {
    for (int side = -1; side <= 1; side += 2) {
        const float x = side * 9.2f;
        const Vec3 colour = rnd.next() < 0.5f ? Vec3{1.0f, 0.78f, 0.5f} : neonColor(rnd.index(6));
        k.box({x, 3.4f, z}, {0.16f, 6.8f, 0.16f}, k.trim);
        k.box({x - side * 0.9f, 6.8f, z}, {1.8f, 0.14f, 0.14f}, k.trim);
        k.box({x - side * 1.6f, 6.7f, z}, {0.6f, 0.12f, 0.35f}, k.glow(colour, 12));
        k.light({x - side * 1.6f, 6.3f, z}, colour, 70, 13);
        // A bin and a vending machine now and then.
        if (rnd.next() < 0.5f)
            k.scene.add(k.unitCylinder, k.trim, Mat4::translate({side * 9.6f, 0, z + 3.0f}) * Mat4::scale({0.45f, 0.9f, 0.45f}));
        if (rnd.next() < 0.45f) {
            const Vec3 vc = neonColor(rnd.index(6));
            k.box({side * 9.7f, 1.0f, z - 3.0f}, {0.9f, 2.0f, 1.2f}, k.trim);
            MaterialDesc m;
            m.baseColor = {0, 0, 0, 1};
            m.emissiveMap = textures::billboard(k.r, 64, 128, static_cast<unsigned>(rnd.index(100000)));
            m.emissive = {2.2f, 2.2f, 2.2f};
            m.doubleSided = true;
            k.scene.add(shapes::plane(k.r, 0.9f, 1.6f), k.r.createMaterial(m),
                        Mat4::translate({side * 9.1f, 1.1f, z - 3.0f}) * Mat4::rotate({0, 1, 0}, side * radians(-90.0f)));
            k.light({side * 8.2f, 1.2f, z - 3.0f}, vc, 14, 5);
        }
    }
}

void skybridge(Kit& k, float z, float y) {
    k.box({0, y, z}, {21, 3.4f, 4.6f}, k.metal);
    k.box({0, y + 0.4f, z + 2.35f}, {20.0f, 1.0f, 0.1f}, k.glow({0.4f, 0.9f, 1.0f}, 5));
    k.box({0, y + 0.4f, z - 2.35f}, {20.0f, 1.0f, 0.1f}, k.glow({0.4f, 0.9f, 1.0f}, 5));
    k.box({0, y - 1.78f, z}, {21, 0.12f, 4.0f}, k.glow({1.0f, 0.3f, 0.7f}, 4));
    k.light({0, y - 3.0f, z}, {1.0f, 0.3f, 0.7f}, 160, 16);
    k.light({0, y + 4.0f, z}, {0.4f, 0.9f, 1.0f}, 90, 14);
}

void lanternString(Kit& k, float z, float y) {
    const MaterialHandle cable = k.trim;
    for (int i = 0; i < 12; ++i) {
        const float t = static_cast<float>(i) / 11.0f;
        const float x = -9.0f + 18.0f * t;
        const float sag = 1.4f * (1.0f - std::pow(2.0f * t - 1.0f, 2.0f));
        const Vec3 colour = neonColor(i + static_cast<int>(z));
        k.scene.add(k.unitSphere, k.glow(colour, 5), Mat4::translate({x, y - 1.4f + sag - 0.7f, z}) * Mat4::scale({0.3f, 0.4f, 0.3f}));
        if (i % 3 == 1) k.light({x, y - 2.2f + sag, z}, colour, 40, 8);
        if (i < 11) k.box({x + 0.8f, y - 1.4f + sag * 1.05f, z}, {1.75f, 0.03f, 0.03f}, cable);
    }
}

void hologram(Kit& k, Vec3 at, float w, float h, unsigned seed) {
    MaterialDesc m;
    m.baseColor = {0.1f, 0.8f, 1.0f, 0.1f};
    m.emissiveMap = textures::billboard(k.r, 128, 256, seed);
    m.emissive = {1.7f, 1.7f, 1.7f};
    m.alphaMode = AlphaMode::Blend;
    m.doubleSided = true;
    k.scene.add(shapes::plane(k.r, w, h), k.r.createMaterial(m), Mat4::translate(at));
    k.light(at, {0.2f, 0.8f, 1.0f}, 260, 20);
}

bool build(app::Context& c) {
    Renderer& r = c.renderer;
    Scene& s = c.scene;
    Kit k(r, s);
    k.unitBox = shapes::box(r, {1, 1, 1});
    k.unitSphere = shapes::sphere(r, 1.0f, 24, 12);
    k.unitCylinder = shapes::cylinder(r, 1.0f, 1.0f, 20);
    {
        MaterialDesc m;
        m.baseColor = {0.06f, 0.065f, 0.08f, 1};
        m.metallic = 0.8f;
        m.roughness = 0.45f;
        k.metal = r.createMaterial(m);
        m.baseColor = {0.03f, 0.03f, 0.035f, 1};
        m.roughness = 0.6f;
        k.trim = r.createMaterial(m);
        m.baseColor = {0.01f, 0.012f, 0.02f, 1};
        m.metallic = 1.0f;
        m.roughness = 0.05f;
        k.glass = r.createMaterial(m);
    }
    for (int v = 0; v < 4; ++v) {
        k.facades[v] = textures::facade(r, v, 100u + static_cast<unsigned>(v) * 17u);
        MaterialDesc m;
        m.baseColor = {1, 1, 1, 1};
        m.metallic = 0.35f;
        m.roughness = 0.32f;
        m.baseColorMap = k.facades[v].color;
        m.emissiveMap = k.facades[v].emissive;
        m.emissive = {v == 3 ? 2.6f : 1.8f, v == 3 ? 2.6f : 1.8f, v == 3 ? 2.6f : 1.8f};
        k.facadeMats[v] = r.createMaterial(m);
        if (v < 3) { // far towers are dimmer, so the street keeps the eye
            m.emissive = {0.7f, 0.7f, 0.7f};
            k.distantMats[v] = r.createMaterial(m);
        }
    }

    // Road, kerbs and pavements.
    const textures::Road asphalt = textures::asphalt(r, 9);
    MaterialDesc road;
    road.baseColorMap = asphalt.color;
    road.metallicRoughnessMap = asphalt.metalRough;
    road.metallic = 0.0f;
    road.roughness = 1.0f;
    road.planarReflection = 1.0f;
    const float length = 260.0f, zMid = -100.0f;
    s.add(shapes::plane(r, 14.0f, length, 1.0f, length / 8.0f), r.createMaterial(road),
          Mat4::translate({0, 0, zMid}) * Mat4::rotate({1, 0, 0}, radians(-90.0f)));
    MaterialDesc paving = road;
    paving.baseColor = {2.2f, 2.2f, 2.4f, 1};
    paving.roughness = 0.9f;
    paving.planarReflection = 0.5f;
    for (int side = -1; side <= 1; side += 2) {
        s.add(shapes::plane(r, 3.0f, length, 0.5f, length / 8.0f), r.createMaterial(paving),
              Mat4::translate({side * 8.5f, 0.2f, zMid}) * Mat4::rotate({1, 0, 0}, radians(-90.0f)));
        k.box({side * 7.0f, 0.1f, zMid}, {0.3f, 0.2f, length}, k.trim);
    }

    // Both sides of the street, packed with towers.
    for (int side = -1; side <= 1; side += 2) {
        float z = 34.0f;
        while (z > -200.0f) {
            const float w = rnd.range(9.0f, 15.0f), d = rnd.range(10.0f, 18.0f);
            building(k, static_cast<float>(side), z, w, d);
            z -= d + rnd.range(0.0f, 1.2f);
        }
    }
    // The rest of the city: more rows of towers behind the street, on one big floor.
    {
        MaterialDesc floor;
        floor.baseColor = {0.02f, 0.02f, 0.025f, 1};
        floor.roughness = 0.5f;
        s.add(shapes::box(r, {900, 0.2f, 900}), r.createMaterial(floor), Mat4::translate({0, -0.12f, -100}));
        for (int side = -1; side <= 1; side += 2)
            for (int row = 0; row < 4; ++row) {
                float z = 60.0f + 40.0f * static_cast<float>(row % 2);
                float x = 30.0f + 30.0f * static_cast<float>(row);
                while (z > -330.0f) {
                    const float w = rnd.range(14.0f, 26.0f), d = rnd.range(14.0f, 26.0f);
                    const float h = rnd.range(50.0f, 140.0f) + 20.0f * static_cast<float>(row);
                    const int v = rnd.index(3);
                    s.add(shapes::boxTiled(r, {w, h, d}, 10.0f), k.distantMats[v],
                          Mat4::translate({static_cast<float>(side) * (x + w * 0.5f), h * 0.5f, z - d * 0.5f}));
                    if (rnd.next() < 0.3f) {
                        const Vec3 colour = neonColor(rnd.index(6));
                        k.box({static_cast<float>(side) * (x + w * 0.5f), h + 0.2f, z - d * 0.5f}, {w * 0.8f, 0.5f, d * 0.8f}, k.glow(colour, 1.2f));
                    }
                    z -= d + rnd.range(2.0f, 8.0f);
                }
            }
    }
    // Towers closing off the far end of the street.
    for (int i = -1; i <= 1; ++i) {
        const float w = 26.0f, h = 70.0f + 25.0f * static_cast<float>(1 - std::abs(i));
        s.add(shapes::boxTiled(r, {w, h, 20.0f}, 9.0f), k.facadeMats[1], Mat4::translate({static_cast<float>(i) * w, h * 0.5f, -226.0f}));
    }
    for (float z = 24.0f; z > -190.0f; z -= 13.0f) streetFurniture(k, z);
    // Traffic: two lanes each way.
    for (int i = 0; i < 26; ++i) {
        const float lane = (i % 4 < 2) ? 2.6f : -2.6f;
        const float x = lane + (i % 2 ? 2.2f : 0.0f) * (lane > 0 ? 1 : -1);
        car(k, x, 18.0f - static_cast<float>(i) * 8.5f + rnd.range(-1.5f, 1.5f), lane > 0 ? -1.0f : 1.0f);
    }
    skybridge(k, -14.0f, 15.0f);
    skybridge(k, -70.0f, 21.0f);
    for (float z : {8.0f, -32.0f, -52.0f, -96.0f}) lanternString(k, z, 9.5f);
    hologram(k, {-3.5f, 10.5f, -26.0f}, 6.0f, 9.0f, 3);
    hologram(k, {4.0f, 13.0f, -48.0f}, 7.0f, 10.0f, 4);

    s.addLight(DirectionalLight{.direction = {0.25f, -1.0f, -0.35f}, .color = {0.45f, 0.5f, 1.0f},
                                .intensity = 0.3f, .castShadows = true});
    s.planarReflection = true;
    s.reflectionHeight = 0.0f;
    s.setEnvironment(r.loadHDR(c.assets + "sky.hdr"));
    s.environmentIntensity = 0.14f;
    s.fogColor = {0.07f, 0.04f, 0.13f};
    s.fogDensity = 0.021f;
    s.fogHeightFalloff = 0.035f;
    r.settings().autoExposure = false;
    r.settings().exposure = 1.15f;
    r.settings().bloomStrength = 0.22f;
    r.settings().shadowDistance = 120;
    c.camera.farPlane = 500;
    const bool high = !c.args.empty() && c.args.front() == "balcony";
    c.camera.position = high ? Vec3{-2.5f, 8.5f, 8.0f} : Vec3{1.4f, 1.8f, 32.0f};
    c.camera.target = high ? Vec3{4.0f, 7.0f, -60.0f} : Vec3{0.0f, 9.0f, -70.0f};
    c.camera.fovY = radians(high ? 64.0f : 66.0f);
    return true;
}

} // namespace

int main(int argc, char** argv) {
    app::Demo demo;
    demo.title = "City";
    demo.setup = build;
    return app::run(argc, argv, demo);
}
