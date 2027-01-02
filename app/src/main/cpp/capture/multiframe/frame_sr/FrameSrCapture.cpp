#include "capture/multiframe/frame_sr/FrameSrCapture.h"

#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace rawrcam::capture::multiframe {
namespace {
const char* engineName(FrameSrEngine engine) {
    return engine == FrameSrEngine::Gpu ? "gpu" : engine == FrameSrEngine::Cpu ? "cpu" : "base";
}

const char* motionName(frame_sr::Motion motion) {
    return motion == frame_sr::Motion::Blur ? "Blur" : motion == frame_sr::Motion::Remove ? "Remove" : "Freeze";
}

std::string describe(const FrameSrMergeResult& r, bool strict) {
    std::ostringstream out;
    out << std::fixed << std::setprecision(1) << "\nMFSR:\n- Size: " << r.frame->width << 'x' << r.frame->height << ", from "
        << r.cropWidth << 'x' << r.cropHeight << " sensor pixels" << (r.quad ? " (quad, before any remosaic)" : "") << "\n- Frames: " << r.usable << " used of " << r.frames
        << " read" << (r.blurred ? ", " + std::to_string(r.blurred) + " left out as blurred" : std::string()) << ", reference " << r.referenceIndex + 1 << (strict ? ", strict selection" : "") << "\n- Motion: "
        << motionName(r.motion) << '\n';
    if (!r.note.empty()) out << "- " << r.note << '\n';
    out << "- Time: " << r.totalMs << " ms (read " << r.prepareMs << ", align " << r.alignMs
        << ", colours " << r.colourMs << ", reconstruct " << r.renderMs << " of which waiting for the GPU "
        << r.gpuWaitMs << ", sharpen " << r.deblurMs << ")\n";
    return out.str();
}
}  // namespace

std::string frameSrMarkerPath(const std::string& jobPath) { return jobPath + ".mfsr"; }

FrameSrEngine firstFrameSrEngine(const std::string& markerPath) noexcept {
    try {
        std::ifstream in(markerPath);
        std::string name;
        if (!in || !(in >> name)) return FrameSrEngine::Gpu;
        return name == "cpu" || name == "base" ? FrameSrEngine::Base : FrameSrEngine::Cpu;
    } catch (...) {
        return FrameSrEngine::Gpu;
    }
}

bool runFrameSrCapture(FrozenBurst& burst, std::uint32_t cfa, const MultiframeTuning& tuning,
                       std::uint64_t memAvailableBytes, const std::string& markerPath, FrameSrCapture& result,
                       std::string& reason) {
    FrameSrOptions options;
    options.scaleX2 = tuning.mfsrScaleX2 >= 2 && tuning.mfsrScaleX2 <= 4 ? tuning.mfsrScaleX2 : 2;
    options.strict = tuning.mfsrStrict != 0;
    options.motion = tuning.mfsrMotion == 1   ? frame_sr::Motion::Blur
                     : tuning.mfsrMotion == 2 ? frame_sr::Motion::Remove
                                              : frame_sr::Motion::Freeze;
    options.engine = firstFrameSrEngine(markerPath);
    options.memAvailableBytes = memAvailableBytes;
    options.entering = [&](FrameSrEngine engine) { std::ofstream(markerPath, std::ios::trunc) << engineName(engine) << '\n'; };
    const bool ok = mergeFrameSr(burst, cfa, options, result.merge, reason);
    std::error_code ignored;
    std::filesystem::remove(markerPath, ignored);
    if (!ok) return false;
    result.scale = result.merge.engine == FrameSrEngine::Base ? 1.0f : float(options.scaleX2) / 2.0f;
    result.section = describe(result.merge, options.strict);
    return true;
}

}  // namespace rawrcam::capture::multiframe
