// The game's own objects behind GameState.hpp: finds them, checks that they are what we expect, and calls the few
// game functions the HUD and the disconnect screen need. Everything degrades to "nothing found".
#pragma once

#include "GameState.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace javaui::android::objects {

// Address loaded by "adrp xN, page; add xN, xN, #offset" at `at`; 0 when that is not what is there.
std::uintptr_t decodeAddress(std::uintptr_t at) noexcept;

void init(); // after resolveAll()

void*            rootControl(void* view) noexcept; // null while the view has none
std::string_view screenName(void* view) noexcept;

// The view's controller, when it is the HUD's / the disconnect screen's.
void const* hudController(void* view) noexcept;
void const* disconnectController(void* view) noexcept;

std::vector<TabPlayerEntry> players(void* client);
std::optional<std::string>  sidebarTitle(void* client);

// Bedrock's translation of `text` when it is a translation key ("a.b.c"), the text itself otherwise.
// Empty when it is a key without a translation.
std::optional<std::string> translate(std::string const& text);

} // namespace javaui::android::objects
