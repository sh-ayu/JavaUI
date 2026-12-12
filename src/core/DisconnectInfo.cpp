#include "core/DisconnectInfo.h"
#include "core/Lang.h"

namespace javaui {

std::string_view javaDisconnectTitle(DisconnectStage stage) noexcept {
    return tr(stage == DisconnectStage::InGame ? "disconnect.lost" : "connect.failed");
}

std::string disconnectReasonFallback(int reasonCode) {
    // Codes from mc/network/connection/DisconnectFailReason.h (1.26.60); text from Java's en_us.json.
    switch (reasonCode) {
    case 25: return std::string(tr("multiplayer.disconnect.server_full"));  // ServerFull
    case 32:                                                     // Timeout
    case 66:                                                     // ConnectionLost
    case 86:                                                     // NetherNetNegotiationTimeout
    case 87: return std::string(tr("disconnect.timeout"));  // NetherNetInactivityTimeout
    case 33: return std::string(tr("multiplayer.status.cannot_connect"));  // ServerNotFound
    case 34:                                                     // OutdatedServer
    case 35: return std::string(tr("selectWorld.incompatible.title"));  // OutdatedClient
    case 43: return std::string(tr("multiplayer.disconnect.duplicate_login"));  // LoggedInOtherLocation
    case 45: return std::string(tr("multiplayer.disconnect.not_whitelisted"));  // NotAllowed
    case 55: return std::string(tr("multiplayer.disconnect.kicked"));  // Kicked
    case 57: return std::string(tr("multiplayer.disconnect.idling"));  // KickedForIdle
    case 68: return std::string(tr("multiplayer.disconnect.server_shutdown"));  // Shutdown
    case 135: return std::string(tr("multiplayer.disconnect.banned"));  // DenyListed
    default: return std::string(tr("multiplayer.disconnect.generic"));
    }
}

DisconnectText buildDisconnectText(DisconnectStage stage, std::optional<int> reasonCode, std::string_view message) {
    DisconnectText out;
    out.title = std::string(javaDisconnectTitle(stage));
    if (!message.empty()) {
        out.body = std::string(message);
    } else if (reasonCode.has_value()) {
        out.body = disconnectReasonFallback(*reasonCode);
    } else {
        out.body = std::string(tr("multiplayer.disconnect.generic"));
    }
    return out;
}

std::string_view disconnectMessageLocKey(std::string_view message) noexcept {
    std::string_view key = message;
    if (!key.empty() && key.front() == '%') key.remove_prefix(1);
    if (key.empty() || key.find_first_of(" \n\t") != std::string_view::npos) return {};
    // Only treat dotted identifiers as keys ("disconnectionScreen.serverFull"); plain words stay text.
    if (key.find('.') == std::string_view::npos) return {};
    for (char const ch : key) {
        bool const ok = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '.'
                     || ch == '_' || ch == '-';
        if (!ok) return {};
    }
    return key;
}

} // namespace javaui
