#pragma once

#include "core/JavaUIConfig.h"
#include "ui/IRenderer.h"

#include <string>
#include <string_view>
#include <vector>

namespace javaui {

struct TabPlayerEntry {
    std::string uuidKey;
    std::string name;
    int         pingMs      = -1; // -1 = unknown
    bool        isHost      = false;
    bool        isLocal     = false;
    bool        hasScore    = false;
    int         scoreVal    = 0;
    bool        isSpectator = false; // Java: sorted last, name drawn at 0x90 alpha, score hidden
    bool        defaultSlim = false; // Java legacy DefaultPlayerSkin: (uuid.hashCode() & 1) != 0 -> Alex
};

struct TabListSnapshot {
    std::vector<TabPlayerEntry> players;
    std::string                 header; // only set when a server provides one (Java: null otherwise)
    std::string                 footer;
    std::string                 serverOrWorldName;
    bool                        hasListObjective = false; // an objective is shown in the "list" display slot
    bool                        isRemoteServer   = false; // Java !Minecraft#isLocalServer()
};

// Java PlayerTabOverlay constants (1.20.x - 1.21.x).
inline constexpr int kTabMaxPlayers   = 80;
inline constexpr int kTabMaxRows      = 20;
inline constexpr int kTabRowStride    = 9;  // row pitch
inline constexpr int kTabRowFillH     = 8;  // per-row 0x20FFFFFF fill height
inline constexpr int kTabColumnGap    = 5;
inline constexpr int kTabTopY         = 10;
inline constexpr int kTabHeadAdvance  = 9;  // 8px face + 1px
inline constexpr int kTabPingReserve  = 13; // ping icon (10) + padding
inline constexpr int kTabPingOffset   = 11; // icon x = columnX + columnWidth - 11
inline constexpr int kTabSideMargin   = 50; // width - 50 caps grid and header wrapping

struct TabListLayout {
    int                      columns      = 1;
    int                      rowsPerCol   = 1;
    int                      visibleCount = 0;
    float                    colWidth     = 0.0f; // Java q
    float                    gridX        = 0.0f; // Java r (x of first column)
    float                    contentWidth = 0.0f; // Java t
    float                    maxNameW     = 0.0f; // Java j
    float                    scoreColW    = 0.0f; // Java p (space + widest score, 0 when no scores)
    float                    headerY      = 0.0f;
    float                    rowsY        = 0.0f; // Java s for the player grid
    float                    footerY      = 0.0f;
    std::vector<std::string> headerLines;
    std::vector<std::string> footerLines;
};

// Java ChatFormatting stripping for UTF-8 text ("§" = C2 A7 followed by one code character).
std::string stripTabFormatting(std::string_view s);

// Word-wraps §-formatted text to maxWidth the way Font#split does: breaks on spaces when possible,
// otherwise between code points, and carries active formatting codes onto continuation lines.
std::vector<std::string> wrapTabText(std::string_view text, float maxWidth, ui::IRenderer& r);

// Java PlayerTabOverlay visibility: hidden in a local world with a single player and no list objective.
bool shouldShowTabList(TabListSnapshot const& snap) noexcept;

// Computes Java Edition PlayerTabOverlay#render geometry.
TabListLayout computeTabListLayout(
    TabListSnapshot const& snap,
    TabModuleConfig const& cfg,
    ui::IRenderer&         r,
    float                  screenW,
    float                  screenH
);

// Java PLAYER_COMPARATOR: non-spectators first, then (team name, empty on Bedrock), then name ignoring case.
void sortTabPlayers(std::vector<TabPlayerEntry>& players);

} // namespace javaui
