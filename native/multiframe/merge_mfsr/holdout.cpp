// Independent of the alignment fixture: seeded, finite-aperture, random-frequency scenes.
// Report failures and regressions too. No pass threshold on the comparative metric.
#include "Reference.h"
#include <cmath>
#include <cstdio>
#include <random>
using namespace rawr::mfsr;

namespace {
constexpr Size s{144,112};
struct Wave { double x,y,phase,hue; };
struct Scene {
    Wave waves[22];
    explicit Scene(unsigned seed) {
        std::mt19937 gen(seed);
        std::uniform_real_distribution<double> u(0,1);
        for(int i=0;i<22;++i) {
            double f=i<12 ? .08+.45*u(gen) : .62+1.93*u(gen);
            double t=6.283185*u(gen);
            waves[i]={f*std::cos(t),f*std::sin(t),6.283185*u(gen),.6*u(gen)-.3};
        }
    }
    float value(double x,double y,int c,double pitch) const {
        auto sinc=[](double t) { return t==0?1:std::sin(t)/t; };
        double z=.46+.025*c;
        for(auto w:waves) z+=.024*sinc(w.x*pitch/2)*sinc(w.y*pitch/2)*
            std::sin(x*w.x+y*w.y+w.phase+c*w.hue);
        return float(z);
    }
};
float bicubic(float a,float b,float c,float d,float x) {
    return b+.5f*x*((c-a)+x*((2*a-5*b+4*c-d)+x*(3*(b-c)+d-a)));
}
bool evaluate(int seed,int count,float sigma) {
    Scene scene(seed);
    std::mt19937 gen(seed+973);
    std::uniform_real_distribution<float> offset(-7,7);
    std::normal_distribution<float> noise(0,sigma);
    std::vector<std::vector<float>> raw(count,std::vector<float>(s.w*s.h));
    std::vector<Frame> burst;
    for (auto& plane:raw) {
        float dx=burst.empty()?0:offset(gen),dy=burst.empty()?0:offset(gen);
        for(int y=0;y<s.h;++y) for(int x=0;x<s.w;++x)
            plane[y*s.w+x]=scene.value(x-dx,y-dy,(x%2)+(y%2),1)+noise(gen);
        burst.push_back({plane});
    }
    Alignment a;
    if(!alignBurst(s,Bayer::RGGB,burst,a)) return false;
    int used=0;
    for(auto& f:a.frames) used+=f.quality>0;
    std::printf("seed %d sigma %.3f used %d/%d",seed,sigma,used,count);
    for(auto scale:{Scale::OneAndHalf,Scale::Double}) {
        Size o=outputSize(s,scale);
        std::vector<Pixel> high(o.w), low[4];
        double e=0,b=0;
        int n=0;
        for(int y=27;y<o.h-23;y+=31) {
            double v=(y+.5)*s.h/o.h-.5;
            for(int j=0;j<4;++j) {
                low[j].resize(s.w);
                if(!reconstructRow(s,Bayer::RGGB,a.frames,Scale::Native,Blend::Freeze,sigma,
                                   int(v)+j-1,low[j])) return false;
            }
            if(!reconstructRow(s,Bayer::RGGB,a.frames,scale,Blend::Freeze,sigma,y,high)) return false;
            for(int x=25;x<o.w-25;++x) for(int c=0;c<3;++c) {
                double u=(x+.5)*s.w/o.w-.5;
                float p[4];
                for(int j=0;j<4;++j) {
                    auto q=&low[j][int(u)-1];
                    p[j]=bicubic(q[0].linear[c],q[1].linear[c],q[2].linear[c],q[3].linear[c],u-int(u));
                }
                float truth=scene.value(u,v,c,double(s.w)/o.w);
                float delta=bicubic(p[0],p[1],p[2],p[3],v-int(v))-truth;
                b+=delta*delta;
                e+=std::pow(high[x].linear[c]-truth,2);
                ++n;
            }
        }
        std::printf(" | %.1fx base %.6f SR %.6f gain %+.2f%%",double(o.w)/s.w,
                    std::sqrt(b/n),std::sqrt(e/n),100*(1-std::sqrt(e/b)));
    }
    std::puts("");
    return true;
}
}
int main() {
    for(float sigma:{.002f,.018f}) for(int seed:{142,910,2153,37,165,678,1031,1777,2946,7041}) for(int n:{4,6,8,12,16})
        if(!evaluate(seed,n,sigma)) return 1;
    return 0;
}
