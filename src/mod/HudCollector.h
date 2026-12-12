#pragma once

#include "core/HudModel.h"
#include "core/TabListModel.h"

#include <string>

class ClientInstance;

namespace javaui::mod {

class HudCollector {
public:
    HudSnapshot     collectHud(ClientInstance& client, double nowSec) noexcept;
    TabListSnapshot collectTabList(ClientInstance& client, std::string const& serverOrWorldName) noexcept;

private:
    int         mLastSelectedSlot = -1;
    std::string mLastHeldItemName;
    double      mHeldItemChangedSec = -10.0;
};

} // namespace javaui::mod
