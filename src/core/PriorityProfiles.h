#pragma once
#include "core/ResourcePacks.h"
#include <map>

namespace javaui {
struct PriorityProfile {
    std::string match; // empty = PPO global
    PackSelection packs;
    std::vector<PackInfo> original;
};
struct PriorityProfiles {
    std::string baseline;
    std::vector<PriorityProfile> pages;
    bool liveReload = false;
    size_t active = 0; // the page that applies here: a page of its own for this server or world, else 0 (common)
    bool dirty() const;
};
// icons: pack uuid (lower case) -> pack_icon.png
PriorityProfiles readProfiles(std::string const& config, std::string const& status, bool inWorld,
                              std::map<std::string, std::string> const& icons = {});
std::optional<std::string> mergeProfiles(PriorityProfiles const& profiles, std::string const& current);
}
