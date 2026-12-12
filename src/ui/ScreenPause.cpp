#include "ui/MenuRouter.h"

#include "core/JavaTheme.h"
#include "core/Lang.h"
#include "ui/JavaWidgets.h"

#include <cmath>

namespace javaui::ui {

void MenuRouter::renderPause(
    IRenderer&             r,
    float                  w,
    float                  h,
    PointerInput           ptr,
    LiveMenuContext const& ctx,
    double                 /*nowSec*/
) {
    auto const& pal = getJavaPalette(mConfig.uiStyle);
    drawMenuBackdrop(r, mConfig.uiStyle, w, h, true);

    // Java 1.21.11 PauseScreen: "Game Menu" at y = 40. The buttons are a 2-column GridLayout whose cells are padded
    // 4 left / 4 top / 4 right / 0 bottom (Return to Game: 50 top), 204px full-width rows and 98px pairs; the grid
    // is aligned at (0.5, 0.25) of the screen. Advancements / Statistics / Feedback / Report Bugs have no Bedrock
    // counterpart and are left out, so the grid keeps three rows: Return (70) + Options row (24) + Quit (24).
    r.drawText(Rect::xywh(0.0f, 40.0f, w, 9.0f), tr("menu.game"), pal.textNormal, 1.0f, TextAlign::Center, true);

    constexpr float kGridW = 212.0f;
    constexpr float kGridH = 70.0f + 24.0f + 24.0f;
    float const     gx     = std::floor((w - kGridW) * 0.5f);
    float const     gy     = std::floor((h - kGridH) * 0.25f);
    float const     xL     = gx + 4.0f;
    float const     xR     = gx + 106.0f + 4.0f;
    float const     baseY  = gy + 50.0f;

    addButton(r, Rect::xywh(xL, baseY, 204.0f, 20.0f), tr("menu.returnToGame"), ptr, [this]() {
        setResumePending(true);
        closeOverlay();
        if (mCallbacks.onResumeGame) mCallbacks.onResumeGame();
    });

    // Options row (Java: Options... | Open to LAN); the LAN slot opens Bedrock's own pause menu.
    addButton(r, Rect::xywh(xL, baseY + 24.0f, 98.0f, 20.0f), tr("menu.options"), ptr, [this]() {
        openScreen(MenuScreenId::OptionsHub);
    });
    addButton(r, Rect::xywh(xR, baseY + 24.0f, 98.0f, 20.0f), tr("javaui.menu.vanilla_pause"), ptr, [this]() {
        setVanillaBypass(true);
        if (mCallbacks.onOpenVanillaUi) mCallbacks.onOpenVanillaUi();
    });

    // Java PauseScreen: isLocalServer() -> "Save and Quit to Title", otherwise "Disconnect".
    std::string_view const quitLabel = tr(ctx.isLocalServer ? "menu.returnToMenu" : "menu.disconnect");
    addButton(r, Rect::xywh(xL, baseY + 48.0f, 204.0f, 20.0f), quitLabel, ptr, [this]() {
        if (mCallbacks.onLeaveWorld) mCallbacks.onLeaveWorld();
    });
}

void MenuRouter::renderDeath(
    IRenderer&             r,
    float                  w,
    float                  h,
    PointerInput           ptr,
    LiveMenuContext const& ctx,
    double                 nowSec
) {
    if (mDeathConfirm) {
        renderDeathConfirm(r, w, h, ptr, nowSec);
        return;
    }
    // Java DeathScreen: red gradient 0x60500000 -> 0xA0803030 over the world, title at 2x scale centred at
    // y = 60 (30 in the 2x space), buttons at height / 4 + 72 and + 96. Buttons stay inactive for the first
    // 20 ticks (1s). Bedrock exposes no death message or score, so those two lines are left out.
    r.fillVerticalGradient(
        Rect(0.0f, 0.0f, w, h),
        Color::fromHex(0x500000, 0x60 / 255.0f),
        Color::fromHex(0x803030, 0xA0 / 255.0f),
        8
    );

    std::string_view const title = tr(ctx.deathHardcore ? "deathScreen.title.hardcore" : "deathScreen.title");
    r.drawText(Rect::xywh(0.0f, 60.0f, w, 18.0f), title, Color::fromHex(0xFFFFFF), 2.0f, TextAlign::Center, true);

    bool const  ready = ctx.deathElapsedSec >= 1.0;
    float const cx    = std::floor(w * 0.5f);
    float const baseY = std::floor(h / 4.0f) + 72.0f;
    addButton(
        r,
        Rect::xywh(cx - 100.0f, baseY, 200.0f, 20.0f),
        tr(ctx.deathHardcore ? "deathScreen.spectate" : "deathScreen.respawn"),
        ptr,
        [this]() {
            if (mCallbacks.onRespawn) mCallbacks.onRespawn();
        },
        ready
    );
    addButton(
        r,
        Rect::xywh(cx - 100.0f, baseY + 24.0f, 200.0f, 20.0f),
        tr("deathScreen.titleScreen"),
        ptr,
        [this, hardcore = ctx.deathHardcore, nowSec]() {
            // Java 26.3 DeathScreen#handleExitToTitleScreen: hardcore leaves at once, otherwise it asks first.
            if (hardcore) {
                if (mCallbacks.onLeaveWorld) mCallbacks.onLeaveWorld();
                return;
            }
            mDeathConfirm          = true;
            mDeathConfirmOpenedSec = nowSec;
        },
        ready
    );
}

void MenuRouter::renderDeathConfirm(IRenderer& r, float w, float h, PointerInput ptr, double nowSec) {
    // Java 26.3 DeathScreen.TitleConfirmScreen (a ConfirmScreen): the death gradient behind; a vertical layout
    // (spacing 8) of the title (9px), the empty message (0px) and a button row (padding-top 16, two 150x20
    // buttons 4px apart), centred in the screen; 61px tall in total. setDelay(20): buttons inactive for 1s.
    // "Title Screen" = yes (leave), "Respawn" = no (respawn). Measured: title glyphs to button top = 41px.
    r.fillVerticalGradient(
        Rect(0.0f, 0.0f, w, h),
        Color::fromHex(0x500000, 0x60 / 255.0f),
        Color::fromHex(0x803030, 0xA0 / 255.0f),
        8
    );

    float const top  = std::floor((h - 61.0f) / 2.0f);
    float const rowX = std::floor((w - 304.0f) / 2.0f);
    float const rowY = top + 41.0f;
    r.drawText(Rect::xywh(0.0f, top, w, 9.0f), tr("deathScreen.quit.confirm"), Color::fromHex(0xFFFFFF), 1.0f, TextAlign::Center, true);

    bool const ready = (nowSec - mDeathConfirmOpenedSec) >= 1.0;
    addButton(
        r,
        Rect::xywh(rowX, rowY, 150.0f, 20.0f),
        tr("deathScreen.titleScreen"),
        ptr,
        [this]() {
            mDeathConfirm = false;
            if (mCallbacks.onLeaveWorld) mCallbacks.onLeaveWorld();
        },
        ready
    );
    addButton(
        r,
        Rect::xywh(rowX + 154.0f, rowY, 150.0f, 20.0f),
        tr("deathScreen.respawn"),
        ptr,
        [this]() {
            mDeathConfirm = false;
            if (mCallbacks.onRespawn) mCallbacks.onRespawn();
        },
        ready
    );
}

} // namespace javaui::ui
