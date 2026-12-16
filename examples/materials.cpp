// A grid of spheres: metallic increases upwards, roughness to the right.
#include <cmath>
#include <vector>

#include "app.h"
#include "shapes.h"

int main(int argc, char** argv) {
    app::Demo demo;
    demo.title = "Material grid";
    demo.setup = [](app::Context& c) {
        const pyre::MeshHandle sphere = shapes::sphere(c.renderer, 0.45f, 64, 32);
        for (int row = 0; row < 5; ++row)
            for (int col = 0; col < 7; ++col) {
                pyre::MaterialDesc m;
                m.baseColor = {0.95f, 0.64f, 0.33f, 1.0f};
                if (row == 0) m.baseColor = {0.55f, 0.05f, 0.05f, 1.0f};
                m.metallic = static_cast<float>(row) / 4.0f;
                m.roughness = 0.05f + 0.95f * static_cast<float>(col) / 6.0f;
                c.scene.add(sphere, c.renderer.createMaterial(m),
                            pyre::Mat4::translate({static_cast<float>(col - 3) * 1.1f,
                                                   static_cast<float>(row - 2) * 1.1f, 0}));
            }
        c.scene.addLight(pyre::DirectionalLight{.direction = {-0.3f, -0.6f, -0.75f}, .intensity = 3.0f});
        c.scene.addLight(pyre::PointLight{.position = {-4, 2, 3}, .color = {0.4f, 0.6f, 1.0f}, .intensity = 25,
                                          .range = 14});
        c.scene.addLight(pyre::PointLight{.position = {4, -2, 3}, .color = {1.0f, 0.5f, 0.3f}, .intensity = 25,
                                          .range = 14});
        c.scene.setEnvironment(c.renderer.loadHDR(c.assets + "sky.hdr"));
        c.camera.position = {0, 0, 9.5f};
        return true;
    };
    return app::run(argc, argv, demo);
}
