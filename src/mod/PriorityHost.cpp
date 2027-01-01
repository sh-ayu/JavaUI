#include "mod/PriorityHost.h"
#include "mod/PackPriorityMod.h"
#include "core/PackImporter.h"
#include <Windows.h>
#include <fstream>
#include <atomic>
namespace javaui::mod::priority {
namespace {
std::filesystem::path folder;
bool loaded = false;
ll::mod::NativeMod* self = nullptr;
std::atomic<bool> running{false};
bool standalone() { return GetModuleHandleW(L"PackPriorityOverride.dll") != nullptr; }
}
std::filesystem::path const& root() { return folder; }
bool embedded() { return running; }
bool active() { return running || standalone(); }
static std::string contents(std::filesystem::path const& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}
PriorityProfiles read(bool inWorld, std::map<std::string, std::string> const& icons) noexcept {
    try {
        if (active()) return readProfiles(contents(folder / "config/config.json"), contents(folder / "data/status.json"), inWorld, icons);
    } catch (...) {}
    return {};
}
bool save(PriorityProfiles const& profiles) noexcept {
    try {
        if (!active() || profiles.baseline.empty()) return false;
        auto path = folder / "config/config.json";
        auto merged = mergeProfiles(profiles, contents(path));
        if (!merged) return false;
        auto tmp = path;
        tmp += ".javaui." + std::to_string(GetCurrentProcessId());
        std::ofstream file(tmp, std::ios::binary | std::ios::trunc);
        file << *merged;
        file.close();
        if (!file || contents(path) != profiles.baseline || !MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            std::filesystem::remove(tmp);
            return false;
        }
        return true;
    } catch (...) { return false; }
}
bool load(ll::mod::NativeMod& mod, bool requested) {
    self = &mod;
    folder = mod.getModDir().parent_path() / "PackPriorityOverride";
    std::error_code ec;
    // LL may load the standalone DLL later in the same load pass.
    if (!requested || standalone() || std::filesystem::exists(folder / "manifest.json", ec) || ec) {
        // The staged copies of an earlier run lie in our own resource_packs, where LeviLamina would activate them all.
        // Only folders listed in PPO's state file are removed; the packs in PackPriorityOverride/packs stay.
        auto const staged = mod.getModDir() / "resource_packs";
        if (std::filesystem::exists(staged / ppo::kManagedFileName, ec)) {
            ppo::ImportOptions cleanup;
            cleanup.srcDir   = folder / "packs";
            cleanup.stageDir = staged;
            cleanup.enabled  = false;
            for (auto const& w : ppo::importPacks(cleanup).warnings) mod.getLogger().warn("PPO: {}", w);
        }
        return true;
    }
    auto& p = ppo::PackPriorityMod::getInstance();
    p.setSelf(&mod);
    p.setSelfWeak(ll::mod::NativeMod::current());
    loaded = p.load(); // logs its own error; JavaUI's menus work without it
    return true;
}
void tick() noexcept {
    if (running) ppo::PackPriorityMod::getInstance().pumpFrame();
}
void refreshAtTitle() noexcept {
    try {
        if (running) ppo::PackPriorityMod::getInstance().refreshPlanAtTitle();
    } catch (...) {}
}
bool enable() {
    if (!loaded || standalone()) return true;
    auto& p = ppo::PackPriorityMod::getInstance();
    running = p.enable();
    if (!running) {
        self->getLogger().error("PPO could not be enabled; JavaUI goes on without it");
        return p.disable(); // hooks that could not be removed again are a real failure
    }
    return true;
}
bool disable() {
    if (!running) return true;
    if (!ppo::PackPriorityMod::getInstance().disable()) return false;
    running = false;
    return true;
}
}
