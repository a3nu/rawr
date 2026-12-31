#pragma once
// Paired noise and resolution check on a synthetic 160 x 128 centre crop.
#include "Reference.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <numbers>
#include <random>
#include <stdexcept>
#include <string_view>
#include <string>
using namespace rawr::mfsr;
namespace {
constexpr Size s{160,128};
constexpr double tau=2*std::numbers::pi;
using Z=std::complex<double>;
struct Wave { double x,y,amp,phase,hue; };
// Integer horizontal bins over the central 96 raw pixels. Camera-linear scene.
Wave chart[]={
    {2,3,.085,.31,.12},{4,-1.6,.072,2.12,-.14},{7,5,.041,.88,.3},
    {5,-7,.036,2.2,-.22},{9,2.5,.023,.91,.16},{14,-4,.034,.11,-.12},
    {25,6,.025,1.73,.32},{37,-5,.041,.71,.27},{58,9,.074,2.71,0}
};
double sinc(double x) {return x==0?1:std::sin(x)/x;}
double aperture(Wave w,double scale) {
    return sinc(.5*tau*w.x/(96*scale))*sinc(.5*tau*w.y/(96*scale));
}
struct Path {
    double x[32],y[32],mx{},my{},spread{};
    Path(double px,double t0,double duration,double phase,double residual) {
        for(int k=0;k<32;++k) {
            double t=t0+duration*(k+.5)/32;
            x[k]=px*(.71*std::sin(tau*.87*t+phase)+.23*std::sin(tau*8.3*t+1.2)
                 +.17*std::sin(tau*3.77*t+.3));
            y[k]=px*(.66*std::sin(tau*1.31*t+1.9)+.21*std::cos(tau*9.7*t+phase)
                 +.18*std::cos(tau*3.21*t+.2));
            mx+=x[k]/32; my+=y[k]/32;
        }
        // Sensitivity model, not a controller. Hold the observed frame centres
        // fixed while varying the residual motion around each exposure mean.
        if(residual!=1.) for(int k=0;k<32;++k) {
            x[k]=mx+residual*(x[k]-mx);
            y[k]=my+residual*(y[k]-my);
        }
        for(int k=0;k<32;++k) spread+=(std::pow(x[k]-mx,2)+std::pow(y[k]-my,2))/32;
        spread=std::sqrt(spread);
    }
};
using Triple=std::array<double,3>;
inline double reference(double x,double y,int c,double scale) {
    double truth=.5;
    for(auto w:chart) truth+=w.amp*aperture(w,scale)*std::cos(tau*(w.x*x+w.y*y)/96+w.phase+w.hue*(c-1));
    return truth;
}
inline void simulate(int seed,int mm,int shutter,int iso,int n,std::vector<std::vector<float>>& raw,
              std::vector<Frame>& frames,std::vector<Offset>& centres){
    double shot=iso/100./40000;
    double coeff[8];
    for(int k=0;k<4;++k){
        double a=shot*(k==3?1.25:k==0?1.1:1.);
        coeff[2*k]=a; coeff[2*k+1]=9*a*a;
    }
    Noise model=Noise::fromProfile(iso,coeff);
    raw.assign(n,std::vector<float>(s.w*s.h));
    frames.clear(); centres.clear();
    std::mt19937 gen(6271+seed);
    std::normal_distribution<double> normal;
    double duration=1./shutter,px=5100.*mm/std::hypot(36.,24.)*(seed?145:75)*1.e-6;
    double ax=0,ay=0;
    for(int i=0;i<n;++i){
        Path p(px,seed*.617+i*(duration+.003),duration,.93+seed*1.99,.35);
        if(!i){ax=p.mx;ay=p.my;}
        centres.push_back({float(p.mx-ax),float(p.my-ay)});
        for(auto w:chart){
            Z k{};
            for(int j=0;j<32;++j)
                k+=std::polar(w.amp*aperture(w,1)/32,w.phase+tau*((ax-p.x[j])*w.x+(ay-p.y[j])*w.y)/96);
            Z step=std::polar(1.,tau*w.x/96),hue[]={std::polar(1.,-w.hue),Z{1,0},std::polar(1.,w.hue)};
            for(int y=0;y<s.h;++y){
                Z value=k*std::polar(1.,tau*w.y*y/96);
                for(int x=0;x<s.w;++x,value*=step) raw[i][y*s.w+x]+=(value*hue[(x&1)+(y&1)]).real();
            }
        }
        for(int y=0;y<s.h;++y) for(int x=0;x<s.w;++x){
            auto& q=raw[i][y*s.w+x];
            int site=(x&1)+2*(y&1);
            double signal=std::abs(y-p.my+ay-64)<18?.12:.5+q;
            std::poisson_distribution<int> photons(signal/model.shot[site]);
            q=photons(gen)*model.shot[site]+normal(gen)*std::sqrt(model.read[site]);
        }
        frames.push_back(Frame{raw[i]}); frames.back().noise=model;
    }
}
}
