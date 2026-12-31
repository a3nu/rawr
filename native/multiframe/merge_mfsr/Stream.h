#pragma once
#include "Collector.h"
namespace rawr::mfsr {
// Consume ownership. The sink borrows one row until it returns. False cancels.
// Invoke after scale assessment. Do not retain copies of the batch elsewhere.
template<class Sink>
bool streamRows(Batch batch,Size size,Bayer phase,Scale scale,Blend blend,float noise,Sink&& sink) {
    Size out=outputSize(size,scale);
    auto& a=batch.alignment;
    if(!out.w || a.frames.size()!=batch.buffers.size()) return false;
    for(size_t i=0;i<a.frames.size();++i) {
        auto& b=batch.buffers[i];
        if(!b || a.frames[i].raw.data()!=b->data() || a.frames[i].raw.size()!=b->size()) return false;
    }
    std::vector<Pixel> row(out.w);
    for(int y=0;y<out.h;++y)
        if(!reconstructRow(size,phase,a.frames,scale,blend,noise,y,row,a.anchor) ||
           !sink(y,std::span<const Pixel>(row))) return false;
    return true;
}
}
