#pragma once
#include "Reference.h"
#include <cmath>
namespace rawr::mfsr {
struct Plane {
    int w,h;
    std::vector<float> data;
    Plane(int width,int height):w(width),h(height),data(size_t(w)*h) {}
    float operator()(int x,int y) const { return data[size_t(y)*w+x]; }
    float sample(float x,float y) const {
        int i=int(x),j=int(y);
        return std::lerp(std::lerp((*this)(i,j), (*this)(i+1,j), x-i),
                         std::lerp((*this)(i,j+1), (*this)(i+1,j+1), x-i), y-j);
    }
};
using Pyramid=std::vector<Plane>;
struct PyramidBackend {
    virtual bool build(Size,Bayer,const Frame&,Pyramid&)=0;
    virtual ~PyramidBackend()=default;
};
Pyramid makePyramid(Size,Bayer,const Frame&,PyramidBackend* device=nullptr);
}
