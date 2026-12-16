#pragma once
#include <string>

#include <lumorel/types.h>

namespace lumorel::detail {

void setLogCallback(LogFn fn, void* user);
void logMessage(LogLevel level, const std::string& message);

inline void logInfo(const std::string& m) { logMessage(LogLevel::Info, m); }
inline void logWarn(const std::string& m) { logMessage(LogLevel::Warning, m); }
inline void logError(const std::string& m) { logMessage(LogLevel::Error, m); }

} // namespace lumorel::detail
