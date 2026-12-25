// Signature scanning for libminecraftpe.so (Minecraft Bedrock 1.26.71.1, arm64-v8a).
// The scanner and most byte patterns are adapted from BedrockTools (MIT, Copyright (c) 2026
// RadiantByte, https://github.com/QYCottage/BedrockTools) through Neat for Android.
// RouterPushRoute was made for JavaUI. See THIRD_PARTY_NOTICES.md.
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
    RouterPushRoute, // OreUI::Router::_pushRoute(std::string const&, RouterPushMode)
    MinecraftUIRenderContextFillRectangle,
    MinecraftUIRenderContextGetFullClippingRectangle,
    MinecraftUIRenderContextFinish,
    MinecraftUIRenderContextGetTexture,
    Count
};

inline constexpr std::size_t SignatureCount = static_cast<std::size_t>(SignatureId::Count);

// True when every signature resolved to exactly one address.
bool resolveAll(std::string_view libraryName = "libminecraftpe.so");
// 0 when the signature was not found or matched more than once.
std::uintptr_t   resolve(SignatureId id) noexcept;
std::string_view signatureName(SignatureId id) noexcept;

} // namespace javaui::android
