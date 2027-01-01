#pragma once

#include "core/JavaTheme.h"
#include "core/JavaUIConfig.h"
#include "core/TextEdit.h"
#include "ui/IRenderer.h"

#include <string>
#include <string_view>
#include <vector>

namespace javaui::ui {

// Draws 1.20.5+ panorama dark scrim + header/footer separators, or 1.20.4 classic dirt-tile backdrop.
void drawMenuBackdrop(
    IRenderer& r,
    UiStyle    style,
    float      screenW,
    float      screenH,
    bool       inGame,
    float      listTopY    = -1.0f,
    float      listBottomY = -1.0f
);

// Draws canonical Java Edition 1.20.5+ stone button (with crisp 1px white outline on hover)
// or 1.20.4 classic blue-hover stone button.
// Clock for time-based widget animation (Java Util.getMillis for scrolling labels). Set once per frame.
void setWidgetClockSec(double nowSec) noexcept;

void drawJavaButton(
    IRenderer&       r,
    UiStyle          style,
    Rect const&      rect,
    std::string_view label,
    bool             hovered,
    bool             enabled = true
);

// Draws Java Edition option slider (dark track + stone handle + centered text).
void drawJavaSlider(
    IRenderer&       r,
    UiStyle          style,
    Rect const&      rect,
    std::string_view label,
    float            normalized01,
    bool             hovered,
    bool             enabled = true
);

// Draws Java Edition EditBox (black fill + 1px gray/white outline + blinking caret). With `edit`, the caret
// sits at its cursor (a '_' at the end, a 1px bar inside the text), the selection is highlighted and the text
// scrolls to keep the cursor visible.
void drawJavaEditBox(
    IRenderer&           r,
    UiStyle              style,
    Rect const&          rect,
    std::string_view     text,
    std::string_view     placeholder,
    bool                 focused,
    double               timeSec,
    TextEditState const* edit = nullptr,
    uint32_t             textRgb = 0xE0E0E0 // Java EditBox#setTextColor (0xFF0000 for an invalid game rule value)
);

// Draws Java Edition 5-bar signal quality icon (10x8px) used in Multiplayer & Tab list.
void drawPingSignalBars(
    IRenderer& r,
    float      x,
    float      y,
    int        bars, // 0 = offline red X, 1..5 = signal bars, -1 = unknown gray
    bool       pinging,
    double     timeSec
);

// One list's darkened band with its own top / bottom separators (Java AbstractSelectionList#renderListBackground
// and #renderListSeparators, which cover only the list's own x range).
void drawListBand(IRenderer& r, UiStyle style, Rect const& area);

// Java TransferableSelectionList sprites over a 32x32 pack icon: select (whole icon), unselect (left half),
// move up (top-right quarter), move down (bottom-right quarter). `highlighted` = the cursor is on that part.
enum class TransferArrow { Select, Unselect, MoveUp, MoveDown };
void drawTransferArrow(IRenderer& r, Rect const& icon, TransferArrow kind, bool highlighted);

// Java list-entry hover: translucent gray over the 32x32 icon plus the join arrow.
void drawJoinArrowOverlay(IRenderer& r, Rect const& icon, bool cursorOnIcon);

// Draws Java Edition vertical scrollbar for list panels.
void drawJavaScrollbar(
    IRenderer&  r,
    Rect const& track,
    float       scrollOffset,
    float       contentHeight,
    float       viewportHeight
);

// Draws §-formatted Minecraft text with proper per-span colors and alignment.
void drawFormattedText(
    IRenderer&       r,
    Rect const&      rect,
    std::string_view text,
    Color const&     defaultColor,
    float            scale  = 1.0f,
    TextAlign        align  = TextAlign::Left,
    bool             shadow = true
);

// Java StringWidget#setMaxWidth (TextOverflow.CLAMPED): text wider than `maxWidth` is cut and ends in "...".
// §-codes take no width and are never cut in half.
std::string clampWithEllipsis(IRenderer& r, std::string_view text, float maxWidth);

// Java Font.split for §-formatted text: breaks on '\n' and wraps words to `maxWidth`, carrying the active
// § codes onto continuation lines. A word wider than maxWidth (CJK text has no spaces) is cut between
// characters, never inside a UTF-8 sequence or a "§x" code.
std::vector<std::string> splitFormattedLines(IRenderer& r, std::string_view text, float maxWidth);

} // namespace javaui::ui
