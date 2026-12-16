#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include <windowsx.h>

#include <chrono>
#include <cstdio>

#include "platform.h"

// Ask hybrid-graphics laptops for the discrete GPU.
extern "C" {
__declspec(dllexport) DWORD NvOptimusEnablement = 1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}

namespace platform {
namespace {

constexpr int WGL_CONTEXT_MAJOR = 0x2091, WGL_CONTEXT_MINOR = 0x2092, WGL_CONTEXT_PROFILE = 0x9126;
constexpr int WGL_CONTEXT_CORE_BIT = 0x1;
using CreateContextAttribs = HGLRC(WINAPI*)(HDC, HGLRC, const int*);
using SwapInterval = BOOL(WINAPI*)(int);

std::wstring widen(const std::string& s) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

class Win32Window final : public Window {
public:
    ~Win32Window() override {
        if (context_) {
            wglMakeCurrent(nullptr, nullptr);
            wglDeleteContext(context_);
        }
        if (hwnd_) DestroyWindow(hwnd_);
    }

    bool init(const WindowDesc& d) {
        SetProcessDPIAware();
        const HINSTANCE instance = GetModuleHandleW(nullptr);
        WNDCLASSW wc{};
        wc.style = CS_OWNDC;
        wc.lpfnWndProc = &Win32Window::proc;
        wc.hInstance = instance;
        wc.hCursor = LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_ARROW));
        wc.lpszClassName = L"LumorelExample";
        RegisterClassW(&wc);
        const DWORD style = d.visible ? WS_OVERLAPPEDWINDOW : WS_POPUP;
        RECT r{0, 0, d.width, d.height};
        AdjustWindowRect(&r, style, FALSE);
        hwnd_ = CreateWindowExW(0, wc.lpszClassName, widen(d.title).c_str(), style, CW_USEDEFAULT, CW_USEDEFAULT,
                                r.right - r.left, r.bottom - r.top, nullptr, nullptr, instance, this);
        if (!hwnd_) return false;
        dc_ = GetDC(hwnd_);
        PIXELFORMATDESCRIPTOR pfd{};
        pfd.nSize = sizeof(pfd);
        pfd.nVersion = 1;
        pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
        pfd.iPixelType = PFD_TYPE_RGBA;
        pfd.cColorBits = 32;
        pfd.cDepthBits = 24;
        const int format = ChoosePixelFormat(dc_, &pfd);
        if (!format || !SetPixelFormat(dc_, format, &pfd)) return false;
        const HGLRC temp = wglCreateContext(dc_);
        if (!temp || !wglMakeCurrent(dc_, temp)) return false;
        const auto create = reinterpret_cast<CreateContextAttribs>(
            reinterpret_cast<void*>(wglGetProcAddress("wglCreateContextAttribsARB")));
        if (create) {
            const int attribs[] = {WGL_CONTEXT_MAJOR,   3, WGL_CONTEXT_MINOR, 3,
                                   WGL_CONTEXT_PROFILE, WGL_CONTEXT_CORE_BIT, 0};
            context_ = create(dc_, nullptr, attribs);
        }
        wglMakeCurrent(nullptr, nullptr);
        wglDeleteContext(temp);
        if (!context_ || !wglMakeCurrent(dc_, context_)) return false;
        if (const auto interval = reinterpret_cast<SwapInterval>(
                reinterpret_cast<void*>(wglGetProcAddress("wglSwapIntervalEXT"))))
            interval(d.vsync ? 1 : 0);
        if (d.visible) ShowWindow(hwnd_, SW_SHOW);
        width_ = d.width;
        height_ = d.height;
        return true;
    }

    bool poll(Input& input) override {
        input_.mouseDX = input_.mouseDY = input_.wheel = 0;
        input_.pressed.clear();
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        input = input_;
        return !closed_;
    }
    void swap() override { SwapBuffers(dc_); }
    void size(int& w, int& h) const override {
        w = width_;
        h = height_;
    }
    void setTitle(const std::string& title) override { SetWindowTextW(hwnd_, widen(title).c_str()); }

private:
    static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) {
            const auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        }
        auto* self = reinterpret_cast<Win32Window*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (self && self->handle(hwnd, msg, wp, lp)) return 0;
        return DefWindowProcW(hwnd, msg, wp, lp);
    }

    bool handle(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        const int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
        switch (msg) {
        case WM_CLOSE: closed_ = true; return true;
        case WM_SIZE:
            width_ = LOWORD(lp);
            height_ = HIWORD(lp);
            return true;
        case WM_LBUTTONDOWN:
        case WM_RBUTTONDOWN:
            (msg == WM_LBUTTONDOWN ? input_.leftDown : input_.rightDown) = true;
            lastX_ = x;
            lastY_ = y;
            SetCapture(hwnd);
            return true;
        case WM_LBUTTONUP:
        case WM_RBUTTONUP:
            (msg == WM_LBUTTONUP ? input_.leftDown : input_.rightDown) = false;
            if (!input_.leftDown && !input_.rightDown) ReleaseCapture();
            return true;
        case WM_MOUSEMOVE:
            input_.mouseDX += static_cast<float>(x - lastX_);
            input_.mouseDY += static_cast<float>(y - lastY_);
            lastX_ = x;
            lastY_ = y;
            return true;
        case WM_MOUSEWHEEL:
            input_.wheel += static_cast<float>(GET_WHEEL_DELTA_WPARAM(wp)) / WHEEL_DELTA;
            return true;
        case WM_KEYDOWN:
            input_.pressed.push_back(static_cast<int>(wp));
            return true;
        default: return false;
        }
    }

    HWND hwnd_ = nullptr;
    HDC dc_ = nullptr;
    HGLRC context_ = nullptr;
    Input input_;
    int width_ = 0, height_ = 0, lastX_ = 0, lastY_ = 0;
    bool closed_ = false;
};

} // namespace

std::unique_ptr<Window> createWindow(const WindowDesc& desc) {
    auto w = std::make_unique<Win32Window>();
    if (!w->init(desc)) {
        std::fprintf(stderr, "cannot create an OpenGL 3.3 window\n");
        return nullptr;
    }
    return w;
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

std::vector<std::string> arguments(int, char**) {
    // argv uses the ANSI code page, so ask for the wide command line instead.
    std::vector<std::string> out;
    int count = 0;
    wchar_t** wide = CommandLineToArgvW(GetCommandLineW(), &count);
    for (int i = 1; wide && i < count; ++i) {
        const int n = WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, nullptr, 0, nullptr, nullptr);
        std::string s(static_cast<std::size_t>(n > 0 ? n - 1 : 0), '\0');
        if (n > 1) WideCharToMultiByte(CP_UTF8, 0, wide[i], -1, s.data(), n, nullptr, nullptr);
        out.push_back(std::move(s));
    }
    LocalFree(wide);
    return out;
}

} // namespace platform
#endif
