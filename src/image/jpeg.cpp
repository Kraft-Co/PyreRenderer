// JPEG decoder (ITU T.81): baseline, extended sequential and progressive Huffman coding.
// Coefficients for the whole image are collected first, then transformed, so sequential
// and progressive files share one path.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

#include "image/image.h"

namespace pyre::image {
namespace {

constexpr int kZigZag[64] = {0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,
                             12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6,  7,  14, 21, 28,
                             35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
                             58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};
constexpr int kMaxScans = 128; // limits the work a tiny file can demand

struct HuffmanTable {
    bool present = false;
    std::uint8_t values[256] = {};
    int minCode[17] = {}, maxCode[17] = {}, offset[17] = {};
};

struct Component {
    int id = 0, h = 1, v = 1, quant = 0;
    int width = 0, height = 0;       // in samples
    int blocksWide = 0, blocksHigh = 0; // padded to whole MCUs
    int dc = 0, ac = 0, pred = 0;
    std::vector<std::int16_t> coefficients;
};

struct Decoder {
    std::span<const std::uint8_t> in;
    std::size_t pos = 0;
    std::string& error;

    int width = 0, height = 0, hMax = 1, vMax = 1, mcusWide = 0, mcusHigh = 0;
    bool progressive = false, haveFrame = false, adobeRGB = false;
    int restartInterval = 0, scans = 0;
    std::uint16_t quant[4][64] = {};
    bool haveQuant[4] = {};
    HuffmanTable dcTables[4]{}, acTables[4]{};
    std::vector<Component> components{};

    // Entropy coded segment state
    std::uint32_t bitBuffer = 0;
    int bitCount = 0;
    bool starved = false; // ran into a marker or the end of the file

    bool fail(const char* why) {
        if (error.empty()) error = std::string("JPEG: ") + why;
        return false;
    }

    int nextBit() {
        if (bitCount == 0) {
            std::uint8_t byte = 0;
            if (pos >= in.size()) {
                starved = true;
            } else if (in[pos] == 0xFF) {
                if (pos + 1 < in.size() && in[pos + 1] == 0x00) {
                    byte = 0xFF;
                    pos += 2;
                } else {
                    starved = true; // a marker: leave it for the marker loop
                }
            } else {
                byte = in[pos++];
            }
            bitBuffer = byte;
            bitCount = 8;
        }
        --bitCount;
        return static_cast<int>((bitBuffer >> bitCount) & 1u);
    }

    int receive(int n) {
        int v = 0;
        for (int i = 0; i < n; ++i) v = (v << 1) | nextBit();
        return v;
    }

    static int extend(int v, int n) { return n && v < (1 << (n - 1)) ? v - (1 << n) + 1 : v; }

    int decode(const HuffmanTable& t) {
        int code = 0;
        for (int len = 1; len <= 16; ++len) {
            code = (code << 1) | nextBit();
            if (t.maxCode[len] >= 0 && code <= t.maxCode[len] && code >= t.minCode[len])
                return t.values[t.offset[len] + code - t.minCode[len]];
        }
        return -1;
    }

    bool quantTables(std::size_t end) {
        while (pos < end) {
            const int info = in[pos++];
            const int precision = info >> 4, id = info & 15;
            const std::size_t size = precision ? 128 : 64;
            if (precision > 1 || id > 3 || end - pos < size) return fail("bad quantization table");
            for (int i = 0; i < 64; ++i) {
                int q = in[pos++];
                if (precision) q = (q << 8) | in[pos++];
                quant[id][kZigZag[i]] = static_cast<std::uint16_t>(q);
            }
            haveQuant[id] = true;
        }
        return true;
    }

    bool huffmanTables(std::size_t end) {
        while (pos < end) {
            const int info = in[pos++];
            const int type = info >> 4, id = info & 15;
            if (type > 1 || id > 3 || end - pos < 16) return fail("bad Huffman table");
            HuffmanTable& t = type ? acTables[id] : dcTables[id];
            int counts[17] = {}, total = 0;
            for (int i = 1; i <= 16; ++i) total += counts[i] = in[pos++];
            if (total > 256 || end - pos < static_cast<std::size_t>(total)) return fail("bad Huffman table");
            std::memcpy(t.values, &in[pos], static_cast<std::size_t>(total));
            pos += static_cast<std::size_t>(total);
            int code = 0, k = 0;
            for (int len = 1; len <= 16; ++len) {
                t.offset[len] = k;
                t.minCode[len] = code;
                t.maxCode[len] = counts[len] ? code + counts[len] - 1 : -1;
                code += counts[len];
                k += counts[len];
                if (code > (1 << len)) return fail("bad Huffman table");
                code <<= 1;
            }
            t.present = true;
        }
        return true;
    }

    bool frame(std::size_t end) {
        if (haveFrame) return fail("more than one frame");
        if (end - pos < 6 || in[pos] != 8) return fail("only 8 bit precision is supported");
        height = in[pos + 1] << 8 | in[pos + 2];
        width = in[pos + 3] << 8 | in[pos + 4];
        const int n = in[pos + 5];
        pos += 6;
        if (!checkSize(width, height, error)) return false;
        if ((n != 1 && n != 3) || end - pos < static_cast<std::size_t>(n) * 3)
            return fail("only grayscale and three component images are supported");
        components.resize(static_cast<std::size_t>(n));
        for (Component& c : components) {
            c.id = in[pos];
            c.h = in[pos + 1] >> 4;
            c.v = in[pos + 1] & 15;
            c.quant = in[pos + 2];
            pos += 3;
            if (c.h < 1 || c.h > 4 || c.v < 1 || c.v > 4 || c.quant > 3) return fail("bad component");
            hMax = std::max(hMax, c.h);
            vMax = std::max(vMax, c.v);
        }
        mcusWide = (width + 8 * hMax - 1) / (8 * hMax);
        mcusHigh = (height + 8 * vMax - 1) / (8 * vMax);
        for (Component& c : components) {
            c.width = (width * c.h + hMax - 1) / hMax;
            c.height = (height * c.v + vMax - 1) / vMax;
            c.blocksWide = mcusWide * c.h;
            c.blocksHigh = mcusHigh * c.v;
            c.coefficients.assign(static_cast<std::size_t>(c.blocksWide) * static_cast<std::size_t>(c.blocksHigh) * 64, 0);
        }
        haveFrame = true;
        return true;
    }

    // One block of each scan type. `block` is 64 coefficients in natural order.
    bool sequential(Component& c, std::int16_t* block) {
        const int t = decode(dcTables[c.dc]);
        if (t < 0 || t > 15) return fail("bad DC code");
        c.pred = std::clamp(c.pred + extend(receive(t), t), -32768, 32767);
        block[0] = static_cast<std::int16_t>(c.pred);
        for (int k = 1; k < 64; ++k) {
            const int rs = decode(acTables[c.ac]);
            if (rs < 0) return fail("bad AC code");
            const int s = rs & 15, r = rs >> 4;
            if (!s) {
                if (r != 15) break;
                k += 15;
                continue;
            }
            k += r;
            if (k > 63) return fail("bad AC run");
            block[kZigZag[k]] = static_cast<std::int16_t>(extend(receive(s), s));
        }
        return true;
    }

    bool dcFirst(Component& c, std::int16_t* block, int al) {
        const int t = decode(dcTables[c.dc]);
        if (t < 0 || t > 15) return fail("bad DC code");
        c.pred = std::clamp(c.pred + extend(receive(t), t), -32768, 32767);
        block[0] = static_cast<std::int16_t>(c.pred * (1 << al));
        return true;
    }

    bool acFirst(Component& c, std::int16_t* block, int ss, int se, int al, int& eobRun) {
        if (eobRun) {
            --eobRun;
            return true;
        }
        for (int k = ss; k <= se; ++k) {
            const int rs = decode(acTables[c.ac]);
            if (rs < 0) return fail("bad AC code");
            const int s = rs & 15, r = rs >> 4;
            if (s) {
                k += r;
                if (k > se) return fail("bad AC run");
                block[kZigZag[k]] = static_cast<std::int16_t>(extend(receive(s), s) * (1 << al));
            } else if (r == 15) {
                k += 15;
            } else {
                eobRun = (1 << r) + receive(r) - 1;
                break;
            }
        }
        return true;
    }

    void refine(std::int16_t& v, int bit) {
        if (nextBit() && !(v & bit)) v = static_cast<std::int16_t>(v + (v > 0 ? bit : -bit));
    }

    bool acRefine(Component& c, std::int16_t* block, int ss, int se, int al, int& eobRun) {
        const int bit = 1 << al;
        int k = ss;
        if (!eobRun) {
            for (; k <= se; ++k) {
                const int rs = decode(acTables[c.ac]);
                if (rs < 0) return fail("bad AC code");
                int s = rs & 15, r = rs >> 4;
                if (s) {
                    if (s != 1) return fail("bad refinement");
                    s = nextBit() ? bit : -bit;
                } else if (r != 15) {
                    eobRun = (1 << r) + receive(r);
                    break;
                }
                // Skip r zero coefficients, refining the non-zero ones passed on the way.
                for (; k <= se; ++k) {
                    std::int16_t& v = block[kZigZag[k]];
                    if (v) refine(v, bit);
                    else if (r-- == 0) break;
                }
                if (s && k <= se) block[kZigZag[k]] = static_cast<std::int16_t>(s);
            }
        }
        if (eobRun) {
            for (; k <= se; ++k) {
                std::int16_t& v = block[kZigZag[k]];
                if (v) refine(v, bit);
            }
            --eobRun;
        }
        return true;
    }

    bool scan(std::size_t end) {
        if (!haveFrame) return fail("scan before frame");
        if (++scans > kMaxScans) return fail("too many scans");
        if (end - pos < 1) return fail("bad scan header");
        const int n = in[pos++];
        if (n < 1 || n > static_cast<int>(components.size()) || end - pos < static_cast<std::size_t>(n) * 2 + 3)
            return fail("bad scan header");
        std::array<Component*, 3> list{};
        for (int i = 0; i < n; ++i) {
            const int id = in[pos++], tables = in[pos++];
            for (Component& c : components)
                if (c.id == id) list[static_cast<std::size_t>(i)] = &c;
            Component* c = list[static_cast<std::size_t>(i)];
            if (!c || (tables >> 4) > 3 || (tables & 15) > 3) return fail("bad scan component");
            c->dc = tables >> 4;
            c->ac = tables & 15;
            c->pred = 0;
        }
        const int ss = in[pos], se = in[pos + 1], ah = in[pos + 2] >> 4, al = in[pos + 2] & 15;
        pos = end;
        if (progressive) {
            if (ss > 63 || se > 63 || ss > se || (ss == 0 && se != 0) || (ss > 0 && n != 1) || al > 13 || ah > 13)
                return fail("bad progression");
        }
        for (int i = 0; i < n; ++i) {
            const Component& c = *list[static_cast<std::size_t>(i)];
            const bool needDC = !progressive || (ss == 0 && ah == 0);
            const bool needAC = !progressive || ss > 0;
            if ((needDC && !dcTables[c.dc].present) || (needAC && !acTables[c.ac].present))
                return fail("missing Huffman table");
        }

        bitCount = 0;
        starved = false;
        int eobRun = 0, restartsLeft = restartInterval;
        // A scan of one component covers only its own blocks, without MCU padding.
        const bool single = n == 1;
        const int across = single ? (list[0]->width + 7) / 8 : mcusWide;
        const int down = single ? (list[0]->height + 7) / 8 : mcusHigh;
        for (int my = 0; my < down; ++my) {
            for (int mx = 0; mx < across; ++mx) {
                if (restartInterval && restartsLeft == 0) {
                    bitCount = 0;
                    if (in.size() - pos < 2 || in[pos] != 0xFF || in[pos + 1] < 0xD0 || in[pos + 1] > 0xD7)
                        return fail("missing restart marker");
                    pos += 2;
                    starved = false;
                    eobRun = 0;
                    for (Component& c : components) c.pred = 0;
                    restartsLeft = restartInterval;
                }
                --restartsLeft;
                for (int i = 0; i < n; ++i) {
                    Component& c = *list[static_cast<std::size_t>(i)];
                    const int bw = single ? 1 : c.h, bh = single ? 1 : c.v;
                    for (int by = 0; by < bh; ++by) {
                        for (int bx = 0; bx < bw; ++bx) {
                            const int x = single ? mx : mx * c.h + bx;
                            const int y = single ? my : my * c.v + by;
                            std::int16_t* block =
                                &c.coefficients[(static_cast<std::size_t>(y) * static_cast<std::size_t>(c.blocksWide) +
                                                 static_cast<std::size_t>(x)) *
                                                64];
                            bool ok = true;
                            if (!progressive) ok = sequential(c, block);
                            else if (ss == 0 && ah == 0) ok = dcFirst(c, block, al);
                            else if (ss == 0) {
                                if (nextBit()) block[0] = static_cast<std::int16_t>(block[0] | (1 << al));
                            } else if (ah == 0) ok = acFirst(c, block, ss, se, al, eobRun);
                            else ok = acRefine(c, block, ss, se, al, eobRun);
                            if (!ok) return false;
                        }
                    }
                }
                // A marker inside the data means the scan was cut short.
                if (starved && (mx + 1 < across || my + 1 < down)) return fail("truncated scan data");
            }
        }
        // Skip any padding up to the next marker.
        while (pos + 1 < in.size() && !(in[pos] == 0xFF && in[pos + 1] != 0x00 && in[pos + 1] != 0xFF)) ++pos;
        return true;
    }

    bool parse() {
        if (in.size() < 4 || in[0] != 0xFF || in[1] != 0xD8) return fail("not a JPEG file");
        pos = 2;
        while (true) {
            while (pos < in.size() && in[pos] != 0xFF) ++pos;
            while (pos < in.size() && in[pos] == 0xFF) ++pos;
            if (pos >= in.size()) return fail("truncated (no end marker)");
            const int marker = in[pos++];
            if (marker == 0xD9) break;
            if (marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7) || marker == 0x00) continue;
            if (in.size() - pos < 2) return fail("truncated");
            const std::size_t length = static_cast<std::size_t>(in[pos] << 8 | in[pos + 1]);
            if (length < 2 || length > in.size() - pos) return fail("truncated segment");
            const std::size_t end = pos + length;
            pos += 2;
            bool ok = true;
            if (marker == 0xDB) ok = quantTables(end);
            else if (marker == 0xC4) ok = huffmanTables(end);
            else if (marker == 0xC0 || marker == 0xC1 || marker == 0xC2) {
                progressive = marker == 0xC2;
                ok = frame(end);
            } else if (marker >= 0xC3 && marker <= 0xCF) {
                return fail("lossless, hierarchical and arithmetic coding are not supported");
            } else if (marker == 0xDD) {
                if (end - pos < 2) return fail("bad restart interval");
                restartInterval = in[pos] << 8 | in[pos + 1];
            } else if (marker == 0xEE && end - pos >= 12 && std::memcmp(&in[pos], "Adobe", 5) == 0) {
                adobeRGB = in[pos + 11] == 0;
            } else if (marker == 0xDA) {
                if (!scan(end)) return false;
                continue;
            }
            if (!ok) return false;
            pos = end;
        }
        if (!haveFrame || !scans) return fail("no image data");
        return true;
    }

    /// Dequantizes and inverse transforms one component into 8 bit samples.
    std::vector<std::uint8_t> reconstruct(const Component& c) const {
        static const auto basis = [] {
            std::array<float, 64> t{};
            for (int x = 0; x < 8; ++x)
                for (int u = 0; u < 8; ++u)
                    t[static_cast<std::size_t>(x * 8 + u)] = static_cast<float>(
                        (u == 0 ? std::sqrt(0.125) : 0.5) * std::cos((2 * x + 1) * u * 3.14159265358979323846 / 16));
            return t;
        }();
        const int stride = c.blocksWide * 8;
        std::vector<std::uint8_t> plane(static_cast<std::size_t>(stride) * static_cast<std::size_t>(c.blocksHigh * 8));
        const std::uint16_t* q = quant[c.quant];
        for (int by = 0; by < c.blocksHigh; ++by) {
            for (int bx = 0; bx < c.blocksWide; ++bx) {
                const std::int16_t* block =
                    &c.coefficients[(static_cast<std::size_t>(by) * static_cast<std::size_t>(c.blocksWide) +
                                     static_cast<std::size_t>(bx)) *
                                    64];
                float rows[64];
                for (int v = 0; v < 8; ++v)
                    for (int x = 0; x < 8; ++x) {
                        float sum = 0;
                        for (int u = 0; u < 8; ++u)
                            sum += basis[static_cast<std::size_t>(x * 8 + u)] *
                                   static_cast<float>(block[v * 8 + u] * q[v * 8 + u]);
                        rows[v * 8 + x] = sum;
                    }
                for (int y = 0; y < 8; ++y)
                    for (int x = 0; x < 8; ++x) {
                        float sum = 128.5f;
                        for (int v = 0; v < 8; ++v) sum += basis[static_cast<std::size_t>(y * 8 + v)] * rows[v * 8 + x];
                        plane[static_cast<std::size_t>((by * 8 + y) * stride + bx * 8 + x)] =
                            static_cast<std::uint8_t>(std::clamp(sum, 0.0f, 255.0f));
                    }
            }
        }
        return plane;
    }
};

} // namespace

bool decodeJPEG(std::span<const std::uint8_t> in, Image& out, std::string& error) {
    error.clear();
    Decoder d{in, 0, error};
    if (!d.parse()) return false;
    for (const Component& c : d.components)
        if (!d.haveQuant[c.quant]) return d.fail("missing quantization table");

    std::vector<std::vector<std::uint8_t>> planes;
    for (const Component& c : d.components) planes.push_back(d.reconstruct(c));

    out.width = d.width;
    out.height = d.height;
    out.rgba.resize(static_cast<std::size_t>(d.width) * static_cast<std::size_t>(d.height) * 4);
    for (int y = 0; y < d.height; ++y) {
        for (int x = 0; x < d.width; ++x) {
            float s[3] = {0, 128, 128};
            for (std::size_t i = 0; i < d.components.size(); ++i) {
                const Component& c = d.components[i];
                // Bilinear chroma upsampling with centred samples.
                const float fx = (static_cast<float>(x) + 0.5f) * static_cast<float>(c.h) / static_cast<float>(d.hMax) - 0.5f;
                const float fy = (static_cast<float>(y) + 0.5f) * static_cast<float>(c.v) / static_cast<float>(d.vMax) - 0.5f;
                const int x0 = static_cast<int>(std::floor(fx)), y0 = static_cast<int>(std::floor(fy));
                const float tx = fx - static_cast<float>(x0), ty = fy - static_cast<float>(y0);
                const auto at = [&](int px, int py) {
                    px = std::clamp(px, 0, c.width - 1);
                    py = std::clamp(py, 0, c.height - 1);
                    return static_cast<float>(planes[i][static_cast<std::size_t>(py) * static_cast<std::size_t>(c.blocksWide * 8) +
                                                        static_cast<std::size_t>(px)]);
                };
                const float top = at(x0, y0) + (at(x0 + 1, y0) - at(x0, y0)) * tx;
                const float bottom = at(x0, y0 + 1) + (at(x0 + 1, y0 + 1) - at(x0, y0 + 1)) * tx;
                s[i] = top + (bottom - top) * ty;
            }
            float r = s[0], g = s[0], b = s[0];
            if (d.components.size() == 3) {
                if (d.adobeRGB) {
                    g = s[1];
                    b = s[2];
                } else {
                    const float cb = s[1] - 128, cr = s[2] - 128;
                    r = s[0] + 1.402f * cr;
                    g = s[0] - 0.344136f * cb - 0.714136f * cr;
                    b = s[0] + 1.772f * cb;
                }
            }
            std::uint8_t* p = &out.rgba[(static_cast<std::size_t>(y) * static_cast<std::size_t>(d.width) +
                                         static_cast<std::size_t>(x)) *
                                        4];
            p[0] = static_cast<std::uint8_t>(std::clamp(r + 0.5f, 0.0f, 255.0f));
            p[1] = static_cast<std::uint8_t>(std::clamp(g + 0.5f, 0.0f, 255.0f));
            p[2] = static_cast<std::uint8_t>(std::clamp(b + 0.5f, 0.0f, 255.0f));
            p[3] = 255;
        }
    }
    return true;
}

} // namespace pyre::image
