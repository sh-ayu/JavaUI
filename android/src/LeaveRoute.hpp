// After leaving a world Bedrock opens "/main-menu" and then its world list ("/play/..."), both through
// Router::_pushRoute. When the player left with the Java button, that one world list is dropped. Host tested.
#pragma once

#include <atomic>
#include <string_view>

namespace javaui::android {

constexpr bool isPlayRoute(std::string_view route) noexcept {
    constexpr std::string_view play = "/play";
    return route.starts_with(play) && (route.size() == play.size() || route[play.size()] == '/' || route[play.size()] == '?');
}

// Times are steady clock seconds; every function may be called from any thread.
class LeaveRoute {
public:
    void begin(double now) noexcept { mUntil = now + kWindow; }
    void cancel() noexcept { mUntil = 0.0; }
    // Saving can take longer than the window. Does nothing once the world list was dropped.
    void stillSaving(double now) noexcept {
        double until = mUntil.load();
        while (until > now && until < now + kWindow && !mUntil.compare_exchange_weak(until, now + kWindow)) {}
    }
    // True once per leave, for the first world list route.
    bool shouldDrop(std::string_view route, double now) noexcept {
        double until = mUntil.load();
        return isPlayRoute(route) && until > now && mUntil.compare_exchange_strong(until, 0.0);
    }

private:
    static constexpr double kWindow = 10.0;
    std::atomic<double>     mUntil{0.0};
};

} // namespace javaui::android
