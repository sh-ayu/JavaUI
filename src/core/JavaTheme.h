#pragma once

#include "core/JavaUIConfig.h"
#include "ui/IRenderer.h"

#include <string>
#include <string_view>
#include <vector>

namespace javaui {

struct JavaPalette {
    // Menu backdrops
    ui::Color titleBackdropTint;
    ui::Color menuBackdropTop;
    ui::Color menuBackdropBottom;
    ui::Color inGameBackdropTop;
    ui::Color inGameBackdropBottom;
    ui::Color listBackdrop;
    ui::Color separatorTop;
    ui::Color separatorBottom;
    bool      drawDirtPattern = false;

    // Java Edition stone button palette
    ui::Color btnOuterBorder;
    ui::Color btnHoverOutline; // 1.20.5+ crisp white #FFFFFF; 1.20.4 blue-tinted #A0B0FF
    ui::Color btnFace;
    ui::Color btnFaceHover;
    ui::Color btnFaceDisabled;
    ui::Color btnBevelLight;
    ui::Color btnBevelShadow;
    ui::Color btnBevelLightHover;
    ui::Color btnBevelShadowHover;

    // Text colors
    ui::Color textNormal;
    ui::Color textHover;
    ui::Color textDisabled;
    ui::Color textMuted;
    ui::Color textYellowSplash;
    ui::Color textError;
    ui::Color textGreen;

    // Input / Slider
    ui::Color inputBg;
    ui::Color inputBorder;
    ui::Color inputBorderFocus;
    ui::Color sliderTrack;
    ui::Color sliderHandle;
    ui::Color sliderHandleHover;

    // Tooltip (canonical Java Edition purple gradient border)
    ui::Color tooltipBg;
    ui::Color tooltipBorderTop;
    ui::Color tooltipBorderBottom;

    // Tab list & Scoreboard
    ui::Color tabOverlayBg;
    ui::Color tabRowBg;
    ui::Color scoreboardHeaderBg;
    ui::Color scoreboardBodyBg;
    ui::Color scoreboardNumberRed;
};

JavaPalette const& getJavaPalette(UiStyle style) noexcept;

// Minecraft §-formatting color code support
struct FormattedSpan {
    std::string text;
    ui::Color   color;
    bool        bold   = false;
    bool        italic = false;
};

ui::Color                  mcColorCodeToColor(char code, ui::Color fallback) noexcept;
std::vector<FormattedSpan> parseMcFormattedText(std::string_view input, ui::Color defaultColor = ui::Color::fromHex(0xFFFFFF));
std::string                stripMcFormatting(std::string_view input);

} // namespace javaui
