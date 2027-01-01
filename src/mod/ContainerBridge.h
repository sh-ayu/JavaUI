#pragma once

#include "core/InventoryActions.h"
#include "core/JavaUIConfig.h"
#include "core/TooltipModel.h"

#include <array>
#include <atomic>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include <mc/world/item/ItemStack.h>

class ScreenController;
class ContainerScreenController;

namespace javaui::mod {

// Bridges Bedrock ContainerScreenController to JavaUI's purple tooltip renderer
// and official Java Edition inventory shortcuts (hotbar swap, offhand swap, hover drop, double-click gather, Shift+click bulk move).
// All ContainerScreenController mutations are strictly queued and executed on the controller's game-thread tick().
class ContainerBridge {
public:
    static ContainerBridge& instance() noexcept;

    void setGameDataRoot(std::filesystem::path root) noexcept;
    bool install(ContainerModuleConfig const& cfg) noexcept;
    bool uninstall() noexcept; // false: a hook could not be removed
    void updateConfig(ContainerModuleConfig const& cfg) noexcept;
    void onExitLevel() noexcept;

    // Called from input hooks; returns true if the input was consumed by a Java shortcut.
    bool handleKeyDown(int vkCode, bool ctrlDown, bool shiftDown) noexcept;
    bool handleMouseDown(double nowSec, bool shiftDown, bool rightButton) noexcept;
    // Middle and side buttons, as virtual keys: Java lets the hotbar, offhand and pick item bindings use them here.
    bool handleMouseButtonDown(int vkCode) noexcept;

    TooltipAction getCurrentTooltip(ScreenController const* screen, TooltipData& out) const;
    bool                       isContainerOpen() const noexcept;
    bool                       shouldShowVanillaCloseButton() const noexcept;

    // Hook callbacks invoked from LL_TYPE_INSTANCE_HOOK
    void onControllerOpen(ContainerScreenController* ctrl) noexcept;
    void onControllerLeave(ContainerScreenController* ctrl) noexcept;
    void onControllerTick(ContainerScreenController* ctrl) noexcept;
    void onSlotHovered(ContainerScreenController* ctrl, std::string const& collection, int index) noexcept;
    void onSlotUnhovered(ContainerScreenController* ctrl, std::string const& collection, int index) noexcept;
    // TextEditComponent::handleFocusSet: while a text box (e.g. the creative search) has focus, keys go to it.
    void onTextEditFocus(void const* component, bool focused) noexcept;

    void enterHook() noexcept { mInFlight.fetch_add(1, std::memory_order_acq_rel); }
    void leaveHook() noexcept { mInFlight.fetch_sub(1, std::memory_order_acq_rel); }

private:
    void refreshKeybinds() noexcept;
    void activateLocked(ContainerScreenController* ctrl) noexcept; // mMutex held
    void executeActionOnController(ContainerScreenController& ctrl, InventoryShortcutAction const& act) noexcept;
    bool quickMove(ContainerScreenController& ctrl, SlotRef const& from) noexcept;
    void gatherToCursor(ContainerScreenController& ctrl) noexcept;
    void cloneToCursor(ContainerScreenController& ctrl, SlotRef const& from) noexcept;
    void refreshHoveredTooltip(ContainerScreenController& ctrl) noexcept;

    std::array<bool, 5>     mHookInstalled{}; // enable / disable only
    std::atomic<bool>       mFocusHookInstalled{false};
    std::atomic<bool>       mShutdown{false};
    std::atomic<int>        mInFlight{0};

    mutable std::mutex      mMutex;
    std::filesystem::path   mGameDataRoot;
    ContainerModuleConfig   mConfig{};
    InventoryKeybinds       mKeybinds = InventoryKeybinds::defaults();
    ContainerScreenController* mActiveController = nullptr;
    void const*             mFocusedTextEdit  = nullptr; // identity only, never dereferenced
    SlotRef                 mHoveredSlot{};
    bool                    mHasHoveredItem = false;
    bool                    mHasCursorItem  = false;
    bool                    mCreative       = false;
    std::optional<ItemStack> mLastQuickMoved; // Java lastQuickMoved; game thread only
    std::vector<std::string> mHoveredTooltipLines;

    InventoryShortcutPlanner             mPlanner;
    std::vector<InventoryShortcutAction> mPendingActions;
};

} // namespace javaui::mod
