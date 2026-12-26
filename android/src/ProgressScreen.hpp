// Bedrock's loading screens also ask questions ("This server requires resource packs"): a factory control in them,
// "popup_dialog_factory", gets the dialog as a child. While Java's loading screen covers Bedrock's, everything but the
// way to that control is hidden, so that a dialog can appear, be noticed and be answered. Host tested.
#pragma once

#include "GameState.hpp"

#include <algorithm>
#include <string_view>
#include <vector>

namespace javaui::android::state {

inline constexpr std::string_view kPopupFactory = "popup_dialog_factory";

// Calls visit(control, name) for every control below and including root until it returns true. Bounded.
template <class Visit>
bool walkControls(void* root, Visit&& visit, int& budget, int depth = 0) {
    std::string_view name;
    if (!plausible(root) || depth > 48 || --budget < 0
        || !viewString(static_cast<std::byte const*>(root) + kControlName, name)) {
        return false;
    }
    if (visit(root, name)) return true;
    auto const children = readVector(root, kControlChildren, 16, 4096);
    for (std::size_t i = 0; i < children.count; ++i) {
        if (walkControls(load<void*>(children.data, i * 16), visit, budget, depth + 1)) return true;
    }
    return false;
}
inline constexpr int kMaxControls = 8192;

inline bool hasPopup(void* root) {
    int budget = kMaxControls;
    return walkControls(
        root,
        [](void* control, std::string_view name) {
            return name == kPopupFactory ? readVector(control, kControlChildren, 16, 4096).count > 0
                                         : name.starts_with("resource_pack_download_");
        },
        budget
    );
}

class ProgressHider {
public:
    // Hides the screen except for the way to the popup factory. False (and nothing hidden) when there is none.
    bool hide(void* root) {
        if (root != mRoot) mHidden.clear(); // another screen: the old controls are gone
        mRoot = root;
        std::vector<void*> path;
        int                budget = kMaxControls;
        if (!findPath(root, path, budget)) {
            restore(root);
            return false;
        }
        for (std::size_t i = 0; i + 1 < path.size(); ++i) {
            auto const children = readVector(path[i], kControlChildren, 16, 4096);
            for (std::size_t c = 0; c < children.count; ++c) {
                void* const child = load<void*>(children.data, c * 16);
                if (!plausible(child) || child == path[i + 1] || !isVisible(child)) continue;
                setControlHidden(child, true);
                if (std::find(mHidden.begin(), mHidden.end(), child) == mHidden.end()) mHidden.push_back(child);
            }
        }
        return true;
    }
    // Shows again what hide() has hidden, as far as it still exists.
    void restore(void* root) {
        if (mHidden.empty()) return;
        int budget = kMaxControls;
        walkControls(
            root,
            [this](void* control, std::string_view) {
                if (std::find(mHidden.begin(), mHidden.end(), control) != mHidden.end()) setControlHidden(control, false);
                return false;
            },
            budget
        );
        mHidden.clear();
    }

private:
    static bool isVisible(void* control) {
        return (load<std::uint16_t>(control, kControlFlags) & kControlVisible) == kControlVisible;
    }
    static bool findPath(void* control, std::vector<void*>& path, int& budget) {
        std::string_view name;
        if (!plausible(control) || path.size() > 48 || --budget < 0
            || !viewString(static_cast<std::byte const*>(control) + kControlName, name)) {
            return false;
        }
        path.push_back(control);
        if (name == kPopupFactory) return true;
        auto const children = readVector(control, kControlChildren, 16, 4096);
        for (std::size_t i = 0; i < children.count; ++i) {
            if (findPath(load<void*>(children.data, i * 16), path, budget)) return true;
        }
        path.pop_back();
        return false;
    }

    void*              mRoot = nullptr;
    std::vector<void*> mHidden;
};

} // namespace javaui::android::state
