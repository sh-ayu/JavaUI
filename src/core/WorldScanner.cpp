#include "core/WorldScanner.h"
#include "core/Lang.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fstream>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace javaui {
namespace {

std::string readTrimmedText(std::filesystem::path const& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return {};
    std::string s((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    // Strip UTF-8 BOM if present
    if (s.size() >= 3 && static_cast<unsigned char>(s[0]) == 0xEF && static_cast<unsigned char>(s[1]) == 0xBB
        && static_cast<unsigned char>(s[2]) == 0xBF) {
        s.erase(0, 3);
    }
    while (!s.empty() && (s.back() == '\r' || s.back() == '\n' || s.back() == ' ' || s.back() == '\t')) {
        s.pop_back();
    }
    return s;
}

// Lightweight Bedrock little-endian NBT tag probe inside level.dat (skip 8-byte header).
void probeLevelDat(std::filesystem::path const& levelDat, LocalWorldEntry& entry) noexcept {
    try {
        std::ifstream f(levelDat, std::ios::binary);
        if (!f) return;
        std::vector<uint8_t> buf((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        if (buf.size() < 16) return;

        auto findInt32Tag = [&](std::string_view key, int32_t& out) -> bool {
            uint16_t const klen = static_cast<uint16_t>(key.size());
            for (size_t i = 8; i + 3 + klen + 4 <= buf.size(); ++i) {
                if (buf[i] == 0x03) { // TAG_Int
                    uint16_t len = static_cast<uint16_t>(buf[i + 1]) | (static_cast<uint16_t>(buf[i + 2]) << 8);
                    if (len == klen && std::memcmp(buf.data() + i + 3, key.data(), klen) == 0) {
                        int32_t v = 0;
                        std::memcpy(&v, buf.data() + i + 3 + klen, 4);
                        out = v;
                        return true;
                    }
                }
            }
            return false;
        };

        auto findInt64Tag = [&](std::string_view key, int64_t& out) -> bool {
            uint16_t const klen = static_cast<uint16_t>(key.size());
            for (size_t i = 8; i + 3 + klen + 8 <= buf.size(); ++i) {
                if (buf[i] == 0x04) { // TAG_Long
                    uint16_t len = static_cast<uint16_t>(buf[i + 1]) | (static_cast<uint16_t>(buf[i + 2]) << 8);
                    if (len == klen && std::memcmp(buf.data() + i + 3, key.data(), klen) == 0) {
                        int64_t v = 0;
                        std::memcpy(&v, buf.data() + i + 3 + klen, 8);
                        out = v;
                        return true;
                    }
                }
            }
            return false;
        };

        auto findByteTag = [&](std::string_view key, uint8_t& out) -> bool {
            uint16_t const klen = static_cast<uint16_t>(key.size());
            for (size_t i = 8; i + 3 + klen + 1 <= buf.size(); ++i) {
                if (buf[i] == 0x01) { // TAG_Byte
                    uint16_t len = static_cast<uint16_t>(buf[i + 1]) | (static_cast<uint16_t>(buf[i + 2]) << 8);
                    if (len == klen && std::memcmp(buf.data() + i + 3, key.data(), klen) == 0) {
                        out = buf[i + 3 + klen];
                        return true;
                    }
                }
            }
            return false;
        };

        int32_t gt = -1;
        if (findInt32Tag("GameType", gt)) {
            switch (gt) {
            case 0: entry.gameMode = GameModeKind::Survival; break;
            case 1: entry.gameMode = GameModeKind::Creative; break;
            case 2: entry.gameMode = GameModeKind::Adventure; break;
            case 6:
            case 3: entry.gameMode = GameModeKind::Spectator; break;
            default: entry.gameMode = GameModeKind::Unknown; break;
            }
        }
        uint8_t hc = 0;
        if (findByteTag("IsHardcore", hc)) {
            entry.hardcore = (hc != 0);
        }
        int64_t lp = 0;
        if (findInt64Tag("LastPlayed", lp) && lp > 0) {
            entry.lastPlayedUnix = lp;
        }
        uint8_t ce = 0;
        if (findByteTag("commandsEnabled", ce)) entry.commands = (ce != 0);
        uint8_t ex = 0;
        if (findByteTag("experiments_ever_used", ex)) entry.experimental = (ex != 0);
        // TAG_List of TAG_Int: 0x09, name, element type 0x03, int32 count, values.
        {
            std::string_view const key  = "lastOpenedWithVersion";
            uint16_t const         klen = static_cast<uint16_t>(key.size());
            for (size_t i = 8; i + 3 + klen + 5 <= buf.size(); ++i) {
                if (buf[i] != 0x09) continue;
                uint16_t len = static_cast<uint16_t>(buf[i + 1]) | (static_cast<uint16_t>(buf[i + 2]) << 8);
                if (len != klen || std::memcmp(buf.data() + i + 3, key.data(), klen) != 0) continue;
                size_t const at = i + 3 + klen;
                if (buf[at] != 0x03) break;
                int32_t count = 0;
                std::memcpy(&count, buf.data() + at + 1, 4);
                if (count < 0 || count > 8 || at + 5 + static_cast<size_t>(count) * 4 > buf.size()) break;
                std::vector<int32_t> parts(static_cast<size_t>(count));
                for (int32_t k = 0; k < count; ++k) std::memcpy(&parts[static_cast<size_t>(k)], buf.data() + at + 5 + k * 4, 4);
                entry.version = WorldScanner::formatBedrockVersion(parts);
                break;
            }
        }
    } catch (...) {
    }
}

uint64_t quickDirectorySize(std::filesystem::path const& dir, std::stop_token stop) noexcept {
    uint64_t total = 0;
    try {
        std::error_code ec;
        for (auto const& entry : std::filesystem::recursive_directory_iterator(
                 dir,
                 std::filesystem::directory_options::skip_permission_denied,
                 ec
             )) {
            if (ec || stop.stop_requested()) break;
            if (entry.is_regular_file(ec)) {
                auto sz = entry.file_size(ec);
                if (!ec) total += sz;
            }
        }
    } catch (...) {
    }
    return total;
}

} // namespace

std::vector<LocalWorldEntry> WorldScanner::scanDirectory(std::filesystem::path const& worldsRoot, std::stop_token stop) {
    std::vector<LocalWorldEntry> result;
    std::error_code              ec;
    if (stop.stop_requested() || !std::filesystem::exists(worldsRoot, ec) || !std::filesystem::is_directory(worldsRoot, ec)) {
        return result;
    }

    for (auto const& it : std::filesystem::directory_iterator(worldsRoot, ec)) {
        if (ec) break;
        if (stop.stop_requested()) return {};
        if (!it.is_directory(ec)) continue;
        auto const& dir      = it.path();
        auto const  levelDat = dir / "level.dat";
        if (!std::filesystem::exists(levelDat, ec)) continue;

        LocalWorldEntry w;
        w.levelId    = dir.filename().u8string().empty() ? dir.filename().string()
                                                         : std::string(reinterpret_cast<char const*>(dir.filename().u8string().data()), dir.filename().u8string().size());
        w.folderPath = dir.string();
        auto const iconJpeg = dir / "world_icon.jpeg";
        auto const iconPng  = dir / "world_icon.png";
        if (std::filesystem::exists(iconJpeg, ec)) {
            auto u8 = iconJpeg.u8string();
            w.iconPath.assign(reinterpret_cast<char const*>(u8.data()), u8.size());
        } else if (std::filesystem::exists(iconPng, ec)) {
            auto u8 = iconPng.u8string();
            w.iconPath.assign(reinterpret_cast<char const*>(u8.data()), u8.size());
        }
        w.name       = readTrimmedText(dir / "levelname.txt");
        if (w.name.empty()) w.name = w.levelId;

        probeLevelDat(levelDat, w);
        if (w.lastPlayedUnix == 0) {
            auto ftime = std::filesystem::last_write_time(levelDat, ec);
            if (!ec) {
                auto sctp = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
                    ftime - std::filesystem::file_time_type::clock::now() + std::chrono::system_clock::now()
                );
                w.lastPlayedUnix = std::chrono::duration_cast<std::chrono::seconds>(sctp.time_since_epoch()).count();
            }
        }
        w.sizeBytes = quickDirectorySize(dir, stop);
        if (stop.stop_requested()) return {};
        result.push_back(std::move(w));
    }

    std::sort(result.begin(), result.end(), [](LocalWorldEntry const& a, LocalWorldEntry const& b) {
        if (a.lastPlayedUnix != b.lastPlayedUnix) return a.lastPlayedUnix > b.lastPlayedUnix;
        return a.name < b.name;
    });
    return result;
}

std::string WorldScanner::gameModeLabel(GameModeKind mode, bool hardcore) {
    if (hardcore) return std::string(tr("gameMode.hardcore"));
    switch (mode) {
    case GameModeKind::Survival: return std::string(tr("gameMode.survival"));
    case GameModeKind::Creative: return std::string(tr("gameMode.creative"));
    case GameModeKind::Adventure: return std::string(tr("gameMode.adventure"));
    case GameModeKind::Spectator: return std::string(tr("gameMode.spectator"));
    default: return std::string(tr("javaui.gameMode.unknown"));
    }
}

std::string WorldScanner::formatBedrockVersion(std::vector<int32_t> const& parts) {
    if (parts.size() < 3) return {};
    return std::to_string(parts[0]) + "." + std::to_string(parts[1]) + "." + std::to_string(parts[2]);
}

std::string WorldScanner::infoSuffix(LocalWorldEntry const& entry) {
    std::string out;
    if (entry.commands) out += ", " + std::string(tr("selectWorld.commands"));
    if (entry.experimental) out += ", \xC2\xA7" "e" + std::string(tr("selectWorld.experimental")) + "\xC2\xA7" "r";
    if (!entry.version.empty()) out += ", " + std::string(tr("selectWorld.version")) + " " + entry.version;
    return out;
}

std::string WorldScanner::formatRelativeTime(int64_t unixSec, int64_t nowUnixSec) {
    if (unixSec <= 0) return "Unknown";
    int64_t diff = nowUnixSec - unixSec;
    if (diff < 60) return "Just now";
    if (diff < 3600) return std::to_string(diff / 60) + "m ago";
    if (diff < 86400) return std::to_string(diff / 3600) + "h ago";
    if (diff < 86400 * 30) return std::to_string(diff / 86400) + "d ago";
    return std::to_string(diff / (86400 * 30)) + "mo ago";
}

std::string WorldScanner::formatJavaShortDateTime(int64_t unixSec) {
    // Java uses the JVM default locale (the OS locale), not the in-game language.
    static bool const japanese = []() {
#ifdef _WIN32
        wchar_t name[LOCALE_NAME_MAX_LENGTH]{};
        if (GetUserDefaultLocaleName(name, LOCALE_NAME_MAX_LENGTH) > 0) {
            return name[0] == L'j' && name[1] == L'a';
        }
#endif
        return false;
    }();
    return formatJavaShortDateTime(unixSec, japanese);
}

std::string WorldScanner::formatJavaShortDateTime(int64_t unixSec, bool japanese) {
    if (unixSec <= 0) return {};
    std::time_t const t = static_cast<std::time_t>(unixSec);
    std::tm           tmv{};
#ifdef _WIN32
    if (localtime_s(&tmv, &t) != 0) return {};
#else
    if (!localtime_r(&t, &tmv)) return {};
#endif
    char buf[48];
    if (japanese) {
        // CLDR ja SHORT: "y/MM/dd H:mm"
        std::snprintf(
            buf,
            sizeof(buf),
            "%d/%02d/%02d %d:%02d",
            tmv.tm_year + 1900,
            tmv.tm_mon + 1,
            tmv.tm_mday,
            tmv.tm_hour,
            tmv.tm_min
        );
        return buf;
    }
    int const hour12 = (tmv.tm_hour % 12 == 0) ? 12 : (tmv.tm_hour % 12);
    std::snprintf(
        buf,
        sizeof(buf),
        "%d/%d/%02d, %d:%02d %s",
        tmv.tm_mon + 1,
        tmv.tm_mday,
        tmv.tm_year % 100,
        hour12,
        tmv.tm_min,
        tmv.tm_hour < 12 ? "AM" : "PM"
    );
    return buf;
}

std::string WorldScanner::formatSize(uint64_t bytes) {
    char buf[32];
    if (bytes < 1024ULL * 1024ULL) {
        std::snprintf(buf, sizeof(buf), "%.0f KB", static_cast<double>(bytes) / 1024.0);
    } else if (bytes < 1024ULL * 1024ULL * 1024ULL) {
        std::snprintf(buf, sizeof(buf), "%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    } else {
        std::snprintf(buf, sizeof(buf), "%.2f GB", static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0));
    }
    return buf;
}

} // namespace javaui
