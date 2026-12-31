#include "Freeze.h"
#include "HostGL.h"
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
#include <cmath>
#include <random>
#include <iomanip>
void run(){
    Freeze gpu; CHECK(gpu.ready());
    Size s{90,70};
    std::mt19937 gen(190);
    std::vector<std::vector<float>> raw(32,std::vector<float>(s.w*s.h));
    Alignment a{};
    for(int i=0;i<32;i++){
        for(int y=0;y<s.h;y++)for(int x=0;x<s.w;x++){
            float v=.36f+.15f*std::sin(.19f*x+.08f*y)+.07f*((x&1)-(y&1));
            if(y<19)v=.12f;
            if(x>55+i%7 && x<72+i%7 && y>26)v=.75f;
            raw[i][y*s.w+x]=v+float(int(gen()%201)-100)*.00015f;
        }
        Frame f{raw[i]};
        if(i){
            f.dx=float(int(gen()%151)-75)*.07f;
            f.dy=float(int(gen()%151)-75)*.05f;
            f.mesh={3,3,{}};
            for(int k=0;k<9;k++)f.mesh.residual.push_back({.025f*k,-.017f*k});
            f.sharpness=.7f+.01f*(i%25);
        }
        f.noise.iso=800;f.noise.shot={.0002f,.0003f,.0004f,.0005f};f.noise.read.fill(1.e-6f);
        if(i==3)f.quality=0;
        a.frames.push_back(f);
    }
    std::vector<std::array<float,4>> result;
    for(int n:{4,12,30,32})for(int k=0;k<3;k++){
        auto phase=Bayer((n/2+k)%4);
        auto scale=Scale(k);
        auto out=outputSize(s,scale);
        Alignment burst=a;burst.frames.resize(n);
        burst.anchor=k==1?1:0;
        CHECK(gpu.render(s,phase,scale,burst,result));
        std::vector<Pixel> row(out.w);
        double sq=0,peak=0,support=0;
        for(int y=0;y<out.h;y++){
            CHECK(reconstructRow(s,phase,burst.frames,scale,Blend::Freeze,.004f,y,row,burst.anchor));
            for(int x=0;x<out.w;x++){
                auto& p=result[y*out.w+x];
                support=std::max(support,std::abs(double(p[3])-row[x].support));
                for(int c=0;c<3;c++){
                    double e=std::abs(double(p[c])-row[x].linear[c]);
                    sq+=e*e;peak=std::max(peak,e);
                }
            }
        }
        double rms=std::sqrt(sq/(3*result.size()));
        std::cout<<"n="<<n<<" scale="<<1+.5*k<<" cfa="<<int(phase)<<" pixels="<<result.size()
                 <<" rmse="<<rms<<" peak="<<peak<<" support_delta="<<support<<std::endl;
        CHECK(rms<1.e-4 && peak<.002 && support<.002);
    }
    auto prev=result;
    std::atomic<bool> stop{true};
    CHECK(!gpu.render(s,Bayer::BGGR,Scale::Double,a,result,&stop) && result==prev);
    auto invalid=a;invalid.frames[1].mesh.residual[0].x=3.f;
    CHECK(!gpu.render(s,Bayer::BGGR,Scale::Double,invalid,result) && result==prev);
    for(auto& f:invalid.frames){f.quality=0;f.mesh={};}
    CHECK(!gpu.render(s,Bayer::BGGR,Scale::Double,invalid,result) && result==prev);
    a.frames[0].noise={};
    CHECK(!gpu.render(s,Bayer::BGGR,Scale::Double,a,result) && result==prev);
    std::cout<<"PASS"<<std::endl;
}
int main(int,char**){
    void* d=eglGetDisplay(nullptr);
    CHECK(d && eglInitialize(d,nullptr,nullptr));
    int attrs[]={0x3040,64,0x3033,1,0x3038},n=0;
    void* config=nullptr;
    CHECK(eglChooseConfig(d,attrs,&config,1,&n) && n==1);
    int ctx[]={0x3098,3,0x3038};
    void* c=eglCreateContext(d,config,nullptr,ctx);
    CHECK(c && eglMakeCurrent(d,nullptr,nullptr,c));
    std::cout<<glGetString(0x1F01)<<std::endl;
    run();
    eglMakeCurrent(d,nullptr,nullptr,nullptr);
    eglDestroyContext(d,c);
    eglTerminate(d);
}
