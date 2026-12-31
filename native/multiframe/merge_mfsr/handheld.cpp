// Synthetic centre crop of a 4080x3060 sensor. No device-specific OIS assumptions.
#include "Reference.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <numbers>
#include <random>
#include <stdexcept>
#include <string_view>
using namespace rawr::mfsr;
namespace {
constexpr Size s{160,128};
constexpr double tau=2*std::numbers::pi;
using Z=std::complex<double>;
struct Wave { double x,y,amp,phase,hue; };
// Integer horizontal bins over the central 96 raw pixels. Camera-linear scene.
constexpr Wave chart[]={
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
bool baseline=false;
void run(int mm,int shutter,double urad,int n,int path,double residual=1.) {
    double t=1./shutter;
    // 35 mm equivalent diagonal and residual angular displacement in microradians.
    double px=5100.*mm/std::hypot(36.,24.)*urad*1e-6;
    std::vector<Path> paths;
    std::vector<std::vector<float>> planes(n,std::vector<float>(s.w*s.h));
    std::vector<Frame> burst;
    std::mt19937 rng(6321+path);
    std::normal_distribution<float> noise(0,.004);
    double smear=0,step2=0;
    for(int i=0;i<n;++i) {
        const auto& p=paths.emplace_back(px,path*.617+i*std::max(1./30,t+.003),t,.93+path*1.99,residual);
        if(i) step2+=std::pow(p.mx-paths[i-1].mx,2)+std::pow(p.my-paths[i-1].my,2);
        smear+=p.spread/n;
        double dx=paths[0].mx,dy=paths[0].my;
        // Integrate each wave over the full trajectory, before CFA sampling.
        for(auto w:chart) {
            Z k{};
            for(int j=0;j<32;++j)
                k+=std::polar(w.amp*aperture(w,1)/32,w.phase+tau*((dx-p.x[j])*w.x+(dy-p.y[j])*w.y)/96);
            Z step=std::polar(1.,tau*w.x/96);
            for(int y=0;y<s.h;++y) {
                Z v=k*std::polar(1.,tau*w.y*y/96);
                Z hue[]={std::polar(1.,-w.hue),Z{1,0},std::polar(1.,w.hue)};
                for(int x=0;x<s.w;++x,v*=step)
                    planes[i][y*s.w+x]+=(v*hue[x%2+y%2]).real();
            }
        }
        for(auto& v:planes[i]) v+=.5f+noise(rng);
        burst.push_back({planes[i]});
    }
    Alignment a;
    const bool crop=mm==170 || mm==460;
    Geometry geometry{float(crop?mm/2:mm),crop?2.f:1.f,{4080,3060}};
    if(!alignBurst(s,Bayer::RGGB,burst,a,0,baseline?Geometry{}:geometry)) throw std::runtime_error("burst rejected");
    int used=0;
    double err=0;
    for(int i=0;i<n;++i) if(a.frames[i].quality>0) {
        ++used;
        err+=std::pow(a.frames[i].dx-paths[i].mx+paths[0].mx,2)+
             std::pow(a.frames[i].dy-paths[i].my+paths[0].my,2);
    }
    for(auto scale:{Scale::OneAndHalf,Scale::Double}) {
        double ratio=scale==Scale::Double?2.:1.5;
        std::vector<Pixel> row(outputSize(s,scale).w);
        Z wanted{},alias{};
        int samples=0;
        double mse=0;
        for(int y0:{32,59,84}) {
            int y=int(y0*ratio);
            if(!reconstructRow(s,Bayer::RGGB,a.frames,scale,Blend::Freeze,.004f,y,row,a.anchor))
                throw std::runtime_error("row rejected");
            for(int x=int(32*ratio);x<int(128*ratio);++x) {
                double u=(x+.5)/ratio-.5,v=(y+.5)/ratio-.5;
                auto rgb=row[x].linear;
                for(int c=0;c<3;++c) {
                    double truth=.5;
                    for(auto w:chart)
                        truth+=w.amp*aperture(w,ratio)*std::cos(tau*(w.x*u+w.y*v)/96+w.phase+w.hue*(c-1));
                    mse+=std::pow(rgb[c]-truth,2);
                }
                double l=(rgb[0]+2*rgb[1]+rgb[2])*.25-.5;
                auto w=chart[8];
                double angle=tau*(w.x*u+w.y*v)/96+w.phase;
                wanted+=l*std::polar(1.,-angle);
                alias+=l*std::polar(1.,tau*u-angle);
                ++samples;
            }
        }
        double factor=2./(samples*chart[8].amp*aperture(chart[8],1));
        double response=std::abs(wanted)*factor,ghost=std::abs(alias)*factor;
        double phase=std::arg(wanted)*360/tau;
        bool ok=response>=.15 && response>=2*ghost && std::abs(phase)<=20;
        if(residual!=1.) std::printf("%.2f,%.6f,",residual,std::sqrt(step2/(n-1)));
        std::printf("%d,%d,%d,%.0f,%d,%.1f,%.5f,%d,%.5f,%.6f,%.5f,%.5f,%.2f,%d\n",path,mm,shutter,urad,n,ratio,
            smear,used,std::sqrt(err/std::max(1,used-1)),std::sqrt(mse/(3*samples)),response,ghost,phase,ok);
    }
}
}
int main(int argc,char** argv) {
    baseline=argc==2 && std::string_view(argv[1])=="--legacy-ois";
    bool ois=baseline || (argc==2 && std::string_view(argv[1])=="--ois");
    if(argc>1 && !ois) return 2;
    if(ois) std::printf("within_exposure_fraction,adjacent_shift_rms_px,");
    std::puts("path,mm_eq,shutter_den,residual_urad,frames,scale,smear_rms_px,used,shift_rms,rgb_rmse,response,alias,phase_deg,detail_ok");
    for(int path=0;path<3;++path) for(int mm:{14,35,85,170,230,460}) for(int shutter:{500,30,8,4})
        for(double level:{70.,240.}) {
            if(ois) {
                for(double residual:{.25,.5}) run(mm,shutter,level,8,path,residual);
            } else {
                for(int count:{8,12}) run(mm,shutter,level,count,path);
            }
        }
}
