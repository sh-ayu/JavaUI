#pragma once

#include "GameAbi.hpp"
#include "TouchInput.hpp"
#include "ui/IRenderer.h"

#include <deque>
#include <string>
#include <vector>

namespace javaui::android {

// One pass over a screen: where and how large to draw.
struct Frame {
    void*     context;
    void*     client;
    abi::Area screen;
    float     guiScale;
    MenuScale scale;
};
bool readFrame(void* context, Frame& out);

// IRenderer on Bedrock's MinecraftUIRenderContext, called through the context's own vtable.
// Coordinates are menu units (see MenuScale); `offsetY` moves the whole menu (above the soft keyboard).
class GameRenderer final : public ui::IRenderer {
public:
    // `nested`: drawing in the middle of one of Bedrock's own screens (a tooltip). The context can save only one
    // clip area, which that screen may be using, so the clip is left alone; pushClip must not be used then.
    GameRenderer(void* context, void* client, abi::Area screen, MenuScale scale, float offsetY, bool nested = false);
    ~GameRenderer() override;
    GameRenderer(GameRenderer const&)            = delete;
    GameRenderer& operator=(GameRenderer const&) = delete;

    void  fillRect(ui::Rect const& r, ui::Color const& c) override;
    void  drawBorder(ui::Rect const& r, ui::Color const& c, float thickness) override;
    void  drawText(ui::Rect const& r, std::string_view text, ui::Color const& c, float scale, ui::TextAlign align, bool shadow)
        override;
    float measureText(std::string_view text, float scale) override;
    void drawTextTransformed(
        float x, float y, float degrees, float scale, ui::Rect const& local, std::string_view text, ui::Color const& c,
        ui::TextAlign align, bool shadow
    ) override;
    void  pushClip(ui::Rect const& r) override;
    void  popClip() override;
    bool  drawVanillaTexture(
         std::string_view path, ui::Rect const& dest, float u0, float v0, float u1, float v1, ui::Color const& tint
     ) override;
    bool drawRawFileTexture(std::string_view path, ui::Rect const& dest, ui::Color const& tint) override;

    bool hasFont() const noexcept { return mFont || mUnicodeFont; }
    void flush();

private:
    abi::Area  map(ui::Rect const& r) const noexcept;
    abi::Font* fontFor(std::string_view text) const noexcept;
    void       applyClip();
    bool drawTexture(abi::ResourceLocation const& location, ui::Rect const& dest, abi::Vec2 uv, abi::Vec2 uvSize, ui::Color const& tint);

    void*                   mContext;
    abi::Area               mScreen;
    float                   mFactor;
    float                   mOffsetY;
    float                   mSavedTextAlpha;
    bool                    mNested;
    abi::FontHandleStorage  mFontHandles[2]{};
    bool                    mHasHandles    = false;
    abi::Font*              mFont          = nullptr;
    abi::Font*              mUnicodeFont   = nullptr;
    bool                    mPendingText   = false;
    std::deque<std::string> mQueued; // the context keeps string_views until flushText
    std::vector<abi::Area>  mClips;
};

} // namespace javaui::android
