// What moves, what is blown and where photosites look: the movement maps with the three modes, Shoulder and Halves.
#include "DrawAll.h"
#include "Fringe.h"
#include "Reference.h"
#include "Shoulder.h"
#include "Tint.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>
using namespace rawr::mfsr;
#define CHECK(x) do{ if(!(x)){ std::printf("FAIL line %d: %s\n",__LINE__,#x); std::exit(1); } }while(0)
constexpr Size s{256,256};
constexpr int boxTop=90,boxSize=44;
// Smooth detail in all directions; grey.
double scene(double x,double y){return .35+.1*std::sin(.31*x+.12*y)+.08*std::sin(.17*x-.27*y);}
struct Burst { std::vector<std::vector<float>> raw; std::vector<Frame> frames; };
// A dark box that is somewhere else in every frame. `apart`: as under one lens per 2x2 photosites, out of focus.
Burst burst(Bayer phase,int n,bool box,double apart=0,double light=1,double hand=.37){
    Burst b;
    std::mt19937 gen(5);
    std::normal_distribution<double> noise;
    for(int k=0;k<n;++k){
        auto& p=b.raw.emplace_back(size_t(s.w)*s.h);
        const double dx=hand*k,dy=-.6*hand*k;
        for(int y=0;y<s.h;++y)for(int x=0;x<s.w;++x){
            const double sx=x+dx+apart*(x&1?1:-1),sy=y+dy+apart*(y&1?1:-1);
            double v=light*scene(sx,sy);
            if(box && y>=boxTop && y<boxTop+boxSize && x>=20+k*24 && x<20+k*24+boxSize)v=.08;
            p[size_t(y)*s.w+x]=float(v+.003*noise(gen));
        }
    }
    for(auto& p:b.raw){
        Frame f{p};
        double profile[8];
        for(int c=0;c<4;++c){profile[2*c]=1e-9;profile[2*c+1]=9e-6;}
        f.noise=Noise::fromProfile(100,profile);
        b.frames.push_back(f);
    }
    (void)phase;
    return b;
}
// The merged brightness less the still scene's, in the middle of where the box is in frame `at`.
double boxError(const Burst& b,Bayer phase,Blend blend,int at,int anchor){
    Alignment a;
    CHECK(alignBurst(s,phase,b.frames,a,anchor,{70,1,{4096,3072}},nullptr,0,blend));
    CHECK(int(a.anchor)==anchor);
    if(blend!=Blend::Freeze){reveal(s,a);CHECK(a.blend==blend);}
    CHECK(makeTint(s,phase,a,a.tint));
    const DrawAll photo(s,phase,a,Scale::Native);
    std::vector<Pixel> row(s.w);
    double sum=0;int n=0;
    for(int y=boxTop+10;y<boxTop+boxSize-10;++y){
        CHECK(photo.row(y,row));
        for(int x=20+at*24+10;x<20+at*24+boxSize-10;++x,++n)sum+=row[x].linear[1]-scene(x+.37*anchor,y-.6*.37*anchor);
    }
    return sum/n;
}
int main(){
    for(Bayer phase:{Bayer::RGGB,Bayer::QuadRGGB}){
        const Burst moving=burst(phase,9,true);
        // The box as the reference shows it, gone, and a ninth to two ninths of it.
        const double whole=.08-.35;
        const double freeze=boxError(moving,phase,Blend::Freeze,4,4),remove=boxError(moving,phase,Blend::Remove,4,4),
                     blur=boxError(moving,phase,Blend::Blur,4,4);
        std::printf("phase %d: freeze %.3f remove %.3f blur %.3f of %.3f\n",int(phase),freeze,remove,blur,whole);
        CHECK(std::abs(freeze-whole)<.06);
        CHECK(std::abs(remove)<.02);
        CHECK(blur<-.02 && blur>-.13);
        // Where the box is in another frame, the reference's own view stays.
        CHECK(std::abs(boxError(moving,phase,Blend::Freeze,7,4))<.02);

        // Things that cross the picture's edges, with a hand that shakes: what one frame shows lies outside another.
        // Built with checked containers (CMakeLists.txt): a read outside ends the test.
        for(double hand:{-3.3,0.,3.3}){
            Burst edges=burst(phase,6,false,0,1,hand);
            std::mt19937 gen(9);
            for(int k=0;k<6;++k)for(int y=0;y<s.h;++y)for(int x=0;x<s.w;++x){
                const int in=std::min({x,y,s.w-1-x,s.h-1-y});
                if(in<36 && ((x+y+9*k)/14+(x-y+512+5*k)/18)%2)edges.raw[k][size_t(y)*s.w+x]=.1f+.5f*float((x*7+y*3+k*40)%64)/64;
            }
            for(Blend blend:{Blend::Freeze,Blend::Remove,Blend::Blur}){
                Alignment a;
                CHECK(alignBurst(s,phase,edges.frames,a,3,{70,1,{4096,3072}},nullptr,0,blend));
                if(blend!=Blend::Freeze)reveal(s,a);
                Shoulder shoulder;
                shoulder.find(s,phase,{.55f,.5f,.6f},a.frames);
                for(size_t k=0;k<a.frames.size();++k)shoulder.press(s,phase,a.frames[k],edges.raw[k]);
                a.fringe=findFringe(s,phase,a,{.55f,.5f,.6f});
                CHECK(makeTint(s,phase,a,a.tint));
                const DrawAll photo(s,phase,a,Scale::Double);
                const Size size=outputSize(s,Scale::Double);
                std::vector<Pixel> row(size.w);
                for(int y=0;y<size.h;y+=(y<80 || y>=size.h-80)?3:40)
                    CHECK(photo.row(y,row));
            }
        }

        // Two frames have no majority.
        Burst pair=burst(phase,2,true);
        Alignment two;
        while(pair.frames.size()<minFrames){pair.frames.push_back(pair.frames[0]);pair.frames.back().quality=0;}
        CHECK(alignBurst(s,phase,pair.frames,two,0,{70,1,{4096,3072}},nullptr,0,Blend::Remove));
        reveal(s,two);
        CHECK(two.blend==Blend::Freeze);

        // A tripod: positions on the last row and column.
        const Burst still=burst(phase,4,false,0,1,0);
        for(Blend blend:{Blend::Freeze,Blend::Remove})CHECK(std::abs(boxError(still,phase,blend,2,0))<.02);

        // Nothing clipped: nothing changes. Around what is, the colours reach white together and come back exactly.
        Burst bright=burst(phase,4,false);
        const std::array<float,3> clip{2,1,1.5f};
        Alignment a;
        CHECK(alignBurst(s,phase,bright.frames,a,0,{70,1,{4096,3072}}));
        Shoulder shoulder;
        shoulder.find(s,phase,clip,a.frames);
        CHECK(shoulder.empty());
        auto& plane=bright.raw[0];
        for(int y=100;y<140;++y)for(int x=100;x<140;++x)plane[size_t(y)*s.w+x]=clip[cfaColour(phase,x,y)];
        for(int y=20;y<40;++y)for(int x=20;x<40;++x)plane[size_t(y)*s.w+x]=.9f; // bright, far from it
        const auto before=plane;
        shoulder.find(s,phase,clip,a.frames);
        CHECK(!shoulder.empty());
        shoulder.press(s,phase,a.frames[0],plane);
        for(int y=0;y<s.h;++y)for(int x=0;x<s.w;++x){
            const size_t i=size_t(y)*s.w+x;
            const int c=cfaColour(phase,x,y);
            if(x>=104 && x<136 && y>=104 && y<136)CHECK(std::abs(plane[i]-1)<1e-5f);
            if(x<40 && y<40)CHECK(plane[i]==before[i]);
            CHECK(std::abs(shoulder.restore(c,float(x),float(y),plane[i])-before[i])<1e-5f);
        }
    }
    // Where the photosites of a block look: measured, and nothing where they look where they lie.
    for(double apart:{0.,.7,-1.}){
        const Burst b=burst(Bayer::QuadRGGB,4,false,apart);
        Alignment a;
        CHECK(alignBurst(s,Bayer::QuadRGGB,b.frames,a,0,{70,1,{4096,3072}}));
        CHECK(a.halves.empty()==(apart==0));
        if(apart!=0)CHECK(std::abs(a.halves.at(128,128).x-apart)<.12 && std::abs(a.halves.at(128,128).y-apart)<.12);
    }
    std::puts("PASS");
}
