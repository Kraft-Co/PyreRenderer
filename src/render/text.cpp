// A tiny 5x7 pixel font for on-screen readouts. Each row is five bits, left pixel highest.
#include <algorithm>
#include <cctype>

#include "render/renderer_impl.h"

namespace pyre {
namespace {

struct Glyph {
    char c;
    std::uint8_t rows[7];
};

constexpr Glyph kFont[] = {
    {'0', {14, 17, 19, 21, 25, 17, 14}}, {'1', {4, 12, 4, 4, 4, 4, 14}},      {'2', {14, 17, 1, 2, 4, 8, 31}},
    {'3', {30, 1, 1, 14, 1, 1, 30}},     {'4', {2, 6, 10, 18, 31, 2, 2}},     {'5', {31, 16, 30, 1, 1, 17, 14}},
    {'6', {6, 8, 16, 30, 17, 17, 14}},   {'7', {31, 1, 2, 4, 8, 8, 8}},       {'8', {14, 17, 17, 14, 17, 17, 14}},
    {'9', {14, 17, 17, 15, 1, 2, 12}},   {'A', {14, 17, 17, 31, 17, 17, 17}}, {'B', {30, 17, 17, 30, 17, 17, 30}},
    {'C', {14, 17, 16, 16, 16, 17, 14}}, {'D', {30, 17, 17, 17, 17, 17, 30}}, {'E', {31, 16, 16, 30, 16, 16, 31}},
    {'F', {31, 16, 16, 30, 16, 16, 16}}, {'G', {14, 17, 16, 23, 17, 17, 15}}, {'H', {17, 17, 17, 31, 17, 17, 17}},
    {'I', {14, 4, 4, 4, 4, 4, 14}},      {'J', {7, 2, 2, 2, 2, 18, 12}},      {'K', {17, 18, 20, 24, 20, 18, 17}},
    {'L', {16, 16, 16, 16, 16, 16, 31}}, {'M', {17, 27, 21, 21, 17, 17, 17}}, {'N', {17, 25, 25, 21, 19, 19, 17}},
    {'O', {14, 17, 17, 17, 17, 17, 14}}, {'P', {30, 17, 17, 30, 16, 16, 16}}, {'Q', {14, 17, 17, 17, 21, 18, 13}},
    {'R', {30, 17, 17, 30, 20, 18, 17}}, {'S', {15, 16, 16, 14, 1, 1, 30}},   {'T', {31, 4, 4, 4, 4, 4, 4}},
    {'U', {17, 17, 17, 17, 17, 17, 14}}, {'V', {17, 17, 17, 17, 17, 10, 4}},  {'W', {17, 17, 17, 21, 21, 27, 17}},
    {'X', {17, 17, 10, 4, 10, 17, 17}},  {'Y', {17, 17, 10, 4, 4, 4, 4}},     {'Z', {31, 1, 2, 4, 8, 16, 31}},
    {'.', {0, 0, 0, 0, 0, 12, 12}},      {':', {0, 12, 12, 0, 12, 12, 0}},    {',', {0, 0, 0, 0, 12, 4, 8}},
    {'-', {0, 0, 0, 31, 0, 0, 0}},       {'+', {0, 4, 4, 31, 4, 4, 0}},       {'/', {1, 1, 2, 4, 8, 16, 16}},
    {'(', {2, 4, 8, 8, 8, 4, 2}},        {')', {8, 4, 2, 2, 2, 4, 8}},        {'%', {24, 25, 2, 4, 8, 19, 3}},
    {'=', {0, 0, 31, 0, 31, 0, 0}},
};

constexpr std::size_t kMaxQuads = 8192;

} // namespace

void Renderer::Impl::createTextResources() {
    std::vector<std::uint32_t> indices;
    indices.reserve(kMaxQuads * 6);
    for (std::uint32_t q = 0; q < kMaxQuads; ++q)
        for (const std::uint32_t k : {0u, 1u, 2u, 2u, 1u, 3u}) indices.push_back(q * 4 + k);
    textVertices = gfx::createBuffer(gfx::BufferKind::Vertex, kMaxQuads * 4 * sizeof(Vec2), nullptr, true);
    textIndices = gfx::createBuffer(gfx::BufferKind::Index, indices.size() * 4, indices.data());
    textVao = gfx::createVertexArray(textVertices, &textIndices, sizeof(Vec2), {{0, 2, 0}});
}

void Renderer::Impl::drawText(int x, int y, const std::string& text, int pixelSize) {
    const float s = static_cast<float>(std::max(pixelSize, 1));
    std::vector<Vec2> v;
    float cx = static_cast<float>(x), cy = static_cast<float>(y);
    for (const char raw : text) {
        if (raw == '\n') {
            cx = static_cast<float>(x);
            cy += 10 * s;
            continue;
        }
        const char c = static_cast<char>(std::toupper(static_cast<unsigned char>(raw)));
        for (const Glyph& g : kFont) {
            if (g.c != c) continue;
            for (int row = 0; row < 7; ++row)
                for (int col = 0; col < 5; ++col) {
                    if (!(g.rows[row] & (16 >> col)) || v.size() + 4 > kMaxQuads * 4) continue;
                    const float px = cx + static_cast<float>(col) * s, py = cy + static_cast<float>(row) * s;
                    v.insert(v.end(), {{px, py}, {px + s, py}, {px, py + s}, {px + s, py + s}});
                }
            break;
        }
        cx += 6 * s;
    }
    if (v.empty()) return;
    gfx::updateBuffer(textVertices, v.data(), v.size() * sizeof(Vec2));
    gfx::viewport(0, 0, width, height);
    gfx::setState({});
    gfx::useProgram(textProgram);
    gfx::setVec2(textProgram, "uScreen", static_cast<float>(width), static_cast<float>(height));
    const auto count = static_cast<std::uint32_t>(v.size() / 4 * 6);
    const float shadow[4] = {0, 0, 0, 1}, textColor[4] = {1, 1, 1, 1};
    gfx::setVec2(textProgram, "uOffset", s, s);
    gfx::setVec4(textProgram, "uColor", shadow);
    gfx::drawIndexed(textVao, count);
    gfx::setVec2(textProgram, "uOffset", 0, 0);
    gfx::setVec4(textProgram, "uColor", textColor);
    gfx::drawIndexed(textVao, count);
}

} // namespace pyre
