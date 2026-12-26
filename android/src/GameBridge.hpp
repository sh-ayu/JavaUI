#pragma once

#include "core/WorldScanner.h"
#include "ui/MenuRouter.h"

#include <jni.h>

#include <mutex>
#include <string>
#include <variant>
#include <vector>

namespace javaui::android {

// What a menu button asks Bedrock to do. Queued by the render thread, run on the client thread.
struct OpenRoute {
    std::string route;
};
struct LaunchWorld {
    std::string levelId;
};
struct ConnectServer {
    std::string   host;
    std::uint16_t port;
};
struct ClosePause {};   // what the Windows version does for "Return to Game"
struct ReportScreens {}; // for the log, when the pause screen did not close
struct Back {};         // Android's back key
struct LeaveWorld {};
struct QuitGame {};
struct ClickSound {};
using GameAction = std::variant<OpenRoute, LaunchWorld, ConnectServer, ClosePause, ReportScreens, Back, LeaveWorld, QuitGame, ClickSound>;

class GameBridge {
public:
    // Finds the game's JNI entry points. False when any is missing.
    bool init(JavaVM* vm);

    // The language the app runs in ("ja-JP"); "" when unknown.
    std::string deviceLanguage();

    void post(GameAction action);
    // Client thread, once per ClientInstance::update. Returns false when an action could not be carried out.
    bool run(void* client);
    void clear();

private:
    bool perform(void* client, GameAction const& action);
    bool openUri(char const* host, std::string const& query);
    bool pressBack();

    JavaVM* mVm = nullptr;
    void (*mProcessUri)(JNIEnv*, jobject, jstring, jstring) = nullptr;
    void (*mBackPressed)(JNIEnv*, jobject)                  = nullptr;
    std::mutex              mMutex;
    std::vector<GameAction> mActions;
};

} // namespace javaui::android
