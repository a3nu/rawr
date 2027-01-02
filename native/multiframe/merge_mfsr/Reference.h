#pragma once
#include "Noise.h"
#include <algorithm>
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
// Colour order of the input. The Quad values are the same four orders with every colour filter covering 2x2 photosites,
// read as the sensor delivers them (not remosaiced). Output mosaics are ordinary Bayer in the same order either way.
enum class Bayer { RGGB, GRBG, GBRG, BGGR, QuadRGGB, QuadGRBG, QuadGBRG, QuadBGGR };
constexpr int cfaOrder(Bayer b) { return int(b)&3; }
constexpr int cfaShift(Bayer b) { return int(b)>>2; } // 0: one photosite per filter, 1: 2x2
// Position in the 2x2 group of filters, raster order: the index of Noise and of black levels.
constexpr int cfaSite(Bayer b,int x,int y) { const int s=cfaShift(b); return ((y>>s)&1)*2+((x>>s)&1); }
constexpr int cfaColour(Bayer b,int x,int y) { const int i=cfaSite(b,x,y)^cfaOrder(b); return (i>>1)+(i&1); }
// Reach of the sampling kernels. Same-colour filters of a quad sensor are four photosites apart, so the two guides
// that separate colour from brightness look further; the one that draws the detail does not.
inline constexpr int maxSide=7;
struct Reach {
    float broad=.18f, gradient=.021f; // guide falloff per squared photosite, and its slope normalisation
    float near=1.5f; int around=1;    // local colour falloff, and photosites it reads beyond the nearest
    float narrow=3.125f, cut=10;      // plain average: falloff, and squared distance where it ends (below 16)
    int side=5;                       // the guides read this many photosites beyond the nearest, at most maxSide
};
constexpr Reach reachOf(Bayer b) { return cfaShift(b) ? Reach{.05f,.0016f,.9f,2,1.5f,13,7} : Reach{}; }
using RGB = std::array<float, 3>;
struct Offset { float x{}, y{}; };
struct Mesh {
    static constexpr int pitch=16;   // photosites
    static constexpr float reach=10; // largest correction along either axis
    int columns{}, rows{};
    std::vector<Offset> residual;
    Offset at(float x, float y) const;
};
// What a frame may add, per 4x4 photosites of the anchor, 255 all of it: where it shows what the anchor shows (Freeze), or
// what most frames show (Remove and Blur, and then for the anchor too). The colour map and the kernel follow it alike: a place they
// judged differently would get the colours of one moment and the brightness of another. Empty: everything.
struct Steady {
    static constexpr int cell=4;
    int columns{}, rows{};
    std::vector<uint8_t> same;
    bool empty() const { return same.empty(); }
    float at(float x, float y) const; // between the cells' centres
};
struct Frame {
    // Black-subtracted, exposure-normalized linear Bayer. No white balance or tone curve.
    std::span<const float> raw;
    float dx = 0, dy = 0; // reference coordinate + offset = source coordinate
    float quality = 1;     // zero excludes a globally unusable frame
    Mesh mesh{};
    float sharpness=1; // relative, never used to discard a frame
    Noise noise{};
    Steady steady{};
    std::vector<float> view{}; // brightness per cell of Steady in the anchor's geometry, NaN outside; for reveal()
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
// What the whole burst says about every place of the anchor, see Tint.h: the colour, and what the drawing of the detail
// has to know. Everything but `rb` changes slowly and is read between its nodes.
struct Tint {
    static constexpr float step=1/4096.f;
    int w{}, h{};
    // Colour less brightness at every photosite: red and blue in steps; .25 red + .5 green + .25 blue is zero.
    std::vector<int16_t> rb;
    // One per two by two photosites, in the middle of them.
    struct Node {
        _Float16 light,        // average brightness around it
                 gx,gy,        // and its slope, per photosite
                 spread,       // radius of the kernel, in photosites
                 sigma,        // noise left after the merge
                 flat;         // share of the average in the result, where nothing stands out from the noise
    };
    static constexpr int pitch=2;
    int columns{}, rows{};
    std::vector<Node> nodes;
    // What each frame adds, 0 to 255 per cell of Steady: Steady together with whether its colours agree. As many as frames.
    std::vector<Steady> votes;
    // Blend::Blur only, per eight by eight photosites: the average of all frames less `share` times that of the voting
    // ones, and the share.
    static constexpr int trailPitch=8;
    std::vector<std::array<float,4>> trail;
    bool empty() const { return rb.empty(); }
    RGB at(float x, float y) const;
};
// A quad sensor with one lens over each 2x2 block: out of focus its photosites look past each other, the right ones to one
// side and the left ones to the other, likewise the lower and upper ones. How far each looks from where it lies, in
// photosites: a right or lower one by `at`, a left or upper one by as much the other way. The blur is the scene's, so one
// map serves every frame. Measured from the photo; empty on other sensors and where everything is in focus.
struct Halves {
    static constexpr int pitch=16;
    static constexpr float reach=2;
    int columns{}, rows{};
    std::vector<Offset> shift;
    bool empty() const { return shift.empty(); }
    Offset at(float x, float y) const;
};
// How far from where they lie red and blue photosites look, against green ones: the lens's colour fringes, see Fringe.h.
struct Fringe {
    static constexpr float reach=3;
    struct One { float x{}, y{}, grow{}; } red{}, blue{};
    float x{}, y{}; // centre of the magnification
    bool any=false;
    Offset at(int colour, float px, float py) const {
        if(!any || colour==1) return {};
        const One& o=colour ? blue : red;
        return {std::clamp(o.x+o.grow*(px-x),-reach,reach),std::clamp(o.y+o.grow*(py-y),-reach,reach)};
    }
};
struct Alignment { std::vector<Frame> frames; size_t anchor{}; Tint tint{}; Blend blend=Blend::Freeze; Halves halves{}; Fringe fringe{}; };
struct Decision { Scale scale=Scale::Native; size_t usable{}; float effective{},coverage{}; };
// Call before outputSize; benchmarks may explicitly force a scale for comparison.
Decision assess(const Alignment& aligned, Scale requested);
// Frames register independently on up to `threads` threads (0 picks from the CPU, at most 6);
// the result does not depend on the count. A set `cancel` returns false and publishes nothing.
bool alignBurst(Size input, Bayer cfa, std::span<const Frame> frames, Alignment& result,
                size_t preferred = 0, Geometry geometry = {},
                const std::atomic<bool>* cancel = nullptr, unsigned threads = 0, Blend blend = Blend::Freeze);
// Blend::Remove and Blend::Blur, once the frames to use are settled: finds what most of them show at each place, and lets only those
// add there (Blur then adds the trails of the others). Something that stays put for more than half of the frames counts as part of the scene.
// With fewer than three frames there is no majority: the blend becomes Freeze.
void reveal(Size input, Alignment& aligned);
// Leaves out frames less sharp than `below`, the softest first, while more than `keep` remain. Returns how many.
size_t dropSoft(Alignment& aligned, float below, size_t keep);
bool eligible(Size input);
Size outputSize(Size input, Scale scale);
// Small host fixtures bypass the camera size policy. Caller supplies an output row.
// Frames are chronological. Anchor is a preferred index, falling back to first usable.
// sigma is the estimated standard deviation in normalized linear units.
// Previous keeps the Stage 6.5 ISO implementation for paired testing.
enum class Pooling { Previous, Adaptive, NarrowTrial, TextureTrial, ColourTrial };
bool reconstructRow(Size input, Bayer cfa, std::span<const Frame> frames, Scale scale,
                    Blend mode, float sigma, int y, std::span<Pixel> row, size_t anchor = 0,
                    Pooling pooling = Pooling::Adaptive, const Tint* tint = nullptr, const Halves* halves = nullptr);
}
