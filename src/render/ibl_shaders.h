#pragma once
// Image based lighting: environment pre-processing and the sky.

namespace pyre::shaders {

// Shared by the cube map passes. uFace selects the face being rendered.
inline constexpr const char* kCubeCommon = R"glsl(
in vec2 vUV;
uniform int uFace;
out vec4 oColor;
const float PI = 3.14159265359;

vec3 faceDirection() {
    vec2 p = vUV * 2.0 - 1.0;
    if (uFace == 0) return normalize(vec3(1.0, -p.y, -p.x));
    if (uFace == 1) return normalize(vec3(-1.0, -p.y, p.x));
    if (uFace == 2) return normalize(vec3(p.x, 1.0, p.y));
    if (uFace == 3) return normalize(vec3(p.x, -1.0, -p.y));
    if (uFace == 4) return normalize(vec3(p.x, -p.y, 1.0));
    return normalize(vec3(-p.x, -p.y, -1.0));
}
)glsl";

inline constexpr const char* kSampling = R"glsl(
vec2 hammersley(uint i, uint n) {
    uint b = i;
    b = (b << 16u) | (b >> 16u);
    b = ((b & 0x55555555u) << 1u) | ((b & 0xAAAAAAAAu) >> 1u);
    b = ((b & 0x33333333u) << 2u) | ((b & 0xCCCCCCCCu) >> 2u);
    b = ((b & 0x0F0F0F0Fu) << 4u) | ((b & 0xF0F0F0F0u) >> 4u);
    b = ((b & 0x00FF00FFu) << 8u) | ((b & 0xFF00FF00u) >> 8u);
    return vec2(float(i) / float(n), float(b) * 2.3283064365386963e-10);
}
mat3 basis(vec3 n) {
    vec3 up = abs(n.z) < 0.999 ? vec3(0.0, 0.0, 1.0) : vec3(1.0, 0.0, 0.0);
    vec3 t = normalize(cross(up, n));
    return mat3(t, cross(n, t), n);
}
vec3 sampleGGX(vec2 xi, float alpha) {
    float phi = 2.0 * PI * xi.x;
    float c = sqrt((1.0 - xi.y) / (1.0 + (alpha * alpha - 1.0) * xi.y));
    float s = sqrt(max(1.0 - c * c, 0.0)); // rounding can push c above 1
    return vec3(s * cos(phi), s * sin(phi), c);
}
)glsl";

inline constexpr const char* kEquirectFS = R"glsl(
uniform sampler2D uSource;
void main() {
    vec3 d = faceDirection();
    vec2 uv = vec2(atan(d.z, d.x) / (2.0 * PI) + 0.5, acos(clamp(d.y, -1.0, 1.0)) / PI);
    oColor = vec4(textureLod(uSource, uv, 0.0).rgb, 1.0);
}
)glsl";

// Stores irradiance / PI: the radiance a white Lambertian surface would reflect.
inline constexpr const char* kIrradianceFS = R"glsl(
uniform samplerCube uSource;
uniform float uSourceSize;
const uint SAMPLES = 512u;
void main() {
    mat3 frame = basis(faceDirection());
    vec3 sum = vec3(0.0);
    for (uint i = 0u; i < SAMPLES; ++i) {
        vec2 xi = hammersley(i, SAMPLES);
        float r = sqrt(xi.y), phi = 2.0 * PI * xi.x;
        float z = sqrt(max(1.0 - xi.y, 0.0));
        vec3 L = frame * vec3(r * cos(phi), r * sin(phi), z);
        // Wide-angle samples read blurrier mips.
        float solid = PI / (float(SAMPLES) * max(z, 0.01));
        float texel = 4.0 * PI / (6.0 * uSourceSize * uSourceSize);
        sum += textureLod(uSource, L, max(0.5 * log2(solid / texel) + 1.0, 0.0)).rgb;
    }
    oColor = vec4(sum / float(SAMPLES), 1.0);
}
)glsl";

inline constexpr const char* kPrefilterFS = R"glsl(
uniform samplerCube uSource;
uniform float uSourceSize;
uniform float uRoughness;
const uint SAMPLES = 384u;
void main() {
    vec3 N = faceDirection();
    mat3 frame = basis(N);
    float alpha = max(uRoughness * uRoughness, 0.001);
    vec3 sum = vec3(0.0);
    float weight = 0.0;
    for (uint i = 0u; i < SAMPLES; ++i) {
        vec3 H = frame * sampleGGX(hammersley(i, SAMPLES), alpha);
        float NdotH = max(dot(N, H), 0.0);
        vec3 L = 2.0 * NdotH * H - N;
        float NdotL = dot(N, L);
        if (NdotL <= 0.0) continue;
        float d = NdotH * NdotH * (alpha * alpha - 1.0) + 1.0;
        float pdf = alpha * alpha / (PI * d * d) * 0.25;
        float solid = 1.0 / (float(SAMPLES) * pdf + 1e-6);
        float texel = 4.0 * PI / (6.0 * uSourceSize * uSourceSize);
        float lod = uRoughness == 0.0 ? 0.0 : max(0.5 * log2(solid / texel) + 1.0, 0.0);
        sum += textureLod(uSource, L, lod).rgb * NdotL;
        weight += NdotL;
    }
    oColor = vec4(sum / max(weight, 1e-4), 1.0);
}
)glsl";

// Scale and bias applied to F0, indexed by (N.V, roughness).
inline constexpr const char* kBrdfLutFS = R"glsl(
in vec2 vUV;
out vec4 oColor;
const float PI = 3.14159265359;
)glsl";

inline constexpr const char* kBrdfLutMain = R"glsl(
const uint SAMPLES = 512u;
void main() {
    float NdotV = max(vUV.x, 1e-3);
    float alpha = vUV.y * vUV.y;
    float a2 = alpha * alpha;
    vec3 V = vec3(sqrt(1.0 - NdotV * NdotV), 0.0, NdotV);
    vec2 sum = vec2(0.0);
    for (uint i = 0u; i < SAMPLES; ++i) {
        vec3 H = sampleGGX(hammersley(i, SAMPLES), alpha);
        float VdotH = max(dot(V, H), 0.0);
        vec3 L = 2.0 * VdotH * H - V;
        float NdotL = L.z, NdotH = max(H.z, 1e-4);
        if (NdotL <= 0.0) continue;
        float gv = NdotL * sqrt(NdotV * NdotV * (1.0 - a2) + a2);
        float gl = NdotV * sqrt(NdotL * NdotL * (1.0 - a2) + a2);
        float g = 0.5 / max(gv + gl, 1e-6) * 4.0 * NdotL * VdotH / NdotH;
        float f = pow(max(1.0 - VdotH, 0.0), 5.0);
        sum += vec2((1.0 - f) * g, f * g);
    }
    oColor = vec4(sum / float(SAMPLES), 0.0, 1.0);
}
)glsl";

inline constexpr const char* kSkyVS = R"glsl(
uniform mat4 uInverseViewProj; // without the camera translation
out vec3 vDirection;
void main() {
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2) * 2.0 - 1.0;
    vec4 d = uInverseViewProj * vec4(p, 1.0, 1.0);
    vDirection = d.xyz / d.w;
    gl_Position = vec4(p, 1.0, 1.0);
}
)glsl";

inline constexpr const char* kSkyFS = R"glsl(
in vec3 vDirection;
uniform samplerCube uSky;
uniform float uIntensity;
out vec4 oColor;
void main() { oColor = vec4(textureLod(uSky, normalize(vDirection), 0.0).rgb * uIntensity, 1.0); }
)glsl";

} // namespace pyre::shaders
