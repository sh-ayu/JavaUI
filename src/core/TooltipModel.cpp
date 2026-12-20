#include "core/TooltipModel.h"

#include "core/JavaTheme.h"

#include <algorithm>
#include <cmath>

namespace javaui {

std::vector<std::string> splitHoverTextLines(std::string_view hoverText) {
    std::vector<std::string> lines;
    size_t                   start = 0;
    while (start <= hoverText.size()) {
        size_t nl = hoverText.find('\n', start);
        std::string_view seg = (nl == std::string_view::npos) ? hoverText.substr(start) : hoverText.substr(start, nl - start);
        if (!seg.empty() && seg.back() == '\r') seg.remove_suffix(1);
        if (!seg.empty()) {
            lines.emplace_back(seg);
        }
        if (nl == std::string_view::npos) break;
        start = nl + 1;
    }
    return lines;
}

bool matchesTooltipTitle(std::string_view label, std::string_view title) {
    return stripMcFormatting(label.substr(0, label.find_first_of("\r\n"))) == stripMcFormatting(title);
}

TooltipLayout computeTooltipLayout(
    TooltipData const& data,
    ui::IRenderer&     r,
    float              screenW,
    float              screenH,
    float              textScale
) {
    TooltipLayout lay{};
    if (data.lines.empty()) return lay;

    float maxW = 0.0f;
    for (auto const& line : data.lines) {
        maxW = std::max(maxW, r.measureText(stripMcFormatting(line), textScale));
    }

    lay.lineHeight = std::round(10.0f * textScale);
    lay.paddingX   = 3.0f;
    lay.paddingY   = 3.0f;
    lay.titleGap   = (data.lines.size() > 1) ? 2.0f : 0.0f;

    // Java ClientTextTooltip: text block height is 8 for a single line, otherwise 10 per line
    // (the 2px title gap replaces the last line's trailing 2px).
    size_t const n     = data.lines.size();
    float const  textW = std::ceil(maxW);
    float const  textH = (n == 1) ? std::round(8.0f * textScale) : lay.lineHeight * static_cast<float>(n);

    // Java DefaultTooltipPositioner: (mouse + 12, mouse - 12); flip left by 24 + width when it would
    // overflow the right edge (min x 4); push up so the bottom keeps 3px from the screen edge.
    float x = std::floor(data.cursorX + 12.0f);
    float y = std::floor(data.cursorY - 12.0f);
    if (x + textW > screenW) x = std::max(x - 24.0f - textW, 4.0f);
    if (y + textH + 3.0f > screenH) y = std::floor(screenH - textH - 3.0f);

    float const boxW = textW + lay.paddingX * 2.0f;
    float const boxH = textH + lay.paddingY * 2.0f;
    // Reserve the outer one-pixel frame even when the cursor touches an edge.
    x = std::clamp(x - lay.paddingX, 1.0f, std::max(1.0f, screenW - boxW - 1.0f));
    y = std::clamp(y - lay.paddingY, 1.0f, std::max(1.0f, screenH - boxH - 1.0f));
    lay.box   = ui::Rect::xywh(x, y, boxW, boxH);
    lay.valid = true;
    return lay;
}

} // namespace javaui
