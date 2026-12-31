#include "capture/multiframe/TemporalBurstDefects.h"

#include <cassert>
#include <chrono>
#include <iostream>
#include <random>
#include <set>
#include <string>
#include <numeric>
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>
#include <sys/resource.h>

using namespace rawrcam::capture::multiframe;
using namespace rawrcam::develop;
namespace {
using Raw = std::vector<uint8_t>;
using Frames = std::vector<Raw>;
constexpr auto high = BayerDefectSensitivity::High;
uint16_t get(const Raw& raw, uint32_t i) { return uint16_t(raw[2*i] | (uint16_t(raw[2*i+1]) << 8)); }
void put(Raw& raw, uint32_t i, uint16_t value) {
    raw[2*i] = uint8_t(value); raw[2*i+1] = uint8_t(value >> 8);
}
uint32_t idx(uint32_t w, uint32_t x, uint32_t y) { return y*w+x; }
void raise(Raw& raw, uint32_t i, float value) { put(raw, i, uint16_t(std::clamp(int(get(raw,i)+value+0.5f),0,65535))); }
DefectWindowReader reader(const Frames& frames, uint32_t w) {
    return [&frames,w](std::size_t i,uint32_t y,uint32_t rows,Raw& out) {
        const auto& f=frames.at(i);
        out.assign(f.begin()+std::size_t(y)*w*2, f.begin()+std::size_t(y+rows)*w*2);
    };
}
Raw flat(const BayerDefectPlane& p, float steps=2) {
    Raw r(std::size_t(p.width)*p.height*2);
    for (uint32_t y=0;y<p.height;++y) for(uint32_t x=0;x<p.width;++x) {
        const auto b=p.blackByPhase[(x&1u)+2u*(y&1u)];
        put(r,idx(p.width,x,y),uint16_t(std::lround(b+(p.white-b)*steps/959)));
    }
    return r;
}

void invariants() {
    // Odd width, varying black levels and white levels; 2x2 cluster at a
    // band boundary, all frames are read, one impulse never becomes a site.
    const uint32_t w=1025,h=1040;
    BayerDefectPlane p{w,h,w*2,1,{64,80,96,112},1023};
    std::vector<BayerDefectPlane> planes(15,p);
    Frames frames;
    const std::vector<uint32_t> sites{idx(w,44,34),idx(w,65,51),idx(w,100,510),idx(w,101,510),
        idx(w,100,511),idx(w,101,511),idx(w,130,514)};
    const auto impulse=idx(w,200,150);
    for(std::size_t f=0;f<planes.size();++f) {
        auto& q=planes[f];
        q.white += float(f%3);
        for(auto& b:q.blackByPhase) b += float(f%2);
        frames.push_back(flat(q));
        auto& r=frames.back();
        for(std::size_t j=0;j<sites.size();++j) {
            // intermittent outlier absent from legacy reference/first/
            // last/middle; still appears on the other 11 of 15.
            if (j==6 && (f==0||f==1||f==7||f==14)) continue;
            raise(r,sites[j],j==1?5.0f:45.0f);
        }
        if(f==2) raise(r,impulse,900);
    }
    const auto original=frames;
    std::array<std::atomic<unsigned>,15> calls{};
    const auto read=reader(frames,w);
    const auto counted=[&](std::size_t f,uint32_t y,uint32_t nr,Raw& out){++calls.at(f);read(f,y,nr,out);};
    auto plan=discoverTemporalBurstDefects(planes,1,high,0,{},counted,4);
    assert(plan.status==BayerDefectStatus::Ok && plan.temporalConfirmed && plan.framesScanned==15);
    assert(plan.sites==sites);
    for(const auto& c:calls) assert(c.load()==3);
    auto serial=discoverTemporalBurstDefects(planes,1,high,0,{},read,1);
    assert(serial.sites==plan.sites);
    // A non-defective frame of an intermittent site is corrected as well;
    // on a flat input this is a no-op and prevents faint residuals elsewhere.
    auto privateRaw=frames[1];
    auto result=repairBurstDefects(privateRaw.data(),privateRaw.size(),planes[1],0,h,plan,high,{sites[0]},nullptr);
    assert(result.status==BayerDefectStatus::Ok && result.replaced==sites.size());
    assert(privateRaw==flat(planes[1]) && frames==original);
    // Preserve original coordinates, phase and overlap handling in strips.
    const uint32_t y0=496,rows=40;
    Raw strip(frames[3].begin()+y0*w*2,frames[3].begin()+(y0+rows)*w*2);
    result=repairBurstDefects(strip.data(),strip.size(),planes[3],y0,rows,plan,high);
    assert(result.status==BayerDefectStatus::Ok && result.replaced==5);
    auto expected=flat(planes[3]);
    assert(std::equal(strip.begin(),strip.end(),expected.begin()+y0*w*2));
    const auto before=strip;
    auto off=repairBurstDefects(strip.data(),strip.size(),planes[3],y0,rows,plan,BayerDefectSensitivity::Off,{sites[0]});
    assert(off.status==BayerDefectStatus::Disabled && strip==before);
    auto bad=discoverTemporalBurstDefects(planes,1,high,0,{},[](auto,auto,auto,Raw& out){out.clear();},1);
    assert(bad.status==BayerDefectStatus::ResourceFailure && bad.sites.empty());
    bad=discoverTemporalBurstDefects(planes,1,BayerDefectSensitivity::Off,0,{},[](auto,auto,auto,Raw&){assert(false);});
    assert(bad.status==BayerDefectStatus::Disabled && bad.sites.empty());
    planes[3].white=planes[3].blackByPhase[0];
    bad=discoverTemporalBurstDefects(planes,1,high,0,{},[](auto,auto,auto,Raw&){assert(false);});
    assert(bad.status==BayerDefectStatus::InvalidInput && bad.sites.empty());
    planes[3]=p; planes[4].cfaBlock=2;
    bad=discoverTemporalBurstDefects(planes,1,high,0,{},[](auto,auto,auto,Raw&){assert(false);});
    assert(bad.status==BayerDefectStatus::InvalidInput && bad.sites.empty());
}

// Hold-out bit-depth / CFA / missing-profile smoke tests with different
// black levels, no known noise profile and randomized dark samples.
void bitDepthAndMissingProfile() {
    constexpr uint32_t w=96,h=80;
    for(float white:{1023.f,4095.f,16383.f,65535.f})for(uint32_t cfa=0;cfa<4;++cfa){
        const BayerDefectPlane p{w,h,w*2,1,{64,80,96,112},white};
        const std::vector<uint32_t> truth{idx(w,30,30),idx(w,41,37),idx(w,52,44)};
        Frames clean,defective;
        std::mt19937 rng(81473+uint32_t(white)+cfa);
        std::normal_distribution<float> noise(0,1.1f);
        for(unsigned f=0;f<15;++f){
            auto r=flat(p);
            for(uint32_t y=0;y<h;++y)for(uint32_t x=0;x<w;++x){
                const float b=p.blackByPhase[(x&1u)+2u*(y&1u)];
                put(r,idx(w,x,y),uint16_t(std::clamp(std::lround(b+(white-b)*(2.0f+noise(rng))/959.0f),0L,65535L)));
            }
            clean.push_back(r);
            for(auto i:truth){
                const auto phase=((i/w)&1u)*2u+((i%w)&1u);
                raise(r,i,(white-p.blackByPhase[phase])*12.f/959.f);
            }
            defective.push_back(std::move(r));
        }
        const std::vector<BayerDefectPlane> planes(15,p);
        const auto good=discoverTemporalBurstDefects(planes,0,high,cfa,{},reader(clean,w));
        assert(good.status==BayerDefectStatus::Ok && good.sites.empty());
        const auto found=discoverTemporalBurstDefects(planes,0,high,cfa,{},reader(defective,w));
        assert(found.status==BayerDefectStatus::Ok && found.sites==truth);
        TemporalDefectNoise model;
        accumulateTemporalDefectNoise(model,p,{1,2});
        assert(!model.profiled);
        accumulateTemporalDefectNoise(model,p,std::vector<double>(8,std::numeric_limits<double>::quiet_NaN()));
        assert(!model.profiled);
        std::vector<double> profile{0.01,0.1,0.01,0.1,0.01,0.1,0.01,0.1};
        accumulateTemporalDefectNoise(model,p,profile);
        assert(model.profiled && model.alpha>0 && model.beta>0);
        const float a=model.alpha,b=model.beta;
        for(auto& v:profile)v*=2;
        accumulateTemporalDefectNoise(model,p,profile);
        assert(model.alpha>a && model.beta>b);
    }
}

// A large candidate flood must fail closed. Generate on demand rather than
// allocating a whole burst. A short read in another test covers I/O failure.
void overflowGuard() {
    constexpr uint32_t w=3072,h=3072;
    const BayerDefectPlane p{w,h,w*2,1,{64,64,64,64},1023};
    const auto plan=discoverTemporalBurstDefects(std::vector<BayerDefectPlane>(3,p),0,high,0,{},
        [&](std::size_t,uint32_t y0,uint32_t rows,Raw& raw) {
            raw.resize(std::size_t(w)*rows*2);
            for(uint32_t y=0;y<rows;++y)for(uint32_t x=0;x<w;++x)
                put(raw,y*w+x, ((y+y0)%6==3 && x%6==3)?900:66);
        });
    assert(plan.status==BayerDefectStatus::CandidateLimit && plan.sites.empty());
}

// Reproducible full-resolution journal I/O smoke test. Deliberately sparse,
// flat frames to test bounds, not a model of phone throughput or real noise.
// File is unlinked on open so no multi-GB fixture is shipped or left behind.
void scale(uint32_t w,uint32_t h,unsigned n,const std::string& folder) {
    const BayerDefectPlane p{w,h,w*2,1,{64,64,64,64},1023};
    std::string pattern=folder+"/temporal-scale-XXXXXX";
    std::vector<char> path(pattern.begin(),pattern.end());path.push_back(0);
    const int fd=::mkstemp(path.data());
    if(fd<0)throw std::runtime_error("scale mkstemp");
    ::unlink(path.data());
    struct Close {int fd; ~Close(){::close(fd);}} close{fd};
    const std::size_t bytes=std::size_t(w)*h*2;
    const std::vector<uint32_t> truth{idx(w,12,12),idx(w,22,h/3),idx(w,w/2,h/2),idx(w,w-24,h-24)};
    {
        auto raw=flat(p);
        for(auto i:truth)raise(raw,i,60);
        for(unsigned f=0;f<n;++f){
            std::size_t done=0;
            while(done<bytes){const auto k=::write(fd,raw.data()+done,bytes-done);
                if(k<0&&errno==EINTR)continue;
                if(k<=0)throw std::runtime_error("scale write");
                done+=std::size_t(k);}
        }
    }
    auto read=[&](std::size_t frame,uint32_t y,uint32_t rows,Raw& raw){
        raw.resize(std::size_t(w)*rows*2);
        std::size_t done=0;
        const uint64_t offset=uint64_t(frame)*bytes+uint64_t(y)*w*2;
        while(done<raw.size()){
            const auto k=::pread(fd,raw.data()+done,raw.size()-done,off_t(offset+done));
            if(k<0&&errno==EINTR)continue;
            if(k<=0)throw std::runtime_error("scale read");
            done+=std::size_t(k);
        }
    };
    const std::vector<BayerDefectPlane> planes(n,p);
    const auto t0=std::chrono::steady_clock::now();
    const auto next=discoverTemporalBurstDefects(planes,n/2,high,0,{},read);
    const auto t1=std::chrono::steady_clock::now();
    assert(next.sites==truth && next.framesScanned==n);
    const auto old=discoverBurstDefects(planes,n/2,high,[&](auto i,Raw& raw){read(i,0,h,raw);});
    const auto t2=std::chrono::steady_clock::now();
    assert(old.sites==truth);
    rusage usage{}; ::getrusage(RUSAGE_SELF,&usage);
    std::cout<<"scale "<<w<<"x"<<h<<" frames="<<n<<" temporal_ms="
        <<std::chrono::duration<double,std::milli>(t1-t0).count()<<" legacy_ms="
        <<std::chrono::duration<double,std::milli>(t2-t1).count()
        <<" process_peak_rss="<<usage.ru_maxrss<<" (KiB on Linux; includes generator + both methods)\n";
}

// Independent CPU translation of upstream #257 rx_hot_find.comp for the
// benchmark's equal-black, 10-bit grids. Same four rules, untrimmed sum,
// rounding and thresholds. Bounds are made safe and list outputs sorted/
// unique; no claims of GPU execution or actual upstream merge performance.
std::vector<uint32_t> upstreamReference(const Frames& frames, uint32_t w, uint32_t h,
                                        uint32_t cfa, float alpha, float beta) {
    const int W=int(w), H=int(h), N=int(frames.size());
    constexpr float black=64, span=959;
    std::vector<int> sum(std::size_t(w)*h);
    for(const auto& f:frames) for(std::size_t i=0;i<sum.size();++i) sum[i]+=get(f,uint32_t(i));
    const auto total=[&](int x,int y){return sum[std::size_t(y)*w+x];};
    const auto at=[&](int x,int y){return float(total(x,y))/N-black;};
    const auto code=[&](int x,int y){return (2*total(x,y)+N)/(2*N)-int(black);};
    const auto inner=[&](int x,int y,int b){return x>=b&&y>=b&&x<W-b&&y<H-b;};
    const auto sorted=[&](int x,int y){
        std::array<int,8> n{};unsigned k=0;
        for(int dy=-2;dy<=2;dy+=2)for(int dx=-2;dx<=2;dx+=2)if(dx||dy)n[k++]=total(x+dx,y+dy);
        std::sort(n.begin(),n.end());return n;
    };
    const auto med=[&](int x,int y){auto n=sorted(x,y);return .5f*(n[3]+n[4])/N-black;};
    const auto rise2=[&](int x,int y){auto n=sorted(x,y);return 2*total(x,y)-n[3]-n[4];};
    std::set<uint32_t> found;
    const auto add=[&](int x,int y){if(inner(x,y,2))found.insert(uint32_t(y)*w+x);};
    for(int y=2;y<H-2;++y)for(int x=2;x<W-2;++x) {
        const float v=at(x,y);
        if(inner(x,y,4)) {
            const float m=med(x,y),e=v-m;
            const bool green=((x+y)&1)==((cfa==0||cfa==3)?1:0);
            const float noise=span*std::sqrt(std::max(alpha*m/span,0.f)+beta)/std::sqrt(float(N));
            if(m<8 && e>(green?std::max(1.5f,9*noise):std::max(.8f,5*noise))) {
                unsigned highN=0,rises=0;
                for(int dy=-2;dy<=2;dy+=2)for(int dx=-2;dx<=2;dx+=2)
                    if(dx||dy) highN+=at(x+dx,y+dy)-m>=.5f*e;
                for(int dy=-1;dy<=1;++dy)for(int dx=-1;dx<=1;++dx)
                    if(dx||dy) rises+=at(x+dx,y+dy)-med(x+dx,y+dy)>.35f*e;
                if(highN<=1&&rises<=1)add(x,y);
            }
        }
        if(v<=5)continue;
        if(inner(x,y,8)){
            const int S=total(x,y);auto n=sorted(x,y);
            const int e=S-n[6];
            if(e>5*N&&e>2*(n[6]-n[0])){
                std::vector<std::pair<int,int>> island{{x,y}};
                bool large=false;
                for(std::size_t k=0;k<island.size()&&!large;++k){
                    auto q=island[k];
                    for(int dy=-1;dy<=1&&!large;++dy)for(int dx=-1;dx<=1;++dx){
                        if(!dx&&!dy)continue;
                        const std::pair<int,int> t{q.first+dx,q.second+dy};
                        if(std::find(island.begin(),island.end(),t)!=island.end())continue;
                        const int r=rise2(t.first,t.second);
                        if(r<=2*N||10*r<=e)continue;
                        if(island.size()==4){large=true;break;}
                        island.push_back(t);
                    }
                }
                if(!large&&island.size()>=3)for(auto t:island)add(t.first,t.second);
            }
        }
        bool mine=inner(x,y,4),other=code(x,y)>6;
        float top=-1e9f,low=1e9f;
        // Exact #257 full 5x5 surround loop (includes touching pixels).
        for(int dy=-2;dy<=2;++dy)for(int dx=-2;dx<=2;++dx){
            if(!dx&&!dy)continue;
            const float u=at(x+dx,y+dy);top=std::max(top,u);low=std::min(low,u);
            if(v-u<=5)mine=false;
            if(3*std::max(code(x+dx,y+dy),2)>=code(x,y))other=false;
        }
        if(mine&&v-top>5&&v-top>2*(top-low)){
            unsigned rises=0;
            for(int dy=-1;dy<=1;++dy)for(int dx=-1;dx<=1;++dx)
                if(dx||dy)rises+=at(x+dx,y+dy)-med(x+dx,y+dy)>.25f*(v-top);
            if(rises<=1)add(x,y);
        }
        if(other)add(x,y);
    }
    return {found.begin(),found.end()};
}

struct Metrics {
    uint64_t target=0,tp=0,fp=0,impulse=0,scenes=0;
    double residual=0, sceneError=0, ms=0;
};
void evaluate(Metrics& m,const std::vector<uint32_t>& found,const std::vector<uint32_t>& truth,uint32_t impulse,
              const Frames& defect,const Frames& pristine,const BayerDefectPlane& p,
              const BurstDefectPlan* plan) {
    m.target+=truth.size();++m.scenes;
    for(auto i:found){
        if(std::binary_search(truth.begin(),truth.end(),i))++m.tp;
        else {++m.fp;if(i==impulse)++m.impulse;}
    }
    // The same existing repair implementation for all candidates, including
    // old per-frame rechecks. This isolates discovery/repair policy, not
    // upstream GPU interpolation or full merge.
    for(std::size_t f=0;f<defect.size();++f){
        auto r=defect[f];
        if(plan)repairBurstDefects(r.data(),r.size(),p,0,p.height,*plan,high);
        else repairBayerDefects(r,p,found);
        for(auto i:truth)m.residual+=std::abs(int(get(r,i))-int(get(pristine[f],i)))/double(defect.size());
        for(auto i:found)if(!std::binary_search(truth.begin(),truth.end(),i)&&i!=impulse)
            m.sceneError+=std::abs(int(get(r,i))-int(get(pristine[f],i)))/double(defect.size());
    }
}

void sweep() {
    constexpr uint32_t w=128,h=112;
    const BayerDefectPlane p{w,h,w*2,1,{64,64,64,64},1023};
    const auto impulse=idx(w,104,82);
    std::cout<<"scene,frames,method,cases,target,tp,fp,impulses,residual_DN,scene_error_DN,detect_ms\n";
    for(unsigned scene=0;scene<4;++scene) for(unsigned n:{3,4,6,8,15,30}){
        std::array<Metrics,3> metrics{};
        for(unsigned seed=0;seed<12;++seed){
            std::mt19937 rng(17317+seed*71+scene*1009+n*19);
            std::normal_distribution<float> gauss(0,1);
            Frames clean,defect;
            const bool moving=scene==3;
            const float noise=scene==1?4.0f:scene>=2?1.5f:0.65f;
            // Four isolated points across Bayer phases, including warm and
            // intermittent, and 2x2 cluster. One-off impulse is not a target.
            std::vector<uint32_t> truth{idx(w,18,18),idx(w,33,24),idx(w,48,29),idx(w,62,34),
                                        idx(w,84,55),idx(w,85,55),idx(w,84,56),idx(w,85,56)};
            std::sort(truth.begin(),truth.end());
            for(unsigned f=0;f<n;++f){
                Raw r(w*h*2);
                const int shift=moving?int(f%5)-2:0;
                for(uint32_t y=0;y<h;++y)for(uint32_t x=0;x<w;++x){
                    const int sx=int(x)+shift;
                    float signal=scene<2?2.0f:3.0f+0.9f*float(std::max(0,sx-60));
                    if(scene>=2){
                        // Thin real lines, a resolved blurred light, texture,
                        // and a smooth region. Different shifts exercise
                        // unaligned sensor-coordinate averaging.
                        if(sx>3&&sx<15&&y>5&&y<100)signal+=18*((sx/2)%2);
                        if(y>65&&y<76)signal+=25*(1+std::sin(float(sx)*.63f));
                        const float dx=sx-100.f,dy=y-30.f;
                        signal+=110*std::exp(-(dx*dx+dy*dy)/5.0f);
                        if(sx>90&&y>90)signal+=44;
                    }
                    put(r,idx(w,x,y),uint16_t(std::clamp(int(std::lround(64+signal+noise*gauss(rng))),0,1023)));
                }
                clean.push_back(r);
                raise(r,truth[0],30);raise(r,truth[1],scene==1?12:5);
                raise(r,truth[2],scene==1?8:3);
                // The genuinely intermittent site is quiet at the 4 legacy
                // sample positions, whenever the actual burst is large enough.
                if(n<6?f!=1:(f!=0&&f!=1&&f!=n-1&&f!=n/2))raise(r,truth[3],45);
                for(unsigned i=4;i<8;++i)raise(r,truth[i],26);
                if(f==1)raise(r,impulse,230);
                defect.push_back(std::move(r));
            }
            const std::vector<BayerDefectPlane> planes(n,p);
            const auto start=std::chrono::steady_clock::now();
            const auto old=discoverBurstDefects(planes,1,high,[&](auto i,Raw& out){out=defect[i];});
            const auto t1=std::chrono::steady_clock::now();
            // Noise profile known to synthetic generator; the new detector
            // additionally measures its own temporal noise when needed.
            const float beta=noise*noise/(959.0f*959.0f);
            const auto base=upstreamReference(defect,w,h,seed%4,0,beta);
            const auto t2=std::chrono::steady_clock::now();
            const auto next=discoverTemporalBurstDefects(planes,1,high,seed%4,{0,beta,true},reader(defect,w),1);
            const auto t3=std::chrono::steady_clock::now();
            assert(old.status==BayerDefectStatus::Ok&&next.status==BayerDefectStatus::Ok&&next.framesScanned==n);
            evaluate(metrics[0],old.sites,truth,impulse,defect,clean,p,&old);
            evaluate(metrics[1],base,truth,impulse,defect,clean,p,nullptr);
            evaluate(metrics[2],next.sites,truth,impulse,defect,clean,p,&next);
            metrics[0].ms+=std::chrono::duration<double,std::milli>(t1-start).count();
            metrics[1].ms+=std::chrono::duration<double,std::milli>(t2-t1).count();
            metrics[2].ms+=std::chrono::duration<double,std::milli>(t3-t2).count();
        }
        for(unsigned i=0;i<3;++i){
            const auto& m=metrics[i];
            const char* method=i==0?"legacy":i==1?"upstream_cpu_reference":"temporal";
            std::cout<<scene<<','<<n<<','<<method<<','<<m.scenes<<','<<m.target<<','<<m.tp<<','<<m.fp<<','<<m.impulse<<','
                <<m.residual<<','<<m.sceneError<<','<<m.ms<<'\n';
        }
        assert(metrics[2].impulse==0);
        if(n==15||n==30)assert(metrics[2].tp>=metrics[0].tp);
    }
}
}  // namespace

int main(int argc,char** argv) {
    invariants();
    bitDepthAndMissingProfile();
    if(argc>1&&std::string(argv[1])=="--benchmark")sweep();
    else if(argc>2&&std::string(argv[1])=="--scale") {
        scale(4080,3064,15,argv[2]);
        scale(8160,6128,8,argv[2]);
        scale(8160,6128,30,argv[2]);
    } else if(argc>1&&std::string(argv[1])=="--overflow") overflowGuard();
    else std::cout<<"Temporal burst defect invariants passed\n";
}
