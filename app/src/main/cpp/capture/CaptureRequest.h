#pragma once
#include "develop/DevelopSettings.h"
#include "develop/BayerDefectCorrection.h"
#include "develop/HotPixelCalibration.h"
#include "encoding/jpeg/JpegCaptureContext.h"
namespace rawrcam::capture {
// Calibration is a one-shot maintenance intent, never an image job.
// An ordinary multiframe capture must have at least one real destination.
inline bool validMultiframeOutputIntent(bool calibration, bool hasOutput, bool dumpRequested) noexcept {
    return calibration ? (!hasOutput && !dumpRequested) : hasOutput;
}
// Processing intent and encoded artifact metadata have independent owners.
struct JpegCaptureRequest {
    develop::DevelopSettings develop;
    encoding::jpeg::JpegCaptureContext output;
    // Stable legacy field name: single JPEG and eligible private merge inputs (v31/v32+).
    // Never modifies the original journal or shared ring.
    // Live-only one-shot token; excluded from capture job serialization.
    std::string hotPixelCalibrationNonce;
    develop::BayerDefectSensitivity singleJpegHotPixelCorrection = develop::BayerDefectSensitivity::Off;
    // Device hash and immutable map bundle are transient, never in DNG or journal.
    std::string calibrationDevice;
    std::shared_ptr<const develop::calibration::Bundle> calibrationMaps;
    // Resolved against the live, exact RAW route once. Persist only the bounded
    // coordinate list and base-DNG intent so replay never uses today's map.
    std::vector<uint32_t> calibratedSites;
    bool correctCalibratedBaseDng = false;
    // Set by a multiframe job that develops its merge as a single frame (not persisted): the chroma denoise's noise ceiling, 0 = none.
    float mergedNoiseCeiling = 0.0f;
};
}  // namespace rawrcam::capture
