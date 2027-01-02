// DrawGpu against drawRow: every mosaic layout, scale and motion mode, with movement, out-of-focus halves and lens fringes.
#include "Draw.h"
#include "HostGL.h"
#include "Tint.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <random>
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
#define CHECK(x) do{if(!(x)){std::cerr<<"FAIL line "<<__LINE__<<": " #x "\n";std::exit(1);}}while(0)
using Rows=std::vector<std::array<float,4>>;
int main(){
    void* d=eglGetDisplay(nullptr);
    CHECK(d && eglInitialize(d,nullptr,nullptr));
    int attrs[]={0x3040,64,0x3033,1,0x3038},found=0;
    void* config=nullptr;
    CHECK(eglChooseConfig(d,attrs,&config,1,&found) && found==1);
    int ctx[]={0x3098,3,0x3038};
    void* c=eglCreateContext(d,config,nullptr,ctx);
    CHECK(c && eglMakeCurrent(d,nullptr,nullptr,c));
    std::cout<<glGetString(0x1F01)<<'\n';
    {
    const Size s{180,304}; // three bands at twice the size
    std::mt19937 gen(190);
    const auto any=[&](float most){return float(int(gen()%2001)-1000)*.001f*most;};
    std::vector<std::vector<float>> raw(32,std::vector<float>(size_t(s.w)*s.h));
    Alignment plain;
    for(int i=0;i<32;++i){
        for(int y=0;y<s.h;++y)for(int x=0;x<s.w;++x){
            float v=.36f+.15f*std::sin(.19f*x+.08f*y)+.07f*((x&1)-(y&1));
            if(y<19)v=.12f;
            if(x>95+i%7 && x<112+i%7 && y>46)v=.75f;
            if((x/9+y/11)%7==0)v=1.1f;
            raw[i][size_t(y)*s.w+x]=v+any(.015f);
        }
        Frame f{raw[i]};
        if(i){
            f.dx=any(5); f.dy=any(5); f.sharpness=.7f+.01f*(i%25);
            f.mesh={(s.w+15)/16,(s.h+15)/16,{}};
            for(int k=0;k<f.mesh.columns*f.mesh.rows;++k)f.mesh.residual.push_back({any(.4f),any(.4f)});
            if(i%4==0)f.mesh.residual[14]={7.3f,-6.1f};
        }
        f.steady={s.w/4,s.h/4,{}};
        for(int y=0;y<s.h/4;++y)for(int x=0;x<s.w/4;++x)f.steady.same.push_back(uint8_t(x>22 && x<26+i%5?0:y<3?gen()%256:255));
        f.noise.iso=800; f.noise.shot={.0002f,.0003f,.0004f,.0005f}; f.noise.read.fill(1.e-6f);
        if(i==3)f.quality=0;
        plain.frames.push_back(f);
    }
    Halves halves{(s.w+15)/16,(s.h+15)/16,{}};
    for(int i=0;i<halves.columns*halves.rows;++i)halves.shift.push_back({any(1.5f),any(1.5f)});
    const Fringe fringe{{.6f,.2f,.004f},{-.5f,-.3f,-.003f},s.w*.5f,s.h*.5f,true};
    DrawGpu gpu;
    CHECK(gpu.ready());
    double worst=0;
    Alignment last;
    int k=0;
    for(int quad:{0,4})for(int n:{4,12,32})for(int scale=0;scale<3;++scale,++k){
        const auto phase=Bayer(k%4+quad);
        Alignment a=plain;
        a.frames.resize(n); a.anchor=k%2; a.blend=Blend(k%3);
        if(a.blend==Blend::Freeze)a.frames[a.anchor].steady={}; // it agrees with itself
        if(quad && k%2)a.halves=halves;
        if(k%3!=1)a.fringe=fringe;
        if(k==5)a.frames[2].mesh={};
        CHECK(makeTint(s,phase,a,a.tint));
        CHECK(drawable(s,phase,a));
        const Size out=outputSize(s,Scale(scale));
        Rows got(size_t(out.w)*out.h);
        int expected=0;
        CHECK(gpu.draw(s,phase,Scale(scale),a,[&](int first,int to,const std::array<float,4>* rows){
            if(first!=expected || to<=first || to>out.h)return false;
            expected=to;
            std::copy_n(rows,size_t(to-first)*out.w,got.data()+size_t(first)*out.w);
            return true;
        }));
        CHECK(expected==out.h);
        const Band band=bandOf(s,a,Scale(scale),0,out.h);
        std::vector<_Float16> light(size_t(n)*band.height*s.w);
        fillBand(s,phase,a,band,light.data());
        std::vector<Pixel> row(out.w);
        double sum=0,peak=0,support=0; size_t far=0;
        for(int y=0;y<out.h;++y){
            CHECK(drawRow(s,phase,a,Scale(scale),band,light.data(),y,row));
            for(int x=0;x<out.w;++x){
                const auto& g=got[size_t(y)*out.w+x];
                support=std::max(support,std::abs(double(g[3])-row[x].support));
                double e=0;
                for(int i=0;i<3;++i){CHECK(std::isfinite(g[i]));e=std::max(e,std::abs(double(g[i])-row[x].linear[i]));}
                sum+=e*e; peak=std::max(peak,e); far+=e>.002;
            }
        }
        const double rms=std::sqrt(sum/got.size());
        std::cout<<"frames "<<n<<" scale "<<1+.5*scale<<" cfa "<<int(phase)<<" blend "<<int(a.blend)<<" rms "<<rms<<" peak "<<peak<<" beyond .002: "<<far<<" support "<<support<<'\n';
        // The hardware reads the votes in steps of 1/256, which shows where they jump from one cell to the next.
        CHECK(rms<5e-4 && peak<.03 && far*100<got.size() && support<.02*n);
        worst=std::max(worst,peak);
        last=std::move(a);
    }
    // What does not fit is declined, and the context stays usable.
    const auto phase=Bayer((k-1)%4+4);
    const auto keep=[](int,int,const std::array<float,4>*){return true;};
    const std::atomic<bool> stop{true};
    CHECK(!gpu.draw(s,phase,Scale::Double,last,keep,&stop));
    CHECK(!gpu.draw(s,phase,Scale::Double,last,[](int,int,const std::array<float,4>*){return false;}));
    Alignment bad=last; bad.tint={};
    CHECK(!gpu.draw(s,phase,Scale::Double,bad,keep));
    bad=last; bad.frames[1].mesh.residual[0].x=11;
    CHECK(!gpu.draw(s,phase,Scale::Double,bad,keep));
    bad=last; bad.tint.votes.pop_back();
    CHECK(!gpu.draw(s,phase,Scale::Double,bad,keep));
    DrawGpu::Stats stats;
    CHECK(gpu.draw(s,phase,Scale::Double,last,keep,nullptr,&stats) && stats.totalMs>0);
    CHECK(glGetError()==0);
    std::cout<<"worst peak "<<worst<<"\nPASS\n";
    }
    eglMakeCurrent(d,nullptr,nullptr,nullptr);
    eglDestroyContext(d,c);
    eglTerminate(d);
}
