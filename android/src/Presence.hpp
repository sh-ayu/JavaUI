// Is one of our screens still up? Time alone does not tell: while the game stalls (it does so just after starting)
// nothing is drawn although the menu is on the screen. So the game must also have gone on without drawing it.
// mark/clear on the render thread, onUpdate on the game's, present on any. Host tested.
#pragma once

#include <atomic>

namespace javaui::android {

class Presence {
public:
    static constexpr unsigned kUpdates = 4; // game updates without a drawn frame

    void mark(double now) noexcept {
        mUpdates = 0;
        mLast    = now;
    }
    void clear() noexcept { mLast = -1.0; }
    void onUpdate() noexcept {
        if (mUpdates.load() < kUpdates) ++mUpdates;
    }
    bool present(double now, double hold) const noexcept {
        double const last = mLast;
        return last >= 0.0 && (now - last < hold || mUpdates < kUpdates);
    }
    double last() const noexcept { return mLast; }

private:
    std::atomic<double>   mLast{-1.0};
    std::atomic<unsigned> mUpdates{0};
};

} // namespace javaui::android
