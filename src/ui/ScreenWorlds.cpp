#include "ui/MenuRouter.h"

#include "core/JavaTheme.h"
#include "core/Lang.h"
#include "ui/JavaWidgets.h"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace javaui::ui {
namespace {

// Java 1.21.11 SelectWorldScreen: HeaderAndFooterLayout(header 8 + 9 + 8 + 20 + 4 = 49, footer 60); the header
// stacks the title and a 200x20 search box (spacing 4) centred in it; WorldSelectionList fills the contents.
constexpr float kWorldRowWidth  = 270.0f;
constexpr float kWorldRowHeight = 36.0f;
constexpr float kListTop        = 49.0f;
constexpr float kListBottomInset = 60.0f;

Color const kGrayText   = Color::fromHex(0x808080);
Color const kTitleWhite = Color::fromHex(0xFFFFFF);

bool containsInsensitive(std::string_view hay, std::string_view needle) {
    if (needle.empty()) return true;
    auto toL = [](unsigned char c) { return static_cast<char>(std::tolower(c)); };
    for (size_t i = 0; i + needle.size() <= hay.size(); ++i) {
        bool ok = true;
        for (size_t j = 0; j < needle.size(); ++j) {
            if (toL(static_cast<unsigned char>(hay[i + j])) != toL(static_cast<unsigned char>(needle[j]))) {
                ok = false;
                break;
            }
        }
        if (ok) return true;
    }
    return false;
}

} // namespace

void MenuRouter::renderWorlds(
    IRenderer&             r,
    float                  w,
    float                  h,
    PointerInput           ptr,
    LiveMenuContext const& /*ctx*/,
    double                 nowSec
) {
    if (mWorldDeleteConfirm.has_value()) {
        renderWorldDeleteConfirm(r, w, h, ptr);
        return;
    }
    float const listTop = kListTop;
    float const listBot = std::max(listTop + 40.0f, h - kListBottomInset);
    float const cx      = std::floor(w * 0.5f);

    drawMenuBackdrop(r, mConfig.uiStyle, w, h, false, listTop, listBot);

    r.drawText(Rect::xywh(0.0f, 8.0f, w, 9.0f), tr("selectWorld.title"), kTitleWhite, 1.0f, TextAlign::Center, true);

    Rect const searchRect = Rect::xywh(cx - 100.0f, 21.0f, 200.0f, 20.0f);
    drawJavaEditBox(r, mConfig.uiStyle, searchRect, mWorldSearch, "", mFocusedField == 1, nowSec, editFor(1));
    mEdits.push_back(EditHit{searchRect, 1});

    std::vector<int> filtered;
    filtered.reserve(mWorlds.size());
    for (int i = 0; i < static_cast<int>(mWorlds.size()); ++i) {
        auto const& we = mWorlds[static_cast<size_t>(i)];
        if (containsInsensitive(we.name, mWorldSearch) || containsInsensitive(we.levelId, mWorldSearch)) {
            filtered.push_back(i);
        }
    }

    float const rowW      = std::min(kWorldRowWidth, w - 16.0f);
    float const boxX      = std::floor(cx - rowW * 0.5f);
    float const rowLeft   = boxX + 2.0f;
    float const viewportH = listBot - listTop;
    float const contentH  = static_cast<float>(filtered.size()) * kWorldRowHeight + 4.0f;
    float const maxScroll = std::max(0.0f, contentH - viewportH);
    mWorldScroll          = std::clamp(mWorldScroll, 0.0f, maxScroll);

    size_t const rowsBefore = mListRows.size();
    r.pushClip(Rect(0.0f, listTop, w, listBot));
    for (size_t fi = 0; fi < filtered.size(); ++fi) {
        int const   idx = filtered[fi];
        auto const& we  = mWorlds[static_cast<size_t>(idx)];
        float const y   = std::floor(listTop + 4.0f + static_cast<float>(fi) * kWorldRowHeight - mWorldScroll);
        if (y + kWorldRowHeight < listTop || y > listBot) continue;

        Rect const rowRect  = Rect(boxX, y - 2.0f, boxX + rowW, y + 34.0f);
        bool const selected = (idx == mSelectedWorldIdx);
        bool const hovered  = rowRect.contains(ptr.x, ptr.y) && ptr.y >= listTop && ptr.y < listBot;

        if (selected) {
            r.fillRect(rowRect, Color::fromHex(0xFFFFFF));
            r.fillRect(rowRect.inset(1.0f), Color::fromHex(0x000000));
        }

        // 32x32 world icon (world_icon.jpeg if present; otherwise a neutral tile)
        Rect const iconRect = Rect::xywh(rowLeft, y, 32.0f, 32.0f);
        if (we.iconPath.empty() || !r.drawRawFileTexture(we.iconPath, iconRect)) {
            r.fillRect(iconRect, Color::fromHex(0x3A3A3A));
        }
        if (hovered) {
            drawJoinArrowOverlay(r, iconRect, iconRect.contains(ptr.x, ptr.y));
        }

        // Java WorldListEntry: each of the three lines is a StringWidget clamped to the row.
        float const tx = rowLeft + 35.0f;
        float const tw = std::max(8.0f, rowLeft + rowW - 4.0f - tx);
        r.drawText(Rect::xywh(tx, y + 1.0f, tw, 9.0f), clampWithEllipsis(r, we.name, tw), kTitleWhite, 1.0f, TextAlign::Left, true);

        std::string line2       = we.levelId;
        std::string const stamp = WorldScanner::formatJavaShortDateTime(we.lastPlayedUnix);
        if (!stamp.empty()) line2 += " (" + stamp + ")";
        r.drawText(Rect::xywh(tx, y + 12.0f, tw, 9.0f), clampWithEllipsis(r, line2, tw), kGrayText, 1.0f, TextAlign::Left, true);
        // Java LevelSummary#createInfo: "Hardcore Mode" in 0xFF0000 or the game mode, then ", Commands",
        // ", Experimental" (yellow) and ", Version: x", all 0x808080 otherwise.
        std::string const mode  = clampWithEllipsis(r, WorldScanner::gameModeLabel(we.gameMode, we.hardcore), tw);
        float const       modeW = std::ceil(r.measureText(mode, 1.0f));
        r.drawText(
            Rect::xywh(tx, y + 21.0f, tw, 9.0f),
            mode,
            we.hardcore ? Color::fromHex(0xFF0000) : kGrayText,
            1.0f,
            TextAlign::Left,
            true
        );
        std::string const suffix = WorldScanner::infoSuffix(we);
        if (!suffix.empty() && modeW < tw) {
            drawFormattedText(
                r,
                Rect::xywh(tx + modeW, y + 21.0f, tw - modeW, 9.0f),
                clampWithEllipsis(r, suffix, tw - modeW),
                kGrayText,
                1.0f,
                TextAlign::Left,
                true
            );
        }

        mListRows.emplace_back(rowRect, idx);
    }
    r.popClip();
    // Hit areas of rows cut by the list's clip stop at its edges (a row scrolled under the header is not clickable).
    for (size_t k = rowsBefore; k < mListRows.size(); ++k) {
        Rect& hit = mListRows[k].first;
        hit       = Rect(hit.x0, std::max(hit.y0, listTop), hit.x1, std::min(hit.y1, listBot));
    }

    Rect const sbTrack = Rect::xywh(cx + 124.0f + 20.0f, listTop, 6.0f, viewportH);
    drawJavaScrollbar(r, sbTrack, mWorldScroll, contentH, viewportH);

    // Java 1.21.11 footer: a GridLayout (column spacing 8, row spacing 4) of [Play Selected World | Create New World]
    // (150 each) over [Edit | Delete | Re-Create | Back] (71 each), centred in the 60px footer. Re-Create has no
    // Bedrock counterpart, so the second row is [Edit | Delete | Back] at 100px, 4px apart (308px in total).
    // Edit opens Bedrock's own world settings; Delete asks first like Java's ConfirmScreen.
    // Java WorldSelectionList: a search that hides the selected world clears the selection.
    if (std::find(filtered.begin(), filtered.end(), mSelectedWorldIdx) == filtered.end()) mSelectedWorldIdx = -1;
    bool const  hasSel = (mSelectedWorldIdx >= 0 && mSelectedWorldIdx < static_cast<int>(mWorlds.size()));
    float const row1Y  = h - 52.0f;
    float const row2Y  = h - 28.0f;

    addButton(
        r,
        Rect::xywh(cx - 154.0f, row1Y, 150.0f, 20.0f),
        tr("selectWorld.select"),
        ptr,
        [this]() {
            if (mSelectedWorldIdx >= 0 && mSelectedWorldIdx < static_cast<int>(mWorlds.size()) && mCallbacks.onLaunchWorld) {
                mCallbacks.onLaunchWorld(mWorlds[static_cast<size_t>(mSelectedWorldIdx)]);
            }
        },
        hasSel
    );
    addButton(r, Rect::xywh(cx + 4.0f, row1Y, 150.0f, 20.0f), tr("selectWorld.create"), ptr, [this]() {
        if (mTouchMode && !mCallbacks.onCreateWorld && mCallbacks.onOpenVanillaCreateWorld) {
            // No native world creation here (Android): Bedrock's own Create New World screen.
            setVanillaBypass(true);
            mCallbacks.onOpenVanillaCreateWorld();
            return;
        }
        openScreen(MenuScreenId::CreateWorld);
    });

    auto selectedWorld = [this]() -> LocalWorldEntry const* {
        if (mSelectedWorldIdx < 0 || mSelectedWorldIdx >= static_cast<int>(mWorlds.size())) return nullptr;
        return &mWorlds[static_cast<size_t>(mSelectedWorldIdx)];
    };
    addButton(
        r,
        Rect::xywh(cx - 154.0f, row2Y, 100.0f, 20.0f),
        tr("selectWorld.edit"),
        ptr,
        [this, selectedWorld]() {
            if (auto const* we = selectedWorld(); we && mCallbacks.onEditWorld) {
                setVanillaBypass(true);
                mCallbacks.onEditWorld(*we);
            }
        },
        hasSel
    );
    addButton(
        r,
        Rect::xywh(cx - 50.0f, row2Y, 100.0f, 20.0f),
        tr("selectWorld.delete"),
        ptr,
        [this, selectedWorld]() {
            if (auto const* we = selectedWorld()) mWorldDeleteConfirm = *we;
        },
        hasSel && (!mTouchMode || mCallbacks.onDeleteWorld)
    );
    addButton(r, Rect::xywh(cx + 54.0f, row2Y, 100.0f, 20.0f), tr("gui.back"), ptr, [this]() {
        openScreen(mReturnScreen);
    });
}

void MenuRouter::renderDeleteConfirm(
    IRenderer&            r,
    float                 w,
    float                 h,
    PointerInput          ptr,
    std::string_view      keyPrefix,
    std::string const&    name,
    std::function<void()> onDelete,
    std::function<void()> onCancel
) {
    // Java 1.21.11 ConfirmScreen("<prefix>.deleteQuestion", "<prefix>.deleteWarning"(name), "<prefix>.deleteButton",
    // Cancel): a vertical layout (spacing 8) of the title (9), the message (one line here, 9) and a button row
    // (padding-top 16, two 150x20 buttons 4px apart), centred in the screen: 70px tall.
    auto const& pal = getJavaPalette(mConfig.uiStyle);
    drawMenuBackdrop(r, mConfig.uiStyle, w, h, false);
    std::string const prefix(keyPrefix);

    float const top  = std::floor((h - 70.0f) / 2.0f);
    float const rowX = std::floor((w - 304.0f) / 2.0f);
    float const rowY = top + 9.0f + 8.0f + 9.0f + 8.0f + 16.0f;
    r.drawText(Rect::xywh(0.0f, top, w, 9.0f), tr(prefix + ".deleteQuestion"), pal.textNormal, 1.0f, TextAlign::Center, true);
    r.drawText(Rect::xywh(25.0f, top + 17.0f, w - 50.0f, 9.0f), trf(prefix + ".deleteWarning", {name}), pal.textNormal, 1.0f, TextAlign::Center, true);

    addButton(r, Rect::xywh(rowX, rowY, 150.0f, 20.0f), tr(prefix + ".deleteButton"), ptr, std::move(onDelete));
    addButton(r, Rect::xywh(rowX + 154.0f, rowY, 150.0f, 20.0f), tr("gui.cancel"), ptr, std::move(onCancel));
}

void MenuRouter::renderWorldDeleteConfirm(IRenderer& r, float w, float h, PointerInput ptr) {
    LocalWorldEntry const target = *mWorldDeleteConfirm;
    renderDeleteConfirm(
        r, w, h, ptr, "selectWorld", target.name,
        [this, target]() {
            if (!mWorldDeleteConfirm) return; // a second click before the next frame
            mWorldDeleteConfirm.reset();
            mSelectedWorldIdx = -1;
            if (mCallbacks.onDeleteWorld) mCallbacks.onDeleteWorld(target);
        },
        [this]() { mWorldDeleteConfirm.reset(); }
    );
}

} // namespace javaui::ui
