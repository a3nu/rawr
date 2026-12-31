#pragma once
#include "capture/multiframe/BurstDefectMetadata.h"
#include "develop/HotPixelCalibration.h"
#include <locale>
#include <optional>
#include <sstream>

namespace rawrcam::capture::multiframe {
// Static context rejection works even before the first dark RAW sample.
// A successful preflight never skips the per-frame and darkness validations.
inline const char* calibrationContextRejection(const metadata::CameraContextMetadata& c) noexcept {
    using namespace develop::calibration;
    if (c.cfaBlock != 1) return "calibration_requires_bayer";
    if (c.calibrationPhotoStream && (c.photoReduced || c.photoReduced25 || c.photoHalf || c.photoPhaseFit))
        return "calibration_requires_unreduced_bayer";
    if (uint64_t(c.geometry.rawBufferWidth) * c.geometry.rawBufferHeight > kMaxPixels)
        return "calibration_resolution_limit";
    if (c.cameraId.empty() || c.lensId.empty() || c.rawPreviewCfa > 3u || c.camera2Cfa < 0 || c.camera2Cfa > 3 ||
        c.geometry.rawBufferWidth < 5u || c.geometry.rawBufferHeight < 5u ||
        c.calibrationRouteIdentity.empty() || !c.calibrationDirectBayer ||
        (c.photoStream && !c.calibrationPhotoStream)) return "unsupported_route_or_frame_metadata";
    return nullptr;
}

// Keep the Stage 4 route-v1 fingerprint exactly: current metadata must
// establish the actual direct Bayer stream, not infer a match from lens name.
inline std::optional<develop::calibration::Map> calibrationMapForFrame(
    const metadata::FrameMetadataSnapshot& m, uint32_t width, uint32_t height) {
    using namespace develop::calibration;
    if (!m.cameraContext || !m.timestampNs || m.sensitivity <= 0 || m.exposureTimeNs <= 0 ||
        m.flashMode > 0 || m.flashState == 3 || m.flashState == 4) return {};
    const auto& c = *m.cameraContext;
    if (calibrationContextRejection(c) ||
        c.geometry.rawBufferWidth != width || c.geometry.rawBufferHeight != height) return {};
    std::ostringstream key;
    key.imbue(std::locale::classic());
    key << "route-v1|" << c.calibrationRouteIdentity << "|stored=" << width << 'x' << height
        << "|phase=" << c.rawPreviewCfa << ',' << c.camera2Cfa
        << "|array=" << c.geometry.pixelArrayWidth << 'x' << c.geometry.pixelArrayHeight
        << "|orientation=" << c.geometry.sensorOrientationDegrees
        << "|levels=" << unsigned(m.effectiveWhiteLevelSource)
        << "|mode=" << (m.forcedSensorModeId ? std::to_string(*m.forcedSensorModeId) : "none")
        << "|seamless=" << (m.vendorSeamlessMode ? std::to_string(*m.vendorSeamlessMode) : "none");
    const auto rect = [&](const metadata::RectI& r) {
        key << '|' << r.valid;
        if (r.valid) key << ':' << r.left << ',' << r.top << ',' << r.right << ',' << r.bottom;
    };
    rect(c.geometry.activeArray); rect(c.geometry.preCorrectionActiveArray);
    rect(m.rawCropRegion); rect(m.scalerCropRegion);
    Map map;
    map.key = key.str();
    map.label = c.lensId + " (camera " + c.cameraId + (c.calibrationPhotoStream ? ", photo)" : ", live)");
    map.width = width; map.height = height; map.iso = uint32_t(m.sensitivity);
    map.exposureNs = uint64_t(m.exposureTimeNs);
    if (!validMap(map)) return {};
    return map;
}
// Calibration requires four independent frames; application can use a
// matched map even on a two-frame merge (no burst-local votes in that case).
inline std::optional<develop::calibration::Map> calibrationMapForBurst(
    const std::vector<metadata::FrameMetadataSnapshot>& frames, std::size_t ref,
    uint32_t width, uint32_t height, std::size_t minFrames = develop::calibration::kMinFrames) {
    if (frames.size() < minFrames || !compatibleBurstDefectMetadata(frames, ref, width, height)) return {};
    auto map = calibrationMapForFrame(frames[ref], width, height);
    if (!map) return {};
    for (const auto& frame : frames) {
        const auto candidate = calibrationMapForFrame(frame, width, height);
        if (!candidate || candidate->key != map->key) return {};
    }
    return map;
}
} // namespace rawrcam::capture::multiframe
