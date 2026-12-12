#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace javaui {

// Where the connection ended, mirroring which Java screen raised DisconnectedScreen:
// ConnectScreen / ClientHandshakePacketListenerImpl ("Failed to connect to the server") or
// ClientPacketListener after the world was joined ("Connection Lost").
enum class DisconnectStage {
    Connecting,
    InGame,
};

struct DisconnectText {
    std::string title;
    std::string body;
};

// Java DisconnectedScreen title for the stage (connect.failed / disconnect.lost).
std::string_view javaDisconnectTitle(DisconnectStage stage) noexcept;

// Java-worded reason for a Bedrock Connection::DisconnectFailReason code when the server sent no message.
// Unmapped codes fall back to Java's generic "Disconnected" wording.
std::string disconnectReasonFallback(int reasonCode);

// Title + reason for the Java disconnect screen. `message` is the server's (already localized) text;
// an empty message uses the reason code, and no packet at all uses "Disconnected".
DisconnectText buildDisconnectText(DisconnectStage stage, std::optional<int> reasonCode, std::string_view message);

// Bedrock loc keys sent as disconnect messages ("%disconnectionScreen.x" or "disconnectionScreen.x").
// Returns the bare key to look up, or empty when the message is plain text.
std::string_view disconnectMessageLocKey(std::string_view message) noexcept;

} // namespace javaui
