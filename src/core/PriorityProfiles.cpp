#include "core/PriorityProfiles.h"
#include "core/Config.h"
#include "core/UiPanel.h"
#include <nlohmann/json.hpp>
#include <algorithm>

namespace javaui {
using Json = nlohmann::ordered_json;
bool PriorityProfiles::dirty() const {
    for (auto const& p : pages) if (p.original != p.packs.activePacks()) return true;
    return false;
}

PriorityProfiles readProfiles(std::string const& config, std::string const& status, bool inWorld,
                              std::map<std::string, std::string> const& icons) {
    auto disk = ppo::parseConfig(config);
    auto state = Json::parse(status, nullptr, false);
    if (disk.parseFailed || !state.is_object() || !state.value("hookInstalled", false)
        || !state.contains("stagedPacks") || !state["stagedPacks"].is_array()) return {};
    std::vector<ppo::StagedPack> staged;
    for (auto const& row : state["stagedPacks"]) {
        ppo::StagedPack pack;
        pack.source = row.at("source").get<std::string>();
        pack.uuid = row.at("uuid").get<std::string>();
        pack.name = row.value("name", pack.source);
        staged.push_back(std::move(pack));
    }
    PriorityProfiles result{config};
    result.liveReload = disk.config.enabled && !disk.config.safeMode && disk.config.hotReload.enabled
        && disk.config.hotReload.allowExternalRestack && disk.config.hotReload.diagComposeTrace;
    auto add = [&](std::string const& match, ppo::EditTarget target) {
        PriorityProfile page{match};
        for (auto const& row : ppo::ui::buildPanelRows(disk.config, staged, target)) {
            if (!row.canToggle()) continue;
            PackInfo entry;
            entry.uuid = row.listed ? row.listKey : row.source;
            entry.name = row.name.empty() ? row.source : row.name;
            entry.description = row.source;
            for (auto const& pack : staged) {
                if (pack.source != row.source) continue;
                if (auto icon = icons.find(pack.uuid); icon != icons.end()) entry.iconPath = icon->second;
            }
            (row.enabled ? page.packs.selected : page.packs.available).push_back(std::move(entry));
        }
        page.original = page.packs.activePacks();
        result.pages.push_back(std::move(page));
    };
    add("", {});
    auto current = state.value("currentServer", "");
    if (state.value("localWorld", false) && current.ends_with(" [local]")) current.resize(current.size() - 8);
    // PPO matches the server name and the world name; currentServer holds only one of them, so its own answer comes
    // first. Before it has read a new profile, the name decides.
    std::string const applied = state.value("activeProfile", "default");
    bool const known = std::any_of(disk.config.servers.begin(), disk.config.servers.end(), [&](auto const& s) {
        return !s.match.empty() && s.match == applied;
    });
    bool matched = false;
    for (auto const& server : disk.config.servers) {
        if (server.match.empty()) continue;
        bool const here = !matched && (known ? server.match == applied : ppo::serverPatternMatches(server.match, current)); // the first match counts
        if (here) matched = true;
        if (here && inWorld && server.enabled && server.packs) result.active = result.pages.size();
        if (server.enabled) add(server.match, server.packs ? ppo::EditTarget{true, server.match} : ppo::EditTarget{});
    }
    if (inWorld && !matched && !current.empty() && current.front() != '(' && current.find('*') == std::string::npos)
        add(current, {});
    return result;
}

std::optional<std::string> mergeProfiles(PriorityProfiles const& profiles, std::string const& current) {
    if (current != profiles.baseline) return std::nullopt;
    std::string text = current;
    for (auto const& page : profiles.pages) {
        auto selected = page.packs.activePacks();
        if (selected == page.original) continue;
        ppo::EditTarget target{!page.match.empty(), page.match};
        if (target.perServer) {
            Json doc = Json::parse(text);
            auto& servers = doc["servers"];
            if (servers.is_null()) servers = Json::array();
            if (!servers.is_array()) return std::nullopt;
            auto it = std::find_if(servers.begin(), servers.end(), [&](auto const& s) {
                return s.value("match", "") == page.match;
            });
            if (it == servers.end()) {
                servers.push_back({{"match", page.match}, {"enabled", true}});
                it = servers.end() - 1;
            }
            if ((*it)["packs"].is_null()) {
                (*it)["packs"] = Json::array();
                for (auto const& p : page.original) (*it)["packs"].push_back(p.uuid);
            }
            text = doc.dump(2);
        }
        auto apply = [&](ppo::JsonEditResult edit) {
            if (!edit.error.empty()) return false;
            text = std::move(edit.text);
            return true;
        };
        for (auto const& p : page.original)
            if (std::find(selected.begin(), selected.end(), p) == selected.end()
                && !apply(ppo::editConfigJsonToggle(text, target, p.uuid, false, false))) return std::nullopt;
        for (auto it = selected.rbegin(); it != selected.rend(); ++it) {
            if (!apply(ppo::editConfigJsonToggle(text, target, it->uuid, true, true))) return std::nullopt;
            auto cfg = ppo::parseConfig(text);
            if (cfg.parseFailed) return std::nullopt;
            if (ppo::configMovePack(cfg.config, target, it->uuid, ppo::PackMove::Top)
                && !apply(ppo::editConfigJsonMove(text, target, it->uuid, ppo::PackMove::Top))) return std::nullopt;
        }
    }
    if (ppo::parseConfig(text).parseFailed) return std::nullopt;
    return text;
}
}
