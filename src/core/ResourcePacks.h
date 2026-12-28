#pragma once

#include <array>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace javaui {

// One Bedrock resource pack as the Java-style pack screen shows it.
struct PackInfo {
    std::string        uuid;    // lower-case "xxxxxxxx-xxxx-..."
    std::array<int, 3> version{0, 0, 0};
    std::string        subpack; // Bedrock subpack name kept from global_resource_packs.json ("" = none)
    std::string        name;
    std::string        description;
    std::string        iconPath; // UTF-8 absolute path of pack_icon.png ("" = none)
    // Java's built-in "Default" pack: pinned to the bottom of the selected list, cannot be removed or moved.
    // Bedrock's vanilla pack is not part of the global stack; it is shown only for Java's layout.
    bool               fixed = false;

    bool operator==(PackInfo const&) const = default;
};

// Bedrock global_resource_packs.json entry ("pack_id", "version" [a, b, c], optional "subpack").
struct GlobalPackRef {
    std::string        uuid;
    std::array<int, 3> version{0, 0, 0};
    std::string        subpack;

    bool operator==(GlobalPackRef const&) const = default;
};

// Parses global_resource_packs.json. The file lists the active packs highest priority first (the order Bedrock's
// own Global Resources screen shows them top to bottom). Malformed entries are skipped; bad JSON gives {}.
std::vector<GlobalPackRef> parseGlobalPacksJson(std::string_view text);

// Writes the same format back (fixed entries are left out), highest priority first.
std::string globalPacksToJson(std::vector<PackInfo> const& selectedTopFirst);

// Bedrock reads global_resource_packs.json at startup, before LeviLamina mods are enabled, drops the packs it does
// not know yet (those under mods/*/resource_packs register later) and saves the shorter list. `saved` is the list
// JavaUI last applied, `current` the file now, `known` the pack uuids the repository has now. Returns the list to
// put back when `current` is `saved` with some packs left out (same order, nothing added) and at least one of those
// packs is known now; packs still unknown stay out. Any other difference (a change made elsewhere) gives nullopt.
std::optional<std::vector<GlobalPackRef>> restoreDroppedGlobalPacks(
    std::vector<GlobalPackRef> const& saved,
    std::vector<GlobalPackRef> const& current,
    std::set<std::string> const&      known
);

// Java PackSelectionModel with Bedrock data. `selected` is in display order (index 0 = top = highest priority),
// `available` in display order. A fixed entry stays at the bottom of `selected`.
struct PackSelection {
    std::vector<PackInfo> available;
    std::vector<PackInfo> selected;

    // Java EntryBase#toggleSelection: the pack leaves its list and is inserted at the top of the other one
    // (Pack.Position.TOP inserted with flipped = true, above nothing since only Default is fixed, at the bottom).
    bool select(size_t availableIndex);
    bool unselect(size_t selectedIndex);
    // Java EntryBase#canMoveUp / canMoveDown: a neighbour that is fixed blocks the move.
    bool canMoveUp(size_t selectedIndex) const;
    bool canMoveDown(size_t selectedIndex) const;
    bool moveUp(size_t selectedIndex);
    bool moveDown(size_t selectedIndex);

    // The non-fixed selected packs, top first: what Bedrock's global stack should become.
    std::vector<PackInfo> activePacks() const;
};

// Java PackSelectionScreen#filterEntries: blank query matches everything, otherwise a case-insensitive (ASCII)
// substring of the id, the title or the description.
bool packMatchesSearch(PackInfo const& pack, std::string_view query);

// Bedrock manifests often name a pack "pack.name" / "pack.description" (translated from the pack's own texts/*.lang).
// Returns `text`, or `fallback` when `text` is such an untranslated key or empty.
std::string packDisplayText(std::string_view text, std::string_view fallback);
// The same on one line: a name may contain line breaks.
std::string packDisplayName(std::string_view text, std::string_view fallback);

} // namespace javaui
