#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include "Reference.h"
namespace rawr::mfsr {

// Each flag is one experiment against the control (0). See STAGE20.md.
enum FreezeVariant : unsigned {
    kFreezeControl = 0,
    kFreezeReuseBuffers = 1,  // allocate once, update in place
    kFreezeCfaOutput = 2,     // read back only the channel the CFA site keeps
    kFreezeCompactTap = 4,    // FP32 intermediates, 64 bytes instead of 80
    kFreezeMixedTap = 8,      // FP32 guide, FP16 others, 48 bytes; not bit exact
    kFreezeAsyncReadback = 16,// up to three tiles in flight; implies reuse
    kFreezeSmallTiles = 32,   // 64x32 tiles instead of 128x64
    kFreezeQuad = 64,         // input with 2x2 photosites per colour filter (Bayer::Quad...)
    kFreezeTint = 128,        // colour from the alignment's Tint instead of a local average
    kFreezeAllVariants = 255
};

// Milliseconds are host wall time. submit is command recording only; wait is
// the time blocked until the GPU finished. With tiles in flight they overlap.
struct FreezeStats {
    double compileMs{}, packMs{}, uploadMs{}, submitMs{}, waitMs{}, readbackMs{}, checkMs{}, totalMs{};
    uint64_t tiles{}, uploadBytes{}, tapBytes{}, readbackBytes{}, peakBufferBytes{};
};

// Dedicated current GLES 3.1 context, SSBO bindings 0..3.
// Return false to discard the entire candidate and use CPU reconstruction.
class Freeze {
    unsigned program=0, variant_=0;
    double compileMs=0;
    std::string error_;
public:
    // Receives a finished w x h tile at x, y; rows are tightly packed. False stops the reconstruction.
    template<class T> using Sink=std::function<bool(int x,int y,int w,int h,const T* tile)>;
private:
    template<class T>
    bool run(Size,Bayer,Scale,const Alignment&,const Sink<T>&,const std::atomic<bool>*,FreezeStats*);
    template<class T>
    bool whole(Size,Bayer,Scale,const Alignment&,std::vector<T>&,const std::atomic<bool>*,FreezeStats*);
public:
    explicit Freeze(unsigned variant=kFreezeControl);
    ~Freeze();
    Freeze(const Freeze&)=delete;
    Freeze& operator=(const Freeze&)=delete;
    bool ready() const {return program!=0;}
    unsigned variant() const {return variant_;}
    // Driver compile or link log when ready() is false.
    const std::string& error() const {return error_;}
    // RGB and support per output pixel. Not available with kFreezeCfaOutput.
    bool render(Size,Bayer,Scale,const Alignment&,std::vector<std::array<float,4>>& output,
                const std::atomic<bool>* cancel=nullptr,FreezeStats* stats=nullptr);
    // The same a tile at a time, without a copy of the whole output. When it returns false, some tiles may
    // already have been delivered: discard them.
    bool renderTiles(Size,Bayer,Scale,const Alignment&,const Sink<std::array<float,4>>& sink,
                     const std::atomic<bool>* cancel=nullptr,FreezeStats* stats=nullptr);
    // One linear value per output CFA site. Requires kFreezeCfaOutput.
    bool renderCfa(Size,Bayer,Scale,const Alignment&,std::vector<float>& output,
                   const std::atomic<bool>* cancel=nullptr,FreezeStats* stats=nullptr);
};
}
