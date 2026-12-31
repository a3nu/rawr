#pragma once

#include <memory>
#include <utility>

#include "develop/BayerDefectCorrection.h"

namespace rawrcam::develop {
struct SingleJpegDefectResult {
    BayerDefectStatus status = BayerDefectStatus::Disabled;
    std::size_t candidates = 0;
    std::size_t replaced = 0;
    std::size_t skipped = 0;
};

// Called with the post-ingress Bayer snapshot. 'privateCopy' may already
// own the JPEG-only HAL concealment; never pass a shared capture/DNG buffer
// as that writable copy. No full-plane copy for Off, invalid metadata, or zero
// candidates. On failure keep the prior JPEG input and finish the capture.
inline SingleJpegDefectResult correctSingleJpegDefects(
    const std::vector<uint8_t>& original, std::shared_ptr<std::vector<uint8_t>>& privateCopy,
    const BayerDefectPlane& plane, BayerDefectSensitivity sensitivity) noexcept {
    if (sensitivity == BayerDefectSensitivity::Off) return {};
    BayerDefectOptions options;
    options.sensitivity = sensitivity;
    options.detectDead = false;  // This setting targets hot/warm pixels, not dark scene detail.
    const auto& source = privateCopy ? *privateCopy : original;
    const auto scan = detectBayerDefects(source, plane, options);
    SingleJpegDefectResult result{scan.status, scan.sites.size(), 0, 0};
    if (scan.status != BayerDefectStatus::Ok || scan.sites.empty()) return result;
    try {
        auto writable = privateCopy ? privateCopy : std::make_shared<std::vector<uint8_t>>(source);
        const auto repaired = repairBayerDefects(*writable, plane, scan.sites);
        result.status = repaired.status;
        result.replaced = repaired.replaced;
        result.skipped = repaired.skipped;
        if (repaired.status == BayerDefectStatus::Ok && repaired.replaced) privateCopy = std::move(writable);
    } catch (...) {
        result.status = BayerDefectStatus::ResourceFailure;
    }
    return result;
}
}  // namespace rawrcam::develop
