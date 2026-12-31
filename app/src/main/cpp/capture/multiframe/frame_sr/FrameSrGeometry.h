#pragma once

// What a cropped or super-resolved MFSR frame changes about its reference frame's
// metadata, and which zoom the user's framing allows. Pure functions, host tested.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "encoding/CompositionFactor.h"
#include "geometry/LensDistortion.h"
#include "metadata/CameraContextMetadata.h"

namespace rawrcam::frame_sr {

// A rectangle of RAW buffer pixels.
struct Area {
    std::uint32_t left = 0, top = 0, width = 0, height = 0;
};

// The composition factor left to apply once `zoom100` of it is already in the pixels.
inline int remainingFactor(int factor100, int zoom100) noexcept {
    return (encoding::compositionFactorOrNative(factor100) * 100 + zoom100 / 2) / zoom100;
}

// The zoom MFSR may bake into its output: 2x, 1.5x or native, never more than any requested
// output is framed to, and never leaving a factor the composition crop cannot express.
// A factor of 0 means that output is not requested. Returns the adapter's scaleX2 (2, 3, 4).
inline unsigned zoomScaleX2(int dngFactor100, int jpegFactor100) noexcept {
    const int factors[] = {dngFactor100, jpegFactor100};
    for (const unsigned scaleX2 : {4u, 3u}) {
        const int zoom = int(scaleX2) * 50;
        bool fits = dngFactor100 || jpegFactor100;
        for (const int factor : factors) {
            if (!factor) continue;
            if (encoding::compositionFactorOrNative(factor) < zoom) fits = false;
            const int rest = remainingFactor(factor, zoom);
            if (rest != 100 && !encoding::isCompositionFactor(rest)) fits = false;
        }
        if (fits) return scaleX2;
    }
    return 2u;
}

// The image area of a RAW buffer: the pre-correction active array when the buffer is the pixel
// array, else the whole buffer. Edges move inwards to even pixels, so the CFA phase is kept.
inline Area imageArea(const metadata::SensorGeometry& g, std::uint32_t width, std::uint32_t height) noexcept {
    const auto& a = g.preCorrectionActiveArray;
    if (g.pixelArrayWidth == width && g.pixelArrayHeight == height && metadata::validRect(a) &&
        std::uint32_t(a.right) <= width && std::uint32_t(a.bottom) <= height) {
        const std::uint32_t left = (std::uint32_t(a.left) + 1u) & ~1u, top = (std::uint32_t(a.top) + 1u) & ~1u;
        if (std::uint32_t(a.right) > left + 1u && std::uint32_t(a.bottom) > top + 1u)
            return {left, top, (std::uint32_t(a.right) - left) & ~1u, (std::uint32_t(a.bottom) - top) & ~1u};
    }
    return {0, 0, width, height};
}

// Resample a Camera2 lens shading map (rows x cols x 4, spanning `covered`) to span `crop`,
// keeping its grid size. Both areas are in buffer pixels and `crop` lies inside `covered`.
inline std::vector<float> cropShadingMap(const std::vector<float>& map, std::uint32_t columns, std::uint32_t rows,
                                         const Area& covered, const Area& crop) {
    if (columns < 2 || rows < 2 || map.size() != std::size_t(columns) * rows * 4 || !covered.width || !covered.height)
        return {};
    const auto position = [](std::uint32_t i, std::uint32_t n, std::uint32_t cropStart, std::uint32_t cropSize,
                             std::uint32_t start, std::uint32_t size) {
        const double pixel = cropStart + double(cropSize) * i / (n - 1);
        return std::clamp((pixel - start) / size, 0.0, 1.0) * (n - 1);
    };
    std::vector<float> out(map.size());
    for (std::uint32_t y = 0; y < rows; ++y) {
        const double sy = position(y, rows, crop.top, crop.height, covered.top, covered.height);
        const auto y0 = std::min(std::uint32_t(sy), rows - 2);
        const float fy = float(sy - y0);
        for (std::uint32_t x = 0; x < columns; ++x) {
            const double sx = position(x, columns, crop.left, crop.width, covered.left, covered.width);
            const auto x0 = std::min(std::uint32_t(sx), columns - 2);
            const float fx = float(sx - x0);
            for (std::uint32_t c = 0; c < 4; ++c) {
                const auto at = [&](std::uint32_t ix, std::uint32_t iy) { return map[(std::size_t(iy) * columns + ix) * 4 + c]; };
                const float top = at(x0, y0) + (at(x0 + 1, y0) - at(x0, y0)) * fx;
                const float bottom = at(x0, y0 + 1) + (at(x0 + 1, y0 + 1) - at(x0, y0 + 1)) * fx;
                out[(std::size_t(y) * columns + x) * 4 + c] = top + (bottom - top) * fy;
            }
        }
    }
    return out;
}

// The camera context of a width x height frame reconstructed from `crop` of a
// bufferWidth x bufferHeight RAW frame. The whole output is active image, and the lens
// calibrations move with the crop so distortion correction still lands on the same pixels.
inline std::shared_ptr<metadata::CameraContextMetadata> croppedContext(const metadata::CameraContextMetadata& source,
                                                                      std::uint32_t bufferWidth,
                                                                      std::uint32_t bufferHeight, const Area& crop,
                                                                      std::uint32_t width, std::uint32_t height) {
    auto out = std::make_shared<metadata::CameraContextMetadata>(source);
    const double sx = double(width) / crop.width, sy = double(height) / crop.height;
    auto& g = out->geometry;
    // Camera2 intrinsics are in pre-correction active array coordinates.
    const Area active = imageArea(source.geometry, bufferWidth, bufferHeight);
    if (out->lensIntrinsicCalibration.size() == 5) {
        auto& k = out->lensIntrinsicCalibration;
        const float originX = metadata::validRect(g.preCorrectionActiveArray) ? float(g.preCorrectionActiveArray.left) : 0.0f;
        const float originY = metadata::validRect(g.preCorrectionActiveArray) ? float(g.preCorrectionActiveArray.top) : 0.0f;
        const float binX = g.pixelArrayWidth ? float(bufferWidth) / g.pixelArrayWidth : 1.0f;
        const float binY = g.pixelArrayHeight ? float(bufferHeight) / g.pixelArrayHeight : 1.0f;
        k[0] = float(k[0] * binX * sx);
        k[1] = float(k[1] * binY * sy);
        k[2] = float(((k[2] + originX) * binX - float(crop.left)) * sx);
        k[3] = float(((k[3] + originY) * binY - float(crop.top)) * sy);
        k[4] = float(k[4] * binX * sx);
    }
    if (out->profileDistortion) {
        auto model = geometry::scaledTo(*source.profileDistortion, bufferWidth, bufferHeight);
        if (model) {
            model->cx = (model->cx + 0.5 - crop.left) * sx - 0.5;
            model->cy = (model->cy + 0.5 - crop.top) * sy - 0.5;
            model->fx *= sx;
            model->fy *= sy;
            model->width = width;
            model->height = height;
        }
        out->profileDistortion = model;
    }
    // The part of the sensor this image covers: EXIF's 35 mm focal length follows the crop.
    if (active.width && active.height) {
        out->sensorPhysicalSizeMm[0] *= float(crop.width) / active.width;
        out->sensorPhysicalSizeMm[1] *= float(crop.height) / active.height;
    }
    g.rawBufferWidth = g.pixelArrayWidth = width;
    g.rawBufferHeight = g.pixelArrayHeight = height;
    g.preCorrectionActiveArray = g.activeArray = {0, 0, std::int32_t(width), std::int32_t(height), true};
    out->opticalBlackRegions.clear();
    out->cropLeft = out->cropTop = out->cropRight = out->cropBottom = 0;
    return out;
}

}  // namespace rawrcam::frame_sr
