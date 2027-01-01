#include "Deblur.h"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>
namespace rawr::mfsr {
namespace {
constexpr double kernelVariance=.104; // squared photosites
constexpr double floorPower=.08;      // limits the gain where little contrast is left
constexpr float passNoise=2.7f;       // detail must exceed this many times the noise power it would add
}
Deblur::Deblur(Scale scale) {
    const double s=(int(scale)+2)*.5;
    const double variance=kernelVariance+(1-1/(s*s))/12;
    // Inverse transform of the gain over the output's band, by the midpoint rule.
    constexpr int n=64;
    double full[radius+1][radius+1]{},sum=0,power=0;
    for(int j=0;j<n;++j)for(int i=0;i<n;++i){
        const double u=(i+.5)/(2*n),v=(j+.5)/(2*n); // cycles per output pixel
        const double h=std::exp(-2*std::numbers::pi*std::numbers::pi*variance*s*s*(u*u+v*v));
        const double gain=h*(1+floorPower)/(h*h+floorPower);
        // Noise reaches the output with the same loss as detail: this is what the change carries of it, as a share of
        // one sample's variance over the frames. Measured .113 at 2x, 1.08 times this sum.
        power+=(gain-1)*(gain-1)*h*h*s*s/(n*n);
        for(int y=0;y<=radius;++y)for(int x=0;x<=radius;++x)
            full[y][x]+=gain*std::cos(2*std::numbers::pi*u*x)*std::cos(2*std::numbers::pi*v*y)/(n*n);
    }
    for(int y=0;y<=radius;++y)for(int x=0;x<=radius;++x)sum+=full[y][x]*(x?2:1)*(y?2:1);
    full[0][0]-=sum; // a flat area gives exactly zero
    for(int y=0;y<=radius;++y)for(int x=0;x<=radius;++x)taps_[y][x]=float(full[y][x]);
    gate_=float(passNoise*1.08*power);
}
void Deblur::run(const float* y,int w,int h,const float* noise,float* change) const {
    const int stride=w+2*border,rows=h+2*window,columns=w+2*window;
    std::vector<float> raw(size_t(columns)*rows),sum(stride),energy(size_t(w)*rows),column(w);
    for(int j=0;j<rows;++j){
        const float* mid=y+size_t(j+radius)*stride;
        float* out=raw.data()+size_t(j)*columns;
        for(int b=0;b<=radius;++b){
            const float* up=mid-b*stride;
            const float* down=mid+b*stride;
            for(int i=0;i<stride;++i)sum[i]=b?up[i]+down[i]:mid[i];
            const auto& t=taps_[b];
            const float* c=sum.data()+radius;
            for(int i=0;i<columns;++i)
                out[i]+=t[0]*c[i]+t[1]*(c[i-1]+c[i+1])+t[2]*(c[i-2]+c[i+2])+t[3]*(c[i-3]+c[i+3])+t[4]*(c[i-4]+c[i+4]);
        }
        float* e=energy.data()+size_t(j)*w;
        for(int i=0;i<w;++i)
            e[i]=out[i]*out[i]+out[i+1]*out[i+1]+out[i+2]*out[i+2]+out[i+3]*out[i+3]+out[i+4]*out[i+4];
    }
    static_assert(radius==4 && window==2);
    constexpr float count=(2*window+1)*(2*window+1);
    for(int j=0;j<h;++j){
        std::fill(column.begin(),column.end(),0.f);
        for(int k=0;k<=2*window;++k){
            const float* e=energy.data()+size_t(j+k)*w;
            for(int i=0;i<w;++i)column[i]+=e[i];
        }
        const float* d=raw.data()+size_t(j+window)*columns+window;
        const float* n=noise+size_t(j)*w;
        float* out=change+size_t(j)*w;
        for(int i=0;i<w;++i)out[i]=d[i]*std::max(0.f,1-gate_*count*n[i]/std::max(1e-12f,column[i]));
    }
}
}
