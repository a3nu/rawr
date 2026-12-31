#include "capture/multiframe/BurstDefectMetadata.h"

#include <algorithm>
#include <cassert>
#include <iostream>
#include <stdexcept>

using namespace rawrcam::capture::multiframe;
using namespace rawrcam::develop;
namespace md = rawrcam::metadata;

namespace {
constexpr uint32_t width = 96, height = 96;
const BayerDefectPlane plane{width, height, width * 2, 1, {64, 80, 96, 112}, 1023};
const auto high = BayerDefectSensitivity::High;
uint32_t index(uint32_t x, uint32_t y) { return y * width + x; }
void put(std::vector<uint8_t>& raw, uint32_t site, uint16_t dn) {
    raw[site * 2] = uint8_t(dn);
    raw[site * 2 + 1] = uint8_t(dn >> 8);
}
std::vector<uint8_t> clean() {
    std::vector<uint8_t> raw(width * height * 2);
    for (uint32_t y = 0; y < height; ++y)
        for (uint32_t x = 0; x < width; ++x)
            put(raw, index(x,y), uint16_t(plane.blackByPhase[(x&1)+2*(y&1)] + 2));
    return raw;
}
void votesAndPrivateRepair() {
    const auto flat = clean();
    std::vector<std::vector<uint8_t>> frames(8u, flat);
    const auto steady = index(20, 40), three = index(40, 50), transient = index(70, 60);
    // Sample order with ref=2: [2,0,7,4]. The 3-of-4 site is missing
    // from the first seed scan but must still be found by the second seed.
    for (auto& raw : frames) put(raw, steady, 900);
    for (auto i : {0u,7u,4u}) put(frames[i], three, 800);
    put(frames[2], transient, 900);
    const auto original = frames;
    std::vector<std::size_t> reads;
    auto read = [&](std::size_t i, std::vector<uint8_t>& dst) {
        reads.push_back(i); dst = frames.at(i);
    };
    const std::vector<BayerDefectPlane> planes(frames.size(), plane);
    const auto plan = discoverBurstDefects(planes,2,high,read);
    assert(plan.status == BayerDefectStatus::Ok && plan.framesScanned == 4 && plan.fullScans == 2);
    assert((reads == std::vector<std::size_t>{2,0,7,4}));
    assert((plan.sites == std::vector<uint32_t>{steady,three}));
    auto privateRaw = frames[2];
    auto r = repairBurstDefects(privateRaw.data(), privateRaw.size(), plane, 0, height, plan, high);
    assert(r.status == BayerDefectStatus::Ok && r.replaced == 1 && r.skipped == 0);
    auto expected = flat;
    put(expected,transient,900);  // unconfirmed transient is not patched
    assert(privateRaw == expected);
    // All stable sites must be repaired on a companion, too.
    privateRaw = frames[7];
    r = repairBurstDefects(privateRaw.data(), privateRaw.size(), plane, 0, height, plan, high);
    assert(r.status == BayerDefectStatus::Ok && r.replaced == 2 && privateRaw == flat);
    assert(frames == original);  // unchanged journal/base inputs
    // A window has different local coordinates but retains Bayer phase.
    constexpr uint32_t y0 = 16, rows = 64;
    std::vector<uint8_t> strip(frames[7].begin() + y0*width*2, frames[7].begin() + (y0+rows)*width*2);
    r = repairBurstDefects(strip.data(),strip.size(),plane,y0,rows,plan,high);
    assert(r.status == BayerDefectStatus::Ok && r.replaced == 2);
    assert(std::equal(strip.begin(),strip.end(),flat.begin() + y0*width*2));
    auto before = strip;
    r = repairBurstDefects(strip.data(),strip.size(),plane,17,rows,plan,high);
    assert(r.status == BayerDefectStatus::InvalidInput && strip == before);
    // An artificial window edge is excluded; an overlapping interior can repair it.
    constexpr uint32_t edgeY0 = 38;
    std::vector<uint8_t> edge(frames[7].begin()+edgeY0*width*2,frames[7].begin()+(edgeY0+50)*width*2);
    r = repairBurstDefects(edge.data(),edge.size(),plane,edgeY0,50,plan,high);
    assert(r.status == BayerDefectStatus::Ok && r.replaced == 1);
}

void boundedAndFailClosed() {
    const auto flat = clean();
    std::vector<BayerDefectPlane> planes(6,plane);
    unsigned reads = 0;
    auto read = [&](std::size_t, std::vector<uint8_t>& dst) { ++reads; dst = flat; };
    auto result = discoverBurstDefects(planes,0,high,read);
    assert(result.status == BayerDefectStatus::Ok && result.sites.empty() && reads == 2 && result.fullScans == 2);
    reads = 0;
    result = discoverBurstDefects(planes,0,BayerDefectSensitivity::Off,read);
    assert(result.status == BayerDefectStatus::Disabled && !reads);
    planes.resize(3);
    result = discoverBurstDefects(planes,1,high,read);
    assert(result.status == BayerDefectStatus::Ok && result.sites.empty() && reads == 1);
    reads = 0;
    planes[2].cfaBlock = 2;
    result = discoverBurstDefects(planes,1,high,read);
    assert(result.status == BayerDefectStatus::InvalidInput && !reads);
    planes[2] = plane;
    result = discoverBurstDefects(planes,1,high,[](std::size_t, std::vector<uint8_t>&) { throw std::runtime_error("read"); });
    assert(result.status == BayerDefectStatus::ResourceFailure && result.sites.empty());
    assert(!burstDefectEligible(16320,12256,8,false,high));
    assert(!burstDefectEligible(8160,6128,8,true,high));
    assert(!burstDefectEligible(8160,6128,2,false,high));
    assert(burstDefectEligible(8160,6128,8,false,high));

    // Three-frame mode needs all three votes, and one scan only.
    auto raw = flat; put(raw,index(12,12),900);
    result = discoverBurstDefects(planes,0,high,[&](std::size_t i,std::vector<uint8_t>& p){p = i==2 ? flat : raw;});
    assert(result.status == BayerDefectStatus::Ok && result.sites.empty() && result.fullScans == 1 && result.framesScanned == 3);
    result = discoverBurstDefects(planes,0,high,[&](std::size_t,std::vector<uint8_t>& p){p = raw;});
    assert(result.status == BayerDefectStatus::Ok && result.sites.size() == 1 && result.fullScans == 1);
    // Invalid or unsorted sparse input is refused, unchanged.
    const auto before = raw;
    auto recheck = recheckBayerDefects(raw.data(),raw.size(),plane,{index(12,12),index(12,12)},burstDefectOptions(high));
    assert(recheck.status == BayerDefectStatus::InvalidInput && raw == before);
}

void calibratedAndAutomaticUnion() {
    auto raw=clean();
    const auto mapped=index(20,20), voted=index(40,40), healthy=index(60,60), unrelated=index(76,76);
    put(raw,mapped,900);put(raw,voted,900);put(raw,unrelated,900);
    const auto original=raw;
    BurstDefectPlan plan;
    plan.status=BayerDefectStatus::Ok;plan.sites={mapped,voted};
    std::size_t rechecked=0;
    auto fixed=repairBurstDefects(raw.data(),raw.size(),plane,0,height,plan,high,{mapped,healthy},&rechecked);
    assert(fixed.status==BayerDefectStatus::Ok && fixed.replaced==2 && rechecked==1);
    auto expected=clean();put(expected,unrelated,900);assert(raw==expected);
    raw=original;
    // No auto plan, e.g. a two-frame merge: map uses its own High recheck.
    BurstDefectPlan none;
    fixed=repairBurstDefects(raw.data(),raw.size(),plane,0,height,none,BayerDefectSensitivity::Low,
                             {mapped,healthy},&rechecked);
    assert(fixed.status==BayerDefectStatus::Ok && fixed.replaced==1 && rechecked==1);
    expected=clean();put(expected,voted,900);put(expected,unrelated,900);assert(raw==expected);
    raw=original;
    fixed=repairBurstDefects(raw.data(),raw.size(),plane,0,height,plan,BayerDefectSensitivity::Off,
                             {mapped,healthy},&rechecked);
    assert(fixed.status==BayerDefectStatus::Disabled && raw==original && rechecked==0);
    // Map coordinates are translated BEFORE rechecking a strip.
    constexpr uint32_t y0=10, rows=56;
    std::vector<uint8_t> strip(original.begin()+y0*width*2,original.begin()+(y0+rows)*width*2);
    fixed=repairBurstDefects(strip.data(),strip.size(),plane,y0,rows,none,high,{mapped,healthy},&rechecked);
    assert(fixed.status==BayerDefectStatus::Ok && fixed.replaced==1 && rechecked==1);
    assert(std::equal(strip.begin(),strip.end(),expected.begin()+y0*width*2));
}
void metadataGates() {
    auto ctx = std::make_shared<md::CameraContextMetadata>();
    ctx->cameraContextGeneration=5; ctx->cameraId="0"; ctx->lensId="primary";
    ctx->rawPreviewCfa=1; ctx->camera2Cfa=1;
    ctx->geometry.rawBufferWidth=width;ctx->geometry.rawBufferHeight=height;
    ctx->geometry.pixelArrayWidth=width;ctx->geometry.pixelArrayHeight=height;
    std::vector<md::FrameMetadataSnapshot> frames(4);
    for (std::size_t i=0;i<frames.size();++i) {
        frames[i].cameraContext=ctx; frames[i].timestampNs=i+1; frames[i].sensitivity=800; frames[i].exposureTimeNs=10000000;
        frames[i].rawCropRegion={0,0,int32_t(width),int32_t(height),true};
    }
    assert(compatibleBurstDefectMetadata(frames,0,width,height));
    frames[1].sensitivity=850; assert(compatibleBurstDefectMetadata(frames,0,width,height));
    frames[1].sensitivity=1600; assert(!compatibleBurstDefectMetadata(frames,0,width,height));
    frames[1].sensitivity=800;
    frames[1].rawCropRegion.left=2; assert(!compatibleBurstDefectMetadata(frames,0,width,height));
    frames[1].rawCropRegion.left=0;
    frames[1].timestampNs=1; assert(!compatibleBurstDefectMetadata(frames,0,width,height));
    frames[1].timestampNs=2;
    auto alien=std::make_shared<md::CameraContextMetadata>(*ctx); alien->lensId="other";
    frames[1].cameraContext=alien; assert(!compatibleBurstDefectMetadata(frames,0,width,height));
    frames[1].cameraContext=ctx; assert(!compatibleBurstDefectMetadata(frames,0,width/2,height));
    // Same geometry need not mean the same sensor-mode coordinate grid.
    frames[1].vendorSeamlessMode=7;
    assert(!compatibleBurstDefectMetadata(frames,0,width,height));
    for (auto& frame : frames) frame.vendorSeamlessMode=7;
    assert(compatibleBurstDefectMetadata(frames,0,width,height));
    frames[1].vendorSeamlessMode=8;
    assert(!compatibleBurstDefectMetadata(frames,0,width,height));
    frames[1].vendorSeamlessMode=7;
    alien=std::make_shared<md::CameraContextMetadata>(*ctx);
    alien->cfaBlock=2;
    frames[1].cameraContext=alien;
    assert(!compatibleBurstDefectMetadata(frames,0,width,height));
    alien=std::make_shared<md::CameraContextMetadata>(*ctx);
    alien->calibrationRouteIdentity="other route";
    frames[1].cameraContext=alien;
    assert(!compatibleBurstDefectMetadata(frames,0,width,height));
    frames[1].cameraContext=ctx;
    assert(compatibleBurstDefectMetadata(frames,0,width,height));
}
}
int main() {
    votesAndPrivateRepair();
    boundedAndFailClosed();
    metadataGates();
    calibratedAndAutomaticUnion();
    std::cout << "Burst defect correction tests passed\n";
}
