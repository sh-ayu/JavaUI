// "Return to Game" was pressed: is Bedrock's pause screen really closing? Until it is gone nothing is drawn for it.
// When it stays, the player gets Bedrock's own pause screen instead of one that cannot be left. Host tested.
#pragma once

namespace javaui::android {

class ResumeWatch {
public:
    enum class Step {
        None,   // nobody is resuming: show the pause menu
        Hide,   // still closing
        GiveUp, // it did not close (reported once)
    };
    static constexpr double kGone  = 0.4; // not drawn for this long: it was closed
    static constexpr double kLimit = 1.0;

    void begin(double now) noexcept {
        mSince    = now;
        mLastSeen = now;
    }
    // Every time Bedrock wants to draw its pause screen. `refused`: the game could not carry out the request.
    Step onPauseView(double now, bool refused) noexcept {
        if (mSince < 0.0) return Step::None;
        bool const gone = now - mLastSeen > kGone; // so this is a new pause
        mLastSeen       = now;
        if (!gone && !refused && now - mSince < kLimit) return Step::Hide;
        mSince = -1.0;
        return gone ? Step::None : Step::GiveUp;
    }
    bool active() const noexcept { return mSince >= 0.0; }

private:
    double mSince    = -1.0;
    double mLastSeen = 0.0;
};

} // namespace javaui::android
