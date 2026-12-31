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

std::string describe(const FrameSrMergeResult& r, int zoom100, bool strict) {
    std::ostringstream out;
    out << std::fixed << std::setprecision(1) << "\nMFSR:\n- Scale: " << float(zoom100) / 100.0f << "x, from "
        << r.cropWidth << 'x' << r.cropHeight << " sensor pixels\n- Frames: " << r.usable << " used of " << r.frames
        << " read, reference " << r.referenceIndex + 1 << (strict ? ", strict selection" : "") << '\n';
    if (!r.note.empty()) out << "- " << r.note << '\n';
    out << "- Time: " << r.totalMs << " ms (read " << r.prepareMs << ", align " << r.alignMs << ", reconstruct "
        << r.renderMs << ")\n";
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
    options.engine = firstFrameSrEngine(markerPath);
    options.memAvailableBytes = memAvailableBytes;
    options.entering = [&](FrameSrEngine engine) { std::ofstream(markerPath, std::ios::trunc) << engineName(engine) << '\n'; };
    const bool ok = mergeFrameSr(burst, cfa, options, result.merge, reason);
    std::error_code ignored;
    std::filesystem::remove(markerPath, ignored);
    if (!ok) return false;
    result.zoom100 = int(options.scaleX2) * 50;
    result.section = describe(result.merge, result.zoom100, options.strict);
    return true;
}

}  // namespace rawrcam::capture::multiframe
