#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace javaui {

// One superflat layer: a namespaced block id ("minecraft:dirt") and its height in blocks.
struct FlatLayer {
    std::string block;
    int         height = 1;

    bool operator==(FlatLayer const&) const = default;
};

// Java FlatLevelGeneratorSettings as far as Bedrock can use it: the layers (bottom first, like Java's
// getLayersInfo() and Bedrock's block_layers) and the biome. Java's structure overrides, lakes and decoration
// have no counterpart in Bedrock's flat generator and are not kept.
struct FlatWorldSettings {
    std::vector<FlatLayer> layers;
    std::string            biome = "minecraft:plains";

    bool operator==(FlatWorldSettings const&) const = default;
};

// Java 1.21.11 FlatLevelGeneratorPresets, in its order. `nameKey` is the lang key of the name, `iconItem` the
// display item (a namespaced id, see flatIconTexture()).
struct FlatPreset {
    char const*       nameKey;
    char const*       iconItem;
    FlatWorldSettings settings;
};

std::vector<FlatPreset> const& flatPresets();

// Java FlatLevelGeneratorSettings.getDefault(): Classic Flat (bedrock, 2 dirt, grass block; plains).
FlatWorldSettings defaultFlatSettings();

// Java DimensionType.Y_SIZE: the total layer height a preset string may add up to.
inline constexpr int kFlatMaxTotalHeight = 4064;

// Java PresetFlatWorldScreen.save(): "minecraft:bedrock,2*minecraft:dirt,minecraft:grass_block;minecraft:plains".
std::string flatToPresetString(FlatWorldSettings const& settings);

// Java PresetFlatWorldScreen.fromString(): layers "N*id" (N clamped to >= 0, missing N = 1) separated by ',',
// then ';' and the biome. Any bad layer, or no layers, gives the default settings; a bad biome keeps plains.
// Java also rejects blocks its registry does not know; without that registry any well-formed id is accepted.
FlatWorldSettings flatFromPresetString(std::string_view text);

// Java Identifier rules (namespace [a-z0-9_.-], path [a-z0-9_.-/], "minecraft" when no namespace).
// Returns the namespaced id, or "" when the text is not a valid identifier.
std::string normalizeIdentifier(std::string_view text);

// Bedrock FlatWorldLayers JSON (level.dat / LevelSettings::mFlatWorldOptions), encoding_version 6, post-1.18.
std::string flatToBedrockJson(FlatWorldSettings const& settings);

// Java block id -> Bedrock block name (they match except for snow: Java "snow" is Bedrock's snow_layer).
std::string bedrockFlatBlockName(std::string_view javaBlock);

// Java biome id -> Bedrock numeric biome id (1 = plains for anything without a Bedrock counterpart).
int bedrockBiomeId(std::string_view javaBiome);

// Lang key of the name Java shows for a layer (its display item's hover name; water and lava show buckets).
std::string flatLayerNameKey(std::string_view block);
// Readable fallback when that key has no translation: "minecraft:red_sand" -> "Red Sand".
std::string flatFallbackName(std::string_view block);

// Bedrock texture used for an item/block icon, and whether it needs the grass tint; "" when none (air).
struct FlatIcon {
    std::string_view texture;
    bool             grassTint = false;
};
FlatIcon flatIconTexture(std::string_view id);

} // namespace javaui
