#pragma once
#include "Reference.h"
#include <span>
namespace rawr::mfsr {
// The sensor clips its colours together, white balance then sets them apart: the edge of a blown highlight would lie in a
// different place in each colour, and a merge that shares detail between the colours draws coloured dots along it. Around
// clipped places every colour therefore reaches white at the same level during the merge, the lowest one: above the knee
// its range is squeezed into what is left. Undone in the result, so nothing the sensor recorded above it is lost. Bright
// places that are not clipped stay as they are.
class Shoulder {
    static constexpr int cell=4;
    std::array<float,3> slope{};
    float knee=0;
    int columns=0,rows=0;
    std::vector<float> near; // 1 at clipped places, falling to 0 around them; empty: nothing is clipped
    float at(float x,float y) const;
public:
    static constexpr float start=.7f; // of the common white
    // `clip`: where each colour clips after white balance. The frames are the aligned ones.
    void find(Size size,Bayer phase,const std::array<float,3>& clip,std::span<const Frame> frames);
    // The samples of `frame`, which are `raw`.
    void press(Size size,Bayer phase,const Frame& frame,std::span<float> raw,unsigned threads=0) const;
    // A merged value of colour c at a position of the anchor.
    float restore(int c,float x,float y,float v) const {
        return v<=knee || near.empty() ? v : knee+(v-knee)/(1+at(x,y)*(slope[c]-1));
    }
    bool empty() const { return near.empty(); }
};
}
