// The colour map: no mosaic pattern on a coloured edge held still, the same on any number of threads, cancellation;
// and the choice of blurred frames.
#include "Tint.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>
using namespace rawr::mfsr;
namespace {
constexpr Size size{256,256};
void require(bool ok,const char* what){if(!ok){std::fprintf(stderr,"FAIL: %s\n",what);std::exit(1);}}
// Yellow rings on near-white, as a soft lens draws them, or the same brightness without the colour.
RGB scene(float x,float y,bool grey) {
    const float r=std::hypot(x-128,y-128),t=.5f+.5f*std::tanh((std::abs(std::fmod(r,48.f)-24)-10)/2);
    const RGB paper{.55f,.6f,.5f},ink{.5f,.4f,.06f};
    RGB v; for(int c=0;c<3;++c)v[c]=ink[c]+(paper[c]-ink[c])*t;
    if(grey)v.fill(.25f*v[0]+.5f*v[1]+.25f*v[2]);
    return v;
}
struct Burst {
    std::vector<std::vector<float>> data;
    std::vector<Frame> frames;
    Burst(Bayer phase,float hand,float noise,int blurred=0,bool grey=false) {
        std::mt19937 gen(5);
        std::normal_distribution<float> normal;
        for(int i=0;i<12;++i){
            const float dx=hand*normal(gen),dy=hand*normal(gen);
            std::vector<float> raw(size_t(size.w)*size.h);
            for(int y=0;y<size.h;++y)for(int x=0;x<size.w;++x){
                const int c=cfaColour(phase,x,y);
                float v=0;
                const int taps=i && i<=blurred?15:1;
                for(int k=0;k<taps;++k)v+=scene(x-dx+k-taps/2,y-dy,grey)[c]/taps;
                raw[size_t(y)*size.w+x]=v+noise*normal(gen);
            }
            data.push_back(std::move(raw));
        }
        for(auto& d:data){Frame f{d};f.noise.iso=100;f.noise.shot.fill(1e-7f);f.noise.read.fill(std::max(1e-9f,noise*noise));frames.push_back(f);}
    }
};
// Brightness of every third row.
std::vector<double> light(Bayer phase,const Alignment& a,const Tint* tint) {
    const Size out=outputSize(size,Scale::Double);
    std::vector<Pixel> row(out.w);
    std::vector<double> v;
    for(int y=40;y<out.h-40;y+=3){
        require(reconstructRow(size,phase,a.frames,Scale::Double,Blend::Freeze,.004f,y,row,a.anchor,Pooling::Adaptive,tint),"row");
        for(int x=40;x<out.w-40;++x)v.push_back(.25*row[x].linear[0]+.5*row[x].linear[1]+.25*row[x].linear[2]);
    }
    return v;
}
double distance(const std::vector<double>& a,const std::vector<double>& b) {
    double sum=0;
    for(size_t i=0;i<a.size();++i)sum+=(a[i]-b[i])*(a[i]-b[i]);
    return std::sqrt(sum/a.size());
}
}
int main() {
    for(Bayer phase:{Bayer::RGGB,Bayer::QuadRGGB}){
        Burst b(phase,.1f,.002f); // a steady hand: every frame samples nearly the same places
        Alignment a;
        require(alignBurst(size,phase,b.frames,a),"alignment");
        Tint one,many;
        require(makeTint(size,phase,a,one,nullptr,1) && makeTint(size,phase,a,many,nullptr,4) && one.rb==many.rb,"threads");
        // The same burst without colour shows no mosaic: what differs from it is the mosaic printed on the edges.
        Burst grey(phase,.1f,.002f,0,true);
        Alignment plain=a;
        for(size_t i=0;i<12;++i)plain.frames[i].raw=grey.data[i];
        const auto ideal=light(phase,plain,nullptr);
        const double before=distance(light(phase,a,nullptr),ideal),after=distance(light(phase,a,&one),ideal);
        std::printf("mosaic %d: mosaic on coloured edges %.4f without, %.4f with the colour map\n",int(phase),before,after);
        require(after<.5*before,"coloured edges");
        std::atomic<bool> cancel{true};
        Tint kept=one;
        require(!makeTint(size,phase,a,kept,&cancel) && kept.rb==one.rb,"cancel");
    }
    {
        Burst b(Bayer::QuadRGGB,1,.01f,5);
        Alignment a;
        require(alignBurst(size,Bayer::QuadRGGB,b.frames,a),"blurred alignment");
        require(dropSoft(a,.7f,4)==5,"five blurred frames");
        for(size_t i=0;i<12;++i)require((a.frames[i].quality>0)==(i<1||i>5),"which frames are blurred");
        Alignment few;
        require(alignBurst(size,Bayer::QuadRGGB,b.frames,few) && dropSoft(few,.7f,10)==2,"keeps enough frames");
    }
    std::puts("PASS");
}
