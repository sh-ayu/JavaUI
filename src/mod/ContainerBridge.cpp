#include "mod/ContainerBridge.h"

#include "mod/LLCompat.h"

#include <chrono>
#include <cstddef>
#include <cstring>
#include <thread>

#include <ll/api/memory/Hook.h>
#include <ll/api/service/TargetedBedrock.h>

#include <mc/client/game/ClientInstance.h>
#include <mc/client/gui/controls/TextEditComponent.h>
#include <mc/client/gui/screens/controllers/ContainerScreenController.h>
#include <mc/client/input/KeyboardRemappingLayout.h>
#include <mc/client/input/Keymapping.h>
#include <mc/client/input/RemappingLayout.h>
#include <mc/client/multiplayer/ClientLevel.h>
#include <mc/client/options/IOptionRegistry.h>
#include <mc/client/player/LocalPlayer.h>
#include <mc/deps/core/string/StringHash.h>
#include <mc/safety/RedactableString.h>
#include <mc/world/containers/SlotData.h>
#include <mc/world/containers/controllers/ContainerController.h>
#include <mc/world/containers/controllers/ItemTransferAmount.h>
#include <mc/world/containers/managers/controllers/ContainerManagerController.h>
#include <mc/world/containers/models/ContainerModel.h>
#include <mc/world/item/ItemStack.h>
#include <mc/world/item/ItemStackBase.h>

namespace javaui::mod {
namespace {

struct RawItemTransferAmount {
    ItemTransferAmount::ItemTransferAmountTag tag;
    int                                       value;
    bool                                      fromMaxStackSize;
};

static_assert(
    sizeof(RawItemTransferAmount) == sizeof(ItemTransferAmount),
    "ItemTransferAmount layout size mismatch against Bedrock SDK"
);
static_assert(alignof(RawItemTransferAmount) == alignof(ItemTransferAmount));
// The header's placeholder member names changed after LeviLamina 26.60.
template <class T>
consteval bool transferLayoutMatches() {
    if constexpr (requires { &T::mUnkc458f2; }) {
        return offsetof(RawItemTransferAmount, tag) == offsetof(T, mUnkc458f2)
            && offsetof(RawItemTransferAmount, value) == offsetof(T, mUnkfbc2b6);
    } else {
        return offsetof(RawItemTransferAmount, tag) == offsetof(T, mUnk2f662f)
            && offsetof(RawItemTransferAmount, value) == offsetof(T, mUnkd54b5e);
    }
}
static_assert(transferLayoutMatches<ItemTransferAmount>());
static_assert(offsetof(RawItemTransferAmount, fromMaxStackSize) == offsetof(ItemTransferAmount, mUnkf0fbfb));

// Invoke ContainerScreenController::_handleDropItem without referencing ItemTransferAmount's
// unexported copy constructor. On MSVC x64, 12-byte structs passed by value share identical
// indirect-pointer ABI between RawItemTransferAmount and ItemTransferAmount.
void invokeDropItem(ContainerScreenController& ctrl, std::string const& collection, int index, int count) noexcept {
    using OrigDropMemFn = void (ContainerScreenController::*)(std::string const&, int, ItemTransferAmount);
    using RawDropMemFn  = void (ContainerScreenController::*)(std::string const&, int, RawItemTransferAmount);
    OrigDropMemFn origFn = &ContainerScreenController::_handleDropItem;
    RawDropMemFn  rawFn{};
    static_assert(sizeof(origFn) == sizeof(rawFn), "Member function pointer size mismatch");
    std::memcpy(&rawFn, &origFn, sizeof(origFn));
    // The target client stores the discriminant before the amount payload.
    RawItemTransferAmount amt{ItemTransferAmount::ItemTransferAmountTag::RequestAmount, count, false};
    (ctrl.*rawFn)(collection, index, amt);
}

struct HookGuard {
    HookGuard() noexcept { ContainerBridge::instance().enterHook(); }
    ~HookGuard() noexcept { ContainerBridge::instance().leaveHook(); }
};

LL_TYPE_INSTANCE_HOOK(
    JavaUIContainerOpenHook,
    ll::memory::HookPriority::Normal,
    ContainerScreenController,
    &ContainerScreenController::$onOpen,
    void
) {
    HookGuard guard;
    origin();
    ContainerBridge::instance().onControllerOpen(this);
}

LL_TYPE_INSTANCE_HOOK(
    JavaUIContainerLeaveHook,
    ll::memory::HookPriority::Normal,
    ContainerScreenController,
    &ContainerScreenController::$onLeave,
    void
) {
    HookGuard guard;
    ContainerBridge::instance().onControllerLeave(this);
    origin();
}

LL_TYPE_INSTANCE_HOOK(
    JavaUIContainerTickHook,
    ll::memory::HookPriority::Normal,
    ContainerScreenController,
    &ContainerScreenController::$tick,
    ::ui::DirtyFlag
) {
    HookGuard guard;
    ContainerBridge::instance().onControllerTick(this);
    return origin();
}

LL_TYPE_INSTANCE_HOOK(
    JavaUIContainerHoverHook,
    ll::memory::HookPriority::Normal,
    ContainerScreenController,
    &ContainerScreenController::$_onContainerSlotHovered,
    ::ui::ViewRequest,
    ::std::string const& collectionName,
    int                  index
) {
    HookGuard guard;
    ContainerBridge::instance().onSlotHovered(this, collectionName, index);
    return origin(collectionName, index);
}

LL_TYPE_INSTANCE_HOOK(
    JavaUIContainerUnhoverHook,
    ll::memory::HookPriority::Normal,
    ContainerScreenController,
    &ContainerScreenController::$_onContainerSlotUnhovered,
    ::ui::ViewRequest,
    ::std::string const& collectionName,
    int                  index
) {
    HookGuard guard;
    ContainerBridge::instance().onSlotUnhovered(this, collectionName, index);
    return origin(collectionName, index);
}

LL_TYPE_INSTANCE_HOOK(
    JavaUITextEditFocusHook,
    ll::memory::HookPriority::Normal,
    TextEditComponent,
    &TextEditComponent::handleFocusSet,
    void,
    bool focused
) {
    HookGuard guard;
    origin(focused);
    ContainerBridge::instance().onTextEditFocus(this, focused);
}

} // namespace

ContainerBridge& ContainerBridge::instance() noexcept {
    static ContainerBridge sInst;
    return sInst;
}

void ContainerBridge::setGameDataRoot(std::filesystem::path root) noexcept {
    std::lock_guard lock(mMutex);
    mGameDataRoot = std::move(root);
}

void ContainerBridge::refreshKeybinds() noexcept {
    std::filesystem::path dataRoot;
    int                   offhandVk = 0x46;
    {
        std::lock_guard lock(mMutex);
        dataRoot  = mGameDataRoot;
        offhandVk = mConfig.offhandSwapKeyVk;
    }

    auto sanitize = [](int raw) noexcept -> int { return (raw > 0 && raw <= 255) ? raw : 0; };

    InventoryKeybinds resolved = InventoryKeybinds::defaults();
    bool              liveOk   = false;

    // Primary source: live Bedrock keyboard remapping (reflects in-game rebinds immediately).
    try {
        if (auto ciRef = ll::service::getClientInstance()) {
            ::IOptionRegistry&                         opts = ciRef->getOptions();
            std::shared_ptr<::KeyboardRemappingLayout> layout;
            try {
                layout = opts.getCurrentKeyboardRemapping();
            } catch (...) {
                layout.reset();
            }
            if (layout) {
                InventoryKeybinds liveBinds     = InventoryKeybinds::defaults();
                bool              anyRecognized = false;

                for (int i = 0; i < 9; ++i) {
                    std::string const   action = "key.hotbar." + std::to_string(i + 1);
                    ::Keymapping const& km     = layout->getKeymappingByAction(action);
                    if (llcompat::raw(km.mAction) == action) {
                        anyRecognized            = true;
                        auto const& keys         = llcompat::raw(km.mKeys);
                        liveBinds.hotbarVks[i]   = keys.empty() ? 0 : sanitize(keys.front());
                    }
                }

                std::string const   dropAction = "key.drop";
                ::Keymapping const& dropKm     = layout->getKeymappingByAction(dropAction);
                if (llcompat::raw(dropKm.mAction) == dropAction) {
                    anyRecognized     = true;
                    auto const& keys  = llcompat::raw(dropKm.mKeys);
                    liveBinds.dropVk  = keys.empty() ? 0 : sanitize(keys.front());
                }

                if (anyRecognized) {
                    resolved = liveBinds;
                    liveOk   = true;
                }
            }
        }
    } catch (...) {
        liveOk = false;
    }

    // Fallback: parse Bedrock's minecraftpe/options.txt if live remapping API was not ready.
    if (!liveOk && !dataRoot.empty()) {
        try {
            InventoryKeybinds fileBinds = InventoryKeybinds::defaults();
            if (parseOptionsTxtKeybinds(dataRoot / "minecraftpe" / "options.txt", fileBinds)) {
                resolved = fileBinds;
            }
        } catch (...) {
        }
    }

    resolved.offhandVk = sanitize(offhandVk);

    std::lock_guard lock(mMutex);
    mKeybinds = resolved;
}

bool ContainerBridge::install(ContainerModuleConfig const& cfg) noexcept {
    {
        std::lock_guard lock(mMutex);
        mConfig = cfg;
    }
    refreshKeybinds();
    mShutdown.store(false, std::memory_order_release);

    bool ok  = true;
    auto add = [&ok](bool& installed, auto hook) {
        if (installed) return;
        try {
            installed = hook() == 0;
        } catch (...) {
        }
        ok = ok && installed;
    };
    add(mHookInstalled[0], [] { return JavaUIContainerOpenHook::hook(); });
    add(mHookInstalled[1], [] { return JavaUIContainerLeaveHook::hook(); });
    add(mHookInstalled[2], [] { return JavaUIContainerTickHook::hook(); });
    add(mHookInstalled[3], [] { return JavaUIContainerHoverHook::hook(); });
    add(mHookInstalled[4], [] { return JavaUIContainerUnhoverHook::hook(); });
    // Optional: without it, typing digits in a text box while hovering a slot still triggers shortcuts, but the
    // collection filter keeps that from reaching unsafe Bedrock calls.
    if (!mFocusHookInstalled.load(std::memory_order_acquire)) {
        try {
            mFocusHookInstalled.store(JavaUITextEditFocusHook::hook() == 0, std::memory_order_release);
        } catch (...) {
            mFocusHookInstalled.store(false, std::memory_order_release);
        }
    }
    if (!ok) uninstall(); // half a set is of no use
    return ok;
}

bool ContainerBridge::uninstall() noexcept {
    mShutdown.store(true, std::memory_order_release);
    {
        std::lock_guard lock(mMutex);
        mActiveController = nullptr;
        mFocusedTextEdit  = nullptr;
        mHoveredSlot      = {};
        mHoveredTooltipLines.clear();
        mPendingActions.clear();
        mPlanner.reset();
    }

    // Wait for any in-flight hook callbacks before unhooking outside locks (UAF prevention).
    for (int i = 0; i < 200 && mInFlight.load(std::memory_order_acquire) > 0; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    // A hook counts as gone only when it really was removed.
    bool ok     = true;
    auto remove = [&ok](bool installed, auto unhook) {
        if (!installed) return false;
        try {
            if (unhook()) return false;
        } catch (...) {
        }
        ok = false;
        return true;
    };
    mFocusHookInstalled.store(remove(mFocusHookInstalled, [] { return JavaUITextEditFocusHook::unhook(); }));
    mHookInstalled[4] = remove(mHookInstalled[4], [] { return JavaUIContainerUnhoverHook::unhook(); });
    mHookInstalled[3] = remove(mHookInstalled[3], [] { return JavaUIContainerHoverHook::unhook(); });
    mHookInstalled[2] = remove(mHookInstalled[2], [] { return JavaUIContainerTickHook::unhook(); });
    mHookInstalled[1] = remove(mHookInstalled[1], [] { return JavaUIContainerLeaveHook::unhook(); });
    mHookInstalled[0] = remove(mHookInstalled[0], [] { return JavaUIContainerOpenHook::unhook(); });
    return ok;
}

void ContainerBridge::updateConfig(ContainerModuleConfig const& cfg) noexcept {
    {
        std::lock_guard lock(mMutex);
        mConfig = cfg;
    }
    refreshKeybinds();
}

void ContainerBridge::onExitLevel() noexcept {
    std::lock_guard lock(mMutex);
    mActiveController = nullptr;
    mFocusedTextEdit  = nullptr;
    mHoveredSlot      = {};
    mHasHoveredItem   = false;
    mHasCursorItem    = false;
    mHoveredTooltipLines.clear();
    mPendingActions.clear();
    mPlanner.reset();
}

bool ContainerBridge::isContainerOpen() const noexcept {
    std::lock_guard lock(mMutex);
    return mActiveController != nullptr;
}

bool ContainerBridge::shouldShowVanillaCloseButton() const noexcept {
    std::lock_guard lock(mMutex);
    if (mShutdown.load(std::memory_order_acquire)) return true;
    return !(mConfig.enabled && mConfig.javaLayoutPack);
}

TooltipAction ContainerBridge::getCurrentTooltip(ScreenController const* screen, TooltipData& out) const {
    std::lock_guard lock(mMutex);
    auto action = tooltipAction(
        mConfig.enabled && mConfig.javaTooltip, screen && screen == mActiveController,
        mHoveredSlot.valid(), mHasCursorItem, !mHoveredTooltipLines.empty()
    );
    if (action == TooltipAction::Draw) out.lines = mHoveredTooltipLines;
    else if (action == TooltipAction::Hide && !mHoveredTooltipLines.empty()) out.lines.push_back(mHoveredTooltipLines.front());
    return action;
}

void ContainerBridge::onControllerOpen(ContainerScreenController* ctrl) noexcept {
    if (mShutdown.load(std::memory_order_acquire) || !ctrl) return;
    {
        std::lock_guard lock(mMutex);
        mActiveController = ctrl;
        mFocusedTextEdit  = nullptr;
        mHoveredSlot      = {};
        mHasHoveredItem   = false;
        mHasCursorItem    = false;
        mHoveredTooltipLines.clear();
        mPendingActions.clear();
        mPlanner.reset();
    }
    refreshKeybinds();

    // Bind dynamic close-button visibility onto the newly opened container controller.
    try {
        ctrl->bindBool(
            ::StringHash("#javaui_show_vanilla_close_button"),
            []() -> bool { return ContainerBridge::instance().shouldShowVanillaCloseButton(); },
            []() -> bool { return true; }
        );
    } catch (...) {
    }
}

void ContainerBridge::onControllerLeave(ContainerScreenController* ctrl) noexcept {
    std::lock_guard lock(mMutex);
    if (mActiveController == ctrl) {
        mActiveController = nullptr;
        mFocusedTextEdit  = nullptr;
        mHoveredSlot      = {};
        mHasHoveredItem   = false;
        mHasCursorItem    = false;
        mHoveredTooltipLines.clear();
        mPendingActions.clear();
        mPlanner.reset();
    }
}

void ContainerBridge::onSlotHovered(ContainerScreenController* ctrl, std::string const& collection, int index) noexcept {
    if (mShutdown.load(std::memory_order_acquire) || !ctrl) return;
    {
        std::lock_guard lock(mMutex);
        mActiveController = ctrl;
        SlotRef next{collection, index};
        if (!(mHoveredSlot == next)) {
            mHasHoveredItem = false;
            mHoveredTooltipLines.clear();
        }
        mHoveredSlot = std::move(next);
    }
    refreshHoveredTooltip(*ctrl);
}

void ContainerBridge::onSlotUnhovered(ContainerScreenController* ctrl, std::string const& collection, int index) noexcept {
    std::lock_guard lock(mMutex);
    if (mActiveController != ctrl) return;
    if (mHoveredSlot.collection == collection && mHoveredSlot.index == index) {
        mHoveredSlot    = {};
        mHasHoveredItem = false;
        mHoveredTooltipLines.clear();
    }
}

void ContainerBridge::onTextEditFocus(void const* component, bool focused) noexcept {
    std::lock_guard lock(mMutex);
    if (focused) {
        mFocusedTextEdit = component;
    } else if (mFocusedTextEdit == component) {
        mFocusedTextEdit = nullptr;
    }
}

void ContainerBridge::refreshHoveredTooltip(ContainerScreenController& ctrl) noexcept {
    SlotRef hovered;
    bool    advTooltips = false;
    {
        std::lock_guard lock(mMutex);
        hovered     = mHoveredSlot;
        advTooltips = mConfig.showAdvancedTooltips;
    }

    bool                     hasCursor  = false;
    bool                     hasHovered = false;
    std::vector<std::string> lines;

    try {
        auto const& cursorSlot = ContainerScreenController::mCursorSlotData();
        auto const& cursorItem = ctrl._getItemStack(llcompat::raw(cursorSlot.mCollectionName), cursorSlot.mCollectionIndex);
        hasCursor              = !cursorItem.isNull() && cursorItem.mCount > 0;
    } catch (...) {
    }

    if (hovered.valid()) {
        try {
            auto const& item = ctrl._getItemStack(hovered.collection, hovered.index);
            if (!item.isNull() && item.mCount > 0) {
                hasHovered = true;
                std::string rawHover;
                auto        ciRef = ll::service::getClientInstance();
                if (ciRef) {
                    if (auto* level = ciRef->getLocalPlayer() ? &ciRef->getLocalPlayer()->getLevel() : nullptr) {
                        auto redact = item.getFormattedHovertext(*level, false);
                        rawHover    = redact.mUnredactedString;
                    }
                }
                if (rawHover.empty()) {
                    rawHover = item.getHoverName();
                }
                lines = splitHoverTextLines(rawHover);
                if (lines.empty()) {
                    std::string nm = item.getName();
                    if (!nm.empty()) lines.push_back(std::move(nm));
                }
                if (advTooltips) {
                    short const dmg = item.getDamageValue();
                    if (dmg > 0) {
                        lines.push_back("\xC2\xA7" "7Damage: " + std::to_string(dmg));
                    }
                    std::string const rawId = item.getRawNameId();
                    if (!rawId.empty()) {
                        lines.push_back("\xC2\xA7" "8minecraft:" + rawId);
                    }
                }
            }
        } catch (...) {
        }
    }

    std::lock_guard lock(mMutex);
    if (mActiveController == &ctrl && mHoveredSlot == hovered) {
        mHasCursorItem       = hasCursor;
        mHasHoveredItem      = hasHovered;
        mHoveredTooltipLines = std::move(lines);
    }
}

void ContainerBridge::onControllerTick(ContainerScreenController* ctrl) noexcept {
    if (mShutdown.load(std::memory_order_acquire) || !ctrl) return;

    std::vector<InventoryShortcutAction> todo;
    {
        std::lock_guard lock(mMutex);
        if (mActiveController != ctrl) {
            mActiveController = ctrl;
            mHoveredSlot = {};
            mHoveredTooltipLines.clear();
            mHasCursorItem = mHasHoveredItem = false;
        }
        todo.swap(mPendingActions);
    }

    for (auto const& act : todo) {
        executeActionOnController(*ctrl, act);
    }
    refreshHoveredTooltip(*ctrl);
}

bool ContainerBridge::handleKeyDown(int vkCode, bool ctrlDown, bool shiftDown) noexcept {
    if (mShutdown.load(std::memory_order_acquire)) return false;
    std::lock_guard lock(mMutex);
    if (!mActiveController || mFocusedTextEdit) return false; // typing: let the text box have the key

    auto act = mPlanner.onKeyDown(vkCode, ctrlDown, shiftDown, mHoveredSlot, mHasHoveredItem, mHasCursorItem, mConfig, mKeybinds);
    if (act.kind == InventoryActionKind::None) return false;

    mPendingActions.push_back(std::move(act));
    return true;
}

bool ContainerBridge::handleMouseLeftDown(double nowSec, bool shiftDown) noexcept {
    if (mShutdown.load(std::memory_order_acquire)) return false;
    std::lock_guard lock(mMutex);
    if (!mActiveController) return false;

    auto act = mPlanner.onLeftClick(nowSec, shiftDown, mHoveredSlot, mHasHoveredItem, mHasCursorItem, mConfig);
    if (act.kind == InventoryActionKind::None) return false;

    mPendingActions.push_back(std::move(act));
    return true;
}

void ContainerBridge::executeActionOnController(
    ContainerScreenController&     ctrl,
    InventoryShortcutAction const& act
) noexcept {
    try {
        auto mgr = ctrl.mContainerManagerController.get();
        if (!mgr || !act.targetSlot.valid() || !isShortcutCollection(act.targetSlot.collection)) return;
        bool const isSwap = act.kind == InventoryActionKind::SwapWithHotbar || act.kind == InventoryActionKind::SwapWithOffhand;
        if (isSwap && !isSwapTargetCollection(act.targetSlot.collection)) return;

        switch (act.kind) {
        case InventoryActionKind::SwapWithHotbar: {
            if (act.hotbarSlot < 0 || act.hotbarSlot > 8) return;
            SlotData src(act.targetSlot.collection, act.targetSlot.index);
            SlotData dst("hotbar_items", act.hotbarSlot);
            mgr->handleSwap(src, dst);
            break;
        }
        case InventoryActionKind::SwapWithOffhand: {
            SlotData src(act.targetSlot.collection, act.targetSlot.index);
            SlotData dst("offhand_items", 0);
            mgr->handleSwap(src, dst);
            break;
        }
        case InventoryActionKind::DropOne: {
            invokeDropItem(ctrl, act.targetSlot.collection, act.targetSlot.index, 1);
            break;
        }
        case InventoryActionKind::DropStack: {
            auto const& item = ctrl._getItemStack(act.targetSlot.collection, act.targetSlot.index);
            if (item.isNull() || item.mCount == 0) return;
            invokeDropItem(ctrl, act.targetSlot.collection, act.targetSlot.index, static_cast<int>(item.mCount));
            break;
        }
        case InventoryActionKind::GatherToCursor: {
            ctrl._handleAddAllToCursor(act.targetSlot.collection, act.targetSlot.index);
            break;
        }
        case InventoryActionKind::BulkQuickMoveSame: {
            // Move all matching items within the same container collection via official auto-place.
            auto const& targetItem = ctrl._getItemStack(act.targetSlot.collection, act.targetSlot.index);
            if (targetItem.isNull() || targetItem.mCount == 0) return;
            // A copy: the slot is emptied on the way. Java compares the components as well (enchantments, name).
            ItemStack const want = targetItem;

            auto const& containers = llcompat::raw(mgr->mContainers);
            auto        it         = containers.find(act.targetSlot.collection);
            if (it == containers.end() || !it->second) return;
            auto model = static_cast<std::weak_ptr<ContainerModel> const&>(it->second->mContainerModel).lock();
            if (!model) return;
            int const size = model->getContainerSize();
            for (int i = 0; i < size; ++i) {
                auto const& cur = ctrl._getItemStack(act.targetSlot.collection, i);
                if (!cur.isNull() && cur.mCount > 0 && cur.getRawNameId() == want.getRawNameId()
                    && cur.getDamageValue() == want.getDamageValue() && cur.hasSameUserData(want)) {
                    ctrl._handleAutoPlace(static_cast<int>(cur.mCount), act.targetSlot.collection, i);
                }
            }
            break;
        }
        case InventoryActionKind::None:
        default: break;
        }
    } catch (...) {
    }
}

} // namespace javaui::mod
