#include "geometry/CompositionPreviewGeometry.h"
#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>

using namespace rawrcam::geometry;
static bool near(double a, double b, double tolerance = 2e-5) { return std::abs(a - b) < tolerance; }

int main() {
    unsigned cases = 0;
    const uint32_t sizes[][2] = {{2048,1536},{2040,1532},{8176,6128},{6128,8176},{4096,3072}};
    const uint32_t ratios[][2] = {{0,0},{4,3},{3,2},{1,1},{16,9},{65,24},{5,7},{7,5},{1,4},{4,1}};
    for (const auto& s : sizes) {
        const SourceCropRect bases[] = {{}, {3,7,s[0]-12,s[1]-35,true}};
        for (const auto& b : bases) for (const auto& a : ratios) for (int f = 100; f <= 200; ++f) {
            if (f > 100 && f < 105) continue;
            const auto c = compositionPreviewCrop(s[0],s[1],b,a[0],a[1],f);
            assert(c);
            const auto base = b.enabled ? b : SourceCropRect{0,0,s[0],s[1],true};
            const auto crop = c->enabled ? *c : base;
            assert(crop.w && crop.h && crop.x >= base.x && crop.y >= base.y);
            assert(crop.x + crop.w <= base.x + base.w && crop.y + crop.h <= base.y + base.h);
            const auto expected = rawrcam::encoding::normalizedFramingRect(base.w,base.h,a[0],a[1],f);
            assert(std::abs(double(crop.x-base.x) - expected.left*base.w) <= .500001);
            assert(std::abs(double(crop.y-base.y) - expected.top*base.h) <= .500001);
            assert(std::abs(double(crop.x+crop.w-base.x) - expected.right*base.w) <= .500001);
            assert(std::abs(double(crop.y+crop.h-base.y) - expected.bottom*base.h) <= .500001);
            for (int rot : {0,90,180,270}) for (uint32_t mirror=0;mirror<4;++mirror) {
                CompositionPreviewGeometry ovf{s[0],s[1],1080,1440,rot,b,mirror,{}};
                auto evf=ovf; evf.crop=*c;
                // Pick inside the nested window and map through EVF -> sensor -> OVF -> sensor -> EVF.
                for (float dx : {.46f,.5f,.54f}) for (float dy : {.46f,.5f,.54f}) {
                    const auto p=evf.displayToSensor({dx,dy});
                    assert(p);
                    const auto q=ovf.sensorToDisplay(*p); assert(q);
                    const auto p2=ovf.displayToSensor(*q); assert(p2);
                    assert(near(p->x,p2->x) && near(p->y,p2->y));
                    const auto q2=evf.sensorToDisplay(*p2); assert(q2);
                    assert(near(q2->x,dx) && near(q2->y,dy));
                    ++cases;
                }
            }
        }
    }
    // A target outside the selected composition remains a valid OVF target.
    CompositionPreviewGeometry ovf{2048,1536,1440,1920,90,{},0,{}};
    auto evf=ovf; evf.crop=*compositionPreviewCrop(2048,1536,{},1,1,150);
    const NormalizedPoint outside{.1f,.1f};
    assert(ovf.sensorToDisplay(outside)); assert(!evf.sensorToDisplay(outside));
    assert(!evf.displayToSensor({.5f,.02f})); // square in a portrait surface
    assert(!evf.displayToSensor({std::numeric_limits<float>::quiet_NaN(),.5f}));
    assert(!compositionPreviewCrop(0,1536,{},1,1,150));
    assert(!compositionPreviewCrop(2048,1536,{1,0,2048,1536,true},1,1,150));
    assert(!compositionPreviewCrop(2048,1536,{},1,0,150));
    assert(!compositionPreviewCrop(2048,1536,{},1,1,101));
    // Non-trivial warp with unchanged calibration across mode changes.
    LensDistortionModel lens{2048,1536,1500,1500,1023.5,767.5,{-.12,.025,.002,-.001,0,0,0,0},1.04};
    for (int rot : {0,90,180,270}) for (uint32_t mirror=0;mirror<4;++mirror) {
        ovf.rotationDegrees=rot; ovf.mirror=mirror; ovf.warp=lens;
        evf=ovf; evf.crop=*compositionPreviewCrop(2048,1536,{},16,9,200);
        for (float x : {.43f,.5f,.57f}) for (float y : {.43f,.5f,.57f}) {
            auto p=evf.displayToSensor({x,y}); assert(p);
            auto q=ovf.sensorToDisplay(*p); assert(q);
            auto p2=ovf.displayToSensor(*q); assert(p2);
            auto q2=evf.sensorToDisplay(*p2); assert(q2);
            assert(near(q2->x,x) && near(q2->y,y));
            ++cases;
        }
    }
    std::cout << "PASS: " << cases << " composition preview round trips\n";
}
