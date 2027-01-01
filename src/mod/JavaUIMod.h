#pragma once

#include "core/DisconnectInfo.h"
#include "core/JavaUIConfig.h"
#include "core/RakNetPinger.h"
#include "core/TransitionCover.h"
#include "mod/HudCollector.h"
#include "ui/MenuRouter.h"

#include <array>
#include <atomic>
#include <condition_variable>
#include <thread>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <ll/api/event/ListenerBase.h>

class ClientInstance;
class HudScreenController;
class UIControl;
class MinecraftUIRenderContext;

namespace ll::mod {
class NativeMod;
}

namespace javaui::mod {

class JavaUIMod {
public:
    static JavaUIMod& instance() noexcept;

    bool useEmbeddedPpo() const { return mConfig.enabled && mConfig.embeddedPpo; }
    bool load(ll::mod::NativeMod& self) noexcept;
    bool enable(ll::mod::NativeMod& self) noexcept;
    bool disable(ll::mod::NativeMod& self) noexcept;

    bool renderContainerTooltip(MinecraftUIRenderContext& ctx, UIControl& owner) noexcept;

    // Hook callbacks
    void onClientUpdate(ClientInstance& client) noexcept;
    bool onGrabMouse(ClientInstance& client) noexcept;
    void onHudControllerOpen(HudScreenController* ctrl) noexcept;
    // Network thread: a DisconnectPacket from the server was read (reason code + raw message).
    void onDisconnectPacket(int reasonCode, std::string message) noexcept;
    // True while leaving a world: OreUI scenes (Bedrock's post-exit Play screen) are not drawn. Render thread.
    bool shouldHideOreUIScene() noexcept;
    // Death state sampled on the client thread (tickDeathScreen); safe to read from render threads.
    bool isPlayerDeadCached() const noexcept { return mPlayerDead.load(std::memory_order_acquire); }
    // OreUI::Router hooks (client thread). True = do not let Bedrock open / go back (origin is not called).
    bool shouldBlockRoutePush(std::string_view route) noexcept;
    bool shouldSkipRouterGoBack(std::string const& currentPath) noexcept;
    // OreUI::Router::_onChange (client thread): the router's current route path ("" = none).
    void onRouteChanged(std::string path) noexcept;
    // Bedrock's progress screen (world loading / saving) is still the router's current route. It keeps
    // drawing while its scene is already exiting, so the scene stack alone misses it. Any thread.
    bool isProgressRouteCurrent() const noexcept;
    // Appends one line to mods/JavaUI/javaui-trace.log and flushes it at once (survives a hang).
    void traceLine(std::string_view text) noexcept;

    void enterHook() noexcept { mInFlight.fetch_add(1, std::memory_order_acq_rel); }
    void leaveHook() noexcept { mInFlight.fetch_sub(1, std::memory_order_acq_rel); }

    // Dynamic JSON-UI HUD visibility query helpers (thread-safe)
    bool shouldShowVanillaStatus() const noexcept;
    bool shouldShowVanillaXp() const noexcept;
    bool shouldShowVanillaEffects() const noexcept;
    bool shouldShowVanillaBossbar() const noexcept;
    bool shouldShowVanillaScoreboard() const noexcept;

private:
    enum class PendingActionKind {
        LaunchWorld,
        ConnectServer,
        ResumeGame,
        PauseGame,
        LeaveWorld,
        QuitGame,
        OpenVanillaUi,
        OpenVanillaCreateWorld,
        OpenVanillaSettings,
        OpenVanillaEditWorld, // world.levelId: Bedrock's "/edit-world/<id>" screen
        DeleteWorld,          // world.levelId: ILevelListCache::deleteLevel
        RefreshWorlds,
        RefreshServers,
        ReadSettings,
        ApplySetting,
        SaveConfig,
        ClearInputSuspend,
        PlayClick,
        Respawn,
        CreateWorld,
        RequestPacks,   // resource pack screen opened: list the packs (PackBridge::collect)
        SavePriority, OpenPriorityFolder,
        ApplyPacks,     // its Done / Esc with a changed list: PackBridge::apply(packs)
        OpenPackFolder, // its "Open Pack Folder"
        RequestGameRules,   // Edit Game Rules opened: Bedrock's default rules (GameRuleBridge::readDefaults)
        RequestDataPacks,   // Data Packs opened: the behavior packs (PackBridge::collectBehavior)
        OpenDataPackFolder, // its "Open Pack Folder": behavior_packs
        CancelJoin,         // Java ConnectScreen "Cancel": ClientInstance::onCancelJoinGame
    };

    struct PendingAction {
        PendingActionKind kind{};
        LocalWorldEntry   world;
        SavedServer       server;
        GameSettingItem   setting;
        NewWorldOptions   newWorld;
        ui::VanillaSettingsPage settingsPage = ui::VanillaSettingsPage::Default; // OpenVanillaSettings
        std::vector<PackInfo> packs;
        PriorityProfiles profiles;
        bool openPauseMenu = false; // OpenVanillaUi from the in-game menu: Bedrock's pause menu is not open yet
        bool waited = false; // a start that already waited for a teardown: do it now or refuse it
    };

    struct PendingReconnect {
        SavedServer target;
        double      requestedAtSec{0.0};
    };

    // Tracks the hand-off from our own "Play Multiplayer" click to Bedrock's join state machine.
    // Cleared when the join succeeds (ClientJoinLevelEvent), fails (exit event before reaching the
    // world), exceeds kServerJoinLaunchGraceSec, or start_screen stays up past the mid-join hold.
    struct ServerJoinAttempt {
        std::string serverName;
        double      startedAtSec{0.0};
        double      lastJoinScreenSec{0.0}; // last frame the joining progress screen was visible
        double      lastDialogSec{-1.0e9};  // last frame Bedrock asked something on a screen of its own
        double      lastNativeInputSec{-1.0e9};
    };

    void clearServerJoinAttemptLocked() noexcept;
    void armLaunchTransitionForMidJoinLocked(double nowSec) noexcept;

    void enqueueAction(PendingAction act);
    void processPendingActions(ClientInstance& client) noexcept;
    void tickPackRestore(ClientInstance& client, double nowSec) noexcept;
    void finishFailedJoin(ClientInstance& client) noexcept;
    void tickCancelJoinFallback(ClientInstance& client, double nowSec) noexcept;
    std::filesystem::path globalPacksPath() const;
    std::filesystem::path savedPacksPath() const;
    void syncRouterState(
        ClientInstance&      client,
        ui::LiveMenuContext& outCtx,
        double               nowSec,
        std::string_view     fallbackView = {}
    ) noexcept;
    void tickResumeMachine(ClientInstance& client, double nowSec) noexcept;
    void tickExitReturnToTitle(ClientInstance& client, double nowSec) noexcept;
    void tickLocalLaunch(ClientInstance& client, double nowSec) noexcept;
    void tickDeathScreen(ClientInstance& client, double nowSec) noexcept;
    // While leaving a world: skip Bedrock's 2s fade-in of the title panorama (Java shows it at once).
    void tickPanoramaFade(ClientInstance& client, double nowSec) noexcept;
    void beginLocalWorldLaunchLocked(std::string const& name, double nowSec) noexcept;
    void createWorld(ClientInstance& client, NewWorldOptions const& opts, double nowSec) noexcept;
    void tickReconnectMachine(ClientInstance& client, double nowSec) noexcept;
    bool renderMenuPass(
        ClientInstance&            client,
        MinecraftUIRenderContext&  uictx,
        ui::LiveMenuContext const& ctx,
        double                     nowSec
    ) noexcept;
    void importExternalServersIfNeeded();
    void refreshWorldsAsync();
    void refreshServersAsync();
    bool isMenuTakeoverActiveLocked() const noexcept;
    void clearInputSuspend(ClientInstance& client) noexcept;
    void resetLoadingStateLocked(ui::LoadingContextKind kind, double nowSec) noexcept;
    void syncBedrockServerLocator(ClientInstance& client, bool serversOpen, double nowSec) noexcept;
    void releaseBedrockServerLocator(ClientInstance* client) noexcept;
    void logScreenTransitionIfChangedLocked(ui::MenuScreenId screen, std::string const& effectiveScreen) noexcept;
    // Diagnostics for the post-exit window: which views reached the UI render events and what we did.
    void noteExitViewLocked(std::string_view view, std::string_view effective, int before, int cancelled, int after) noexcept;
    void flushExitViewStatsLocked(char const* reason) noexcept;
    bool keepingJoinResultLocked() const noexcept;
    // An unreachable server: Bedrock tears the join down without an exit event or a disconnect packet.
    void failJoinWithoutEventLocked(double nowSec) noexcept;
    // Bedrock still has work to do for an ended join: starting another one now would collide with it.
    bool joinTeardownBusy(ClientInstance& client, double nowSec) noexcept;
    void tickDeferredStart(ClientInstance& client, double nowSec) noexcept;
    // JavaUI's size on screen follows only its own GUI scale setting, not Bedrock's.
    float drawScale(ClientInstance& client, int percent, float width, float height) noexcept;
    std::atomic<float> mLoggedDrawScale{0.0f};
    void openPostExitCoverLocked(ui::LiveMenuContext& ctx, double nowSec) noexcept;

    struct HttpProbeGuard;

    ll::mod::NativeMod*               mMod{nullptr};
    std::filesystem::path             mConfigPath;
    std::filesystem::path             mGameDataRoot;
    // Global resource packs dropped by Bedrock at startup (PackBridge::restoreDropped), client thread only.
    std::atomic<bool>                 mPackRestoreSettled{false};
    double                            mPackRestoreFirstTry{-1.0};
    double                            mPackRestoreNextTry{0.0};
    bool                              mDeferredGlobalStack{false}; // client thread only
    bool                              mTitleRecompose{false};      // client thread only: packs changed at the title

    std::atomic<bool>                 mShutdown{false};
    bool mClientUpdateInstalled{false};
    bool mGrabMouseInstalled{false};
    bool mHudTickInstalled{false};
    std::atomic<int>                  mInFlight{0};
    std::atomic<bool>                 mMercuryDetected{false};
    std::atomic<bool>                 mOverlayOpen{false};
    std::atomic<bool>                 mInputSuspended{false};
    std::atomic<bool>                 mInGamePauseRequested{false};
    std::atomic<bool>                 mLastHudActive{false};
    std::atomic<bool>                 mLastInGame{false};
    std::atomic<bool>                 mTabHeld{false};
    std::atomic<bool>                 mTabToggled{false};
    std::atomic<uintptr_t>            mCachedHwnd{0};
    std::atomic<double>               mLastBeforeRenderSec{0.0};
    std::atomic<float>                mLastScreenW{0.0f};
    std::atomic<float>                mLastScreenH{0.0f};
    std::atomic<float>                mLastClientW{0.0f};
    std::atomic<float>                mLastClientH{0.0f};
    std::atomic<HudScreenController*> mLastBoundHudCtrl{nullptr};

    mutable std::mutex                mMutex;
    mutable std::mutex                mActionMutex;
    JavaUIConfig                      mConfig;
    UiStyle mStoredStyle = UiStyle::Modern_1_20_5;
    RakNetPinger                      mPinger;
    std::unique_ptr<ui::MenuRouter>   mRouter;
    HudCollector                      mHudCollector;
    std::vector<PendingAction>        mPendingActions;
    std::string                       mLastSessionName;
    ui::PointerInput                  mLastPointer{-1.0f, -1.0f};
    bool                              mEscHeld{false};
    bool                              mSwallowNextEscUp{false};
    double                            mLastEscDownSec{0.0};
    std::array<bool, 8>               mVanillaHeldMouseButtons{};
    std::array<bool, 8>               mConsumedMouseButtons{};
    bool                              mTemporaryVanillaReturn{false};
    bool                              mSawNonStartSinceTempBypass{false};
    bool                              mSawPauseSinceTempBypass{false};
    double                            mOpenPauseMenuAtSec{0.0}; // client update only
    // Bedrock's settings opened from JavaUI: 1 opened, 2 their route is current, 3 left again.
    std::atomic<int>                  mSettingsHandoff{0};
    bool                              mResumePending{false};
    double                            mResumeRequestedAtSec{0.0};
    double                            mResumeLastPopSec{0.0};
    int                               mResumePopRetries{0};
    double                            mExitTransitionUntilSec{0.0};
    double                            mReturnToTitleAfterExitUntilSec{0.0};
    double                            mExitLastPopSec{0.0};
    int                               mExitPopRetries{0};
    bool                              mObservedPostExitPlayView{false};
    ui::LoadingContextKind            mLoadingKind{ui::LoadingContextKind::World};
    bool                              mLoadingSawProgress{false}; // Bedrock's progress screen seen in this load (mMutex)
    double                            mLoadingStartSec{0.0};
    uint32_t                          mLoadingSeed{1u};
    uint32_t                          mLoadingSeedCounter{1u};
    float                             mLoadingMaxProgress{-1.0f};
    float                             mLoadingDisplayProgress{-1.0f};
    std::string                       mLoadingTitle;
    std::string                       mLoadingMessage;
    std::shared_ptr<std::atomic<bool>> mAliveToken;
    std::unique_ptr<HttpProbeGuard>   mHttpProbeGuard;
    bool                              mServerDiscoveryActive{false};
    bool                              mServersNeedProbe{false};
    double                            mLastBedrockServerSyncSec{0.0};
    double                            mLastBedrockDirtyKickSec{0.0};
    std::string                       mLastLoggedServerSync;
    std::optional<PendingReconnect>   mPendingReconnect;
    std::optional<ServerJoinAttempt>  mServerJoinAttempt;
    ui::MenuScreenId                  mLastLoggedScreen{ui::MenuScreenId::None};
    std::string                       mLastLoggedEffective;
    std::atomic<bool>                 mLastServerJoinFailed{false};

    // Java DisconnectedScreen state (all under mMutex). mPendingDisconnect waits for Bedrock to leave its own
    // post-failure Play screen; mDisconnectText is what the Disconnect screen shows.
    std::optional<DisconnectText>     mPendingDisconnect;
    DisconnectText                    mDisconnectText;
    bool                              mSessionReachedWorld{false}; // clean HUD seen since the last connect
    bool                              mSessionRemote{false};       // current/last world is a remote server
    double                            mLastJoinScreenSeenSec{-1.0e9};
    // Only a detected dialog yields back to Java on dismissal. Unknown UI and timeout keep native controls.
    bool                              mBedrockProgress{false};
    bool                              mJoinPopupOpen{false};
    double                            mJoinCoveredSinceSec{-1.0}; // the Java connecting screen covers it since then
    // A join that was cancelled or has failed goes on in Bedrock and reports its own error seconds later.
    std::atomic<double>               mLateJoinErrorUntilSec{0.0};
    std::atomic<double>               mLateWaitUntilSec{0.0};     // it is still to be expected until then
    std::optional<PendingAction>      mDeferredStart;             // world / server chosen while a join is torn down
    double                            mDeferredStartSinceSec{0.0};
    double                            mProgressViewDrawnSec{-1.0e9}; // the Java menu was drawn on Bedrock's progress view
    std::atomic<double>               mLateTeardownUntilSec{0.0}; // that error was ignored; Bedrock's saving screen follows
    std::atomic<double>               mDisconnectRouteSec{-1.0e9}; // Bedrock reported a lost connection
    double                            mUserLeaveRequestedSec{-1.0e9};
    // Until then a join cancelled from the connecting screen returns to the server list (not the title, not the
    // Disconnected screen). 0 = no cancel pending.
    double                            mCancelJoinUntilSec{0.0};
    std::atomic<bool>                 mJoinCleanupPending{false};
    std::atomic<bool>                 mOwnServerRoutes{false};
    std::atomic<bool>                 mServerMenuVisible{false};
    double                            mCancelJoinFallbackSec{0.0}; // client thread only
    double                            mLastLangCheckSec{-1.0e9};   // throttle for the Bedrock language check

    struct ExitViewStat {
        std::string view;
        std::string effective;
        int         before{0};
        int         cancelled{0};
        int         after{0};
    };
    std::vector<ExitViewStat>         mExitViewStats; // under mMutex

    struct ReceivedDisconnect {
        int         reasonCode{0};
        std::string message;
        double      atSec{0.0};
    };
    std::mutex                        mDisconnectPacketMutex; // network thread -> client thread hand-off
    std::optional<ReceivedDisconnect> mLastDisconnectPacket;
    std::atomic<bool>                 mDisconnectHookInstalled{false};
    std::atomic<bool>                 mTooltipHookInstalled{false};
    std::atomic<bool>                 mFontHookInstalled{false};
    bool                              mRoutePushHook{false};   // enable / disable only
    bool                              mRouteGoBackHook{false};
    bool                              mRouteTraceHook{false};
    TransitionCover                   mPauseBelowCover; // Bedrock's pause screen draws without being the top scene
    std::atomic<bool>                 mOreUIHookInstalled{false};
    std::atomic<bool>                 mRouteHooksInstalled{false};
    std::atomic<bool>                 mRouteBlockingReady{false}; // _pushRoute and goBack hooks both installed
    // Set when the router's current route became a "...progress_screen..." route (0 = not a progress route).
    std::atomic<double>               mProgressRouteSinceSec{0.0};
    // DIAGNOSTIC background-view counters per phase (see syncRouterState).
    std::atomic<int>                  mDiagPhase{0};
    std::atomic<int>                  mDiagCubemapFrames{0};
    std::atomic<int>                  mDiagStartFrames{0};
    double                            mDiagPhaseSinceSec{0.0};
    double                            mDiagCubemapSampleSec{0.0};
    // "/gameplay/death" is not opened while the Java death screen owns death (recomputed each client tick).
    std::atomic<bool>                 mBlockDeathRoute{false};
    // A death route push was blocked: Bedrock's matching goBack() must not pop the HUD route instead.
    std::atomic<bool>                 mDeathRouteBlocked{false};
    double                            mDeathRouteAliveSinceSec{0.0}; // client thread only
    // Our own fallback push of "/gameplay/death" passes the block once.
    std::atomic<bool>                 mAllowDeathPushOnce{false};
    // After JavaUI's leave button, Bedrock's next "/play..." push (its post-exit world list) is dropped once.
    std::atomic<double>               mBlockPlayRouteUntilSec{0.0};
    std::atomic<double>               mHideOreUIUntilSec{0.0};
    std::atomic<int>                  mOreUIFramesHidden{0};
    std::atomic<double>               mOreUIFirstHiddenSec{0.0};
    std::atomic<double>               mOreUILastHiddenSec{0.0};
    std::atomic<double>               mExitStartSec{0.0};
    std::atomic<bool>                 mLoadingPanelHidden{false};
    std::atomic<bool>                 mLocalLaunchPending{false};
    std::atomic<double>               mHideOreUIForLaunchUntilSec{0.0}; // Bedrock's Play screen during a JavaUI launch
    std::atomic<double>               mHideOreUIGraceUntilSec{0.0};     // after the title is back from an exit
    std::atomic<int>                  mOreUIGraceFramesHidden{0};
    std::atomic<bool>                 mDeathTakeover{false};            // Java DeathScreen shown: hide OreUI death
    std::atomic<bool>                 mDeathHardcore{false};
    std::atomic<bool>                 mPlayerDead{false};
    std::mutex                        mTraceMutex;
    std::filesystem::path             mTracePath;
    double                            mDeathOpenedSec{0.0};             // under mMutex
    bool                              mDeathFallback{false};            // under mMutex: Java screen never drew
    std::atomic<int>                  mDeathDrawFrames{0};
    double                            mLastRespawnSec{-10.0};           // client thread
    double                            mGrabAfterDeathUntilSec{0.0};     // under mMutex
    double                            mLocalLaunchSec{0.0}; // under mMutex
    bool                              mLocalLaunchLogged{false}; // client thread
    std::atomic<int>                  mLoadingPanelHiddenFrames{0};
    std::atomic<int>                  mLoadingCubemapFrames{0};

    ll::event::ListenerPtr            mBeforeRenderListener;
    ll::event::ListenerPtr            mAfterRenderListener;
    ll::event::ListenerPtr            mKeyListener;
    ll::event::ListenerPtr            mMouseListener;
    ll::event::ListenerPtr            mJoinListener;
    ll::event::ListenerPtr            mExitListener;

    std::mutex                  mScanMutex;
    std::condition_variable_any mScanWake;
    bool                        mScanPending{false};
    std::stop_source            mScanCancel;
    std::jthread                mScanWorker; // Destroy before the state it accesses.
};

} // namespace javaui::mod
