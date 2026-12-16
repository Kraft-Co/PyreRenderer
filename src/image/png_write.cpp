#include "image/png_write.h"

#include <algorithm>
#include <cstdlib>

#include "core/file.h"

namespace lumorel::image {
namespace {

std::uint32_t crc32(const std::uint8_t* p, std::size_t n) {
    std::uint32_t c = 0xFFFFFFFFu;
    for (std::size_t i = 0; i < n; ++i) {
        c ^= p[i];
        for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}

void put32(std::vector<std::uint8_t>& out, std::uint32_t v) {
    for (int s = 24; s >= 0; s -= 8) out.push_back(static_cast<std::uint8_t>(v >> s));
}

void chunk(std::vector<std::uint8_t>& out, const char* type, const std::vector<std::uint8_t>& data) {
    put32(out, static_cast<std::uint32_t>(data.size()));
    const std::size_t start = out.size();
    out.insert(out.end(), type, type + 4);
    out.insert(out.end(), data.begin(), data.end());
    put32(out, crc32(out.data() + start, out.size() - start));
}

// A small deflate compressor: one fixed-Huffman block with greedy run/row matching.
struct BitWriter {
    std::vector<std::uint8_t>& out;
    std::uint32_t bits = 0;
    int count = 0;
    void put(std::uint32_t v, int n) {
        bits |= v << count;
        count += n;
        while (count >= 8) {
            out.push_back(static_cast<std::uint8_t>(bits));
            bits >>= 8;
            count -= 8;
        }
    }
    void code(std::uint32_t c, int n) { // Huffman codes are stored most significant bit first
        std::uint32_t r = 0;
        for (int i = 0; i < n; ++i) r |= ((c >> i) & 1u) << (n - 1 - i);
        put(r, n);
    }
    void literal(int v) {
        if (v < 144) code(static_cast<std::uint32_t>(0x30 + v), 8);
        else if (v < 256) code(static_cast<std::uint32_t>(0x190 + v - 144), 9);
        else if (v < 280) code(static_cast<std::uint32_t>(v - 256), 7);
        else code(static_cast<std::uint32_t>(0xC0 + v - 280), 8);
    }
};

void match(BitWriter& w, int length, int distance) {
    static const int lenBase[] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                  31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
    static const int lenExtra[] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    static const int distBase[] = {1,    2,    3,    4,    5,    7,    9,    13,    17,    25,
                                   33,   49,   65,   97,   129,  193,  257,  385,   513,   769,
                                   1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    static const int distExtra[] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
    int l = 28;
    while (length < lenBase[l]) --l;
    w.literal(257 + l);
    w.put(static_cast<std::uint32_t>(length - lenBase[l]), lenExtra[l]);
    int d = 29;
    while (distance < distBase[d]) --d;
    w.code(static_cast<std::uint32_t>(d), 5);
    w.put(static_cast<std::uint32_t>(distance - distBase[d]), distExtra[d]);
}

std::vector<std::uint8_t> zlibCompress(const std::vector<std::uint8_t>& src, std::size_t rowBytes) {
    std::vector<std::uint8_t> out{0x78, 0x01};
    BitWriter w{out};
    w.put(1, 1); // final block
    w.put(1, 2); // fixed Huffman
    std::size_t i = 0;
    while (i < src.size()) {
        int best = 0, bestDist = 0;
        for (const std::size_t dist : {std::size_t{1}, std::size_t{3}, rowBytes}) {
            if (dist == 0 || dist > i || dist > 32768) continue;
            const std::size_t max = std::min<std::size_t>(258, src.size() - i);
            std::size_t n = 0;
            while (n < max && src[i + n] == src[i + n - dist]) ++n;
            if (static_cast<int>(n) > best) {
                best = static_cast<int>(n);
                bestDist = static_cast<int>(dist);
            }
        }
        if (best >= 3) {
            match(w, best, bestDist);
            i += static_cast<std::size_t>(best);
        } else {
            w.literal(src[i++]);
        }
    }
    w.literal(256);
    if (w.count) w.put(0, 8 - w.count);
    std::uint32_t a = 1, b = 0;
    for (const std::uint8_t c : src) {
        a = (a + c) % 65521;
        b = (b + a) % 65521;
    }
    put32(out, (b << 16) | a);
    return out;
}

} // namespace

std::vector<std::uint8_t> encodePNG(int width, int height, const std::uint8_t* rgba, bool keepAlpha) {
    std::vector<std::uint8_t> out{0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    if (width <= 0 || height <= 0 || !rgba) return {};
    const int channels = keepAlpha ? 4 : 3;
    const std::size_t w = static_cast<std::size_t>(width), h = static_cast<std::size_t>(height);
    const std::size_t stride = w * static_cast<std::size_t>(channels);
    std::vector<std::uint8_t> raw;
    raw.reserve((stride + 1) * h);
    for (std::size_t y = 0; y < h; ++y) {
        raw.push_back(2); // "up" filter
        for (std::size_t x = 0; x < w; ++x) {
            for (int c = 0; c < channels; ++c) {
                const std::size_t at = (y * w + x) * 4 + static_cast<std::size_t>(c);
                const int above = y ? rgba[at - w * 4] : 0;
                raw.push_back(static_cast<std::uint8_t>(rgba[at] - above));
            }
        }
    }
    std::vector<std::uint8_t> ihdr;
    put32(ihdr, static_cast<std::uint32_t>(width));
    put32(ihdr, static_cast<std::uint32_t>(height));
    ihdr.insert(ihdr.end(), {8, static_cast<std::uint8_t>(keepAlpha ? 6 : 2), 0, 0, 0});
    chunk(out, "IHDR", ihdr);
    chunk(out, "IDAT", zlibCompress(raw, stride + 1));
    chunk(out, "IEND", {});
    return out;
}

bool writePNG(const std::string& path, int width, int height, const std::uint8_t* rgba, bool keepAlpha) {
    const std::vector<std::uint8_t> data = encodePNG(width, height, rgba, keepAlpha);
    return !data.empty() && detail::writeFile(path, data.data(), data.size());
}

} // namespace lumorel::image
