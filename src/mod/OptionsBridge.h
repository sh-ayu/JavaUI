#pragma once

#include "core/SettingsModel.h"

#include <vector>

class ClientInstance;

namespace javaui::mod {

// Synchronizes JavaUI's Options screen items with Bedrock's IOptionRegistry.
class OptionsBridge {
public:
    static void readFromClient(ClientInstance& client, std::vector<GameSettingItem>& items) noexcept;
    static bool applyToClient(ClientInstance& client, GameSettingItem const& item) noexcept;
};

} // namespace javaui::mod
