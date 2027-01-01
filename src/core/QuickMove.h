#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace javaui {

// Java Edition's Shift+click and double-click rules (26.3: AbstractContainerMenu and the quickMoveStack of each menu),
// free of game types so that they can be tested. Bedrock splits a screen into named collections, Java numbers the slots
// of a menu in one row; a route lists the collections in the order Java walks them.
struct QuickMoveLeg {
    std::string collection;
    bool        reverse = false;
    bool        operator==(QuickMoveLeg const&) const = default;
};

struct QuickMoveScreen {
    bool storage        = false; // "container_items": chest, barrel, shulker box, dispenser, hopper ...
    bool storageOnly    = false; // and nothing else takes items from the player here (a horse also has a saddle slot)
    bool craftingTable  = false; // a 3x3 "crafting_input_items"
};

// Empty: no Java rule for this collection, so Bedrock's own move is used.
std::vector<QuickMoveLeg> quickMoveRoute(std::string_view collection, QuickMoveScreen const& screen);

struct StackView {
    int  count = 0;
    bool same  = false; // holds the item in question, components included
};
struct StackMove {
    int index  = 0; // into the slots passed in
    int amount = 0;
    bool operator==(StackMove const&) const = default;
};

// AbstractContainerMenu#moveItemStackTo: fill up matching stacks first, then one empty slot.
std::vector<StackMove> planQuickMove(int count, int maxStack, std::vector<StackView> const& slots);

// PICKUP_ALL: take from stacks that are not full, then from full ones, until the cursor is full.
std::vector<StackMove> planGather(int cursorCount, int maxStack, std::vector<StackView> const& slots);

// Position of a collection in Java's slot order, for PICKUP_ALL. Negative: not taken from.
int gatherRank(std::string_view collection) noexcept;

} // namespace javaui
