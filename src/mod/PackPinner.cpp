#include "mod/PackPinner.h"

#include "mod/LLCompat.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <memory>
#include <optional>
#include <thread>
#include <vector>

#include <ll/api/io/Logger.h>
#include <ll/api/memory/Hook.h>
#include <ll/api/service/TargetedBedrock.h>

#include <mc/client/game/ClientInstance.h>
#include <mc/deps/core/resource/PackIdVersion.h>
#include <mc/deps/core/resource/PackType.h>
#include <mc/deps/core/utility/NonOwnerPointer.h>
#include <mc/platform/UUID.h>
#include <mc/resources/IResourcePackRepository.h>
#include <mc/resources/Pack.h>
#include <mc/resources/PackInstance.h>
#include <mc/resources/PackSettingsFactory.h>
#include <mc/resources/ResourcePack.h>
#include <mc/resources/ResourcePackManager.h>
#include <mc/resources/ResourcePackStack.h>
#include <mc/scripting/modules/PackManifest.h>

using llcompat::raw;

namespace javaui::mod {
namespace {

std::string toLowerAscii(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool readEntryUuid(PackInstance const& pi, std::string& uuidOut) {
    try {
        ::ResourcePack const* rp = pi.mPack.get().get();
        if (!rp) return false;
        auto const& impl = rp->mImpl.get();
        if (!impl || !impl->mPack.get()) return false;
        auto const* manifest = impl->mPack.get()->mManifest.get();
        if (!manifest) return false;
        uuidOut = toLowerAscii(raw(raw(manifest->mIdentity).mId).asString());
        return true;
    } catch (...) {
        return false;
    }
}

struct PinnerGuard {
    PinnerGuard() noexcept { PackPinner::instance().enterHook(); }
    ~PinnerGuard() noexcept { PackPinner::instance().leaveHook(); }
};

LL_TYPE_INSTANCE_HOOK(
    JavaUIComposePackHook,
    ll::memory::HookPriority::Normal,
    ResourcePackManager,
    &ResourcePackManager::composeFullStack,
    int,
    ResourcePackStack&       output,
    ResourcePackStack const& globalStack,
    ResourcePackStack const& levelStack
) {
    PinnerGuard       guard;
    thread_local bool reentered = false;
    bool              outer     = !reentered;
    if (outer) reentered = true;

    int result = 0;
    try {
        result = origin(output, globalStack, levelStack);
    } catch (...) {
        if (outer) reentered = false;
        throw;
    }

    if (outer) {
        PackPinner::instance().onAfterCompose(this, &output);
        reentered = false;
    }
    return result;
}

} // namespace

PackPinner& PackPinner::instance() noexcept {
    static PackPinner sInst;
    return sInst;
}

bool PackPinner::install(ll::io::Logger* logger, std::string uiPackUuid, bool enabled) noexcept {
    {
        std::lock_guard lock(mConfigMutex);
        mLogger          = logger;
        mTargetUuidLower = toLowerAscii(std::move(uiPackUuid));
    }
    mShutdown.store(false, std::memory_order_release);
    mEnabled.store(enabled, std::memory_order_relaxed);
    if (mHookInstalled.load(std::memory_order_acquire)) return true;
    try {
        bool ok = (JavaUIComposePackHook::hook() == 0);
        mHookInstalled.store(ok, std::memory_order_release);
        return ok;
    } catch (...) {
        mHookInstalled.store(false, std::memory_order_release);
        return false;
    }
}

void PackPinner::uninstall() noexcept {
    mShutdown.store(true, std::memory_order_release);
    for (int i = 0; i < 200 && mInFlight.load(std::memory_order_acquire) > 0; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    if (mHookInstalled.exchange(false, std::memory_order_acq_rel)) {
        try {
            JavaUIComposePackHook::unhook();
        } catch (...) {
        }
    }
    std::lock_guard lock(mConfigMutex);
    mLogger = nullptr;
}

void PackPinner::setEnabled(bool enabled) noexcept {
    mEnabled.store(enabled, std::memory_order_relaxed);
}

std::string PackPinner::statusSummary() const {
    if (!mHookInstalled.load(std::memory_order_acquire)) return "hook=off";
    if (!mEnabled.load(std::memory_order_relaxed)) return "hook=bypassed";
    if (!mComposeObserved.load(std::memory_order_acquire)) return "pending";
    return mPinnedLast.load(std::memory_order_relaxed) ? "pinned=true" : "pinned=false";
}

void PackPinner::onAfterCompose(void const* mgrVoid, void* outputStackVoid) noexcept {
    try {
        if (mShutdown.load(std::memory_order_acquire)) return;
        if (!mEnabled.load(std::memory_order_relaxed) || !outputStackVoid) return;

        std::string targetUuidLower;
        {
            std::lock_guard lock(mConfigMutex);
            targetUuidLower = mTargetUuidLower;
        }
        if (targetUuidLower.empty()) return;

        auto ciRef = ll::service::getClientInstance();
        if (!ciRef) return;
        auto& client = ciRef.value();
        if (static_cast<void const*>(&client.getResourcePackManager()) != mgrVoid) return;

        mComposeObserved.store(true, std::memory_order_release);
        auto& output = *static_cast<ResourcePackStack*>(outputStackVoid);
        auto& repo   = client.getResourcePackRepository();
        auto& vec    = raw(output.mStack);

        // Already present at index 0? Nothing to do.
        if (!vec.empty()) {
            std::string topUuid;
            if (readEntryUuid(vec.front(), topUuid) && topUuid == targetUuidLower) {
                mPinnedLast.store(true, std::memory_order_relaxed);
                return;
            }
        }

        auto parsedUuid = ::mce::UUID::tryFromString(targetUuidLower);
        if (!parsedUuid.has_value()) return;

        auto            found  = repo.getResourcePacksByUUID(parsedUuid.value());
        ::ResourcePack* chosen = nullptr;
        for (auto* rp : found) {
            if (!rp) continue;
            auto const* impl = rp->mImpl.get().get();
            if (!impl || !impl->mPack.get()) continue;
            auto const* mp = impl->mPack.get()->mManifest.get();
            if (mp && mp->mPackType == ::PackType::Resources) {
                chosen = rp;
                break;
            }
        }
        if (!chosen && !found.empty()) chosen = found.front();
        if (!chosen) {
            mPinnedLast.store(false, std::memory_order_relaxed);
            return;
        }
        auto const* chosenImpl = chosen->mImpl.get().get();
        if (!chosenImpl || !chosenImpl->mPack.get()) return;
        auto const* manifest = chosenImpl->mPack.get()->mManifest.get();
        if (!manifest) return;

        auto targetSp = repo.getResourcePackForPackId(raw(manifest->mIdentity));
        if (!targetSp) return;

        struct KeptEntry {
            std::shared_ptr<::ResourcePack> pack;
            int                             subpackIndex = -1;
            ::PackSettings*                 settings     = nullptr;
            ::PackStats                     stats{};
            uchar                           revision     = 0;
        };
        std::vector<KeptEntry> kept;
        kept.reserve(vec.size());
        for (PackInstance const& pi : vec) {
            std::string uuid;
            if (readEntryUuid(pi, uuid) && uuid == targetUuidLower) continue;
            KeptEntry k;
            k.pack         = pi.mPack.get();
            k.subpackIndex = pi.mSubpackIndex;
            k.settings     = pi.mPackSettings;
            k.stats        = raw(pi.mStats);
            k.revision     = pi.mRevision;
            kept.push_back(std::move(k));
        }

        // Exception-safe rebuild via pointer swap (avoids PackReport copy/move).
        std::vector<::PackInstance> backup;
        backup.swap(vec);

        bool rebuiltOk = false;
        try {
            ::Bedrock::NonOwnerPointer<::IResourcePackRepository const>    nnp(repo);
            ::Bedrock::NotNullNonOwnerPtr<::IResourcePackRepository const> nn(nnp);

            ::PackSettings* targetSettings = repo.getPackSettingsFactory().getPackSettings(*manifest, std::nullopt);
            output.add(::PackInstance(targetSp, -1, false, targetSettings), nn, false);

            for (auto& k : kept) {
                if (!k.pack) continue;
                size_t const prevSize = vec.size();
                output.add(::PackInstance(k.pack, k.subpackIndex, false, k.settings), nn, false);
                if (vec.size() > prevSize && vec.back().mPack.get() == k.pack) {
                    raw(vec.back().mStats) = k.stats;
                    vec.back().mRevision    = k.revision;
                }
            }
            rebuiltOk = (vec.size() >= kept.size() + 1);
        } catch (...) {
            rebuiltOk = false;
        }

        if (!rebuiltOk) {
            vec.swap(backup);
            mPinnedLast.store(false, std::memory_order_relaxed);
            return;
        }
        mPinnedLast.store(true, std::memory_order_relaxed);
    } catch (...) {
    }
}

} // namespace javaui::mod
