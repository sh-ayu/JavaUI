#include "ui/HudRenderer.h"

#include "core/JavaTheme.h"
#include "ui/JavaWidgets.h"

#include <algorithm>
#include <cmath>

namespace javaui::ui {
namespace {

// Draws crisp 9x9 Java-style pixel heart (empty / half / full) procedurally so no Mojang PNG is bundled.
void drawHeartIcon(IRenderer& r, float x, float y, int state, Color const& fillCol, float alpha) {
    // 0 = empty, 1 = half, 2 = full
    Color const outline = Color::fromHex(0x000000, alpha);
    Color const bg      = Color::fromHex(0x282828, 0.85f * alpha);
    Color const hi      = Color::fromHex(0xFFFFFF, 0.65f * alpha);

    // Silhouette (9x9 canonical heart shape)
    r.fillRect(Rect::xywh(x + 1, y + 0, 3, 1), outline);
    r.fillRect(Rect::xywh(x + 5, y + 0, 3, 1), outline);
    r.fillRect(Rect::xywh(x + 0, y + 1, 9, 3), outline);
    r.fillRect(Rect::xywh(x + 1, y + 4, 7, 1), outline);
    r.fillRect(Rect::xywh(x + 2, y + 5, 5, 1), outline);
    r.fillRect(Rect::xywh(x + 3, y + 6, 3, 1), outline);
    r.fillRect(Rect::xywh(x + 4, y + 7, 1, 1), outline);

    // Interior cavity
    r.fillRect(Rect::xywh(x + 1, y + 1, 3, 3), bg);
    r.fillRect(Rect::xywh(x + 5, y + 1, 3, 3), bg);
    r.fillRect(Rect::xywh(x + 2, y + 4, 5, 1), bg);
    r.fillRect(Rect::xywh(x + 3, y + 5, 3, 1), bg);
    r.fillRect(Rect::xywh(x + 4, y + 6, 1, 1), bg);

    if (state >= 1) {
        Color const fc = fillCol.withAlpha(alpha);
        // Left half
        r.fillRect(Rect::xywh(x + 1, y + 1, 3, 3), fc);
        r.fillRect(Rect::xywh(x + 4, y + 2, 1, 2), fc);
        r.fillRect(Rect::xywh(x + 2, y + 4, 3, 1), fc);
        r.fillRect(Rect::xywh(x + 3, y + 5, 2, 1), fc);
        r.fillRect(Rect::xywh(x + 4, y + 6, 1, 1), fc);
        r.fillRect(Rect::xywh(x + 2, y + 2, 1, 1), hi);
    }
    if (state >= 2) {
        Color const fc = fillCol.withAlpha(alpha);
        // Right half
        r.fillRect(Rect::xywh(x + 5, y + 1, 3, 3), fc);
        r.fillRect(Rect::xywh(x + 5, y + 4, 2, 1), fc);
        r.fillRect(Rect::xywh(x + 5, y + 5, 1, 1), fc);
    }
}

void drawArmorIcon(IRenderer& r, float x, float y, int state, float alpha) {
    Color const outline = Color::fromHex(0x000000, alpha);
    Color const emptyBg = Color::fromHex(0x3A3A3A, 0.85f * alpha);
    Color const iron    = Color::fromHex(0xD8D8D8, alpha);
    Color const shade   = Color::fromHex(0x8E8E8E, alpha);

    r.fillRect(Rect::xywh(x + 1, y + 0, 7, 1), outline);
    r.fillRect(Rect::xywh(x + 0, y + 1, 9, 4), outline);
    r.fillRect(Rect::xywh(x + 1, y + 5, 7, 2), outline);
    r.fillRect(Rect::xywh(x + 2, y + 7, 5, 1), outline);
    r.fillRect(Rect::xywh(x + 1, y + 1, 7, 4), emptyBg);
    r.fillRect(Rect::xywh(x + 2, y + 5, 5, 2), emptyBg);

    if (state >= 1) {
        r.fillRect(Rect::xywh(x + 1, y + 1, 3, 4), iron);
        r.fillRect(Rect::xywh(x + 2, y + 5, 2, 2), iron);
    }
    if (state >= 2) {
        r.fillRect(Rect::xywh(x + 4, y + 1, 4, 4), shade);
        r.fillRect(Rect::xywh(x + 4, y + 5, 3, 2), shade);
    }
}

void drawFoodIcon(IRenderer& r, float x, float y, int state, bool poisoned, float alpha) {
    Color const outline = Color::fromHex(0x000000, alpha);
    Color const emptyBg = Color::fromHex(0x32261E, 0.85f * alpha);
    Color const meat    = poisoned ? Color::fromHex(0x789838, alpha) : Color::fromHex(0xC67B42, alpha);
    Color const bone    = Color::fromHex(0xE8DFC8, alpha);

    r.fillRect(Rect::xywh(x + 2, y + 0, 5, 1), outline);
    r.fillRect(Rect::xywh(x + 1, y + 1, 7, 5), outline);
    r.fillRect(Rect::xywh(x + 0, y + 5, 5, 3), outline);
    r.fillRect(Rect::xywh(x + 2, y + 1, 5, 4), emptyBg);
    r.fillRect(Rect::xywh(x + 1, y + 5, 3, 2), emptyBg);

    if (state >= 1) {
        r.fillRect(Rect::xywh(x + 4, y + 1, 3, 4), meat);
        r.fillRect(Rect::xywh(x + 1, y + 6, 2, 1), bone);
    }
    if (state >= 2) {
        r.fillRect(Rect::xywh(x + 2, y + 1, 3, 4), meat);
        r.fillRect(Rect::xywh(x + 2, y + 5, 2, 1), meat);
    }
}

void drawBubbleIcon(IRenderer& r, float x, float y, bool popping, float alpha) {
    Color const rim  = Color::fromHex(0x1E60B8, alpha);
    Color const body = popping ? Color::fromHex(0xA0E8FF, 0.55f * alpha) : Color::fromHex(0x4CA6FF, 0.85f * alpha);
    Color const gl   = Color::fromHex(0xFFFFFF, 0.90f * alpha);

    r.fillRect(Rect::xywh(x + 2, y + 1, 4, 6), rim);
    r.fillRect(Rect::xywh(x + 1, y + 2, 6, 4), rim);
    r.fillRect(Rect::xywh(x + 2, y + 2, 4, 4), body);
    r.fillRect(Rect::xywh(x + 2, y + 2, 1, 1), gl);
}

Color bossBarColor(int colorId) noexcept {
    switch (colorId) {
    case 0: return Color::fromHex(0xEC00B8); // Pink
    case 1: return Color::fromHex(0x00B7EC); // Blue
    case 2: return Color::fromHex(0xEC3500); // Red
    case 3: return Color::fromHex(0x1DEC00); // Green
    case 4: return Color::fromHex(0xECE600); // Yellow
    case 5: return Color::fromHex(0x7B00EC); // Purple
    case 6: return Color::fromHex(0xECECEC); // White
    default: return Color::fromHex(0xEC00B8);
    }
}

// Java XP level: four black copies offset by 1px, then the colored text (no shadow).
void drawOutlinedText(IRenderer& r, Rect const& rect, std::string_view text, Color const& col, float scale) {
    Color const black = Color::fromHex(0x000000, col.a);
    r.drawText(Rect(rect.x0 - 1, rect.y0, rect.x1 - 1, rect.y1), text, black, scale, TextAlign::Center, false);
    r.drawText(Rect(rect.x0 + 1, rect.y0, rect.x1 + 1, rect.y1), text, black, scale, TextAlign::Center, false);
    r.drawText(Rect(rect.x0, rect.y0 - 1, rect.x1, rect.y1 - 1), text, black, scale, TextAlign::Center, false);
    r.drawText(Rect(rect.x0, rect.y0 + 1, rect.x1, rect.y1 + 1), text, black, scale, TextAlign::Center, false);
    r.drawText(rect, text, col, scale, TextAlign::Center, false);
}

// Bedrock ships its own 9x9 HUD sprites (heart, hunger, armor, bubble...) that match Java's art.
bool drawHudSprite(IRenderer& r, char const* path, float x, float y, float alpha) {
    return r.drawVanillaTexture(path, Rect::xywh(x, y, 9.0f, 9.0f), 0.0f, 0.0f, 1.0f, 1.0f, Color(1, 1, 1, alpha));
}

// Deterministic stand-in for Java's per-tick Random used by the low-health / hunger jitter.
uint32_t tickHash(long long tick, int salt) noexcept {
    uint32_t h = static_cast<uint32_t>(tick * 312871LL) ^ static_cast<uint32_t>(salt * 2654435761u);
    h ^= h >> 15;
    h *= 2246822519u;
    h ^= h >> 13;
    return h;
}

} // namespace

void renderJavaHud(
    IRenderer&             r,
    HudSnapshot const&     snap,
    HudModuleConfig const& cfg,
    UiStyle                style,
    float                  screenW,
    float                  screenH,
    double                 nowSec
) {
    if (!cfg.enabled || !snap.inWorld || snap.hudHidden) return;

    auto const&           pal   = getJavaPalette(style);
    float const           alpha = std::clamp(cfg.hudOpacity, 0.1f, 1.0f);
    JavaHudGeometry const geo   = computeJavaHudGeometry(screenW, screenH, snap.isCreative);
    long long const       tick  = static_cast<long long>(nowSec * 20.0);

    // 1. Hotbar frame & selection (Java hotbar_selection 24x23 at x - 1 + slot * 20, height - 23) and offhand slot
    if (!snap.isSpectator) {
        if (cfg.javaHotbar) {
            r.drawBorder(geo.hotbar, Color::fromHex(0x000000, 0.80f * alpha), 1.0f);
            r.drawBorder(geo.hotbar.inset(1.0f), Color::fromHex(0x4E4E4E, 0.55f * alpha), 1.0f);

            int const  sel  = std::clamp(snap.selectedSlot, 0, 8);
            Rect const selR = Rect::xywh(geo.hotbar.x0 - 1.0f + static_cast<float>(sel) * 20.0f, geo.hotbar.y0 - 1.0f, 24.0f, 23.0f);
            // Bedrock draws its own hotbar underneath; only the Java selection frame is overlaid.
            r.drawBorder(selR, Color::fromHex(0x000000, 0.90f * alpha), 1.0f);
            r.drawBorder(selR.inset(1.0f), Color::fromHex(0xE8E8E8, 0.95f * alpha), 1.0f);
            r.drawBorder(selR.inset(2.0f), Color::fromHex(0x989898, 0.75f * alpha), 1.0f);
        }

        if (cfg.javaOffhandSlot && snap.hasOffhandItem) {
            // Slot body is 22x22 inside the 29x24 sprite (right 7px is the gap to the hotbar).
            Rect const slot = Rect::xywh(geo.offhandSlot.x0, geo.offhandSlot.y0 + 1.0f, 22.0f, 22.0f);
            r.fillRect(slot, Color::fromHex(0x000000, 0.45f * alpha));
            r.drawBorder(slot, Color::fromHex(0x000000, 0.85f * alpha), 1.0f);
            r.drawBorder(slot.inset(1.0f), Color::fromHex(0x6C6C6C, 0.75f * alpha), 1.0f);
        }
    }

    // 2. Survival status bars (Java Gui#renderPlayerHealth / renderHearts)
    if (cfg.javaStatusBars && !snap.isCreative && !snap.isSpectator) {
        int const   hp          = std::max(0, static_cast<int>(std::ceil(snap.health)));
        int const   absorb      = std::max(0, static_cast<int>(std::ceil(snap.absorption)));
        int const   healthHrts  = std::max(1, static_cast<int>(std::ceil(std::max(2.0f, snap.maxHealth) / 2.0f)));
        int const   absorbHrts  = (absorb + 1) / 2;
        int const   totalHrts   = healthHrts + absorbHrts;
        int const   rows        = (totalHrts + 9) / 10;
        float const rowHeight   = static_cast<float>(std::max(10 - (rows - 2), 3));
        float const left        = geo.healthRow.x0;
        float const top         = geo.healthRow.y0;
        bool const  lowHealth   = (hp + absorb) <= 4;

        char const* fullTex = snap.hasWither ? "textures/ui/wither_heart"
                            : snap.hasPoison ? "textures/ui/poison_heart"
                            : snap.isFrozen  ? "textures/ui/freeze_heart"
                                             : "textures/ui/heart";
        char const* halfTex = snap.hasWither ? "textures/ui/wither_heart_half"
                            : snap.hasPoison ? "textures/ui/poison_heart_half"
                            : snap.isFrozen  ? "textures/ui/freeze_heart_half"
                                             : "textures/ui/heart_half";
        Color const heartCol = snap.hasWither ? Color::fromHex(0x2B2B2B)
                             : snap.hasPoison ? Color::fromHex(0x78A81E)
                             : snap.isFrozen  ? Color::fromHex(0x4CD6FF)
                                              : Color::fromHex(0xE62222);

        for (int l = totalHrts - 1; l >= 0; --l) {
            float const x = left + static_cast<float>(l % 10) * 8.0f;
            float       y = top - static_cast<float>(l / 10) * rowHeight;
            if (lowHealth) y += static_cast<float>(tickHash(tick, l) & 1u);

            bool const bgOk = drawHudSprite(r, "textures/ui/heart_background", x, y, alpha);
            int const  q    = l * 2;
            if (l >= healthHrts) {
                int const rem = q - healthHrts * 2;
                if (rem < absorb) {
                    bool const half = rem + 1 == absorb;
                    if (!bgOk || !drawHudSprite(r, half ? "textures/ui/absorption_heart_half" : "textures/ui/absorption_heart", x, y, alpha)) {
                        drawHeartIcon(r, x, y, half ? 1 : 2, Color::fromHex(0xE6C222), alpha);
                    }
                }
            } else if (q < hp) {
                bool const half = q + 1 == hp;
                if (!bgOk || !drawHudSprite(r, half ? halfTex : fullTex, x, y, alpha)) {
                    drawHeartIcon(r, x, y, half ? 1 : 2, heartCol, alpha);
                }
            } else if (!bgOk) {
                drawHeartIcon(r, x, y, 0, heartCol, alpha);
            }
        }

        // Armor: one row above the topmost heart row
        if (snap.armor > 0) {
            float const ay = top - static_cast<float>(rows - 1) * rowHeight - 10.0f;
            for (int k = 0; k < 10; ++k) {
                float const ax  = left + static_cast<float>(k) * 8.0f;
                int const   st  = (k * 2 + 1 < snap.armor) ? 2 : (k * 2 + 1 == snap.armor ? 1 : 0);
                char const* tex = st == 2 ? "textures/ui/armor_full" : st == 1 ? "textures/ui/armor_half" : "textures/ui/armor_empty";
                if (!drawHudSprite(r, tex, ax, ay, alpha)) drawArmorIcon(r, ax, ay, st, alpha);
            }
        }

        // Hunger: right to left from the hotbar's right edge; jitters when saturation is empty
        bool const  hungerFx = snap.hasHungerFx;
        char const* bgTex    = hungerFx ? "textures/ui/hunger_effect_background" : "textures/ui/hunger_background";
        char const* fTex     = hungerFx ? "textures/ui/hunger_effect_full" : "textures/ui/hunger_full";
        char const* hTex     = hungerFx ? "textures/ui/hunger_effect_half" : "textures/ui/hunger_half";
        bool const  jitter   = snap.saturation <= 0.0f && (tick % (snap.hunger * 3 + 1)) == 0;
        for (int k = 0; k < 10; ++k) {
            float const fx = geo.hungerRow.x1 - static_cast<float>(k) * 8.0f - 9.0f;
            float       fy = geo.hungerRow.y0;
            if (jitter) fy += static_cast<float>(static_cast<int>(tickHash(tick, 100 + k) % 3u) - 1);
            int const st = (k * 2 + 1 < snap.hunger) ? 2 : (k * 2 + 1 == snap.hunger ? 1 : 0);
            bool const ok = drawHudSprite(r, bgTex, fx, fy, alpha) && (st == 0 || drawHudSprite(r, st == 2 ? fTex : hTex, fx, fy, alpha));
            if (!ok) drawFoodIcon(r, fx, fy, st, hungerFx, alpha);
        }

        // Air bubbles (Java: full = ceil((air - 2) * 10 / max), popping = ceil(air * 10 / max) - full)
        if ((snap.isUnderwater || snap.air < snap.maxAir) && snap.maxAir > 0) {
            int const air  = std::clamp(snap.air, 0, snap.maxAir);
            int const full = static_cast<int>(std::ceil(static_cast<double>(air - 2) * 10.0 / snap.maxAir));
            int const pop  = static_cast<int>(std::ceil(static_cast<double>(air) * 10.0 / snap.maxAir)) - full;
            for (int i = 0; i < full + pop; ++i) {
                float const bx      = geo.airRow.x1 - static_cast<float>(i) * 8.0f - 9.0f;
                bool const  popping = i >= full;
                if (!drawHudSprite(r, popping ? "textures/ui/bubble_pop" : "textures/ui/bubble", bx, geo.airRow.y0, alpha)) {
                    drawBubbleIcon(r, bx, geo.airRow.y0, popping, alpha);
                }
            }
        }
    }

    // 3. Experience bar 182x5 (fill = progress * 183 px) + outlined level number
    if (cfg.javaXpBar && !snap.isCreative && !snap.isSpectator) {
        float const fillW = std::floor(std::clamp(snap.xpProgress, 0.0f, 1.0f) * 183.0f);
        Color const tint(1, 1, 1, alpha);
        if (r.drawVanillaTexture("textures/ui/experiencebarempty", geo.xpBar, 0.0f, 0.0f, 1.0f, 1.0f, tint)) {
            if (fillW > 0.0f) {
                float const fw = std::min(fillW, geo.xpBar.width());
                r.drawVanillaTexture(
                    "textures/ui/experiencebarfull",
                    Rect::xywh(geo.xpBar.x0, geo.xpBar.y0, fw, geo.xpBar.height()),
                    0.0f,
                    0.0f,
                    fw / geo.xpBar.width(),
                    1.0f,
                    tint
                );
            }
        } else {
            r.fillRect(geo.xpBar, Color::fromHex(0x000000, 0.85f * alpha));
            r.fillRect(geo.xpBar.inset(1.0f), Color::fromHex(0x1E2E1A, 0.90f * alpha));
            float const fw = std::min(fillW, geo.xpBar.width() - 2.0f);
            if (fw > 0.0f) {
                r.fillRect(Rect::xywh(geo.xpBar.x0 + 1.0f, geo.xpBar.y0 + 1.0f, fw, geo.xpBar.height() - 2.0f), Color::fromHex(0x80FF20, alpha));
            }
        }
        if (snap.xpLevel > 0) {
            drawOutlinedText(
                r,
                Rect::xywh(geo.xpBar.x0, geo.xpLevelY, geo.xpBar.width(), 9.0f),
                std::to_string(snap.xpLevel),
                Color::fromHex(0x80FF20, alpha),
                1.0f
            );
        }
    }

    // 4. Held item name fade above the hotbar (white, centered)
    if (cfg.javaHeldItemName && !snap.heldItemName.empty() && snap.heldItemAlpha > 0.02f) {
        drawFormattedText(
            r,
            Rect::xywh(0.0f, geo.heldItemY, screenW, 9.0f),
            snap.heldItemName,
            Color::fromHex(0xFFFFFF, std::clamp(snap.heldItemAlpha, 0.0f, 1.0f) * alpha),
            1.0f,
            TextAlign::Center,
            true
        );
    }

    // 5. Boss bars: from y = 12, 19px apart, until y >= screenHeight / 3
    if (cfg.javaBossBar && !snap.bossBars.empty()) {
        float const cx = std::floor(screenW * 0.5f);
        float       by = 12.0f;
        for (auto const& bb : snap.bossBars) {
            drawFormattedText(r, Rect::xywh(0.0f, by - 9.0f, screenW, 9.0f), bb.title, Color::fromHex(0xFFFFFF, alpha), 1.0f, TextAlign::Center, true);
            Rect const bar = Rect::xywh(cx - 91.0f, by, 182.0f, 5.0f);
            r.fillRect(bar, Color::fromHex(0x000000, 0.80f * alpha));
            Color const col = bossBarColor(bb.colorId);
            r.fillRect(bar.inset(1.0f), col.darkened(0.28f).withAlpha(alpha));
            float const fw = std::floor((bar.width() - 2.0f) * std::clamp(bb.progress, 0.0f, 1.0f));
            if (fw > 0.0f) {
                r.fillRect(Rect::xywh(bar.x0 + 1.0f, bar.y0 + 1.0f, fw, bar.height() - 2.0f), col.withAlpha(alpha));
            }
            int const notches = (bb.overlay == 1) ? 6 : (bb.overlay == 2) ? 10 : (bb.overlay == 3) ? 12 : (bb.overlay == 4) ? 20 : 0;
            for (int n = 1; n < notches; ++n) {
                float const nx = bar.x0 + (bar.width() * static_cast<float>(n)) / static_cast<float>(notches);
                r.fillRect(Rect::xywh(std::floor(nx), bar.y0, 1.0f, bar.height()), Color::fromHex(0x000000, 0.65f * alpha));
            }
            by += 19.0f;
            if (by >= screenH / 3.0f) break;
        }
    }

    // 6. Status effects (Java Gui#renderEffects): beneficial row y = 1, harmful row y = 27, 25px columns from the right
    if (cfg.javaStatusEffects && !snap.effects.empty()) {
        int benCount  = 0;
        int harmCount = 0;
        for (auto const& fx : snap.effects) {
            float bx = screenW;
            float by = 1.0f;
            if (fx.isBeneficial) {
                bx -= 25.0f * static_cast<float>(++benCount);
            } else {
                bx -= 25.0f * static_cast<float>(++harmCount);
                by += 26.0f;
            }
            Rect const box = Rect::xywh(bx, by, 24.0f, 24.0f);

            Color const borderCol = fx.ambient ? Color::fromHex(0x55FFFF, alpha) : Color::fromHex(0x8B8B8B, alpha);
            r.fillRect(box, Color::fromHex(0x1E1E1E, 0.86f * alpha));
            r.drawBorder(box, Color::fromHex(0x000000, alpha), 1.0f);
            r.drawBorder(box.inset(1.0f), borderCol, 1.0f);

            // Only the icon fades when the effect ends within 200 ticks (Java formula).
            float iconAlpha = alpha;
            if (fx.durationTick >= 0 && fx.durationTick <= 200) {
                float const m = static_cast<float>(fx.durationTick);
                float const n = 10.0f - static_cast<float>(fx.durationTick / 20);
                float const f = std::clamp(m / 10.0f / 5.0f * 0.5f, 0.0f, 0.5f)
                              + std::cos(m * 3.14159265f / 5.0f) * std::clamp(n / 10.0f * 0.25f, 0.0f, 0.25f);
                iconAlpha *= std::clamp(f, 0.0f, 1.0f);
            }

            char const* texPath  = mobEffectTexturePath(fx.effectId);
            Rect const  iconRect = Rect::xywh(box.x0 + 3.0f, box.y0 + 3.0f, 18.0f, 18.0f);
            bool const  drewTex  = (texPath && texPath[0] != '\0')
                                && r.drawVanillaTexture(texPath, iconRect, 0.0f, 0.0f, 1.0f, 1.0f, Color(1, 1, 1, iconAlpha));
            if (!drewTex) {
                r.fillRect(iconRect.inset(2.0f), fx.iconColor.withAlpha(0.85f * iconAlpha));
                r.drawText(iconRect, mobEffectShortGlyph(fx.effectId), Color::fromHex(0xFFFFFF, iconAlpha), 1.0f, TextAlign::Center, true);
            }
        }
    }

    // 7. Sidebar scoreboard (Java Gui#displayScoreboardSidebar, 1.20.3+), text without shadow
    if (cfg.javaScoreboard && snap.scoreboard.visible && !snap.scoreboard.entries.empty()) {
        int const   l      = std::min<int>(static_cast<int>(snap.scoreboard.entries.size()), 15);
        float const titleW = std::ceil(r.measureText(stripMcFormatting(snap.scoreboard.title), 1.0f));
        float const sepW   = std::ceil(r.measureText(": ", 1.0f));
        float       j      = titleW;
        for (int i = 0; i < l; ++i) {
            auto const& e      = snap.scoreboard.entries[static_cast<size_t>(i)];
            float const nameW  = std::ceil(r.measureText(stripMcFormatting(e.name), 1.0f));
            float const scoreW = std::ceil(r.measureText(std::to_string(e.score), 1.0f));
            j                  = std::max(j, nameW + (scoreW > 0.0f ? sepW + scoreW : 0.0f));
        }
        int const   m  = l * 9;
        float const n  = std::floor(screenH / 2.0f) + static_cast<float>(m / 3);
        float const p  = std::floor(screenW) - j - 3.0f;
        float const q  = std::floor(screenW) - 3.0f + 2.0f;
        float const t0 = n - static_cast<float>(l * 9);

        r.fillRect(Rect(p - 2.0f, t0 - 10.0f, q, t0 - 1.0f), pal.scoreboardHeaderBg.withAlpha(pal.scoreboardHeaderBg.a * alpha));
        r.fillRect(Rect(p - 2.0f, t0 - 1.0f, q, n), pal.scoreboardBodyBg.withAlpha(pal.scoreboardBodyBg.a * alpha));
        drawFormattedText(
            r,
            Rect::xywh(std::floor(p + j / 2.0f - titleW / 2.0f), t0 - 9.0f, titleW + 2.0f, 9.0f),
            snap.scoreboard.title,
            Color::fromHex(0xFFFFFF, alpha),
            1.0f,
            TextAlign::Left,
            false
        );

        for (int u = 0; u < l; ++u) {
            auto const&       e      = snap.scoreboard.entries[static_cast<size_t>(u)];
            float const       v      = n - static_cast<float>((l - u) * 9);
            std::string const score  = std::to_string(e.score);
            float const       scoreW = std::ceil(r.measureText(score, 1.0f));
            drawFormattedText(r, Rect::xywh(p, v, j + 2.0f, 9.0f), e.name, Color::fromHex(0xFFFFFF, alpha), 1.0f, TextAlign::Left, false);
            r.drawText(Rect::xywh(q - scoreW, v, scoreW + 2.0f, 9.0f), score, pal.scoreboardNumberRed.withAlpha(alpha), 1.0f, TextAlign::Left, false);
        }
    }
}
} // namespace javaui::ui
