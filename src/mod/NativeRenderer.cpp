#include "mod/NativeRenderer.h"

#include "mod/LLCompat.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>

#include <mc/client/game/ClientInstance.h>
#include <mc/client/game/IMinecraftGame.h>
#include <mc/client/gui/CaretMeasureData.h>
#include <mc/client/gui/Font.h>
#include <mc/client/gui/FontHandle.h>
#include <mc/client/gui/FontRepository.h>
#include <mc/client/gui/TextAlignment.h>
#include <mc/client/gui/TextMeasureData.h>
#include <mc/client/gui/screens/ScreenContext.h>
#include <mc/client/renderer/screen/MinecraftUIRenderContext.h>
#include <mc/deps/core/file/PathView.h>
#include <mc/deps/core/math/Color.h>
#include <mc/deps/core/resource/ResourceFileSystem.h>
#include <mc/deps/core/resource/ResourceLocation.h>
#include <mc/deps/core/string/HashedString.h>
#include <mc/deps/input/RectangleArea.h>
#include <mc/deps/minecraft_renderer/renderer/BedrockTextureData.h>
#include <mc/deps/minecraft_renderer/renderer/IsMissingTexture.h>
#include <mc/deps/minecraft_renderer/renderer/TextureLoadState.h>
#include <mc/deps/minecraft_renderer/renderer/TexturePtr.h>
#include <mc/deps/renderer/Camera.h>
#include <mc/deps/renderer/MatrixStack.h>

using llcompat::raw;

namespace javaui::mod {
namespace {

RectangleArea toArea(ui::Rect const& r, float ox, float oy, float guiScale) noexcept {
    RectangleArea a;
    a._x0 = r.x0 * guiScale + ox;
    a._y0 = r.y0 * guiScale + oy;
    a._x1 = r.x1 * guiScale + ox;
    a._y1 = r.y1 * guiScale + oy;
    return a;
}

mce::Color toMceColor(ui::Color const& c) noexcept {
    return mce::Color(c.r, c.g, c.b, 1.0f);
}

::ui::TextAlignment toMcAlign(ui::TextAlign align) noexcept {
    switch (align) {
    case ui::TextAlign::Center: return ::ui::TextAlignment::Center;
    case ui::TextAlign::Right: return ::ui::TextAlignment::Right;
    case ui::TextAlign::Left:
    default: return ::ui::TextAlignment::Left;
    }
}

bool hasNonAscii(std::string_view sv) noexcept {
    for (unsigned char c : sv) {
        if (c >= 0x80) return true;
    }
    return false;
}

float estimateWidthFallback(std::string_view text, float scale) noexcept {
    float w = 0.0f;
    for (size_t i = 0; i < text.size();) {
        unsigned char c = static_cast<unsigned char>(text[i]);
        if (c < 0x80) {
            w += 5.4f;
            i += 1;
        } else if ((c & 0xE0) == 0xC0) {
            w += 6.5f;
            i += 2;
        } else if ((c & 0xF0) == 0xE0) {
            w += 9.5f;
            i += 3;
        } else if ((c & 0xF8) == 0xF0) {
            w += 9.5f;
            i += 4;
        } else {
            w += 5.4f;
            i += 1;
        }
    }
    return w * scale;
}

bool isTextureReady(mce::TexturePtr const& tex) noexcept {
    auto const& data = tex.mClientTexture.get();
    if (!data || data->mIsMissingTexture == IsMissingTexture::Yes) return false;
    auto state = static_cast<unsigned char>(static_cast<TextureLoadState>(data->mTextureLoadState));
    return (state & static_cast<unsigned char>(TextureLoadState::LoadedBit)) != 0;
}

} // namespace

NativeRenderer::NativeRenderer(
    MinecraftUIRenderContext& ctx,
    ClientInstance*           client,
    float                     originX,
    float                     originY,
    float                     guiScale
) noexcept
: mCtx(ctx), mOriginX(originX), mOriginY(originY), mScale(guiScale) {
    try {
        mSavedTextAlpha    = ctx.getTextAlpha();
        mHasSavedTextAlpha = true;
        ctx.setTextAlpha(1.0f);
    } catch (...) {
    }
    try {
        // Prefer classic crisp Minecraft bitmap font (matches Java Edition Mojangles typography)
        mPrimaryFont = raw(ctx.mDebugTextFontHandle).mDefaultFont.get();
        if (client) {
            try {
                auto repo = client->getMinecraftGame().getFontRepository().get();
                if (repo) {
                    if (auto* uf = raw(repo->mUIFontHandle).mDefaultFont.get()) {
                        mPrimaryFont = uf;
                    }
                    if (auto* uni = raw(repo->mUnicodeFontHandle).mDefaultFont.get()) {
                        mUnicodeFont = uni;
                    }
                }
            } catch (...) {
            }
            if (!mPrimaryFont) {
                if (auto fh = client->getFontHandle(); fh.mDefaultFont.get()) {
                    mPrimaryFont = fh.mDefaultFont.get();
                }
            }
            if (!mUnicodeFont) {
                if (auto ufh = client->getUnicodeFontHandle(); ufh.mDefaultFont.get()) {
                    mUnicodeFont = ufh.mDefaultFont.get();
                }
            }
        }
    } catch (...) {
    }
}

NativeRenderer::~NativeRenderer() {
    while (!mClipStack.empty()) {
        popClip();
    }
    flush();
    if (mHasSavedTextAlpha) {
        try {
            mCtx.setTextAlpha(mSavedTextAlpha);
        } catch (...) {
        }
    }
}

Font* NativeRenderer::selectFontFor(std::string_view text) const noexcept {
    if (hasNonAscii(text) && mUnicodeFont) {
        return mUnicodeFont;
    }
    return mPrimaryFont ? mPrimaryFont : mUnicodeFont;
}

void NativeRenderer::flush() noexcept {
    if (!mHasPendingText) return;
    mHasPendingText = false;
    try {
        mCtx.flushText(0.016f, std::nullopt);
    } catch (...) {
    }
}

void NativeRenderer::fillRect(ui::Rect const& r, ui::Color const& c) {
    if (!(c.a > 0.002f) || !std::isfinite(c.a)
        || !std::isfinite(r.x0) || !std::isfinite(r.y0) || !std::isfinite(r.x1) || !std::isfinite(r.y1)
        || !(r.width() > 0.0f) || !(r.height() > 0.0f)) {
        return;
    }
    try {
        flush();
        mCtx.fillRectangle(toArea(r, mOriginX, mOriginY, mScale), toMceColor(c), c.a);
    } catch (...) {
    }
}

void NativeRenderer::drawBorder(ui::Rect const& r, ui::Color const& c, float thickness) {
    if (!(c.a > 0.002f) || !std::isfinite(c.a)
        || !std::isfinite(r.x0) || !std::isfinite(r.y0) || !std::isfinite(r.x1) || !std::isfinite(r.y1)
        || !(r.width() > 0.0f) || !(r.height() > 0.0f)) {
        return;
    }
    try {
        flush();
        float const safeThick = std::isfinite(thickness) ? thickness : 1.0f;
        int         thick     = std::max(1, static_cast<int>(std::lround(safeThick * mScale)));
        mCtx.drawRectangle(toArea(r, mOriginX, mOriginY, mScale), toMceColor(c), c.a, thick);
    } catch (...) {
    }
}

void NativeRenderer::drawText(
    ui::Rect const&  r,
    std::string_view text,
    ui::Color const& c,
    float            scale,
    ui::TextAlign    align,
    bool             shadow
) {
    if (text.empty() || !(c.a > 0.002f) || !std::isfinite(c.a)
        || !std::isfinite(r.x0) || !std::isfinite(r.y0) || !std::isfinite(r.x1) || !std::isfinite(r.y1)
        || !(r.width() > 0.0f) || !(r.height() > 0.0f)) {
        return;
    }
    try {
        float const s      = std::isfinite(scale) ? std::clamp(scale, 0.35f, 3.0f) : 1.0f;
        float const lineH  = 9.0f * s;
        float const yStart = r.y0 + std::max(0.0f, (r.height() - lineH) * 0.5f);
        ui::Rect    vert{r.x0, yStart, r.x1, yStart + lineH + 2.0f};

        auto             mcAlign = toMcAlign(align);
        TextMeasureData  measure{s * mScale, 0.0f, shadow, false, false, mcAlign};
        CaretMeasureData caret{0, false};

        // Always pass owned std::string&& because drawText queues TextItems until flushText().
        std::string owned(text);
        Font*       font = selectFontFor(owned);
        if (font) {
            mCtx.drawText(*font, toArea(vert, mOriginX, mOriginY, mScale), std::move(owned), toMceColor(c), c.a, mcAlign, measure, caret);
        } else {
            mCtx.drawDebugText(toArea(vert, mOriginX, mOriginY, mScale), std::move(owned), toMceColor(c), c.a, mcAlign, measure, caret);
        }
        mHasPendingText = true;
    } catch (...) {
    }
}

void NativeRenderer::drawTextTransformed(
    float            pivotX,
    float            pivotY,
    float            degrees,
    float            scale,
    ui::Rect const&  local,
    std::string_view text,
    ui::Color const& c,
    ui::TextAlign    align,
    bool             shadow
) {
    if (text.empty() || !(c.a > 0.002f) || !std::isfinite(c.a) || !std::isfinite(pivotX) || !std::isfinite(pivotY)
        || !std::isfinite(degrees) || !std::isfinite(scale) || !(scale > 0.01f)) {
        return;
    }
    auto fallback = [&]() {
        drawText(
            ui::Rect(pivotX + local.x0 * scale, pivotY + local.y0 * scale, pivotX + local.x1 * scale, pivotY + local.y1 * scale),
            text,
            c,
            scale,
            align,
            shadow
        );
    };
    try {
        // Queued text uses the world matrix that is current when flushText() runs, so flush what is
        // already queued, push the pose (the same stack Bedrock's SplashTextRenderer uses) and flush this
        // text inside that scope. The ref's destructor pops it.
        flush();
        ScreenContext& screen = mCtx.mScreenContext;
        mce::Camera&   camera = screen.camera;
        MatrixStack&   stack  = raw(camera.worldMatrixStack);
        if (raw(stack.stack).empty()) {
            fallback();
            return;
        }

        // The text is laid out at scale 1 at its real on-screen rect (pivot + local), and the pose maps it
        // with T(p) * R * S * T(-p). Keeping the rect on screen avoids clip culling; keeping the layout at
        // scale 1 avoids per-frame glyph re-snapping (visible as jitter when the font scale animates).
        float const rad = degrees * 0.017453292519943295f;
        float const a   = std::cos(rad) * scale;
        float const b   = std::sin(rad) * scale;
        float const px  = pivotX * mScale + mOriginX;
        float const py  = pivotY * mScale + mOriginY;
        glm::mat4x4 xf(1.0f);
        xf[0][0] = a;
        xf[0][1] = b;
        xf[1][0] = -b;
        xf[1][1] = a;
        xf[3][0] = px - (a * px - b * py);
        xf[3][1] = py - (b * px + a * py);

        auto  ref    = stack.push(false);
        auto& top    = stack.getTop();
        raw(top._m) = raw(top._m) * xf;

        float const lineH  = 9.0f;
        float const yStart = local.y0 + std::max(0.0f, (local.height() - lineH) * 0.5f);
        ui::Rect    vert{local.x0 + pivotX, yStart + pivotY, local.x1 + pivotX, yStart + pivotY + lineH + 2.0f};

        auto             mcAlign = toMcAlign(align);
        TextMeasureData  measure{mScale, 0.0f, shadow, false, false, mcAlign};
        CaretMeasureData caret{0, false};
        std::string      owned(text);
        Font*            font = selectFontFor(owned);
        if (font) {
            mCtx.drawText(*font, toArea(vert, mOriginX, mOriginY, mScale), std::move(owned), toMceColor(c), c.a, mcAlign, measure, caret);
        } else {
            mCtx.drawDebugText(toArea(vert, mOriginX, mOriginY, mScale), std::move(owned), toMceColor(c), c.a, mcAlign, measure, caret);
        }
        mCtx.flushText(0.016f, std::nullopt);
    } catch (...) {
    }
}

float NativeRenderer::measureText(std::string_view text, float scale) {
    if (text.empty()) return 0.0f;
    float const s = std::isfinite(scale) ? std::clamp(scale, 0.35f, 3.0f) : 1.0f;
    try {
        Font* font = selectFontFor(text);
        if (font) {
            int px = mCtx.getLineLength(*font, std::string(text), s, false);
            if (px > 0) return static_cast<float>(px);
        }
    } catch (...) {
    }
    return estimateWidthFallback(text, s);
}

void NativeRenderer::pushClip(ui::Rect const& r) {
    try {
        flush();
        ui::Rect clipped = (std::isfinite(r.x0) && std::isfinite(r.y0) && std::isfinite(r.x1) && std::isfinite(r.y1))
                             ? r
                             : ui::Rect{0.0f, 0.0f, 0.0f, 0.0f};
        if (!mClipStack.empty()) {
            auto const& p = mClipStack.back();
            clipped.x0    = std::max(clipped.x0, p.x0);
            clipped.y0    = std::max(clipped.y0, p.y0);
            clipped.x1    = std::min(clipped.x1, p.x1);
            clipped.y1    = std::min(clipped.y1, p.y1);
        }
        clipped.x1 = std::max(clipped.x0, clipped.x1);
        clipped.y1 = std::max(clipped.y0, clipped.y1);
        mClipStack.push_back(clipped);
        mCtx.setClippingRectangle(toArea(clipped, mOriginX, mOriginY, mScale));
    } catch (...) {
    }
}

void NativeRenderer::popClip() {
    if (mClipStack.empty()) return;
    try {
        flush();
        mClipStack.pop_back();
        if (mClipStack.empty()) {
            mCtx.setFullClippingRectangle();
        } else {
            mCtx.setClippingRectangle(toArea(mClipStack.back(), mOriginX, mOriginY, mScale));
        }
    } catch (...) {
    }
}

bool NativeRenderer::drawVanillaTexture(
    std::string_view resourcePath,
    ui::Rect const&  dest,
    float            u0,
    float            v0,
    float            u1,
    float            v1,
    ui::Color const& tint
) {
    if (resourcePath.empty() || dest.width() <= 0.0f || dest.height() <= 0.0f) return false;
    try {
        std::string      pathStr(resourcePath);
        ResourceLocation loc(Core::PathView{pathStr});
        mce::TexturePtr  tex = mCtx.getTexture(loc, false);
        if (!isTextureReady(tex)) return false;

        flush();
        glm::vec2 pos(dest.x0 * mScale + mOriginX, dest.y0 * mScale + mOriginY);
        glm::vec2 size(dest.width() * mScale, dest.height() * mScale);
        glm::vec2 uv(u0, v0);
        glm::vec2 uvSize(u1 - u0, v1 - v0);
        auto const& texData = tex.mClientTexture.get();
        if (!texData) return false;
        mCtx.drawImage(raw(texData->mClientTexture), pos, size, uv, uvSize, false);
        static HashedString const kUiMat("ui_textured_and_glcolor");
        mCtx.flushImages(toMceColor(tint), tint.a, kUiMat);
        return true;
    } catch (...) {
        return false;
    }
}

bool NativeRenderer::drawVanillaTextureTiled(
    std::string_view resourcePath,
    ui::Rect const&  area,
    float            tile,
    ui::Color const& tint
) {
    if (resourcePath.empty() || !(tile >= 1.0f) || area.width() <= 0.0f || area.height() <= 0.0f) return false;
    try {
        std::string      pathStr(resourcePath);
        ResourceLocation loc(Core::PathView{pathStr});
        mce::TexturePtr  tex = mCtx.getTexture(loc, false);
        if (!isTextureReady(tex)) return false;
        auto const& texData = tex.mClientTexture.get();
        if (!texData) return false;

        flush();
        for (float y = area.y0; y < area.y1; y += tile) {
            float const h = std::min(tile, area.y1 - y);
            for (float x = area.x0; x < area.x1; x += tile) {
                float const w = std::min(tile, area.x1 - x);
                glm::vec2 pos(x * mScale + mOriginX, y * mScale + mOriginY);
                glm::vec2 size(w * mScale, h * mScale);
                glm::vec2 uv(0.0f, 0.0f);
                glm::vec2 uvSize(w / tile, h / tile);
                mCtx.drawImage(raw(texData->mClientTexture), pos, size, uv, uvSize, false);
            }
        }
        static HashedString const kUiMat("ui_textured_and_glcolor");
        mCtx.flushImages(toMceColor(tint), tint.a, kUiMat);
        return true;
    } catch (...) {
        return false;
    }
}
bool NativeRenderer::drawRawFileTexture(
    std::string_view filePath,
    ui::Rect const&  dest,
    ui::Color const& tint
) {
    if (filePath.empty() || dest.width() <= 0.0f || dest.height() <= 0.0f) return false;
    try {
        std::string      pathStr(filePath);
        ResourceLocation loc(Core::PathView{pathStr}, ResourceFileSystem::Raw);
        mce::TexturePtr  tex = mCtx.getTexture(loc, false);
        if (!isTextureReady(tex)) return false;

        flush();
        glm::vec2 pos(dest.x0 * mScale + mOriginX, dest.y0 * mScale + mOriginY);
        glm::vec2 size(dest.width() * mScale, dest.height() * mScale);
        glm::vec2 uv(0.0f, 0.0f);
        glm::vec2 uvSize(1.0f, 1.0f);
        auto const& texData = tex.mClientTexture.get();
        if (!texData) return false;
        mCtx.drawImage(raw(texData->mClientTexture), pos, size, uv, uvSize, false);
        static HashedString const kUiMat("ui_textured_and_glcolor");
        mCtx.flushImages(toMceColor(tint), tint.a, kUiMat);
        return true;
    } catch (...) {
        return false;
    }
}

} // namespace javaui::mod