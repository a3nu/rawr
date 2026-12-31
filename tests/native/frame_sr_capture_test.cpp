// The MFSR job step: an engine that did not survive the last attempt is not tried again, and the result is described.
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <vector>

#include "capture/multiframe/frame_sr/FrameSrCapture.h"

using namespace rawrcam::capture::multiframe;

namespace {
FrameSrOptions seen;
bool succeed = true;
std::vector<std::string> markers;
std::string marker;

std::string content() {
    std::ifstream in(marker);
    std::string name;
    in >> name;
    return name;
}
}  // namespace

// The burst never holds GPU images here.
struct rawr::zsl_ring::RawImageRing::Snapshot::Impl {};
rawr::zsl_ring::RawImageRing::Snapshot::~Snapshot() = default;

// Stand-in for the reconstruction: walks the engines from the first one it was given.
bool rawrcam::capture::multiframe::mergeFrameSr(FrozenBurst&, std::uint32_t, const FrameSrOptions& options,
                                                FrameSrMergeResult& result, std::string& reason) noexcept {
    seen = options;
    markers.clear();
    for (int e = int(options.engine); e <= int(FrameSrEngine::Base); ++e) {
        options.entering(FrameSrEngine(e));
        markers.push_back(content());
    }
    result.engine = FrameSrEngine::Base;
    result.note = "A note";
    result.frames = 12;
    result.usable = 3;
    if (!succeed) reason = "unreadable";
    return succeed;
}

int main() {
    marker = frameSrMarkerPath((std::filesystem::temp_directory_path() / "rawr_frame_sr_capture_test.job").string());
    std::filesystem::remove(marker);
    FrozenBurst burst;
    MultiframeTuning tuning;
    tuning.mfsr = 1;
    tuning.mfsrScaleX2 = 3;
    tuning.mfsrStrict = 1;
    FrameSrCapture result;
    std::string reason;

    assert(firstFrameSrEngine(marker) == FrameSrEngine::Gpu);
    assert(runFrameSrCapture(burst, 0, tuning, 123, marker, result, reason));
    assert(seen.scaleX2 == 3 && seen.strict && seen.memAvailableBytes == 123 && seen.engine == FrameSrEngine::Gpu);
    assert((markers == std::vector<std::string>{"gpu", "cpu", "base"}));
    assert(!std::filesystem::exists(marker) && result.zoom100 == 150);
    assert(result.section.find("A note") != std::string::npos && result.section.find("3 used of 12") != std::string::npos);

    // The process died in the GPU, then in the CPU, then in the last resort. An unknown marker counts as the GPU.
    const std::pair<const char*, FrameSrEngine> next[] = {{"gpu", FrameSrEngine::Cpu},
                                                          {"started", FrameSrEngine::Cpu},
                                                          {"cpu", FrameSrEngine::Base},
                                                          {"base", FrameSrEngine::Base}};
    for (const auto& [name, engine] : next) {
        std::ofstream(marker) << name << '\n';
        assert(firstFrameSrEngine(marker) == engine);
        assert(runFrameSrCapture(burst, 0, tuning, 0, marker, result, reason) && seen.engine == engine);
        assert(!std::filesystem::exists(marker));
    }

    // A capture of the first MFSR build has no scale: nothing is cropped.
    tuning.mfsrScaleX2 = 0;
    assert(runFrameSrCapture(burst, 0, tuning, 0, marker, result, reason) && seen.scaleX2 == 2 && result.zoom100 == 100);

    succeed = false;
    assert(!runFrameSrCapture(burst, 0, tuning, 0, marker, result, reason) && reason == "unreadable");
    assert(!std::filesystem::exists(marker));
    std::puts("PASS frame_sr capture step");
}
