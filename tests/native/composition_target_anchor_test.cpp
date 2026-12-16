#include "camera/CameraFocusControls.h"
#include "geometry/CompositionPreviewGeometry.h"
#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>

using namespace rawrcam::camera;
using namespace rawrcam::geometry;

int main() {
    CameraControlState state;
    state.capabilities.tapAfSupported = true;
    state.capabilities.manualFocusSupported = true;
    state.capabilities.maxAfRegions = 1;
    state.capabilities.maxAeRegions = 1;
    rawrcam::metadata::SensorGeometry sensor;
    sensor.activeArray = {100, 200, 4100, 3200, true};
    CameraFocusControls focus;
    CameraSpotMeteringControls spot;
    assert(!focus.tapPoint());
    assert(focus.requestMode(state, FocusControlMode::LockedAuto, 1));
    const auto plan = focus.planTap(state, sensor, {.65f, .45f});
    assert(plan && !focus.tapPoint());
    focus.acceptTap(state, *plan, 100);
    assert(focus.tapPoint() && state.tapAfActive);
    assert(focus.finishTrigger());
    assert(spot.requestTarget(state, true, {.25f, .65f}));
    const auto afRegion = focus.afRegion();
    const auto aeRegion = spot.region(state, &sensor);
    const auto af = *focus.tapPoint();
    const auto ae = spot.point();
    assert(afRegion && aeRegion);
    unsigned projections = 0;
    for (int rotation : {0, 90, 180, 270}) {
        for (uint32_t mirror = 0; mirror < 4; ++mirror) {
            CompositionPreviewGeometry ovf{2048,1536,1080,1440,rotation,{},mirror,{}};
            for (int factor : {105, 150, 200}) {
                auto evf = ovf;
                evf.crop = *compositionPreviewCrop(2048,1536,{},1,1,factor);
                for (const auto& view : {ovf, evf, ovf}) {
                    for (const auto& anchor : {af, ae}) {
                        const auto display = view.sensorToDisplay({anchor.x, anchor.y});
                        if (display) {
                            const auto back = view.displayToSensor(*display);
                            assert(back && std::abs(back->x-anchor.x)<2e-5f && std::abs(back->y-anchor.y)<2e-5f);
                        }
                        ++projections;
                    }
                    // Changing view geometry must not mutate native region or request state.
                    assert(focus.afRegion() == afRegion && spot.region(state, &sensor) == aeRegion);
                    assert(state.focusMode == FocusControlMode::LockedAuto && state.tapAfActive && state.spotAeActive);
                    assert(focus.request(aeRegion).trigger == CameraFocusTrigger::Idle && state.focusRequestId == 1);
                }
            }
        }
    }
    // Off-frame does not clear an anchor, and switching back makes it visible again.
    CompositionPreviewGeometry ovf{2048,1536,1080,1440,90,{},0,{}};
    auto evf = ovf; evf.crop = *compositionPreviewCrop(2048,1536,{},1,1,200);
    assert(ovf.sensorToDisplay({ae.x,ae.y}));
    assert(!evf.sensorToDisplay({ae.x,ae.y}));
    assert(spot.point().x == ae.x && state.spotAeActive);
    assert(ovf.sensorToDisplay({ae.x,ae.y}));
    assert(!focus.planTap(state, sensor, {std::numeric_limits<float>::quiet_NaN(), .5f}));
    assert(focus.tapPoint()->x == af.x);
    focus.clearTap(state);
    assert(!focus.tapPoint() && !state.tapAfActive);
    // Vendor workaround may retain the region but never a live UI anchor.
    state.capabilities.tapAfHoldsUntilNextTap = true;
    focus.acceptTap(state, *focus.planTap(state,sensor,{0,1}), 200);
    assert(focus.tapPoint()->x == 0 && focus.tapPoint()->y == 1);
    focus.clearTap(state);
    assert(focus.afRegion() && !focus.tapPoint());
    focus.reset(state);
    assert(!focus.tapPoint() && !focus.afRegion());
    std::cout << "PASS: " << projections << " anchor projections and ownership checks\n";
}
