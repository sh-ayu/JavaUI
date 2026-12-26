// What a NetherNet server answers to "GET /v1/join", and which port to join it on. Host tested.
//
// The game tries https://host:port, http://host:port and https://host:443 one after another. When nothing answers on
// the entered port (servers behind Cloudflare), it waits for two time-outs before it gets to the one that works.
// Bedrock's own server list has asked before and remembers; ours has to choose the port itself.
#pragma once

#include "core/RakNetPinger.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace javaui::android {

inline constexpr std::uint16_t kHttpsPort = 443;

inline std::optional<ServerPingResult> parseJoinInfo(std::string_view body) {
    auto const j = nlohmann::json::parse(body, nullptr, false);
    if (!j.is_object()) return std::nullopt;
    auto const text = [&](char const* key) {
        auto const it = j.find(key);
        return it != j.end() && it->is_string() ? it->get<std::string>() : std::string();
    };
    auto const count = [&](char const* key) {
        auto const it = j.find(key);
        return it != j.end() && it->is_number() ? static_cast<int>(std::clamp(it->get<double>(), 0.0, 1.0e9)) : 0;
    };
    if (!j.contains("protocol") || !j["protocol"].is_number()) return std::nullopt; // some other web page
    ServerPingResult r;
    r.state         = ServerPingResult::State::Online;
    r.motdLine1     = text("name");
    r.motdLine2     = text("level");
    r.versionName   = text("version");
    r.onlinePlayers = count("players");
    r.maxPlayers    = count("maxPlayers");
    return r;
}

// The body of a plain HTTP/1.x answer with status 200, read until the server closed the connection.
inline std::optional<std::string_view> httpOkBody(std::string_view response) {
    if (!response.starts_with("HTTP/1.") || response.substr(8, 5) != " 200 ") return std::nullopt;
    auto const end = response.find("\r\n\r\n");
    if (end == std::string_view::npos) return std::nullopt;
    auto const body = response.substr(end + 4);
    // A chunked body still contains the JSON object.
    auto const first = body.find('{'), last = body.rfind('}');
    if (first == std::string_view::npos || last == std::string_view::npos || last < first) return std::nullopt;
    return body.substr(first, last - first + 1);
}

// Certificates are for names, so only those can have the server on the HTTPS port.
inline bool isHostName(std::string_view host) {
    return host.find(':') == std::string_view::npos && host.find_first_not_of("0123456789.") != std::string_view::npos;
}

inline std::uint16_t chooseJoinPort(std::uint16_t entered, bool enteredReachable, bool httpsAnswers) {
    return !enteredReachable && httpsAnswers ? kHttpsPort : entered;
}

} // namespace javaui::android
