#include "ui/JavaWidgets.h"

#include <algorithm>
#include <cmath>

namespace javaui::ui {
namespace {

void drawClassicDirtTiles(IRenderer& r, Rect const& area, float darken) {
    // Procedural dirt-like checkered pixel tone (zero Mojang assets bundled).
    constexpr float kTile = 32.0f;
    Color const     base  = Color::fromHex(0x4A3628, 0.96f).darkened(darken);
    Color const     alt   = Color::fromHex(0x3F2D21, 0.96f).darkened(darken);
    Color const     speck = Color::fromHex(0x5A4332, 0.35f).darkened(darken);
    r.fillRect(area, base);
    int const cols = static_cast<int>(std::ceil(area.width() / kTile));
    int const rows = static_cast<int>(std::ceil(area.height() / kTile));
    for (int gy = 0; gy < rows; ++gy) {
        for (int gx = 0; gx < cols; ++gx) {
            float const x = area.x0 + static_cast<float>(gx) * kTile;
            float const y = area.y0 + static_cast<float>(gy) * kTile;
            if (((gx + gy) & 1) == 1) {
                r.fillRect(Rect::xywh(x, y, std::min(kTile, area.x1 - x), std::min(kTile, area.y1 - y)), alt);
            }
            if (((gx * 7 + gy * 13) % 5) == 0) {
                r.fillRect(Rect::xywh(x + 6.0f, y + 10.0f, 6.0f, 6.0f), speck);
            }
        }
    }
}

// Java 1.20.4 options_background: 16px dirt drawn as 32px tiles, tinted 0x404040 (menus) / 0x202020 (lists).
// Uses Bedrock's own built-in dirt texture (nothing bundled); falls back to the procedural tiles.
constexpr uint32_t kDirtMenuTint = 0x404040;
constexpr uint32_t kDirtListTint = 0x202020;

void drawDirtBackground(IRenderer& r, Rect const& area, uint32_t tint, float fallbackDarken) {
    if (!r.drawVanillaTextureTiled("textures/blocks/dirt", area, 32.0f, Color::fromHex(tint))) {
        drawClassicDirtTiles(r, area, fallbackDarken);
    }
}

double gWidgetClockSec = 0.0;

// Java AbstractWidget.renderScrollingString: text centered between minX..maxX when it fits; otherwise it is
// scissored to the widget and slides from the left edge to the right edge and back (sine ease, period
// max(overflow * 0.5, 3) seconds). Vertical position: (minY + maxY - 9) / 2 + 1.
void drawScrollingString(IRenderer& r, Rect const& widget, float inset, std::string_view text, Color const& color) {
    float const minX  = widget.x0 + inset;
    float const maxX  = widget.x1 - inset;
    float const textW = r.measureText(text, 1.0f);
    float const availW = maxX - minX;
    float const textY = std::floor((widget.y0 + widget.y1 - 9.0f) * 0.5f) + 1.0f;
    if (textW > availW) {
        double const overflow = static_cast<double>(textW - availW);
        double const period   = std::max(overflow * 0.5, 3.0);
        constexpr double kPi  = 3.141592653589793;
        double const phase    = std::sin(kPi / 2.0 * std::cos(2.0 * kPi * gWidgetClockSec / period)) / 2.0 + 0.5;
        double const offset   = phase * overflow;
        float const  x        = minX - static_cast<float>(static_cast<int>(offset));
        r.pushClip(Rect(minX, widget.y0, maxX, widget.y1));
        r.drawText(Rect::xywh(x, textY, textW + 4.0f, 9.0f), text, color, 1.0f, TextAlign::Left, true);
        r.popClip();
        return;
    }
    r.drawText(Rect(minX, textY, maxX, textY + 9.0f), text, color, 1.0f, TextAlign::Center, true);
}

} // namespace

void setWidgetClockSec(double nowSec) noexcept { gWidgetClockSec = nowSec; }

void drawMenuBackdrop(
    IRenderer& r,
    UiStyle    style,
    float      screenW,
    float      screenH,
    bool       inGame,
    float      listTopY,
    float      listBottomY
) {
    auto const& pal = getJavaPalette(style);
    Rect const  full(0.0f, 0.0f, screenW, screenH);

    if (inGame) {
        r.fillVerticalGradient(full, pal.inGameBackdropTop, pal.inGameBackdropBottom, 6);
    } else if (pal.drawDirtPattern) {
        drawDirtBackground(r, full, kDirtMenuTint, 0.55f);
    } else {
        // 1.20.5+: translucent scrim over Bedrock's live 3D cubemap panorama
        r.fillVerticalGradient(full, pal.menuBackdropTop, pal.menuBackdropBottom, 6);
    }

    if (listTopY >= 0.0f && listBottomY > listTopY) {
        Rect const listArea(0.0f, listTopY, screenW, listBottomY);
        if (pal.drawDirtPattern && !inGame) {
            drawDirtBackground(r, listArea, kDirtListTint, 0.34f);
            // Classic 1.20.4 top/bottom fade shadows
            r.fillVerticalGradient(Rect(0.0f, listTopY, screenW, listTopY + 5.0f), Color(0, 0, 0, 0.78f), Color(0, 0, 0, 0.0f), 4);
            r.fillVerticalGradient(Rect(0.0f, listBottomY - 5.0f, screenW, listBottomY), Color(0, 0, 0, 0.0f), Color(0, 0, 0, 0.78f), 4);
        } else {
            // 1.20.5+: darkened list band + crisp horizontal header/footer separator lines
            r.fillRect(listArea, pal.listBackdrop);
            r.fillRect(Rect(0.0f, listTopY - 1.0f, screenW, listTopY), pal.separatorTop);
            r.fillRect(Rect(0.0f, listTopY, screenW, listTopY + 1.0f), pal.separatorBottom);
            r.fillRect(Rect(0.0f, listBottomY - 1.0f, screenW, listBottomY), pal.separatorBottom);
            r.fillRect(Rect(0.0f, listBottomY, screenW, listBottomY + 1.0f), pal.separatorTop);
        }
    }
}

void drawListBand(IRenderer& r, UiStyle style, Rect const& area) {
    auto const& pal = getJavaPalette(style);
    if (area.width() <= 0.0f || area.height() <= 0.0f) return;
    if (pal.drawDirtPattern) {
        drawDirtBackground(r, area, kDirtListTint, 0.34f);
        r.fillVerticalGradient(Rect(area.x0, area.y0, area.x1, area.y0 + 5.0f), Color(0, 0, 0, 0.78f), Color(0, 0, 0, 0.0f), 4);
        r.fillVerticalGradient(Rect(area.x0, area.y1 - 5.0f, area.x1, area.y1), Color(0, 0, 0, 0.0f), Color(0, 0, 0, 0.78f), 4);
        return;
    }
    r.fillRect(area, pal.listBackdrop);
    r.fillRect(Rect(area.x0, area.y0 - 1.0f, area.x1, area.y0), pal.separatorTop);
    r.fillRect(Rect(area.x0, area.y0, area.x1, area.y0 + 1.0f), pal.separatorBottom);
    r.fillRect(Rect(area.x0, area.y1 - 1.0f, area.x1, area.y1), pal.separatorBottom);
    r.fillRect(Rect(area.x0, area.y1, area.x1, area.y1 + 1.0f), pal.separatorTop);
}

void drawTransferArrow(IRenderer& r, Rect const& icon, TransferArrow kind, bool highlighted) {
    // The same 7x11-cell arrow as drawJoinArrowOverlay (Java's transferable_list sprites share the server list's
    // join arrow shape), pointing right; mirrored for "unselect" and turned for "move up / down". Select and
    // unselect use 2px cells (a 14x22 arrow), the move arrows 1px cells inside their 16x16 quarter.
    static constexpr char const* kRows[11] = {
        "DD     ", "DWD    ", "DWWD   ", "DWLWD  ", "DWLLWD ", "DWLLLMD", "DLLLMD ", "DLLMD  ", "DLMD   ", "DMD    ", "DD     ",
    };
    Color const outline = highlighted ? Color::fromHex(0x00073E) : Color::fromHex(0x1E1E1E);
    Color const light   = Color::fromHex(0xFCFFFF);
    Color const fill    = highlighted ? Color::fromHex(0x8892C9) : Color::fromHex(0xA0A0A0);
    Color const shade   = highlighted ? Color::fromHex(0x343E75) : Color::fromHex(0x4A4A4A);
    float const px      = icon.width() / 32.0f; // one icon pixel
    float       unit    = 2.0f * px;
    float       ox      = icon.x0 + 10.0f * px;
    float       oy      = icon.y0 + 5.0f * px;
    switch (kind) {
    case TransferArrow::Select: break;
    case TransferArrow::Unselect: ox = icon.x0 + 1.0f * px; break;
    case TransferArrow::MoveUp:
        unit = px;
        ox   = icon.x0 + 18.0f * px;
        oy   = icon.y0 + 4.0f * px;
        break;
    case TransferArrow::MoveDown:
        unit = px;
        ox   = icon.x0 + 18.0f * px;
        oy   = icon.y0 + 20.0f * px;
        break;
    }
    for (int row = 0; row < 11; ++row) {
        for (int col = 0; col < 7; ++col) {
            Color const* c = nullptr;
            switch (kRows[row][col]) {
            case 'D': c = &outline; break;
            case 'W': c = &light; break;
            case 'L': c = &fill; break;
            case 'M': c = &shade; break;
            default: break;
            }
            if (!c) continue;
            int cx = col;
            int cy = row;
            switch (kind) {
            case TransferArrow::Select: break;
            case TransferArrow::Unselect: cx = 6 - col; break;
            case TransferArrow::MoveUp:
                cx = row;
                cy = 6 - col;
                break;
            case TransferArrow::MoveDown:
                cx = row;
                cy = col;
                break;
            }
            r.fillRect(Rect::xywh(ox + static_cast<float>(cx) * unit, oy + static_cast<float>(cy) * unit, unit, unit), *c);
        }
    }
}

void drawJavaButton(
    IRenderer&       r,
    UiStyle          style,
    Rect const&      rect,
    std::string_view label,
    bool             hovered,
    bool             enabled
) {
    auto const& pal = getJavaPalette(style);

    // Outer 1px border (1.20.5+ highlights border pure white on hover)
    Color const outer = (!enabled) ? pal.btnOuterBorder : (hovered ? pal.btnHoverOutline : pal.btnOuterBorder);
    r.fillRect(rect, outer);

    Rect const inner = rect.inset(1.0f);
    if (!enabled) {
        r.fillRect(inner, pal.btnFaceDisabled);
    } else {
        Color const face   = hovered ? pal.btnFaceHover : pal.btnFace;
        Color const light  = hovered ? pal.btnBevelLightHover : pal.btnBevelLight;
        Color const shadow = hovered ? pal.btnBevelShadowHover : pal.btnBevelShadow;

        r.fillRect(inner, face);
        // Subtle Java stone top-left bevel highlight & bottom-right 2px shadow
        r.fillRect(Rect(inner.x0, inner.y0, inner.x1, inner.y0 + 1.0f), light);
        r.fillRect(Rect(inner.x0, inner.y0, inner.x0 + 1.0f, inner.y1 - 1.0f), light);
        r.fillRect(Rect(inner.x0, inner.y1 - 2.0f, inner.x1, inner.y1), shadow);
        r.fillRect(Rect(inner.x1 - 1.0f, inner.y0 + 1.0f, inner.x1, inner.y1), shadow);
    }

    Color const textCol = !enabled ? pal.textDisabled : (hovered ? pal.textHover : pal.textNormal);
    drawScrollingString(r, rect, 2.0f, label, textCol);
}

void drawJavaSlider(
    IRenderer&       r,
    UiStyle          style,
    Rect const&      rect,
    std::string_view label,
    float            normalized01,
    bool             hovered,
    bool             enabled
) {
    auto const& pal = getJavaPalette(style);
    float const t   = std::clamp(normalized01, 0.0f, 1.0f);

    // Track border + dark interior
    Color const trackOutline = (enabled && hovered) ? pal.btnHoverOutline : pal.btnOuterBorder;
    r.fillRect(rect, trackOutline);
    r.fillRect(rect.inset(1.0f), pal.sliderTrack);

    // 8px stone slider knob (canonical Java width)
    float const knobW  = 8.0f;
    float const usable = std::max(0.0f, rect.width() - knobW);
    float const knobX  = std::floor(rect.x0 + usable * t);
    Rect const  knob(knobX, rect.y0, knobX + knobW, rect.y1);

    Color const knobOutline = (enabled && hovered) ? pal.btnHoverOutline : pal.btnOuterBorder;
    r.fillRect(knob, knobOutline);
    Rect const kIn = knob.inset(1.0f);
    r.fillRect(kIn, hovered ? pal.sliderHandleHover : pal.sliderHandle);
    r.fillRect(Rect(kIn.x0, kIn.y0, kIn.x1, kIn.y0 + 1.0f), pal.btnBevelLight);
    r.fillRect(Rect(kIn.x0, kIn.y1 - 2.0f, kIn.x1, kIn.y1), pal.btnBevelShadow);

    // Java AbstractSliderButton: white when active, 0xA0A0A0 when inactive (no hover tint).
    Color const textCol = !enabled ? pal.textDisabled : pal.textNormal;
    drawScrollingString(r, rect, 2.0f, label, textCol);
}

void drawJavaEditBox(
    IRenderer&           r,
    UiStyle              style,
    Rect const&          rect,
    std::string_view     text,
    std::string_view     placeholder,
    bool                 focused,
    double               timeSec,
    TextEditState const* edit,
    uint32_t             textRgb
) {
    auto const& pal = getJavaPalette(style);
    r.fillRect(rect, focused ? pal.inputBorderFocus : pal.inputBorder);
    r.fillRect(rect.inset(1.0f), pal.inputBg);

    // Java EditBox: text at x + 4, color 0xE0E0E0, hint in dark gray, '_' caret blinking 300ms on / 300ms off.
    Rect const textRect = rect.inset(4.0f, 0.0f);
    bool const blinkOn  = (static_cast<long long>(timeSec * 1000.0) / 300) % 2 == 0;
    r.pushClip(textRect);
    if (text.empty() && !focused) {
        r.drawText(textRect, placeholder, Color::fromHex(0x707070), 1.0f, TextAlign::Left, true);
    } else if (!focused || !edit) {
        std::string display(text);
        if (focused && blinkOn) display.push_back('_');
        r.drawText(textRect, display, Color::fromHex(textRgb), 1.0f, TextAlign::Left, true);
    } else {
        size_t const cursor   = std::min(edit->cursor, text.size());
        size_t const selA     = std::min(edit->selStart(), text.size());
        size_t const selB     = std::min(edit->selEnd(), text.size());
        float const  innerW   = textRect.width();
        float const  cursorPx = r.measureText(text.substr(0, cursor), 1.0f);
        // Scroll so the cursor (plus room for the '_' caret) stays inside the box.
        float const scroll = std::max(0.0f, cursorPx + 6.0f - innerW);
        float const x0     = textRect.x0 - std::floor(scroll);
        float const textY  = std::floor(rect.y0 + (rect.height() - 8.0f) / 2.0f);

        if (selA < selB) {
            // Java renders the selection with an inverting blue highlight (0xFF0000FF); a plain blue fill here.
            float const a = x0 + r.measureText(text.substr(0, selA), 1.0f);
            float const b = x0 + r.measureText(text.substr(0, selB), 1.0f);
            r.fillRect(Rect(a, textY - 1.0f, b, textY + 10.0f), Color::fromHex(0x0000FF));
        }
        r.drawText(Rect(x0, rect.y0, x0 + 4096.0f, rect.y1), text, Color::fromHex(textRgb), 1.0f, TextAlign::Left, true);
        if (blinkOn) {
            float const cx = x0 + cursorPx;
            if (cursor >= text.size()) {
                r.drawText(Rect(cx, rect.y0, cx + 16.0f, rect.y1), "_", Color::fromHex(0xE0E0E0), 1.0f, TextAlign::Left, true);
            } else {
                // Java: fill(x, y - 1, x + 1, y + 1 + 9, 0xFFD0D0D0).
                r.fillRect(Rect(cx, textY - 1.0f, cx + 1.0f, textY + 10.0f), Color::fromHex(0xD0D0D0));
            }
        }
    }
    r.popClip();
}

void drawPingSignalBars(
    IRenderer& r,
    float      x,
    float      y,
    int        bars,
    bool       pinging,
    double     timeSec
) {
    // Java 10x8 ping sprite on whole pixels: five 1px bars, each with a 1px shadow column.
    x = std::floor(x);
    y = std::floor(y);
    if (!pinging && bars == 0) {
        // Java "unreachable": red cross
        Color const red = Color::fromHex(0xCC2222);
        r.fillRect(Rect::xywh(x + 1.0f, y + 1.0f, 2.0f, 2.0f), red);
        r.fillRect(Rect::xywh(x + 7.0f, y + 1.0f, 2.0f, 2.0f), red);
        r.fillRect(Rect::xywh(x + 3.0f, y + 3.0f, 4.0f, 2.0f), red);
        r.fillRect(Rect::xywh(x + 1.0f, y + 5.0f, 2.0f, 2.0f), red);
        r.fillRect(Rect::xywh(x + 7.0f, y + 5.0f, 2.0f, 2.0f), red);
        return;
    }

    int lit = bars;
    if (pinging) {
        // Java ServerSelectionList: k = (millis / 100) & 7, mirrored above 4 -> pinging_1..5 sweep.
        int k = static_cast<int>(static_cast<long long>(timeSec * 1000.0) / 100) & 7;
        if (k > 4) k = 8 - k;
        lit = k + 1;
    }

    constexpr float kHeights[5] = {2.0f, 3.0f, 5.0f, 6.0f, 8.0f};
    for (int i = 0; i < 5; ++i) {
        bool const  on = lit > i; // lit < 0 (unknown latency) leaves every bar dark
        float const h  = kHeights[i];
        float const bx = x + static_cast<float>(i * 2);
        float const by = y + (8.0f - h);
        r.fillRect(Rect::xywh(bx, by, 1.0f, h), on ? Color::fromHex(0x00E000) : Color::fromHex(0x3C3C3C));
        r.fillRect(Rect::xywh(bx + 1.0f, by, 1.0f, h), on ? Color::fromHex(0x006000) : Color::fromHex(0x1E1E1E));
    }
}

// Java WorldSelectionList / ServerSelectionList hover: 0xA0909090 over the icon plus the join sprite
// (world_list/join[_highlighted]). The sprite is 2px-chunky pixel art in a 32x32 cell; the shape and the
// highlighted palette were measured from a Java 26.3 screenshot, origin (10, 5), 7 x 11 cells.
void drawJoinArrowOverlay(IRenderer& r, Rect const& icon, bool cursorOnIcon) {
    r.fillRect(icon, Color(144.0f / 255.0f, 144.0f / 255.0f, 144.0f / 255.0f, 160.0f / 255.0f));
    static constexpr char const* kRows[11] = {
        "DD     ",
        "DWD    ",
        "DWWD   ",
        "DWLWD  ",
        "DWLLWD ",
        "DWLLLMD",
        "DLLLMD ",
        "DLLMD  ",
        "DLMD   ",
        "DMD    ",
        "DD     ",
    };
    // Highlighted (cursor on the icon): navy outline, white / lavender fill. Otherwise the same shape in greys.
    Color const outline = cursorOnIcon ? Color::fromHex(0x00073E) : Color::fromHex(0x1E1E1E);
    Color const light   = Color::fromHex(0xFCFFFF);
    Color const fill    = cursorOnIcon ? Color::fromHex(0x8892C9) : Color::fromHex(0xA0A0A0);
    Color const shade   = cursorOnIcon ? Color::fromHex(0x343E75) : Color::fromHex(0x4A4A4A);
    float const unit    = icon.width() / 16.0f; // one sprite cell = 2 of the 32 icon pixels
    float const ox      = icon.x0 + 5.0f * unit;
    float const oy      = icon.y0 + 2.5f * unit;
    for (int row = 0; row < 11; ++row) {
        for (int col = 0; col < 7; ++col) {
            Color const* c = nullptr;
            switch (kRows[row][col]) {
            case 'D': c = &outline; break;
            case 'W': c = &light; break;
            case 'L': c = &fill; break;
            case 'M': c = &shade; break;
            default: break;
            }
            if (!c) continue;
            r.fillRect(
                Rect::xywh(ox + static_cast<float>(col) * unit, oy + static_cast<float>(row) * unit, unit, unit),
                *c
            );
        }
    }
}void drawJavaScrollbar(
    IRenderer&  r,
    Rect const& track,
    float       scrollOffset,
    float       contentHeight,
    float       viewportHeight
) {
    if (contentHeight <= viewportHeight + 0.5f || track.height() <= 4.0f) return;

    r.fillRect(track, Color::fromHex(0x000000, 0.85f));
    float const ratio   = std::clamp(viewportHeight / contentHeight, 0.08f, 1.0f);
    float const thumbH  = std::max(18.0f, track.height() * ratio);
    float const maxOff  = std::max(1.0f, contentHeight - viewportHeight);
    float const t       = std::clamp(scrollOffset / maxOff, 0.0f, 1.0f);
    float const thumbY  = track.y0 + (track.height() - thumbH) * t;

    Rect const thumb(track.x0, thumbY, track.x1, thumbY + thumbH);
    r.fillRect(thumb, Color::fromHex(0x808080));
    r.fillRect(Rect(thumb.x0, thumb.y0, thumb.x1 - 1.0f, thumb.y1 - 1.0f), Color::fromHex(0xC0C0C0));
}

void drawFormattedText(
    IRenderer&       r,
    Rect const&      rect,
    std::string_view text,
    Color const&     defaultColor,
    float            scale,
    TextAlign        align,
    bool             shadow
) {
    auto const spans = parseMcFormattedText(text, defaultColor);
    if (spans.empty()) return;
    if (spans.size() == 1) {
        r.drawText(rect, spans[0].text, spans[0].color.withAlpha(defaultColor.a), scale, align, shadow);
        return;
    }

    float totalW = 0.0f;
    for (auto const& sp : spans) {
        totalW += r.measureText(sp.text, scale);
    }

    float curX = rect.x0;
    if (align == TextAlign::Center) {
        curX = rect.x0 + std::max(0.0f, (rect.width() - totalW) * 0.5f);
    } else if (align == TextAlign::Right) {
        curX = std::max(rect.x0, rect.x1 - totalW);
    }

    for (auto const& sp : spans) {
        float const w = r.measureText(sp.text, scale);
        Rect const  sub(curX, rect.y0, std::min(rect.x1, curX + w + 4.0f), rect.y1);
        if (sub.width() > 0.0f) {
            r.drawText(sub, sp.text, sp.color.withAlpha(defaultColor.a), scale, TextAlign::Left, shadow);
        }
        curX += w;
        if (curX >= rect.x1) break;
    }
}

namespace {

constexpr std::string_view kSection = "\xC2\xA7"; // UTF-8 '§'

float formattedWidth(IRenderer& r, std::string_view text) {
    if (text.find(kSection) == std::string_view::npos) return r.measureText(text, 1.0f);
    float width = 0.0f;
    for (auto const& span : parseMcFormattedText(text, Color())) width += r.measureText(span.text, 1.0f);
    return width;
}

size_t nextCodepoint(std::string_view text, size_t i) {
    ++i;
    while (i < text.size() && (static_cast<unsigned char>(text[i]) & 0xC0) == 0x80) ++i;
    return i;
}

} // namespace

std::string clampWithEllipsis(IRenderer& r, std::string_view text, float maxWidth) {
    if (formattedWidth(r, text) <= maxWidth) return std::string(text);
    float const         room = maxWidth - r.measureText("...", 1.0f);
    std::vector<size_t> cuts{0}; // where the text may end
    for (size_t i = 0; i < text.size();) {
        bool const code = text.substr(i, kSection.size()) == kSection;
        i               = nextCodepoint(text, i);
        if (code && i < text.size()) i = nextCodepoint(text, i); // § and its letter stay together
        cuts.push_back(i);
    }
    // The last cut that still fits. Called every frame, so few measurements.
    size_t lo = 0, hi = cuts.size() - 1;
    while (lo < hi) {
        size_t const mid = (lo + hi + 1) / 2;
        if (formattedWidth(r, text.substr(0, cuts[mid])) <= room) {
            lo = mid;
        } else {
            hi = mid - 1;
        }
    }
    return std::string(text.substr(0, cuts[lo])) + "...";
}

namespace {

// Visible text of a §-formatted run, plus the § codes it leaves active (reset by §r).
std::string stripFormatCodes(std::string_view s, std::string* activeCodes) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        if (s.compare(i, kSection.size(), kSection) == 0 && i + kSection.size() < s.size()) {
            char const code = s[i + kSection.size()];
            if (activeCodes) {
                char const lc = static_cast<char>((code >= 'A' && code <= 'Z') ? code - 'A' + 'a' : code);
                bool const isColor = (lc >= '0' && lc <= '9') || (lc >= 'a' && lc <= 'f');
                if (lc == 'r' || isColor) activeCodes->clear(); // a colour resets styles, like Java
                if (lc != 'r') {
                    activeCodes->append(kSection);
                    activeCodes->push_back(code);
                }
            }
            i += kSection.size() + 1;
            continue;
        }
        out.push_back(s[i]);
        ++i;
    }
    return out;
}

// Smallest piece a line may be cut in front of: the "§x" codes before a character plus that character's UTF-8
// sequence, so a code is never separated from the character it formats.
size_t breakUnitLength(std::string_view s) noexcept {
    size_t i = 0;
    while (i + kSection.size() < s.size() && s.compare(i, kSection.size(), kSection) == 0) i += kSection.size() + 1;
    if (i >= s.size()) return s.size(); // only codes left (e.g. a trailing "§r")
    unsigned char const c = static_cast<unsigned char>(s[i]);
    size_t const         n = c < 0xC0 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
    return i + std::min(n, s.size() - i);
}

} // namespace

std::vector<std::string> splitFormattedLines(IRenderer& r, std::string_view text, float maxWidth) {
    std::vector<std::string> lines;
    std::string              carry; // § codes active at the end of the previous line
    size_t                   start = 0;
    while (start <= text.size()) {
        size_t const     nl   = text.find('\n', start);
        std::string_view para = text.substr(start, nl == std::string_view::npos ? std::string_view::npos : nl - start);
        if (!para.empty() && para.back() == '\r') para.remove_suffix(1);

        std::string line       = carry;
        bool        lineHasWord = false;
        size_t      pos         = 0;
        while (pos <= para.size()) {
            size_t const     sp   = para.find(' ', pos);
            std::string_view word = para.substr(pos, sp == std::string_view::npos ? std::string_view::npos : sp - pos);
            if (lineHasWord) {
                std::string candidate = line;
                candidate.push_back(' ');
                candidate.append(word);
                if (r.measureText(stripFormatCodes(candidate, nullptr), 1.0f) > maxWidth) {
                    lines.push_back(line);
                    stripFormatCodes(line, &carry);
                    line       = carry;
                    lineHasWord = false;
                } else {
                    line = std::move(candidate);
                }
            }
            if (!lineHasWord) {
                // `word` starts this line. Wider than maxWidth with no space to break on (CJK text): like Java's
                // StringSplitter, cut it between characters and keep only the last piece on this line.
                std::string_view rest = word;
                while (true) {
                    // Longest prefix of `rest`, in whole characters, that still fits on `line`.
                    size_t fit = 0;
                    for (size_t u = 0; u < rest.size();) {
                        size_t const next = u + breakUnitLength(rest.substr(u));
                        std::string  probe(line);
                        probe.append(rest.substr(0, next));
                        if (r.measureText(stripFormatCodes(probe, nullptr), 1.0f) > maxWidth) break;
                        fit = next;
                        u   = next;
                    }
                    if (fit == rest.size()) break;
                    if (fit == 0) {
                        // One character alone is wider than maxWidth: it still gets a line of its own.
                        fit = breakUnitLength(rest);
                        if (fit == rest.size()) break;
                    }
                    lines.emplace_back(line);
                    lines.back().append(rest.substr(0, fit));
                    stripFormatCodes(lines.back(), &carry);
                    line = carry;
                    rest.remove_prefix(fit);
                }
                line.append(rest);
            }
            lineHasWord = true;
            if (sp == std::string_view::npos) break;
            pos = sp + 1;
        }
        lines.push_back(line);
        std::string codes;
        stripFormatCodes(line, &codes);
        carry = codes;
        if (nl == std::string_view::npos) break;
        start = nl + 1;
    }
    return lines;
}

} // namespace javaui::ui
