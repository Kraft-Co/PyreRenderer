#include "core/log.h"

#include <cstdio>

namespace lumorel::detail {
namespace {
LogFn g_fn = nullptr;
void* g_user = nullptr;
} // namespace

void setLogCallback(LogFn fn, void* user) {
    g_fn = fn;
    g_user = user;
}

void logMessage(LogLevel level, const std::string& message) {
    if (g_fn) {
        g_fn(level, message.c_str(), g_user);
        return;
    }
    static const char* names[] = {"info", "warning", "error"};
    std::fprintf(stderr, "[lumorel %s] %s\n", names[static_cast<int>(level)], message.c_str());
}

} // namespace lumorel::detail
