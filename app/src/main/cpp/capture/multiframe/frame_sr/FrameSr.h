#pragma once
#include "imaging/RawSnapshot.h"
#include <atomic>
#include <cstdint>
#include <vector>

namespace rawr::mfsr { struct FreezeStats; }
namespace rawrcam::frame_sr {
enum class Status { Ok, Invalid, LowSupport, Cancelled, Failed };
struct Request {
    // Caller must verify same lens, ordinary Bayer layout and exposure group.
    std::vector<const imaging::RawSnapshot*> frames;
    unsigned cfa = 0;
    unsigned scaleX2 = 4; // 2, 3, 4 correspond to 1x, 1.5x, 2x
    float equivalentMm = 0;
    bool ordinaryBayer = false;
    const std::atomic<bool>* cancel = nullptr;
    bool useGles = false; // caller owns a dedicated current GLES 3.1 context
    unsigned glesVariant = 0; // rawr::mfsr::FreezeVariant flags, 0 is the control
    rawr::mfsr::FreezeStats* glesStats = nullptr; // optional, filled on success
};
struct Result {
    unsigned width{}, height{}, left{}, top{}, cropWidth{}, cropHeight{};
    unsigned usable{}, reference{};
    float coverage{};
    // Wall time per phase. The CPU path reports conversion inside renderMs.
    float prepareMs{}, alignMs{}, renderMs{}, convertMs{};
    // Same CFA and sensor black/white codes as the reference.
    // The caller must transform crop, lens shading and distortion metadata.
    std::vector<std::uint8_t> pixels;
};
Status merge(const Request& request, Result& output) noexcept;
}
