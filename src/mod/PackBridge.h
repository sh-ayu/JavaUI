#pragma once

#include "core/ResourcePacks.h"

#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

class ClientInstance;
struct PackInstanceId;

namespace ll::io {
class Logger;
}

namespace javaui::mod {

// Bedrock side of the Java-style resource pack screen: Bedrock's global resource pack stack, read from
// <com.mojang>/minecraftpe/global_resource_packs.json and applied through
// ResourcePackManager::setStack(ResourcePackStackType::Global). Client thread only.
namespace PackBridge {

// The resource packs the repository knows (user, development and marketplace packs), split into the active
// global packs (in global_resource_packs.json order, top first, then Java's fixed Default at the bottom) and
// the rest. `excludeUuid` (lower-case) is left out of both (JavaUI's own companion pack, pinned separately).
std::optional<PackSelection>
collect(ClientInstance& client, std::filesystem::path const& globalPacksJson, std::string_view excludeUuid, ll::io::Logger& log);

// Writes the new list (top first) to global_resource_packs.json and hands the same JSON to
// ResourcePackStack::deserialize -> ResourcePackManager::setStack(Global), Bedrock's own startup path for that
// file. In a world Bedrock does not recompose the stack (it is used once the world is left); when
// PackPriorityOverride exports ppo_request_full_restack, it is asked to recompose and reload right away.
// `savedCopy` (when not empty) receives the same JSON: JavaUI's own record of the list, used by restoreDropped.
bool apply(
    ClientInstance&              client,
    std::vector<PackInfo> const& topFirst,
    std::filesystem::path const& globalPacksJson,
    std::filesystem::path const& savedCopy,
    ll::io::Logger&              log,
    bool*                        deferred = nullptr
);

// Re-read the current selection once after leaving, without rewriting the file or its backup.
void applySavedAtTitle(ClientInstance& client, std::filesystem::path const& path, ll::io::Logger& log) noexcept;

// Bedrock reads global_resource_packs.json before mods are enabled, so packs under mods/*/resource_packs (for
// example PackPriorityOverride's) are unknown then: it drops them and saves the shorter list. Once the packs are
// registered, this puts back what `savedCopy` (the list JavaUI last applied) had (core restoreDroppedGlobalPacks).
// Waiting: a dropped pack is not registered yet (call again later; `lastTry` restores what is known).
enum class RestoreResult { NotNeeded, Restored, Waiting, Failed };
RestoreResult restoreDropped(
    ClientInstance&              client,
    std::filesystem::path const& globalPacksJson,
    std::filesystem::path const& savedCopy,
    bool                         lastTry,
    ll::io::Logger&              log
);

// At shutdown: when global_resource_packs.json no longer matches JavaUI's record (changed elsewhere this session,
// for example in Bedrock's own settings), the record follows the file so the next start does not undo that change.
void syncSavedCopy(std::filesystem::path const& globalPacksJson, std::filesystem::path const& savedCopy);

// PackPriorityOverride's optional export: `extern "C" bool ppo_request_full_restack()` (client thread; true when it
// accepted the request). Found at run time with GetProcAddress, so JavaUI has no link dependency on it.
using PpoRestackFn = bool (*)();
PpoRestackFn ppoRestackFunction() noexcept;

// Title screen only: composes the active packs again and lets Bedrock reload its resources (setStack alone does not).
void recomposeAtTitle(ClientInstance& client, ll::io::Logger& log) noexcept;

// The behavior packs for the Data Packs screen of Create New World: every user / development / marketplace
// behavior pack as available, and the fixed Default (Bedrock's vanilla data) as the only selected entry.
std::optional<PackSelection> collectBehavior(ClientInstance& client, ll::io::Logger& log);

// For a new world: appends the chosen behavior packs (top first, as world_behavior_packs.json lists them) to
// `behaviorPacks` (LevelSettings::mNewWorldBehaviorPackIdentities), and the resource packs they depend on to
// `resourcePacks`, as Bedrock's own create screen does. Returns how many behavior packs were added.
int addNewWorldPacks(
    ClientInstance&                client,
    std::vector<PackInfo> const&   topFirst,
    std::vector<::PackInstanceId>& behaviorPacks,
    std::vector<::PackInstanceId>& resourcePacks,
    ll::io::Logger&                log
);

// IResourcePackRepository::getBehaviorPacksPath(): Bedrock's behavior_packs folder ("" when unavailable).
std::filesystem::path behaviorPackFolder(ClientInstance& client);

// IResourcePackRepository::getResourcePacksPath(): Bedrock's resource_packs folder ("" when unavailable).
std::filesystem::path packFolder(ClientInstance& client);

} // namespace PackBridge
} // namespace javaui::mod
