// Query strings for the game's own deep-link entry point (nativeProcessIntentUriQuery). Host tested.
//
// Measured on 1.26.71.1 by emulating its parser: a parameter whose value contains a raw '=' is dropped and
// values are not decoded by the splitter; "localLevelId" is decoded afterwards ('+' becomes a space, %XX a byte).
// World ids end in '=', so everything outside the unreserved set is percent-encoded.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace javaui::android {

inline std::string percentEncode(std::string_view value) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string           out;
    out.reserve(value.size() * 3);
    for (char const ch : value) {
        auto const c = static_cast<unsigned char>(ch);
        if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '-' || c == '_' || c == '.'
            || c == '~') {
            out.push_back(ch);
        } else {
            out.push_back('%');
            out.push_back(kHex[c >> 4]);
            out.push_back(kHex[c & 15]);
        }
    }
    return out;
}

inline std::string launchWorldQuery(std::string_view levelId) { return "localLevelId=" + percentEncode(levelId); }

// serverUrl is used as received (never decoded), so a host that would need encoding is refused.
inline std::optional<std::string> connectServerQuery(std::string_view host, std::uint16_t port) {
    if (host.empty() || host.size() > 253 || port == 0) return std::nullopt;
    for (char const ch : host) {
        bool const ok = (ch >= '0' && ch <= '9') || (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || ch == '-'
                     || ch == '.' || ch == '_' || ch == ':' || ch == '[' || ch == ']';
        if (!ok) return std::nullopt;
    }
    return "serverUrl=" + std::string(host) + "&serverPort=" + std::to_string(port);
}

inline std::string editWorldRoute(std::string_view levelId) { return "/edit-world/" + percentEncode(levelId); }

} // namespace javaui::android
