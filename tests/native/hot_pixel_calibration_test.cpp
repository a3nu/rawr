#include "capture/CalibratedCaptureDefects.h"
#include <cassert>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <cstdlib>

using namespace rawrcam::develop;
namespace cal = rawrcam::develop::calibration;
namespace md = rawrcam::metadata;
using rawrcam::capture::multiframe::calibrationMapForBurst;

namespace {
constexpr uint32_t w = 384, h = 384;
const BayerDefectPlane plane{w,h,w*2,1,{64,80,96,112},1023};
constexpr uint32_t stable = 50*w+49, six = 151*w+154, transient = 222*w+223;
void put(std::vector<uint8_t>& raw,uint32_t i,uint16_t v) {
    raw[2*i] = uint8_t(v); raw[2*i+1] = uint8_t(v>>8);
}
std::vector<uint8_t> flat() {
    std::vector<uint8_t> raw(w*h*2);
    for(uint32_t y=0;y<h;++y) for(uint32_t x=0;x<w;++x)
        put(raw,y*w+x,uint16_t(plane.blackByPhase[(x&1)+2*(y&1)]+2));
    return raw;
}
}
int main() {
    using rawrcam::capture::validMultiframeOutputIntent;
    // Maintenance may never have a user destination, even a base DNG or
    // diagnostic dump. Ordinary captures cannot use the output-free route.
    for (bool calibration : {false, true})
        for (bool output : {false, true})
            for (bool dump : {false, true})
                assert(validMultiframeOutputIntent(calibration, output, dump) ==
                       (calibration ? (!output && !dump) : output));
    const auto blank=flat();
    std::vector<std::vector<uint8_t>> frames(8,blank);
    for(auto& raw:frames) put(raw,stable,900);
    for(unsigned i=0;i<6;++i) put(frames[i],six,800);
    put(frames[2],transient,900);
    const auto original=frames;
    std::vector<BayerDefectPlane> planes(8,plane);
    auto read=[&](std::size_t i,std::vector<uint8_t>& raw){raw=frames.at(i);};
    auto result=cal::measure(planes,read);
    assert(result.reason=="ok" && result.scanned==8 && (result.sites==std::vector<uint32_t>{stable,six}));
    assert(frames==original);
    auto shortPlanes=std::vector<BayerDefectPlane>(3,plane);
    assert(cal::measure(shortPlanes,read).reason=="need_at_least_four_frames");
    auto leaked=blank;
    for(unsigned y=64;y<100;++y) for(unsigned x=64;x<100;++x) put(leaked,y*w+x,450);
    auto lightRead=[&](std::size_t i,std::vector<uint8_t>& raw){raw=i==4?leaked:frames.at(i);};
    assert(cal::measure(planes,lightRead).reason=="lens_not_dark_or_levels_invalid");
    assert(cal::measure(planes,[](auto,auto& raw){raw.clear();}).reason=="invalid_plane");
    assert(cal::measure(planes,[](auto,auto&){throw std::runtime_error("read");}).reason=="resource_or_read_failure");
    auto clean=cal::measure(planes,[&](auto,auto& raw){raw=blank;});
    assert(clean.reason=="ok" && clean.sites.empty());
    // Exact route, geometry, crop, exposure and phase must be compatible.
    auto ctx=std::make_shared<md::CameraContextMetadata>();
    ctx->cameraId="2";ctx->lensId="1x";ctx->cameraContextGeneration=1;
    ctx->geometry.rawBufferWidth=w;ctx->geometry.rawBufferHeight=h;
    ctx->geometry.pixelArrayWidth=w;ctx->geometry.pixelArrayHeight=h;
    ctx->camera2Cfa=0; ctx->calibrationRouteIdentity="route:camera2";
    ctx->calibrationDirectBayer=true;
    std::vector<md::FrameMetadataSnapshot> meta(8);
    for(unsigned i=0;i<meta.size();++i) {
        meta[i].cameraContext=ctx;meta[i].timestampNs=i+1;
        meta[i].sensitivity=9000;meta[i].exposureTimeNs=125000000;
    }
    const auto map=calibrationMapForBurst(meta,0,w,h);
    assert(map && map->iso==9000 && map->width==w);
    using rawrcam::capture::multiframe::calibrationContextRejection;
    assert(!calibrationContextRejection(*ctx));
    auto photo = *ctx;
    photo.photoStream = photo.calibrationPhotoStream = true;
    assert(!calibrationContextRejection(photo));
    photo.cfaBlock = 2;
    assert(std::string(calibrationContextRejection(photo)) == "calibration_requires_bayer");
    photo.cfaBlock = 4;
    assert(std::string(calibrationContextRejection(photo)) == "calibration_requires_bayer");
    photo.cfaBlock = 1;
    photo.photoHalf = true;
    assert(std::string(calibrationContextRejection(photo)) == "calibration_requires_unreduced_bayer");
    photo.photoHalf = false;
    photo.photoPhaseFit = true;
    assert(std::string(calibrationContextRejection(photo)) == "calibration_requires_unreduced_bayer");
    photo.photoPhaseFit = false;
    photo.geometry.rawBufferWidth = 16320;
    photo.geometry.rawBufferHeight = 12256;
    assert(std::string(calibrationContextRejection(photo)) == "calibration_resolution_limit");
    photo.geometry.rawBufferWidth = 8160;
    photo.geometry.rawBufferHeight = 6128;
    assert(!calibrationContextRejection(photo));
    photo.calibrationPhotoStream = false;
    assert(std::string(calibrationContextRejection(photo)) == "unsupported_route_or_frame_metadata");
    auto other=std::make_shared<md::CameraContextMetadata>(*ctx);
    other->calibrationRouteIdentity="route:camera3";meta[2].cameraContext=other;
    assert(!calibrationMapForBurst(meta,0,w,h));meta[2].cameraContext=ctx;
    meta[2].flashMode=2;assert(!calibrationMapForBurst(meta,0,w,h));meta[2].flashMode=-1;
    meta[2].sensitivity=0;assert(!calibrationMapForBurst(meta,0,w,h));meta[2].sensitivity=9000;
    meta[2].vendorSeamlessMode=1;assert(!calibrationMapForBurst(meta,0,w,h));meta[2].vendorSeamlessMode.reset();
    ctx->calibrationDirectBayer=false;assert(!calibrationMapForBurst(meta,0,w,h));ctx->calibrationDirectBayer=true;
    ctx->photoStream=true;assert(!calibrationMapForBurst(meta,0,w,h));ctx->photoStream=false;

    // Round-trip, different device, corruption and invalid/duplicate maps.
    const std::string device(64,'a'), alien(64,'b');
    auto saved=*map;saved.sites=result.sites;
    cal::Bundle bundle{device,{saved}},decoded;
    std::vector<uint8_t> bytes;
    assert(cal::encode(bundle,bytes));
    assert(cal::decode(bytes,device,decoded) && decoded.maps[0].sites==result.sites);
    assert(!cal::decode(bytes,alien,decoded));
    auto bad=bytes;bad[9]^=1;assert(!cal::decode(bad,device,decoded));
    bad=bytes;bad.pop_back();assert(!cal::decode(bad,device,decoded));
    auto dup=bundle;dup.maps.push_back(saved);assert(!cal::encode(dup,bad));
    auto invalid=bundle;invalid.maps[0].sites.push_back(w*h);assert(!cal::encode(invalid,bad));
    invalid=bundle;invalid.maps[0].sites.push_back(six);assert(!cal::encode(invalid,bad));

    // Process-local arm, atomic write, rejection preserves original, import/clear.
    auto dir=(std::filesystem::temp_directory_path()/"rawr-calibration-XXXXXX").string();
    assert(mkdtemp(dir.data()));
    assert(cal::arm(dir,device,"nonce1","1x"));
    assert(!cal::clearBundle(dir,device) && !cal::importBundle(dir,device,bytes));
    cal::calibrate(dir,"wrong_nonce",*map,planes,read);
    assert(cal::status(dir,device).find("0 saved")!=std::string::npos);
    cal::calibrate(dir,"nonce1",*map,planes,read);
    auto stored=cal::exportBundle(dir,device);
    assert(cal::decode(stored,device,decoded) && decoded.maps[0].sites==result.sites);
    assert(cal::arm(dir,device,"nonce2","1x"));
    cal::calibrate(dir,"nonce2",*map,planes,lightRead);
    assert(cal::exportBundle(dir,device)==stored);
    assert(cal::arm(dir,device,"nonce3","1x"));cal::cancel();
    cal::calibrate(dir,"nonce3",*map,planes,read);
    assert(cal::exportBundle(dir,device)==stored);
    assert(!cal::importBundle(dir,alien,stored));
    assert(cal::clearBundle(dir,device) && cal::status(dir,device).find("0 saved")!=std::string::npos);
    assert(!cal::importBundle(dir,device,bad));
    assert(cal::importBundle(dir,device,stored));
    assert(cal::exportBundle(dir,device)==stored);

    static_assert(cal::kRequestedFrames == 6 && cal::kRequestedFrames >= cal::kMinFrames &&
                  cal::kRequestedFrames <= cal::kMaxFrames);
    assert(!cal::claimAcquisition("not_armed"));
    // Stage 6: a targeted arm may not write data for a different lens.
    assert(!cal::arm(dir,device,"bad_target",""));
    assert(cal::arm(dir,device,"targeted","1x"));
    assert(!cal::arm(dir,device,"other_nonce","3x"));
    assert(cal::progress("targeted").find("Armed")==0);
    assert(!cal::claimAcquisition("other_nonce"));
    assert(cal::claimAcquisition("targeted"));
    assert(!cal::claimAcquisition("targeted"));
    assert(cal::isArmed("targeted"));
    assert(cal::matchesTargetLens("targeted", "1x"));
    assert(!cal::matchesTargetLens("targeted", "3x"));
    assert(!cal::matchesTargetLens("other_nonce", "1x"));
    assert(!cal::clearLens(dir,device,"1x"));
    auto wrongLens=*map;
    wrongLens.label="3x (camera 5, live)";
    wrongLens.key+="|other";
    cal::calibrate(dir,"targeted",wrongLens,planes,read);
    assert(cal::progress("targeted")=="result=rejected reason=wrong_lens");
    assert(!cal::isArmed("targeted"));
    assert(!cal::claimAcquisition("targeted"));
    assert(cal::exportBundle(dir,device)==stored);
    assert(cal::arm(dir,device,"good_target","1x"));
    assert(cal::claimAcquisition("good_target"));
    cal::calibrate(dir,"good_target",*map,planes,read);
    assert(cal::progress("good_target").find("result=ok")==0);
    assert(!cal::claimAcquisition("good_target"));
    assert(cal::progress("targeted").find("expired")!=std::string::npos);
    const auto before=cal::summaries(dir,device);
    assert(before.size()==1 && before[0].lens=="1x" && before[0].sites==2);
    assert(cal::arm(dir,device,"second_target","3x"));
    cal::calibrate(dir,"second_target",wrongLens,planes,read);
    assert(cal::summaries(dir,device).size()==2);
    assert(cal::clearLens(dir,device,"3")); // exact ID, not a prefix
    assert(cal::summaries(dir,device).size()==2);
    assert(cal::clearLens(dir,device,"3x"));
    assert(cal::exportBundle(dir,device)==stored);
    assert(cal::progress("second_target").find("result=ok")==0);
    assert(!cal::clearLens(dir,alien,"1x"));
    assert(cal::exportBundle(dir,device)==stored);
    assert(cal::arm(dir,device,"cancel_target","1x"));
    assert(cal::claimAcquisition("cancel_target"));
    cal::cancel();
    assert(!cal::claimAcquisition("cancel_target"));
    assert(!cal::isArmed("cancel_target"));
    assert(cal::progress("cancel_target")=="Cancelled");
    assert(cal::exportBundle(dir,device)==stored);

    // Freeze an exact, Stage 4-compatible map at admission. A later clear
    // cannot change this shot; Off/foreign route/identity never select a map.
    rawrcam::capture::JpegCaptureRequest intent;
    intent.singleJpegHotPixelCorrection=BayerDefectSensitivity::Low;
    intent.calibrationDevice=device;
    rawrcam::capture::freezeCalibrationMaps(intent,dir);
    assert(intent.calibrationMaps && intent.calibrationDevice.empty());
    auto otherRoute=*map;otherRoute.key+="|different";
    auto mismatch=intent;
    assert(!rawrcam::capture::resolveCalibratedSites(mismatch,otherRoute));
    assert(mismatch.calibratedSites.empty());
    auto off=intent;off.singleJpegHotPixelCorrection=BayerDefectSensitivity::Off;
    assert(!rawrcam::capture::resolveCalibratedSites(off,map));
    assert(cal::clearBundle(dir,device));
    assert(rawrcam::capture::resolveCalibratedSites(intent,map));
    assert(intent.calibratedSites==result.sites && !intent.calibrationMaps);
    assert(!cal::captureMaps(dir,device));
    assert(!cal::captureMaps(dir,alien));

    // Single DNG: only map-confirmed sites with a current spatial outlier
    // may change. Unmapped bright scene points and healthy mapped sites stay.
    rawrcam::imaging::RawSnapshot shot;
    shot.width=w;shot.height=h;shot.packedRowStrideBytes=w*2;
    shot.metadata=meta.front();shot.metadata.effectiveWhiteLevel=1023;
    shot.metadata.blackLevelPhysicalRggb=plane.blackByPhase;
    shot.raw16=blank;
    put(shot.raw16,stable,900);put(shot.raw16,transient,900);
    auto expected=blank;put(expected,transient,900);
    auto corrected=rawrcam::capture::repairCalibratedSnapshot(shot,intent.calibratedSites);
    assert(corrected.status==BayerDefectStatus::Ok && corrected.replaced==1 && shot.raw16==expected);
    auto invalidSites=intent.calibratedSites;invalidSites.push_back(w*h);
    auto unchanged=shot.raw16;
    assert(rawrcam::capture::repairCalibratedSnapshot(shot,invalidSites).status==BayerDefectStatus::InvalidInput);
    assert(shot.raw16==unchanged);
    // Burst map application can use 2 frames without claiming 4-frame calibration.
    auto two=meta;two.resize(2);
    assert(!calibrationMapForBurst(two,0,w,h));
    assert(calibrationMapForBurst(two,0,w,h,2)->key==map->key);
    std::filesystem::remove_all(dir);
    std::cout<<"hot_pixel_calibration_test PASS\n";
}
