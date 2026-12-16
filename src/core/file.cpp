#include "core/file.h"

#include <fstream>
#include <system_error>

namespace lumorel::detail {

std::filesystem::path pathFromUtf8(const std::string& utf8) {
    try {
        return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
    } catch (...) {
        return {}; // not valid UTF-8
    }
}

std::string utf8FromPath(const std::filesystem::path& p) {
    const std::u8string s = p.generic_u8string();
    return std::string(s.begin(), s.end());
}

bool readFile(const std::string& utf8Path, std::vector<std::uint8_t>& out, std::string& error,
              std::size_t maxBytes) {
    const std::filesystem::path path = pathFromUtf8(utf8Path);
    std::error_code ec;
    if (path.empty() || !std::filesystem::is_regular_file(path, ec)) {
        error = "file not found: " + utf8Path;
        return false;
    }
    const auto size = std::filesystem::file_size(path, ec);
    if (ec || size > maxBytes) {
        error = "file is too large or unreadable: " + utf8Path;
        return false;
    }
    std::ifstream in(path, std::ios::binary);
    out.resize(static_cast<std::size_t>(size));
    if (!in || (size && !in.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(size)))) {
        error = "cannot read file: " + utf8Path;
        return false;
    }
    return true;
}

bool writeFile(const std::string& utf8Path, const void* data, std::size_t size) {
    const std::filesystem::path path = pathFromUtf8(utf8Path);
    if (path.empty()) return false;
    std::ofstream out(path, std::ios::binary);
    out.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
    return static_cast<bool>(out);
}

} // namespace lumorel::detail
