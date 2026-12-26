#include "GameBridge.hpp"

#include "GameAbi.hpp"
#include "Log.hpp"
#include "ScreenNames.hpp"
#include "Signatures.hpp"
#include "Uri.hpp"

#include <dlfcn.h>

namespace javaui::android {
namespace {

// JNIEnv for the current thread; attaches (and detaches again) a thread the VM does not know yet.
class Env {
public:
    explicit Env(JavaVM* vm) : mVm(vm) {
        if (!vm) return;
        if (vm->GetEnv(reinterpret_cast<void**>(&mEnv), JNI_VERSION_1_6) == JNI_EDETACHED) {
            mAttached = vm->AttachCurrentThread(&mEnv, nullptr) == JNI_OK;
            if (!mAttached) mEnv = nullptr;
        }
    }
    ~Env() {
        if (mAttached) mVm->DetachCurrentThread();
    }
    Env(Env const&)            = delete;
    Env& operator=(Env const&) = delete;
    JNIEnv* get() const noexcept { return mEnv; }

private:
    JavaVM* mVm;
    JNIEnv* mEnv      = nullptr;
    bool    mAttached = false;
};

// The stack Bedrock's screens are on. Client thread only; the pointer must not be kept.
void* sceneStack(void* client) {
    using namespace abi;
    void* const s = vcall<NonOwnerPointer<void>>(client, client::GetCurrentSceneStack).get();
    if (!s) return nullptr;
    auto const code = [s](std::size_t slot) { return *reinterpret_cast<std::uint32_t const*>(slotAddress(s, slot)); };
    if (code(stack::GetSize) == stack::kGetSizeCode && code(stack::GetScheduledPopCount) == stack::kGetScheduledPopCountCode) return s;
    JAVAUI_LOG(ANDROID_LOG_ERROR, "unexpected scene stack layout");
    return nullptr;
}

void logScreens(void* s, char const* what) {
    using namespace abi;
    auto const top = vcall<std::string>(s, stack::GetScreenName);
    JAVAUI_LOG(
        ANDROID_LOG_INFO, "%s: top %s, %d screens, %d closing, last closed %s", what, top.c_str(),
        static_cast<int>(vcall<std::size_t>(s, stack::GetSize)), vcall<int>(s, stack::GetScheduledPopCount),
        vcall<std::string const&>(s, stack::GetLastPoppedScreenName).c_str()
    );
}

// Asks for the pause screen to be closed, only when it is the one on top.
bool closePause(void* client) {
    using namespace abi;
    void* const s = sceneStack(client);
    if (!s) return false;
    logScreens(s, "return to game");
    if (vcall<int>(s, stack::GetScheduledPopCount) > 0) return true; // already on its way
    if (vcall<std::size_t>(s, stack::GetSize) < 2) return false;
    if (classifyView(vcall<std::string>(s, stack::GetScreenName)) != ViewKind::Pause) return false;
    vcall<void, int>(s, stack::SchedulePopScreen, 1);
    return true;
}

template <class... Ts>
struct Overloaded : Ts... {
    using Ts::operator()...;
};
template <class... Ts>
Overloaded(Ts...) -> Overloaded<Ts...>;

} // namespace

bool GameBridge::init(JavaVM* vm) {
    mVm           = vm;
    void* library = dlopen("libminecraftpe.so", RTLD_NOW | RTLD_NOLOAD);
    if (!library || !vm) return false;
    mProcessUri = reinterpret_cast<decltype(mProcessUri)>(
        dlsym(library, "Java_com_mojang_minecraftpe_MainActivity_nativeProcessIntentUriQuery")
    );
    mBackPressed =
        reinterpret_cast<decltype(mBackPressed)>(dlsym(library, "Java_com_mojang_minecraftpe_MainActivity_nativeBackPressed"));
    dlclose(library); // the game itself keeps the library loaded
    return mProcessUri && mBackPressed;
}

std::string GameBridge::deviceLanguage() {
    Env           env(mVm);
    JNIEnv* const e = env.get();
    std::string   out;
    if (!e || e->PushLocalFrame(8) != JNI_OK) return out;
    jclass const    cls    = e->FindClass("java/util/Locale");
    jmethodID const get    = cls ? e->GetStaticMethodID(cls, "getDefault", "()Ljava/util/Locale;") : nullptr;
    jmethodID const tag    = get ? e->GetMethodID(cls, "toLanguageTag", "()Ljava/lang/String;") : nullptr;
    jobject const   locale = tag ? e->CallStaticObjectMethod(cls, get) : nullptr;
    auto const      text   = locale && !e->ExceptionCheck() ? static_cast<jstring>(e->CallObjectMethod(locale, tag)) : nullptr;
    if (text && !e->ExceptionCheck()) {
        if (char const* const chars = e->GetStringUTFChars(text, nullptr)) {
            out = chars;
            e->ReleaseStringUTFChars(text, chars);
        }
    }
    if (e->ExceptionCheck()) e->ExceptionClear();
    e->PopLocalFrame(nullptr);
    return out;
}

void GameBridge::post(GameAction action) {
    std::lock_guard lock(mMutex);
    if (mActions.size() < 32) mActions.push_back(std::move(action));
}

void GameBridge::clear() {
    std::lock_guard lock(mMutex);
    mActions.clear();
}

bool GameBridge::run(void* client) {
    std::vector<GameAction> actions;
    {
        std::lock_guard lock(mMutex);
        if (mActions.empty()) return true;
        actions.swap(mActions);
    }
    bool ok = true;
    for (auto const& a : actions) ok = perform(client, a) && ok;
    return ok;
}

bool GameBridge::openUri(char const* host, std::string const& query) {
    Env       env(mVm);
    JNIEnv*   e = env.get();
    if (!e || !mProcessUri) return false;
    jstring const h = e->NewStringUTF(host);
    jstring const q = h ? e->NewStringUTF(query.c_str()) : nullptr;
    bool const    ok = q != nullptr;
    if (ok) mProcessUri(e, nullptr, h, q);
    if (e->ExceptionCheck()) e->ExceptionClear();
    if (q) e->DeleteLocalRef(q);
    if (h) e->DeleteLocalRef(h);
    return ok;
}

bool GameBridge::pressBack() {
    Env env(mVm);
    if (!env.get() || !mBackPressed) return false;
    mBackPressed(env.get(), nullptr);
    return true;
}

bool GameBridge::perform(void* client, GameAction const& action) {
    using namespace abi;
    return std::visit(
        Overloaded{
            [&](OpenRoute const& a) {
                void* const router = vcall<void*>(client, client::GetCurrentUIRouter);
                if (!router) return false;
                bool const ok = reinterpret_cast<bool (*)(void*, std::string const&, int)>(
                    resolve(SignatureId::RouterPushRoute)
                )(router, a.route, 0);
                JAVAUI_LOG(ANDROID_LOG_INFO, "open %s: %s", a.route.c_str(), ok ? "ok" : "refused");
                return ok;
            },
            [&](LaunchWorld const& a) {
                JAVAUI_LOG(ANDROID_LOG_INFO, "launch world %s", a.levelId.c_str());
                return openUri("connect", launchWorldQuery(a.levelId));
            },
            [&](ConnectServer const& a) {
                auto const query = connectServerQuery(a.host, a.port);
                auto const known = resolve(SignatureId::ClientInstanceConnectToServer);
                if (query && known && slotAddress(client, client::ConnectToServer) == known) {
                    JAVAUI_LOG(ANDROID_LOG_INFO, "connect to server");
                    vcall<void, std::string const&, int>(client, client::ConnectToServer, a.host, a.port);
                    return true;
                }
                // The deep link asks the player for confirmation first.
                JAVAUI_LOG(ANDROID_LOG_INFO, "connect to server through the deep link: %s", query ? "ok" : "address refused");
                return query && openUri("connect", *query);
            },
            [&](ClosePause const&) { return closePause(client); },
            [&](ReportScreens const&) {
                if (void* const s = sceneStack(client)) logScreens(s, "the pause screen is still open");
                return true;
            },
            [&](Back const&) {
                JAVAUI_LOG(ANDROID_LOG_INFO, "back");
                return pressBack();
            },
            [&](LeaveWorld const&) {
                JAVAUI_LOG(ANDROID_LOG_INFO, "leave world");
                vcall<void, bool, bool>(client, client::RequestLeaveGame, true, false);
                return true;
            },
            [&](QuitGame const&) {
                JAVAUI_LOG(ANDROID_LOG_INFO, "quit game");
                std::string const src("JavaUI"), reason("User requested quit");
                vcall<void, std::string const&, std::string const&>(client, client::Quit, src, reason);
                return true;
            },
            [&](ClickSound const&) {
                std::string const name("random.click");
                vcall<void, std::string const&, float, float>(client, client::PlayUI, name, 1.0f, 1.0f);
                return true;
            },
        },
        action
    );
}

} // namespace javaui::android
