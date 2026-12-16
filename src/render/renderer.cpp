#include "render/renderer_impl.h"

#include <algorithm>
#include <cctype>
#include <chrono>

#include "core/log.h"
#include "image/png_write.h"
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
    composeProgram = buildProgram("compose", shaders::kFullscreenVS, shaders::kComposeFS);
    textProgram = buildProgram("text", shaders::kTextVS, shaders::kTextFS);
    return sceneProgram.id && composeProgram.id && textProgram.id;
}

void Renderer::Impl::releaseTargets() {
    gfx::destroy(sceneFbo);
    gfx::destroy(sceneColor);
    gfx::destroy(sceneDepth);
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

MeshHandle Renderer::Impl::upload(const asset::Model& model) {
    MeshResource mesh;
    for (const asset::Material& mat : model.materials) mesh.materials.push_back(materials.add(mat.desc));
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
    std::sort(opaque.begin(), opaque.end(),
              [](const DrawItem& a, const DrawItem& b) { return a.distance < b.distance; });
    std::sort(blended.begin(), blended.end(),
              [](const DrawItem& a, const DrawItem& b) { return a.distance > b.distance; });
}

void Renderer::Impl::drawItems(const std::vector<DrawItem>& items, const Frustum& frustum, bool blendedPass) {
    for (const DrawItem& item : items) {
        if (!frustum.intersects(item.bounds)) continue;
        const MaterialDesc& mat = *item.material;
        gfx::State state;
        state.depth = gfx::DepthTest::LessEqual;
        state.depthWrite = !blendedPass;
        state.blend = blendedPass ? gfx::Blend::Alpha : gfx::Blend::Off;
        state.cull = mat.doubleSided ? gfx::Cull::None : gfx::Cull::Back;
        gfx::setState(state);
        gfx::setMat4(sceneProgram, "uModel", item.model.data());
        const Mat4 n = transpose(inverse(item.model));
        const float n3[9] = {n[0].x, n[0].y, n[0].z, n[1].x, n[1].y, n[1].z, n[2].x, n[2].y, n[2].z};
        gfx::setMat3(sceneProgram, "uNormalMatrix", n3);
        gfx::setVec4(sceneProgram, "uBaseColor", &mat.baseColor.x);
        gfx::drawIndexed(item.primitive->vao, item.primitive->indexCount);
        ++stats.drawCalls;
        stats.triangles += static_cast<int>(item.primitive->indexCount / 3);
    }
}

void Renderer::Impl::renderFrame(const Scene& scene, const Camera& camera, const gfx::Framebuffer* target,
                                 std::uint32_t external) {
    const float aspect = static_cast<float>(width) / static_cast<float>(height);
    const Mat4 view = Mat4::lookAt(camera.position, camera.target, camera.up);
    const Mat4 proj = Mat4::perspective(camera.fovY, aspect, camera.nearPlane, camera.farPlane);
    const Mat4 viewProj = proj * view;
    collectDraws(scene, camera);

    gfx::bindFramebuffer(sceneFbo);
    gfx::viewport(0, 0, width, height);
    gfx::setState({});
    gfx::clearColor(scene.background.x, scene.background.y, scene.background.z, 1);
    gfx::clearDepth();

    gfx::useProgram(sceneProgram);
    gfx::setMat4(sceneProgram, "uViewProj", viewProj.data());
    gfx::setVec3(sceneProgram, "uCameraPos", &camera.position.x);
    Vec3 sunDirection{0, -1, 0}, sunColor{0, 0, 0};
    if (!scene.directionalLights.empty()) {
        const DirectionalLight& sun = scene.directionalLights.front();
        sunDirection = normalize(sun.direction, {0, -1, 0});
        sunColor = sun.color * sun.intensity;
    }
    gfx::setVec3(sceneProgram, "uSunDirection", &sunDirection.x);
    gfx::setVec3(sceneProgram, "uSunColor", &sunColor.x);
    gfx::setVec3(sceneProgram, "uAmbient", &scene.ambient.x);
    const Frustum frustum(viewProj);
    drawItems(opaque, frustum, false);
    drawItems(blended, frustum, true);

    if (target) gfx::bindFramebuffer(*target);
    else gfx::bindExternalFramebuffer(external);
    gfx::viewport(0, 0, width, height);
    gfx::setState({});
    gfx::useProgram(composeProgram);
    gfx::setInt(composeProgram, "uScene", 0);
    gfx::bindTexture(0, sceneColor);
    gfx::drawFullscreen(emptyVao);
}

void Renderer::Impl::release() {
    for (std::uint32_t i = 1; i <= meshes.items.size(); ++i) destroyMesh(i);
    for (auto& t : textures.items)
        if (t) gfx::destroy(*t);
    releaseTargets();
    gfx::destroy(sceneProgram);
    gfx::destroy(composeProgram);
    gfx::destroy(textProgram);
    gfx::destroy(textVao);
    gfx::destroy(textVertices);
    gfx::destroy(textIndices);
    gfx::destroy(emptyVao);
    gfx::destroy(timer);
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
    m->ok = m->createPrograms();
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

} // namespace pyre
