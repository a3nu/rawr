#pragma once

#include <algorithm>
#include <cmath>
#include <optional>

#include "encoding/FramingGeometry.h"
#include "geometry/DisplayToSensorMapper.h"
#include "geometry/LensDistortion.h"

namespace rawrcam::geometry {

// Presentation only. The base is the already resolved OVF image window in
// corrected, mirrored, pre-rotation preview pixels. Do not recalculate the
// lens warp for the nested EVF window: both modes must show the same image.
// The aspect ratio is expressed in the pre-rotation source orientation.
inline std::optional<SourceCropRect> compositionPreviewCrop(
    uint32_t width, uint32_t height, const SourceCropRect& base,
    uint32_t aspectNum, uint32_t aspectDen, int factor100) noexcept {
    if (!width || !height) return std::nullopt;
    const auto valid = [&](const SourceCropRect& r) {
        return r.w && r.h && r.x < width && r.y < height &&
               r.w <= width - r.x && r.h <= height - r.y;
    };
    if (base.enabled && !valid(base)) return std::nullopt;
    if ((!aspectNum) != (!aspectDen)) return std::nullopt;
    if (factor100 != 100 && !rawrcam::encoding::isCompositionFactor(factor100)) return std::nullopt;
    if (!aspectNum && factor100 == 100) return base;
    const SourceCropRect b = base.enabled ? base : SourceCropRect{0, 0, width, height, true};
    const auto f = rawrcam::encoding::normalizedFramingRect(b.w, b.h, aspectNum, aspectDen, factor100);
    // The preview is not a CFA buffer: round the continuous composition edges
    // to nearest preview pixels, rather than introducing a Bayer alignment rule.
    const auto edge = [](double v, uint32_t n) {
        return static_cast<uint32_t>(std::llround(v * n));
    };
    const auto l = std::min(b.w - 1, edge(f.left, b.w));
    const auto t = std::min(b.h - 1, edge(f.top, b.h));
    const auto r = std::clamp(edge(f.right, b.w), l + 1, b.w);
    const auto d = std::clamp(edge(f.bottom, b.h), t + 1, b.h);
    return SourceCropRect{b.x + l, b.y + t, r - l, d - t, true};
}

// One coherent photo-only presentation request. It never describes a sensor
// request or an output-file crop. Default construction is the existing OVF.
struct CompositionPreviewRequest {
    bool enabled = false;
    uint32_t aspectNum = 0, aspectDen = 0;
    int factor100 = 100;
};

// Called after the ordinary preview crop and its lens warp have been resolved.
// Invalid requests, diagnostics and video leave the original window untouched.
inline SourceCropRect resolveCompositionPreviewCrop(
    uint32_t width, uint32_t height, const SourceCropRect& base,
    const CompositionPreviewRequest& request, bool livePhoto) noexcept {
    if (!livePhoto || !request.enabled) return base;
    return compositionPreviewCrop(width, height, base, request.aspectNum,
                                  request.aspectDen, request.factor100).value_or(base);
}

// A value snapshot of the geometry used for a preview frame. The future
// presentation owner should publish this as a unit, never independently
// update the crop, warp and dimensions used by gesture/overlay consumers.
struct CompositionPreviewGeometry {
    uint32_t sourceWidth = 0, sourceHeight = 0;
    uint32_t surfaceWidth = 0, surfaceHeight = 0;
    int rotationDegrees = 0;
    SourceCropRect crop{};
    uint32_t mirror = 0;
    std::optional<LensDistortionModel> warp;

    [[nodiscard]] bool valid() const noexcept {
        return sourceWidth && sourceHeight && surfaceWidth && surfaceHeight &&
               rotationDegrees % 90 == 0 && (!warp || isValid(*warp)) &&
               (!crop.enabled || (crop.w && crop.h && crop.x < sourceWidth && crop.y < sourceHeight &&
                crop.w <= sourceWidth - crop.x && crop.h <= sourceHeight - crop.y));
    }

    // Touch on the fitted image -> full distorted source coordinates. Black
    // margins are rejected, not clamped into a metering region.
    [[nodiscard]] std::optional<NormalizedPoint> displayToSensor(NormalizedPoint p) const {
        if (!valid() || !unit(p.x, p.y)) return std::nullopt;
        const auto q = displayToSource(p.x, p.y, sourceWidth, sourceHeight, surfaceWidth, surfaceHeight,
                                       rotationDegrees, crop);
        if (!q) return std::nullopt;
        auto uv = mirroredUv(mirror, q->x, q->y);
        if (warp) uv = sourceUv(*warp, uv[0], uv[1]);
        if (!unit(uv[0], uv[1])) return std::nullopt;
        return NormalizedPoint{float(uv[0]), float(uv[1])};
    }

    // Full distorted source coordinates -> visible overlay position. Unlike
    // the upstream clamping mapper, an off-frame target is NOT relocated.
    [[nodiscard]] std::optional<NormalizedPoint> sensorToDisplay(NormalizedPoint p) const {
        if (!valid() || !unit(p.x, p.y)) return std::nullopt;
        auto uv = std::array<double, 2>{p.x, p.y};
        if (warp) {
            uv = correctedUv(*warp, uv[0], uv[1]);
            if (!unit(uv[0], uv[1])) return std::nullopt;
            // Reject a failed inverse instead of displaying a false target.
            const auto check = sourceUv(*warp, uv[0], uv[1]);
            if (!std::isfinite(check[0]) || !std::isfinite(check[1]) ||
                std::abs(check[0] - p.x) > 1e-4 || std::abs(check[1] - p.y) > 1e-4) return std::nullopt;
        }
        uv = mirroredUv(mirror, uv[0], uv[1]);
        if (!unit(uv[0], uv[1])) return std::nullopt;
        if (crop.enabled) {
            constexpr double eps = 1e-7; // floating-point boundary tolerance
            if (uv[0] < double(crop.x) / sourceWidth - eps ||
                uv[0] > double(crop.x + crop.w) / sourceWidth + eps ||
                uv[1] < double(crop.y) / sourceHeight - eps ||
                uv[1] > double(crop.y + crop.h) / sourceHeight + eps) return std::nullopt;
        }
        return sourceToDisplay(float(uv[0]), float(uv[1]), sourceWidth, sourceHeight,
                               surfaceWidth, surfaceHeight, rotationDegrees, crop);
    }

private:
    static bool unit(double x, double y) noexcept {
        return std::isfinite(x) && std::isfinite(y) && x >= 0 && x <= 1 && y >= 0 && y <= 1;
    }
};

} // namespace rawrcam::geometry
