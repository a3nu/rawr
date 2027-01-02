// Simulated handheld bursts through the real aligner and kernel. See bench.py, which writes the scene and scores the result.
//   capture SCENE SIDE SUPER LAYOUT NOISE FRAMES SEED OUT [HAND [BLURRED]]
// SCENE: float32 RGB, SIDE*SUPER square, linear. LAYOUT: bayer | quad | remosaic (quad turned into Bayer first, as the
// viewfinder does). NOISE: shot noise variance at full scale. OUT gets .first (frame one as the sensor gave it, balanced),
// .stack (1x RGB) and .sr (2x RGB), float32.
// HAND: size of the hand movement, 1 a few photosites over the burst, .1 a steady hand on a stabilised lens. BLURRED: how
// many of the first frames smear over about three photosites (the phone was still moving).
// From the environment, each off by default:
//   OCL=d    an out-of-focus scene under one lens per 2x2 block: the halves of a block see it 2d photosites apart
//   WIND=a   leaves moving between the frames: patches some sixty photosites wide, a photosites (RMS) from the first frame
//   EXPOSE=g a scene g times as bright, which clips where the sensor does
//   BLEND=b  1 blur, 2 remove; 0 freeze
//   WALKER=w a grey-red bar w photosites wide that crosses the view during the burst
//   CA=d     a lens that puts red d photosites to the left and above of green and blue as far to the other side
// Prints the frames used and the RMS registration error in photosites.
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>
#include <thread>
#include "Deblur.h"
#include "Draw.h"
#include "Fringe.h"
#include "Reference.h"
#include "Shoulder.h"
#include "Tint.h"
#include "imaging/CfaRemosaic.h"
using namespace rawr::mfsr;
int main(int argc,char** argv){
    if(argc<9||argc>11)return 2;
    const double hand=argc>9?std::atof(argv[9]):1;
    const int blurred=argc>10?std::atoi(argv[10]):0;
    const auto setting=[](const char* name,double otherwise){const char* v=std::getenv(name);return v?std::atof(v):otherwise;};
    const double ocl=setting("OCL",0),wind=setting("WIND",0),expose=setting("EXPOSE",1),walker=setting("WALKER",0),fringe=setting("CA",0);
    const int side=std::atoi(argv[2]),super=std::atoi(argv[3]),big=side*super,n=std::atoi(argv[6]);
    const std::string layout=argv[4],out=argv[8];
    const double shot=std::atof(argv[5]),read=9*shot*shot;
    std::vector<float> scene(size_t(big)*big*3);
    FILE* f=std::fopen(argv[1],"rb");
    if(!f||std::fread(scene.data(),4,scene.size(),f)!=scene.size())return 3;
    std::fclose(f);
    // Grey is unequal in the three raw colours, as on a real sensor.
    constexpr int colour[]={0,1,1,2};
    const double response[3]={.48,1,.62};
    const Bayer direct=layout=="quad"?Bayer::QuadRGGB:Bayer::RGGB;
    const Bayer sensor=layout=="bayer"?Bayer::RGGB:Bayer::QuadRGGB;
    std::mt19937 rng(std::atoi(argv[7]));
    std::normal_distribution<double> normal;
    std::uniform_real_distribution<double> start(-1,1);
    std::vector<std::vector<float>> planes(n);
    Shoulder shoulder;
    std::vector<Frame> frames;
    std::vector<std::array<double,3>> moved;
    double wx=0,wy=0,vx=start(rng)*.5,vy=start(rng)*.5;
    for(int k=0;k<n;++k){
        // Hand shake: a drifting walk of a few photosites and a little rotation.
        const double dx=k?hand*wx:0,dy=k?hand*wy:0,turn=k?4e-4*hand*normal(rng):0;
        const int steps=k>0&&k<=blurred?7:1;
        vx=.8*vx+.5*normal(rng);vy=.8*vy+.5*normal(rng);wx+=vx;wy+=vy;
        moved.push_back({dx,dy,turn});
        std::vector<uint16_t> raw(size_t(side)*side);
        constexpr int patch=64;
        std::vector<std::array<double,2>> gust(size_t(side/patch+2)*(side/patch+2));
        if(wind>0&&k)for(auto& g:gust)g={wind*normal(rng),wind*normal(rng)};
        for(int y=0;y<side;++y)for(int x=0;x<side;++x){
            const int c=cfaColour(sensor,x,y);
            const double rx=x-side/2.,ry=y-side/2.;
            // Full strength at the middle of a patch, none at its border.
            const auto& g=gust[size_t(y/patch)*(side/patch+2)+x/patch];
            const double swing=std::pow(std::sin(M_PI*(x%patch+.5)/patch)*std::sin(M_PI*(y%patch+.5)/patch),2);
            const double sx=x+dx-turn*ry+swing*g[0]+ocl*(x&1?1:-1)+fringe*(1-c),sy=y+dy+turn*rx+swing*g[1]+ocl*(y&1?1:-1)+.6*fringe*(1-c);
            const int ox=int(std::lround(sx*super)),oy=int(std::lround(sy*super));
            double v=0;
            for(int t=0;t<steps;++t)for(int j=0;j<super;++j)for(int i=0;i<super;++i)
                v+=scene[(size_t(std::clamp(oy+j+(t-steps/2)*super/4,0,big-1))*big+std::clamp(ox+i+(t-steps/2)*super/2,0,big-1))*3+c];
            v/=super*super*steps;
            if(walker>0){
                const double left=(k+.5)/n*(side+walker)-walker;
                if(sx>=left && sx<left+walker && y>side/5)v=std::array{.35,.16,.14}[c]*(1+.4*std::sin(.35*(sx-left))*std::sin(.3*y));
            }
            v*=response[c]*expose;
            v+=std::sqrt(shot*v+read)*normal(rng);
            raw[size_t(y)*side+x]=uint16_t(std::clamp(v*15000+1000,0.,16383.)+.5);
        }
        if(layout=="remosaic")rawrcam::imaging::remosaicBlockCfa(raw.data(),side,side,2,0,1,
            rawrcam::imaging::CfaRemosaicQuality::Standard,16,1000);
        auto& p=planes[k];
        p.resize(raw.size());
        for(int y=0;y<side;++y)for(int x=0;x<side;++x)
            p[size_t(y)*side+x]=float((raw[size_t(y)*side+x]-1000)/15000./response[cfaColour(direct,x,y)]);
        Frame frame{p};
        double profile[8];
        for(int c=0;c<4;++c){const double g=1/response[colour[c]];profile[2*c]=shot*g;profile[2*c+1]=read*g*g;}
        frame.noise=Noise::fromProfile(100,profile);
        frames.push_back(frame);
    }
    const auto write=[&](const char* name,const std::vector<float>& v){
        FILE* o=std::fopen((out+name).c_str(),"wb");
        std::fwrite(v.data(),4,v.size(),o);std::fclose(o);
    };
    write(".first",planes[0]);
    Alignment aligned;
    const Blend blend=std::array{Blend::Freeze,Blend::Blur,Blend::Remove}[size_t(setting("BLEND",0))];
    if(!alignBurst({side,side},direct,frames,aligned,0,{70,1,{4096,3072}},nullptr,0,blend))return 4;
    if(std::getenv("ONE"))for(size_t i=0;i<aligned.frames.size();++i)if(i!=aligned.anchor)aligned.frames[i].quality=0;
    dropSoft(aligned,.7f,std::max<size_t>(4,n/3));
    if(blend!=Blend::Freeze)reveal({side,side},aligned);
    constexpr double clip=15383/15000.;
    const std::array<float,3> white{float(clip/response[0]),float(clip/response[1]),float(clip/response[2])};
    if(!std::getenv("NO_FRINGE"))aligned.fringe=findFringe({side,side},direct,aligned,white);
    if(std::getenv("TRUE_FRINGE")){ // as if measured perfectly
        const char* ca=std::getenv("CA"); const float d=ca?std::atof(ca):0;
        aligned.fringe={{d,.6f*d,0},{-d,-.6f*d,0},side/2.f,side/2.f,d>0};
    }
    if(std::getenv("SHIFTS"))std::fprintf(stderr,"fringe red %.3f %.3f %.5f blue %.3f %.3f %.5f\n",aligned.fringe.red.x,aligned.fringe.red.y,aligned.fringe.red.grow*side,aligned.fringe.blue.x,aligned.fringe.blue.y,aligned.fringe.blue.grow*side);
    if(std::getenv("FRINGE_ONLY"))return 0;
    if(!std::getenv("NO_SHOULDER"))shoulder.find({side,side},direct,{float(clip/response[0]),float(clip/response[1]),float(clip/response[2])},aligned.frames);
    if(std::getenv("NO_HALVES"))aligned.halves={};
    if(std::getenv("SHIFTS")){double t[3]{};for(auto o:aligned.halves.shift){t[0]+=o.x;t[1]+=o.y;t[2]+=1;}std::fprintf(stderr,"halves %.3f %.3f over %.0f\n",t[0]/t[2],t[1]/t[2],t[2]);}
    for(int k=0;k<n;++k)shoulder.press({side,side},direct,aligned.frames[k],planes[k]);
    if(!std::getenv("NO_TINT")&&!makeTint({side,side},direct,aligned,aligned.tint))return 6;
    int used=0;
    double wrong=0;size_t checks=0;
    for(int k=0;k<n;++k)if(const auto& a=aligned.frames[k];a.quality>0){
        ++used;
        for(int y=24;y<side-24;y+=16)for(int x=24;x<side-24;x+=16){
            // Scene content at reference position p is at p-dx (first order in the turn) in frame k.
            const auto& m=moved[k];
            const auto local=a.mesh.at(x,y);
            const double ex=a.dx+local.x+m[0]-m[2]*(y-side/2.),ey=a.dy+local.y+m[1]+m[2]*(x-side/2.);
            wrong+=ex*ex+ey*ey;++checks;
        }
        if(std::getenv("SHIFTS"))std::fprintf(stderr,"%d true %.2f %.2f found %.2f %.2f\n",k,-moved[k][0],-moved[k][1],a.dx,a.dy);
    }
    for(Scale scale:{Scale::Native,Scale::Double}){
        const auto size=outputSize({side,side},scale);
        std::vector<float> rgb(size_t(size.w)*size.h*3);
        const Band band=bandOf({side,side},aligned,scale,0,size.h);
        std::vector<_Float16> light(aligned.frames.size()*band.height*side);
        fillBand({side,side},direct,aligned,band,light.data());
        std::atomic<int> next{0};
        std::vector<std::thread> pool;
        for(int t=0;t<4;++t)pool.emplace_back([&]{
            std::vector<Pixel> row(size.w);
            for(int y;(y=next++)<size.h;){
                if(!drawRow({side,side},direct,aligned,scale,band,light.data(),y,row))std::exit(5);
                for(int x=0;x<size.w;++x)for(int c=0;c<3;++c)rgb[(size_t(y)*size.w+x)*3+c]=shoulder.restore(c,(x+.5f)*side/size.w-.5f,(y+.5f)*side/size.h-.5f,row[x].linear[c]);
            }
        });
        for(auto& t:pool)t.join();
        if(!std::getenv("PLAIN")){
            // As the app does (FrameSr.cpp): the merge's own blur undone, except where too few frames agree.
            constexpr int b=Deblur::border;
            const int w=size.w+2*b,h=size.h+2*b;
            std::vector<float> y(size_t(w)*h),noise(size_t(size.w)*size.h),change(noise.size());
            for(int j=0;j<h;++j)for(int i=0;i<w;++i){
                const float* p=&rgb[(size_t(std::clamp(j-b,0,size.h-1))*size.w+std::clamp(i-b,0,size.w-1))*3];
                y[size_t(j)*w+i]=.25f*(p[0]+2*p[1]+p[2]);
            }
            const auto& model=aligned.frames[aligned.anchor].noise;
            for(size_t i=0;i<noise.size();++i){
                float v=0;
                for(int k=0;k<4;++k)v+=.25f*model.variance(k,rgb[3*i+colour[k]]);
                noise[i]=v/used;
            }
            Deblur(scale).run(y.data(),size.w,size.h,noise.data(),change.data());
            for(size_t i=0;i<rgb.size();++i)rgb[i]+=change[i/3];
        }
        write(scale==Scale::Native?".stack":".sr",rgb);
    }
    if(std::getenv("SHIFTS"))std::fprintf(stderr,"anchor %zu\n",aligned.anchor);
    std::printf("%d %.3f\n",used,std::sqrt(wrong/checks));
}
