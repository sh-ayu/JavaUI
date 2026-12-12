#include "core/HudModel.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace javaui {

JavaHudGeometry computeJavaHudGeometry(float screenW, float screenH, bool isCreative) noexcept {
    JavaHudGeometry g{};
    float const cx       = std::floor(screenW * 0.5f);
    float const hotbarW  = 182.0f;
    float const hotbarH  = 22.0f;
    float const hotbarX  = cx - 91.0f;
    float const hotbarY  = screenH - hotbarH;

    g.hotbar      = ui::Rect::xywh(hotbarX, hotbarY, hotbarW, hotbarH);
    g.offhandSlot = ui::Rect::xywh(hotbarX - 29.0f, screenH - 23.0f, 29.0f, 24.0f); // Java hotbar_offhand_left 29x24
    g.xpBar       = ui::Rect::xywh(hotbarX, screenH - 29.0f, 182.0f, 5.0f);
    g.xpLevelY    = screenH - 35.0f; // Java: screenHeight - 31 - 4

    // Java Edition exact offsets: hearts/hunger at screenH - 39, armor/bubbles at screenH - 49
    g.healthRow = ui::Rect::xywh(hotbarX, screenH - 39.0f, 81.0f, 9.0f);
    g.armorRow  = ui::Rect::xywh(hotbarX, screenH - 49.0f, 81.0f, 9.0f);
    g.hungerRow = ui::Rect::xywh(cx + 10.0f, screenH - 39.0f, 81.0f, 9.0f);
    g.airRow    = ui::Rect::xywh(cx + 10.0f, screenH - 49.0f, 81.0f, 9.0f);
    g.heldItemY = isCreative ? (screenH - 45.0f) : (screenH - 59.0f);
    return g;
}

std::string formatEffectDurationJava(int ticks) {
    if (ticks < 0 || ticks >= 32767 * 20) return "**:**";
    int const totalSec = std::max(0, ticks / 20);
    int const mins     = totalSec / 60;
    int const secs     = totalSec % 60;
    char      buf[24];
    std::snprintf(buf, sizeof(buf), "%d:%02d", mins, secs);
    return buf;
}

bool isBeneficialMobEffect(uint32_t id) noexcept {
    // Bedrock MobEffect IDs (MobEffectIds.h: 24 Levitation, 25 Fatal Poison, 26 Conduit Power, 36 Raid Omen)
    switch (id) {
    case 2:  // Slowness
    case 4:  // Mining Fatigue
    case 7:  // Instant Damage
    case 9:  // Nausea
    case 15: // Blindness
    case 17: // Hunger
    case 18: // Weakness
    case 19: // Poison
    case 20: // Wither
    case 24: // Levitation
    case 25: // Fatal Poison
    case 28: // Bad Omen
    case 30: // Darkness
    case 31: // Trial Omen
    case 32: // Wind Charged
    case 33: // Weaving
    case 34: // Oozing
    case 35: // Infested
        return false;
    default:
        return true;
    }
}

ui::Color mobEffectAccentColor(uint32_t id) noexcept {
    switch (id) {
    case 1: return ui::Color::fromHex(0x7CAFC6);  // Speed
    case 2: return ui::Color::fromHex(0x5A6C81);  // Slowness
    case 3: return ui::Color::fromHex(0xD9C043);  // Haste
    case 4: return ui::Color::fromHex(0x4A4217);  // Mining Fatigue
    case 5: return ui::Color::fromHex(0x932423);  // Strength
    case 8: return ui::Color::fromHex(0x22FF4C);  // Jump Boost
    case 10: return ui::Color::fromHex(0xCD5CAB); // Regeneration
    case 11: return ui::Color::fromHex(0x99453A); // Resistance
    case 12: return ui::Color::fromHex(0xE49A3A); // Fire Resistance
    case 13: return ui::Color::fromHex(0x2E5299); // Water Breathing
    case 14: return ui::Color::fromHex(0x7F8392); // Invisibility
    case 15: return ui::Color::fromHex(0x1F1F23); // Blindness
    case 16: return ui::Color::fromHex(0x1F1FA1); // Night Vision
    case 17: return ui::Color::fromHex(0x587653); // Hunger
    case 18: return ui::Color::fromHex(0x484D48); // Weakness
    case 19: return ui::Color::fromHex(0x4E9331); // Poison
    case 20: return ui::Color::fromHex(0x352A27); // Wither
    case 22: return ui::Color::fromHex(0x2552A5); // Absorption
    case 27: return ui::Color::fromHex(0xFCEB6B); // Slow Falling
    case 28: return ui::Color::fromHex(0x0B6138); // Bad Omen
    case 29: return ui::Color::fromHex(0x44FF44); // Village Hero
    case 30: return ui::Color::fromHex(0x292721); // Darkness
    default: return ui::Color::fromHex(0x88B8E8);
    }
}

std::string mobEffectShortGlyph(uint32_t id) {
    switch (id) {
    case 1: return "SP";
    case 2: return "SL";
    case 3: return "HS";
    case 4: return "MF";
    case 5: return "ST";
    case 8: return "JP";
    case 9: return "NA";
    case 10: return "RG";
    case 11: return "RS";
    case 12: return "FR";
    case 13: return "WB";
    case 14: return "IN";
    case 15: return "BL";
    case 16: return "NV";
    case 17: return "HG";
    case 18: return "WK";
    case 19: return "PS";
    case 20: return "WT";
    case 21: return "HB";
    case 22: return "AB";
    case 24: return "LV";
    case 25: return "PS";
    case 26: return "CN";
    case 27: return "SF";
    case 28: return "BO";
    case 29: return "HV";
    case 30: return "DK";
    default: return "FX";
    }
}

char const* mobEffectTexturePath(uint32_t id) noexcept {
    switch (id) {
    case 1: return "textures/ui/speed_effect";
    case 2: return "textures/ui/slowness_effect";
    case 3: return "textures/ui/haste_effect";
    case 4: return "textures/ui/mining_fatigue_effect";
    case 5: return "textures/ui/strength_effect";
    case 6: return "textures/ui/heart";
    case 7: return "textures/ui/wither_heart";
    case 8: return "textures/ui/jump_boost_effect";
    case 9: return "textures/ui/nausea_effect";
    case 10: return "textures/ui/regeneration_effect";
    case 11: return "textures/ui/resistance_effect";
    case 12: return "textures/ui/fire_resistance_effect";
    case 13: return "textures/ui/water_breathing_effect";
    case 14: return "textures/ui/invisibility_effect";
    case 15: return "textures/ui/blindness_effect";
    case 16: return "textures/ui/night_vision_effect";
    case 17: return "textures/ui/hunger_effect";
    case 18: return "textures/ui/weakness_effect";
    case 19: return "textures/ui/poison_effect";
    case 20: return "textures/ui/wither_effect";
    case 21: return "textures/ui/health_boost_effect";
    case 22: return "textures/ui/absorption_effect";
    case 23: return "textures/ui/hunger_full";
    case 24: return "textures/ui/levitation_effect";
    case 25: return "textures/ui/poison_effect";
    case 26: return "textures/ui/conduit_power_effect";
    case 27: return "textures/ui/slow_falling_effect";
    case 28: return "textures/ui/bad_omen_effect";
    case 29: return "textures/ui/village_hero_effect";
    case 30: return "textures/ui/darkness_effect";
    case 31: return "textures/ui/trial_omen_effect";
    case 32: return "textures/ui/wind_charged_effect";
    case 33: return "textures/ui/weaving_effect";
    case 34: return "textures/ui/oozing_effect";
    case 35: return "textures/ui/infested_effect";
    case 36: return "textures/ui/raid_omen_effect";
    case 37: return "textures/ui/breath_of_the_nautilus_effect";
    case 38: return "textures/ui/frozen_effect";
    default: return "";
    }
}

} // namespace javaui
