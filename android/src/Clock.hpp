#pragma once

#include <chrono>

namespace javaui::android {

// A crash within this time after the first drawing is blamed on it (see CrashGuard).
inline constexpr double kGuardSeconds = 10.0;

inline double now() noexcept {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

} // namespace javaui::android
