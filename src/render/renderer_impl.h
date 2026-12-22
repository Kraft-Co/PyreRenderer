#pragma once
#include <chrono>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <pyre/renderer.h>

#include "asset/model.h"
#include "gfx/gfx.h"
#include "render/cluster.h"

namespace pyre {

struct GpuPrimitive {
    gfx::Buffer vertices, indices;
    gfx::VertexArray vao;
    std::uint32_t indexCount = 0;
    std::uint32_t material = 0; // material handle id, 0 = default
    Bounds bounds;
};

struct MeshResource {
    std::vector<GpuPrimitive> primitives;
    std::vector<std::uint32_t> materials; // handles created by loadMesh
    std::vector<std::uint32_t> textures;
    Bounds bounds;
};

struct Environment {
    gfx::Texture sky, irradiance, prefiltered;
};

constexpr int kCascades = 4;
constexpr int kMaxShadowLayers = 24;

struct ShadowRef {
    int layer = -1;
    float texelAngle = 0; // world size of a shadow texel per unit of distance
};

/// What the shadow passes produced, for the shading pass.
struct ShadowData {
    int sunIndex = -1;
    Mat4 cascade[kCascades];
    float split[kCascades] = {};
    float texel[kCascades] = {};
    std::vector<Mat4> matrices; // local lights
    std::map<std::size_t, ShadowRef> spot, point;
};

struct DrawItem {
    const GpuPrimitive* primitive;
    const MaterialDesc* material;
    Mat4 model;
    Bounds bounds; // world space
    float distance;
};

/// Slots are never reused, so an old handle finds nothing.
template <class T> struct Pool {
    std::vector<std::unique_ptr<T>> items;
    std::uint32_t add(T value) {
        items.push_back(std::make_unique<T>(std::move(value)));
        return static_cast<std::uint32_t>(items.size());
    }
    T* get(std::uint32_t id) const { return id && id <= items.size() ? items[id - 1].get() : nullptr; }
    void remove(std::uint32_t id) {
        if (id && id <= items.size()) items[id - 1].reset();
    }
};

/// Opaque items that share a mesh part, material values and winding: one instanced draw.
struct Batch {
    const GpuPrimitive* primitive;
    const MaterialDesc* material;
    bool mirrored;
    std::size_t begin, end; // range in `opaque`
    std::size_t first = 0;  // first matrix in the instance buffer
    std::uint32_t visible = 0;
};

struct Renderer::Impl {
    bool ok = false;
    int width = 0, height = 0;
    gfx::Caps caps;
    FrameStats stats;
    gfx::Timer timer;

    Pool<MeshResource> meshes;
    Pool<MaterialDesc> materials;
    Pool<gfx::Texture> textures;
    MaterialDesc defaultMaterial;
    gfx::Texture white, flatNormal, pink;
    gfx::Texture lightData;
    std::vector<float> lightTexels;
    int lightCount = 0;
    std::vector<ViewLight> viewLights;
    Clusters clusters;
    gfx::Texture clusterRanges, clusterIndices;

    Pool<Environment> environments;
    gfx::Program equirectProgram, irradianceProgram, prefilterProgram, lutProgram, skyProgram;
    gfx::Texture brdfLut, blackCube;

    RenderSettings settings;
    gfx::Program shadowProgram;
    gfx::Framebuffer shadowFbo;
    gfx::Texture sunShadow, localShadow, emptyShadow;
    ShadowData shadows;

    gfx::VertexArray emptyVao;
    gfx::Program sceneProgram;

    // Ambient occlusion and planar reflection
    gfx::Program ssaoProgram, aoBlurProgram;
    gfx::Texture aoRaw, aoBlurred;
    gfx::Framebuffer reflectFbo;
    gfx::Texture reflectColor, reflectDepth;
    bool haveReflection = false;

    // Post processing
    gfx::Program luminanceProgram, adaptProgram, downsampleProgram, upsampleProgram, tonemapProgram, fxaaProgram;
    gfx::Framebuffer postFbo;
    gfx::Texture luminance, adapted[2], ldr;
    std::vector<gfx::Texture> bloom;
    int adaptedIndex = 0;
    bool exposureReset = true;
    std::chrono::steady_clock::time_point lastFrame{};

    // HDR scene target
    gfx::Framebuffer sceneFbo;
    gfx::Texture sceneColor, sceneDepth;

    // Text overlay
    gfx::Program textProgram;
    gfx::Buffer textVertices, textIndices;
    gfx::VertexArray textVao;

    std::vector<DrawItem> opaque, blended;
    std::vector<Batch> batches;
    std::vector<Mat4> instanceData;
    gfx::Buffer instances;

    gfx::Program buildProgram(const char* name, const char* vs, const char* fs, const std::string& defines = {});
    bool createPrograms();
    bool ensureTargets();
    void releaseTargets();
    MeshHandle upload(const asset::Model& model);
    GpuPrimitive uploadPrimitive(const asset::Primitive& p);
    void destroyMesh(std::uint32_t id);
    void createFallbackTextures();
    gfx::Texture uploadImage(const std::uint8_t* rgba, int width, int height, ColorSpace space,
                             const asset::TextureRef& sampler);
    std::uint32_t loadModelTexture(const asset::Model& model, const asset::TextureRef& ref, ColorSpace space);
    void bindMaterial(const MaterialDesc& mat);
    void uploadLights(const Scene& scene);
    void assignLights(const Mat4& view, const Camera& camera, float aspect);
    void depthPrepass(const Mat4& viewProj);
    void collectDraws(const Scene& scene, const Camera& camera);
    void cullBatches(const Frustum& frustum);
    void drawBatch(const Batch& batch);
    void drawView(const Scene& scene, const Camera& camera, const Mat4& view, const Mat4& proj, bool reflection);
    void renderReflection(const Scene& scene, const Camera& camera, float aspect);
    void ssaoPass(const Camera& camera, float aspect);
    void renderFrame(const Scene& scene, const Camera& camera, const gfx::Framebuffer* target,
                     std::uint32_t external);
    void drawItems(const std::vector<DrawItem>& items, const Frustum& frustum, bool blendedPass);
    void createTextResources();
    void drawText(int x, int y, const std::string& text, int pixelSize);
    void release();
    bool createPostResources();
    void createPostTargets();
    void releasePostTargets();
    void releasePost();
    void postProcess(float seconds, const gfx::Framebuffer* finalTarget, std::uint32_t external);
    bool createShadowResources();
    void releaseShadows();
    void renderShadows(const Scene& scene, const Camera& camera, float aspect);
    void drawShadowView(const gfx::Texture& target, int layer, const Mat4& viewProj);
    bool createEnvironmentPrograms();
    void createBrdfLut();
    std::uint32_t createEnvironment(int width, int height, const float* rgba);
    void destroyEnvironment(std::uint32_t id);
    void drawSky(const Environment& env, const Mat4& view, const Mat4& proj, float intensity);
};

} // namespace pyre
