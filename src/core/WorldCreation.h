#pragma once

#include "core/FlatWorld.h"
#include "core/GameRules.h"
#include "core/ResourcePacks.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace javaui {

// Java CreateWorldScreen choices that map onto Bedrock LevelSettings. Options Bedrock has no counterpart for
// (Generate Structures, Large Biomes / Amplified / Single Biome, Experiments) are not offered. Java's data packs
// are Bedrock behavior packs here.
enum class NewWorldGameMode : unsigned char {
    Survival,
    Hardcore, // Survival locked to Hard
    Creative,
};

enum class NewWorldType : unsigned char {
    Default,   // Bedrock GeneratorType::Overworld
    Superflat, // Bedrock GeneratorType::Flat
};

struct NewWorldOptions {
    std::string      name;
    std::string      seed;               // blank: random
    NewWorldGameMode gameMode      = NewWorldGameMode::Survival;
    int              difficulty    = 2;  // 0 Peaceful, 1 Easy, 2 Normal, 3 Hard (Java default Normal)
    bool             allowCommands = false;
    NewWorldType     worldType     = NewWorldType::Default;
    bool             bonusChest    = false;
    // Superflat layers and biome (Java CreateFlatWorldScreen); used when worldType is Superflat.
    FlatWorldSettings flat         = defaultFlatSettings();
    // More tab: the game rules changed from Bedrock's defaults (Edit Game Rules) and the behavior packs chosen
    // on the Data Packs screen (top = highest priority). Both empty by default.
    std::vector<GameRuleValue> gameRules;
    std::vector<PackInfo>      dataPacks;

    // Effective values after Java's rules: Hardcore forces Hard difficulty and no commands.
    int  effectiveDifficulty() const noexcept { return gameMode == NewWorldGameMode::Hardcore ? 3 : difficulty; }
    bool effectiveAllowCommands() const noexcept { return gameMode != NewWorldGameMode::Hardcore && allowCommands; }
};

// Bedrock world folder id: 8 random bytes in base64 (12 chars, '=' padded) with '/' replaced by '-',
// the same shape as the folders Bedrock creates (e.g. "gk-3hZlWTNA=").
std::string makeLevelId(uint64_t randomBits);

// Java trims the name and falls back to the default name when it is blank.
std::string resolveNewWorldName(std::string_view typed, std::string_view fallback);

} // namespace javaui
