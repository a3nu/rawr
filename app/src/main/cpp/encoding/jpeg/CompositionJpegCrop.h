#pragma once
#include "encoding/FramingGeometry.h"
#include "encoding/jpeg/JpegAspectCrop.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace rawrcam::encoding::jpeg {
struct CompositionJpegRect {
    uint32_t left, top, width, height;
};

inline CompositionJpegRect compositionJpegRect(uint32_t width, uint32_t height, int factor100) noexcept {
    const auto c = compositionPixelRect(width, height, factor100);
    return {c.left, c.top, c.width, c.height};
}

// Resolve aspect first, then composition inside that rectangle. Return the
// combined window in original source coordinates; never allocate pixel copies.
inline CompositionJpegRect framingJpegRect(uint32_t width, uint32_t height,
                                            uint32_t aspectNum, uint32_t aspectDen,
                                            int factor100) noexcept {
    const auto c = framingPixelRect(width, height, aspectNum, aspectDen, factor100);
    return {c.left, c.top, c.width, c.height};
}

// Match the actual rounded base rectangle, not independently rounded zooms.
inline CompositionJpegRect compositionMapRect(CompositionJpegRect base, uint32_t width, uint32_t height,
                                               uint32_t mapWidth, uint32_t mapHeight) noexcept {
    if (!width || !height || !mapWidth || !mapHeight) return {0, 0, mapWidth, mapHeight};
    const auto edge = [](uint32_t value, uint32_t full, uint32_t map) {
        return uint32_t((uint64_t(value) * map + full / 2u) / full);
    };
    const auto l = std::min(mapWidth - 1, edge(base.left, width, mapWidth));
    const auto t = std::min(mapHeight - 1, edge(base.top, height, mapHeight));
    const auto r = std::clamp(edge(base.left + base.width, width, mapWidth), l + 1, mapWidth);
    const auto b = std::clamp(edge(base.top + base.height, height, mapHeight), t + 1, mapHeight);
    return {l, t, r - l, b - t};
}
inline const unsigned char* compositionPixels(const unsigned char* pixels, uint32_t sourceWidth,
                                               CompositionJpegRect rect) noexcept {
    return pixels + (size_t(rect.top) * sourceWidth + rect.left) * 4u;
}
}  // namespace rawrcam::encoding::jpeg
