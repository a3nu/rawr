#pragma once
#include "encoding/CompositionFactor.h"
#include <algorithm>
#include <cstdint>

namespace rawrcam::encoding {
// Coordinates are relative to the available image, in sensor orientation.
struct FramingPixelRect { uint32_t left, top, width, height; };
struct NormalizedFramingRect { double left, top, right, bottom; };

// Retain upstream aspect-only rounding exactly (even cropped origin/extent).
inline FramingPixelRect aspectPixelRect(uint32_t width, uint32_t height,
                                       uint32_t num, uint32_t den) noexcept {
    FramingPixelRect c{0, 0, width, height};
    if (!num || !den || width < 2 || height < 2) return c;
    const uint64_t w = width, h = height;
    if (w * den > h * num) {
        const auto nw = uint32_t(h * num / den) & ~1u;
        if (nw >= 2) c = {((width - nw) / 2u) & ~1u, 0, nw, height};
    } else if (w * den < h * num) {
        const auto nh = uint32_t(w * den / num) & ~1u;
        if (nh >= 2) c = {0, ((height - nh) / 2u) & ~1u, width, nh};
    }
    return c;
}

// Retain existing RAWR Frame composition-only pixel rounding exactly.
inline FramingPixelRect compositionPixelRect(uint32_t width, uint32_t height,
                                            int factor100) noexcept {
    if (!width || !height || !isCompositionFactor(factor100)) return {0, 0, width, height};
    const auto extent = [factor100](uint32_t n) {
        return std::max(1u, uint32_t((uint64_t(n) * 100u + factor100 / 2u) / factor100));
    };
    const auto w = extent(width), h = extent(height);
    return {(width - w) / 2, (height - h) / 2, w, h};
}

inline FramingPixelRect framingPixelRect(uint32_t width, uint32_t height,
                                        uint32_t num, uint32_t den, int factor100) noexcept {
    const auto a = aspectPixelRect(width, height, num, den);
    auto c = compositionPixelRect(a.width, a.height, factor100);
    c.left += a.left;
    c.top += a.top;
    return c;
}

// Continuous geometry for metadata and overlays; JPEG quantizes to pixels.
// Contract mirrored in model/FramingGeometry.kt. No image transformation here.
inline NormalizedFramingRect normalizedFramingRect(uint32_t width, uint32_t height,
                                                  uint32_t num, uint32_t den, int factor100) noexcept {
    if (!width || !height) return {0, 0, 1, 1};
    const double native = double(width) / height;
    const double aspect = num && den ? double(num) / den : native;
    const double factor = compositionFactorOrNative(factor100) / 100.0;
    const double w = std::min(1.0, aspect / native) / factor;
    const double h = std::min(1.0, native / aspect) / factor;
    return {(1.0 - w) / 2.0, (1.0 - h) / 2.0, (1.0 + w) / 2.0, (1.0 + h) / 2.0};
}
} // namespace rawrcam::encoding
