#include "encoding/FramingGeometry.h"
#include "encoding/jpeg/CompositionJpegCrop.h"
#include <array>
#include <cassert>
#include <cmath>
#include <iostream>
using namespace rawrcam::encoding;
int main() {
    constexpr std::array<std::array<uint32_t, 2>, 7> aspects{{{0,0},{3,2},{5,4},{1,1},{16,9},{239,100},{65,24}}};
    constexpr std::array<std::array<uint32_t, 2>, 8> sizes{{{4000,3000},{4080,3060},{8000,6000},{8192,6144},{11520,8640},{16384,12288},{6000,8000},{8001,6003}}};
    unsigned cases = 0;
    for (auto s : sizes) for (auto a : aspects) for (int f=100; f<=200; ++f) {
        if (f>100 && f<105) continue;
        const auto w=s[0], h=s[1];
        const auto n=normalizedFramingRect(w,h,a[0],a[1],f);
        const auto p=jpeg::framingJpegRect(w,h,a[0],a[1],f);
        assert(n.left>=0 && n.top>=0 && n.right<=1 && n.bottom<=1);
        assert(std::abs(n.left+n.right-1)<1e-12 && std::abs(n.top+n.bottom-1)<1e-12);
        assert(std::abs(n.left*w-p.left)<=4 && std::abs(n.top*h-p.top)<=4);
        assert(std::abs(n.right*w-(p.left+p.width))<=4 && std::abs(n.bottom*h-(p.top+p.height))<=4);
        const double expected=a[0] ? double(a[0])/a[1] : double(w)/h;
        assert(std::abs((n.right-n.left)*w/((n.bottom-n.top)*h)-expected)<1e-12);
        ++cases;
    }
    const auto r=normalizedFramingRect(8000,6000,16,9,150);
    assert(std::abs(r.left-1.0/6)<1e-12 && std::abs(r.top-.25)<1e-12);
    const auto full=normalizedFramingRect(8000,6000,0,0,104);
    assert(full.left==0 && full.top==0 && full.right==1 && full.bottom==1);
    std::cout << "PASS: " << cases << " continuous/pixel geometry contract cases\n";
}
