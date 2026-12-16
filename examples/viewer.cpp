// Model viewer: viewer [model.gltf | model.glb | model.obj]
// Drag to orbit, right-drag to pan, scroll to zoom.
#include <algorithm>

#include "app.h"

int main(int argc, char** argv) {
    app::Demo demo;
    demo.title = "Model viewer";
    demo.setup = [](app::Context& c) {
        const std::string path = c.args.empty() ? c.assets + "lantern.glb" : c.args.front();
        const pyre::MeshHandle mesh = c.renderer.loadMesh(path);
        if (!mesh.valid()) return false;
        c.scene.add(mesh);
        const pyre::Bounds b = c.renderer.meshBounds(mesh);
        const float r = std::max(b.radius(), 0.001f);
        c.camera.target = b.center();
        c.camera.position = b.center() + pyre::normalize({0.55f, 0.3f, 1.0f}) * (r * 2.7f);
        c.camera.nearPlane = r * 0.02f;
        c.camera.farPlane = r * 40.0f;
        c.scene.addLight(pyre::DirectionalLight{
            .direction = {-0.4f, -1.0f, -0.6f}, .intensity = 3.0f, .castShadows = true});
        c.scene.setEnvironment(c.renderer.loadHDR(c.assets + "sky.hdr"));
        return true;
    };
    return app::run(argc, argv, demo);
}
