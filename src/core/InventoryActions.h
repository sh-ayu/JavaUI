#pragma once

#include "core/JavaUIConfig.h"

#include <array>
#include <filesystem>
#include <string>
#include <string_view>

namespace javaui {

struct SlotRef {
    std::string collection;
    int         index = -1;

    bool valid() const noexcept { return !collection.empty() && index >= 0; }
    bool operator==(SlotRef const& o) const noexcept { return collection == o.collection && index == o.index; }
};

// Bedrock collections the Java shortcuts may act on. The creative item grid (including search results) is the
// "recipe_book" collection: handing it to ContainerManagerController::handleSwap crashes the client, so it and
// any other recipe / creative grid are excluded. Output / result slots are excluded from swaps only.
bool isShortcutCollection(std::string_view collection) noexcept;
bool isSwapTargetCollection(std::string_view collection) noexcept;

// Bedrock stores mouse buttons in key bindings as (MouseAction button - 100): left -99, right -98, middle -97,
// X1 -95, X2 -94. Returns the Win32 virtual key, or 0 for anything a slot shortcut cannot use (left and right click).
constexpr int bedrockKeyToVk(int raw) noexcept {
    if (raw > 0 && raw <= 255) return raw;
    switch (raw) {
    case -97: return 0x04; // VK_MBUTTON
    case -95: return 0x05; // VK_XBUTTON1
    case -94: return 0x06; // VK_XBUTTON2
    default: return 0;
    }
}
constexpr bool isMouseVk(int vk) noexcept { return vk >= 0x04 && vk <= 0x06; }

struct InventoryKeybinds {
    std::array<int, 9> hotbarVks = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    int                dropVk    = 'Q';
    int                offhandVk = 'F';
    int                pickVk    = 0x04; // key.pickItem: middle button

    static InventoryKeybinds defaults() noexcept { return InventoryKeybinds{}; }
};

// Parses Bedrock options.txt key.hotbar.1..9, key.drop and key.pickItem entries (prioritizing keyboard_type_0_ over type_1_).
bool parseOptionsTxtKeybindsText(std::string_view text, InventoryKeybinds& out);
bool parseOptionsTxtKeybinds(std::filesystem::path const& path, InventoryKeybinds& out);

enum class InventoryActionKind {
    None,
    SwapWithHotbar,      // Bound hotbar 1..9 key hover swap (hotbarSlot = 0..8)
    SwapWithOffhand,     // Offhand key hover swap (only if not colliding with hotbar/drop)
    DropOne,             // Bound drop key hover drop 1 item
    DropStack,           // Ctrl + bound drop key hover drop full stack
    GatherToCursor,      // Left double-click coalesce into cursor
    QuickMoveOne,        // Shift + click: this slot only, whether or not the cursor holds an item
    BulkQuickMoveSame,   // The second such click (double-click): every slot with the same item
    CloneToCursor,       // Creative pick item key: a full stack on the cursor
};

struct InventoryShortcutAction {
    InventoryActionKind kind       = InventoryActionKind::None;
    SlotRef             targetSlot;
    int                 hotbarSlot = -1; // 0..8 for SwapWithHotbar
};

// Pure state machine deciding official Java Edition inventory shortcuts from key/mouse events.
// Keeps double-click window & slot identity cleanly testable without Bedrock runtime.
class InventoryShortcutPlanner {
public:
    static constexpr double kDoubleClickWindowSec = 0.25; // Java MouseHandler.DOUBLE_CLICK_THRESHOLD_MS

    void reset() noexcept;

    InventoryShortcutAction onKeyDown(
        int                          vkCode,
        bool                         ctrlDown,
        bool                         shiftDown,
        SlotRef const&               hoveredSlot,
        bool                         hasHoveredItem,
        bool                         hasCursorItem,
        ContainerModuleConfig const& cfg,
        InventoryKeybinds const&     binds    = InventoryKeybinds::defaults(),
        bool                         creative = false
    ) const noexcept;

    InventoryShortcutAction onLeftClick(
        double                       nowSec,
        bool                         shiftDown,
        SlotRef const&               hoveredSlot,
        bool                         hasHoveredItem,
        bool                         hasCursorItem,
        ContainerModuleConfig const& cfg,
        bool                         rightButton = false
    ) noexcept;

private:
    double  mLastClickSec = -10.0;
    SlotRef mLastClickSlot;
    bool    mQuickMoved = false; // the last click was a QuickMoveOne
};

} // namespace javaui
