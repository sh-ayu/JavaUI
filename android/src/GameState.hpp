// Reads what the HUD, the player list and the disconnect screen show from the game's memory (1.26.71.1, arm64).
// Only memory is parsed and no game function is called, so the host tests feed these functions made-up layouts.
// Every pointer and size is checked before use: an unexpected layout gives an empty result instead of a crash.
//
// Offsets were read from the code that uses them in libminecraftpe.so (see NOTES.md). The entity registry follows
// BedrockTools (MIT, Copyright (c) 2026 RadiantByte), see THIRD_PARTY_NOTICES.md.
#pragma once

#include "core/HudModel.h"
#include "core/TabListModel.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace javaui::android::state {

template <class T>
T load(void const* base, std::size_t offset) noexcept {
    T value;
    std::memcpy(&value, static_cast<std::byte const*>(base) + offset, sizeof(T));
    return value;
}

// No upper bound: Android heap pointers carry a tag in the top byte.
inline bool plausible(void const* p) noexcept {
    auto const a = reinterpret_cast<std::uintptr_t>(p);
    return a >= 0x10000 && a % alignof(void*) == 0;
}

inline std::byte const* follow(void const* base, std::size_t offset) noexcept {
    auto const* p = load<std::byte const*>(base, offset);
    return plausible(p) ? p : nullptr;
}

// A libc++ std::string (24 bytes; bit 0 of the first byte = long). False when it cannot be one.
inline constexpr std::size_t kMaxText = 4096;
inline bool viewString(void const* at, std::string_view& out) noexcept {
    auto const first = load<std::uint8_t>(at, 0);
    if (!(first & 1)) {
        std::size_t const size = first >> 1;
        out                    = {static_cast<char const*>(at) + 1, std::min<std::size_t>(size, 22)};
        return size <= 22;
    }
    auto const  size = load<std::size_t>(at, 8);
    auto const* data = load<char const*>(at, 16);
    if (size > kMaxText || size > load<std::size_t>(at, 0) || reinterpret_cast<std::uintptr_t>(data) < 0x10000) return false;
    out = {data, size};
    return true;
}
inline bool readString(void const* at, std::string& out) {
    std::string_view text;
    if (!viewString(at, text)) return false;
    out.assign(text);
    return true;
}

// First node of a libc++ unordered_map; a node starts with {next, hash} and its value is at 0x10.
inline constexpr std::size_t kMapFirstNode = 0x10, kNodeValue = 0x10;

struct Span {
    std::byte const* data  = nullptr;
    std::size_t      count = 0;
};
// A std::vector of `size`-byte elements at `offset`; empty when it is not consistent.
inline Span readVector(void const* base, std::size_t offset, std::size_t size, std::size_t maxCount) noexcept {
    auto const* begin = load<std::byte const*>(base, offset);
    auto const* end   = load<std::byte const*>(base, offset + 8);
    auto const* cap   = load<std::byte const*>(base, offset + 16);
    if (!plausible(begin) || !plausible(end) || !plausible(cap)) return {};
    auto const b = reinterpret_cast<std::uintptr_t>(begin), e = reinterpret_cast<std::uintptr_t>(end);
    if (e <= b || reinterpret_cast<std::uintptr_t>(cap) < e || (e - b) % size != 0 || (e - b) / size > maxCount) return {};
    return {begin, (e - b) / size};
}

// ---- Entity components --------------------------------------------------------------------------------------------

inline constexpr std::size_t kActorEntityContext = 0x8, kActorLevel = 0x1F0;

constexpr std::uint32_t componentId(std::string_view typeName) noexcept { // FNV-1a
    std::uint32_t h = 0x811C9DC5u;
    for (char const c : typeName) h = (h ^ static_cast<unsigned char>(c)) * 0x01000193u;
    return h;
}

// The component of `size` bytes that entity context `context` (Actor + 8) has for `id`, or null.
inline std::byte const* findComponent(void const* context, std::uint32_t id, std::size_t size) noexcept {
    constexpr std::size_t   kSparsePage = 2048, kPackedPage = 128, kNodeSize = 0x20, kMaxNodes = 1u << 20, kMaxPages = 1u << 16;
    constexpr std::uint32_t kIndexMask = 0x3FFFF, kNoEntity = 0xFFFFFFFF;

    auto const* registry = follow(context, 0x8);
    if (!registry) return nullptr;
    auto const* buckets    = load<std::byte const*>(registry, 0x38);
    auto const* bucketsEnd = load<std::byte const*>(registry, 0x40);
    auto const* nodes      = load<std::byte const*>(registry, 0x50);
    auto const* nodesEnd   = load<std::byte const*>(registry, 0x58);
    if (!plausible(buckets) || !plausible(nodes) || bucketsEnd <= buckets || nodesEnd <= nodes) return nullptr;
    auto const bucketCount = static_cast<std::size_t>(bucketsEnd - buckets) / sizeof(std::size_t);
    auto const nodeBytes   = static_cast<std::size_t>(nodesEnd - nodes);
    if (bucketCount == 0 || bucketCount > kMaxNodes || (bucketCount & (bucketCount - 1)) || nodeBytes % kNodeSize) return nullptr;
    auto const nodeCount = nodeBytes / kNodeSize;
    if (nodeCount > kMaxNodes) return nullptr;

    std::byte const* storage = nullptr;
    auto             index   = load<std::size_t>(buckets, ((bucketCount - 1) & id) * sizeof(std::size_t));
    for (auto left = nodeCount; left && index < nodeCount; --left) {
        auto const* node = nodes + index * kNodeSize;
        if (load<std::uint32_t>(node, 0x8) == id) {
            storage = follow(node, 0x10);
            break;
        }
        index = load<std::size_t>(node, 0x0);
    }
    auto const entity = load<std::uint32_t>(context, 0x10);
    if (!storage || entity == kNoEntity) return nullptr;

    auto const page = [&](std::size_t vector, std::size_t at) -> std::byte const* {
        auto const* begin = load<std::byte const*>(storage, vector);
        auto const* end   = load<std::byte const*>(storage, vector + 8);
        if (!plausible(begin) || end <= begin) return nullptr;
        auto const count = static_cast<std::size_t>(end - begin) / sizeof(void*);
        return count <= kMaxPages && at < count ? follow(begin, at * sizeof(void*)) : nullptr;
    };
    auto const  at     = entity & kIndexMask;
    auto const* sparse = page(0x8, at / kSparsePage);
    if (!sparse) return nullptr;
    auto const packed = load<std::uint32_t>(sparse, (at % kSparsePage) * sizeof(std::uint32_t));
    if ((packed ^ (entity & ~kIndexMask)) >= kIndexMask) return nullptr; // another generation, or none
    auto const* payload = page(0x50, (packed & kIndexMask) / kPackedPage);
    return payload ? payload + (packed & kIndexMask) % kPackedPage * size : nullptr;
}

inline std::vector<HudEffectEntry> readEffects(void const* player) {
    constexpr std::uint32_t     kId = componentId("MobEffectsComponent");
    constexpr std::size_t       kEffectSize = 0xA0;
    std::vector<HudEffectEntry> out;
    if (!plausible(player)) return out;
    auto const* component = findComponent(static_cast<std::byte const*>(player) + kActorEntityContext, kId, 0x18);
    if (!component) return out;
    auto const effects = readVector(component, 0, kEffectSize, 64);
    for (std::size_t i = 0; i < effects.count; ++i) {
        auto const*    e        = effects.data + i * kEffectSize;
        auto const     id       = load<std::uint32_t>(e, 0x0);
        auto const     duration = load<std::int32_t>(e, 0x4);
        if (id == 0 || id > 64 || duration < -1 || duration == 0) continue; // 0 = an unused slot
        HudEffectEntry fx;
        fx.effectId     = id;
        fx.durationTick = duration;
        fx.amplifier    = std::clamp(load<std::int32_t>(e, 0x20), 0, 255);
        fx.ambient      = load<std::uint8_t>(e, 0x42) != 0;
        if (load<std::uint8_t>(e, 0x43) == 0) continue; // hidden (Java: showIcon)
        fx.isBeneficial = isBeneficialMobEffect(id);
        fx.iconColor    = mobEffectAccentColor(id);
        out.push_back(std::move(fx));
    }
    return out;
}

// ---- Sidebar scoreboard -------------------------------------------------------------------------------------------

// Bedrock's HudScreenController keeps the lines of its own sidebar: sorted, translated, at most 15.
inline constexpr std::size_t kHudSidebarLines = 0xA08, kSidebarLineSize = 0x40, kSidebarLineScore = 0x20;

inline std::vector<HudScoreEntry> readSidebarLines(void const* hudController) {
    std::vector<HudScoreEntry> out;
    if (!plausible(hudController)) return out;
    auto const lines = readVector(hudController, kHudSidebarLines, kSidebarLineSize, 64);
    for (std::size_t i = 0; i < std::min<std::size_t>(lines.count, 15); ++i) {
        auto const*   line = lines.data + i * kSidebarLineSize;
        HudScoreEntry e;
        std::string   score;
        if (!readString(line, e.name) || !readString(line + kSidebarLineScore, score)) return {};
        e.score = std::atoi(score.c_str());
        out.push_back(std::move(e));
    }
    return out;
}

// Display name of the objective in a display slot ("sidebar"); false when the slot is empty.
inline bool readObjectiveTitle(void const* scoreboard, std::string_view slot, std::string& title) {
    if (!plausible(scoreboard)) return false;
    auto const* node = follow(scoreboard, 0x10 + kMapFirstNode); // unordered_map<string, DisplayObjective>
    for (int i = 0; node && i < 16; ++i, node = follow(node, 0)) {
        std::string_view key;
        if (!viewString(node + kNodeValue, key)) return false;
        if (key != slot) continue;
        auto const* objective = follow(node, 0x28);
        return objective && readString(objective + 0x58, title);
    }
    return false;
}

// ---- Player list --------------------------------------------------------------------------------------------------

// `map`: the unordered_map<mce::UUID, PlayerListEntry> of Level::getPlayerList(). The entry is at node + 0x20.
inline std::vector<TabPlayerEntry> readPlayerList(void const* map) {
    std::vector<TabPlayerEntry> out;
    if (!plausible(map) || load<std::size_t>(map, kMapFirstNode + 8) > 4096) return out;
    auto const* node = follow(map, kMapFirstNode);
    for (int i = 0; node && i < 4096; ++i, node = follow(node, 0)) {
        TabPlayerEntry e;
        if (!readString(node + 0x38, e.name)) return {};
        if (e.name.empty()) continue;
        auto const a = load<std::uint64_t>(node, 0x10), b = load<std::uint64_t>(node, 0x18);
        for (auto const v : {a, b}) {
            for (int shift = 60; shift >= 0; shift -= 4) e.uuidKey.push_back("0123456789abcdef"[(v >> shift) & 15]);
        }
        e.isHost = load<std::uint8_t>(node, 0xC1) != 0;
        // Java's DefaultPlayerSkin: UUID#hashCode() odd -> Alex, even -> Steve.
        auto const mixed = a ^ b;
        e.defaultSlim    = ((static_cast<std::uint32_t>(mixed >> 32) ^ static_cast<std::uint32_t>(mixed)) & 1u) != 0;
        out.push_back(std::move(e));
    }
    sortTabPlayers(out);
    return out;
}

// ---- Controls of a screen -----------------------------------------------------------------------------------------

// UIControl: u16 flags at 0x18 (bits 2-3 = VisibilityFlag, 3 = visible), name at 0x20, children at 0x90.
inline constexpr std::size_t   kControlFlags = 0x18, kControlName = 0x20, kControlChildren = 0x90;
inline constexpr std::uint16_t kControlVisible = 0x000C;

inline void setControlHidden(void* control, bool hidden) noexcept {
    auto const flags  = load<std::uint16_t>(control, kControlFlags);
    auto const wanted = static_cast<std::uint16_t>(hidden ? flags & ~kControlVisible : flags | kControlVisible);
    if (wanted != flags) std::memcpy(static_cast<std::byte*>(control) + kControlFlags, &wanted, sizeof(wanted));
}

// The first control with this name whose ancestors are all visible (the control itself may be hidden).
inline void* findControl(void* root, std::string_view name, int depth = 0) {
    if (!plausible(root) || depth > 48) return nullptr;
    std::string_view own;
    if (!viewString(static_cast<std::byte const*>(root) + kControlName, own)) return nullptr;
    if (own == name) return root;
    if ((load<std::uint16_t>(root, kControlFlags) & kControlVisible) != kControlVisible) return nullptr;
    auto const children = readVector(root, kControlChildren, 16, 4096); // vector<shared_ptr<UIControl>>
    for (std::size_t i = 0; i < children.count; ++i) {
        if (void* const hit = findControl(load<void*>(children.data, i * 16), name, depth + 1)) return hit;
    }
    return nullptr;
}

// ---- Disconnect screen --------------------------------------------------------------------------------------------

struct DisconnectTexts {
    std::string title, message;   // plain text or a translation key
    bool        accountLink = false; // Bedrock offers a button to the account settings
};
inline bool readDisconnect(void const* controller, DisconnectTexts& out) {
    if (!plausible(controller)) return false;
    auto const* c   = static_cast<std::byte const*>(controller);
    out.accountLink = load<std::uint8_t>(c, 0xA28) != 0;
    return readString(c + 0x9E0, out.title) && readString(c + 0xA10, out.message);
}

} // namespace javaui::android::state
