#include "ui/TabListRenderer.h"

#include "core/JavaTheme.h"
#include "core/RakNetPinger.h"
#include "ui/JavaWidgets.h"

#include <cmath>
#include <string>

namespace javaui::ui {
namespace {

using namespace javaui;

// Java PlayerTabOverlay draws every listed player over a 0x20FFFFFF row fill (8px tall, 9px pitch),
// inside 0x80000000 section boxes. Text is always drawn at scale 1 with a drop shadow.
constexpr float kHeadSize = 8.0f;
constexpr float kLineH    = 9.0f;

Color const kWhite        = Color::fromHex(0xFFFFFF);
Color const kSpectator    = Color::fromHex(0xFFFFFF, static_cast<float>(0x90) / 255.0f); // -1862270977
Color const kScoreYellow  = Color::fromHex(0xFFFF55);                                     // StyledFormat.PLAYER_LIST_DEFAULT

// Face (8,8)-(16,16) and hat overlay (40,8)-(48,16) of a 64x64 player skin.
bool drawDefaultSkinFace(IRenderer& r, Rect const& dest, bool slim, float alpha) {
    char const* tex = slim ? "textures/entity/alex" : "textures/entity/steve";
    constexpr float px = 1.0f / 64.0f;
    if (!r.drawVanillaTexture(tex, dest, 8 * px, 8 * px, 16 * px, 16 * px, Color(1, 1, 1, alpha))) return false;
    r.drawVanillaTexture(tex, dest, 40 * px, 8 * px, 48 * px, 16 * px, Color(1, 1, 1, alpha));
    return true;
}

void drawCenteredLines(IRenderer& r, std::vector<std::string> const& lines, float centerX, float y) {
    for (auto const& line : lines) {
        std::string const plain = stripTabFormatting(line);
        float const       u     = plain.empty() ? 0.0f : std::ceil(r.measureText(plain, 1.0f));
        float const       x     = std::floor(centerX - std::floor(u * 0.5f));
        drawFormattedText(r, Rect::xywh(x, y, u + 2.0f, kLineH), line, kWhite, 1.0f, TextAlign::Left, true);
        y += kLineH;
    }
}

} // namespace

void renderJavaTabList(
    IRenderer&             r,
    TabListSnapshot const& snap,
    TabModuleConfig const& cfg,
    UiStyle                style,
    float                  screenW,
    float                  screenH,
    double                 /*nowSec*/
) {
    if (!cfg.enabled || !shouldShowTabList(snap)) return;

    auto const&         pal = getJavaPalette(style);
    TabListLayout const lay = computeTabListLayout(snap, cfg, r, screenW, screenH);
    if (lay.visibleCount <= 0) return;

    // Java: fill(width / 2 - t / 2 - 1, ..., width / 2 + t / 2 + 1, ...) with integer division.
    int const   width   = static_cast<int>(std::floor(screenW));
    int const   t       = static_cast<int>(lay.contentWidth);
    float const boxX0   = static_cast<float>(width / 2 - t / 2 - 1);
    float const boxX1   = static_cast<float>(width / 2 + t / 2 + 1);
    float const centerX = static_cast<float>(width / 2);

    if (!lay.headerLines.empty()) {
        float const y0 = lay.headerY - 1.0f;
        float const y1 = lay.headerY + kLineH * static_cast<float>(lay.headerLines.size());
        r.fillRect(Rect(boxX0, y0, boxX1, y1), pal.tabOverlayBg);
        drawCenteredLines(r, lay.headerLines, centerX, lay.headerY);
    }

    float const gridBottom = lay.rowsY + kLineH * static_cast<float>(lay.rowsPerCol);
    r.fillRect(Rect(boxX0, lay.rowsY - 1.0f, boxX1, gridBottom), pal.tabOverlayBg);

    float const nameAreaW = lay.maxNameW + 4.0f;
    for (int w = 0; w < lay.visibleCount; ++w) {
        auto const& p   = snap.players[static_cast<size_t>(w)];
        int const   col = w / lay.rowsPerCol;
        int const   row = w % lay.rowsPerCol;

        float const colX = lay.gridX + static_cast<float>(col) * (lay.colWidth + static_cast<float>(kTabColumnGap));
        float const rowY = lay.rowsY + static_cast<float>(row * kTabRowStride);
        r.fillRect(Rect::xywh(colX, rowY, lay.colWidth, static_cast<float>(kTabRowFillH)), pal.tabRowBg);

        float nameX = colX;
        if (cfg.showPlayerHeads) {
            Rect const head = Rect::xywh(colX, rowY, kHeadSize, kHeadSize);
            if (!r.drawPlayerHead(p.uuidKey, head, 1.0f) && !drawDefaultSkinFace(r, head, p.defaultSlim, 1.0f)) {
                r.fillRect(head, Color::fromHex(0x2B2B2B, 0.65f));
            }
            nameX += static_cast<float>(kTabHeadAdvance);
        }

        drawFormattedText(
            r,
            Rect::xywh(nameX, rowY, nameAreaW, kLineH),
            p.name,
            p.isSpectator ? kSpectator : kWhite,
            1.0f,
            TextAlign::Left,
            true
        );

        // Java renderTablistScore: right-aligned to (nameX + j + 1 + p), only when that column is > 5px wide.
        if (snap.hasListObjective && p.hasScore && !p.isSpectator && lay.scoreColW > 5.0f) {
            float const aa = nameX + lay.maxNameW + 1.0f;
            float const ab = aa + lay.scoreColW;
            r.drawText(Rect(aa, rowY, ab, rowY + kLineH), std::to_string(p.scoreVal), kScoreYellow, 1.0f, TextAlign::Right, true);
        }

        if (cfg.showPingBars) {
            int const bars = (p.pingMs >= 0) ? latencyToJavaBars(p.pingMs, true) : -1;
            drawPingSignalBars(r, colX + lay.colWidth - static_cast<float>(kTabPingOffset), rowY, bars, false, 0.0);
        }
    }

    if (!lay.footerLines.empty()) {
        float const y0 = lay.footerY - 1.0f;
        float const y1 = lay.footerY + kLineH * static_cast<float>(lay.footerLines.size());
        r.fillRect(Rect(boxX0, y0, boxX1, y1), pal.tabOverlayBg);
        drawCenteredLines(r, lay.footerLines, centerX, lay.footerY);
    }
}

} // namespace javaui::ui
