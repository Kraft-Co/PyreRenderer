// PNG decoder, written from the PNG specification.
#include <algorithm>
#include <cstdlib>
#include <cstring>

#include "image/image.h"

namespace pyre::image {
namespace {

std::uint32_t be32(const std::uint8_t* p) {
    return std::uint32_t{p[0]} << 24 | std::uint32_t{p[1]} << 16 | std::uint32_t{p[2]} << 8 | p[3];
}

std::uint32_t crc32(const std::uint8_t* p, std::size_t n) {
    static const auto table = [] {
        std::vector<std::uint32_t> t(256);
        for (std::uint32_t i = 0; i < 256; ++i) {
            std::uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
            t[i] = c;
        }
        return t;
    }();
    std::uint32_t c = 0xFFFFFFFFu;
    for (std::size_t i = 0; i < n; ++i) c = table[(c ^ p[i]) & 255] ^ (c >> 8);
    return ~c;
}

std::uint8_t paeth(int a, int b, int c) {
    const int p = a + b - c, pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c);
    return static_cast<std::uint8_t>(pa <= pb && pa <= pc ? a : pb <= pc ? b : c);
}

struct Header {
    int width = 0, height = 0, depth = 0, type = 0, interlace = 0, channels = 0;
    std::uint8_t palette[256][4] = {};
    int paletteSize = 0;
    bool hasKey = false;
    int key[3] = {};
};

std::size_t rowBytes(const Header& h, int width) {
    return (static_cast<std::size_t>(width) * static_cast<std::size_t>(h.channels * h.depth) + 7) / 8;
}

bool unfilter(std::uint8_t* data, std::size_t stride, int height, std::size_t bpp) {
    const std::uint8_t* above = nullptr;
    for (int y = 0; y < height; ++y) {
        const std::uint8_t filter = *data++;
        if (filter > 4) return false;
        for (std::size_t i = 0; i < stride; ++i) {
            const int a = i >= bpp ? data[i - bpp] : 0;
            const int b = above ? above[i] : 0;
            const int c = above && i >= bpp ? above[i - bpp] : 0;
            const int add = filter == 1 ? a : filter == 2 ? b : filter == 3 ? (a + b) / 2 : filter == 4 ? paeth(a, b, c) : 0;
            data[i] = static_cast<std::uint8_t>(data[i] + add);
        }
        above = data;
        data += stride;
    }
    return true;
}

int sample(const std::uint8_t* row, std::size_t index, int depth) {
    if (depth == 8) return row[index];
    if (depth == 16) return row[index * 2] << 8 | row[index * 2 + 1];
    const std::size_t bit = index * static_cast<std::size_t>(depth);
    return (row[bit / 8] >> (8 - depth - static_cast<int>(bit % 8))) & ((1 << depth) - 1);
}

std::uint8_t to8(int v, int depth) {
    if (depth == 16) return static_cast<std::uint8_t>((v * 255 + 32895) >> 16);
    return static_cast<std::uint8_t>(v * 255 / ((1 << depth) - 1));
}

bool pixel(const Header& h, const std::uint8_t* row, std::size_t x, std::uint8_t* out) {
    int s[4] = {};
    for (int c = 0; c < h.channels; ++c)
        s[c] = sample(row, x * static_cast<std::size_t>(h.channels) + static_cast<std::size_t>(c), h.depth);
    if (h.type == 3) {
        if (s[0] >= h.paletteSize) return false;
        std::memcpy(out, h.palette[s[0]], 4);
        return true;
    }
    const bool gray = h.type == 0 || h.type == 4;
    for (int c = 0; c < 3; ++c) out[c] = to8(s[gray ? 0 : c], h.depth);
    out[3] = h.type == 4 ? to8(s[1], h.depth) : h.type == 6 ? to8(s[3], h.depth) : 255;
    if (h.hasKey && (gray ? s[0] == h.key[0] : s[0] == h.key[0] && s[1] == h.key[1] && s[2] == h.key[2])) out[3] = 0;
    return true;
}

} // namespace

bool decodePNG(std::span<const std::uint8_t> in, Image& out, std::string& error) {
    const auto fail = [&error](const char* why) {
        error = std::string("PNG: ") + why;
        return false;
    };
    static constexpr std::uint8_t signature[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    if (in.size() < 8 || std::memcmp(in.data(), signature, 8) != 0) return fail("not a PNG file");

    Header h;
    std::vector<std::uint8_t> idat;
    std::size_t at = 8;
    bool first = true, ended = false;
    while (!ended) {
        if (in.size() - at < 12) return fail("truncated");
        const std::size_t length = be32(&in[at]);
        if (length > in.size() - at - 12) return fail("truncated");
        const std::uint8_t* type = &in[at + 4];
        const std::uint8_t* data = type + 4;
        if (be32(data + length) != crc32(type, length + 4)) return fail("bad checksum");
        const auto is = [type](const char* name) { return std::memcmp(type, name, 4) == 0; };
        if (first != is("IHDR")) return fail("bad header");
        if (first) {
            first = false;
            if (length != 13) return fail("bad header");
            const std::uint32_t w = be32(data), ht = be32(data + 4);
            if (!checkSize(w, ht, error)) return false;
            h.width = static_cast<int>(w);
            h.height = static_cast<int>(ht);
            h.depth = data[8];
            h.type = data[9];
            h.interlace = data[12];
            h.channels = h.type == 0 || h.type == 3 ? 1 : h.type == 2 ? 3 : h.type == 4 ? 2 : h.type == 6 ? 4 : 0;
            const int d = h.depth;
            const bool small = d == 1 || d == 2 || d == 4;
            const bool valid = h.type == 0   ? small || d == 8 || d == 16
                               : h.type == 3 ? small || d == 8
                                             : d == 8 || d == 16;
            if (!h.channels || !valid || data[10] || data[11] || h.interlace > 1) return fail("unsupported format");
        } else if (is("PLTE")) {
            if (length == 0 || length % 3 || length > 768) return fail("bad palette");
            h.paletteSize = static_cast<int>(length / 3);
            for (int i = 0; i < h.paletteSize; ++i) {
                std::memcpy(h.palette[i], data + i * 3, 3);
                h.palette[i][3] = 255;
            }
        } else if (is("tRNS")) {
            if (h.type == 3) {
                if (length > static_cast<std::size_t>(h.paletteSize)) return fail("bad transparency");
                for (std::size_t i = 0; i < length; ++i) h.palette[i][3] = data[i];
            } else if ((h.type == 0 && length == 2) || (h.type == 2 && length == 6)) {
                h.hasKey = true;
                for (std::size_t i = 0; i < length / 2; ++i) h.key[i] = data[i * 2] << 8 | data[i * 2 + 1];
            }
        } else if (is("IDAT")) {
            idat.insert(idat.end(), data, data + length);
        } else if (is("IEND")) {
            ended = true;
        } else if (!(type[0] & 0x20)) {
            return fail("unknown critical chunk");
        }
        at += length + 12;
    }
    if (h.type == 3 && !h.paletteSize) return fail("missing palette");

    struct Pass {
        int x0, y0, dx, dy;
    };
    static constexpr Pass adam7[7] = {{0, 0, 8, 8}, {4, 0, 8, 8}, {0, 4, 4, 8}, {2, 0, 4, 4},
                                      {0, 2, 2, 4}, {1, 0, 2, 2}, {0, 1, 1, 2}};
    static constexpr Pass whole{0, 0, 1, 1};
    const int passes = h.interlace ? 7 : 1;
    std::size_t expected = 0;
    for (int p = 0; p < passes; ++p) {
        const Pass pass = h.interlace ? adam7[p] : whole;
        const int w = (h.width - pass.x0 + pass.dx - 1) / pass.dx;
        const int ht = (h.height - pass.y0 + pass.dy - 1) / pass.dy;
        if (w > 0 && ht > 0) expected += (rowBytes(h, w) + 1) * static_cast<std::size_t>(ht);
    }
    std::vector<std::uint8_t> raw;
    if (!inflateZlib(idat, raw, expected, error)) return false;
    if (raw.size() != expected) return fail("not enough pixel data");

    out.width = h.width;
    out.height = h.height;
    out.rgba.assign(static_cast<std::size_t>(h.width) * static_cast<std::size_t>(h.height) * 4, 0);
    const std::size_t bpp = static_cast<std::size_t>(std::max(h.channels * h.depth / 8, 1));
    std::uint8_t* data = raw.data();
    for (int p = 0; p < passes; ++p) {
        const Pass pass = h.interlace ? adam7[p] : whole;
        const int w = (h.width - pass.x0 + pass.dx - 1) / pass.dx;
        const int ht = (h.height - pass.y0 + pass.dy - 1) / pass.dy;
        if (w <= 0 || ht <= 0) continue;
        const std::size_t stride = rowBytes(h, w);
        if (!unfilter(data, stride, ht, bpp)) return fail("bad filter");
        for (int y = 0; y < ht; ++y) {
            const std::uint8_t* row = data + static_cast<std::size_t>(y) * (stride + 1) + 1;
            for (int x = 0; x < w; ++x) {
                const std::size_t target = (static_cast<std::size_t>(pass.y0 + y * pass.dy) *
                                                static_cast<std::size_t>(h.width) +
                                            static_cast<std::size_t>(pass.x0 + x * pass.dx)) *
                                           4;
                if (!pixel(h, row, static_cast<std::size_t>(x), &out.rgba[target]))
                    return fail("palette index out of range");
            }
        }
        data += (stride + 1) * static_cast<std::size_t>(ht);
    }
    return true;
}

bool decodeImage(std::span<const std::uint8_t> in, Image& out, std::string& error) {
    if (in.size() >= 8 && in[0] == 0x89 && in[1] == 'P') return decodePNG(in, out, error);
    if (in.size() >= 2 && in[0] == 0xFF && in[1] == 0xD8) return decodeJPEG(in, out, error);
    error = "unknown image format (PNG and JPEG are supported)";
    return false;
}

} // namespace pyre::image
