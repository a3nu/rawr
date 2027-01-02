#pragma once

// MFSR on a journaled burst: reads one RAW16 frame at a time, reconstructs on a private GLES 3.1 context and returns one
// linear RGB frame of the whole view, at 1, 1.5 or 2 times the width and height, with matching metadata. It adapts instead of declining: fewer frames when memory is short, the CPU
// when the GPU fails, and as a last resort the reference frame as it is, at its own size.

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "capture/multiframe/FrozenBurst.h"
#include "capture/multiframe/frame_sr/FrameSr.h"
#include "imaging/RawSnapshot.h"

namespace rawrcam::capture::multiframe {

// What does the reconstruction; each falls through to the next.
enum class FrameSrEngine : std::uint8_t { Gpu, Cpu, Base };

struct FrameSrOptions {
    unsigned scaleX2 = 3;  // 2, 3 or 4: 1x, 1.5x, 2x
    frame_sr::Motion motion = frame_sr::Motion::Freeze;
    bool strict = false;   // leave soft frames out when enough sharp ones remain
    FrameSrEngine engine = FrameSrEngine::Gpu;  // the first one to try
    std::uint64_t memAvailableBytes = 0;        // 0: unknown
    // Called before each engine starts, so a caller can remember which one was running if the process dies.
    std::function<void(FrameSrEngine)> entering;
};

struct FrameSrMergeResult {
    // Linear RGB in codes widened to 16 bits, or for FrameSrEngine::Base the sensor mosaic in its own codes.
    // Geometry, shading map and lens calibration follow the new size.
    std::shared_ptr<imaging::RawSnapshot> frame;
    FrameSrEngine engine = FrameSrEngine::Gpu;
    frame_sr::Motion motion = frame_sr::Motion::Freeze;  // what became of moving things
    std::string note;          // what limited the result, for the photo's description; empty when nothing did
    std::uint32_t frames = 0;  // journaled frames given to the reconstruction
    std::uint32_t usable = 0;  // of those, registered and merged
    std::uint32_t blurred = 0;  // of those, left out for motion blur
    std::uint32_t referenceIndex = 0;  // in the burst
    std::uint32_t cropWidth = 0, cropHeight = 0;  // sensor pixels the output covers
    float coverage = 0.0f;
    bool quad = false;  // reconstructed from a quad sensor's own samples
    double prepareMs = 0.0, alignMs = 0.0, colourMs = 0.0, renderMs = 0.0, gpuWaitMs = 0.0, deblurMs = 0.0, totalMs = 0.0;
};

// Most frames of `rawWidth` x `rawHeight` the memory allows at this scale; at least 1.
std::uint32_t frameSrFrameLimit(std::uint32_t rawWidth, std::uint32_t rawHeight, unsigned scaleX2,
                                std::uint64_t memAvailableBytes) noexcept;

// False, with a reason, only when the burst holds no readable reference frame.
bool mergeFrameSr(FrozenBurst& burst, std::uint32_t cfa, const FrameSrOptions& options, FrameSrMergeResult& result,
                  std::string& reason) noexcept;

// The mosaic a linear RGB frame would give a sensor with this CFA, for the JPEG's demosaic.
std::shared_ptr<imaging::RawSnapshot> mosaicFrameSr(const imaging::RawSnapshot& rgb, std::uint32_t cfa);

}  // namespace rawrcam::capture::multiframe
