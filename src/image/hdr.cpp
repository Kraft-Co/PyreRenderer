// Radiance RGBE (.hdr) decoder.
#include <cmath>
#include <cstring>
#include <string_view>

#include "image/image.h"

namespace pyre::image {
namespace {

bool parseInt(std::string_view& s, long long& v) {
    while (!s.empty() && s[0] == ' ') s.remove_prefix(1);
    v = 0;
    std::size_t n = 0;
    while (n < s.size() && s[n] >= '0' && s[n] <= '9' && n < 8) v = v * 10 + (s[n++] - '0');
    s.remove_prefix(n);
    return n > 0;
}

} // namespace

bool decodeHDR(std::span<const std::uint8_t> in, HdrImage& out, std::string& error) {
    const auto fail = [&error](const char* why) {
        error = std::string("HDR: ") + why;
        return false;
    };
    std::size_t pos = 0;
    const auto line = [&](std::string_view& l) {
        const std::size_t start = pos;
        while (pos < in.size() && in[pos] != '\n' && pos - start < 1024) ++pos;
        if (pos >= in.size() || in[pos] != '\n') return false;
        l = std::string_view(reinterpret_cast<const char*>(in.data()) + start, pos - start);
        ++pos;
        return true;
    };
    std::string_view l;
    if (!line(l) || l.substr(0, 2) != "#?") return fail("not a Radiance file");
    bool rgbe = false;
    for (int i = 0;; ++i) {
        if (i > 256 || !line(l)) return fail("bad header");
        if (l.empty()) break;
        if (l == "FORMAT=32-bit_rle_rgbe") rgbe = true;
    }
    if (!rgbe) return fail("only the 32-bit_rle_rgbe format is supported");
    if (!line(l) || l.size() < 4) return fail("bad resolution");
    const bool flipY = l.substr(0, 3) == "+Y ";
    if (!flipY && l.substr(0, 3) != "-Y ") return fail("unsupported orientation");
    l.remove_prefix(3);
    long long h = 0, w = 0;
    if (!parseInt(l, h) || l.size() < 4 || (l.substr(0, 4) != " +X " && l.substr(0, 4) != " -X "))
        return fail("unsupported orientation");
    const bool flipX = l[1] == '-';
    l.remove_prefix(4);
    if (!parseInt(l, w) || !checkSize(w, h, error)) return error.empty() ? fail("bad resolution") : false;

    const auto width = static_cast<std::size_t>(w), height = static_cast<std::size_t>(h);
    out.width = static_cast<int>(w);
    out.height = static_cast<int>(h);
    out.rgba.assign(width * height * 4, 1.0f);
    std::vector<std::uint8_t> row(width * 4);
    for (std::size_t y = 0; y < height; ++y) {
        if (width >= 8 && width < 32768 && in.size() - pos >= 4 && in[pos] == 2 && in[pos + 1] == 2 &&
            static_cast<std::size_t>(in[pos + 2] << 8 | in[pos + 3]) == width) {
            pos += 4;
            for (std::size_t c = 0; c < 4; ++c) { // each channel is run length coded on its own
                for (std::size_t x = 0; x < width;) {
                    if (in.size() - pos < 2) return fail("truncated");
                    std::size_t count = in[pos++];
                    const bool run = count > 128;
                    if (run) count -= 128;
                    if (count == 0 || count > width - x) return fail("bad run length");
                    if (!run && in.size() - pos < count) return fail("truncated");
                    for (std::size_t i = 0; i < count; ++i, ++x) row[x * 4 + c] = run ? in[pos] : in[pos++];
                    if (run) ++pos;
                }
            }
        } else {
            // Uncompressed pixels, possibly with old style runs (1,1,1,count).
            int shift = 0;
            for (std::size_t x = 0; x < width;) {
                if (in.size() - pos < 4) return fail("truncated");
                const std::uint8_t* p = &in[pos];
                pos += 4;
                if (p[0] == 1 && p[1] == 1 && p[2] == 1) {
                    if (x == 0 || shift > 24) return fail("bad run length");
                    const std::size_t count = static_cast<std::size_t>(p[3]) << shift;
                    if (count > width - x) return fail("bad run length");
                    for (std::size_t i = 0; i < count; ++i, ++x) std::memcpy(&row[x * 4], &row[(x - 1) * 4], 4);
                    shift += 8;
                } else {
                    std::memcpy(&row[x * 4], p, 4);
                    ++x;
                    shift = 0;
                }
            }
        }
        const std::size_t target = flipY ? height - 1 - y : y;
        for (std::size_t x = 0; x < width; ++x) {
            const std::uint8_t* p = &row[x * 4];
            float* d = &out.rgba[(target * width + (flipX ? width - 1 - x : x)) * 4];
            const float scale = p[3] ? std::ldexp(1.0f, static_cast<int>(p[3]) - 136) : 0.0f;
            for (int c = 0; c < 3; ++c) d[c] = static_cast<float>(p[c]) * scale;
        }
    }
    return true;
}

} // namespace pyre::image
