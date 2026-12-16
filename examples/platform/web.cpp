#if defined(__EMSCRIPTEN__)
#include <emscripten.h>
#include <emscripten/html5.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "platform.h"

namespace platform {
namespace {

class WebWindow final : public Window {
public:
    bool init() {
        EmscriptenWebGLContextAttributes a;
        emscripten_webgl_init_context_attributes(&a);
        a.majorVersion = 2;
        a.alpha = false;
        a.antialias = false;
        a.depth = false;
        a.powerPreference = EM_WEBGL_POWER_PREFERENCE_HIGH_PERFORMANCE;
        const auto context = emscripten_webgl_create_context("#canvas", &a);
        if (context <= 0 || emscripten_webgl_make_context_current(context) != EMSCRIPTEN_RESULT_SUCCESS) return false;
        context_ = context;
        enableExtensions();
        emscripten_set_mousedown_callback("#canvas", this, false, &WebWindow::mouse);
        emscripten_set_mouseup_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, this, false, &WebWindow::mouse);
        emscripten_set_mousemove_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, this, false, &WebWindow::mouse);
        emscripten_set_wheel_callback("#canvas", this, false, &WebWindow::wheel);
        emscripten_set_keydown_callback(EMSCRIPTEN_EVENT_TARGET_DOCUMENT, this, false, &WebWindow::key);
        emscripten_set_touchstart_callback("#canvas", this, false, &WebWindow::touch);
        emscripten_set_touchmove_callback("#canvas", this, false, &WebWindow::touch);
        emscripten_set_touchend_callback("#canvas", this, false, &WebWindow::touch);
        emscripten_set_touchcancel_callback("#canvas", this, false, &WebWindow::touch);
        emscripten_set_webglcontextlost_callback("#canvas", this, false, &WebWindow::lostOrRestored);
        emscripten_set_webglcontextrestored_callback("#canvas", this, false, &WebWindow::lostOrRestored);
        return true;
    }

    bool poll(Input& input) override {
        input = input_;
        input_.mouseDX = input_.mouseDY = input_.wheel = 0;
        input_.pressed.clear();
        return true;
    }
    void swap() override {} // the browser presents when the frame callback returns
    void size(int& w, int& h) const override {
        double cssW = 0, cssH = 0;
        emscripten_get_element_css_size("#canvas", &cssW, &cssH);
        const double ratio = std::min(emscripten_get_device_pixel_ratio(), 2.0);
        w = static_cast<int>(cssW * ratio);
        h = static_cast<int>(cssH * ratio);
        int oldW = 0, oldH = 0;
        emscripten_get_canvas_element_size("#canvas", &oldW, &oldH);
        if (w != oldW || h != oldH) emscripten_set_canvas_element_size("#canvas", w, h);
    }
    void setTitle(const std::string& title) override { emscripten_set_window_title(title.c_str()); }
    bool contextLost() const override { return lost_; }
    bool takeContextRestored() override {
        const bool r = restored_;
        if (r) enableExtensions(); // a restored context starts with every extension off
        restored_ = false;
        return r;
    }

private:
    void enableExtensions() {
        for (const char* name : {"EXT_color_buffer_float", "EXT_texture_filter_anisotropic"})
            emscripten_webgl_enable_extension(context_, name);
    }
    static EM_BOOL mouse(int type, const EmscriptenMouseEvent* e, void* user) {
        Input& in = static_cast<WebWindow*>(user)->input_;
        const bool left = e->button == 0;
        if (type == EMSCRIPTEN_EVENT_MOUSEDOWN) (left ? in.leftDown : in.rightDown) = true;
        else if (type == EMSCRIPTEN_EVENT_MOUSEUP) (left ? in.leftDown : in.rightDown) = false;
        else {
            in.mouseDX += static_cast<float>(e->movementX);
            in.mouseDY += static_cast<float>(e->movementY);
        }
        return EM_TRUE;
    }
    static EM_BOOL wheel(int, const EmscriptenWheelEvent* e, void* user) {
        static_cast<WebWindow*>(user)->input_.wheel += e->deltaY > 0 ? -1.0f : 1.0f;
        return EM_TRUE;
    }
    static EM_BOOL key(int, const EmscriptenKeyboardEvent* e, void* user) {
        if (e->ctrlKey || e->metaKey || e->altKey) return EM_FALSE;
        const int code = static_cast<int>(e->keyCode);
        if ((code >= 'A' && code <= 'Z') || code == 32) static_cast<WebWindow*>(user)->input_.pressed.push_back(code);
        return EM_FALSE;
    }
    // One finger orbits, two fingers pinch to zoom.
    static EM_BOOL touch(int type, const EmscriptenTouchEvent* e, void* user) {
        WebWindow& self = *static_cast<WebWindow*>(user);
        const int n = e->numTouches;
        const float x = n > 0 ? static_cast<float>(e->touches[0].clientX) : 0;
        const float y = n > 0 ? static_cast<float>(e->touches[0].clientY) : 0;
        const float spread = n > 1 ? std::hypot(static_cast<float>(e->touches[1].clientX) - x,
                                                static_cast<float>(e->touches[1].clientY) - y)
                                   : 0;
        if (type == EMSCRIPTEN_EVENT_TOUCHMOVE) {
            if (n == 1) {
                self.input_.leftDown = true;
                self.input_.mouseDX += x - self.lastX_;
                self.input_.mouseDY += y - self.lastY_;
            } else if (self.spread_ > 0) {
                self.input_.wheel += (spread - self.spread_) * 0.03f;
            }
        } else {
            self.input_.leftDown = false;
        }
        self.lastX_ = x;
        self.lastY_ = y;
        self.spread_ = spread;
        return EM_TRUE;
    }
    static EM_BOOL lostOrRestored(int type, const void*, void* user) {
        WebWindow& self = *static_cast<WebWindow*>(user);
        self.lost_ = type == EMSCRIPTEN_EVENT_WEBGLCONTEXTLOST;
        if (!self.lost_) self.restored_ = true;
        return EM_TRUE; // prevents the default, so the context can come back
    }

    EMSCRIPTEN_WEBGL_CONTEXT_HANDLE context_ = 0;
    Input input_;
    float lastX_ = 0, lastY_ = 0, spread_ = 0;
    bool lost_ = false, restored_ = false;
};

std::function<bool()> g_frame;

void tick() {
    if (g_frame && !g_frame()) emscripten_cancel_main_loop();
}

} // namespace

std::unique_ptr<Window> createWindow(const WindowDesc& desc) {
    auto w = std::make_unique<WebWindow>();
    if (!w->init()) {
        std::fprintf(stderr, "this browser cannot create a WebGL 2 context\n");
        return nullptr;
    }
    w->setTitle(desc.title);
    return w;
}

void runLoop(std::function<bool()> frame) {
    g_frame = std::move(frame);
    emscripten_set_main_loop(tick, 0, false);
}

double seconds() { return emscripten_get_now() / 1000.0; }

std::vector<std::string> arguments(int argc, char** argv) {
    return std::vector<std::string>(argv + (argc > 0 ? 1 : 0), argv + argc);
}

} // namespace platform
#endif
