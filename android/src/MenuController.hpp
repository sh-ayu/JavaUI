#pragma once

#include "GameBridge.hpp"
#include "GameData.hpp"
#include "GameRenderer.hpp"
#include "ScreenNames.hpp"
#include "TouchInput.hpp"
#include "core/JavaUIConfig.h"
#include "core/RakNetPinger.h"
#include "ui/MenuRouter.h"

#include <atomic>
#include <condition_variable>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace javaui::android {

// Draws the Java title / pause menus in place of Bedrock's and turns touches into menu input.
// render(): the thread that draws the UI. onTouch / onKey / onText: the Android UI thread. update(): client thread.
class MenuController {
public:
    MenuController() = default;
    ~MenuController() { shutdown(); }
    MenuController(MenuController const&)            = delete;
    MenuController& operator=(MenuController const&) = delete;

    bool init(JavaVM* vm, std::filesystem::path const& configDir, Profile const& profile);
    void shutdown();

    // Called for every ScreenView before Bedrock draws it. True: the Java menu was drawn, skip Bedrock's drawing.
    bool beforeView(ViewKind kind, void* context);
    // Called after Bedrock drew the view.
    void afterView(ViewKind kind, void* context);
    void update(void* client);

    bool onTouch(int action, int pointerId, float x, float y);
    bool onKey(int keyCode, unsigned unicode, bool down);
    bool onText(std::string const& text);

private:
    struct KeyInput {
        int         vk = 0;
        std::string text;
    };
    struct Frame {
        void*     context;
        void*     client;
        abi::Area screen;
        float     guiScale;
        MenuScale scale;
    };

    ui::MenuCallbacks makeCallbacks();
    bool              readFrame(void* context, Frame& out) const;
    void              enterMenu(ViewKind kind, double now, bool inWorld);
    void              bypassTo(GameAction action, bool temporary);
    void              handleInput(Frame const& f, double now);
    void              drawMenu(Frame const& f, double now);
    void              drawReturnChip(Frame const& f);
    void              refreshWorlds();
    void              refreshServers();
    void              workLoop();
    void              saveConfig();

    std::mutex                      mMutex; // router, config and everything the render thread shares with callbacks
    JavaUIConfig                    mConfig;
    std::filesystem::path           mConfigPath;
    std::filesystem::path           mGameData;
    RakNetPinger                    mPinger;
    std::unique_ptr<ui::MenuRouter> mRouter;
    GameBridge                      mBridge;
    CrashGuard                      mGuard;
    ui::LiveMenuContext             mContext;

    TouchQueue               mTouches;
    Gesture                  mGesture;
    std::vector<TouchSample> mSamples;
    std::mutex               mKeyMutex;
    std::vector<KeyInput>    mKeys;

    // Render thread only.
    ViewKind mMenuKind          = ViewKind::Ignored; // which Bedrock screen the open menu replaces
    double   mLastMenuView      = -1.0e9;            // last time that Bedrock screen was drawn
    double   mFirstMenuDraw     = 0.0;
    double   mResumeUntil       = 0.0; // the pause screen is closing: draw nothing for it
    double   mBusyUntil         = 0.0; // a world or server was asked for: loading screen until Bedrock's appears
    bool     mTemporaryBypass   = false;
    bool     mCoveredThisFrame  = false;
    bool     mCovered           = false;
    float    mOffsetY           = 0.0f;
    ui::Rect mChip;

    std::atomic<double> mTouchUntil{0.0};     // the menu owns new touches until then (steady clock seconds)
    std::atomic<double> mChipUntil{0.0};      // same for the "Java UI" chip on Bedrock's own screens
    std::atomic<float>  mChipPx[4]{};         // chip area in window pixels
    std::atomic_bool    mEditing{false};      // a text box has the focus
    std::atomic<int>    mKeyboardRequest{0};  // 1 show, -1 hide
    std::atomic_bool    mActionFailed{false}; // from update() to the render thread
    std::atomic_bool    mReady{false};

    // Background worker: reads the world folders and starts server pings (both can wait on storage or DNS).
    std::thread                             mWorker;
    std::mutex                              mWorkMutex;
    std::condition_variable                 mWorkWake;
    bool                                    mScanWanted = false;
    std::optional<std::vector<SavedServer>> mPingWanted;
    bool                                    mWorkStop = false;
};

} // namespace javaui::android
