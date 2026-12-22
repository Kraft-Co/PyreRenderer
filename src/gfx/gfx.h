#pragma once
// The only interface the renderer has to the GPU. Nothing here exposes OpenGL types,
// so another back end can be written behind it.
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>

#include <pyre/types.h>

namespace pyre::gfx {

struct Caps {
    int maxTextureSize = 0;
    int maxArrayLayers = 0;
    float maxAnisotropy = 1.0f;
    bool floatRenderTargets = true;
    bool timerQuery = false;
    std::string renderer;
    std::string version;
};

enum class Format { RGBA8, SRGB8A8, RGBA16F, RGBA32F, RG16F, R16F, RG32UI, R32UI, Depth24, Depth32F };
enum class TextureType { Tex2D, Cube, Array };
enum class Filter { Nearest, Linear, Trilinear };
enum class Wrap { Repeat, Clamp, Mirror };

struct TextureDesc {
    TextureType type = TextureType::Tex2D;
    Format format = Format::RGBA8;
    int width = 1;
    int height = 1;
    int layers = 1;       // array layers
    int mips = 1;         // 0 = full chain
    Filter filter = Filter::Linear;
    Wrap wrapS = Wrap::Clamp;
    Wrap wrapT = Wrap::Clamp;
    bool depthCompare = false;
    float anisotropy = 1.0f;
};

struct Texture {
    std::uint32_t id = 0;
    TextureType type = TextureType::Tex2D;
    Format format = Format::RGBA8;
    int width = 0, height = 0, layers = 1, mips = 1;
};

enum class BufferKind { Vertex, Index, Uniform };
struct Buffer {
    std::uint32_t id = 0;
    BufferKind kind = BufferKind::Vertex;
    std::size_t size = 0;
};
struct VertexArray { std::uint32_t id = 0; };
struct Program { std::uint32_t id = 0; };
struct Framebuffer { std::uint32_t id = 0; };

struct Attribute {
    int location;
    int components;
    std::size_t offset;
};

enum class DepthTest { Off, Less, LessEqual, Equal };
enum class Cull { None, Back, Front };
enum class Blend { Off, Alpha, Add };

struct State {
    DepthTest depth = DepthTest::Off;
    bool depthWrite = true;
    Cull cull = Cull::None;
    Blend blend = Blend::Off;
    float offsetFactor = 0.0f;
    float offsetUnits = 0.0f;
};

/// Loads the API with a context current. Returns false and sets `error` if it is unusable.
bool init(ProcLoader loader, Caps& caps, std::string& error);

// Textures. `pixels` is tightly packed: RGBA8 for 8-bit formats, float RGBA/RG/R for float
// formats, 32-bit unsigned for integer formats.
Texture createTexture(const TextureDesc& desc, const void* pixels = nullptr);
void updateTexture(const Texture& t, int x, int y, int width, int height, const void* pixels);
void generateMips(const Texture& t);
void destroy(Texture& t);
void bindTexture(int unit, const Texture& t);

Buffer createBuffer(BufferKind kind, std::size_t size, const void* data, bool dynamic = false);
void updateBuffer(const Buffer& b, const void* data, std::size_t size);
void bindUniformBuffer(int binding, const Buffer& b);
void destroy(Buffer& b);

VertexArray createVertexArray(const Buffer& vertices, const Buffer* indices, std::size_t stride,
                              std::initializer_list<Attribute> attributes);
VertexArray createEmptyVertexArray();
void destroy(VertexArray& v);

/// Compiles and links. Sources get no `#version` line; one is added here.
Program createProgram(const char* vertexSource, const char* fragmentSource, const std::string& defines,
                      std::string& log);
void destroy(Program& p);
void useProgram(const Program& p);
void setInt(const Program& p, const char* name, int v);
void setFloat(const Program& p, const char* name, float v);
void setVec2(const Program& p, const char* name, float x, float y);
void setVec3(const Program& p, const char* name, const float* v, int count = 1);
void setVec4(const Program& p, const char* name, const float* v, int count = 1);
void setFloats(const Program& p, const char* name, const float* v, int count);
void setMat3(const Program& p, const char* name, const float* v);
void setMat4(const Program& p, const char* name, const float* v, int count = 1);
void setBlockBinding(const Program& p, const char* block, int binding);
void forgetProgramCache(const Program& p);

Framebuffer createFramebuffer();
void attachColor(const Framebuffer& f, const Texture& t, int level = 0, int layerOrFace = 0);
void attachDepth(const Framebuffer& f, const Texture& t, int layer = 0);
/// Marks a framebuffer that has no colour attachment.
void setDepthOnly(const Framebuffer& f);
bool isComplete(const Framebuffer& f);
void bindFramebuffer(const Framebuffer& f);
std::uint32_t currentFramebuffer();
void bindExternalFramebuffer(std::uint32_t id);
void destroy(Framebuffer& f);

void viewport(int x, int y, int width, int height);
void getViewport(int out[4]);
void setState(const State& s);
void clearColor(float r, float g, float b, float a);
void clearDepth();
/// Replaces the whole contents of a dynamic vertex buffer, growing it as needed.
void streamBuffer(Buffer& b, const void* data, std::size_t size);
/// Draws `instances` copies. Attributes 5..8 take one column-major 4x4 matrix per copy,
/// read from `matrices` starting at matrix number `first`.
void drawInstanced(const VertexArray& v, std::uint32_t indexCount, const Buffer& matrices, std::size_t first,
                   std::uint32_t instances);
void drawIndexed(const VertexArray& v, std::uint32_t indexCount, std::uint32_t firstIndex = 0);
void drawFullscreen(const VertexArray& emptyVao);
void readPixelsRGBA8(int x, int y, int width, int height, std::uint8_t* out);
void finish();

// GPU timing. Does nothing where timer queries are unavailable.
struct Timer {
    std::uint32_t queries[4] = {};
    int write = 0;
    int pending = 0;
    bool active = false;
    float lastMs = 0.0f;
};
void beginTimer(Timer& t);
void endTimer(Timer& t);
void destroy(Timer& t);

} // namespace pyre::gfx
