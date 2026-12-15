#include "encoding/jpeg/CompositionJpegCrop.h"
#include <array>
#include <cassert>
#include <cmath>
#include <iostream>
#include <vector>

using namespace rawrcam::encoding::jpeg;

static bool same(CompositionJpegRect a, CompositionJpegRect b) {
    return a.left == b.left && a.top == b.top && a.width == b.width && a.height == b.height;
}

int main() {
    constexpr std::array<std::array<uint32_t, 2>, 7> aspects{{
        {0,0}, {3,2}, {5,4}, {1,1}, {16,9}, {239,100}, {65,24}
    }};
    // Synthetic dimensions include typical sensor resolutions, portrait,
    // small/odd dimensions and differing gain-map resolutions.
    constexpr std::array<std::array<uint32_t, 2>, 11> sizes{{
        {4000,3000}, {4080,3060}, {8000,6000}, {8192,6144},
        {11520,8640}, {16384,12288}, {6000,8000}, {8001,6003},
        {17,13}, {2,2}, {1,1}
    }};
    size_t cases = 0;
    for (auto s : sizes) for (auto a : aspects) {
        const uint32_t w=s[0], h=s[1];
        const auto aspect=aspectCrop(w,h,a[0],a[1]);
        for (int f=100; f<=200; ++f) {
            if (f>100 && f<105) continue;
            auto actual=framingJpegRect(w,h,a[0],a[1],f);
            // Reference: the two existing crops, but expressed in original coordinates.
            auto expected=compositionJpegRect(aspect.width,aspect.height,f);
            expected.left+=aspect.x; expected.top+=aspect.y;
            assert(same(actual,expected));
            assert(actual.width && actual.height);
            assert(actual.left+actual.width<=w && actual.top+actual.height<=h);
            if (f==100) assert(same(actual,{aspect.x,aspect.y,aspect.width,aspect.height}));
            if (!a[0]) assert(same(actual,compositionJpegRect(w,h,f)));
            for (auto m : {std::array<uint32_t,2>{w,h}, {w/2+1,h/2+1}, {1,1}}) {
                const auto map=compositionMapRect(actual,w,h,m[0],m[1]);
                assert(map.width && map.height && map.left+map.width<=m[0] && map.top+map.height<=m[1]);
                if (m[0]==w && m[1]==h) assert(same(actual,map));
            }
            ++cases;
        }
    }
    assert(same(framingJpegRect(8000,6000,16,9,150),{1333,1500,5333,3000}));
    assert(same(framingJpegRect(8000,6000,0,0,125),{800,600,6400,4800}));
    assert(same(framingJpegRect(8000,6000,0,0,104),{0,0,8000,6000}));
    // Verify that the strided source window equals the old packed crop pixels.
    std::vector<unsigned char> image(32*24*4);
    for (size_t i=0;i<image.size();++i) image[i]=static_cast<unsigned char>((i*17+i/13)%251);
    const auto c=framingJpegRect(32,24,16,9,150);
    auto oldPacked=cropPlanes(image.data(),32,24,1,{c.left,c.top,c.width,c.height});
    const auto* src=compositionPixels(image.data(),32,c);
    for (uint32_t y=0;y<c.height;++y)
        for (uint32_t x=0;x<c.width*4;++x)
            assert(src[y*32*4+x]==oldPacked[y*c.width*4+x]);
    std::cout << "PASS: " << cases << " framing cases, gain-map bounds, and stride checks\n";
}
