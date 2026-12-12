#pragma once

#include <atomic>
#include <mutex>
#include <string>

namespace ll::io {
class Logger;
}

namespace javaui::mod {

// Automatically pins JavaUI's bundled lightweight companion pack (JavaUI_Pack)
// on top of the composed resource-pack stack so dynamic HUD/tooltip/container bindings stay active.
class PackPinner {
public:
    static PackPinner& instance() noexcept;

    bool install(ll::io::Logger* logger, std::string uiPackUuid, bool enabled) noexcept;
    void uninstall() noexcept;
    void setEnabled(bool enabled) noexcept;

    void onAfterCompose(void const* mgrVoid, void* outputStackVoid) noexcept;
    void enterHook() noexcept { mInFlight.fetch_add(1, std::memory_order_acq_rel); }
    void leaveHook() noexcept { mInFlight.fetch_sub(1, std::memory_order_acq_rel); }

    std::string statusSummary() const;

private:
    std::atomic<bool> mHookInstalled{false};
    std::atomic<bool> mShutdown{false};
    std::atomic<bool> mEnabled{true};
    std::atomic<int>  mInFlight{0};
    std::atomic<bool> mComposeObserved{false};
    std::atomic<bool> mPinnedLast{false};

    mutable std::mutex mConfigMutex;
    ll::io::Logger*    mLogger{nullptr};
    std::string        mTargetUuidLower;
};

} // namespace javaui::mod
