#include "GameObjects.hpp"

#include "GameAbi.hpp"
#include "Log.hpp"
#include "Signatures.hpp"
#include "core/DisconnectInfo.h"

#include <cstring>
#include <memory>

namespace javaui::android::objects {
namespace {

using namespace abi;

void* (*getI18n)()              = nullptr;
std::uintptr_t disconnectVtable = 0;

// Offsets of the instructions these are read from.
constexpr std::uintptr_t kI18nCall = 0x118, kDisconnectVtable = 0x9C;

std::uintptr_t decodeCall(std::uintptr_t at) noexcept { // bl
    std::uint32_t code;
    std::memcpy(&code, reinterpret_cast<void const*>(at), sizeof(code));
    if ((code & 0xFC000000u) != 0x94000000u) return 0;
    auto offset = static_cast<std::int64_t>(code & 0x03FFFFFFu);
    if (offset >= 0x02000000) offset -= 0x04000000;
    return at + static_cast<std::uintptr_t>(offset * 4);
}

void* controllerOf(void* view) noexcept {
    auto* const c = field<void*>(view, view::kController);
    return state::plausible(c) && state::plausible(field<void*>(c, 0)) ? c : nullptr;
}

void* levelOf(void* client) noexcept {
    void* const player = vcall<void*>(client, client::GetLocalPlayer);
    if (!player) return nullptr;
    void* const level    = field<void*>(player, state::kActorLevel);
    auto const  expected = resolve(SignatureId::LevelGetRuntimeActorList);
    if (!expected || !state::plausible(level) || !state::plausible(field<void*>(level, 0))) return nullptr;
    return slotAddress(level, level::GetRuntimeActorList) == expected ? level : nullptr;
}

} // namespace

std::uintptr_t decodeAddress(std::uintptr_t at) noexcept {
    std::uint32_t code[2];
    std::memcpy(code, reinterpret_cast<void const*>(at), sizeof(code));
    std::uint32_t const reg = code[0] & 31u;
    if ((code[0] & 0x9F000000u) != 0x90000000u || (code[1] & 0xFFC00000u) != 0x91000000u || ((code[1] >> 5) & 31u) != reg
        || (code[1] & 31u) != reg) {
        return 0;
    }
    auto imm = static_cast<std::int64_t>(((code[0] >> 29) & 3u) | ((code[0] >> 3) & 0x1FFFFCu));
    if (imm >= 0x100000) imm -= 0x200000;
    return static_cast<std::uintptr_t>(static_cast<std::intptr_t>(at & ~std::uintptr_t{4095}) + imm * 4096)
         + ((code[1] >> 10) & 4095u);
}

void init() {
    if (auto const at = resolve(SignatureId::HudSidebarUpdate)) getI18n = reinterpret_cast<void* (*)()>(decodeCall(at + kI18nCall));
    if (auto const at = resolve(SignatureId::DisconnectScreenControllerCtor)) disconnectVtable = decodeAddress(at + kDisconnectVtable);
    JAVAUI_LOG(
        ANDROID_LOG_INFO, "found: hud %d, level %d, translations %d, disconnect %d", resolve(SignatureId::HudScreenControllerTick) != 0,
        resolve(SignatureId::LevelGetRuntimeActorList) != 0, getI18n != nullptr, disconnectVtable != 0
    );
}

void* rootControl(void* view) noexcept {
    auto* const tree = field<void*>(view, view::kVisualTree);
    return tree ? field<void*>(tree, view::kTreeRoot) : nullptr;
}

std::string_view screenName(void* view) noexcept {
    void* const root = rootControl(view);
    return root ? std::string_view(field<std::string>(root, view::kControlName)) : std::string_view{};
}

void const* hudController(void* view) noexcept {
    auto const  tick = resolve(SignatureId::HudScreenControllerTick);
    void* const c    = controllerOf(view);
    return tick && c && slotAddress(c, 3) == tick ? c : nullptr;
}

void const* disconnectController(void* view) noexcept {
    void* const c = controllerOf(view);
    return disconnectVtable && c && field<std::uintptr_t>(c, 0) == disconnectVtable ? c : nullptr;
}

std::vector<TabPlayerEntry> players(void* client) {
    void* const level = levelOf(client);
    return level ? state::readPlayerList(vcall<void const*>(level, level::GetPlayerList)) : std::vector<TabPlayerEntry>{};
}

std::optional<std::string> sidebarTitle(void* client) {
    void* const level = levelOf(client);
    std::string title;
    if (!level || !state::readObjectiveTitle(vcall<void*>(level, level::TryGetScoreboard), "sidebar", title)) return std::nullopt;
    return title;
}

std::optional<std::string> translate(std::string const& text) {
    auto const key = disconnectMessageLocKey(text);
    if (key.empty()) return text;
    void* const i18n = getI18n ? getI18n() : nullptr;
    if (!i18n) return std::nullopt;
    std::string const                 owned(key);
    std::shared_ptr<void const> const current; // null: the current language. Passed by address (non-trivial type).
    auto result = reinterpret_cast<std::string (*)(void*, std::string const&, std::shared_ptr<void const> const*)>(
        slotAddress(i18n, i18n::Get)
    )(i18n, owned, &current);
    if (result.empty() || result == owned) return std::nullopt;
    return result;
}

} // namespace javaui::android::objects
