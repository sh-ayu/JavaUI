#pragma once

#include <cstdint>
#include <filesystem>
#include <stop_token>
#include <string>
#include <vector>

namespace javaui {

enum class GameModeKind {
    Survival  = 0,
    Creative  = 1,
    Adventure = 2,
    Spectator = 3,
    Unknown   = -1,
};

struct LocalWorldEntry {
    std::string  levelId;
    std::string  name;
    std::string  folderPath;
    std::string  iconPath; // Path to world_icon.jpeg if present
    GameModeKind gameMode       = GameModeKind::Survival;
    bool         hardcore       = false;
    int64_t      lastPlayedUnix = 0;
    uint64_t     sizeBytes      = 0;
    bool         commands       = false; // level.dat commandsEnabled
    bool         experimental   = false; // level.dat experiments.experiments_ever_used
    std::string  version;                // level.dat lastOpenedWithVersion, "1.26.60" ("" when absent)
};

class WorldScanner {
public:
    static std::vector<LocalWorldEntry> scanDirectory(std::filesystem::path const& worldsRoot, std::stop_token stop = {});
    static std::string                  gameModeLabel(GameModeKind mode, bool hardcore);
    // Java LevelSummary#createInfo after the game mode (Bedrock data): ", Commands", ", Experimental" (yellow),
    // ", Version: x.y.z", with section-sign colour codes; the caller draws it in 0x808080 after the mode.
    static std::string                  infoSuffix(LocalWorldEntry const& entry);
    // Bedrock lastOpenedWithVersion [major, minor, patch, ...] -> "major.minor.patch" ("" when shorter than 3).
    static std::string                  formatBedrockVersion(std::vector<int32_t> const& parts);
    static std::string                  formatRelativeTime(int64_t unixSec, int64_t nowUnixSec);
    // Java SelectWorldScreen date: FormatStyle.SHORT in en_US ("M/d/yy, h:mm AM"), local time. Empty when unknown.
    // Java FormatStyle.SHORT in the OS locale: ja -> "2026/11/26 16:30", otherwise en-US "11/26/26, 4:30 PM".
    static std::string                  formatJavaShortDateTime(int64_t unixSec);
    static std::string                  formatJavaShortDateTime(int64_t unixSec, bool japanese);
    static std::string                  formatSize(uint64_t bytes);
};

} // namespace javaui
