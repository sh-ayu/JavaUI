#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace javaui {

// Java 1.21.11 GameRuleCategory, in its sort order (EditGameRulesScreen lists the categories in this order).
enum class GameRuleCategory : unsigned char {
    Player,
    Mobs,
    Spawning,
    Drops,
    Updates,
    Chat,
    Misc,
};

enum class GameRuleKind : unsigned char {
    Bool,
    Int,
};

// One Bedrock game rule the Java-style Edit Game Rules screen offers. `bedrockName` is compared without case
// against GameRule::mName (Bedrock stores names such as "keepInventory"). `labelKey` is Java's translation key
// where Java has the same rule, otherwise a "javaui.gamerule.*" key. `category` follows Java's grouping (Bedrock-
// only rules go where Java would put them). Within a category the table keeps Java's id order.
struct GameRuleSpec {
    std::string_view bedrockName;
    std::string_view labelKey;
    GameRuleCategory category;
    GameRuleKind     kind;
    int              minValue = 0; // Int rules: accepted range (Bedrock's own validation is applied as well)
    int              maxValue = 2147483647;
};

std::span<GameRuleSpec const> gameRuleSpecs() noexcept;
GameRuleSpec const*           findGameRuleSpec(std::string_view bedrockName) noexcept;
std::string_view              gameRuleCategoryKey(GameRuleCategory category) noexcept;

// A rule value as read from (or written to) Bedrock's LevelSettings.
struct GameRuleValue {
    std::string  name; // Bedrock's spelling (GameRule::mName)
    GameRuleKind kind     = GameRuleKind::Bool;
    bool         boolVal  = false;
    int          intVal   = 0;

    bool operator==(GameRuleValue const&) const = default;
};

// The rules Bedrock reported (`bedrockDefaults`, in its order) that the screen can show: those with a table entry
// of the same kind. Ordered by Java category, then by the table order.
std::vector<GameRuleValue> displayableGameRules(std::vector<GameRuleValue> const& bedrockDefaults);

// Java IntegerRuleEntry: the text must be a whole number (optional leading '-', digits only, no spaces) inside the
// rule's range. nullopt when it is not.
std::optional<int> parseGameRuleInt(std::string_view text, GameRuleSpec const& spec) noexcept;

// What changed from the defaults: the entries of `edited` whose value differs from the same-named default.
std::vector<GameRuleValue> changedGameRules(std::vector<GameRuleValue> const& defaults, std::vector<GameRuleValue> const& edited);

// `defaults` with the values in `overrides` applied (matched by name; unknown names are ignored).
std::vector<GameRuleValue> applyGameRuleOverrides(std::vector<GameRuleValue> defaults, std::vector<GameRuleValue> const& overrides);

} // namespace javaui
