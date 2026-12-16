#include "geometry/CompositionPreviewGeometry.h"

#include <cassert>
#include <cmath>
#include <iostream>

using namespace rawrcam::geometry;

static bool same(const SourceCropRect& a, const SourceCropRect& b) {
    return a.enabled == b.enabled && a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}

int main() {
    constexpr uint32_t w = 2048, h = 1536;
    const SourceCropRect full{}, padded{12, 6, 2028, 1500, true};
    unsigned cases = 0;
    for (const auto& base : {full, padded}) {
        assert(same(resolveCompositionPreviewCrop(w, h, base, {}, true), base));
        assert(same(resolveCompositionPreviewCrop(w, h, base, {true, 0, 0, 100}, true), base));
        assert(same(resolveCompositionPreviewCrop(w, h, base, {true, 1, 0, 150}, true), base));
        assert(same(resolveCompositionPreviewCrop(w, h, base, {true, 1, 1, 101}, true), base));
        for (const auto req : {CompositionPreviewRequest{true, 0, 0, 150},
                               CompositionPreviewRequest{true, 1, 1, 100},
                               CompositionPreviewRequest{true, 65, 24, 200}}) {
            // Non-photo path ignores the entire request, even when enabled.
            assert(same(resolveCompositionPreviewCrop(w, h, base, req, false), base));
            auto crop = resolveCompositionPreviewCrop(w, h, base, req, true);
            auto expected = compositionPreviewCrop(w, h, base, req.aspectNum, req.aspectDen, req.factor100);
            assert(expected && same(crop, *expected));
            // Both modes keep precisely the same distortion model and mirror.
            LensDistortionModel lens{w,h,1500,1500,1023.5,767.5,{-.12,.025,.002,-.001,0,0,0,0},1.04};
            for (int rot : {0,90,180,270}) for (uint32_t mirror=0;mirror<4;++mirror) {
                const CompositionPreviewGeometry ovf{w,h,1080,1440,rot,base,mirror,lens};
                auto evf = ovf;
                evf.crop = crop;
                evf.compositionEvf = true;
                const float expectedAspect = (rot % 180 == 0) ? float(crop.w)/crop.h : float(crop.h)/crop.w;
                assert(std::abs(evf.fittedImageAspect() - expectedAspect) < 1e-6f);
                assert(!ovf.compositionEvf && ovf.fittedImageAspect() > 0.f);
                for (float x : {.46f,.5f,.54f}) for (float y : {.46f,.5f,.54f}) {
                    const auto sensor = evf.displayToSensor({x,y}); assert(sensor);
                    const auto ovfDisplay = ovf.sensorToDisplay(*sensor); assert(ovfDisplay);
                    const auto sensorAgain = ovf.displayToSensor(*ovfDisplay); assert(sensorAgain);
                    const auto evfDisplay = evf.sensorToDisplay(*sensorAgain); assert(evfDisplay);
                    assert(std::abs(evfDisplay->x - x) < 2e-5 && std::abs(evfDisplay->y - y) < 2e-5);
                    ++cases;
                }
            }
        }
    }
    std::cout << "PASS: " << cases << " composition preview request round trips and bypass checks\n";
}
