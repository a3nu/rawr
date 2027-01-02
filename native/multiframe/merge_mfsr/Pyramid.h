#pragma once
#include "Reference.h"
#include <algorithm>
#include <cmath>
namespace rawr::mfsr {
struct Plane {
    int w,h;
    std::vector<float> data;
    Plane(int width,int height):w(width),h(height),data(size_t(w)*h) {}
    float operator()(int x,int y) const { return data[size_t(y)*w+x]; }
    float sample(float x,float y) const {
        // Callers decide what a place outside means; here it only must never read outside. Also not for a NaN.
        x=x>0?std::min(x,w-1.f):0; y=y>0?std::min(y,h-1.f):0;
        const int i=int(x),j=int(y),r=i+1<w?i+1:i,d=j+1<h?j+1:j;
        return std::lerp(std::lerp((*this)(i,j), (*this)(r,j), x-i),
                         std::lerp((*this)(i,d), (*this)(r,d), x-i), y-j);
    }
};
using Pyramid=std::vector<Plane>;
struct PyramidBackend {
    virtual bool build(Size,Bayer,const Frame&,Pyramid&)=0;
    virtual ~PyramidBackend()=default;
};
Pyramid makePyramid(Size,Bayer,const Frame&,PyramidBackend* device=nullptr);
}
