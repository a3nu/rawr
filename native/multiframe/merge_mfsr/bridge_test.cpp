#include "capture/multiframe/frame_sr/FrameSr.h"
#include <sys/resource.h>
#include <cassert>
#include <cmath>
#include <chrono>
#include <iostream>
using namespace rawrcam;
int main(){
    using namespace frame_sr;
    Result out{};
    out.width=17;
    Request request{};
    assert(merge(request,out)==Status::Invalid && out.width==17);
    std::atomic<bool> stop{true};
    request.cancel=&stop;
    assert(merge(request,out)==Status::Cancelled && out.width==17);
    stop=false;
    request.ordinaryBayer=true; request.cfa=3; request.equivalentMm=230;
    constexpr unsigned w=4080,h=3060,stride=w*2+16;
    std::vector<imaging::RawSnapshot> burst(12);
    for(unsigned i=0;i<12;++i){
        auto& a=burst[i];
        a.width=w;a.height=h;a.packedRowStrideBytes=stride;
        a.raw16.resize(h*stride);
        auto& m=a.metadata;
        m.blackLevelPhysicalRggb={60,62,64,66};m.effectiveWhiteLevel=4095;
        m.sensitivity=800;m.exposureTimeNs=8000000;
        m.sensorNoiseProfile={.0002,1e-6,.0002,1e-6,.0002,1e-6,.0002,1e-6};
        std::vector<float> x1(w),x2(w),y1(h),y2(h);
        for(unsigned x=0;x<w;++x){double u=x+(i%4)*.25;x1[x]=std::sin(.14*u+.00001*u*u);x2[x]=std::cos(.042*u);}
        for(unsigned y=0;y<h;++y){double v=y+(i/4)/3.;y1[y]=std::cos(.17*v+.00001*v*v);y2[y]=std::sin(.065*v);}
        for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x){
            float black=m.blackLevelPhysicalRggb[(2*(y&1)+(x&1))^3u];
            float value=.42f+.2f*x1[x]*y1[y]+.07f*x2[x]+.05f*y2[y];
            int code=int(black+(4095-black)*value+.5f);
            size_t p=y*stride+2*x;
            a.raw16[p]=uint8_t(code);a.raw16[p+1]=uint8_t(code>>8);
        }
        request.frames.push_back(&a);
    }
    burst[0].packedRowStrideBytes=1;
    assert(merge(request,out)==Status::Invalid && out.width==17);
    burst[0].packedRowStrideBytes=stride;
    burst[1].metadata.sensitivity++;
    assert(merge(request,out)==Status::Invalid && out.width==17);
    burst[1].metadata.sensitivity--;
    auto t=std::chrono::steady_clock::now();
    auto status=merge(request,out);
    double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t).count();
    rusage r{};getrusage(RUSAGE_SELF,&r);
    std::cout<<"status "<<int(status)<<" usable "<<out.usable<<" coverage "<<out.coverage<<" ms "<<ms
             <<" peak_KiB "<<r.ru_maxrss<<" width "<<out.width<<" height "<<out.height<<std::endl;
    assert(status==Status::Ok && out.width==w && out.height==3056 && out.pixels.size()==2*w*3056);
    assert(out.left%2==0 && out.top%2==0);
    double sum=0;
    for(size_t i=0;i<out.pixels.size();i+=2){
        int code=out.pixels[i]+256*out.pixels[i+1];
        assert(code<=4095);sum+=code;
    }
    double mean=sum/(out.pixels.size()/2);
    assert(mean>1600 && mean<1900);
    std::cout<<"PASS mean "<<mean<<std::endl;
}
