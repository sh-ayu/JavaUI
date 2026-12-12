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
