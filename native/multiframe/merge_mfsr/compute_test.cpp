#include "Compute.h"
#include "HostGL.h"
#include "Stream.h"
#include <algorithm>
#include <iostream>
#include <cstdlib>
extern "C" {
void* eglGetDisplay(void*);
unsigned eglInitialize(void*,int*,int*);
unsigned eglChooseConfig(void*,const int*,void**,int,int*);
void* eglCreateContext(void*,void*,void*,const int*);
unsigned eglMakeCurrent(void*,void*,void*,void*);
unsigned eglDestroyContext(void*,void*);
unsigned eglTerminate(void*);
}
using namespace rawr::mfsr;
void check(bool ok,int line){
    if(!ok){ std::cerr<<"FAIL line "<<line<<'\n';std::exit(1); }
}
#define CHECK(x) check((x),__LINE__)
struct Probe: PyramidBackend {
    Compute gpu;
    int calls=0;
    bool fail=false;
    bool build(Size s,Bayer p,const Frame& f,Pyramid& out) override {
        ++calls;
        if(fail) {out.emplace_back(1,1);return false;}
        CHECK(gpu.build(s,p,f,out));
        return true;
    }
};
void run(){
    Probe device;
    float error=0;
    for(auto s:{Size{161,129},Size{1024,918},Size{4000,4000}}) {
        std::vector<float> raw(size_t(s.w)*s.h);
        uint32_t seed=513;
        for(float& v:raw) {seed=seed*1664525u+1013904223u;v=(seed>>8)*6.1e-8f-.01f;}
        for(int p=0;p<(s.w==4000?1:4);++p) {
            Pyramid a=makePyramid(s,Bayer(p),Frame{raw}),b;
            CHECK(device.gpu.build(s,Bayer(p),Frame{raw},b));
            CHECK(a.size()==b.size());
            for(size_t j=0;j<a.size();++j) {
                CHECK(a[j].w==b[j].w && a[j].h==b[j].h);
                for(size_t k=0;k<a[j].data.size();++k){
                    float delta=std::abs(a[j].data[k]-b[j].data[k]);
                    CHECK(delta<=1e-6f);
                    error=std::max(error,delta);
                }
            }
        }
    }
    std::cout<<"max error "<<error<<std::endl;
    Size s{160,128};
    auto buf=std::make_shared<std::vector<float>>(s.w*s.h);
    for(int i=0;i<s.w*s.h;++i) (*buf)[i]=.5f+.2f*std::sin(i*.053f)+.1f*std::cos(.00003f*i*i);
    CaptureOptions o{4}; o.device=&device;
    Collector c(s,Bayer::RGGB,o);
    for(int i=0;i<4;++i){
        device.fail=i==3;
        CHECK(c.offer(i,i*125,buf)==Reject::None);
    }
    CHECK(device.calls==4);
    std::weak_ptr<const std::vector<float>> weak=buf;
    buf.reset();
    int rows=0;
    CHECK(streamRows(c.take(),s,Bayer::RGGB,Scale::Double,Blend::Freeze,.004f,
        [&](int y,std::span<const Pixel> row){
            CHECK(y==rows && row.size()==320 && !weak.expired());
            ++rows;
            return true;
        }));
    CHECK(rows==256 && weak.expired());
    std::cout<<"PASS cache, fallback, full small merge and release\n";
}
int measureBurst(PyramidBackend*);
int main(int argc,char**){
    void* d=eglGetDisplay(nullptr);
    CHECK(d && eglInitialize(d,nullptr,nullptr));
    int attrs[]={0x3040,64,0x3033,1,0x3038},n=0;
    void* config=nullptr;
    CHECK(eglChooseConfig(d,attrs,&config,1,&n) && n==1);
    int ctx[]={0x3098,3,0x3038};
    void* c=eglCreateContext(d,config,nullptr,ctx);
    CHECK(c && eglMakeCurrent(d,nullptr,nullptr,c));
    std::cout<<glGetString(0x1F01)<<std::endl;
    if(argc>1) {
        Probe device;
        CHECK(measureBurst(&device)==0 && device.calls==16);
    } else run();
    eglMakeCurrent(d,nullptr,nullptr,nullptr);
    eglDestroyContext(d,c);
    eglTerminate(d);
}
