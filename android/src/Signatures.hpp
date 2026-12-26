// Signature scanning for libminecraftpe.so (Minecraft Bedrock 1.26.71.1, arm64-v8a).
// The scanner and most byte patterns are adapted from BedrockTools (MIT, Copyright (c) 2026
// RadiantByte, https://github.com/QYCottage/BedrockTools) through Neat for Android.
// RouterPushRoute, HudScreenControllerTick, HudSidebarUpdate, DisconnectScreenControllerCtor and ClientInstanceConnectToServer were made for JavaUI. See THIRD_PARTY_NOTICES.md.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace javaui::android {

enum class SignatureId : std::uint16_t {
    ScreenViewRender,            // ScreenView::render(UIRenderContext&) - hooked
    ClientInstanceVtableAddress, // adrp + add of ClientInstance's vtable
    ClientInstanceUpdate,        // the rest only verify vtable layouts
    ClientInstanceGetLocalPlayer,
    ClientInstanceGetMinecraftGame,
    ClientInstanceGetGuiScale,
    RouterPushRoute, // OreUI::Router::_pushRoute(std::string const&, RouterPushMode) - called and hooked
    MinecraftUIRenderContextFillRectangle,
    MinecraftUIRenderContextGetFullClippingRectangle,
    MinecraftUIRenderContextFinish,
    MinecraftUIRenderContextGetTexture,
    LevelGetRuntimeActorList,      // checks Level's vtable
    HudScreenControllerTick,       // slot 3 of HudScreenController's vtable: identifies the controller
    HudSidebarUpdate,              // calls getI18n()
    DisconnectScreenControllerCtor, // sets the controller's vtable
    HoverTextRendererRender,       // render(MinecraftUIRenderContext&, client, owner, pass) - hooked
    HudMobEffectsRendererRender,   // same signature - hooked
    ClientInstanceConnectToServer, // connectToThirdPartyServer(std::string const&, int)
    Count
};

inline constexpr std::size_t SignatureCount = static_cast<std::size_t>(SignatureId::Count);

// Scans for every signature; true when all of them resolved to exactly one address.
bool resolveAll(std::string_view libraryName = "libminecraftpe.so");
// 0 when the signature was not found or matched more than once.
std::uintptr_t   resolve(SignatureId id) noexcept;
std::string_view signatureName(SignatureId id) noexcept;
// Without these the mod cannot run; without the others only the feature that needs them is left out.
bool signatureRequired(SignatureId id) noexcept;

} // namespace javaui::android
