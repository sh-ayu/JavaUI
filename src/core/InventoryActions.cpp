#include "core/InventoryActions.h"

#include <charconv>
#include <fstream>
#include <sstream>

namespace javaui {
namespace {

bool parseIntStrict(std::string_view sv, int& out) noexcept {
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r')) sv.remove_prefix(1);
    while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r')) sv.remove_suffix(1);
    if (sv.empty()) return false;
    int  v   = 0;
    auto res = std::from_chars(sv.data(), sv.data() + sv.size(), v);
    if (res.ec != std::errc{} || res.ptr != sv.data() + sv.size()) return false;
    out = v;
    return true;
}

} // namespace

bool parseOptionsTxtKeybindsText(std::string_view text, InventoryKeybinds& out) {
    bool               anyFound     = false;
    std::array<bool, 9> hotbarFromT0{};
    bool               dropFromT0   = false;
    bool               pickFromT0   = false;

    size_t pos = 0;
    while (pos < text.size()) {
        size_t eol = text.find('\n', pos);
        if (eol == std::string_view::npos) eol = text.size();
        std::string_view line = text.substr(pos, eol - pos);
        pos                   = (eol < text.size()) ? (eol + 1) : text.size();

        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) {
            line.remove_suffix(1);
        }
        size_t const colon = line.find(':');
        if (colon == std::string_view::npos || colon == 0) continue;

        std::string_view const key = line.substr(0, colon);
        std::string_view const val = line.substr(colon + 1);

        int rawCode = 0;
        if (!parseIntStrict(val, rawCode)) continue;
        int const vk = bedrockKeyToVk(rawCode);

        bool const isType0 = key.starts_with("keyboard_type_0_");
        bool const isType1 = key.starts_with("keyboard_type_1_");
        if (!isType0 && !isType1 && !key.starts_with("key.")) continue;

        std::string_view action = key;
        if (isType0) action.remove_prefix(16);
        else if (isType1) action.remove_prefix(16);

        if (action == "key.drop") {
            if (isType0 || !dropFromT0) {
                out.dropVk = vk;
                if (isType0) dropFromT0 = true;
                anyFound = true;
            }
            continue;
        }

        if (action == "key.pickItem") {
            if (isType0 || !pickFromT0) {
                out.pickVk = vk;
                if (isType0) pickFromT0 = true;
                anyFound = true;
            }
            continue;
        }

        if (action.size() == 12 && action.starts_with("key.hotbar.")) {
            char const d = action[11];
            if (d >= '1' && d <= '9') {
                size_t const idx = static_cast<size_t>(d - '1');
                if (isType0 || !hotbarFromT0[idx]) {
                    out.hotbarVks[idx] = vk;
                    if (isType0) hotbarFromT0[idx] = true;
                    anyFound = true;
                }
            }
        }
    }
    return anyFound;
}

bool parseOptionsTxtKeybinds(std::filesystem::path const& path, InventoryKeybinds& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    return parseOptionsTxtKeybindsText(ss.str(), out);
}

bool isShortcutCollection(std::string_view collection) noexcept {
    if (collection.empty()) return false;
    if (collection.rfind("recipe", 0) == 0) return false;               // recipe_book: creative grid / search
    if (collection.find("creative") != std::string_view::npos) return false;
    return true;
}

bool isSwapTargetCollection(std::string_view collection) noexcept {
    if (!isShortcutCollection(collection)) return false;
    if (collection == "brewing_result_items") return true; // the bottles, not a result
    auto endsWith = [&](std::string_view suffix) {
        return collection.size() >= suffix.size() && collection.substr(collection.size() - suffix.size()) == suffix;
    };
    return !endsWith("_output_items") && !endsWith("_result_items") && !endsWith("_result_item");
}

void InventoryShortcutPlanner::reset() noexcept {
    mLastClickSec  = -10.0;
    mLastClickSlot = {};
    mQuickMoved    = false;
}

InventoryShortcutAction InventoryShortcutPlanner::onKeyDown(
    int                          vkCode,
    bool                         ctrlDown,
    bool                         /*shiftDown*/,
    SlotRef const&               hoveredSlot,
    bool                         hasHoveredItem,
    bool                         hasCursorItem,
    ContainerModuleConfig const& cfg,
    InventoryKeybinds const&     binds,
    bool                         creative
) const noexcept {
    InventoryShortcutAction act{};
    if (!cfg.enabled || !cfg.shortcutsEnabled || !hoveredSlot.valid() || vkCode <= 0) return act;

    // Java AbstractContainerScreen: the pick item key clones a full stack, in creative with an empty cursor only.
    // A mouse button is checked before the hotbar bindings (mouseClicked), a key after them (keyPressed).
    // The creative grid does not report its items here, so a slot of it counts as filled.
    bool const picks = creative && binds.pickVk != 0 && vkCode == binds.pickVk && !hasCursorItem
                    && (hasHoveredItem || hoveredSlot.collection.starts_with("recipe_"));
    auto       pick  = [&] {
        act.kind       = InventoryActionKind::CloneToCursor;
        act.targetSlot = hoveredSlot;
        return act;
    };
    if (picks && isMouseVk(vkCode)) return pick();
    if (!isShortcutCollection(hoveredSlot.collection)) return act;

    // 1. Hotbar swap (highest priority so user-rebound keys like Q/F/R/Z/C NEVER accidentally drop items!)
    int matchedHotbarSlot = -1;
    for (int i = 0; i < 9; ++i) {
        if (binds.hotbarVks[static_cast<size_t>(i)] != 0 && binds.hotbarVks[static_cast<size_t>(i)] == vkCode) {
            matchedHotbarSlot = i;
            break;
        }
    }
    if (matchedHotbarSlot >= 0) {
        if (!cfg.shortcutHotbarSwap || hasCursorItem) {
            return act; // Respect hotbar binding; do NOT fall through to drop/offhand!
        }
        if (hoveredSlot.collection == "hotbar_items" && hoveredSlot.index == matchedHotbarSlot) {
            return act; // Same slot no-op
        }
        act.kind       = InventoryActionKind::SwapWithHotbar;
        act.targetSlot = hoveredSlot;
        act.hotbarSlot = matchedHotbarSlot;
        return act;
    }

    if (picks) return pick();

    // 2. Hover drop using the player's actual Bedrock key.drop binding (key = 1 item, Ctrl+key = full stack)
    if (binds.dropVk != 0 && vkCode == binds.dropVk) {
        // Java reads the drop key in keyPressed only, so a mouse button never drops here.
        if (cfg.shortcutHoverDrop && !isMouseVk(vkCode) && !hasCursorItem && hasHoveredItem) {
            act.kind       = ctrlDown ? InventoryActionKind::DropStack : InventoryActionKind::DropOne;
            act.targetSlot = hoveredSlot;
        }
        return act;
    }

    // 3. Offhand swap (only when offhand key does not collide with hotbar or drop bindings)
    if (cfg.shortcutOffhandSwap && binds.offhandVk != 0 && vkCode == binds.offhandVk && !hasCursorItem) {
        if (hoveredSlot.collection == "offhand_items" || !isSwapTargetCollection(hoveredSlot.collection)) {
            return act;
        }
        act.kind       = InventoryActionKind::SwapWithOffhand;
        act.targetSlot = hoveredSlot;
        return act;
    }

    return act;
}

InventoryShortcutAction InventoryShortcutPlanner::onLeftClick(
    double                       nowSec,
    bool                         shiftDown,
    SlotRef const&               hoveredSlot,
    bool                         hasHoveredItem,
    bool                         hasCursorItem,
    ContainerModuleConfig const& cfg,
    bool                         rightButton
) noexcept {
    InventoryShortcutAction act{};
    if (!cfg.enabled || !cfg.shortcutsEnabled || !cfg.shortcutDoubleClick || !hoveredSlot.valid()
        || !isShortcutCollection(hoveredSlot.collection)) {
        return act;
    }

    if (rightButton) { // Java: Shift + right click moves the slot too; double-clicks are for the left button
        reset();
        if (shiftDown && hasHoveredItem && isSwapTargetCollection(hoveredSlot.collection)) {
            act.kind       = InventoryActionKind::QuickMoveOne;
            act.targetSlot = hoveredSlot;
        }
        return act;
    }

    bool const isDoubleClick = (hoveredSlot == mLastClickSlot) && (nowSec - mLastClickSec >= 0.0)
                            && (nowSec - mLastClickSec < kDoubleClickWindowSec);
    auto       act2          = [&](InventoryActionKind kind) {
        act.kind       = kind;
        act.targetSlot = hoveredSlot;
        return act;
    };

    // Java: each Shift+click moves one slot, whether or not the cursor holds an item. The second click of a double-click
    // moves every slot holding the item that was moved before. With an empty cursor the second click looks at the slot
    // again, so it only does that when something was left in (or returned to) the slot.
    if (shiftDown && isDoubleClick && (hasCursorItem ? mQuickMoved : hasHoveredItem)) {
        reset();
        return act2(InventoryActionKind::BulkQuickMoveSame);
    }
    // Result slots stay with Bedrock: it crafts as often as the ingredients allow.
    bool const quickMove = shiftDown && hasHoveredItem && isSwapTargetCollection(hoveredSlot.collection);

    // Java PICKUP_ALL: only over a slot the first click has emptied.
    if (!shiftDown && isDoubleClick && hasCursorItem && !hasHoveredItem) {
        reset();
        return act2(InventoryActionKind::GatherToCursor);
    }

    mLastClickSec  = nowSec;
    mLastClickSlot = hoveredSlot;
    mQuickMoved    = quickMove;
    return quickMove ? act2(InventoryActionKind::QuickMoveOne) : act;
}

} // namespace javaui
