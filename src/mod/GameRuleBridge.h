#pragma once

#include "core/GameRules.h"

#include <vector>

class LevelSettings;

namespace ll::io {
class Logger;
}

namespace javaui::mod {

// Bedrock side of the Edit Game Rules screen: the rules live in LevelSettings::mGameRules (GameRules::mGameRules,
// a vector<GameRule> filled by the GameRules constructor). GameRules::_setGameRule is MCNAPI (not linkable), so
// values are written to GameRule::mValue directly, after the rule's own validate callback accepts them.
namespace GameRuleBridge {

// The rules of a default LevelSettings (bool and int rules only). Empty when they cannot be read.
std::vector<GameRuleValue> readDefaults(ll::io::Logger& log) noexcept;

// Writes `overrides` (matched by name, case-insensitive, and kind) into `settings`. Returns how many were written;
// `cheatRuleChanged` is set when one of them is a rule Bedrock marks as requiring cheats.
int applyOverrides(LevelSettings& settings, std::vector<GameRuleValue> const& overrides, bool& cheatRuleChanged, ll::io::Logger& log) noexcept;

} // namespace GameRuleBridge
} // namespace javaui::mod
