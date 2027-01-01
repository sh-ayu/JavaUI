#include "ui/MenuRouter.h"

#include "core/JavaTheme.h"
#include "core/Lang.h"
#include "ui/JavaWidgets.h"

#include <algorithm>
#include <cmath>

namespace javaui::ui {
namespace {

std::string cycleLabel(std::string_view labelKey, std::string_view valueKey) {
    return trf("options.generic_value", {tr(labelKey), tr(valueKey)});
}

char const* gameModeKey(NewWorldGameMode m) noexcept {
    switch (m) {
    case NewWorldGameMode::Hardcore: return "selectWorld.gameMode.hardcore";
    case NewWorldGameMode::Creative: return "selectWorld.gameMode.creative";
    case NewWorldGameMode::Survival:
    default: return "selectWorld.gameMode.survival";
    }
}

char const* difficultyKey(int d) noexcept {
    switch (d) {
    case 0: return "options.difficulty.peaceful";
    case 1: return "options.difficulty.easy";
    case 3: return "options.difficulty.hard";
    case 2:
    default: return "options.difficulty.normal";
    }
}

} // namespace

// Java 26.x CreateWorldScreen: a TabNavigationBar (Game / World / More) across the top, the tab content in the
// area between the 24px tab bar and the 33px footer (laid out at 1/6 of the free height), and "Create New World"
// / "Cancel" (150px each, 8px apart) centred in the footer.
void MenuRouter::renderCreateWorld(IRenderer& r, float w, float h, PointerInput ptr, double nowSec) {
    float const tabBarH = 24.0f;
    float const footerH = 33.0f;
    drawMenuBackdrop(r, mConfig.uiStyle, w, h, false, tabBarH, h - footerH);

    float const cx = std::floor(w * 0.5f);

    // Tab bar: (min(400, width) - 28) split evenly, rounded to even widths, centred.
    static constexpr char const* kTabKeys[3] = {
        "createWorld.tab.game.title",
        "createWorld.tab.world.title",
        "createWorld.tab.more.title",
    };
    float const tabW  = std::floor((std::min(400.0f, w) - 28.0f) / 3.0f / 2.0f) * 2.0f;
    float const tabX0 = std::floor(cx - tabW * 1.5f);
    for (int i = 0; i < 3; ++i) {
        Rect const tab      = Rect::xywh(tabX0 + tabW * static_cast<float>(i), 0.0f, tabW, tabBarH);
        bool const selected = (mCreateTab == i);
        bool const hov      = tab.contains(ptr.x, ptr.y);
        drawJavaButton(r, mConfig.uiStyle, tab, "", hov && !selected, true);
        std::string_view const label = tr(kTabKeys[i]);
        Color const            col   = selected ? Color::fromHex(0xFFFFFF) : Color::fromHex(0xA0A0A0);
        float const            textY = std::floor((tabBarH - 9.0f) * 0.5f) + 1.0f;
        r.drawText(Rect(tab.x0, textY, tab.x1, textY + 9.0f), label, col, 1.0f, TextAlign::Center, true);
        if (selected) {
            float const tw = r.measureText(label, 1.0f);
            float const ux = std::floor(tab.x0 + (tabW - tw) * 0.5f);
            r.fillRect(Rect::xywh(ux, textY + 10.0f, tw, 1.0f), Color::fromHex(0xFFFFFF));
        }
        mButtons.push_back(ButtonHit{tab, [this, i]() {
                                         mCreateTab    = i;
                                         mFocusedField = (i == 0) ? 4 : (i == 1 ? 5 : 0);
                                     },
                                     true});
    }

    float const areaTop = tabBarH;
    float const areaH   = (h - footerH) - areaTop;
    Color const white   = Color::fromHex(0xFFFFFF);
    bool const  hardcore = (mNewWorld.gameMode == NewWorldGameMode::Hardcore);

    if (mCreateTab == 0) {
        // GameTab: labelled name box (208), then Game Mode / Difficulty / Allow Commands (210), 8px apart.
        float const contentH = 9.0f + 4.0f + 20.0f + 3.0f * (8.0f + 20.0f);
        float const y0       = std::floor(areaTop + std::max(0.0f, areaH - contentH) / 6.0f);
        r.drawText(Rect::xywh(cx - 104.0f, y0, 208.0f, 9.0f), tr("selectWorld.enterName"), white, 1.0f, TextAlign::Left, true);
        Rect const nameRect = Rect::xywh(cx - 104.0f, y0 + 13.0f, 208.0f, 20.0f);
        drawJavaEditBox(r, mConfig.uiStyle, nameRect, mNewWorld.name, "", mFocusedField == 4, nowSec, editFor(4));
        mEdits.push_back(EditHit{nameRect, 4});

        float const bx = cx - 105.0f;
        float       by = y0 + 41.0f;
        addButton(r, Rect::xywh(bx, by, 210.0f, 20.0f), cycleLabel("selectWorld.gameMode", gameModeKey(mNewWorld.gameMode)), ptr, [this]() {
            mNewWorld.gameMode = static_cast<NewWorldGameMode>((static_cast<int>(mNewWorld.gameMode) + 1) % 3);
        });
        by += 28.0f;
        addButton(
            r,
            Rect::xywh(bx, by, 210.0f, 20.0f),
            cycleLabel("options.difficulty", hardcore ? "options.difficulty.hardcore" : difficultyKey(mNewWorld.difficulty)),
            ptr,
            [this]() { mNewWorld.difficulty = (mNewWorld.difficulty + 1) % 4; },
            !hardcore
        );
        by += 28.0f;
        addButton(
            r,
            Rect::xywh(bx, by, 210.0f, 20.0f),
            cycleLabel("selectWorld.allowCommands.new", mNewWorld.effectiveAllowCommands() ? "options.on" : "options.off"),
            ptr,
            [this]() { mNewWorld.allowCommands = !mNewWorld.allowCommands; },
            !hardcore
        );
    } else if (mCreateTab == 1) {
        // WorldTab: World Type + Customize (150 each, 10px apart), the seed box (310) and Bonus Chest.
        float const contentH = 20.0f + 8.0f + 9.0f + 4.0f + 20.0f + 8.0f + 20.0f;
        float const y0       = std::floor(areaTop + std::max(0.0f, areaH - contentH) / 6.0f);
        float const x0       = cx - 155.0f;
        addButton(
            r,
            Rect::xywh(x0, y0, 150.0f, 20.0f),
            cycleLabel("selectWorld.mapType", mNewWorld.worldType == NewWorldType::Superflat ? "generator.minecraft.flat" : "generator.minecraft.normal"),
            ptr,
            [this]() {
                mNewWorld.worldType =
                    (mNewWorld.worldType == NewWorldType::Default) ? NewWorldType::Superflat : NewWorldType::Default;
            }
        );
        // Java WorldTab: Customize is active only for a world type with an editor (Superflat ->
        // CreateFlatWorldScreen).
        addButton(
            r,
            Rect::xywh(x0 + 160.0f, y0, 150.0f, 20.0f),
            tr("selectWorld.customizeType"),
            ptr,
            [this]() { openFlatCustomize(); },
            mNewWorld.worldType == NewWorldType::Superflat
        );

        float const seedY = y0 + 28.0f;
        r.drawText(Rect::xywh(x0, seedY, 310.0f, 9.0f), tr("selectWorld.enterSeed"), white, 1.0f, TextAlign::Left, true);
        Rect const seedRect = Rect::xywh(x0, seedY + 13.0f, 310.0f, 20.0f);
        drawJavaEditBox(r, mConfig.uiStyle, seedRect, mNewWorld.seed, tr("selectWorld.seedInfo"), mFocusedField == 5, nowSec, editFor(5));
        mEdits.push_back(EditHit{seedRect, 5});

        // Java SwitchGrid (width 310): the label in the left column (310 - 44, centred vertically), an ON/OFF
        // CycleButton showing only the value in the 44px right column. Generate Structures has no Bedrock setting.
        float const switchY = seedY + 41.0f;
        r.drawText(Rect::xywh(x0, switchY + 5.0f, 310.0f - 44.0f, 9.0f), tr("selectWorld.bonusItems"), white, 1.0f, TextAlign::Left, true);
        addButton(
            r,
            Rect::xywh(x0 + 310.0f - 44.0f, switchY, 44.0f, 20.0f),
            tr(mNewWorld.bonusChest ? "options.on" : "options.off"),
            ptr,
            [this]() { mNewWorld.bonusChest = !mNewWorld.bonusChest; }
        );
    } else {
        // MoreTab: a GridLayout (row spacing 8) of 210px buttons. Game Rules edits Bedrock's game rules and Data
        // Packs picks behavior packs for the new world. Experiments is left out (Bedrock exposes no list of its
        // experiment toggles to mods); Bedrock's own create screen, reachable here, has them.
        float const contentH = 3.0f * 20.0f + 2.0f * 8.0f;
        float const y0       = std::floor(areaTop + std::max(0.0f, areaH - contentH) / 6.0f);
        addButton(r, Rect::xywh(cx - 105.0f, y0, 210.0f, 20.0f), tr("selectWorld.gameRules"), ptr, [this]() { openGameRules(); });
        addButton(r, Rect::xywh(cx - 105.0f, y0 + 28.0f, 210.0f, 20.0f), tr("selectWorld.dataPacks"), ptr, [this]() { openDataPacks(); });
        float const bedrockY = y0 + 56.0f;
        addButton(r, Rect::xywh(cx - 105.0f, bedrockY, 210.0f, 20.0f), tr("javaui.createWorld.bedrockSettings"), ptr, [this]() {
            setVanillaBypass(true);
            if (mCallbacks.onOpenVanillaCreateWorld) mCallbacks.onOpenVanillaCreateWorld();
        });
        // Bedrock's create screen starts from its own defaults: what was chosen in these tabs is not passed on.
        auto const note = splitFormattedLines(r, tr("javaui.createWorld.bedrockSettingsNote"), 310.0f);
        for (size_t i = 0; i < note.size(); ++i) {
            r.drawText(
                Rect::xywh(0.0f, bedrockY + 28.0f + 9.0f * static_cast<float>(i), w, 9.0f),
                note[i],
                Color::fromHex(0xA0A0A0),
                1.0f,
                TextAlign::Center,
                true
            );
        }
    }

    if (nowSec < mCreateBusyUntil) {
        r.drawText(Rect::xywh(0.0f, h - footerH - 11.0f, w, 9.0f), tr("javaui.createWorld.busy"),
                   Color::fromHex(0xFF5555), 1.0f, TextAlign::Center, true);
    }
    float const footY = h - footerH + std::floor((footerH - 20.0f) * 0.5f);
    addButton(r, Rect::xywh(cx - 154.0f, footY, 150.0f, 20.0f), tr("selectWorld.create"), ptr, [this, nowSec]() {
        if (nowSec < mCreateSentUntil) return;
        mCreateSentUntil = nowSec + 3.0;
        NewWorldOptions opts = mNewWorld;
        opts.name            = resolveNewWorldName(mNewWorld.name, tr("selectWorld.newWorld"));
        if (mCallbacks.onCreateWorld) mCallbacks.onCreateWorld(opts);
    });
    addButton(r, Rect::xywh(cx + 4.0f, footY, 150.0f, 20.0f), tr("gui.cancel"), ptr, [this]() {
        openScreen(MenuScreenId::Worlds);
    });
}

} // namespace javaui::ui
