#include "encoding/dng/CompositionCropMetadata.h"
#include "encoding/jpeg/CompositionJpegCrop.h"
#include <array>
#include <cassert>
#include <cmath>
#include <iostream>
#include <utility>

using rawrcam::encoding::dng::compositionCropBounds;
using rawrcam::encoding::dng::compositionCropXmp;
using rawrcam::encoding::jpeg::framingJpegRect;
static bool near(double a, double b, double eps = 1e-12) {
    return std::abs(a-b) <= eps;
}
int main() {
    // Native and invalid inputs retain old behaviour. Equal aspect is a no-op.
    assert(!compositionCropBounds(8000, 6000, 0, 0, 100));
    assert(!compositionCropBounds(8000, 6000, 4, 3, 100));
    assert(!compositionCropBounds(0, 6000, 16, 9, 150));
    for (int f : {100, 104, 105, 127, 150, 200, 201}) {
        const auto old = compositionCropBounds(f);
        assert(compositionCropBounds(8000, 6000, 0, 0, f) == old);
        assert(compositionCropBounds(8000, 6000, 4, 3, f) == old);
        assert(compositionCropBounds(8000, 6000, 0, 9, f) == old);
        assert(compositionCropBounds(8000, 6000, 10001, 1, f) == old);
        assert(compositionCropBounds(8000, 6000, 1, 11, f) == old);
    }
    const auto wide = compositionCropBounds(8000, 6000, 16, 9, 150);
    assert(wide && near((*wide)[0], .25) && near((*wide)[1], 1./6.) &&
           near((*wide)[2], .75) && near((*wide)[3], 5./6.));
    const auto square = compositionCropBounds(8000, 6000, 1, 1, 100);
    assert(square && near((*square)[0], 0.) && near((*square)[1], .125) &&
           near((*square)[2], 1.) && near((*square)[3], .875));
    // Preserve attitude and use the same bounds in both metadata formats.
    const std::string existing = "<rdf:Description rdf:about=\"\" test:Attitude=\"42\"/>";
    const auto xmp = compositionCropXmp(*wide, existing);
    assert(xmp.find("test:Attitude=\"42\"") != std::string::npos);
    assert(xmp.find("crs:HasCrop=\"True\"") != std::string::npos);
    assert(xmp.find("crs:CropTop=\"0.250000000000\"") != std::string::npos);
    assert(xmp.find("crs:CropLeft=\"0.166666666667\"") != std::string::npos);
    assert(xmp.find("crs:CropBottom=\"0.750000000000\"") != std::string::npos);
    assert(xmp.find("crs:CropRight=\"0.833333333333\"") != std::string::npos);
    assert(xmp.find("crs:CropAngle=\"0\"") != std::string::npos);
    assert(compositionCropXmp(*wide, "").find("<?xpacket end=\"w\"?>") != std::string::npos);
    // Representative sizes (including padded/odd active areas), both stored orientations.
    const std::pair<uint32_t,uint32_t> sizes[] = {{4000,3000},{4080,3060},{8000,6000},
        {8160,6120},{11520,8640},{16320,12240},{8159,6117},{6000,4000},{4000,6000}};
    const std::pair<uint32_t,uint32_t> ratios[] = {{0,0},{4,3},{3,2},{5,4},{1,1},
        {16,9},{239,100},{65,24},{1,10},{10,1},{7,5},{2,3}};
    unsigned count = 0;
    for (auto [w,h] : sizes) for (auto [n,d] : ratios) for (int f=100; f<=200; ++f) {
        if (f>100 && f<105) continue;
        const auto b = compositionCropBounds(w,h,n,d,f).value_or(std::array<double,4>{0,0,1,1});
        assert(0<=b[0] && b[0]<b[2] && b[2]<=1);
        assert(0<=b[1] && b[1]<b[3] && b[3]<=1);
        assert(near(b[0]+b[2],1) && near(b[1]+b[3],1));
        const double cw=(b[3]-b[1])*w, ch=(b[2]-b[0])*h;
        assert(near(cw/ch, n&&d ? double(n)/d : double(w)/h));
        const auto jpeg = framingJpegRect(w,h,n,d,f);
        // JPEG rounds both stages; DNG retains continuous geometry. Each edge
        // should agree to within a few pixels, even with odd active dimensions.
        assert(near(b[1]*w,jpeg.left,4));
        assert(near(b[0]*h,jpeg.top,4));
        assert(near(b[3]*w,jpeg.left+jpeg.width,4));
        assert(near(b[2]*h,jpeg.top+jpeg.height,4));
        ++count;
    }
    std::cout << "PASS: " << count << " DNG/JPEG geometry cases plus metadata and legacy checks\n";
}
