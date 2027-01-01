#include "core/QuickMove.h"

#include "core/InventoryActions.h"

#include <algorithm>

namespace javaui {

std::vector<QuickMoveLeg> quickMoveRoute(std::string_view collection, QuickMoveScreen const& screen) {
    // ChestMenu, ShulkerBoxMenu, DispenserMenu, HopperMenu: storage -> player from the last slot back, so the right end
    // of the hotbar comes first.
    if (collection == "container_items") return {{"hotbar_items", true}, {"inventory_items", true}};

    if (collection == "inventory_items" || collection == "hotbar_items") {
        if (screen.storage) {
            if (screen.storageOnly) return {{"container_items", false}}; // never on to the hotbar when it is full
            return {};
        }
        // CraftingMenu tries the grid before moving between inventory and hotbar.
        if (screen.craftingTable) return {{"crafting_input_items", false}};
        return {};
    }
    // EnchantmentMenu, BrewingStandMenu, BeaconMenu, AbstractMountInventoryMenu: from the last slot back as well.
    for (std::string_view prefix : {"enchanting_", "brewing_", "beacon_", "horse_equip_"}) {
        if (collection.starts_with(prefix)) return {{"hotbar_items", true}, {"inventory_items", true}};
    }
    // The input slots of the other menus: from the first inventory slot on.
    if (collection == "armor_items" || collection == "offhand_items" || collection == "crafting_input_items") {
        return {{"inventory_items", false}, {"hotbar_items", false}};
    }
    if (isSwapTargetCollection(collection)) {
        for (std::string_view prefix :
             {"furnace_", "anvil_", "smithing_table_", "grindstone_", "loom_", "cartography_", "stonecutter_", "trade2_"}) {
            if (collection.starts_with(prefix)) return {{"inventory_items", false}, {"hotbar_items", false}};
        }
    }
    return {};
}

std::vector<StackMove> planQuickMove(int count, int maxStack, std::vector<StackView> const& slots) {
    std::vector<StackMove> out;
    if (maxStack > 1) {
        for (int i = 0; i < static_cast<int>(slots.size()) && count > 0; ++i) {
            auto const& slot = slots[static_cast<size_t>(i)];
            if (slot.count <= 0 || !slot.same || slot.count >= maxStack) continue;
            int const amount = std::min(count, maxStack - slot.count);
            out.push_back({i, amount});
            count -= amount;
        }
    }
    for (int i = 0; i < static_cast<int>(slots.size()) && count > 0; ++i) {
        if (slots[static_cast<size_t>(i)].count > 0) continue;
        out.push_back({i, std::min(count, maxStack)});
        break;
    }
    return out;
}

std::vector<StackMove> planGather(int cursorCount, int maxStack, std::vector<StackView> const& slots) {
    std::vector<StackMove> out;
    for (bool full : {false, true}) {
        for (int i = 0; i < static_cast<int>(slots.size()) && cursorCount < maxStack; ++i) {
            auto const& slot = slots[static_cast<size_t>(i)];
            if (slot.count <= 0 || !slot.same || (slot.count >= maxStack) != full) continue;
            int const amount = std::min(slot.count, maxStack - cursorCount);
            out.push_back({i, amount});
            cursorCount += amount;
        }
    }
    return out;
}

int gatherRank(std::string_view collection) noexcept {
    if (!isSwapTargetCollection(collection)) return -1; // creative and recipe grids, result slots
    if (collection == "cursor_items" || collection.starts_with("combined_")) return -1; // the cursor; a second view
    if (collection == "crafting_input_items") return 0;
    if (collection == "armor_items") return 2;
    if (collection == "inventory_items") return 3;
    if (collection == "hotbar_items") return 4;
    if (collection == "offhand_items") return 5;
    return 1;
}

} // namespace javaui
