#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "capture/multiframe/BurstDefectCorrection.h"
#include "metadata/FrameMetadataSnapshot.h"

namespace rawrcam::capture::multiframe {

inline bool sameDefectRect(const metadata::RectI& a, const metadata::RectI& b) noexcept {
    return a.valid == b.valid && (!a.valid ||
        (a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom));
}

// A burst-local coordinate map is not a device calibration. Only compare
// frame coordinates within the same frozen camera/lens/context/crop, with
// distinct timestamps, a known stored Bayer order and similar exposures.
// Do not infer a persistent mode/route identity from a recovered journal.
inline bool compatibleBurstDefectMetadata(const std::vector<metadata::FrameMetadataSnapshot>& frames,
                                          std::size_t reference, uint32_t width, uint32_t height) noexcept {
    if (reference >= frames.size()) return false;
    const auto& base = frames[reference];
    if (!base.cameraContext) return false;
    const auto& c = *base.cameraContext;
    if (c.cameraId.empty() || c.lensId.empty() || c.rawPreviewCfa > 3u ||
        c.camera2Cfa < 0 || c.camera2Cfa > 3 ||
        c.geometry.rawBufferWidth != width || c.geometry.rawBufferHeight != height)
        return false;
    const auto iso = [](const auto& m) {
        return m.sensitivity > 0 ? m.sensitivity : m.requestedSensitivity.value_or(0);
    };
    const auto ns = [](const auto& m) {
        return m.exposureTimeNs > 0 ? m.exposureTimeNs : m.requestedExposureTimeNs.value_or(0);
    };
    int minIso = iso(base), maxIso = minIso;
    int64_t minNs = ns(base), maxNs = minNs;
    if (minIso <= 0 || minNs <= 0) return false;
    for (std::size_t i = 0; i < frames.size(); ++i) {
        const auto& m = frames[i];
        if (!m.cameraContext || !m.timestampNs || iso(m) <= 0 || ns(m) <= 0) return false;
        const auto& f = *m.cameraContext;
        if (f.cameraId != c.cameraId || f.lensId != c.lensId || f.cameraContextGeneration != c.cameraContextGeneration ||
            f.camera2Cfa != c.camera2Cfa || f.rawPreviewCfa != c.rawPreviewCfa ||
            f.cfaBlock != c.cfaBlock || f.calibrationRouteIdentity != c.calibrationRouteIdentity ||
            f.geometry.rawBufferWidth != width || f.geometry.rawBufferHeight != height ||
            f.geometry.pixelArrayWidth != c.geometry.pixelArrayWidth ||
            f.geometry.pixelArrayHeight != c.geometry.pixelArrayHeight ||
            f.geometry.sensorOrientationDegrees != c.geometry.sensorOrientationDegrees ||
            !sameDefectRect(f.geometry.activeArray, c.geometry.activeArray) ||
            !sameDefectRect(f.geometry.preCorrectionActiveArray, c.geometry.preCorrectionActiveArray) ||
            !sameDefectRect(m.rawCropRegion, base.rawCropRegion) ||
            !sameDefectRect(m.scalerCropRegion, base.scalerCropRegion) ||
            m.effectiveWhiteLevelSource != base.effectiveWhiteLevelSource ||
            m.forcedSensorModeId != base.forcedSensorModeId || m.vendorSeamlessMode != base.vendorSeamlessMode)
            return false;
        for (std::size_t j = 0; j < i; ++j)
            if (frames[j].timestampNs == m.timestampNs) return false;
        minIso = std::min(minIso, iso(m)); maxIso = std::max(maxIso, iso(m));
        minNs = std::min(minNs, ns(m)); maxNs = std::max(maxNs, ns(m));
    }
    // Allow minor AE variation; not a mixed-exposure ladder/readout.
    return double(maxIso) <= 1.25 * minIso && double(maxNs) <= 1.25 * double(minNs);
}

}  // namespace rawrcam::capture::multiframe
