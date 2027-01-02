#pragma once

// The app's multiframe settings as it sends them at the press (Kotlin: multiframeWireValues), read into the tuning.
// Without JNI, so that one test fixture (tests/fixtures/multiframe_wire.txt) checks both sides.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "capture/multiframe/MultiframeTuning.h"

namespace rawrcam::capture::multiframe {

// 0-21 tuning, 22 chroma denoise, 23-28 merge algorithm, HDR+ strength and tile size, bracket EV, frames and long-frame
// EV, 29 Rexture detail restoration, 30 CPU alignment, 31-33 Frame quality, 34 MFSR, 35 its scale in halves, 36 its
// strict selection, 37 its motion mode. Raise this when a value is appended; a sender may leave trailing groups out.
inline constexpr std::size_t kMultiframeWireValues = 38;

inline bool multiframeWireChromaDenoise(const std::vector<float>& v) noexcept {
    return v.size() > 22 && v.size() <= kMultiframeWireValues && v[22] > 0.5f;
}

// Nothing when the values are not ones this engine knows.
inline std::optional<MultiframeTuning> multiframeWireTuning(const std::vector<float>& v) noexcept {
    const std::size_t count = v.size();
    if (count < 22 || count > kMultiframeWireValues) return std::nullopt;
    MultiframeTuning out{};
    out.outputScale = v[0];
    out.lkIterations = static_cast<std::uint32_t>(std::max(0L, std::lround(v[1])));
    out.hessianEpsilon = v[2];
    out.kDetail = v[3];
    out.kDenoise = v[4];
    out.dThreshold = v[5];
    out.dTransition = v[6];
    out.kStretch = v[7];
    out.kShrink = v[8];
    out.flatSigma = v[9];
    out.detailFloorSigma = v[10];
    out.scaleBandwidthGain = v[11];
    out.coverageNeffLo = v[12];
    out.coverageNeffHi = v[13];
    out.coverageMassLo = v[14];
    out.coverageMassHi = v[15];
    out.robustnessT = v[16];
    out.robustnessS1 = v[17];
    out.robustnessS2 = v[18];
    out.motionThreshold = v[19];
    out.fallbackChromaGain = v[20];
    out.fallbackLumaGain = v[21];
    const auto inRange = [](float value, float minimum, float maximum) noexcept {
        return std::isfinite(value) && value >= minimum && value <= maximum;
    };
    if (!inRange(out.outputScale, 1.0f, 1.386f) || out.lkIterations < 2u || out.lkIterations > 5u ||
        !inRange(out.hessianEpsilon, 1.0e-12f, 1.0e-7f) || !inRange(out.kDetail, 0.08f, 0.33f) ||
        !inRange(out.kDenoise, 1.0f, 8.0f) || !inRange(out.dThreshold, 0.20f, 1.0f) ||
        !inRange(out.dTransition, 0.30f, 2.0f) || !inRange(out.kStretch, 1.0f, 6.0f) ||
        !inRange(out.kShrink, 1.0f, 10.0f) || !inRange(out.robustnessT, 0.05f, 0.25f) ||
        !inRange(out.robustnessS1, 1.0f, 4.0f) || !inRange(out.robustnessS2, 6.0f, 24.0f) ||
        !inRange(out.motionThreshold, 0.5f, 1.0f))
        return std::nullopt;
    if (!inRange(out.flatSigma, -1.0f, 2.0f) || !inRange(out.detailFloorSigma, 0.0f, 0.25f) ||
        !inRange(out.scaleBandwidthGain, 0.0f, 2.0f) || !inRange(out.coverageNeffLo, 0.0f, 6.0f) ||
        !inRange(out.coverageNeffHi, 0.0f, 6.0f) || out.coverageNeffHi < out.coverageNeffLo ||
        !inRange(out.coverageMassLo, 0.0f, 0.1f) || !inRange(out.coverageMassHi, 0.0f, 0.1f) ||
        out.coverageMassHi < out.coverageMassLo)
        return std::nullopt;
    if (!inRange(out.fallbackChromaGain, 0.0f, 8.0f) || !inRange(out.fallbackLumaGain, 0.0f, 8.0f)) return std::nullopt;
    if (count >= 25) {
        std::array<float, 6> merge{4.0f, 13.0f, 32.0f, -2.0f, 2.0f, 0.0f};
        std::copy_n(v.begin() + 23, std::min<std::size_t>(count - 23, merge.size()), merge.begin());
        if (!(merge[0] == 2.0f || merge[0] == 4.0f) ||
            !inRange(merge[1], 1.0f, 22.0f) || !(merge[2] == 16.0f || merge[2] == 32.0f) ||
            !inRange(merge[3], -4.0f, -1.0f) || !inRange(merge[4], 0.0f, 16.0f) || !inRange(merge[5], 0.0f, 3.0f))
            return std::nullopt;
        out.longFrameEv = merge[5];
        out.mergeAlgorithm = static_cast<std::uint32_t>(merge[0]);
        out.hdrplusStrength = merge[1];
        out.hdrplusTileSize = static_cast<std::uint32_t>(merge[2]);
        out.bracketEv = merge[3];
        out.bracketFrames = static_cast<std::uint32_t>(std::lround(merge[4]));
    }
    if (count >= 30) {
        const float detail = v[29];
        if (!(detail == 0.0f || detail == 1.0f || detail == 2.0f)) return std::nullopt;
        out.rextureDetailRestore = static_cast<std::uint32_t>(detail);
    }
    if (count >= 31) {
        const float mode = v[30];
        if (!(mode == 0.0f || mode == 1.0f || mode == 2.0f)) return std::nullopt;
        out.cpuAlignMode = static_cast<std::uint32_t>(mode);
    }
    if (count >= 34) {
        const std::array<float, 3> quality{v[31], v[32], v[33]};
        if (!std::all_of(quality.begin(), quality.end(), [](float q) { return q == 0.0f || q == 1.0f; })) return std::nullopt;
        out.rextureNarrowSearch = static_cast<std::uint32_t>(quality[0]);
        out.rextureHalfPyramid = static_cast<std::uint32_t>(quality[1]);
        out.rextureFitMotionCheck = static_cast<std::uint32_t>(quality[2]);
    }
    if (count >= 35) {
        const float mfsr = v[34];
        if (!(mfsr == 0.0f || mfsr == 1.0f)) return std::nullopt;
        out.mfsr = static_cast<std::uint32_t>(mfsr);
    }
    if (count >= 37) {
        const std::array<float, 2> options{v[35], v[36]};
        if (!(options[0] == 2.0f || options[0] == 3.0f || options[0] == 4.0f) || !(options[1] == 0.0f || options[1] == 1.0f))
            return std::nullopt;
        out.mfsrScaleX2 = static_cast<std::uint32_t>(options[0]);
        out.mfsrStrict = static_cast<std::uint32_t>(options[1]);
    }
    if (count >= 38) {
        const float motion = v[37];
        if (!(motion == 0.0f || motion == 1.0f || motion == 2.0f)) return std::nullopt;
        out.mfsrMotion = static_cast<std::uint32_t>(motion);
    }
    return out;
}

}  // namespace rawrcam::capture::multiframe
