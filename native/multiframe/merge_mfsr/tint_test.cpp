// The colour map: a straight coloured edge stays straight, no mosaic pattern on a coloured edge held still, the same on any number of threads, cancellation;
// and the choice of blurred frames.
#include "DrawAll.h"
#include "Tint.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>
using namespace rawr::mfsr;
namespace {
constexpr Size size{256,256};
void require(bool ok,const char* what){if(!ok){std::fprintf(stderr,"FAIL: %s\n",what);std::exit(1);}}
// The same numbers from every compiler's library.
struct Normal {
    bool has=false; float kept=0;
    float operator()(std::mt19937& gen) {
        if(has){has=false;return kept;}
        const double a=(gen()+1.)/4294967297.,b=gen()/4294967296.*6.283185307,r=std::sqrt(-2*std::log(a));
        kept=float(r*std::sin(b)); has=true;
        return float(r*std::cos(b));
    }
};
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
        Normal normal;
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
std::vector<double> light(Bayer phase,const Alignment& a) {
    const DrawAll photo(size,phase,a,Scale::Double);
    const Size out=outputSize(size,Scale::Double);
    std::vector<Pixel> row(out.w);
    std::vector<double> v;
    for(int y=40;y<out.h-40;y+=3){
        require(photo.row(y,row),"row");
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
// Red against white, straight down the photo: how much the brightness of the finished photo varies along the edge.
double unevenness(Bayer phase,float place,int seed) {
    std::mt19937 gen(seed);
    Normal normal;
    constexpr float red[]={.42f,.01f,.01f},white[]={.6f,.6f,.58f};
    std::vector<std::vector<float>> data;
    Alignment a;
    for(int i=0;i<12;++i){
        const float dx=i?.5f*normal(gen):0,dy=i?.5f*normal(gen):0;
        auto& raw=data.emplace_back(size_t(size.w)*size.h);
        for(int y=0;y<size.h;++y)for(int x=0;x<size.w;++x){
            const int c=cfaColour(phase,x,y);
            raw[size_t(y)*size.w+x]=red[c]+(white[c]-red[c])*(.5f+.5f*std::tanh((x-dx-place)/.8f))+.002f*normal(gen);
        }
        // The edge alone says nothing about vertical movement: the offsets are given.
        Frame f; f.dx=dx; f.dy=dy; f.noise.iso=100; f.noise.shot.fill(1e-5f); f.noise.read.fill(1e-6f);
        a.frames.push_back(f);
    }
    for(size_t i=0;i<data.size();++i)a.frames[i].raw=data[i];
    require(makeTint(size,phase,a,a.tint),"straight edge");
    const DrawAll photo(size,phase,a,Scale::Double);
    std::vector<double> sum(24),squares(24);
    std::vector<Pixel> row(size.w*2);
    constexpr int lines=64;
    for(int y=200;y<200+lines;++y){
        require(photo.row(y,row),"row");
        for(int k=0;k<24;++k){
            const auto& p=row[int(2*place)-12+k].linear;
            const double v=.25*p[0]+.5*p[1]+.25*p[2];
            sum[k]+=v;squares[k]+=v*v;
        }
    }
    double total=0;
    for(int k=0;k<24;++k)total+=squares[k]/lines-sum[k]*sum[k]/lines/lines;
    return total/24;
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
        plain.tint=one; plain.tint.rb.assign(one.rb.size(),0);
        const auto ideal=light(phase,plain);
        Alignment without=a; without.tint=plain.tint;
        a.tint=one;
        const double before=distance(light(phase,without),ideal),after=distance(light(phase,a),ideal);
        std::printf("mosaic %d: mosaic on coloured edges %.4f without, %.4f with the colour map\n",int(phase),before,after);
        require(after<.5*before,"coloured edges");
        std::atomic<bool> cancel{true};
        Tint kept=one;
        require(!makeTint(size,phase,a,kept,&cancel) && kept.rb==one.rb,"cancel");
    }
    for(Bayer phase:{Bayer::RGGB,Bayer::QuadRGGB}){
        std::vector<double> hands; // the typical burst: now and then one samples an edge in too few places
        for(int seed=1;seed<=7;++seed){
            double total=0; // wherever the edge falls on the mosaic
            for(int k=0;k<4;++k)total+=unevenness(phase,128.3f+k,seed)/4;
            hands.push_back(std::sqrt(total));
        }
        std::nth_element(hands.begin(),hands.begin()+3,hands.end());
        const double uneven=hands[3];
        std::printf("mosaic %d: straight edge uneven by %.4f\n",int(phase),uneven);
        require(uneven<(cfaShift(phase)?.0025:.0015),"straight coloured edge");
    }
    {
        Burst b(Bayer::QuadRGGB,1,.01f,5);
        Alignment a;
        require(alignBurst(size,Bayer::QuadRGGB,b.frames,a),"blurred alignment");
        require(dropSoft(a,.85f,4)==5,"five blurred frames");
        for(size_t i=0;i<12;++i)require((a.frames[i].quality>0)==(i<1||i>5),"which frames are blurred");
        Alignment few;
        require(alignBurst(size,Bayer::QuadRGGB,b.frames,few) && dropSoft(few,.85f,10)==2,"keeps enough frames");
    }
    {
        // Frames that end above the lower half say nothing about it: the reference alone is drawn with the wide kernel.
        Burst b(Bayer::QuadRGGB,1,.005f);
        Alignment a;
        require(alignBurst(size,Bayer::QuadRGGB,b.frames,a),"burst for the border");
        for(size_t k=0;k<a.frames.size();++k)if(k!=a.anchor){a.frames[k].dy=size.h/2.f;a.frames[k].mesh={};a.frames[k].steady={};}
        Tint t;
        require(makeTint(size,Bayer::QuadRGGB,a,t),"colour map for the border");
        for(size_t k=0;k<a.frames.size();++k)if(k!=a.anchor)
            for(int y=size.h*3/4/Steady::cell;y<t.votes[k].rows;++y)for(int x=0;x<t.votes[k].columns;++x)
                require(t.votes[k].same[size_t(y)*t.votes[k].columns+x]==0,"a frame counts where it shows nothing");
        for(int x=0;x<t.columns;++x)require(float(t.nodes[size_t(t.rows*7/8)*t.columns+x].spread)>.45f,"kernel of a single frame");
    }
    std::puts("PASS");
}
