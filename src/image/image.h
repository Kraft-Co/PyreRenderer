#pragma once
// Image decoders. Every input is treated as hostile: sizes are limited before any
// allocation and every read is bounds checked.
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace pyre::image {

constexpr int kMaxDimension = 16384;
constexpr std::size_t kMaxPixels = std::size_t{1} << 26; // 8192 x 8192

struct Image {
    int width = 0, height = 0;
    std::vector<std::uint8_t> rgba; // top row first
};
struct HdrImage {
    int width = 0, height = 0;
    std::vector<float> rgba; // linear, top row first
};

inline bool checkSize(long long w, long long h, std::string& error) {
    if (w <= 0 || h <= 0 || w > kMaxDimension || h > kMaxDimension ||
        static_cast<std::size_t>(w) * static_cast<std::size_t>(h) > kMaxPixels) {
        error = "image size " + std::to_string(w) + "x" + std::to_string(h) + " is not supported";
        return false;
    }
    return true;
}

/// Decompresses a zlib stream (RFC 1950/1951). Fails rather than exceed maxOutput.
bool inflateZlib(std::span<const std::uint8_t> in, std::vector<std::uint8_t>& out, std::size_t maxOutput,
                 std::string& error);

bool decodePNG(std::span<const std::uint8_t> in, Image& out, std::string& error);
/// Baseline, extended sequential and progressive Huffman JPEG, grayscale or colour.
bool decodeJPEG(std::span<const std::uint8_t> in, Image& out, std::string& error);
/// Radiance RGBE (.hdr).
bool decodeHDR(std::span<const std::uint8_t> in, HdrImage& out, std::string& error);
/// PNG or JPEG, chosen by the file's signature.
bool decodeImage(std::span<const std::uint8_t> in, Image& out, std::string& error);

} // namespace pyre::image
