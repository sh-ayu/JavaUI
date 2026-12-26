#pragma once

#include "JoinInfo.hpp"

#include <jni.h>

namespace javaui::android {

struct JoinProbe {
    std::optional<ServerPingResult> status; // empty: no NetherNet server answered
    std::uint16_t                   port = 0; // to join on
};

// Asks the server whether and where it takes NetherNet players. Blocks for up to about 8 seconds; any thread.
JoinProbe probeServer(JavaVM* vm, std::string const& host, std::uint16_t port);

} // namespace javaui::android
