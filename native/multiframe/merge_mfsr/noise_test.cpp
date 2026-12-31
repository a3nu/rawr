#include "Collector.h"
#include <cmath>
#include <cstdio>
#include <random>
#include <stdexcept>
#include <string_view>
using namespace rawr::mfsr;
namespace {
bool unseen=false, trialKernel=false;
constexpr Size s{160,128};
constexpr double tau=6.283185307179586;
void check(bool v){ if(!v) throw std::runtime_error("noise check"); }
double scene(double x,double y,int c,double level) {
    if(unseen) {
        if(y>=42 && y<=80) return level*(1+.04*(c-1));
        return level*(1+.16*std::sin(.13*x+.17*y)+.12*std::cos(.28*y-.08*x)
           +.16*std::sin(.003*x*y+.12*y)+.16*std::cos(.4*x+.21*y+.3*c)
           +.08*std::sin(.14*x+1.31*y)+.12*std::cos(tau*(58*x+9*y)/96));
    }
    return level*(1+.2*std::sin(.17*x+.05*y)+.18*std::cos(.21*y-.1*x)
       +.12*std::sin(.002*x*y+.31*y)+.1*std::cos(.79*x+.13*y+.15*c)
       +.1*std::sin(.27*x+1.86*y)+.12*std::cos(tau*(58*x+9*y)/96));
}
void trial(int iso,double level,int seed,int n) {
    // Hypothetical sensor. Exposure falls inversely with gain, mean RAW fixed.
    double shot=iso/100./40000,read=3*shot;
    double coefficients[8];
    for(int k=0;k<4;++k) {
        double gain=k==0?1.1:k==3?1.25:1;
        coefficients[2*k]=shot*gain; coefficients[2*k+1]=read*read*gain*gain;
    }
    auto model=Noise::fromProfile(iso,coefficients);
    std::mt19937 shifts(seed),rng(seed+191);
    std::uniform_real_distribution<double> offset(-5,5);
    std::normal_distribution<double> normal;
    std::vector<std::vector<float>> raw(n,std::vector<float>(s.w*s.h));
    std::vector<Frame> frames;
    for(int i=0;i<n;++i) {
        double dx=i?offset(shifts):0,dy=i?offset(shifts):0;
        for(int y=0;y<s.h;++y) for(int x=0;x<s.w;++x) {
            int k=(x&1)+2*(y&1);
            double v=scene(x-dx,y-dy,(x&1)+(y&1),level);
            std::poisson_distribution<int> photons(v/model.shot[k]);
            raw[i][s.w*y+x]=photons(rng)*model.shot[k]+normal(rng)*std::sqrt(model.read[k]);
        }
        frames.push_back(Frame{raw[i]});
        frames.back().noise=model;
    }
    Alignment a;
    check(alignBurst(s,Bayer::RGGB,frames,a));
    check(a.frames[0].noise.iso==iso);
    auto fixed=a.frames;
    if(!trialKernel) for(auto& f:fixed) f.noise={};
    std::printf("%d,%.2f,%d,%d,%zu",iso,level,seed,n,assess(a,Scale::Double).usable);
    for(const auto* burst:{&fixed,&a.frames}) {
        double mse=0,colour=0,re=0,im=0,aliasRe=0,aliasIm=0;
        int count=0;
        std::vector<Pixel> row(2*s.w);
        for(int y:{42,81,119,167,203}) {
            if(unseen && y!=119) continue;
            check(reconstructRow(s,Bayer::RGGB,*burst,Scale::Double,Blend::Freeze,.004f,y,row,0,trialKernel && burst==&a.frames?Pooling::TextureTrial:Pooling::Adaptive));
            for(int x=64;x<256;++x) {
                double u=(x+.5)/2-.5,v=(y+.5)/2-.5;
                auto rgb=row[x].linear;
                double error[3];
                for(int c=0;c<3;++c) {
                    error[c]=rgb[c]-scene(u,v,c,level);
                    mse+=error[c]*error[c];
                }
                colour+=std::pow(error[0]-error[1],2)+std::pow(error[2]-error[1],2);
                double l=(rgb[0]+2*rgb[1]+rgb[2])*.25-level,t=tau*(58*u+9*v)/96;
                re+=l*std::cos(t); im+=l*std::sin(t);
                aliasRe+=l*std::cos(t-tau*u); aliasIm+=l*std::sin(t-tau*u);
                ++count;
            }
        }
        double response=unseen?0:std::hypot(re,im)*2/(count*.12*level);
        double alias=std::hypot(aliasRe,aliasIm)*2/(count*.12*level);
        int detail=unseen?-1:response>=.15 && response>=2*alias && std::abs(std::atan2(im,re))<=tau/18;
        std::printf(",%.8f,%.8f,%.5f,%d",std::sqrt(mse/(3*count)),std::sqrt(colour/(2*count)),response,detail);
    }
    std::puts("");
}
}
int main(int argc,char** argv){
    unseen=argc>=2 && std::string_view(argv[1])=="--holdout";
    trialKernel=argc==2 && std::string_view(argv[1])=="--shadow";
    double pairs[]={.001,.00001,.001,.00001,.001,.00001,.001,.00001};
    auto m=Noise::fromProfile(400,pairs,2);
    check(m.iso==400 && std::abs(m.variance(0,.1f)-.00024)<1.e-9);
    check(!Noise::fromProfile(400,{}).iso && !Noise::fromProfile(0,pairs).iso);
    pairs[1]=-1; check(!Noise::fromProfile(400,pairs).iso);
    std::puts("iso,level,seed,frames,usable,old_rmse,old_chroma,old_response,old_pass,new_rmse,new_chroma,new_response,new_pass");
    if(trialKernel){
        for(double level:{.03,.35}) for(int seed=9021;seed<9033;++seed)
            for(int n:{4,8,16}) trial(12800,level,seed,n);
        return 0;
    }
    for(int iso:{100,400,800,1600,3200,6400,12800}) for(double level:{.03,.35})
        for(int seed:{117,241,831}) for(int n:{4,8,16}) trial(iso,level,seed+(unseen?2117:0)+(argc>2?4301:0),n);
}
