// A server join was cancelled. Bedrock then shows its saving screen and goes back to its title, like after leaving a
// world; Java's server list must wait for that. When Bedrock goes on joining, the player gets its screen instead of one
// that cannot be left. Host tested.
#pragma once

namespace javaui::android {

class JoinCancel {
public:
    static constexpr double kNoSaving = 1.5; // a title without a saving screen for this long is there to stay
    static constexpr double kLimit    = 4.0; // for the joining screen or the world to go away
    static constexpr double kBack     = 1.0; // one of them this long after the saving screen: another join has started

    void begin(double now) noexcept {
        mSince  = now;
        mSaving = false;
    }
    void end() noexcept { mSince = -1.0; }
    bool active() const noexcept { return mSince >= 0.0; }

    void onSavingView(double now) noexcept {
        mSaving     = true;
        mLastSaving = now;
    }
    // Every time Bedrock draws its joining screen or the world. True: it did not take the cancel, or
    // it never was one (a server that hands the player to another one while joining also shows the saving screen).
    bool stillJoining(double now) const noexcept {
        return active() && (mSaving ? now - mLastSaving >= kBack : now - mSince >= kLimit);
    }
    // Every time Bedrock draws its title. False: it is still the title from before the join.
    bool titleCounts(double now) const noexcept { return !active() || mSaving || now - mSince >= kNoSaving; }

private:
    double mSince      = -1.0;
    double mLastSaving = 0.0;
    bool   mSaving     = false; // the saving screen has appeared
};

} // namespace javaui::android
