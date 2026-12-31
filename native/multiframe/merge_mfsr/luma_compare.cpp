// Optional host comparison. Link separately against Luma's unmodified engine.
#include "BurstFixture.h"
#include "internal.h"
namespace {
namespace le=luma::engine;
namespace ld=luma::engine::detail;
struct Metric {
    double e=0,mean=0,sq=0;
    double chroma=0;
    int count=0,flat=0;
    Z wave{},alias{};
    void add(Triple rgb,double u,double v,bool smooth){
        double l=(rgb[0]+2*rgb[1]+rgb[2])*.25;
        if(smooth){mean+=l; sq+=l*l; ++flat;return;}
        for(int c=0;c<3;++c) e+=std::pow(rgb[c]-reference(u,v,c,2),2);
        for(int c:{0,2}) chroma+=std::pow(rgb[c]-rgb[1]-reference(u,v,c,2)+reference(u,v,1,2),2);
        auto w=chart[8];
        Z val=(l-.5)*std::polar(1.,-tau*(w.x*u+w.y*v)/96-w.phase);
        wave+=val; alias+=val*std::polar(1.,tau*u); ++count;
    }
    void print(){
        double response=2*std::abs(wave)/(count*chart[8].amp*aperture(chart[8],1));
        int pass=chart[8].hue!=0?-1:response>=.15 && std::abs(wave)>=2*std::abs(alias) && std::abs(std::arg(wave))<=tau/18;
        if(!std::isfinite(e+sq)) throw std::runtime_error("nonfinite output");
        std::printf(",%.9f,%.9f,%d,%.9f",std::sqrt(e/(3*count)),std::sqrt(std::max(0.,sq/flat-std::pow(mean/flat,2))),pass,std::sqrt(chroma/(2*count)));
    }
};
void run(int seed,int mm,int shutter,int iso,int n){
    std::vector<std::vector<float>> raw; std::vector<Frame> frames; std::vector<Offset> pos;
    simulate(seed,mm,shutter,iso,n,raw,frames,pos);
    ld::SensorNorm norm{};
    for(int k=0;k<4;++k) norm.inv_range[k]=1.f/65535;
    le::RawMetadata meta;
    meta.sensor_width=s.w; meta.sensor_height=s.h;
    meta.noise_scale=frames[0].noise.shot[1]; meta.noise_offset=frames[0].noise.read[1];
    std::array<int,4> colors{0,1,1,2};
    std::vector<ld::FrameData> lf(n);
    for(int i=0;i<n;++i){
        for(float& v:raw[i]){
            auto code=uint16_t(std::lround(65535*std::clamp(v,0.f,1.f)));
            lf[i].mosaic.push_back(code); v=code*norm.inv_range[0];
        }
        ld::prepare_frame(lf[i],s.w,s.h,norm,colors);
    }
    ld::Plane unit(s.w/2,s.h/2,1.f); std::array<ld::Plane,4> gains{unit,unit,unit,unit};
    double ta=0,tm=0;
    auto sr=ld::super_resolve(lf,s.w,s.h,2,norm,colors,meta,gains,unit,ta,tm);
    int ref=sr.reference;
    Alignment a;
    if(!alignBurst(s,Bayer::RGGB,frames,a,ref,{float(mm),1,{4080,3060}}) || a.anchor!=size_t(ref))
        throw std::runtime_error("anchor");
    auto d=assess(a,Scale::Double);
    std::printf("%d,%d,%d,%d,%d,%d,%.6f,%d,%.6f,%d",seed,mm,shutter,iso,n,ref,sr.coverage_gap,int(sr.coverage_gap<=.27f),d.coverage,int(d.scale));
    Metric scores[4];
    std::vector<Pixel> row(2*s.w);
    for(int y0:{26,62,98}) for(int j=0;j<4;++j){
        int y=2*y0+j;
        for(int mode=0;mode<4;++mode){
            if(mode && !reconstructRow(s,Bayer::RGGB,a.frames,Scale::Double,Blend::Freeze,.004f,y,row,ref,
                           mode==1?Pooling::Adaptive:mode==2?Pooling::TextureTrial:Pooling::ColourTrial)) throw std::runtime_error("row");
            for(int x=64;x<256;++x){
                Triple v{sr.r.at(x,y),sr.g.at(x,y),sr.b.at(x,y)};
                if(mode) for(int c=0;c<3;++c) v[c]=row[x].linear[c];
                scores[mode].add(v,(x+.5)/2-.5-pos[ref].x,(y+.5)/2-.5-pos[ref].y,y0==62);
            }
        }
    }
    for(auto& m:scores) m.print();
    std::puts("");
}
}
int main(int argc,char** argv){
    bool colour=argc>=2 && std::string_view(argv[1])=="--colour";
    bool fresh=argc>=3 && std::string_view(argv[2])=="fresh";
    if(fresh) for(auto& w:chart){ w.phase+=.413*w.x; w.y*=-.81; }
    if(colour){

        chart[6].hue=.85; chart[7].hue=1.3; chart[8].hue=1.55;
    }
    ld::configured_threads().store(1);
    std::puts("seed,mm,shutter,iso,n,ref,luma_gap,luma_accept,coverage,frame_scale,luma_rmse,luma_sd,luma_pass,luma_chroma,frame_rmse,frame_sd,frame_pass,frame_chroma,trial_rmse,trial_sd,trial_pass,trial_chroma,colour_rmse,colour_sd,colour_pass,colour_chroma");
    for(int seed=fresh?2:0;seed<(fresh?4:2);++seed) for(int mm:{35,170,230,460}) for(int t:{8,4})
        for(int iso:{100,1600,6400,12800}) for(int n:{8,12}) run(seed,mm,t,iso,n);
}
