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
        if (!file || contents(path) != profiles.baseline || !ReplaceFileW(path.c_str(), tmp.c_str(), nullptr, 0, nullptr, nullptr)) {
            std::filesystem::remove(tmp);
            return false;
        }
        return true;
    } catch (...) { return false; }
}
bool load(ll::mod::NativeMod& self, bool requested) {
    folder = self.getModDir().parent_path() / "PackPriorityOverride";
    std::error_code ec;
    // LL may load the standalone DLL later in the same load pass.
    if (!requested || standalone() || std::filesystem::exists(folder / "manifest.json", ec) || ec) {
        // The staged copies of an earlier run lie in our own resource_packs, where LeviLamina would activate them all.
        // Only folders listed in PPO's state file are removed; the packs in PackPriorityOverride/packs stay.
        auto const staged = self.getModDir() / "resource_packs";
        if (std::filesystem::exists(staged / ppo::kManagedFileName, ec)) {
            ppo::ImportOptions cleanup;
            cleanup.srcDir   = folder / "packs";
            cleanup.stageDir = staged;
            cleanup.enabled  = false;
            for (auto const& w : ppo::importPacks(cleanup).warnings) self.getLogger().warn("PPO: {}", w);
        }
        return true;
    }
    auto& p = ppo::PackPriorityMod::getInstance();
    p.setSelf(&self);
    p.setSelfWeak(ll::mod::NativeMod::current());
    loaded = p.load();
    return loaded;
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
    if (!running) p.disable();
    return running;
}
bool disable() {
    if (!running) return true;
    if (!ppo::PackPriorityMod::getInstance().disable()) return false;
    running = false;
    return true;
}
}
