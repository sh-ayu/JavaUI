#pragma once

#include "Clock.hpp"
#include "GameBridge.hpp"
#include "GameData.hpp"
#include "GameRenderer.hpp"
#include "HudController.hpp"
#include "JoinCancel.hpp"
#include "LeaveRoute.hpp"
#include "Presence.hpp"
#include "ProgressScreen.hpp"
#include "ResumeWatch.hpp"
#include "SavingEnd.hpp"
#include "ScreenNames.hpp"
#include "TouchInput.hpp"
#include "core/JavaUIConfig.h"
#include "core/RakNetPinger.h"
#include "core/TabListModel.h"
#include "ui/MenuRouter.h"
#include "JoinProbe.hpp"

#include <atomic>
#include <condition_variable>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace javaui::android {

// Draws the Java title, pause, loading and disconnect screens in place of Bedrock's and turns touches into menu input.
// render(): the thread that draws the UI. onTouch / onKey / onText: the Android UI thread. update(): client thread.
class MenuController {
    static constexpr double kQuitTime  = 5.0;  // a game that is still there after this was not ended
    static constexpr double kTouchHold = 0.25; // touches stay ours this long after the last drawn menu frame

public:
    MenuController() = default;
    ~MenuController() { shutdown(); }
    MenuController(MenuController const&)            = delete;
    MenuController& operator=(MenuController const&) = delete;

    bool init(JavaVM* vm, std::filesystem::path const& configDir, Profile const& profile);
    void shutdown();

    // Called for every ScreenView before Bedrock draws it. True: the Java menu was drawn, skip Bedrock's drawing.
    bool beforeView(ViewKind kind, void* view, void* context);
    // Called after Bedrock drew the view.
    void afterView(ViewKind kind, void* view, void* context);
    HudController& hud() noexcept { return mHud; }
    // Called before Bedrock opens a route. True: do not open it. Takes no lock: our own actions open routes too.
    bool dropRoute(std::string const& route) noexcept;
    void update(void* client);
    // Quit Game was pressed in the Java menu and the game is ending. Also works after shutdown().
    bool quitting() const noexcept { return now() - mQuitAt < kQuitTime; }

    bool onTouch(int action, int pointerId, float x, float y);
    bool onKey(int keyCode, unsigned unicode, bool down);
    bool onText(std::string const& text);

private:
    struct KeyInput {
        int         vk = 0;
        std::string text;
    };
    ui::MenuCallbacks makeCallbacks();
    void              enterMenu(ViewKind kind, double now, bool inWorld);
    static void       hideRoot(void* view, bool hide, bool& hidden);
    void              beginLoading(ui::LoadingContextKind kind, double now);
    void              cancelJoin(double now, bool pressBack);
    void              giveUpCancel(char const* what);
    bool              isLoading(double now) const;
    void              drawLoading(void* context, double now);
    bool              beforeDisconnect(void* view, void* context, double now);
    bool              onPlayersTap(float x, float y);
    void              drawPlayers(Frame const& f, double now);
    bool              isCovered(double now) const { return now - mLastOther < 0.1; }
    void              ownTouches(double now) {
        if (isCovered(now)) mTouchHold.clear();
        else mTouchHold.mark(now);
    }
    void              bypassTo(GameAction action, bool temporary);
    void              handleInput(Frame const& f, double now);
    void              drawMenu(Frame const& f, double now);
    void              drawReturnChip(Frame const& f);
    void              applyLanguage();
    void              refreshWorlds();
    void              refreshServers();
    void              workLoop();
    void              joinServer(SavedServer const& server);
    void              probeServers(std::vector<SavedServer> servers);
    JoinProbe         probe(SavedServer const& server);
    void              saveConfig();

    std::mutex                      mMutex; // router, config and everything the render thread shares with callbacks
    JavaUIConfig                    mConfig;
    std::filesystem::path           mConfigPath;
    std::filesystem::path           mGameData;
    std::string                     mDeviceLanguage;
    RakNetPinger                    mPinger;
    std::unique_ptr<ui::MenuRouter> mRouter;
    GameBridge                      mBridge;
    JavaVM*                         mVm = nullptr;
    LeaveRoute                      mLeaveRoute;
    HudController                   mHud;
    CrashGuard                      mGuard;
    ui::LiveMenuContext             mContext;

    TouchQueue               mTouches;
    Gesture                  mGesture;
    std::vector<TouchSample> mSamples;
    std::mutex               mKeyMutex;
    std::vector<KeyInput>    mKeys;

    // Render thread only.
    ViewKind mMenuKind          = ViewKind::Ignored; // which Bedrock screen the open menu replaces
    ResumeWatch mResume;                             // the pause screen is closing: draw nothing for it
    double   mBusyUntil         = 0.0; // a world or server was asked for: loading screen until Bedrock's appears
    bool     mTemporaryBypass   = false;
    double   mLastOther         = -1.0e9; // last time a Bedrock dialog or other screen was drawn: it gets the touches
    double   mLoadingSince      = 0.0;
    bool     mHideProgress      = false;  // Bedrock's progress panel is hidden in this frame and ours goes on top
    bool     mBedrockProgress   = false;  // it asked the player something: the rest of this join is shown by Bedrock
    bool     mShownLogged       = false;  // the log already says that it could not be hidden
    JoinCancel mJoinCancel;               // a server join is being cancelled: the server list comes next
    SavingEnd mSavingEnd;                 // when the title may follow Java's saving screen
    state::ProgressHider mProgressHider;
    bool     mHidePause         = false;  // Bedrock's pause screen is closing, drawn hidden
    bool     mHideDisconnect    = false;  // same for its disconnect screen
    bool     mWasInWorld        = false;  // since the last title screen: a disconnect now is "Connection Lost"
    double   mLastDisconnect    = -1.0e9; // last time Bedrock's disconnect screen was drawn
    double   mDisconnectLeft    = 0.0;    // when the button of ours was pressed
    bool     mKeepDisconnect    = false;  // this one is left to Bedrock
    unsigned mLoadingId         = 0;      // counts what was asked for, so that a late answer cannot start an old join
    bool     mJoinSent          = false;  // Bedrock knows about the server join
    bool     mPlayersOpen       = false;  // the player list is shown instead of the pause menu
    ui::Rect mPlayersButton;
    float    mOffsetY           = 0.0f;
    ui::Rect mChip;

    Presence            mTouchHold;           // marked with every menu frame that owns the touches
    Presence            mMenuView;            // marked when Bedrock draws the screen that the open menu replaces
    std::atomic<double> mQuitAt{-1.0e9};      // Quit Game was pressed (steady clock seconds)
    std::atomic<double> mChipUntil{0.0};      // same for the "Java UI" chip on Bedrock's own screens
    std::atomic<float>  mChipPx[4]{};         // chip area in window pixels
    std::atomic_bool    mEditing{false};      // a text box has the focus
    std::atomic<int>    mKeyboardRequest{0};  // 1 show, -1 hide
    std::atomic_bool    mActionFailed{false}; // from update() to the render thread
    std::atomic_bool    mReady{false};
    std::atomic<double> mFirstMenuDraw{0.0};
    std::atomic<double> mPlayersUntil{0.0}; // update() reads the player list until then (the pause menu is open)
    double              mPlayersRead = 0.0; // client thread only
    TabListSnapshot     mPlayers;           // guarded by mMutex

    // Where servers can be joined, by RakNetPinger::makeKey.
    struct JoinPort {
        std::uint16_t port;
        double        asked;
    };
    std::mutex                                mJoinMutex;
    std::unordered_map<std::string, JoinPort> mJoinPorts;
    std::atomic_bool                          mProbing{false};

    // Background worker: reads the world folders and starts server pings (both can wait on storage or DNS).
    std::thread                             mWorker;
    std::mutex                              mWorkMutex;
    std::condition_variable                 mWorkWake;
    bool                                    mScanWanted = false;
    std::optional<std::vector<SavedServer>> mPingWanted;
    bool                                    mWorkStop = false;
};

} // namespace javaui::android
