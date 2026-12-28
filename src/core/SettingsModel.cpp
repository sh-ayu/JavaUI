#include "core/SettingsModel.h"

#include "core/Lang.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace javaui {

std::string GameSettingItem::formattedValue() const {
    if (kind == SettingControlKind::Toggle) {
        return std::string(tr(boolVal ? "options.on" : "options.off"));
    }
    if (kind == SettingControlKind::Cycle) {
        if (cycleIndex >= 0 && cycleIndex < static_cast<int>(cycleLabels.size())) {
            return std::string(tr(cycleLabels[static_cast<size_t>(cycleIndex)]));
        }
        return "-";
    }
    char buf[32];
    if (step >= 1.0f) {
        int v = static_cast<int>(std::lround(floatVal));
        if (id == "max_fps" && v >= 260) return std::string(tr("options.framerateLimit.max"));
        std::snprintf(buf, sizeof(buf), "%d", v);
        return unit.empty() ? std::string(buf) : trf(unit, {buf});
    }
    if (unit == "%") {
        std::snprintf(buf, sizeof(buf), "%d%%", static_cast<int>(std::lround(floatVal * 100.0f)));
        return buf;
    }
    std::snprintf(buf, sizeof(buf), "%.2f", floatVal);
    return unit.empty() ? std::string(buf) : trf(unit, {buf});
}

std::string GameSettingItem::displayLabel() const {
    std::string const value = formattedValue();
    return trf("options.generic_value", {tr(label), value});
}

int frameRateToOption(float slider, std::vector<int> const& choices) noexcept {
    if (slider >= 260.0f) return 0;
    int const wanted = static_cast<int>(slider + 0.5f);
    int       best   = 0;
    for (int const choice : choices) {
        if (choice > 0 && (best == 0 || std::abs(choice - wanted) < std::abs(best - wanted))) best = choice;
    }
    return best > 0 ? best : wanted;
}

float frameRateFromOption(int value) noexcept {
    return value <= 0 ? 260.0f : std::clamp(static_cast<float>(value), 30.0f, 260.0f);
}

std::vector<GameSettingItem> buildDefaultSettingsList() {
    std::vector<GameSettingItem> list;

    auto addSlider = [&](std::string id, std::string cat, std::string label, float v, float mn, float mx, float st, std::string unit) {
        GameSettingItem it;
        it.id       = std::move(id);
        it.category = std::move(cat);
        it.label    = std::move(label);
        it.kind     = SettingControlKind::Slider;
        it.floatVal = v;
        it.minVal   = mn;
        it.maxVal   = mx;
        it.step     = st;
        it.unit     = std::move(unit);
        list.push_back(std::move(it));
    };

    auto addToggle = [&](std::string id, std::string cat, std::string label, bool v) {
        GameSettingItem it;
        it.id       = std::move(id);
        it.category = std::move(cat);
        it.label    = std::move(label);
        it.kind     = SettingControlKind::Toggle;
        it.boolVal  = v;
        list.push_back(std::move(it));
    };

    auto addCycle = [&](std::string id, std::string cat, std::string label, int idx, std::vector<std::string> labels) {
        GameSettingItem it;
        it.id          = std::move(id);
        it.category    = std::move(cat);
        it.label       = std::move(label);
        it.kind        = SettingControlKind::Cycle;
        it.cycleIndex  = idx;
        it.cycleLabels = std::move(labels);
        list.push_back(std::move(it));
    };

    // Video Settings (Java Edition options naming)
    addSlider("fov", "Video", "options.fov", 70.0f, 30.0f, 110.0f, 1.0f, "");
    addCycle("graphics_mode", "Video", "graphics.mode", 0, {"graphics.simple", "graphics.fancy", "graphics.advanced"});
    addSlider("render_distance", "Video", "options.renderDistance", 12.0f, 5.0f, 48.0f, 1.0f, "options.chunks");
    addSlider("max_fps", "Video", "options.framerateLimit", 260.0f, 30.0f, 260.0f, 10.0f, "options.framerate");
    addSlider("gamma", "Video", "options.gamma", 0.5f, 0.0f, 1.0f, 0.05f, "%");
    addToggle("fullscreen", "Video", "options.fullscreen", false);
    addToggle("vsync", "Video", "options.vsync", true);
    addToggle("view_bobbing", "Video", "options.viewBobbing", true);
    addToggle("smooth_lighting", "Video", "options.ao", true);
    addToggle("fancy_leaves", "Video", "javaui.options.fancyLeaves", true);
    addToggle("render_clouds", "Video", "options.renderClouds", true);

    // Music & Sounds
    addSlider("master_volume", "Audio", "soundCategory.master", 1.0f, 0.0f, 1.0f, 0.05f, "%");
    addSlider("music_volume", "Audio", "soundCategory.music", 0.5f, 0.0f, 1.0f, 0.05f, "%");
    addSlider("sound_volume", "Audio", "javaui.options.soundEffects", 1.0f, 0.0f, 1.0f, 0.05f, "%");

    // Controls
    addSlider("mouse_sensitivity", "Controls", "options.sensitivity", 0.5f, 0.05f, 1.0f, 0.05f, "%");
    addToggle("invert_y", "Controls", "options.invertMouse", false);
    addToggle("auto_jump", "Controls", "options.autoJump", false);

    // JavaUI module toggles
    addSlider("javaui_scale", "JavaUI", "javaui.setting.scale", 1.0f, 0.5f, 1.5f, 0.1f, "%");
    addToggle("javaui_menu", "JavaUI", "javaui.setting.menu", true);
    addToggle("javaui_hud", "JavaUI", "javaui.setting.hud", true);
    addToggle("javaui_tab", "JavaUI", "javaui.setting.tab", true);
    addToggle("javaui_container", "JavaUI", "javaui.setting.container", true);
    addToggle("javaui_tooltip", "JavaUI", "javaui.setting.tooltip", true);
    addToggle("javaui_adv_tooltip", "JavaUI", "javaui.setting.adv_tooltip", false);
    addToggle("javaui_hotbar", "JavaUI", "javaui.setting.hotbar", true);
    addToggle("javaui_status", "JavaUI", "javaui.setting.status", true);
    addToggle("javaui_effects", "JavaUI", "javaui.setting.effects", true);
    addToggle("javaui_scoreboard", "JavaUI", "javaui.setting.scoreboard", true);

    return list;
}

} // namespace javaui
