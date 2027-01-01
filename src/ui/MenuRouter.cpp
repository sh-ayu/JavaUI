#include "ui/MenuRouter.h"

#include "core/Lang.h"
#include "ui/JavaWidgets.h"

#include <algorithm>
#include <cmath>

namespace javaui::ui {
namespace {

constexpr int kVkBack   = 0x08;
constexpr int kVkTab    = 0x09;
constexpr int kVkReturn = 0x0D;
constexpr int kVkEscape = 0x1B;
constexpr int kVkEnd    = 0x23;
constexpr int kVkHome   = 0x24;
constexpr int kVkLeft   = 0x25;
constexpr int kVkRight  = 0x27;
constexpr int kVkDelete = 0x2E;

} // namespace

MenuRouter::MenuRouter(JavaUIConfig& config, RakNetPinger& pinger, MenuCallbacks callbacks)
: mConfig(config), mPinger(pinger), mCallbacks(std::move(callbacks)) {
    mSettings = buildDefaultSettingsList();
    syncJavaUISettingsFromConfig();
}

void MenuRouter::setVanillaBypass(bool bypass) noexcept {
    mVanillaBypass = bypass;
    if (bypass) {
        mScreenBeforeBypass = mScreen;
        mScreen = MenuScreenId::None;
        mDraggingSlider.reset();
        mFocusedField = 0;
    }
}

void MenuRouter::openScreen(MenuScreenId id) {
    if (mScreen != MenuScreenId::None && mScreen != id) {
        if (id == MenuScreenId::OptionsHub || id == MenuScreenId::OptionsCategory
            || id == MenuScreenId::Worlds || id == MenuScreenId::Servers) {
            if (mScreen == MenuScreenId::Title || mScreen == MenuScreenId::Pause) {
                mReturnScreen = mScreen;
            }
        }
    }
    if (id == MenuScreenId::Title) {
        mReturnScreen = MenuScreenId::Title;
    } else if (id == MenuScreenId::Pause) {
        mReturnScreen = MenuScreenId::Pause;
    }
    mScreen = id;
    mDraggingSlider.reset();
    mFocusedField = 0;
    mDeathConfirm = false;
    mWorldDeleteConfirm.reset();
    mServerDeleteConfirm.reset();
    if (id == MenuScreenId::OptionsHub || id == MenuScreenId::OptionsCategory) {
        syncJavaUISettingsFromConfig();
    }
    if (id == MenuScreenId::CreateWorld) {
        mCreateBusyUntil    = 0.0;
        mCreateSentUntil    = 0.0;
        mCreateTab          = 0;
        mNewWorld           = NewWorldOptions{};
        mNewWorld.name      = std::string(tr("selectWorld.newWorld"));
        mFocusedField       = 4;
    } else if (id == MenuScreenId::DirectConnect) {
        mFocusedField = 3;
    } else if (id == MenuScreenId::AddServer) {
        mEditServerIdx = -1;
        mFormName     = "Minecraft Server";
        mFormAddress.clear();
        mFocusedField = 3;
    }
}

bool MenuRouter::restoreScreenAfterBypass() noexcept {
    MenuScreenId const prev = mScreenBeforeBypass;
    mScreenBeforeBypass     = MenuScreenId::None;
    switch (prev) {
    case MenuScreenId::Title:
    case MenuScreenId::Worlds:
    case MenuScreenId::Servers:
    case MenuScreenId::CreateWorld:
    case MenuScreenId::OptionsHub:
    case MenuScreenId::OptionsCategory:
        // Back where the Bedrock screen was opened from, with that screen's state (e.g. the Create New World
        // options typed so far) untouched: openScreen() would reset it.
        mScreen = prev;
        return true;
    default: return false;
    }
}

void MenuRouter::closeOverlay() noexcept {
    mScreen = MenuScreenId::None;
    mDraggingSlider.reset();
    mFocusedField = 0;
    mDeathConfirm = false;
}

void MenuRouter::setWorlds(std::vector<LocalWorldEntry> worlds) {
    // The selection follows its world: a refresh may reorder the list.
    std::string selected;
    if (mSelectedWorldIdx >= 0 && mSelectedWorldIdx < static_cast<int>(mWorlds.size())) {
        selected = mWorlds[static_cast<size_t>(mSelectedWorldIdx)].levelId;
    }
    mWorlds            = std::move(worlds);
    mLastWorldClickIdx = -1;
    mSelectedWorldIdx  = -1;
    for (size_t i = 0; i < mWorlds.size() && !selected.empty(); ++i) {
        if (mWorlds[i].levelId == selected) mSelectedWorldIdx = static_cast<int>(i);
    }
}

void MenuRouter::setSettings(std::vector<GameSettingItem> settings) {
    mSettings = std::move(settings);
    syncJavaUISettingsFromConfig();
}

void MenuRouter::syncJavaUISettingsFromConfig() {
    for (auto& it : mSettings) {
        if (it.id == "javaui_scale") it.floatVal = mConfig.guiScalePercent / 100.0f;
        else if (it.id == "javaui_menu") it.boolVal = mConfig.menu.enabled;
        else if (it.id == "javaui_hud") it.boolVal = mConfig.hud.enabled;
        else if (it.id == "javaui_tab") it.boolVal = mConfig.tab.enabled;
        else if (it.id == "javaui_container") it.boolVal = mConfig.container.enabled;
        else if (it.id == "javaui_tooltip") it.boolVal = mConfig.container.javaTooltip;
        else if (it.id == "javaui_adv_tooltip") it.boolVal = mConfig.container.showAdvancedTooltips;
        else if (it.id == "javaui_hotbar") it.boolVal = mConfig.hud.javaHotbar;
        else if (it.id == "javaui_status") it.boolVal = mConfig.hud.javaStatusBars;
        else if (it.id == "javaui_effects") it.boolVal = mConfig.hud.javaStatusEffects;
        else if (it.id == "javaui_scoreboard") it.boolVal = mConfig.hud.javaScoreboard;
    }
}

void MenuRouter::applyJavaUISettingToConfig(GameSettingItem const& it) {
    bool changed = true;
    if (it.id == "javaui_scale") {
        mConfig.guiScalePercent = static_cast<int>(std::lround(it.floatVal * 100.0f));
    } else if (it.id == "javaui_menu") {
        mConfig.menu.enabled = it.boolVal;
    } else if (it.id == "javaui_hud") {
        mConfig.hud.enabled = it.boolVal;
    } else if (it.id == "javaui_tab") {
        mConfig.tab.enabled = it.boolVal;
    } else if (it.id == "javaui_container") {
        mConfig.container.enabled = it.boolVal;
    } else if (it.id == "javaui_tooltip") {
        mConfig.container.javaTooltip = it.boolVal;
    } else if (it.id == "javaui_adv_tooltip") {
        mConfig.container.showAdvancedTooltips = it.boolVal;
    } else if (it.id == "javaui_hotbar") {
        mConfig.hud.javaHotbar = it.boolVal;
    } else if (it.id == "javaui_status") {
        mConfig.hud.javaStatusBars = it.boolVal;
        mConfig.hud.javaXpBar      = it.boolVal;
    } else if (it.id == "javaui_effects") {
        mConfig.hud.javaStatusEffects = it.boolVal;
    } else if (it.id == "javaui_scoreboard") {
        mConfig.hud.javaScoreboard = it.boolVal;
    } else {
        changed = false;
    }
    if (changed && mCallbacks.onConfigChanged) {
        mCallbacks.onConfigChanged();
    }
}

void MenuRouter::beginLaunchTransition(double nowSec, double durationSec) noexcept {
    mLaunchTransitionUntilSec = nowSec + std::max(0.2, durationSec);
}

bool MenuRouter::isLaunchTransitionActive(double nowSec) const noexcept {
    return nowSec < mLaunchTransitionUntilSec;
}

void MenuRouter::addButton(
    IRenderer&            r,
    Rect const&           rect,
    std::string_view      label,
    PointerInput          ptr,
    std::function<void()> onClick,
    bool                  enabled
) {
    bool const hov = enabled && rect.contains(ptr.x, ptr.y);
    drawJavaButton(r, mConfig.uiStyle, rect, label, hov, enabled);
    mButtons.push_back(ButtonHit{rect, std::move(onClick), enabled});
}

void MenuRouter::applySliderAtX(size_t settingIdx, Rect const& rect, float mouseX) {
    if (settingIdx >= mSettings.size()) return;
    auto& it = mSettings[settingIdx];
    if (it.kind != SettingControlKind::Slider) return;
    float const usable = std::max(1.0f, rect.width() - 8.0f);
    float const t      = std::clamp((mouseX - (rect.x0 + 4.0f)) / usable, 0.0f, 1.0f);
    float       val    = it.minVal + (it.maxVal - it.minVal) * t;
    if (it.step > 0.0f) {
        val = std::round((val - it.minVal) / it.step) * it.step + it.minVal;
    }
    it.floatVal = std::clamp(val, it.minVal, it.maxVal);
    if (it.id == "javaui_scale") return; // Commit on release so the slider stays under the cursor.
    if (mCallbacks.onApplySetting) {
        mCallbacks.onApplySetting(it);
    }
}

void MenuRouter::render(
    IRenderer&             r,
    float                  screenW,
    float                  screenH,
    PointerInput           ptr,
    LiveMenuContext const& ctx,
    double                 nowSec
) {
    setWidgetClockSec(nowSec);
    mHitScreen = mScreen;
    mButtons.clear();
    mSliders.clear();
    mEdits.clear();
    mListRows.clear();
    mPackRows.clear();

    switch (mScreen) {
    case MenuScreenId::Title: renderTitle(r, screenW, screenH, ptr, ctx, nowSec); break;
    case MenuScreenId::Worlds: renderWorlds(r, screenW, screenH, ptr, ctx, nowSec); break;
    case MenuScreenId::Servers: renderServers(r, screenW, screenH, ptr, ctx, nowSec); break;
    case MenuScreenId::DirectConnect: renderServerSubForm(r, screenW, screenH, ptr, true, nowSec); break;
    case MenuScreenId::AddServer: renderServerSubForm(r, screenW, screenH, ptr, false, nowSec); break;
    case MenuScreenId::Pause: renderPause(r, screenW, screenH, ptr, ctx, nowSec); break;
    case MenuScreenId::OptionsHub: renderOptionsHub(r, screenW, screenH, ptr, ctx, nowSec); break;
    case MenuScreenId::OptionsCategory: renderOptionsCategory(r, screenW, screenH, ptr, ctx, nowSec); break;
    case MenuScreenId::Loading: renderLoading(r, screenW, screenH, ptr, ctx, nowSec); break;
    case MenuScreenId::Disconnect: renderDisconnect(r, screenW, screenH, ptr, ctx, nowSec); break;
    case MenuScreenId::Death: renderDeath(r, screenW, screenH, ptr, ctx, nowSec); break;
    case MenuScreenId::CreateWorld: renderCreateWorld(r, screenW, screenH, ptr, nowSec); break;
    case MenuScreenId::FlatCustomize: renderFlatCustomize(r, screenW, screenH, ptr); break;
    case MenuScreenId::FlatPresets: renderFlatPresets(r, screenW, screenH, ptr, nowSec); break;
    case MenuScreenId::ResourcePacks:
    case MenuScreenId::DataPacks: renderResourcePacks(r, screenW, screenH, ptr, ctx, nowSec); break;
    case MenuScreenId::GameRules: renderGameRules(r, screenW, screenH, ptr, nowSec); break;
    case MenuScreenId::None:
    default: break;
    }

}

bool MenuRouter::onMouseDown(float x, float y, int button, double nowSec, LiveMenuContext const& /*ctx*/) {
    if (!isOpen()) return false;
    // A transition can run between rendering the old buttons and dispatching this click.
    if (button != 0 || mHitScreen != mScreen) return true;

    // 1. Edit boxes
    mFocusedField = 0;
    for (auto const& ed : mEdits) {
        if (ed.rect.contains(x, y)) {
            mFocusedField = ed.fieldId;
            return true;
        }
    }

    // 2. Sliders
    for (auto const& sl : mSliders) {
        if (sl.rect.contains(x, y)) {
            mDraggingSlider = sl;
            applySliderAtX(sl.settingIndex, sl.rect, x);
            return true;
        }
    }

    // 3. Buttons
    for (auto const& b : mButtons) {
        if (b.enabled && b.rect.contains(x, y)) {
            if (mCallbacks.onPlayClick) mCallbacks.onPlayClick();
            if (b.onClick) b.onClick();
            return true;
        }
    }

    // 4. Resource pack rows (icon arrows act, the rest of the row selects it)
    if ((mScreen == MenuScreenId::ResourcePacks || mScreen == MenuScreenId::DataPacks) && onPackRowClick(x, y)) return true;

    // 5. List rows (Worlds / Servers with Java double-click launch)
    for (auto const& [rowRect, idx] : mListRows) {
        if (rowRect.contains(x, y)) {
            if (mScreen == MenuScreenId::Worlds) {
                bool const dbl = (idx == mLastWorldClickIdx) && (nowSec - mLastWorldClickSec <= 0.35);
                mSelectedWorldIdx  = idx;
                mLastWorldClickIdx = dbl ? -1 : idx; // a third click is not another double click
                mLastWorldClickSec = nowSec;
                if (dbl && idx >= 0 && idx < static_cast<int>(mWorlds.size()) && mCallbacks.onLaunchWorld) {
                    mCallbacks.onLaunchWorld(mWorlds[static_cast<size_t>(idx)]);
                }
                return true;
            }
            if (mScreen == MenuScreenId::FlatCustomize) {
                mFlatSelected = idx; // Java LayerEntry#mouseClicked selects the layer (the header row is not listed)
                return true;
            }
            if (mScreen == MenuScreenId::FlatPresets) {
                auto const& presets = flatPresets();
                if (idx >= 0 && idx < static_cast<int>(presets.size())) {
                    // Java PresetsList.Entry#select: the share box shows the preset, cursor at its start.
                    mPresetSelected = idx;
                    mPresetText     = flatToPresetString(presets[static_cast<size_t>(idx)].settings);
                    mEditField      = 6;
                    mEdit           = TextEditState{0, 0};
                }
                return true;
            }
            if (mScreen == MenuScreenId::Servers) {
                bool const dbl = (idx == mLastServerClickIdx) && (nowSec - mLastServerClickSec <= 0.35);
                mSelectedServerIdx  = idx;
                mLastServerClickIdx = dbl ? -1 : idx;
                mLastServerClickSec = nowSec;
                if (dbl && idx >= 0 && idx < static_cast<int>(mConfig.servers.size()) && mCallbacks.onConnectServer) {
                    mLastConnectedServer = mConfig.servers[static_cast<size_t>(idx)];
                    mCallbacks.onConnectServer(mConfig.servers[static_cast<size_t>(idx)]);
                }
                return true;
            }
        }
    }

    // 6. Touch: a finger that landed in the gap next to a button still means that button.
    if (mTouchMode) {
        if (auto const* b = nearestButton(x, y)) {
            auto const click = b->onClick; // the handler may rebuild mButtons
            if (mCallbacks.onPlayClick) mCallbacks.onPlayClick();
            if (click) click();
        }
    }
    return true;
}

MenuRouter::ButtonHit const* MenuRouter::nearestButton(float x, float y) const noexcept {
    constexpr float  kReach = 8.0f; // GUI units beyond the button's edge
    ButtonHit const* best   = nullptr;
    float            bestD  = kReach * kReach;
    for (auto const& b : mButtons) {
        if (!b.enabled) continue;
        float const dx = std::max({b.rect.x0 - x, 0.0f, x - b.rect.x1});
        float const dy = std::max({b.rect.y0 - y, 0.0f, y - b.rect.y1});
        float const d  = dx * dx + dy * dy;
        if (d <= bestD) {
            bestD = d;
            best  = &b;
        }
    }
    return best;
}

std::optional<Rect> MenuRouter::focusedFieldRect() const noexcept {
    if (!isOpen() || mFocusedField == 0 || mHitScreen != mScreen) return std::nullopt;
    for (auto const& e : mEdits) {
        if (e.fieldId == mFocusedField) return e.rect;
    }
    return std::nullopt;
}

bool MenuRouter::onMouseMove(float x, float /*y*/, LiveMenuContext const& /*ctx*/) {
    if (!isOpen()) return false;
    if (mDraggingSlider.has_value()) {
        applySliderAtX(mDraggingSlider->settingIndex, mDraggingSlider->rect, x);
        return true;
    }
    return false;
}

bool MenuRouter::onMouseUp(float /*x*/, float /*y*/, int /*button*/) {
    if (mDraggingSlider.has_value()) {
        auto const idx = mDraggingSlider->settingIndex;
        mDraggingSlider.reset();
        if (idx < mSettings.size() && mSettings[idx].id == "javaui_scale") applyJavaUISettingToConfig(mSettings[idx]);
        return true;
    }
    return false;
}

bool MenuRouter::onMouseWheel(float delta) {
    if (!isOpen()) return false;
    float const step = -delta * 24.0f;
    if (mScreen == MenuScreenId::Worlds) {
        mWorldScroll = std::max(0.0f, mWorldScroll + step);
        return true;
    }
    if (mScreen == MenuScreenId::Servers) {
        mServerScroll = std::max(0.0f, mServerScroll + step);
        return true;
    }
    if (mScreen == MenuScreenId::OptionsCategory) {
        mOptionsScroll = std::max(0.0f, mOptionsScroll + step);
        return true;
    }
    if (mScreen == MenuScreenId::FlatCustomize) {
        mFlatScroll = std::max(0.0f, mFlatScroll + step);
        return true;
    }
    if (mScreen == MenuScreenId::FlatPresets) {
        mPresetScroll = std::max(0.0f, mPresetScroll + step);
        return true;
    }
    if (mScreen == MenuScreenId::GameRules) {
        // Java AbstractSelectionList: half an entry (24 / 2) per wheel notch.
        mRuleScroll = std::max(0.0f, mRuleScroll - delta * 12.0f);
        return true;
    }
    if (mScreen == MenuScreenId::ResourcePacks || mScreen == MenuScreenId::DataPacks) {
        // Each list scrolls on its own; the wheel goes to the list under the cursor (recorded by the last render).
        if (mPackWheelList == 0 || mPackWheelList == 1) {
            // Java AbstractSelectionList: half an entry (36 / 2) per wheel notch.
            mPackScroll[mPackWheelList] = std::max(0.0f, mPackScroll[mPackWheelList] - delta * 18.0f);
        }
        return true;
    }
    return true;
}

bool MenuRouter::onKeyDown(int vkCode, bool ctrlDown, double nowSec, LiveMenuContext const& /*ctx*/, bool shiftDown) {
    if (!isOpen()) return false;

    if (vkCode == kVkEscape) {
        switch (mScreen) {
        case MenuScreenId::Pause:
            mResumePending = true;
            closeOverlay();
            if (mCallbacks.onResumeGame) mCallbacks.onResumeGame();
            return true;
        case MenuScreenId::OptionsCategory:
            openScreen(MenuScreenId::OptionsHub);
            return true;
        case MenuScreenId::OptionsHub:
            openScreen(mReturnScreen);
            return true;
        case MenuScreenId::DirectConnect:
        case MenuScreenId::AddServer:
            openScreen(MenuScreenId::Servers);
            return true;
        case MenuScreenId::Worlds:
            if (mWorldDeleteConfirm.has_value()) {
                mWorldDeleteConfirm.reset(); // Java ConfirmScreen: Esc answers "no"
                return true;
            }
            openScreen(mReturnScreen);
            return true;
        case MenuScreenId::Servers:
            if (mServerDeleteConfirm.has_value()) {
                mServerDeleteConfirm.reset();
                return true;
            }
            openScreen(mReturnScreen);
            return true;
        case MenuScreenId::Disconnect:
            // Same as its only button ("Back to Server List"): Java's DisconnectedScreen returns to its parent.
            if (mCallbacks.onRefreshServers) mCallbacks.onRefreshServers();
            openScreen(MenuScreenId::Servers);
            return true;
        case MenuScreenId::CreateWorld:
            openScreen(MenuScreenId::Worlds);
            return true;
        case MenuScreenId::FlatCustomize:
            // Java CreateFlatWorldScreen#onClose: back to Create New World without applying (Cancel).
            mScreen       = MenuScreenId::CreateWorld;
            mFocusedField = 0;
            return true;
        case MenuScreenId::FlatPresets:
            mScreen       = MenuScreenId::FlatCustomize;
            mFocusedField = 0;
            return true;
        case MenuScreenId::ResourcePacks:
            closeResourcePacks();
            return true;
        case MenuScreenId::DataPacks:
            closeDataPacks();
            return true;
        case MenuScreenId::GameRules:
            closeGameRules(false); // Java EditGameRulesScreen#onClose: leave without applying
            return true;
        case MenuScreenId::Death:
            // Java: DeathScreen ignores Esc; its TitleConfirmScreen answers "no" (= respawn) once the 20-tick
            // delay is over (ConfirmScreen#keyPressed).
            if (mDeathConfirm && nowSec - mDeathConfirmOpenedSec >= 1.0) {
                mDeathConfirm = false;
                if (mCallbacks.onRespawn) mCallbacks.onRespawn();
            }
            return true;
        default:
            return true;
        }
    }

    if (mFocusedField != 0) {
        std::string*   target = focusedText();
        TextEditState* edit   = focusedEdit();
        if (target && edit) {
            // Java 26.3 EditBox#keyPressed. Positions are UTF-8 code point boundaries ("新規ワールド").
            switch (vkCode) {
            case kVkBack: textedit::backspace(*target, *edit, ctrlDown); return true;
            case kVkDelete: textedit::deleteForward(*target, *edit, ctrlDown); return true;
            case kVkHome: textedit::moveTo(*target, *edit, 0, shiftDown); return true;
            case kVkEnd: textedit::moveTo(*target, *edit, target->size(), shiftDown); return true;
            case kVkLeft:
                if (!shiftDown && !ctrlDown && edit->hasSelection()) {
                    textedit::moveTo(*target, *edit, edit->selStart(), false);
                } else {
                    textedit::moveTo(
                        *target,
                        *edit,
                        ctrlDown ? textedit::prevWord(*target, edit->cursor) : textedit::prevBoundary(*target, edit->cursor),
                        shiftDown
                    );
                }
                return true;
            case kVkRight:
                if (!shiftDown && !ctrlDown && edit->hasSelection()) {
                    textedit::moveTo(*target, *edit, edit->selEnd(), false);
                } else {
                    textedit::moveTo(
                        *target,
                        *edit,
                        ctrlDown ? textedit::nextWord(*target, edit->cursor) : textedit::nextBoundary(*target, edit->cursor),
                        shiftDown
                    );
                }
                return true;
            default: break;
            }
            if (ctrlDown) {
                if (vkCode == 'A') {
                    textedit::selectAll(*target, *edit);
                    return true;
                }
                if ((vkCode == 'C' || vkCode == 'X') && edit->hasSelection()) {
                    if (mCallbacks.setClipboard) mCallbacks.setClipboard(textedit::selectedText(*target, *edit));
                    if (vkCode == 'X') textedit::deleteSelection(*target, *edit);
                    return true;
                }
                if (vkCode == 'V') {
                    if (mCallbacks.getClipboard) {
                        textedit::insert(*target, *edit, mCallbacks.getClipboard(), focusedMaxCodepoints());
                    }
                    return true;
                }
            }
            if (vkCode == kVkTab && mScreen == MenuScreenId::AddServer) {
                mFocusedField = (mFocusedField == 2) ? 3 : 2;
                return true;
            }
            if (vkCode == kVkReturn) {
                // Java: Enter activates Done / Join Server, which stays disabled while the address is invalid.
                if (mScreen == MenuScreenId::DirectConnect || mScreen == MenuScreenId::AddServer) {
                    submitServerForm(mScreen == MenuScreenId::DirectConnect);
                    return true;
                }
            }
        }
    }

    return true;
}
std::string* MenuRouter::focusedText() noexcept {
    switch (mFocusedField) {
    case 1: return &mWorldSearch;
    case 2: return &mFormName;
    case 3: return &mFormAddress;
    case 4: return &mNewWorld.name;
    case 5: return &mNewWorld.seed;
    case 6: return &mPresetText;
    case 7: return &mPackSearch;
    default:
        if (mFocusedField >= kRuleFieldBase && mScreen == MenuScreenId::GameRules) {
            auto const idx = static_cast<size_t>(mFocusedField - kRuleFieldBase);
            if (idx < mRuleText.size()) return &mRuleText[idx];
        }
        return nullptr;
    }
}

TextEditState* MenuRouter::focusedEdit() noexcept {
    std::string* target = focusedText();
    if (!target) return nullptr;
    if (mEditField != mFocusedField) {
        // Java EditBox#setFocused moves the cursor to the end without a selection.
        mEditField = mFocusedField;
        mEdit      = TextEditState{target->size(), target->size()};
    }
    textedit::clamp(*target, mEdit);
    return &mEdit;
}

size_t MenuRouter::focusedMaxCodepoints() const noexcept {
    // Java CreateWorldScreen name box: setMaxLength(32); PresetFlatWorldScreen share box: setMaxLength(1230).
    // The others keep JavaUI's earlier 120 limit.
    if (mFocusedField == 4) return 32;
    if (mFocusedField == 6) return 1230;
    return 120;
}

bool MenuRouter::onCharInput(char ch) {
    if (!isOpen() || mFocusedField == 0) return false;
    if (static_cast<unsigned char>(ch) < 0x20 || ch == 0x7F) return false;
    std::string*   target = focusedText();
    TextEditState* edit   = focusedEdit();
    if (!target || !edit) return true;
    textedit::insert(*target, *edit, std::string_view(&ch, 1), focusedMaxCodepoints());
    return true;
}

bool MenuRouter::onTextInput(std::string_view utf8) {
    if (!isOpen() || mFocusedField == 0) return false;
    std::string*   target = focusedText();
    TextEditState* edit   = focusedEdit();
    if (!target || !edit) return true;
    std::string clean;
    clean.reserve(utf8.size());
    for (char const ch : utf8) {
        auto const c = static_cast<unsigned char>(ch);
        if (c >= 0x20 && c != 0x7F) clean.push_back(ch);
    }
    if (!clean.empty()) textedit::insert(*target, *edit, clean, focusedMaxCodepoints());
    return true;
}

} // namespace javaui::ui
