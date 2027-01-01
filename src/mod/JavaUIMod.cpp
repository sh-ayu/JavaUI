#include "mod/JavaUIMod.h"
#include "core/JoinDialogs.h"
#include "core/HudControlCache.h"
#include "core/Lang.h"

#include "mod/ContainerBridge.h"
#include "mod/NativeRenderer.h"
#include "mod/OptionsBridge.h"
#include "mod/GameRuleBridge.h"
#include "mod/PackBridge.h"
#include "mod/PriorityHost.h"
#include "mod/PackPinner.h"
#include "ui/HudRenderer.h"
#include "ui/TabListRenderer.h"
#include "ui/TooltipRenderer.h"
#include "mod/LLCompat.h"

#include <algorithm>
#include <utility>
#include <chrono>
#include <fstream>
#include <cmath>
#include <thread>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>

#include <ll/api/event/EventBus.h>
#include <ll/api/event/client/ClientExitLevelEvent.h>
#include <ll/api/event/client/ClientJoinLevelEvent.h>
#include <ll/api/event/input/KeyInputEvent.h>
#include <ll/api/event/input/MouseInputEvent.h>
#include <ll/api/event/render/UIRenderEvent.h>
#include <ll/api/io/Logger.h>
#include <ll/api/memory/Hook.h>
#include <ll/api/mod/NativeMod.h>
#include <ll/api/service/Bedrock.h>
#include <ll/api/service/TargetedBedrock.h>

#include <mc/client/game/ClientInstance.h>
#include <mc/client/player/LocalPlayer.h>
#include <mc/network/GamePublishSetting.h>
#include <mc/world/level/GameType.h>
#include <mc/world/level/GeneratorType.h>
#include <mc/world/level/Level.h>
#include <mc/world/level/LevelSeed64.h>
#include <mc/world/level/LevelSettings.h>
#include <mc/world/level/storage/LevelData.h>
#include <mc/client/game/IMinecraftGame.h>
#include <mc/client/game/StartIntent.h>
#include <mc/client/gui/GuiData.h>
#include <mc/client/gui/SceneType.h>
#include <mc/client/gui/FontHandle.h>
#include <mc/client/gui/FontRepository.h>
#include <mc/client/gui/ScreenSizeData.h>
#include <mc/client/gui/VisibilityFlag.h>
#include <mc/client/gui/controls/UIControl.h>
#include <mc/client/gui/controls/UIPropertyBag.h>
#include <mc/deps/json/Value.h>
#include <mc/client/gui/controls/VisualTree.h>
#include <mc/client/gui/oreui/Scene.h>
#include <mc/client/gui/oreui/routing/Router.h>
#include <mc/client/gui/screens/AbstractScene.h>
#include <mc/client/gui/screens/ScreenView.h>
#include <mc/client/gui/screens/controllers/HudScreenController.h>
#include <mc/client/gui/SceneStackNavigation.h>
#include <mc/client/gui/screens/interfaces/ISceneStack.h>
#include <mc/client/gui/controls/renderers/HoverTextRenderer.h>
#include <mc/client/renderer/screen/MinecraftUIRenderContext.h>
#include <mc/client/world/NetworkWorldInfo.h>
#include <mc/client/world/WorldSystem.h>
#include <mc/client/world/lists/ExternalServerWorldList.h>
#include <mc/deps/core/resource/ContentIdentity.h>
#include <mc/deps/core/string/StringHash.h>
#include <mc/deps/core/threading/Async.h>
#include <mc/deps/core/utility/pub_sub/Subscription.h>
#include <mc/deps/input/MouseAction.h>
#include <mc/deps/input/RectangleArea.h>
#include <mc/deps/json/Reader.h>
#include <mc/deps/json/Value.h>
#include <mc/locale/I18n.h>
#include <mc/locale/Localization.h>
#include <mc/network/ServerConnectivityTestResult.h>
#include <mc/network/ServerLocator.h>
#include <mc/network/packet/DisconnectPacket.h>
#include <mc/network/MinecraftPackets.h>
#include <mc/network/PacketSender.h>
#include <mc/network/packet/RespawnPacket.h>
#include <mc/client/gui/screens/CubemapBackgroundResources.h>
#include <mc/client/gui/screens/CubemapBackgroundScreen.h>
#include <mc/server/server_initialization/IServerInitializer.h>
#include <mc/world/level/LevelSettings.h>
#include <mc/world/level/storage/ILevelListCache.h>
#include <mc/world/level/storage/LevelSummary.h>

#include <random>

using llcompat::raw;

namespace javaui::mod {
namespace {

constexpr char const* kCompanionPackUuid = "7e8a4f2c-1c9d-4b5a-9e3f-2a6b8c4d1e90";

// Bedrock's new-UI icon `<prefix>-<hash>.png` (e.g. "language", "accessibility") under the game's
// data/gui/dist/hbui/assets, as a UTF-8 path for NativeRenderer::drawRawFileTexture. "" when absent.
std::string findHbuiIcon(std::string_view prefix) {
    try {
        std::wstring exe(32768, L'\0');
        DWORD const  n = GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size()));
        if (n == 0 || n >= exe.size()) return {};
        exe.resize(n);
        auto const dir = std::filesystem::path(exe).parent_path() / "data" / "gui" / "dist" / "hbui" / "assets";
        std::error_code ec;
        for (auto const& e : std::filesystem::directory_iterator(dir, ec)) {
            auto const name = e.path().filename().u8string();
            std::string_view const s(reinterpret_cast<char const*>(name.data()), name.size());
            if (s.size() > prefix.size() + 5 && s.substr(0, prefix.size()) == prefix && s[prefix.size()] == '-'
                && s.ends_with(".png") && s.find('@') == std::string_view::npos) {
                auto const full = e.path().u8string();
                return std::string(reinterpret_cast<char const*>(full.data()), full.size());
            }
        }
    } catch (...) {
    }
    return {};
}

// Windows clipboard as UTF-8 (CF_UNICODETEXT), for JavaUI text boxes. Only the first line is used on paste.
std::string readClipboardUtf8() {
    std::string out;
    if (!OpenClipboard(nullptr)) return out;
    if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
        if (auto const* w = static_cast<wchar_t const*>(GlobalLock(h))) {
            std::wstring ws(w);
            GlobalUnlock(h);
            if (auto nl = ws.find_first_of(L"\r\n"); nl != std::wstring::npos) ws.resize(nl);
            int const n = WideCharToMultiByte(CP_UTF8, 0, ws.c_str(), static_cast<int>(ws.size()), nullptr, 0, nullptr, nullptr);
            if (n > 0) {
                out.resize(static_cast<size_t>(n));
                WideCharToMultiByte(CP_UTF8, 0, ws.c_str(), static_cast<int>(ws.size()), out.data(), n, nullptr, nullptr);
            }
        }
    }
    CloseClipboard();
    return out;
}

void writeClipboardUtf8(std::string const& text) {
    int const n = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0);
    if (n < 0) return;
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, (static_cast<size_t>(n) + 1) * sizeof(wchar_t));
    if (!mem) return;
    if (auto* w = static_cast<wchar_t*>(GlobalLock(mem))) {
        if (n > 0) MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), w, n);
        w[n] = L'\0';
        GlobalUnlock(mem);
    }
    if (!OpenClipboard(nullptr)) {
        GlobalFree(mem);
        return;
    }
    EmptyClipboard();
    if (!SetClipboardData(CF_UNICODETEXT, mem)) GlobalFree(mem); // on success the clipboard owns it
    CloseClipboard();
}

double steadyNowSec() noexcept {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

bool isAnotherProcessForeground() noexcept {
    HWND fg = GetForegroundWindow();
    if (!fg) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    return pid != 0 && pid != GetCurrentProcessId();
}

bool refreshGameHwnd(std::atomic<uintptr_t>& cachedHwnd) noexcept {
    HWND fg = GetForegroundWindow();
    if (!fg) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    if (pid == GetCurrentProcessId()) {
        cachedHwnd.store(reinterpret_cast<uintptr_t>(fg), std::memory_order_relaxed);
        return true;
    }
    return false;
}

ui::PointerInput getGuiCursorPos(
    float                   screenW,
    float                   screenH,
    std::atomic<uintptr_t>& cachedHwnd,
    std::atomic<float>*     outClientW = nullptr,
    std::atomic<float>*     outClientH = nullptr
) noexcept {
    if (!(screenW > 0.0f && screenH > 0.0f)) return {-1.0f, -1.0f};

    HWND  target = nullptr;
    HWND  fg     = GetForegroundWindow();
    DWORD pid    = 0;
    if (fg) {
        GetWindowThreadProcessId(fg, &pid);
        if (pid == GetCurrentProcessId()) {
            target = fg;
            cachedHwnd.store(reinterpret_cast<uintptr_t>(fg), std::memory_order_relaxed);
        }
    }
    if (!target) {
        HWND cached = reinterpret_cast<HWND>(cachedHwnd.load(std::memory_order_relaxed));
        if (cached && IsWindow(cached)) {
            DWORD cpid = 0;
            GetWindowThreadProcessId(cached, &cpid);
            if (cpid == GetCurrentProcessId()) target = cached;
        }
    }
    if (!target) return {-1.0f, -1.0f};

    POINT pt{};
    RECT  rc{};
    if (!GetCursorPos(&pt) || !ScreenToClient(target, &pt) || !GetClientRect(target, &rc)) {
        return {-1.0f, -1.0f};
    }
    int const cw = rc.right - rc.left;
    int const ch = rc.bottom - rc.top;
    if (cw <= 0 || ch <= 0) return {-1.0f, -1.0f};

    if (outClientW) outClientW->store(static_cast<float>(cw), std::memory_order_relaxed);
    if (outClientH) outClientH->store(static_cast<float>(ch), std::memory_order_relaxed);

    float const gx = static_cast<float>(pt.x) * (screenW / static_cast<float>(cw));
    float const gy = static_cast<float>(pt.y) * (screenH / static_cast<float>(ch));
    return {gx, gy};
}

// RAII guard for Bedrock's clipping rectangle; guarantees full clipping during our pass and safe restore on exit.
struct ClipRestoreGuard {
    MinecraftUIRenderContext& ctx;
    explicit ClipRestoreGuard(MinecraftUIRenderContext& c) noexcept : ctx(c) {
        try {
            ctx.saveCurrentClippingRectangle();
            ctx.setFullClippingRectangle();
        } catch (...) {
        }
    }
    ~ClipRestoreGuard() {
        try {
            ctx.restoreSavedClippingRectangle();
        } catch (...) {
        }
    }
};

// Translates Windows VK + Shift into printable ASCII including OEM symbols ('.', ':', '-', '/', numpad)
// using ToUnicodeEx with wFlags=0x4 so dead-key kernel state is never corrupted.
char translateVkToAscii(int vk, bool shift) noexcept {
    if (vk >= 0 && vk < 256) {
        BYTE keyState[256]{};
        keyState[VK_SHIFT]   = shift ? 0x80 : 0;
        keyState[VK_LSHIFT]  = shift ? 0x80 : 0;
        keyState[VK_NUMLOCK] = 0x01;

        HKL hkl = nullptr;
        if (HWND fg = GetForegroundWindow()) {
            DWORD const tid = GetWindowThreadProcessId(fg, nullptr);
            if (tid != 0) hkl = GetKeyboardLayout(tid);
        }
        if (!hkl) hkl = GetKeyboardLayout(0);

        UINT const scanCode = MapVirtualKeyExW(static_cast<UINT>(vk), MAPVK_VK_TO_VSC, hkl);
        wchar_t    wbuf[4]{};
        int const  written = ToUnicodeEx(static_cast<UINT>(vk), scanCode, keyState, wbuf, 4, 0x4, hkl);
        if (written == 1 && wbuf[0] >= 0x20 && wbuf[0] < 0x7F) {
            return static_cast<char>(wbuf[0]);
        }
        if (written < 0) return 0; // dead key
    }
    if (vk >= 'A' && vk <= 'Z') return static_cast<char>(shift ? vk : (vk + 32));
    if (vk >= '0' && vk <= '9') {
        static constexpr char kShiftDigits[] = ")!@#$%^&*(";
        return shift ? kShiftDigits[vk - '0'] : static_cast<char>(vk);
    }
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return static_cast<char>('0' + (vk - VK_NUMPAD0));
    switch (vk) {
    case VK_SPACE: return ' ';
    case VK_OEM_PERIOD:
    case VK_DECIMAL: return '.';
    case VK_OEM_MINUS:
    case VK_SUBTRACT: return shift ? '_' : '-';
    case VK_OEM_1: return shift ? ':' : ';';
    case VK_OEM_2:
    case VK_DIVIDE: return shift ? '?' : '/';
    case VK_OEM_COMMA: return shift ? '<' : ',';
    case VK_OEM_PLUS:
    case VK_ADD: return shift ? '+' : '=';
    default: return 0;
    }
}

std::filesystem::path findGameComMojangRoot(std::filesystem::path const& modDir) {
    std::error_code ec;
    auto            cur = modDir;
    for (int i = 0; i < 4 && cur.has_parent_path(); ++i) {
        cur = cur.parent_path();
        auto usersDir = cur / "Minecraft Bedrock" / "Users";
        if (std::filesystem::exists(usersDir, ec) && std::filesystem::is_directory(usersDir, ec)) {
            for (auto const& u : std::filesystem::directory_iterator(usersDir, ec)) {
                auto cm = u.path() / "games" / "com.mojang";
                if (std::filesystem::exists(cm, ec)) return cm;
            }
        }
    }
    wchar_t     appDataBuf[MAX_PATH]{};
    DWORD const len = GetEnvironmentVariableW(L"APPDATA", appDataBuf, MAX_PATH);
    if (len > 0 && len < MAX_PATH) {
        auto usersDir = std::filesystem::path(appDataBuf) / "Minecraft Bedrock" / "Users";
        if (std::filesystem::exists(usersDir, ec)) {
            for (auto const& u : std::filesystem::directory_iterator(usersDir, ec)) {
                auto cm = u.path() / "games" / "com.mojang";
                if (std::filesystem::exists(cm, ec)) return cm;
            }
        }
    }
    return {};
}

std::string getViewRootName(ScreenView const& view) noexcept {
    try {
        auto const& tree = static_cast<std::unique_ptr<VisualTree> const&>(view.mVisualTree);
        if (!tree) return {};
        return raw(tree->mRootControlName);
    } catch (...) {
        return {};
    }
}

std::string getViewScreenName(ScreenView const& view) noexcept {
    try {
        std::string name = view.getScreenName();
        if (!name.empty()) return name;
    } catch (...) {
    }
    return getViewRootName(view);
}

bool isBackgroundCubemapName(std::string_view name) noexcept {
    return name.find("cubemap") != std::string_view::npos || name.find("panorama") != std::string_view::npos;
}

bool isStartScreenName(std::string_view s) noexcept {
    return s == "start_screen" || s == "title_screen"
        || s.starts_with("start_screen ") || s.starts_with("title_screen ");
}

bool isDisconnectScreenName(std::string_view s) noexcept {
    if (s == "disconnect_screen") return true;
    if (s.find("controller") != std::string_view::npos) return false;
    return s.find("disconnect") != std::string_view::npos || s.find("lost_connection") != std::string_view::npos;
}

bool isProgressScreenName(std::string_view s) noexcept {
    return s.find("progress") != std::string_view::npos || s.find("loading") != std::string_view::npos
        || s.find("generating") != std::string_view::npos;
}

// IMPORTANT: Empty name MUST return false so nameless scenes with valid SceneType are NOT skipped!
bool isNonBlockingOverlayScreenName(std::string_view name) noexcept {
    if (name.empty()) return false;
    if (isBackgroundCubemapName(name)) return true;
    return name == "toast_screen" || name == "debug_screen" || name == "hud_crosshair_screen"
        || name == "safe_zone_screen" || name == "screen_overlay" || name == "gamepad_cursor_screen"
        || name == "screenshot_screen" || name == "global_pause_screen" || name == "profanity_context"
        || name == "chat_toast" || name == "in_game_toast";
}

bool isPostExitPlayScreenName(std::string_view s) noexcept {
    return s == "play_screen" || s == "ui://./hbui/index.html"
        || s.find("hbui") != std::string_view::npos;
}

// A Bedrock "joining multiplayer" progression screen appears as "<progress> - joining_multiplayer_external_server".
bool isServerJoinScreenName(std::string_view s) noexcept {
    return s.find("joining_multiplayer") != std::string_view::npos
        || s.find("_multiplayer_external_server") != std::string_view::npos;
}

// Grace window for a server join that keeps a launch guard armed while the join screen is visible.
// Bedrock stops advancing the join screen after this many seconds so a dead attempt can never hang forever.
constexpr double kServerJoinLaunchGraceSec = 90.0;

// How long start_screen may be visible after the last joining-screen frame before the join counts as
// abandoned (e.g. the user cancelled the join). Covers the brief start_screen during a resource pack hand-off.
constexpr double kMidJoinStartScreenHoldSec = 10.0;
// The same after Bedrock asked something during the join ("do you trust this server?"): "no" ends on start_screen.
constexpr double kAfterDialogStartScreenHoldSec = 5.0;
// Java's connecting screen covers Bedrock's for this long at most. Whatever a server waits for must become visible
// in the end, even when it was not recognised as a dialog.
constexpr double kJoinCoveredMaxSec = 15.0;

// Two crashes at the same game address (exe+0xC27828E, 2026-12-07 22:21 and 22:39) followed builds that also
// skip OreUI drawing during death / world start / just after the title, and call LocalPlayer::respawn() directly.
// Those paths are switched off until the cause is known; the exit-window hide (stable over many exits) stays.
// 2026-12-10: re-enabled. Bedrock's "/gameplay/death" route push is now blocked in OreUI::Router::_pushRoute
// (shouldBlockRoutePush), so its OreUI death overlay is never created and nothing has to be hidden while drawing.
constexpr bool kJavaDeathScreenEnabled = true;
// Skipping OreUI::Scene::render breaks Gameface: the skipped frames' GameFaceRender passes pile up until Bedrock's
// frame graph overflows a fixed 512-entry array (crash at exe+0xC27828E, full dumps 2026-12-09), or cohtml hangs in
// DedicatedHeapAllocator::Allocate when the scene draws again (freezes 2026-12-07 23:30 / 2026-12-09 00:40).
constexpr bool kInstallOreUISceneHook = false;
constexpr bool kHideOreUIOutsideExit   = false; // death screen / world start (the scene stays and resumes later)
// The 0.5s after the title is back only skips Bedrock's Play screen while it is being popped (it never draws
// again), the same pattern as the exit window. Re-enabled alone to test the "hide then resume" hypothesis.
constexpr bool kHideOreUIAfterTitle    = true;

// DIAGNOSTIC (2026-12-09 crash bisect): while leaving a world, JavaUI draws, cancels and pops nothing, so Bedrock's
// own leave flow runs untouched (its OreUI Play screen stays up; Esc returns to the title). Must be false to ship.
constexpr bool kDiagPassiveExit = false;

// DIAGNOSTIC (2026-12-09): log every OreUI::Router route change / push / goBack / replace to javaui-trace.log.
// Logging only; the route hooks themselves are always installed (they block the death / post-exit routes).
constexpr bool kDiagRouteTrace = false;

// Upper bound for keeping the Loading screen while a local world start is still in flight (see tickLocalLaunch).
constexpr double kLocalLaunchMaxWaitSec = 60.0;

bool isSuppressibleMenuScreen(std::string_view s) noexcept {
    // CRITICAL: Never cancel BeforeUIRenderEvent on progress/loading screens!
    // Bedrock's world_loading_progress_screen requires vanilla ScreenView::render to advance
    // local server connection & level join. Loading screens are overlaid in AfterUIRenderEvent instead.
    return isStartScreenName(s) || s == "pause_screen" || isDisconnectScreenName(s);
}

bool isSameSuppressibleScreen(std::string_view a, std::string_view b) noexcept {
    if (a.empty() || b.empty()) return false;
    if (a == b) return true;
    if (isStartScreenName(a) && isStartScreenName(b)) return true;
    if (isDisconnectScreenName(a) && isDisconnectScreenName(b)) return true;
    if (isProgressScreenName(a) && isProgressScreenName(b)) return true;
    return false;
}

bool isContainerScreenName(std::string_view s) noexcept {
    return s == "inventory_screen" || s == "small_chest_screen" || s == "large_chest_screen"
        || s == "ender_chest_screen" || s == "shulker_box_screen" || s == "barrel_screen"
        || s == "crafting_screen" || s == "furnace_screen" || s == "blast_furnace_screen"
        || s == "smoker_screen" || s == "anvil_screen" || s == "enchanting_screen"
        || s == "brewing_stand_screen" || s == "hopper_screen" || s == "dispenser_screen"
        || s == "dropper_screen" || s == "smithing_table_screen" || s == "grindstone_screen"
        || s == "stonecutter_screen" || s == "loom_screen" || s == "cartography_screen"
        || s == "beacon_screen" || s == "trade_screen" || s == "horse_screen";
}

struct EffectiveScreenState {
    std::string effectiveScreen;
    bool        hasStartScene{false};
    bool        hasPauseScene{false};
    bool        hasChatScene{false}; // drawn over the HUD; the HUD stays the effective screen
    bool        hasDisconnectScene{false};
    bool        hasHudScene{false};
    bool        hasProgressScene{false};
    bool        hasBlockingModal{false};
    bool        isDeath{false};
};

// Walk Bedrock's live scene stack TOP-DOWN (topDown = true!) with full SceneType and ClientInstance fallbacks.
bool isLocalPlayerDead(ClientInstance& client) noexcept;

EffectiveScreenState resolveEffectiveScreenState(ClientInstance& client, std::string_view fallbackView = {}) noexcept {
    EffectiveScreenState out;
    auto hasTypeBit = [](::ui::SceneType st, ::ui::SceneType bit) noexcept -> bool {
        return (static_cast<uint32_t>(st) & static_cast<uint32_t>(bit)) != 0u;
    };

    try {
        client.forEachScreenConst(
            [&](AbstractScene const& scene) -> bool {
                try {
                    if (scene.isExiting() || scene.isTerminating()) return true;
                    std::string name = scene.getScreenName();
                    if (name.empty()) name = scene.getRawScreenName();
                    ::ui::SceneType const st = scene.getSceneType();

                    bool const isStart = isStartScreenName(name) || hasTypeBit(st, ::ui::SceneType::StartMenuScene);
                    bool const isPause = (name == "pause_screen") || hasTypeBit(st, ::ui::SceneType::PauseScene);
                    bool const isHud   = (name == "hud_screen") || hasTypeBit(st, ::ui::SceneType::HudScene);
                    bool const isProg  = isProgressScreenName(name) || hasTypeBit(st, ::ui::SceneType::ProgressScene);
                    bool const isDisc  = isDisconnectScreenName(name);

                    if (isStart) out.hasStartScene = true;
                    if (isPause) out.hasPauseScene = true;
                    if (isHud) out.hasHudScene = true;
                    if (name == "chat_screen") out.hasChatScene = true;
                    if (isProg) out.hasProgressScene = true;
                    if (isDisc) out.hasDisconnectScene = true;

                    if (!out.effectiveScreen.empty()) return true;

                    bool const knownBase = isStart || isPause || isHud || isProg || isDisc;
                    bool const skipAsOverlay = scene.ignoreAsTop() || isNonBlockingOverlayScreenName(name)
                                            || (!knownBase && !scene.absorbsInput() && !scene.isShowingMenu() && !scene.isModal());
                    if (skipAsOverlay) return true;

                    if (isProg) {
                        out.effectiveScreen = name.empty() ? "progress_screen" : name;
                    } else if (isDisc) {
                        out.effectiveScreen = "disconnect_screen";
                    } else if (isPause) {
                        out.effectiveScreen = "pause_screen";
                    } else if (isStart) {
                        out.effectiveScreen = "start_screen";
                    } else if (isHud) {
                        out.effectiveScreen = "hud_screen";
                    } else if (!name.empty()) {
                        out.effectiveScreen = name;
                    }

                    if (!knownBase && (scene.isModal() || scene.absorbsInput())) {
                        out.hasBlockingModal = true;
                    }
                } catch (...) {
                }
                return true;
            },
            true // CRITICAL: topDown = true so topmost foreground scene wins!
        );
    } catch (...) {
    }

    auto considerCandidate = [&](std::string_view cand) {
        if (cand.empty() || isNonBlockingOverlayScreenName(cand)) return;
        if (isStartScreenName(cand)) out.hasStartScene = true;
        if (cand == "pause_screen") out.hasPauseScene = true;
        if (cand == "hud_screen") out.hasHudScene = true;
        if (isProgressScreenName(cand)) out.hasProgressScene = true;
        if (isDisconnectScreenName(cand)) out.hasDisconnectScene = true;
        if (out.effectiveScreen.empty()) {
            out.effectiveScreen = std::string(cand);
        }
    };

    if (out.effectiveScreen.empty()) {
        try { considerCandidate(client.getScreenName()); } catch (...) {}
    }
    if (out.effectiveScreen.empty()) {
        try { considerCandidate(client.getTopScreenName()); } catch (...) {}
    }
    if (out.effectiveScreen.empty()) {
        try {
            ::ui::SceneType const topSt = client.getTopSceneType();
            if (hasTypeBit(topSt, ::ui::SceneType::ProgressScene)) considerCandidate("progress_screen");
            else if (hasTypeBit(topSt, ::ui::SceneType::PauseScene)) considerCandidate("pause_screen");
            else if (hasTypeBit(topSt, ::ui::SceneType::StartMenuScene)) considerCandidate("start_screen");
            else if (hasTypeBit(topSt, ::ui::SceneType::HudScene)) considerCandidate("hud_screen");
        } catch (...) {
        }
    }
    if (out.effectiveScreen.empty()) {
        if (out.hasProgressScene) out.effectiveScreen = "progress_screen";
        else if (out.hasDisconnectScene) out.effectiveScreen = "disconnect_screen";
        else if (out.hasPauseScene) out.effectiveScreen = "pause_screen";
        else if (out.hasStartScene) out.effectiveScreen = "start_screen";
        else if (out.hasHudScene) out.effectiveScreen = "hud_screen";
    }
    if (out.effectiveScreen.empty()) {
        considerCandidate(fallbackView);
    }

    // Authoritative ClientInstance state flags for progress/loading & blocking modals
    try {
        // Bedrock's saving / loading screen keeps drawing on top for ~0.4s after its scene starts exiting
        // (skipped above), while the router still reports it as current (route trace 2026-12-10). Keep it a
        // progress screen until the router moves on, so the Java title is not shown under it.
        if (JavaUIMod::instance().isProgressRouteCurrent()
            && (out.effectiveScreen.empty() || isStartScreenName(out.effectiveScreen) || out.effectiveScreen == "hud_screen")) {
            out.hasProgressScene = true;
            out.effectiveScreen  = "progress_screen";
        }
        if (client.isShowingProgressScreen() || client.isShowingLoadingScreen()) {
            out.hasProgressScene = true;
            if (out.effectiveScreen.empty() || out.effectiveScreen == "hud_screen") {
                out.effectiveScreen = "progress_screen";
            }
        }
        out.isDeath = JavaUIMod::instance().isPlayerDeadCached();
        if (out.isDeath || client.isInBedScreen() || client.isShowingServerForm()) {
            out.hasBlockingModal = true;
        }
    } catch (...) {
    }
    return out;
}

// Bedrock 1.26 shows death as an OreUI overlay route ("/gameplay/death"): isInDeathScreen() / isShowingDeathScreen()
// stayed false and the scene stack never changed while dead (2026-12-07 logs), so the player's own state decides.
// Client thread only: the player's components change during respawn, so render threads read mPlayerDead instead.
bool isLocalPlayerDead(ClientInstance& client) noexcept {
    try {
        if (client.isInDeathScreen() || client.isShowingDeathScreen()) return true;
        if (auto* lp = client.getLocalPlayer()) return lp->isDead();
    } catch (...) {
    }
    return false;
}

bool computeHudActive(ClientInstance& client, EffectiveScreenState const& state) noexcept {
    try {
        bool const hudScreenActive = (state.effectiveScreen == "hud_screen")
                                  || (state.hasHudScene && !state.hasBlockingModal && !state.hasPauseScene
                                      && !state.hasProgressScene && !state.hasStartScene && !state.hasDisconnectScene);
        return client.isPlaying() && hudScreenActive && !state.hasBlockingModal && !state.hasProgressScene
            && client.isInWorldAndNotShowingAnyMenuScreens() && !client.isShowingMenu()
            && !client.isShowingPauseScreen() && !client.isInDeathScreen() && !client.isShowingDeathScreen()
            && !client.isInBedScreen() && !client.isShowingServerForm() && !client.isShowingProgressScreen()
            && !client.isShowingLoadingScreen();
    } catch (...) {
        return false;
    }
}

// Hides / shows a whole screen view's drawing while keeping its ScreenView::render (and logic) running.
void setRootHidden(ScreenView& view, bool hide) noexcept {
    try {
        auto const& tree = static_cast<std::unique_ptr<VisualTree> const&>(view.mVisualTree);
        if (!tree) return;
        auto const& root = static_cast<std::shared_ptr<UIControl> const&>(tree->mRootControl);
        if (!root) return;
        ::ui::VisibilityFlag const target = hide ? ::ui::VisibilityFlag::None : ::ui::VisibilityFlag::All;
        if (root->mVisible != target) root->mVisible = target;
    } catch (...) {
    }
}

struct ControlAccess {
    static std::string const& name(UIControl const& c) { return raw(c.mName); }
    static std::vector<std::shared_ptr<UIControl>> const& children(UIControl const& c) {
        return raw(c.mChildren);
    }
    static auto parent(UIControl const& c) { return raw(c.mParent).lock(); }
    static bool isVisible(UIControl const& c) { return c.mVisible == ::ui::VisibilityFlag::All; }
    static void setVisible(UIControl& c, bool on) {
        auto const target = on ? ::ui::VisibilityFlag::All : ::ui::VisibilityFlag::None;
        if (c.mVisible != target) c.mVisible = target;
    }
};
ProgressPanelHider<UIControl, ControlAccess> progressHider; // render thread only

std::shared_ptr<UIControl> viewRoot(ScreenView& view) noexcept {
    try {
        auto const& tree = raw(view.mVisualTree);
        if (!tree) return {};
        return raw(tree->mRootControl);
    } catch (...) {
        return {};
    }
}

char const* screenIdName(ui::MenuScreenId id) noexcept {
    switch (id) {
    case ui::MenuScreenId::Title: return "Title";
    case ui::MenuScreenId::Worlds: return "Worlds";
    case ui::MenuScreenId::Servers: return "Servers";
    case ui::MenuScreenId::DirectConnect: return "DirectConnect";
    case ui::MenuScreenId::AddServer: return "AddServer";
    case ui::MenuScreenId::Pause: return "Pause";
    case ui::MenuScreenId::OptionsHub: return "OptionsHub";
    case ui::MenuScreenId::OptionsCategory: return "OptionsCategory";
    case ui::MenuScreenId::Loading: return "Loading";
    case ui::MenuScreenId::Disconnect: return "Disconnect";
    case ui::MenuScreenId::Death: return "Death";
    case ui::MenuScreenId::CreateWorld: return "CreateWorld";
    case ui::MenuScreenId::FlatCustomize: return "FlatCustomize";
    case ui::MenuScreenId::FlatPresets: return "FlatPresets";
    case ui::MenuScreenId::ResourcePacks: return "ResourcePacks";
    case ui::MenuScreenId::None:
    default: return "None";
    }
}

// Only the view currently rendering on this thread may claim a hover control.
thread_local TooltipPass tooltipPass;
thread_local ScreenController const* tooltipScreen = nullptr;

struct ModHookGuard {
    ModHookGuard() noexcept { JavaUIMod::instance().enterHook(); }
    ~ModHookGuard() noexcept { JavaUIMod::instance().leaveHook(); }
};

LL_TYPE_INSTANCE_HOOK(
    JavaUIClientUpdateHook,
    ll::memory::HookPriority::Normal,
    ClientInstance,
    &ClientInstance::$update,
    bool,
    bool isInitFinished,
    bool allowGameUpdate
) {
    ModHookGuard guard;
    bool         res = origin(isInitFinished, allowGameUpdate);
    if (isInitFinished) {
        JavaUIMod::instance().onClientUpdate(*this);
    }
    return res;
}

LL_TYPE_INSTANCE_HOOK(
    JavaUIGrabMouseHook,
    ll::memory::HookPriority::Normal,
    ClientInstance,
    &ClientInstance::$grabMouse,
    void
) {
    ModHookGuard guard;
    if (JavaUIMod::instance().onGrabMouse(*this)) {
        return; // Keep cursor free while JavaUI interactive menu overlay is active
    }
    origin();
}

LL_TYPE_INSTANCE_HOOK(
    JavaUIHudTickHook,
    ll::memory::HookPriority::Normal,
    HudScreenController,
    &HudScreenController::$tick,
    ::ui::DirtyFlag
) {
    ModHookGuard guard;
    JavaUIMod::instance().onHudControllerOpen(this);
    return origin();
}

// "font_type": "javaui" in our UI pack: the fonts NativeRenderer draws the menus with. Bedrock has no name for its
// unicode font, and its default one falls back to the smooth font for Japanese and Chinese.
LL_TYPE_INSTANCE_HOOK(
    JavaUIFontTypeHook,
    ll::memory::HookPriority::Normal,
    FontRepository,
    &FontRepository::getFontFromFontType,
    ::FontHandle,
    ::std::string const& fontType
) {
    ModHookGuard guard;
    if (fontType != "javaui") return origin(fontType);
    static std::string const kDefault = "default";
    ::FontHandle handle = origin(kDefault);
    try {
        auto const& unicode = raw(this->mUnicodeFontHandle);
        if (uiLang() != UiLang::En && raw(unicode.mDefaultFont)) {
            raw(handle.mFontRepository) = raw(unicode.mFontRepository);
            raw(handle.mDefaultFont)    = raw(unicode.mDefaultFont);
            raw(handle.mFontId)         = raw(unicode.mFontId);
            raw(handle.mIsDummyHandle)  = raw(unicode.mIsDummyHandle);
        }
    } catch (...) {
    }
    return handle;
}

LL_TYPE_INSTANCE_HOOK(
    JavaUIHoverTextHook,
    ll::memory::HookPriority::Normal,
    HoverTextRenderer,
    &HoverTextRenderer::$render,
    void,
    MinecraftUIRenderContext& ctx,
    IClientInstance& client,
    UIControl& owner,
    int layer
) {
    ModHookGuard guard;
    if (!JavaUIMod::instance().renderContainerTooltip(ctx, owner)) origin(ctx, client, owner, layer);
}

// OreUI (Gameface) scenes are drawn by OreUI::Scene::render, outside the ScreenView render events, so the
// post-exit Play screen ("ui://./hbui/index.html") cannot be covered from BeforeUIRender / AfterUIRender: it
// is composited on top. While leaving a world (bounded by the return-to-title window) its drawing is skipped.
LL_TYPE_INSTANCE_HOOK(
    JavaUIOreUISceneRenderHook,
    ll::memory::HookPriority::Normal,
    OreUI::Scene,
    &OreUI::Scene::$render,
    void,
    ::ScreenContext&            screenContext,
    ::FrameRenderObject const& renderObj
) {
    ModHookGuard guard;
    if (JavaUIMod::instance().shouldHideOreUIScene()) return;
    origin(screenContext, renderObj);
}

// ---- DIAGNOSTIC route trace (kDiagRouteTrace). Never alters Bedrock's behaviour. ----
std::string describeRouterLocation(std::optional<OreUI::RouterLocation> const& loc) {
    if (!loc.has_value()) return "<none>";
    std::string out = "'" + raw(loc->mPath) + "'";
    if (raw(loc->mUrl) != raw(loc->mPath)) out += " url='" + raw(loc->mUrl) + "'";
    if (!raw(loc->mQuery).empty()) out += " q='" + raw(loc->mQuery) + "'";
    out += " mode=" + std::to_string(static_cast<int>(loc->mMode));
    out += " type=" + std::to_string(static_cast<int>(loc->mType));
    out += loc->mScene.expired() ? " scene=expired" : " scene=live";
    return out;
}

void traceRoute(std::string text) noexcept {
    if (!kDiagRouteTrace) return;
    try {
        text += " tid=" + std::to_string(GetCurrentThreadId());
        JavaUIMod::instance().traceLine(text);
    } catch (...) {
    }
}

LL_TYPE_INSTANCE_HOOK(
    JavaUIRouterOnChangeHook,
    ll::memory::HookPriority::Normal,
    OreUI::Router,
    &OreUI::Router::_onChange,
    void,
    ::std::optional<::OreUI::RouterLocation> const& oldLocation,
    ::std::optional<::OreUI::RouterLocation> const& currentLocation
) {
    ModHookGuard guard;
    if (kDiagRouteTrace) {
        try {
            traceRoute("route change: " + describeRouterLocation(oldLocation) + " -> " + describeRouterLocation(currentLocation));
        } catch (...) {
        }
    }
    try {
        JavaUIMod::instance().onRouteChanged(currentLocation.has_value() ? std::string(raw(currentLocation->mPath)) : std::string());
    } catch (...) {
    }
    origin(oldLocation, currentLocation);
}

LL_TYPE_INSTANCE_HOOK(
    JavaUIRouterPushHook,
    ll::memory::HookPriority::Normal,
    OreUI::Router,
    &OreUI::Router::_pushRoute,
    bool,
    ::std::string const&            route,
    ::OreUI::Router::RouterPushMode mode
) {
    ModHookGuard guard;
    std::string routeCopy;
    try {
        routeCopy = route;
    } catch (...) {
    }
    // Reported as opened so callers take their normal path; the route simply never exists.
    // Blocked pushes are logged (once) by shouldBlockRoutePush, not here: the death push repeats every frame.
    if (JavaUIMod::instance().shouldBlockRoutePush(routeCopy)) return true;
    try {
        traceRoute("route push: '" + routeCopy + "' mode=" + std::to_string(static_cast<int>(mode)));
    } catch (...) {
    }
    bool const res = origin(route, mode);
    try {
        traceRoute("route push done: '" + routeCopy + "' -> " + (res ? "1" : "0"));
    } catch (...) {
    }
    return res;
}

LL_TYPE_INSTANCE_HOOK(
    JavaUIRouterGoBackHook,
    ll::memory::HookPriority::Normal,
    OreUI::Router,
    &OreUI::Router::goBack,
    void
) {
    ModHookGuard guard;
    std::string path;
    try {
        if (auto loc = getCurrentLocation()) path = raw(loc->mPath);
    } catch (...) {
    }
    traceRoute("route goBack (current='" + path + "')");
    if (JavaUIMod::instance().shouldSkipRouterGoBack(path)) return;
    origin();
}

LL_TYPE_INSTANCE_HOOK(
    JavaUIRouterReplaceHook,
    ll::memory::HookPriority::Normal,
    OreUI::Router,
    &OreUI::Router::replaceRoute,
    bool,
    ::std::string const& route
) {
    ModHookGuard guard;
    std::string routeCopy;
    try {
        routeCopy = route;
        traceRoute("route replace: '" + routeCopy + "'");
    } catch (...) {
    }
    bool const res = origin(route);
    try {
        traceRoute("route replace done: '" + routeCopy + "' -> " + (res ? "1" : "0"));
    } catch (...) {
    }
    return res;
}

// Captures the server's kick / refusal reason so the Java DisconnectedScreen can show it.
// Runs on the network thread: only copies the payload, never touches UI state.
LL_TYPE_INSTANCE_HOOK(
    JavaUIDisconnectPacketReadHook,
    ll::memory::HookPriority::Normal,
    DisconnectPacket,
    &DisconnectPacket::$read,
    ::Bedrock::Result<void>,
    ::ReadOnlyBinaryStream&        stream,
    ::cereal::ReflectionCtx const& reflectionCtx
) {
    ModHookGuard guard;
    auto         res = origin(stream, reflectionCtx);
    if (res.has_value()) {
        try {
            std::string message;
            if (auto const* msgs = std::get_if<::DisconnectPacketMessages>(&raw(mMessages))) {
                message = raw(msgs->mMessage);
            }
            JavaUIMod::instance().onDisconnectPacket(static_cast<int>(mReason), std::move(message));
        } catch (...) {
        }
    }
    return res;
}

// JavaUI's own screens follow Bedrock's in-game language ("ja_JP", "zh_CN", ...).
std::optional<UiLang> readBedrockUiLang() noexcept {
    try {
        auto loc = getI18n().getCurrentLanguage().get();
        if (loc) return uiLangFromCode(raw(loc->mCode));
    } catch (...) {
    }
    return std::nullopt;
}

// Bedrock text for a loc-key disconnect message ("%disconnectionScreen.serverFull"); plain text is kept.
std::string localizeDisconnectMessage(std::string const& message) noexcept {
    try {
        std::string_view const key = disconnectMessageLocKey(message);
        if (key.empty()) return message;
        auto&             i18n = getI18n();
        std::string const keyStr(key);
        std::string       out = i18n.get(keyStr, i18n.getCurrentLanguage().get());
        if (!out.empty() && out != keyStr) return out;
    } catch (...) {
    }
    return message;
}

} // namespace

struct JavaUIMod::HttpProbeGuard {
    ::Bedrock::PubSub::Subscription sub;
    explicit HttpProbeGuard(::ServerLocator& loc) : sub(loc.acquireHttpProbePermission()) {}
};

namespace {

bool parsePlayerCountText(std::string_view text, int& outOnline, int& outMax) noexcept {
    // Handles formats like "3", "3/100", "3 / 100"
    auto readDigits = [&](size_t& pos, int& val) -> bool {
        while (pos < text.size() && (text[pos] == ' ' || text[pos] == '\t')) ++pos;
        if (pos >= text.size() || text[pos] < '0' || text[pos] > '9') return false;
        int acc = 0;
        while (pos < text.size() && text[pos] >= '0' && text[pos] <= '9') {
            acc = acc * 10 + (text[pos] - '0');
            ++pos;
        }
        val = acc;
        return true;
    };
    size_t pos = 0;
    int    a   = 0;
    if (!readDigits(pos, a)) return false;
    outOnline = a;
    while (pos < text.size() && (text[pos] == ' ' || text[pos] == '\t')) ++pos;
    if (pos < text.size() && text[pos] == '/') {
        ++pos;
        int b = 0;
        if (readDigits(pos, b)) outMax = b;
    }
    return true;
}

struct RawPortPair {
    uint32_t portV4{19132u};
    uint32_t portV6{19133u};
};

void invokeStartServerDiscovery(::ServerLocator& locator, uint32_t portV4, uint32_t portV6) noexcept {
    // PortPair has deleted/unexported constructors in SDK headers, but its ABI layout is two uint32_t ports (8 bytes).
    using RawStartDiscoveryFn = void (::ServerLocator::*)(RawPortPair);
    auto fn                   = reinterpret_cast<RawStartDiscoveryFn>(&::ServerLocator::startServerDiscovery);
    (locator.*fn)(RawPortPair{portV4, portV6});
}

bool isPlaceholderServerText(std::string_view s) noexcept {
    if (s.empty()) return true;
    if (s == "Locating server" || s == "Locating server..." || s == "Pinging..."
        || s == "\xE3\x82\xB5\xE3\x83\xBC\xE3\x83\x90\xE3\x83\xBC\xE3\x82\x92\xE6\xA4\x9C\xE7\xB4\xA2\xE4\xB8\xAD" // サーバーを検索中
        || s == "\xE3\x82\xB5\xE3\x83\xBC\xE3\x83\x90\xE3\x83\xBC\xE3\x82\x92\xE6\x8E\xA2\xE3\x81\x97\xE3\x81\xA6\xE3\x81\x84\xE3\x81\xBE\xE3\x81\x99") {
        return true;
    }
    if (s.find(' ') == std::string_view::npos && s.find('.') != std::string_view::npos) {
        if (s.starts_with("progressScreen.") || s.starts_with("menu.") || s.starts_with("multiplayer.")
            || s.starts_with("playscreen.") || s.starts_with("networkWorld.") || s.starts_with("gui.")) {
            return true;
        }
    }
    return false;
}

std::string toLowerAscii(std::string_view sv) {
    std::string out(sv);
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return out;
}

} // namespace

JavaUIMod& JavaUIMod::instance() noexcept {
    static JavaUIMod sInst;
    return sInst;
}

void JavaUIMod::logScreenTransitionIfChangedLocked(ui::MenuScreenId screen, std::string const& effectiveScreen) noexcept {
    if (screen == mLastLoggedScreen && effectiveScreen == mLastLoggedEffective) return;
    bool const leftLoading = (mLastLoggedScreen == ui::MenuScreenId::Loading && screen != ui::MenuScreenId::Loading);
    mServerMenuVisible.store(screen == ui::MenuScreenId::Disconnect || screen == ui::MenuScreenId::Servers,
                             std::memory_order_release);
    mLastLoggedScreen    = screen;
    mLastLoggedEffective = effectiveScreen;
    if (leftLoading) {
        mLoadingPanelHidden.store(false, std::memory_order_relaxed);
        int const hidden  = mLoadingPanelHiddenFrames.exchange(0, std::memory_order_relaxed);
        int const cubemap = mLoadingCubemapFrames.exchange(0, std::memory_order_relaxed);
        if (mMod && mConfig.verboseLog && hidden > 0) {
            // cubemap = Bedrock panorama frames drawn behind the translucent Java loading screen (0: nothing behind).
            mMod->getLogger().info("JavaUI: loading backdrop: panel_hidden={} cubemap={}", hidden, cubemap);
        }
    }
    if (mMod && mConfig.verboseLog) {
        mMod->getLogger().info("JavaUI: active screen={} effective='{}'", screenIdName(screen), effectiveScreen);
    }
    if (kDiagRouteTrace) {
        try {
            traceLine(std::string("screen: java=") + screenIdName(screen) + " effective='" + effectiveScreen + "'");
        } catch (...) {
        }
    }
}

bool JavaUIMod::load(ll::mod::NativeMod& self) noexcept {
    mMod          = &self;
    mConfigPath   = self.getConfigDir() / "config.json";
    mGameDataRoot = findGameComMojangRoot(self.getModDir());
    if constexpr (kDiagRouteTrace) mTracePath = self.getModDir() / "javaui-trace.log";
    traceLine("---- JavaUI load");

    bool deferMercury = true;
    bool configParsed = true;
    {
        std::lock_guard lock(mMutex);
        mConfig      = JavaUIConfig::loadFromFile(mConfigPath, &configParsed);
        deferMercury = mConfig.menu.deferToMercuryUI;
    }
    if (configParsed) {
        mConfig.saveToFile(mConfigPath);
    } else {
        // A hand-edited config that does not parse: keep it beside the defaults instead of overwriting it.
        std::error_code ec;
        auto const      kept = mConfigPath.parent_path() / L"config.json.broken";
        std::filesystem::copy_file(mConfigPath, kept, std::filesystem::copy_options::overwrite_existing, ec);
        self.getLogger().warn("JavaUI: config.json could not be read; defaults are used and the file was kept as config.json.broken");
    }

    // Keep the saved preference for when Classic returns.
    mStoredStyle = mConfig.uiStyle;
    mConfig.uiStyle = UiStyle::Modern_1_20_5;
    bool const mercuryPresent = (GetModuleHandleA("MercuryUI.dll") != nullptr);
    mMercuryDetected.store(mercuryPresent, std::memory_order_release);

    if (mercuryPresent) {
        self.getLogger().info(
            "JavaUI: MercuryUI detected. deferToMercuryUI={} (HUD, Tab, and Container modules remain active).",
            deferMercury ? "true" : "false"
        );
    }
    return true;
}

void JavaUIMod::noteExitViewLocked(
    std::string_view view,
    std::string_view effective,
    int              before,
    int              cancelled,
    int              after
) noexcept {
    try {
        if (!mConfig.verboseLog) return;
        for (auto& st : mExitViewStats) {
            if (st.view == view && st.effective == effective) {
                st.before += before;
                st.cancelled += cancelled;
                st.after += after;
                return;
            }
        }
        if (mExitViewStats.size() >= 16) return;
        mExitViewStats.push_back(ExitViewStat{std::string(view), std::string(effective), before, cancelled, after});
    } catch (...) {
    }
}

bool JavaUIMod::keepingJoinResultLocked() const noexcept {
    return mRouter && !mServerJoinAttempt && !mPendingReconnect && !mTemporaryVanillaReturn
        && !mRouter->isVanillaBypass() && mConfig.menu.replaceDisconnect && mConfig.menu.replaceLoadingScreen
        && (ui::keepJoinResult(mRouter->currentScreen(), mJoinCleanupPending.load(std::memory_order_acquire))
            || (steadyNowSec() < mLateTeardownUntilSec.load(std::memory_order_acquire)
                && ui::keepMenuDuringLateTeardown(mRouter->currentScreen()))
            || (mDeferredStart && mRouter->currentScreen() == ui::MenuScreenId::Loading));
}

bool JavaUIMod::joinTeardownBusy(ClientInstance& client, double nowSec) noexcept {
    try {
        if (client.isPlaying() || client.hasLevel()) return false;
        if (nowSec < mLateWaitUntilSec.load(std::memory_order_acquire) || nowSec < mLateTeardownUntilSec.load(std::memory_order_acquire)
            || mJoinCleanupPending.load(std::memory_order_acquire)) return true;
        std::lock_guard lock(mMutex);
        return nowSec < mCancelJoinUntilSec;
    } catch (...) {
        return false;
    }
}

void JavaUIMod::tickDeferredStart(ClientInstance& client, double nowSec) noexcept {
    bool launch = false;
    {
        std::lock_guard lock(mMutex);
        if (!mDeferredStart) return;
        launch = mDeferredStart->kind == PendingActionKind::LaunchWorld;
        if (mRouter) mRouter->beginLaunchTransition(nowSec, 3.0); // the Java loading screen stays up while it waits
    }
    bool const overdue = nowSec - mDeferredStartSinceSec > 12.0;
    if (!overdue && (joinTeardownBusy(client, nowSec) || (launch && !client.getMinecraftGame().canStartLocalServer()) || !isStartScreenName(resolveEffectiveScreenState(client).effectiveScreen))) return;
    std::optional<PendingAction> act;
    {
        std::lock_guard lock(mMutex);
        act.swap(mDeferredStart);
        mCancelJoinUntilSec = 0.0;
    }
    // When overdue, a cleanup still pending stays so: without it Bedrock would refuse every later start.
    if (act) act->waited = true;
    mLateWaitUntilSec.store(0.0, std::memory_order_release);
    mLateTeardownUntilSec.store(0.0, std::memory_order_release);
    if (mMod) mMod->getLogger().info("JavaUI: starting what was chosen during the join teardown ({:.1f}s)", nowSec - mDeferredStartSinceSec);
    if (act) enqueueAction(std::move(*act));
}

void JavaUIMod::failJoinWithoutEventLocked(double nowSec) noexcept {
    if (mMod) mMod->getLogger().info("JavaUI: server join ended without an answer from the server");
    try {
        mDisconnectText      = buildDisconnectText(DisconnectStage::Connecting, std::nullopt, "");
        mDisconnectText.body = std::string(tr("multiplayer.status.cannot_connect"));
        mPendingDisconnect   = mDisconnectText;
    } catch (...) {
    }
    mJoinCleanupPending.store(true, std::memory_order_release);
    mLastServerJoinFailed.store(true, std::memory_order_release);
    mLateJoinErrorUntilSec.store(nowSec + 30.0, std::memory_order_release);
    clearServerJoinAttemptLocked();
    mPendingReconnect.reset();
    mSessionReachedWorld            = false;
    mExitTransitionUntilSec         = 0.0;
    mReturnToTitleAfterExitUntilSec = nowSec + 10.0;
    mExitLastPopSec                 = 0.0;
    mExitPopRetries                 = 0;
    mObservedPostExitPlayView       = false;
    resetLoadingStateLocked(ui::LoadingContextKind::Server, nowSec);
    if (mRouter) {
        mRouter->clearLaunchTransition();
        mRouter->resetReturnToTitle();
        mRouter->openScreen(ui::MenuScreenId::Disconnect);
    }
    mOverlayOpen.store(false, std::memory_order_release);
}

// What covers Bedrock's post-exit Play screen: Java's DisconnectedScreen when a failed join / kick is pending,
// otherwise the "Saving world" screen.
void JavaUIMod::openPostExitCoverLocked(ui::LiveMenuContext& ctx, double nowSec) noexcept {
    if (!mRouter) return;
    if (mPendingDisconnect.has_value()) {
        ctx.disconnectTitle = mPendingDisconnect->title;
        ctx.disconnectBody  = mPendingDisconnect->body;
        if (mRouter->currentScreen() != ui::MenuScreenId::Disconnect) mRouter->openScreen(ui::MenuScreenId::Disconnect);
        return;
    }
    if (keepingJoinResultLocked()) {
        ctx.disconnectTitle = mDisconnectText.title;
        ctx.disconnectBody = mDisconnectText.body;
        ctx.loadingKind      = mLoadingKind; // Loading: a start that waits
        ctx.loadingPreparing = mLoadingKind == ui::LoadingContextKind::World;
        return;
    }
    if (nowSec < mCancelJoinUntilSec) {
        if (!ui::keepMenuDuringLateTeardown(mRouter->currentScreen())) mRouter->openScreen(ui::MenuScreenId::Servers);
        return;
    }
    ctx.loadingKind = ui::LoadingContextKind::Saving;
    if (mRouter->currentScreen() != ui::MenuScreenId::Loading) {
        resetLoadingStateLocked(ui::LoadingContextKind::Saving, nowSec);
        mRouter->openScreen(ui::MenuScreenId::Loading);
    }
}

void JavaUIMod::flushExitViewStatsLocked(char const* reason) noexcept {
    if (mExitViewStats.empty()) return;
    try {
        std::string line;
        for (auto const& st : mExitViewStats) {
            line += "[" + st.view + " | " + st.effective + " b=" + std::to_string(st.before)
                  + " c=" + std::to_string(st.cancelled) + " a=" + std::to_string(st.after) + "]";
        }
        if (mMod) {
            // Times in ms from the leave request: first / last OreUI frame skipped, and this flush.
            double const t0 = mExitStartSec.load(std::memory_order_relaxed);
            auto const   ms = [t0](double t) { return (t0 > 0.0 && t > 0.0) ? static_cast<long long>((t - t0) * 1000.0) : -1LL; };
            mMod->getLogger().info(
                "JavaUI: post-exit views ({}): {} oreui_hidden={} oreui_first_ms={} oreui_last_ms={} flush_ms={}",
                reason,
                line,
                mOreUIFramesHidden.exchange(0, std::memory_order_relaxed),
                ms(mOreUIFirstHiddenSec.exchange(0.0, std::memory_order_relaxed)),
                ms(mOreUILastHiddenSec.exchange(0.0, std::memory_order_relaxed)),
                ms(steadyNowSec())
            );
        }
    } catch (...) {
    }
    mExitViewStats.clear();
}

void JavaUIMod::traceLine(std::string_view text) noexcept {
    if constexpr (!kDiagRouteTrace) return;
    try {
        std::lock_guard lock(mTraceMutex);
        if (mTracePath.empty()) return;
        std::ofstream f(mTracePath, std::ios::app | std::ios::binary);
        if (!f) return;
        auto const now = std::chrono::system_clock::now();
        auto const t   = std::chrono::system_clock::to_time_t(now);
        auto const ms  = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000;
        std::tm    tmv{};
        localtime_s(&tmv, &t);
        char ts[32];
        std::snprintf(ts, sizeof(ts), "%02d:%02d:%02d.%03d ", tmv.tm_hour, tmv.tm_min, tmv.tm_sec, static_cast<int>(ms));
        f << ts << text << '\n';
        f.flush();
    } catch (...) {
    }
}

bool JavaUIMod::shouldBlockRoutePush(std::string_view route) noexcept {
    if (mShutdown.load(std::memory_order_acquire)) return false;
    try {
        // Both pushes precede ClientExitLevelEvent. Keep the save screen on the native stack.
        if (mRouteBlockingReady.load(std::memory_order_acquire)) {
            auto const path = route.substr(0, route.find('?'));
            if (path == "/disconnected") mDisconnectRouteSec.store(steadyNowSec(), std::memory_order_release);
            // First: a menu kept open for an ended join owns the routes, too. A new join closes this window.
            if (path == "/disconnected" && !mLastInGame.load(std::memory_order_relaxed)
                && steadyNowSec() < mLateJoinErrorUntilSec.load(std::memory_order_acquire)) {
                mLateTeardownUntilSec.store(steadyNowSec() + 3.0, std::memory_order_release);
                if (mMod) mMod->getLogger().info("JavaUI: ignored Bedrock's late error of an ended join");
                return true;
            }
            if (mOwnServerRoutes.load(std::memory_order_acquire) && (path == "/disconnected" || path == "/play/all")) {
                traceLine(path == "/disconnected" ? "route blocked: server disconnect" : "route blocked: server Play");
                return true;
            }
            if (path == "/settings/default" && mServerMenuVisible.load(std::memory_order_acquire)) {
                traceLine("route blocked: settings under server menu");
                return true;
            }
        }
        if (route.starts_with("/gameplay/death")) {
            if (mAllowDeathPushOnce.exchange(false, std::memory_order_acq_rel)) return false;
            if (!mRouteBlockingReady.load(std::memory_order_acquire) || !mBlockDeathRoute.load(std::memory_order_acquire)) {
                return false;
            }
            // Bedrock retries this push every frame while the player is dead: log only the first one.
            if (!mDeathRouteBlocked.exchange(true, std::memory_order_acq_rel)) {
                traceLine("route blocked: '" + std::string(route) + "' (Java death screen; retried every frame while dead)");
            }
            return true;
        }
        if (route.starts_with("/play")) {
            double const until = mBlockPlayRouteUntilSec.load(std::memory_order_acquire);
            if (until > 0.0 && steadyNowSec() < until) {
                mBlockPlayRouteUntilSec.store(0.0, std::memory_order_release); // once per leave
                traceLine("route blocked: '" + std::string(route) + "' (post-exit world list)");
                return true;
            }
        }
    } catch (...) {
    }
    return false;
}

void JavaUIMod::onRouteChanged(std::string path) noexcept {
    bool const prog = path.find("progress_screen") != std::string::npos;
    double const was = mProgressRouteSinceSec.load(std::memory_order_acquire);
    if (prog && was == 0.0) mProgressRouteSinceSec.store(steadyNowSec(), std::memory_order_release);
    else if (!prog && was != 0.0) mProgressRouteSinceSec.store(0.0, std::memory_order_release);
    bool const settings = path.starts_with("/settings") || path.starts_with("/oreui-settings");
    int        opened   = 1;
    int        current  = 2;
    if (settings) mSettingsHandoff.compare_exchange_strong(opened, 2, std::memory_order_acq_rel);
    else mSettingsHandoff.compare_exchange_strong(current, 3, std::memory_order_acq_rel);
}

bool JavaUIMod::isProgressRouteCurrent() const noexcept {
    double const since = mProgressRouteSinceSec.load(std::memory_order_acquire);
    // Bounded so a route change that never arrives cannot hold the Loading screen forever. World loads that
    // outlast this still show Bedrock's progress scene on the scene stack, which is handled separately.
    return since > 0.0 && (steadyNowSec() - since) < 120.0;
}

bool JavaUIMod::shouldSkipRouterGoBack(std::string const& currentPath) noexcept {
    if (!mDeathRouteBlocked.load(std::memory_order_acquire)) return false;
    // Only the goBack meant for the death overlay we never opened: the router is still on a legacy
    // "/__bedrock__/..." screen (the HUD). A goBack on a real OreUI screen goes through.
    if (!currentPath.starts_with("/__bedrock__/")) return false;
    mDeathRouteBlocked.store(false, std::memory_order_release);
    try {
        traceLine("route goBack skipped (death route was blocked; current='" + currentPath + "')");
    } catch (...) {
    }
    return true;
}

bool JavaUIMod::shouldHideOreUIScene() noexcept {
    if (mShutdown.load(std::memory_order_acquire)) return false;
    double const now   = steadyNowSec();
    double const until = mHideOreUIUntilSec.load(std::memory_order_acquire);
    if (until <= 0.0 || now >= until) {
        if (kHideOreUIAfterTitle && now < mHideOreUIGraceUntilSec.load(std::memory_order_acquire)) {
            mOreUIGraceFramesHidden.fetch_add(1, std::memory_order_relaxed);
            return true;
        }
        if (!kHideOreUIOutsideExit) return false;
        if (mDeathTakeover.load(std::memory_order_acquire)) return true;
        if (now < mHideOreUIForLaunchUntilSec.load(std::memory_order_acquire)) return true;
        return false;
    }
    if (mOreUIFramesHidden.fetch_add(1, std::memory_order_relaxed) == 0) mOreUIFirstHiddenSec.store(now, std::memory_order_relaxed);
    mOreUILastHiddenSec.store(now, std::memory_order_relaxed);
    return true;
}

bool JavaUIMod::isMenuTakeoverActiveLocked() const noexcept {
    if (!mConfig.enabled || !mConfig.menu.enabled) return false;
    if (mMercuryDetected.load(std::memory_order_acquire) && mConfig.menu.deferToMercuryUI) return false;
    return true;
}

bool JavaUIMod::shouldShowVanillaStatus() const noexcept {
    if (mShutdown.load(std::memory_order_acquire)) return true;
    std::lock_guard lock(mMutex);
    return !(mConfig.enabled && mConfig.hud.enabled && mConfig.hud.javaStatusBars);
}

bool JavaUIMod::shouldShowVanillaXp() const noexcept {
    if (mShutdown.load(std::memory_order_acquire)) return true;
    std::lock_guard lock(mMutex);
    return !(mConfig.enabled && mConfig.hud.enabled && mConfig.hud.javaXpBar);
}

bool JavaUIMod::shouldShowVanillaEffects() const noexcept {
    if (mShutdown.load(std::memory_order_acquire)) return true;
    std::lock_guard lock(mMutex);
    return !(mConfig.enabled && mConfig.hud.enabled && mConfig.hud.javaStatusEffects);
}

bool JavaUIMod::shouldShowVanillaBossbar() const noexcept {
    return true; // JavaUI has no source for boss data yet, so hiding Bedrock's bar would leave none at all
}

bool JavaUIMod::shouldShowVanillaScoreboard() const noexcept {
    if (mShutdown.load(std::memory_order_acquire)) return true;
    std::lock_guard lock(mMutex);
    return !(mConfig.enabled && mConfig.hud.enabled && mConfig.hud.javaScoreboard);
}

void JavaUIMod::enqueueAction(PendingAction act) {
    std::lock_guard lock(mActionMutex);
    mPendingActions.push_back(std::move(act));
}

void JavaUIMod::importExternalServersIfNeeded() {
    if (!mConfig.menu.autoImportServersTxt || mGameDataRoot.empty()) return;
    auto const extPath = mGameDataRoot / "minecraftpe" / "external_servers.txt";
    auto const parsed  = parseExternalServersTxt(extPath);
    if (parsed.empty()) return;

    bool added = false;
    for (auto const& sv : parsed) {
        bool exists = mConfig.isServerRemoved(sv);
        for (auto const& cur : mConfig.servers) {
            if (cur.host == sv.host && cur.port == sv.port) {
                exists = true;
                break;
            }
        }
        if (!exists) {
            mConfig.servers.push_back(sv);
            added = true;
        }
    }
    if (added) {
        enqueueAction(PendingAction{PendingActionKind::SaveConfig});
    }
}

void JavaUIMod::refreshWorldsAsync() {
    std::lock_guard guard(mScanMutex);
    if (mShutdown.load() || mGameDataRoot.empty()) return;
    // Coalesce refreshes without joining filesystem operations on the client tick.
    if (!mScanWorker.joinable()) {
        mScanWorker = std::jthread([this, dir = mGameDataRoot / "minecraftWorlds"](std::stop_token shutdown) {
            for (;;) {
                std::unique_lock lock(mScanMutex);
                mScanWake.wait(lock, shutdown, [this] { return mScanPending; });
                if (shutdown.stop_requested() || mShutdown.load()) return;
                mScanPending = false;
                auto cancel = mScanCancel.get_token();
                lock.unlock();
                try {
                    auto worlds = WorldScanner::scanDirectory(dir, cancel);
                    std::lock_guard uiLock(mMutex);
                    if (!cancel.stop_requested() && !mShutdown.load() && mRouter) {
                        mRouter->setWorlds(std::move(worlds));
                    }
                } catch (...) {
                    // Retain the previous list and allow the next refresh to retry.
                }
            }
        });
    }
    mScanCancel.request_stop();
    mScanCancel = std::stop_source{};
    mScanPending = true;
    mScanWake.notify_one();
}

void JavaUIMod::refreshServersAsync() {
    std::vector<SavedServer> copy;
    {
        std::lock_guard lock(mMutex);
        copy = mConfig.servers;
    }
    mPinger.pingAllAsync(copy);
}

void JavaUIMod::onHudControllerOpen(HudScreenController* ctrl) noexcept {
    if (mShutdown.load(std::memory_order_acquire) || !ctrl) return;
    if (mLastBoundHudCtrl.exchange(ctrl, std::memory_order_acq_rel) == ctrl) return;

    try {
        ctrl->bindBool(
            ::StringHash("#javaui_show_vanilla_status"),
            []() -> bool { return JavaUIMod::instance().shouldShowVanillaStatus(); },
            []() -> bool { return true; }
        );
        ctrl->bindBool(
            ::StringHash("#javaui_show_vanilla_xp"),
            []() -> bool { return JavaUIMod::instance().shouldShowVanillaXp(); },
            []() -> bool { return true; }
        );
        ctrl->bindBool(
            ::StringHash("#javaui_show_vanilla_effects"),
            []() -> bool { return JavaUIMod::instance().shouldShowVanillaEffects(); },
            []() -> bool { return true; }
        );
        ctrl->bindBool(
            ::StringHash("#javaui_show_vanilla_bossbar"),
            []() -> bool { return JavaUIMod::instance().shouldShowVanillaBossbar(); },
            []() -> bool { return true; }
        );
        ctrl->bindBool(
            ::StringHash("#javaui_show_vanilla_scoreboard"),
            []() -> bool { return JavaUIMod::instance().shouldShowVanillaScoreboard(); },
            []() -> bool { return true; }
        );
    } catch (...) {
    }
}

void JavaUIMod::resetLoadingStateLocked(ui::LoadingContextKind kind, double nowSec) noexcept {
    mLoadingKind            = kind;
    mLoadingStartSec        = nowSec;
    mLoadingSeed            = (++mLoadingSeedCounter) * 2654435761u + 17u;
    mLoadingMaxProgress     = -1.0f;
    mLoadingDisplayProgress = (kind == ui::LoadingContextKind::World) ? 0.0f : -1.0f;
    mLoadingSawProgress     = false;
    mBedrockProgress        = false;
    mJoinPopupOpen          = false;
    mJoinCoveredSinceSec    = -1.0;
    mLoadingTitle.clear();
    mLoadingMessage.clear();
}

void JavaUIMod::releaseBedrockServerLocator(ClientInstance* client) noexcept {
    try {
        mHttpProbeGuard.reset();
        if (mServerDiscoveryActive && client && client->isWorldSystemReady()) {
            auto& ws      = client->getWorldSystem();
            auto* extList = raw(ws.mModules).mExternalServerWorldList.get();
            if (extList) {
                extList->mServerLocator.stopServerDiscovery();
            }
        }
        mServerDiscoveryActive = false;
    } catch (...) {
        mServerDiscoveryActive = false;
    }
}

void JavaUIMod::syncBedrockServerLocator(ClientInstance& client, bool serversOpen, double nowSec) noexcept {
    if (!serversOpen) {
        if (mHttpProbeGuard || mServerDiscoveryActive) {
            releaseBedrockServerLocator(&client);
        }
        return;
    }

    try {
        if (!client.isWorldSystemReady()) return;
        auto& ws      = client.getWorldSystem();
        auto* extList = raw(ws.mModules).mExternalServerWorldList.get();
        if (!extList) return;

        auto& locator = extList->mServerLocator;

        // Hold HttpProbe permission subscription AND start server discovery while Multiplayer screen is open
        // so Bedrock's NetherNetServerLocator / RakNetServerLocator run their official pings.
        if (!mHttpProbeGuard) {
            mHttpProbeGuard = std::make_unique<HttpProbeGuard>(locator);
        }
        if (!mServerDiscoveryActive) {
            invokeStartServerDiscovery(locator, 19132u, 19133u);
            mServerDiscoveryActive = true;
        }

        // Trigger connectivity probes + register newly added JavaUI servers with Bedrock's ExternalServerWorldList.
        bool needProbe = false;
        std::vector<SavedServer> configuredServers;
        {
            std::lock_guard lock(mMutex);
            needProbe = mServersNeedProbe;
            if (needProbe) {
                mServersNeedProbe = false;
                configuredServers = mConfig.servers;
            }
        }

        auto& nwiList = raw(extList->mExternalServerWorldList);

        // Register each ExternalServer's AsynchronousIPResolver with ServerLocator so NetherNetServerLocator /
        // RakNetServerLocator actually enqueue their official discovery probes (just like vanilla's Servers tab).
        if (needProbe) {
            for (auto const& nwi : nwiList) {
                auto const& es = raw(nwi.mExternalServer);
                if (raw(es.mFutureIP).has_value()) {
                    try {
                        locator.addCustomServer(*raw(es.mFutureIP), static_cast<int>(es.port));
                    } catch (...) {
                    }
                }
            }
            extList->mLastUpdateMs     = 0.0;
            extList->mIsDirtyOperation = true;
            mLastBedrockDirtyKickSec   = nowSec;
        } else if ((nowSec - mLastBedrockDirtyKickSec) >= 0.5) {
            // Keep triggering ExternalServerWorldList refresh while Multiplayer screen is open so
            // async NetherNet/RakNet pong responses (MOTD + player count) are pulled into mExternalServerWorldList!
            extList->mLastUpdateMs     = 0.0;
            extList->mIsDirtyOperation = true;
            mLastBedrockDirtyKickSec   = nowSec;
        }

        if (needProbe && !configuredServers.empty()) {
            auto token = mAliveToken;
            for (auto const& sv : configuredServers) {
                std::string const hostLower = toLowerAscii(sv.host);
                bool              found     = false;
                for (auto const& nwi : nwiList) {
                    auto const& es = raw(nwi.mExternalServer);
                    if (toLowerAscii(raw(es.address)) == hostLower && static_cast<int>(es.port) == static_cast<int>(sv.port)) {
                        found = true;
                        break;
                    }
                }
                if (!found) {
                    try {
                        (void)extList->addExternalServerWorld(sv.name, sv.host, static_cast<int>(sv.port));
                    } catch (...) {
                    }
                }
                try {
                    locator.checkCanConnectToCustomServerAsync(
                        sv.host,
                        static_cast<int>(sv.port),
                        [this, token, host = sv.host, port = sv.port](::ServerConnectivityTestResult res) {
                            if (!token || !token->load(std::memory_order_acquire)) return;
                            if (kDiagRouteTrace && mMod) {
                                mMod->getLogger().info(
                                    "JavaUI: ServerLocator connectivity probe {}:{} -> {}",
                                    host,
                                    port,
                                    static_cast<int>(res)
                                );
                            }
                            if (res == ::ServerConnectivityTestResult::Passed) {
                                ServerPingResult pr;
                                pr.state     = ServerPingResult::State::Online;
                                pr.latencyMs = -1; // Connectivity confirmed without fake RTT
                                mPinger.setBedrockStatus(host, port, pr);
                            }
                        }
                    );
                } catch (...) {
                }
            }
        }

        if ((nowSec - mLastBedrockServerSyncSec) < 0.25) return;
        mLastBedrockServerSyncSec = nowSec;

        std::string summary;
        for (auto const& nwi : nwiList) {
            auto const& es   = raw(nwi.mExternalServer);
            std::string host = raw(es.address);
            int const   portI = es.port;
            if (host.empty() || portI <= 0 || portI > 65535) continue;
            uint16_t const port = static_cast<uint16_t>(portI);

            ::WorldInfo::Status const st     = nwi.mStatus;
            std::string               motd   = !isPlaceholderServerText(raw(nwi.mWorldName))
                                                 ? raw(nwi.mWorldName)
                                                 : (!isPlaceholderServerText(raw(es.title)) ? raw(es.title) : std::string{});
            std::string const         ver    = !isPlaceholderServerText(raw(nwi.mVersion))
                                                 ? raw(nwi.mVersion)
                                                 : (!isPlaceholderServerText(raw(es.version)) ? raw(es.version) : std::string{});
            int                       online = es.players;
            int                       maxP   = es.maxPlayers;
            if (online <= 0 && !raw(nwi.mPlayerCount).empty()) {
                (void)parsePlayerCountText(raw(nwi.mPlayerCount), online, maxP);
            }

            bool const isOnline = (st == ::WorldInfo::Status::Online) || (static_cast<int>(es.protocol) > 0)
                               || online > 0 || maxP > 0;
            if (isOnline) {
                ServerPingResult pr;
                pr.state         = ServerPingResult::State::Online;
                pr.latencyMs     = -1; // Omit synthetic ms when RTT is not provided by NetherNet HTTP probe
                pr.onlinePlayers = std::max(0, online);
                pr.maxPlayers    = std::max(0, maxP);
                pr.motdLine1     = motd;
                pr.versionName   = ver;
                mPinger.setBedrockStatus(host, port, pr);
            }

            if constexpr (kDiagRouteTrace) summary += host + ":" + std::to_string(port) + "(st=" + std::to_string(static_cast<int>(st))
                     + ",proto=" + std::to_string(static_cast<int>(es.protocol))
                     + ",p=" + std::to_string(online) + "/" + std::to_string(maxP)
                     + ",pc='" + raw(nwi.mPlayerCount) + "'"
                     + ",m='" + motd + "');";
        }

        if (kDiagRouteTrace && summary != mLastLoggedServerSync) {
            mLastLoggedServerSync = summary;
            if (mMod) {
                mMod->getLogger().info(
                    "JavaUI: Bedrock ExternalServerWorldList count={} [{}]",
                    nwiList.size(),
                    summary
                );
            }
        }
    } catch (...) {
    }
}

bool JavaUIMod::onGrabMouse(ClientInstance& /*client*/) noexcept {
    if (mShutdown.load(std::memory_order_acquire)) return false;
    return mOverlayOpen.load(std::memory_order_acquire);
}

void JavaUIMod::clearInputSuspend(ClientInstance& client) noexcept {
    if (mInputSuspended.exchange(false, std::memory_order_acq_rel)) {
        try {
            client.setSuspendInput(false);
            client.setSuspendDirectionalInput(false);
        } catch (...) {
        }
    }
    if (mInGamePauseRequested.exchange(false, std::memory_order_acq_rel)) {
        try {
            client.requestInGamePause(false);
        } catch (...) {
        }
    }
}

// Unified single source of truth for router state, called from onClientUpdate, BeforeUIRenderEvent, and AfterUIRenderEvent.
void JavaUIMod::syncRouterState(
    ClientInstance&      client,
    ui::LiveMenuContext& outCtx,
    double               nowSec,
    std::string_view     fallbackView
) noexcept {
    try {
        EffectiveScreenState const es       = resolveEffectiveScreenState(client, fallbackView);
        bool const                 inWorld  = client.isPlaying() || client.hasLevel();
        bool const                 hudClean = computeHudActive(client, es);

        mLastInGame.store(inWorld, std::memory_order_relaxed);
        mLastHudActive.store(hudClean, std::memory_order_relaxed);

        if (nowSec - mLastLangCheckSec >= 1.0 || nowSec < mLastLangCheckSec) {
            mLastLangCheckSec = nowSec;
            if (auto lang = readBedrockUiLang(); lang && *lang != uiLang()) {
                setUiLang(*lang);
                if (mMod) mMod->getLogger().info("JavaUI: UI language -> {}", static_cast<int>(*lang));
            }
        }
        bool abandonJoin = false;
        {
            // Router and join-attempt state are shared with the render/input callbacks: always under mMutex.
            std::lock_guard lock(mMutex);
            // Manual F9 hands the whole navigation stack to Bedrock. A temporary
            // settings handoff still needs the normal return-to-Java detection below.
            if (mRouter && mRouter->isVanillaBypass() && !mTemporaryVanillaReturn) {
                mOverlayOpen.store(false, std::memory_order_release);
                mOwnServerRoutes.store(false, std::memory_order_release);
                logScreenTransitionIfChangedLocked(ui::MenuScreenId::None, es.effectiveScreen);
                return;
            }
            bool const onJoinScreen = isServerJoinScreenName(es.effectiveScreen)
                || (mServerJoinAttempt && isProgressScreenName(es.effectiveScreen)
                    && es.effectiveScreen.find("saving") == std::string::npos);
            if (onJoinScreen) {
                mLastJoinScreenSeenSec = nowSec;
                mSessionReachedWorld   = false;
            } else if (hudClean) {
                mSessionReachedWorld = true;
            }
            if (onJoinScreen && mRouter && mServerJoinAttempt) {
                // Re-arm the launch guard while the joining progress screen is visible so a late
                // start_screen from a stalled pack download cannot hijack the join.
                mRouter->beginLaunchTransition(nowSec, kServerJoinLaunchGraceSec);
            }
            if (mServerJoinAttempt && isDialogScreenName(es.effectiveScreen)) {
                if (nowSec - mServerJoinAttempt->lastDialogSec > 1.0 && mMod) {
                    mMod->getLogger().info("JavaUI: Bedrock asks something while joining ('{}')", es.effectiveScreen);
                }
                // The join waits for the player, who may take any time to answer.
                mLoadingPanelHidden.store(false, std::memory_order_release);
                mServerJoinAttempt->lastDialogSec = nowSec;
                mServerJoinAttempt->startedAtSec  = nowSec;
                if (mRouter) mRouter->beginLaunchTransition(nowSec, kServerJoinLaunchGraceSec);
            } else if (onJoinScreen && mServerJoinAttempt.has_value()) {
                mServerJoinAttempt->lastJoinScreenSec = nowSec;
                // Bedrock's own screen is up, with its Cancel button: the packs may download for as long as they need.
                if (mBedrockProgress) mServerJoinAttempt->startedAtSec = nowSec;
            } else if (!inWorld && mServerJoinAttempt.has_value() && !mPendingReconnect && mRouter && mConfig.menu.replaceDisconnect
                       && isProgressScreenName(es.effectiveScreen) && nowSec - mLastJoinScreenSeenSec < 5.0) {
                // Only the "saving" screen gets here (see onJoinScreen): Bedrock is tearing the join down, and an
                // exit event would have cleared the attempt already.
                failJoinWithoutEventLocked(nowSec);
            } else if (!inWorld && mServerJoinAttempt.has_value() && !mPendingReconnect) { // else: still leaving the old world
                // A join that never reached the world must not pin Bedrock's "Saving world" screen.
                // start_screen is tolerated for a short hold after the last join-screen frame (pack download
                // hand-off, handled by the Title branch below); past that, Bedrock really fell back to title.
                double const lastSign = std::max(mServerJoinAttempt->startedAtSec, mServerJoinAttempt->lastJoinScreenSec);
                bool const   onStart  = isStartScreenName(es.effectiveScreen);
                bool const   expired  = (nowSec - mServerJoinAttempt->startedAtSec) > kServerJoinLaunchGraceSec;
                bool const   asked           = mServerJoinAttempt->lastDialogSec > mServerJoinAttempt->lastJoinScreenSec;
                bool const   startHoldLapsed = onStart
                                          && (nowSec - lastSign) > (asked ? kAfterDialogStartScreenHoldSec : kMidJoinStartScreenHoldSec);
                bool const   guardLapsed     = !onStart && mRouter && !mRouter->isLaunchTransitionActive(nowSec);
                if (expired || startHoldLapsed || guardLapsed) {
                    abandonJoin = true;
                    clearServerJoinAttemptLocked();
                    mPendingReconnect.reset();
                    mExitTransitionUntilSec         = 0.0;
                    mReturnToTitleAfterExitUntilSec = 0.0;
                    mObservedPostExitPlayView       = false;
                    if (mRouter) {
                        mRouter->clearLaunchTransition();
                        mRouter->resetReturnToTitle();
                        mRouter->openScreen(ui::MenuScreenId::Servers);
                    }
                }
            }
        }
        if (abandonJoin) {
            mOverlayOpen.store(true, std::memory_order_release);
        }

        outCtx.topScreenName = es.effectiveScreen;
        outCtx.inWorld       = inWorld;
        outCtx.isMultiplayer = client.isInMultiplayerGame() || client.isMultiPlayerClient();
        // LeviLamina tracks the in-process ServerInstance; it only has a level while this client hosts the world.
        outCtx.isLocalServer = ll::service::getLevel().has_value();

        bool shouldClearInput  = false;
        {
            std::lock_guard lock(mMutex);
            if (inWorld) mSessionRemote = outCtx.isMultiplayer && !outCtx.isLocalServer;
            bool const owned = mRouter && isMenuTakeoverActiveLocked() && !mRouter->isVanillaBypass()
                            && !mTemporaryVanillaReturn;
            bool const serverFlow = mServerJoinAttempt || mPendingDisconnect || keepingJoinResultLocked() || nowSec < mCancelJoinUntilSec
                                 || (inWorld && mSessionRemote && mSessionReachedWorld);
            mOwnServerRoutes.store(owned && mConfig.menu.replaceDisconnect && serverFlow, std::memory_order_release);
            if (!owned) mServerMenuVisible.store(false, std::memory_order_release);
            outCtx.disconnectTitle   = mDisconnectText.title;
            outCtx.disconnectBody    = mDisconnectText.body;
            outCtx.worldOrServerName = mLastSessionName;
            outCtx.loadingKind       = mLoadingKind;
            static std::string const kLanguageIcon      = findHbuiIcon("language");
            static std::string const kAccessibilityIcon = findHbuiIcon("accessibility");
            outCtx.languageIconPath      = kLanguageIcon;
            outCtx.accessibilityIconPath = kAccessibilityIcon;
            outCtx.packLiveReload        = PackBridge::ppoRestackFunction() != nullptr;
            if constexpr (kDiagRouteTrace) {
                // DIAGNOSTIC (2026-12-10): which Bedrock background views draw in each phase (panorama during
                // "Saving world" after the level is gone). 1 title, 2 saving with level, 3 saving without level.
                int phase = 0;
                if (mRouter && mRouter->currentScreen() == ui::MenuScreenId::Title) phase = 1;
                else if (mRouter && mRouter->currentScreen() == ui::MenuScreenId::Loading
                         && mLoadingKind == ui::LoadingContextKind::Saving) {
                    phase = inWorld ? 2 : 3;
                } else if (mRouter && mRouter->currentScreen() == ui::MenuScreenId::Loading
                           && mLoadingKind == ui::LoadingContextKind::World && !inWorld
                           && isProgressScreenName(es.effectiveScreen)) {
                    phase = 4; // entering a world: the panorama is visible here (user report 2026-12-10)
                }
                // Panorama resource state (CubemapBackgroundResources): logged on every phase change and every
                // 0.1s in phases 3 / 4, to see whether the panorama is reloading or fading in after a world exit.
                auto logCubemap = [&](int ph) {
                    try {
                        auto  res = client.getMinecraftGame().getCubemapBackgroundResources();
                        auto* cr  = res.get().get();
                        if (!cr) return;
                        mce::Color const& fade = cr->mFadeInColor;
                        char buf[200];
                        std::snprintf(
                            buf,
                            sizeof(buf),
                            "bg cubemap ph=%d refs=%d primaryUnloaded=%d pendingRecreate=%d type=%d vanilla=%d fade=(%.2f,%.2f,%.2f,%.2f)",
                            ph,
                            static_cast<int>(cr->mTextureRefCount),
                            cr->mPrimaryClientUnloaded ? 1 : 0,
                            cr->mPendingRecreateCubemap ? 1 : 0,
                            static_cast<int>(static_cast<::CubemapBackgroundResources::CubemapType>(cr->mCubemapType)),
                            cr->mIsVanillaCubemap ? 1 : 0,
                            fade.r,
                            fade.g,
                            fade.b,
                            fade.a
                        );
                        traceLine(buf);
                    } catch (...) {
                    }
                    // The panorama scene itself: fade state and the address of its render() (vtable slot 19),
                    // so the draw condition can be read from the game code.
                    try {
                        client.forEachScreenConst(
                            [&](AbstractScene const& s) -> bool {
                                std::string name;
                                try {
                                    name = s.getScreenName();
                                } catch (...) {
                                }
                                if (name != "cubemap_background_screen") return true;
                                auto const& cs   = static_cast<::CubemapBackgroundScreen const&>(static_cast<::BaseScreen const&>(s));
                                auto const  exe  = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
                                auto const  vtbl = *reinterpret_cast<uintptr_t const* const*>(&s);
                                char buf[200];
                                std::snprintf(
                                    buf,
                                    sizeof(buf),
                                    "bg cubemap scene ph=%d fading=%d accum=%.3f flushable=%d render_rva=0x%llx vtbl_rva=0x%llx",
                                    ph,
                                    cs.mIsFading ? 1 : 0,
                                    static_cast<double>(static_cast<float>(cs.mAccumulatedTime)),
                                    cs.mFlushable ? 1 : 0,
                                    static_cast<unsigned long long>(vtbl[19] - exe),
                                    static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(vtbl) - exe)
                                );
                                traceLine(buf);
                                return false;
                            },
                            true
                        );
                    } catch (...) {
                    }
                };
                if ((phase == 3 || phase == 4) && nowSec - mDiagCubemapSampleSec >= 0.1) {
                    mDiagCubemapSampleSec = nowSec;
                    logCubemap(phase);
                }
                int const prev = mDiagPhase.exchange(phase, std::memory_order_acq_rel);
                if (prev != phase) logCubemap(phase);
                if (prev != phase) {
                    int const cube  = mDiagCubemapFrames.exchange(0, std::memory_order_relaxed);
                    int const start = mDiagStartFrames.exchange(0, std::memory_order_relaxed);
                    double const dur = nowSec - mDiagPhaseSinceSec;
                    mDiagPhaseSinceSec = nowSec;
                    if (prev != 0) {
                        char buf[160];
                        std::snprintf(buf, sizeof(buf), "bg phase %d: %.2fs cubemap_views=%d start_screen_views=%d", prev, dur, cube, start);
                        traceLine(buf);
                        if (mMod) mMod->getLogger().info("JavaUI: {}", buf);
                    }
                    // The panorama is CubemapBackgroundScreen, a scene that raises no UI render events: list the
                    // whole scene stack (top first) with the flags that decide what draws below each scene.
                    if (phase != 0) {
                        std::string stack = "bg phase " + std::to_string(phase) + " stack:";
                        try {
                            client.forEachScreenConst(
                                [&](AbstractScene const& s) -> bool {
                                    try {
                                        std::string name = s.getScreenName();
                                        if (name.empty()) name = s.getRawScreenName();
                                        stack += " [" + name + " behind=" + (s.renderGameBehind() ? "1" : "0")
                                               + " topOnly=" + (s.renderOnlyWhenTopMost() ? "1" : "0")
                                               + " exiting=" + (s.isExiting() ? "1" : "0") + "]";
                                    } catch (...) {
                                    }
                                    return true;
                                },
                                true
                            );
                        } catch (...) {
                        }
                        traceLine(stack);
                    }
                }
            }
            outCtx.loadingSeed       = mLoadingSeed;
            outCtx.loadingTitle      = mLoadingTitle;
            outCtx.loadingMessage    = mLoadingMessage;
            if (mLoadingKind == ui::LoadingContextKind::World && mRouter && mRouter->currentScreen() == ui::MenuScreenId::Loading
                && (mDeferredStart || (!mLoadingSawProgress && !isProgressScreenName(es.effectiveScreen)))) {
                // (While a start waits, the progress screen is the one of the ended join.)
                // Java WorldOpenFlows shows "Preparing Resources..." before LevelLoadingScreen. Bedrock's
                // counterpart is the ~2s before its world-loading screen appears (route trace 2026-12-10).
                outCtx.loadingPreparing = true;
                outCtx.loadingProgress  = 0.0f;
            } else if (mLoadingKind == ui::LoadingContextKind::World && mRouter && mRouter->currentScreen() == ui::MenuScreenId::Loading) {
                if (!mLoadingSawProgress) {
                    // The terrain screen starts here, so its estimated bar starts from 0.
                    mLoadingSawProgress = true;
                    mLoadingStartSec    = nowSec;
                }
                if (mLoadingStartSec <= 0.0) mLoadingStartSec = nowSec;
                double const elapsed = std::max(0.0, nowSec - mLoadingStartSec);
                // Strictly monotonic single-pass curve (asymptotic to 95%, never loops back to 0%),
                // overridden immediately whenever Bedrock reports a higher real progress value.
                float const  estP    = std::min(0.95f, static_cast<float>(1.0 - std::exp(-elapsed / 1.6)));
                float const  cand    = std::max(mLoadingMaxProgress, estP);
                mLoadingDisplayProgress = std::max(mLoadingDisplayProgress, cand);
                outCtx.loadingProgress  = std::clamp(mLoadingDisplayProgress, 0.0f, 1.0f);
            } else {
                outCtx.loadingProgress = mLoadingMaxProgress;
            }
            if (!mRouter || !isMenuTakeoverActiveLocked()) {
                mOverlayOpen.store(false, std::memory_order_release);
                return;
            }

            // Track temporary vanilla transitions (Create New World / Vanilla Settings / Vanilla Pause)
            if (mTemporaryVanillaReturn && !isStartScreenName(es.effectiveScreen) && es.effectiveScreen != "pause_screen") {
                mSawNonStartSinceTempBypass = true;
            }
            if (mRouter->isVanillaBypass() && mTemporaryVanillaReturn && mSawNonStartSinceTempBypass
                && isStartScreenName(es.effectiveScreen)) {
                mTemporaryVanillaReturn     = false;
                mSawNonStartSinceTempBypass = false;
                mRouter->setVanillaBypass(false);
                // Back from Bedrock's Create New World / Edit World / settings: reopen the JavaUI screen they
                // were opened from instead of the title (2026-12-10 report).
                if (mRouter->restoreScreenAfterBypass()) mOverlayOpen.store(true, std::memory_order_release);
            }

            // The same in a world, where the settings close to the pause screen or the HUD and never to the title.
            if (mRouter->isVanillaBypass() && mTemporaryVanillaReturn && inWorld
                && mSettingsHandoff.load(std::memory_order_acquire) == 3
                && (es.effectiveScreen == "pause_screen" || es.effectiveScreen == "hud_screen"
                    || es.effectiveScreen == "in_game_play_screen")) {
                mSettingsHandoff.store(0, std::memory_order_release);
                mTemporaryVanillaReturn     = false;
                mSawNonStartSinceTempBypass = false;
                mRouter->setVanillaBypass(false);
                bool const restored = es.effectiveScreen != "in_game_play_screen" && mRouter->restoreScreenAfterBypass();
                if (restored) {
                    mOverlayOpen.store(true, std::memory_order_release);
                    if (es.effectiveScreen == "hud_screen") enqueueAction(PendingAction{PendingActionKind::PauseGame});
                    enqueueAction(PendingAction{PendingActionKind::ReadSettings});
                }
                if (mMod) {
                    mMod->getLogger().info(
                        "JavaUI: back from Bedrock settings (effective='{}', restored={})", es.effectiveScreen, restored
                    );
                }
            }

            // Bedrock's own pause menu was opened from Java's: Java takes over again once it is closed.
            if (mRouter->isVanillaBypass() && mTemporaryVanillaReturn && inWorld
                && mSettingsHandoff.load(std::memory_order_acquire) == 0) {
                if (es.effectiveScreen == "pause_screen") {
                    mSawPauseSinceTempBypass = true;
                } else if (es.effectiveScreen == "hud_screen" && mSawPauseSinceTempBypass) {
                    mTemporaryVanillaReturn     = false;
                    mSawNonStartSinceTempBypass = false;
                    mSawPauseSinceTempBypass    = false;
                    mRouter->setVanillaBypass(false);
                }
            }

            if (mRouter->isVanillaBypass()) {
                mOverlayOpen.store(false, std::memory_order_release);
                return;
            }

            // Java DeathScreen. Not while leaving the world (the exit path owns the screen then).
            bool const exiting = nowSec < mReturnToTitleAfterExitUntilSec;
            if (!es.isDeath) mDeathFallback = false;
            if (kJavaDeathScreenEnabled && es.isDeath && inWorld && mConfig.menu.replaceDeathScreen && !exiting
                && !mDeathFallback) {
                if (mRouter->currentScreen() != ui::MenuScreenId::Death) {
                    mRouter->openScreen(ui::MenuScreenId::Death);
                    mDeathOpenedSec = nowSec;
                    mDeathDrawFrames.store(0, std::memory_order_relaxed);
                }
                outCtx.deathHardcore   = mDeathHardcore.load(std::memory_order_relaxed);
                outCtx.deathElapsedSec = nowSec - mDeathOpenedSec;
                mOverlayOpen.store(true, std::memory_order_release);
                logScreenTransitionIfChangedLocked(mRouter->currentScreen(), es.effectiveScreen);
                return;
            }
            if (mRouter->currentScreen() == ui::MenuScreenId::Death && !es.isDeath) {
                mRouter->closeOverlay();
                mGrabAfterDeathUntilSec = nowSec + 2.0;
                shouldClearInput        = true;
            }

            // Starting a world from JavaUI can briefly surface Bedrock's own Play screen ("hbui") before the
            // loading screen: keep the Java Loading screen up instead of handing the screen to Bedrock.
            // Same for any other Bedrock screen surfacing mid-start (seen: "store_data_driven_screen" right after
            // creating a world, 2026-12-07 23:24:24).
            if (!exiting && !inWorld && !es.effectiveScreen.empty() && !isProgressScreenName(es.effectiveScreen)
                && !isStartScreenName(es.effectiveScreen) && es.effectiveScreen != "hud_screen"
                && !isDialogScreenName(es.effectiveScreen) // a question: the join waits for the answer
                && (mRouter->isLaunchTransitionActive(nowSec) || mLocalLaunchPending.load(std::memory_order_acquire))) {
                if (mRouter->currentScreen() != ui::MenuScreenId::Loading) {
                    mRouter->openScreen(ui::MenuScreenId::Loading);
                }
                mOverlayOpen.store(false, std::memory_order_release);
                logScreenTransitionIfChangedLocked(mRouter->currentScreen(), es.effectiveScreen);
                return;
            }

            // Between the joining and saving scenes only toast_screen survives for a few frames.
            // An empty scene here is not a new modal. Keep input disabled until the title returns.
            if (exiting && (mPendingDisconnect || nowSec < mCancelJoinUntilSec) && mConfig.menu.replaceDisconnect
                && es.effectiveScreen.empty()) {
                openPostExitCoverLocked(outCtx, nowSec);
                mOverlayOpen.store(!mPendingDisconnect && ui::keepMenuDuringLateTeardown(mRouter->currentScreen()), std::memory_order_release);
                logScreenTransitionIfChangedLocked(mRouter->currentScreen(), es.effectiveScreen);
                return;
            }

            // Bedrock is putting its pause screen up over the HUD (it does so itself when the window loses the focus):
            // an open JavaUI menu stays as it is, and the pause screen below takes it over.
            if (es.effectiveScreen == "in_game_play_screen" && inWorld && !es.isDeath && es.hasPauseScene && mRouter->isOpen()
                && mRouter->currentScreen() != ui::MenuScreenId::Loading) {
                logScreenTransitionIfChangedLocked(mRouter->currentScreen(), es.effectiveScreen);
                return;
            }

            // The same between the joining and saving scenes of a join that ends without an exit event, or late.
            if (!inWorld && es.effectiveScreen.empty()
                && (((mServerJoinAttempt || mDeferredStart) && mRouter->currentScreen() == ui::MenuScreenId::Loading)
                    || (nowSec < mLateTeardownUntilSec.load(std::memory_order_acquire) && keepingJoinResultLocked()))) {
                mOverlayOpen.store(ui::keepMenuDuringLateTeardown(mRouter->currentScreen()), std::memory_order_release);
                logScreenTransitionIfChangedLocked(mRouter->currentScreen(), es.effectiveScreen);
                return;
            }

            // Force-close pause overlay if a blocking modal (death, bed, server form, container) appeared over HUD.
            // Keep progress/loading screens out of this guard so AfterUIRenderEvent can draw Java LevelLoadingScreen!
            // The pause screen on top of a bed or server form is still the pause screen.
            bool const pauseOverModal = es.effectiveScreen == "pause_screen" && mConfig.menu.replacePauseScreen && !es.isDeath;
            if ((es.hasBlockingModal && !pauseOverModal)
                || (!isSuppressibleMenuScreen(es.effectiveScreen) && !isProgressScreenName(es.effectiveScreen)
                    && es.effectiveScreen != "hud_screen")) {
                if (nowSec < mReturnToTitleAfterExitUntilSec
                    && (isPostExitPlayScreenName(es.effectiveScreen) || isPostExitPlayScreenName(fallbackView))) {
                    mObservedPostExitPlayView = true;
                }
                if (mRouter->isOpen()) {
                    mRouter->closeOverlay();
                    shouldClearInput = true;
                }
                mOverlayOpen.store(false, std::memory_order_release);
                logScreenTransitionIfChangedLocked(ui::MenuScreenId::None, es.effectiveScreen);
                return;
            }

            // Preserve the current result even after the first title consumed mPendingDisconnect.
            if (keepingJoinResultLocked() && isProgressScreenName(es.effectiveScreen)) {
                // Once this teardown is over, too, the game must accept another start (finishFailedJoin).
                if (nowSec < mLateTeardownUntilSec.load(std::memory_order_acquire)) mJoinCleanupPending.store(true, std::memory_order_release);
                mOverlayOpen.store(!mPendingDisconnect && ui::keepMenuDuringLateTeardown(mRouter->currentScreen()), std::memory_order_release);
                logScreenTransitionIfChangedLocked(mRouter->currentScreen(), es.effectiveScreen);
                return;
            }

            // A join cancelled on the connecting screen: Java is back on the server list right away, and its menus
            // work while Bedrock tears the join down. A world or server chosen now waits (mDeferredStart).
            if (nowSec < mCancelJoinUntilSec && isProgressScreenName(es.effectiveScreen)) {
                if (!ui::keepMenuDuringLateTeardown(mRouter->currentScreen())) mRouter->openScreen(ui::MenuScreenId::Servers);
                mOverlayOpen.store(true, std::memory_order_release);
                logScreenTransitionIfChangedLocked(mRouter->currentScreen(), es.effectiveScreen);
                return;
            }

            // A failed join / kick is heading for the Java Disconnected screen: Bedrock's teardown
            // progress screens must not show "Saving world" or the connect text in between.
            if (mPendingDisconnect.has_value() && isProgressScreenName(es.effectiveScreen)) {
                if (mRouter->currentScreen() != ui::MenuScreenId::Disconnect) {
                    mRouter->openScreen(ui::MenuScreenId::Disconnect);
                }
                mOverlayOpen.store(false, std::memory_order_release);
                logScreenTransitionIfChangedLocked(mRouter->currentScreen(), es.effectiveScreen);
                return;
            }

            // Bedrock's progress screen has the floor (see mBedrockProgress).
            if (mBedrockProgress && isProgressScreenName(es.effectiveScreen)
                && es.effectiveScreen.find("saving") == std::string::npos) {
                if (mRouter->isOpen()) mRouter->closeOverlay();
                mOverlayOpen.store(false, std::memory_order_release);
                logScreenTransitionIfChangedLocked(ui::MenuScreenId::None, es.effectiveScreen);
                return;
            }

            // Progress / Loading screen takes highest visual priority when enabled
            if (isProgressScreenName(es.effectiveScreen) && mConfig.menu.replaceLoadingScreen) {
                bool const isServerJoin = isServerJoinScreenName(es.effectiveScreen);
                bool       isSaving     = (es.effectiveScreen.find("saving") != std::string::npos)
                                       || (nowSec < mExitTransitionUntilSec)
                                       || (nowSec < mReturnToTitleAfterExitUntilSec);
                // A failed/abandoned server join raises the same exit event as leaving a world, so the
                // exit window above can mislabel the next Bedrock progress screen as "Saving world".
                // While we are still armed for a join (or just detected one), never show Saving.
                if (isServerJoin
                    || (isSaving && (mServerJoinAttempt.has_value()
                                     || mLastServerJoinFailed.exchange(false, std::memory_order_acq_rel)))) {
                    isSaving = false;
                }
                if (mRouter->currentScreen() != ui::MenuScreenId::Loading) {
                    auto const kind = isSaving ? ui::LoadingContextKind::Saving
                                    : ((isServerJoin || (outCtx.isMultiplayer && !outCtx.isLocalServer)) ? ui::LoadingContextKind::Server : ui::LoadingContextKind::World);
                    resetLoadingStateLocked(kind, nowSec);
                    mRouter->openScreen(ui::MenuScreenId::Loading);
                } else if (isSaving && mLoadingKind != ui::LoadingContextKind::Saving) {
                    resetLoadingStateLocked(ui::LoadingContextKind::Saving, nowSec);
                }
                mOverlayOpen.store(false, std::memory_order_release);
                logScreenTransitionIfChangedLocked(mRouter->currentScreen(), es.effectiveScreen);
                return;
            }

            // Clean HUD reached: close Loading screen automatically; keep Pause open if user opened 0ms Pause!
            if (es.effectiveScreen == "hud_screen") {
                if (mRouter->currentScreen() == ui::MenuScreenId::Loading
                    || mRouter->currentScreen() == ui::MenuScreenId::Title
                    || mRouter->currentScreen() == ui::MenuScreenId::Worlds) {
                    mRouter->closeOverlay();
                    mRouter->clearLaunchTransition();
                    resetLoadingStateLocked(ui::LoadingContextKind::World, nowSec);
                }
                bool const interactive = mRouter->isOpen() && mRouter->currentScreen() != ui::MenuScreenId::Loading;
                mOverlayOpen.store(interactive, std::memory_order_release);
                if (interactive) {
                    logScreenTransitionIfChangedLocked(mRouter->currentScreen(), es.effectiveScreen);
                }
                return;
            }

            // Title screen
            if (isStartScreenName(es.effectiveScreen) && mConfig.menu.replaceTitleScreen) {
                // Bedrock can briefly surface start_screen while a server join is still downloading
                // required resource packs. Detect that mid-join moment and keep the Loading screen
                // (plus a fresh launch guard) instead of letting the Title screen hijack the join.
                bool const midJoin = mServerJoinAttempt.has_value() && !mRouter->isVanillaBypass();
                if (midJoin) {
                    armLaunchTransitionForMidJoinLocked(nowSec);
                    mRouter->setResumePending(false);
                    if (mRouter->currentScreen() != ui::MenuScreenId::Loading) {
                        // A transient title is still part of the same download.
                        auto const native = mBedrockProgress;
                        auto const popup = mJoinPopupOpen;
                        auto const since = mJoinCoveredSinceSec;
                        resetLoadingStateLocked(ui::LoadingContextKind::Server, nowSec);
                        mBedrockProgress = native;
                        mJoinPopupOpen = popup;
                        mJoinCoveredSinceSec = since;
                        mRouter->openScreen(ui::MenuScreenId::Loading);
                    }
                    mOverlayOpen.store(false, std::memory_order_release);
                    logScreenTransitionIfChangedLocked(mRouter->currentScreen(), es.effectiveScreen);
                    return;
                }
                if (kHideOreUIAfterTitle && mReturnToTitleAfterExitUntilSec > 0.0
                    && mHideOreUIUntilSec.load(std::memory_order_acquire) > 0.0) {
                    // Bedrock's Play screen can still draw for a moment after its scene is popped.
                    mOreUIGraceFramesHidden.store(0, std::memory_order_relaxed);
                    mHideOreUIGraceUntilSec.store(nowSec + 0.5, std::memory_order_release);
                }
                flushExitViewStatsLocked("title");
                mResumePending                  = false;
                mReturnToTitleAfterExitUntilSec = 0.0;
                mExitPopRetries                 = 0;
                mObservedPostExitPlayView       = false;
                mRouter->setResumePending(false);
                if (mDeferredStart) {
                    // A world or server waits for the end of this teardown (tickDeferredStart): stay on its loading screen.
                    mCancelJoinUntilSec    = 0.0;
                    mLastJoinScreenSeenSec = -1.0e9;
                    if (mRouter->currentScreen() != ui::MenuScreenId::Loading) mRouter->openScreen(ui::MenuScreenId::Loading);
                    mOverlayOpen.store(false, std::memory_order_release);
                    logScreenTransitionIfChangedLocked(mRouter->currentScreen(), es.effectiveScreen);
                    return;
                }
                if (nowSec < mCancelJoinUntilSec) {
                    // Consume the return once, so navigating away is possible immediately.
                    mCancelJoinUntilSec = 0.0;
                    mLastJoinScreenSeenSec = -1.0e9;
                    mRouter->clearLaunchTransition();
                    if (!ui::keepMenuDuringLateTeardown(mRouter->currentScreen())) mRouter->openScreen(ui::MenuScreenId::Servers);
                    mOverlayOpen.store(true, std::memory_order_release);
                    logScreenTransitionIfChangedLocked(mRouter->currentScreen(), es.effectiveScreen);
                    return;
                }
                if (mPendingDisconnect.has_value()) {
                    // Bedrock is back on its title scene after a failed join / kick: show Java's
                    // DisconnectedScreen instead of the title (its button returns to our server list).
                    mDisconnectText = *mPendingDisconnect;
                    mPendingDisconnect.reset();
                    mRouter->clearLaunchTransition();
                    mRouter->openScreen(ui::MenuScreenId::Disconnect);
                    mOverlayOpen.store(true, std::memory_order_release);
                    logScreenTransitionIfChangedLocked(mRouter->currentScreen(), es.effectiveScreen);
                    return;
                }
                if (mRouter->isLaunchTransitionActive(nowSec) || mLocalLaunchPending.load(std::memory_order_acquire)) {
                    if (mRouter->currentScreen() != ui::MenuScreenId::Loading) {
                        mRouter->openScreen(ui::MenuScreenId::Loading);
                    }
                    mOverlayOpen.store(false, std::memory_order_release);
                } else {
                    if (!mRouter->isOpen() || mRouter->currentScreen() == ui::MenuScreenId::Pause
                        || mRouter->currentScreen() == ui::MenuScreenId::Loading) {
                        resetLoadingStateLocked(ui::LoadingContextKind::World, nowSec);
                        mRouter->openScreen(ui::MenuScreenId::Title);
                        enqueueAction(PendingAction{PendingActionKind::ReadSettings});
                    }
                    mOverlayOpen.store(mRouter->isOpen(), std::memory_order_release);
                }
                logScreenTransitionIfChangedLocked(mRouter->currentScreen(), es.effectiveScreen);
                return;
            }

            // Vanilla pause_screen
            if (es.effectiveScreen == "pause_screen" && mConfig.menu.replacePauseScreen) {
                bool const withinResumeFlash = (nowSec - mResumeRequestedAtSec) < 0.28;
                if (withinResumeFlash && (mResumePending || mRouter->isResumePending())) {
                    mOverlayOpen.store(false, std::memory_order_release);
                    return;
                }
                if (!mRouter->isOpen() || mRouter->currentScreen() == ui::MenuScreenId::Title
                    || mRouter->currentScreen() == ui::MenuScreenId::Loading) {
                    mRouter->openScreen(ui::MenuScreenId::Pause);
                    enqueueAction(PendingAction{PendingActionKind::ReadSettings});
                }
                mOverlayOpen.store(mRouter->isOpen(), std::memory_order_release);
                logScreenTransitionIfChangedLocked(mRouter->currentScreen(), es.effectiveScreen);
                return;
            }

            // Disconnect screen
            if (isDisconnectScreenName(es.effectiveScreen) && mConfig.menu.replaceDisconnect) {
                if (mPendingDisconnect.has_value()) {
                    // Bedrock raised its own disconnect screen: show the captured reason there once.
                    mDisconnectText = *mPendingDisconnect;
                    mPendingDisconnect.reset();
                    mRouter->openScreen(ui::MenuScreenId::Disconnect);
                }
                if (!mRouter->isOpen() || mRouter->currentScreen() == ui::MenuScreenId::Loading) {
                    mDisconnectText = DisconnectText{}; // no captured reason: renderer's generic wording
                    mRouter->openScreen(ui::MenuScreenId::Disconnect);
                }
                mOverlayOpen.store(mRouter->isOpen(), std::memory_order_release);
                logScreenTransitionIfChangedLocked(mRouter->currentScreen(), es.effectiveScreen);
                return;
            }
        }

        if (shouldClearInput) {
            clearInputSuspend(client);
        }
    } catch (...) {
    }
}

float JavaUIMod::drawScale(ClientInstance& client, int percent, float width, float height) noexcept {
    float clientW = 0.0f, clientH = 0.0f;
    try {
        auto gui = client.getGuiData();
        if (auto* g = gui.get().get(); g && g->mScreenSizeDataValid) {
            auto const& csz = raw(raw(g->mScreenSizeData).clientScreenSize);
            if (std::isfinite(csz.x) && std::isfinite(csz.y) && csz.x >= 64.0f && csz.y >= 64.0f) {
                clientW = csz.x;
                clientH = csz.y;
                mLastClientW.store(clientW, std::memory_order_relaxed);
                mLastClientH.store(clientH, std::memory_order_relaxed);
            }
        }
        float const scale = JavaUIConfig::effectiveScale(percent, width, height, clientW, clientH);
        if (std::abs(mLoggedDrawScale.exchange(scale, std::memory_order_relaxed) - scale) > 0.001f && mMod) {
            mMod->getLogger().info(
                "JavaUI: gui scale {}% window={}x{} bedrock={:.2f} automatic={:.0f} draw={:.3f}",
                percent, clientW, clientH, clientW / width, JavaUIConfig::automaticGuiScale(clientW, clientH), scale
            );
        }
        return scale;
    } catch (...) {
        return JavaUIConfig::effectiveScale(percent, width, height, clientW, clientH);
    }
}

bool JavaUIMod::renderMenuPass(
    ClientInstance&            client,
    MinecraftUIRenderContext&  uictx,
    ui::LiveMenuContext const& ctx,
    double                     nowSec
) noexcept {
    try {
        auto  clip = uictx.getFullClippingRectangle();
        float sw   = clip._x1 - clip._x0;
        float sh   = clip._y1 - clip._y0;
        if (!(std::isfinite(sw) && std::isfinite(sh) && sw >= 64.0f && sh >= 64.0f)) return false;

        float scale;
        {
            std::lock_guard lock(mMutex);
            scale = drawScale(client, mConfig.guiScalePercent, sw, sh);
        }
        sw /= scale;
        sh /= scale;
        mLastScreenW.store(sw, std::memory_order_relaxed);
        mLastScreenH.store(sh, std::memory_order_relaxed);
        auto const ptr = getGuiCursorPos(sw, sh, mCachedHwnd, &mLastClientW, &mLastClientH);

        ClipRestoreGuard clipGuard(uictx);
        NativeRenderer   nr(uictx, &client, clip._x0, clip._y0, scale);
        {
            std::lock_guard lock(mMutex);
            if (ptr.x >= 0.0f && ptr.y >= 0.0f) mLastPointer = ptr;
            if (mRouter && mRouter->isOpen()) {
                mRouter->render(nr, sw, sh, mLastPointer, ctx, nowSec);
            }
        }
        nr.flush();
        return true;
    } catch (...) {
        return false;
    }
}

void JavaUIMod::tickResumeMachine(ClientInstance& client, double nowSec) noexcept {
    bool   pending = false;
    int    retries = 0;
    double lastPop = 0.0;
    double reqAt   = 0.0;
    {
        std::lock_guard lock(mMutex);
        pending = mResumePending;
        retries = mResumePopRetries;
        lastPop = mResumeLastPopSec;
        reqAt   = mResumeRequestedAtSec;
    }
    if (!pending) return;

    EffectiveScreenState const es = resolveEffectiveScreenState(client);
    if (es.effectiveScreen == "pause_screen" && retries < 4 && (nowSec - lastPop) >= 0.05) {
        try {
            auto  stack    = client.getCurrentSceneStack();
            auto* rawStack = stack.get().get();
            if (rawStack && rawStack->getScheduledPopCount() == 0) {
                rawStack->schedulePopScreen(1);
            }
        } catch (...) {
        }
        std::lock_guard lock(mMutex);
        mResumeLastPopSec = nowSec;
        ++mResumePopRetries;
        return;
    }

    if (es.effectiveScreen != "pause_screen" || (nowSec - reqAt) > 0.35) {
        {
            std::lock_guard lock(mMutex);
            mResumePending    = false;
            mResumePopRetries = 0;
            if (mRouter) mRouter->setResumePending(false);
        }
        clearInputSuspend(client);
        if (!mOverlayOpen.load(std::memory_order_acquire) && computeHudActive(client, es)) {
            try { client.grabMouse(); } catch (...) {}
        }
    }
}

void JavaUIMod::tickExitReturnToTitle(ClientInstance& client, double nowSec) noexcept {
    if constexpr (kDiagPassiveExit) return;
    double untilSec     = 0.0;
    double lastPop      = 0.0;
    int    retries      = 0;
    bool   observedPlay = false;
    bool   active       = false;
    {
        std::lock_guard lock(mMutex);
        untilSec     = mReturnToTitleAfterExitUntilSec;
        lastPop      = mExitLastPopSec;
        retries      = mExitPopRetries;
        observedPlay = mObservedPostExitPlayView;
        active       = (untilSec > 0.0 && nowSec < untilSec && mRouter && isMenuTakeoverActiveLocked()
                        && !mRouter->isVanillaBypass() && !mTemporaryVanillaReturn);
        // Legacy render-hook bookkeeping. Route suppression runs independently in shouldBlockRoutePush.
        mHideOreUIUntilSec.store(active ? untilSec : 0.0, std::memory_order_release);
        if (untilSec > 0.0 && nowSec >= untilSec) {
            flushExitViewStatsLocked("timeout");
            mReturnToTitleAfterExitUntilSec = 0.0;
            mExitPopRetries                 = 0;
            mObservedPostExitPlayView       = false;
        }
    }
    if (!active) return;
    if (client.isPlaying() || client.hasLevel()) return;

    EffectiveScreenState const es = resolveEffectiveScreenState(client);
    if (isDialogScreenName(es.effectiveScreen)) {
        std::lock_guard lock(mMutex);
        if (mServerJoinAttempt) return; // a new join already asks something: not a leftover of the last session
    }
    if (isStartScreenName(es.effectiveScreen) && !observedPlay) {
        std::lock_guard lock(mMutex);
        mReturnToTitleAfterExitUntilSec = 0.0;
        mExitPopRetries                 = 0;
        mObservedPostExitPlayView       = false;
        return;
    }
    // Bedrock 1.26 setupPlayScreenForLeaveGame() pushes OreUI's Play/Worlds screen ("ui://./hbui/index.html")
    // on top of StartMenuScene when leaving a world. Once that Play screen is observed (even if loading flags
    // still linger for ~500ms), pop back to StartMenuScene immediately so it never flashes!
    bool const hasPostExitPlay = observedPlay || isPostExitPlayScreenName(es.effectiveScreen);
    if (!hasPostExitPlay
        && (isProgressScreenName(es.effectiveScreen) || client.isShowingProgressScreen() || client.isShowingLoadingScreen())) {
        return;
    }

    bool const shouldPop = hasPostExitPlay || (es.hasStartScene && !isStartScreenName(es.effectiveScreen));
    if (shouldPop && retries < 8 && (lastPop == 0.0 || (nowSec - lastPop) >= 0.05)) {
        bool   poppedBack = false;
        uint64 mainSz     = 0;
        uint64 curSz      = 0;
        try {
            auto  mainStackPtr = client.getMainSceneStack();
            auto* mainStack    = mainStackPtr.get().get();
            if (mainStack) {
                mainSz = mainStack->getSize();
                if (mainStack->isOnSceneStack(::ui::SceneType::StartMenuScene)) {
                    poppedBack = mainStack->popScreensBackTo(::ui::SceneType::StartMenuScene);
                }
                if (!poppedBack && mainSz > 1 && mainStack->getScheduledPopCount() == 0) {
                    mainStack->schedulePopScreen(1);
                }
            }
        } catch (...) {
        }
        try {
            auto  curStackPtr = client.getCurrentSceneStack();
            auto* curStack    = curStackPtr.get().get();
            if (curStack) {
                curSz = curStack->getSize();
                if (!poppedBack && curStack->isOnSceneStack(::ui::SceneType::StartMenuScene)) {
                    poppedBack = curStack->popScreensBackTo(::ui::SceneType::StartMenuScene);
                }
                if (!poppedBack && curSz > 1 && curStack->getScheduledPopCount() == 0) {
                    curStack->schedulePopScreen(1);
                }
            }
        } catch (...) {
        }
        if (kDiagRouteTrace) {
            traceLine(
                "exit pop: eff='" + es.effectiveScreen + "' obs=" + std::to_string(observedPlay ? 1 : 0) + " retry="
                + std::to_string(retries) + " mainSz=" + std::to_string(mainSz) + " curSz=" + std::to_string(curSz)
                + " poppedBack=" + std::to_string(poppedBack ? 1 : 0)
            );
        }
        if (mMod && retries == 0) {
            mMod->getLogger().info(
                "JavaUI: popping post-exit Bedrock Play screen (eff='{}', obs={}, hasStart={}, mainSz={}, curSz={}, poppedBack={})",
                es.effectiveScreen,
                observedPlay ? 1 : 0,
                es.hasStartScene ? 1 : 0,
                mainSz,
                curSz,
                poppedBack ? 1 : 0
            );
        }
        std::lock_guard lock(mMutex);
        mExitLastPopSec = nowSec;
        ++mExitPopRetries;
    }
}

void JavaUIMod::tickReconnectMachine(ClientInstance& client, double nowSec) noexcept {
    std::optional<SavedServer> ready;
    {
        std::lock_guard lock(mMutex);
        if (!mPendingReconnect.has_value()) return;
        if ((nowSec - mPendingReconnect->requestedAtSec) > 60.0) { // saving the old world may be slow
            mPendingReconnect.reset();
            return;
        }
        if (!(client.isPlaying() || client.hasLevel())) {
            EffectiveScreenState const es = resolveEffectiveScreenState(client);
            if (isStartScreenName(es.effectiveScreen)) {
                ready = mPendingReconnect->target;
                mPendingReconnect.reset();
            }
        }
    }
    if (ready.has_value()) {
        try {
            {
                std::lock_guard lock(mMutex);
                resetLoadingStateLocked(ui::LoadingContextKind::Server, nowSec);
                // The same join bookkeeping as PendingActionKind::ConnectServer: a failure of this join must show
                // the Disconnected screen (the world was left on purpose, the join was not) and the guard must
                // last as long as a slow join.
                mUserLeaveRequestedSec = -1.0e9;
                {
                    std::lock_guard pl(mDisconnectPacketMutex);
                    mLastDisconnectPacket.reset();
                }
                mOwnServerRoutes.store(mConfig.menu.replaceDisconnect, std::memory_order_release);
                mJoinCleanupPending.store(false, std::memory_order_release);
                mLateJoinErrorUntilSec.store(0.0, std::memory_order_release);
                mServerJoinAttempt  = ServerJoinAttempt{ready->name, nowSec, nowSec};
                mCancelJoinUntilSec = 0.0;
                if (mRouter) {
                    mRouter->beginLaunchTransition(nowSec, kServerJoinLaunchGraceSec);
                    mRouter->openScreen(ui::MenuScreenId::Loading);
                }
                mOverlayOpen.store(false, std::memory_order_release);
            }
            mCancelJoinFallbackSec = 0.0;
            client.connectToThirdPartyServer(ready->host, static_cast<int>(ready->port));
        } catch (...) {
        }
    }
}

void JavaUIMod::onClientUpdate(ClientInstance& client) noexcept {
    if (mShutdown.load(std::memory_order_acquire)) return;
    double const nowSec = steadyNowSec();
    finishFailedJoin(client);
    // Progress frames keep the visual guard alive, but must not extend the join indefinitely.
    bool expired = false;
    {
        std::lock_guard lock(mMutex);
        expired = mServerJoinAttempt && !mSessionReachedWorld && !mPendingReconnect
               && nowSec - mServerJoinAttempt->startedAtSec >= kServerJoinLaunchGraceSec;
    }
    if (expired && !client.hasLevel() && !client.isPlaying()
        && isServerJoinScreenName(resolveEffectiveScreenState(client).effectiveScreen)) {
        if (mMod) mMod->getLogger().warn("JavaUI: server join timed out; cancelling outstanding join");
        enqueueAction(PendingAction{PendingActionKind::CancelJoin});
    }
    processPendingActions(client);
    if (mOpenPauseMenuAtSec > 0.0 && steadyNowSec() >= mOpenPauseMenuAtSec) {
        mOpenPauseMenuAtSec           = 0.0;
        EffectiveScreenState const es = resolveEffectiveScreenState(client);
        bool                       wanted = false;
        {
            std::lock_guard lock(mMutex);
            wanted = mRouter && mRouter->isVanillaBypass() && mTemporaryVanillaReturn;
        }
        if (wanted && es.effectiveScreen == "hud_screen" && !es.hasPauseScene && !es.hasBlockingModal) {
            try {
                SceneStackNavigation::openPauseMenu(client.getMinecraftGame());
                if (mMod) mMod->getLogger().info("JavaUI: opened Bedrock's pause menu");
            } catch (...) {
            }
        }
    }
    tickPackRestore(client, nowSec);
    if (mDeferredGlobalStack && mMod && !client.hasLevel() && !client.isPlaying() && !client.getLocalPlayer()
        && !client.isLeavingGame() && client.isLeaveGameDone() && !client.getMinecraftGame().isInGame()
        && !client.getMinecraftGame().isStartingGame() && isStartScreenName(resolveEffectiveScreenState(client).effectiveScreen)) {
        mDeferredGlobalStack = false;
        PackBridge::applySavedAtTitle(client, globalPacksPath(), mMod->getLogger());
        mTitleRecompose = true;
    }
    tickDeferredStart(client, nowSec);
    priority::tick();
    if (mTitleRecompose && mMod) {
        if (client.hasLevel() || client.isPlaying() || client.getLocalPlayer() || client.getMinecraftGame().isInGame()
            || client.getMinecraftGame().isStartingGame()) {
            mTitleRecompose = false; // entering a world composes the packs anyway
        } else if (isStartScreenName(resolveEffectiveScreenState(client).effectiveScreen)) {
            mTitleRecompose = false;
            PackBridge::recomposeAtTitle(client, mMod->getLogger());
        }
    }
    tickCancelJoinFallback(client, nowSec);
    tickResumeMachine(client, nowSec);
    tickExitReturnToTitle(client, nowSec);
    tickLocalLaunch(client, nowSec);
    tickDeathScreen(client, nowSec);
    tickPanoramaFade(client, nowSec);
    tickReconnectMachine(client, nowSec);

    ui::LiveMenuContext ctx;
    syncRouterState(client, ctx, nowSec);

    bool serversOpen = false;
    {
        std::lock_guard lock(mMutex);
        serversOpen = (mRouter && isMenuTakeoverActiveLocked() && !mRouter->isVanillaBypass()
                       && mRouter->currentScreen() == ui::MenuScreenId::Servers);
    }
    syncBedrockServerLocator(client, serversOpen, nowSec);

    // Failsafes: never leave input suspended when overlay closes, and never leave mouse grabbed while overlay is open.
    bool const overlayOpen = mOverlayOpen.load(std::memory_order_acquire);
    bool const inWorld     = client.isPlaying() || client.hasLevel();
    if (!overlayOpen || !inWorld) {
        clearInputSuspend(client);
    } else if (overlayOpen) {
        try {
            if (client.getMouseGrabbed()) {
                client.releaseMouse();
            }
        } catch (...) {
        }
    }
}

// A local world start can take longer than the 3s launch guard before Bedrock shows its loading screen (seen on
// the first launch after starting the game: ~3s on start_screen). While MinecraftGame still refuses a new local
// server (the start is in flight) and no level exists yet, keep the Loading screen instead of the title.
void JavaUIMod::tickLocalLaunch(ClientInstance& client, double nowSec) noexcept {
    double startedSec = 0.0;
    {
        std::lock_guard lock(mMutex);
        startedSec = mLocalLaunchSec;
    }
    if (startedSec <= 0.0) {
        mLocalLaunchPending.store(false, std::memory_order_release);
        return;
    }
    double const elapsed  = nowSec - startedSec;
    bool         starting = false;
    try {
        starting = !client.hasLevel() && !client.getMinecraftGame().canStartLocalServer();
    } catch (...) {
        starting = false;
    }
    bool const pending = starting && elapsed < kLocalLaunchMaxWaitSec;
    bool const was     = mLocalLaunchPending.exchange(pending, std::memory_order_acq_rel);
    if (!pending && elapsed >= 0.5) {
        std::lock_guard lock(mMutex);
        mLocalLaunchSec = 0.0;
        mHideOreUIForLaunchUntilSec.store(0.0, std::memory_order_release);
    }
    if (pending && !mLocalLaunchLogged && elapsed >= 3.0) {
        mLocalLaunchLogged = true;
        if (mMod) mMod->getLogger().info("JavaUI: local world start still in progress after 3s; keeping Loading");
    }
    if (was && !pending && mMod) {
        mMod->getLogger().info("JavaUI: local world start settled after {:.1f}s (level={})", elapsed, client.hasLevel() ? 1 : 0);
    }
}

void JavaUIMod::tickPanoramaFade(ClientInstance& client, double nowSec) noexcept {
    // Bedrock's CubemapBackgroundScreen::render (1.26.60.05, exe 0x52E0F30) restarts a fade-in from black after a
    // world exit: while mIsFading and mAccumulatedTime < 2.0 it adds min(frame time, 0.016) per frame and draws the
    // panorama at alpha = mAccumulatedTime * 0.5. Java's "Saving world" / title show the panorama at once, so while
    // JavaUI's own leave is running the fade is marked finished (2.0); render() then clears mIsFading itself.
    {
        std::lock_guard lock(mMutex);
        if (!(nowSec < mReturnToTitleAfterExitUntilSec) || !mRouter || !isMenuTakeoverActiveLocked() || mRouter->isVanillaBypass()) {
            return;
        }
    }
    try {
        client.forEachScreen(
            [](AbstractScene& s) -> bool {
                std::string name;
                try {
                    name = s.getScreenName();
                } catch (...) {
                }
                if (name != "cubemap_background_screen") return true;
                auto& cs = static_cast<::CubemapBackgroundScreen&>(static_cast<::BaseScreen&>(s));
                if (cs.mIsFading && static_cast<float>(cs.mAccumulatedTime) < 2.0f) cs.mAccumulatedTime = 2.0f;
                return false;
            },
            true
        );
    } catch (...) {
    }
}

void JavaUIMod::tickDeathScreen(ClientInstance& client, double nowSec) noexcept {
    bool const dead    = isLocalPlayerDead(client);
    bool const wasDead = mPlayerDead.exchange(dead, std::memory_order_acq_rel);
    if (dead != wasDead) traceLine(dead ? "player dead" : "player alive");
    bool takeover     = false;
    bool grab         = false;
    bool pushFallback = false;
    {
        std::lock_guard lock(mMutex);
        // Safety net: if the Java death screen is never drawn, give death back to Bedrock instead of leaving
        // the player with invisible buttons (re-opening the "/gameplay/death" route we blocked).
        if (dead && mRouter && mRouter->currentScreen() == ui::MenuScreenId::Death && !mDeathFallback
            && nowSec - mDeathOpenedSec > 0.75 && mDeathDrawFrames.load(std::memory_order_relaxed) == 0) {
            mDeathFallback = true;
            mRouter->closeOverlay();
            mOverlayOpen.store(false, std::memory_order_release);
            pushFallback = mDeathRouteBlocked.load(std::memory_order_acquire);
            if (mMod) mMod->getLogger().warn("JavaUI: Java death screen was not drawn; using Bedrock's death screen");
        }
        // Bedrock pushes "/gameplay/death" ~0.3s after the player dies (2026-12-10 route trace); block it
        // whenever the Java death screen would take over at that moment.
        bool const exiting = nowSec < mReturnToTitleAfterExitUntilSec;
        mBlockDeathRoute.store(
            kJavaDeathScreenEnabled && mRouter && isMenuTakeoverActiveLocked() && mConfig.menu.replaceDeathScreen
                && !mRouter->isVanillaBypass() && !mDeathFallback && !exiting,
            std::memory_order_release
        );
        takeover = dead && mRouter && isMenuTakeoverActiveLocked() && mConfig.menu.replaceDeathScreen
                && !mRouter->isVanillaBypass() && mRouter->currentScreen() == ui::MenuScreenId::Death;
        if (mGrabAfterDeathUntilSec > 0.0) {
            if (nowSec >= mGrabAfterDeathUntilSec) mGrabAfterDeathUntilSec = 0.0;
            else grab = !dead;
        }
    }
    if (pushFallback) {
        mDeathRouteBlocked.store(false, std::memory_order_release);
        mAllowDeathPushOnce.store(true, std::memory_order_release);
        bool pushed = false;
        try {
            pushed = client.$getCurrentUIRouter()._pushRoute("/gameplay/death", OreUI::Router::RouterPushMode::Normal);
        } catch (...) {
        }
        mAllowDeathPushOnce.store(false, std::memory_order_release);
        traceLine(pushed ? "death fallback: opened /gameplay/death" : "death fallback: /gameplay/death push failed");
    }
    // Nothing may ever call goBack() for a death route that was blocked: forget it once the player has been
    // alive for a while, so a later goBack is never swallowed.
    if (mDeathRouteBlocked.load(std::memory_order_acquire) && !dead) {
        if (mDeathRouteAliveSinceSec == 0.0) mDeathRouteAliveSinceSec = nowSec;
        else if (nowSec - mDeathRouteAliveSinceSec > 3.0) {
            mDeathRouteBlocked.store(false, std::memory_order_release);
            mDeathRouteAliveSinceSec = 0.0;
            traceLine("death route: no goBack after respawn; cleared");
        }
    } else {
        mDeathRouteAliveSinceSec = 0.0;
    }
    bool const was = mDeathTakeover.exchange(takeover, std::memory_order_acq_rel);
    if (takeover && !was) {
        bool hardcore = false;
        try {
            if (auto* lp = client.getLocalPlayer()) hardcore = lp->getLevel().getLevelData().mIsHardcore;
        } catch (...) {
        }
        mDeathHardcore.store(hardcore, std::memory_order_relaxed);
        if (mMod) mMod->getLogger().info("JavaUI: Java death screen shown (hardcore={})", hardcore ? 1 : 0);
        traceLine(hardcore ? "death screen shown (hardcore)" : "death screen shown");
    }
    if (grab && !mOverlayOpen.load(std::memory_order_acquire)) {
        EffectiveScreenState const es = resolveEffectiveScreenState(client);
        if (computeHudActive(client, es)) {
            try { client.grabMouse(); } catch (...) {}
            std::lock_guard lock(mMutex);
            mGrabAfterDeathUntilSec = 0.0;
        }
    }
    // Report frames hidden after the title came back (diagnostics for the post-exit flash).
    double const graceUntil = mHideOreUIGraceUntilSec.load(std::memory_order_acquire);
    if (graceUntil > 0.0 && nowSec >= graceUntil) {
        mHideOreUIGraceUntilSec.store(0.0, std::memory_order_release);
        if (kDiagRouteTrace && mMod) {
            mMod->getLogger().info(
                "JavaUI: post-exit oreui frames hidden after title: {}",
                mOreUIGraceFramesHidden.exchange(0, std::memory_order_relaxed)
            );
        }
    }
}

void JavaUIMod::beginLocalWorldLaunchLocked(std::string const& name, double nowSec) noexcept {
    mLastSessionName = name;
    mPendingDisconnect.reset();
    mSessionReachedWorld = false;
    mCancelJoinUntilSec  = 0.0;
    mLateJoinErrorUntilSec.store(0.0, std::memory_order_release); // an error from now on is this world's
    resetLoadingStateLocked(ui::LoadingContextKind::World, nowSec);
    mLocalLaunchSec    = nowSec;
    mLocalLaunchLogged = false;
    // A world started right after leaving another must not inherit the exit windows: they label
    // the new loading screen "Saving world".
    mExitTransitionUntilSec         = 0.0;
    mReturnToTitleAfterExitUntilSec = 0.0;
    mHideOreUIForLaunchUntilSec.store(nowSec + kLocalLaunchMaxWaitSec, std::memory_order_release);
    if (mRouter) {
        mRouter->beginLaunchTransition(nowSec, 3.0);
        mRouter->openScreen(ui::MenuScreenId::Loading);
    }
    mOverlayOpen.store(false, std::memory_order_release);
}

// Java CreateWorldScreen -> a new Bedrock world: fresh level id, LevelSettings from the chosen options, then the
// same local-server start as opening an existing world (the server creates the level when the folder is new).
void JavaUIMod::createWorld(ClientInstance& client, NewWorldOptions const& opts, double nowSec) noexcept {
    try {
        auto& game = client.getMinecraftGame();
        if (!game.canStartLocalServer()) {
            if (mMod) mMod->getLogger().warn("JavaUI: creation blocked: inGame={} starting={} leaveDone={}",
                                              game.isInGame(), game.isStartingGame(), client.isLeaveGameDone());
            std::lock_guard lock(mMutex);
            if (mRouter) {
                if (mRouter->currentScreen() == ui::MenuScreenId::Loading) mRouter->clearLaunchTransition();
                mRouter->showCreateBusy(nowSec); // also comes back from the loading screen, with the options kept
                mOverlayOpen.store(mRouter->isOpen(), std::memory_order_release);
            }
            return;
        }
        std::random_device rd;
        auto               rand64 = [&rd]() {
            return (static_cast<uint64_t>(rd()) << 32) ^ static_cast<uint64_t>(rd());
        };
        std::string levelId;
        for (int i = 0; i < 16; ++i) {
            std::string cand = makeLevelId(rand64());
            std::error_code ec;
            if (mGameDataRoot.empty() || !std::filesystem::exists(mGameDataRoot / "minecraftWorlds" / cand, ec)) {
                levelId = std::move(cand);
                break;
            }
        }
        if (levelId.empty()) {
            if (mMod) mMod->getLogger().warn("JavaUI: could not pick a free world folder id");
            return;
        }

        LevelSettings settings;
        uint64_t      seed   = rand64();
        bool          parsed = false;
        if (!opts.seed.empty()) {
            if (auto v = LevelSettings::parseSeedString(opts.seed)) {
                seed   = v->mValue;
                parsed = true;
            }
        }
        raw(settings.mSeed).mValue = seed;
        bool const creative     = (opts.gameMode == NewWorldGameMode::Creative);
        bool const hardcore     = (opts.gameMode == NewWorldGameMode::Hardcore);
        settings.mGameType      = creative ? GameType::Creative : GameType::Survival;
        settings.mIsHardcore    = hardcore;
        settings.mGameDifficulty = static_cast<SharedTypes::Legacy::Difficulty>(opts.effectiveDifficulty());
        settings.mGenerator     = (opts.worldType == NewWorldType::Superflat) ? GeneratorType::Flat : GeneratorType::Overworld;
        std::string flatJson;
        if (opts.worldType == NewWorldType::Superflat) {
            // Bedrock reads the layers from LevelSettings::mFlatWorldOptions (the FlatWorldLayers JSON it writes
            // to level.dat). If parsing fails the field stays as is and Bedrock uses its default flat layers.
            flatJson = flatToBedrockJson(opts.flat);
            Json::Value  flat;
            Json::Reader reader;
            if (reader.parse(flatJson, flat, false)) {
                settings.mFlatWorldOptions = flat;
            } else if (mMod) {
                mMod->getLogger().warn("JavaUI: superflat layers could not be parsed; Bedrock's default is used");
                flatJson.clear();
            }
        }
        bool const commands     = opts.effectiveAllowCommands();
        settings.mCheatsEnabled   = commands;
        settings.mCommandsEnabled = commands;
        // Bedrock disables achievements for creative or cheat-enabled worlds.
        settings.mAchievementsDisabled = commands || creative;
        settings.mBonusChestEnabled    = opts.bonusChest;
        // Bedrock's own create screen defaults (compared against its level.dat): multiplayer on, LAN visible,
        // Xbox / platform friends may join.
        settings.mMultiplayerGameIntent   = true;
        settings.mLANBroadcastIntent      = true;
        settings.mXBLBroadcastIntent      = Social::GamePublishSetting::FriendsOnly;
        settings.mPlatformBroadcastIntent = Social::GamePublishSetting::FriendsOnly;

        // More tab: game rules changed on Edit Game Rules, and the behavior packs chosen on Data Packs.
        bool cheatRule = false;
        int  rulesSet  = 0;
        if (!opts.gameRules.empty() && mMod) {
            rulesSet = GameRuleBridge::applyOverrides(settings, opts.gameRules, cheatRule, mMod->getLogger());
        }
        // Bedrock's own create screen only lets cheat game rules change with cheats on, which disables
        // achievements; keep that consequence (commands themselves stay as chosen).
        if (cheatRule) settings.mAchievementsDisabled = true;
        int packsAdded = 0;
        if (!opts.dataPacks.empty() && mMod) {
            packsAdded = PackBridge::addNewWorldPacks(
                client,
                opts.dataPacks,
                raw(settings.mNewWorldBehaviorPackIdentities),
                raw(settings.mNewWorldResourcePackIdentities),
                mMod->getLogger()
            );
        }

        ContentIdentity noTemplate{};
        game._startLocalServerAsync(levelId, opts.name, noTemplate, settings, nullptr, StartIntent{});
        if (kDiagRouteTrace && mMod) {
            mMod->getLogger().info(
                "JavaUI: creating world '{}' id={} mode={} difficulty={} commands={} type={} bonusChest={} seed={}",
                opts.name,
                levelId,
                creative ? "creative" : (hardcore ? "hardcore" : "survival"),
                opts.effectiveDifficulty(),
                commands ? 1 : 0,
                opts.worldType == NewWorldType::Superflat ? "flat" : "default",
                opts.bonusChest ? 1 : 0,
                parsed ? "typed" : "random"
            );
            if (!flatJson.empty()) mMod->getLogger().info("JavaUI: superflat layers {}", flatJson);
            if (!opts.gameRules.empty() || !opts.dataPacks.empty()) {
                std::string rules;
                for (auto const& g : opts.gameRules) {
                    rules += (rules.empty() ? "" : ",") + g.name + "="
                           + (g.kind == GameRuleKind::Bool ? std::string(g.boolVal ? "true" : "false") : std::to_string(g.intVal));
                }
                mMod->getLogger().info(
                    "JavaUI: new world game rules set={}/{} [{}] cheatRule={} behaviorPacks={}/{}",
                    rulesSet,
                    opts.gameRules.size(),
                    rules,
                    cheatRule ? 1 : 0,
                    packsAdded,
                    opts.dataPacks.size()
                );
            }
        }
        std::lock_guard lock(mMutex);
        beginLocalWorldLaunchLocked(opts.name, nowSec);
    } catch (std::exception const& ex) {
        if (mMod) mMod->getLogger().warn("JavaUI: world creation failed: {}", ex.what());
    } catch (...) {
        if (mMod) mMod->getLogger().warn("JavaUI: world creation failed");
    }
}

// The client can finish leaving while MinecraftGame still owns a pending remote start.
// Finalize it once at the idle title, on the client thread, before accepting another launch.
void JavaUIMod::finishFailedJoin(ClientInstance& client) noexcept {
    if (!mJoinCleanupPending.load(std::memory_order_acquire)) return;
    try {
        if (client.hasLevel() || client.isPlaying() || client.getLocalPlayer() || client.isLeavingGame()
            || !client.isLeaveGameDone() || !isStartScreenName(resolveEffectiveScreenState(client).effectiveScreen)) return;
        auto& game = client.getMinecraftGame();
        if (!game.isLeaveGameDone() || game.getServerInstance()) return;
        {
            std::lock_guard lock(mMutex);
            if (mServerJoinAttempt || mPendingReconnect || mLocalLaunchSec > 0.0) return;
        }
        if (!mJoinCleanupPending.exchange(false, std::memory_order_acq_rel)) return;
        if (steadyNowSec() < mLateTeardownUntilSec.load(std::memory_order_acquire)) { // that was the late one
            mLateTeardownUntilSec.store(0.0, std::memory_order_release);
            mLateWaitUntilSec.store(0.0, std::memory_order_release);
        }
        mCancelJoinFallbackSec = 0.0;
        bool const wasBusy = !game.canStartLocalServer();
        bool const inGame = game.isInGame();
        bool const starting = game.isStartingGame();
        if (wasBusy) {
            game.abortPendingGameJoin();
            // abortPendingGameJoin only handles isInGame(). An interrupted start can leave the
            // separate startup state set. The normal setter clears both on this client.
            if (!game.canStartLocalServer() && !game.isInGame() && !client.hasLevel() && !game.getServerInstance()) {
                game.setIsInGame(false);
            }
        }
        if (mMod) mMod->getLogger().info("JavaUI: remote join cleanup: busy={} inGame={} starting={} canStart={}",
                                         wasBusy, inGame, starting, game.canStartLocalServer());
    } catch (...) {
        if (mMod) mMod->getLogger().warn("JavaUI: remote join cleanup failed");
    }
}

void JavaUIMod::tickCancelJoinFallback(ClientInstance& client, double nowSec) noexcept {
    if (mCancelJoinFallbackSec <= 0.0 || nowSec < mCancelJoinFallbackSec) return;
    mCancelJoinFallbackSec = 0.0;
    try {
        EffectiveScreenState const es = resolveEffectiveScreenState(client);
        if (client.hasLevel() || client.isPlaying() || !isServerJoinScreenName(es.effectiveScreen)) {
            if (mMod) mMod->getLogger().info("JavaUI: join cancel took effect (now '{}')", es.effectiveScreen);
            return;
        }
        if (mMod) mMod->getLogger().info("JavaUI: join still in progress after cancel; requestLeaveGame");
        traceLine("cancel join: requestLeaveGame fallback");
        mBlockPlayRouteUntilSec.store(nowSec + 10.0, std::memory_order_release);
        {
            std::lock_guard lock(mMutex);
            mUserLeaveRequestedSec = nowSec;
            mCancelJoinUntilSec    = std::max(mCancelJoinUntilSec, nowSec + 10.0);
            mReturnToTitleAfterExitUntilSec = nowSec + 10.0;
            mExitLastPopSec                 = 0.0;
            mExitPopRetries                 = 0;
        }
        client.requestLeaveGame(true, false);
    } catch (...) {
    }
}

std::filesystem::path JavaUIMod::globalPacksPath() const {
    return mGameDataRoot.empty() ? std::filesystem::path{} : mGameDataRoot / "minecraftpe" / "global_resource_packs.json";
}

std::filesystem::path JavaUIMod::savedPacksPath() const {
    return mMod ? mMod->getModDir() / "data" / "global_resource_packs.json" : std::filesystem::path{};
}

// Bedrock drops global packs from mods/*/resource_packs at startup (they register after it reads the file); put
// back the list JavaUI applied once they are registered. Outside a world only; gives up waiting after 30 s.
void JavaUIMod::tickPackRestore(ClientInstance& client, double nowSec) noexcept {
    if (mPackRestoreSettled || !mMod || mGameDataRoot.empty() || nowSec < mPackRestoreNextTry) return;
    try {
        if (client.getLocalPlayer() != nullptr) return;
        if (mPackRestoreFirstTry < 0.0) mPackRestoreFirstTry = nowSec;
        bool const lastTry = nowSec - mPackRestoreFirstTry >= 30.0;
        auto const result =
            PackBridge::restoreDropped(client, globalPacksPath(), savedPacksPath(), lastTry, mMod->getLogger());
        if (result == PackBridge::RestoreResult::Waiting) {
            mPackRestoreNextTry = nowSec + 1.0;
            return;
        }
    } catch (...) {
    }
    mPackRestoreSettled = true;
}

void JavaUIMod::processPendingActions(ClientInstance& client) noexcept {
    std::vector<PendingAction> actions;
    {
        std::lock_guard lock(mActionMutex);
        actions.swap(mPendingActions);
    }
    double const nowSec = steadyNowSec();

    bool startSeen = false;
    for (auto const& act : actions) {
        try {
            bool const isStart = act.kind == PendingActionKind::LaunchWorld || act.kind == PendingActionKind::ConnectServer
                              || act.kind == PendingActionKind::CreateWorld;
            // Fast clicks queue several before the loading screen opens: only the first one counts.
            if (isStart && std::exchange(startSeen, true)) continue;
            if (isStart && !act.waited
                && (joinTeardownBusy(client, nowSec)
                    || (act.kind == PendingActionKind::LaunchWorld && !client.getMinecraftGame().canStartLocalServer()))) {
                std::lock_guard lock(mMutex);
                mDeferredStart         = act;
                mDeferredStartSinceSec = nowSec;
                resetLoadingStateLocked(act.kind == PendingActionKind::ConnectServer ? ui::LoadingContextKind::Server
                                                                                      : ui::LoadingContextKind::World, nowSec);
                if (mRouter) {
                    mRouter->beginLaunchTransition(nowSec, 3.0);
                    mRouter->openScreen(ui::MenuScreenId::Loading);
                }
                mOverlayOpen.store(false, std::memory_order_release);
                continue;
            }
            switch (act.kind) {
            case PendingActionKind::LaunchWorld: {
                auto& game  = client.getMinecraftGame();
                auto& cache = game.getLevelListCache();
                bool  ok    = false;
                if (game.canStartLocalServer()) {
                    cache.ensureLevelInitialized(act.world.levelId);
                    if (LevelSummary* sum = cache.getLevelSummary(act.world.levelId)) {
                        LevelSettings settings;
                        game._startLocalServerAsync(
                            raw(sum->mId),
                            raw(sum->mName),
                            raw(sum->mPremiumTemplateContentIdentity),
                            settings,
                            nullptr,
                            StartIntent{}
                        );
                        ok = true;
                    }
                }
                std::lock_guard lock(mMutex);
                if (ok) {
                    beginLocalWorldLaunchLocked(act.world.name, nowSec);
                } else {
                    if (mMod) mMod->getLogger().warn("JavaUI: unable to launch world right now");
                    if (mRouter && mRouter->currentScreen() == ui::MenuScreenId::Loading) {
                        mRouter->clearLaunchTransition();
                        mRouter->openScreen(ui::MenuScreenId::Worlds);
                        mOverlayOpen.store(true, std::memory_order_release);
                    }
                }
                break;
            }
            case PendingActionKind::ConnectServer: {
                clearInputSuspend(client);
                bool const inWorld = client.isPlaying() || client.hasLevel();
                {
                    std::lock_guard lock(mMutex);
                    mLastSessionName     = act.server.name;
                    mPendingDisconnect.reset();
                    mSessionReachedWorld = false;
                    // Leaving the current world is not a kick. From the title, an earlier leave or Cancel must not
                    // hide this join's failure.
                    mUserLeaveRequestedSec = inWorld ? nowSec : -1.0e9;
                    {
                        std::lock_guard pl(mDisconnectPacketMutex);
                        mLastDisconnectPacket.reset();
                    }
                    resetLoadingStateLocked(inWorld ? ui::LoadingContextKind::Saving : ui::LoadingContextKind::Server, nowSec);
                    if (inWorld) {
                        mPendingReconnect       = PendingReconnect{act.server, nowSec};
                        mExitTransitionUntilSec = nowSec + 3.0;
                    }
                    // Server joins can take far longer than a local world load when the server pushes
                    // required resource packs (observed ~19s). Keep the launch guard armed while the
                    // joining progress screen is still visible so the title screen never takes over mid-join.
                    mOwnServerRoutes.store(mConfig.menu.replaceDisconnect, std::memory_order_release);
                    mJoinCleanupPending.store(false, std::memory_order_release);
                    mServerJoinAttempt = ServerJoinAttempt{act.server.name, nowSec, nowSec};
                    mCancelJoinUntilSec = 0.0; // a new join ends an earlier Cancel's window
                    mLateJoinErrorUntilSec.store(0.0, std::memory_order_release); // from now on errors are its own
                    if (mRouter) {
                        mRouter->beginLaunchTransition(nowSec, kServerJoinLaunchGraceSec);
                        mRouter->openScreen(ui::MenuScreenId::Loading);
                    }
                    mOverlayOpen.store(false, std::memory_order_release);
                }
                if (inWorld) {
                    traceLine("leave: requestLeaveGame (server switch)");
                    client.requestLeaveGame(true, false);
                } else {
                    mCancelJoinFallbackSec = 0.0;
                    client.connectToThirdPartyServer(act.server.host, static_cast<int>(act.server.port));
                }
                break;
            }
            case PendingActionKind::PauseGame: {
                EffectiveScreenState const es      = resolveEffectiveScreenState(client);
                bool const                 inWorld = client.isPlaying() || client.hasLevel();
                bool                       openNow = false;
                {
                    std::lock_guard lock(mMutex);
                    openNow = (mRouter && mRouter->isOpen() && mRouter->currentScreen() != ui::MenuScreenId::Loading);
                }
                if (!openNow || !inWorld || es.hasBlockingModal || es.hasProgressScene) break;
                try { client.stopDestroying(); } catch (...) {}
                try { client.clearInProgressBAI(); } catch (...) {}
                client.resetPlayerMovement();
                client.setSuspendDirectionalInput(true);
                client.setSuspendInput(true);
                mInputSuspended.store(true, std::memory_order_release);
                if (!client.isInMultiplayerGame() && !client.isMultiPlayerClient()) {
                    client.requestInGamePause(true);
                    mInGamePauseRequested.store(true, std::memory_order_release);
                }
                client.releaseMouse();
                break;
            }
            case PendingActionKind::ResumeGame: {
                {
                    std::lock_guard lock(mMutex);
                    mResumePending        = true;
                    mResumeRequestedAtSec = nowSec;
                    mResumeLastPopSec     = 0.0;
                    mResumePopRetries     = 0;
                    if (mRouter) {
                        mRouter->setResumePending(true);
                        mRouter->closeOverlay();
                    }
                    mOverlayOpen.store(false, std::memory_order_release);
                }
                clearInputSuspend(client);
                tickResumeMachine(client, nowSec);
                break;
            }
            case PendingActionKind::LeaveWorld: {
                {
                    std::lock_guard lock(mMutex);
                    mUserLeaveRequestedSec          = nowSec; // our own Disconnect / Save and Quit button
                    mPendingDisconnect.reset();
                    mResumePending                  = false;
                    mExitTransitionUntilSec         = nowSec + 6.0;
                    mReturnToTitleAfterExitUntilSec = nowSec + 10.0;
                    mExitLastPopSec                 = 0.0;
                    mExitPopRetries                 = 0;
                    mObservedPostExitPlayView       = false;
                    mOreUIFramesHidden.store(0, std::memory_order_relaxed);
                    mExitStartSec.store(nowSec, std::memory_order_relaxed);
                    mHideOreUIUntilSec.store(mReturnToTitleAfterExitUntilSec, std::memory_order_release);
                    // Bedrock pushes "/main-menu/..." then "/play/all?..." ~0.1s after requestLeaveGame (route
                    // trace 2026-12-10); the world list then surfaces for ~0.6s once saving ends. Drop that push.
                    if (!kDiagPassiveExit) {
                        mBlockPlayRouteUntilSec.store(mReturnToTitleAfterExitUntilSec, std::memory_order_release);
                    }
                    resetLoadingStateLocked(ui::LoadingContextKind::Saving, nowSec);
                    if (mRouter) {
                        mRouter->setResumePending(false);
                        mRouter->clearLaunchTransition();
                        mRouter->resetReturnToTitle();
                        mRouter->openScreen(ui::MenuScreenId::Loading);
                    }
                    mOverlayOpen.store(false, std::memory_order_release);
                }
                ContainerBridge::instance().onExitLevel();
                clearInputSuspend(client);
                traceLine("leave: requestLeaveGame (JavaUI leave button)");
                client.requestLeaveGame(true, false);
                traceLine("leave: requestLeaveGame returned");
                break;
            }
            case PendingActionKind::QuitGame: {
                client.quit("JavaUI", "User requested quit");
                break;
            }
            case PendingActionKind::OpenVanillaUi:
            case PendingActionKind::OpenVanillaCreateWorld:
            case PendingActionKind::OpenVanillaEditWorld:
            case PendingActionKind::OpenVanillaSettings: {
                clearInputSuspend(client);
                {
                    std::lock_guard lock(mMutex);
                    if (act.kind == PendingActionKind::OpenVanillaCreateWorld
                        || act.kind == PendingActionKind::OpenVanillaEditWorld
                        || act.kind == PendingActionKind::OpenVanillaSettings
                        || mLastInGame.load(std::memory_order_relaxed)) {
                        mTemporaryVanillaReturn     = true;
                        mSawNonStartSinceTempBypass = false;
                        mSawPauseSinceTempBypass    = false;
                        mSettingsHandoff.store(act.kind == PendingActionKind::OpenVanillaSettings ? 1 : 0, std::memory_order_release);
                    }
                }
                mOverlayOpen.store(false, std::memory_order_release);
                if (act.kind == PendingActionKind::OpenVanillaUi && act.openPauseMenu) {
                    // Java's pause menu opened with Esc is drawn over the HUD: Bedrock's own is not open yet.
                    EffectiveScreenState const es = resolveEffectiveScreenState(client);
                    // Opened in this same update, it takes no input at all: the game first has to be back in play.
                    if (es.effectiveScreen == "hud_screen" && !es.hasPauseScene && !es.hasBlockingModal) {
                        try { client.grabMouse(); } catch (...) {}
                        mOpenPauseMenuAtSec = nowSec + 0.1;
                    }
                } else if (act.kind == PendingActionKind::OpenVanillaCreateWorld) {
                    // Open Bedrock's own Create New World screen directly (the route its Play screen pushes)
                    // instead of leaving the user on Bedrock's title screen. On failure that title stays.
                    bool pushed = false;
                    try {
                        pushed = client.$getCurrentUIRouter()._pushRoute(
                            "/create-new-world",
                            OreUI::Router::RouterPushMode::Normal
                        );
                    } catch (...) {
                        pushed = false;
                    }
                    if (mMod) {
                        if (pushed) mMod->getLogger().info("JavaUI: opened Bedrock Create New World (/create-new-world)");
                        else mMod->getLogger().warn("JavaUI: could not open /create-new-world; Bedrock's title screen is shown instead");
                    }
                } else if (act.kind == PendingActionKind::OpenVanillaEditWorld) {
                    // Bedrock's Play screen opens world settings with push(`/edit-world/${encodeURIComponent(id)}`)
                    // (hbui index.js, 1.26.60); the route then redirects to its General tab.
                    std::string route = "/edit-world/";
                    for (unsigned char c : act.world.levelId) {
                        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '!' || c == '~' || c == '*'
                            || c == '\'' || c == '(' || c == ')') {
                            route.push_back(static_cast<char>(c));
                        } else {
                            char buf[4];
                            std::snprintf(buf, sizeof(buf), "%%%02X", c);
                            route += buf;
                        }
                    }
                    bool pushed = false;
                    try {
                        pushed = client.$getCurrentUIRouter()._pushRoute(route, OreUI::Router::RouterPushMode::Normal);
                    } catch (...) {
                        pushed = false;
                    }
                    if (mMod) {
                        if (pushed) mMod->getLogger().info("JavaUI: opened Bedrock world settings ({})", route);
                        else mMod->getLogger().warn("JavaUI: could not open {}; Bedrock's title screen is shown instead", route);
                    }
                } else if (act.kind == PendingActionKind::OpenVanillaSettings) {
                    // Bedrock's settings are the OreUI routes "/oreui-settings/<tab>" (hbui index.js: its side menu opens a
                    // tab with replace(`/oreui-settings/${tab}`)). Default is the route Bedrock itself pushes for its
                    // settings; the game resolves it to the accessibility tab (route trace 2026-12-12 09:13:40).
                    char const* route = "/settings/default";
                    if (act.settingsPage == ui::VanillaSettingsPage::Language) {
                        route = "/oreui-settings/language";
                    } else if (act.settingsPage == ui::VanillaSettingsPage::Accessibility) {
                        route = "/oreui-settings/accessibility";
                    }
                    bool pushed = false;
                    try {
                        pushed = client.$getCurrentUIRouter()._pushRoute(route, OreUI::Router::RouterPushMode::Normal);
                    } catch (...) {
                        pushed = false;
                    }
                    if (mMod) {
                        if (pushed) mMod->getLogger().info("JavaUI: opened Bedrock settings ({})", route);
                        else mMod->getLogger().warn("JavaUI: could not open {}; the JavaUI screen stays", route);
                    }
                    if (!pushed) {
                        // Nothing opened: reopen the JavaUI screen instead of leaving Bedrock's title screen up.
                        std::lock_guard lock(mMutex);
                        mTemporaryVanillaReturn     = false;
                        mSawNonStartSinceTempBypass = false;
                        if (mRouter) {
                            mRouter->setVanillaBypass(false);
                            mRouter->restoreScreenAfterBypass();
                        }
                        mOverlayOpen.store(true, std::memory_order_release);
                    }
                }
                break;
            }
            case PendingActionKind::DeleteWorld: {
                // Java SelectWorldScreen deletes after its ConfirmScreen; Bedrock's own delete goes through the
                // level list cache, which also tells its observers (world lists) about it.
                bool ok = false;
                try {
                    auto& game = client.getMinecraftGame();
                    game.getLevelListCache().deleteLevel(act.world.levelId);
                    ok = true;
                } catch (...) {
                    ok = false;
                }
                if (mMod) {
                    if (ok) mMod->getLogger().info("JavaUI: deleted world '{}' ({})", act.world.name, act.world.levelId);
                    else mMod->getLogger().warn("JavaUI: could not delete world '{}' ({})", act.world.name, act.world.levelId);
                }
                refreshWorldsAsync();
                break;
            }
            case PendingActionKind::ClearInputSuspend: {
                clearInputSuspend(client);
                break;
            }
            case PendingActionKind::CreateWorld: {
                createWorld(client, act.newWorld, nowSec);
                break;
            }
            case PendingActionKind::Respawn: {
                if (nowSec - mLastRespawnSec < 1.0) break;
                mLastRespawnSec = nowSec;
                // Bedrock's own death screen (OreUI LocalPlayerRespawnCommand, exe 1.26.60.05 @0xBF957D0) only
                // sends RespawnPacket{pos 0, state ClientReadyToSpawn, runtimeId} via PacketSender::sendToServer;
                // the server then respawns the player. LocalPlayer::respawn() alone left the player dead
                // (2026-12-10 trace: only the camera moved), so it is not called.
                try {
                    auto* lp = client.getLocalPlayer();
                    auto  pkt = lp ? MinecraftPackets::createPacket(MinecraftPacketIds::Respawn) : nullptr;
                    if (pkt && pkt->getId() == MinecraftPacketIds::Respawn) {
                        auto& rp      = static_cast<RespawnPacket&>(*pkt);
                        rp.mPos       = Vec3{0.0f, 0.0f, 0.0f};
                        rp.mState     = PlayerRespawnState::ClientReadyToSpawn;
                        rp.mRuntimeId = lp->getRuntimeID();
                        traceLine("respawn: sending RespawnPacket(ClientReadyToSpawn)");
                        client.getPacketSender().sendToServer(rp);
                        traceLine("respawn: sent");
                        if (mMod) mMod->getLogger().info("JavaUI: respawn requested from the Java death screen");
                    } else {
                        traceLine("respawn: no local player / packet");
                    }
                } catch (...) {
                    if (mMod) mMod->getLogger().warn("JavaUI: respawn request failed");
                }
                break;
            }
            case PendingActionKind::PlayClick: {
                // Java AbstractButton#playDownSound: ui.button.click (Bedrock's equivalent is random.click).
                try {
                    client.playUI("random.click", 1.0f, 1.0f);
                } catch (...) {
                }
                break;
            }
            case PendingActionKind::RefreshWorlds: {
                refreshWorldsAsync();
                break;
            }
            case PendingActionKind::RefreshServers: {
                {
                    std::lock_guard lock(mMutex);
                    mServersNeedProbe = true;
                }
                refreshServersAsync();
                break;
            }
            case PendingActionKind::ApplySetting:
                if (act.setting.id != "graphics_mode" && act.setting.id != "max_fps") {
                    OptionsBridge::applyToClient(client, act.setting);
                    break;
                }
                {
                    bool const applied = OptionsBridge::applyToClient(client, act.setting);
                    if (mMod && act.setting.id == "graphics_mode") {
                        mMod->getLogger().info("JavaUI: graphics mode {} requested, applied={}", act.setting.cycleIndex, applied);
                    }
                }
                [[fallthrough]];
            case PendingActionKind::ReadSettings: {
                // Query the engine outside mMutex, including after a rejected mode switch.
                bool allowSwitch = false;
                {
                    std::lock_guard lock(mMutex);
                    allowSwitch = mConfig.menu.allowGraphicsSwitch;
                }
                if (allowSwitch && OptionsBridge::allowGraphicsSwitch(client) && mMod) {
                    mMod->getLogger().info("JavaUI: in-game graphics mode switching turned on");
                }
                auto settings = buildDefaultSettingsList();
                OptionsBridge::readFromClient(client, settings);
                std::lock_guard lock(mMutex);
                if (mRouter) mRouter->setSettings(std::move(settings));
                break;
            }
            case PendingActionKind::RequestPacks: {
                if (!mMod || mGameDataRoot.empty()) break;
                auto lists = PackBridge::collect(
                    client,
                    globalPacksPath(),
                    kCompanionPackUuid,
                    mMod->getLogger()
                );
                if (lists) {
                    std::map<std::string, std::string> icons;
                    for (auto const* list : {&lists->available, &lists->selected}) {
                        for (auto const& p : *list) if (!p.iconPath.empty()) icons[p.uuid] = p.iconPath;
                    }
                    auto profiles = priority::read(client.getLocalPlayer() != nullptr, icons);
                    std::lock_guard lock(mMutex);
                    if (mRouter) mRouter->setPackLists(std::move(*lists), std::move(profiles));
                }
                break;
            }
            case PendingActionKind::SavePriority:
                if (!priority::save(act.profiles)) {
                    if (mMod) mMod->getLogger().warn("PPO settings changed or unavailable. Reopen Resource Packs and retry.");
                } else if (!client.getLocalPlayer()) {
                    mTitleRecompose = true;
                } else if (act.profiles.liveReload && client.getLocalPlayer() && ll::service::getLevel().has_value()
                           && std::none_of(actions.begin(), actions.end(), [](auto const& a) { return a.kind == PendingActionKind::ApplyPacks; })) {
                    if (auto request = PackBridge::ppoRestackFunction()) request();
                }
                break;
            case PendingActionKind::ApplyPacks: {
                if (!mMod || mGameDataRoot.empty()) break;
                if (PackBridge::apply(client, act.packs, globalPacksPath(), savedPacksPath(), mMod->getLogger(), &mDeferredGlobalStack)
                    && !client.getLocalPlayer()) {
                    mTitleRecompose = true;
                }
                break;
            }
            case PendingActionKind::RequestGameRules: {
                if (!mMod) break;
                auto rules = GameRuleBridge::readDefaults(mMod->getLogger());
                std::lock_guard lock(mMutex);
                if (mRouter) mRouter->setGameRuleDefaults(std::move(rules));
                break;
            }
            case PendingActionKind::RequestDataPacks: {
                if (!mMod) break;
                auto lists = PackBridge::collectBehavior(client, mMod->getLogger());
                if (!lists) {
                    // Still answer, so the screen shows the fixed Default instead of waiting.
                    lists = PackSelection{};
                    PackInfo def;
                    def.fixed = true;
                    lists->selected.push_back(std::move(def));
                }
                std::lock_guard lock(mMutex);
                if (mRouter) mRouter->setPackLists(std::move(*lists));
                break;
            }
            case PendingActionKind::OpenDataPackFolder: {
                std::filesystem::path folder = PackBridge::behaviorPackFolder(client);
                std::error_code       ec;
                if (folder.empty() || !std::filesystem::is_directory(folder, ec)) {
                    if (mMod) mMod->getLogger().warn("JavaUI: behavior pack folder not found");
                    break;
                }
                ShellExecuteW(nullptr, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                break;
            }
            case PendingActionKind::CancelJoin: {
                {
                    std::lock_guard lock(mMutex);
                    if (mDeferredStart) { // nothing was started yet
                        mDeferredStart.reset();
                        if (mRouter) {
                            mRouter->clearLaunchTransition();
                            mRouter->openScreen(ui::MenuScreenId::Servers);
                        }
                        break;
                    }
                }
                if (client.hasLevel() || client.isPlaying()) break;
                // Still joining while Bedrock's joining screen is up, however long ago the join began (the Cancel
                // button is drawn for as long as that screen shows).
                bool const onJoinScreen = isServerJoinScreenName(resolveEffectiveScreenState(client).effectiveScreen);
                bool joining = false;
                {
                    std::lock_guard lock(mMutex);
                    joining = onJoinScreen || mServerJoinAttempt.has_value() || (nowSec - mLastJoinScreenSeenSec) < 3.0;
                    if (!joining || mSessionReachedWorld || nowSec < mCancelJoinUntilSec) break;
                    mBlockPlayRouteUntilSec.store(nowSec + 10.0, std::memory_order_release);
                    mLateJoinErrorUntilSec.store(nowSec + 30.0, std::memory_order_release);
                    // Bedrock gives up on a server that does not answer about 4.2 s after it started to connect.
                    if (mServerJoinAttempt) mLateWaitUntilSec.store(mServerJoinAttempt->startedAtSec + 5.0, std::memory_order_release);
                    // Java ConnectScreen Cancel: back to the server list; this is not a failed join or a kick.
                    mUserLeaveRequestedSec = nowSec;
                    mCancelJoinUntilSec    = nowSec + 10.0;
                    mPendingDisconnect.reset();
                    mPendingReconnect.reset();
                    clearServerJoinAttemptLocked();
                    mSessionReachedWorld = false;
                    {
                        std::lock_guard pl(mDisconnectPacketMutex);
                        mLastDisconnectPacket.reset();
                    }
                    // If Bedrock pushes its Play screen while cancelling, pop it back to the title scene (where
                    // syncRouterState keeps the server list).
                    mReturnToTitleAfterExitUntilSec = nowSec + 10.0;
                    mExitLastPopSec                 = 0.0;
                    mExitPopRetries                 = 0;
                    mObservedPostExitPlayView       = false;
                    if (mRouter) {
                        mRouter->clearLaunchTransition();
                        mRouter->setResumePending(false);
                        mRouter->openScreen(ui::MenuScreenId::Servers);
                    }
                    mOverlayOpen.store(false, std::memory_order_release);
                }
                if (mMod) mMod->getLogger().info("JavaUI: server join cancelled (joining={})", joining ? 1 : 0);
                mJoinCleanupPending.store(true, std::memory_order_release);
                client.getMinecraftGame().abortPendingGameJoin();
                traceLine("cancel join: onCancelJoinGame");
                client.onCancelJoinGame();
                traceLine("cancel join: onCancelJoinGame returned");
                // Seen 2026-12-12: onCancelJoinGame alone left Bedrock's joining screen up. If it is still there
                // shortly after, leave the way the pause menu's Disconnect does (tickCancelJoinFallback).
                mCancelJoinFallbackSec = nowSec + 2.0;
                break;
            }
            case PendingActionKind::OpenPriorityFolder:
            case PendingActionKind::OpenPackFolder: {
                std::filesystem::path folder = act.kind == PendingActionKind::OpenPriorityFolder
                    ? priority::root() / "packs" : PackBridge::packFolder(client);
                std::error_code       ec;
                if (folder.empty() || !std::filesystem::is_directory(folder, ec)) {
                    if (mMod) mMod->getLogger().warn("JavaUI: resource pack folder not found");
                    break;
                }
                ShellExecuteW(nullptr, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                break;
            }
            case PendingActionKind::SaveConfig: {
                JavaUIConfig snapshot;
                {
                    std::lock_guard lock(mMutex);
                    snapshot = mConfig;
                }
                // File I/O strictly outside mMutex
                snapshot.uiStyle = mStoredStyle;
                snapshot.saveToFile(mConfigPath);
                auto containerCfg    = snapshot.container;
                containerCfg.enabled = containerCfg.enabled && snapshot.enabled;
                ContainerBridge::instance().updateConfig(containerCfg);
                PackPinner::instance().setEnabled(snapshot.enabled && (snapshot.hud.enabled || snapshot.container.enabled));
                break;
            }
            }
        } catch (...) {
        }
    }
}

bool JavaUIMod::renderContainerTooltip(MinecraftUIRenderContext& ctx, UIControl& owner) noexcept {
    if (mShutdown.load(std::memory_order_acquire)) return false;
    try {
        if (!tooltipScreen || tooltipPass.context != &ctx) return false;
        TooltipData tip;
        auto action = tooltipPass.route(&ctx, &owner, ContainerBridge::instance().getCurrentTooltip(tooltipScreen, tip));
        if (action == TooltipAction::Vanilla) return false;
        UiStyle style{};
        int percent;
        {
            std::lock_guard lock(mMutex);
            if (!mConfig.enabled) return false;
            style = mConfig.uiStyle;
            percent = mConfig.guiScalePercent;
        }
        if (tooltipPass.owner == &owner) return true;
        // An explicitly bound, different label belongs to a button/tab, not the hovered stack.
        if (auto const& bag = owner.mPropertyBag.get()) {
            auto const& props = raw(bag->mJsonValue);
            if (props.isMember("#hover_text")) {
                auto label = props["#hover_text"].asString("");
                if (!label.empty() && (tip.lines.empty() || !matchesTooltipTitle(label, tip.lines.front()))) return false;
            }
        }
        if (action == TooltipAction::Hide) return true;
        auto ci = ll::service::getClientInstance();
        if (!ci) return false;
        auto const clip = ctx.getFullClippingRectangle();
        float sw = clip._x1 - clip._x0, sh = clip._y1 - clip._y0;
        if (!std::isfinite(sw) || !std::isfinite(sh) || sw < 64 || sh < 64) return false;
        float const scale = drawScale(ci.value(), percent, sw, sh);
        sw /= scale;
        sh /= scale;
        auto const ptr = getGuiCursorPos(sw, sh, mCachedHwnd, &mLastClientW, &mLastClientH);
        tip.cursorX = ptr.x;
        tip.cursorY = ptr.y;
        // Finish Bedrock labels under their own alpha and clip before drawing the tooltip.
        // Preserve the enclosing pass's single saved clip slot across our nested guard.
        if (!raw(ctx.mTextToDraw).empty()) ctx.flushText(0.016f, std::nullopt);
        auto& saved = raw(ctx.mSavedOriginalClippingRectangle);
        struct RestoreSlot {
            decltype(saved) slot;
            std::optional<glm::vec4> previous;
            ~RestoreSlot() { slot = previous; }
        } restore{saved, saved};
        saved.reset();
        ClipRestoreGuard clipGuard(ctx);
        NativeRenderer nr(ctx, &ci.value(), clip._x0, clip._y0, scale);
        if (!ui::renderJavaTooltip(nr, tip, style, sw, sh)) return false;
        tooltipPass.owner = &owner;
        return true;
    } catch (...) {
        return false;
    }
}

bool JavaUIMod::enable(ll::mod::NativeMod& self) noexcept {
    if (mHudTickInstalled || mGrabMouseInstalled || mClientUpdateInstalled) return false;
    mShutdown.store(false, std::memory_order_release);
    mAliveToken = std::make_shared<std::atomic<bool>>(true);

    JavaUIConfig initCfg;
    {
        std::lock_guard lock(mMutex);
        importExternalServersIfNeeded();

        ui::MenuCallbacks cbs;
        cbs.onLaunchWorld = [this](LocalWorldEntry const& w) {
            PendingAction a;
            a.kind  = PendingActionKind::LaunchWorld;
            a.world = w;
            // Called by the router, so mMutex is held. The loading screen is drawn before the action runs.
            if (!mLastInGame.load(std::memory_order_relaxed)) resetLoadingStateLocked(ui::LoadingContextKind::World, steadyNowSec());
            enqueueAction(std::move(a));
        };
        cbs.onConnectServer = [this](SavedServer const& s) {
            PendingAction a;
            a.kind   = PendingActionKind::ConnectServer;
            a.server = s;
            if (!mLastInGame.load(std::memory_order_relaxed)) resetLoadingStateLocked(ui::LoadingContextKind::Server, steadyNowSec());
            enqueueAction(std::move(a));
        };
        cbs.onResumeGame = [this]() {
            enqueueAction(PendingAction{PendingActionKind::ResumeGame});
        };
        cbs.onCreateWorld = [this](NewWorldOptions const& opts) {
            PendingAction a;
            a.kind     = PendingActionKind::CreateWorld;
            a.newWorld = opts;
            enqueueAction(std::move(a));
        };
        cbs.getClipboard = []() { return readClipboardUtf8(); };
        cbs.setClipboard = [](std::string const& text) { writeClipboardUtf8(text); };
        cbs.onRespawn = [this]() {
            enqueueAction(PendingAction{PendingActionKind::Respawn});
        };
        cbs.onLeaveWorld = [this]() {
            enqueueAction(PendingAction{PendingActionKind::LeaveWorld});
        };
        cbs.onQuitGame = [this]() {
            enqueueAction(PendingAction{PendingActionKind::QuitGame});
        };
        cbs.onOpenVanillaUi = [this]() {
            PendingAction act{PendingActionKind::OpenVanillaUi};
            act.openPauseMenu = mLastInGame.load(std::memory_order_relaxed); // the pause menu's button; F9 only switches
            enqueueAction(std::move(act));
        };
        cbs.onOpenVanillaCreateWorld = [this]() {
            enqueueAction(PendingAction{PendingActionKind::OpenVanillaCreateWorld});
        };
        cbs.onEditWorld = [this](LocalWorldEntry const& world) {
            PendingAction a;
            a.kind  = PendingActionKind::OpenVanillaEditWorld;
            a.world = world;
            enqueueAction(std::move(a));
        };
        cbs.onDeleteWorld = [this](LocalWorldEntry const& world) {
            PendingAction a;
            a.kind  = PendingActionKind::DeleteWorld;
            a.world = world;
            enqueueAction(std::move(a));
        };
        cbs.onOpenVanillaSettings = [this](ui::VanillaSettingsPage page) {
            PendingAction a;
            a.kind         = PendingActionKind::OpenVanillaSettings;
            a.settingsPage = page;
            enqueueAction(std::move(a));
        };
        cbs.onRefreshWorlds = [this]() {
            enqueueAction(PendingAction{PendingActionKind::RefreshWorlds});
        };
        cbs.onRefreshServers = [this]() {
            enqueueAction(PendingAction{PendingActionKind::RefreshServers});
        };
        cbs.onApplySetting = [this](GameSettingItem const& it) {
            PendingAction a;
            a.kind    = PendingActionKind::ApplySetting;
            a.setting = it;
            enqueueAction(std::move(a));
        };
        cbs.onConfigChanged = [this]() {
            enqueueAction(PendingAction{PendingActionKind::SaveConfig});
        };
        cbs.onPlayClick = [this]() {
            enqueueAction(PendingAction{PendingActionKind::PlayClick});
        };
        cbs.onPriorityFolder = [this]() { enqueueAction(PendingAction{PendingActionKind::OpenPriorityFolder}); };
        cbs.onSavePriority = [this](PriorityProfiles profiles) {
            PendingAction a{PendingActionKind::SavePriority};
            a.profiles = std::move(profiles);
            enqueueAction(std::move(a));
        };
        cbs.onRequestPacks = [this]() {
            enqueueAction(PendingAction{PendingActionKind::RequestPacks});
        };
        cbs.onApplyPacks = [this](std::vector<PackInfo> const& packs) {
            PendingAction a;
            a.kind  = PendingActionKind::ApplyPacks;
            a.packs = packs;
            enqueueAction(std::move(a));
        };
        cbs.onOpenPackFolder = [this]() {
            enqueueAction(PendingAction{PendingActionKind::OpenPackFolder});
        };
        cbs.onRequestGameRules = [this]() {
            enqueueAction(PendingAction{PendingActionKind::RequestGameRules});
        };
        cbs.onRequestDataPacks = [this]() {
            enqueueAction(PendingAction{PendingActionKind::RequestDataPacks});
        };
        cbs.onOpenDataPackFolder = [this]() {
            enqueueAction(PendingAction{PendingActionKind::OpenDataPackFolder});
        };
        cbs.onCancelJoin = [this]() {
            enqueueAction(PendingAction{PendingActionKind::CancelJoin});
        };

        mRouter = std::make_unique<ui::MenuRouter>(mConfig, mPinger, std::move(cbs));
        initCfg = mConfig;
    }

    PackPinner::instance().install(
        &self.getLogger(),
        kCompanionPackUuid,
        initCfg.enabled && (initCfg.hud.enabled || initCfg.container.enabled)
    );
    ContainerBridge::instance().setGameDataRoot(mGameDataRoot);
    auto containerCfg    = initCfg.container;
    containerCfg.enabled = containerCfg.enabled && initCfg.enabled;
    if (!ContainerBridge::instance().install(containerCfg)) {
        self.getLogger().warn("JavaUI: container hooks unavailable; inventory shortcuts and tooltips stay Bedrock's.");
    }

    try {
        mClientUpdateInstalled = JavaUIClientUpdateHook::hook() == 0;
        mGrabMouseInstalled    = mClientUpdateInstalled && JavaUIGrabMouseHook::hook() == 0;
        mHudTickInstalled      = mGrabMouseInstalled && JavaUIHudTickHook::hook() == 0;
    } catch (...) {
        // Each successful installation was recorded before attempting the next hook.
    }
    if (!mClientUpdateInstalled || !mGrabMouseInstalled || !mHudTickInstalled) {
        self.getLogger().error("JavaUI: required hook installation failed, rolling back.");
        disable(self);
        return false;
    }
    try {
        if (!mTooltipHookInstalled.load()) mTooltipHookInstalled.store(JavaUIHoverTextHook::hook() == 0);
    } catch (...) {
        mTooltipHookInstalled.store(false);
    }
    try {
        if (!mFontHookInstalled.load()) mFontHookInstalled.store(JavaUIFontTypeHook::hook() == 0);
    } catch (...) {
        mFontHookInstalled.store(false);
    }
    if (!mFontHookInstalled.load()) self.getLogger().warn("JavaUI: Bedrock's dialogs keep its own font (hook unavailable).");
    if (!mTooltipHookInstalled.load()) self.getLogger().warn("JavaUI: using vanilla hover text (hook unavailable).");
    // Optional: without it the Disconnect screen still appears, just with generic reason text.
    if (!mDisconnectHookInstalled.load(std::memory_order_acquire)) {
        bool ok = false;
        try {
            ok = (JavaUIDisconnectPacketReadHook::hook() == 0);
        } catch (...) {
            ok = false;
        }
        mDisconnectHookInstalled.store(ok, std::memory_order_release);
        if (!ok) self.getLogger().warn("JavaUI: DisconnectPacket hook unavailable; disconnect reasons will be generic.");
    }
    // Optional: without it Bedrock's post-exit Play screen can flash for a moment when leaving a world.
    if (kInstallOreUISceneHook && !mOreUIHookInstalled.load(std::memory_order_acquire)) {
        bool ok = false;
        try {
            ok = (JavaUIOreUISceneRenderHook::hook() == 0);
        } catch (...) {
            ok = false;
        }
        mOreUIHookInstalled.store(ok, std::memory_order_release);
        if (!ok) self.getLogger().warn("JavaUI: OreUI scene render hook unavailable; the post-exit Play screen may flash.");
    }
    // Optional: without them Bedrock's death overlay and post-exit world list are shown as in vanilla.
    if (!mRouteHooksInstalled.load(std::memory_order_acquire)) {
        bool pushOk   = false;
        bool goBackOk = false;
        bool traceOk  = false;
        try {
            pushOk   = (JavaUIRouterPushHook::hook() == 0);
            goBackOk = (JavaUIRouterGoBackHook::hook() == 0);
            traceOk  = (JavaUIRouterOnChangeHook::hook() == 0); // also tracks the current route
            if (kDiagRouteTrace) {
                traceOk = (JavaUIRouterReplaceHook::hook() == 0) && traceOk;
            }
        } catch (...) {
        }
        mRoutePushHook   = pushOk;
        mRouteGoBackHook = goBackOk;
        mRouteTraceHook  = traceOk;
        mRouteHooksInstalled.store(pushOk || goBackOk || traceOk, std::memory_order_release);
        // The death route may only be blocked when Bedrock's matching goBack() can be skipped too.
        mRouteBlockingReady.store(pushOk && goBackOk, std::memory_order_release);
        self.getLogger().info(
            "JavaUI: router hooks push={} goBack={} trace={}",
            pushOk ? 1 : 0,
            goBackOk ? 1 : 0,
            traceOk ? 1 : 0
        );
        traceLine((pushOk && goBackOk && traceOk) ? "route hooks: installed" : "route hooks: some failed");
    }

    auto& bus = ll::event::EventBus::getInstance();

    // 1. BeforeUIRenderEvent (High):
    //    (a) Hide replaced vanilla HUD widgets directly in VisualTree so server resource packs never double.
    //    (b) Suppress vanilla start/pause/loading/disconnect while keeping 3D panorama!
    mBeforeRenderListener = bus.emplaceListener<ll::event::render::BeforeUIRenderEvent>(
        [this](ll::event::render::BeforeUIRenderEvent& ev) {
            tooltipPass = {&ev.uiRenderContext()};
            tooltipScreen = ev.screenView().mController.get();
            if (mShutdown.load(std::memory_order_acquire)) return;
            auto ciRef = ll::service::getClientInstance();
            if (!ciRef) return;
            auto& ci = ciRef.value();

            try {
                std::string const viewName = getViewScreenName(ev.screenView());
                std::string const rootName = getViewRootName(ev.screenView());
                if (isBackgroundCubemapName(viewName) || isBackgroundCubemapName(rootName)) {
                    if (mLoadingPanelHidden.load(std::memory_order_relaxed)) {
                        mLoadingCubemapFrames.fetch_add(1, std::memory_order_relaxed);
                    }
                    if constexpr (kDiagRouteTrace) mDiagCubemapFrames.fetch_add(1, std::memory_order_relaxed);
                    return;
                }
                if constexpr (kDiagRouteTrace) if (isStartScreenName(viewName)) mDiagStartFrames.fetch_add(1, std::memory_order_relaxed);

                // Direct VisualTree suppression for replaced HUD widgets (immune to server resource-pack priority).
                if (viewName == "hud_screen") {
                    // The HUD is up, so no loading panel is hidden any more (the flag otherwise swallows clicks when
                    // Bedrock goes from its progress screen straight to the HUD).
                    mLoadingPanelHidden.store(false, std::memory_order_relaxed);
                    HudModuleConfig hudCfg;
                    bool            modEnabled = true;
                    {
                        std::lock_guard lock(mMutex);
                        modEnabled = mConfig.enabled;
                        hudCfg     = mConfig.hud;
                    }
                    auto const& tree = raw(ev.screenView().mVisualTree);
                    if (tree) {
                        static thread_local HudControlCache<UIControl, ControlAccess> cache;
                        cache.apply(raw(tree->mRootControl), modEnabled, hudCfg, [&](char const* name) {
                            return tree->getControlByName(name, true);
                        });
                    }
                    return;
                }

                EffectiveScreenState const es       = resolveEffectiveScreenState(ci, viewName);
                // NEVER cancel BeforeUIRenderEvent on progress/loading screens so Bedrock's own
                // ScreenView::render & world_loading_progress_screen transition run uninterrupted!
                if (isProgressScreenName(viewName)) {
                    // Java's loading / connecting screens show the menu background over the panorama, so the
                    // Bedrock progress panel is hidden (its ScreenView::render keeps running) instead of covered.
                    // While loading, the way to its resource pack dialog stays open, and the dialog is never hidden:
                    // the join waits for the answer.
                    bool             hidePanel = false;
                    bool             hideRoot  = false;
                    bool             popupOnly = false;
                    char const*      reveal    = nullptr;
                    auto const       root      = viewRoot(ev.screenView());
                    {
                        std::lock_guard lock(mMutex);
                        double const now = steadyNowSec();
                        if (mRouter && isMenuTakeoverActiveLocked() && mConfig.menu.replaceLoadingScreen && !mRouter->isVanillaBypass()) {
                            hideRoot = mPendingDisconnect || keepingJoinResultLocked() || now < mCancelJoinUntilSec;
                            if (mJoinPopupOpen && !hideRoot && root && mServerJoinAttempt
                                && (isServerJoinScreenName(es.effectiveScreen) || isServerJoinScreenName(viewName))
                                && !progressHider.hasPopup(*root)) {
                                mJoinPopupOpen = false;
                                mBedrockProgress = false;
                                mJoinCoveredSinceSec = now;
                                mRouter->openScreen(ui::MenuScreenId::Loading);
                                if (mMod && mConfig.verboseLog) mMod->getLogger().info("JavaUI: join dialog closed, resuming Java loading");
                            }
                            bool const covering = !hideRoot && !mBedrockProgress && root != nullptr
                                               && mRouter->currentScreen() == ui::MenuScreenId::Loading;
                            if (covering && mLoadingKind != ui::LoadingContextKind::Saving) {
                                bool const join = mServerJoinAttempt.has_value() || isServerJoinScreenName(es.effectiveScreen);
                                if (join && mJoinCoveredSinceSec < 0.0) mJoinCoveredSinceSec = now;
                                if (progressHider.hasPopup(*root)) {
                                    mJoinPopupOpen = true;
                                    reveal = "a dialog";
                                }
                                else if (progressHider.hasNewPart(root)) reveal = "a new part";
                                else if (join && now - mJoinCoveredSinceSec > kJoinCoveredMaxSec) reveal = "a long wait";
                            }
                            if (reveal) {
                                mBedrockProgress = true;
                                mLoadingPanelHidden.store(false, std::memory_order_release);
                                mRouter->closeOverlay();
                                mOverlayOpen.store(false, std::memory_order_release);
                            } else if (covering && ui::loadingScreenIsTranslucent(mConfig.uiStyle, mLoadingKind)) {
                                hidePanel = true;
                            }
                            popupOnly = mJoinPopupOpen && mBedrockProgress && !hideRoot;
                        }
                    }
                    if (reveal && mMod) mMod->getLogger().info("JavaUI: showing Bedrock's loading screen: {}", reveal);
                    if (root) {
                        // A screen without a place for dialogs is hidden as a whole.
                        // Behind the resource pack question the panel stays hidden too (no frame of Bedrock's
                        // connecting screen), but clicks go to Bedrock: mLoadingPanelHidden stays off.
                        if (hidePanel) hideRoot = !progressHider.hide(root);
                        else if (popupOnly) progressHider.hide(root);
                        else progressHider.restore(*root);
                    }
                    setRootHidden(ev.screenView(), hideRoot);
                    hidePanel = hidePanel || hideRoot;
                    mLoadingPanelHidden.store(hidePanel, std::memory_order_relaxed);
                    if (hidePanel) mLoadingPanelHiddenFrames.fetch_add(1, std::memory_order_relaxed);
                    return;
                }

                double const nowSec = steadyNowSec();

                // A JSON-UI Bedrock screen on top while a world is starting from JavaUI: draw the Java loading
                // screen instead of it (OreUI screens cannot be covered this way).
                // Not the pause screen: that one has its own Java screen below, also while a start is still settling.
                if (!viewName.empty() && viewName == es.effectiveScreen && !isNonBlockingOverlayScreenName(viewName)
                    && viewName != "pause_screen"
                    && !isStartScreenName(viewName) && viewName != "hud_screen") {
                    bool launching = false;
                    {
                        std::lock_guard lock(mMutex);
                        launching = mRouter && isMenuTakeoverActiveLocked() && !mRouter->isVanillaBypass()
                                 && nowSec >= mReturnToTitleAfterExitUntilSec
                                 && (mRouter->isLaunchTransitionActive(nowSec)
                                     || mLocalLaunchPending.load(std::memory_order_acquire));
                    }
                    if (launching) {
                        ui::LiveMenuContext ctx;
                        syncRouterState(ci, ctx, nowSec, viewName);
                        bool drawLoading = false;
                        {
                            std::lock_guard lock(mMutex);
                            drawLoading = mRouter && mRouter->currentScreen() == ui::MenuScreenId::Loading;
                        }
                        if (drawLoading && renderMenuPass(ci, ev.uiRenderContext(), ctx, nowSec)) ev.cancel();
                        return;
                    }
                }

                bool         inExitWindow = false;
                {
                    std::lock_guard lock(mMutex);
                    inExitWindow = nowSec < mReturnToTitleAfterExitUntilSec;
                    if (inExitWindow) noteExitViewLocked(viewName, es.effectiveScreen, 1, 0, 0);
                }
                // Suppress transient post-exit OreUI Play screen ("ui://./hbui/index.html") before it can flash a single frame.
                // While leaving, an unnamed view (OreUI before its route resolves) is covered the same way.
                bool const unnamedDuringExit = inExitWindow && viewName.empty()
                                            && (es.effectiveScreen.empty() || isPostExitPlayScreenName(es.effectiveScreen));
                bool const namedPlay = isPostExitPlayScreenName(viewName) || isPostExitPlayScreenName(es.effectiveScreen);
                if (!kDiagPassiveExit && (unnamedDuringExit || namedPlay)) {
                    bool                suppressPostExit = false;
                    ui::LiveMenuContext ctx;
                    {
                        std::lock_guard lock(mMutex);
                        if (nowSec < mReturnToTitleAfterExitUntilSec && mRouter
                            && isMenuTakeoverActiveLocked() && !mRouter->isVanillaBypass()
                            && !mTemporaryVanillaReturn) {
                            // Only the named Play screen arms the pop: an unnamed view may still be mid-save.
                            if (namedPlay) mObservedPostExitPlayView = true;
                            openPostExitCoverLocked(ctx, nowSec);
                            suppressPostExit = true;
                        }
                    }
                    if (suppressPostExit) {
                        if (renderMenuPass(ci, ev.uiRenderContext(), ctx, nowSec)) {
                            ev.cancel();
                            std::lock_guard lock(mMutex);
                            noteExitViewLocked(viewName, es.effectiveScreen, 0, 1, 0);
                        }
                        return;
                    }
                }

                bool const suppress = isSuppressibleMenuScreen(viewName);
                if (!suppress) return;

                bool const isTopView = isSameSuppressibleScreen(viewName, es.effectiveScreen);

                if (!isTopView) {
                    if (viewName == "pause_screen" || isStartScreenName(viewName)) {
                        std::lock_guard lock(mMutex);
                        bool const withinResume = (nowSec - mResumeRequestedAtSec) < 0.28 && (mResumePending || (mRouter && mRouter->isResumePending()));
                        bool const withinExit   = !kDiagPassiveExit && isStartScreenName(viewName)
                                               && (nowSec < mExitTransitionUntilSec
                                                   || (inExitWindow && mPendingDisconnect && mConfig.menu.replaceDisconnect));
                        // Joining a world: Bedrock's title (start_screen) keeps fading out under the Java loading
                        // screen after the world is already drawn (screenshot 2026-12-10). It is never the top view
                        // then, and nothing of it may show while a world is starting or loaded.
                        bool const withinJoin = isStartScreenName(viewName) && mRouter && !mTemporaryVanillaReturn
                                             && nowSec >= mReturnToTitleAfterExitUntilSec
                                             && (keepingJoinResultLocked() || mLastInGame.load(std::memory_order_relaxed)
                                                 || mRouter->isLaunchTransitionActive(nowSec)
                                                 || mLocalLaunchPending.load(std::memory_order_acquire));
                        // Bedrock's pause screen already draws for some frames before it is the top scene (and after).
                        // The Java one replaces it as soon as it is. Bounded, so it can never stay invisible.
                        bool pauseTransition = false;
                        if (viewName == "pause_screen" && mConfig.menu.replacePauseScreen && !mTemporaryVanillaReturn) {
                            bool const background = isAnotherProcessForeground();
                            pauseTransition       = mPauseBelowCover.cover(nowSec, !background);
                            if (mPauseBelowCover.justExpired() && mMod) {
                                mMod->getLogger().info(
                                    "JavaUI: Bedrock's pause screen stays below '{}' (closing={})", es.effectiveScreen, !es.hasPauseScene
                                );
                            }
                        }
                        bool const underProgress = isStartScreenName(viewName) && isProgressScreenName(es.effectiveScreen)
                                                && mConfig.menu.replaceTitleScreen && mConfig.menu.replaceLoadingScreen
                                                && !mTemporaryVanillaReturn && mRouter && mRouter->isOpen();
                        bool const leaveOut = (withinResume || withinExit || withinJoin || pauseTransition || underProgress)
                                           && isMenuTakeoverActiveLocked() && mRouter && !mRouter->isVanillaBypass();
                        // The pause screen is hidden, not cancelled: without its ScreenView::render its transition may
                        // not go on, and then the rest of it shows once the limit is over (JavaPack log 2027-01-01).
                        if (viewName == "pause_screen") setRootHidden(ev.screenView(), leaveOut);
                        else if (leaveOut) ev.cancel();
                    }
                    return;
                }

                if (viewName == "pause_screen") setRootHidden(ev.screenView(), false); // on top now: Java's is drawn instead

                ui::LiveMenuContext ctx;
                syncRouterState(ci, ctx, nowSec, viewName);

                bool shouldRenderAndCancel = false;
                bool shouldCancelOnly      = false;
                {
                    std::lock_guard lock(mMutex);
                    if (mRouter && isMenuTakeoverActiveLocked() && !mRouter->isVanillaBypass()) {
                        bool const withinResume = (nowSec - mResumeRequestedAtSec) < 0.28 && (mResumePending || mRouter->isResumePending());
                        if (viewName == "pause_screen" && mConfig.menu.replacePauseScreen && withinResume) {
                            shouldCancelOnly = true;
                        } else if (mRouter->isOpen() && isSameSuppressibleScreen(viewName, ctx.topScreenName)) {
                            shouldRenderAndCancel = true;
                        }
                    }
                }

                if (shouldCancelOnly) {
                    mLastBeforeRenderSec.store(nowSec, std::memory_order_relaxed);
                    ev.cancel();
                } else if (shouldRenderAndCancel) {
                    if (renderMenuPass(ci, ev.uiRenderContext(), ctx, nowSec)) {
                        mLastBeforeRenderSec.store(nowSec, std::memory_order_relaxed);
                        ev.cancel();
                    }
                }
            } catch (...) {
            }
        },
        ll::event::EventPriority::High
    );

    // 2. AfterUIRenderEvent (Lowest): HUD + Tab + 0ms Pause + Suppressible fallback
    mAfterRenderListener = bus.emplaceListener<ll::event::render::AfterUIRenderEvent>(
        [this](ll::event::render::AfterUIRenderEvent& ev) {
            tooltipPass = {};
            tooltipScreen = nullptr;
            if (mShutdown.load(std::memory_order_acquire)) return;
            auto ciRef = ll::service::getClientInstance();
            if (!ciRef) return;
            auto& ci = ciRef.value();

            try {
                std::string const viewName = getViewScreenName(ev.screenView());
                std::string const rootName = getViewRootName(ev.screenView());
                // Hidden for the drawing only (BeforeUIRenderEvent). The view is kept for the next pause menu, and one that
                // closed while hidden never finished opening again, without taking any input (JavaPack 2027-01-01).
                if (viewName == "pause_screen") setRootHidden(ev.screenView(), false);
                // Draw on the surviving view only while no normal menu or progress view owns this frame.
                if (viewName == "toast_screen" && mOwnServerRoutes.load(std::memory_order_acquire)) {
                    double const now = steadyNowSec();
                    if (!resolveEffectiveScreenState(ci).effectiveScreen.empty()) return;
                    ui::LiveMenuContext ctx;
                    {
                        std::lock_guard lock(mMutex);
                        bool const late = now < mLateTeardownUntilSec.load(std::memory_order_acquire) && keepingJoinResultLocked();
                        if ((!late && ((!mPendingDisconnect && now >= mCancelJoinUntilSec) || now >= mReturnToTitleAfterExitUntilSec))
                            || !mRouter || !isMenuTakeoverActiveLocked() || mRouter->isVanillaBypass() || mTemporaryVanillaReturn
                            || !mConfig.menu.replaceDisconnect) return;
                        openPostExitCoverLocked(ctx, now);
                    }
                    renderMenuPass(ci, ev.uiRenderContext(), ctx, now);
                    return;
                }
                if (viewName.empty() || isBackgroundCubemapName(viewName) || isBackgroundCubemapName(rootName)
                    || isNonBlockingOverlayScreenName(viewName)) {
                    return;
                }

                double const nowSec = steadyNowSec();
                auto&        uictx  = ev.uiRenderContext();
                auto         clip   = uictx.getFullClippingRectangle();
                float        sw     = clip._x1 - clip._x0;
                float        sh     = clip._y1 - clip._y0;
                if (!(std::isfinite(sw) && std::isfinite(sh) && sw >= 64.0f && sh >= 64.0f)) return;

                // HoverTextRenderer owns the tooltip pass. Never draw it again on HUD/overlay views.
                if (isContainerScreenName(viewName) || ContainerBridge::instance().isContainerOpen()) {
                    mLastHudActive.store(false, std::memory_order_relaxed);
                    return;
                }

                EffectiveScreenState const es = resolveEffectiveScreenState(ci, viewName);
                {
                    std::lock_guard lock(mMutex);
                    if (nowSec < mReturnToTitleAfterExitUntilSec) noteExitViewLocked(viewName, es.effectiveScreen, 0, 0, 1);
                }

                // B0. Progress / Loading screen overlay drawn AFTER vanilla ScreenView::render completes
                //     so Bedrock's local_world_load state machine never stalls!
                //     Also cover the transient post-exit OreUI Play screen while tickExitReturnToTitle pops it.
                bool coverPostExitPlay = false;
                if (isPostExitPlayScreenName(viewName) || isPostExitPlayScreenName(es.effectiveScreen)) {
                    std::lock_guard lock(mMutex);
                    if (nowSec < mReturnToTitleAfterExitUntilSec && mRouter
                        && isMenuTakeoverActiveLocked() && !mRouter->isVanillaBypass()
                        && !mTemporaryVanillaReturn) {
                        mObservedPostExitPlayView = true;
                        coverPostExitPlay         = true;
                    }
                }
                if constexpr (kDiagPassiveExit) {
                    bool leaving = coverPostExitPlay;
                    {
                        std::lock_guard lock(mMutex);
                        leaving = leaving || nowSec < mExitTransitionUntilSec || nowSec < mReturnToTitleAfterExitUntilSec;
                    }
                    if (leaving) return;
                }
                if (coverPostExitPlay) {
                    ui::LiveMenuContext ctx;
                    {
                        std::lock_guard lock(mMutex);
                        openPostExitCoverLocked(ctx, nowSec);
                    }
                    renderMenuPass(ci, uictx, ctx, nowSec);
                    return;
                }
                if (isProgressScreenName(viewName) || isProgressScreenName(es.effectiveScreen)
                    || ci.isShowingProgressScreen() || ci.isShowingLoadingScreen()) {
                    ui::LiveMenuContext ctx;
                    syncRouterState(ci, ctx, nowSec, viewName);
                    bool shouldDrawLoading = false;
                    {
                        std::lock_guard lock(mMutex);
                        shouldDrawLoading = (mRouter && isMenuTakeoverActiveLocked() && mConfig.menu.replaceLoadingScreen
                                             && !mRouter->isVanillaBypass()
                                             && (mRouter->currentScreen() == ui::MenuScreenId::Loading
                                                 || ui::keepMenuDuringLateTeardown(mRouter->currentScreen())));
                        // Once per frame: the title below the progress screen gets this event, too, and a second
                        // translucent layer looks darker.
                        if (isProgressScreenName(viewName)) mProgressViewDrawnSec = nowSec;
                        else if (nowSec - mProgressViewDrawnSec < 0.25) shouldDrawLoading = false;
                    }
                    if (shouldDrawLoading) {
                        renderMenuPass(ci, uictx, ctx, nowSec);
                    }
                    return;
                }

                // B. Fallback render if a suppressible menu screen missed BeforeUIRenderEvent
                if (isSuppressibleMenuScreen(viewName) && isSameSuppressibleScreen(viewName, es.effectiveScreen)) {
                    double const lastBefore = mLastBeforeRenderSec.load(std::memory_order_relaxed);
                    if ((nowSec - lastBefore) >= 0.045) {
                        ui::LiveMenuContext ctx;
                        syncRouterState(ci, ctx, nowSec, viewName);
                        bool shouldFallback = false;
                        {
                            std::lock_guard lock(mMutex);
                            shouldFallback = (mRouter && isMenuTakeoverActiveLocked() && !mRouter->isVanillaBypass() && mRouter->isOpen());
                        }
                        if (shouldFallback) {
                            renderMenuPass(ci, uictx, ctx, nowSec);
                        }
                    }
                    return;
                }

                // C. In-game HUD + Tab List + 0ms Java Pause overlay on hud_screen
                if (viewName == "hud_screen") {
                    ui::LiveMenuContext ctx;
                    syncRouterState(ci, ctx, nowSec, viewName);
                    bool const hudClean = mLastHudActive.load(std::memory_order_relaxed);

                    JavaUIConfig cfgCopy;
                    bool         pauseOpen = false;
                    std::string  sessionName;
                    {
                        std::lock_guard lock(mMutex);
                        cfgCopy     = mConfig;
                        sessionName = mLastSessionName;
                        // Only draw 0ms Pause on hud_screen when vanilla pause_screen is NOT itself rendering on top.
                        pauseOpen = (!isSuppressibleMenuScreen(es.effectiveScreen) && mRouter && isMenuTakeoverActiveLocked()
                                     && !mRouter->isVanillaBypass() && mRouter->isOpen()
                                     && mRouter->currentScreen() != ui::MenuScreenId::Loading);
                    }
                    if (!cfgCopy.enabled) return;

                    bool const showTab = cfgCopy.tab.enabled && !pauseOpen
                                      && (cfgCopy.tab.holdMode ? mTabHeld.load(std::memory_order_acquire)
                                                               : mTabToggled.load(std::memory_order_acquire));

                    // Java keeps its HUD while the chat is open.
                    bool const hudBehindChat = es.hasChatScene && !es.isDeath && !es.hasPauseScene && !es.hasProgressScene
                                            && mLastInGame.load(std::memory_order_relaxed);
                    bool const drawHud       = (hudClean || hudBehindChat) && cfgCopy.hud.enabled;

                    if (!drawHud && !(hudClean && showTab) && !pauseOpen) return;

                    ClipRestoreGuard clipGuard(uictx);
                    float const scale = drawScale(ci, cfgCopy.guiScalePercent, sw, sh);
                    sw /= scale;
                    sh /= scale;
                    if (pauseOpen) {
                        mLastScreenW.store(sw, std::memory_order_relaxed);
                        mLastScreenH.store(sh, std::memory_order_relaxed);
                    }
                    NativeRenderer   nr(uictx, &ci, clip._x0, clip._y0, scale);

                    if (drawHud) {
                        HudSnapshot snap = mHudCollector.collectHud(ci, nowSec);
                        if (hudBehindChat) snap.hudHidden = false; // the chat counts as a menu there
                        ui::renderJavaHud(nr, snap, cfgCopy.hud, cfgCopy.uiStyle, sw, sh, nowSec);
                    }

                    if (hudClean && showTab) {
                        TabListSnapshot tabSnap = mHudCollector.collectTabList(ci, sessionName);
                        ui::renderJavaTabList(nr, tabSnap, cfgCopy.tab, cfgCopy.uiStyle, sw, sh, nowSec);
                    }

                    if (pauseOpen) {
                        auto const ptr = getGuiCursorPos(sw, sh, mCachedHwnd, &mLastClientW, &mLastClientH);
                        std::lock_guard lock(mMutex);
                        if (ptr.x >= 0.0f && ptr.y >= 0.0f) mLastPointer = ptr;
                        if (mRouter) {
                            mRouter->render(nr, sw, sh, mLastPointer, ctx, nowSec);
                            if (mRouter->currentScreen() == ui::MenuScreenId::Death) {
                                mDeathDrawFrames.fetch_add(1, std::memory_order_relaxed);
                            }
                        }
                    }

                    nr.flush();
                }
            } catch (...) {
            }
        },
        ll::event::EventPriority::Lowest
    );

    // 3. KeyInputEvent: Edge-triggered Esc (0ms pause + swallow Esc key-up), F9 toggle, Tab list, Container shortcuts, OEM text
    mKeyListener = bus.emplaceListener<ll::event::input::KeyInputEvent>(
        [this](ll::event::input::KeyInputEvent& ev) {
            if (mShutdown.load(std::memory_order_acquire)) return;

            try {
                int const  vk   = ev.keyCode();
                bool const down = ev.isDown();

                // Always clear Esc state & swallow matching Esc key-up so Bedrock never sees a stale Esc release!
                if (!down && vk == VK_ESCAPE) {
                    std::lock_guard lock(mMutex);
                    mEscHeld = false;
                    if (mSwallowNextEscUp) {
                        mSwallowNextEscUp = false;
                        ev.cancel();
                        return;
                    }
                    if (mOverlayOpen.load(std::memory_order_acquire)) {
                        ev.cancel();
                    }
                    return;
                }

                if (isAnotherProcessForeground()) {
                    mTabHeld.store(false, std::memory_order_release);
                    std::lock_guard lock(mMutex);
                    mEscHeld          = false;
                    mSwallowNextEscUp = false;
                    mVanillaHeldMouseButtons.fill(false);
                    mConsumedMouseButtons.fill(false);
                    return;
                }
                (void)refreshGameHwnd(mCachedHwnd);

                bool const   ctrl   = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
                bool const   shft   = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
                double const nowSec = steadyNowSec();

                int  toggleKeyVk = 0x78;
                int  tabKeyVk    = 0x09;
                bool tabHold     = true;
                bool tabEnabled  = true;
                {
                    std::lock_guard lock(mMutex);
                    if (down && (vk == VK_ESCAPE || vk == VK_RETURN || vk == VK_SPACE) && mServerJoinAttempt
                        && (mBedrockProgress || nowSec - mServerJoinAttempt->lastDialogSec < 0.5)) {
                        mServerJoinAttempt->lastNativeInputSec = nowSec;
                    }
                    toggleKeyVk = mConfig.vanillaToggleKeyVk;
                    tabKeyVk    = mConfig.tab.tabKeyVk;
                    tabHold     = mConfig.tab.holdMode;
                    tabEnabled  = mConfig.enabled && mConfig.tab.enabled;
                }

                // Emergency Vanilla UI toggle (default F9)
                if (down && toggleKeyVk != 0 && vk == toggleKeyVk) {
                    std::lock_guard lock(mMutex);
                    if (mRouter) {
                        bool const next             = !mRouter->isVanillaBypass();
                        mTemporaryVanillaReturn     = false;
                        mSawNonStartSinceTempBypass = false;
                        mRouter->setVanillaBypass(next);
                        mOverlayOpen.store(false, std::memory_order_release);
                        if (next) {
                            mOwnServerRoutes.store(false);
                            mServerMenuVisible.store(false);
                            mBlockPlayRouteUntilSec.store(0.0);
                            mLateJoinErrorUntilSec.store(0.0);
                            mLateTeardownUntilSec.store(0.0);
                            mLateWaitUntilSec.store(0.0);
                            mDeferredStart.reset();
                            mHideOreUIUntilSec.store(0.0);
                            mHideOreUIGraceUntilSec.store(0.0);
                            mHideOreUIForLaunchUntilSec.store(0.0);
                            mReturnToTitleAfterExitUntilSec = 0.0;
                            mExitTransitionUntilSec = 0.0;
                            mCancelJoinUntilSec = 0.0;
                            mLastJoinScreenSeenSec = -1.0e9;
                            clearServerJoinAttemptLocked();
                            mPendingDisconnect.reset();
                            mPendingReconnect.reset();
                            mRouter->clearLaunchTransition();
                            enqueueAction(PendingAction{PendingActionKind::OpenVanillaUi});
                        }
                    }
                    ev.cancel();
                    return;
                }

                // Tab Player List key: ONLY intercept on clean in-world HUD so chat_screen (JavaChat Tab completion),
                // menus, signs, command blocks, and containers always receive Tab untouched!
                if (tabEnabled && tabKeyVk != 0 && vk == tabKeyVk) {
                    if (!down && mTabHeld.exchange(false, std::memory_order_acq_rel)) {
                        // Release held Tab list cleanly; only swallow if still on clean HUD.
                        if (mLastHudActive.load(std::memory_order_acquire) && !mOverlayOpen.load(std::memory_order_acquire)) {
                            ev.cancel();
                        }
                        return;
                    }
                    if (mLastHudActive.load(std::memory_order_acquire) && !mOverlayOpen.load(std::memory_order_acquire)
                        && !ContainerBridge::instance().isContainerOpen()) {
                        if (tabHold) {
                            mTabHeld.store(down, std::memory_order_release);
                        } else if (down) {
                            mTabToggled.store(!mTabToggled.load(std::memory_order_acquire), std::memory_order_release);
                        }
                        ev.cancel();
                        return;
                    }
                }

                // Official Java Container shortcuts (1-9, F, Q, Ctrl+Q)
                if (down && ContainerBridge::instance().isContainerOpen()) {
                    if (ContainerBridge::instance().handleKeyDown(vk, ctrl, shft)) {
                        ev.cancel();
                        return;
                    }
                }

                // Edge-triggered Esc handling
                if (vk == VK_ESCAPE && down) {
                    std::lock_guard lock(mMutex);
                    if (mEscHeld && (nowSec - mLastEscDownSec) > 0.08 && (GetAsyncKeyState(VK_ESCAPE) & 0x8000) == 0) {
                        mEscHeld          = false;
                        mSwallowNextEscUp = false;
                    }
                    if (mEscHeld) {
                        if (mOverlayOpen.load(std::memory_order_acquire) || mSwallowNextEscUp) {
                            ev.cancel();
                        }
                        return;
                    }
                    mEscHeld        = true;
                    mLastEscDownSec = nowSec;

                    // 0ms In-Game Pause Menu trigger when playing in world on clean HUD
                    if (!mOverlayOpen.load(std::memory_order_acquire) && mLastHudActive.load(std::memory_order_relaxed)
                        && mRouter && isMenuTakeoverActiveLocked() && mConfig.menu.replacePauseScreen && !mRouter->isVanillaBypass()
                        && !ContainerBridge::instance().isContainerOpen()) {
                        mResumePending = false;
                        mRouter->setResumePending(false);
                        mRouter->openScreen(ui::MenuScreenId::Pause);
                        mOverlayOpen.store(true, std::memory_order_release);
                        mSwallowNextEscUp = true;
                        enqueueAction(PendingAction{PendingActionKind::PauseGame});
                        ev.cancel();
                        return;
                    }
                }

                // Active JavaUI Menu keyboard handling
                if (mOverlayOpen.load(std::memory_order_acquire)) {
                    if (!down) {
                        ev.cancel();
                        return;
                    }
                    ui::LiveMenuContext ctx;
                    std::lock_guard     lock(mMutex);
                    if (mRouter && mRouter->isOpen() && mRouter->currentScreen() != ui::MenuScreenId::Loading) {
                        bool consumed = mRouter->onKeyDown(vk, ctrl, nowSec, ctx, shft);
                        if (vk == VK_ESCAPE) {
                            mSwallowNextEscUp = true;
                        }
                        if (!ctrl) {
                            char const ch = translateVkToAscii(vk, shft);
                            if (ch != 0) mRouter->onCharInput(ch);
                        }
                        bool const stillOpen = mRouter->isOpen() && mRouter->currentScreen() != ui::MenuScreenId::Loading;
                        mOverlayOpen.store(stillOpen, std::memory_order_release);
                        if (consumed) ev.cancel();
                    }
                }
            } catch (std::exception const& ex) {
                if (mMod) mMod->getLogger().warn("JavaUI key handler error: {}", ex.what());
            } catch (...) {
            }
        },
        ll::event::EventPriority::High
    );

    // 4. MouseInputEvent: Live cursor resolution + button-hold tracking + full input isolation while overlay is open
    mMouseListener = bus.emplaceListener<ll::event::input::MouseInputEvent>(
        [this](ll::event::input::MouseInputEvent& ev) {
            if (mShutdown.load(std::memory_order_acquire)) return;

            try {
                char const   actionId = ev.actionButtonId();
                schar const  btnData  = ev.buttonData();
                bool const   isButton = (actionId == MouseAction::ActionLeft || actionId == MouseAction::ActionRight
                                         || actionId == MouseAction::ActionMiddle || actionId == MouseAction::ActionX1
                                         || actionId == MouseAction::ActionX2);
                bool const   isDown   = (btnData == MouseAction::DataDown || btnData > 0);
                size_t const btnIdx   = static_cast<size_t>(static_cast<unsigned char>(actionId));
                double const nowSec   = steadyNowSec();

                // Container double-click / Shift+click shortcuts
                if (ContainerBridge::instance().isContainerOpen() && (actionId == MouseAction::ActionLeft || actionId == MouseAction::ActionRight) && isDown) {
                    if (!isAnotherProcessForeground()) {
                        bool const shft = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
                        if (ContainerBridge::instance().handleMouseDown(nowSec, shft, actionId == MouseAction::ActionRight)) {
                            ev.cancel();
                            return;
                        }
                    }
                }

                if (isDown && ContainerBridge::instance().isContainerOpen() && !isAnotherProcessForeground()) {
                    int const vk = actionId == MouseAction::ActionMiddle ? VK_MBUTTON
                                 : actionId == MouseAction::ActionX1     ? VK_XBUTTON1
                                 : actionId == MouseAction::ActionX2     ? VK_XBUTTON2
                                                                         : 0;
                    if (vk != 0 && ContainerBridge::instance().handleMouseButtonDown(vk)) {
                        ev.cancel();
                        return;
                    }
                }

                bool const overlayOpen = mOverlayOpen.load(std::memory_order_acquire);
                // While the Java loading screen is shown, whatever Bedrock screen sits under it (the hidden
                // progress panel, start_screen, the OreUI Play screen during a launch) must not take clicks.
                // A release of a button that was already held before the loading screen still passes through.
                if (isButton || actionId == MouseAction::ActionWheel) {
                    bool loadingShown = !overlayOpen && mLoadingPanelHidden.load(std::memory_order_acquire);
                    bool releaseHeld  = false;
                    {
                        std::lock_guard lock(mMutex);
                        if (mRouter && isMenuTakeoverActiveLocked() && !mRouter->isVanillaBypass()
                            && mRouter->currentScreen() == ui::MenuScreenId::Loading) {
                            loadingShown = true;
                        }
                        if (!loadingShown && actionId == MouseAction::ActionLeft && !isDown && mServerJoinAttempt
                            && (mBedrockProgress || nowSec - mServerJoinAttempt->lastDialogSec < 0.5)) {
                            mServerJoinAttempt->lastNativeInputSec = nowSec;
                        }
                        if (loadingShown && isButton && !isDown && btnIdx < mVanillaHeldMouseButtons.size()
                            && mVanillaHeldMouseButtons[btnIdx]) {
                            mVanillaHeldMouseButtons[btnIdx] = false;
                            releaseHeld                      = true;
                        }
                    }
                    if (loadingShown && !releaseHeld) {
                        // The connecting screen's Cancel (Java ConnectScreen) is the one control on it.
                        if (actionId == MouseAction::ActionLeft && isDown && !isAnotherProcessForeground()) {
                            float const sw  = mLastScreenW.load(std::memory_order_relaxed);
                            float const sh  = mLastScreenH.load(std::memory_order_relaxed);
                            auto const  ptr = getGuiCursorPos(sw, sh, mCachedHwnd, &mLastClientW, &mLastClientH);
                            std::lock_guard lock(mMutex);
                            if (mRouter && mRouter->currentScreen() == ui::MenuScreenId::Loading && ptr.x >= 0.0f && ptr.y >= 0.0f) {
                                if (btnIdx < mConsumedMouseButtons.size()) mConsumedMouseButtons[btnIdx] = true;
                                mRouter->onMouseDown(ptr.x, ptr.y, 0, nowSec, ui::LiveMenuContext{});
                            }
                        }
                        ev.cancel();
                        return;
                    }
                    if (releaseHeld) return;
                }
                if (!overlayOpen) {
                    if (isButton && btnIdx < mVanillaHeldMouseButtons.size()) {
                        std::lock_guard lock(mMutex);
                        if (isDown) {
                            mVanillaHeldMouseButtons[btnIdx] = true;
                            mConsumedMouseButtons[btnIdx]    = false;
                        } else if (mConsumedMouseButtons[btnIdx]) {
                            mConsumedMouseButtons[btnIdx] = false;
                            ev.cancel();
                        } else {
                            mVanillaHeldMouseButtons[btnIdx] = false;
                        }
                    }
                    return;
                }
                if (isAnotherProcessForeground()) return;

                float const sw  = mLastScreenW.load(std::memory_order_relaxed);
                float const sh  = mLastScreenH.load(std::memory_order_relaxed);
                auto        ptr = getGuiCursorPos(sw, sh, mCachedHwnd, &mLastClientW, &mLastClientH);
                if (ptr.x < 0.0f || ptr.y < 0.0f) {
                    float const cw = mLastClientW.load(std::memory_order_relaxed);
                    float const ch = mLastClientH.load(std::memory_order_relaxed);
                    if (sw >= 64.0f && sh >= 64.0f && cw >= 64.0f && ch >= 64.0f) {
                        float const ex = static_cast<float>(ev.x()) * (sw / cw);
                        float const ey = static_cast<float>(ev.y()) * (sh / ch);
                        if (std::isfinite(ex) && std::isfinite(ey) && ex >= 0.0f && ey >= 0.0f) {
                            ptr = {ex, ey};
                        }
                    }
                }

                ui::LiveMenuContext ctx;
                std::lock_guard     lock(mMutex);
                if (!mRouter || !mRouter->isOpen() || mRouter->currentScreen() == ui::MenuScreenId::Loading) {
                    mOverlayOpen.store(false, std::memory_order_release);
                    return;
                }
                if (ptr.x >= 0.0f && ptr.y >= 0.0f) {
                    mLastPointer = ptr;
                }

                if (isButton && btnIdx < mVanillaHeldMouseButtons.size()) {
                    if (isDown) {
                        if (!mVanillaHeldMouseButtons[btnIdx]) mConsumedMouseButtons[btnIdx] = true;
                        ev.cancel();
                        if (actionId == MouseAction::ActionLeft) {
                            mRouter->onMouseDown(mLastPointer.x, mLastPointer.y, 0, nowSec, ctx);
                        }
                    } else {
                        if (actionId == MouseAction::ActionLeft) {
                            mRouter->onMouseUp(mLastPointer.x, mLastPointer.y, 0);
                        }
                        if (mConsumedMouseButtons[btnIdx]) {
                            mConsumedMouseButtons[btnIdx] = false;
                            ev.cancel();
                        } else {
                            // Pass DataUp through to Bedrock so pre-held LMB/RMB never stick on resume!
                            mVanillaHeldMouseButtons[btnIdx] = false;
                        }
                    }
                } else if (actionId == MouseAction::ActionWheel) {
                    ev.cancel();
                    float const delta = (btnData > 0) ? 1.0f : (btnData < 0 ? -1.0f : 0.0f);
                    if (delta != 0.0f) mRouter->onMouseWheel(delta);
                } else if (actionId == MouseAction::ActionMove || actionId == MouseAction::ActionMoveRelative) {
                    ev.cancel();
                    mRouter->onMouseMove(mLastPointer.x, mLastPointer.y, ctx);
                } else {
                    ev.cancel();
                }

                bool const stillOpen = mRouter->isOpen() && mRouter->currentScreen() != ui::MenuScreenId::Loading;
                mOverlayOpen.store(stillOpen, std::memory_order_release);
            } catch (std::exception const& ex) {
                if (mMod) mMod->getLogger().warn("JavaUI mouse handler error: {}", ex.what());
            } catch (...) {
            }
        },
        ll::event::EventPriority::High
    );

    // 5. Level join/exit listeners for clean state transitions
    mJoinListener = bus.emplaceListener<ll::event::client::ClientJoinLevelEvent>(
        [this](ll::event::client::ClientJoinLevelEvent&) {
            mLastHudActive.store(false, std::memory_order_relaxed);
            mLastInGame.store(true, std::memory_order_relaxed);
            mJoinCleanupPending.store(false, std::memory_order_release);
            {
                std::lock_guard lock(mMutex);
                mEscHeld          = false;
                mSwallowNextEscUp = false;
                mResumePending    = false;
                mVanillaHeldMouseButtons.fill(false);
                mConsumedMouseButtons.fill(false);
                if (mRouter) {
                    // Clear temporary Create-New-World vanilla bypass once the world loads!
                    if (mTemporaryVanillaReturn) {
                        mTemporaryVanillaReturn     = false;
                        mSawNonStartSinceTempBypass = false;
                        mRouter->setVanillaBypass(false);
                    }
                    clearServerJoinAttemptLocked();
                    mCancelJoinUntilSec = 0.0;
                    mRouter->setResumePending(false);
                    mRouter->clearLaunchTransition();
                    // Keep Loading screen alive until syncRouterState observes clean hud_screen!
                    if (mRouter->currentScreen() != ui::MenuScreenId::Loading) {
                        mRouter->closeOverlay();
                    }
                }
                mOverlayOpen.store(false, std::memory_order_release);
            }
            enqueueAction(PendingAction{PendingActionKind::ClearInputSuspend});
        }
    );

    mExitListener = bus.emplaceListener<ll::event::client::ClientExitLevelEvent>(
        [this](ll::event::client::ClientExitLevelEvent&) {
            mLastHudActive.store(false, std::memory_order_relaxed);
            mLastInGame.store(false, std::memory_order_relaxed);
            mTabHeld.store(false, std::memory_order_release);
            mTabToggled.store(false, std::memory_order_release);
            ContainerBridge::instance().onExitLevel();
            double const nowSec = steadyNowSec();
            std::optional<ReceivedDisconnect> packet;
            {
                std::lock_guard pl(mDisconnectPacketMutex);
                if (mLastDisconnectPacket.has_value() && (nowSec - mLastDisconnectPacket->atSec) < 15.0) {
                    packet = std::move(mLastDisconnectPacket);
                }
                mLastDisconnectPacket.reset();
            }
            std::string const packetMessage = packet.has_value() ? localizeDisconnectMessage(packet->message) : std::string{};
            {
                std::lock_guard lock(mMutex);
                if (mRouter && mRouter->isVanillaBypass() && !mTemporaryVanillaReturn) {
                    mSessionReachedWorld = false;
                    mSessionRemote = false;
                    mLastJoinScreenSeenSec = -1.0e9;
                    if (mMod && mConfig.verboseLog) mMod->getLogger().info("JavaUI: native exit during manual bypass");
                    return;
                }
                // Java shows DisconnectedScreen whenever the server connection ends without the player asking:
                // a join that never reached the world ("Failed to connect to the server") or a kick while
                // playing ("Connection Lost"). Bedrock instead drops back to its own Play screen.
                // Bedrock's own progress screen was up for its resource pack dialog, and the join ended without an
                // error: the player declined or cancelled there. The same as Cancel on Java's connecting screen.
                if (mServerJoinAttempt && !mSessionReachedWorld
                    && likelyJoinCancel(nowSec, mServerJoinAttempt->lastNativeInputSec,
                                        mDisconnectRouteSec.load(std::memory_order_acquire), packet.has_value())) {
                    if (mMod) mMod->getLogger().info("JavaUI: join ended by the player on Bedrock's screen");
                    mLateJoinErrorUntilSec.store(nowSec + 30.0, std::memory_order_release);
                    mUserLeaveRequestedSec          = nowSec;
                    mCancelJoinUntilSec             = nowSec + 10.0;
                    mReturnToTitleAfterExitUntilSec = nowSec + 10.0;
                    mJoinCleanupPending.store(true, std::memory_order_release);
                }
                bool const userLeave   = (nowSec - mUserLeaveRequestedSec) < 15.0;
                bool const reconnect   = mPendingReconnect.has_value();
                bool const cancelled   = nowSec < mCancelJoinUntilSec; // Cancel on the connecting screen
                bool const joining     = mServerJoinAttempt.has_value() || (nowSec - mLastJoinScreenSeenSec) < 3.0;
                bool const joinFailed  = !userLeave && !reconnect && joining && !mSessionReachedWorld;
                bool const kicked      = !userLeave && !reconnect && packet.has_value() && mSessionRemote;
                if (joinFailed || kicked) {
                    if (joinFailed) mJoinCleanupPending.store(true, std::memory_order_release);
                    auto const stage = mSessionReachedWorld ? DisconnectStage::InGame : DisconnectStage::Connecting;
                    std::optional<int> const code = packet.has_value() ? std::optional<int>(packet->reasonCode) : std::nullopt;
                    mDisconnectText    = buildDisconnectText(stage, code, packetMessage);
                    mPendingDisconnect = mDisconnectText;
                    if (kDiagRouteTrace && mMod) {
                        mMod->getLogger().info(
                            "JavaUI: server connection ended (stage={}, reason={}, message='{}')",
                            stage == DisconnectStage::InGame ? "in-game" : "connecting",
                            code.has_value() ? std::to_string(*code) : std::string("none"),
                            packetMessage
                        );
                    }
                    mLastServerJoinFailed.store(true, std::memory_order_release);
                    clearServerJoinAttemptLocked();
                    mPendingReconnect.reset();
                    mSessionReachedWorld = false;
                    mEscHeld             = false;
                    mSwallowNextEscUp    = false;
                    mResumePending       = false;
                    mVanillaHeldMouseButtons.fill(false);
                    mConsumedMouseButtons.fill(false);
                    mExitTransitionUntilSec = 0.0;
                    // Pop Bedrock's post-exit Play screen (and its error popup) back to the title scene,
                    // where syncRouterState swaps the title for the Disconnect screen.
                    mReturnToTitleAfterExitUntilSec = nowSec + 10.0;
                    mExitLastPopSec                 = 0.0;
                    mExitPopRetries                 = 0;
                    mObservedPostExitPlayView       = false;
                    resetLoadingStateLocked(ui::LoadingContextKind::Server, nowSec);
                    if (mRouter) {
                        if (mTemporaryVanillaReturn) {
                            mTemporaryVanillaReturn     = false;
                            mSawNonStartSinceTempBypass = false;
                            mRouter->setVanillaBypass(false);
                        }
                        mRouter->setResumePending(false);
                        mRouter->clearLaunchTransition();
                        mRouter->resetReturnToTitle();
                        mRouter->openScreen(ui::MenuScreenId::Disconnect);
                    }
                    mOverlayOpen.store(false, std::memory_order_release);
                    enqueueAction(PendingAction{PendingActionKind::ClearInputSuspend});
                    return;
                }
                // A server join that never reached the world raises the same exit event as leaving a
                // world. In that case Bedrock tears down the joining progress screen, so do NOT pin the
                // Saving overlay (that was leaving clients stuck on "Saving world" after a failed join).
                if ((mServerJoinAttempt.has_value() || cancelled) && !reconnect) {
                    mLastServerJoinFailed.store(true, std::memory_order_release);
                    clearServerJoinAttemptLocked();
                    mPendingReconnect.reset();
                    mEscHeld          = false;
                    mSwallowNextEscUp = false;
                    mResumePending    = false;
                    mVanillaHeldMouseButtons.fill(false);
                    mConsumedMouseButtons.fill(false);
                    mExitTransitionUntilSec         = 0.0;
                    // A cancelled join keeps the pop window: Bedrock may still push its Play screen.
                    if (!cancelled) mReturnToTitleAfterExitUntilSec = 0.0;
                    mExitLastPopSec                 = 0.0;
                    mExitPopRetries                 = 0;
                    mObservedPostExitPlayView       = false;
                    resetLoadingStateLocked(ui::LoadingContextKind::Server, steadyNowSec());
                    if (mRouter) {
                        mRouter->setResumePending(false);
                        mRouter->clearLaunchTransition();
                        mRouter->resetReturnToTitle();
                        mRouter->openScreen(ui::MenuScreenId::Servers);
                    }
                    mOverlayOpen.store(true, std::memory_order_release);
                    enqueueAction(PendingAction{PendingActionKind::ClearInputSuspend});
                    return;
                }
                mEscHeld                = false;
                mSwallowNextEscUp       = false;
                mResumePending          = false;
                mVanillaHeldMouseButtons.fill(false);
                mConsumedMouseButtons.fill(false);
                mExitTransitionUntilSec         = steadyNowSec() + 6.0;
                mReturnToTitleAfterExitUntilSec = steadyNowSec() + 10.0;
                mExitLastPopSec                 = 0.0;
                mExitPopRetries                 = 0;
                mObservedPostExitPlayView       = false;
                resetLoadingStateLocked(ui::LoadingContextKind::Saving, steadyNowSec());
                if (mRouter) {
                    if (mTemporaryVanillaReturn) {
                        mTemporaryVanillaReturn     = false;
                        mSawNonStartSinceTempBypass = false;
                        mRouter->setVanillaBypass(false);
                    }
                    mRouter->setResumePending(false);
                    mRouter->clearLaunchTransition();
                    mRouter->resetReturnToTitle();
                    if (mConfig.menu.replaceLoadingScreen) {
                        mRouter->openScreen(ui::MenuScreenId::Loading);
                    } else {
                        mRouter->closeOverlay();
                    }
                }
                mOverlayOpen.store(false, std::memory_order_release);
            }
            enqueueAction(PendingAction{PendingActionKind::ClearInputSuspend});
        }
    );

    self.getLogger().info(
        "JavaUI v1.1.3 enabled (style={}, pack={}, mercury={}).",
        toString(initCfg.uiStyle),
        PackPinner::instance().statusSummary(),
        mMercuryDetected.load(std::memory_order_acquire) ? "deferred" : "none"
    );
    return true;
}

bool JavaUIMod::disable(ll::mod::NativeMod& self) noexcept {
    mShutdown.store(true, std::memory_order_release);
    {
        std::lock_guard guard(mScanMutex);
        mScanPending = false;
        mScanCancel.request_stop();
        mScanWorker.request_stop();
    }
    // The worker may need either mutex to exit.
    if (mScanWorker.joinable()) mScanWorker.join();
    // Only after this session's startup check: before it the file may still be Bedrock's shortened startup copy.
    if (mPackRestoreSettled && !mGameDataRoot.empty()) PackBridge::syncSavedCopy(globalPacksPath(), savedPacksPath());
    if (mAliveToken) {
        mAliveToken->store(false, std::memory_order_release);
    }
    bool const wasOverlay = mOverlayOpen.exchange(false, std::memory_order_acq_rel);
    mTabHeld.store(false, std::memory_order_release);
    mTabToggled.store(false, std::memory_order_release);

    auto& bus = ll::event::EventBus::getInstance();
    if (mBeforeRenderListener) { bus.removeListener(mBeforeRenderListener); mBeforeRenderListener.reset(); }
    if (mAfterRenderListener) { bus.removeListener(mAfterRenderListener); mAfterRenderListener.reset(); }
    if (mKeyListener) { bus.removeListener(mKeyListener); mKeyListener.reset(); }
    if (mMouseListener) { bus.removeListener(mMouseListener); mMouseListener.reset(); }
    if (mJoinListener) { bus.removeListener(mJoinListener); mJoinListener.reset(); }
    if (mExitListener) { bus.removeListener(mExitListener); mExitListener.reset(); }

    // A client update already running may still act (suspend input, start a ping): clean up after it.
    for (int i = 0; i < 200 && mInFlight.load(std::memory_order_acquire) > 0; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    if (auto ciRef = ll::service::getClientInstance()) {
        releaseBedrockServerLocator(&ciRef.value());
        clearInputSuspend(ciRef.value());
        if (wasOverlay && computeHudActive(ciRef.value(), resolveEffectiveScreenState(ciRef.value()))) {
            try { ciRef.value().grabMouse(); } catch (...) {}
        }
    } else {
        releaseBedrockServerLocator(nullptr);
    }

    bool const containerRemoved = ContainerBridge::instance().uninstall();
    PackPinner::instance().uninstall();
    mPinger.cancel();

    mHideOreUIUntilSec.store(0.0, std::memory_order_release);
    // A hook counts as gone only when it really was removed.
    auto removeHook = [](auto& installed, auto unhook) {
        if (!installed) return;
        try {
            if (unhook()) installed = false;
        } catch (...) {
            // Still try to release the other hooks.
        }
    };
    removeHook(mFontHookInstalled, [] { return JavaUIFontTypeHook::unhook(); });
    removeHook(mTooltipHookInstalled, [] { return JavaUIHoverTextHook::unhook(); });
    removeHook(mOreUIHookInstalled, [] { return JavaUIOreUISceneRenderHook::unhook(); });
    mRouteBlockingReady.store(false, std::memory_order_release);
    mOwnServerRoutes.store(false, std::memory_order_release);
    mServerMenuVisible.store(false, std::memory_order_release);
    mJoinCleanupPending.store(false, std::memory_order_release);
    mBlockDeathRoute.store(false, std::memory_order_release);
    mBlockPlayRouteUntilSec.store(0.0, std::memory_order_release);
    mLateJoinErrorUntilSec.store(0.0, std::memory_order_release);
    mLateWaitUntilSec.store(0.0, std::memory_order_release);
    mLateTeardownUntilSec.store(0.0, std::memory_order_release);
    mProgressRouteSinceSec.store(0.0, std::memory_order_release);
    if constexpr (kDiagRouteTrace) {
        try { JavaUIRouterReplaceHook::unhook(); } catch (...) {}
    }
    removeHook(mRouteGoBackHook, [] { return JavaUIRouterGoBackHook::unhook(); });
    removeHook(mRoutePushHook, [] { return JavaUIRouterPushHook::unhook(); });
    removeHook(mRouteTraceHook, [] { return JavaUIRouterOnChangeHook::unhook(); });
    mRouteHooksInstalled.store(mRouteGoBackHook || mRoutePushHook || mRouteTraceHook, std::memory_order_release);
    removeHook(mDisconnectHookInstalled, [] { return JavaUIDisconnectPacketReadHook::unhook(); });
    removeHook(mHudTickInstalled, [] { return JavaUIHudTickHook::unhook(); });
    removeHook(mGrabMouseInstalled, [] { return JavaUIGrabMouseHook::unhook(); });
    removeHook(mClientUpdateInstalled, [] { return JavaUIClientUpdateHook::unhook(); });

    // Nothing enters any more: let a call that was already inside (it may be in Bedrock's own code) come out.
    for (int i = 0; i < 500 && mInFlight.load(std::memory_order_acquire) > 0; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    {
        // Nothing chosen or started in this session may run after the mod is enabled again.
        std::lock_guard lock(mMutex);
        mRouter.reset();
        mDeferredStart.reset();
        mServerJoinAttempt.reset();
        mPendingReconnect.reset();
        mPendingDisconnect.reset();
        mCancelJoinUntilSec             = 0.0;
        mReturnToTitleAfterExitUntilSec = 0.0;
        mExitTransitionUntilSec         = 0.0;
        mLocalLaunchSec                 = 0.0;
        mTemporaryVanillaReturn         = false;
        mSawNonStartSinceTempBypass     = false;
    }
    mCancelJoinFallbackSec = 0.0;
    mTitleRecompose        = false;
    mLocalLaunchPending.store(false, std::memory_order_release);
    mSettingsHandoff.store(0, std::memory_order_release);
    {
        std::lock_guard lock(mActionMutex);
        mPendingActions.clear();
    }

    if (mHudTickInstalled || mGrabMouseInstalled || mClientUpdateInstalled || mFontHookInstalled || mTooltipHookInstalled
        || mOreUIHookInstalled || mRouteHooksInstalled || mDisconnectHookInstalled || !containerRemoved) {
        self.getLogger().error("JavaUI: failed to remove some hooks.");
        return false;
    }
    if (int const busy = static_cast<int>(mInFlight.load(std::memory_order_acquire)); busy > 0) {
        self.getLogger().warn("JavaUI: {} hook call(s) still running while disabling.", busy);
        return false;
    }
    self.getLogger().info("JavaUI disabled cleanly.");
    return true;
}

void JavaUIMod::onDisconnectPacket(int reasonCode, std::string message) noexcept {
    if (mShutdown.load(std::memory_order_acquire)) return;
    try {
        std::lock_guard pl(mDisconnectPacketMutex);
        mLastDisconnectPacket = ReceivedDisconnect{reasonCode, std::move(message), steadyNowSec()};
    } catch (...) {
    }
}

void JavaUIMod::clearServerJoinAttemptLocked() noexcept {
    mServerJoinAttempt.reset();
}

void JavaUIMod::armLaunchTransitionForMidJoinLocked(double nowSec) noexcept {
    if (!mServerJoinAttempt.has_value()) return;
    if (mRouter) {
        mRouter->beginLaunchTransition(nowSec, kServerJoinLaunchGraceSec);
    }
}

} // namespace javaui::mod
