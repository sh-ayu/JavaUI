#include "ui/MenuRouter.h"

#include "core/Lang.h"
#include "core/ResourcePacks.h"
#include "ui/JavaWidgets.h"

#include <algorithm>
#include <cmath>

namespace javaui::ui {
namespace {

// Java 1.21.11 PackSelectionScreen: two TransferableSelectionLists (LIST_WIDTH 200, item height 36) 15px either
// side of the centre, between the header and the 33px footer. Java's header (49px) stacks the title, the
// drag-and-drop hint and the search box (200x15), 4px apart. Drag and drop is not available here, so that line
// is left out (header 4 + 9 + 4 + 15 + 4 = 36), except in a world without live reload, where Java's 49px header
// carries the notice that the change applies after leaving the world instead.
constexpr float kListWidth   = 200.0f;
constexpr float kListGap     = 15.0f;
constexpr float kHeaderH     = 36.0f;
constexpr float kHeaderNoticeH = 49.0f;
constexpr float kFooterH     = 33.0f;
constexpr float kEntryH      = 36.0f;
constexpr float kListHeaderH = 13.0f; // TransferableSelectionList.HeaderEntry: (int)(9 * 1.5)
constexpr float kDescWidth   = 157.0f; // PackEntry.MAX_DESCRIPTION_WIDTH_PIXELS
constexpr float kScrollbarW  = 6.0f;

Color const kWhite = Color::fromHex(0xFFFFFF);
Color const kDescGray = Color::fromHex(0x808080); // Java -8355712

// Java Style.withBold(true) + UNDERLINE. Java's bold draws every glyph twice 1px apart; with Bedrock's smooth
// font that doubling looks blurred (user check 2026-12-12), so the text is drawn once and only underlined.
void drawBoldUnderlinedCentered(IRenderer& r, float centerX, float y, std::string_view text) {
    float const tw = std::ceil(r.measureText(text, 1.0f));
    float const x  = std::floor(centerX - tw * 0.5f);
    r.drawText(Rect::xywh(x, y, tw + 2.0f, 9.0f), text, kWhite, 1.0f, TextAlign::Left, true);
    r.fillRect(Rect::xywh(x + 1.0f, y + 10.0f, tw, 1.0f), Color::fromHex(0x3F3F3F));
    r.fillRect(Rect::xywh(x, y + 9.0f, tw, 1.0f), kWhite);
}

// Java StringWidget#setMaxWidth (TextOverflow.CLAMPED): text wider than `maxWidth` is cut and ends in "...".
std::string clampWithEllipsis(IRenderer& r, std::string_view text, float maxWidth) {
    if (r.measureText(text, 1.0f) <= maxWidth) return std::string(text);
    float const dots = r.measureText("...", 1.0f);
    size_t      end  = 0;
    size_t      i    = 0;
    while (i < text.size()) {
        size_t next = i + 1;
        while (next < text.size() && (static_cast<unsigned char>(text[next]) & 0xC0) == 0x80) ++next;
        if (r.measureText(text.substr(0, next), 1.0f) + dots > maxWidth) break;
        end = next;
        i   = next;
    }
    return std::string(text.substr(0, end)) + "...";
}

void drawSelectionOutline(IRenderer& r, Rect const& row, bool focused) {
    // Java AbstractSelectionList#renderSelection: white outline when the list has focus, grey otherwise.
    r.fillRect(row, focused ? kWhite : Color::fromHex(0x808080));
    r.fillRect(row.inset(1.0f, 1.0f), Color::fromHex(0x000000));
}

// Java's fixed "Default" entry: the vanilla resource pack, or the vanilla data pack on the data pack screen.
std::string packTitle(PackInfo const& p, bool dataPacks) {
    if (p.fixed) return std::string(tr(dataPacks ? "dataPack.vanilla.name" : "resourcePack.vanilla.name"));
    return packDisplayName(p.name, p.uuid);
}

std::string packDescription(PackInfo const& p, bool dataPacks) {
    if (p.fixed) return std::string(tr(dataPacks ? "dataPack.vanilla.description" : "resourcePack.vanilla.description"));
    return packDisplayText(p.description, "");
}

// Java's unknown_pack.png stand-in when a pack has no readable icon.
void drawUnknownPackIcon(IRenderer& r, Rect const& icon) {
    r.fillRect(icon, Color::fromHex(0x3C3C3C));
    r.drawBorder(icon, Color::fromHex(0x6F6F6F), 1.0f);
    r.drawText(Rect(icon.x0, icon.y0 + 12.0f, icon.x1, icon.y0 + 21.0f), "?", Color::fromHex(0xA0A0A0), 1.0f, TextAlign::Center, true);
}

} // namespace

void MenuRouter::switchPriorityPage() {
    if (mPriority.pages.empty()) return;
    if (mPriorityPage) mPriority.pages[mPriorityPage - 1].packs = std::move(mPacks);
    else mGlobalDraft = std::move(mPacks);
    mPriorityPage = (mPriorityPage + 1) % (1 + mPriority.pages.size());
    mPacks = mPriorityPage ? std::move(mPriority.pages[mPriorityPage - 1].packs) : std::move(mGlobalDraft);
    mPackSearch.clear();
    mPackRows.clear();
    mPackFocusList = mPackFocusIndex = -1;
    mPackScroll[0] = mPackScroll[1] = 0;
    mFocusedField = 0;
}

void MenuRouter::openRememberedPackPage() {
    if (!mConfig.lastPackPage.starts_with("ppo") || mPriority.pages.empty()) return;
    std::string const match  = mConfig.lastPackPage.size() > 4 ? mConfig.lastPackPage.substr(4) : std::string{};
    size_t            target = 1; // PPO's common page, also when that server or world has no page now
    for (size_t i = 0; i < mPriority.pages.size(); ++i) {
        if (mPriority.pages[i].match == match) target = i + 1;
    }
    if (mPriority.active && mPriority.active < mPriority.pages.size()) target = mPriority.active + 1; // the one in effect here
    while (mPriorityPage != target) switchPriorityPage();
}

void MenuRouter::setPackLists(PackSelection lists, PriorityProfiles profiles) {
    if ((mScreen != MenuScreenId::ResourcePacks && mScreen != MenuScreenId::DataPacks) || mPacksLoaded) return;
    if (mScreen == MenuScreenId::DataPacks) {
        // The game thread lists every behavior pack as available; the ones already chosen for the new world move
        // to the selected list, in their order, above the fixed Default. A chosen pack that is gone is dropped.
        std::vector<PackInfo> chosen;
        for (auto const& want : mNewWorld.dataPacks) {
            auto it = std::find_if(lists.available.begin(), lists.available.end(), [&](PackInfo const& p) { return p.uuid == want.uuid; });
            if (it == lists.available.end()) continue;
            chosen.push_back(*it);
            lists.available.erase(it);
        }
        lists.selected.insert(lists.selected.begin(), chosen.begin(), chosen.end());
    }
    if (mScreen == MenuScreenId::ResourcePacks) mPriority = std::move(profiles);
    mPacks         = std::move(lists);
    mPacksInitial  = mPacks.activePacks();
    mPacksLoaded   = true;
    mPackFocusList = -1;
    mPackFocusIndex = -1;
    if (mScreen == MenuScreenId::ResourcePacks) openRememberedPackPage();
}

void MenuRouter::resetPackScreen(MenuScreenId id) {
    mPriority = {};
    mPriorityPage = 0;
    mGlobalDraft = {};
    mPacks          = PackSelection{};
    mPacksInitial.clear();
    mPacksLoaded    = false;
    mPackSearch.clear();
    mPackScroll[0]  = 0.0f;
    mPackScroll[1]  = 0.0f;
    mPackFocusList  = -1;
    mPackFocusIndex = -1;
    mPackWheelList  = -1;
    mFocusedField   = 0;
    mScreen         = id;
}

void MenuRouter::openResourcePacks() {
    resetPackScreen(MenuScreenId::ResourcePacks);
    if (mCallbacks.onRequestPacks) mCallbacks.onRequestPacks();
}

void MenuRouter::openDataPacks() {
    resetPackScreen(MenuScreenId::DataPacks);
    if (mCallbacks.onRequestDataPacks) mCallbacks.onRequestDataPacks();
}

void MenuRouter::closeDataPacks() {
    // Java CreateWorldScreen#openDataPackSelectionScreen: the selection is kept for the world being created.
    if (mPacksLoaded) mNewWorld.dataPacks = mPacks.activePacks();
    mFocusedField = 0;
    mScreen       = MenuScreenId::CreateWorld;
}

void MenuRouter::closeResourcePacks() {
    // Java PackSelectionModel#commit hands the list to Options#updateResourcePacks, which reloads only when the
    // selection changed.
    if (mPacksLoaded) {
        if (mPriorityPage) {
            mPriority.pages[mPriorityPage - 1].packs = std::move(mPacks);
            mPacks = std::move(mGlobalDraft);
            mPriorityPage = 0;
        }
        if (mPriority.dirty() && mCallbacks.onSavePriority) mCallbacks.onSavePriority(std::move(mPriority));
        std::vector<PackInfo> const now = mPacks.activePacks();
        if (now != mPacksInitial && mCallbacks.onApplyPacks) mCallbacks.onApplyPacks(now);
    }
    mFocusedField = 0;
    openScreen(MenuScreenId::OptionsHub);
}

bool MenuRouter::onPackRowClick(float x, float y) {
    for (auto const& hit : mPackRows) {
        if (!hit.row.contains(x, y)) continue;
        auto const idx = static_cast<size_t>(hit.index);
        // Java PackEntry#mouseClicked: with the hover overlay, a click on the icon acts (relative to the icon).
        if (hit.overlay) {
            int const  rx  = static_cast<int>(std::floor(x - hit.icon.x0));
            int const  ry  = static_cast<int>(std::floor(y - hit.icon.y0));
            bool const onIcon = rx >= 0 && rx < 32 && ry >= 0 && ry < 32;
            if (hit.list == 0) {
                if (onIcon && mPacks.select(idx)) {
                    mPackFocusList  = 1;
                    mPackFocusIndex = 0;
                    if (mCallbacks.onPlayClick) mCallbacks.onPlayClick();
                    return true;
                }
            } else {
                bool acted = false;
                if (onIcon && rx < 16) {
                    acted = mPacks.unselect(idx);
                    if (acted) {
                        mPackFocusList  = 0;
                        mPackFocusIndex = 0;
                    }
                } else if (onIcon && rx >= 16 && ry < 16) {
                    acted = mPacks.moveUp(idx);
                    if (acted) mPackFocusIndex = hit.index - 1;
                } else if (onIcon && rx >= 16 && ry >= 16) {
                    acted = mPacks.moveDown(idx);
                    if (acted) mPackFocusIndex = hit.index + 1;
                }
                if (acted) {
                    if (mCallbacks.onPlayClick) mCallbacks.onPlayClick();
                    return true;
                }
            }
        }
        // Otherwise the row is just selected (ObjectSelectionList#setSelected).
        mPackFocusList  = hit.list;
        mPackFocusIndex = hit.index;
        return true;
    }
    return false;
}

void MenuRouter::renderResourcePacks(IRenderer& r, float w, float h, PointerInput ptr, LiveMenuContext const& ctx, double nowSec) {
    float const cx      = std::floor(w * 0.5f);
    bool const  dataPacks = (mScreen == MenuScreenId::DataPacks);
    bool const live = ctx.packLiveReload && (mPriority.pages.empty() || (ctx.isLocalServer && mPriority.liveReload));
    bool const otherPage = !dataPacks && ctx.inWorld && mPriorityPage && mPriority.active
                        && mPriority.active < mPriority.pages.size() && mPriorityPage - 1 != mPriority.active;
    bool const notice = !dataPacks && ctx.inWorld && (!live || otherPage);
    float const listTop = notice ? kHeaderNoticeH : kHeaderH;
    float const listBot = std::max(listTop + 40.0f, h - kFooterH);
    drawMenuBackdrop(r, mConfig.uiStyle, w, h, ctx.inWorld);

    // Header: title, (the notice, grey like Java's drop hint,) then the search box (200x15), 4px apart.
    r.drawText(Rect::xywh(0.0f, 4.0f, w, 9.0f), tr(dataPacks ? "dataPack.title" : "resourcePack.title"), kWhite, 1.0f, TextAlign::Center, true);
    if (notice) {
        r.drawText(Rect::xywh(0.0f, 17.0f, w, 9.0f), otherPage ? trf("javaui.pack.ownActive", {mPriority.pages[mPriority.active].match})
                                                            : std::string(tr(mPriorityPage ? "javaui.pack.rejoin" : "javaui.pack.applyOnLeave")), Color::fromHex(0xAAAAAA), 1.0f, TextAlign::Center, true);
    }
    bool const profiles = !dataPacks && !mPriority.pages.empty();
    float const searchY = notice ? 30.0f : 17.0f;
    if (profiles) {
        std::string label(tr("javaui.pack.global"));
        if (mPriorityPage) {
            auto const& name = mPriority.pages[mPriorityPage - 1].match;
            label = name.empty() ? std::string(tr("javaui.pack.common")) : trf("javaui.pack.own", {name});
        }
        float width = std::min(196.f, cx - 8.f);
        label = clampWithEllipsis(r, label, width - 10);
        addButton(r, Rect::xywh(cx - width - 3, searchY, width, 15), label, ptr, [this]() {
            switchPriorityPage();
            auto const match     = mPriorityPage ? mPriority.pages[mPriorityPage - 1].match : std::string{};
            mConfig.lastPackPage = !mPriorityPage ? "" : match.empty() ? "ppo" : "ppo:" + match;
            if (mCallbacks.onConfigChanged) mCallbacks.onConfigChanged();
        });
    }
    Rect const searchRect = Rect::xywh(profiles ? cx + 3 : cx - 100, searchY, profiles ? std::min(196.f, cx - 8.f) : 200.f, 15.f);
    drawJavaEditBox(r, mConfig.uiStyle, searchRect, mPackSearch, tr("gui.packSelection.search"), mFocusedField == 7, nowSec, editFor(7));
    mEdits.push_back(EditHit{searchRect, 7});

    mPackWheelList = -1;
    float const listX[2] = {cx - kListGap - kListWidth, cx + kListGap};
    for (int list = 0; list < 2; ++list) {
        Rect const area = Rect(listX[list], listTop, listX[list] + kListWidth, listBot);
        drawListBand(r, mConfig.uiStyle, area);
        if (area.contains(ptr.x, ptr.y)) mPackWheelList = list;

        std::vector<PackInfo> const& src = (list == 0) ? mPacks.available : mPacks.selected;
        std::vector<int>             shown;
        for (size_t i = 0; i < src.size(); ++i) {
            if (packMatchesSearch(src[i], mPackSearch)) shown.push_back(static_cast<int>(i));
        }

        float const viewportH = listBot - listTop;
        float const contentH  = kListHeaderH + kEntryH * static_cast<float>(shown.size()) + 4.0f;
        float const maxScroll = std::max(0.0f, contentH - viewportH);
        mPackScroll[list]     = std::clamp(mPackScroll[list], 0.0f, maxScroll);
        bool const  scrollbar = maxScroll > 0.0f;
        // Java: row width = list width - 4, centred; minus the 6px scrollbar while it shows.
        float const rowW    = kListWidth - 4.0f - (scrollbar ? kScrollbarW : 0.0f);
        float const rowLeft = listX[list] + 2.0f;
        float const textMax = kDescWidth - (scrollbar ? kScrollbarW : 0.0f);

        r.pushClip(area);
        float entryY = std::floor(listTop + 2.0f - mPackScroll[list]);
        // HeaderEntry: the list title, bold + underlined, centred on the row.
        drawBoldUnderlinedCentered(
            r,
            rowLeft + 2.0f + (rowW - 4.0f) * 0.5f,
            entryY + 2.0f,
            tr(list == 0 ? "pack.available.title" : "pack.selected.title")
        );
        entryY += kListHeaderH;

        for (int const i : shown) {
            Rect const row = Rect::xywh(rowLeft, entryY, rowW, kEntryH);
            float const y  = entryY;
            entryY += kEntryH;
            if (row.y1 < listTop || row.y0 > listBot) continue;
            PackInfo const& p      = src[static_cast<size_t>(i)];
            bool const      rowHov = row.contains(ptr.x, ptr.y) && ptr.y >= listTop && ptr.y < listBot;
            if (mPackFocusList == list && mPackFocusIndex == i) drawSelectionOutline(r, row, true);

            float const contentX = rowLeft + 2.0f;
            float const contentY = y + 2.0f;
            Rect const  icon     = Rect::xywh(contentX, contentY, 32.0f, 32.0f);
            if (p.iconPath.empty() || !r.drawRawFileTexture(p.iconPath, icon)) drawUnknownPackIcon(r, icon);

            // Java PackEntry#showHoverOverlay: every entry except a fixed, required one (Default).
            bool const overlay = !p.fixed;
            if (overlay && rowHov) {
                r.fillRect(icon, Color(144.0f / 255.0f, 144.0f / 255.0f, 144.0f / 255.0f, 160.0f / 255.0f));
                float const rx = ptr.x - icon.x0;
                float const ry = ptr.y - icon.y0;
                bool const  in = rx >= 0.0f && rx < 32.0f && ry >= 0.0f && ry < 32.0f;
                if (list == 0) {
                    drawTransferArrow(r, icon, TransferArrow::Select, in);
                } else {
                    auto const idx = static_cast<size_t>(i);
                    drawTransferArrow(r, icon, TransferArrow::Unselect, in && rx < 16.0f);
                    if (mPacks.canMoveUp(idx)) drawTransferArrow(r, icon, TransferArrow::MoveUp, in && rx >= 16.0f && ry < 16.0f);
                    if (mPacks.canMoveDown(idx)) drawTransferArrow(r, icon, TransferArrow::MoveDown, in && rx >= 16.0f && ry >= 16.0f);
                }
            }

            // Name at (icon right + 2, y + 1), description (grey, at most 2 lines) at y + 12.
            float const textX = contentX + 32.0f + 2.0f;
            drawFormattedText(r, Rect::xywh(textX, contentY + 1.0f, textMax + 40.0f, 9.0f), clampWithEllipsis(r, packTitle(p, dataPacks), textMax), kWhite);
            std::vector<std::string> lines = splitFormattedLines(r, packDescription(p, dataPacks), textMax);
            for (size_t l = 0; l < lines.size() && l < 2; ++l) {
                drawFormattedText(
                    r,
                    Rect::xywh(textX, contentY + 12.0f + 9.0f * static_cast<float>(l), textMax + 40.0f, 9.0f),
                    lines[l],
                    kDescGray
                );
            }

            Rect const visible(row.x0, std::max(row.y0, listTop), row.x1, std::min(row.y1, listBot));
            mPackRows.push_back(PackRowHit{visible, icon, list, i, overlay});
        }
        r.popClip();
        // Java TransferableSelectionList#scrollBarX: the list's right edge - 6.
        drawJavaScrollbar(r, Rect::xywh(listX[list] + kListWidth - kScrollbarW, listTop, kScrollbarW, viewportH), mPackScroll[list], contentH, viewportH);
    }

    // Footer: Open Pack Folder | Done (150 each, 8 apart), centred in the 33px footer.
    float const footY = h - kFooterH + std::floor((kFooterH - 20.0f) * 0.5f);
    addButton(r, Rect::xywh(cx - 154.0f, footY, 150.0f, 20.0f), tr("pack.openFolder"), ptr, [this, dataPacks]() {
        if (dataPacks) {
            if (mCallbacks.onOpenDataPackFolder) mCallbacks.onOpenDataPackFolder();
        } else if (mPriorityPage && mCallbacks.onPriorityFolder) {
            mCallbacks.onPriorityFolder();
        } else if (mCallbacks.onOpenPackFolder) {
            mCallbacks.onOpenPackFolder();
        }
    });
    // Java enables Done while the selected list is not empty (Default is always there).
    addButton(r, Rect::xywh(cx + 4.0f, footY, 150.0f, 20.0f), tr("gui.done"), ptr, [this, dataPacks]() {
        if (dataPacks) {
            closeDataPacks();
        } else {
            closeResourcePacks();
        }
    });
}

} // namespace javaui::ui
