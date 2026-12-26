// Bedrock's own language and accessibility icons, read from the installed game (nothing is bundled). Host tested.
//
// On Windows they are single files. The Android packages only have them inside one picture, "menus-atlas-<hash>.png",
// with their places in atlas.json. The picture is copied next to the mod because the game cannot read it from here.
#pragma once

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <istream>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace javaui::android {

// A part of a picture. Passed through the shared menu code as "file#x,y,w,h,W,H" in place of a plain file name.
struct ImagePart {
    std::string        file;
    std::array<int, 6> px{}; // x, y, width, height, picture width, picture height
};

inline bool validPart(std::array<int, 6> const& p) noexcept {
    return p[0] >= 0 && p[1] >= 0 && p[2] > 0 && p[3] > 0 && p[4] <= 8192 && p[5] <= 8192 && p[2] <= p[4] && p[3] <= p[5]
        && p[0] <= p[4] - p[2] && p[1] <= p[5] - p[3];
}

inline std::string formatPart(ImagePart const& part) {
    std::string out = part.file;
    for (std::size_t i = 0; i < part.px.size(); ++i) out += (i ? "," : "#") + std::to_string(part.px[i]);
    return out;
}

inline std::optional<ImagePart> parsePart(std::string_view text) {
    auto const mark = text.rfind('#');
    if (mark == std::string_view::npos) return std::nullopt;
    ImagePart   part{std::string(text.substr(0, mark)), {}};
    char const* at  = text.data() + mark + 1;
    char const* end = text.data() + text.size();
    for (std::size_t i = 0; i < part.px.size(); ++i) {
        if (i && (at == end || *at++ != ',')) return std::nullopt;
        auto const r = std::from_chars(at, end, part.px[i]);
        if (r.ec != std::errc{}) return std::nullopt;
        at = r.ptr;
    }
    if (at != end || !validPart(part.px)) return std::nullopt;
    return part;
}

// Reads files that are stored uncompressed in an APK (a zip file), as the game's pictures and JSON are.
class StoredZip {
public:
    explicit StoredZip(std::filesystem::path const& path) : mFile(path, std::ios::binary) {
        std::error_code ec;
        auto const      size = std::filesystem::file_size(path, ec);
        if (!mFile || ec || size < kEnd) return;
        std::uint64_t const tail = std::min<std::uint64_t>(size, kEnd + 0xFFFF);
        auto const          buf  = read(size - tail, static_cast<std::size_t>(tail));
        for (std::size_t i = buf.size() < kEnd ? 0 : buf.size() - kEnd + 1; i-- > 0;) {
            if (u32(buf, i) != 0x06054B50) continue;
            std::uint32_t const length = u32(buf, i + 12), offset = u32(buf, i + 16);
            if (length <= kMaxDirectory && std::uint64_t{offset} + length <= size) mDirectory = read(offset, length);
            return;
        }
    }

    std::optional<std::string> readFile(std::string_view name) {
        for (std::size_t at = 0; at + 46 <= mDirectory.size() && u32(mDirectory, at) == 0x02014B50;) {
            std::size_t const nameLength = u16(mDirectory, at + 28);
            if (std::string_view(mDirectory).substr(at + 46, nameLength) == name) {
                std::uint32_t const packed = u32(mDirectory, at + 20), size = u32(mDirectory, at + 24);
                if (u16(mDirectory, at + 10) != 0 || packed != size || size > kMaxFile) return std::nullopt;
                std::uint64_t const local  = u32(mDirectory, at + 42);
                auto const          header = read(local, 30);
                if (header.size() != 30 || u32(header, 0) != 0x04034B50) return std::nullopt;
                auto data = read(local + 30 + u16(header, 26) + u16(header, 28), size);
                if (data.size() != size) return std::nullopt;
                return data;
            }
            at += 46 + nameLength + u16(mDirectory, at + 30) + u16(mDirectory, at + 32);
        }
        return std::nullopt;
    }

private:
    static constexpr std::size_t   kEnd          = 22;
    static constexpr std::uint32_t kMaxDirectory = 64u << 20, kMaxFile = 16u << 20;

    static std::uint32_t u16(std::string const& s, std::size_t i) noexcept {
        return static_cast<unsigned char>(s[i]) | static_cast<std::uint32_t>(static_cast<unsigned char>(s[i + 1])) << 8;
    }
    static std::uint32_t u32(std::string const& s, std::size_t i) noexcept { return u16(s, i) | u16(s, i + 2) << 16; }

    std::string read(std::uint64_t offset, std::size_t size) {
        std::string out(size, '\0');
        mFile.clear();
        mFile.seekg(static_cast<std::streamoff>(offset));
        mFile.read(out.data(), static_cast<std::streamsize>(size));
        out.resize(static_cast<std::size_t>(mFile.gcount()));
        return out;
    }

    std::ifstream mFile;
    std::string   mDirectory;
};

// "<prefix>-<hash>.png" in atlas.json; `file` is the picture's name there ("hbui/menus-atlas-<hash>.png").
inline std::optional<ImagePart> findIcon(std::string_view atlasJson, std::string_view prefix) {
    auto const root = nlohmann::json::parse(atlasJson, nullptr, false);
    if (!root.is_array()) return std::nullopt;
    std::string const start = "hbui/assets/" + std::string(prefix) + "-";
    auto const        number = [](nlohmann::json const& j, char const* key) {
        auto const it = j.find(key);
        return it != j.end() && it->is_number_integer() ? it->get<int>() : -1;
    };
    for (auto const& image : root) {
        if (!image.is_object()) continue;
        auto const name = image.find("name"), places = image.find("coordinates");
        if (name == image.end() || !name->is_string() || places == image.end() || !places->is_object()) continue;
        for (auto const& [key, rect] : places->items()) {
            if (!key.starts_with(start) || !key.ends_with(".png") || key.find('@') != std::string::npos || !rect.is_object()) continue;
            ImagePart part{name->get<std::string>(),
                           {number(rect, "x"), number(rect, "y"), number(rect, "width"), number(rect, "height"),
                            number(image, "width"), number(image, "height")}};
            if (validPart(part.px)) return part;
        }
    }
    return std::nullopt;
}

struct GameIcons {
    std::string language, accessibility; // for LiveMenuContext; "" when not found (the menu then draws its own)
};

// Looks through the game's packages and copies the picture with the icons to `cacheDir`.
inline GameIcons loadGameIcons(std::vector<std::filesystem::path> const& packages, std::filesystem::path const& cacheDir) {
    namespace fs = std::filesystem;
    std::string const folder = "assets/assets/gui/dist/";
    GameIcons         icons;
    for (auto const& package : packages) {
        StoredZip  zip(package);
        auto const atlas = zip.readFile(folder + "hbui/atlas.json");
        if (!atlas) continue;
        auto const load = [&](std::string_view prefix) -> std::string {
            auto part = findIcon(*atlas, prefix);
            if (!part) return {};
            auto const      file = cacheDir / fs::path(part->file).filename(); // its name has a hash of the content
            std::error_code ec;
            auto const      picture = zip.readFile(folder + part->file);
            if (!picture) return {};
            if (fs::file_size(file, ec) != picture->size() || ec) {
                fs::create_directories(cacheDir, ec);
                std::ofstream out(file, std::ios::binary | std::ios::trunc);
                out.write(picture->data(), static_cast<std::streamsize>(picture->size()));
                out.close();
                if (!out) return {};
            }
            part->file = file.generic_string();
            return formatPart(*part);
        };
        icons.language      = load("language");
        icons.accessibility = load("accessibility");
        return icons;
    }
    return icons;
}

// The .apk files in the text of /proc/self/maps: the game keeps its own packages open.
inline std::vector<std::filesystem::path> packagesInMaps(std::istream& maps) {
    std::vector<std::filesystem::path> out;
    for (std::string line; std::getline(maps, line);) {
        auto const at = line.find('/');
        if (at == std::string::npos || !line.ends_with(".apk")) continue;
        std::filesystem::path path(line.substr(at));
        if (std::find(out.begin(), out.end(), path) == out.end()) out.push_back(std::move(path));
    }
    return out;
}

} // namespace javaui::android
