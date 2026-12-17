#pragma once
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include <pyre/math.h>
#include <pyre/scene.h>
#include <pyre/types.h>

namespace pyre {

struct RendererDesc {
    int width = 1280;
    int height = 720;
    LogFn log = nullptr; // defaults to stderr
    void* logUser = nullptr;
    ProcLoader getProcAddress = nullptr; // defaults to the built-in loader
};

/// Quality settings. Change them at any time through Renderer::settings().
struct RenderSettings {
    bool shadows = true;
    int shadowMapSize = 2048;      // per sun cascade
    int localShadowMapSize = 1024; // per spot light or point light face
    float shadowDistance = 60.0f;  // how far from the camera the sun casts shadows
    float exposure = 1.0f;         // multiplies the automatic exposure
    bool autoExposure = true;
    float adaptationSpeed = 2.0f;
    float bloomStrength = 0.05f;   // 0 turns bloom off
    bool fxaa = true;
    bool ambientOcclusion = true;  // darkens creases and contact points
    float aoRadius = 0.6f;         // world units
    float aoIntensity = 1.0f;
};

/// Numbers about the last frame.
struct FrameStats {
    float cpuMs = 0; // time spent inside render()
    float gpuMs = 0; // 0 where the GPU cannot be timed (web)
    int drawCalls = 0;
    int triangles = 0;
};

/// Draws with the OpenGL context that is current on the calling thread.
/// Create it after the context, use it and destroy it with that context current.
/// Errors are reported through the log callback; failed loads return an invalid handle.
class Renderer {
public:
    explicit Renderer(const RendererDesc& desc = {});
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    /// False if the context cannot be used. Every other call is then a no-op.
    bool ok() const;
    /// Sizes of zero are allowed (a minimised window); nothing is drawn until resized.
    void resize(int width, int height);

    /// Loads glTF 2.0 (.gltf, .glb) or OBJ, with its materials and textures.
    MeshHandle loadMesh(const std::string& utf8Path);
    /// Indices are a triangle list.
    MeshHandle createMesh(std::span<const Vertex> vertices, std::span<const std::uint32_t> indices);
    Bounds meshBounds(MeshHandle mesh) const;

    /// Loads a PNG or JPEG file. A file that cannot be read gives a pink placeholder.
    TextureHandle loadTexture(const std::string& utf8Path, ColorSpace space = ColorSpace::SRGB);
    /// `rgba` holds width * height pixels, top row first.
    TextureHandle createTexture(int width, int height, const std::uint8_t* rgba,
                                ColorSpace space = ColorSpace::SRGB);
    /// Loads a Radiance .hdr environment map and prepares it for lighting.
    EnvironmentHandle loadHDR(const std::string& utf8Path);
    /// `rgba` is an equirectangular image of linear floats, top row first.
    EnvironmentHandle createEnvironment(int width, int height, const float* rgba);
    MaterialHandle createMaterial(const MaterialDesc& desc);
    void updateMaterial(MaterialHandle material, const MaterialDesc& desc);

    void destroy(MeshHandle mesh);
    void destroy(MaterialHandle material);
    void destroy(TextureHandle texture);
    void destroy(EnvironmentHandle environment);

    /// Draws into the framebuffer that is bound when called. Changes OpenGL state.
    void render(const Scene& scene, const Camera& camera);
    /// Renders offscreen and returns width * height RGBA8 pixels, top row first.
    bool renderToImage(const Scene& scene, const Camera& camera, std::vector<std::uint8_t>& rgba);

    void clear(float r, float g, float b);
    /// Draws text over the current framebuffer (digits, letters and simple punctuation).
    void drawText(int x, int y, const std::string& text, int pixelSize = 2);
    /// Writes the current framebuffer to a PNG.
    bool saveScreenshot(const std::string& utf8Path);

    const FrameStats& stats() const;
    RenderSettings& settings();

private:
    struct Impl;
    std::unique_ptr<Impl> m;
};

} // namespace pyre
