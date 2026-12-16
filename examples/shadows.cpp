// Sun, spot and point light shadows.
#include <cmath>

#include "app.h"
#include "shapes.h"

int main(int argc, char** argv) {
    app::Demo demo;
    demo.title = "Shadows";
    static pyre::MeshHandle knot;
    demo.setup = [](app::Context& c) {
        pyre::MaterialDesc ground;
        ground.baseColor = {0.55f, 0.55f, 0.58f, 1};
        ground.roughness = 0.8f;
        c.scene.add(shapes::box(c.renderer, {12, 0.2f, 12}), c.renderer.createMaterial(ground),
                    pyre::Mat4::translate({0, -0.2f, 0}));
        knot = c.renderer.loadMesh(c.assets + "knot.obj");
        const pyre::MeshHandle lantern = c.renderer.loadMesh(c.assets + "lantern.glb");
        if (!knot.valid() || !lantern.valid()) return false;
        c.scene.add(knot, pyre::Mat4::translate({-2.4f, 1.1f, 0}));
        c.scene.add(lantern, pyre::Mat4::translate({2.2f, 0, -0.5f}));
        pyre::MaterialDesc white;
        white.roughness = 0.35f;
        c.scene.add(shapes::sphere(c.renderer, 0.6f, 48, 24), c.renderer.createMaterial(white),
                    pyre::Mat4::translate({0.2f, 0.6f, 1.8f}));
        c.scene.addLight(pyre::DirectionalLight{.direction = {-0.5f, -0.8f, -0.35f}, .color = {1.0f, 0.93f, 0.82f},
                                                .intensity = 2.5f, .castShadows = true});
        c.scene.addLight(pyre::SpotLight{.position = {0.5f, 4, 4}, .direction = {-0.05f, -0.75f, -0.5f},
                                         .color = {0.35f, 0.55f, 1.0f}, .intensity = 60, .range = 14,
                                         .castShadows = true});
        c.scene.addLight(pyre::PointLight{.position = {2.2f, 1.2f, -0.5f}, .color = {1.0f, 0.5f, 0.18f},
                                          .intensity = 9, .range = 8, .castShadows = true});
        c.scene.ambient = {0.06f, 0.07f, 0.09f};
        c.scene.background = {0.015f, 0.02f, 0.035f};
        c.camera.position = {1.5f, 4.2f, 8.5f};
        c.camera.target = {0, 0.6f, 0};
        return true;
    };
    return app::run(argc, argv, demo);
}
