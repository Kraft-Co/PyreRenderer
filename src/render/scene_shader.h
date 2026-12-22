#pragma once
// Forward PBR: the glTF 2.0 metallic/roughness model.

namespace pyre::shaders {

inline constexpr const char* kSceneFS = R"glsl(
in vec3 vWorld;
in vec3 vNormal;
in vec4 vTangent;
in vec2 vUV;
in vec4 vColor;

uniform sampler2D uBaseColorMap;
uniform sampler2D uMetalRoughMap;
uniform sampler2D uNormalMap;
uniform sampler2D uOcclusionMap;
uniform sampler2D uEmissiveMap;
uniform sampler2D uLightData;   // four texels per point or spot light

uniform vec4 uBaseColor;
uniform vec4 uMaterial;         // metallic, roughness, normal scale, occlusion strength
uniform vec3 uEmissive;
uniform float uAlphaCutoff;     // negative when not alpha tested
uniform int uHasNormalMap;

uniform vec3 uCameraPos;
uniform int uSunCount;
uniform vec3 uSunDirection[4];
uniform vec3 uSunColor[4];
uniform usampler2D uClusterRanges;
uniform usampler2D uClusterIndices;
uniform vec2 uScreen;
uniform sampler2D uReflection;   // the scene seen from below the mirror plane, upside down
uniform sampler2D uAO;
uniform int uHasReflection;
uniform float uReflectivity;
uniform int uClip;               // discard everything below uClipY (mirror pass)
uniform float uClipY;
uniform float uAoDirect;         // how much occlusion also dims direct light
uniform vec4 uFog;          // colour, density
uniform float uFogFalloff;
uniform vec2 uSliceRange;   // near plane, slices per unit of log depth
uniform vec3 uAmbient;
uniform int uHasEnvironment;
uniform float uEnvironmentIntensity;
uniform samplerCube uIrradiance;
uniform samplerCube uPrefiltered;
uniform sampler2D uBrdfLut;
uniform vec3 uCameraForward;
uniform int uShadowSun;               // which directional light the cascades belong to
uniform sampler2DArrayShadow uSunShadow;
uniform sampler2DArrayShadow uLocalShadow;
uniform mat4 uCascadeMatrix[4];
uniform float uCascadeSplit[4];
uniform float uCascadeTexel[4];
uniform mat4 uShadowMatrix[24];

out vec4 oColor;

const float PI = 3.14159265359;

struct Surface {
    vec3 N, V, diffuse, f0;
    float alpha, roughness, NdotV;
};

// GGX distribution, height-correlated Smith visibility and Schlick Fresnel.
vec3 brdf(Surface s, vec3 L, vec3 radiance) {
    float NdotL = dot(s.N, L);
    if (NdotL <= 0.0) return vec3(0.0);
    vec3 H = normalize(L + s.V);
    float NdotH = clamp(dot(s.N, H), 0.0, 1.0);
    float VdotH = clamp(dot(s.V, H), 0.0, 1.0);
    float a2 = s.alpha * s.alpha;
    float d = NdotH * NdotH * (a2 - 1.0) + 1.0;
    float D = a2 / (PI * d * d);
    float gv = NdotL * sqrt(s.NdotV * s.NdotV * (1.0 - a2) + a2);
    float gl = s.NdotV * sqrt(NdotL * NdotL * (1.0 - a2) + a2);
    float Vis = 0.5 / max(gv + gl, 1e-5);
    vec3 F = s.f0 + (1.0 - s.f0) * pow(max(1.0 - VdotH, 0.0), 5.0);
    return ((1.0 - F) * s.diffuse / PI + F * D * Vis) * radiance * NdotL;
}

// 3x3 taps of hardware filtering, so edges are about four texels soft.
float filteredShadow(sampler2DArrayShadow map, vec3 uvw, float layer) {
    if (uvw.z >= 1.0) return 1.0;
    vec2 texel = 1.25 / vec2(textureSize(map, 0).xy);
    float sum = 0.0;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x) {
            float weight = (x == 0 ? 2.0 : 1.0) * (y == 0 ? 2.0 : 1.0);
            sum += weight * texture(map, vec4(uvw.xy + vec2(x, y) * texel, layer, uvw.z));
        }
    return sum / 16.0;
}

// The lookup point is moved along the normal to avoid shadow acne.
float projectedShadow(sampler2DArrayShadow map, mat4 matrix, float layer, vec3 position, float bias) {
    vec4 p = matrix * vec4(position, 1.0);
    if (p.w <= 0.0) return 1.0;
    vec3 uvw = p.xyz / p.w * 0.5 + 0.5;
    if (any(lessThan(uvw.xy, vec2(0.0))) || any(greaterThan(uvw.xy, vec2(1.0)))) return 1.0;
    uvw.z -= bias;
    return filteredShadow(map, uvw, layer);
}

float cascadeShadow(int cascade, vec3 normal, float NdotL) {
    float offset = uCascadeTexel[cascade] * (0.8 + 2.0 * sqrt(1.0 - NdotL * NdotL));
    return projectedShadow(uSunShadow, uCascadeMatrix[cascade], float(cascade), vWorld + normal * offset, 0.0002);
}

float sunShadow(vec3 normal, vec3 L) {
    float depth = dot(vWorld - uCameraPos, uCameraForward);
    if (depth >= uCascadeSplit[3]) return 1.0;
    int c = depth < uCascadeSplit[0] ? 0 : depth < uCascadeSplit[1] ? 1 : depth < uCascadeSplit[2] ? 2 : 3;
    float NdotL = clamp(dot(normal, L), 0.0, 1.0);
    float lit = cascadeShadow(c, normal, NdotL);
    // Fade between cascades, and out at the shadow distance.
    float blend = smoothstep(uCascadeSplit[c] * 0.9, uCascadeSplit[c], depth);
    if (blend > 0.0) lit = mix(lit, c < 3 ? cascadeShadow(c + 1, normal, NdotL) : 1.0, blend);
    return lit;
}

vec3 punctualLight(Surface s, vec3 geometric, int index) {
    int x = (index % 256) * 4;
    int y = index / 256;
    vec4 positionRange = texelFetch(uLightData, ivec2(x, y), 0);
    vec3 toLight = positionRange.xyz - vWorld;
    float dist2 = dot(toLight, toLight);
    float range2 = positionRange.w * positionRange.w;
    if (dist2 >= range2) return vec3(0.0);
    vec4 colorType = texelFetch(uLightData, ivec2(x + 1, y), 0);
    vec3 L = toLight * inversesqrt(max(dist2, 1e-8));
    float ratio = dist2 / range2;
    float window = clamp(1.0 - ratio * ratio, 0.0, 1.0);
    float attenuation = window * window / max(dist2, 0.01);
    vec4 directionShadow = texelFetch(uLightData, ivec2(x + 2, y), 0);
    vec4 cone = texelFetch(uLightData, ivec2(x + 3, y), 0);
    if (colorType.w > 0.5) {
        float c = clamp((dot(-L, directionShadow.xyz) - cone.x) * cone.y, 0.0, 1.0);
        attenuation *= c * c;
    }
    if (attenuation <= 0.0 || dot(s.N, L) <= 0.0) return vec3(0.0);
    if (directionShadow.w >= 0.0) {
        int layer = int(directionShadow.w);
        if (colorType.w < 0.5) { // point light: pick the cube face
            vec3 d = -toLight, a = abs(d);
            if (a.x >= a.y && a.x >= a.z) layer += d.x > 0.0 ? 0 : 1;
            else if (a.y >= a.z) layer += d.y > 0.0 ? 2 : 3;
            else layer += d.z > 0.0 ? 4 : 5;
        }
        float texel = cone.z * sqrt(dist2);
        float NdotL = clamp(dot(geometric, L), 0.0, 1.0);
        vec3 position = vWorld + geometric * texel * (0.8 + 2.0 * sqrt(1.0 - NdotL * NdotL)) + L * texel;
        attenuation *= projectedShadow(uLocalShadow, uShadowMatrix[layer], float(layer), position, 0.0);
    }
    return brdf(s, L, colorType.rgb * attenuation);
}

// Split-sum IBL, plus a term for energy lost to multiple scattering.
vec3 environmentLight(Surface s) {
    vec2 ab = texture(uBrdfLut, vec2(s.NdotV, s.roughness)).rg;
    vec3 fresnel = max(vec3(1.0 - s.roughness), s.f0) - s.f0;
    vec3 kS = s.f0 + fresnel * pow(max(1.0 - s.NdotV, 0.0), 5.0);
    vec3 single = kS * ab.x + ab.y;
    float missing = 1.0 - (ab.x + ab.y);
    vec3 average = s.f0 + (1.0 - s.f0) / 21.0;
    vec3 multiple = missing * single * average / (1.0 - average * missing);
    vec3 R = reflect(-s.V, s.N);
    vec3 radiance = textureLod(uPrefiltered, R, s.roughness * 5.0).rgb;
    vec3 irradiance = texture(uIrradiance, s.N).rgb;
    vec3 diffuse = s.diffuse * (1.0 - single - multiple);
    return (single * radiance + (multiple + diffuse) * irradiance) * uEnvironmentIntensity;
}

void main() {
    if (uClip != 0 && vWorld.y < uClipY) discard;
    vec4 base = uBaseColor * vColor * texture(uBaseColorMap, vUV);
    if (base.a < uAlphaCutoff) discard;

    vec3 geometric = normalize(gl_FrontFacing ? vNormal : -vNormal);
    vec3 N = geometric;
    // Sampled outside the branch so derivatives (mip selection) stay valid.
    vec3 mapped = texture(uNormalMap, vUV).xyz * 2.0 - 1.0;
    if (uHasNormalMap != 0) {
        vec3 T = vTangent.xyz - geometric * dot(geometric, vTangent.xyz);
        if (dot(T, T) > 1e-10) {
            T = normalize(T);
            vec3 B = cross(geometric, T) * vTangent.w * (gl_FrontFacing ? 1.0 : -1.0);
            if (!gl_FrontFacing) T = -T;
            mapped.xy *= uMaterial.z;
            N = normalize(mat3(T, B, geometric) * mapped);
        }
    }

    vec3 mr = texture(uMetalRoughMap, vUV).rgb;
    float metallic = clamp(uMaterial.x * mr.b, 0.0, 1.0);
    float roughness = clamp(uMaterial.y * mr.g, 0.045, 1.0);
    // Roughen highlights where the normal changes fast across a pixel.
    vec3 dnx = dFdx(N), dny = dFdy(N);
    roughness = sqrt(min(roughness * roughness + min(0.25 * (dot(dnx, dnx) + dot(dny, dny)), 0.18), 1.0));

    Surface s;
    s.N = N;
    s.V = normalize(uCameraPos - vWorld);
    s.NdotV = max(dot(N, s.V), 1e-4);
    s.roughness = roughness;
    s.alpha = roughness * roughness;
    s.f0 = mix(vec3(0.04), base.rgb, metallic);
    s.diffuse = base.rgb * (1.0 - metallic);
    float occlusion = 1.0 + uMaterial.w * (texture(uOcclusionMap, vUV).r - 1.0);

    vec3 color = vec3(0.0);
    for (int i = 0; i < uSunCount; ++i) {
        vec3 L = -uSunDirection[i];
        float lit = i == uShadowSun && dot(s.N, L) > 0.0 ? sunShadow(geometric, L) : 1.0;
        color += brdf(s, L, uSunColor[i]) * lit;
    }
    ivec2 tile = clamp(ivec2(gl_FragCoord.xy / uScreen * vec2(16.0, 9.0)), ivec2(0), ivec2(15, 8));
    float depth = max(dot(vWorld - uCameraPos, uCameraForward), uSliceRange.x);
    int slice = clamp(int(log(depth / uSliceRange.x) * uSliceRange.y), 0, 23);
    uvec2 range = texelFetch(uClusterRanges, ivec2(tile.y * 16 + tile.x, slice), 0).rg;
    for (uint i = range.x; i < range.x + range.y; ++i) {
        uint light = texelFetch(uClusterIndices, ivec2(int(i % 1024u), int(i / 1024u)), 0).r;
        color += punctualLight(s, geometric, int(light));
    }
    float ao = texture(uAO, gl_FragCoord.xy / uScreen).r;
    color *= mix(1.0, ao, uAoDirect);
    vec3 indirect = uHasEnvironment != 0 ? environmentLight(s) : uAmbient * (s.diffuse + s.f0 * 0.5);
    color += indirect * occlusion * ao;
    if (uHasReflection != 0 && uReflectivity > 0.0 && geometric.y > 0.5) {
        // The mirror picture is upside down.
        vec2 uv = vec2(gl_FragCoord.x / uScreen.x, 1.0 - gl_FragCoord.y / uScreen.y);
        uv += (N.xz - geometric.xz) * 0.08;
        vec3 mirror = textureLod(uReflection, uv, s.roughness * 5.0).rgb;
        float fresnel = 0.04 + 0.96 * pow(max(1.0 - s.NdotV, 0.0), 5.0);
        float glossy = 1.0 - smoothstep(0.08, 0.6, s.roughness);
        color += mirror * fresnel * glossy * uReflectivity;
    }
    color += uEmissive * texture(uEmissiveMap, vUV).rgb;
    if (uFog.w > 0.0) {
        float height = max(0.5 * (vWorld.y + uCameraPos.y), 0.0);
        float amount = 1.0 - exp(-length(vWorld - uCameraPos) * uFog.w * exp(-height * uFogFalloff));
        color = mix(color, uFog.rgb, amount);
    }
    // Sharp highlights can exceed what a half float holds; WebGL turns that into infinity.
    oColor = vec4(min(color, vec3(2000.0)), base.a);
}
)glsl";

} // namespace pyre::shaders
