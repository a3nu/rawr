#pragma once
#include <functional>
#include <string>
#include "Reference.h"
namespace rawr::mfsr {
// Draws the photo from a burst whose colour and movement are known (aligned.tint, see makeTint): every sample gives up its
// colour and is then brightness, whichever colour it saw, and around each output place a plane is fitted through the
// samples of all frames, across detail narrowly and along it widely. The CPU (drawRow) and the GPU (DrawGpu) do the same.
//
// Output rows `first` to `last` and the part of the frames they need: `height` rows of each frame from its own `top`.
struct Band { int first{}, last{}, height{}; std::vector<int> top; };
Band bandOf(Size input,const Alignment& aligned,Scale scale,int first,int last);
// The samples of a band without their colour: input.w * band.height per frame, one frame after the other. Zero outside.
void fillBand(Size input,Bayer cfa,const Alignment& aligned,const Band& band,_Float16* light,unsigned threads=0);
// Row y of the output, within the band that `light` holds. False when the alignment does not fit.
bool drawRow(Size input,Bayer cfa,const Alignment& aligned,Scale scale,const Band& band,const _Float16* light,
             int y,std::span<Pixel> row);
bool drawable(Size input,Bayer cfa,const Alignment& aligned);

// Needs a dedicated current GLES 3.1 context. False from `draw`: some bands may have been delivered, discard them.
class DrawGpu {
    unsigned program=0;
    std::string error_;
public:
    DrawGpu();
    ~DrawGpu();
    DrawGpu(const DrawGpu&)=delete;
    DrawGpu& operator=(const DrawGpu&)=delete;
    bool ready() const {return program!=0;}
    const std::string& error() const {return error_;}
    // Receives whole rows `first` to `last`: red, green, blue and the frames that agree. False stops.
    using Sink=std::function<bool(int first,int last,const std::array<float,4>* rows)>;
    struct Stats { double fillMs{}, waitMs{}, sinkMs{}, totalMs{}; uint64_t bufferBytes{}; };
    bool draw(Size input,Bayer cfa,Scale scale,const Alignment& aligned,const Sink& sink,
              const std::atomic<bool>* cancel=nullptr,Stats* stats=nullptr);
};
}
