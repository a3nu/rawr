// The engine reads the multiframe settings the app sends. The app's MultiframeWireTest produces the same file.
#include <cassert>
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "capture/multiframe/MultiframeWire.h"

using namespace rawrcam::capture::multiframe;

int main(int argc, char** argv) {
    assert(argc == 2);
    std::ifstream in(argv[1]);
    std::map<std::string, std::vector<float>> bursts;
    for (std::string line; std::getline(in, line);) {
        if (line.empty() || line.front() == '#') continue;
        std::istringstream row(line);
        std::string name;
        row >> name;
        for (std::string value; row >> value;) bursts[name].push_back(std::stof(value));
        assert(bursts[name].size() == kMultiframeWireValues);
    }
    assert(bursts.size() == 3);

    const auto mfsr = multiframeWireTuning(bursts.at("mfsr_2x_strict"));
    assert(mfsr && mfsr->mfsr == 1 && mfsr->mfsrScaleX2 == 4 && mfsr->mfsrStrict == 1 && mfsr->mfsrMotion == 2);
    assert(multiframeWireChromaDenoise(bursts.at("mfsr_2x_strict")));

    const auto hdr = multiframeWireTuning(bursts.at("hdrplus"));
    assert(hdr && hdr->mergeAlgorithm == 2 && hdr->mfsr == 0 && hdr->rextureDetailRestore == 1 && hdr->cpuAlignMode == 1);
    assert(!multiframeWireChromaDenoise(bursts.at("hdrplus")));

    const auto rexture = multiframeWireTuning(bursts.at("rexture_all"));
    assert(rexture && rexture->mergeAlgorithm == 4 && rexture->rextureDetailRestore == 2 && rexture->cpuAlignMode == 2);
    assert(rexture->rextureNarrowSearch && rexture->rextureHalfPyramid && rexture->rextureFitMotionCheck && !rexture->mfsr);

    // A longer list, a short one or a bad value is refused, never read as defaults.
    auto values = bursts.at("mfsr_2x_strict");
    values.push_back(0);
    assert(!multiframeWireTuning(values) && !multiframeWireChromaDenoise(values));
    values.resize(21);
    assert(!multiframeWireTuning(values));
    values = bursts.at("mfsr_2x_strict");
    values[35] = 5;
    assert(!multiframeWireTuning(values));
    values = bursts.at("mfsr_2x_strict");
    values[37] = 3;
    assert(!multiframeWireTuning(values));
    values.pop_back();  // a sender from before the motion mode
    assert(multiframeWireTuning(values) && multiframeWireTuning(values)->mfsrMotion == 0);
    std::puts("PASS multiframe wire values");
}
