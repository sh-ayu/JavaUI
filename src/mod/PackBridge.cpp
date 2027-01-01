#include "mod/PackBridge.h"
#include "mod/PriorityHost.h"
#include <chrono>

#include "mod/LLCompat.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <memory>
#include <sstream>
#include <system_error>
#include <set>
#include <unordered_map>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <ll/api/io/Logger.h>

#include <mc/client/game/ClientInstance.h>
#include <mc/deps/core/resource/PackIdVersion.h>
#include <mc/deps/core/resource/PackOrigin.h>
#include <mc/deps/core/resource/PackType.h>
#include <mc/deps/core/resource/ResourceLocation.h>
#include <mc/deps/core/resource/ResourcePackStackType.h>
#include <mc/deps/core/utility/NonOwnerPointer.h>
#include <mc/platform/UUID.h>
#include <mc/resources/IResourcePackRepository.h>
#include <mc/resources/Pack.h>
#include <mc/resources/PackInstance.h>
#include <mc/resources/ResourcePack.h>
#include <mc/resources/ResourcePackManager.h>
#include <mc/resources/ResourcePackStack.h>
#include <mc/scripting/modules/PackManifest.h>
#include <mc/world/level/PackInstanceId.h>

using llcompat::raw;

// API notes (LeviLamina 26.60.10 headers):
//  * IResourcePackRepository::getPacksByType / getVanillaPack / getResourcePacksPath are pure virtuals.
//  * ResourcePackStack::deserialize(string_view, NotNullNonOwnerPtr<repo const>, optional<string>) is MCAPI: the
//    parser Bedrock itself uses for global_resource_packs.json.
//  * ResourcePackManager::setStack(unique_ptr<ResourcePackStack>, ResourcePackStackType) is MCAPI.
//    ResourcePackStack::serialize and ResourcePackPaths::getGlobalResourcePacksPath are MCNAPI (not linkable),
//    so the file is written by JavaUI in Bedrock's format (core/ResourcePacks) at the path found on disk.

namespace javaui::mod::PackBridge {
namespace {

std::string toLower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::filesystem::path fromUtf8(std::string const& s) {
    return std::filesystem::path(std::u8string(reinterpret_cast<char8_t const*>(s.data()), s.size()));
}

std::string toUtf8(std::filesystem::path const& p) {
    auto const u8 = p.u8string();
    return std::string(reinterpret_cast<char const*>(u8.data()), u8.size());
}

// pack_icon.png on disk: the pack's icon path when it is a readable file, else <pack folder>/pack_icon.png.
std::string iconPathFor(::ResourcePack::Impl const& impl, ::PackManifest const& manifest) {
    std::error_code ec;
    // Packs of mods are located relative to the instance folder ("./mods/...").
    auto const file = [&ec](std::filesystem::path const& p) -> std::string {
        auto const full = std::filesystem::absolute(p, ec);
        return !ec && std::filesystem::is_regular_file(full, ec) ? toUtf8(full.lexically_normal()) : std::string{};
    };
    std::string const& iconPath = raw(impl.mIconPath).value;
    if (!iconPath.empty()) {
        if (auto found = file(fromUtf8(iconPath)); !found.empty()) return found;
    }
    std::string const& loc = raw(raw(manifest.mLocation).mPath).value;
    if (!loc.empty()) {
        if (auto found = file(fromUtf8(loc) / "pack_icon.png"); !found.empty()) return found;
    }
    return {};
}

struct Described {
    PackInfo info;
    bool     listable = false; // shown in "Available" (user / development / marketplace packs)
    int      origin   = 0;     // PackOrigin
};

std::optional<Described> describe(::ResourcePack const* rp, ::PackType type = ::PackType::Resources) {
    if (!rp) return std::nullopt;
    auto const* impl = rp->mImpl.get().get();
    if (!impl || impl->mHidden) return std::nullopt;
    auto const* pack = impl->mPack.get().get();
    if (!pack) return std::nullopt;
    auto const* manifest = pack->mManifest.get();
    if (!manifest || manifest->mPackType != type || manifest->mIsHidden) return std::nullopt;

    Described d;
    d.info.uuid        = toLower(raw(raw(manifest->mIdentity).mId).asString());
    auto const& ver    = raw(raw(manifest->mIdentity).mVersion);
    d.info.version     = {static_cast<int>(ver.mMajor), static_cast<int>(ver.mMinor), static_cast<int>(ver.mPatch)};
    d.info.name        = raw(manifest->mName);
    d.info.description = raw(manifest->mDescription);
    d.info.iconPath    = iconPathFor(*impl, *manifest);
    d.origin = static_cast<int>(manifest->mPackOrigin);
    switch (manifest->mPackOrigin) {
    case ::PackOrigin::User:
    case ::PackOrigin::Dev:
    case ::PackOrigin::PremiumCache: d.listable = true; break;
    default: d.listable = false; break;
    }
    return d;
}

std::string readFile(std::filesystem::path const& p) {
    std::ifstream in(p, std::ios::binary);
    if (!in) return {};
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

bool writeFileAtomic(std::filesystem::path const& p, std::string const& text) {
    std::error_code ec;
    std::filesystem::create_directories(p.parent_path(), ec);
    auto const tmp = p.parent_path() / (p.filename().wstring() + L".javaui-tmp");
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out << text;
        out.close(); // a full disk may only show here
        if (!out) {
            std::filesystem::remove(tmp, ec);
            return false;
        }
    }
    std::filesystem::rename(tmp, p, ec);
    if (ec) {
        std::filesystem::remove(tmp, ec);
        return false;
    }
    return true;
}

} // namespace

std::optional<PackSelection>
collect(ClientInstance& client, std::filesystem::path const& globalPacksJson, std::string_view excludeUuid, ll::io::Logger& log) {
    try {
        auto& repo = client.getResourcePackRepository();

        std::vector<PackInfo>                     listable;
        std::unordered_map<std::string, PackInfo> all; // first entry per uuid
        int                                       originCounts[16]{};
        for (auto* rp : repo.getPacksByType(::PackType::Resources)) {
            auto d = describe(rp);
            if (!d || d->info.uuid == excludeUuid) continue;
            if (all.contains(d->info.uuid)) continue;
            if (d->origin >= 0 && d->origin < 16) ++originCounts[d->origin];
            all.emplace(d->info.uuid, d->info);
            if (d->listable) listable.push_back(d->info);
        }

        PackSelection out;
        // Active global packs, in the file's order (top = highest priority). A pack the repository no longer has
        // is dropped, as Java's PackRepository drops unknown ids.
        std::vector<GlobalPackRef> const refs = parseGlobalPacksJson(readFile(globalPacksJson));
        for (auto const& ref : refs) {
            auto it = all.find(ref.uuid);
            if (it == all.end()) {
                log.info("JavaUI: global pack {} is not loaded; it is not listed", ref.uuid);
                continue;
            }
            if (std::any_of(out.selected.begin(), out.selected.end(), [&](PackInfo const& p) { return p.uuid == ref.uuid; })) {
                continue;
            }
            PackInfo p = it->second;
            p.subpack  = ref.subpack;
            out.selected.push_back(std::move(p));
        }
        for (auto& p : listable) {
            bool const active = std::any_of(out.selected.begin(), out.selected.end(), [&](PackInfo const& s) { return s.uuid == p.uuid; });
            if (!active) out.available.push_back(std::move(p));
        }
        // Java lists available packs by id; Bedrock ids are UUIDs, so sort by the shown name instead.
        std::stable_sort(out.available.begin(), out.available.end(), [](PackInfo const& a, PackInfo const& b) {
            return toLower(packDisplayText(a.name, a.uuid)) < toLower(packDisplayText(b.name, b.uuid));
        });

        PackInfo def;
        def.fixed = true;
        if (auto vanilla = repo.getVanillaPack()) {
            if (auto d = describe(vanilla.get())) def.iconPath = d->info.iconPath;
        }
        out.selected.push_back(std::move(def));

        std::size_t withIcon = 0;
        for (auto const& p : out.available) withIcon += p.iconPath.empty() ? 0 : 1;
        for (auto const& p : out.selected) withIcon += p.iconPath.empty() ? 0 : 1;
        log.info(
            "JavaUI: resource packs listed: available={} selected={} icons={} (origins user={} dev={} premium={} package={} other={})",
            out.available.size(),
            out.selected.size() - 1,
            withIcon,
            originCounts[static_cast<int>(::PackOrigin::User)],
            originCounts[static_cast<int>(::PackOrigin::Dev)],
            originCounts[static_cast<int>(::PackOrigin::PremiumCache)],
            originCounts[static_cast<int>(::PackOrigin::Package)],
            static_cast<int>(all.size()) - originCounts[static_cast<int>(::PackOrigin::User)]
                - originCounts[static_cast<int>(::PackOrigin::Dev)] - originCounts[static_cast<int>(::PackOrigin::PremiumCache)]
                - originCounts[static_cast<int>(::PackOrigin::Package)]
        );
        return out;
    } catch (std::exception const& e) {
        log.warn("JavaUI: listing resource packs failed: {}", e.what());
    } catch (...) {
        log.warn("JavaUI: listing resource packs failed");
    }
    return std::nullopt;
}

static bool installGlobalStack(ClientInstance& client, std::string const& json, bool inWorld, ll::io::Logger& log) {
    auto const requested = parseGlobalPacksJson(json).size();
    auto& repo = client.getResourcePackRepository();
    ::Bedrock::NonOwnerPointer<::IResourcePackRepository const>      nnp(repo);
    ::Bedrock::NotNullNonOwnerPtr<::IResourcePackRepository const> nn(nnp);
    std::unique_ptr<::ResourcePackStack> stack = ::ResourcePackStack::deserialize(json, nn, std::nullopt);
    if (!stack) {
        log.warn("JavaUI: ResourcePackStack::deserialize returned no stack; the change applies on the next start");
        return false;
    }
    std::size_t const entries = raw(stack->mStack).size();
    if (entries != requested) {
        log.warn("JavaUI: global pack stack incomplete ({}/{}), keeping current stack", entries, requested);
        return false;
    }
    bool const        ok      = client.getResourcePackManager().setStack(std::move(stack), ::ResourcePackStackType::Global);
    log.info(
        "JavaUI: global resource packs set: requested={} stackEntries={} setStack={} inWorld={}",
        requested,
        entries,
        ok,
        inWorld
    );
    return ok;
}

void recomposeAtTitle(ClientInstance& client, ll::io::Logger& log) noexcept {
    try {
        auto const start = std::chrono::steady_clock::now();
        priority::refreshAtTitle();
        client.getResourcePackManager()._composeFullStack();
        log.info(
            "JavaUI: resource packs recomposed at the title in {}ms",
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count()
        );
    } catch (...) {
        log.warn("JavaUI: recomposing the resource packs at the title failed");
    }
}

void applySavedAtTitle(ClientInstance& client, std::filesystem::path const& path, ll::io::Logger& log) noexcept {
    try {
        auto const json = readFile(path);
        if (json.empty() || !installGlobalStack(client, json, false, log)) {
            log.warn("JavaUI: deferred global resource pack update failed");
        }
    } catch (...) {
        log.warn("JavaUI: exception updating global resource packs at title");
    }
}

bool apply(
    ClientInstance&              client,
    std::vector<PackInfo> const& topFirst,
    std::filesystem::path const& globalPacksJson,
    std::filesystem::path const& savedCopy,
    ll::io::Logger&              log,
    bool*                        deferred
) {
    try {
        bool const inWorld = client.getLocalPlayer() != nullptr;
        std::string const json = globalPacksToJson(topFirst);

        // Keep the previous file once per change, so a bad write can be undone by hand.
        std::error_code ec;
        if (std::filesystem::is_regular_file(globalPacksJson, ec)) {
            auto const bak = globalPacksJson.parent_path() / (globalPacksJson.filename().wstring() + L".javaui-bak");
            std::filesystem::copy_file(globalPacksJson, bak, std::filesystem::copy_options::overwrite_existing, ec);
        }
        if (!writeFileAtomic(globalPacksJson, json)) {
            log.warn("JavaUI: writing {} failed", toUtf8(globalPacksJson));
            return false;
        }
        if (!savedCopy.empty() && !writeFileAtomic(savedCopy, json)) {
            log.warn("JavaUI: writing {} failed", toUtf8(savedCopy));
        }

        if (deferred) *deferred = inWorld;
        bool const ok = installGlobalStack(client, json, inWorld, log);
        if (ok && inWorld) {
            // Bedrock refuses to recompose in game; the new global stack is used when the world is left. With
            // PackPriorityOverride installed, ask it to recompose and reload now (its own safety gates apply).
            if (auto fn = ppoRestackFunction()) {
                bool const accepted = fn();
                if (accepted && deferred) *deferred = false;
                log.info("JavaUI: PackPriorityOverride ppo_request_full_restack -> {}", accepted);
            } else {
                log.info("JavaUI: PackPriorityOverride not available; the packs apply after leaving the world");
            }
        }
        return ok;
    } catch (std::exception const& e) {
        log.warn("JavaUI: applying resource packs failed: {}", e.what());
    } catch (...) {
        log.warn("JavaUI: applying resource packs failed");
    }
    return false;
}

RestoreResult restoreDropped(
    ClientInstance&              client,
    std::filesystem::path const& globalPacksJson,
    std::filesystem::path const& savedCopy,
    bool                         lastTry,
    ll::io::Logger&              log
) {
    try {
        std::error_code ec;
        if (!std::filesystem::is_regular_file(savedCopy, ec)) return RestoreResult::NotNeeded;
        std::vector<GlobalPackRef> const saved   = parseGlobalPacksJson(readFile(savedCopy));
        std::vector<GlobalPackRef> const current = parseGlobalPacksJson(readFile(globalPacksJson));
        // Only a startup drop is undone: `current` must be `saved` minus some packs (checked with all as known).
        std::set<std::string> everything;
        for (auto const& r : saved) everything.insert(r.uuid);
        if (!restoreDroppedGlobalPacks(saved, current, everything)) return RestoreResult::NotNeeded;

        std::set<std::string> known;
        for (auto* rp : client.getResourcePackRepository().getPacksByType(::PackType::Resources)) {
            if (auto d = describe(rp)) known.insert(d->info.uuid);
        }
        std::size_t unknown = 0;
        for (auto const& r : saved) {
            bool const inCurrent =
                std::any_of(current.begin(), current.end(), [&](GlobalPackRef const& c) { return c.uuid == r.uuid; });
            if (!inCurrent && !known.contains(r.uuid)) ++unknown;
        }
        if (unknown > 0 && !lastTry) return RestoreResult::Waiting;

        auto const back = restoreDroppedGlobalPacks(saved, current, known);
        if (!back) {
            log.info("JavaUI: global packs dropped at startup are not registered; not restored ({} missing)", unknown);
            return RestoreResult::NotNeeded;
        }
        std::vector<PackInfo> packs;
        for (auto const& r : *back) {
            PackInfo p;
            p.uuid    = r.uuid;
            p.version = r.version;
            p.subpack = r.subpack;
            packs.push_back(std::move(p));
        }
        log.info(
            "JavaUI: restoring global packs dropped at startup: file={} saved={} restoring={} stillMissing={}",
            current.size(),
            saved.size(),
            packs.size(),
            unknown
        );
        // The record keeps the full list, so a pack that is only late this time is restored next time too.
        return apply(client, packs, globalPacksJson, {}, log) ? RestoreResult::Restored : RestoreResult::Failed;
    } catch (std::exception const& e) {
        log.warn("JavaUI: restoring global packs failed: {}", e.what());
    } catch (...) {
        log.warn("JavaUI: restoring global packs failed");
    }
    return RestoreResult::Failed;
}

void syncSavedCopy(std::filesystem::path const& globalPacksJson, std::filesystem::path const& savedCopy) {
    try {
        std::error_code ec;
        if (!std::filesystem::is_regular_file(savedCopy, ec) || !std::filesystem::is_regular_file(globalPacksJson, ec)) {
            return;
        }
        std::string const current = readFile(globalPacksJson);
        if (parseGlobalPacksJson(current) == parseGlobalPacksJson(readFile(savedCopy))) return;
        writeFileAtomic(savedCopy, current);
    } catch (...) {
    }
}

extern "C" bool ppo_request_full_restack() noexcept;
PpoRestackFn ppoRestackFunction() noexcept {
    if (priority::embedded()) return &ppo_request_full_restack;
    // Looked up each time (cheap) so a missing or older PackPriorityOverride simply yields nullptr.
    HMODULE const mod = GetModuleHandleW(L"PackPriorityOverride.dll");
    if (!mod) return nullptr;
    return reinterpret_cast<PpoRestackFn>(GetProcAddress(mod, "ppo_request_full_restack"));
}

std::optional<PackSelection> collectBehavior(ClientInstance& client, ll::io::Logger& log) {
    try {
        auto&                 repo = client.getResourcePackRepository();
        std::set<std::string> seen;
        PackSelection         out;
        for (auto* rp : repo.getPacksByType(::PackType::Behavior)) {
            auto d = describe(rp, ::PackType::Behavior);
            if (!d || !d->listable || !seen.insert(d->info.uuid).second) continue;
            out.available.push_back(std::move(d->info));
        }
        std::stable_sort(out.available.begin(), out.available.end(), [](PackInfo const& a, PackInfo const& b) {
            return toLower(packDisplayText(a.name, a.uuid)) < toLower(packDisplayText(b.name, b.uuid));
        });
        PackInfo def;
        def.fixed = true;
        if (auto vanilla = repo.getVanillaPack()) {
            if (auto d = describe(vanilla.get())) def.iconPath = d->info.iconPath;
        }
        out.selected.push_back(std::move(def));
        log.info("JavaUI: behavior packs listed: {}", out.available.size());
        return out;
    } catch (std::exception const& e) {
        log.warn("JavaUI: listing behavior packs failed: {}", e.what());
    } catch (...) {
        log.warn("JavaUI: listing behavior packs failed");
    }
    return std::nullopt;
}

int addNewWorldPacks(
    ClientInstance&                client,
    std::vector<PackInfo> const&   topFirst,
    std::vector<::PackInstanceId>& behaviorPacks,
    std::vector<::PackInstanceId>& resourcePacks,
    ll::io::Logger&                log
) {
    int added = 0;
    try {
        auto& repo = client.getResourcePackRepository();
        // First pack per uuid, as the screen listed them.
        auto findManifest = [&](::PackType type, std::string const& uuid) -> ::PackManifest const* {
            for (auto* rp : repo.getPacksByType(type)) {
                auto d = describe(rp, type);
                if (!d || d->info.uuid != uuid) continue;
                return rp->mImpl.get().get()->mPack.get().get()->mManifest.get();
            }
            return nullptr;
        };
        std::set<std::string> rpUuids;
        for (auto const& id : resourcePacks) rpUuids.insert(toLower(raw(raw(id.mPackId).mId).asString()));
        for (auto const& p : topFirst) {
            ::PackManifest const* manifest = findManifest(::PackType::Behavior, p.uuid);
            if (!manifest) {
                log.warn("JavaUI: behavior pack {} is no longer loaded; not added to the new world", p.uuid);
                continue;
            }
            behaviorPacks.emplace_back(raw(manifest->mIdentity), std::string());
            ++added;
            // Bedrock's own create screen also adds the resource packs a behavior pack depends on.
            for (auto const& dep : raw(manifest->mPackDependencies)) {
                if (dep.mPackType != ::PackType::Resources) continue;
                std::string const depUuid = toLower(raw(dep.mId).asString());
                if (rpUuids.contains(depUuid)) continue;
                if (::PackManifest const* rm = findManifest(::PackType::Resources, depUuid)) {
                    resourcePacks.emplace_back(raw(rm->mIdentity), std::string());
                    rpUuids.insert(depUuid);
                    log.info("JavaUI: resource pack {} added for behavior pack {} (dependency)", depUuid, p.uuid);
                } else {
                    log.warn("JavaUI: behavior pack {} depends on resource pack {}, which is not loaded", p.uuid, depUuid);
                }
            }
        }
    } catch (std::exception const& e) {
        log.warn("JavaUI: adding behavior packs to the new world failed: {}", e.what());
    } catch (...) {
        log.warn("JavaUI: adding behavior packs to the new world failed");
    }
    return added;
}

std::filesystem::path behaviorPackFolder(ClientInstance& client) {
    try {
        std::string const p = client.getResourcePackRepository().getBehaviorPacksPath().value;
        if (!p.empty()) return fromUtf8(p);
    } catch (...) {
    }
    return {};
}

std::filesystem::path packFolder(ClientInstance& client) {
    try {
        std::string const p = client.getResourcePackRepository().getResourcePacksPath().value;
        if (!p.empty()) return fromUtf8(p);
    } catch (...) {
    }
    return {};
}

} // namespace javaui::mod::PackBridge
