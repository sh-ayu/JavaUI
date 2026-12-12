#pragma once

#include "ui/IRenderer.h"

#include <cstdint>
#include <string>
#include <vector>

namespace javaui {

struct HudEffectEntry {
    uint32_t    effectId     = 0;
    std::string displayName;
    int         amplifier    = 0; // 0 = I, 1 = II ...
    int         durationTick = 0; // <0 = infinite
    bool        isBeneficial = true;
    bool        ambient      = false; // beacon effect (cyan-tinted frame in Java)
    ui::Color   iconColor    = ui::Color::fromHex(0x88CCFF);
};

struct HudBossBarEntry {
    std::string title;
    float       progress = 1.0f; // 0..1
    int         colorId  = 0;    // 0=pink, 1=blue, 2=red, 3=green, 4=yellow, 5=purple, 6=white
    int         overlay  = 0;    // 0=none, 1=6 notches, 2=10, 3=12, 4=20
};

struct HudScoreEntry {
    std::string name;
    int         score = 0;
};

struct HudScoreboardSnapshot {
    bool                       visible = false;
    std::string                title;
    std::vector<HudScoreEntry> entries;
};

struct HudSnapshot {
    bool        inWorld         = false;
    bool        hudHidden       = false;
    bool        isCreative      = false;
    bool        isSpectator     = false;
    bool        isUnderwater    = false;
    bool        hasOffhandItem  = false;
    int         selectedSlot    = 0; // 0..8
    std::string heldItemName;
    float       heldItemAlpha   = 0.0f;

    // Survival vitals (Java scale: 20 = 10 full icons)
    float health        = 20.0f;
    float maxHealth     = 20.0f;
    float absorption    = 0.0f;
    int   armor         = 0;
    int   hunger        = 20;
    float saturation    = 5.0f;
    int   air           = 300;
    int   maxAir        = 300;
    int   xpLevel       = 0;
    float xpProgress    = 0.0f; // 0..1
    bool  hasPoison     = false;
    bool  hasWither     = false;
    bool  hasHungerFx   = false;
    bool  isFrozen      = false;

    std::vector<HudEffectEntry>  effects;
    std::vector<HudBossBarEntry> bossBars;
    HudScoreboardSnapshot        scoreboard;
};

// Canonical Java Edition HUD geometry (in GUI pixels).
struct JavaHudGeometry {
    ui::Rect hotbar;         // 182x22 centered at bottom
    ui::Rect offhandSlot;    // 29x24 at (hotbarX - 29, screenH - 23), Java hotbar_offhand_left
    ui::Rect xpBar;          // 182x5 at y = screenH - 29
    float    xpLevelY = 0.0f;// centered above xpBar (screenH - 35)
    ui::Rect healthRow;      // left half above xpBar (y = screenH - 39)
    ui::Rect armorRow;       // above healthRow (y = screenH - 49)
    ui::Rect hungerRow;      // right half above xpBar (y = screenH - 39)
    ui::Rect airRow;         // above hungerRow (y = screenH - 49)
    float    heldItemY = 0.0f;
};

JavaHudGeometry computeJavaHudGeometry(float screenW, float screenH, bool isCreative) noexcept;
std::string     formatEffectDurationJava(int ticks);
bool            isBeneficialMobEffect(uint32_t effectId) noexcept;
ui::Color       mobEffectAccentColor(uint32_t effectId) noexcept;
std::string     mobEffectShortGlyph(uint32_t effectId);
char const*     mobEffectTexturePath(uint32_t effectId) noexcept;

} // namespace javaui
