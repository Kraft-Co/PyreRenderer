#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace lumorel::detail {

/// Converts a UTF-8 string to a path, so non-ASCII names work on every platform.
std::filesystem::path pathFromUtf8(const std::string& utf8);
std::string utf8FromPath(const std::filesystem::path& p);

/// Reads a whole file. Fails on missing files, directories and files over maxBytes.
bool readFile(const std::string& utf8Path, std::vector<std::uint8_t>& out, std::string& error,
              std::size_t maxBytes = std::size_t{1} << 30);
bool writeFile(const std::string& utf8Path, const void* data, std::size_t size);

} // namespace lumorel::detail
