#pragma once
// Private OpenGL declarations: types, the constants Pyre uses, and the function table.
// Values come from the Khronos OpenGL 3.3 and OpenGL ES 3.0 specifications.
#include <cstddef>
#include <cstdint>

#include <pyre/types.h>

#if defined(_WIN32)
#define PYRE_GLAPI __stdcall
#else
#define PYRE_GLAPI
#endif

namespace pyre::gfx::gl {

using Enum = unsigned int;
using Bool = unsigned char;
using Bitfield = unsigned int;
using Int = int;
using Uint = unsigned int;
using Sizei = int;
using Float = float;
using Char = char;
using Ubyte = unsigned char;
using Intptr = std::ptrdiff_t;
using Sizeiptr = std::ptrdiff_t;
using Uint64 = std::uint64_t;

constexpr Enum FALSE_ = 0, TRUE_ = 1, NO_ERROR_ = 0;
constexpr Bitfield DEPTH_BUFFER_BIT = 0x100, COLOR_BUFFER_BIT = 0x4000;
constexpr Enum TRIANGLES = 0x0004;
constexpr Enum LESS = 0x0201, EQUAL = 0x0202, LEQUAL = 0x0203, ALWAYS = 0x0207;
constexpr Enum ONE = 1, SRC_ALPHA = 0x0302, ONE_MINUS_SRC_ALPHA = 0x0303;
constexpr Enum FRONT = 0x0404, BACK = 0x0405;
constexpr Enum CULL_FACE = 0x0B44, DEPTH_TEST = 0x0B71, BLEND = 0x0BE2, SCISSOR_TEST = 0x0C11;
constexpr Enum POLYGON_OFFSET_FILL = 0x8037;
constexpr Enum VIEWPORT = 0x0BA2;
constexpr Enum UNPACK_ALIGNMENT = 0x0CF5, PACK_ALIGNMENT = 0x0D05;
constexpr Enum MAX_TEXTURE_SIZE = 0x0D33, MAX_ARRAY_TEXTURE_LAYERS = 0x88FF;
constexpr Enum TEXTURE_2D = 0x0DE1, TEXTURE_CUBE_MAP = 0x8513, TEXTURE_2D_ARRAY = 0x8C1A;
constexpr Enum TEXTURE_CUBE_MAP_POSITIVE_X = 0x8515;
constexpr Enum BYTE_ = 0x1400, UNSIGNED_BYTE = 0x1401, UNSIGNED_SHORT = 0x1403, INT_ = 0x1404;
constexpr Enum UNSIGNED_INT = 0x1405, FLOAT_ = 0x1406, HALF_FLOAT = 0x140B;
constexpr Enum DEPTH_COMPONENT = 0x1902, RED = 0x1903, RGBA = 0x1908, RG = 0x8227;
constexpr Enum RED_INTEGER = 0x8D94, RG_INTEGER = 0x8228;
constexpr Enum RGBA8 = 0x8058, SRGB8_ALPHA8 = 0x8C43, RGBA16F = 0x881A, RGBA32F = 0x8814;
constexpr Enum RG16F = 0x822F, R16F = 0x822D, RG32UI = 0x823C, R32UI = 0x8236;
constexpr Enum DEPTH_COMPONENT24 = 0x81A6, DEPTH_COMPONENT32F = 0x8CAC;
constexpr Enum VENDOR = 0x1F00, RENDERER = 0x1F01, VERSION = 0x1F02, EXTENSIONS = 0x1F03;
constexpr Enum NUM_EXTENSIONS = 0x821D;
constexpr Enum NEAREST = 0x2600, LINEAR = 0x2601;
constexpr Enum NEAREST_MIPMAP_NEAREST = 0x2700, LINEAR_MIPMAP_NEAREST = 0x2701;
constexpr Enum LINEAR_MIPMAP_LINEAR = 0x2703;
constexpr Enum TEXTURE_MAG_FILTER = 0x2800, TEXTURE_MIN_FILTER = 0x2801;
constexpr Enum TEXTURE_WRAP_S = 0x2802, TEXTURE_WRAP_T = 0x2803, TEXTURE_WRAP_R = 0x8072;
constexpr Enum REPEAT = 0x2901, CLAMP_TO_EDGE = 0x812F, MIRRORED_REPEAT = 0x8370;
constexpr Enum TEXTURE_BASE_LEVEL = 0x813C, TEXTURE_MAX_LEVEL = 0x813D;
constexpr Enum TEXTURE_COMPARE_MODE = 0x884C, TEXTURE_COMPARE_FUNC = 0x884D;
constexpr Enum COMPARE_REF_TO_TEXTURE = 0x884E;
constexpr Enum TEXTURE_MAX_ANISOTROPY = 0x84FE, MAX_TEXTURE_MAX_ANISOTROPY = 0x84FF;
constexpr Enum TEXTURE_CUBE_MAP_SEAMLESS = 0x884F;
constexpr Enum TEXTURE0 = 0x84C0;
constexpr Enum ARRAY_BUFFER = 0x8892, ELEMENT_ARRAY_BUFFER = 0x8893, UNIFORM_BUFFER = 0x8A11;
constexpr Enum STATIC_DRAW = 0x88E4, DYNAMIC_DRAW = 0x88E8;
constexpr Enum FRAGMENT_SHADER = 0x8B30, VERTEX_SHADER = 0x8B31;
constexpr Enum COMPILE_STATUS = 0x8B81, LINK_STATUS = 0x8B82, INFO_LOG_LENGTH = 0x8B84;
constexpr Enum FRAMEBUFFER = 0x8D40, FRAMEBUFFER_BINDING = 0x8CA6, FRAMEBUFFER_COMPLETE = 0x8CD5;
constexpr Enum COLOR_ATTACHMENT0 = 0x8CE0, DEPTH_ATTACHMENT = 0x8D00;
constexpr Uint INVALID_INDEX = 0xFFFFFFFFu;
constexpr Enum TIME_ELAPSED = 0x88BF, QUERY_RESULT = 0x8866, QUERY_RESULT_AVAILABLE = 0x8867;

// X(required, return type, name, parameters)
#define PYRE_GL_FUNCTIONS(X)                                                                          \
    X(true, void, ActiveTexture, (Enum))                                                            \
    X(true, void, AttachShader, (Uint, Uint))                                                       \
    X(true, void, BeginQuery, (Enum, Uint))                                                         \
    X(true, void, BindBuffer, (Enum, Uint))                                                         \
    X(true, void, BindBufferBase, (Enum, Uint, Uint))                                               \
    X(true, void, BindFramebuffer, (Enum, Uint))                                                    \
    X(true, void, BindTexture, (Enum, Uint))                                                        \
    X(true, void, BindVertexArray, (Uint))                                                          \
    X(true, void, BlendFunc, (Enum, Enum))                                                          \
    X(true, void, BufferData, (Enum, Sizeiptr, const void*, Enum))                                  \
    X(true, void, BufferSubData, (Enum, Intptr, Sizeiptr, const void*))                             \
    X(true, Enum, CheckFramebufferStatus, (Enum))                                                   \
    X(true, void, Clear, (Bitfield))                                                                \
    X(true, void, ClearColor, (Float, Float, Float, Float))                                         \
    X(true, void, CompileShader, (Uint))                                                            \
    X(true, Uint, CreateProgram, ())                                                                \
    X(true, Uint, CreateShader, (Enum))                                                             \
    X(true, void, CullFace, (Enum))                                                                 \
    X(true, void, DeleteBuffers, (Sizei, const Uint*))                                              \
    X(true, void, DeleteFramebuffers, (Sizei, const Uint*))                                         \
    X(true, void, DeleteProgram, (Uint))                                                            \
    X(true, void, DeleteQueries, (Sizei, const Uint*))                                              \
    X(true, void, DeleteShader, (Uint))                                                             \
    X(true, void, DeleteTextures, (Sizei, const Uint*))                                             \
    X(true, void, DeleteVertexArrays, (Sizei, const Uint*))                                         \
    X(true, void, DepthFunc, (Enum))                                                                \
    X(true, void, DepthMask, (Bool))                                                                \
    X(true, void, Disable, (Enum))                                                                  \
    X(true, void, DrawArrays, (Enum, Int, Sizei))                                                   \
    X(true, void, DrawBuffers, (Sizei, const Enum*))                                                \
    X(true, void, DrawElements, (Enum, Sizei, Enum, const void*))                                   \
    X(true, void, DrawElementsInstanced, (Enum, Sizei, Enum, const void*, Sizei))                   \
    X(true, void, VertexAttribDivisor, (Uint, Uint))                                                \
    X(true, void, Enable, (Enum))                                                                   \
    X(true, void, EnableVertexAttribArray, (Uint))                                                  \
    X(true, void, EndQuery, (Enum))                                                                 \
    X(true, void, Finish, ())                                                                       \
    X(true, void, FramebufferTexture2D, (Enum, Enum, Enum, Uint, Int))                              \
    X(true, void, FramebufferTextureLayer, (Enum, Enum, Uint, Int, Int))                            \
    X(true, void, GenBuffers, (Sizei, Uint*))                                                       \
    X(true, void, GenFramebuffers, (Sizei, Uint*))                                                  \
    X(true, void, GenQueries, (Sizei, Uint*))                                                       \
    X(true, void, GenTextures, (Sizei, Uint*))                                                      \
    X(true, void, GenVertexArrays, (Sizei, Uint*))                                                  \
    X(true, void, GenerateMipmap, (Enum))                                                           \
    X(true, Enum, GetError, ())                                                                     \
    X(true, void, GetFloatv, (Enum, Float*))                                                        \
    X(true, void, GetIntegerv, (Enum, Int*))                                                        \
    X(true, void, GetProgramInfoLog, (Uint, Sizei, Sizei*, Char*))                                  \
    X(true, void, GetProgramiv, (Uint, Enum, Int*))                                                 \
    X(true, void, GetQueryObjectuiv, (Uint, Enum, Uint*))                                           \
    X(true, void, GetShaderInfoLog, (Uint, Sizei, Sizei*, Char*))                                   \
    X(true, void, GetShaderiv, (Uint, Enum, Int*))                                                  \
    X(true, const Ubyte*, GetString, (Enum))                                                        \
    X(true, const Ubyte*, GetStringi, (Enum, Uint))                                                 \
    X(true, Uint, GetUniformBlockIndex, (Uint, const Char*))                                        \
    X(true, Int, GetUniformLocation, (Uint, const Char*))                                           \
    X(true, void, LinkProgram, (Uint))                                                              \
    X(true, void, PixelStorei, (Enum, Int))                                                         \
    X(true, void, PolygonOffset, (Float, Float))                                                    \
    X(true, void, ReadPixels, (Int, Int, Sizei, Sizei, Enum, Enum, void*))                          \
    X(true, void, ShaderSource, (Uint, Sizei, const Char* const*, const Int*))                      \
    X(true, void, TexImage2D, (Enum, Int, Int, Sizei, Sizei, Int, Enum, Enum, const void*))         \
    X(true, void, TexImage3D, (Enum, Int, Int, Sizei, Sizei, Sizei, Int, Enum, Enum, const void*))  \
    X(true, void, TexParameterf, (Enum, Enum, Float))                                               \
    X(true, void, TexParameteri, (Enum, Enum, Int))                                                 \
    X(true, void, TexSubImage2D, (Enum, Int, Int, Int, Sizei, Sizei, Enum, Enum, const void*))      \
    X(true, void, Uniform1f, (Int, Float))                                                          \
    X(true, void, Uniform1fv, (Int, Sizei, const Float*))                                           \
    X(true, void, Uniform1i, (Int, Int))                                                            \
    X(true, void, Uniform2f, (Int, Float, Float))                                                   \
    X(true, void, Uniform3f, (Int, Float, Float, Float))                                            \
    X(true, void, Uniform3fv, (Int, Sizei, const Float*))                                           \
    X(true, void, Uniform4f, (Int, Float, Float, Float, Float))                                     \
    X(true, void, Uniform4fv, (Int, Sizei, const Float*))                                           \
    X(true, void, UniformBlockBinding, (Uint, Uint, Uint))                                          \
    X(true, void, UniformMatrix3fv, (Int, Sizei, Bool, const Float*))                               \
    X(true, void, UniformMatrix4fv, (Int, Sizei, Bool, const Float*))                               \
    X(true, void, UseProgram, (Uint))                                                               \
    X(true, void, VertexAttribPointer, (Uint, Int, Enum, Bool, Sizei, const void*))                 \
    X(true, void, Viewport, (Int, Int, Sizei, Sizei))

#define PYRE_GL_DECLARE(req, ret, name, args) \
    using PFN_##name = ret(PYRE_GLAPI*) args; \
    extern PFN_##name name;
PYRE_GL_FUNCTIONS(PYRE_GL_DECLARE)
#undef PYRE_GL_DECLARE

/// Fills the function table. A null loader uses the platform's own lookup.
/// On failure returns the name of the first missing function, otherwise nullptr.
const char* load(ProcLoader loader);

} // namespace pyre::gfx::gl
