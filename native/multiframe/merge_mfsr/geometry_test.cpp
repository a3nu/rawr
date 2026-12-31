#include "Reference.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string_view>
using namespace rawr::mfsr;

namespace {
void check(bool condition,const char* what) {
    if(!condition) { std::fprintf(stderr,"FAIL %s\n",what); std::exit(1); }
}
constexpr Size full{4080,3060};
constexpr Size top{127,95};
constexpr Geometry tele{230,1,full}, isz{230,2,full};
float texture(int x,int y) {
    // Multi-scale non-repeating texture, generated outside the anchor too.
    unsigned z=unsigned((x+500)/13)*0x9e3779b9u ^ unsigned((y+500)/13)*0x85ebca6bu;
    z^=z>>16; z*=0x7feb352du; z^=z>>15;
    return .25f+.5f*(z%1000)/1000.f;
}
void translated(bool large) {
    Size s=large?full:Size{160,128};
    int shift=large?253:39;
    int dy=large?96:16;
    const int offsets[][2]={{0,0},{shift,dy},{-shift,-dy},{4,-2}};
    std::vector<std::vector<float>> data(4,std::vector<float>(size_t(s.w)*s.h));
    std::vector<Frame> frames;
    for(int i=0;i<4;++i) {
        for(int y=0;y<s.h;++y) for(int x=0;x<s.w;++x)
            data[i][size_t(y)*s.w+x]=texture(x-offsets[i][0],y-offsets[i][1]);
        frames.push_back({data[i]});
    }
    for(auto g:{Geometry{},isz}) {
        Alignment a;
        check(alignBurst(s,Bayer::RGGB,frames,a,0,g),"alignment");
        int recovered=0;
        for(int i=1;i<4;++i) {
            auto& f=a.frames[i];
            double e=std::hypot(f.dx-offsets[i][0],f.dy-offsets[i][1]);
            if(f.quality>0 && e<.25) ++recovered;
            if(g.rawZoom==2) check(f.quality>0 && e<.25,"known shift");
        }
        std::printf("%dx%d zoom %.0f: %d/3 shifts recovered within 0.25 px\n",s.w,s.h,g.rawZoom,recovered);
    }
}
}
int main(int argc,char** argv) {
    check(focalPixels(full,isz)==2*focalPixels(full,tele),"2x ISZ");
    check(focalPixels(full,isz)==focalPixels(full,{460,1}),"already effective");
    check(focalPixels({2040,1530},{230,2})==focalPixels(full,tele),"half dimensions cancel raw crop");
    check(focalPixels(full,{85,2})==focalPixels(full,{170,1}),"170");
    check(searchRadius(full,{},32,top)==6,"missing focal");
    check(searchRadius(full,{std::numeric_limits<float>::infinity(),2},32,top)==6,"bad focal");
    check(searchRadius(full,isz,32,top)>searchRadius(full,tele,32,top),"longer reach");
    check(searchRadius(full,{600,1},32,top)>searchRadius(full,isz,32,top),"no 460 cap");
    // Only RAW geometry enters the API. Output scale and presentation crop cannot change it.
    for(int mm:{14,35,85,170,230,460,600})
        std::printf("%d mm: coarse reach %d sensor pixels\n",mm,32*searchRadius(full,{float(mm),1},32,top));
    translated(false);
    if(argc==2 && std::string_view(argv[1])=="--full") translated(true);
}
