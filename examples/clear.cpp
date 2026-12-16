// The smallest Lumorel program: open a window and clear it.
#include <cmath>
#include <string>

#include <lumorel/renderer.h>

#include "platform.h"

int main(int argc, char** argv) {
    std::string screenshot;
    const auto args = platform::arguments(argc, argv);
    for (std::size_t i = 0; i + 1 < args.size(); ++i)
        if (args[i] == "--screenshot") screenshot = args[i + 1];

    auto window = platform::createWindow({.title = "Lumorel - clear", .visible = screenshot.empty()});
    if (!window) return 1;
    lumorel::Renderer renderer;
    if (!renderer.ok()) return 1;

    int exitCode = 0;
    platform::runLoop([&] {
        platform::Input input;
        if (!window->poll(input)) return false;
        int w = 0, h = 0;
        window->size(w, h);
        renderer.resize(w, h);
        const float t = screenshot.empty() ? static_cast<float>(platform::seconds()) : 0.0f;
        renderer.clear(0.08f, 0.10f + 0.05f * std::sin(t), 0.18f);
        if (!screenshot.empty()) {
            if (!renderer.saveScreenshot(screenshot)) exitCode = 1;
            return false;
        }
        window->swap();
        return true;
    });
    return exitCode;
}
