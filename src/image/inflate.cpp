// DEFLATE decompression, written from RFC 1950 and RFC 1951.
#include "image/image.h"

namespace pyre::image {
namespace {

struct Bits {
    std::span<const std::uint8_t> in;
    std::size_t pos = 0;
    std::uint32_t buffer = 0;
    int count = 0;
    bool overrun = false;

    std::uint32_t get(int n) {
        while (count < n) {
            if (pos >= in.size()) {
                overrun = true;
                return 0;
            }
            buffer |= std::uint32_t{in[pos++]} << count;
            count += 8;
        }
        const std::uint32_t v = buffer & ((1u << n) - 1u);
        buffer >>= n;
        count -= n;
        return v;
    }
};

/// A canonical Huffman code: how many codes there are of each length, and the symbols in order.
struct Huffman {
    std::uint16_t count[16] = {};
    std::uint16_t symbol[288] = {};

    bool build(const std::uint8_t* lengths, int n) {
        for (std::uint16_t& c : count) c = 0;
        for (int i = 0; i < n; ++i) ++count[lengths[i]];
        count[0] = 0;
        int left = 1;
        for (int len = 1; len < 16; ++len) {
            left = left * 2 - count[len];
            if (left < 0) return false; // over-subscribed
        }
        std::uint16_t offset[16] = {};
        for (int len = 1; len < 15; ++len) offset[len + 1] = static_cast<std::uint16_t>(offset[len] + count[len]);
        for (int i = 0; i < n; ++i)
            if (lengths[i]) symbol[offset[lengths[i]]++] = static_cast<std::uint16_t>(i);
        return true;
    }

    int decode(Bits& b) const {
        int code = 0, first = 0, index = 0;
        for (int len = 1; len < 16; ++len) {
            code |= static_cast<int>(b.get(1));
            if (b.overrun) return -1;
            const int n = count[len];
            if (code - first < n) return symbol[index + code - first];
            index += n;
            first = (first + n) * 2;
            code *= 2;
        }
        return -1;
    }
};

constexpr int kLengthBase[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
constexpr int kLengthExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                  2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
constexpr int kDistBase[30] = {1,    2,    3,    4,    5,    7,    9,    13,    17,    25,
                               33,   49,   65,   97,   129,  193,  257,  385,   513,   769,
                               1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
constexpr int kDistExtra[30] = {0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
                                6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

bool dynamicCodes(Bits& b, Huffman& literals, Huffman& distances) {
    const int nlit = static_cast<int>(b.get(5)) + 257;
    const int ndist = static_cast<int>(b.get(5)) + 1;
    const int ncode = static_cast<int>(b.get(4)) + 4;
    if (nlit > 286 || ndist > 30) return false;
    static constexpr int order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    std::uint8_t codeLengths[19] = {};
    for (int i = 0; i < ncode; ++i) codeLengths[order[i]] = static_cast<std::uint8_t>(b.get(3));
    Huffman codes;
    if (!codes.build(codeLengths, 19)) return false;
    std::uint8_t lengths[286 + 30] = {};
    for (int i = 0; i < nlit + ndist;) {
        const int s = codes.decode(b);
        if (s < 0) return false;
        if (s < 16) {
            lengths[i++] = static_cast<std::uint8_t>(s);
            continue;
        }
        std::uint8_t value = 0;
        int repeat;
        if (s == 16) {
            if (i == 0) return false;
            value = lengths[i - 1];
            repeat = 3 + static_cast<int>(b.get(2));
        } else if (s == 17) {
            repeat = 3 + static_cast<int>(b.get(3));
        } else {
            repeat = 11 + static_cast<int>(b.get(7));
        }
        if (i + repeat > nlit + ndist) return false;
        while (repeat--) lengths[i++] = value;
    }
    return lengths[256] && literals.build(lengths, nlit) && distances.build(lengths + nlit, ndist);
}

} // namespace

bool inflateZlib(std::span<const std::uint8_t> in, std::vector<std::uint8_t>& out, std::size_t maxOutput,
                 std::string& error) {
    out.clear();
    const auto fail = [&error](const char* why) {
        error = std::string("zlib: ") + why;
        return false;
    };
    if (in.size() < 6 || (in[0] & 0x0F) != 8 || (in[0] >> 4) > 7 || ((in[0] << 8) | in[1]) % 31 != 0 ||
        (in[1] & 0x20))
        return fail("bad header");
    Bits b{in.subspan(2)};
    bool last = false;
    while (!last) {
        last = b.get(1) != 0;
        const std::uint32_t type = b.get(2);
        if (b.overrun) return fail("truncated");
        if (type == 0) {
            b.buffer = 0;
            b.count = 0; // stored blocks start on a byte boundary
            if (b.in.size() - b.pos < 4) return fail("truncated");
            const std::size_t len = b.in[b.pos] | (b.in[b.pos + 1] << 8);
            const std::size_t inverse = b.in[b.pos + 2] | (b.in[b.pos + 3] << 8);
            b.pos += 4;
            if ((len ^ 0xFFFF) != inverse) return fail("bad stored block");
            if (b.in.size() - b.pos < len) return fail("truncated");
            if (len > maxOutput - out.size()) return fail("output is larger than expected");
            const auto from = b.in.begin() + static_cast<std::ptrdiff_t>(b.pos);
            out.insert(out.end(), from, from + static_cast<std::ptrdiff_t>(len));
            b.pos += len;
            continue;
        }
        if (type == 3) return fail("bad block type");
        Huffman literals, distances;
        if (type == 1) {
            std::uint8_t lengths[288];
            for (int i = 0; i < 288; ++i) lengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            literals.build(lengths, 288);
            for (int i = 0; i < 30; ++i) lengths[i] = 5;
            distances.build(lengths, 30);
        } else if (!dynamicCodes(b, literals, distances)) {
            return fail("bad code tables");
        }
        for (;;) {
            const int s = literals.decode(b);
            if (s < 0) return fail("bad or truncated data");
            if (s == 256) break;
            if (s < 256) {
                if (out.size() >= maxOutput) return fail("output is larger than expected");
                out.push_back(static_cast<std::uint8_t>(s));
                continue;
            }
            if (s > 285) return fail("bad length code");
            const std::size_t length = static_cast<std::size_t>(kLengthBase[s - 257]) + b.get(kLengthExtra[s - 257]);
            const int d = distances.decode(b);
            if (d < 0 || d >= 30) return fail("bad distance code");
            const std::size_t distance = static_cast<std::size_t>(kDistBase[d]) + b.get(kDistExtra[d]);
            if (b.overrun) return fail("truncated");
            if (distance > out.size()) return fail("distance is before the start");
            if (length > maxOutput - out.size()) return fail("output is larger than expected");
            const std::size_t start = out.size() - distance;
            for (std::size_t i = 0; i < length; ++i) out.push_back(out[start + i]); // may overlap
        }
    }
    b.buffer = 0;
    b.count = 0;
    if (b.in.size() - b.pos < 4) return fail("missing checksum");
    std::uint32_t expected = 0;
    for (int i = 0; i < 4; ++i) expected = (expected << 8) | b.in[b.pos + static_cast<std::size_t>(i)];
    std::uint32_t s1 = 1, s2 = 0;
    for (const std::uint8_t c : out) {
        s1 += c;
        if (s1 >= 65521) s1 -= 65521;
        s2 += s1;
        if (s2 >= 65521) s2 -= 65521;
    }
    if (((s2 << 16) | s1) != expected) return fail("checksum mismatch");
    return true;
}

} // namespace pyre::image
