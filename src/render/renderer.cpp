#include "render/renderer_impl.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <functional>
#include <tuple>
#include <map>

#include "core/file.h"
#include "core/log.h"
#include "image/image.h"
#include "image/png_write.h"
#include "render/scene_shader.h"
#include "render/shaders.h"

namespace pyre {

gfx::Program Renderer::Impl::buildProgram(const char* name, const char* vs, const char* fs,
                                          const std::string& defines) {
    std::string log;
    gfx::Program p = gfx::createProgram(vs, fs, defines, log);
    if (!p.id) detail::logError(std::string("shader '") + name + "' failed:\n" + log);
    return p;
}

bool Renderer::Impl::createPrograms() {
    sceneProgram = buildProgram("scene", shaders::kSceneVS, shaders::kSceneFS);
    textProgram = buildProgram("text", shaders::kTextVS, shaders::kTextFS);
    return sceneProgram.id && textProgram.id && createEnvironmentPrograms() && createShadowResources() &&
           createPostResources();
}

void Renderer::Impl::releaseTargets() {
    gfx::destroy(sceneFbo);
    gfx::destroy(sceneColor);
    gfx::destroy(sceneDepth);
    releasePostTargets();
}

bool Renderer::Impl::ensureTargets() {
    if (sceneColor.id && sceneColor.width == width && sceneColor.height == height) return true;
    releaseTargets();
    gfx::TextureDesc d;
    d.width = width;
    d.height = height;
    d.format = gfx::Format::RGBA16F;
    sceneColor = gfx::createTexture(d);
    d.format = gfx::Format::Depth24;
    d.filter = gfx::Filter::Nearest;
    sceneDepth = gfx::createTexture(d);
    sceneFbo = gfx::createFramebuffer();
    gfx::attachColor(sceneFbo, sceneColor);
    gfx::attachDepth(sceneFbo, sceneDepth);
    if (!gfx::isComplete(sceneFbo)) {
        detail::logError("cannot create the HDR render target");
        releaseTargets();
        return false;
    }
    createPostTargets();
    return true;
}

GpuPrimitive Renderer::Impl::uploadPrimitive(const asset::Primitive& p) {
    GpuPrimitive g;
    g.vertices = gfx::createBuffer(gfx::BufferKind::Vertex, p.vertices.size() * sizeof(Vertex), p.vertices.data());
    g.indices = gfx::createBuffer(gfx::BufferKind::Index, p.indices.size() * sizeof(std::uint32_t), p.indices.data());
    g.vao = gfx::createVertexArray(g.vertices, &g.indices, sizeof(Vertex),
                                   {{0, 3, offsetof(Vertex, position)},
                                    {1, 3, offsetof(Vertex, normal)},
                                    {2, 4, offsetof(Vertex, tangent)},
                                    {3, 2, offsetof(Vertex, uv)},
                                    {4, 4, offsetof(Vertex, color)}});
    g.indexCount = static_cast<std::uint32_t>(p.indices.size());
    for (const Vertex& v : p.vertices) g.bounds.add(v.position);
    return g;
}

void Renderer::Impl::createFallbackTextures() {
    const asset::TextureRef sampler;
    const std::uint8_t w[4] = {255, 255, 255, 255}, n[4] = {128, 128, 255, 255};
    white = uploadImage(w, 1, 1, ColorSpace::Linear, sampler);
    flatNormal = uploadImage(n, 1, 1, ColorSpace::Linear, sampler);
    const std::uint8_t p[4] = {255, 0, 220, 255};
    pink = uploadImage(p, 1, 1, ColorSpace::SRGB, sampler);
}

gfx::Texture Renderer::Impl::uploadImage(const std::uint8_t* rgba, int w, int h, ColorSpace space,
                                         const asset::TextureRef& sampler) {
    gfx::TextureDesc d;
    d.width = w;
    d.height = h;
    d.format = space == ColorSpace::SRGB ? gfx::Format::SRGB8A8 : gfx::Format::RGBA8;
    d.mips = sampler.nearest ? 1 : 0;
    d.filter = sampler.nearest ? gfx::Filter::Nearest : gfx::Filter::Trilinear;
    const auto wrap = [](bool repeat, bool mirror) {
        return mirror ? gfx::Wrap::Mirror : repeat ? gfx::Wrap::Repeat : gfx::Wrap::Clamp;
    };
    d.wrapS = wrap(sampler.repeatS, sampler.mirrorS);
    d.wrapT = wrap(sampler.repeatT, sampler.mirrorT);
    d.anisotropy = 8.0f;
    gfx::Texture t = gfx::createTexture(d, rgba);
    if (t.mips > 1) gfx::generateMips(t);
    return t;
}

std::uint32_t Renderer::Impl::loadModelTexture(const asset::Model& model, const asset::TextureRef& ref,
                                               ColorSpace space) {
    if (!ref.valid() || static_cast<std::size_t>(ref.image) >= model.images.size()) return 0;
    const asset::ImageSource& source = model.images[static_cast<std::size_t>(ref.image)];
    std::vector<std::uint8_t> file;
    std::string error;
    image::Image img;
    bool loadedOk = !source.path.empty() ? detail::readFile(source.path, file, error, std::size_t{256} << 20) : true;
    const std::vector<std::uint8_t>& bytes = source.path.empty() ? source.bytes : file;
    loadedOk = loadedOk && image::decodeImage(bytes, img, error);
    if (!loadedOk) {
        detail::logWarn(source.name + ": " + error);
        // Colour maps get the pink placeholder, data maps a neutral value.
        if (space != ColorSpace::SRGB) return 0;
        std::uint8_t checker[8 * 8 * 4];
        for (int i = 0; i < 64; ++i) {
            const bool on = ((i % 8) / 2 + (i / 8) / 2) % 2 == 0;
            const std::uint8_t pixel[4] = {255, static_cast<std::uint8_t>(on ? 0 : 120),
                                           static_cast<std::uint8_t>(on ? 220 : 200), 255};
            std::copy(pixel, pixel + 4, checker + i * 4);
        }
        return textures.add(uploadImage(checker, 8, 8, space, ref));
    }
    if (img.width > caps.maxTextureSize || img.height > caps.maxTextureSize) {
        detail::logWarn(source.name + ": larger than the GPU supports");
        return 0;
    }
    return textures.add(uploadImage(img.rgba.data(), img.width, img.height, space, ref));
}

MeshHandle Renderer::Impl::upload(const asset::Model& model) {
    MeshResource mesh;
    std::map<std::pair<int, int>, std::uint32_t> loaded; // image and colour space
    const auto map = [&](const asset::TextureRef& ref, ColorSpace space) {
        if (!ref.valid()) return TextureHandle{};
        const auto key = std::make_pair(ref.image, static_cast<int>(space));
        auto it = loaded.find(key);
        if (it == loaded.end()) {
            it = loaded.emplace(key, loadModelTexture(model, ref, space)).first;
            if (it->second) mesh.textures.push_back(it->second);
        }
        return TextureHandle{it->second};
    };
    for (const asset::Material& mat : model.materials) {
        MaterialDesc d = mat.desc;
        d.baseColorMap = map(mat.baseColor, ColorSpace::SRGB);
        d.metallicRoughnessMap = map(mat.metallicRoughness, ColorSpace::Linear);
        d.normalMap = map(mat.normal, ColorSpace::Linear);
        d.occlusionMap = map(mat.occlusion, ColorSpace::Linear);
        d.emissiveMap = map(mat.emissive, ColorSpace::SRGB);
        mesh.materials.push_back(materials.add(d));
    }
    for (const asset::Primitive& p : model.primitives) {
        GpuPrimitive g = uploadPrimitive(p);
        if (p.material >= 0) g.material = mesh.materials[static_cast<std::size_t>(p.material)];
        mesh.bounds.add(g.bounds);
        mesh.primitives.push_back(g);
    }
    return {meshes.add(std::move(mesh))};
}

void Renderer::Impl::destroyMesh(std::uint32_t id) {
    MeshResource* mesh = meshes.get(id);
    if (!mesh) return;
    for (GpuPrimitive& p : mesh->primitives) {
        gfx::destroy(p.vao);
        gfx::destroy(p.vertices);
        gfx::destroy(p.indices);
    }
    for (const std::uint32_t id_ : mesh->materials) materials.remove(id_);
    for (const std::uint32_t t : mesh->textures) {
        if (gfx::Texture* tex = textures.get(t)) gfx::destroy(*tex);
        textures.remove(t);
    }
    meshes.remove(id);
}

namespace {
bool isMirrored(const Mat4& m) { return dot(cross(m[0].xyz(), m[1].xyz()), m[2].xyz()) < 0.0f; }

// Everything bindMaterial reads, so materials with equal values can share a draw.
auto materialKey(const MaterialDesc& m) {
    return std::make_tuple(m.baseColor.x, m.baseColor.y, m.baseColor.z, m.baseColor.w, m.metallic, m.roughness,
                           m.emissive.x, m.emissive.y, m.emissive.z, m.normalScale, m.occlusionStrength,
                           m.baseColorMap.id, m.metallicRoughnessMap.id, m.normalMap.id, m.occlusionMap.id,
                           m.emissiveMap.id, m.alphaMode, m.alphaCutoff, m.doubleSided, m.planarReflection);
}
} // namespace

void Renderer::Impl::cullBatches(const Frustum& frustum) {
    instanceData.clear();
    for (Batch& b : batches) {
        b.first = instanceData.size();
        for (std::size_t i = b.begin; i < b.end; ++i)
            if (frustum.intersects(opaque[i].bounds)) instanceData.push_back(opaque[i].model);
        b.visible = static_cast<std::uint32_t>(instanceData.size() - b.first);
    }
    if (!instanceData.empty())
        gfx::streamBuffer(instances, instanceData.data(), instanceData.size() * sizeof(Mat4));
}

void Renderer::Impl::drawBatch(const Batch& b) {
    gfx::drawInstanced(b.primitive->vao, b.primitive->indexCount, instances, b.first, b.visible);
    ++stats.drawCalls;
}

void Renderer::Impl::collectDraws(const Scene& scene, const Camera& camera) {
    opaque.clear();
    blended.clear();
    for (const Scene::Instance& instance : scene.instances) {
        const MeshResource* mesh = meshes.get(instance.mesh.id);
        if (!mesh) continue;
        const MaterialDesc* replacement = materials.get(instance.material.id);
        for (const GpuPrimitive& p : mesh->primitives) {
            const MaterialDesc* mat = replacement ? replacement : materials.get(p.material);
            if (!mat) mat = &defaultMaterial;
            DrawItem item{&p, mat, instance.transform, p.bounds.transformed(instance.transform), 0};
            item.distance = length(item.bounds.center() - camera.position);
            (mat->alphaMode == AlphaMode::Blend ? blended : opaque).push_back(item);
        }
    }
    const auto order = [](const DrawItem& a, const DrawItem& b) {
        if (a.primitive != b.primitive) return std::less<const GpuPrimitive*>()(a.primitive, b.primitive);
        const bool ma = isMirrored(a.model), mb = isMirrored(b.model);
        if (ma != mb) return mb;
        return a.material != b.material && materialKey(*a.material) < materialKey(*b.material);
    };
    std::sort(opaque.begin(), opaque.end(), order);
    batches.clear();
    for (std::size_t i = 0; i < opaque.size(); ++i) {
        if (!batches.empty() && !order(opaque[batches.back().begin], opaque[i])) {
            batches.back().end = i + 1;
            continue;
        }
        batches.push_back({opaque[i].primitive, opaque[i].material, isMirrored(opaque[i].model), i, i + 1});
    }
    std::sort(blended.begin(), blended.end(),
              [](const DrawItem& a, const DrawItem& b) { return a.distance > b.distance; });
}

void Renderer::Impl::bindMaterial(const MaterialDesc& mat) {
    const auto bind = [this](int unit, TextureHandle handle, const gfx::Texture& fallback) {
        const gfx::Texture* t = textures.get(handle.id);
        // Stale handle: show pink.
        gfx::bindTexture(unit, t ? *t : handle.valid() ? pink : fallback);
    };
    bind(0, mat.baseColorMap, white);
    bind(1, mat.metallicRoughnessMap, white);
    bind(2, mat.normalMap, flatNormal);
    bind(3, mat.occlusionMap, white);
    bind(4, mat.emissiveMap, white);
    gfx::setVec4(sceneProgram, "uBaseColor", &mat.baseColor.x);
    const float values[4] = {mat.metallic, mat.roughness, mat.normalScale, mat.occlusionStrength};
    gfx::setVec4(sceneProgram, "uMaterial", values);
    gfx::setVec3(sceneProgram, "uEmissive", &mat.emissive.x);
    gfx::setFloat(sceneProgram, "uAlphaCutoff", mat.alphaMode == AlphaMode::Mask ? mat.alphaCutoff : -1.0f);
    gfx::setInt(sceneProgram, "uHasNormalMap", textures.get(mat.normalMap.id) ? 1 : 0);
    gfx::setFloat(sceneProgram, "uReflectivity", std::clamp(mat.planarReflection, 0.0f, 1.0f));
}

void Renderer::Impl::uploadLights(const Scene& scene) {
    constexpr std::size_t kPerRow = 256, kRows = 8, kFloats = 16;
    lightTexels.clear();
    const auto add = [this](Vec3 position, float range, Vec3 color, bool spot, Vec3 direction, float cosOuter,
                            float coneScale, ShadowRef shadow) {
        if (lightTexels.size() >= kPerRow * kRows * kFloats) return;
        if (!std::isfinite(position.x + position.y + position.z + range)) return;
        lightTexels.insert(lightTexels.end(), {position.x, position.y, position.z, range, color.x, color.y, color.z,
                                               spot ? 1.0f : 0.0f, direction.x, direction.y, direction.z,
                                               static_cast<float>(shadow.layer), cosOuter, coneScale,
                                               shadow.texelAngle, 0});
    };
    const auto shadowOf = [](const std::map<std::size_t, ShadowRef>& refs, std::size_t i) {
        const auto it = refs.find(i);
        return it == refs.end() ? ShadowRef{} : it->second;
    };
    for (std::size_t i = 0; i < scene.pointLights.size(); ++i) {
        const PointLight& l = scene.pointLights[i];
        if (l.range > 0)
            add(l.position, l.range, l.color * l.intensity, false, {0, -1, 0}, 0, 0, shadowOf(shadows.point, i));
    }
    for (std::size_t i = 0; i < scene.spotLights.size(); ++i) {
        const SpotLight& l = scene.spotLights[i];
        if (l.range <= 0) continue;
        const float outer = std::clamp(l.outerAngle, 0.01f, radians(89.0f));
        const float inner = std::clamp(l.innerAngle, 0.0f, outer - 0.005f);
        add(l.position, l.range, l.color * l.intensity, true, normalize(l.direction, {0, -1, 0}), std::cos(outer),
            1.0f / std::max(std::cos(inner) - std::cos(outer), 1e-4f), shadowOf(shadows.spot, i));
    }
    lightCount = static_cast<int>(lightTexels.size() / kFloats);
    if (!lightData.id) {
        gfx::TextureDesc d;
        d.width = static_cast<int>(kPerRow * 4);
        d.height = static_cast<int>(kRows);
        d.format = gfx::Format::RGBA32F;
        d.filter = gfx::Filter::Nearest;
        lightData = gfx::createTexture(d);
    }
    if (!lightCount) return;
    const std::size_t rows = (static_cast<std::size_t>(lightCount) + kPerRow - 1) / kPerRow;
    lightTexels.resize(rows * kPerRow * kFloats, 0.0f);
    gfx::updateTexture(lightData, 0, 0, static_cast<int>(kPerRow * 4), static_cast<int>(rows), lightTexels.data());
}

void Renderer::Impl::assignLights(const Mat4& view, const Camera& camera, float aspect) {
    viewLights.clear();
    for (int i = 0; i < lightCount; ++i) {
        const float* t = &lightTexels[static_cast<std::size_t>(i) * 16];
        viewLights.push_back({transformPoint(view, {t[0], t[1], t[2]}), t[3]});
    }
    const float tanY = std::tan(camera.fovY * 0.5f);
    buildClusters(viewLights, camera.nearPlane, camera.farPlane, tanY * aspect, tanY, clusters);
    if (!clusterRanges.id) {
        gfx::TextureDesc d;
        d.filter = gfx::Filter::Nearest;
        d.format = gfx::Format::RG32UI;
        d.width = kClusterX * kClusterY;
        d.height = kClusterZ;
        clusterRanges = gfx::createTexture(d);
        d.format = gfx::Format::R32UI;
        d.width = 1024;
        d.height = static_cast<int>(kMaxClusterIndices / 1024);
        clusterIndices = gfx::createTexture(d);
    }
    gfx::updateTexture(clusterRanges, 0, 0, kClusterX * kClusterY, kClusterZ, clusters.ranges.data());
    if (clusters.indices.empty()) return;
    const std::size_t rows = (clusters.indices.size() + 1023) / 1024;
    clusters.indices.resize(rows * 1024, 0);
    gfx::updateTexture(clusterIndices, 0, 0, 1024, static_cast<int>(rows), clusters.indices.data());
}

// Depth only, so the shading pass runs once per pixel.
void Renderer::Impl::depthPrepass(const Mat4& viewProj) {
    gfx::useProgram(shadowProgram);
    gfx::setInt(shadowProgram, "uBaseColorMap", 0);
    // Uploads leave random textures on unit 0, and WebGL refuses a draw with the wrong sampler type.
    gfx::bindTexture(0, white);
    gfx::setMat4(shadowProgram, "uViewProj", viewProj.data());
    const Frustum frustum(viewProj);
    cullBatches(frustum);
    for (const Batch& batch : batches) {
        const MaterialDesc& mat = *batch.material;
        if (mat.alphaMode == AlphaMode::Mask || !batch.visible) continue;
        gfx::State state;
        state.depth = gfx::DepthTest::Less;
        state.cull = mat.doubleSided ? gfx::Cull::None : batch.mirrored ? gfx::Cull::Front : gfx::Cull::Back;
        gfx::setState(state);
        gfx::setFloat(shadowProgram, "uAlphaCutoff", -1.0f);
        drawBatch(batch);
    }
}

void Renderer::Impl::drawItems(const std::vector<DrawItem>& items, const Frustum& frustum, bool blendedPass) {
    const auto setUp = [&](const MaterialDesc& mat, bool mirrored) {
        gfx::State state;
        state.depth = gfx::DepthTest::LessEqual;
        state.depthWrite = !blendedPass;
        state.blend = blendedPass ? gfx::Blend::Alpha : gfx::Blend::Off;
        state.cull = mat.doubleSided ? gfx::Cull::None : mirrored ? gfx::Cull::Front : gfx::Cull::Back;
        gfx::setState(state);
        bindMaterial(mat);
    };
    if (!blendedPass) {
        cullBatches(frustum);
        for (const Batch& b : batches) {
            if (!b.visible) continue;
            setUp(*b.material, b.mirrored);
            drawBatch(b);
            stats.triangles += static_cast<int>(b.primitive->indexCount / 3 * b.visible);
        }
        return;
    }
    // Blended surfaces keep their back to front order, one copy at a time.
    for (const DrawItem& item : items) {
        if (!frustum.intersects(item.bounds)) continue;
        setUp(*item.material, isMirrored(item.model));
        gfx::streamBuffer(instances, item.model.data(), sizeof(Mat4));
        gfx::drawInstanced(item.primitive->vao, item.primitive->indexCount, instances, 0, 1);
        ++stats.drawCalls;
        stats.triangles += static_cast<int>(item.primitive->indexCount / 3);
    }
}

namespace {
bool finite(Vec3 v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

// Bad camera values would turn into NaNs and bad array indices.
Camera sanitized(Camera c) {
    const Camera fallback;
    if (!finite(c.position) || !finite(c.target) || !finite(c.up)) {
        c.position = fallback.position;
        c.target = fallback.target;
        c.up = fallback.up;
    }
    c.fovY = std::isfinite(c.fovY) ? std::clamp(c.fovY, 0.01f, 3.0f) : fallback.fovY;
    c.nearPlane = std::isfinite(c.nearPlane) ? std::max(c.nearPlane, 1e-4f) : fallback.nearPlane;
    c.farPlane = std::isfinite(c.farPlane) ? std::max(c.farPlane, c.nearPlane * 1.01f) : c.nearPlane * 1000;
    return c;
}
} // namespace

void Renderer::Impl::drawView(const Scene& scene, const Camera& camera, const Mat4& view, const Mat4& proj,
                              bool reflection) {
    const float aspect = static_cast<float>(width) / static_cast<float>(height);
    const Mat4 viewProj = proj * view;
    assignLights(view, camera, aspect);
    const bool useAO = !reflection && settings.ambientOcclusion && aoBlurred.id;
    if (!reflection) {
        depthPrepass(viewProj);
        if (useAO) {
            ssaoPass(camera, aspect);
            gfx::bindFramebuffer(sceneFbo);
            gfx::viewport(0, 0, width, height);
        }
    }

    gfx::useProgram(sceneProgram);
    gfx::setMat4(sceneProgram, "uViewProj", viewProj.data());
    const float fog[4] = {scene.fogColor.x, scene.fogColor.y, scene.fogColor.z,
                          std::isfinite(scene.fogDensity) ? std::max(scene.fogDensity, 0.0f) : 0.0f};
    gfx::setVec4(sceneProgram, "uFog", fog);
    gfx::setFloat(sceneProgram, "uFogFalloff", std::isfinite(scene.fogHeightFalloff) ? scene.fogHeightFalloff : 0.0f);
    gfx::setVec2(sceneProgram, "uScreen", static_cast<float>(reflection ? reflectColor.width : width),
                 static_cast<float>(reflection ? reflectColor.height : height));
    gfx::setVec2(sceneProgram, "uSliceRange", camera.nearPlane,
                 static_cast<float>(kClusterZ) / std::log(camera.farPlane / camera.nearPlane));
    gfx::setInt(sceneProgram, "uClusterRanges", 11);
    gfx::setInt(sceneProgram, "uClusterIndices", 12);
    gfx::bindTexture(11, clusterRanges);
    gfx::bindTexture(12, clusterIndices);
    gfx::setVec3(sceneProgram, "uCameraPos", &camera.position.x);
    float sunDirections[12] = {}, sunColors[12] = {};
    const int sunCount = static_cast<int>(std::min<std::size_t>(scene.directionalLights.size(), 4));
    for (int i = 0; i < sunCount; ++i) {
        const DirectionalLight& sun = scene.directionalLights[static_cast<std::size_t>(i)];
        const Vec3 d = normalize(sun.direction, {0, -1, 0}), c = sun.color * sun.intensity;
        for (int k = 0; k < 3; ++k) {
            sunDirections[i * 3 + k] = d[k];
            sunColors[i * 3 + k] = c[k];
        }
    }
    gfx::setInt(sceneProgram, "uSunCount", sunCount);
    gfx::setVec3(sceneProgram, "uSunDirection", sunDirections, 4);
    gfx::setVec3(sceneProgram, "uSunColor", sunColors, 4);
    gfx::setVec3(sceneProgram, "uAmbient", &scene.ambient.x);
    const char* maps[] = {"uBaseColorMap", "uMetalRoughMap", "uNormalMap", "uOcclusionMap", "uEmissiveMap"};
    for (int i = 0; i < 5; ++i) gfx::setInt(sceneProgram, maps[i], i);
    gfx::setInt(sceneProgram, "uLightData", 5);
    gfx::bindTexture(5, lightData);
    const Environment* env = environments.get(scene.environment.id);
    gfx::setInt(sceneProgram, "uIrradiance", 6);
    gfx::setInt(sceneProgram, "uPrefiltered", 7);
    gfx::setInt(sceneProgram, "uBrdfLut", 8);
    gfx::bindTexture(6, env ? env->irradiance : blackCube);
    gfx::bindTexture(7, env ? env->prefiltered : blackCube);
    gfx::bindTexture(8, brdfLut);
    gfx::setInt(sceneProgram, "uHasEnvironment", env ? 1 : 0);
    const Vec3 forward = normalize(camera.target - camera.position, {0, 0, -1});
    gfx::setVec3(sceneProgram, "uCameraForward", &forward.x);
    gfx::setInt(sceneProgram, "uShadowSun", shadows.sunIndex);
    gfx::setInt(sceneProgram, "uSunShadow", 9);
    gfx::setInt(sceneProgram, "uLocalShadow", 10);
    gfx::bindTexture(9, shadows.sunIndex >= 0 ? sunShadow : emptyShadow);
    gfx::bindTexture(10, shadows.matrices.empty() ? emptyShadow : localShadow);
    if (shadows.sunIndex >= 0) {
        gfx::setMat4(sceneProgram, "uCascadeMatrix", shadows.cascade[0].data(), kCascades);
        gfx::setFloats(sceneProgram, "uCascadeSplit", shadows.split, kCascades);
        gfx::setFloats(sceneProgram, "uCascadeTexel", shadows.texel, kCascades);
    }
    if (!shadows.matrices.empty())
        gfx::setMat4(sceneProgram, "uShadowMatrix", shadows.matrices[0].data(),
                     static_cast<int>(shadows.matrices.size()));
    gfx::setFloat(sceneProgram, "uEnvironmentIntensity", scene.environmentIntensity);
    // The mirror pass must not sample its own target, so it gets a white texture instead.
    const bool mirror = !reflection && haveReflection;
    gfx::setInt(sceneProgram, "uReflection", 13);
    gfx::setInt(sceneProgram, "uAO", 14);
    gfx::bindTexture(13, mirror ? reflectColor : white);
    gfx::bindTexture(14, useAO ? aoBlurred : white);
    gfx::setInt(sceneProgram, "uHasReflection", mirror ? 1 : 0);
    gfx::setInt(sceneProgram, "uClip", reflection ? 1 : 0);
    gfx::setFloat(sceneProgram, "uClipY", scene.reflectionHeight);
    gfx::setFloat(sceneProgram, "uAoDirect", useAO ? 0.45f : 0.0f);

    const Frustum frustum(viewProj);
    drawItems(opaque, frustum, false);
    if (env && scene.drawSky) {
        drawSky(*env, view, proj, scene.environmentIntensity);
        gfx::useProgram(sceneProgram);
    }
    drawItems(blended, frustum, true);
}

void Renderer::Impl::renderReflection(const Scene& scene, const Camera& camera, float aspect) {
    haveReflection = false;
    const float plane = scene.reflectionHeight;
    if (!scene.planarReflection || !std::isfinite(plane) || camera.position.y <= plane + 0.01f) return;
    const int w = std::max(width / 2, 1), h = std::max(height / 2, 1);
    if (!reflectColor.id || reflectColor.width != w || reflectColor.height != h) {
        gfx::destroy(reflectFbo);
        gfx::destroy(reflectColor);
        gfx::destroy(reflectDepth);
        gfx::TextureDesc d;
        d.width = w;
        d.height = h;
        d.format = gfx::Format::RGBA16F;
        d.mips = 0;
        d.filter = gfx::Filter::Trilinear;
        reflectColor = gfx::createTexture(d);
        d.format = gfx::Format::Depth24;
        d.mips = 1;
        d.filter = gfx::Filter::Nearest;
        reflectDepth = gfx::createTexture(d);
        reflectFbo = gfx::createFramebuffer();
        gfx::attachColor(reflectFbo, reflectColor);
        gfx::attachDepth(reflectFbo, reflectDepth);
        if (!gfx::isComplete(reflectFbo)) {
            detail::logError("cannot create the reflection target");
            return;
        }
    }
    // Same camera, flipped through the plane. Its picture is upside down, and the shader flips it back.
    Camera mirrored = camera;
    mirrored.position.y = 2 * plane - camera.position.y;
    mirrored.target.y = 2 * plane - camera.target.y;
    const Mat4 view = Mat4::lookAt(mirrored.position, mirrored.target, mirrored.up);
    const Mat4 proj = Mat4::perspective(mirrored.fovY, aspect, mirrored.nearPlane, mirrored.farPlane);
    gfx::bindFramebuffer(reflectFbo);
    gfx::viewport(0, 0, w, h);
    gfx::setState({});
    gfx::clearColor(scene.background.x, scene.background.y, scene.background.z, 1);
    gfx::clearDepth();
    drawView(scene, mirrored, view, proj, true);
    gfx::generateMips(reflectColor);
    haveReflection = true;
}

void Renderer::Impl::renderFrame(const Scene& scene, const Camera& requested, const gfx::Framebuffer* target,
                                 std::uint32_t external) {
    const Camera camera = sanitized(requested);
    const float aspect = static_cast<float>(width) / static_cast<float>(height);
    const Mat4 view = Mat4::lookAt(camera.position, camera.target, camera.up);
    const Mat4 proj = Mat4::perspective(camera.fovY, aspect, camera.nearPlane, camera.farPlane);
    collectDraws(scene, camera);
    renderShadows(scene, camera, aspect);
    uploadLights(scene); // after the shadows, which assign layers to lights
    renderReflection(scene, camera, aspect);

    gfx::bindFramebuffer(sceneFbo);
    gfx::viewport(0, 0, width, height);
    gfx::setState({});
    gfx::clearColor(scene.background.x, scene.background.y, scene.background.z, 1);
    gfx::clearDepth();
    drawView(scene, camera, view, proj, false);

    const auto now = std::chrono::steady_clock::now();
    const float seconds = std::clamp(std::chrono::duration<float>(now - lastFrame).count(), 0.0f, 0.25f);
    lastFrame = now;
    postProcess(seconds, target, external);
}

void Renderer::Impl::release() {
    for (std::uint32_t i = 1; i <= meshes.items.size(); ++i) destroyMesh(i);
    for (auto& t : textures.items)
        if (t) gfx::destroy(*t);
    releaseTargets();
    for (gfx::Texture* t : {&white, &flatNormal, &pink, &lightData, &clusterRanges, &clusterIndices}) gfx::destroy(*t);
    for (std::uint32_t i = 1; i <= environments.items.size(); ++i) destroyEnvironment(i);
    for (gfx::Texture* t : {&brdfLut, &blackCube}) gfx::destroy(*t);
    for (gfx::Program* p : {&equirectProgram, &irradianceProgram, &prefilterProgram, &lutProgram, &skyProgram})
        gfx::destroy(*p);
    gfx::destroy(sceneProgram);
    releasePost();
    gfx::destroy(textProgram);
    gfx::destroy(textVao);
    gfx::destroy(textVertices);
    gfx::destroy(textIndices);
    gfx::destroy(emptyVao);
    gfx::destroy(instances);
    gfx::destroy(timer);
    releaseShadows();
}

Renderer::Renderer(const RendererDesc& desc) : m(std::make_unique<Impl>()) {
    detail::setLogCallback(desc.log, desc.logUser);
    std::string error;
    if (!gfx::init(desc.getProcAddress, m->caps, error)) {
        detail::logError(error);
        return;
    }
    detail::logInfo("OpenGL " + m->caps.version + " on " + m->caps.renderer);
    if (!m->caps.floatRenderTargets) {
        detail::logError("this context cannot render to floating point textures (EXT_color_buffer_float)");
        return;
    }
    m->emptyVao = gfx::createEmptyVertexArray();
    m->createTextResources();
    m->createFallbackTextures();
    m->ok = m->createPrograms();
    if (m->ok) {
        m->createBrdfLut();
        gfx::TextureDesc cube;
        cube.type = gfx::TextureType::Cube;
        cube.format = gfx::Format::RGBA16F;
        m->blackCube = gfx::createTexture(cube);
        gfx::Framebuffer fbo = gfx::createFramebuffer();
        for (int face = 0; face < 6; ++face) {
            gfx::attachColor(fbo, m->blackCube, 0, face);
            gfx::clearColor(0, 0, 0, 1);
        }
        gfx::destroy(fbo);
    }
    resize(desc.width, desc.height);
}

Renderer::~Renderer() {
    if (!m->caps.version.empty()) m->release();
}

bool Renderer::ok() const { return m->ok; }

void Renderer::resize(int width, int height) {
    const int max = m->caps.maxTextureSize > 0 ? m->caps.maxTextureSize : 16384;
    m->width = std::clamp(width, 0, max);
    m->height = std::clamp(height, 0, max);
}

MeshHandle Renderer::loadMesh(const std::string& path) {
    if (!m->ok) return {};
    try {
        std::string extension = path.substr(std::min(path.size(), path.find_last_of('.') + 1));
        for (char& c : extension) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        asset::Model model;
        std::string error;
        bool loaded = false;
        if (extension == "gltf" || extension == "glb") loaded = asset::loadGLTF(path, model, error);
        else if (extension == "obj") loaded = asset::loadOBJ(path, model, error);
        else error = "unknown mesh format";
        for (const std::string& w : model.warnings) detail::logWarn(path + ": " + w);
        if (!loaded) {
            detail::logError(path + ": " + error);
            return {};
        }
        return m->upload(model);
    } catch (const std::exception& e) {
        detail::logError(path + ": " + e.what());
        return {};
    }
}

MeshHandle Renderer::createMesh(std::span<const Vertex> vertices, std::span<const std::uint32_t> indices) {
    if (!m->ok || vertices.empty() || indices.size() < 3) return {};
    for (const std::uint32_t i : indices)
        if (i >= vertices.size()) {
            detail::logError("createMesh: index out of range");
            return {};
        }
    try {
        asset::Model model;
        model.primitives.push_back({{vertices.begin(), vertices.end()},
                                    {indices.begin(), indices.end() - static_cast<std::ptrdiff_t>(indices.size() % 3)},
                                    -1});
        return m->upload(model);
    } catch (const std::exception& e) {
        detail::logError(std::string("createMesh: ") + e.what());
        return {};
    }
}

Bounds Renderer::meshBounds(MeshHandle mesh) const {
    const MeshResource* r = m->meshes.get(mesh.id);
    return r ? r->bounds : Bounds{};
}

TextureHandle Renderer::createTexture(int width, int height, const std::uint8_t* rgba, ColorSpace space) {
    if (!m->ok || !rgba || width <= 0 || height <= 0 || width > m->caps.maxTextureSize ||
        height > m->caps.maxTextureSize) {
        detail::logError("createTexture: bad arguments");
        return {};
    }
    return {m->textures.add(m->uploadImage(rgba, width, height, space, {}))};
}

TextureHandle Renderer::loadTexture(const std::string& path, ColorSpace space) {
    if (!m->ok) return {};
    try {
        asset::Model model;
        model.images.push_back({path, path, {}});
        asset::TextureRef ref;
        ref.image = 0;
        return {m->loadModelTexture(model, ref, space)};
    } catch (const std::exception& e) {
        detail::logError(path + ": " + e.what());
        return {};
    }
}

void Renderer::destroy(TextureHandle texture) {
    if (gfx::Texture* t = m->textures.get(texture.id)) gfx::destroy(*t);
    m->textures.remove(texture.id);
}

EnvironmentHandle Renderer::createEnvironment(int width, int height, const float* rgba) {
    if (!m->ok || !rgba || width <= 0 || height <= 0 || width > m->caps.maxTextureSize ||
        height > m->caps.maxTextureSize) {
        detail::logError("createEnvironment: bad arguments");
        return {};
    }
    try {
        const std::uint32_t external = gfx::currentFramebuffer();
        const EnvironmentHandle handle{m->createEnvironment(width, height, rgba)};
        gfx::bindExternalFramebuffer(external);
        return handle;
    } catch (const std::exception& e) {
        detail::logError(std::string("createEnvironment: ") + e.what());
        return {};
    }
}

EnvironmentHandle Renderer::loadHDR(const std::string& path) {
    if (!m->ok) return {};
    try {
        std::vector<std::uint8_t> file;
        image::HdrImage img;
        std::string error;
        if (!detail::readFile(path, file, error, std::size_t{512} << 20) || !image::decodeHDR(file, img, error)) {
            detail::logError(path + ": " + error);
            return {};
        }
        return createEnvironment(img.width, img.height, img.rgba.data());
    } catch (const std::exception& e) {
        detail::logError(path + ": " + e.what());
        return {};
    }
}

void Renderer::destroy(EnvironmentHandle environment) {
    if (m->ok) m->destroyEnvironment(environment.id);
}

MaterialHandle Renderer::createMaterial(const MaterialDesc& desc) {
    if (!m->ok) return {};
    return {m->materials.add(desc)};
}

void Renderer::updateMaterial(MaterialHandle material, const MaterialDesc& desc) {
    if (MaterialDesc* d = m->materials.get(material.id)) *d = desc;
}

void Renderer::destroy(MeshHandle mesh) {
    if (m->ok) m->destroyMesh(mesh.id);
}

void Renderer::destroy(MaterialHandle material) { m->materials.remove(material.id); }

void Renderer::render(const Scene& scene, const Camera& camera) {
    if (!m->ok || !m->width || !m->height) return;
    try {
        const auto start = std::chrono::steady_clock::now();
        const std::uint32_t external = gfx::currentFramebuffer();
        if (!m->ensureTargets()) return;
        m->stats.drawCalls = m->stats.triangles = 0;
        gfx::beginTimer(m->timer);
        m->renderFrame(scene, camera, nullptr, external);
        gfx::endTimer(m->timer);
        m->stats.gpuMs = m->timer.lastMs;
        m->stats.cpuMs =
            std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count();
    } catch (const std::exception& e) {
        detail::logError(std::string("render: ") + e.what());
    }
}

namespace {
void flipRows(std::vector<std::uint8_t>& pixels, int width, int height) {
    const auto stride = static_cast<std::ptrdiff_t>(width) * 4;
    for (std::ptrdiff_t y = 0; y < height / 2; ++y)
        std::swap_ranges(pixels.begin() + y * stride, pixels.begin() + (y + 1) * stride,
                         pixels.begin() + (height - 1 - y) * stride);
}
} // namespace

bool Renderer::renderToImage(const Scene& scene, const Camera& camera, std::vector<std::uint8_t>& rgba) {
    if (!m->ok || !m->width || !m->height || !m->ensureTargets()) return false;
    const std::uint32_t external = gfx::currentFramebuffer();
    gfx::TextureDesc d;
    d.width = m->width;
    d.height = m->height;
    gfx::Texture color = gfx::createTexture(d);
    gfx::Framebuffer fbo = gfx::createFramebuffer();
    gfx::attachColor(fbo, color);
    const bool complete = gfx::isComplete(fbo);
    if (complete) {
        m->renderFrame(scene, camera, &fbo, 0);
        rgba.resize(static_cast<std::size_t>(m->width) * static_cast<std::size_t>(m->height) * 4);
        gfx::bindFramebuffer(fbo);
        gfx::readPixelsRGBA8(0, 0, m->width, m->height, rgba.data());
        flipRows(rgba, m->width, m->height);
    }
    gfx::destroy(fbo);
    gfx::destroy(color);
    gfx::bindExternalFramebuffer(external);
    return complete;
}

void Renderer::clear(float r, float g, float b) {
    if (!m->ok || !m->width || !m->height) return;
    gfx::viewport(0, 0, m->width, m->height);
    gfx::setState({});
    gfx::clearColor(r, g, b, 1.0f);
}

void Renderer::drawText(int x, int y, const std::string& text, int pixelSize) {
    if (m->ok && m->width && m->height) m->drawText(x, y, text, pixelSize);
}

bool Renderer::saveScreenshot(const std::string& path) {
    if (!m->ok || !m->width || !m->height) return false;
    std::vector<std::uint8_t> pixels(static_cast<std::size_t>(m->width) * static_cast<std::size_t>(m->height) * 4);
    gfx::readPixelsRGBA8(0, 0, m->width, m->height, pixels.data());
    flipRows(pixels, m->width, m->height); // OpenGL returns the bottom row first
    if (!image::writePNG(path, m->width, m->height, pixels.data(), false)) {
        detail::logError("cannot write screenshot: " + path);
        return false;
    }
    return true;
}

const FrameStats& Renderer::stats() const { return m->stats; }
RenderSettings& Renderer::settings() { return m->settings; }

} // namespace pyre
