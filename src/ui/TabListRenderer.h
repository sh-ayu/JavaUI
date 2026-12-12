#pragma once

#include "core/JavaUIConfig.h"
#include "core/TabListModel.h"
#include "ui/IRenderer.h"

namespace javaui::ui {

void renderJavaTabList(
    IRenderer&             r,
    TabListSnapshot const& snap,
    TabModuleConfig const& cfg,
    UiStyle                style,
    float                  screenW,
    float                  screenH,
    double                 nowSec
);

} // namespace javaui::ui
