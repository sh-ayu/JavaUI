#include "core/FlatWorld.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <limits>

namespace javaui {
namespace {

FlatWorldSettings makeSettings(std::initializer_list<FlatLayer> topFirst, char const* biome) {
    // Java's bootstrap lists the layers top first; FlatLevelGeneratorSettings keeps them bottom first.
    FlatWorldSettings s;
    s.layers.assign(topFirst.begin(), topFirst.end());
    std::reverse(s.layers.begin(), s.layers.end());
    s.biome = biome;
    return s;
}

bool validNamespaceChar(char c) noexcept {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '-';
}

bool validPathChar(char c) noexcept { return validNamespaceChar(c) || c == '/'; }

std::string_view pathOf(std::string_view id) noexcept {
    size_t const colon = id.find(':');
    return colon == std::string_view::npos ? id : id.substr(colon + 1);
}

// Java Integer.parseInt: optional sign, decimal digits, must fit in an int.
bool parseJavaInt(std::string_view s, int& out) noexcept {
    if (s.empty()) return false;
    char const* b = s.data();
    char const* e = s.data() + s.size();
    if (*b == '+') {
        ++b;
        if (b == e || *b == '-') return false;
    }
    long long  v   = 0;
    auto const res = std::from_chars(b, e, v);
    if (res.ec != std::errc() || res.ptr != e) return false;
    if (v < std::numeric_limits<int>::min() || v > std::numeric_limits<int>::max()) return false;
    out = static_cast<int>(v);
    return true;
}

} // namespace

std::vector<FlatPreset> const& flatPresets() {
    // Java 1.21.11 FlatLevelGeneratorPresets$Bootstrap (layers listed top first there, as here).
    static std::vector<FlatPreset> const kPresets = {
        {"flat_world_preset.minecraft.classic_flat",
         "minecraft:grass_block",
         makeSettings({{"minecraft:grass_block", 1}, {"minecraft:dirt", 2}, {"minecraft:bedrock", 1}}, "minecraft:plains")},
        {"flat_world_preset.minecraft.tunnelers_dream",
         "minecraft:stone",
         makeSettings(
             {{"minecraft:grass_block", 1}, {"minecraft:dirt", 5}, {"minecraft:stone", 230}, {"minecraft:bedrock", 1}},
             "minecraft:windswept_hills"
         )},
        {"flat_world_preset.minecraft.water_world",
         "minecraft:water_bucket",
         makeSettings(
             {{"minecraft:water", 90},
              {"minecraft:gravel", 5},
              {"minecraft:dirt", 5},
              {"minecraft:stone", 5},
              {"minecraft:deepslate", 64},
              {"minecraft:bedrock", 1}},
             "minecraft:deep_ocean"
         )},
        {"flat_world_preset.minecraft.overworld",
         "minecraft:short_grass",
         makeSettings(
             {{"minecraft:grass_block", 1}, {"minecraft:dirt", 3}, {"minecraft:stone", 59}, {"minecraft:bedrock", 1}},
             "minecraft:plains"
         )},
        {"flat_world_preset.minecraft.snowy_kingdom",
         "minecraft:snow",
         makeSettings(
             {{"minecraft:snow", 1},
              {"minecraft:grass_block", 1},
              {"minecraft:dirt", 3},
              {"minecraft:stone", 59},
              {"minecraft:bedrock", 1}},
             "minecraft:snowy_plains"
         )},
        {"flat_world_preset.minecraft.bottomless_pit",
         "minecraft:feather",
         makeSettings({{"minecraft:grass_block", 1}, {"minecraft:dirt", 3}, {"minecraft:cobblestone", 2}}, "minecraft:plains")},
        {"flat_world_preset.minecraft.desert",
         "minecraft:sand",
         makeSettings(
             {{"minecraft:sand", 8}, {"minecraft:sandstone", 52}, {"minecraft:stone", 3}, {"minecraft:bedrock", 1}},
             "minecraft:desert"
         )},
        {"flat_world_preset.minecraft.redstone_ready",
         "minecraft:redstone",
         makeSettings({{"minecraft:sandstone", 116}, {"minecraft:stone", 3}, {"minecraft:bedrock", 1}}, "minecraft:desert")},
        {"flat_world_preset.minecraft.the_void", "minecraft:barrier", makeSettings({{"minecraft:air", 1}}, "minecraft:the_void")},
    };
    return kPresets;
}

FlatWorldSettings defaultFlatSettings() {
    return makeSettings({{"minecraft:grass_block", 1}, {"minecraft:dirt", 2}, {"minecraft:bedrock", 1}}, "minecraft:plains");
}

std::string flatToPresetString(FlatWorldSettings const& settings) {
    // Java FlatLayerInfo.toString(): "N*id" when N > 1, else "id".
    std::string out;
    for (size_t i = 0; i < settings.layers.size(); ++i) {
        if (i > 0) out.push_back(',');
        auto const& l = settings.layers[i];
        if (l.height > 1) {
            out += std::to_string(l.height);
            out.push_back('*');
        }
        out += l.block;
    }
    out.push_back(';');
    out += settings.biome;
    return out;
}

std::string normalizeIdentifier(std::string_view text) {
    std::string_view ns   = "minecraft";
    std::string_view path = text;
    size_t const     colon = text.find(':');
    if (colon != std::string_view::npos) {
        if (colon > 0) ns = text.substr(0, colon);
        path = text.substr(colon + 1);
    }
    if (path.empty()) return {};
    if (!std::all_of(ns.begin(), ns.end(), validNamespaceChar)) return {};
    if (!std::all_of(path.begin(), path.end(), validPathChar)) return {};
    std::string out(ns);
    out.push_back(':');
    out += path;
    return out;
}

FlatWorldSettings flatFromPresetString(std::string_view text) {
    // Splitter.on(';'): the first part holds the layers, the second the biome.
    size_t const           semi       = text.find(';');
    std::string_view const layersPart = text.substr(0, semi);
    std::string_view       biomePart;
    bool                   hasBiome = false;
    if (semi != std::string_view::npos) {
        size_t const next = text.find(';', semi + 1);
        biomePart         = text.substr(semi + 1, next == std::string_view::npos ? std::string_view::npos : next - semi - 1);
        hasBiome          = true;
    }

    // String.split(","): trailing empty parts are dropped.
    std::vector<std::string_view> parts;
    for (size_t pos = 0;;) {
        size_t const comma = layersPart.find(',', pos);
        parts.push_back(layersPart.substr(pos, comma == std::string_view::npos ? std::string_view::npos : comma - pos));
        if (comma == std::string_view::npos) break;
        pos = comma + 1;
    }
    while (parts.size() > 1 && parts.back().empty()) parts.pop_back();

    FlatWorldSettings out;
    int               current = 0;
    for (std::string_view part : parts) {
        // getLayerInfoFromString: Splitter.on('*').limit(2).
        int              count = 1;
        std::string_view blockText = part;
        size_t const     star      = part.find('*');
        if (star != std::string_view::npos) {
            int n = 0;
            if (!parseJavaInt(part.substr(0, star), n)) return defaultFlatSettings();
            count     = std::max(n, 0);
            blockText = part.substr(star + 1);
        }
        int const   top    = static_cast<int>(std::min<long long>(static_cast<long long>(current) + count, kFlatMaxTotalHeight));
        int const   height = top - current;
        std::string block  = normalizeIdentifier(blockText);
        if (block.empty()) return defaultFlatSettings();
        // getLayersInfoFromString: a layer is only added while there is height left.
        int const room = kFlatMaxTotalHeight - current;
        if (room <= 0) continue;
        int const h = std::min(height, room);
        out.layers.push_back(FlatLayer{std::move(block), h});
        current += h;
    }
    if (out.layers.empty()) return defaultFlatSettings();

    if (hasBiome) {
        std::string biome = normalizeIdentifier(biomePart);
        // Java keeps plains for an unparsable or unknown biome.
        if (!biome.empty()) out.biome = std::move(biome);
    }
    return out;
}

std::string bedrockFlatBlockName(std::string_view javaBlock) {
    if (javaBlock == "minecraft:snow") return "minecraft:snow_layer";
    if (javaBlock == "minecraft:snow_block") return "minecraft:snow";
    return std::string(javaBlock);
}

int bedrockBiomeId(std::string_view javaBiome) {
    struct Entry {
        std::string_view java;
        int              bedrock;
    };
    // Bedrock's numeric biome ids for the Java biomes with a direct counterpart.
    static constexpr Entry kMap[] = {
        {"minecraft:ocean", 0},
        {"minecraft:plains", 1},
        {"minecraft:desert", 2},
        {"minecraft:windswept_hills", 3},
        {"minecraft:forest", 4},
        {"minecraft:taiga", 5},
        {"minecraft:swamp", 6},
        {"minecraft:river", 7},
        {"minecraft:nether_wastes", 8},
        {"minecraft:the_end", 9},
        {"minecraft:frozen_river", 11},
        {"minecraft:snowy_plains", 12},
        {"minecraft:mushroom_fields", 14},
        {"minecraft:beach", 16},
        {"minecraft:jungle", 21},
        {"minecraft:deep_ocean", 24},
        {"minecraft:birch_forest", 27},
        {"minecraft:dark_forest", 29},
        {"minecraft:savanna", 35},
        {"minecraft:badlands", 37},
    };
    for (auto const& e : kMap) {
        if (e.java == javaBiome) return e.bedrock;
    }
    return 1;
}

std::string flatToBedrockJson(FlatWorldSettings const& settings) {
    // Same shape as Bedrock's own level.dat FlatWorldLayers (ids are validated identifiers: no escaping needed).
    std::string out = "{\"biome_id\":";
    out += std::to_string(bedrockBiomeId(settings.biome));
    out += ",\"block_layers\":[";
    bool first = true;
    for (auto const& l : settings.layers) {
        if (l.height <= 0) continue;
        if (!first) out.push_back(',');
        first = false;
        out += "{\"block_name\":\"";
        out += bedrockFlatBlockName(l.block);
        out += "\",\"count\":";
        out += std::to_string(l.height);
        out.push_back('}');
    }
    // Java lets every layer be removed (an all-air world); Bedrock gets that as a single air layer.
    if (first) out += "{\"block_name\":\"minecraft:air\",\"count\":1}";
    out += "],\"encoding_version\":6,\"preset_id\":null,\"structure_options\":null,\"world_version\":\"version.post_1_18\"}";
    return out;
}

std::string flatLayerNameKey(std::string_view block) {
    if (block == "minecraft:water") return "item.minecraft.water_bucket";
    if (block == "minecraft:lava") return "item.minecraft.lava_bucket";
    size_t const colon = block.find(':');
    std::string  key   = "block.";
    if (colon == std::string_view::npos) {
        key += "minecraft.";
        key += block;
    } else {
        key += block.substr(0, colon);
        key.push_back('.');
        std::string path(block.substr(colon + 1));
        std::replace(path.begin(), path.end(), '/', '.');
        key += path;
    }
    return key;
}

std::string flatFallbackName(std::string_view block) {
    std::string out;
    bool        up = true;
    for (char c : pathOf(block)) {
        if (c == '_' || c == '/' || c == '.') {
            out.push_back(' ');
            up = true;
            continue;
        }
        out.push_back(up ? static_cast<char>(std::toupper(static_cast<unsigned char>(c))) : c);
        up = false;
    }
    return out;
}

FlatIcon flatIconTexture(std::string_view id) {
    struct Entry {
        std::string_view id;
        std::string_view tex;
        bool             tint;
    };
    // Bedrock's own textures, loaded at runtime from the installed game (nothing is bundled).
    static constexpr Entry kIcons[] = {
        {"minecraft:grass_block", "textures/blocks/grass_side_carried", false},
        {"minecraft:bedrock", "textures/blocks/bedrock", false},
        {"minecraft:dirt", "textures/blocks/dirt", false},
        {"minecraft:stone", "textures/blocks/stone", false},
        {"minecraft:sand", "textures/blocks/sand", false},
        {"minecraft:sandstone", "textures/blocks/sandstone_normal", false},
        {"minecraft:gravel", "textures/blocks/gravel", false},
        {"minecraft:deepslate", "textures/blocks/deepslate/deepslate", false},
        {"minecraft:cobblestone", "textures/blocks/cobblestone", false},
        {"minecraft:snow", "textures/blocks/snow", false},
        {"minecraft:snow_block", "textures/blocks/snow", false},
        {"minecraft:short_grass", "textures/blocks/tallgrass", true},
        {"minecraft:water", "textures/items/bucket_water", false},
        {"minecraft:water_bucket", "textures/items/bucket_water", false},
        {"minecraft:lava", "textures/items/bucket_lava", false},
        {"minecraft:lava_bucket", "textures/items/bucket_lava", false},
        {"minecraft:feather", "textures/items/feather", false},
        {"minecraft:redstone", "textures/items/redstone_dust", false},
        {"minecraft:barrier", "textures/blocks/barrier", false},
        {"minecraft:glass", "textures/blocks/glass", false},
    };
    for (auto const& e : kIcons) {
        if (e.id == id) return FlatIcon{e.tex, e.tint};
    }
    return {};
}

} // namespace javaui
