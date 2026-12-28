#pragma once
#include <filesystem>
#include "core/PriorityProfiles.h"
namespace ll::mod { class NativeMod; }
namespace javaui::mod::priority {
bool load(ll::mod::NativeMod&, bool requested);
bool enable();
bool disable();
bool active();
PriorityProfiles read(bool inWorld, std::map<std::string, std::string> const& icons) noexcept;
bool save(PriorityProfiles const&) noexcept;
bool embedded();
void tick() noexcept;           // client thread, every frame
void refreshAtTitle() noexcept; // before a recompose at the title
std::filesystem::path const& root();
}
