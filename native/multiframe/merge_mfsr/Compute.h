#pragma once
#include "Pyramid.h"
namespace rawr::mfsr {
// One dedicated, current GLES 3.1 context on the calling thread. Destroy
// before unbinding. Uses SSBO slots 0 and 1. No camera buffer ownership.
class Compute final:public PyramidBackend {
    unsigned program=0;
public:
    Compute();
    Compute(const Compute&)=delete;
    Compute& operator=(const Compute&)=delete;
    ~Compute() override;
    bool build(Size,Bayer,const Frame&,Pyramid&) override;
};
}
