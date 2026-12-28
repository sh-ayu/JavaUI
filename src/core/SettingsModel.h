#pragma once

#include <string>
#include <vector>

namespace javaui {

enum class SettingControlKind {
    Toggle,
    Slider,
    Cycle,
};

struct GameSettingItem {
    std::string              id;
    std::string              category; // "Video", "Audio", "Controls", "JavaUI"
    std::string              label; // translation key (core/Lang.h)
    SettingControlKind       kind       = SettingControlKind::Toggle;
    bool                     boolVal    = false;
    float                    floatVal   = 0.0f;
    float                    minVal     = 0.0f;
    float                    maxVal     = 1.0f;
    float                    step       = 1.0f;
    std::string              unit;   // "%", or a value-format translation key such as "options.chunks"
    int                      cycleIndex = 0;
    std::vector<std::string> cycleLabels; // translation keys

    std::string formattedValue() const; // localized value text
    std::string displayLabel() const;   // localized "label: value" (Java options.generic_value)
};

std::vector<GameSettingItem> buildDefaultSettingsList();

// Java's frame rate slider (260 = unlimited) <-> Bedrock's option (0 = unlimited). Bedrock replaces a value that is
// not one of its choices, so the nearest choice is written.
int   frameRateToOption(float slider, std::vector<int> const& choices) noexcept;
float frameRateFromOption(int value) noexcept;

} // namespace javaui
