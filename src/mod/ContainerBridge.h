#pragma once

#include "core/InventoryActions.h"
#include "core/JavaUIConfig.h"
#include "core/TooltipModel.h"

#include <atomic>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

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
    void uninstall() noexcept;
    void updateConfig(ContainerModuleConfig const& cfg) noexcept;
    void onExitLevel() noexcept;

    // Called from input hooks; returns true if the input was consumed by a Java shortcut.
    bool handleKeyDown(int vkCode, bool ctrlDown, bool shiftDown) noexcept;
    bool handleMouseLeftDown(double nowSec, bool shiftDown) noexcept;

    // Called from AfterUIRenderEvent when a container screen is active.
    std::optional<TooltipData> getCurrentTooltip(float cursorX, float cursorY) const;
    bool                       isContainerOpen() const noexcept;
    bool                       shouldShowVanillaTooltip() const noexcept;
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
    void executeActionOnController(ContainerScreenController& ctrl, InventoryShortcutAction const& act) noexcept;
    void refreshHoveredTooltip(ContainerScreenController& ctrl) noexcept;

    std::atomic<bool>       mHooksInstalled{false};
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
    std::vector<std::string> mHoveredTooltipLines;

    InventoryShortcutPlanner             mPlanner;
    std::vector<InventoryShortcutAction> mPendingActions;
};

} // namespace javaui::mod
