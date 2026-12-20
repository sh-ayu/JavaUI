#pragma once

#include "ui/IRenderer.h"

#include <string>
#include <string_view>
#include <vector>

namespace javaui {

struct TooltipData {
    std::vector<std::string> lines;
    float                    cursorX = 0.0f;
    float                    cursorY = 0.0f;
};

enum class TooltipAction { Vanilla, Hide, Draw };

// A slot with a carried stack intentionally has no tooltip. Unrelated controls
// and disabled features always retain Bedrock's rendering.
constexpr TooltipAction tooltipAction(bool enabled, bool sameController, bool slot, bool carried, bool hasLines) {
    if (!enabled || !sameController || !slot) return TooltipAction::Vanilla;
    if (carried) return TooltipAction::Hide;
    return hasLines ? TooltipAction::Draw : TooltipAction::Vanilla;
}

bool matchesTooltipTitle(std::string_view label, std::string_view title);

struct TooltipPass {
    void const* context = nullptr;
    void const* owner = nullptr;

    TooltipAction route(void const* ctx, void const* control, TooltipAction action) const noexcept {
        if (!context || context != ctx || !control) return TooltipAction::Vanilla;
        if (owner) return owner == control ? TooltipAction::Hide : TooltipAction::Vanilla;
        return action;
    }
};

struct TooltipLayout {
    ui::Rect box;
    float    lineHeight   = 10.0f;
    float    titleGap     = 2.0f; // Java inserts a 2px gap after line 0 (item title)
    float    paddingX     = 3.0f; // Java: background spans text +-3px (1px frame included)
    float    paddingY     = 3.0f;
    bool     valid        = false;
};

// Splits Bedrock formatted hovertext into tooltip lines (preserving § color codes).
std::vector<std::string> splitHoverTextLines(std::string_view hoverText);

// Computes canonical Java tooltip bounding box with smart right-to-left flip at screen edges.
TooltipLayout computeTooltipLayout(
    TooltipData const& data,
    ui::IRenderer&     r,
    float              screenW,
    float              screenH,
    float              textScale = 1.0f
);

} // namespace javaui
