#include "gfx/gl_api.h"

#if defined(_WIN32)
// Declared by hand so the library never includes <windows.h>.
extern "C" {
__declspec(dllimport) void* __stdcall LoadLibraryA(const char* name);
__declspec(dllimport) void* __stdcall GetProcAddress(void* module, const char* name);
__declspec(dllimport) void* __stdcall wglGetProcAddress(const char* name);
}
#elif defined(__EMSCRIPTEN__)
extern "C" void* eglGetProcAddress(const char* name);
#else
#include <dlfcn.h>
#include <initializer_list>
#endif

namespace pyre::gfx::gl {

#define PYRE_GL_DEFINE(req, ret, name, args) PFN_##name name = nullptr;
PYRE_GL_FUNCTIONS(PYRE_GL_DEFINE)
#undef PYRE_GL_DEFINE

namespace {

#if defined(_WIN32)
void* platformProc(const char* name) {
    void* p = wglGetProcAddress(name);
    const auto v = reinterpret_cast<std::intptr_t>(p);
    // Some drivers return 1, 2, 3 or -1 instead of null. OpenGL 1.1 entry points
    // are only exported by opengl32.dll itself.
    if (v >= -1 && v <= 3) {
        static void* module = LoadLibraryA("opengl32.dll");
        p = module ? GetProcAddress(module, name) : nullptr;
    }
    return p;
}
#elif defined(__EMSCRIPTEN__)
void* platformProc(const char* name) { return eglGetProcAddress(name); }
#else
void* platformProc(const char* name) {
    using GetProc = void* (*)(const char*);
    static void* lib = [] {
        for (const char* n : {"libGL.so.1", "libGL.so", "libEGL.so.1",
                              "/System/Library/Frameworks/OpenGL.framework/OpenGL"}) {
            if (void* h = dlopen(n, RTLD_NOW | RTLD_GLOBAL)) return h;
        }
        return static_cast<void*>(nullptr);
    }();
    if (!lib) return nullptr;
    static GetProc getProc = [] {
        if (void* f = dlsym(lib, "glXGetProcAddress")) return reinterpret_cast<GetProc>(f);
        return reinterpret_cast<GetProc>(dlsym(lib, "eglGetProcAddress"));
    }();
    if (getProc) {
        if (void* p = getProc(name)) return p;
    }
    return dlsym(lib, name);
}
#endif

} // namespace

const char* load(ProcLoader loader) {
    if (!loader) loader = platformProc;
    const char* missing = nullptr;
    char full[64];
#define PYRE_GL_LOAD(req, ret, fn, args)                                   \
    {                                                                    \
        const char* src = "gl" #fn;                                      \
        int i = 0;                                                       \
        for (; src[i] && i < 63; ++i) full[i] = src[i];                  \
        full[i] = 0;                                                     \
        fn = reinterpret_cast<PFN_##fn>(loader(full));                   \
        if (!fn && req && !missing) missing = "gl" #fn;                  \
    }
    PYRE_GL_FUNCTIONS(PYRE_GL_LOAD)
#undef PYRE_GL_LOAD
    return missing;
}

} // namespace pyre::gfx::gl
