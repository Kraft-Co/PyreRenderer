#pragma once
// GLSL shared by OpenGL 3.3 and OpenGL ES 3.0. gfx::createProgram adds the #version line.

namespace pyre::shaders {

inline constexpr const char* kFullscreenVS = R"glsl(
out vec2 vUV;
void main() {
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    vUV = p;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)glsl";

inline constexpr const char* kSceneVS = R"glsl(
layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec4 aTangent;
layout(location = 3) in vec2 aUV;
layout(location = 4) in vec4 aColor;
uniform mat4 uViewProj;
uniform mat4 uModel;
uniform mat3 uNormalMatrix;
out vec3 vWorld;
out vec3 vNormal;
out vec4 vTangent;
out vec2 vUV;
out vec4 vColor;
void main() {
    vec4 world = uModel * vec4(aPosition, 1.0);
    vWorld = world.xyz;
    vNormal = uNormalMatrix * aNormal;
    vTangent = vec4(mat3(uModel) * aTangent.xyz, aTangent.w);
    vUV = aUV;
    vColor = aColor;
    gl_Position = uViewProj * world;
}
)glsl";

inline constexpr const char* kSceneFS = R"glsl(
in vec3 vWorld;
in vec3 vNormal;
in vec4 vTangent;
in vec2 vUV;
in vec4 vColor;
uniform vec4 uBaseColor;
uniform vec3 uCameraPos;
uniform vec3 uSunDirection;
uniform vec3 uSunColor;
uniform vec3 uAmbient;
out vec4 oColor;
void main() {
    vec3 N = normalize(gl_FrontFacing ? vNormal : -vNormal);
    vec4 base = uBaseColor * vColor;
    float diffuse = max(dot(N, -uSunDirection), 0.0);
    oColor = vec4(base.rgb * (uAmbient + uSunColor * diffuse / 3.14159265), base.a);
}
)glsl";

inline constexpr const char* kComposeFS = R"glsl(
in vec2 vUV;
uniform sampler2D uScene;
out vec4 oColor;
vec3 toSRGB(vec3 c) {
    return mix(c * 12.92, 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, step(0.0031308, c));
}
void main() {
    oColor = vec4(toSRGB(clamp(texture(uScene, vUV).rgb, 0.0, 1.0)), 1.0);
}
)glsl";

inline constexpr const char* kTextVS = R"glsl(
layout(location = 0) in vec2 aPosition;
uniform vec2 uScreen;
uniform vec2 uOffset;
void main() {
    vec2 p = (aPosition + uOffset) / uScreen;
    gl_Position = vec4(p.x * 2.0 - 1.0, 1.0 - p.y * 2.0, 0.0, 1.0);
}
)glsl";

inline constexpr const char* kTextFS = R"glsl(
uniform vec4 uColor;
out vec4 oColor;
void main() { oColor = uColor; }
)glsl";

} // namespace pyre::shaders
