// A lens that puts red and blue beside green: the shift is found where there is one, nothing where there is none, and the
// colours of the photo are better for it.
#include "DrawAll.h"
#include "Fringe.h"
#include "Tint.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>
using namespace rawr::mfsr;
namespace {
constexpr Size size{512,384};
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
// Soft discs of many greens, browns and greys.
struct Scene {
    struct Disc { float x,y,r; RGB v; };
    std::vector<Disc> discs;
    std::vector<std::vector<int>> cells;
    static constexpr int pitch=16,columns=40,rows=32;
    Scene(){
        std::mt19937 gen(3);
        const auto any=[&](float a,float b){return a+(b-a)*float(gen()%10000)/10000;};
        cells.resize(columns*rows);
        for(int i=0;i<4200;++i){
            const float l=any(.03f,.5f);
            Disc d{any(-20,540),any(-20,410),any(2,8),{l*any(.5f,1),l,l*any(.3f,1)}};
            for(int y=0;y<rows;++y)for(int x=0;x<columns;++x)
                if(std::abs(x*pitch-40-d.x)<d.r+pitch && std::abs(y*pitch-40-d.y)<d.r+pitch)cells[size_t(y)*columns+x].push_back(i);
            discs.push_back(d);
        }
    }
    float at(float x,float y,int c) const {
        float v=.1f;
        const int i=std::clamp(int((x+40+pitch/2)/pitch),0,columns-1),j=std::clamp(int((y+40+pitch/2)/pitch),0,rows-1);
        for(int k:cells[size_t(j)*columns+i]){
            const auto& d=discs[k];
            const float a=std::clamp((d.r-std::hypot(x-d.x,y-d.y))/1.2f+.5f,0.f,1.f);
            v+=(d.v[c]-v)*a*a*(3-2*a);
        }
        return v;
    }
};
}
int main(){
    const Scene scene;
    for(Bayer phase:{Bayer::GRBG,Bayer::QuadRGGB})for(float shift:{0.f,.6f}){
        std::mt19937 gen(5);
        Normal normal;
        std::vector<std::vector<float>> raw;
        std::vector<Frame> frames;
        // Red looks at what green sees d further on, blue as far to the other side, and both more so away from the centre.
        const auto moved=[&](int c,float x,float y){
            const float s=c==0?shift:c==2?-shift:0.f,grow=s*.0008f;
            return Offset{s+grow*(x-size.w/2.f),.5f*s+grow*(y-size.h/2.f)};
        };
        for(int k=0;k<8;++k){
            const float dx=k?2*normal(gen):0,dy=k?2*normal(gen):0;
            auto& r=raw.emplace_back(size_t(size.w)*size.h);
            for(int y=0;y<size.h;++y)for(int x=0;x<size.w;++x){
                const int c=cfaColour(phase,x,y);
                const Offset o=moved(c,float(x),float(y));
                const float v=scene.at(x-dx+o.x,y-dy+o.y,c);
                r[size_t(y)*size.w+x]=v+std::sqrt(1e-4f*v)*normal(gen);
            }
        }
        for(auto& r:raw){Frame f{r};f.noise.iso=100;f.noise.shot.fill(1e-4f);f.noise.read.fill(1e-7f);frames.push_back(f);}
        Alignment a;
        require(alignBurst(size,phase,frames,a),"alignment");
        const Fringe found=findFringe(size,phase,a,{1,1,1},1);
        const auto r=found.at(0,400,300),b=found.at(2,400,300),R=moved(0,400,300),B=moved(2,400,300);
        std::printf("mosaic %d: red %.3f %.3f (%.3f %.3f) blue %.3f %.3f (%.3f %.3f)\n",int(phase),r.x,r.y,R.x,R.y,b.x,b.y,B.x,B.y);
        if(shift==0){require(!found.any,"a shift where there is none");continue;}
        require(found.any && std::hypot(r.x-R.x,r.y-R.y)<.12f && std::hypot(b.x-B.x,b.y-B.y)<.12f,"the shift");
        const Fringe again=findFringe(size,phase,a,{1,1,1},4);
        require(again.red.x==found.red.x && again.blue.grow==found.blue.grow,"threads");
        double wrong[2]{};
        for(int with=0;with<2;++with){
            a.fringe=with?found:Fringe{};
            require(makeTint(size,phase,a,a.tint),"colour");
            const DrawAll photo(size,phase,a,Scale::Double);
            std::vector<Pixel> row(2*size.w);
            size_t n=0;
            for(int y=40;y<2*size.h-40;y+=5){
                require(photo.row(y,row),"row");
                for(int x=40;x<2*size.w-40;++x,++n){
                    const float px=(x+.5f)/2-.5f,py=(y+.5f)/2-.5f;
                    const auto& v=row[x].linear;
                    for(int c:{0,2})wrong[with]+=std::pow(v[c]-v[1]-scene.at(px,py,c)+scene.at(px,py,1),2);
                }
            }
            wrong[with]=std::sqrt(wrong[with]/n);
        }
        std::printf("  colour error %.4f without, %.4f with the correction\n",wrong[0],wrong[1]);
        require(wrong[1]<.75*wrong[0],"better colours");
    }
    // Too small to say anything.
    std::vector<float> flat(64*64,.5f);
    Alignment small; Frame f{flat}; small.frames.assign(4,f);
    require(!findFringe({64,64},Bayer::RGGB,small,{1,1,1}).any,"small");
    std::puts("PASS");
}
