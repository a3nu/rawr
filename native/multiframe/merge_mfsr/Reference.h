#pragma once
#include "Noise.h"
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace rawr::mfsr {
inline constexpr size_t minFrames=4, maxFrames=32;
enum class Blend { Blur, Freeze, Remove };
enum class Scale { Native, OneAndHalf, Double };
enum class Bayer { RGGB, GRBG, GBRG, BGGR };
using RGB = std::array<float, 3>;
struct Offset { float x{}, y{}; };
struct Mesh {
    int columns{}, rows{};
    std::vector<Offset> residual;
    Offset at(float x, float y) const;
};
struct Frame {
    // Black-subtracted, exposure-normalized linear Bayer. No white balance or tone curve.
    std::span<const float> raw;
    float dx = 0, dy = 0; // reference coordinate + offset = source coordinate
    float quality = 1;     // zero excludes a globally unusable frame
    Mesh mesh{};
    float sharpness=1; // relative, never used to discard a frame
    Noise noise{};
};
struct Pixel {
    RGB linear{};
    float support{}; // sum of temporal weights, before spatial reconstruction
    bool uncertain{}; // Remove found no strict majority and used the anchor
    float diversity{}; // 0 means no usable subpixel phase diversity
};
struct Size { int w, h; };
// The optical field of view BEFORE an in-sensor crop. If the supplied
// equivalent already includes this crop, pass rawZoom=1. Never pass a
// composition crop, output scale or UI zoom. fullRaw is only for cropped ROIs.
struct Geometry {
    float equivalentMm{};
    float rawZoom=1;
    Size fullRaw{};
};
double focalPixels(Size input, Geometry geometry);
int searchRadius(Size input, Geometry geometry, int pyramidStride, Size guide);
// On success, offsets and bounded local corrections are relative to the returned anchor.
// A rejected frame has zero quality. Input spans must outlive the result.
struct Alignment { std::vector<Frame> frames; size_t anchor{}; };
struct Decision { Scale scale=Scale::Native; size_t usable{}; float effective{},coverage{}; };
// Call before outputSize; benchmarks may explicitly force a scale for comparison.
Decision assess(const Alignment& aligned, Scale requested);
// Frames register independently on up to `threads` threads (0 picks from the CPU, at most 6);
// the result does not depend on the count. A set `cancel` returns false and publishes nothing.
bool alignBurst(Size input, Bayer cfa, std::span<const Frame> frames, Alignment& result,
                size_t preferred = 0, Geometry geometry = {},
                const std::atomic<bool>* cancel = nullptr, unsigned threads = 0);
bool eligible(Size input);
Size outputSize(Size input, Scale scale);
// Small host fixtures bypass the camera size policy. Caller supplies an output row.
// Frames are chronological. Anchor is a preferred index, falling back to first usable.
// sigma is the estimated standard deviation in normalized linear units.
// Previous keeps the Stage 6.5 ISO implementation for paired testing.
enum class Pooling { Previous, Adaptive, NarrowTrial, TextureTrial, ColourTrial };
bool reconstructRow(Size input, Bayer cfa, std::span<const Frame> frames, Scale scale,
                    Blend mode, float sigma, int y, std::span<Pixel> row, size_t anchor = 0,
                    Pooling pooling = Pooling::Adaptive);
}
