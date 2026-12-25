// Where LeviLauncher keeps the running profile's worlds and options, and the crash guard. Host tested.
//
//   <root>/<profile>/mods/JavaUI/config           (the mod's config directory)
//   <root>/<profile>/metadata/profile.json        (versionName, versionIsolation)
//   <root>/<profile|_shared>/{internal,external}/games/com.mojang/{minecraftWorlds,minecraftpe/options.txt}
#pragma once

#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>

namespace javaui::android {

struct Profile {
    std::filesystem::path root; // <root>/<profile>
    std::string           versionName;
    bool                  isolated = true;
};

inline Profile readProfile(std::filesystem::path const& configDir) {
    Profile p;
    p.root = configDir.parent_path().parent_path().parent_path();
    std::ifstream file(p.root / "metadata" / "profile.json");
    if (!file) return p;
    auto const j = nlohmann::json::parse(file, nullptr, false);
    if (!j.is_object()) return p;
    if (auto it = j.find("versionName"); it != j.end() && it->is_string()) p.versionName = it->get<std::string>();
    if (auto it = j.find("versionIsolation"); it != j.end() && it->is_boolean()) p.isolated = it->get<bool>();
    return p;
}

// The game writes options.txt in the storage it uses, so of several candidates the one with the newest options wins.
// Empty when none exists (then the world list stays empty and Bedrock's own list is still reachable).
inline std::filesystem::path findGameData(Profile const& profile) {
    std::filesystem::path const base = profile.isolated ? profile.root : profile.root.parent_path() / "_shared";
    std::filesystem::path       best;
    std::filesystem::file_time_type bestTime{};
    bool                            bestHasOptions = false;
    for (char const* storage : {"internal", "external"}) {
        std::error_code ec;
        auto const      dir = base / storage / "games" / "com.mojang";
        if (!std::filesystem::is_directory(dir, ec)) continue;
        auto const time       = std::filesystem::last_write_time(dir / "minecraftpe" / "options.txt", ec);
        bool const hasOptions = !ec;
        if (best.empty() || (hasOptions && (!bestHasOptions || time > bestTime))) {
            best           = dir;
            bestTime       = time;
            bestHasOptions = hasOptions;
        }
    }
    return best;
}

// "game_language:ja_JP" in options.txt; "" when absent.
inline std::string readGameLanguage(std::filesystem::path const& gameData) {
    std::ifstream file(gameData / "minecraftpe" / "options.txt");
    std::string   line;
    constexpr std::string_view key = "game_language:";
    while (std::getline(file, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.starts_with(key)) return line.substr(key.size());
    }
    return {};
}

// If the game died while the first seconds of a Java menu were on screen, the next start leaves Bedrock's menus
// alone once, so a broken menu can never lock the player out.
class CrashGuard {
public:
    // Returns true when the previous run did not survive its first menu.
    bool begin(std::filesystem::path marker) {
        mMarker = std::move(marker);
        std::error_code ec;
        bool const      tripped = std::filesystem::exists(mMarker, ec);
        if (tripped) std::filesystem::remove(mMarker, ec);
        return tripped;
    }
    void arm() {
        if (mArmed || mMarker.empty()) return;
        std::ofstream(mMarker) << "A Java menu is being shown for the first time in this run.\n";
        mArmed = true;
    }
    void disarm() {
        if (!mArmed || mDone) return;
        std::error_code ec;
        std::filesystem::remove(mMarker, ec);
        mDone = true;
    }
    bool armed() const noexcept { return mArmed && !mDone; }

private:
    std::filesystem::path mMarker;
    bool                  mArmed = false;
    bool                  mDone  = false;
};

} // namespace javaui::android
