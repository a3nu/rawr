#include "BurstFixture.h"
namespace {
double single(const std::vector<float>& raw,int x,int y,int c) {
    auto p=[&](int i,int j){return double(raw[(y+j)*s.w+x+i]);};
    double z=p(0,0);
    int here=(x&1)+(y&1);
    if(c==here) return z;
    double h=p(-1,0)+p(1,0),v=p(0,-1)+p(0,1),hh=p(-2,0)+p(2,0),vv=p(0,2)+p(0,-2);
    double d=p(-1,-1)+p(1,1)+p(1,-1)+p(-1,1);
    if(c==1) return (4*z+2*(h+v)-hh-vv)/8;
    if(here!=1) return (6*z+2*d-1.5*(hh+vv))/8;
    if((y&1)*2!=c){std::swap(h,v);std::swap(hh,vv);}
    return (5*z+4*h-hh-d+.5*vv)/8;
}
struct Score {
    double sum{},sum2{},chroma{},err{};
    int flat{},texture{},full{};
    Z low{},high{},alias{};
    void sample(Triple rgb,int x,int y,bool smooth){
        if(smooth){
            double l=(rgb[0]+2*rgb[1]+rgb[2])*.25;
            sum+=l; sum2+=l*l;
            chroma+=std::pow(rgb[0]-rgb[1],2)+std::pow(rgb[2]-rgb[1],2);
            ++flat;
        } else {
            for(int c=0;c<3;++c){
                double truth=.5;
                for(auto w:chart) truth+=w.amp*aperture(w,1)*std::cos(tau*(w.x*x+w.y*y)/96+w.phase+w.hue*(c-1));
                err+=std::pow(rgb[c]-truth,2);
            }
            ++texture;
        }
    }
    void project(Triple rgb,double x,double y){
        double l=(rgb[0]+2*rgb[1]+rgb[2])*.25-.5;
        auto wave=[&](Wave w){return l*std::polar(1.,-tau*(w.x*x+w.y*y)/96-w.phase);};
        low+=wave(chart[7]); high+=wave(chart[8]); alias+=wave(chart[8])*std::polar(1.,tau*x);
        ++full;
    }
    void report(double scale){
        double lf=2*std::abs(low)/(full*chart[7].amp*aperture(chart[7],1));
        double k=chart[8].amp?2/(full*chart[8].amp*aperture(chart[8],1)):0;
        double hf=k*std::abs(high),ghost=k*std::abs(alias);
        int pass=(scale==1 || !chart[8].amp)?-1:int(hf>=.15 && hf>=2*ghost && std::abs(std::arg(high))<=tau/18);
        std::printf(",%.8f,%.8f,%.8f,%.8f,%.6f,%.6f,%.6f,%d\n",
            std::sqrt(std::max(0.,sum2/flat-std::pow(sum/flat,2))),sum/flat-.12,
            std::sqrt(chroma/(2*flat)),std::sqrt(err/(3*texture)),lf,pass<0?0:hf,pass<0?0:ghost,pass);
    }
};
double cubic(double d) {
    double t=std::abs(d);
    if(t>=2) return 0;
    return t<=1?1+t*t*(1.5*t-2.5):.5*(2-t)*(2-t)*(1-t);
}
void probe(const Alignment& a,int seed,int mm,int shutter,int iso,int n) {
    auto d=assess(a,Scale::Double);
    // Reuse the same native rows for every enlarged comparison.
    std::vector<std::vector<Pixel>> native(s.h);
    for(int y0:{26,98}) for(int y=y0-2;y<=y0+3;++y){
        native[y].resize(s.w);
        if(!reconstructRow(s,Bayer::RGGB,a.frames,Scale::Native,Blend::Freeze,.004f,y,native[y],a.anchor))
            throw std::runtime_error("native row");
    }
    for(auto scale:{Scale::OneAndHalf,Scale::Double}) for(int narrow:{0,1,2}){
        double z=scale==Scale::Double?2:1.5;
        int block=int(2*z);
        double sr=0,up=0,nat=0,box=0,centre=0,idealBox=0,flat=0,mean=0;
        int nf=0,nt=0;
        Score result;
        for(int y0:{26,98,62}){
            bool smooth=y0==62;
            int start=int(y0*z);
            std::vector<std::vector<Pixel>> rows(block+4,std::vector<Pixel>(outputSize(s,scale).w));
            for(int j=-2;j<block+2;++j){
                auto& row=rows[j+2];
                if(smooth && (j<0 || j>=block)) continue;
                if(!reconstructRow(s,Bayer::RGGB,a.frames,scale,Blend::Freeze,.004f,start+j,row,a.anchor,
                        narrow==2?Pooling::TextureTrial:narrow?Pooling::NarrowTrial:Pooling::Adaptive)) throw std::runtime_error("SR row");
                if(j<0 || j>=block) continue;
                for(int i=int(32*z);i<int(128*z);++i){
                    double u=(i+.5)/z-.5,v=(start+j+.5)/z-.5;
                    const auto& rgb=row[i].linear;
                    if(smooth){
                        double l=(rgb[0]+2.*rgb[1]+rgb[2])*.25;
                        flat+=l*l; mean+=l; ++nf; continue;
                    }
                    result.project({rgb[0],rgb[1],rgb[2]},u,v);
                    for(int c=0;c<3;++c){
                        double truth=reference(u,v,c,z),interp=0;
                        for(int y=int(v)-1;y<=int(v)+2;++y) for(int x=int(u)-1;x<=int(u)+2;++x)
                            interp+=cubic(y-v)*cubic(x-u)*native[y][x].linear[c];
                        sr+=std::pow(rgb[c]-truth,2);
                        up+=std::pow(interp-truth,2);
                        ++nt;
                    }
                }
            }
            if(smooth) continue;
            for(int y=0;y<2;++y) for(int x=32;x<128;++x) for(int c=0;c<3;++c){
                double truth=reference(x,y0+y,c,1),area=0,interp=0,ideal=0;
                nat+=std::pow(native[y0+y][x].linear[c]-truth,2);
                double u=(x+.5)*z-.5,v=(y+.5)*z-.5;
                for(int j=int(v)-1;j<=int(v)+2;++j) for(int i=int(u)-1;i<=int(u)+2;++i){
                    auto overlap=[&](int k,int b){return std::max(0.,std::min((k+1)/z,b+1.)-std::max(k/z,double(b)));};
                    double w=overlap(i,x)*overlap(j,y),val=rows[j+2][i].linear[c];
                    area+=w*val;
                    if(w) ideal+=w*reference((i+.5)/z-.5,(start+j+.5)/z-.5,c,z);
                    interp+=val*cubic(i-u)*cubic(j-v);
                }
                box+=std::pow(area-truth,2);
                centre+=std::pow(interp-truth,2);
                idealBox+=std::pow(ideal-truth,2);
            }
        }
        auto rm=[](double e){return std::sqrt(e/(4*96*3));};
        double phase=std::abs(std::arg(result.high));
        double response=chart[8].amp?2*std::abs(result.high)/(result.full*chart[8].amp*aperture(chart[8],1)):0;
        int pass=chart[8].amp?int(response>=.15 && std::abs(result.high)>=2*std::abs(result.alias) && phase<=tau/18):-1;
        std::printf("%d,%d,%d,%d,%d,%zu,%.5f,%.1f,%d,%.9f,%.9f,%.9f,%.9f,%.9f,%.9f,%.9f,%.6f,%d\n",
            seed,mm,shutter,iso,n,d.usable,d.coverage,z,narrow,std::sqrt(sr/nt),std::sqrt(up/nt),
            rm(nat),rm(box),rm(centre),rm(idealBox),std::sqrt(std::max(0.,flat/nf-(mean/nf)*(mean/nf))),response,pass);
    }
}
bool probing=false;
void trial(int seed,int mm,int shutter,int iso,int n){
    std::vector<std::vector<float>> raw;
    std::vector<Frame> frames;
    std::vector<Offset> centres;
    simulate(seed,mm,shutter,iso,n,raw,frames,centres);
    Alignment a;
    if(!alignBurst(s,Bayer::RGGB,frames,a,0,{float(mm),1,{4080,3060}})) throw std::runtime_error("align");
    if(probing) return probe(a,seed,mm,shutter,iso,n);
    auto d=assess(a,Scale::Double);
    for(int mode=-1;mode<6;++mode){
        Score result;
        auto scale=Scale(std::max(mode,0)%3);
        double z=1+.5*int(scale);
        int block=int(2*z);
        std::vector<Pixel> row(outputSize(s,scale).w);
        for(int y0:{26,62,66,98}){
            bool flat=y0>40 && y0<80;
            Triple bins[2][96]{};
            for(int j=0;j<block;++j){
                int y=int(y0*z)+j;
                if(mode>=0 && !reconstructRow(s,Bayer::RGGB,a.frames,scale,Blend::Freeze,.004f,y,row,a.anchor,mode<3?Pooling::Previous:Pooling::Adaptive))
                    throw std::runtime_error("row");
                for(int i=0;i<96*z;++i){
                    int x=int(32*z)+i;
                    Triple rgb{};
                    for(int c=0;c<3;++c) rgb[c]=mode<0?single(raw[0],x,y,c):row[x].linear[c];
                    if(!flat) result.project(rgb,(x+.5)/z-.5,(y+.5)/z-.5);
                    // Exact overlap of an output pixel with native-grid bins.
                    for(int dy=0;dy<2;++dy) for(int dx=int(i/z);dx<=std::min(95,int((i+1)/z));++dx){
                        auto overlap=[&](int k,int b){return std::max(0.,std::min((k+1)/z,b+1.)-std::max(k/z,double(b)));};
                        double weight=overlap(j,dy)*overlap(i,dx);
                        for(int c=0;c<3;++c) bins[dy][dx][c]+=weight*rgb[c];
                    }
                }
            }
            for(int j=0;j<2;++j) for(int i=0;i<96;++i) result.sample(bins[j][i],32+i,y0+j,flat);
        }
        std::printf("%d,%d,%d,%d,%d,%zu,%d,%d,%.1f",seed,mm,shutter,iso,n,d.usable,int(d.scale),int(mode>=3),mode<0?0.:z);
        result.report(z);
    }
}
}
int main(int argc,char** argv){
    if(argc>=2 && std::string_view(argv[1])=="--probe"){
        probing=true;
        for(double f:{0.,.25,.5,.75,1.}) {
            double sum=0;
            for(int i=-1;i<=2;++i) sum+=cubic(i-f);
            if(std::abs(sum-1)>1e-10) throw std::runtime_error("cubic DC gain");
        }
        if(argc>2 && std::string_view(argv[2])=="low") chart[8].amp=0;
        if(argc>2 && std::string_view(argv[2])=="fresh")
            for(auto& w:chart){w.phase+=.413*w.x; w.y*=-.81;}
        std::puts("path,mm,shutter_den,iso,frames,used,coverage,scale,narrow,direct,upsampled,native,box,centre,ideal_box,luma_sd,response,pass");
        int first=argc>2 && std::string_view(argv[2])=="fresh"?2:0;
        for(int seed=first;seed<first+2;++seed) for(int mm:{35,170,230,460})
            for(int t:{8,4}) for(int iso:{100,1600,6400,12800}) for(int n:{8,12})
                trial(seed,mm,t,iso,n);
        return 0;
    }
    if(argc==2 && std::string_view(argv[1])=="--low-band") chart[8].amp=0;
    std::puts("path,mm,shutter_den,iso,frames,used,decision,adaptive,scale,luma_sd,flat_bias,chroma_rmse,texture_rmse,low_response,high_response,alias,detail_pass");
    for(int seed=0;seed<2;++seed) for(int mm:{35,170,230,460})
        for(int t:{8,4}) for(int iso:{100,1600,6400,12800}) for(int n:{8,12})
            if(argc==1 || !chart[8].amp || std::to_string(seed)==argv[1]) trial(seed,mm,t,iso,n);
}
