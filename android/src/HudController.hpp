#pragma once

#include "GameData.hpp"
#include "GameRenderer.hpp"
#include "core/HudModel.h"
#include "core/JavaUIConfig.h"

#include <atomic>
#include <filesystem>

namespace javaui::android {

// Draws the parts of Java's HUD that JavaUI replaces by default - the status effects and the sidebar scoreboard -
// and Java's item tooltip. Everything here runs on the thread that draws the UI, except update().
class HudController {
public:
    // `configDir` holds the crash marker. Off for this run when the last one died while the HUD was starting.
    void init(JavaUIConfig const& config, std::filesystem::path const& configDir);
    void shutdown();

    void beforeHud(void* view, void* context); // hides Bedrock's sidebar when ours can be drawn
    void afterHud(void* context);
    void update(); // client thread

    // Bedrock is about to draw its status effects / a tooltip. True: ours is drawn instead.
    bool onEffects();
    bool onTooltip(void const* renderer, void* context, int pass);

private:
    void guardFirstDraw();

    HudModuleConfig     mConfig;
    bool                mTooltips = false;
    std::atomic_bool    mReady{false};
    CrashGuard          mGuard;
    std::atomic<double> mFirstDraw{0.0};

    bool        mInHud          = false; // between beforeHud and afterHud
    bool        mEffectsVisible = false; // Bedrock wanted to draw its effects in this frame (not with the HUD hidden)
    HudSnapshot mSnapshot;
};

} // namespace javaui::android
