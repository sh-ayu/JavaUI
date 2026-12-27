#include "mod/GameRuleBridge.h"

#include "mod/LLCompat.h"

#include <cctype>
#include <string>
#include <variant>

#include <ll/api/io/Logger.h>

#include <mc/deps/cereal/schema/dynamic/NullType.h>
#include <mc/world/level/LevelSettings.h>
#include <mc/world/level/storage/GameRule.h>
#include <mc/world/level/storage/GameRules.h>

using llcompat::raw;

namespace javaui::mod::GameRuleBridge {
namespace {

using RuleVariant = std::variant<::cereal::NullType, bool, int, float>;

bool equalsNoCase(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) return false;
    }
    return true;
}

std::vector<::GameRule>& rulesOf(LevelSettings& settings) {
    return raw(raw(settings.mGameRules).mGameRules);
}

} // namespace

std::vector<GameRuleValue> readDefaults(ll::io::Logger& log) noexcept {
    std::vector<GameRuleValue> out;
    try {
        LevelSettings settings;
        std::string   skipped;
        for (auto const& rule : rulesOf(settings)) {
            RuleVariant const& value = raw(rule.mValue);
            GameRuleValue      v;
            v.name = raw(rule.mName);
            if (rule.mType == ::GameRule::Type::Bool && std::holds_alternative<bool>(value)) {
                v.kind    = GameRuleKind::Bool;
                v.boolVal = std::get<bool>(value);
            } else if (rule.mType == ::GameRule::Type::Int && std::holds_alternative<int>(value)) {
                v.kind   = GameRuleKind::Int;
                v.intVal = std::get<int>(value);
            } else {
                continue;
            }
            if (!findGameRuleSpec(v.name)) skipped += (skipped.empty() ? "" : ",") + v.name;
            out.push_back(std::move(v));
        }
        log.info("JavaUI: Bedrock game rules read: {} (not offered: {})", out.size(), skipped.empty() ? "-" : skipped);
    } catch (std::exception const& e) {
        log.warn("JavaUI: reading Bedrock's game rules failed: {}", e.what());
        out.clear();
    } catch (...) {
        log.warn("JavaUI: reading Bedrock's game rules failed");
        out.clear();
    }
    return out;
}

int applyOverrides(LevelSettings& settings, std::vector<GameRuleValue> const& overrides, bool& cheatRuleChanged, ll::io::Logger& log) noexcept {
    cheatRuleChanged = false;
    int written      = 0;
    try {
        auto& rules = rulesOf(settings);
        for (auto const& o : overrides) {
            ::GameRule* target = nullptr;
            for (auto& rule : rules) {
                if (equalsNoCase(raw(rule.mName), o.name)) {
                    target = &rule;
                    break;
                }
            }
            ::GameRule::Type const wantType = (o.kind == GameRuleKind::Bool) ? ::GameRule::Type::Bool : ::GameRule::Type::Int;
            if (!target || target->mType != wantType) {
                log.warn("JavaUI: game rule {} not found in Bedrock's rules; not set", o.name);
                continue;
            }
            RuleVariant const value = (o.kind == GameRuleKind::Bool) ? RuleVariant(o.boolVal) : RuleVariant(o.intVal);
            auto const&       validate = raw(target->mValidateValueCallback);
            if (validate) {
                ::GameRule::ValidationError err{};
                if (!validate(value, &err)) {
                    log.warn("JavaUI: Bedrock rejected game rule {} = {}", o.name, o.kind == GameRuleKind::Bool ? (o.boolVal ? 1 : 0) : o.intVal);
                    continue;
                }
            }
            raw(target->mValue) = value;
            if (target->mRequiresCheats) cheatRuleChanged = true;
            ++written;
        }
    } catch (std::exception const& e) {
        log.warn("JavaUI: setting game rules failed: {}", e.what());
    } catch (...) {
        log.warn("JavaUI: setting game rules failed");
    }
    return written;
}

} // namespace javaui::mod::GameRuleBridge
