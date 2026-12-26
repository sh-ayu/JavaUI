// Touch handling for the Java menus. Host tested.
//
// Two threads: the Android UI thread delivers events (offer) and must be told at once whether the game may see
// them; the render thread turns them into menu input (drain), because the menu's layout belongs to it.
#pragma once

#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <vector>

namespace javaui::android {

enum class TouchAction : std::uint8_t { Down, Move, Up, Cancel };

struct TouchSample {
    TouchAction action;
    float       x; // window pixels
    float       y;
};

// MotionEvent action codes.
inline constexpr int kActionDown = 0, kActionUp = 1, kActionMove = 2, kActionCancel = 3, kActionPointerDown = 5,
                     kActionPointerUp = 6;

class TouchQueue {
public:
    // Returns true when the event belongs to the menu and must not reach the game. A finger keeps the owner it had
    // when it went down, so a menu that opens or closes under a finger never leaves the game with half a gesture.
    bool offer(int action, int pointerId, float x, float y, bool menuActive) {
        if (pointerId < 0 || pointerId >= static_cast<int>(mOwned.size())) return menuActive;
        std::lock_guard lock(mMutex);
        auto const      id = static_cast<std::size_t>(pointerId);
        switch (action) {
        case kActionDown:
        case kActionPointerDown:
            mOwned[id] = menuActive;
            if (!menuActive) return false;
            if (mPrimary < 0) {
                mPrimary = pointerId;
                push({TouchAction::Down, x, y});
            }
            return true;
        case kActionMove:
            if (mOwned[id] && mPrimary == pointerId) push({TouchAction::Move, x, y});
            return mOwned[id];
        case kActionUp:
        case kActionPointerUp:
        case kActionCancel: {
            bool const owned = mOwned[id];
            mOwned[id]       = false;
            if (owned && mPrimary == pointerId) {
                mPrimary = -1;
                push({action == kActionCancel ? TouchAction::Cancel : TouchAction::Up, x, y});
            }
            return owned;
        }
        default: return mOwned[id];
        }
    }

    void drain(std::vector<TouchSample>& out) {
        out.clear();
        std::lock_guard lock(mMutex);
        out.swap(mSamples);
    }

private:
    void push(TouchSample s) {
        // Only the latest position matters between frames.
        if (s.action == TouchAction::Move && !mSamples.empty() && mSamples.back().action == TouchAction::Move) {
            mSamples.back() = s;
            return;
        }
        if (mSamples.size() < 64) mSamples.push_back(s);
        else if (s.action != TouchAction::Move) mSamples.back() = s;
    }

    std::mutex               mMutex;
    std::array<bool, 32>     mOwned{};
    int                      mPrimary = -1;
    std::vector<TouchSample> mSamples;
};

// Tap / drag recognition in menu units.
class Gesture {
public:
    static constexpr float kSlop = 6.0f; // finger wobble that still counts as a tap

    struct Result {
        bool  tap    = false; // released without dragging: click at (x, y)
        float scroll = 0.0f;  // content moves by this much (positive = finger moved up)
        float x      = 0.0f;
        float y      = 0.0f;
    };

    Result feed(TouchAction action, float x, float y) {
        Result r{false, 0.0f, x, y};
        switch (action) {
        case TouchAction::Down:
            mDown = true;
            mDrag = false;
            mX0 = mX = x;
            mY0 = mY = y;
            break;
        case TouchAction::Move:
            if (!mDown) break;
            if (!mDrag && std::hypot(x - mX0, y - mY0) > kSlop) {
                mDrag = true;
                mY    = y; // the slop itself does not scroll
            } else if (mDrag) {
                r.scroll = mY - y;
                mY       = y;
            }
            mX = x;
            if (!mDrag) mY = y;
            break;
        case TouchAction::Up:
            if (mDown && !mDrag && std::hypot(x - mX0, y - mY0) <= kSlop) {
                r.tap = true;
                r.x   = mX0; // where the finger was put down: it is what was highlighted
                r.y   = mY0;
            }
            mDown = mDrag = false;
            break;
        case TouchAction::Cancel: mDown = mDrag = false; break;
        }
        return r;
    }

    bool  pressed() const noexcept { return mDown && !mDrag; }
    float x() const noexcept { return mX0; }
    float y() const noexcept { return mY0; }
    void  reset() noexcept { mDown = mDrag = false; }

private:
    bool  mDown = false, mDrag = false;
    float mX0 = 0, mY0 = 0, mX = 0, mY = 0;
};

// Java's automatic GUI scale: the largest whole pixel scale that leaves at least 320 x 240 units. Whole scales keep
// the pixel font crisp and give 20-unit buttons the biggest touch area Java's layouts allow.
// matrix = matrix * T(pivot) * R(degrees, y down) * S(scale) * T(-pivot), column-major 4x4.
inline void applyPose(float* matrix, float px, float py, float degrees, float scale) noexcept {
    float const rad = degrees * 0.017453292519943295f;
    float const a = std::cos(rad) * scale, b = std::sin(rad) * scale;
    float const tx = px - (a * px - b * py), ty = py - (b * px + a * py);
    for (int row = 0; row < 4; ++row) {
        float const c0 = matrix[row], c1 = matrix[4 + row], c3 = matrix[12 + row];
        matrix[row]      = c0 * a + c1 * b;
        matrix[4 + row]  = c1 * a - c0 * b;
        matrix[12 + row] = c0 * tx + c1 * ty + c3;
    }
}

struct MenuScale {
    float factor = 1.0f; // menu unit -> Bedrock GUI unit
    float width  = 0.0f; // screen size in menu units
    float height = 0.0f;
};

inline MenuScale computeMenuScale(float guiW, float guiH, float guiScale) noexcept {
    MenuScale out{1.0f, guiW, guiH};
    if (!(guiScale > 0.0f) || !(guiW > 0.0f) || !(guiH > 0.0f)) return out;
    float const pxW   = guiW * guiScale;
    float const pxH   = guiH * guiScale;
    float const whole = std::floor(std::fmin(pxW / 320.0f, pxH / 240.0f));
    if (whole < 1.0f) return out;
    out.factor = whole / guiScale;
    out.width  = guiW / out.factor;
    out.height = guiH / out.factor;
    return out;
}

} // namespace javaui::android
