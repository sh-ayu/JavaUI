#include "MenuController.hpp"

#include "Log.hpp"
#include "Target.hpp"
#include "Uri.hpp"
#include "core/Lang.h"
#include "ui/JavaWidgets.h"

#include <pl/Input.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <utility>

namespace javaui::android {
namespace {

constexpr double kViewTimeout   = 0.4;  // a Bedrock screen not drawn for this long was closed
constexpr double kTouchHold     = 0.25; // touches stay ours this long after the last drawn menu frame
constexpr double kGuardSeconds  = 10.0;
constexpr double kLaunchTimeout = 20.0;

// Android KeyEvent codes and the virtual keys MenuRouter understands.
constexpr int kKeyBack = 4, kKeyLeft = 21, kKeyRight = 22, kKeyEnter = 66, kKeyDel = 67, kKeyEscape = 111;
constexpr int kVkBack = 0x08, kVkReturn = 0x0D, kVkEscape = 0x1B, kVkLeft = 0x25, kVkRight = 0x27;

double now() noexcept {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

} // namespace

bool MenuController::init(JavaVM* vm, std::filesystem::path const& configDir, Profile const& profile) {
    if (!mBridge.init(vm)) {
        JAVAUI_LOG(ANDROID_LOG_ERROR, "the game's JNI entry points were not found");
        return false;
    }
    std::error_code ec;
    std::filesystem::create_directories(configDir, ec);
    mConfigPath   = configDir / "config.json";
    bool parsed   = true;
    mConfig       = JavaUIConfig::loadFromFile(mConfigPath, &parsed);
    mConfig.uiStyle = UiStyle::Modern_1_20_5;
    if (!parsed) JAVAUI_LOG(ANDROID_LOG_WARN, "config.json is not valid JSON; defaults are used and the file is kept");
    if (!mConfig.enabled || !mConfig.menu.enabled) {
        JAVAUI_LOG(ANDROID_LOG_INFO, "menus are disabled in config.json");
        return false;
    }
    if (mGuard.begin(configDir / "menu-guard.txt")) {
        JAVAUI_LOG(ANDROID_LOG_WARN, "the last run ended while a Java menu was starting; Bedrock's menus are kept this time");
        return false;
    }

    mGameData = findGameData(profile);
    if (mGameData.empty()) JAVAUI_LOG(ANDROID_LOG_WARN, "no game data folder found; the world list will be empty");
    setUiLang(uiLangFromCode(readGameLanguage(mGameData)));
    if (parsed && mConfig.menu.autoImportServersTxt && !mGameData.empty()) {
        for (auto const& sv : parseExternalServersTxt(mGameData / "minecraftpe" / "external_servers.txt")) {
            bool const known = std::any_of(mConfig.servers.begin(), mConfig.servers.end(), [&](SavedServer const& s) {
                return s.host == sv.host && s.port == sv.port;
            });
            if (!known) mConfig.servers.push_back(sv);
        }
    }
    mContext.versionLabel = std::string("Minecraft ") + MinecraftVersion + " (JavaUI " + ModVersion + ")";
    mRouter               = std::make_unique<ui::MenuRouter>(mConfig, mPinger, makeCallbacks());
    mRouter->setTouchMode(true);
    mWorker  = std::thread([this] { workLoop(); });
    mReady   = true;
    return true;
}

void MenuController::shutdown() {
    mReady = false;
    mTouchUntil = 0.0;
    mChipUntil  = 0.0;
    {
        std::lock_guard lock(mWorkMutex);
        mWorkStop = true;
    }
    mWorkWake.notify_all();
    if (mWorker.joinable()) mWorker.join();
    mPinger.cancel();
    mBridge.clear();
    mGuard.disarm();
}

ui::MenuCallbacks MenuController::makeCallbacks() {
    // All of these run under mMutex, inside handleInput().
    ui::MenuCallbacks c;
    c.onPlayClick     = [this] { mBridge.post(ClickSound{}); };
    c.onQuitGame      = [this] { mBridge.post(QuitGame{}); };
    c.onConfigChanged = [this] { saveConfig(); };
    c.onRefreshWorlds = [this] { refreshWorlds(); };
    c.onRefreshServers = [this] { refreshServers(); };
    c.onResumeGame    = [this] {
        mRouter->setResumePending(false);
        mResumeUntil = now() + 0.6;
        mBridge.post(Resume{});
    };
    c.onLeaveWorld = [this] {
        mContext.loadingKind = ui::LoadingContextKind::Saving;
        mRouter->openScreen(ui::MenuScreenId::Loading);
        mBusyUntil = now() + kLaunchTimeout;
        mBridge.post(LeaveWorld{});
    };
    c.onLaunchWorld = [this](LocalWorldEntry const& w) {
        mContext.loadingKind      = ui::LoadingContextKind::World;
        mContext.loadingPreparing = true;
        mRouter->openScreen(ui::MenuScreenId::Loading);
        mBusyUntil = now() + kLaunchTimeout;
        mBridge.post(LaunchWorld{w.levelId});
    };
    c.onConnectServer = [this](SavedServer const& s) {
        if (!connectServerQuery(s.host, s.port)) return; // stays on the form / list
        mContext.loadingKind = ui::LoadingContextKind::Server;
        mRouter->openScreen(ui::MenuScreenId::Loading);
        mBusyUntil = now() + kLaunchTimeout;
        mBridge.post(ConnectServer{s.host, s.port});
    };
    // The router has already switched itself to bypass when these are called.
    c.onOpenVanillaUi          = [this] { mTemporaryBypass = false; };
    c.onOpenVanillaCreateWorld = [this] { bypassTo(OpenRoute{"/create-new-world"}, true); };
    c.onEditWorld              = [this](LocalWorldEntry const& w) { bypassTo(OpenRoute{editWorldRoute(w.levelId)}, true); };
    c.onOpenVanillaSettings    = [this](ui::VanillaSettingsPage page) {
        char const* route = page == ui::VanillaSettingsPage::Language      ? "/oreui-settings/language"
                             : page == ui::VanillaSettingsPage::Accessibility ? "/oreui-settings/accessibility"
                                                                              : "/settings/default";
        bypassTo(OpenRoute{route}, true);
    };
    // Left empty on purpose: onCreateWorld, onDeleteWorld, onApplySetting (the menus then lead to Bedrock's screens).
    return c;
}

void MenuController::bypassTo(GameAction action, bool temporary) {
    mTemporaryBypass = temporary;
    mBridge.post(std::move(action));
}

bool MenuController::readFrame(void* context, Frame& f) const {
    using namespace abi;
    f.context = context;
    f.client  = field<void*>(context, context::kClient);
    if (!f.client) return false;
    f.screen   = vcall<Area>(context, context::GetFullClippingRectangle);
    f.guiScale = vcall<float>(f.client, client::GetGuiScale);
    float const w = f.screen.x1 - f.screen.x0, h = f.screen.y1 - f.screen.y0;
    if (!(std::isfinite(w) && std::isfinite(h) && w >= 64.0f && h >= 64.0f && w <= 16384.0f && h <= 16384.0f)) return false;
    if (!(std::isfinite(f.guiScale) && f.guiScale >= 0.5f && f.guiScale <= 32.0f)) return false;
    f.scale = computeMenuScale(w, h, f.guiScale);
    return true;
}

// Bedrock opened (or came back to) one of the screens we replace.
void MenuController::enterMenu(ViewKind kind, double t, bool inWorld) {
    bool const fresh = kind != mMenuKind || t - mLastMenuView > kViewTimeout;
    mMenuKind        = kind;
    mLastMenuView    = t;
    auto const base  = kind == ViewKind::Pause ? ui::MenuScreenId::Pause : ui::MenuScreenId::Title;

    bool const failed = mActionFailed.exchange(false);
    if (mRouter->isVanillaBypass()) {
        // A trip into one Bedrock screen ends when that screen is closed again (or never opened).
        if (mTemporaryBypass && (fresh || failed)) {
            mTemporaryBypass = false;
            mRouter->setVanillaBypass(false);
            if (kind == ViewKind::Pause || !mRouter->restoreScreenAfterBypass()) mRouter->openScreen(base);
            refreshWorlds();
        }
        return;
    }
    bool const loading = mRouter->currentScreen() == ui::MenuScreenId::Loading;
    if (loading) {
        bool const left = mContext.loadingKind == ui::LoadingContextKind::Saving && kind == ViewKind::Title && !inWorld;
        // The world we were waiting for is running and has been paused.
        bool const arrived = mContext.loadingKind != ui::LoadingContextKind::Saving && kind == ViewKind::Pause;
        if (left || arrived || failed || t > mBusyUntil) {
            mContext.loadingPreparing = false;
            mRouter->openScreen(base);
        }
        return;
    }
    if (fresh || !mRouter->isOpen()) {
        mContext.loadingPreparing = false;
        mRouter->openScreen(base);
        setUiLang(uiLangFromCode(readGameLanguage(mGameData)));
    }
}

bool MenuController::beforeView(ViewKind kind, void* context) {
    if (!mReady) return false;
    if (kind == ViewKind::Other) {
        // Drawn after our menu: a Bedrock dialog is on top and must get the touches.
        mCoveredThisFrame = true;
        return false;
    }
    if (kind != ViewKind::Title && kind != ViewKind::Pause) return false;

    mCovered          = mCoveredThisFrame;
    mCoveredThisFrame = false;

    double const t = now();
    Frame        f;
    if (!readFrame(context, f)) return false;
    bool const inWorld = abi::vcall<void*>(f.client, abi::client::GetLocalPlayer) != nullptr;

    std::lock_guard lock(mMutex);
    if (kind == ViewKind::Title ? !mConfig.menu.replaceTitleScreen : !mConfig.menu.replacePauseScreen) return false;
    mContext.inWorld       = inWorld;
    mContext.isLocalServer = mContext.loadingKind != ui::LoadingContextKind::Server;
    if (kind == ViewKind::Pause && t < mResumeUntil) {
        mLastMenuView = -1.0e9; // the next pause starts on its first page
        return true;
    }
    enterMenu(kind, t, inWorld);
    if (mRouter->isVanillaBypass()) return false;

    if (!mCovered) handleInput(f, t);
    if (mRouter->isVanillaBypass()) { // a button just opened a Bedrock screen: the next finger is Bedrock's
        mTouchUntil = 0.0;
        mGesture.reset();
        return false;
    }
    if (!mRouter->isOpen()) return true;          // Return to Game was pressed

    if (mFirstMenuDraw == 0.0) {
        mGuard.arm();
        mFirstMenuDraw = t;
    } else if (mGuard.armed() && t - mFirstMenuDraw > kGuardSeconds) {
        mGuard.disarm();
    }
    drawMenu(f, t);
    mTouchUntil = mCovered ? 0.0 : t + kTouchHold;
    return true;
}

void MenuController::afterView(ViewKind kind, void* context) {
    if (!mReady || (kind != ViewKind::Title && kind != ViewKind::Pause)) return;
    std::lock_guard lock(mMutex);
    // Only on Bedrock's own title / pause screen that the player chose to see.
    if (!mRouter->isVanillaBypass() || mMenuKind != kind) return;
    Frame f;
    if (!readFrame(context, f)) return;
    mTouches.drain(mSamples);
    for (auto const& s : mSamples) {
        bool const onChip = s.x >= mChipPx[0] && s.x < mChipPx[2] && s.y >= mChipPx[1] && s.y < mChipPx[3];
        if (s.action != TouchAction::Up || !onChip) continue;
        mTemporaryBypass = false;
        mRouter->setVanillaBypass(false);
        mRouter->openScreen(kind == ViewKind::Pause ? ui::MenuScreenId::Pause : ui::MenuScreenId::Title);
        mChipUntil = 0.0;
        return;
    }
    drawReturnChip(f);
}

void MenuController::drawReturnChip(Frame const& f) {
    GameRenderer r(f.context, f.client, f.screen, f.scale, 0.0f);
    if (!r.hasFont()) return;
    float const width = std::max(60.0f, std::ceil(r.measureText(tr("javaui.menu.java_ui"), 1.0f)) + 16.0f);
    // Bottom centre: Bedrock keeps its own controls at the sides and top there.
    mChip = ui::Rect::xywh(std::floor((f.scale.width - width) * 0.5f), f.scale.height - 24.0f, width, 20.0f);
    ui::drawJavaButton(r, mConfig.uiStyle, mChip, tr("javaui.menu.java_ui"), false, true);
    float const px = f.scale.factor * f.guiScale;
    mChipPx[0]     = mChip.x0 * px;
    mChipPx[1]     = mChip.y0 * px;
    mChipPx[2]     = mChip.x1 * px;
    mChipPx[3]     = mChip.y1 * px;
    mChipUntil     = now() + kTouchHold;
}

void MenuController::handleInput(Frame const& f, double t) {
    float const px    = f.scale.factor * f.guiScale; // window pixels per menu unit
    mTouches.drain(mSamples);
    for (auto const& s : mSamples) {
        float const x = s.x / px, y = s.y / px - mOffsetY;
        auto const  g = mGesture.feed(s.action, x, y);
        if (g.scroll != 0.0f) mRouter->onMouseWheel(-g.scroll / 24.0f); // the router moves 24 units per notch
        if (!g.tap) continue;
        mRouter->onMouseDown(g.x, g.y, 0, t, mContext);
        mRouter->onMouseUp(g.x, g.y, 0);
        // The keyboard follows every tap on a text box, even one that already has the focus.
        bool const editing    = mRouter->focusedFieldRect().has_value();
        bool const wasEditing = mEditing.exchange(editing);
        if (editing) mKeyboardRequest = 1;
        else if (wasEditing) mKeyboardRequest = -1;
        if (!mRouter->isOpen() || mRouter->isVanillaBypass()) return;
    }

    std::vector<KeyInput> keys;
    {
        std::lock_guard lock(mKeyMutex);
        keys.swap(mKeys);
    }
    for (auto const& k : keys) {
        if (!k.text.empty()) {
            mRouter->onTextInput(k.text);
        } else if (k.vk == kVkEscape && mRouter->currentScreen() == ui::MenuScreenId::Loading) {
            mBusyUntil = 0.0; // Back gives up waiting
        } else {
            mRouter->onKeyDown(k.vk, false, t, mContext);
        }
        if (!mRouter->isOpen() || mRouter->isVanillaBypass()) return;
    }
}

void MenuController::drawMenu(Frame const& f, double t) {
    // The soft keyboard covers the lower part in landscape: bring the focused box to the upper quarter.
    auto const  field  = mRouter->focusedFieldRect();
    float const target = field ? std::fmin(0.0f, f.scale.height * 0.25f - field->y1) : 0.0f;
    if (!field && mEditing.exchange(false)) mKeyboardRequest = -1;
    mOffsetY = std::floor(target);

    ui::PointerInput const pointer = mGesture.pressed() ? ui::PointerInput{mGesture.x(), mGesture.y()} : ui::PointerInput{};
    GameRenderer           r(f.context, f.client, f.screen, f.scale, mOffsetY);
    mRouter->render(r, f.scale.width, f.scale.height, pointer, mContext, t);
}

void MenuController::update(void* client) {
    if (!mReady) return;
    if (int const request = mKeyboardRequest.exchange(0); request > 0) pl::input::showKeyboard();
    else if (request < 0) pl::input::hideKeyboard();
    if (!mBridge.run(client)) mActionFailed = true;
}

bool MenuController::onTouch(int action, int pointerId, float x, float y) {
    if (!mReady) return false;
    double const t      = now();
    bool         active = t < mTouchUntil;
    if (!active && t < mChipUntil) active = x >= mChipPx[0] && x < mChipPx[2] && y >= mChipPx[1] && y < mChipPx[3];
    return mTouches.offer(action, pointerId, x, y, active);
}

bool MenuController::onKey(int keyCode, unsigned unicode, bool down) {
    if (!mReady || now() >= mTouchUntil) return false;
    KeyInput k;
    switch (keyCode) {
    case kKeyBack:
    case kKeyEscape: k.vk = kVkEscape; break;
    case kKeyDel: k.vk = kVkBack; break;
    case kKeyEnter: k.vk = kVkReturn; break;
    case kKeyLeft: k.vk = kVkLeft; break;
    case kKeyRight: k.vk = kVkRight; break;
    default:
        if (!mEditing || unicode < 0x20 || unicode >= 0x7F) return false; // volume keys etc. stay with the system
        k.text.push_back(static_cast<char>(unicode));
    }
    if (down) {
        std::lock_guard lock(mKeyMutex);
        if (mKeys.size() < 64) mKeys.push_back(std::move(k));
    }
    return true;
}

bool MenuController::onText(std::string const& text) {
    if (!mReady || !mEditing || now() >= mTouchUntil) return false;
    std::lock_guard lock(mKeyMutex);
    if (mKeys.size() < 64) mKeys.push_back({0, text});
    return true;
}

void MenuController::saveConfig() {
    // Rare (a server was added, edited or removed) and small.
    if (!mConfig.saveToFile(mConfigPath)) JAVAUI_LOG(ANDROID_LOG_WARN, "config.json could not be saved");
}

void MenuController::refreshWorlds() {
    {
        std::lock_guard lock(mWorkMutex);
        mScanWanted = true;
    }
    mWorkWake.notify_one();
}

void MenuController::refreshServers() {
    {
        std::lock_guard lock(mWorkMutex);
        mPingWanted = mConfig.servers;
    }
    mWorkWake.notify_one();
}

void MenuController::workLoop() {
    for (;;) {
        bool                                    scan = false;
        std::optional<std::vector<SavedServer>> ping;
        {
            std::unique_lock lock(mWorkMutex);
            mWorkWake.wait(lock, [this] { return mWorkStop || mScanWanted || mPingWanted; });
            if (mWorkStop) return;
            scan = std::exchange(mScanWanted, false);
            ping.swap(mPingWanted);
        }
        try {
            if (ping) mPinger.pingAllAsync(*ping);
            if (scan && !mGameData.empty()) {
                auto            worlds = WorldScanner::scanDirectory(mGameData / "minecraftWorlds");
                std::lock_guard lock(mMutex);
                mRouter->setWorlds(std::move(worlds));
            }
        } catch (std::exception const& e) {
            JAVAUI_LOG(ANDROID_LOG_WARN, "background refresh: %s", e.what());
        }
    }
}

} // namespace javaui::android
