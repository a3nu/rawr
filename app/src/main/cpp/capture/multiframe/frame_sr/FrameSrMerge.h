#pragma once

// MFSR (experimental) on a journaled burst: reads one RAW16 frame at a time, reconstructs on a private GLES 3.1
// context and returns a single Bayer frame with matching metadata. It only reads the burst, so a caller that gets
// false can run the normal merge on it unchanged.

#include <cstdint>
#include <memory>
#include <string>

#include "capture/multiframe/FrozenBurst.h"
#include "imaging/RawSnapshot.h"

namespace rawrcam::capture::multiframe {

struct FrameSrMergeResult {
    // Codes widened to 16 bits (black and white with them); geometry, shading map and lens calibration follow the crop.
    std::shared_ptr<imaging::RawSnapshot> frame;
    std::uint32_t frames = 0;  // journaled frames given to the reconstruction
    std::uint32_t usable = 0;  // of those, registered and merged
    std::uint32_t referenceIndex = 0;  // in the burst
    std::uint32_t cropWidth = 0, cropHeight = 0;  // sensor pixels the output covers
    float coverage = 0.0f;
    float codeScale = 1.0f;
    double prepareMs = 0.0, alignMs = 0.0, renderMs = 0.0, totalMs = 0.0;
};

// `scaleX2` is 2, 3 or 4 (1x, 1.5x, 2x). On false, `reason` says why MFSR was not used.
bool mergeFrameSr(FrozenBurst& burst, std::uint32_t cfa, unsigned scaleX2, std::uint64_t memAvailableBytes,
                  FrameSrMergeResult& result, std::string& reason) noexcept;

}  // namespace rawrcam::capture::multiframe
