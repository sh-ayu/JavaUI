#pragma once

#include <algorithm>
#include <cstdint>
#include <string_view>

namespace javaui::ui {

struct Color {
    float r = 1.0f;
    float g = 1.0f;
    float b = 1.0f;
    float a = 1.0f;

    constexpr Color() noexcept = default;
    constexpr Color(float r_, float g_, float b_, float a_ = 1.0f) noexcept : r(r_), g(g_), b(b_), a(a_) {}

    static constexpr Color fromHex(uint32_t rgb, float alpha = 1.0f) noexcept {
        return Color(
            static_cast<float>((rgb >> 16) & 0xFF) / 255.0f,
            static_cast<float>((rgb >> 8) & 0xFF) / 255.0f,
            static_cast<float>(rgb & 0xFF) / 255.0f,
            alpha
        );
    }

    constexpr Color withAlpha(float alpha) const noexcept { return Color(r, g, b, alpha); }

    constexpr Color darkened(float factor) const noexcept {
        return Color(r * factor, g * factor, b * factor, a);
    }
};

struct Rect {
    float x0 = 0.0f;
    float y0 = 0.0f;
    float x1 = 0.0f;
    float y1 = 0.0f;

    constexpr Rect() noexcept = default;
    constexpr Rect(float x0_, float y0_, float x1_, float y1_) noexcept : x0(x0_), y0(y0_), x1(x1_), y1(y1_) {}

    static constexpr Rect xywh(float x, float y, float w, float h) noexcept {
        return Rect(x, y, x + w, y + h);
    }

    constexpr float width() const noexcept { return x1 - x0; }
    constexpr float height() const noexcept { return y1 - y0; }
    constexpr float centerX() const noexcept { return (x0 + x1) * 0.5f; }
    constexpr float centerY() const noexcept { return (y0 + y1) * 0.5f; }

    constexpr bool contains(float px, float py) const noexcept {
        return px >= x0 && px < x1 && py >= y0 && py < y1;
    }

    constexpr Rect inset(float dx, float dy) const noexcept {
        return Rect(x0 + dx, y0 + dy, x1 - dx, y1 - dy);
    }

    constexpr Rect inset(float d) const noexcept { return inset(d, d); }
};

enum class TextAlign {
    Left,
    Center,
    Right,
};

// Pure rendering abstraction (implemented by NativeRenderer on MinecraftUIRenderContext
// and by MockRenderer in standalone unit tests).
class IRenderer {
public:
    virtual ~IRenderer() = default;

    virtual void fillRect(Rect const& r, Color const& c) = 0;
    virtual void drawBorder(Rect const& r, Color const& c, float thickness = 1.0f) = 0;
    virtual void drawText(
        Rect const&      r,
        std::string_view text,
        Color const&     c,
        float            scale  = 1.0f,
        TextAlign        align  = TextAlign::Left,
        bool             shadow = true
    ) = 0;
    virtual float measureText(std::string_view text, float scale = 1.0f) = 0;
    virtual void  pushClip(Rect const& r) = 0;
    virtual void  popClip() = 0;

    // Optional vanilla texture sprite draw (returns false if unavailable so caller can fallback cleanly).
    virtual bool drawVanillaTexture(
        std::string_view /*resourcePath*/,
        Rect const& /*dest*/,
        float /*u0*/     = 0.0f,
        float /*v0*/     = 0.0f,
        float /*u1*/     = 1.0f,
        float /*v1*/     = 1.0f,
        Color const& /*tint*/ = Color(1, 1, 1, 1)
    ) {
        return false;
    }

    // Optional raw file image draw (e.g. world_icon.jpeg via ResourceFileSystem::Raw).
    virtual bool drawRawFileTexture(
        std::string_view /*filePath*/,
        Rect const& /*dest*/,
        Color const& /*tint*/ = Color(1, 1, 1, 1)
    ) {
        return false;
    }

    // Optional: tiles a built-in texture over `area` in tile x tile cells (one batch), clipping the last row/column.
    virtual bool drawVanillaTextureTiled(
        std::string_view /*resourcePath*/,
        Rect const& /*area*/,
        float /*tile*/,
        Color const& /*tint*/ = Color(1, 1, 1, 1)
    ) {
        return false;
    }
    // Java-style pose transform for one text run: translate(pivot), rotate(`degrees`, screen space, y down,
    // negative = counter-clockwise), scale(`scale`), then the text laid out at scale 1 in `local` (rect relative
    // to the pivot, unscaled). Layout stays constant while the transform animates, like Java's PoseStack.
    // Default: unrotated fallback with the same scaled placement.
    virtual void drawTextTransformed(
        float            pivotX,
        float            pivotY,
        float            /*degrees*/,
        float            scale,
        Rect const&      local,
        std::string_view text,
        Color const&     c,
        TextAlign        align  = TextAlign::Left,
        bool             shadow = true
    ) {
        drawText(
            Rect(pivotX + local.x0 * scale, pivotY + local.y0 * scale, pivotX + local.x1 * scale, pivotY + local.y1 * scale),
            text,
            c,
            scale,
            align,
            shadow
        );
    }

    // Optional player head texture draw by UUID/name key (returns false if not cached yet).
    virtual bool drawPlayerHead(std::string_view /*playerKey*/, Rect const& /*dest*/, float /*alpha*/ = 1.0f) {
        return false;
    }

    // Helper: vertical gradient fill approximated with discrete horizontal strips.
    void fillVerticalGradient(Rect const& r, Color const& top, Color const& bottom, int steps = 8) {
        if (r.width() <= 0.0f || r.height() <= 0.0f) return;
        int const n = std::clamp(steps, 2, 32);
        float const stepH = r.height() / static_cast<float>(n);
        for (int i = 0; i < n; ++i) {
            float const t = (static_cast<float>(i) + 0.5f) / static_cast<float>(n);
            Color const c(
                top.r + (bottom.r - top.r) * t,
                top.g + (bottom.g - top.g) * t,
                top.b + (bottom.b - top.b) * t,
                top.a + (bottom.a - top.a) * t
            );
            float const yA = r.y0 + stepH * static_cast<float>(i);
            float const yB = (i + 1 == n) ? r.y1 : (r.y0 + stepH * static_cast<float>(i + 1));
            fillRect(Rect(r.x0, yA, r.x1, yB), c);
        }
    }
};

} // namespace javaui::ui
