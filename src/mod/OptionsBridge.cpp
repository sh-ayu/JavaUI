#include "mod/OptionsBridge.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include <mc/client/game/ClientInstance.h>
#include <mc/client/options/IOptionRegistry.h>
#include <mc/options/option_types/BoolOption.h>
#include <mc/options/option_types/IntOption.h>
#include <mc/options/option_types/Option.h>
#include <mc/options/option_types/OptionID.h>
#include <mc/options/option_types/OptionType.h>

namespace javaui::mod {
namespace {

bool mapSettingToOptionId(std::string const& id, OptionID& out) noexcept {
    if (id == "fov") { out = OptionID::FieldOfView; return true; }
    if (id == "render_distance") { out = OptionID::ViewDistance; return true; }
    if (id == "gamma") { out = OptionID::Gamma; return true; }
    if (id == "fullscreen") { out = OptionID::Fullscreen; return true; }
    if (id == "vsync") { out = OptionID::Vsync; return true; }
    if (id == "view_bobbing") { out = OptionID::ViewBobbing; return true; }
    if (id == "smooth_lighting") { out = OptionID::SmoothLighting; return true; }
    if (id == "fancy_leaves") { out = OptionID::Transparentleaves; return true; }
    if (id == "render_clouds") { out = OptionID::RenderClouds; return true; }
    if (id == "master_volume") { out = OptionID::VolumeMain; return true; }
    if (id == "music_volume") { out = OptionID::VolumeMusic; return true; }
    if (id == "sound_volume") { out = OptionID::VolumeSound; return true; }
    if (id == "mouse_sensitivity") { out = OptionID::Sensitivity; return true; }
    if (id == "invert_y") { out = OptionID::InvertMouse; return true; }
    if (id == "auto_jump") { out = OptionID::AutoJump; return true; }
    return false;
}

Option* findOption(IOptionRegistry& reg, OptionID id, OptionType type, OptionType alternative) {
    if (!reg.isValidOption(id)) return nullptr;
    auto found = reg.getIfValid(id);
    if (!found.has_value() || !*found || !(*found)->mImpl.get()) return nullptr;
    OptionType const actual = (*found)->mImpl.get()->mOptionType;
    return actual == type || actual == alternative ? *found : nullptr;
}

BoolOption* graphicsSwitchOption(IOptionRegistry& reg) {
    return static_cast<BoolOption*>(findOption(reg, OptionID::GraphicsModeSwitch, OptionType::Boolean, OptionType::Boolean));
}

IntOption* intOption(IOptionRegistry& reg, OptionID id) {
    return static_cast<IntOption*>(findOption(reg, id, OptionType::Int, OptionType::Enum));
}

// Goes through the options only, as Bedrock's own settings do: the change handler of GraphicsMode applies the mode.
// Do not call IAdvancedGraphicsOptions: in 1.26.60 its SDK vtable is 5 slots off, so canSwitchGraphicsModeInGame()
// runs isRayTracingAvailable() and setGraphicsMode() runs setLightingModel().
// The chosen mode is the option's value. IOptionRegistry::getGraphicsMode() also asks the renderer, which follows a
// switch to Vibrant Visuals only later, so right after set() it does not tell whether the mode is supported.
bool graphicsMode(ClientInstance& client, GameSettingItem& item, bool apply) {
    auto& reg    = client.getOptions();
    auto* option = intOption(reg, OptionID::GraphicsMode);
    if (!option) return false;
    auto const* allowed = graphicsSwitchOption(reg);
    bool const  locked  = (client.hasLevel() || client.isPlaying()) && !(allowed && allowed->mValue);
    int const   current = option->mValue;
    constexpr int kRayTraced = static_cast<int>(GraphicsMode::RayTraced);
    if (current < 0 || current > kRayTraced) return false;
    if (apply) {
        if (locked || current == kRayTraced || item.cycleIndex < 0 || item.cycleIndex >= kRayTraced) return false;
        option->set(item.cycleIndex, true);
        reg.saveIfNeeded();
        return option->mValue == item.cycleIndex;
    }
    item.cycleIndex = current;
    if (current == kRayTraced) item.cycleLabels.push_back("graphics.rtx");
    if (locked || current == kRayTraced) {
        item.cycleLabels = {item.cycleLabels.at(item.cycleIndex)};
        item.cycleIndex = 0;
    }
    return true;
}

// Bedrock keeps one limit for Vibrant Visuals and one for the other modes. The slider sets both.
bool readFrameRate(IOptionRegistry& reg, GameSettingItem& item) {
    auto const* mode   = intOption(reg, OptionID::GraphicsMode);
    bool const  vv     = mode && mode->mValue == static_cast<int>(GraphicsMode::Advanced);
    auto const* option = intOption(reg, vv ? OptionID::MaxFramerateVibrantVisuals : OptionID::MaxFramerate);
    if (!option) return false;
    item.floatVal = frameRateFromOption(option->mValue);
    return true;
}

bool applyFrameRate(IOptionRegistry& reg, float slider) {
    int  found = 0;
    bool all   = true;
    for (auto const id : {OptionID::MaxFramerate, OptionID::MaxFramerateVibrantVisuals}) {
        auto* option = intOption(reg, id);
        if (!option) continue;
        int const value = frameRateToOption(slider, option->mPossibleValues);
        option->set(value, true);
        ++found;
        all = all && option->mValue == value;
    }
    reg.saveIfNeeded();
    return found > 0 && all;
}

bool readRaw(IOptionRegistry& reg, OptionID id, std::string& out) noexcept {
    try {
        if (!reg.isValidOption(id)) return false;
        auto opt = reg.getIfValid(id);
        if (!opt.has_value() || !*opt) return false;
        std::vector<std::pair<std::string, std::string>> props;
        (*opt)->save(props);
        if (props.empty()) return false;
        out = props.front().second;
        return true;
    } catch (...) {
        return false;
    }
}

} // namespace

void OptionsBridge::readFromClient(ClientInstance& client, std::vector<GameSettingItem>& items) noexcept {
    try {
        IOptionRegistry& reg = client.getOptions();

        for (auto& it : items) {
            if (it.id == "graphics_mode") {
                if (!graphicsMode(client, it, false)) it.cycleLabels.clear();
                continue;
            }
            if (it.id == "max_fps") {
                readFrameRate(reg, it);
                continue;
            }
            if (it.category == "JavaUI") continue;
            OptionID oid{};
            if (!mapSettingToOptionId(it.id, oid)) continue;
            std::string raw;
            if (!readRaw(reg, oid, raw)) continue;

            if (it.kind == SettingControlKind::Toggle) {
                it.boolVal = (raw == "1" || raw == "true" || raw == "True");
            } else if (it.kind == SettingControlKind::Slider) {
                float v = it.floatVal;
                auto [ptr, ec] = std::from_chars(raw.data(), raw.data() + raw.size(), v);
                if (ec == std::errc{} && ptr != raw.data() && std::isfinite(v)) {
                    it.floatVal = std::clamp(v, it.minVal, it.maxVal);
                }
            }
        }
    } catch (...) {
    }
}

bool OptionsBridge::allowGraphicsSwitch(ClientInstance& client) noexcept {
    try {
        if (client.hasLevel() || client.isPlaying()) return false;
        auto& reg = client.getOptions();
        auto* option = graphicsSwitchOption(reg);
        if (!option || option->mValue) return false;
        option->set(true, true); // notifies the engine like Bedrock's own toggle
        reg.saveIfNeeded();
        return option->mValue;
    } catch (...) {
        return false;
    }
}

bool OptionsBridge::applyToClient(ClientInstance& client, GameSettingItem const& it) noexcept {
    try {
        if (it.id == "graphics_mode") {
            auto request = it;
            return graphicsMode(client, request, true);
        }
        if (it.id == "max_fps") return applyFrameRate(client.getOptions(), it.floatVal);
        if (it.category == "JavaUI") return false;
        IOptionRegistry& reg = client.getOptions();

        OptionID oid{};
        if (!mapSettingToOptionId(it.id, oid)) return false;
        if (!reg.isValidOption(oid)) return false;
        auto optOpt = reg.getIfValid(oid);
        if (!optOpt.has_value() || !*optOpt) return false;
        Option* opt = *optOpt;

        if (it.kind == SettingControlKind::Toggle) {
            if (opt->mImpl.get() && opt->mImpl.get()->mOptionType == OptionType::Boolean) {
                static_cast<BoolOption*>(opt)->set(it.boolVal, true);
            } else {
                opt->load(it.boolVal ? "1" : "0");
            }
        } else if (it.kind == SettingControlKind::Slider) {
            if (it.step >= 1.0f) {
                opt->load(std::to_string(static_cast<int>(std::lround(it.floatVal))));
            } else {
                opt->load(std::to_string(it.floatVal));
            }
        }
        reg.saveIfNeeded();
        return true;
    } catch (...) {
        return false;
    }
}

} // namespace javaui::mod
