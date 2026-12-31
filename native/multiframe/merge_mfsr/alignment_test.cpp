#include "Reference.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>

using namespace rawr::mfsr;
namespace {
constexpr Size size{160,128};
constexpr Offset shifts[]={{0,0},{3.53f,-2.21f},{-4.2f,5.45f},{1.09f,2.87f},
                           {6.48f,3.67f},{-3.76f,-1.38f},{2.8f,-5.78f},{-1.51f,4.26f}};
void require(bool ok,const char* what) {
    if(!ok) { std::fprintf(stderr,"FAIL %s\n",what); std::exit(1); }
}
// Continuous camera RGB target: crossed fine gratings, irregular edges and broad texture.
float scene(double x,double y,int c) {
    return float(.43+.035*c+.09*std::sin(.161*x+.072*y)+.08*std::cos(.248*y-.09*x)
        +.07*std::sin(.003*x*y+.1*y)+.045*std::tanh(3*std::sin(.43*x+.19*y))
        +.065*std::cos(1.91*x+.31*y+.52*c)+.045*std::sin(.13*x-1.82*y+.3*c));
}
struct Burst {
    std::vector<std::vector<float>> data;
    std::vector<Frame> frames;
    Burst(Bayer phase,bool occlusion=false,float shear=0,int count=8,float noise=.002f) {
        std::mt19937 rng(847);
        std::normal_distribution<float> normal(0,noise);
        constexpr int colors[]={0,1,1,2};
        for(int i=0;i<count;++i) {
            Offset d=shifts[i%8];
            auto& raw=data.emplace_back(size.w*size.h);
            for(int y=0;y<size.h;++y) for(int x=0;x<size.w;++x) {
                double v=y-d.y,u=x-d.x-(i? shear*(v-64):0);
                int c=colors[((y%2)*2+x%2)^int(phase)];
                float z=scene(u,v,c);
                if(occlusion && u>32+i*10 && u<60+i*10 && v>36 && v<92) z=.08f;
                raw[y*size.w+x]=z+normal(rng);
            }
            frames.push_back({raw});
        }
    }
};
float cubic(float a,float b,float c,float d,float t) {
    return b+.5f*t*(c-a+t*(2*a-5*b+4*c-d+t*(3*(b-c)+d-a)));
}
void benchmark(const Alignment& a,Scale scale) {
    auto s=outputSize(size,scale);
    std::vector<Pixel> row(s.w);
    double base=0,sr=0;
    int n=0;
    // Sample interior rows, comparing the same aligned frames and the same blend settings.
    for(int y=24;y<s.h-24;y+=17) {
        float v=(y+.5f)*size.h/s.h-.5f;
        std::vector<std::vector<Pixel>> low(4,std::vector<Pixel>(size.w));
        for(int j=0;j<4;++j)
            require(reconstructRow(size,Bayer::RGGB,a.frames,Scale::Native,Blend::Freeze,
                    .002f,int(v)-1+j,low[j],a.anchor),"native row");
        require(reconstructRow(size,Bayer::RGGB,a.frames,scale,Blend::Freeze,.002f,y,row,a.anchor),"SR row");
        for(int x=24;x<s.w-24;++x) for(int c=0;c<3;++c) {
            float u=(x+.5f)*size.w/s.w-.5f;
            float p[4];
            for(int j=0;j<4;++j) {
                auto l=&low[j][int(u)-1];
                p[j]=cubic(l[0].linear[c],l[1].linear[c],l[2].linear[c],l[3].linear[c],u-int(u));
            }
            float expected=scene(u,v,c);
            float b=cubic(p[0],p[1],p[2],p[3],v-int(v))-expected;
            float e=row[x].linear[c]-expected;
            sr+=e*e; base+=b*b; ++n;
        }
    }
    std::printf("%dx%d %d samples, native+bicubic %.6f direct %.6f\n",s.w,s.h,n,
                std::sqrt(base/n),std::sqrt(sr/n));
    require(sr<base,"direct reconstruction vs same burst");
}
void registration(Bayer phase,bool moving=false,float shear=0) {
    Burst b(phase,moving,shear);
    Alignment a;
    require(alignBurst(size,phase,b.frames,a),"registration");
    double global=0,local=0;
    int n=0;
    for(int i=1;i<8;++i) {
        auto& f=a.frames[i];
        require(f.quality>0,"retained usable frame");
        for(int y=16;y<128;y+=32) for(int x=16;x<160;x+=32) {
            if(moving && y>30 && y<98) continue;
            Offset r=f.mesh.at(x,y);
            float dx=f.dx-shifts[i].x-shear*(y-64), dy=f.dy-shifts[i].y;
            global+=dx*dx+dy*dy; local+=(dx+r.x)*(dx+r.x)+(dy+r.y)*(dy+r.y); ++n;
        }
    }
    std::printf("CFA %d moving %d shear %.3f RMS global %.4f local %.4f px\n",
                int(phase),moving,shear,std::sqrt(global/n),std::sqrt(local/n));
    require(std::sqrt(local/n)<.25,"motion error");
    if(shear) require(local<global,"shear improvement");
    if(moving) {
        std::vector<Pixel> row(size.w);
        for(auto m:{Blend::Freeze,Blend::Remove,Blend::Blur}) {
            require(reconstructRow(size,phase,a.frames,Scale::Native,m,.002f,64,row),"occlusion row");
            float g=row[55].linear[1];
            std::printf("mode %d green %.4f support %.2f distant support %.2f\n",
                        int(m),g,row[55].support,row[138].support);
            require(row[138].support>6,"static background");
            if(m==Blend::Freeze) require(g<.1,"anchor occluder");
            if(m==Blend::Remove) require(std::abs(g-scene(55,64,1))<.08,"revealed background");
            if(m==Blend::Blur) require(g>.14 && g<scene(55,64,1),"temporal blur");
        }
    } else if(!shear && phase==Bayer::RGGB) {
        benchmark(a,Scale::OneAndHalf);
        benchmark(a,Scale::Double);
    }
}
// Exact equality on purpose: the thread count must not change a single bit.
bool same(const Alignment& x,const Alignment& y) {
    if(x.anchor!=y.anchor || x.frames.size()!=y.frames.size()) return false;
    for(size_t i=0;i<x.frames.size();++i) {
        const Frame &p=x.frames[i],&q=y.frames[i];
        if(p.dx!=q.dx || p.dy!=q.dy || p.quality!=q.quality || p.sharpness!=q.sharpness ||
           p.mesh.columns!=q.mesh.columns || p.mesh.rows!=q.mesh.rows ||
           !std::equal(p.mesh.residual.begin(),p.mesh.residual.end(),q.mesh.residual.begin(),q.mesh.residual.end(),
                       [](Offset u,Offset v) { return u.x==v.x && u.y==v.y; })) return false;
    }
    return true;
}
void threading() {
    Burst b(Bayer::RGGB,true,.012f,16);
    std::fill(b.data[5].begin(),b.data[5].end(),.4f);
    Alignment serial,threaded;
    require(alignBurst(size,Bayer::RGGB,b.frames,serial,0,{},nullptr,1) && !serial.frames[5].quality,"serial");
    for(unsigned n:{0u,2u,5u,64u})
        require(alignBurst(size,Bayer::RGGB,b.frames,threaded,0,{},nullptr,n) && same(serial,threaded),"threads");
    std::atomic<bool> cancel{true};
    Alignment untouched;
    require(!alignBurst(size,Bayer::RGGB,b.frames,untouched,0,{},&cancel) && untouched.frames.empty(),"cancel");
}
}
int main() {
    threading();
    for(int i=0;i<4;++i) registration(Bayer(i));
    registration(Bayer::RGGB,true);
    registration(Bayer::RGGB,false,.012f);
    Alignment a;
    Burst b(Bayer::RGGB,false,0,16);
    for(size_t n=0;n<4;++n) require(!alignBurst(size,Bayer::RGGB,{b.frames.data(),n},a),"minimum");
    for(size_t n=4;n<=16;++n) {
        require(alignBurst(size,Bayer::RGGB,{b.frames.data(),n},a,n-1),"count");
        require(a.anchor==n-1 && a.frames.size()==n && a.frames[0].quality>0,"selected anchor");
    }
    b.frames.resize(32,b.frames.front());
    require(alignBurst(size,Bayer::RGGB,b.frames,a),"32 frames");
    b.frames.push_back(b.frames.front());
    require(!alignBurst(size,Bayer::RGGB,b.frames,a),"33 frames");
    b.frames.resize(4);
    b.frames[0].quality=0;
    require(alignBurst(size,Bayer::RGGB,b.frames,a) && a.anchor==1,"first usable");
    std::fill(b.data[1].begin(),b.data[1].end(),.4f);
    b.frames[2].raw=b.data[1];
    require(alignBurst(size,Bayer::RGGB,b.frames,a) && !a.frames[2].quality,"flat fallback");
    b.frames[2].raw={};
    require(!alignBurst(size,Bayer::RGGB,b.frames,a),"short input");
    std::puts("PASS");
}
