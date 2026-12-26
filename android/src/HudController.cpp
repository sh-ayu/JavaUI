#include "HudController.hpp"

#include "Clock.hpp"
#include "GameObjects.hpp"
#include "Log.hpp"
#include "Signatures.hpp"
#include "core/TooltipModel.h"
#include "ui/HudRenderer.h"
#include "ui/TooltipRenderer.h"

#include <cmath>

namespace javaui::android {
namespace {

constexpr float kEffectInset = 12.0f; // from the right and top edge, in menu units (60 px on the 13T, corner radius 90 px)

} // namespace

void HudController::init(JavaUIConfig const& config, std::filesystem::path const& configDir) {
    mConfig = config.hud;
    // Off by default on Windows too, or without a reader for the values here (see NOTES.md).
    mConfig.javaHotbar = mConfig.javaStatusBars = mConfig.javaXpBar = mConfig.javaHeldItemName = false;
    mConfig.javaBossBar = mConfig.javaOffhandSlot = false;
    mConfig.enabled = mConfig.enabled && (mConfig.javaStatusEffects || mConfig.javaScoreboard);
    mTooltips       = config.container.enabled && config.container.javaTooltip;
    if (mGuard.begin(configDir / "hud-guard.txt")) {
        JAVAUI_LOG(ANDROID_LOG_WARN, "the last run ended while the Java HUD was starting; Bedrock's HUD is kept this time");
        return;
    }
    mReady = mConfig.enabled || mTooltips;
}

void HudController::shutdown() {
    mReady = false;
    mGuard.disarm();
}

void HudController::guardFirstDraw() {
    if (mFirstDraw != 0.0) return;
    mFirstDraw = now();
    mGuard.arm();
}

void HudController::beforeHud(void* view, void* context) {
    mInHud = mEffectsVisible = false;
    if (!mReady || !mConfig.enabled) return;
    void* const client = abi::field<void*>(context, abi::context::kClient);
    void* const player = client ? abi::vcall<void*>(client, abi::client::GetLocalPlayer) : nullptr;
    if (!player) return;
    guardFirstDraw();
    mInHud            = true;
    mSnapshot         = {};
    mSnapshot.inWorld = true;
    if (mConfig.javaStatusEffects) mSnapshot.effects = state::readEffects(player);
    if (!mConfig.javaScoreboard) return;
    auto lines = state::readSidebarLines(objects::hudController(view));
    if (lines.empty()) return;
    auto        title   = objects::sidebarTitle(client);
    void* const sidebar = title ? state::findControl(objects::rootControl(view), "sidebar") : nullptr;
    if (!sidebar) return; // no objective, or the whole HUD is hidden
    state::setControlHidden(sidebar, true);
    mSnapshot.scoreboard = {true, objects::translate(*title).value_or(*title), std::move(lines)};
}

void HudController::afterHud(void* context) {
    if (!mInHud) return;
    mInHud = false;
    if (!mEffectsVisible) mSnapshot.effects.clear();
    if (mSnapshot.effects.empty() && !mSnapshot.scoreboard.visible) return;
    Frame f;
    if (!readFrame(context, f)) return;
    // Java puts the effects into the corner, which is round on a phone. Drawn apart: only they are moved.
    HudSnapshot effects;
    effects.inWorld = true;
    effects.effects.swap(mSnapshot.effects);
    auto const draw = [&](HudSnapshot const& what, float inset) {
        GameRenderer r(f.context, f.client, f.screen, f.scale, inset);
        if (r.hasFont()) ui::renderJavaHud(r, what, mConfig, UiStyle::Modern_1_20_5, f.scale.width - inset, f.scale.height, now());
    };
    if (!effects.effects.empty()) draw(effects, kEffectInset);
    if (mSnapshot.scoreboard.visible) draw(mSnapshot, 0.0f);
}

void HudController::update() {
    if (mGuard.armed() && now() - mFirstDraw > kGuardSeconds) mGuard.disarm();
}

bool HudController::onEffects() {
    if (!mInHud || !mConfig.javaStatusEffects) return false;
    mEffectsVisible = true;
    return true;
}

bool HudController::onTooltip(void const* renderer, void* context, int pass) {
    using namespace abi;
    if (!mReady || !mTooltips) return false;
    auto const*      bytes = static_cast<std::byte const*>(renderer);
    std::string_view content, formatted;
    if (!state::viewString(bytes + hover::kContent, content) || content.empty()) return false;
    if (!state::viewString(bytes + hover::kFormatted, formatted)) return false;
    TooltipData tip;
    tip.lines         = splitHoverTextLines(formatted.empty() ? content : formatted);
    auto const cursor = state::load<Vec2>(renderer, hover::kCursor);
    Frame      f;
    if (tip.lines.empty() || !std::isfinite(cursor.x) || !std::isfinite(cursor.y) || !readFrame(context, f)) return false;
    if (pass != 0) return true;
    guardFirstDraw();
    tip.cursorX = (cursor.x - f.screen.x0) / f.scale.factor;
    tip.cursorY = (cursor.y - f.screen.y0) / f.scale.factor;
    GameRenderer r(f.context, f.client, f.screen, f.scale, 0.0f, true);
    return r.hasFont() && ui::renderJavaTooltip(r, tip, UiStyle::Modern_1_20_5, f.scale.width, f.scale.height);
}

} // namespace javaui::android
