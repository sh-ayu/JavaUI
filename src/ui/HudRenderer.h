#pragma once

#include "core/HudModel.h"
#include "core/JavaUIConfig.h"
#include "ui/IRenderer.h"

namespace javaui::ui {

void renderJavaHud(
    IRenderer&             r,
    HudSnapshot const&     snap,
    HudModuleConfig const& cfg,
    UiStyle                style,
    float                  screenW,
    float                  screenH,
    double                 nowSec
);

} // namespace javaui::ui
