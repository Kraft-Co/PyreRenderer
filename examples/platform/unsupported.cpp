// Placeholder for X11/GLX and Cocoa. The library builds on these systems;
// the example windows are not written yet.
#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
#include <chrono>
#include <cstdio>

#include "platform.h"

namespace platform {

std::unique_ptr<Window> createWindow(const WindowDesc&) {
    std::fprintf(stderr, "the example window layer is only written for Windows and the web so far\n");
    return nullptr;
}
void runLoop(std::function<bool()> frame) {
    while (frame()) {
    }
}
double seconds() {
    using clock = std::chrono::steady_clock;
    static const auto start = clock::now();
    return std::chrono::duration<double>(clock::now() - start).count();
}
std::vector<std::string> arguments(int argc, char** argv) {
    return std::vector<std::string>(argv + (argc > 0 ? 1 : 0), argv + argc);
}

} // namespace platform
#endif
