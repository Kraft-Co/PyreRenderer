#include <lumorel/renderer.h>

#include <algorithm>
#include <vector>

#include "core/log.h"
#include "gfx/gfx.h"
#include "image/png_write.h"

namespace lumorel {

struct Renderer::Impl {
    bool ok = false;
    int width = 0;
    int height = 0;
    gfx::Caps caps;
};

Renderer::Renderer(const RendererDesc& desc) : m(std::make_unique<Impl>()) {
    detail::setLogCallback(desc.log, desc.logUser);
    std::string error;
    m->ok = gfx::init(desc.getProcAddress, m->caps, error);
    if (!m->ok) {
        detail::logError(error);
        return;
    }
    detail::logInfo("OpenGL " + m->caps.version + " on " + m->caps.renderer);
    resize(desc.width, desc.height);
}

Renderer::~Renderer() = default;

bool Renderer::ok() const { return m->ok; }

void Renderer::resize(int width, int height) {
    m->width = std::max(width, 0);
    m->height = std::max(height, 0);
}

void Renderer::clear(float r, float g, float b) {
    if (!m->ok || !m->width || !m->height) return;
    gfx::viewport(0, 0, m->width, m->height);
    gfx::setState({});
    gfx::clearColor(r, g, b, 1.0f);
}

bool Renderer::saveScreenshot(const std::string& path) {
    if (!m->ok || !m->width || !m->height) return false;
    const std::size_t stride = static_cast<std::size_t>(m->width) * 4;
    std::vector<std::uint8_t> pixels(stride * static_cast<std::size_t>(m->height));
    gfx::readPixelsRGBA8(0, 0, m->width, m->height, pixels.data());
    // OpenGL returns the bottom row first.
    for (int y = 0; y < m->height / 2; ++y)
        std::swap_ranges(pixels.begin() + static_cast<std::ptrdiff_t>(stride * static_cast<std::size_t>(y)),
                         pixels.begin() + static_cast<std::ptrdiff_t>(stride * static_cast<std::size_t>(y + 1)),
                         pixels.begin() +
                             static_cast<std::ptrdiff_t>(stride * static_cast<std::size_t>(m->height - 1 - y)));
    if (!image::writePNG(path, m->width, m->height, pixels.data(), false)) {
        detail::logError("cannot write screenshot: " + path);
        return false;
    }
    return true;
}

} // namespace lumorel
