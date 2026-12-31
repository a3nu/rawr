#pragma once

#include "capture/CaptureRequest.h"
#include "capture/multiframe/CalibrationBurst.h"
#include "geometry/CfaPattern.h"
#include "imaging/RawSnapshot.h"

// All operations use stored Bayer coordinates. No Camera2 hot-map coordinate
// conversion, calibration of remosaiced data, or persistent learning here.
namespace rawrcam::capture {
inline void freezeCalibrationMaps(JpegCaptureRequest& request, const std::string& filesDir) noexcept {
    using develop::BayerDefectSensitivity;
    if (request.singleJpegHotPixelCorrection != BayerDefectSensitivity::Off && request.hotPixelCalibrationNonce.empty())
        request.calibrationMaps = develop::calibration::captureMaps(filesDir, request.calibrationDevice);
    request.calibrationDevice.clear();
}
inline bool resolveCalibratedSites(JpegCaptureRequest& request, const std::optional<develop::calibration::Map>& route) noexcept {
    try {
        // One live resolution only. A journal stores the result, not the identity.
        auto maps = std::move(request.calibrationMaps);
        request.calibratedSites.clear();
        if (!maps || !route || request.singleJpegHotPixelCorrection == develop::BayerDefectSensitivity::Off) return false;
        if (const auto* map = develop::calibration::findMap(*maps, *route)) {
            request.calibratedSites = map->sites;
            return true;
        }
    } catch (...) { request.calibratedSites.clear(); }
    return false;
}
inline develop::BayerDefectPlane calibratedPlane(const imaging::RawSnapshot& frame) noexcept {
    const auto ctx = frame.metadata.cameraContext;
    const bool bayer = ctx && ctx->rawPreviewCfa <= 3 && ctx->camera2Cfa >= 0 && ctx->camera2Cfa <= 3;
    return {frame.width, frame.height, frame.packedRowStrideBytes, bayer ? 1u : 0u,
            geometry::reorderRggbByCode(frame.metadata.blackLevelPhysicalRggb, bayer ? ctx->rawPreviewCfa : 0u),
            frame.metadata.effectiveWhiteLevel};
}
inline develop::BayerDefectOptions calibratedRecheckOptions() noexcept {
    develop::BayerDefectOptions opt;
    opt.sensitivity = develop::BayerDefectSensitivity::High; // same spatial threshold as calibration
    opt.detectDead = false;
    return opt;
}
// Even a repeated dark-frame candidate may be healthy at another gain,
// temperature or exposure. Recheck current RAW, then repair only the outliers.
inline develop::BayerDefectRepair repairCalibratedPlane(std::vector<uint8_t>& raw, const develop::BayerDefectPlane& plane,
                                                        const std::vector<uint32_t>& sites) noexcept {
    using namespace develop;
    if (sites.empty()) return {BayerDefectStatus::Disabled,0,0};
    if (!calibration::validSites(plane.width, plane.height, sites)) return {BayerDefectStatus::InvalidInput,0,0};
    const auto selected = recheckBayerDefects(raw.data(), raw.size(), plane, sites, calibratedRecheckOptions());
    if (selected.status != BayerDefectStatus::Ok) return {selected.status,0,0};
    return repairBayerDefects(raw, plane, selected.sites);
}
inline develop::BayerDefectRepair repairCalibratedSnapshot(imaging::RawSnapshot& frame,
                                                           const std::vector<uint32_t>& sites) noexcept {
    return repairCalibratedPlane(frame.raw16, calibratedPlane(frame), sites);
}
} // namespace rawrcam::capture
