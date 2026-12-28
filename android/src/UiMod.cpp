// JavaUI for Android: entry point, hooks and layout checks.
#include "Clock.hpp"
#include "GameAbi.hpp"
#include "GameData.hpp"
#include "GameObjects.hpp"
#include "Log.hpp"
#include "MenuController.hpp"
#include "ScreenNames.hpp"
#include "Signatures.hpp"
#include "Target.hpp"

#include <pl/Input.hpp>
#include <pl/Mod.hpp>
#include <pl/memory/Hook.hpp>

#include <sys/mman.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <memory>
#include <mutex>
#include <map>
#include <string>
#include <thread>

namespace javaui::android {
namespace {

using Id       = SignatureId;
using RenderFn = void (*)(void* view, void* context);
using UpdateFn = bool (*)(void* client, bool, bool);
using PushFn   = bool (*)(void* router, std::string const& route, int mode);
using DrawFn   = void* (*)(void* renderer, void* context, void* client, void* owner, int pass, void*); // a custom renderer

RenderFn         renderOriginal  = nullptr;
PushFn           pushOriginal    = nullptr;
DrawFn           effectsOriginal = nullptr;
DrawFn           tooltipOriginal = nullptr;
UpdateFn         updateOriginal  = nullptr;
UpdateFn*        updateSlot      = nullptr;
bool             renderHooked   = false;
std::atomic_bool active{false};
std::atomic_uint inFlight{0};
std::mutex       lifecycle;

// The launcher keeps the library mapped after a mod is disabled, and its input callbacks cannot be unregistered,
// so the controller is created once and never destroyed.
MenuController* controller = nullptr;

struct Guard {
    Guard() { inFlight.fetch_add(1, std::memory_order_acq_rel); }
    ~Guard() { inFlight.fetch_sub(1, std::memory_order_acq_rel); }
};

// The context's functions are called by slot. The four that have a signature must be where they are expected,
// otherwise this is not the layout JavaUI was written for and nothing is drawn.
bool contextLayoutOk(void* context) {
    static std::atomic<int> state{0}; // 0 unknown, 1 ok, -1 refused
    int const               known = state.load(std::memory_order_acquire);
    if (known) return known > 0;
    using namespace abi;
    bool const ok = slotAddress(context, context::FillRectangle) == resolve(Id::MinecraftUIRenderContextFillRectangle)
                 && slotAddress(context, context::GetFullClippingRectangle)
                        == resolve(Id::MinecraftUIRenderContextGetFullClippingRectangle)
                 && slotAddress(context, context::Finish) == resolve(Id::MinecraftUIRenderContextFinish)
                 && slotAddress(context, context::GetTexture) == resolve(Id::MinecraftUIRenderContextGetTexture);
    JAVAUI_LOG(ok ? ANDROID_LOG_INFO : ANDROID_LOG_ERROR, "render context layout: %s", ok ? "ok" : "unexpected, menus are off");
    state.store(ok ? 1 : -1, std::memory_order_release);
    return ok;
}

// Which screens open and in which order is the first thing to look at when a menu does not appear or a join hangs.
void logNewScreen(std::string_view name) {
    static std::mutex                                 mutex;
    static std::map<std::string, double, std::less<>> lastSeen;
    double const                                      t = now();
    std::lock_guard                                   lock(mutex);
    auto it = lastSeen.find(name);
    if (it == lastSeen.end()) {
        if (lastSeen.size() >= 64) return;
        it = lastSeen.emplace(name, -1.0e9).first;
    }
    bool const opened = t - it->second > 1.0;
    it->second        = t;
    if (opened) {
        JAVAUI_LOG(ANDROID_LOG_INFO, "screen: %.*s", static_cast<int>(name.size()), name.data());
    }
}

// The game draws a few more frames after Quit Game, some of them possibly after this mod was stopped. Bedrock's title
// would show in those. True: leave this view out. Only touches things that outlive stop().
bool leaveOutWhileQuitting(void* view) {
    if (!renderHooked || !controller || !controller->quitting() || !view) return false;
    auto const name = objects::screenName(view);
    if (classifyView(name) == ViewKind::Ignored) return false;
    static std::atomic_bool logged{false};
    if (!logged.exchange(true)) {
        JAVAUI_LOG(ANDROID_LOG_INFO, "quitting: left out %.*s, mod %s", static_cast<int>(name.size()), name.data(),
                   active ? "running" : "stopped");
    }
    return true;
}

void renderDetour(void* view, void* context) {
    Guard guard;
    if (!active.load(std::memory_order_acquire) && leaveOutWhileQuitting(view)) return;
    if (!active.load(std::memory_order_acquire) || !view || !context || !contextLayoutOk(context)) {
        renderOriginal(view, context);
        return;
    }
    auto const name = objects::screenName(view);
    auto const kind = classifyView(name);
    logNewScreen(name);
    if (controller->beforeView(kind, view, context) || leaveOutWhileQuitting(view)) return;
    renderOriginal(view, context);
    controller->afterView(kind, view, context);
}

bool updateDetour(void* client, bool first, bool second) {
    Guard      guard;
    bool const result = updateOriginal(client, first, second);
    if (client && active.load(std::memory_order_acquire)) controller->update(client);
    return result;
}

// Reported as opened, so the caller goes on as usual.
bool pushRouteDetour(void* router, std::string const& route, int mode) {
    Guard guard;
    if (controller && controller->quitting()) {
        JAVAUI_LOG(ANDROID_LOG_INFO, "quitting: %s was not opened", route.c_str());
        return true;
    }
    if (active.load(std::memory_order_acquire)) {
        // Without its query, which can contain addresses.
        auto const end = std::min(route.find('?'), route.size());
        JAVAUI_LOG(ANDROID_LOG_INFO, "route: %.*s", static_cast<int>(std::min<std::size_t>(end, 80)), route.c_str());
        if (controller->dropRoute(route)) return true;
    }
    return pushOriginal(router, route, mode);
}

void* effectsDetour(void* renderer, void* context, void* client, void* owner, int pass, void* extra) {
    Guard guard;
    if (active.load(std::memory_order_acquire) && controller->hud().onEffects()) return nullptr;
    return effectsOriginal(renderer, context, client, owner, pass, extra);
}

void* tooltipDetour(void* renderer, void* context, void* client, void* owner, int pass, void* extra) {
    Guard guard;
    if (active.load(std::memory_order_acquire) && renderer && context && contextLayoutOk(context)
        && controller->hud().onTooltip(renderer, context, pass)) {
        return nullptr;
    }
    return tooltipOriginal(renderer, context, client, owner, pass, extra);
}

// ClientInstance::update is replaced in the vtable, as BedrockTools does.
bool swapUpdateSlot(UpdateFn expected, UpdateFn replacement) {
    long const pageSize = sysconf(_SC_PAGESIZE);
    if (pageSize <= 0 || !updateSlot) return false;
    auto const address = reinterpret_cast<std::uintptr_t>(updateSlot);
    auto* const page   = reinterpret_cast<void*>(address - address % static_cast<std::uintptr_t>(pageSize));
    if (mprotect(page, static_cast<std::size_t>(pageSize), PROT_READ | PROT_WRITE) != 0) return false;
    bool const changed =
        __atomic_compare_exchange_n(updateSlot, &expected, replacement, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
    mprotect(page, static_cast<std::size_t>(pageSize), PROT_READ);
    return changed;
}

bool hookFunction(Id id, void* detour, void** original) {
    auto const target = resolve(id);
    if (target && pl::memory::hook(reinterpret_cast<void*>(target), detour, original, pl::memory::HookPriority::Normal) == 0) return true;
    JAVAUI_LOG(ANDROID_LOG_ERROR, "could not hook %s", signatureName(id).data());
    return false;
}

bool installHooks() {
    using namespace abi;
    auto const vtable = objects::decodeAddress(resolve(Id::ClientInstanceVtableAddress));
    if (!vtable) return false;
    auto const* const slots = reinterpret_cast<std::uintptr_t const*>(vtable);
    auto const        same  = [&](std::size_t slot, Id id) { return slots[slot] == resolve(id); };
    // Another mod (BedrockTools) may already have replaced the update slot, so it is chained, not compared.
    if (!same(client::GetLocalPlayer, Id::ClientInstanceGetLocalPlayer)
        || !same(client::GetMinecraftGame, Id::ClientInstanceGetMinecraftGame)
        || !same(client::GetGuiScale, Id::ClientInstanceGetGuiScale)) {
        JAVAUI_LOG(ANDROID_LOG_ERROR, "unexpected ClientInstance layout");
        return false;
    }
    if (!updateSlot) {
        updateSlot     = reinterpret_cast<UpdateFn*>(vtable + client::Update * sizeof(void*));
        updateOriginal = __atomic_load_n(updateSlot, __ATOMIC_ACQUIRE);
        if (!updateOriginal || !swapUpdateSlot(updateOriginal, updateDetour)) {
            updateSlot = nullptr;
            JAVAUI_LOG(ANDROID_LOG_ERROR, "could not hook ClientInstance::update");
            return false;
        }
    }
    if (!renderHooked) {
        renderHooked = hookFunction(Id::ScreenViewRender, reinterpret_cast<void*>(renderDetour), reinterpret_cast<void**>(&renderOriginal));
        if (renderHooked) { // without these, only Bedrock's effects, tooltips and world list after leaving stay
            hookFunction(Id::RouterPushRoute, reinterpret_cast<void*>(pushRouteDetour), reinterpret_cast<void**>(&pushOriginal));
            hookFunction(Id::HudMobEffectsRendererRender, reinterpret_cast<void*>(effectsDetour), reinterpret_cast<void**>(&effectsOriginal));
            hookFunction(Id::HoverTextRendererRender, reinterpret_cast<void*>(tooltipDetour), reinterpret_cast<void**>(&tooltipOriginal));
        }
    }
    return renderHooked;
}

// Waits until no hook callback is running. False on timeout.
bool drain() {
    auto const deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
    while (inFlight.load(std::memory_order_acquire) != 0) {
        if (std::chrono::steady_clock::now() >= deadline) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return true;
}

bool isSupported(Profile const& profile) {
    if (profile.versionName == MinecraftVersion) return true;
    JAVAUI_LOG(
        ANDROID_LOG_ERROR, "Minecraft %s is not supported (this build is for %s)",
        profile.versionName.empty() ? "(unknown)" : profile.versionName.c_str(), MinecraftVersion
    );
    return false;
}

} // namespace

class Mod {
public:
    static Mod& instance() {
        static Mod mod;
        return mod;
    }

    bool load(pl::mod::ModContext&) { return true; }

    bool enable(pl::mod::ModContext& context) {
        std::lock_guard lock(lifecycle);
        if (active) return true;
        if (controller) {
            // Its callbacks and hooks are still installed from the first time in this process.
            JAVAUI_LOG(ANDROID_LOG_WARN, "restart the game to enable JavaUI again");
            return false;
        }
        auto const profile = readProfile(context.configDir());
        if (!isSupported(profile)) return false;
        resolveAll();
        bool usable = true;
        for (std::size_t i = 0; i < SignatureCount; ++i) {
            auto const id = static_cast<Id>(i);
            if (resolve(id)) continue;
            JAVAUI_LOG(ANDROID_LOG_ERROR, "signature not found: %s", signatureName(id).data());
            usable = usable && !signatureRequired(id);
        }
        if (!usable) return false;
        objects::init();
        auto created = std::make_unique<MenuController>();
        // Disabled in the config or held back by the crash guard: the mod stays loaded and does nothing.
        if (!created->init(context.javaVm(), context.configDir(), profile)) return true;
        controller = created.release();
        if (!installHooks()) {
            controller->shutdown();
            return false;
        }
        pl::input::registerTouchCallback([](pl::input::TouchEvent const& e) {
            return active && controller->onTouch(e.action, e.pointerId, e.x, e.y);
        });
        pl::input::registerKeyCallback([](pl::input::KeyEvent const& e) {
            return active && controller->onKey(e.keyCode, e.unicodeChar, e.isKeyDown);
        });
        pl::input::registerTextInputCallback([](pl::input::TextInputEvent const& e) {
            return active && controller->onText(e.text);
        });
        active = true;
        JAVAUI_LOG(ANDROID_LOG_INFO, "enabled (%s for Minecraft %s)", ModVersion, MinecraftVersion);
        return true;
    }

    bool disable(pl::mod::ModContext&) { return stop(); }
    bool unload(pl::mod::ModContext&) { return stop(); }

private:
    static bool stop() {
        std::lock_guard lock(lifecycle);
        if (!controller || !active) return true;
        // From here on every hook only forwards to the game.
        active = false;
        JAVAUI_LOG(ANDROID_LOG_INFO, "stopped");
        if (!drain()) JAVAUI_LOG(ANDROID_LOG_WARN, "a hook was still running after 500 ms");
        controller->shutdown();
        if (updateSlot && swapUpdateSlot(updateDetour, updateOriginal)) updateSlot = nullptr;
        // The inline hook stays installed and forwards: unhooking rewrites code other threads may be running.
        return true;
    }
};

} // namespace javaui::android

using JavaUIAndroidMod = javaui::android::Mod;
PL_REGISTER_MOD(JavaUIAndroidMod, JavaUIAndroidMod::instance())
