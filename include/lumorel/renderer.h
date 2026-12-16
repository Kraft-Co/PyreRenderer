#pragma once
#include <memory>
#include <string>

#include <lumorel/types.h>

namespace lumorel {

struct RendererDesc {
    int width = 1280;
    int height = 720;
    LogFn log = nullptr; // defaults to stderr
    void* logUser = nullptr;
    ProcLoader getProcAddress = nullptr; // defaults to the built-in loader
};

/// Draws with the OpenGL context that is current on the calling thread.
/// Create it after the context, use it and destroy it with that context current.
class Renderer {
public:
    explicit Renderer(const RendererDesc& desc = {});
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    /// False if the context cannot be used. Every other call is then a no-op.
    bool ok() const;
    /// Sizes of zero are allowed (a minimised window); nothing is drawn until resized.
    void resize(int width, int height);
    void clear(float r, float g, float b);
    /// Writes the current framebuffer to a PNG.
    bool saveScreenshot(const std::string& utf8Path);

private:
    struct Impl;
    std::unique_ptr<Impl> m;
};

} // namespace lumorel
