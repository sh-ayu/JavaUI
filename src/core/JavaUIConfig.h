#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace javaui {

enum class UiStyle {
    Modern_1_20_5, // 1.20.5+ (panorama overlay, crisp white hover outline, header/footer separators)
    Classic_1_20_4 // 1.20.4 and earlier (dirt tile background, classic blue button hover)
};

std::string toString(UiStyle style);
UiStyle     parseUiStyle(std::string_view s) noexcept;

struct SavedServer {
    std::string name;
    std::string host;
    uint16_t    port           = 19132;
    bool        favorite       = false;
    int64_t     lastJoinedUnix = 0;
};

struct RecentWorld {
    std::string levelId;
    std::string name;
    int64_t     lastPlayedUnix = 0;
};

struct MenuModuleConfig {
    bool enabled              = true;
    bool replaceTitleScreen   = true;
    bool replacePauseScreen   = true;
    bool replaceLoadingScreen = true;
    bool replaceDeathScreen   = true; // Java DeathScreen instead of Bedrock's OreUI death screen
    bool replaceDisconnect    = true;
    bool allowGraphicsSwitch  = true; // Turn on Bedrock's in-game graphics mode switching (at the title screen)
    bool showJavaSplash       = true;
    bool showVersionFooter    = true;
    bool autoImportServersTxt = true;
    bool deferToMercuryUI     = true; // Auto-defer menu takeover if MercuryUI.dll is loaded
};

struct TabModuleConfig {
    bool enabled         = true;
    bool holdMode        = true;  // true = hold Tab, false = toggle Tab
    int  tabKeyVk        = 0x09;  // VK_TAB
    bool showPlayerHeads = true;
    bool showPingBars    = true;
    bool showHeaderFooter = true;
    int  maxRowsPerColumn = 20;   // Java default: 20 rows per column
    int  maxColumns       = 4;    // Java default: up to 4 columns (80 players)
};

struct HudModuleConfig {
    bool  enabled           = true;
    bool  javaHotbar        = false; // Off by default to avoid doubling vanilla/ImmersiveHotbar/server packs
    bool  javaStatusBars    = false; // Off by default to avoid doubling server custom HUD packs
    bool  javaXpBar         = false; // Off by default to avoid doubling server custom HUD packs
    bool  javaBossBar       = true;
    bool  javaStatusEffects = true;  // Top-right 2-row beneficial/harmful effect icons (real vanilla sprites)
    bool  javaScoreboard    = true;  // Right-side translucent dark box + red numbers
    bool  javaHeldItemName  = false; // Off by default to avoid doubling vanilla held item popup
    bool  javaOffhandSlot   = true;  // Left side of hotbar when holding offhand item (Java-exclusive HUD)
    float hudOpacity        = 1.0f;
    bool cacheControls      = false;
};

struct ContainerModuleConfig {
    bool enabled              = true;
    bool javaLayoutPack       = true; // Enable bundled JavaUI_Pack container JSON-UI overrides
    bool javaTooltip          = true; // Purple-gradient Java tooltip rendering on hover
    bool showAdvancedTooltips = false; // Show item IDs & durability numbers (like F3+H)
    bool shortcutsEnabled     = true; // Official Java inventory shortcuts
    bool shortcutHotbarSwap   = true; // Bedrock key.hotbar.1..9 hover swap
    bool shortcutOffhandSwap  = true; // Offhand hover swap (skipped automatically if key collides with hotbar/drop)
    int  offhandSwapKeyVk     = 0x46; // VK_F by default (0 = disabled)
    bool shortcutHoverDrop    = true; // Bedrock key.drop / Ctrl+key.drop hover drop
    bool shortcutDoubleClick  = true; // Double-click gather + Shift+double-click bulk move
};

struct JavaUIConfig {
    int                   schemaVersion      = 2;
    bool                  enabled            = true;
    int guiScalePercent = 100;
    static float effectiveScale(int percent, float width, float height) noexcept;
    // Bedrock's automatic GUI scale for a window size in pixels (GUI scale setting at its default).
    static float automaticGuiScale(float clientWidth, float clientHeight) noexcept;
    // effectiveScale for drawing into Bedrock's UI space (width x height), whatever GUI scale Bedrock uses there.
    static float effectiveScale(int percent, float width, float height, float clientWidth, float clientHeight) noexcept;
    bool                  embeddedPpo = false;
    std::string           lastPackPage; // resource pack screen: "" = Bedrock's global packs, "ppo", "ppo:<server or world>"
    UiStyle               uiStyle            = UiStyle::Modern_1_20_5;
    int                   vanillaToggleKeyVk = 0x78; // VK_F9 (0 = disabled; avoids ModMenuBE/MercuryUI F8)
    bool                  verboseLog         = false;

    MenuModuleConfig      menu;
    TabModuleConfig       tab;
    HudModuleConfig       hud;
    ContainerModuleConfig container;

    std::vector<SavedServer>   servers;
    std::vector<std::string>   removedServers; // "host:port" deleted here: not imported again from external_servers.txt
    std::optional<RecentWorld> lastWorld;

    void rememberRemovedServer(SavedServer const& server);
    bool isServerRemoved(SavedServer const& server) const;

    static JavaUIConfig defaults();
    // `parsed` (optional) is set to false when the text is not a JSON object (the defaults are returned then);
    // a missing file counts as parsed (first start). A leading UTF-8 BOM is accepted.
    static JavaUIConfig loadFromFile(std::filesystem::path const& path, bool* parsed = nullptr);
    static JavaUIConfig parseJson(std::string_view jsonText, bool* parsed = nullptr);
    std::string         toJson() const;
    bool                saveToFile(std::filesystem::path const& path) const;
};

} // namespace javaui
