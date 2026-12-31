// Paired alias test. The two targets agree at every integer sample in frame zero.
// Input coordinates are in raw photosites. Exact shifts are restricted to oracle controls.
#include "Reference.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <numbers>
#include <random>
#include <stdexcept>
using namespace rawr::mfsr;
namespace {
enum class Path { Auto, Exact, GridAuto, GridExact, Fresh };
Path path=Path::Auto;
constexpr Size s{160,128};
constexpr double tau=2*std::numbers::pi;
constexpr double amplitude=.055; // common contrast AFTER the sensor aperture
using Z=std::complex<double>;
struct Pattern { double fx,fy; };
struct Measurement {
    Z high{},low{};
    double chroma=0;
    int samples=0;
    void add(RGB rgb,double fine,double coarse) {
        double y=(rgb[0]+2*rgb[1]+rgb[2])*.25;
        high+=std::polar(1.,-fine)*(y-.5);
        low+=std::polar(1.,-coarse)*(y-.5);
        chroma+=(std::pow(rgb[0]-rgb[1],2)+std::pow(rgb[2]-rgb[1],2))*.5;
        ++samples;
    }
    void finish() {
        high*=2./(samples*amplitude); low*=2./(samples*amplitude);
        chroma=std::sqrt(chroma/samples);
    }
};
struct Result { Measurement sr,base; double err{}; int used{}; };
double cubic(double a,double b,double c,double d,double t) {
    return b+.5*t*(c-a+t*(2*a-5*b+4*c-d+t*(3*(b-c)+d-a)));
}
double sinc(double x) { return x==0?1:std::sin(x)/x; }
Result measure(Pattern p,int seed,int count,Scale scale,bool fine,bool still,
               double noise,double blur,std::vector<float>& first) {
    std::mt19937 gen(seed);
    std::uniform_real_distribution<double> jitter(-5.,5.);
    std::normal_distribution<double> normal(0,noise);
    double phase=.71*seed;
    // Analytic integration of a rectangular pixel aperture. Equalize the two
    // projected amplitudes so a single frame contains no contrast clue.
    double fx=fine?p.fx:p.fx-1;
    double aperture=sinc(tau*fx/2)*sinc(tau*p.fy/2);
    double sceneAmplitude=amplitude/aperture;
    std::vector<std::vector<float>> data(count,std::vector<float>(s.w*s.h));
    std::vector<Frame> frames;
    std::vector<Offset> shifts;
    for(int i=0;i<count;++i) {
        double dx=jitter(gen),dy=jitter(gen);
        if(!i || still) dx=dy=0;
        if(path==Path::GridAuto || path==Path::GridExact) { dx=.5*(i%4); dy=.5*(i/4); }
        shifts.push_back({float(dx),float(dy)});
        // Matched contrast stress at both frequencies. Preserve a
        // matched anchor. Its transfer is applied to the fine/coarse pair equally.
        double contrast=sceneAmplitude*aperture*sinc(tau*p.fx*blur/2);
        for(int y=0;y<s.h;++y) for(int x=0;x<s.w;++x) {
            double u=x-dx,v=y-dy;
            // Registration texture has integer cycles over the measured width.
            double base=.5+.079*std::sin(tau*(3*u+2*v)/96)
                         +.065*std::cos(tau*(5*u-3*v)/96)
                         +.052*std::sin(tau*(7*u+4*v)/96+.5)
                         +.042*std::cos(tau*(u-6*v)/96);
            if(path==Path::Fresh) base+=.042*std::cos(tau*(4*u+2.35*v)/96+.85)
                +.037*std::sin(tau*(6*u-1.45*v)/96+.33)+.028*std::sin(tau*(2*u+.003*v*v)/96);
            double angle=tau*(p.fx*u+p.fy*v)+phase;
            // Subtract integer cycles analytically for bit-identical static samples.
            if(!fine) angle+=tau*dx;
            data[i][y*s.w+x]=float(base+contrast*std::cos(angle)+normal(gen));
        }
        frames.push_back({data[i]});
    }
    if(fine) first=data[0];
    else if(first!=data[0]) throw std::runtime_error("anchor mismatch");
    Alignment a;
    if(!alignBurst(s,Bayer::RGGB,frames,a)) throw std::runtime_error("alignment");
    if(path==Path::Exact || path==Path::GridExact) {
        a.frames=frames;
        for(int i=0;i<count;++i) { a.frames[i].dx=shifts[i].x; a.frames[i].dy=shifts[i].y; }
    }
    Result result;
    for(int i=0;i<count;++i) if(a.frames[i].quality) {
        result.err+=std::pow(a.frames[i].dx-shifts[i].x,2)+std::pow(a.frames[i].dy-shifts[i].y,2);
        ++result.used;
    }
    result.err=std::sqrt(result.err/std::max(1,result.used-1));
    Size o=outputSize(s,scale);
    double ratio=double(o.w)/s.w;
    std::vector<Pixel> row(o.w),native[4];
    for(int y0:{29,46,65,84,97}) {
        int y=int(y0*ratio);
        double v=(y+.5)/ratio-.5;
        if(!reconstructRow(s,Bayer::RGGB,a.frames,scale,Blend::Freeze,noise,y,row))
            throw std::runtime_error("sr row");
        for(int j=0;j<4;++j) {
            native[j].resize(s.w);
            if(!reconstructRow(s,Bayer::RGGB,a.frames,Scale::Native,Blend::Freeze,noise,
                               int(v)+j-1,native[j])) throw std::runtime_error("base row");
        }
        for(int x=int(32*ratio);x<int(128*ratio);++x) {
            double u=(x+.5)/ratio-.5;
            double h=tau*(p.fx*u+p.fy*v)+phase,l=h-tau*u;
            RGB base{};
            for(int c=0;c<3;++c) {
                double line[4];
                for(int j=0;j<4;++j) {
                    auto q=&native[j][int(u)-1];
                    line[j]=cubic(q[0].linear[c],q[1].linear[c],q[2].linear[c],q[3].linear[c],u-int(u));
                }
                base[c]=float(cubic(line[0],line[1],line[2],line[3],v-int(v)));
            }
            result.sr.add(row[x].linear,h,l);
            result.base.add(base,h,l);
        }
    }
    result.sr.finish(); result.base.finish();
    return result;
}
// Both images must favour their true frequency by 2:1 in amplitude, with
// <=20 degrees phase error and >=15% sensor contrast retained.
bool resolves(Z wanted,Z alias) {
    return std::abs(wanted)>=.15 && std::abs(wanted)>=2*std::abs(alias)
        && std::abs(std::arg(wanted))<=tau/18;
}
void trial(Pattern p,int seed,int n,Scale scale,bool still,double noise,double blur) {
    std::vector<float> anchor;
    auto f=measure(p,seed,n,scale,true,still,noise,blur,anchor);
    auto c=measure(p,seed,n,scale,false,still,noise,blur,anchor);
    if(still && (f.sr.high!=c.sr.high || f.sr.low!=c.sr.low))
        throw std::runtime_error("static twins differ");
    bool fine=resolves(f.sr.high,f.sr.low), coarse=resolves(c.sr.low,c.sr.high);
    bool base=resolves(f.base.high,f.base.low)&&resolves(c.base.low,c.base.high);
    const char* label[]={"auto","exact","grid-auto","grid-exact","fresh"};
    if(path==Path::Auto && !still && noise==.002 && !blur && f.err>1.) std::fprintf(stderr,"Large shift RMS %.3f\n",f.err);
    std::printf("%s,",label[int(path)]);
    std::printf("%.4f,%.4f,%d,%d,%.1f,%d,%.3f,%.2f,%d,%d,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%d,%d,%d,%d\n",
        p.fx,p.fy,seed,n,scale==Scale::Double?2.:1.5,still,noise,blur,f.used,c.used,
        f.err,std::abs(f.sr.high),std::abs(f.sr.low),std::arg(f.sr.high)*360/tau,
        std::abs(c.sr.low),std::abs(c.sr.high),f.sr.chroma,fine,coarse,fine&&coarse,base);
}
}
int main(int argc,char**) {
    std::puts("path,fx,fy,seed,frames,scale,still,noise,blur,used_fine,used_coarse,shift_rms,fine_response,fine_alias,phase_deg,coarse_response,coarse_alias,chroma_rms,fine_ok,coarse_ok,pair_ok,bicubic_pair_ok");
    if(argc>2) {
        path=Path::Fresh;
        for(auto p:{Pattern{55./96,.07},Pattern{59./96,-.11},Pattern{63./96,.04},Pattern{67./96,-.16}})
            for(auto scale:{Scale::OneAndHalf,Scale::Double})
                for(int n:{4,8,12,16}) for(int seed:{302,907}) trial(p,seed,n,scale,false,.002,0);
        return 0;
    }
    if(argc>1) {
        for(auto test:{Path::GridAuto,Path::GridExact,Path::Exact}) {
            path=test;
            for(auto p:{Pattern{.5625,0},Pattern{.625,.125},Pattern{.6875,0}})
                for(auto scale:{Scale::OneAndHalf,Scale::Double}) {
                    trial(p,41,16,scale,false,.002,0);
                    if(test==Path::Exact) trial(p,41,8,scale,false,.002,0);
                }
        }
        return 0;
    }
    for(auto p:{Pattern{.5625,0},Pattern{.625,.125},Pattern{.6875,0}}) {
        for(auto scale:{Scale::OneAndHalf,Scale::Double}) {
            trial(p,41,8,scale,true,.002,0);
            for(int n:{4,8,12,16}) for(int seed:{41,79,118}) trial(p,seed,n,scale,false,.002,0);
            trial(p,41,12,scale,false,.018,0);
            trial(p,41,12,scale,false,.002,1.);
        }
    }
}
