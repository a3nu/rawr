#ifdef FRAME_SR_GLES
#include "ReplayEgl.h"
#endif
#include "capture/BurstLimits.h"
#include "capture/persistence/CaptureJob.h"
#include "capture/multiframe/frame_sr/FrameSr.h"
#include "encoding/dng/DngMetadataAdapter.h"
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <cstring>
#include <stdexcept>
using namespace rawrcam;
using namespace capture::persistence;
using namespace encoding::dng;

static void fixture(const char* path, unsigned count=12, bool repeat=false) {
    if(std::filesystem::exists(path)) throw std::runtime_error("existing journal");
    CaptureJob j{};
    j.multiframe=true;
    j.mergedDng.deviceMake="RAWR";
    j.mergedDng.deviceModel="Synthetic BGGR";
    constexpr unsigned w=4080,h=3060,stride=w*2;
    auto& f=j.frame;
    f.width=w; f.height=h; f.sourcePixelStrideBytes=2;
    f.packedRowStrideBytes=f.sourceRowStrideBytes=stride;
    auto ctx=std::make_shared<metadata::CameraContextMetadata>();
    ctx->cameraId="3";ctx->lensId="main";ctx->camera2Cfa=ctx->rawPreviewCfa=3;
    ctx->geometry.rawBufferWidth=ctx->geometry.pixelArrayWidth=w;
    ctx->geometry.rawBufferHeight=ctx->geometry.pixelArrayHeight=h;
    ctx->geometry.preCorrectionActiveArray={0,0,w,h,true};
    ctx->geometry.sensorOrientationDegrees=0;
    ctx->sensorPhysicalSizeMm={8.f,6.f};
    ctx->availableFocalLengthsMm={53.f};ctx->availableApertures={1.8f};ctx->lensFacing=1;
    ctx->color.referenceIlluminant1=21;ctx->color.colorTransform1.valid=true;
    auto& m=f.metadata;
    m.cameraContext=ctx;m.timestampNs=f.timestampNs=1000000000;
    m.hasNeutralColorPoint=true;m.neutralColorPoint={1,1,1};m.aperture=1.8f;m.focalLengthMm=53;
        m.blackLevelPhysicalRggb={60,62,64,66};m.effectiveWhiteLevel=4095;
        m.sensitivity=800;m.exposureTimeNs=8000000;
        m.sensorNoiseProfile={.0002,1e-6,.0002,1e-6,.0002,1e-6,.0002,1e-6};
    j.metadata.assign(count,m); j.parameters.resize(count);
    for(unsigned i=0;i<count;i++) j.metadata[i].timestampNs+=i*40000000;
    save(path,j,[&](size_t i){
        std::vector<uint8_t> data(h*stride);
        std::vector<float> x1(w),x2(w),y1(h),y2(h);
        for(unsigned x=0;x<w;++x){double u=x+(i%4)*.25;x1[x]=std::sin(.14*u+.00001*u*u);x2[x]=std::cos(.042*u);}
        for(unsigned y=0;y<h;++y){double v=y+(repeat ? ((i%12)/4)/3. : (i/4)/double((count+3)/4));y1[y]=std::cos(.17*v+.00001*v*v);y2[y]=std::sin(.065*v);}
        for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x){
            float black=m.blackLevelPhysicalRggb[(2*(y&1)+(x&1))^3u];
            float value=.42f+.2f*x1[x]*y1[y]+.07f*x2[x]+.05f*y2[y];
            int code=int(black+(4095-black)*value+.5f);
            size_t p=y*stride+2*x;
            data[p]=uint8_t(code);data[p+1]=uint8_t(code>>8);
        }
        return data;
    });
}

static void writeVerified(imaging::RawSnapshot& big,DngCaptureContext capture,const char* tileOut){
    std::string error;
    capture.reconstructedGeometry=true;
    capture.compositionFactor100=100; capture.aspectNum=capture.aspectDen=0;
    capture.appDistortionCorrection=false;
    capture.measureNoiseProfile=true; capture.noiseVarianceScale.reset();
    capture.imageDescription="RAWR Frame experimental MFSR";
    big.metadata.sensorNoiseProfile.clear();
        capture.compression = rawrcam::encoding::dng::DngCompression::LosslessJpeg;
        auto params = rawrcam::encoding::dng::makeTinyDngWriteParams(big, capture, &error);
        if (!params) {
            std::cerr << error << "\n";
            throw std::runtime_error("DNG params");
        }
        params->rebind();
        if (params->tiling.tile_width != rawrcam::encoding::dng::kLjpegTileSize || params->tiling.rows_per_strip != 0)
            throw std::runtime_error("DNG params");
        tinydng_config cfg{};
        tinydng_error err{};
        tinydng_context* tctx = tinydng_context_create(&cfg, &err);
        tinydng_write_io io{};
        tinydng_writer* writer = nullptr;
        uint8_t* out = nullptr;
        size_t outSize = 0;
        bool ok = tctx && tinydng_write_io_open_memory(tctx, &io, &err) == TINYDNG_OK &&
                  tinydng_writer_create(tctx, io, &params->image, &params->options, &params->tiling, &writer, &err) ==
                      TINYDNG_OK &&
                  rawrcam::encoding::dng::writeTinyDngPayload(writer, *params, &err) == TINYDNG_OK &&
                  tinydng_writer_finish(writer, &err) == TINYDNG_OK &&
                  tinydng_write_io_memory_take(tctx, &io, &out, &outSize, &err) == TINYDNG_OK;
        if (io.close) io.close(&io);
        tinydng_document* doc = nullptr;
        tinydng_open_options oopts{};
        tinydng_pixels decoded{};
        tinydng_decode_options dopts{};
        ok = ok && tinydng_open_memory(tctx, out, outSize, &oopts, &doc, &err) == TINYDNG_OK &&
             tinydng_decode_image(tctx, doc, 0, &dopts, &decoded, &err) == TINYDNG_OK && decoded.size == big.raw16.size() &&
             std::memcmp(decoded.data, big.raw16.data(), decoded.size) == 0;
        if (decoded.data) tinydng_pixels_free(tctx, &decoded);
        if (doc) tinydng_document_destroy(tctx, doc);
        if (ok) {
            FILE* f = std::fopen(tileOut, "wbx");
            ok = f && std::fwrite(out, 1, outSize, f) == outSize;
            if (f && std::fclose(f)) ok=false;
        }
        if (out) tinydng_buffer_free(tctx, out);
        if (tctx) tinydng_context_destroy(tctx);
        if (!ok) {
            throw std::runtime_error(std::string("DNG verification or file write failed ")+err.message);
        }
    std::cout<<"PASS lossless round trip "<<big.raw16.size()<<" bytes, file "<<outSize<<" bytes\n";
}

int main(int argc,char** argv) try {
    if(argc==3 && std::string(argv[1])=="repeat30"){fixture(argv[2],30,true);return 0;}
    if(argc==3 && std::string(argv[1])=="fixture30"){fixture(argv[2],30);return 0;}
    if(argc==3 && std::string(argv[1])=="fixture"){fixture(argv[2]);return 0;}
    if(argc!=5) throw std::runtime_error("replay JOB NEW_DNG SCALE_X2 EQUIVALENT_MM");
    frame_sr::Request req;
#ifdef FRAME_SR_GLES
    ReplayEgl context;
    if(!context.start())throw std::runtime_error("EGL unavailable");
    std::cout<<"GLES "<<glGetString(0x1F01)<<std::endl;
    req.useGles=true;
    // Experiment flags from Freeze.h, for comparing variants on the same journal.
    if(const char* v=std::getenv("FRAME_SR_GLES_VARIANT"))req.glesVariant=std::stoul(v);
#endif
    req.scaleX2=std::stoul(argv[3]); req.equivalentMm=std::stof(argv[4]);
    if(!std::isfinite(req.equivalentMm)||req.equivalentMm<=0||req.equivalentMm>460||
       req.scaleX2<2||req.scaleX2>4||std::filesystem::exists(argv[2])) throw std::runtime_error("invalid options or output exists");
    std::vector<imaging::RawSnapshot> burst;
    auto job=load(argv[1],[&](CaptureJob& j,size_t i,const std::vector<uint8_t>& bytes){
        if(!j.multiframe||j.metadata.size()<4||j.metadata.size()>capture::kMaxBurstFrames) throw std::runtime_error("invalid journal frame count");
        auto& m=j.metadata.at(i);
        auto ctx=m.cameraContext;
        if(!ctx||ctx->cameraId.empty()||ctx->lensId.empty()||ctx->cfaBlock!=1||ctx->photoCfaBlock!=1||
           ctx->camera2Cfa<0||ctx->camera2Cfa>3||ctx->camera2Cfa!=ctx->rawPreviewCfa||
           !m.lensShadingMap.empty()) throw std::runtime_error("unsupported camera context, CFA or shading map");
        auto first=j.metadata.front().cameraContext;
        if(!first||first->cameraId!=ctx->cameraId||first->lensId!=ctx->lensId||first->camera2Cfa!=ctx->camera2Cfa||
           j.metadata.front().focalLengthMm!=m.focalLengthMm) throw std::runtime_error("mixed lens");
        req.cfa=ctx->rawPreviewCfa;req.ordinaryBayer=true;
        auto& a=burst.emplace_back();
        a.width=j.frame.width;a.height=j.frame.height;a.packedRowStrideBytes=a.width*2;
        a.metadata=m;a.timestampNs=m.timestampNs;a.raw16=bytes;
    });
    for(auto& f:burst)req.frames.push_back(&f);
    frame_sr::Result r;
    auto status=frame_sr::merge(req,r);
    if(status!=frame_sr::Status::Ok){std::cerr<<"replay declined with status "<<int(status)<<"\n";return 2;}
    std::cout<<"status "<<int(status)<<" frames "<<burst.size()<<" usable "<<r.usable<<" coverage "<<r.coverage
             <<" crop "<<r.left<<","<<r.top<<" "<<r.cropWidth<<"x"<<r.cropHeight<<" output "<<r.width<<"x"<<r.height<<std::endl;
    auto& f=burst.at(r.reference);
    f.width=r.width;f.height=r.height;f.packedRowStrideBytes=f.sourceRowStrideBytes=r.width*2;f.sourcePixelStrideBytes=2;
    f.raw16=std::move(r.pixels);
    writeVerified(f,job.mergedDng,argv[2]);
    return 0;
} catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
