#pragma once
#include <cstdint>

namespace lumorel {

enum class LogLevel { Info, Warning, Error };
using LogFn = void (*)(LogLevel level, const char* message, void* user);

/// Returns the address of an OpenGL function. Only needed to override the built-in loader.
using ProcLoader = void* (*)(const char* name);

struct MeshHandle {
    std::uint32_t id = 0;
    bool valid() const { return id != 0; }
};
struct MaterialHandle {
    std::uint32_t id = 0;
    bool valid() const { return id != 0; }
};
struct TextureHandle {
    std::uint32_t id = 0;
    bool valid() const { return id != 0; }
};
struct EnvironmentHandle {
    std::uint32_t id = 0;
    bool valid() const { return id != 0; }
};

} // namespace lumorel
