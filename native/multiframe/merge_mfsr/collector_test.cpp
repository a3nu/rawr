#include "Collector.h"
#include "Reference.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>

using namespace rawr::mfsr;
namespace {
constexpr Size size{160,128};
void require(bool ok,const char* what) {
    if(!ok) { std::fprintf(stderr,"FAIL %s\n",what); std::exit(1); }
}
// Continuous camera RGB target: crossed fine gratings, irregular edges and broad texture.
float scene(double x,double y,int c) {
    return float(.43+.035*c+.09*std::sin(.161*x+.072*y)+.08*std::cos(.248*y-.09*x)
        +.07*std::sin(.003*x*y+.1*y)+.045*std::tanh(3*std::sin(.43*x+.19*y))
        +.065*std::cos(1.91*x+.31*y+.52*c)+.045*std::sin(.13*x-1.82*y+.3*c));
}
Buffer shot(float dx=0,float dy=0,bool soft=false,bool moving=false) {
    auto image=std::make_shared<std::vector<float>>(size.w*size.h);
    for(int y=0;y<size.h;++y) for(int x=0;x<size.w;++x) {
        float v=0;
        int r=soft?5:0;
        for(int k=-r;k<=r;++k) v+=scene(x-dx+k,y-dy,(x&1)+(y&1));
        (*image)[y*size.w+x]=(moving && x>55 && x<84 && y>32 && y<70)?.95f:v/(2*r+1);
    }
    return image;
}
void replay(bool strict,bool trace) {
    CaptureOptions o{12,Blend::Freeze,strict};
    o.geometry={230,2,{4080,3060}};
    Collector c(size,Bayer::RGGB,o);
    Offset path[]={{},{1.3f,-1},{3.75f,2},{4,1},{9.4f,2},{14.6f,1},{18,2},
                   {8.2f,-3},{-3.4f,2},{-1.1f,-1},{1,2},{2.7f,3},{4.22f,1},{-17,1},{-6.9f,-2},{-2.55f,2}};
    int i=0;
    for(auto d:path) {
        ++i;
        auto b=shot(d.x,d.y,i==4||i==11,i==9);
        std::weak_ptr<const std::vector<float>> weak=b;
        auto reject=c.offer(i,i*150,std::move(b));
        auto p=c.progress();
        if(trace) std::printf("[%d,%d,%zu,%d,%.4f,%.4f,%d,%d],\n",strict,i,p.kept,int(p.guide.signal),
                             p.guide.x,p.guide.y,int(reject),int(p.end));
        require(weak.expired()==(reject!=Reject::None),"buffer release");
        if(i==9) require(reject==Reject::None,"local occlusion");
        if(p.end!=End::Running) break;
    }
    if(strict) require(i==16 && c.progress().kept==12,"replacement");
    else require(i==12,"no extension");
    require(c.progress().mergeable(),"mergeable");
    auto batch=c.take();
    std::vector<Pixel> row(size.w*2);
    require(reconstructRow(size,Bayer::RGGB,batch.alignment.frames,Scale::Double,o.blend,o.noise,90,row),"merge");
    require(std::isfinite(row[120].linear[0]) && row[120].support>0,"output");
}
}
int main(int argc,char**) {
    replay(false,argc>1); replay(true,argc>1);
    CaptureOptions o{4,Blend::Remove,true};
    auto a=shot();
    {
        double pairs[]={.0002,.000001,.0002,.000001,.0002,.000001,.0002,.000001};
        auto model=Noise::fromProfile(800,pairs);
        Collector profiled(size,Bayer::RGGB,o);
        require(profiled.offer(0,0,a,model)==Reject::None,"profile anchor");
        require(profiled.offer(1,100,shot(1,1,true),model)==Reject::Soft,"profile soft");
        profiled.stop();
        require(profiled.take().alignment.frames.front().noise.iso==800,"profile kept");
    }
    Collector c(size,Bayer::RGGB,o);
    require(c.prime(a) && c.offer(0,0,shot(0,0,true))==Reject::Soft,"preview");
    require(c.offer(1,10,a)==Reject::None && c.offer(1,11,a)==Reject::Stale,"stale");
    c.stop();
    require(!c.progress().mergeable() && c.take().buffers.size()==1,"base only");
    Collector steady(size,Bayer::RGGB,o);
    for(int i=0;i<5;++i) require(steady.offer(i,i,a)==(i==2?Reject::Duplicate:Reject::None),"tripod");
    require(steady.progress().mergeable() && steady.progress().guide.signal==Signal::Hidden,"finished");
    Collector few(size,Bayer::GRBG,o);
    for(int i=0;i<8;++i) few.offer(i,i,{});
    require(few.progress().end==End::Limit && !few.progress().mergeable(),"attempt cap");
    o.target=16; o.exposureMs=250;
    Collector slow(size,Bayer::RGGB,o);
    for(int i=0;i<4;++i) slow.offer(i,250*i,shot(.33f*i,.2f*i));
    slow.tick(slow.deadlineMs());
    require(slow.progress().end==End::Timeout && slow.progress().mergeable() &&
            slow.offer(5,slow.deadlineMs(),a)==Reject::Closed,"timeout");
    slow.cancel();
    require(!slow.progress().mergeable() && slow.take().buffers.empty(),"cancel");
    o.clockwise=90; o.mirror=true;
    auto g=guidance(size,o,{{3,4}});
    require(g.x>g.y && g.y>0,"rotation and mirror");
    o.guide=false; o.blend=Blend::Blur;
    Collector blur(size,Bayer::RGGB,o);
    require(!blur.strict() && blur.budget()==16 && guidance(size,o,{}).signal==Signal::Hidden,"blur");
    CaptureOptions timed{32};
    timed.timeBudgetMs=2000;
    timed.adaptive=true;
    Collector timer(size,Bayer::RGGB,timed);
    require(timer.deadlineMs()==2000,"explicit deadline");
    timer.tick(2000);
    require(timer.progress().end==End::Timeout,"budget");
    timed.timeBudgetMs=0;
    Collector unknown(size,Bayer::RGGB,timed);
    for(int i=0;i<32;++i) unknown.offer(i,i*100,shot(.31f*i,.26f*i));
    require(unknown.progress().tried==32,"unknown noise cannot converge");
    for(auto n:{3,33}) {
        o.target=n;
        try { Collector invalid(size,Bayer::RGGB,o); require(false,"range"); }
        catch(const std::invalid_argument&) {}
    }
    if(argc==1) std::puts("PASS collector");
}
