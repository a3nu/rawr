#include "Tint.h"
#include <algorithm>
#include <cmath>
#include <exception>
#include <mutex>
#include <thread>
namespace rawr::mfsr {
namespace {
constexpr int rows=96,overlap=24;     // a strip, and the rows solved beyond it on both sides
constexpr int sweeps=10;
constexpr float over=1.5f;            // over-relaxation
constexpr float bendLight=.2f,bendColour=.6f; // cost of bending against one sample: 20 times the weight of the stencil
constexpr int cell=8;                 // whole periods of either mosaic
constexpr int reach=5;                // radius of the smoothing
constexpr float noiseShare=4;          // variance of the solved colour against one sample's over the samples per photosite, with margin
// Fine grey detail looks slightly coloured to any mosaic. Colour changing this little against the brightness around it
// (variances) is taken for that.
constexpr float falseShare=.1f;
// GCC and Clang, as everywhere in this library's builds.
typedef float V4 __attribute__((vector_size(16)));
struct Strip {
    std::vector<V4> value,data; // brightness (green), red and blue less green; sums of weighted samples per colour
    std::vector<V4> weight;
    std::vector<V4> blurData,blurWeight,line;
    std::vector<float> agree;
};
int mirror(int i,int n){return i<0?-i:i>=n?2*n-2-i:i;}
// Window sums over 2*reach+1 rows and columns, edges repeated.
void blur(std::vector<float>& v,std::vector<float>& tmp,int w,int h) {
    constexpr float scale=1.f/(2*reach+1);
    tmp.resize(v.size());
    for(int y=0;y<h;++y){
        const float* p=v.data()+size_t(y)*w;
        float* q=tmp.data()+size_t(y)*w;
        for(int x=0;x<w;++x)q[x]=0;
        if(w<=2*reach){for(int x=0;x<w;++x)for(int i=-reach;i<=reach;++i)q[x]+=p[std::clamp(x+i,0,w-1)];}
        else {
            for(int x=0;x<reach;++x)for(int i=-reach;i<=reach;++i){
                q[x]+=p[std::max(x+i,0)];
                q[w-1-x]+=p[std::min(w-1-x+i,w-1)];
            }
            for(int i=-reach;i<=reach;++i){const float* r=p+i;for(int x=reach;x<w-reach;++x)q[x]+=r[x];}
        }
        for(int x=0;x<w;++x)q[x]*=scale;
    }
    for(int y=0;y<h;++y){
        float* q=v.data()+size_t(y)*w;
        std::fill_n(q,w,0.f);
        for(int i=-reach;i<=reach;++i){
            const float* p=tmp.data()+size_t(std::clamp(y+i,0,h-1))*w;
            for(int x=0;x<w;++x)q[x]+=p[x];
        }
        for(int x=0;x<w;++x)q[x]*=scale;
    }
}
// Three by three sums, missing neighbours left out.
void narrow(std::vector<V4>& v,std::vector<V4>& line,int w,int h) {
    line.assign(size_t(w)*2,V4{});
    V4* above=line.data(); V4* row=above+w;
    for(int y=0;y<h;++y){
        V4* p=v.data()+size_t(y)*w;
        for(int x=0;x<w;++x)row[x]=p[x]+(x?p[x-1]:V4{})+(x+1<w?p[x+1]:V4{});
        if(y)for(int x=0;x<w;++x)p[x-w]+=row[x];
        for(int x=0;x<w;++x)p[x]=row[x]+above[x];
        std::swap(above,row);
    }
}
struct Cells { std::array<float,3> sum{},count{}; };
}
RGB Tint::at(float x,float y) const {
    x=std::clamp(x,0.f,float(w-1)); y=std::clamp(y,0.f,float(h-1));
    const int i=std::min(int(x),w-2),j=std::min(int(y),h-2);
    const float a=x-i,b=y-j;
    const auto* p=rb.data()+(size_t(j)*w+i)*2;
    const auto* q=p+size_t(w)*2;
    const auto read=[&](int c){
        return ((p[c]*(1-a)+p[2+c]*a)*(1-b)+(q[c]*(1-a)+q[2+c]*a)*b)*step;
    };
    const float red=read(0),blue=read(1);
    return {red,-.5f*(red+blue),blue};
}
bool makeTint(Size s,Bayer phase,const Alignment& aligned,Tint& out,const std::atomic<bool>* cancel,unsigned threads) {
    if(s.w<48 || s.h<48 || unsigned(phase)>7 || aligned.frames.empty() || aligned.anchor>=aligned.frames.size())return false;
    std::vector<const Frame*> frames{&aligned.frames[aligned.anchor]};
    for(size_t i=0;i<aligned.frames.size();++i)
        if(i!=aligned.anchor && aligned.frames[i].quality>0)frames.push_back(&aligned.frames[i]);
    for(const Frame* f:frames)if(f->raw.size()!=size_t(s.w)*s.h)return false;
    float shot=0,read=0;
    for(int k=0;k<4;++k){shot+=.25f*frames[0]->noise.shot[k];read+=.25f*frames[0]->noise.read[k];}
    Tint result;
    result.w=s.w; result.h=s.h;
    result.rb.resize(size_t(s.w)*s.h*2);
    const int strips=(s.h+rows-1)/rows;
    const auto stopped=[&]{return cancel && cancel->load(std::memory_order_relaxed);};
    const auto solve=[&](int strip,Strip& t,std::vector<float>* scratch){
        // Whole cells, so that no strip judges movement differently from its neighbour.
        const int first=strip*rows,last=std::min(first+rows,s.h);
        const int top=std::max(0,first-overlap),bottom=std::min(s.h,last+overlap),h=bottom-top,w=s.w;
        const size_t n=size_t(w)*h;
        t.data.assign(n,V4{}); t.weight.assign(n,V4{}); t.value.assign(n,V4{});
        const int cw=(w+cell-1)/cell,ch=(h+cell-1)/cell;
        std::vector<Cells> still(size_t(cw)*ch),moving(still.size());
        t.agree.resize(still.size());
        std::vector<int> column(w),line(w);
        for(size_t k=0;k<frames.size();++k){
            const Frame& f=*frames[k];
            auto& cells=k?moving:still;
            std::fill(cells.begin(),cells.end(),Cells{});
            // The sample nearest to each photosite of the reference. First pass: colours per cell; second: add them.
            for(int pass=0;pass<2;++pass){
                if(pass && k)for(size_t i=0;i<still.size();++i){
                    float d=0,light=0;
                    for(int c=0;c<3;++c)if(moving[i].count[c]>0 && still[i].count[c]>0){
                        const float a=still[i].sum[c]/still[i].count[c];
                        d=std::max(d,std::abs(moving[i].sum[c]/moving[i].count[c]-a));
                        light+=a/3;
                    }
                    const float e=std::min(1.f,d/(.035f+4*std::min(.02f,std::sqrt(shot*std::max(0.f,light)+read))));
                    t.agree[i]=(1-e*e)*(1-e*e)*f.sharpness;
                }else if(pass)std::fill(t.agree.begin(),t.agree.end(),f.sharpness);
                for(int y=0;y<h;++y){
                    const bool flat=f.mesh.columns==0;
                    const size_t base=size_t(y)*w;
                    for(int x=0;x<w;++x){
                        // The mesh changes over 32 photosites: every eighth is enough.
                        if(flat?x==0:x%8==0){
                            const auto r=f.mesh.at(float(std::min(x+4,w-1)),float(top+y));
                            const int dx=int(std::lround(f.dx+r.x)),dy=int(std::lround(f.dy+r.y));
                            const int until=flat?w:std::min(x+8,w);
                            for(int i=x;i<until;++i){column[i]=i+dx;line[i]=top+y+dy;}
                        }
                        const int i=column[x],j=line[x];
                        if(i<0 || j<0 || i>=w || j>=s.h)continue;
                        const float v=f.raw[size_t(j)*w+i];
                        if(!std::isfinite(v))continue;
                        const int c=cfaColour(phase,i,j);
                        const size_t at=size_t(y/cell)*cw+x/cell;
                        if(!pass){cells[at].sum[c]+=v;cells[at].count[c]+=1;}
                        else {
                            constexpr int slot[]={1,0,2};
                            const float a=t.agree[at];
                            t.weight[base+x][slot[c]]+=a; t.data[base+x][slot[c]]+=a*v;
                        }
                    }
                }
            }
        }
        // Start from each colour's average over the nearest samples, and the brightness of each sample given those.
        t.blurData=t.data; t.blurWeight=t.weight;
        for(int k=0;k<2;++k){narrow(t.blurData,t.line,w,h);narrow(t.blurWeight,t.line,w,h);}
        for(int y=0;y<h;++y)for(int x=0;x<w;++x){
            const size_t i=size_t(y)*w+x;
            const V4 mean=t.blurData[i]/(t.blurWeight[i]+1e-6f);
            const V4 start{mean[0],mean[1]-mean[0],mean[2]-mean[0],0};
            float sum=0,mass=0;
            for(int k=0;k<3;++k){sum+=t.data[i][k]-t.weight[i][k]*(k?start[k]:0);mass+=t.weight[i][k];}
            t.value[i]=start;
            if(mass>1e-3f)t.value[i][0]=sum/mass;
        }
        for(int sweep=0;sweep<sweeps;++sweep){
            if(stopped())return;
            for(int y=0;y<h;++y){
                V4* p=t.value.data()+size_t(y)*w;
                const V4* u=t.value.data()+size_t(mirror(y-1,h))*w; const V4* d=t.value.data()+size_t(mirror(y+1,h))*w;
                const V4* uu=t.value.data()+size_t(mirror(y-2,h))*w; const V4* dd=t.value.data()+size_t(mirror(y+2,h))*w;
                const auto one=[&](int x,int l,int r,int ll,int rr){
                    const V4 q=(8*(p[l]+p[r]+u[x]+d[x])-2*(u[l]+u[r]+d[l]+d[r])-(p[ll]+p[rr]+uu[x]+dd[x]))*.05f;
                    const size_t i=size_t(y)*w+x;
                    const V4 W=t.weight[i],M=t.data[i];
                    // Brightness with red and blue eliminated, then those two.
                    const float er=bendColour/(W[1]+bendColour),eb=bendColour/(W[2]+bendColour);
                    const float light=(bendLight*q[0]+M[0]+er*(M[1]-W[1]*q[1])+eb*(M[2]-W[2]*q[2]))/
                                      (bendLight+W[0]+er*W[1]+eb*W[2]);
                    const V4 next{light,(M[1]-W[1]*light+bendColour*q[1])/(W[1]+bendColour),
                                  (M[2]-W[2]*light+bendColour*q[2])/(W[2]+bendColour),0};
                    p[x]+=over*(next-p[x]);
                };
                one(0,1,1,2,2); one(1,0,2,1,3);
                for(int x=2;x<w-2;++x)one(x,x-1,x+1,x-2,x+2);
                one(w-2,w-3,w-1,w-4,w-2); one(w-1,w-2,w-2,w-3,w-3);
            }
        }
        // Keep what stands out from the noise around it, and the local mean of the rest.
        auto &red=scratch[0],&blue=scratch[1],&power=scratch[2],&noise=scratch[3],&tmp=scratch[4];
        for(int k=0;k<4;++k)scratch[k].resize(n);
        for(size_t i=0;i<n;++i){
            const V4 v=t.value[i],W=t.weight[i];
            red[i]=v[1]; blue[i]=v[2]; power[i]=v[1]*v[1]+v[2]*v[2];
            noise[i]=W[0]+W[1]+W[2];
            tmp.resize(n);
        }
        auto &light=scratch[5],&contrast=scratch[6];
        light.resize(n); contrast.resize(n);
        for(size_t i=0;i<n;++i){
            light[i]=t.value[i][0]+.25f*(t.value[i][1]+t.value[i][2]); // brightness, not green
            contrast[i]=light[i]*light[i];
        }
        blur(red,tmp,w,h); blur(blue,tmp,w,h); blur(power,tmp,w,h); blur(noise,tmp,w,h); blur(light,tmp,w,h); blur(contrast,tmp,w,h);
        for(int y=first;y<last;++y)for(int x=0;x<w;++x){
            const size_t i=size_t(y-top)*w+x;
            const float spread=std::max(1e-12f,power[i]-red[i]*red[i]-blue[i]*blue[i]);
            const float expected=noiseShare*(shot*std::max(0.f,light[i])+read)/std::max(.05f,noise[i])+
                                 falseShare*std::max(0.f,contrast[i]-light[i]*light[i]);
            const float keep=std::max(0.f,1-expected/spread);
            const float r=red[i]+keep*(t.value[i][1]-red[i]),b=blue[i]+keep*(t.value[i][2]-blue[i]);
            const float mean=.25f*(r+b);
            const auto put=[&](int c,float v){
                result.rb[(size_t(y)*w+x)*2+c]=int16_t(std::lround(std::clamp(v/Tint::step,-32767.f,32767.f)));
            };
            put(0,r-mean); put(1,b-mean);
        }
    };
    std::atomic<int> next{0};
    std::exception_ptr failure;
    std::mutex lock;
    const auto work=[&]{
        try{
            Strip strip;
            std::vector<float> scratch[7];
            for(int i;!stopped() && (i=next.fetch_add(1))<strips;)solve(i,strip,scratch);
        }catch(...){
            std::lock_guard guard(lock);
            if(!failure)failure=std::current_exception();
            next=strips;
        }
    };
    if(!threads)threads=std::clamp(std::thread::hardware_concurrency(),1u,6u);
    std::vector<std::thread> pool;
    pool.reserve(threads);
    // A thread which cannot start only costs speed.
    try{for(unsigned i=1;i<threads;++i)pool.emplace_back(work);}catch(...){}
    work();
    for(auto& t:pool)t.join();
    if(failure)std::rethrow_exception(failure);
    if(stopped())return false;
    out=std::move(result);
    return true;
}
}
