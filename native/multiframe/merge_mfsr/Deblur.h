#pragma once
#include "Reference.h"
#include <array>
namespace rawr::mfsr {
// Undoes the merge's own blur. Averaging samples around an output position costs fine detail contrast: measured against
// known scenes, the loss is that of a Gaussian of .32 photosites plus the photosite's own width against the output
// pixel's, on every scene and mosaic tried (tools/frame_sr/resolution). This is its regularised inverse on brightness.
// It brings detail back to its true contrast and no further; lens blur stays. Where a neighbourhood holds no more
// than the noise expected there, nothing changes.
class Deblur {
public:
    static constexpr int radius=4, window=2, border=radius+window; // input needed around the processed block
    explicit Deblur(Scale scale);
    // y: brightness of (w+2*border) x (h+2*border) pixels, tightly packed. noise: per pixel of the w x h block, the
    // variance of one sample there over the frames that agree. change: w x h, to add to every colour.
    void run(const float* y,int w,int h,const float* noise,float* change) const;
private:
    std::array<std::array<float,radius+1>,radius+1> taps_{}; // one quadrant, less the identity
    float gate_{};
};
}
