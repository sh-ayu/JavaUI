// After leaving a world Bedrock draws its title below the saving screen while that one fades out. Java's saving screen
// must stay until the saving screen is gone, otherwise Bedrock's shows through for a moment. Host tested.
#pragma once

namespace javaui::android {

class SavingEnd {
public:
    static constexpr double kGone  = 0.1; // the saving screen was not drawn for this long
    static constexpr double kLimit = 3.0; // the title does not wait longer than this

    void begin() noexcept { *this = {}; }
    void onSavingView(double now) noexcept {
        mDrawn    = true;
        mLastSeen = now;
    }
    // Every time Bedrock draws its title. True once the saving screen is gone. Counts frames as well as time: the first
    // title frame can come late, with the saving screen still on top of it.
    bool onTitleView(double now) noexcept {
        if (mTitleSince < 0.0) mTitleSince = now;
        bool const drawn = mDrawn;
        mDrawn           = false;
        return (!drawn && now - mLastSeen >= kGone) || now - mTitleSince >= kLimit;
    }
    // How long both were drawn, for the log.
    double overlap() const noexcept { return mTitleSince >= 0.0 && mLastSeen > mTitleSince ? mLastSeen - mTitleSince : 0.0; }

private:
    bool   mDrawn      = false; // since the last title view
    double mLastSeen   = -1.0e9;
    double mTitleSince = -1.0;
};

} // namespace javaui::android
