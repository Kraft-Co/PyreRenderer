#include "gfx/gfx.h"

#include <algorithm>
#include <cstring>
#include <unordered_map>

#include "gfx/gl_api.h"

namespace pyre::gfx {
namespace {

Caps g_caps;
std::unordered_map<std::uint64_t, std::unordered_map<std::string, int>> g_uniforms;

struct FormatInfo {
    gl::Enum internal, format, type;
};

FormatInfo formatInfo(Format f) {
    switch (f) {
    case Format::RGBA8: return {gl::RGBA8, gl::RGBA, gl::UNSIGNED_BYTE};
    case Format::SRGB8A8: return {gl::SRGB8_ALPHA8, gl::RGBA, gl::UNSIGNED_BYTE};
    case Format::RGBA16F: return {gl::RGBA16F, gl::RGBA, gl::FLOAT_};
    case Format::RGBA32F: return {gl::RGBA32F, gl::RGBA, gl::FLOAT_};
    case Format::RG16F: return {gl::RG16F, gl::RG, gl::FLOAT_};
    case Format::R16F: return {gl::R16F, gl::RED, gl::FLOAT_};
    case Format::RG32UI: return {gl::RG32UI, gl::RG_INTEGER, gl::UNSIGNED_INT};
    case Format::R32UI: return {gl::R32UI, gl::RED_INTEGER, gl::UNSIGNED_INT};
    case Format::Depth24: return {gl::DEPTH_COMPONENT24, gl::DEPTH_COMPONENT, gl::UNSIGNED_INT};
    case Format::Depth32F: return {gl::DEPTH_COMPONENT32F, gl::DEPTH_COMPONENT, gl::FLOAT_};
    }
    return {gl::RGBA8, gl::RGBA, gl::UNSIGNED_BYTE};
}

gl::Enum target(TextureType t) {
    switch (t) {
    case TextureType::Cube: return gl::TEXTURE_CUBE_MAP;
    case TextureType::Array: return gl::TEXTURE_2D_ARRAY;
    default: return gl::TEXTURE_2D;
    }
}

gl::Enum bufferTarget(BufferKind k) {
    switch (k) {
    case BufferKind::Index: return gl::ELEMENT_ARRAY_BUFFER;
    case BufferKind::Uniform: return gl::UNIFORM_BUFFER;
    default: return gl::ARRAY_BUFFER;
    }
}

int mipCount(int w, int h) {
    int n = 1;
    for (int s = std::max(w, h); s > 1; s >>= 1) ++n;
    return n;
}

int uniform(const Program& p, const char* name) {
    auto& cache = g_uniforms[p.id];
    auto it = cache.find(name);
    if (it != cache.end()) return it->second;
    const int loc = gl::GetUniformLocation(p.id, name);
    cache.emplace(name, loc);
    return loc;
}

gl::Uint compile(gl::Enum stage, const std::string& source, std::string& log) {
    const gl::Uint s = gl::CreateShader(stage);
    const char* text = source.c_str();
    gl::ShaderSource(s, 1, &text, nullptr);
    gl::CompileShader(s);
    gl::Int ok = 0;
    gl::GetShaderiv(s, gl::COMPILE_STATUS, &ok);
    if (!ok) {
        gl::Int len = 0;
        gl::GetShaderiv(s, gl::INFO_LOG_LENGTH, &len);
        std::string info(static_cast<std::size_t>(std::max(len, 1)), '\0');
        gl::GetShaderInfoLog(s, len, nullptr, info.data());
        log += info;
        gl::DeleteShader(s);
        return 0;
    }
    return s;
}

std::string shaderHeader(bool fragment) {
#if defined(__EMSCRIPTEN__)
    std::string h = "#version 300 es\nprecision highp float;\nprecision highp int;\n"
                    "precision highp sampler2D;\nprecision highp samplerCube;\n"
                    "precision highp sampler2DArray;\nprecision highp sampler2DArrayShadow;\n"
                    "precision highp usampler2D;\n#define PYRE_ES 1\n";
#else
    std::string h = "#version 330 core\n";
#endif
    h += fragment ? "#define PYRE_FRAGMENT 1\n" : "#define PYRE_VERTEX 1\n";
    return h;
}

} // namespace

bool init(ProcLoader loader, Caps& caps, std::string& error) {
    if (const char* missing = gl::load(loader)) {
        error = std::string("OpenGL function not available: ") + missing +
                " (an OpenGL 3.3 or WebGL 2 context must be current)";
        return false;
    }
    g_uniforms.clear();
    const auto str = [](gl::Enum e) {
        const gl::Ubyte* s = gl::GetString(e);
        return s ? std::string(reinterpret_cast<const char*>(s)) : std::string();
    };
    caps = Caps{};
    caps.renderer = str(gl::RENDERER);
    caps.version = str(gl::VERSION);
    if (caps.version.empty()) {
        error = "no current OpenGL context";
        return false;
    }
#if !defined(__EMSCRIPTEN__)
    if (caps.version.size() < 3 || caps.version[0] < '3' || (caps.version[0] == '3' && caps.version[2] < '3')) {
        error = "OpenGL 3.3 is required, context is " + caps.version;
        return false;
    }
#endif
    gl::GetIntegerv(gl::MAX_TEXTURE_SIZE, &caps.maxTextureSize);
    gl::GetIntegerv(gl::MAX_ARRAY_TEXTURE_LAYERS, &caps.maxArrayLayers);

    bool aniso = false, colorFloat = false;
    gl::Int count = 0;
    gl::GetIntegerv(gl::NUM_EXTENSIONS, &count);
    for (gl::Int i = 0; i < count; ++i) {
        const gl::Ubyte* e = gl::GetStringi(gl::EXTENSIONS, static_cast<gl::Uint>(i));
        if (!e) continue;
        const char* name = reinterpret_cast<const char*>(e);
        if (std::strstr(name, "texture_filter_anisotropic")) aniso = true;
        if (std::strstr(name, "color_buffer_float")) colorFloat = true;
    }
    if (aniso) gl::GetFloatv(gl::MAX_TEXTURE_MAX_ANISOTROPY, &caps.maxAnisotropy);
#if defined(__EMSCRIPTEN__)
    caps.floatRenderTargets = colorFloat;
    caps.timerQuery = false;
#else
    static_cast<void>(colorFloat);
    caps.floatRenderTargets = true;
    caps.timerQuery = true;
    gl::Enable(gl::TEXTURE_CUBE_MAP_SEAMLESS);
#endif
    gl::PixelStorei(gl::UNPACK_ALIGNMENT, 1);
    gl::PixelStorei(gl::PACK_ALIGNMENT, 1);
    while (gl::GetError() != gl::NO_ERROR_) {
    }
    g_caps = caps;
    return true;
}

Texture createTexture(const TextureDesc& d, const void* pixels) {
    Texture t;
    t.type = d.type;
    t.format = d.format;
    t.width = std::max(d.width, 1);
    t.height = std::max(d.height, 1);
    t.layers = std::max(d.layers, 1);
    t.mips = d.mips == 0 ? mipCount(t.width, t.height) : d.mips;
    const FormatInfo f = formatInfo(d.format);
    const gl::Enum tg = target(d.type);
    gl::GenTextures(1, &t.id);
    gl::ActiveTexture(gl::TEXTURE0);
    gl::BindTexture(tg, t.id);
    for (int level = 0; level < t.mips; ++level) {
        const int w = std::max(t.width >> level, 1);
        const int h = std::max(t.height >> level, 1);
        const void* data = level == 0 ? pixels : nullptr;
        if (d.type == TextureType::Array) {
            gl::TexImage3D(tg, level, static_cast<gl::Int>(f.internal), w, h, t.layers, 0, f.format, f.type, data);
        } else if (d.type == TextureType::Cube) {
            for (unsigned face = 0; face < 6; ++face)
                gl::TexImage2D(gl::TEXTURE_CUBE_MAP_POSITIVE_X + face, level, static_cast<gl::Int>(f.internal), w, h,
                               0, f.format, f.type, nullptr);
        } else {
            gl::TexImage2D(tg, level, static_cast<gl::Int>(f.internal), w, h, 0, f.format, f.type, data);
        }
    }
    gl::Enum minF = gl::LINEAR, magF = gl::LINEAR;
    if (d.filter == Filter::Nearest) {
        minF = t.mips > 1 ? gl::NEAREST_MIPMAP_NEAREST : gl::NEAREST;
        magF = gl::NEAREST;
    } else if (d.filter == Filter::Trilinear) {
        minF = t.mips > 1 ? gl::LINEAR_MIPMAP_LINEAR : gl::LINEAR;
    } else if (t.mips > 1) {
        minF = gl::LINEAR_MIPMAP_NEAREST;
    }
    const auto wrap = [](Wrap w) {
        return static_cast<gl::Int>(w == Wrap::Repeat ? gl::REPEAT
                                    : w == Wrap::Mirror ? gl::MIRRORED_REPEAT
                                                        : gl::CLAMP_TO_EDGE);
    };
    gl::TexParameteri(tg, gl::TEXTURE_MIN_FILTER, static_cast<gl::Int>(minF));
    gl::TexParameteri(tg, gl::TEXTURE_MAG_FILTER, static_cast<gl::Int>(magF));
    gl::TexParameteri(tg, gl::TEXTURE_WRAP_S, wrap(d.wrapS));
    gl::TexParameteri(tg, gl::TEXTURE_WRAP_T, wrap(d.wrapT));
    gl::TexParameteri(tg, gl::TEXTURE_MAX_LEVEL, t.mips - 1);
    if (d.depthCompare) {
        gl::TexParameteri(tg, gl::TEXTURE_COMPARE_MODE, static_cast<gl::Int>(gl::COMPARE_REF_TO_TEXTURE));
        gl::TexParameteri(tg, gl::TEXTURE_COMPARE_FUNC, static_cast<gl::Int>(gl::LEQUAL));
    }
    if (d.anisotropy > 1.0f && g_caps.maxAnisotropy > 1.0f)
        gl::TexParameterf(tg, gl::TEXTURE_MAX_ANISOTROPY, std::min(d.anisotropy, g_caps.maxAnisotropy));
    return t;
}

void updateTexture(const Texture& t, int x, int y, int width, int height, const void* pixels) {
    const FormatInfo f = formatInfo(t.format);
    gl::ActiveTexture(gl::TEXTURE0);
    gl::BindTexture(gl::TEXTURE_2D, t.id);
    gl::TexSubImage2D(gl::TEXTURE_2D, 0, x, y, width, height, f.format, f.type, pixels);
}

void generateMips(const Texture& t) {
    gl::ActiveTexture(gl::TEXTURE0);
    gl::BindTexture(target(t.type), t.id);
    gl::GenerateMipmap(target(t.type));
}

void destroy(Texture& t) {
    if (t.id) gl::DeleteTextures(1, &t.id);
    t = Texture{};
}

void bindTexture(int unit, const Texture& t) {
    gl::ActiveTexture(gl::TEXTURE0 + static_cast<gl::Enum>(unit));
    gl::BindTexture(target(t.type), t.id);
}

Buffer createBuffer(BufferKind kind, std::size_t size, const void* data, bool dynamic) {
    Buffer b;
    b.kind = kind;
    b.size = size;
    gl::GenBuffers(1, &b.id);
    gl::BindVertexArray(0);
    gl::BindBuffer(bufferTarget(kind), b.id);
    gl::BufferData(bufferTarget(kind), static_cast<gl::Sizeiptr>(size), data,
                   dynamic ? gl::DYNAMIC_DRAW : gl::STATIC_DRAW);
    return b;
}

void updateBuffer(const Buffer& b, const void* data, std::size_t size) {
    gl::BindVertexArray(0);
    gl::BindBuffer(bufferTarget(b.kind), b.id);
    gl::BufferSubData(bufferTarget(b.kind), 0, static_cast<gl::Sizeiptr>(std::min(size, b.size)), data);
}

void bindUniformBuffer(int binding, const Buffer& b) {
    gl::BindBufferBase(gl::UNIFORM_BUFFER, static_cast<gl::Uint>(binding), b.id);
}

void destroy(Buffer& b) {
    if (b.id) gl::DeleteBuffers(1, &b.id);
    b = Buffer{};
}

VertexArray createVertexArray(const Buffer& vertices, const Buffer* indices, std::size_t stride,
                              std::initializer_list<Attribute> attributes) {
    VertexArray v;
    gl::GenVertexArrays(1, &v.id);
    gl::BindVertexArray(v.id);
    gl::BindBuffer(gl::ARRAY_BUFFER, vertices.id);
    for (const Attribute& a : attributes) {
        gl::EnableVertexAttribArray(static_cast<gl::Uint>(a.location));
        gl::VertexAttribPointer(static_cast<gl::Uint>(a.location), a.components, gl::FLOAT_, 0,
                                static_cast<gl::Sizei>(stride), reinterpret_cast<const void*>(a.offset));
    }
    if (indices) gl::BindBuffer(gl::ELEMENT_ARRAY_BUFFER, indices->id);
    gl::BindVertexArray(0);
    return v;
}

VertexArray createEmptyVertexArray() {
    VertexArray v;
    gl::GenVertexArrays(1, &v.id);
    return v;
}

void destroy(VertexArray& v) {
    if (v.id) gl::DeleteVertexArrays(1, &v.id);
    v = VertexArray{};
}

Program createProgram(const char* vertexSource, const char* fragmentSource, const std::string& defines,
                      std::string& log) {
    Program p;
    const gl::Uint vs = compile(gl::VERTEX_SHADER, shaderHeader(false) + defines + vertexSource, log);
    const gl::Uint fs = compile(gl::FRAGMENT_SHADER, shaderHeader(true) + defines + fragmentSource, log);
    if (vs && fs) {
        p.id = gl::CreateProgram();
        gl::AttachShader(p.id, vs);
        gl::AttachShader(p.id, fs);
        gl::LinkProgram(p.id);
        gl::Int ok = 0;
        gl::GetProgramiv(p.id, gl::LINK_STATUS, &ok);
        if (!ok) {
            gl::Int len = 0;
            gl::GetProgramiv(p.id, gl::INFO_LOG_LENGTH, &len);
            std::string info(static_cast<std::size_t>(std::max(len, 1)), '\0');
            gl::GetProgramInfoLog(p.id, len, nullptr, info.data());
            log += info;
            gl::DeleteProgram(p.id);
            p.id = 0;
        }
    }
    if (vs) gl::DeleteShader(vs);
    if (fs) gl::DeleteShader(fs);
    return p;
}

void forgetProgramCache(const Program& p) { g_uniforms.erase(p.id); }

void destroy(Program& p) {
    if (p.id) {
        forgetProgramCache(p);
        gl::DeleteProgram(p.id);
    }
    p = Program{};
}

void useProgram(const Program& p) { gl::UseProgram(p.id); }
void setInt(const Program& p, const char* name, int v) { gl::Uniform1i(uniform(p, name), v); }
void setFloat(const Program& p, const char* name, float v) { gl::Uniform1f(uniform(p, name), v); }
void setVec2(const Program& p, const char* name, float x, float y) { gl::Uniform2f(uniform(p, name), x, y); }
void setVec3(const Program& p, const char* name, const float* v, int count) {
    gl::Uniform3fv(uniform(p, name), count, v);
}
void setVec4(const Program& p, const char* name, const float* v, int count) {
    gl::Uniform4fv(uniform(p, name), count, v);
}
void setFloats(const Program& p, const char* name, const float* v, int count) {
    gl::Uniform1fv(uniform(p, name), count, v);
}
void setMat3(const Program& p, const char* name, const float* v) {
    gl::UniformMatrix3fv(uniform(p, name), 1, 0, v);
}
void setMat4(const Program& p, const char* name, const float* v, int count) {
    gl::UniformMatrix4fv(uniform(p, name), count, 0, v);
}
void setBlockBinding(const Program& p, const char* block, int binding) {
    const gl::Uint i = gl::GetUniformBlockIndex(p.id, block);
    if (i != gl::INVALID_INDEX) gl::UniformBlockBinding(p.id, i, static_cast<gl::Uint>(binding));
}

Framebuffer createFramebuffer() {
    Framebuffer f;
    gl::GenFramebuffers(1, &f.id);
    return f;
}

void attachColor(const Framebuffer& f, const Texture& t, int level, int layerOrFace) {
    gl::BindFramebuffer(gl::FRAMEBUFFER, f.id);
    if (t.type == TextureType::Array) {
        gl::FramebufferTextureLayer(gl::FRAMEBUFFER, gl::COLOR_ATTACHMENT0, t.id, level, layerOrFace);
    } else {
        const gl::Enum tg = t.type == TextureType::Cube
                                ? gl::TEXTURE_CUBE_MAP_POSITIVE_X + static_cast<gl::Enum>(layerOrFace)
                                : gl::TEXTURE_2D;
        gl::FramebufferTexture2D(gl::FRAMEBUFFER, gl::COLOR_ATTACHMENT0, tg, t.id, level);
    }
}

void attachDepth(const Framebuffer& f, const Texture& t, int layer) {
    gl::BindFramebuffer(gl::FRAMEBUFFER, f.id);
    if (t.type == TextureType::Array)
        gl::FramebufferTextureLayer(gl::FRAMEBUFFER, gl::DEPTH_ATTACHMENT, t.id, 0, layer);
    else
        gl::FramebufferTexture2D(gl::FRAMEBUFFER, gl::DEPTH_ATTACHMENT, gl::TEXTURE_2D, t.id, 0);
}

void setDepthOnly(const Framebuffer& f) {
    gl::BindFramebuffer(gl::FRAMEBUFFER, f.id);
    const gl::Enum none = 0;
    gl::DrawBuffers(1, &none);
}

bool isComplete(const Framebuffer& f) {
    gl::BindFramebuffer(gl::FRAMEBUFFER, f.id);
    return gl::CheckFramebufferStatus(gl::FRAMEBUFFER) == gl::FRAMEBUFFER_COMPLETE;
}

void bindFramebuffer(const Framebuffer& f) { gl::BindFramebuffer(gl::FRAMEBUFFER, f.id); }

std::uint32_t currentFramebuffer() {
    gl::Int id = 0;
    gl::GetIntegerv(gl::FRAMEBUFFER_BINDING, &id);
    return static_cast<std::uint32_t>(id);
}

void bindExternalFramebuffer(std::uint32_t id) { gl::BindFramebuffer(gl::FRAMEBUFFER, id); }

void destroy(Framebuffer& f) {
    if (f.id) gl::DeleteFramebuffers(1, &f.id);
    f = Framebuffer{};
}

void viewport(int x, int y, int width, int height) { gl::Viewport(x, y, width, height); }
void getViewport(int out[4]) { gl::GetIntegerv(gl::VIEWPORT, out); }

void setState(const State& s) {
    if (s.depth == DepthTest::Off) {
        gl::Disable(gl::DEPTH_TEST);
    } else {
        gl::Enable(gl::DEPTH_TEST);
        gl::DepthFunc(s.depth == DepthTest::Less      ? gl::LESS
                      : s.depth == DepthTest::Equal   ? gl::EQUAL
                                                      : gl::LEQUAL);
    }
    gl::DepthMask(s.depthWrite ? 1 : 0);
    if (s.cull == Cull::None) {
        gl::Disable(gl::CULL_FACE);
    } else {
        gl::Enable(gl::CULL_FACE);
        gl::CullFace(s.cull == Cull::Back ? gl::BACK : gl::FRONT);
    }
    if (s.blend == Blend::Off) {
        gl::Disable(gl::BLEND);
    } else {
        gl::Enable(gl::BLEND);
        if (s.blend == Blend::Alpha) gl::BlendFunc(gl::SRC_ALPHA, gl::ONE_MINUS_SRC_ALPHA);
        else gl::BlendFunc(gl::ONE, gl::ONE);
    }
    if (s.offsetFactor != 0.0f || s.offsetUnits != 0.0f) {
        gl::Enable(gl::POLYGON_OFFSET_FILL);
        gl::PolygonOffset(s.offsetFactor, s.offsetUnits);
    } else {
        gl::Disable(gl::POLYGON_OFFSET_FILL);
    }
    gl::Disable(gl::SCISSOR_TEST);
}

void clearColor(float r, float g, float b, float a) {
    gl::ClearColor(r, g, b, a);
    gl::Clear(gl::COLOR_BUFFER_BIT);
}

void clearDepth() {
    gl::DepthMask(1);
    gl::Clear(gl::DEPTH_BUFFER_BIT);
}

void streamBuffer(Buffer& b, const void* data, std::size_t size) {
    if (!b.id) {
        gl::GenBuffers(1, &b.id);
        b.kind = BufferKind::Vertex;
    }
    b.size = size;
    gl::BindVertexArray(0);
    gl::BindBuffer(gl::ARRAY_BUFFER, b.id);
    gl::BufferData(gl::ARRAY_BUFFER, static_cast<gl::Sizeiptr>(size), data, gl::DYNAMIC_DRAW);
}

void drawInstanced(const VertexArray& v, std::uint32_t indexCount, const Buffer& matrices, std::size_t first,
                   std::uint32_t instances) {
    gl::BindVertexArray(v.id);
    gl::BindBuffer(gl::ARRAY_BUFFER, matrices.id);
    for (gl::Uint column = 0; column < 4; ++column) {
        gl::EnableVertexAttribArray(5 + column);
        gl::VertexAttribPointer(5 + column, 4, gl::FLOAT_, 0, 64,
                                reinterpret_cast<const void*>(first * 64 + column * 16));
        gl::VertexAttribDivisor(5 + column, 1);
    }
    gl::DrawElementsInstanced(gl::TRIANGLES, static_cast<gl::Sizei>(indexCount), gl::UNSIGNED_INT, nullptr,
                              static_cast<gl::Sizei>(instances));
}

void drawIndexed(const VertexArray& v, std::uint32_t indexCount, std::uint32_t firstIndex) {
    gl::BindVertexArray(v.id);
    gl::DrawElements(gl::TRIANGLES, static_cast<gl::Sizei>(indexCount), gl::UNSIGNED_INT,
                     reinterpret_cast<const void*>(static_cast<std::uintptr_t>(firstIndex) * 4));
}

void drawFullscreen(const VertexArray& emptyVao) {
    gl::BindVertexArray(emptyVao.id);
    gl::DrawArrays(gl::TRIANGLES, 0, 3);
}

void readPixelsRGBA8(int x, int y, int width, int height, std::uint8_t* out) {
    gl::ReadPixels(x, y, width, height, gl::RGBA, gl::UNSIGNED_BYTE, out);
}

void finish() { gl::Finish(); }

void beginTimer(Timer& t) {
    if (!g_caps.timerQuery) return;
    if (!t.queries[0]) gl::GenQueries(4, t.queries);
    if (t.pending == 4) return;
    gl::BeginQuery(gl::TIME_ELAPSED, t.queries[t.write]);
    t.active = true;
}

void endTimer(Timer& t) {
    if (!g_caps.timerQuery) return;
    if (t.active) {
        gl::EndQuery(gl::TIME_ELAPSED);
        t.active = false;
        t.write = (t.write + 1) % 4;
        ++t.pending;
    }
    while (t.pending > 0) {
        const int read = (t.write - t.pending + 4) % 4;
        gl::Uint ready = 0;
        gl::GetQueryObjectuiv(t.queries[read], gl::QUERY_RESULT_AVAILABLE, &ready);
        if (!ready) break;
        gl::Uint ns = 0;
        gl::GetQueryObjectuiv(t.queries[read], gl::QUERY_RESULT, &ns);
        t.lastMs = static_cast<float>(ns) / 1.0e6f;
        --t.pending;
    }
}

void destroy(Timer& t) {
    if (t.queries[0]) gl::DeleteQueries(4, t.queries);
    t = Timer{};
}

} // namespace pyre::gfx
