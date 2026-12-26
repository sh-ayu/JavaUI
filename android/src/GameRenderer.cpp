#include "GameRenderer.hpp"

#include "GameIcons.hpp"
#include "Log.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>

namespace javaui::android {
namespace {

using namespace abi;

bool finite(ui::Rect const& r) noexcept {
    return std::isfinite(r.x0) && std::isfinite(r.y0) && std::isfinite(r.x1) && std::isfinite(r.y1);
}
bool drawable(ui::Rect const& r, ui::Color const& c) noexcept {
    return finite(r) && r.width() > 0.0f && r.height() > 0.0f && std::isfinite(c.a) && c.a > 0.002f;
}
Color rgb(ui::Color const& c) noexcept { return {c.r, c.g, c.b, 1.0f}; }

int alignOf(ui::TextAlign a) noexcept {
    return a == ui::TextAlign::Center ? Center : a == ui::TextAlign::Right ? Right : Left;
}

bool nonAscii(std::string_view s) noexcept {
    return std::any_of(s.begin(), s.end(), [](char c) { return static_cast<unsigned char>(c) >= 0x80; });
}

} // namespace

bool readFrame(void* context, Frame& f) {
    f.context = context;
    f.client  = field<void*>(context, context::kClient);
    if (!f.client) return false;
    f.screen      = vcall<Area>(context, context::GetFullClippingRectangle);
    f.guiScale    = vcall<float>(f.client, client::GetGuiScale);
    float const w = f.screen.x1 - f.screen.x0, h = f.screen.y1 - f.screen.y0;
    bool const    ok = std::isfinite(w) && std::isfinite(h) && w >= 64.0f && h >= 64.0f && w <= 16384.0f && h <= 16384.0f
                 && std::isfinite(f.guiScale) && f.guiScale >= 0.5f && f.guiScale <= 32.0f;
    // Without these values nothing is drawn, so say it once each way.
    static std::atomic_bool logged[2]{};
    if (!logged[ok].exchange(true)) {
        JAVAUI_LOG(ok ? ANDROID_LOG_INFO : ANDROID_LOG_ERROR, "screen %.1f x %.1f, scale %.2f: %s", w, h, f.guiScale,
                   ok ? "ok" : "not usable, Bedrock's screens are kept");
    }
    if (!ok) return false;
    f.scale = computeMenuScale(w, h, f.guiScale);
    return true;
}

GameRenderer::GameRenderer(void* context, void* client, Area screen, MenuScale scale, float offsetY, bool nested)
: mContext(context), mScreen(screen), mFactor(scale.factor), mOffsetY(offsetY), mNested(nested) {
    // Bedrock's own queued text belongs to its alpha and clip.
    if (nested) vcall<void, float, std::optional<float>>(context, context::FlushText, 0.0f, std::nullopt);
    mSavedTextAlpha = vcall<float>(context, context::GetTextAlpha);
    vcall<void>(context, context::SetTextAlpha, 1.0f);
    if (!nested) {
        vcall<void>(context, context::SaveClippingRectangle);
        vcall<void>(context, context::SetFullClippingRectangle);
    }

    // FontHandle is returned through x8; the handles keep the fonts alive while we draw.
    auto load = [&](std::size_t slot, FontHandleStorage& out) {
        out = reinterpret_cast<FontHandleStorage (*)(void*)>(slotAddress(client, slot))(client);
        return field<Font*>(&out, kFontHandleFont);
    };
    mFont        = load(client::GetFontHandle, mFontHandles[0]);
    mUnicodeFont = load(client::GetUnicodeFontHandle, mFontHandles[1]);
    mHasHandles  = true;
    if (!mFont) mFont = field<Font*>(context, context::kDebugFont);
}

GameRenderer::~GameRenderer() {
    flush();
    if (mHasHandles) {
        for (auto& h : mFontHandles) vcall<void>(&h, 0); // complete destructor
    }
    if (!mNested) vcall<void>(mContext, context::RestoreClippingRectangle);
    vcall<void>(mContext, context::SetTextAlpha, mSavedTextAlpha);
}

Area GameRenderer::map(ui::Rect const& r) const noexcept {
    return {
        mScreen.x0 + r.x0 * mFactor,
        mScreen.x0 + r.x1 * mFactor,
        mScreen.y0 + (r.y0 + mOffsetY) * mFactor,
        mScreen.y0 + (r.y1 + mOffsetY) * mFactor,
    };
}

Font* GameRenderer::fontFor(std::string_view text) const noexcept {
    if (mUnicodeFont && (!mFont || nonAscii(text))) return mUnicodeFont;
    return mFont;
}

void GameRenderer::flush() {
    if (!mPendingText) return;
    mPendingText = false;
    vcall<void, float, std::optional<float>>(mContext, context::FlushText, 0.0f, std::nullopt);
    mQueued.clear();
}

void GameRenderer::fillRect(ui::Rect const& r, ui::Color const& c) {
    if (!drawable(r, c)) return;
    flush(); // keep the painter's order between text and shapes
    Area const  a     = map(r);
    Color const color = rgb(c);
    vcall<void, Area const&, Color const&, float>(mContext, context::FillRectangle, a, color, c.a);
}

void GameRenderer::drawBorder(ui::Rect const& r, ui::Color const& c, float thickness) {
    if (!drawable(r, c)) return;
    float const t = std::clamp(std::isfinite(thickness) ? thickness : 1.0f, 0.5f, std::min(r.width(), r.height()) * 0.5f + 0.5f);
    // Sides do not overlap the top and bottom, so translucent borders stay even.
    fillRect({r.x0, r.y0, r.x1, r.y0 + t}, c);
    fillRect({r.x0, r.y1 - t, r.x1, r.y1}, c);
    fillRect({r.x0, r.y0 + t, r.x0 + t, r.y1 - t}, c);
    fillRect({r.x1 - t, r.y0 + t, r.x1, r.y1 - t}, c);
}

void GameRenderer::drawText(
    ui::Rect const& r, std::string_view text, ui::Color const& c, float scale, ui::TextAlign align, bool shadow
) {
    if (text.empty() || !drawable(r, c)) return;
    Font* const font = fontFor(text);
    if (!font) return;
    float const s     = std::isfinite(scale) ? std::clamp(scale, 0.35f, 3.0f) : 1.0f;
    float const lineH = 9.0f * s;
    float const top   = r.y0 + std::max(0.0f, (r.height() - lineH) * 0.5f);
    Area const  area  = map({r.x0, top, r.x1, top + lineH + 2.0f});
    Color const color = rgb(c);
    int const   al    = alignOf(align);

    TextMeasure const measure{s * mFactor, 0.0f, shadow, false, false, al};
    Caret const       caret{0, false};
    std::string_view const kept = mQueued.emplace_back(text);
    vcall<void, Font&, Area const&, std::string_view, Color const&, float, int, TextMeasure const&, Caret const&>(
        mContext, context::DrawTextView, *font, area, kept, color, c.a, al, measure, caret
    );
    mPendingText = true;
}

// Text is transformed by the world matrix that is current when it is flushed, so the pose is applied to the top
// of the camera's matrix stack for one flush.
void GameRenderer::drawTextTransformed(
    float x, float y, float degrees, float scale, ui::Rect const& local, std::string_view text, ui::Color const& c,
    ui::TextAlign align, bool shadow
) {
    if (text.empty() || !std::isfinite(x + y + degrees + scale) || !(scale > 0.01f)) return;
    auto* const screen = field<std::byte*>(mContext, context::kScreen);
    auto* const camera = screen ? field<std::byte*>(screen, matrix::kCamera) : nullptr;
    if (!camera) return;
    auto const  size   = field<std::size_t>(camera, matrix::kSize);
    auto const  start  = field<std::size_t>(camera, matrix::kStart);
    auto* const blocks = field<float**>(camera, matrix::kBlocks);
    // Not a stack we understand: leave the text out rather than draw it straight across the logo.
    if (!blocks || size == 0 || size > 64 || start > 4096) return;
    auto const   last  = start + size - 1;
    float* const block = blocks[last / matrix::kPerBlock];
    if (!block) return;
    float* const top = block + last % matrix::kPerBlock * 16;

    flush();
    float saved[16];
    std::copy_n(top, 16, saved);
    Area const pivot = map({x, y, x, y});
    applyPose(top, pivot.x0, pivot.y0, degrees, scale);
    field<std::uint8_t>(camera, matrix::kDirty) = 1;
    // Laid out at scale 1 around the pivot, so the glyphs do not re-snap while the scale animates.
    drawText({x + local.x0, y + local.y0, x + local.x1, y + local.y1}, text, c, 1.0f, align, shadow);
    flush();
    std::copy_n(saved, 16, top);
    field<std::uint8_t>(camera, matrix::kDirty) = 1;
}

float GameRenderer::measureText(std::string_view text, float scale) {
    if (text.empty()) return 0.0f;
    float const s    = std::isfinite(scale) ? std::clamp(scale, 0.35f, 3.0f) : 1.0f;
    Font* const font = fontFor(text);
    if (!font) return 6.0f * static_cast<float>(text.size()) * s;
    std::string const owned(text);
    // The result is a whole number, so measure at the drawn size and convert back.
    int const width = vcall<int, Font&, std::string const&, float, bool>(
        mContext, context::GetLineLength, *font, owned, s * mFactor, false
    );
    return static_cast<float>(width) / mFactor;
}

void GameRenderer::applyClip() {
    if (mClips.empty()) {
        vcall<void>(mContext, context::SetFullClippingRectangle);
    } else {
        vcall<void, Area const&>(mContext, context::SetClippingRectangle, mClips.back());
    }
}

void GameRenderer::pushClip(ui::Rect const& r) {
    if (mNested) return;
    flush();
    Area a = finite(r) ? map(r) : Area{};
    // Never outside the screen: the scissor is set in unsigned pixels.
    Area const outer = mClips.empty() ? mScreen : mClips.back();
    a.x0             = std::clamp(a.x0, outer.x0, outer.x1);
    a.x1             = std::clamp(a.x1, a.x0, outer.x1);
    a.y0             = std::clamp(a.y0, outer.y0, outer.y1);
    a.y1             = std::clamp(a.y1, a.y0, outer.y1);
    mClips.push_back(a);
    applyClip();
}

void GameRenderer::popClip() {
    if (mClips.empty()) return;
    flush();
    mClips.pop_back();
    applyClip();
}

bool GameRenderer::drawTexture(
    ResourceLocation const& location, ui::Rect const& dest, Vec2 uv, Vec2 uvSize, ui::Color const& tint
) {
    if (!drawable(dest, tint)) return false;
    TexturePtr const texture =
        reinterpret_cast<TexturePtr (*)(void*, ResourceLocation const&, bool)>(slotAddress(mContext, context::GetTexture)
        )(mContext, location, false);
    if (!texture.data) return false;
    flush();
    Area const a = map(dest);
    Vec2 const pos{a.x0, a.y0};
    Vec2 const size{a.x1 - a.x0, a.y1 - a.y0};
    auto const& image = *static_cast<ClientTexture const*>(texture.data.get());
    vcall<void, ClientTexture const&, Vec2 const&, Vec2 const&, Vec2 const&, Vec2 const&, bool>(
        mContext, context::DrawImage, image, pos, size, uv, uvSize, false
    );
    static HashedString const kMaterial("ui_textured_and_glcolor");
    Color const               color = rgb(tint);
    vcall<void, Color const&, float, HashedString const&>(mContext, context::FlushImages, color, tint.a, kMaterial);
    return true;
}

bool GameRenderer::drawVanillaTexture(
    std::string_view path, ui::Rect const& dest, float u0, float v0, float u1, float v1, ui::Color const& tint
) {
    if (path.empty()) return false;
    return drawTexture({std::string(path), FileSystem::UserPackage}, dest, {u0, v0}, {u1 - u0, v1 - v0}, tint);
}

bool GameRenderer::drawRawFileTexture(std::string_view path, ui::Rect const& dest, ui::Color const& tint) {
    if (path.empty()) return false;
    if (auto const part = parsePart(path)) {
        auto const&  p = part->px;
        float const  w = static_cast<float>(p[4]), h = static_cast<float>(p[5]);
        return drawTexture(
            {part->file, FileSystem::Raw}, dest, {static_cast<float>(p[0]) / w, static_cast<float>(p[1]) / h},
            {static_cast<float>(p[2]) / w, static_cast<float>(p[3]) / h}, tint
        );
    }
    return drawTexture({std::string(path), FileSystem::Raw}, dest, {0.0f, 0.0f}, {1.0f, 1.0f}, tint);
}

} // namespace javaui::android
