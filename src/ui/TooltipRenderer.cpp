#include "ui/TooltipRenderer.h"

#include "core/JavaTheme.h"
#include "ui/JavaWidgets.h"

namespace javaui::ui {

bool renderJavaTooltip(
    IRenderer&         r,
    TooltipData const& data,
    UiStyle            style,
    float              screenW,
    float              screenH,
    float              textScale
) {
    TooltipLayout const lay = computeTooltipLayout(data, r, screenW, screenH, textScale);
    if (!lay.valid) return false;

    auto const& pal = getJavaPalette(style);
    Rect const& b   = lay.box;

    // Canonical Java Edition tooltip shape: cut-corner outer dark fill (#100010)
    r.fillRect(Rect(b.x0, b.y0 - 1.0f, b.x1, b.y0), pal.tooltipBg);
    r.fillRect(Rect(b.x0, b.y1, b.x1, b.y1 + 1.0f), pal.tooltipBg);
    r.fillRect(Rect(b.x0 - 1.0f, b.y0, b.x1 + 1.0f, b.y1), pal.tooltipBg);

    // Canonical Java purple gradient inner 1px frame (#5000FF top -> #28007F bottom)
    r.fillRect(Rect(b.x0, b.y0, b.x1, b.y0 + 1.0f), pal.tooltipBorderTop);
    r.fillRect(Rect(b.x0, b.y1 - 1.0f, b.x1, b.y1), pal.tooltipBorderBottom);
    r.fillVerticalGradient(Rect(b.x0, b.y0 + 1.0f, b.x0 + 1.0f, b.y1 - 1.0f), pal.tooltipBorderTop, pal.tooltipBorderBottom, 8);
    r.fillVerticalGradient(Rect(b.x1 - 1.0f, b.y0 + 1.0f, b.x1, b.y1 - 1.0f), pal.tooltipBorderTop, pal.tooltipBorderBottom, 8);

    // Formatted text lines with 2px title gap after line 0
    float y = b.y0 + lay.paddingY;
    for (size_t i = 0; i < data.lines.size(); ++i) {
        Color const defCol = (i == 0) ? Color::fromHex(0xFFFFFF) : Color::fromHex(0xAAAAAA);
        drawFormattedText(
            r,
            Rect::xywh(b.x0 + lay.paddingX, y, b.width() - lay.paddingX * 2.0f + 2.0f, 9.0f * textScale),
            data.lines[i],
            defCol,
            textScale,
            TextAlign::Left,
            true
        );
        y += lay.lineHeight;
        if (i == 0) y += lay.titleGap;
    }
    return true;
}

} // namespace javaui::ui
