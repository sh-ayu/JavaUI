#pragma once

#include "core/JavaUIConfig.h"
#include <algorithm>
#include <array>
#include <memory>

namespace javaui {

template <class Control, class Access>
class HudControlCache {
    using Ptr = std::shared_ptr<Control>;
    struct Widget {
        char const* name;
        bool HudModuleConfig::* option;
    };
    static constexpr Widget widgets[] = {
        {"mob_effects_renderer", &HudModuleConfig::javaStatusEffects},
        {"sidebar", &HudModuleConfig::javaScoreboard},
        {"heart_rend", &HudModuleConfig::javaStatusBars},
        {"armor_rend", &HudModuleConfig::javaStatusBars},
        {"hunger_rend", &HudModuleConfig::javaStatusBars},
        {"bubbles_rend_0", &HudModuleConfig::javaStatusBars},
        {"bubbles_rend_1", &HudModuleConfig::javaStatusBars},
    };
    std::weak_ptr<Control> lastRoot;
    std::array<std::weak_ptr<Control>, std::size(widgets)> slots{};

    static bool attached(Ptr node, Ptr const& root) {
        // A pack can replace a subtree while the old nodes still point at their parents.
        for (int depth = 0; depth < 128 && node; ++depth) {
            if (node == root) return true;
            auto parent = Access::parent(*node);
            if (!parent) return false;
            auto const& children = Access::children(*parent);
            if (std::find(children.begin(), children.end(), node) == children.end()) return false;
            node = std::move(parent);
        }
        return false;
    }

public:
    template <class Lookup>
    void apply(Ptr const& root, bool enabled, HudModuleConfig const& cfg, Lookup lookup) noexcept {
        if (!root || lastRoot.lock() != root) {
            slots = {};
            lastRoot = root;
        }
        for (size_t i = 0; i < slots.size(); ++i) {
            auto& slot = slots[i];
            auto const [name, option] = widgets[i];
            try {
                if (!cfg.cacheControls) {
                    slot.reset();
                    if (auto ctrl = lookup(name)) Access::setVisible(*ctrl, !(enabled && cfg.enabled && cfg.*option));
                    continue;
                }
                auto ctrl = slot.lock();
                if (!ctrl || Access::name(*ctrl) != name || !attached(ctrl, root)) {
                    slot.reset();
                    ctrl = lookup(name);
                    if (!ctrl) continue;
                    // The engine lookup remains authoritative for unusual pack layouts.
                    if (root && Access::name(*ctrl) == name && attached(ctrl, root)) slot = ctrl;
                }
                Access::setVisible(*ctrl, !(enabled && cfg.enabled && cfg.*option));
            } catch (...) {
                slot.reset();
            }
        }
    }
};

} // namespace javaui
