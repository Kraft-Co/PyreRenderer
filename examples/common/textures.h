#pragma once
// Textures drawn in code for the city scene.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <random>
#include <string>
#include <vector>

#include <pyre/renderer.h>

namespace textures {

struct Pixels {
    int w, h;
    std::vector<std::uint8_t> rgba;
    Pixels(int width, int height) : w(width), h(height), rgba(static_cast<std::size_t>(width * height * 4), 255) {}
    std::uint8_t* at(int x, int y) { return &rgba[static_cast<std::size_t>((y * w + x) * 4)]; }
    void set(int x, int y, pyre::Vec3 c) {
        if (x < 0 || y < 0 || x >= w || y >= h) return;
        std::uint8_t* p = at(x, y);
        for (int k = 0; k < 3; ++k) p[k] = static_cast<std::uint8_t>(std::clamp(c[k], 0.0f, 1.0f) * 255.0f + 0.5f);
    }
    void rect(int x0, int y0, int x1, int y1, pyre::Vec3 c) {
        for (int y = y0; y < y1; ++y)
            for (int x = x0; x < x1; ++x) set(x, y, c);
    }
};

class Random {
public:
    explicit Random(unsigned seed) : rng_(seed) {}
    float next() { return static_cast<float>(rng_() % 1000000) / 1000000.0f; }
    float range(float a, float b) { return a + (b - a) * next(); }
    int index(int n) { return static_cast<int>(next() * static_cast<float>(n)) % n; }

private:
    std::mt19937 rng_;
};

inline pyre::Vec3 neonColor(int k) {
    static const pyre::Vec3 colors[] = {{1.0f, 0.1f, 0.5f}, {0.05f, 0.85f, 1.0f}, {1.0f, 0.45f, 0.05f},
                                        {0.55f, 0.15f, 1.0f}, {0.15f, 1.0f, 0.45f}, {1.0f, 0.9f, 0.2f}};
    return colors[((k % 6) + 6) % 6];
}

/// Smooth value noise on a wrapping grid; the result tiles.
inline std::vector<float> noise(int size, int cells, unsigned seed) {
    Random rnd(seed);
    std::vector<float> grid(static_cast<std::size_t>(cells * cells));
    for (float& g : grid) g = rnd.next();
    std::vector<float> out(static_cast<std::size_t>(size * size));
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x) {
            const float fx = static_cast<float>(x) * static_cast<float>(cells) / static_cast<float>(size);
            const float fy = static_cast<float>(y) * static_cast<float>(cells) / static_cast<float>(size);
            const int ix = static_cast<int>(fx), iy = static_cast<int>(fy);
            float tx = fx - static_cast<float>(ix), ty = fy - static_cast<float>(iy);
            tx = tx * tx * (3 - 2 * tx);
            ty = ty * ty * (3 - 2 * ty);
            const auto g = [&](int a, int b) { return grid[static_cast<std::size_t>((b % cells) * cells + a % cells)]; };
            const float top = g(ix, iy) + (g(ix + 1, iy) - g(ix, iy)) * tx;
            const float bottom = g(ix, iy + 1) + (g(ix + 1, iy + 1) - g(ix, iy + 1)) * tx;
            out[static_cast<std::size_t>(y * size + x)] = top + (bottom - top) * ty;
        }
    return out;
}

struct Facade {
    pyre::TextureHandle color, emissive;
};

/// Tower facade. 0: offices, 1: vertical light strips, 2: apartments, 3: shop fronts.
inline Facade facade(pyre::Renderer& r, int variant, unsigned seed) {
    const int size = 256;
    Pixels base(size, size), glow(size, size);
    Random rnd(seed);
    const auto grain = noise(size, 16, seed);
    const int cols = variant == 0 ? 8 : variant == 1 ? 8 : variant == 2 ? 5 : 2;
    const int rows = variant == 3 ? 1 : variant == 2 ? 5 : 8;
    const int cw = size / cols, ch = size / rows;
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x) {
            const float g = 0.85f + 0.3f * grain[static_cast<std::size_t>(y * size + x)];
            const bool seam = x % cw < 2 || y % ch < 2;
            const float v = (seam ? 0.03f : 0.075f) * g;
            base.set(x, y, {v, v * 1.02f, v * 1.12f});
            glow.set(x, y, {0, 0, 0});
        }
    for (int cy = 0; cy < rows; ++cy)
        for (int cx = 0; cx < cols; ++cx) {
            const int x0 = cx * cw, y0 = cy * ch;
            pyre::Vec3 light{0, 0, 0};
            const float roll = rnd.next();
            int mx = 0, my = 0;
            if (variant == 0) {
                mx = cw / 5;
                my = ch / 4;
                light = roll < 0.6f ? pyre::Vec3{0, 0, 0}
                      : roll < 0.88f ? pyre::Vec3{1.0f, 0.78f, 0.5f} : pyre::Vec3{0.55f, 0.8f, 1.0f};
            } else if (variant == 1) {
                mx = cw / 3;
                my = 0;
                light = roll < 0.25f ? pyre::Vec3{0, 0, 0} : neonColor(cx % 2 ? 1 : 0) * rnd.range(0.4f, 1.0f);
            } else if (variant == 2) {
                mx = cw / 6;
                my = ch / 6;
                light = roll < 0.45f ? pyre::Vec3{0, 0, 0}
                      : roll < 0.75f ? pyre::Vec3{1.0f, 0.65f, 0.35f} : neonColor(rnd.index(6)) * 0.9f;
            } else {
                mx = cw / 10;
                my = ch / 3;
                light = neonColor(cx + 1 + rnd.index(2)) * 0.85f;
            }
            const float level = rnd.range(0.55f, 1.0f);
            for (int y = y0 + my; y < y0 + ch - my; ++y)
                for (int x = x0 + mx; x < x0 + cw - mx; ++x) {
                    // Frames and glass: a dark mirror when unlit, a glowing panel when lit.
                    base.set(x, y, {0.012f, 0.014f, 0.02f});
                    const bool frame = x - x0 - mx < 2 || y - y0 - my < 2;
                    glow.set(x, y, frame ? pyre::Vec3{0, 0, 0} : light * level);
                }
            // Air conditioners and balcony rails on the apartment blocks.
            if (variant == 2 && rnd.next() < 0.3f) {
                base.rect(x0 + cw - cw / 3, y0 + ch / 2, x0 + cw - 4, y0 + ch - ch / 8, {0.18f, 0.18f, 0.2f});
                base.rect(x0 + 3, y0 + ch - 6, x0 + cw - 3, y0 + ch - 4, {0.25f, 0.25f, 0.28f});
            }
        }
    return {r.createTexture(size, size, base.rgba.data(), pyre::ColorSpace::SRGB),
            r.createTexture(size, size, glow.rgba.data(), pyre::ColorSpace::SRGB)};
}

/// 5x7 capitals, one row per byte, left pixel in bit 4.
inline const std::uint8_t* letter(char c) {
    static const std::uint8_t rows[26][7] = {
        {14, 17, 17, 31, 17, 17, 17}, {30, 17, 17, 30, 17, 17, 30}, {14, 17, 16, 16, 16, 17, 14},
        {30, 17, 17, 17, 17, 17, 30}, {31, 16, 16, 30, 16, 16, 31}, {31, 16, 16, 30, 16, 16, 16},
        {14, 17, 16, 23, 17, 17, 15}, {17, 17, 17, 31, 17, 17, 17}, {14, 4, 4, 4, 4, 4, 14},
        {7, 2, 2, 2, 2, 18, 12},      {17, 18, 20, 24, 20, 18, 17}, {16, 16, 16, 16, 16, 16, 31},
        {17, 27, 21, 21, 17, 17, 17}, {17, 25, 25, 21, 19, 19, 17}, {14, 17, 17, 17, 17, 17, 14},
        {30, 17, 17, 30, 16, 16, 16}, {14, 17, 17, 17, 21, 18, 13}, {30, 17, 17, 30, 20, 18, 17},
        {15, 16, 16, 14, 1, 1, 30},   {31, 4, 4, 4, 4, 4, 4},       {17, 17, 17, 17, 17, 17, 14},
        {17, 17, 17, 17, 17, 10, 4},  {17, 17, 17, 21, 21, 27, 17}, {17, 17, 10, 4, 10, 17, 17},
        {17, 17, 10, 4, 4, 4, 4},     {31, 1, 2, 4, 8, 16, 31}};
    return c >= 'A' && c <= 'Z' ? rows[c - 'A'] : nullptr;
}

/// A neon shop sign: a word in glowing tube letters inside a frame.
inline pyre::TextureHandle sign(pyre::Renderer& r, int w, int h, pyre::Vec3 color, unsigned seed, bool vertical) {
    static const char* const tall[] = {"HOTEL", "RAMEN", "BAR", "DINER", "CAFE", "PAWN", "SUSHI", "SAUNA", "CLUB"};
    static const char* const wide[] = {"NOODLES", "ARCADE", "KARAOKE", "PHARMACY", "TATTOO", "CLINIC",
                                       "RECORDS", "REPAIRS", "OPEN LATE", "DUMPLINGS"};
    Pixels p(w, h);
    Random rnd(seed);
    const std::string word = vertical ? tall[rnd.index(9)] : wide[rnd.index(10)];
    p.rect(0, 0, w, h, {0.02f, 0.02f, 0.03f});
    for (int i = 2; i < 4; ++i) {
        p.rect(i, i, w - i, i + 1, color);
        p.rect(i, h - 1 - i, w - i, h - i, color);
        p.rect(i, i, i + 1, h - i, color);
        p.rect(w - 1 - i, i, w - i, h - i, color);
    }
    const int n = static_cast<int>(word.size());
    // Largest dot size that fits: letters are 5x7 dots with a gap between them.
    const int dot = std::max(1, vertical ? std::min((w - 16) / 5, (h - 16) / (8 * n))
                                         : std::min((w - 16) / (6 * n), (h - 16) / 7));
    const int left = vertical ? (w - 5 * dot) / 2 : (w - (6 * n - 1) * dot) / 2;
    const int top = vertical ? (h - (8 * n - 1) * dot) / 2 : (h - 7 * dot) / 2;
    const pyre::Vec3 core = color * 0.55f + pyre::Vec3{0.45f, 0.45f, 0.45f};
    for (int i = 0; i < n; ++i) {
        const std::uint8_t* rows = letter(word[static_cast<std::size_t>(i)]);
        if (!rows) continue;
        const int x0 = left + (vertical ? 0 : 6 * dot * i), y0 = top + (vertical ? 8 * dot * i : 0);
        for (int y = 0; y < 7; ++y)
            for (int x = 0; x < 5; ++x) {
                if (!(rows[y] & (16 >> x))) continue;
                const int px = x0 + x * dot, py = y0 + y * dot;
                p.rect(px, py, px + dot, py + dot, color);
                if (dot > 3) p.rect(px + 1, py + 1, px + dot - 1, py + dot - 1, core);
            }
    }
    return r.createTexture(w, h, p.rgba.data(), pyre::ColorSpace::SRGB);
}

/// A large advert: gradient, a bright disc, bars and a few glyph-like marks.
inline pyre::TextureHandle billboard(pyre::Renderer& r, int w, int h, unsigned seed) {
    Pixels p(w, h);
    Random rnd(seed);
    const pyre::Vec3 a = neonColor(rnd.index(6)), b = neonColor(rnd.index(6) + 2);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const float t = static_cast<float>(y) / static_cast<float>(h);
            p.set(x, y, (a * (1 - t) + b * t) * 0.28f);
        }
    const int cx = w / 2 + rnd.index(w / 4) - w / 8, cy = h / 3, rad = w / 4;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const float d = std::hypot(static_cast<float>(x - cx), static_cast<float>(y - cy));
            if (d < static_cast<float>(rad)) p.set(x, y, neonColor(rnd.index(2) + 5) * (0.75f + 0.25f * (1 - d / static_cast<float>(rad))));
            else if (d < static_cast<float>(rad) + 6) p.set(x, y, {1, 1, 1});
        }
    for (int k = 0; k < 6; ++k) {
        const int y = h / 2 + k * h / 14;
        const int x = w / 10 + rnd.index(w / 6);
        p.rect(x, y, w - w / 10 - rnd.index(w / 3), y + std::max(h / 60, 3), neonColor(k + 3));
    }
    return r.createTexture(w, h, p.rgba.data(), pyre::ColorSpace::SRGB);
}

struct Road {
    pyre::TextureHandle color, metalRough;
};

/// Wet asphalt with lane marks. Puddles show up as low roughness patches.
inline Road asphalt(pyre::Renderer& r, unsigned seed) {
    const int size = 512;
    Pixels base(size, size), mr(size, size);
    const auto coarse = noise(size, 4, seed), fine = noise(size, 64, seed + 1), puddle = noise(size, 6, seed + 2);
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x) {
            const std::size_t i = static_cast<std::size_t>(y * size + x);
            const float wet = std::clamp((puddle[i] - 0.52f) * 9.0f, 0.0f, 1.0f);
            const float v = 0.05f + 0.05f * fine[i] + 0.02f * coarse[i];
            base.set(x, y, {v, v, v * 1.1f});
            const float rough = 0.7f - 0.3f * coarse[i] - 0.6f * wet;
            mr.set(x, y, {0, std::clamp(rough, 0.06f, 1.0f), 0});
        }
    // A dashed centre line and edge lines; the texture covers 8 m along the road.
    for (int y = 0; y < size; ++y) {
        const bool dash = (y / 64) % 2 == 0;
        for (int x = 0; x < size; ++x) {
            const bool centre = dash && std::abs(x - size / 2) < 5;
            const bool edge = std::abs(x - 14) < 3 || std::abs(x - (size - 14)) < 3;
            if (centre || edge) {
                base.set(x, y, centre ? pyre::Vec3{0.55f, 0.45f, 0.1f} : pyre::Vec3{0.5f, 0.5f, 0.5f});
                mr.set(x, y, {0, 0.55f, 0});
            }
        }
    }
    return {r.createTexture(size, size, base.rgba.data(), pyre::ColorSpace::SRGB),
            r.createTexture(size, size, mr.rgba.data(), pyre::ColorSpace::Linear)};
}

} // namespace textures
