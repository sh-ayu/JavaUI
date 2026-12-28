#include "MenuController.hpp"

#include "Clock.hpp"
#include "GameIcons.hpp"
#include "GameObjects.hpp"
#include "Log.hpp"
#include "Target.hpp"
#include "Uri.hpp"
#include "core/DisconnectInfo.h"
#include "core/Lang.h"
#include "ui/JavaWidgets.h"
#include "ui/TabListRenderer.h"

#include <pl/Input.hpp>

#include <algorithm>
#include <cmath>
#include <utility>

namespace javaui::android {
namespace {

constexpr double kViewTimeout   = 0.4;  // a Bedrock screen not drawn for this long was closed
constexpr double kLaunchTimeout = 20.0; // for Bedrock's own progress screen to appear after we asked for a world
constexpr double kJoinPortAge   = 120.0; // how long an answer about a server's port is used
constexpr double kJoinHidden    = 15.0;  // Bedrock's joining screen is covered for this long at most
constexpr double kCloseTimeout  = 1.5;  // for Bedrock's disconnect screen to close

// Android KeyEvent codes and the virtual keys MenuRouter understands.
constexpr int kKeyBack = 4, kKeyLeft = 21, kKeyRight = 22, kKeyEnter = 66, kKeyDel = 67, kKeyEscape = 111;
constexpr int kVkBack = 0x08, kVkReturn = 0x0D, kVkEscape = 0x1B, kVkLeft = 0x25, kVkRight = 0x27;

} // namespace

bool MenuController::init(JavaVM* vm, std::filesystem::path const& configDir, Profile const& profile) {
    if (!mBridge.init(vm)) {
        JAVAUI_LOG(ANDROID_LOG_ERROR, "the game's JNI entry points were not found");
        return false;
    }
    mVm = vm;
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

    mDeviceLanguage = mBridge.deviceLanguage();
    mGameData       = findGameData(profile);
    if (mGameData.empty()) JAVAUI_LOG(ANDROID_LOG_WARN, "no game data folder found; the world list will be empty");
    applyLanguage();
    if (parsed && mConfig.menu.autoImportServersTxt && !mGameData.empty()) {
        for (auto const& sv : parseExternalServersTxt(mGameData / "minecraftpe" / "external_servers.txt")) {
            bool const known = std::any_of(mConfig.servers.begin(), mConfig.servers.end(), [&](SavedServer const& s) {
                return s.host == sv.host && s.port == sv.port;
            });
            if (!known) mConfig.servers.push_back(sv);
        }
    }
    mContext.versionLabel = std::string("Minecraft ") + MinecraftVersion + " (JavaUI " + ModVersion + ")";
    try {
        std::ifstream maps("/proc/self/maps");
        auto          icons = loadGameIcons(packagesInMaps(maps), configDir.parent_path() / "cache");
        JAVAUI_LOG(ANDROID_LOG_INFO, "game icons: language %d, accessibility %d", !icons.language.empty(), !icons.accessibility.empty());
        mContext.languageIconPath      = std::move(icons.language);
        mContext.accessibilityIconPath = std::move(icons.accessibility);
    } catch (std::exception const& e) {
        JAVAUI_LOG(ANDROID_LOG_WARN, "game icons: %s", e.what());
    }
    mRouter               = std::make_unique<ui::MenuRouter>(mConfig, mPinger, makeCallbacks());
    mRouter->setTouchMode(true);
    mHud.init(mConfig, configDir);
    mWorker  = std::thread([this] { workLoop(); });
    mReady   = true;
    return true;
}

void MenuController::shutdown() {
    mReady = false;
    mTouchHold.clear();
    mChipUntil = 0.0;
    {
        std::lock_guard lock(mWorkMutex);
        mWorkStop = true;
    }
    mWorkWake.notify_all();
    if (mWorker.joinable()) mWorker.join();
    mPinger.cancel();
    mBridge.clear();
    mGuard.disarm();
    mHud.shutdown();
}

ui::MenuCallbacks MenuController::makeCallbacks() {
    // All of these run under mMutex, inside handleInput().
    ui::MenuCallbacks c;
    c.onPlayClick     = [this] { mBridge.post(ClickSound{}); };
    c.onQuitGame      = [this] {
        mQuitAt = now();
        mBridge.post(QuitGame{});
    };
    c.onConfigChanged = [this] { saveConfig(); };
    c.onRefreshWorlds = [this] { refreshWorlds(); };
    c.onRefreshServers = [this] { refreshServers(); };
    c.onResumeGame    = [this] {
        mRouter->setResumePending(false);
        mResume.begin(now());
        mActionFailed = false;
        mBridge.post(ClosePause{});
    };
    c.onLeaveWorld = [this] {
        beginLoading(ui::LoadingContextKind::Saving, now());
        if (mConfig.menu.replaceTitleScreen) mLeaveRoute.begin(now());
        mBridge.post(LeaveWorld{});
    };
    c.onLaunchWorld = [this](LocalWorldEntry const& w) {
        beginLoading(ui::LoadingContextKind::World, now());
        mContext.loadingSeed = static_cast<std::uint32_t>(abi::hash(w.levelId));
        mBridge.post(LaunchWorld{w.levelId});
    };
    c.onConnectServer = [this](SavedServer const& s) {
        if (!connectServerQuery(s.host, s.port)) return; // stays on the form / list
        beginLoading(ui::LoadingContextKind::Server, now());
        joinServer(s);
    };
    c.onCancelJoin = [this] { cancelJoin(now(), true); };
    // The router has already switched itself to bypass when these are called.
    c.onOpenVanillaUi          = [this] {
        mTemporaryBypass = false;
        mLeaveRoute.cancel(); // from here on the player opens the world list
    };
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

void MenuController::beginLoading(ui::LoadingContextKind kind, double t) {
    mContext.loadingKind      = kind;
    mContext.loadingPreparing = kind == ui::LoadingContextKind::World; // until Bedrock's progress screen appears
    mContext.loadingCancelled = false;
    mContext.loadingProgress  = 0.0f;
    mLoadingSince             = t;
    mJoinSent                 = false;
    mBedrockProgress          = false;
    mShownLogged              = false;
    mSavingEnd.begin();
    mJoinCancel.end();
    ++mLoadingId;
    mBusyUntil                = t + kLaunchTimeout;
    mRouter->openScreen(ui::MenuScreenId::Loading);
}

// Bedrock leaves a server it is still joining the same way as a world: saving screen, title, its own world list.
void MenuController::cancelJoin(double t, bool pressBack) {
    if (!mJoinSent) { // Bedrock does not know about it yet
        mBusyUntil = 0.0;
        ++mLoadingId;
        mRouter->openScreen(ui::MenuScreenId::Servers);
        return;
    }
    beginLoading(ui::LoadingContextKind::Saving, t);
    mContext.loadingCancelled = true;
    mJoinCancel.begin(t);
    if (mConfig.menu.replaceTitleScreen) mLeaveRoute.begin(t);
    if (pressBack) mBridge.post(Back{});
}

// Bedrock's joining screen becomes visible, with its own Cancel.
void MenuController::giveUpCancel(char const* what) {
    JAVAUI_LOG(ANDROID_LOG_WARN, "the join was not cancelled: %s is still there", what);
    mJoinCancel.end();
    mLeaveRoute.cancel();
    mBusyUntil = 0.0;
    mRouter->openScreen(ui::MenuScreenId::Servers);
}

// A world, server or leave that was asked for in a Java menu is on its way. Anything started from Bedrock's own
// screens keeps Bedrock's loading screen.
bool MenuController::isLoading(double t) const {
    return mRouter->currentScreen() == ui::MenuScreenId::Loading && !mRouter->isVanillaBypass() && t < mBusyUntil;
}

// Until the player picks a language in Bedrock, "game_language" is empty and the game follows the device.
void MenuController::applyLanguage() {
    auto const code = readGameLanguage(mGameData);
    setUiLang(uiLangFromCode(code.empty() ? mDeviceLanguage : code));
}

// A screen that is closing must still be drawn by Bedrock: its closing waits for that (13T: without it the pause screen
// stayed until it was drawn again). Hidden, so that nothing of it shows.
void MenuController::hideRoot(void* view, bool hide, bool& hidden) {
    if (!hide && !hidden) return;
    if (void* const root = objects::rootControl(view)) state::setControlHidden(root, hide);
    hidden = hide;
}

// Bedrock opened (or came back to) one of the screens we replace.
void MenuController::enterMenu(ViewKind kind, double t, bool inWorld) {
    bool const fresh = kind != mMenuKind || !mMenuView.present(t, kViewTimeout);
    mMenuKind        = kind;
    mMenuView.mark(t);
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
        bool const left = mContext.loadingKind == ui::LoadingContextKind::Saving && kind == ViewKind::Title && !inWorld
                       && mJoinCancel.titleCounts(t) && mSavingEnd.onTitleView(t);
        if (left) JAVAUI_LOG(ANDROID_LOG_INFO, "saved; Bedrock's saving screen was over the title for %.2f s", mSavingEnd.overlap());
        // The world we were waiting for is running and has been paused.
        bool const arrived = kind == ViewKind::Pause && (mContext.loadingKind != ui::LoadingContextKind::Saving || mJoinCancel.active());
        if (left || arrived || failed || t > mBusyUntil) {
            bool const toServers = mJoinCancel.active() && kind == ViewKind::Title;
            mJoinCancel.end();
            mContext.loadingPreparing = false;
            mRouter->openScreen(toServers ? ui::MenuScreenId::Servers : base);
        }
        return;
    }
    if (mDisconnectLeft > 0.0) { // back from the disconnect screen, to where its button led
        mDisconnectLeft = 0.0;
        if (kind == ViewKind::Title && mRouter->isOpen()) return;
    }
    if (fresh || !mRouter->isOpen()) {
        mPlayersOpen              = false;
        mContext.loadingPreparing = false;
        mRouter->openScreen(base);
        applyLanguage();
    }
}

bool MenuController::beforeView(ViewKind kind, void* view, void* context) {
    if (!mReady || kind == ViewKind::Ignored) return false;
    double const t = now();
    if (kind == ViewKind::Other) {
        auto name = objects::screenName(view);
        name = name.substr(0, name.find(' '));
        name.remove_prefix(name.rfind('.') + 1);
        if (name == "modal_screen" || name.ends_with("_modal_screen") || name == "ip_safety_screen"
            || name == "online_safety_screen" || name == "user_confirm_dialog_screen") {
            std::lock_guard lock(mMutex);
            if (isLoading(t) && mContext.loadingKind == ui::LoadingContextKind::Server) {
                mBusyUntil = std::max(mBusyUntil, t + 5.0);
            }
        }
        mLastOther = t;
        return false;
    }
    if (kind == ViewKind::Hud) {
        {
            std::lock_guard lock(mMutex);
            mWasInWorld = true;
            // The world is on screen, so its loading screen is over ("Saving world" on the other hand starts here).
            if (isLoading(t) && mContext.loadingKind != ui::LoadingContextKind::Saving) {
                if (mContext.loadingKind == ui::LoadingContextKind::Server) mLeaveRoute.cancel();
                mRouter->closeOverlay();
            } else if (mJoinCancel.stillJoining(t)) {
                giveUpCancel("the world");
                mRouter->closeOverlay();
            }
        }
        mHud.beforeHud(view, context);
        return false;
    }

    std::lock_guard lock(mMutex);
    if (kind == ViewKind::Disconnect) return beforeDisconnect(view, context, t);
    if (kind == ViewKind::Progress) {
        if (isSavingScreen(objects::screenName(view))) {
            // Cancelled on Bedrock's own screen, for example with the button that declines its resource packs.
            if (isLoading(t) && mContext.loadingKind == ui::LoadingContextKind::Server) cancelJoin(t, false);
            mJoinCancel.onSavingView(t);
        } else if (mJoinCancel.stillJoining(t)) {
            giveUpCancel("Bedrock's joining screen");
        }
        bool const  ours = mConfig.menu.replaceLoadingScreen && isLoading(t);
        void* const root = objects::rootControl(view);
        if (ours) mSavingEnd.onSavingView(t);
        if (ours && !mBedrockProgress && root) {
            char const* why = nullptr;
            if (state::hasPopup(root)) why = "a dialog";
            else if (mProgressHider.hasNewPart(root)) why = "a new part";
            // Whatever a server waits for must be visible in the end, even when it was not recognised.
            else if (mContext.loadingKind == ui::LoadingContextKind::Server && t - mLoadingSince > kJoinHidden) why = "a long wait";
            if (why) {
                JAVAUI_LOG(ANDROID_LOG_INFO, "showing Bedrock's loading screen: %s", why);
                for (auto const& line : state::describeControls(root)) JAVAUI_LOG(ANDROID_LOG_INFO, "  %s", line.c_str());
                mBedrockProgress = true;
            }
        }
        // Only hidden: Bedrock's screen must keep running, it is what moves the start of the world along.
        mHideProgress = ours && !mBedrockProgress && root && mProgressHider.hide(root);
        if (!mHideProgress) {
            if (ours && !mBedrockProgress && !mShownLogged) {
                JAVAUI_LOG(ANDROID_LOG_WARN, "Bedrock's loading screen could not be hidden");
                mShownLogged = true;
            }
            if (root) mProgressHider.restore(root);
            mLastOther = t;
            if (ours) mBusyUntil = std::max(mBusyUntil, t + 5.0);
            // Bedrock opens its world list before its saving screen, so this must be ready before a cancel there.
            if (ours && mContext.loadingKind == ui::LoadingContextKind::Server && mConfig.menu.replaceTitleScreen) mLeaveRoute.begin(t);
        }
        return false;
    }
    // Bedrock draws its title below the disconnect screen; ours covers both.
    if (t - mLastDisconnect < 0.1 && !mKeepDisconnect) return true;

    Frame f;
    if (!readFrame(context, f)) return false;
    bool const inWorld = abi::vcall<void*>(f.client, abi::client::GetLocalPlayer) != nullptr;
    if (kind == ViewKind::Title ? !mConfig.menu.replaceTitleScreen : !mConfig.menu.replacePauseScreen) return false;
    mContext.inWorld       = inWorld;
    mContext.isLocalServer = mContext.loadingKind != ui::LoadingContextKind::Server;
    if (kind == ViewKind::Title && !inWorld) mWasInWorld = false;
    if (kind == ViewKind::Pause && mResume.active()) {
        auto const step = mResume.onPauseView(t, mActionFailed.load());
        hideRoot(view, step == ResumeWatch::Step::Hide, mHidePause);
        if (step == ResumeWatch::Step::Hide) {
            mMenuView.clear(); // the next pause starts on its first page
            return false;
        }
        if (step == ResumeWatch::Step::GiveUp) {
            JAVAUI_LOG(ANDROID_LOG_WARN, "the pause screen did not close; showing Bedrock's");
            mBridge.post(ReportScreens{});
            mActionFailed = false;
            mRouter->setVanillaBypass(true);
            mTemporaryBypass = true; // the next pause is Java's again
            mMenuKind        = kind;
            mMenuView.mark(t);
            mTouchHold.clear();
            mGesture.reset();
        }
    }
    enterMenu(kind, t, inWorld);
    if (mRouter->isVanillaBypass()) return false;

    if (!isCovered(t)) handleInput(f, t);
    if (mRouter->isVanillaBypass()) { // a button just opened a Bedrock screen: the next finger is Bedrock's
        mTouchHold.clear();
        mGesture.reset();
        return false;
    }
    if (!mRouter->isOpen()) return true; // Return to Game was pressed

    if (mFirstMenuDraw == 0.0) {
        JAVAUI_LOG(ANDROID_LOG_INFO, "first Java menu");
        mFirstMenuDraw = t;
        mGuard.arm();
    }
    bool const pauseMenu = mRouter->currentScreen() == ui::MenuScreenId::Pause;
    if (!pauseMenu) mPlayersOpen = false;
    if (!mPlayersOpen) drawMenu(f, t);
    if (pauseMenu && mConfig.tab.enabled) {
        mPlayersUntil = t + 1.0;
        drawPlayers(f, t);
    }
    ownTouches(t);
    return true;
}

// Java's level loading / connecting / saving screen over Bedrock's hidden progress panel.
void MenuController::drawLoading(void* context, double t) {
    Frame f;
    if (!readFrame(context, f)) return;
    mContext.inWorld          = false; // Cancel belongs to the joining screen
    mContext.loadingPreparing = false;
    mBusyUntil                = std::max(mBusyUntil, t + 5.0); // as long as Bedrock is still at it
    if (mContext.loadingKind == ui::LoadingContextKind::Saving) mLeaveRoute.stillSaving(t);
    // Bedrock does not say how far it is: the bar slows down towards the end and never claims to be done.
    mContext.loadingProgress = std::min(0.97f, 1.0f - std::exp(static_cast<float>(mLoadingSince - t) / 6.0f));
    if (!isCovered(t)) handleInput(f, t);
    if (!isLoading(t)) return; // cancelled
    drawMenu(f, t);
    ownTouches(t);
}

// Java's DisconnectedScreen, with the reason Bedrock's own screen has.
bool MenuController::beforeDisconnect(void* view, void* context, double t) {
    bool const fresh = t - mLastDisconnect > kViewTimeout;
    mLastDisconnect  = t;
    if (fresh) {
        mDisconnectLeft = 0.0;
        mJoinCancel.end();
        state::DisconnectTexts     texts;
        void const* const          controller = objects::disconnectController(view);
        std::optional<std::string> message;
        if (controller && state::readDisconnect(controller, texts) && !texts.accountLink) {
            message = objects::translate(texts.message.empty() ? texts.title : texts.message);
        }
        // Never show less than Bedrock would: without a readable reason its own screen stays.
        mKeepDisconnect = !mConfig.menu.replaceDisconnect || !message || message->empty();
        if (!mKeepDisconnect) {
            auto const text          = buildDisconnectText(mWasInWorld ? DisconnectStage::InGame : DisconnectStage::Connecting, {}, *message);
            mContext.disconnectTitle = text.title;
            mContext.disconnectBody  = text.body;
            mTemporaryBypass         = false;
            mRouter->setVanillaBypass(false);
            mRouter->openScreen(ui::MenuScreenId::Disconnect);
        }
        mWasInWorld = false;
    }
    if (!mKeepDisconnect && mDisconnectLeft > 0.0 && t - mDisconnectLeft > kCloseTimeout) {
        JAVAUI_LOG(ANDROID_LOG_WARN, "Bedrock's disconnect screen did not close; showing it");
        mKeepDisconnect = true;
    }
    hideRoot(view, !mKeepDisconnect && mDisconnectLeft > 0.0, mHideDisconnect);
    Frame f;
    if (mKeepDisconnect || !readFrame(context, f)) {
        mLastOther = t;
        return false;
    }
    if (!isCovered(t) && mDisconnectLeft == 0.0) {
        handleInput(f, t);
        if (mRouter->currentScreen() != ui::MenuScreenId::Disconnect) {
            mDisconnectLeft = t;
            mBridge.post(Back{}); // Back closes Bedrock's screen, which is still open below ours
        }
    }
    drawMenu(f, t);
    ownTouches(t);
    return !mHideDisconnect;
}

void MenuController::afterView(ViewKind kind, void* view, void* context) {
    if (!mReady) return;
    if (kind == ViewKind::Hud) mHud.afterHud(context);
    if (kind != ViewKind::Title && kind != ViewKind::Pause && kind != ViewKind::Progress) return;
    std::lock_guard lock(mMutex);
    if (kind == ViewKind::Progress) {
        if (mHideProgress) {
            // Restore while this view is still live. A different view may render next.
            mProgressHider.restore(objects::rootControl(view));
            drawLoading(context, now());
        }
        return;
    }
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
        if (!g.tap || onPlayersTap(g.x, g.y)) continue;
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
        } else if (k.vk == kVkEscape && mPlayersOpen) {
            mPlayersOpen = false;
        } else if (k.vk == kVkEscape && mRouter->currentScreen() == ui::MenuScreenId::Loading) {
            if (mJoinCancel.active()) continue; // on its way already
            if (mContext.loadingKind == ui::LoadingContextKind::Server) {
                cancelJoin(t, true);
                continue;
            }
            mBusyUntil = 0.0; // Back gives up waiting
            ++mLoadingId;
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

// Java shows the player list while Tab is held. With touch it is a button of the pause menu, and the list takes
// the menu's place until the next tap.
void MenuController::drawPlayers(Frame const& f, double t) {
    if (mPlayers.players.size() < 2) {
        mPlayersOpen   = false;
        mPlayersButton = {};
        return;
    }
    GameRenderer r(f.context, f.client, f.screen, f.scale, 0.0f);
    if (mPlayersOpen) {
        ui::renderJavaTabList(r, mPlayers, mConfig.tab, mConfig.uiStyle, f.scale.width, f.scale.height, t);
        return;
    }
    std::string const label = std::string(tr("javaui.menu.players")) + " (" + std::to_string(mPlayers.players.size()) + ")";
    float const       width = std::ceil(r.measureText(label, 1.0f)) + 16.0f;
    mPlayersButton          = ui::Rect::xywh(std::floor(f.scale.width - width) - 4.0f, 4.0f, width, 20.0f);
    ui::drawJavaButton(r, mConfig.uiStyle, mPlayersButton, label, false, true);
}

bool MenuController::onPlayersTap(float x, float y) {
    if (mRouter->currentScreen() != ui::MenuScreenId::Pause) return false;
    if (!mPlayersOpen && !mPlayersButton.contains(x, y)) return false;
    mPlayersOpen = !mPlayersOpen;
    mBridge.post(ClickSound{});
    return true;
}

bool MenuController::dropRoute(std::string const& route) noexcept {
    if (!mReady || !mLeaveRoute.shouldDrop(route, now())) return false;
    JAVAUI_LOG(ANDROID_LOG_INFO, "left the world: Bedrock's world list was not opened");
    return true;
}

void MenuController::update(void* client) {
    if (!mReady) return;
    double const t = now();
    mTouchHold.onUpdate();
    mMenuView.onUpdate();
    if (mGuard.armed() && t - mFirstMenuDraw > kGuardSeconds) mGuard.disarm();
    mHud.update();
    if (t < mPlayersUntil && t - mPlayersRead > 1.0) {
        mPlayersRead = t;
        auto            players = objects::players(client);
        std::lock_guard lock(mMutex);
        mPlayers.isRemoteServer = !mContext.isLocalServer;
        for (auto& p : players) {
            if (mContext.isLocalServer && p.isHost) p.pingMs = 0; // Bedrock does not tell pings; the host has none
        }
        mPlayers.players = std::move(players);
    }
    if (int const request = mKeyboardRequest.exchange(0); request > 0) pl::input::showKeyboard();
    else if (request < 0) pl::input::hideKeyboard();
    if (!mBridge.run(client)) mActionFailed = true;
}

bool MenuController::onTouch(int action, int pointerId, float x, float y) {
    if (!mReady) return false;
    double const t      = now();
    bool         active = mTouchHold.present(t, kTouchHold);
    if (!active && action == kActionDown && t - mTouchHold.last() < 3.0) {
        JAVAUI_LOG(ANDROID_LOG_INFO, "a touch went to the game, %.2f s after the last Java menu frame", t - mTouchHold.last());
    }
    if (!active && t < mChipUntil) active = x >= mChipPx[0] && x < mChipPx[2] && y >= mChipPx[1] && y < mChipPx[3];
    return mTouches.offer(action, pointerId, x, y, active);
}

bool MenuController::onKey(int keyCode, unsigned unicode, bool down) {
    if (!mReady || !mTouchHold.present(now(), kTouchHold)) return false;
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
    if (!mReady || !mEditing || !mTouchHold.present(now(), kTouchHold)) return false;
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

// Blocks. The controller is never destroyed, so the threads below may outlive a disabled mod.
JoinProbe MenuController::probe(SavedServer const& server) {
    if (!connectServerQuery(server.host, server.port)) return {std::nullopt, server.port}; // not a host name
    auto            result = probeServer(mVm, server.host, server.port);
    std::lock_guard lock(mJoinMutex);
    mJoinPorts[RakNetPinger::makeKey(server.host, server.port)] = {result.port, now()};
    return result;
}

// Servers without RakNet, for the list. It also makes joining them immediate.
void MenuController::probeServers(std::vector<SavedServer> servers) {
    if (servers.empty() || mProbing.exchange(true)) return;
    std::thread([this, list = std::move(servers)] {
        for (std::size_t i = 0; mReady && i < list.size();) {
            std::vector<std::thread> jobs;
            for (; i < list.size() && jobs.size() < 6; ++i) {
                jobs.emplace_back([this, &server = list[i]] {
                    if (auto const r = probe(server); r.status) mPinger.setBedrockStatus(server.host, server.port, *r.status);
                });
            }
            for (auto& job : jobs) job.join();
        }
        mProbing = false;
    }).detach();
}

// Under mMutex.
void MenuController::joinServer(SavedServer const& server) {
    {
        std::lock_guard lock(mJoinMutex);
        auto const      it = mJoinPorts.find(RakNetPinger::makeKey(server.host, server.port));
        if (it != mJoinPorts.end() && now() - it->second.asked < kJoinPortAge) {
            mJoinSent = true;
            mBridge.post(ConnectServer{server.host, it->second.port});
            return;
        }
    }
    std::thread([this, server, id = mLoadingId] {
        auto const      port = probe(server).port;
        std::lock_guard lock(mMutex);
        if (!mReady || id != mLoadingId) return; // cancelled, or something else was started
        mJoinSent = true;
        mBridge.post(ConnectServer{server.host, port});
    }).detach();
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
            if (ping) {
                mPinger.pingAllAsync(*ping);
                probeServers(std::move(*ping));
            }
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
