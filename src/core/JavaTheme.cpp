#include "core/JavaTheme.h"

#include <cctype>

namespace javaui {
namespace {

JavaPalette makeModern1205Palette() noexcept {
    JavaPalette p{};
    // 1.20.5+: transparent tint over Bedrock's live 3D panorama cubemap
    p.titleBackdropTint    = ui::Color::fromHex(0x000000, 0.14f);
    p.menuBackdropTop      = ui::Color::fromHex(0x0A0A0C, 0.50f);
    p.menuBackdropBottom   = ui::Color::fromHex(0x0A0A0C, 0.58f);
    p.inGameBackdropTop    = ui::Color::fromHex(0x101010, 192.0f / 255.0f); // Java 0xC0101010
    p.inGameBackdropBottom = ui::Color::fromHex(0x101010, 208.0f / 255.0f); // Java 0xD0101010
    p.listBackdrop         = ui::Color::fromHex(0x000000, 0.48f);
    p.separatorTop         = ui::Color::fromHex(0x000000, 0.88f);
    p.separatorBottom      = ui::Color::fromHex(0x525252, 0.65f);
    p.drawDirtPattern      = false;

    // 1.20.5+ button sprites: stone face with crisp 1px white outline on hover
    p.btnOuterBorder      = ui::Color::fromHex(0x000000, 1.0f);
    p.btnHoverOutline     = ui::Color::fromHex(0xFFFFFF, 1.0f);
    p.btnFace             = ui::Color::fromHex(0x6F6F6F, 1.0f);
    p.btnFaceHover        = ui::Color::fromHex(0x7B7B7B, 1.0f);
    p.btnFaceDisabled     = ui::Color::fromHex(0x2D2D2D, 1.0f);
    p.btnBevelLight       = ui::Color::fromHex(0xA0A0A0, 1.0f);
    p.btnBevelShadow      = ui::Color::fromHex(0x545454, 1.0f);
    p.btnBevelLightHover  = ui::Color::fromHex(0xB4B4B4, 1.0f);
    p.btnBevelShadowHover = ui::Color::fromHex(0x5E5E5E, 1.0f);

    p.textNormal       = ui::Color::fromHex(0xFFFFFF, 1.0f);
    p.textHover        = ui::Color::fromHex(0xFFFFFF, 1.0f); // 1.20.5+ uses crisp white text + white outline
    p.textDisabled     = ui::Color::fromHex(0xA0A0A0, 1.0f);
    p.textMuted        = ui::Color::fromHex(0xA0A0A0, 1.0f);
    p.textYellowSplash = ui::Color::fromHex(0xFFFF00, 1.0f);
    p.textError        = ui::Color::fromHex(0xFF5555, 1.0f);
    p.textGreen        = ui::Color::fromHex(0x55FF55, 1.0f);

    p.inputBg           = ui::Color::fromHex(0x000000, 1.0f); // Java EditBox: opaque black
    p.inputBorder       = ui::Color::fromHex(0xA0A0A0, 1.0f);
    p.inputBorderFocus  = ui::Color::fromHex(0xFFFFFF, 1.0f);
    p.sliderTrack       = ui::Color::fromHex(0x363636, 1.0f);
    p.sliderHandle      = ui::Color::fromHex(0x7B7B7B, 1.0f);
    p.sliderHandleHover = ui::Color::fromHex(0x969696, 1.0f);

    // Authentic Java Edition tooltip colors
    p.tooltipBg           = ui::Color::fromHex(0x100010, 240.0f / 255.0f); // 0xF0100010
    p.tooltipBorderTop    = ui::Color::fromHex(0x5000FF, 80.0f / 255.0f); // 0x505000FF
    p.tooltipBorderBottom = ui::Color::fromHex(0x28007F, 80.0f / 255.0f); // 0x5028007F

    p.tabOverlayBg        = ui::Color::fromHex(0x000000, 0.50f);
    p.tabRowBg            = ui::Color::fromHex(0xFFFFFF, 0.125f); // Java 0x20FFFFFF
    p.scoreboardHeaderBg  = ui::Color::fromHex(0x000000, 0.40f);
    p.scoreboardBodyBg    = ui::Color::fromHex(0x000000, 0.30f);
    p.scoreboardNumberRed = ui::Color::fromHex(0xFF5555, 1.0f);
    return p;
}

JavaPalette makeClassic1204Palette() noexcept {
    JavaPalette p = makeModern1205Palette();
    // 1.20.4 and earlier: dark dirt backdrop + classic blue-highlighted button face
    p.menuBackdropTop     = ui::Color::fromHex(0x241B14, 0.97f);
    p.menuBackdropBottom  = ui::Color::fromHex(0x1E1610, 0.98f);
    p.listBackdrop        = ui::Color::fromHex(0x140E0A, 0.85f);
    p.drawDirtPattern     = true;

    p.btnHoverOutline     = ui::Color::fromHex(0x000000, 1.0f);
    p.btnFaceHover        = ui::Color::fromHex(0x7E88BF, 1.0f);
    p.btnBevelLightHover  = ui::Color::fromHex(0xA4B0E8, 1.0f);
    p.btnBevelShadowHover = ui::Color::fromHex(0x545D8A, 1.0f);
    // Java 1.14+ keeps button text white on hover (0xFFFFA0 was <= 1.13); only the button face changes.
    return p;
}

} // namespace

JavaPalette const& getJavaPalette(UiStyle style) noexcept {
    static JavaPalette const kModern  = makeModern1205Palette();
    static JavaPalette const kClassic = makeClassic1204Palette();
    return style == UiStyle::Classic_1_20_4 ? kClassic : kModern;
}

ui::Color mcColorCodeToColor(char code, ui::Color fallback) noexcept {
    switch (static_cast<char>(std::tolower(static_cast<unsigned char>(code)))) {
    case '0': return ui::Color::fromHex(0x000000);
    case '1': return ui::Color::fromHex(0x0000AA);
    case '2': return ui::Color::fromHex(0x00AA00);
    case '3': return ui::Color::fromHex(0x00AAAA);
    case '4': return ui::Color::fromHex(0xAA0000);
    case '5': return ui::Color::fromHex(0xAA00AA);
    case '6': return ui::Color::fromHex(0xFFAA00);
    case '7': return ui::Color::fromHex(0xAAAAAA);
    case '8': return ui::Color::fromHex(0x555555);
    case '9': return ui::Color::fromHex(0x5555FF);
    case 'a': return ui::Color::fromHex(0x55FF55);
    case 'b': return ui::Color::fromHex(0x55FFFF);
    case 'c': return ui::Color::fromHex(0xFF5555);
    case 'd': return ui::Color::fromHex(0xFF55FF);
    case 'e': return ui::Color::fromHex(0xFFFF55);
    case 'f': return ui::Color::fromHex(0xFFFFFF);
    case 'g': return ui::Color::fromHex(0xDDD605); // Minecoin gold (Bedrock)
    default: return fallback;
    }
}

std::vector<FormattedSpan> parseMcFormattedText(std::string_view input, ui::Color defaultColor) {
    std::vector<FormattedSpan> out;
    ui::Color                  curColor  = defaultColor;
    bool                       curBold   = false;
    bool                       curItalic = false;
    std::string                buf;

    auto flush = [&]() {
        if (!buf.empty()) {
            out.push_back(FormattedSpan{std::move(buf), curColor, curBold, curItalic});
            buf.clear();
        }
    };

    for (size_t i = 0; i < input.size();) {
        unsigned char c0 = static_cast<unsigned char>(input[i]);
        // UTF-8 section sign '§' = 0xC2 0xA7
        if (c0 == 0xC2 && i + 2 < input.size() && static_cast<unsigned char>(input[i + 1]) == 0xA7) {
            char code = static_cast<char>(std::tolower(static_cast<unsigned char>(input[i + 2])));
            flush();
            if (code == 'r') {
                curColor  = defaultColor;
                curBold   = false;
                curItalic = false;
            } else if (code == 'l') {
                curBold = true;
            } else if (code == 'o') {
                curItalic = true;
            } else if (code == 'k' || code == 'm' || code == 'n') {
                // Obfuscated/strikethrough/underline - ignore style flag for now
            } else {
                curColor = mcColorCodeToColor(code, curColor);
            }
            i += 3;
            continue;
        }
        buf.push_back(input[i]);
        ++i;
    }
    flush();
    return out;
}

std::string stripMcFormatting(std::string_view input) {
    std::string out;
    out.reserve(input.size());
    for (size_t i = 0; i < input.size();) {
        unsigned char c0 = static_cast<unsigned char>(input[i]);
        if (c0 == 0xC2 && i + 2 < input.size() && static_cast<unsigned char>(input[i + 1]) == 0xA7) {
            i += 3;
            continue;
        }
        out.push_back(input[i]);
        ++i;
    }
    return out;
}

} // namespace javaui
