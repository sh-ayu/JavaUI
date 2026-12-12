#pragma once

#include "core/JavaUIConfig.h"
#include "core/TooltipModel.h"
#include "ui/IRenderer.h"

namespace javaui::ui {

// Renders authentic Minecraft: Java Edition purple-gradient tooltip (#100010 bg + #5000FF->#28007F border).
void renderJavaTooltip(
    IRenderer&         r,
    TooltipData const& data,
    UiStyle            style,
    float              screenW,
    float              screenH,
    float              textScale = 1.0f
);

} // namespace javaui::ui
