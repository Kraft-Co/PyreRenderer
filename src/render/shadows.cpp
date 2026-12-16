// Shadow maps: cascades for the sun, one layer per spot light and six per point light.
#include <algorithm>
#include <cmath>

#include "core/log.h"
#include "render/renderer_impl.h"

namespace pyre {
namespace {

constexpr const char* kShadowVS = R"glsl(
layout(location = 0) in vec3 aPosition;
layout(location = 3) in vec2 aUV;
layout(location = 4) in vec4 aColor;
invariant gl_Position;
uniform mat4 uViewProj;
uniform mat4 uModel;
out vec2 vUV;
out float vAlpha;
void main() {
    vUV = aUV;
    vAlpha = aColor.a;
    gl_Position = uViewProj * (uModel * vec4(aPosition, 1.0));
}
)glsl";

constexpr const char* kShadowFS = R"glsl(
in vec2 vUV;
in float vAlpha;
uniform sampler2D uBaseColorMap;
uniform float uAlpha;
uniform float uAlphaCutoff;
out vec4 oColor; // ignored; WebGL wants an output when a colour buffer is bound
void main() {
    if (uAlphaCutoff >= 0.0 && texture(uBaseColorMap, vUV).a * vAlpha * uAlpha < uAlphaCutoff) discard;
    oColor = vec4(0.0);
}
)glsl";

gfx::Texture depthArray(int size, int layers) {
    gfx::TextureDesc d;
    d.type = gfx::TextureType::Array;
    d.format = gfx::Format::Depth24;
    d.width = d.height = size;
    d.layers = layers;
    d.depthCompare = true;
    d.filter = gfx::Filter::Linear; // hardware 2x2 comparison filtering
    return gfx::createTexture(d);
}

} // namespace

bool Renderer::Impl::createShadowResources() {
    shadowProgram = buildProgram("shadow", kShadowVS, kShadowFS);
    shadowFbo = gfx::createFramebuffer();
    emptyShadow = depthArray(1, 1);
    gfx::attachDepth(shadowFbo, emptyShadow, 0);
    gfx::setDepthOnly(shadowFbo);
    gfx::viewport(0, 0, 1, 1);
    gfx::clearDepth();
    return shadowProgram.id != 0;
}

void Renderer::Impl::releaseShadows() {
    gfx::destroy(shadowProgram);
    gfx::destroy(shadowFbo);
    gfx::destroy(sunShadow);
    gfx::destroy(localShadow);
    gfx::destroy(emptyShadow);
}

void Renderer::Impl::drawShadowView(const gfx::Texture& target, int layer, const Mat4& viewProj) {
    gfx::attachDepth(shadowFbo, target, layer);
    gfx::viewport(0, 0, target.width, target.height);
    gfx::clearDepth();
    gfx::setMat4(shadowProgram, "uViewProj", viewProj.data());
    const Frustum frustum(viewProj);
    for (const DrawItem& item : opaque) {
        if (!frustum.intersects(item.bounds)) continue;
        const MaterialDesc& mat = *item.material;
        gfx::State state;
        state.depth = gfx::DepthTest::LessEqual;
        state.cull = mat.doubleSided ? gfx::Cull::None : gfx::Cull::Back;
        state.offsetFactor = 1.5f;
        state.offsetUnits = 3.0f;
        gfx::setState(state);
        const bool masked = mat.alphaMode == AlphaMode::Mask;
        gfx::setFloat(shadowProgram, "uAlphaCutoff", masked ? mat.alphaCutoff : -1.0f);
        if (masked) {
            const gfx::Texture* t = textures.get(mat.baseColorMap.id);
            gfx::bindTexture(0, t ? *t : white);
            gfx::setFloat(shadowProgram, "uAlpha", mat.baseColor.w);
        }
        gfx::setMat4(shadowProgram, "uModel", item.model.data());
        gfx::drawIndexed(item.primitive->vao, item.primitive->indexCount);
        ++stats.drawCalls;
    }
}

void Renderer::Impl::renderShadows(const Scene& scene, const Camera& camera, float aspect) {
    shadows = ShadowData{};
    if (!settings.shadows) return;
    gfx::useProgram(shadowProgram);
    gfx::setInt(shadowProgram, "uBaseColorMap", 0);
    // Uploads leave other textures on unit 0; WebGL rejects a draw whose sampler type differs.
    gfx::bindTexture(0, white);

    Bounds casters;
    for (const DrawItem& item : opaque) casters.add(item.bounds);
    if (casters.empty()) return;

    // Sun: cascades over the view frustum.
    for (std::size_t i = 0; i < std::min<std::size_t>(scene.directionalLights.size(), 4); ++i) {
        const DirectionalLight& sun = scene.directionalLights[i];
        if (!sun.castShadows) continue;
        shadows.sunIndex = static_cast<int>(i);
        const int size = std::clamp(settings.shadowMapSize, 256, caps.maxTextureSize);
        if (sunShadow.width != size) {
            gfx::destroy(sunShadow);
            sunShadow = depthArray(size, kCascades);
        }
        const Vec3 direction = normalize(sun.direction, {0, -1, 0});
        const Vec3 up = std::fabs(direction.y) > 0.99f ? Vec3{0, 0, 1} : Vec3{0, 1, 0};
        const Mat4 lightView = Mat4::lookAt({0, 0, 0}, direction, up);
        const Bounds inLight = casters.transformed(lightView);

        const float zNear = camera.nearPlane;
        const float zFar = std::max(std::min(camera.farPlane, settings.shadowDistance), zNear * 2);
        const Vec3 forward = normalize(camera.target - camera.position, {0, 0, -1});
        const float tanY = std::tan(camera.fovY * 0.5f), tanX = tanY * aspect;
        const float k2 = tanX * tanX + tanY * tanY;
        float previous = zNear;
        for (int c = 0; c < kCascades; ++c) {
            const float t = static_cast<float>(c + 1) / kCascades;
            const float split = 0.75f * zNear * std::pow(zFar / zNear, t) + 0.25f * (zNear + (zFar - zNear) * t);
            // The smallest sphere around this slice of the frustum: its size does not change
            // as the camera turns, which keeps shadow edges still.
            float center = 0.5f * (previous + split) * (1 + k2);
            center = std::min(center, split);
            const float radius =
                std::sqrt((split - center) * (split - center) + split * split * k2);
            const Vec3 world = camera.position + forward * center;
            Vec3 p = transformPoint(lightView, world);
            const float texel = 2 * radius / static_cast<float>(size);
            p.x = std::floor(p.x / texel) * texel;
            p.y = std::floor(p.y / texel) * texel;
            const float nearZ = -(std::max(inLight.hi.z, p.z + radius) + 1.0f);
            const float farZ = -(p.z - radius - 1.0f);
            const Mat4 proj = Mat4::ortho(p.x - radius, p.x + radius, p.y - radius, p.y + radius, nearZ, farZ);
            shadows.cascade[c] = proj * lightView;
            shadows.split[c] = split;
            shadows.texel[c] = texel;
            previous = split;
            drawShadowView(sunShadow, c, shadows.cascade[c]);
        }
        break;
    }

    // Spot and point lights, as many as fit in the layer budget.
    struct Request {
        bool point;
        std::size_t index;
    };
    std::vector<Request> requests;
    int layers = 0;
    const int maxLayers = std::min(kMaxShadowLayers, caps.maxArrayLayers);
    for (std::size_t i = 0; i < scene.spotLights.size(); ++i)
        if (scene.spotLights[i].castShadows && scene.spotLights[i].range > 0 && layers + 1 <= maxLayers) {
            requests.push_back({false, i});
            layers += 1;
        }
    for (std::size_t i = 0; i < scene.pointLights.size(); ++i)
        if (scene.pointLights[i].castShadows && scene.pointLights[i].range > 0 && layers + 6 <= maxLayers) {
            requests.push_back({true, i});
            layers += 6;
        }
    if (!layers) return;
    const int size = std::clamp(settings.localShadowMapSize, 128, caps.maxTextureSize);
    if (localShadow.width != size || localShadow.layers < layers) {
        gfx::destroy(localShadow);
        localShadow = depthArray(size, layers);
    }
    const auto nearFor = [](float range) { return std::max(range * 0.01f, 0.02f); };
    for (const Request& r : requests) {
        const int first = static_cast<int>(shadows.matrices.size());
        if (!r.point) {
            const SpotLight& l = scene.spotLights[r.index];
            const Vec3 d = normalize(l.direction, {0, -1, 0});
            const float fov = 2 * std::clamp(l.outerAngle, 0.05f, radians(85.0f));
            const Vec3 up = std::fabs(d.y) > 0.99f ? Vec3{0, 0, 1} : Vec3{0, 1, 0};
            shadows.spot[r.index] = {first, 2 * std::tan(fov * 0.5f) / static_cast<float>(size)};
            shadows.matrices.push_back(Mat4::perspective(fov, 1, nearFor(l.range), l.range) *
                                       Mat4::lookAt(l.position, l.position + d, up));
            drawShadowView(localShadow, first, shadows.matrices.back());
        } else {
            const PointLight& l = scene.pointLights[r.index];
            static constexpr Vec3 axis[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
            static constexpr Vec3 up[6] = {{0, 1, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, 1}, {0, 1, 0}, {0, 1, 0}};
            // Slightly wider than 90 degrees so the filter has texels past the face edge.
            const float half = 1.0f + 8.0f / static_cast<float>(size);
            shadows.point[r.index] = {first, 2 * half / static_cast<float>(size)};
            for (int face = 0; face < 6; ++face) {
                shadows.matrices.push_back(Mat4::perspective(2 * std::atan(half), 1, nearFor(l.range), l.range) *
                                           Mat4::lookAt(l.position, l.position + axis[face], up[face]));
                drawShadowView(localShadow, first + face, shadows.matrices.back());
            }
        }
    }
}

} // namespace pyre
