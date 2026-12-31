#pragma once
#include <atomic>
#include "Reference.h"
namespace rawr::mfsr {
// Dedicated current GLES 3.1 context, SSBO bindings 0..3.
// Return false to discard the entire candidate and use CPU reconstruction.
class Freeze {
    unsigned program=0;
public:
    Freeze();
    ~Freeze();
    Freeze(const Freeze&)=delete;
    Freeze& operator=(const Freeze&)=delete;
    bool ready() const {return program!=0;}
    bool render(Size,Bayer,Scale,const Alignment&,std::vector<std::array<float,4>>& output,const std::atomic<bool>* cancel=nullptr);
};
}
