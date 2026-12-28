#include "ui/MenuRouter.h"

#include "core/JavaTheme.h"
#include "core/Lang.h"
#include "ui/JavaWidgets.h"

#include <algorithm>
#include <cmath>

namespace javaui::ui {

void MenuRouter::renderOptionsHub(
    IRenderer&             r,
    float                  w,
    float                  h,
    PointerInput           ptr,
    LiveMenuContext const& ctx,
    double                 /*nowSec*/
) {
    auto const& pal = getJavaPalette(mConfig.uiStyle);
    float const cx  = std::floor(w * 0.5f);

    // Java 1.21.11 OptionsScreen: HeaderAndFooterLayout(61, 33). The header stacks the title and the
    // [FOV | Online...] row (spacing 8) centred in its 61px: title at y = 12, row at y = 29. The contents are a
    // 2-column GridLayout (cells padded 4 left / right / bottom, 150px buttons) placed at
    // y = min(61 + 30, height - 33 - gridHeight); Done (200) is centred in the 33px footer at height - 27.
    // Of Java's ten grid buttons only those with a Bedrock counterpart are kept (Chat, Language, Accessibility,
    // Telemetry, Credits are left out for now): [Skin | Sounds] / [Video | Controls] / [Resource Packs], Resource
    // Packs in its Java grid column (left).
    drawMenuBackdrop(r, mConfig.uiStyle, w, h, ctx.inWorld);
    r.drawText(Rect::xywh(0.0f, 12.0f, w, 9.0f), tr("options.title"), pal.textNormal, 1.0f, TextAlign::Center, true);

    float const colL = cx - 154.0f;
    float const colR = cx + 4.0f;

    if (mTouchMode && !mCallbacks.onApplySetting) {
        // Bedrock's options cannot be changed from here (Android): lead to its own settings pages instead of
        // showing sliders that would do nothing.
        auto vanillaPage = [&](Rect const& rect, std::string_view label, VanillaSettingsPage page) {
            addButton(r, rect, label, ptr, [this, page]() {
                setVanillaBypass(true);
                if (mCallbacks.onOpenVanillaSettings) mCallbacks.onOpenVanillaSettings(page);
            });
        };
        vanillaPage(Rect::xywh(colL, 61.0f, 150.0f, 20.0f), tr("javaui.options.vanilla"), VanillaSettingsPage::Default);
        vanillaPage(Rect::xywh(colR, 61.0f, 150.0f, 20.0f), tr("options.language"), VanillaSettingsPage::Language);
        vanillaPage(Rect::xywh(colL, 85.0f, 150.0f, 20.0f), tr("options.accessibility"), VanillaSettingsPage::Accessibility);
        addButton(r, Rect::xywh(cx - 100.0f, h - 27.0f, 200.0f, 20.0f), tr("gui.done"), ptr, [this]() {
            openScreen(mReturnScreen);
        });
        return;
    }

    // Header row: FOV slider | Online... (here: JavaUI Settings, this mod's own options)
    float const row1Y = 29.0f;
    for (size_t i = 0; i < mSettings.size(); ++i) {
        if (mSettings[i].id == "fov") {
            auto const&       fov   = mSettings[i];
            Rect const        sRect = Rect::xywh(colL, row1Y, 150.0f, 20.0f);
            float const       norm  = (fov.maxVal > fov.minVal) ? ((fov.floatVal - fov.minVal) / (fov.maxVal - fov.minVal)) : 0.0f;
            std::string const lbl   = fov.displayLabel();
            drawJavaSlider(r, mConfig.uiStyle, sRect, lbl, norm, sRect.contains(ptr.x, ptr.y));
            mSliders.push_back(SliderHit{sRect, i});
            break;
        }
    }
    addButton(r, Rect::xywh(colR, row1Y, 150.0f, 20.0f), tr("javaui.options.settings"), ptr, [this]() {
        mActiveOptionsCategory = "JavaUI";
        mOptionsScroll         = 0.0f;
        openScreen(MenuScreenId::OptionsCategory);
    });

    // Grid: [Skin Customization][Music & Sounds] / [Video Settings][Controls]. The Skin Customization slot leads
    // back to Bedrock's own settings (skins live there on Bedrock).
    constexpr float kGridH = 3.0f * 24.0f;
    float const     gridY  = std::min(61.0f + 30.0f, h - 33.0f - kGridH);
    addButton(r, Rect::xywh(colL, gridY, 150.0f, 20.0f), tr("javaui.options.vanilla"), ptr, [this]() {
        setVanillaBypass(true);
        if (mCallbacks.onOpenVanillaSettings) mCallbacks.onOpenVanillaSettings(VanillaSettingsPage::Default);
    });
    addButton(r, Rect::xywh(colR, gridY, 150.0f, 20.0f), tr("options.sounds"), ptr, [this]() {
        mActiveOptionsCategory = "Audio";
        mOptionsScroll         = 0.0f;
        openScreen(MenuScreenId::OptionsCategory);
    });
    addButton(r, Rect::xywh(colL, gridY + 24.0f, 150.0f, 20.0f), tr("options.video"), ptr, [this]() {
        mActiveOptionsCategory = "Video";
        mOptionsScroll         = 0.0f;
        openScreen(MenuScreenId::OptionsCategory);
    });
    addButton(r, Rect::xywh(colR, gridY + 24.0f, 150.0f, 20.0f), tr("options.controls"), ptr, [this]() {
        mActiveOptionsCategory = "Controls";
        mOptionsScroll         = 0.0f;
        openScreen(MenuScreenId::OptionsCategory);
    });

    // Resource Packs edits Bedrock's global pack stack. In a world Bedrock applies it after leaving, or right away
    // when PackPriorityOverride's reload is available (the screen says which).
    addButton(r, Rect::xywh(colL, gridY + 48.0f, 150.0f, 20.0f), tr("options.resourcepack"), ptr, [this]() {
        openResourcePacks();
    });

    // Java 1.21.11: Done centred in the 33px footer.
    addButton(r, Rect::xywh(cx - 100.0f, h - 27.0f, 200.0f, 20.0f), tr("gui.done"), ptr, [this]() {
        openScreen(mReturnScreen);
    });
}
void MenuRouter::renderOptionsCategory(
    IRenderer&             r,
    float                  w,
    float                  h,
    PointerInput           ptr,
    LiveMenuContext const& ctx,
    double                 /*nowSec*/
) {
    auto const& pal     = getJavaPalette(mConfig.uiStyle);
    // Java 1.21.11 OptionsSubScreen: HeaderAndFooterLayout(33, 33), title centred in the header (y = 12),
    // OptionsList (itemHeight 25) in the contents, Done (200) centred in the footer at height - 27.
    float const listTop = 33.0f;
    float const listBot = std::max(listTop + 60.0f, h - 33.0f);
    float const cx      = std::floor(w * 0.5f);

    drawMenuBackdrop(r, mConfig.uiStyle, w, h, ctx.inWorld, listTop, listBot);

    std::string_view title = tr("options.videoTitle");
    if (mActiveOptionsCategory == "Audio") title = tr("options.sounds.title");
    else if (mActiveOptionsCategory == "Controls") title = tr("controls.title");
    else if (mActiveOptionsCategory == "JavaUI") title = tr("javaui.options.settings.title");
    r.drawText(Rect::xywh(0.0f, 12.0f, w, 9.0f), title, pal.textNormal, 1.0f, TextAlign::Center, true);

    std::vector<size_t> indices;
    for (size_t i = 0; i < mSettings.size(); ++i) {
        if (mSettings[i].category == mActiveOptionsCategory) {
            indices.push_back(i);
        }
    }

    int const   rows      = static_cast<int>((indices.size() + 1) / 2);
    float const rowH      = 25.0f;
    float const viewportH = listBot - listTop;
    float const contentH  = static_cast<float>(rows) * rowH + 8.0f;
    float const maxScroll = std::max(0.0f, contentH - viewportH);
    mOptionsScroll        = std::clamp(mOptionsScroll, 0.0f, maxScroll);

    float const colL = cx - 155.0f;
    float const colR = cx + 5.0f;

    size_t const buttonsBefore = mButtons.size();
    size_t const slidersBefore = mSliders.size();
    r.pushClip(Rect(0.0f, listTop, w, listBot));
    for (size_t k = 0; k < indices.size(); ++k) {
        size_t const idx = indices[k];
        auto const&  it  = mSettings[idx];
        int const    row = static_cast<int>(k / 2);
        int const    col = static_cast<int>(k % 2);
        float const  x   = (col == 0) ? colL : colR;
        float const  y   = std::floor(listTop + 4.0f + static_cast<float>(row) * rowH - mOptionsScroll);
        if (y + 20.0f < listTop || y > listBot) continue;

        Rect const        rect  = Rect::xywh(x, y, 150.0f, 20.0f);
        std::string const label = it.displayLabel();

        if (it.kind == SettingControlKind::Slider) {
            float const norm = (it.maxVal > it.minVal) ? ((it.floatVal - it.minVal) / (it.maxVal - it.minVal)) : 0.0f;
            drawJavaSlider(r, mConfig.uiStyle, rect, label, norm, rect.contains(ptr.x, ptr.y));
            mSliders.push_back(SliderHit{rect, idx});
        } else if (it.kind == SettingControlKind::Toggle) {
            addButton(r, rect, label, ptr, [this, idx]() {
                if (idx >= mSettings.size()) return;
                mSettings[idx].boolVal = !mSettings[idx].boolVal;
                if (mSettings[idx].category == "JavaUI") {
                    applyJavaUISettingToConfig(mSettings[idx]);
                } else if (mCallbacks.onApplySetting) {
                    mCallbacks.onApplySetting(mSettings[idx]);
                }
            });
        } else if (it.kind == SettingControlKind::Cycle) {
            addButton(r, rect, label, ptr, [this, idx]() {
                if (idx >= mSettings.size() || mSettings[idx].cycleLabels.size() < 2) return;
                mSettings[idx].cycleIndex = (mSettings[idx].cycleIndex + 1) % static_cast<int>(mSettings[idx].cycleLabels.size());
                if (mSettings[idx].category == "JavaUI") {
                    applyJavaUISettingToConfig(mSettings[idx]);
                } else if (mCallbacks.onApplySetting) {
                    mCallbacks.onApplySetting(mSettings[idx]);
                }
            }, it.cycleLabels.size() > 1);
        }
    }
    r.popClip();
    // Controls scrolled under the header / footer are only clickable where they are visible. (A slider keeps its
    // full rect for the value mapping, so one cut at all is dropped.)
    for (size_t k = buttonsBefore; k < mButtons.size(); ++k) {
        Rect& hit = mButtons[k].rect;
        hit       = Rect(hit.x0, std::max(hit.y0, listTop), hit.x1, std::min(hit.y1, listBot));
        if (hit.y1 <= hit.y0) mButtons[k].enabled = false;
    }
    mSliders.erase(
        std::remove_if(mSliders.begin() + static_cast<std::ptrdiff_t>(slidersBefore), mSliders.end(), [&](SliderHit const& s) {
            return s.rect.y0 < listTop || s.rect.y1 > listBot;
        }),
        mSliders.end()
    );

    Rect const sbTrack = Rect::xywh(cx + 156.0f, listTop, 6.0f, viewportH);
    drawJavaScrollbar(r, sbTrack, mOptionsScroll, contentH, viewportH);

    addButton(r, Rect::xywh(cx - 100.0f, h - 27.0f, 200.0f, 20.0f), tr("gui.done"), ptr, [this]() {
        openScreen(MenuScreenId::OptionsHub);
    });
}

} // namespace javaui::ui
