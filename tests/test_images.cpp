// Decoders against reference files (tools/gen_fixtures.py), then against damaged ones.
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "core/file.h"
#include "image/image.h"
#include "image/png_write.h"
#include "test.h"

using namespace pyre;

namespace {
std::vector<std::uint8_t> load(const std::string& name) {
    std::vector<std::uint8_t> data;
    std::string e;
    CHECK(detail::readFile(std::string(PYRE_TEST_DATA) + "/" + name, data, e));
    return data;
}

const char* kPngCases[] = {"png_t0_d1", "png_t0_d2", "png_t0_d4", "png_t0_d8", "png_t0_d16", "png_t2_d8",
                           "png_t2_d16", "png_t3_d1", "png_t3_d2", "png_t3_d4", "png_t3_d8", "png_t4_d8",
                           "png_t4_d16", "png_t6_d8", "png_t6_d16", "png_interlaced_rgb", "png_interlaced_pal",
                           "png_key_gray", "png_key_rgb", "png_stored"};
const char* kJpegCases[] = {"jpg_gray", "jpg_444", "jpg_420", "jpg_422_restart", "jpg_progressive_gray",
                            "jpg_progressive_420"};

template <class Decode> void damage(const std::vector<std::uint8_t>& whole, Decode decode) {
    // Every truncation must be rejected; random damage must not crash or read out of bounds.
    for (std::size_t n = 0; n + 16 < whole.size(); n += 1 + whole.size() / 97) {
        const std::vector<std::uint8_t> cut(whole.begin(), whole.begin() + static_cast<std::ptrdiff_t>(n));
        CHECK(!decode(cut));
    }
    std::mt19937 rng(7);
    for (int i = 0; i < 400; ++i) {
        std::vector<std::uint8_t> broken = whole;
        for (int k = 0; k <= i % 6; ++k) broken[rng() % broken.size()] = static_cast<std::uint8_t>(rng());
        decode(broken);
    }
}
} // namespace

TEST(png_reference_images) {
    for (const char* name : kPngCases) {
        image::Image img;
        std::string e;
        const bool ok = image::decodePNG(load(std::string(name) + ".png"), img, e);
        const auto expected = load(std::string(name) + ".rgba");
        if (!ok || img.rgba != expected) std::printf("  %s: %s\n", name, e.c_str());
        CHECK(ok);
        CHECK(img.rgba == expected);
    }
}

TEST(jpeg_reference_images) {
    for (const char* name : kJpegCases) {
        image::Image img, ref;
        std::string e;
        const bool ok = image::decodeJPEG(load(std::string(name) + ".jpg"), img, e);
        CHECK(image::decodePNG(load(std::string(name) + ".ref.png"), ref, e));
        if (!ok) std::printf("  %s: %s\n", name, e.c_str());
        CHECK(ok && img.width == ref.width && img.height == ref.height);
        if (!ok || img.rgba.size() != ref.rgba.size()) continue;
        double sum = 0;
        int worst = 0;
        for (std::size_t i = 0; i < img.rgba.size(); ++i) {
            const int d = std::abs(int(img.rgba[i]) - int(ref.rgba[i]));
            sum += d;
            worst = std::max(worst, d);
        }
        const double mean = sum / static_cast<double>(img.rgba.size());
        std::printf("  %s: mean difference %.3f, largest %d\n", name, mean, worst);
        // Codecs differ slightly in IDCT rounding and chroma upsampling.
        const bool subsampled = std::string(name).find("42") != std::string::npos;
        CHECK(mean < (subsampled ? 2.5 : 1.0));
        CHECK(worst <= (subsampled ? 40 : 4));
    }
}

TEST(hdr_reference_images) {
    for (const char* name : {"hdr_rle", "hdr_flat"}) {
        image::HdrImage img;
        std::string e;
        CHECK(image::decodeHDR(load(std::string(name) + ".hdr"), img, e));
        const auto expected = load(std::string(name) + ".f32");
        CHECK(img.rgba.size() * 4 == expected.size());
        if (img.rgba.size() * 4 == expected.size())
            CHECK(std::memcmp(img.rgba.data(), expected.data(), expected.size()) == 0);
    }
}

TEST(damaged_files) {
    for (const char* name : {"png_t6_d8", "png_interlaced_pal", "png_t2_d16"})
        damage(load(std::string(name) + ".png"), [](const std::vector<std::uint8_t>& d) {
            image::Image img;
            std::string e;
            return image::decodePNG(d, img, e);
        });
    for (const char* name : kJpegCases)
        damage(load(std::string(name) + ".jpg"), [](const std::vector<std::uint8_t>& d) {
            image::Image img;
            std::string e;
            return image::decodeJPEG(d, img, e);
        });
    damage(load("hdr_rle.hdr"), [](const std::vector<std::uint8_t>& d) {
        image::HdrImage img;
        std::string e;
        return image::decodeHDR(d, img, e);
    });
}

TEST(hostile_headers) {
    image::Image img;
    image::HdrImage hdr;
    std::string e;
    const std::string huge = "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 99999999 +X 99999999\n";
    CHECK(!image::decodeHDR({reinterpret_cast<const std::uint8_t*>(huge.data()), huge.size()}, hdr, e));
    // A JPEG claiming 65535 x 65535.
    const std::uint8_t jpeg[] = {0xFF, 0xD8, 0xFF, 0xC0, 0, 11, 8, 0xFF, 0xFF, 0xFF, 0xFF, 1, 1, 0x11, 0};
    CHECK(!image::decodeJPEG(jpeg, img, e));
    CHECK(!image::decodeImage({}, img, e));
}

TEST(inflate_limits) {
    // A valid stream that expands to 4000 bytes must be refused when 100 were expected.
    const std::vector<std::uint8_t> pixels(4 * 1000, 7);
    const auto png = image::encodePNG(1000, 1, pixels.data(), true);
    std::vector<std::uint8_t> idat(png.begin() + 8 + 25 + 8, png.end() - 12 - 4), out;
    std::string e;
    CHECK(image::inflateZlib(idat, out, 4001, e));
    CHECK(out.size() == 4001);
    CHECK(!image::inflateZlib(idat, out, 100, e));
    for (std::size_t n = 0; n < idat.size(); ++n)
        CHECK(!image::inflateZlib({idat.data(), n}, out, 4001, e));
}

TEST(png_round_trip) {
    std::vector<std::uint8_t> pixels(31 * 17 * 4);
    std::mt19937 rng(3);
    for (auto& p : pixels) p = static_cast<std::uint8_t>(rng() % 5);
    const auto png = image::encodePNG(31, 17, pixels.data(), true);
    image::Image img;
    std::string e;
    CHECK(image::decodePNG(png, img, e));
    CHECK(img.rgba == pixels);
}
