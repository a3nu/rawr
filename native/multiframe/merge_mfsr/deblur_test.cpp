// Deblur leaves flat areas and noise alone and gives detail back its contrast without overshooting it.
#include "Deblur.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>
using namespace rawr::mfsr;
#define CHECK(x) do{if(!(x)){std::printf("FAIL line %d\n",__LINE__);std::exit(1);}}while(0)
namespace {
constexpr int n=128,b=Deblur::border,full=n+2*b;
std::vector<float> run(Scale scale,const std::vector<float>& y,float variance){
    std::vector<float> noise(size_t(n)*n,variance),change(noise.size());
    Deblur(scale).run(y.data(),n,n,noise.data(),change.data());
    return change;
}
double rms(const std::vector<float>& v){double s=0;for(float x:v)s+=double(x)*x;return std::sqrt(s/v.size());}
}
int main(){
    for(int k=0;k<3;++k){
        const auto scale=Scale(k);
        const double size=1+.5*k; // output pixels per photosite
        std::vector<float> y(size_t(full)*full,.3f);
        for(float d:run(scale,y,1.e-5f))CHECK(std::abs(d)<1.e-5f); // no change of brightness
        // Waves of known contrast: more contrast back the finer they are, never past the scene's.
        double last=1;
        for(double f:{.1,.25,.4}){ // cycles per photosite
            for(int j=0;j<full;++j)for(int i=0;i<full;++i)
                y[size_t(j)*full+i]=float(.3+.05*std::sin(2*M_PI*f/size*(i+.3)));
            const auto change=run(scale,y,1.e-9f);
            double with=0,power=0;
            for(int j=0;j<n;++j)for(int i=0;i<n;++i){
                const double wave=std::sin(2*M_PI*f/size*(i+b+.3));
                with+=wave*(.05*wave+change[size_t(j)*n+i]);power+=wave*wave*.05;
            }
            const double gain=with/power,blur=std::exp(-2*M_PI*M_PI*f*f*.104);
            std::printf("scale=%.1f f=%.2f gain=%.3f blur=%.3f\n",size,f,gain,blur);
            CHECK(gain>last-.005 && gain*blur<1.12);
            last=gain;
        }
        CHECK(last>1.15);
        // Noise at the expected level stays as it is; were it all sharpened, it would grow by far more.
        std::mt19937 random(7);
        std::normal_distribution<float> normal;
        const float sigma=.01f;
        std::vector<float> white(y.size());
        for(float& v:white)v=normal(random);
        for(int j=0;j<full;++j)for(int i=0;i<full;++i){
            // Merged noise is smooth from one output pixel to the next, as the merge pools the same samples.
            float sum=0;
            for(int q=-1;q<=1;++q)for(int p=-1;p<=1;++p){
                const int u=std::clamp(i+p,0,full-1),v=std::clamp(j+q,0,full-1);
                sum+=white[size_t(v)*full+u]*(q?.25f:.5f)*(p?.25f:.5f);
            }
            y[size_t(j)*full+i]=.3f+sigma*sum;
        }
        const double gated=rms(run(scale,y,sigma*sigma)),open=rms(run(scale,y,1.e-12f));
        std::printf("scale=%.1f noise change gated=%.5f open=%.5f\n",size,gated,open);
        CHECK(gated<.25*open);
    }
    std::puts("PASS deblur");
}
