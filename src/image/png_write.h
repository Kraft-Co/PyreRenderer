#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace lumorel::image {

/// Encodes 8-bit RGBA rows (top row first) as an RGB PNG, or RGBA if keepAlpha.
std::vector<std::uint8_t> encodePNG(int width, int height, const std::uint8_t* rgba, bool keepAlpha);
bool writePNG(const std::string& utf8Path, int width, int height, const std::uint8_t* rgba, bool keepAlpha);

} // namespace lumorel::image
