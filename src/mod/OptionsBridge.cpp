#include "mod/OptionsBridge.h"

#include <charconv>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include <mc/client/game/ClientInstance.h>
#include <mc/client/options/IOptionRegistry.h>
#include <mc/options/option_types/BoolOption.h>
#include <mc/options/option_types/Option.h>
#include <mc/options/option_types/OptionID.h>
#include <mc/options/option_types/OptionType.h>

namespace javaui::mod {
namespace {

bool mapSettingToOptionId(std::string const& id, OptionID& out) noexcept {
    if (id == "fov") { out = OptionID::FieldOfView; return true; }
    if (id == "render_distance") { out = OptionID::ViewDistance; return true; }
    if (id == "max_fps") { out = OptionID::MaxFramerate; return true; }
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

bool OptionsBridge::applyToClient(ClientInstance& client, GameSettingItem const& it) noexcept {
    try {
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
