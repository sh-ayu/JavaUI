#pragma once

#include <algorithm>

namespace javaui {

// Bedrock's pause screen already draws while it is on its way to (or from) the top of the scene stack. That picture is
// left out, but only for a while, so a pause screen that never reaches the top cannot stay invisible.
// Bedrock's transitions advance by at most about one 60 Hz frame per drawn frame, so on a slow machine they take longer
// than the clock says. The limit is counted the same way, and not at all while another window is in front.
class TransitionCover {
public:
    static constexpr double kLimitSec    = 1.0;
    static constexpr double kFrameCapSec = 1.0 / 60.0;
    static constexpr double kNewAfterSec = 0.25; // not drawn for this long: the next frame starts a new transition

    // Called for each frame in which the screen draws below the top. True: leave it out.
    bool cover(double nowSec, bool counting = true) noexcept {
        double const gap = nowSec - mLastSec;
        mElapsedSec      = gap > kNewAfterSec ? 0.0 : mElapsedSec + (counting ? std::clamp(gap, 0.0, kFrameCapSec) : 0.0);
        mLastSec         = nowSec;
        bool const was   = mCovering;
        mCovering        = mElapsedSec < kLimitSec;
        mJustExpired     = was && !mCovering;
        return mCovering;
    }
    // The limit ran out in this very frame (for one log line).
    bool justExpired() const noexcept { return mJustExpired; }

private:
    double mLastSec{-1.0e9};
    double mElapsedSec{0.0};
    bool   mCovering{false};
    bool   mJustExpired{false};
};

} // namespace javaui
