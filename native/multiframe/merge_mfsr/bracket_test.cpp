#include "BurstFixture.h"
#include "Bracket.h"
#include "Pair.h"
namespace {
struct Plan { const char* name; std::vector<double> duration; };
std::vector<Plan> plans(double t) {
    std::vector<Plan> p;
    for(int n:{12,16}) p.push_back({n==12?"base12":"base16",std::vector<double>(n,1.)});
    p.push_back({"equal17",std::vector<double>(16,17./16)});
    for(int n:{12,9,11}){
        std::vector<double> times(n,1);
        double half=n==11?.5-.0015/t:.5;
        times.insert(times.begin()+1,half); times.insert(times.begin()+3,half);
        if(n!=11) times.push_back(2);
        if(n==12) times.push_back(2);
        p.push_back({n==12?"plus4":n==9?"swap3":"split1",times});
    }
    std::vector<double> early(12,1);
    early.insert(early.begin()+1,2,.5);
    early.insert(early.end(),2,2);
    p.push_back({"early",early});
    for(int extra:{2,4}){
        std::vector<double> tail(12,1);
        tail.insert(tail.end(),2,.5);
        if(extra==4) tail.insert(tail.end(),2,2);
        p.push_back({extra==2?"tail2":"tail4",tail});
    }
    return p;
}
bool changedLight=false;
double stripe(double x,double seconds,int c){
    // A bright object moves across a dark strip. A separate bright textured
    // area stays still. Camera motion is integrated for both.
    if(x>=96) return (changedLight && seconds>.75 ? 1.05 : 1.35)+.18*std::sin(.29*x+.5*c)+.09*(c-1);
    if(x>54+25*seconds && x<69+25*seconds) return .65;
    return .035;
}
struct Scores {
    double texture{},dark{},highlight{},motion{},level{};
    int ns{},nt{},nh{},nm{};
    Z wave{},alias{};
    void score(RGB rgb,double x,double y,bool band,double t){
        double l=(rgb[0]+2.*rgb[1]+rgb[2])*.25;
        if(!band){
            for(int c=0;c<3;++c) texture+=std::pow(rgb[c]-reference(x,y,c,2),2);
            auto w=chart[8];
            Z v=(l-.5)*std::polar(1.,-tau*(w.x*x+w.y*y)/96-w.phase);
            wave+=v; alias+=v*std::polar(1.,tau*x); ++nt;
        } else if(x>=25 && x<45){
            dark+=std::pow(l-.035,2); ++ns;
        } else if(x>=108 && x<135){
            for(int c=0;c<3;++c) highlight+=std::pow(rgb[c]-stripe(x,0,c),2);
            level+=l; ++nh;
        } else if(x>=48 && x<88){
            double target=0;
            for(int k=0;k<32;++k) target+=stripe(x,t*(k+.5)/32,1)/32;
            motion+=std::abs(l-target); ++nm;
        }
    }
    void print(){
        int pass=2*std::abs(wave)/(nt*chart[8].amp*aperture(chart[8],1))>=.15 &&
            std::abs(wave)>=2*std::abs(alias) && std::abs(std::arg(wave))<=tau/18;
        std::printf(",%.8f,%.8f,%.8f,%.8f,%.7f,%d\n",std::sqrt(texture/(3*nt)),std::sqrt(dark/ns),
            std::sqrt(highlight/(3*nh)),motion/nm,level/nh,pass);
    }
};
void run(int seed,int mm,int shutter,int iso,const Plan& plan,bool original) {
    const double t=1./shutter;
    const double px=5100.*mm/std::hypot(36.,24.)*(seed?145:75)*1.e-6;
    std::vector<std::vector<float>> buffers(plan.duration.size(),std::vector<float>(s.w*s.h));
    std::vector<Frame> main;
    std::vector<Companion> aux;
    double start=0,ax=0,ay=0,coeff[8];
    for(int k=0;k<4;++k){
        double a=iso/4000000.*(k==3?1.25:k==0?1.1:1.);
        coeff[2*k]=a;coeff[2*k+1]=9*a*a;
    }
    bool equal=std::string_view(plan.name)=="equal17";
    for(size_t i=0;i<plan.duration.size();++i){
        auto& raw=buffers[i];
        double ratio=plan.duration[i],duration=t*ratio;
        Path p(px,seed*.617+start,duration,.93+seed*1.99,.35);
        if(!i){ax=p.mx;ay=p.my;}
        for(auto w:chart){
            Z k{};
            for(int j=0;j<32;++j)
                k+=std::polar(w.amp*aperture(w,1)/32,w.phase+tau*((ax-p.x[j])*w.x+(ay-p.y[j])*w.y)/96);
            Z step=std::polar(1.,tau*w.x/96),hue[]={std::polar(1.,-w.hue),Z{1,0},std::polar(1.,w.hue)};
            for(int y=0;y<s.h;++y){
                Z v=k*std::polar(1.,tau*w.y*y/96);
                for(int x=0;x<s.w;++x,v*=step) raw[y*s.w+x]+=(v*hue[(x&1)+(y&1)]).real();
            }
        }
        std::mt19937 rng(71491+seed*199+i);
        std::normal_distribution<double> read;
        for(int y=0;y<s.h;++y) for(int x=0;x<s.w;++x){
            int site=2*(y&1)+(x&1),c=(x&1)+(y&1);
            double v=y-p.my+ay;
            double value=.5+raw[y*s.w+x];
            if(std::abs(v-64)<17){
                value=0;
                for(int k=0;k<32;++k) value+=stripe(x-p.x[k]+ax,start+duration*(k+.5)/32,c)/32;
            }
            std::poisson_distribution<int> photons(std::max(0.,ratio*value/coeff[2*site]));
            double dn=photons(rng)*coeff[2*site]+read(rng)*std::sqrt(coeff[2*site+1]);
            raw[y*s.w+x]=float(std::clamp(dn,0.,1.)/ratio);
        }
        Frame f{raw}; f.noise=Noise::fromProfile(iso,coeff,1/ratio);
        if(ratio==1 || equal) main.push_back(f);
        else aux.push_back({f,float(ratio)});
        start+=duration+.003;
    }
    Geometry geo{float(mm),1,{4080,3060}};
    Alignment a;
    if(!alignBurst(s,Bayer::RGGB,main,a,0,geo)) throw std::runtime_error("align");
    int shorts=0,longs=0;
    Pyramid cache;
    for(auto& c:aux){
        bool ok=original?registerCandidate(s,Bayer::RGGB,geo,a.frames[a.anchor],c.frame,cache,nullptr)
                        :alignCompanion(s,Bayer::RGGB,geo,a.frames[a.anchor],c);
        if(!ok)
            c.frame.quality=0;
        else if(c.ratio<1) ++shorts;
        else ++longs;
    }
    std::vector<Pixel> row(2*s.w);
    Scores before,after;
    int recovered=0,lifted=0;
    for(int y:{52,53,126,127,128,129,196,197}){
        bool band=y>100 && y<150;
        if(!reconstructRow(s,Bayer::RGGB,a.frames,Scale::Double,Blend::Freeze,.004f,y,row,a.anchor))
            throw std::runtime_error("row");
        auto record=[&](Scores& out){
            for(int x=band?40:64;x<(band?280:256);++x) out.score(row[x].linear,(x+.5)/2-.5,(y+.5)/2-.5,band,t*plan.duration[0]);
        };
        record(before);
        Corrections edits;
        if(!supplement(s,Bayer::RGGB,Scale::Double,Blend::Freeze,y,row,aux,edits)) throw std::runtime_error("row fusion");
        recovered+=edits.highlights; lifted+=edits.shadows;
        record(after);
    }
    for(int active=0;active<=int(!aux.empty());++active){
        std::printf("%d,%d,%d,%d,%s,%d,%zu,%.5f,%zu,%zu,%d,%d,%d,%d",seed,mm,shutter,iso,
            plan.name,active,buffers.size(),start-.003,main.size(),assess(a,Scale::Double).usable,shorts,longs,
            active?recovered:0,active?lifted:0);
        (active?after:before).print();
    }
}
}
int main(int argc,char** argv){
    changedLight=argc==3 && std::string_view(argv[2])=="transient";
    std::puts("seed,mm,shutter,iso,plan,active,total,seconds,normal,used,shorts,longs,highlight_edits,dark_edits,texture,dark,highlight,motion,peak_mean,pass");
    for(int seed:{0,1}) for(int mm:{35,170,230,460}) for(int shutter:{8,4}) for(int iso:{100,1600,6400,12800})
        for(auto& plan:plans(1./shutter)) if(argc==1 || std::string_view(argv[1])==plan.name)
            run(seed,mm,shutter,iso,plan,argc==3 && std::string_view(argv[2])=="original");
}
