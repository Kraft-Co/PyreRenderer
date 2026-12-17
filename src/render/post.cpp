// Everything after shading: auto exposure, bloom, ACES tone mapping and anti-aliasing.
#include <algorithm>
#include <cmath>

#include "core/log.h"
#include "render/renderer_impl.h"
#include "render/shaders.h"

namespace pyre {
namespace {

constexpr int kLuminanceSize = 64, kBloomLevels = 6;

constexpr const char* kLuminanceFS = R"glsl(
in vec2 vUV;
uniform sampler2D uScene;
out vec4 oColor;
void main() {
    float l = dot(texture(uScene, vUV).rgb, vec3(0.2126, 0.7152, 0.0722));
    // Centre of the frame counts more than the edges.
    float weight = 1.0 - 0.6 * smoothstep(0.2, 0.75, length(vUV - 0.5));
    oColor = vec4(log2(clamp(l, 0.001, 30.0)) * weight, weight, 0.0, 1.0);
}
)glsl";

constexpr const char* kAdaptFS = R"glsl(
uniform sampler2D uLuminance;
uniform sampler2D uPrevious;
uniform float uBlend;
uniform float uLastMip;
out vec4 oColor;
void main() {
    vec2 sum = textureLod(uLuminance, vec2(0.5), uLastMip).rg;
    float target = sum.r / max(sum.g, 1e-4);
    float previous = texelFetch(uPrevious, ivec2(0), 0).r;
    oColor = vec4(mix(previous, target, uBlend), 0.0, 0.0, 1.0);
}
)glsl";

// 13-tap filter. Plain 2x2 averaging makes small bright spots flicker.
constexpr const char* kDownsampleFS = R"glsl(
in vec2 vUV;
uniform sampler2D uSource;
out vec4 oColor;
void main() {
    vec2 t = 1.0 / vec2(textureSize(uSource, 0));
    vec3 sum = vec3(0.0);
    float total = 0.0;
    for (int y = -2; y <= 2; ++y)
        for (int x = -2; x <= 2; ++x) {
            if (((x + y) & 1) != 0) continue;
            float w = (x == 0 && y == 0) ? 4.0 : (abs(x) == 2 && abs(y) == 2) ? 1.0 : (abs(x) == 1) ? 4.0 : 2.0;
            vec3 c = min(texture(uSource, vUV + vec2(x, y) * t).rgb, vec3(200.0));
            sum += c * w;
            total += w;
        }
    oColor = vec4(sum / total, 1.0);
}
)glsl";

constexpr const char* kUpsampleFS = R"glsl(
in vec2 vUV;
uniform sampler2D uSource;
out vec4 oColor;
void main() {
    vec2 t = 1.0 / vec2(textureSize(uSource, 0));
    vec3 sum = vec3(0.0);
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x)
            sum += texture(uSource, vUV + vec2(x, y) * t).rgb * float((2 - abs(x)) * (2 - abs(y)));
    oColor = vec4(sum / 16.0, 1.0);
}
)glsl";

// The tone curve is Krzysztof Narkowicz's published fit to the ACES filmic transform.
constexpr const char* kTonemapFS = R"glsl(
in vec2 vUV;
uniform sampler2D uScene;
uniform sampler2D uBloom;
uniform sampler2D uAdapted;
uniform float uBloomStrength;
uniform float uBloomLevels;
uniform float uExposure;
uniform int uAutoExposure;
out vec4 oColor;
vec3 aces(vec3 x) { return clamp(x * (2.51 * x + 0.03) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0); }
vec3 toSRGB(vec3 c) {
    return mix(c * 12.92, 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, step(0.0031308, c));
}
void main() {
    vec3 color = texture(uScene, vUV).rgb;
    color = mix(color, texture(uBloom, vUV).rgb / uBloomLevels, uBloomStrength);
    float exposure = uExposure;
    if (uAutoExposure != 0) {
        float average = exp2(texelFetch(uAdapted, ivec2(0), 0).r);
        exposure *= clamp(0.13 / average, 0.3, 2.5);
    }
    vec3 mapped = toSRGB(aces(color * exposure * 0.8));
    // Dither, or gradients band.
    float noise = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    mapped += (noise - 0.5) / 255.0;
    oColor = vec4(mapped, dot(mapped, vec3(0.299, 0.587, 0.114)));
}
)glsl";

// FXAA-style: find the edge, walk to both ends, blend by how close the nearer end is.
constexpr const char* kFxaaFS = R"glsl(
uniform sampler2D uSource; // luma in alpha
out vec4 oColor;
float luma(vec2 uv) { return textureLod(uSource, uv, 0.0).a; }
void main() {
    vec2 t = 1.0 / vec2(textureSize(uSource, 0));
    vec2 uv = gl_FragCoord.xy * t;
    vec4 center = textureLod(uSource, uv, 0.0);
    float m = center.a;
    float n = luma(uv + vec2(0, t.y)), s = luma(uv - vec2(0, t.y));
    float e = luma(uv + vec2(t.x, 0)), w = luma(uv - vec2(t.x, 0));
    float lo = min(m, min(min(n, s), min(e, w))), hi = max(m, max(max(n, s), max(e, w)));
    float range = hi - lo;
    if (range < max(0.04, hi * 0.125)) { oColor = vec4(center.rgb, 1.0); return; }
    float ne = luma(uv + t), nw = luma(uv + vec2(-t.x, t.y));
    float se = luma(uv + vec2(t.x, -t.y)), sw = luma(uv - t);
    float horizontal = abs(nw - 2.0 * w + sw) + 2.0 * abs(n - 2.0 * m + s) + abs(ne - 2.0 * e + se);
    float vertical = abs(nw - 2.0 * n + ne) + 2.0 * abs(w - 2.0 * m + e) + abs(sw - 2.0 * s + se);
    bool isHorizontal = horizontal >= vertical;
    float a = isHorizontal ? s : w, b = isHorizontal ? n : e;
    bool towardB = abs(b - m) >= abs(a - m);
    vec2 across = (isHorizontal ? vec2(0, t.y) : vec2(t.x, 0)) * (towardB ? 1.0 : -1.0);
    vec2 along = isHorizontal ? vec2(t.x, 0) : vec2(0, t.y);
    float edge = 0.5 * (m + (towardB ? b : a));
    float threshold = 0.25 * abs((towardB ? b : a) - m);
    vec2 start = uv + across * 0.5;
    float distances[2];
    float ends[2];
    for (int side = 0; side < 2; ++side) {
        vec2 direction = along * (side == 0 ? -1.0 : 1.0);
        float travelled = 1.0, difference = 0.0;
        for (int i = 0; i < 10; ++i) {
            difference = luma(start + direction * travelled) - edge;
            if (abs(difference) >= threshold) break;
            travelled += i < 4 ? 1.0 : 2.0;
        }
        distances[side] = travelled;
        ends[side] = difference;
    }
    int near = distances[0] < distances[1] ? 0 : 1;
    float offset = 0.5 - distances[near] / (distances[0] + distances[1]);
    if ((ends[near] < 0.0) == (m - edge < 0.0)) offset = 0.0;
    // Single stray pixels get a little blur too.
    float average = (2.0 * (n + s + e + w) + ne + nw + se + sw) / 12.0;
    float sub = clamp(abs(average - m) / range, 0.0, 1.0);
    sub = sub * sub * (3.0 - 2.0 * sub);
    offset = max(offset, sub * sub * 0.6);
    oColor = vec4(textureLod(uSource, uv + across * offset, 0.0).rgb, 1.0);
}
)glsl";

constexpr const char* kSsaoCommon = R"glsl(
in vec2 vUV;
uniform sampler2D uDepth;
uniform vec4 uProj; // projection x scale, y scale, near, far
out vec4 oColor;
float viewZ(vec2 uv) {
    float d = textureLod(uDepth, uv, 0.0).r * 2.0 - 1.0;
    return -2.0 * uProj.z * uProj.w / (uProj.w + uProj.z - d * (uProj.w - uProj.z));
}
vec3 viewPos(vec2 uv) {
    float z = viewZ(uv);
    vec2 n = uv * 2.0 - 1.0;
    return vec3(n.x * -z / uProj.x, n.y * -z / uProj.y, z);
}
)glsl";

// Hemisphere samples in view space, rotated per pixel; the blur pass cleans up the noise.
constexpr const char* kSsaoFS = R"glsl(
uniform float uRadius;
uniform float uIntensity;
void main() {
    vec2 px = 1.0 / vec2(textureSize(uDepth, 0));
    vec3 P = viewPos(vUV);
    if (P.z < -uProj.w * 0.98) { oColor = vec4(1.0); return; }
    vec3 pr = viewPos(vUV + vec2(px.x, 0.0)), pl = viewPos(vUV - vec2(px.x, 0.0));
    vec3 pu = viewPos(vUV + vec2(0.0, px.y)), pd = viewPos(vUV - vec2(0.0, px.y));
    vec3 dx = abs(pr.z - P.z) < abs(P.z - pl.z) ? pr - P : P - pl;
    vec3 dy = abs(pu.z - P.z) < abs(P.z - pd.z) ? pu - P : P - pd;
    vec3 N = normalize(cross(dx, dy));
    if (N.z < 0.0) N = -N;
    float noise = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    vec3 T = normalize(cross(abs(N.y) < 0.99 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0), N));
    mat3 frame = mat3(T, cross(N, T), N);
    float occluded = 0.0;
    for (int i = 0; i < 16; ++i) {
        float a = noise * 6.2831853 + float(i) * 2.39996323;
        float h = (float(i) + 0.5) / 16.0;
        vec3 dir = vec3(cos(a) * sqrt(h), sin(a) * sqrt(h), sqrt(1.0 - h));
        vec3 sp = P + frame * dir * (uRadius * mix(0.15, 1.0, h));
        vec2 suv = (sp.xy / -sp.z * uProj.xy) * 0.5 + 0.5;
        float surface = viewZ(suv);
        float range = smoothstep(0.0, 1.0, uRadius / max(abs(P.z - surface), 1e-4));
        occluded += (surface >= sp.z + 0.03 * uRadius ? 1.0 : 0.0) * range;
    }
    oColor = vec4(vec3(clamp(1.0 - occluded / 16.0 * uIntensity, 0.0, 1.0)), 1.0);
}
)glsl";

// 4x4 average that skips pixels at a different depth, to keep edges sharp.
constexpr const char* kAoBlurFS = R"glsl(
uniform sampler2D uAO;
void main() {
    vec2 px = 1.0 / vec2(textureSize(uAO, 0));
    float centre = viewZ(vUV);
    float sum = 0.0, weight = 0.0;
    for (int y = -2; y < 2; ++y)
        for (int x = -2; x < 2; ++x) {
            vec2 uv = vUV + (vec2(float(x), float(y)) + 0.5) * px;
            float w = abs(viewZ(uv) - centre) < 0.04 * -centre ? 1.0 : 0.0;
            sum += textureLod(uAO, uv, 0.0).r * w;
            weight += w;
        }
    oColor = vec4(vec3(weight > 0.0 ? sum / weight : 1.0), 1.0);
}
)glsl";

gfx::Texture target(int w, int h, gfx::Format format, int mips = 1) {
    gfx::TextureDesc d;
    d.width = std::max(w, 1);
    d.height = std::max(h, 1);
    d.format = format;
    d.mips = mips;
    return gfx::createTexture(d);
}

} // namespace

bool Renderer::Impl::createPostResources() {
    const char* vs = shaders::kFullscreenVS;
    luminanceProgram = buildProgram("luminance", vs, kLuminanceFS);
    adaptProgram = buildProgram("adapt", vs, kAdaptFS);
    downsampleProgram = buildProgram("bloom down", vs, kDownsampleFS);
    upsampleProgram = buildProgram("bloom up", vs, kUpsampleFS);
    tonemapProgram = buildProgram("tone map", vs, kTonemapFS);
    fxaaProgram = buildProgram("fxaa", vs, kFxaaFS);
    ssaoProgram = buildProgram("ssao", vs, (std::string(kSsaoCommon) + kSsaoFS).c_str());
    aoBlurProgram = buildProgram("ssao blur", vs, (std::string(kSsaoCommon) + kAoBlurFS).c_str());
    postFbo = gfx::createFramebuffer();
    luminance = target(kLuminanceSize, kLuminanceSize, gfx::Format::RG16F, 0);
    for (gfx::Texture& t : adapted) t = target(1, 1, gfx::Format::R16F);
    return luminanceProgram.id && adaptProgram.id && downsampleProgram.id && upsampleProgram.id &&
           tonemapProgram.id && fxaaProgram.id && ssaoProgram.id && aoBlurProgram.id;
}

void Renderer::Impl::releasePostTargets() {
    for (gfx::Texture& t : bloom) gfx::destroy(t);
    bloom.clear();
    gfx::destroy(ldr);
    gfx::destroy(aoRaw);
    gfx::destroy(aoBlurred);
    gfx::destroy(reflectFbo);
    gfx::destroy(reflectColor);
    gfx::destroy(reflectDepth);
}

void Renderer::Impl::createPostTargets() {
    int w = width / 2, h = height / 2;
    for (int i = 0; i < kBloomLevels && w >= 2 && h >= 2; ++i, w /= 2, h /= 2)
        bloom.push_back(target(w, h, gfx::Format::RGBA16F));
    ldr = target(width, height, gfx::Format::RGBA8);
    aoRaw = target(width / 2, height / 2, gfx::Format::RGBA8);
    aoBlurred = target(width / 2, height / 2, gfx::Format::RGBA8);
}

void Renderer::Impl::ssaoPass(const Camera& camera, float aspect) {
    const float tanY = std::tan(camera.fovY * 0.5f);
    const float proj[4] = {1.0f / (tanY * aspect), 1.0f / tanY, camera.nearPlane, camera.farPlane};
    gfx::setState({});
    gfx::useProgram(ssaoProgram);
    gfx::setInt(ssaoProgram, "uDepth", 0);
    gfx::setVec4(ssaoProgram, "uProj", proj);
    gfx::setFloat(ssaoProgram, "uRadius", std::max(settings.aoRadius, 0.01f));
    gfx::setFloat(ssaoProgram, "uIntensity", std::clamp(settings.aoIntensity, 0.0f, 2.0f));
    gfx::bindTexture(0, sceneDepth);
    gfx::attachColor(postFbo, aoRaw);
    gfx::viewport(0, 0, aoRaw.width, aoRaw.height);
    gfx::drawFullscreen(emptyVao);

    gfx::useProgram(aoBlurProgram);
    gfx::setInt(aoBlurProgram, "uDepth", 0);
    gfx::setInt(aoBlurProgram, "uAO", 1);
    gfx::setVec4(aoBlurProgram, "uProj", proj);
    gfx::bindTexture(0, sceneDepth);
    gfx::bindTexture(1, aoRaw);
    gfx::attachColor(postFbo, aoBlurred);
    gfx::drawFullscreen(emptyVao);
}

void Renderer::Impl::releasePost() {
    releasePostTargets();
    for (gfx::Program* p : {&luminanceProgram, &adaptProgram, &downsampleProgram, &upsampleProgram, &tonemapProgram,
                            &fxaaProgram, &ssaoProgram, &aoBlurProgram})
        gfx::destroy(*p);
    gfx::destroy(postFbo);
    gfx::destroy(luminance);
    for (gfx::Texture& t : adapted) gfx::destroy(t);
}

void Renderer::Impl::postProcess(float seconds, const gfx::Framebuffer* finalTarget, std::uint32_t external) {
    const auto pass = [this](const gfx::Program& program, const gfx::Texture& out, const gfx::Texture& in,
                             const char* sampler) {
        gfx::attachColor(postFbo, out);
        gfx::viewport(0, 0, out.width, out.height);
        gfx::useProgram(program);
        gfx::setInt(program, sampler, 0);
        gfx::bindTexture(0, in);
        gfx::drawFullscreen(emptyVao);
    };
    gfx::setState({});

    if (settings.autoExposure) {
        pass(luminanceProgram, luminance, sceneColor, "uScene");
        gfx::generateMips(luminance);
        const gfx::Texture& previous = adapted[adaptedIndex];
        adaptedIndex ^= 1;
        gfx::useProgram(adaptProgram);
        gfx::setInt(adaptProgram, "uPrevious", 1);
        gfx::bindTexture(1, previous);
        gfx::setFloat(adaptProgram, "uLastMip", static_cast<float>(luminance.mips - 1));
        gfx::setFloat(adaptProgram, "uBlend",
                      exposureReset ? 1.0f : 1.0f - std::exp(-seconds * settings.adaptationSpeed));
        pass(adaptProgram, adapted[adaptedIndex], luminance, "uLuminance");
        exposureReset = false;
    } else {
        exposureReset = true;
    }

    const bool useBloom = settings.bloomStrength > 0 && !bloom.empty();
    if (useBloom) {
        for (std::size_t i = 0; i < bloom.size(); ++i)
            pass(downsampleProgram, bloom[i], i ? bloom[i - 1] : sceneColor, "uSource");
        gfx::State add;
        add.blend = gfx::Blend::Add;
        gfx::setState(add);
        for (std::size_t i = bloom.size() - 1; i > 0; --i) pass(upsampleProgram, bloom[i - 1], bloom[i], "uSource");
        gfx::setState({});
    }

    const auto bindFinal = [&] {
        if (finalTarget) gfx::bindFramebuffer(*finalTarget);
        else gfx::bindExternalFramebuffer(external);
    };
    if (settings.fxaa) gfx::attachColor(postFbo, ldr);
    else bindFinal();
    gfx::viewport(0, 0, width, height);
    gfx::useProgram(tonemapProgram);
    gfx::setInt(tonemapProgram, "uScene", 0);
    gfx::setInt(tonemapProgram, "uBloom", 1);
    gfx::setInt(tonemapProgram, "uAdapted", 2);
    gfx::bindTexture(0, sceneColor);
    gfx::bindTexture(1, useBloom ? bloom.front() : sceneColor);
    gfx::bindTexture(2, adapted[adaptedIndex]);
    gfx::setFloat(tonemapProgram, "uBloomStrength", useBloom ? std::min(settings.bloomStrength, 1.0f) : 0.0f);
    gfx::setFloat(tonemapProgram, "uBloomLevels", static_cast<float>(std::max<std::size_t>(bloom.size(), 1)));
    gfx::setFloat(tonemapProgram, "uExposure", settings.exposure);
    gfx::setInt(tonemapProgram, "uAutoExposure", settings.autoExposure ? 1 : 0);
    gfx::drawFullscreen(emptyVao);

    if (settings.fxaa) {
        bindFinal();
        gfx::useProgram(fxaaProgram);
        gfx::setInt(fxaaProgram, "uSource", 0);
        gfx::bindTexture(0, ldr);
        gfx::drawFullscreen(emptyVao);
    }
}

} // namespace pyre
