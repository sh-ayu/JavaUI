#include "ui/MenuRouter.h"

#include "core/GameRules.h"
#include "core/Lang.h"
#include "core/TooltipModel.h"
#include "ui/JavaWidgets.h"
#include "ui/TooltipRenderer.h"

#include <algorithm>
#include <cmath>

namespace javaui::ui {
namespace {

// Java 1.21.11 EditGameRulesScreen: HeaderAndFooterLayout (header 33 with the title, footer 33 with Done |
// Cancel, 150 each, 8 apart) around a RuleList (ContainerObjectSelectionList, row width 220, item height 24).
constexpr float kHeaderH    = 33.0f;
constexpr float kFooterH    = 33.0f;
constexpr float kRowWidth   = 220.0f;
constexpr float kItemH      = 24.0f;
// Java wraps at 175, but the control starts at 171. Reserve the shadow and a small gap.
constexpr float kControlOffset = kRowWidth - 4.0f - 45.0f;
constexpr float kLabelWidth    = kControlOffset - 4.0f;
constexpr float kControlW   = 44.0f;  // CycleButton / EditBox 44x20 at the content's right edge - 45

Color const kWhite = Color::fromHex(0xFFFFFF);

// Java ChatFormatting.BOLD draws each glyph twice, 1px apart; with Bedrock's smooth font that doubling looks
// blurred (user check 2026-12-12), so the label is drawn once.
void drawBoldCentered(IRenderer& r, float centerX, float y, std::string_view text, Color col) {
    float const tw = std::ceil(r.measureText(text, 1.0f));
    float const x  = std::floor(centerX - tw * 0.5f);
    r.drawText(Rect::xywh(x, y, tw + 2.0f, 9.0f), text, col, 1.0f, TextAlign::Left, true);
}

std::string valueText(GameRuleValue const& v) {
    if (v.kind == GameRuleKind::Bool) return v.boolVal ? "true" : "false";
    return std::to_string(v.intVal);
}

Rect intersect(Rect const& a, Rect const& b) {
    return Rect(std::max(a.x0, b.x0), std::max(a.y0, b.y0), std::min(a.x1, b.x1), std::min(a.y1, b.y1));
}

} // namespace

void MenuRouter::setGameRuleDefaults(std::vector<GameRuleValue> rules) {
    if (mScreen != MenuScreenId::GameRules || mRulesLoaded) return;
    mRuleDefaults = displayableGameRules(rules);
    mRuleEdit     = applyGameRuleOverrides(mRuleDefaults, mNewWorld.gameRules);
    mRuleText.clear();
    for (auto const& v : mRuleEdit) mRuleText.push_back(v.kind == GameRuleKind::Int ? std::to_string(v.intVal) : std::string());
    mRulesLoaded = true;
}

void MenuRouter::openGameRules() {
    mRuleDefaults.clear();
    mRuleEdit.clear();
    mRuleText.clear();
    mRulesLoaded  = false;
    mRuleScroll   = 0.0f;
    mFocusedField = 0;
    mScreen       = MenuScreenId::GameRules;
    if (mCallbacks.onRequestGameRules) mCallbacks.onRequestGameRules();
}

void MenuRouter::closeGameRules(bool apply) {
    // Java: Done hands the edited copy back to WorldCreationUiState; Cancel / Esc hands back nothing.
    if (apply && mRulesLoaded) mNewWorld.gameRules = changedGameRules(mRuleDefaults, mRuleEdit);
    mFocusedField = 0;
    mScreen       = MenuScreenId::CreateWorld;
}

void MenuRouter::renderGameRules(IRenderer& r, float w, float h, PointerInput ptr, double nowSec) {
    float const listTop = kHeaderH;
    float const listBot = std::max(listTop + 24.0f, h - kFooterH);
    float const cx      = std::floor(w * 0.5f);
    drawMenuBackdrop(r, mConfig.uiStyle, w, h, false, listTop, listBot);
    r.drawText(Rect::xywh(0.0f, std::floor((kHeaderH - 9.0f) * 0.5f), w, 9.0f), tr("editGamerule.title"), kWhite, 1.0f, TextAlign::Center, true);

    // Integer boxes keep what was typed; a value that does not parse turns red and disables Done
    // (Java IntegerRuleEntry responder + EditGameRulesScreen#markInvalid).
    bool allValid = true;
    for (size_t i = 0; i < mRuleEdit.size(); ++i) {
        auto& v = mRuleEdit[i];
        if (v.kind != GameRuleKind::Int) continue;
        GameRuleSpec const* spec = findGameRuleSpec(v.name);
        auto const parsed = spec ? parseGameRuleInt(mRuleText[i], *spec) : std::nullopt;
        if (parsed) {
            v.intVal = *parsed;
        } else {
            allValid = false;
        }
    }

    if (mRulesLoaded && mRuleEdit.empty()) {
        r.drawText(Rect::xywh(0.0f, listTop + 20.0f, w, 9.0f), tr("javaui.gamerules.unavailable"), Color::fromHex(0xA0A0A0), 1.0f, TextAlign::Center, true);
    }

    // Entries: a category header before each group, then the group's rules.
    struct Entry {
        int category = -1; // >= 0: header of that category
        int rule     = -1; // >= 0: index into mRuleEdit
    };
    std::vector<Entry> entries;
    int lastCategory = -1;
    for (size_t i = 0; i < mRuleEdit.size(); ++i) {
        GameRuleSpec const* spec = findGameRuleSpec(mRuleEdit[i].name);
        if (!spec) continue;
        int const cat = static_cast<int>(spec->category);
        if (cat != lastCategory) {
            entries.push_back(Entry{cat, -1});
            lastCategory = cat;
        }
        entries.push_back(Entry{-1, static_cast<int>(i)});
    }

    float const rowLeft   = std::floor(cx - kRowWidth * 0.5f);
    float const viewportH = listBot - listTop;
    float const contentH  = kItemH * static_cast<float>(entries.size()) + 4.0f;
    mRuleScroll           = std::clamp(mRuleScroll, 0.0f, std::max(0.0f, contentH - viewportH));
    Rect const listArea(0.0f, listTop, w, listBot);
    bool const ptrInList = ptr.y >= listTop && ptr.y < listBot;
    std::vector<std::string> tooltip;

    r.pushClip(listArea);
    float entryY = std::floor(listTop + 2.0f - mRuleScroll);
    for (auto const& e : entries) {
        float const y = entryY;
        entryY += kItemH;
        if (y + kItemH < listTop || y > listBot) continue;
        float const contentX = rowLeft + 2.0f;
        float const contentY = y + 2.0f;
        float const contentW = kRowWidth - 4.0f;

        if (e.category >= 0) {
            // CategoryRuleEntry: the label bold + yellow, centred, 5px down.
            drawBoldCentered(
                r,
                contentX + contentW * 0.5f,
                contentY + 5.0f,
                tr(gameRuleCategoryKey(static_cast<GameRuleCategory>(e.category))),
                Color::fromHex(0xFFFF55)
            );
            continue;
        }

        auto const          idx  = static_cast<size_t>(e.rule);
        GameRuleValue&      v    = mRuleEdit[idx];
        GameRuleSpec const* spec = findGameRuleSpec(v.name);
        // GameRuleEntry#renderLabel: one line 5px down, otherwise the first two lines at +0 / +10.
        auto const lines = splitFormattedLines(r, tr(spec->labelKey), kLabelWidth);
        if (lines.size() == 1) {
            r.drawText(Rect::xywh(contentX, contentY + 5.0f, kLabelWidth, 9.0f), lines[0], kWhite, 1.0f, TextAlign::Left, true);
        } else {
            for (size_t l = 0; l < lines.size() && l < 2; ++l) {
                r.drawText(Rect::xywh(contentX, contentY + 10.0f * static_cast<float>(l), kLabelWidth, 9.0f), lines[l], kWhite, 1.0f, TextAlign::Left, true);
            }
        }

        Rect const control  = Rect::xywh(contentX + kControlOffset, contentY, kControlW, 20.0f);
        Rect const hitRect  = intersect(control, listArea);
        bool const hitShown = hitRect.x1 > hitRect.x0 && hitRect.y1 > hitRect.y0;
        if (v.kind == GameRuleKind::Bool) {
            // CycleButton.onOffBuilder().displayOnlyValue()
            bool const hov = ptrInList && control.contains(ptr.x, ptr.y);
            drawJavaButton(r, mConfig.uiStyle, control, tr(v.boolVal ? "options.on" : "options.off"), hov, true);
            if (hitShown) mButtons.push_back(ButtonHit{hitRect, [this, idx]() {
                                                           if (idx < mRuleEdit.size()) mRuleEdit[idx].boolVal = !mRuleEdit[idx].boolVal;
                                                       },
                                                       true});
        } else {
            int const  field = kRuleFieldBase + static_cast<int>(idx);
            bool const valid = spec && parseGameRuleInt(mRuleText[idx], *spec).has_value();
            drawJavaEditBox(r, mConfig.uiStyle, control, mRuleText[idx], "", mFocusedField == field, nowSec, editFor(field), valid ? 0xE0E0E0 : 0xFF0000);
            if (hitShown) mEdits.push_back(EditHit{hitRect, field});
        }

        // RuleList#renderWidget: the hovered rule's tooltip (its id in yellow, then "Default: x" in grey).
        Rect const row = Rect::xywh(rowLeft, y, kRowWidth, kItemH);
        if (ptrInList && row.contains(ptr.x, ptr.y)) {
            auto const def = std::find_if(mRuleDefaults.begin(), mRuleDefaults.end(), [&](GameRuleValue const& d) { return d.name == v.name; });
            tooltip.push_back("\xC2\xA7" "e" + v.name);
            if (def != mRuleDefaults.end()) tooltip.push_back("\xC2\xA7" "7" + trf("editGamerule.default", {valueText(*def)}));
        }
    }
    r.popClip();
    drawJavaScrollbar(r, Rect::xywh(rowLeft + kRowWidth + 8.0f, listTop, 6.0f, viewportH), mRuleScroll, contentH, viewportH);

    float const footY = h - kFooterH + std::floor((kFooterH - 20.0f) * 0.5f);
    addButton(r, Rect::xywh(cx - 154.0f, footY, 150.0f, 20.0f), tr("gui.done"), ptr, [this]() { closeGameRules(true); }, mRulesLoaded && !mRuleEdit.empty() && allValid);
    addButton(r, Rect::xywh(cx + 4.0f, footY, 150.0f, 20.0f), tr("gui.cancel"), ptr, [this]() { closeGameRules(false); });

    if (!tooltip.empty()) {
        TooltipData tip;
        tip.lines   = std::move(tooltip);
        tip.cursorX = ptr.x;
        tip.cursorY = ptr.y;
        renderJavaTooltip(r, tip, mConfig.uiStyle, w, h);
    }
}

} // namespace javaui::ui
