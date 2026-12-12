#include "ui/MenuRouter.h"

#include "core/FlatWorld.h"
#include "core/Lang.h"
#include "ui/JavaWidgets.h"

#include <algorithm>
#include <cmath>

namespace javaui::ui {
namespace {

// Java 1.21.11 AbstractSelectionList: rows 220 wide centred (getRowLeft = x + width/2 - 110), the first entry at
// the list top + 2, entry content inset by 2 (getContentX/Y), the scrollbar at getRowRight() + 8.
constexpr float kRowWidth      = 220.0f;
constexpr float kRowHeight     = 24.0f;
constexpr float kHeaderRowH    = 13.0f; // CreateFlatWorldScreen.DetailsList HeaderEntry: (int)(9 * 1.5)
// CreateFlatWorldScreen: HeaderAndFooterLayout(this, 33, 64).
constexpr float kFlatHeaderH   = 33.0f;
constexpr float kFlatFooterH   = 64.0f;
// PresetFlatWorldScreen.PresetsList(width, height - 117, y 80, item height 24).
constexpr float kPresetListTop = 80.0f;
constexpr float kPresetListBotInset = 37.0f;

Color const kWhite = Color::fromHex(0xFFFFFF);
Color const kLabelGray = Color::fromHex(0xA0A0A0); // Java -6250336

std::string layerName(std::string_view block) {
    std::string const      key = flatLayerNameKey(block);
    std::string_view const t   = tr(key);
    return (t == key) ? flatFallbackName(block) : std::string(t);
}

// Java CreateFlatWorldScreen#blitSlot: the 18x18 container/slot sprite at (x+1, y+1) and the item at (x+2, y+2).
void drawFlatSlot(IRenderer& r, float x, float y, std::string_view itemId) {
    float const sx = x + 1.0f;
    float const sy = y + 1.0f;
    r.fillRect(Rect::xywh(sx, sy, 18.0f, 18.0f), Color::fromHex(0x8B8B8B));
    r.fillRect(Rect::xywh(sx, sy, 17.0f, 1.0f), Color::fromHex(0x373737));
    r.fillRect(Rect::xywh(sx, sy, 1.0f, 17.0f), Color::fromHex(0x373737));
    r.fillRect(Rect::xywh(sx + 1.0f, sy + 17.0f, 17.0f, 1.0f), kWhite);
    r.fillRect(Rect::xywh(sx + 17.0f, sy + 1.0f, 1.0f, 17.0f), kWhite);
    FlatIcon const icon = flatIconTexture(itemId);
    if (icon.texture.empty()) return; // air: Java's ItemStack is empty, only the slot is drawn
    // Java draws the 3D item model; JavaUI shows Bedrock's flat texture of the same block/item instead.
    Color const tint = icon.grassTint ? Color::fromHex(0x79C05A) : kWhite;
    r.drawVanillaTexture(icon.texture, Rect::xywh(x + 2.0f, y + 2.0f, 16.0f, 16.0f), 0.0f, 0.0f, 1.0f, 1.0f, tint);
}

void drawSelectionOutline(IRenderer& r, Rect const& row) {
    r.fillRect(row, kWhite);
    r.fillRect(row.inset(1.0f, 1.0f), Color::fromHex(0x000000));
}

// Text with Java's ChatFormatting.UNDERLINE (a 1px line under the glyphs, with the text's shadow).
void drawUnderlined(IRenderer& r, float x, float y, std::string_view text, TextAlign align, float alignWidth) {
    float const tw = r.measureText(text, 1.0f);
    r.drawText(Rect::xywh(x, y, alignWidth, 9.0f), text, kWhite, 1.0f, align, true);
    float const lx = (align == TextAlign::Right) ? x + alignWidth - tw : x;
    r.fillRect(Rect::xywh(lx + 1.0f, y + 10.0f, tw, 1.0f), Color::fromHex(0x3F3F3F));
    r.fillRect(Rect::xywh(lx, y + 9.0f, tw, 1.0f), kWhite);
}

} // namespace

void MenuRouter::openFlatCustomize() {
    mFlatEdit      = mNewWorld.flat;
    mFlatSelected  = -1;
    mFlatScroll    = 0.0f;
    mFocusedField  = 0;
    mScreen        = MenuScreenId::FlatCustomize;
}

void MenuRouter::openFlatPresets() {
    mPresetText     = flatToPresetString(mFlatEdit);
    mPresetSelected = -1;
    mPresetScroll   = 0.0f;
    mScreen         = MenuScreenId::FlatPresets;
    // Java EditBox#setValue leaves the cursor at the end.
    mFocusedField = 6;
    mEditField    = 6;
    mEdit         = TextEditState{mPresetText.size(), mPresetText.size()};
}

// Java 1.21.11 CreateFlatWorldScreen: the title centred in a 33px header; the layer list (a "Layer Material" /
// "Height" header row, then the layers top first) in between; the 64px footer holds [Remove Layer | Presets] over
// [Done | Cancel] (150 each, 8 apart, rows 4 apart).
void MenuRouter::renderFlatCustomize(IRenderer& r, float w, float h, PointerInput ptr) {
    float const listTop = kFlatHeaderH;
    float const listBot = std::max(listTop + 30.0f, h - kFlatFooterH);
    float const cx      = std::floor(w * 0.5f);
    drawMenuBackdrop(r, mConfig.uiStyle, w, h, false, listTop, listBot);

    r.drawText(Rect::xywh(0.0f, std::floor((kFlatHeaderH - 9.0f) * 0.5f), w, 9.0f), tr("createWorld.customize.flat.title"), kWhite, 1.0f, TextAlign::Center, true);

    int const   n         = static_cast<int>(mFlatEdit.layers.size());
    float const rowLeft   = cx - kRowWidth * 0.5f;
    float const viewportH = listBot - listTop;
    float const contentH  = kHeaderRowH + kRowHeight * static_cast<float>(n) + 4.0f;
    mFlatScroll           = std::clamp(mFlatScroll, 0.0f, std::max(0.0f, contentH - viewportH));
    if (mFlatSelected >= n) mFlatSelected = n - 1;

    size_t const rowsBefore = mListRows.size();
    r.pushClip(Rect(0.0f, listTop, w, listBot));
    float entryY = std::floor(listTop + 2.0f - mFlatScroll);
    {
        float const contentX = rowLeft + 2.0f;
        drawUnderlined(r, contentX, entryY + 2.0f, tr("createWorld.customize.flat.tile"), TextAlign::Left, kRowWidth - 4.0f);
        drawUnderlined(r, contentX, entryY + 2.0f, tr("createWorld.customize.flat.height"), TextAlign::Right, kRowWidth - 4.0f);
        entryY += kHeaderRowH;
    }
    for (int i = 0; i < n; ++i, entryY += kRowHeight) {
        if (entryY + kRowHeight < listTop || entryY > listBot) continue;
        // Display order is top first; layers are stored bottom first.
        FlatLayer const& layer = mFlatEdit.layers[static_cast<size_t>(n - 1 - i)];
        Rect const       row   = Rect::xywh(rowLeft, entryY, kRowWidth, kRowHeight);
        if (i == mFlatSelected) drawSelectionOutline(r, row);

        float const contentX = rowLeft + 2.0f;
        float const contentY = entryY + 2.0f;
        drawFlatSlot(r, contentX, contentY, layer.block);
        float const textY = contentY + 6.0f; // getContentYMiddle() - 9/2
        r.drawText(Rect::xywh(contentX + 23.0f, textY, kRowWidth - 27.0f, 9.0f), layerName(layer.block), kWhite, 1.0f, TextAlign::Left, true);
        char const* key = (i == 0) ? "createWorld.customize.flat.layer.top"
                        : (i == n - 1) ? "createWorld.customize.flat.layer.bottom"
                                       : "createWorld.customize.flat.layer";
        std::string const height = std::to_string(layer.height);
        r.drawText(Rect::xywh(contentX, textY, kRowWidth - 4.0f, 9.0f), trf(key, {height}), kWhite, 1.0f, TextAlign::Right, true);

        if (row.y1 > listTop && row.y0 < listBot) mListRows.emplace_back(row, i);
    }
    r.popClip();
    // Hit areas of rows cut by the list's clip stop at its edges (a row scrolled under the header is not clickable).
    for (size_t k = rowsBefore; k < mListRows.size(); ++k) {
        Rect& hit = mListRows[k].first;
        hit       = Rect(hit.x0, std::max(hit.y0, listTop), hit.x1, std::min(hit.y1, listBot));
    }
    drawJavaScrollbar(r, Rect::xywh(rowLeft + kRowWidth + 8.0f, listTop, 6.0f, viewportH), mFlatScroll, contentH, viewportH);

    float const row1Y = h - kFlatFooterH + std::floor((kFlatFooterH - 44.0f) * 0.5f);
    float const row2Y = row1Y + 24.0f;
    float const x0    = cx - 154.0f;
    bool const  hasSel = (mFlatSelected >= 0 && mFlatSelected < n);
    addButton(
        r,
        Rect::xywh(x0, row1Y, 150.0f, 20.0f),
        tr("createWorld.customize.flat.removeLayer"),
        ptr,
        [this]() {
            int const count = static_cast<int>(mFlatEdit.layers.size());
            if (mFlatSelected < 0 || mFlatSelected >= count) return;
            mFlatEdit.layers.erase(mFlatEdit.layers.begin() + (count - 1 - mFlatSelected));
            // Java DetailsList#deleteLayer: select the entry now at the same list position (the last layer
            // when the bottom one was removed); nothing when no layers are left.
            int const left = count - 1;
            mFlatSelected  = (left == 0) ? -1 : std::min(mFlatSelected + 1, left) - 1;
        },
        hasSel
    );
    addButton(r, Rect::xywh(x0 + 158.0f, row1Y, 150.0f, 20.0f), tr("createWorld.customize.presets"), ptr, [this]() {
        openFlatPresets();
    });
    addButton(r, Rect::xywh(x0, row2Y, 150.0f, 20.0f), tr("gui.done"), ptr, [this]() {
        mNewWorld.flat = mFlatEdit;
        mFocusedField  = 0;
        mScreen        = MenuScreenId::CreateWorld;
    });
    addButton(r, Rect::xywh(x0 + 158.0f, row2Y, 150.0f, 20.0f), tr("gui.cancel"), ptr, [this]() {
        mFocusedField = 0;
        mScreen       = MenuScreenId::CreateWorld;
    });
}

// Java 1.21.11 PresetFlatWorldScreen: title at y 8; the share label (51, 30) over the share box (50, 40,
// width - 100, 20); the list label (51, 68) over the preset list (y 80 .. height - 37); Use Preset / Cancel
// (150 each) at height - 28.
void MenuRouter::renderFlatPresets(IRenderer& r, float w, float h, PointerInput ptr, double nowSec) {
    float const listTop = kPresetListTop;
    float const listBot = std::max(listTop + 30.0f, h - kPresetListBotInset);
    float const cx      = std::floor(w * 0.5f);
    drawMenuBackdrop(r, mConfig.uiStyle, w, h, false, listTop, listBot);

    r.drawText(Rect::xywh(0.0f, 8.0f, w, 9.0f), tr("createWorld.customize.presets.title"), kWhite, 1.0f, TextAlign::Center, true);
    r.drawText(Rect::xywh(51.0f, 30.0f, std::max(10.0f, w - 102.0f), 9.0f), tr("createWorld.customize.presets.share"), kLabelGray, 1.0f, TextAlign::Left, true);
    Rect const box = Rect::xywh(50.0f, 40.0f, std::max(40.0f, w - 100.0f), 20.0f);
    drawJavaEditBox(r, mConfig.uiStyle, box, mPresetText, "", mFocusedField == 6, nowSec, editFor(6));
    mEdits.push_back(EditHit{box, 6});
    r.drawText(Rect::xywh(51.0f, 68.0f, std::max(10.0f, w - 102.0f), 9.0f), tr("createWorld.customize.presets.list"), kLabelGray, 1.0f, TextAlign::Left, true);

    auto const& presets   = flatPresets();
    int const   n         = static_cast<int>(presets.size());
    float const rowLeft   = cx - kRowWidth * 0.5f;
    float const viewportH = listBot - listTop;
    float const contentH  = kRowHeight * static_cast<float>(n) + 4.0f;
    mPresetScroll         = std::clamp(mPresetScroll, 0.0f, std::max(0.0f, contentH - viewportH));

    size_t const rowsBefore = mListRows.size();
    r.pushClip(Rect(0.0f, listTop, w, listBot));
    for (int i = 0; i < n; ++i) {
        float const entryY = std::floor(listTop + 2.0f + kRowHeight * static_cast<float>(i) - mPresetScroll);
        if (entryY + kRowHeight < listTop || entryY > listBot) continue;
        Rect const row = Rect::xywh(rowLeft, entryY, kRowWidth, kRowHeight);
        if (i == mPresetSelected) drawSelectionOutline(r, row);
        float const contentX = rowLeft + 2.0f;
        float const contentY = entryY + 2.0f;
        drawFlatSlot(r, contentX, contentY, presets[static_cast<size_t>(i)].iconItem);
        r.drawText(Rect::xywh(contentX + 23.0f, contentY + 6.0f, kRowWidth - 27.0f, 9.0f), tr(presets[static_cast<size_t>(i)].nameKey), kWhite, 1.0f, TextAlign::Left, true);
        mListRows.emplace_back(row, i);
    }
    r.popClip();
    // Hit areas of rows cut by the list's clip stop at its edges (a row scrolled under the header is not clickable).
    for (size_t k = rowsBefore; k < mListRows.size(); ++k) {
        Rect& hit = mListRows[k].first;
        hit       = Rect(hit.x0, std::max(hit.y0, listTop), hit.x1, std::min(hit.y1, listBot));
    }
    drawJavaScrollbar(r, Rect::xywh(rowLeft + kRowWidth + 8.0f, listTop, 6.0f, viewportH), mPresetScroll, contentH, viewportH);

    // Java updateButtonValidity: a selected preset, or more than one character in the share box.
    bool const canUse = (mPresetSelected >= 0) || mPresetText.size() > 1;
    addButton(r, Rect::xywh(cx - 155.0f, h - 28.0f, 150.0f, 20.0f), tr("createWorld.customize.presets.select"), ptr, [this]() {
        // Java: fromString(share box) -> CreateFlatWorldScreen#setConfig, which re-lists the layers and keeps
        // the selected row index when it still exists.
        mFlatEdit = flatFromPresetString(mPresetText);
        if (mFlatSelected >= static_cast<int>(mFlatEdit.layers.size())) mFlatSelected = -1;
        mFlatScroll   = 0.0f;
        mFocusedField = 0;
        mScreen       = MenuScreenId::FlatCustomize;
    }, canUse);
    addButton(r, Rect::xywh(cx + 5.0f, h - 28.0f, 150.0f, 20.0f), tr("gui.cancel"), ptr, [this]() {
        mFocusedField = 0;
        mScreen       = MenuScreenId::FlatCustomize;
    });
}

} // namespace javaui::ui
