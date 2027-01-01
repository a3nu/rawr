#pragma once

// The MFSR step of a multiframe capture job: which engine to start with (one that did not survive the last attempt is
// skipped), the reconstruction, and what the photo's description says about it. MFSR never hands a burst to another
// merge.

#include <string>

#include "capture/multiframe/MultiframeTuning.h"
#include "capture/multiframe/frame_sr/FrameSrMerge.h"

namespace rawrcam::capture::multiframe {

struct FrameSrCapture {
    FrameSrMergeResult merge;
    float scale = 1.0f;   // the frame's width and height over the sensor's
    std::string section;  // the description's MFSR block
};

// The marker of the job journaled at `jobPath`. It names the engine that is running; one that is still there when the
// job starts means the process died in it.
std::string frameSrMarkerPath(const std::string& jobPath);
FrameSrEngine firstFrameSrEngine(const std::string& markerPath) noexcept;

// False, with a reason, only when the saved frames cannot be read.
bool runFrameSrCapture(FrozenBurst& burst, std::uint32_t cfa, const MultiframeTuning& tuning,
                       std::uint64_t memAvailableBytes, const std::string& markerPath, FrameSrCapture& result,
                       std::string& reason);

}  // namespace rawrcam::capture::multiframe
