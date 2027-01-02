#pragma once
#include "imaging/RawSnapshot.h"
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

namespace rawr::mfsr { struct FreezeStats; }
namespace rawrcam::frame_sr {
enum class Status { Ok, Invalid, Cancelled, Failed };
// What the burst gave the reconstruction. Every level gives the whole view at the same size.
enum class Support {
    Full,     // enough frames and sub-pixel movement for the scale
    Limited,  // four or more frames, but too little movement for all of the scale's detail
    Few,      // two or three frames
    Single,   // the reference alone
};
// What becomes of things that move during the burst.
enum class Motion {
    Freeze,  // as the reference frame shows them
    Blur,    // trails, as in one long exposure; what keeps still stays sharp
    Remove,  // gone where most frames show what is behind them
};
struct Request {
    // Caller must verify same lens, mosaic and exposure group.
    std::vector<const imaging::RawSnapshot*> frames;
    // Alternative to `frames` that keeps one RAW16 frame resident: `loadCount` frames, returned
    // by `load` one at a time. A pointer is valid until the next call; null skips that frame.
    std::function<const imaging::RawSnapshot*(std::size_t)> load;
    std::size_t loadCount = 0;
    // Per frame: the reference's exposure over this frame's, within 6% of 1. Empty: all are exposed alike.
    std::vector<float> gains;
    // R, G, B factors that make a grey surface equal in all three, green 1. The kernel shares fine detail between the
    // colours, so without them every edge is tinted (green, where red and blue are the weaker channels). Divided out
    // of the output again.
    std::array<float, 3> balance{1, 1, 1};
    std::size_t preferred = 0; // reference to use when it is usable
    // Image area inside the frame, all of which is reconstructed. Zero size is the whole frame.
    unsigned areaLeft = 0, areaTop = 0, areaWidth = 0, areaHeight = 0;
    // Output codes are sensor codes times this; scale black and white by it too.
    float codeScale = 1.0f;
    unsigned cfa = 0;
    bool quad = false; // every colour filter covers 2x2 photosites; cfa is their order, and the output's
    unsigned scaleX2 = 4; // 2, 3, 4: output 1x, 1.5x, 2x the image area's width and height
    float equivalentMm = 0;
    bool knownMosaic = false; // the caller checked that cfa and quad describe the samples
    bool linearRgb = false; // three colours per pixel instead of the CFA's one
    // Undo the blur of the merge itself (Deblur.h). Needs linearRgb.
    bool deblur = false;
    Motion motion = Motion::Freeze;
    bool strict = false;    // leave soft frames out when enough sharp ones remain
    const std::atomic<bool>* cancel = nullptr;
    // Caller owns a dedicated current GLES 3.1 context. If the GPU gives up, the CPU takes over
    // after `beforeCpu` (much slower).
    bool useGles = false;
    std::function<void()> beforeCpu;
    unsigned glesVariant = 0; // rawr::mfsr::FreezeVariant flags, 0 is the control
    rawr::mfsr::FreezeStats* glesStats = nullptr; // optional, filled on success
};
struct Result {
    unsigned width{}, height{};
    unsigned left{}, top{}, cropWidth{}, cropHeight{}; // sensor pixels covered
    unsigned usable{}, reference{}; // reference: an index into the request's frames
    unsigned blurred{}; // frames left out as clearly less sharp than the others
    Support support = Support::Full;
    Motion motion = Motion::Freeze; // Blur and Remove need three frames that agree
    bool cpu = false; // reconstructed without the GPU
    float coverage{};
    // Wall time per phase. Conversion is inside renderMs, except with kFreezeCfaOutput.
    float prepareMs{}, alignMs{}, colourMs{}, renderMs{}, convertMs{}, deblurMs{};
    // 16-bit codes, sensor black/white times Request::codeScale. The reference's CFA, or with
    // linearRgb R, G, B per pixel, where green's black is the mean of the two green sites.
    // The caller must transform crop, lens shading and distortion metadata.
    std::vector<std::uint8_t> pixels;
};
Status merge(const Request& request, Result& output) noexcept;
}
