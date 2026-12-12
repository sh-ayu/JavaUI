#include "core/GameRules.h"

#include <algorithm>
#include <cctype>
#include <limits>

namespace javaui {
namespace {

using C = GameRuleCategory;
using K = GameRuleKind;

// Bedrock 1.26.60 GameRules (GameRules::GameRulesIndex), mapped onto Java 1.21.11's Edit Game Rules screen.
// Left out: the deprecated "locatorbar" (replaced by playerWaypoints) and the Education Edition rules.
constexpr GameRuleSpec kSpecs[] = {
    // Player (Java ids: drowning_damage, fall_damage, fire_damage, freeze_damage, immediate_respawn,
    // keep_inventory, limited_crafting, locator_bar, natural_health_regeneration, players_sleeping_percentage,
    // pvp, respawn_radius)
    {"drowningDamage", "gamerule.drowningDamage", C::Player, K::Bool},
    {"fallDamage", "gamerule.fallDamage", C::Player, K::Bool},
    {"fireDamage", "gamerule.fireDamage", C::Player, K::Bool},
    {"freezeDamage", "gamerule.freezeDamage", C::Player, K::Bool},
    {"doImmediateRespawn", "gamerule.doImmediateRespawn", C::Player, K::Bool},
    {"keepInventory", "gamerule.keepInventory", C::Player, K::Bool},
    {"doLimitedCrafting", "gamerule.doLimitedCrafting", C::Player, K::Bool},
    {"playerWaypoints", "gamerule.locatorBar", C::Player, K::Bool},
    {"naturalRegeneration", "gamerule.naturalRegeneration", C::Player, K::Bool},
    {"playersSleepingPercentage", "gamerule.playersSleepingPercentage", C::Player, K::Int, 0, 100},
    {"pvp", "gamerule.pvp", C::Player, K::Bool},
    {"spawnRadius", "gamerule.spawnRadius", C::Player, K::Int},
    // Mobs
    {"mobGriefing", "gamerule.mobGriefing", C::Mobs, K::Bool},
    // Spawning (spawn_mobs, spawn_phantoms)
    {"doMobSpawning", "gamerule.doMobSpawning", C::Spawning, K::Bool},
    {"doInsomnia", "gamerule.doInsomnia", C::Spawning, K::Bool},
    // Drops (block_drops, entity_drops, mob_drops, projectiles_can_break_blocks, tnt_explosion_drop_decay)
    {"doTileDrops", "gamerule.doTileDrops", C::Drops, K::Bool},
    {"doEntityDrops", "gamerule.doEntityDrops", C::Drops, K::Bool},
    {"doMobLoot", "gamerule.doMobLoot", C::Drops, K::Bool},
    {"projectilesCanBreakBlocks", "gamerule.projectilesCanBreakBlocks", C::Drops, K::Bool},
    {"tntExplosionDropDecay", "gamerule.tntExplosionDropDecay", C::Drops, K::Bool},
    // World Updates (advance_time, advance_weather, Bedrock's fire tick, random_tick_speed)
    {"doDaylightCycle", "gamerule.doDaylightCycle", C::Updates, K::Bool},
    {"doWeatherCycle", "gamerule.doWeatherCycle", C::Updates, K::Bool},
    {"doFireTick", "gamerule.doFireTick", C::Updates, K::Bool},
    {"randomTickSpeed", "gamerule.randomTickSpeed", C::Updates, K::Int},
    // Chat (command_block_output, send_command_feedback, show_death_messages, then Bedrock's own)
    {"commandBlockOutput", "gamerule.commandBlockOutput", C::Chat, K::Bool},
    {"sendCommandFeedback", "gamerule.sendCommandFeedback", C::Chat, K::Bool},
    {"showDeathMessages", "gamerule.showDeathMessages", C::Chat, K::Bool},
    {"showRecipeMessages", "javaui.gamerule.showRecipeMessages", C::Chat, K::Bool},
    // Miscellaneous (command_blocks_work, max_command_sequence_length, tnt_explodes, then Bedrock's own)
    {"commandBlocksEnabled", "gamerule.commandBlocksEnabled", C::Misc, K::Bool},
    {"maxCommandChainLength", "gamerule.maxCommandChainLength", C::Misc, K::Int},
    {"tntExplodes", "gamerule.tntExplodes", C::Misc, K::Bool},
    {"functionCommandLimit", "javaui.gamerule.functionCommandLimit", C::Misc, K::Int},
    {"recipesUnlock", "javaui.gamerule.recipesUnlock", C::Misc, K::Bool},
    {"respawnBlocksExplode", "javaui.gamerule.respawnBlocksExplode", C::Misc, K::Bool},
    {"showBorderEffect", "javaui.gamerule.showBorderEffect", C::Misc, K::Bool},
    {"showCoordinates", "javaui.gamerule.showCoordinates", C::Misc, K::Bool},
    {"showDaysPlayed", "javaui.gamerule.showDaysPlayed", C::Misc, K::Bool},
    {"showTags", "javaui.gamerule.showTags", C::Misc, K::Bool},
};

bool equalsNoCase(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) return false;
    }
    return true;
}

size_t specIndex(GameRuleSpec const* spec) noexcept {
    return static_cast<size_t>(spec - kSpecs);
}

} // namespace

std::span<GameRuleSpec const> gameRuleSpecs() noexcept {
    return std::span<GameRuleSpec const>(kSpecs);
}

GameRuleSpec const* findGameRuleSpec(std::string_view bedrockName) noexcept {
    for (auto const& s : kSpecs) {
        if (equalsNoCase(s.bedrockName, bedrockName)) return &s;
    }
    return nullptr;
}

std::string_view gameRuleCategoryKey(GameRuleCategory category) noexcept {
    switch (category) {
    case C::Player: return "gamerule.category.player";
    case C::Mobs: return "gamerule.category.mobs";
    case C::Spawning: return "gamerule.category.spawning";
    case C::Drops: return "gamerule.category.drops";
    case C::Updates: return "gamerule.category.updates";
    case C::Chat: return "gamerule.category.chat";
    case C::Misc:
    default: return "gamerule.category.misc";
    }
}

std::vector<GameRuleValue> displayableGameRules(std::vector<GameRuleValue> const& bedrockDefaults) {
    std::vector<std::pair<size_t, GameRuleValue>> keyed;
    for (auto const& v : bedrockDefaults) {
        GameRuleSpec const* spec = findGameRuleSpec(v.name);
        if (!spec || spec->kind != v.kind) continue;
        bool dup = false;
        for (auto const& [idx, existing] : keyed) {
            if (idx == specIndex(spec)) dup = true;
        }
        if (!dup) keyed.emplace_back(specIndex(spec), v);
    }
    // The table is already grouped by category in Java's order.
    std::stable_sort(keyed.begin(), keyed.end(), [](auto const& a, auto const& b) { return a.first < b.first; });
    std::vector<GameRuleValue> out;
    out.reserve(keyed.size());
    for (auto& [idx, v] : keyed) out.push_back(std::move(v));
    return out;
}

std::optional<int> parseGameRuleInt(std::string_view text, GameRuleSpec const& spec) noexcept {
    if (text.empty()) return std::nullopt;
    size_t i   = 0;
    bool   neg = false;
    if (text[0] == '-') {
        neg = true;
        i   = 1;
    }
    if (i >= text.size()) return std::nullopt;
    long long v = 0;
    for (; i < text.size(); ++i) {
        char const c = text[i];
        if (c < '0' || c > '9') return std::nullopt;
        v = v * 10 + (c - '0');
        if (v > static_cast<long long>(std::numeric_limits<int>::max()) + 1) return std::nullopt;
    }
    if (neg) v = -v;
    if (v < spec.minValue || v > spec.maxValue) return std::nullopt;
    return static_cast<int>(v);
}

std::vector<GameRuleValue> changedGameRules(std::vector<GameRuleValue> const& defaults, std::vector<GameRuleValue> const& edited) {
    std::vector<GameRuleValue> out;
    for (auto const& e : edited) {
        auto it = std::find_if(defaults.begin(), defaults.end(), [&](GameRuleValue const& d) { return d.name == e.name; });
        if (it == defaults.end() || !(*it == e)) out.push_back(e);
    }
    return out;
}

std::vector<GameRuleValue> applyGameRuleOverrides(std::vector<GameRuleValue> defaults, std::vector<GameRuleValue> const& overrides) {
    for (auto const& o : overrides) {
        for (auto& d : defaults) {
            if (d.name == o.name && d.kind == o.kind) d = o;
        }
    }
    return defaults;
}

} // namespace javaui
