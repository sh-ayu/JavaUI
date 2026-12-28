#pragma once

// Bedrock asks questions while a server is being joined, and the join waits for the answer:
//  - "do you trust this server?" is a screen of its own ("modal_screen");
//  - "this server requires resource packs" is a dialog inside the progress screen, made by its control
//    "popup_dialog_factory".
// Java's connecting screen covers Bedrock's progress screen, so it must leave room for both. No game types here:
// Access describes a control (name, children, isVisible, setVisible), which keeps this unit tested.

#include <algorithm>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace javaui {

// Screens that only exist to ask the player something. Never covered, whatever JavaUI is waiting for.
inline bool isDialogScreenName(std::string_view name) noexcept {
    name = name.substr(0, name.find(' ')); // "<screen> - <detail>"
    if (auto const dot = name.rfind('.'); dot != std::string_view::npos) name.remove_prefix(dot + 1);
    return name == "modal_screen" || name.ends_with("_modal_screen") || name == "ip_safety_screen"
        || name == "online_safety_screen" || name == "user_confirm_dialog_screen";
}

inline bool likelyJoinCancel(double now, double input, double disconnect, bool packet) noexcept {
    // A missing disconnect packet alone is not evidence of a deliberate cancellation.
    return !packet && input > disconnect && now >= input && now - input <= 2.0;
}

inline constexpr std::string_view kPopupFactoryName = "popup_dialog_factory";

template <class Node, class Access>
class ProgressPanelHider {
public:
    // A dialog is open in the screen.
    bool hasPopup(Node& root) const {
        int budget = kMaxNodes;
        return any(
            root,
            [](Node& node) {
                std::string_view const name = Access::name(node);
                if (name == kPopupFactoryName) {
                    auto const& children = Access::children(node);
                    return std::any_of(children.begin(), children.end(), [](auto const& c) { return c && Access::isVisible(*c); });
                }
                // Bedrock puts the dialog next to the factory (seen on Android as "popup_dialog").
                return name == "popup_dialog" || name == "middle_button" || name == "bottom_button" || name.find("resource_pack_download") != std::string_view::npos;
            },
            budget, 0, true
        );
    }

    // Something of the size of a dialog appeared beside the way to the factory since hide() was first called.
    bool hasNewPart(std::shared_ptr<Node> const& root) const {
        if (!root || mRoot.lock() != root || mKnown.empty()) return false;
        std::vector<Node*> path;
        int                budget = kMaxNodes;
        if (!findPath(*root, path, budget)) return false;
        for (Node* const node : path) {
            for (auto const& child : Access::children(*node)) {
                if (child && Access::isVisible(*child) && !contains(mKnown, child.get()) && count(*child) >= 4) return true;
            }
        }
        return false;
    }

    // Hides everything but the way to the factory and an open dialog. False, with nothing hidden, when the screen has none.
    bool hide(std::shared_ptr<Node> const& root) {
        if (!root) return false;
        bool const first = mRoot.lock() != root;
        if (first) {
            if (auto previous = mRoot.lock()) restore(*previous);
            mHidden.clear();
            mKnown.clear();
            mRoot = root;
        }
        std::vector<Node*> path;
        int                budget = kMaxNodes;
        if (!findPath(*root, path, budget)) {
            restore(*root);
            return false;
        }
        for (std::size_t i = 0; i + 1 < path.size(); ++i) {
            for (auto const& child : Access::children(*path[i])) {
                if (!child) continue;
                if (first) mKnown.push_back(child.get());
                if (child.get() == path[i + 1] || !Access::isVisible(*child) || hasPopup(*child)) continue;
                Access::setVisible(*child, false);
                if (!contains(mHidden, child.get())) mHidden.push_back(child.get());
            }
        }
        return true;
    }

    // Shows again what hide() has hidden, as far as it still exists.
    void restore(Node& root) {
        if (mRoot.lock().get() != &root || mHidden.empty()) return;
        int budget = kMaxNodes;
        any(
            root,
            [this](Node& node) {
                if (contains(mHidden, &node)) Access::setVisible(node, true);
                return false;
            },
            budget
        );
        mHidden.clear();
    }

private:
    static constexpr int         kMaxNodes = 8192;
    static constexpr std::size_t kMaxDepth = 48;

    static bool contains(std::vector<Node const*> const& list, Node const* node) {
        return std::find(list.begin(), list.end(), node) != list.end();
    }

    template <class Match>
    static bool any(Node& node, Match const& match, int& budget, std::size_t depth = 0, bool visibleOnly = false) {
        if (visibleOnly && !Access::isVisible(node)) return false;
        if (depth > kMaxDepth || --budget < 0) return false;
        if (match(node)) return true;
        for (auto const& child : Access::children(node)) {
            if (child && any(*child, match, budget, depth + 1, visibleOnly)) return true;
        }
        return false;
    }

    static int count(Node& node) {
        int budget = kMaxNodes;
        any(node, [](Node&) { return false; }, budget);
        return kMaxNodes - std::max(budget, 0);
    }

    static bool findPath(Node& node, std::vector<Node*>& path, int& budget) {
        if (path.size() > kMaxDepth || --budget < 0) return false;
        path.push_back(&node);
        if (std::string_view(Access::name(node)) == kPopupFactoryName) return true;
        for (auto const& child : Access::children(node)) {
            if (child && findPath(*child, path, budget)) return true;
        }
        path.pop_back();
        return false;
    }

    std::weak_ptr<Node> mRoot; // a new screen may get the address of an old one
    // Compared only, never dereferenced: the controls belong to Bedrock.
    std::vector<Node const*> mHidden;
    std::vector<Node const*> mKnown; // the children beside the way to the factory when the screen was first hidden
};

} // namespace javaui
