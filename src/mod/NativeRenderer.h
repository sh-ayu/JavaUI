#pragma once

#include "ui/IRenderer.h"

#include <vector>

class ClientInstance;
class Font;
class MinecraftUIRenderContext;

namespace javaui::mod {

class NativeRenderer final : public ui::IRenderer {
public:
    NativeRenderer(
        MinecraftUIRenderContext& ctx,
        ClientInstance*           client,
        float                     originX = 0.0f,
        float                     originY = 0.0f,
        float                     guiScale = 1.0f
    ) noexcept;
    ~NativeRenderer() override;

    void  fillRect(ui::Rect const& r, ui::Color const& c) override;
    void  drawBorder(ui::Rect const& r, ui::Color const& c, float thickness = 1.0f) override;
    void  drawText(
         ui::Rect const&  r,
         std::string_view text,
         ui::Color const& c,
         float            scale  = 1.0f,
         ui::TextAlign    align  = ui::TextAlign::Left,
         bool             shadow = true
     ) override;
    float measureText(std::string_view text, float scale = 1.0f) override;
    void  drawTextTransformed(
         float            pivotX,
         float            pivotY,
         float            degrees,
         float            scale,
         ui::Rect const&  local,
         std::string_view text,
         ui::Color const& c,
         ui::TextAlign    align  = ui::TextAlign::Left,
         bool             shadow = true
     ) override;
    void  pushClip(ui::Rect const& r) override;
    void  popClip() override;

    bool drawVanillaTexture(
        std::string_view resourcePath,
        ui::Rect const&  dest,
        float            u0   = 0.0f,
        float            v0   = 0.0f,
        float            u1   = 1.0f,
        float            v1   = 1.0f,
        ui::Color const& tint = ui::Color(1, 1, 1, 1)
    ) override;

    bool drawVanillaTextureTiled(
        std::string_view resourcePath,
        ui::Rect const&  area,
        float            tile,
        ui::Color const& tint = ui::Color(1, 1, 1, 1)
    ) override;
    bool drawRawFileTexture(
        std::string_view filePath,
        ui::Rect const&  dest,
        ui::Color const& tint = ui::Color(1, 1, 1, 1)
    ) override;

    void flush() noexcept;

private:
    Font* selectFontFor(std::string_view text) const noexcept;

    MinecraftUIRenderContext& mCtx;
    Font*                     mPrimaryFont{nullptr};
    Font*                     mUnicodeFont{nullptr};
    float                     mOriginX{0.0f};
    float                     mOriginY{0.0f};
    float                     mScale;
    float                     mSavedTextAlpha{1.0f};
    bool                      mHasSavedTextAlpha{false};
    bool                      mHasPendingText{false};
    std::vector<ui::Rect>     mClipStack;
};

} // namespace javaui::mod
