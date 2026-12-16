#pragma once
// A minimal window + OpenGL context layer used by the examples and tests.
// It is not part of the library.
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace platform {

struct Input {
    float mouseDX = 0, mouseDY = 0; // movement since the last poll, in pixels
    float wheel = 0;                // positive scrolls away from the user
    bool leftDown = false, rightDown = false;
    std::vector<int> pressed;       // upper-case ASCII, or Escape (27) and Space (32)
};

struct WindowDesc {
    std::string title = "Pyre";
    int width = 1280;
    int height = 720;
    bool visible = true;
    bool vsync = true;
};

class Window {
public:
    virtual ~Window() = default;
    /// Processes events. Returns false when the window should close.
    virtual bool poll(Input& input) = 0;
    virtual void swap() = 0;
    virtual void size(int& width, int& height) const = 0;
    virtual void setTitle(const std::string& title) = 0;
    /// True while the graphics context is lost (web only).
    virtual bool contextLost() const { return false; }
    /// True once after a lost context returns; every GPU object must then be made again.
    virtual bool takeContextRestored() { return false; }
};

/// Creates a window with an OpenGL 3.3 core (or WebGL 2) context current. Null on failure.
std::unique_ptr<Window> createWindow(const WindowDesc& desc);

/// Calls `frame` until it returns false. On the web this hands control to the browser.
void runLoop(std::function<bool()> frame);

double seconds();

/// Command line arguments as UTF-8, without the program name.
std::vector<std::string> arguments(int argc, char** argv);

} // namespace platform
