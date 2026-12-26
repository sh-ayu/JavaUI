// Pure helpers about Bedrock's JSON-UI screen names. Host tested.
#pragma once

#include <string_view>

namespace javaui::android {

enum class ViewKind {
    Ignored, // backgrounds and overlays that say nothing about the screen on top
    Title,   // start_screen
    Pause,   // pause_screen
    Progress, // loading or saving a world, joining a server
    Disconnect, // disconnect_screen
    Hud,     // hud_screen: the world is shown, below any menu
    Other,   // any other screen, on top of ours when drawn after it (dialogs, progress, containers)
};

// A visual tree's root is named "namespace.screen" ("start.start_screen") or just "screen".
constexpr std::string_view bareScreenName(std::string_view root) noexcept {
    auto const dot = root.rfind('.');
    return dot == std::string_view::npos ? root : root.substr(dot + 1);
}

constexpr bool isSavingScreen(std::string_view root) noexcept { return bareScreenName(root) == "world_saving_progress_screen"; }

constexpr ViewKind classifyView(std::string_view root) noexcept {
    auto const name = bareScreenName(root);
    if (name.empty()) return ViewKind::Ignored;
    if (name == "start_screen") return ViewKind::Title;
    if (name == "pause_screen") return ViewKind::Pause;
    if (name == "hud_screen") return ViewKind::Hud;
    if (name == "disconnect_screen") return ViewKind::Disconnect;
    if (name == "world_loading_progress_screen" || name == "world_pre_loading_progress_screen"
        || name == "overworld_loading_progress_screen" || name == "world_saving_progress_screen") {
        return ViewKind::Progress;
    }
    // The crosshair is a screen of its own, drawn in every frame below the pause menu: it must not take its touches.
    if (name == "hud_crosshair_screen" || name.find("cubemap") != std::string_view::npos || name.find("panorama") != std::string_view::npos
        || name == "toast_screen" || name == "debug_screen" || name == "safe_zone_screen" || name == "screen_overlay"
        || name == "gamepad_cursor_screen" || name == "globalpause_screen" || name == "chat_toast"
        || name == "in_game_toast") {
        return ViewKind::Ignored;
    }
    return ViewKind::Other;
}

} // namespace javaui::android
