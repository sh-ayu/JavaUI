#include "ui/MenuRouter.h"

#include "core/JavaTheme.h"
#include "core/Lang.h"
#include "ui/JavaWidgets.h"

#include <cmath>

namespace javaui::ui {

void MenuRouter::renderTitle(
    IRenderer&             r,
    float                  w,
    float                  h,
    PointerInput           ptr,
    LiveMenuContext const& ctx,
    double                 nowSec
) {
    auto const& pal = getJavaPalette(mConfig.uiStyle);
    // Keep Bedrock's live 3D cubemap panorama visible behind a light tint (Java 1.20.5+ title screen)
    r.fillRect(Rect(0.0f, 0.0f, w, h), pal.titleBackdropTint);

    float const cx    = std::floor(w * 0.5f);
    float const logoY = 30.0f; // Java LogoRenderer: 256x44 at (width / 2 - 128, 30)

    // Bedrock's built-in title logo texture at runtime (no bundled Mojang PNG); fallback to a typographic title.
    Rect const logoRect = Rect::xywh(cx - 128.0f, logoY, 256.0f, 44.0f);
    if (!r.drawVanillaTexture("textures/ui/title", logoRect)) {
        r.drawText(
            Rect::xywh(cx - 140.0f, logoY + 4.0f, 280.0f, 28.0f),
            "M I N E C R A F T",
            Color::fromHex(0xFFFFFF),
            2.4f,
            TextAlign::Center,
            true
        );
    }

    // "JAVA UI EDITION" strip in the slot of Java's edition badge (logo y + 37, 14px tall).
    r.drawText(
        Rect::xywh(cx - 100.0f, logoY + 37.0f, 200.0f, 14.0f),
        "J A V A   U I   E D I T I O N",
        Color::fromHex(0xDCDCDC),
        0.82f,
        TextAlign::Center,
        true
    );

    // Java SplashRenderer: centered at (width / 2 + 90, 70), yellow, scale
    // (1.8 - |sin(t * 2pi)| * 0.1) * 100 / (textWidth + 32) with a 1s period, rotated -20 degrees about
    // that point; the text is drawn at (-width / 2, -8) in the scaled, rotated space.
    if (mConfig.menu.showJavaSplash && !mSplashText.empty()) {
        double const phase = std::fmod(nowSec, 1.0);
        float const  textW = r.measureText(mSplashText, 1.0f);
        float        f     = 1.8f - static_cast<float>(std::abs(std::sin(phase * 6.283185307179586))) * 0.1f;
        f                  = f * 100.0f / (textW + 32.0f);
        float const sw     = textW + 8.0f;
        r.drawTextTransformed(
            cx + 90.0f,
            70.0f,
            -20.0f,
            f,
            Rect::xywh(-sw * 0.5f, -8.0f, sw, 9.0f),
            mSplashText,
            pal.textYellowSplash,
            TextAlign::Center,
            true
        );
    }

    // Java TitleScreen: l = height / 4 + 48, rows 24px apart, Options / Quit at l + 84.
    float const btnW  = 200.0f;
    float const btnH  = 20.0f;
    float const btnX  = cx - 100.0f;
    float const baseY = std::floor(h / 4.0f) + 48.0f;

    addButton(r, Rect::xywh(btnX, baseY, btnW, btnH), tr("menu.singleplayer"), ptr, [this]() {
        if (mCallbacks.onRefreshWorlds) mCallbacks.onRefreshWorlds();
        openScreen(MenuScreenId::Worlds);
    });

    addButton(r, Rect::xywh(btnX, baseY + 24.0f, btnW, btnH), tr("menu.multiplayer"), ptr, [this]() {
        if (mCallbacks.onRefreshServers) mCallbacks.onRefreshServers();
        openScreen(MenuScreenId::Servers);
    });

    // Java's Realms slot -> back to Bedrock's own UI.
    addButton(r, Rect::xywh(btnX, baseY + 48.0f, btnW, btnH), tr("javaui.menu.vanilla_ui"), ptr, [this]() {
        setVanillaBypass(true);
        if (mCallbacks.onOpenVanillaUi) mCallbacks.onOpenVanillaUi();
    });

    float const pairY = baseY + 84.0f;
    addButton(r, Rect::xywh(btnX, pairY, 98.0f, btnH), tr("menu.options"), ptr, [this]() {
        openScreen(MenuScreenId::OptionsHub);
    });
    addButton(r, Rect::xywh(cx + 2.0f, pairY, 98.0f, btnH), tr("menu.quit"), ptr, [this]() {
        if (mCallbacks.onQuitGame) mCallbacks.onQuitGame();
    });

    // Java 1.21.11 TitleScreen: Language icon button at (width / 2 - 124, l + 84) and Accessibility at
    // (width / 2 + 104, l + 84), 20x20. Bedrock keeps both in its own settings screen, so each opens its page there.
    // The icons are Bedrock's own square 24x24 language / accessibility icons from its installed new UI
    // (data/gui/dist/hbui/assets), read at runtime (nothing is bundled), drawn 16x16 like Java's centred sprite.
    // The legacy textures/ui/*_glyph_color are not square (24x12 / 12x20) and were stretched, so they are not
    // used. JavaUI's 13x13 pixel drawings are only the fallback.
    static constexpr char const* kGlobe[13] = {
        "....#####....", "..##..#..##..", ".#...#.#...#.", ".#...#.#...#.", "#############",
        "#...#...#...#", "#...#...#...#", "#...#...#...#", "#############", ".#...#.#...#.",
        ".#...#.#...#.", "..##..#..##..", "....#####....",
    };
    static constexpr char const* kPerson[13] = {
        ".....###.....", ".....###.....", ".....###.....", ".............", "#############",
        "......#......", "......#......", "......#......", ".....#.#.....", "....#...#....",
        "...#.....#...", "..#.......#..", ".............",
    };
    auto iconButton = [&](float x, VanillaSettingsPage page, std::string const& iconFile, char const* const* glyph) {
        Rect const rect = Rect::xywh(x, pairY, 20.0f, 20.0f);
        addButton(r, rect, "", ptr, [this, page]() {
            setVanillaBypass(true);
            if (mCallbacks.onOpenVanillaSettings) mCallbacks.onOpenVanillaSettings(page);
        });
        // Java SpriteIconButton centres a 15x15 sprite in the 20x20 button.
        if (!iconFile.empty() && r.drawRawFileTexture(iconFile, Rect::xywh(x + 2.0f, pairY + 2.0f, 16.0f, 16.0f))) return;
        Color const col = Color::fromHex(0xFFFFFF);
        for (int gy = 0; gy < 13; ++gy) {
            for (int gx = 0; gx < 13; ++gx) {
                if (glyph[gy][gx] == '#') {
                    r.fillRect(Rect::xywh(x + 4.0f + static_cast<float>(gx), pairY + 3.0f + static_cast<float>(gy), 1.0f, 1.0f), col);
                }
            }
        }
    };
    iconButton(cx - 124.0f, VanillaSettingsPage::Language, ctx.languageIconPath, kGlobe);
    iconButton(cx + 104.0f, VanillaSettingsPage::Accessibility, ctx.accessibilityIconPath, kPerson);

    // Java: version bottom-left at (2, height - 10); the right corner carries the F9 hint.
    if (mConfig.menu.showVersionFooter) {
        Color const white = Color::fromHex(0xFFFFFF);
        r.drawText(Rect::xywh(2.0f, h - 10.0f, w * 0.6f, 9.0f), ctx.versionLabel, white, 1.0f, TextAlign::Left, true);
        if (!mTouchMode) r.drawText(Rect::xywh(w * 0.4f, h - 10.0f, w * 0.6f - 2.0f, 9.0f), tr("javaui.menu.vanilla_ui_hint"), white, 1.0f, TextAlign::Right, true);
    }
}
bool loadingScreenIsTranslucent(UiStyle style, LoadingContextKind kind) noexcept {
    // Saving is translucent too since 2026-12-10: Java shows the blurred world behind "Saving world", and the
    // post-exit Bedrock screens it used to cover are now blocked by the router hooks.
    (void)kind;
    return !getJavaPalette(style).drawDirtPattern;
}

void MenuRouter::renderLoading(
    IRenderer&             r,
    float                  w,
    float                  h,
    PointerInput           ptr,
    LiveMenuContext const& ctx,
    double                 /*nowSec*/
) {
    auto const& pal = getJavaPalette(mConfig.uiStyle);
    // Loading screen renders in AfterUIRenderEvent over vanilla progress_screen so Bedrock's
    // internal world_loading_progress_screen state machine never stalls. Translucent kinds rely on the mod
    // hiding Bedrock's progress panel; the others stay opaque so the panel never bleeds through.
    if (pal.drawDirtPattern || loadingScreenIsTranslucent(mConfig.uiStyle, ctx.loadingKind)) {
        drawMenuBackdrop(r, mConfig.uiStyle, w, h, false);
    } else {
        r.fillVerticalGradient(
            Rect(0.0f, 0.0f, w, h),
            Color::fromHex(0x18161A, 1.0f),
            Color::fromHex(0x0E0D11, 1.0f),
            8
        );
    }

    float const cx = std::floor(w * 0.5f);
    float const cy = std::floor(h * 0.5f);

    // Java 1.21.11 / 26.3 GenericMessageScreen: a FocusableTextWidget (padding 12, always-on border) at
    // x = width/2 - widgetW/2, y = height/2 - 9/2; black fill (x+1..right, y..bottom), 1px 0xFFA0A0A0 outline,
    // text centred 12px inside. Widget = text width + 24 by 9 + 24.
    auto drawGenericMessage = [&](std::string_view msg) {
        float const textW = std::ceil(r.measureText(msg, 1.0f));
        float const boxW  = textW + 24.0f;
        float const boxH  = 9.0f + 24.0f;
        float const boxX  = std::floor(w / 2.0f) - std::floor(boxW / 2.0f);
        float const boxY  = std::floor(h / 2.0f) - 4.0f;
        r.fillRect(Rect::xywh(boxX + 1.0f, boxY, boxW - 1.0f, boxH), Color::fromHex(0x000000));
        r.drawBorder(Rect::xywh(boxX, boxY, boxW, boxH), Color::fromHex(0xA0A0A0), 1.0f);
        r.drawText(Rect::xywh(boxX, boxY + 12.0f, boxW, 9.0f), msg, Color::fromHex(0xFFFFFF), 1.0f, TextAlign::Center, true);
    };

    // 1. Saving / Exiting world -> Java GenericMessageScreen("menu.savingLevel") from
    //    Minecraft#disconnectWithSavingScreen, drawn over the (blurred, darkened) world.
    if (ctx.loadingKind == LoadingContextKind::Saving) {
        // Java draws the panorama behind once the level is gone. The dark fill tried here earlier only hid the
        // problem (Bedrock's panorama scene is missing then, cause under investigation), so it is not drawn.
        drawGenericMessage(tr(ctx.loadingCancelled ? "javaui.menu.cancelling" : "menu.savingLevel"));
        return;
    }

    // 2. Multiplayer connection -> Java ConnectScreen / ReceivingLevelScreen
    if (ctx.loadingKind == LoadingContextKind::Server || (ctx.isMultiplayer && !ctx.isLocalServer)) {
        // Java ConnectScreen: status centered at height / 2 - 50 in white.
        std::string const mainText = ctx.loadingTitle.empty() ? std::string(tr("connect.connecting")) : ctx.loadingTitle;
        float const       textY    = std::floor(h * 0.5f) - 50.0f;
        r.drawText(Rect::xywh(0.0f, textY, w, 9.0f), mainText, pal.textNormal, 1.0f, TextAlign::Center, true);
        if (!ctx.loadingMessage.empty() && ctx.loadingMessage != mainText) {
            // Bedrock stage text (e.g. resource pack download), shown like Java ProgressScreen's stage line.
            r.drawText(Rect::xywh(0.0f, textY + 20.0f, w, 9.0f), ctx.loadingMessage, pal.textNormal, 1.0f, TextAlign::Center, true);
        }
        // Java ConnectScreen#init: Cancel (200x20) at (width / 2 - 100, height / 4 + 120 + 12); it stops the join
        // and returns to the server list. Java's ReceivingLevelScreen (the level is arriving) has no button.
        if (ctx.loadingKind == LoadingContextKind::Server && !ctx.inWorld && mCallbacks.onCancelJoin) {
            float const by = std::floor(h / 4.0f) + 132.0f;
            addButton(r, Rect::xywh(cx - 100.0f, by, 200.0f, 20.0f), tr("gui.cancel"), ptr, [this]() {
                if (mCallbacks.onCancelJoin) mCallbacks.onCancelJoin();
            });
        }
        return;
    }

    // 3a. Before Bedrock's world-loading screen -> Java 26.3 GenericMessageScreen("selectWorld.resource_load")
    //     from WorldOpenFlows#openWorldLoadLevelStem: a FocusableTextWidget (padding 12, always-on border) at
    //     x = width/2 - widgetW/2, y = height/2 - 9/2; black fill (x+1..right, y..bottom), 1px 0xFFA0A0A0 outline,
    //     text centred 12px inside. Widget = text width + 24 by 9 + 24.
    if (ctx.loadingPreparing) {
        drawGenericMessage(tr("selectWorld.resource_load"));
        return;
    }

    // 3. Local world loading -> Java 26.x LevelLoadingScreen (layout measured from a Java 26.3 screenshot at
    //    GUI scale 3): white title, a 200x2 progress bar 12px below the title's top (green 0x00FF00 on black),
    //    then 12px lower a 70x70 black chunk map of 2px chunks. Bedrock exposes no chunk statuses, so the map
    //    is a simulated generation wave driven by the loading progress (see below).
    float const p = (ctx.loadingProgress >= 0.0f) ? std::clamp(ctx.loadingProgress, 0.0f, 1.0f) : 0.0f;

    constexpr int   kMapChunks = 35;
    constexpr int   kMapRadius = kMapChunks / 2;
    constexpr float kCell      = 2.0f;
    float const     mapSz      = static_cast<float>(kMapChunks) * kCell;
    float const     mapX       = std::floor(cx - mapSz * 0.5f);
    float const     mapY       = std::floor(cy + 30.0f - mapSz * 0.5f);
    float const     barY       = mapY - 12.0f - 2.0f;
    float const     titleY     = barY - 12.0f;

    r.drawText(Rect::xywh(0.0f, titleY, w, 9.0f), tr("multiplayer.downloadingTerrain"), Color::fromHex(0xFFFFFF), 1.0f, TextAlign::Center, true);

    Rect const bar = Rect::xywh(cx - 100.0f, barY, 200.0f, 2.0f);
    r.fillRect(bar, Color::fromHex(0x000000));
    float const fillW = std::round(200.0f * p);
    if (fillW > 0.0f) r.fillRect(Rect::xywh(bar.x0, bar.y0, fillW, 2.0f), Color::fromHex(0x00FF00));

    r.fillRect(Rect::xywh(mapX, mapY, mapSz, mapSz), Color::fromHex(0x000000));

    // Generation wave over the whole 35 x 35 map using Java's ChunkStatus colours (LevelLoadingScreen
    // COLORS; LIGHT / SPAWN / FULL match the Java 26.3 screenshot). Inner chunks are further along than
    // outer ones, with per-load jitter for a ragged frontier, like Java's spawn-area generation. At p = 1 the
    // centre (ring <= 9) is FULL and the edge is still at the early statuses. Same-colour runs in a row are
    // merged into one fill.
    static constexpr uint32_t kStatusColors[12] = {
        0x545454, // EMPTY
        0x999999, // STRUCTURE_STARTS
        0x5F6191, // STRUCTURE_REFERENCES
        0x80B252, // BIOMES
        0xD1D1D1, // NOISE
        0x726809, // SURFACE
        0x303572, // CARVERS
        0x21C600, // FEATURES
        0xCCCCCC, // INITIALIZE_LIGHT
        0xFFE0A0, // LIGHT
        0xF26060, // SPAWN
        0xFFFFFF, // FULL
    };
    auto chunkHash = [](int x, int y, uint32_t seed) noexcept -> uint32_t {
        uint32_t h = static_cast<uint32_t>(x * 374761393 + y * 668265263) ^ (seed * 2246822519u);
        h          = (h ^ (h >> 13)) * 1274126177u;
        return h ^ (h >> 16);
    };
    constexpr float kRingLag = 1.3f;                                       // statuses lost per ring outward
    float const     wave     = p * (11.0f + 10.0f * kRingLag);             // p = 1 -> rings 0..9 FULL
    if (p > 0.0f) {
        for (int dy = -kMapRadius; dy <= kMapRadius; ++dy) {
            int      runStart = 0;
            int      runIdx   = -1;
            auto     flushRun = [&](int endDx) {
                if (runIdx < 0) return;
                r.fillRect(
                    Rect::xywh(
                        mapX + static_cast<float>(kMapRadius + runStart) * kCell,
                        mapY + static_cast<float>(kMapRadius + dy) * kCell,
                        static_cast<float>(endDx - runStart) * kCell,
                        kCell
                    ),
                    Color::fromHex(kStatusColors[runIdx])
                );
            };
            for (int dx = -kMapRadius; dx <= kMapRadius + 1; ++dx) {
                int idx = -1;
                if (dx <= kMapRadius) {
                    int const   ring   = std::max(std::abs(dx), std::abs(dy));
                    float const jitter = (static_cast<float>(chunkHash(dx, dy, ctx.loadingSeed) % 1000u) / 1000.0f - 0.5f) * 2.0f;
                    float const v      = wave - static_cast<float>(ring) * kRingLag + jitter;
                    idx                = (v < 0.0f) ? -1 : std::min(11, static_cast<int>(v));
                    if (ring <= 9 && p >= 0.999f) idx = 11;
                }
                if (idx != runIdx) {
                    flushRun(dx);
                    runStart = dx;
                    runIdx   = idx;
                }
            }
        }
    }
}
void MenuRouter::renderDisconnect(
    IRenderer&             r,
    float                  w,
    float                  h,
    PointerInput           ptr,
    LiveMenuContext const& ctx,
    double                 /*nowSec*/
) {
    drawMenuBackdrop(r, mConfig.uiStyle, w, h, false);

    // Java 1.21.11 DisconnectedScreen: a vertical LinearLayout centred on the screen. Title (StringWidget, white)
    // and reason (MultiLineTextWidget, max width - 50, centred) each with padding 10 on every side; the button
    // (200) with padding 2. So: title, 20px, reason, 12px, button.
    std::string const title = ctx.disconnectTitle.empty() ? std::string(tr("disconnect.lost")) : ctx.disconnectTitle;
    std::string const body  = ctx.disconnectBody.empty() ? std::string(tr("multiplayer.disconnect.generic")) : ctx.disconnectBody;

    auto const  lines   = splitFormattedLines(r, body, std::max(50.0f, w - 50.0f));
    float const cx      = std::floor(w * 0.5f);
    float const textH   = 9.0f * static_cast<float>(lines.size());
    float const totalH  = (10.0f + 9.0f + 10.0f) + (10.0f + textH + 10.0f) + (2.0f + 20.0f + 2.0f);
    float const top     = std::floor((h - totalH) * 0.5f);
    float const titleY  = top + 10.0f;
    float const reasonY = titleY + 9.0f + 20.0f;
    r.drawText(Rect::xywh(0.0f, titleY, w, 9.0f), title, Color::fromHex(0xFFFFFF), 1.0f, TextAlign::Center, true);
    for (size_t i = 0; i < lines.size(); ++i) {
        drawFormattedText(
            r,
            Rect::xywh(0.0f, reasonY + 9.0f * static_cast<float>(i), w, 9.0f),
            lines[i],
            Color::fromHex(0xFFFFFF),
            1.0f,
            TextAlign::Center,
            true
        );
    }

    float const btnY = reasonY + textH + 12.0f;
    addButton(r, Rect::xywh(cx - 100.0f, btnY, 200.0f, 20.0f), tr("gui.toMenu"), ptr, [this]() {
        if (mCallbacks.onRefreshServers) mCallbacks.onRefreshServers();
        openScreen(MenuScreenId::Servers);
    });
}
} // namespace javaui::ui