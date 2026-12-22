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
invariant gl_Position; // must match the depth pre-pass exactly
uniform mat4 uViewProj;
layout(location = 5) in mat4 aModel;
out vec3 vWorld;
out vec3 vNormal;
out vec4 vTangent;
out vec2 vUV;
out vec4 vColor;
void main() {
    vec4 world = aModel * vec4(aPosition, 1.0);
    vWorld = world.xyz;
    // Cofactors are the inverse transpose times the determinant; its sign matters for mirrored models.
    mat3 m = mat3(aModel);
    mat3 cof = mat3(cross(m[1], m[2]), cross(m[2], m[0]), cross(m[0], m[1]));
    vNormal = (cof * aNormal) * sign(dot(m[0], cof[0]));
    vTangent = vec4(m * aTangent.xyz, aTangent.w);
    vUV = aUV;
    vColor = aColor;
    gl_Position = uViewProj * world;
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
