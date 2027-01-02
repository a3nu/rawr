#include "Tint.h"
#include <algorithm>
#include <cmath>
#include <exception>
#include <mutex>
#include <thread>
namespace rawr::mfsr {
namespace {
constexpr int rows=96,overlap=16;     // a strip, and the rows solved beyond it on both sides
constexpr int rounds=2,sweeps=3;      // how often the links between the colours are measured anew, and the sweeps for each
constexpr int most=10;                // sweeps of a cell that still changes, as along coloured edges
constexpr float settled=2e-3f,settledNoise=.3f; // change per sweep that ends it, and the same as a share of the noise
constexpr float over=1.55f;           // over-relaxation
constexpr float bend=2;               // variance of bending, against one sample's
constexpr float loose=.1f;            // least independence of the three colours
constexpr float linkNoise=4,linkFloor=9e-6f; // changes below this (noise variances, and absolute) count as grey
// Fine grey detail looks slightly coloured to any mosaic. Colour that varies this little against the brightness right there
// (variances, of the brightness what a three by three average does not follow: a bright twig some way off is no reason to
// take the colour of a leaf for false) is taken for that, unless it varies along with the brightness, as it does at a real edge.
constexpr float falseShare=.2f;
constexpr int cell=8;                 // whole periods of either mosaic
constexpr int reach=5;                // radius of the smoothing
constexpr float noiseShare=4;          // variance of the solved colour against one sample's over the samples per photosite, with margin
// GCC and Clang, as everywhere in this library's builds.
typedef float V4 __attribute__((vector_size(16)));
// How readily the three colours bend together: the inverse of a covariance.
struct Link { float gg,gr,gb,rr,rb,bb; };
struct Cells { V4 sum{},count{}; };
struct Strip {
    std::vector<V4> value,data; // green, red and blue; sums of weighted samples per colour
    std::vector<V4> weight;
    std::vector<V4> own,mixed;  // squares of the changes of each colour with their number, and products
    std::vector<Link> links;    // per two by two photosites
    std::vector<V4> blurData,blurWeight,line;
    std::vector<Cells> still,moving;
    std::vector<std::array<int,2>> shift;
    std::vector<float> agree,change;
    std::vector<uint8_t> live;
};
int mirror(int i,int n){return i<0?-i:i>=n?2*n-2-i:i;}
// Window sums over 2*reach+1 rows and columns, edges repeated.
template<int reach=mfsr::reach> void blur(std::vector<float>& v,std::vector<float>& tmp,int w,int h) {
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
// Edges change the colours in a fixed proportion, which differs from edge to edge. It is measured around each place from
// the solution so far, across whole blocks of the mosaic, and the solution then refined with it.
void measure(Strip& t,int w,int h,int lag,float shot,float read) {
    const int cw=(w+1)/2,ch=(h+1)/2;
    t.own.assign(size_t(cw)*ch,V4{}); t.mixed.assign(t.own.size(),V4{});
    for(int y=0;y<h;++y){
        const V4* p=t.value.data()+size_t(y)*w;
        const V4* u=t.value.data()+size_t(std::max(y-lag,0))*w; const V4* d=t.value.data()+size_t(std::min(y+lag,h-1))*w;
        V4* own=t.own.data()+size_t(y/2)*cw; V4* mixed=t.mixed.data()+size_t(y/2)*cw;
        const auto one=[&](int x,int l,int r){
            const V4 a=p[r]-p[l],b=d[x]-u[x];
            V4 square=a*a+b*b; square[3]=1;
            own[x/2]+=square;
            mixed[x/2]+=V4{a[0],a[0],a[1],0}*V4{a[1],a[2],a[2],0}+V4{b[0],b[0],b[1],0}*V4{b[1],b[2],b[2],0};
        };
        for(int x=0;x<lag;++x)one(x,0,x+lag);
        for(int x=lag;x<w-lag;++x)one(x,x-lag,x+lag);
        for(int x=w-lag;x<w;++x)one(x,x-lag,w-1);
    }
    for(int k=0;k<2;++k){narrow(t.own,t.line,cw,ch);narrow(t.mixed,t.line,cw,ch);}
    for(int y=0;y<ch;++y)for(int x=0;x<cw;++x){
        const size_t i=size_t(y)*cw+x;
        const V4 own=t.own[i],mixed=t.mixed[i];
        const float light=t.value[size_t(2*y)*w+2*x][0];
        const float grey=(linkNoise*(shot*std::max(0.f,light)+read)+linkFloor)*own[3];
        const float scale=3*bend/(own[0]+own[1]+own[2]+3*grey*(1+loose)),least=.02f*loose*bend;
        const float a=(own[0]+grey*(1+loose))*scale+least,d=(own[1]+grey*(1+loose))*scale+least,
                    f=(own[2]+grey*(1+loose))*scale+least;
        const float b=(mixed[0]+grey)*scale,c=(mixed[1]+grey)*scale,e=(mixed[2]+grey)*scale;
        const float A=d*f-e*e,B=c*e-b*f,C=b*e-c*d,k=1/(a*A+b*B+c*C);
        t.links[i]={A*k,B*k,C*k,(a*f-c*c)*k,(b*c-a*e)*k,(a*d-b*b)*k};
    }
}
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
    // Which colour a photosite measures, as green, red and blue; either mosaic repeats after four.
    V4 filter[4][4]{};
    for(int y=0;y<4;++y)for(int x=0;x<4;++x){
        constexpr int slot[]={1,0,2};
        filter[y][x][slot[cfaColour(phase,x,y)]]=1;
    }
    const auto solve=[&](int strip,Strip& t,std::vector<float>* scratch){
        // Whole cells, so that no strip judges movement differently from its neighbour.
        const int first=strip*rows,last=std::min(first+rows,s.h);
        const int top=std::max(0,first-overlap),bottom=std::min(s.h,last+overlap),h=bottom-top,w=s.w;
        const size_t n=size_t(w)*h;
        t.data.assign(n,V4{}); t.weight.assign(n,V4{}); t.value.assign(n,V4{});
        const int cw=(w+cell-1)/cell,ch=(h+cell-1)/cell;
        t.agree.resize(size_t(cw)*ch); t.change.resize(t.agree.size()); t.live.resize(t.agree.size());
        t.still.resize(t.agree.size()); t.moving.resize(t.agree.size()); t.shift.resize(size_t(cw)*h);
        for(size_t k=0;k<frames.size();++k){
            const Frame& f=*frames[k];
            // The mesh changes over 32 photosites: once per cell across is enough.
            for(int y=0;y<h;++y)for(int x=0;x<cw;++x){
                const auto r=f.mesh.at(float(std::min(x*cell+4,w-1)),float(top+y));
                t.shift[size_t(y)*cw+x]={int(std::lround(f.dx+r.x)),int(std::lround(f.dy+r.y))};
            }
            auto& cells=k?t.moving:t.still;
            std::fill(cells.begin(),cells.end(),Cells{});
            // The sample nearest to each photosite of the reference. First pass: colours per cell; second: add them.
            for(int pass=0;pass<2;++pass){
                if(pass && k)for(size_t i=0;i<t.still.size();++i){
                    float d=0,light=0;
                    const Cells &was=t.still[i],&is=t.moving[i];
                    for(int c=0;c<3;++c)if(is.count[c]>0 && was.count[c]>0){
                        const float a=was.sum[c]/was.count[c];
                        d=std::max(d,std::abs(is.sum[c]/is.count[c]-a));
                        light+=a/3;
                    }
                    const float e=std::min(1.f,d/(.035f+4*std::min(.02f,std::sqrt(shot*std::max(0.f,light)+read))));
                    t.agree[i]=aligned.blend==Blend::Freeze?(1-e*e)*(1-e*e)*f.sharpness:f.sharpness;
                }else if(pass)std::fill(t.agree.begin(),t.agree.end(),f.sharpness);
                for(int y=0;y<h;++y)for(int cx=0;cx<cw;++cx){
                    const auto [dx,dy]=t.shift[size_t(y)*cw+cx];
                    const int j=top+y+dy;
                    if(j<0 || j>=s.h)continue;
                    const int from=std::max(cx*cell,-dx),to=std::min({(cx+1)*cell,w,w-dx});
                    const float* raw=f.raw.data()+size_t(j)*w+dx;
                    const V4* of=filter[j&3];
                    const size_t at=size_t(y/cell)*cw+cx;
                    if(!pass){
                        Cells& sum=cells[at];
                        for(int x=from;x<to;++x)if(const float v=raw[x];std::isfinite(v)){
                            const V4 one=of[(x+dx)&3];
                            sum.sum+=one*v; sum.count+=one;
                        }
                    }else if(const float a=t.agree[at];a>0){
                        V4* data=t.data.data()+size_t(y)*w; V4* weight=t.weight.data()+size_t(y)*w;
                        // Per cell of the movement map, two to a cell here.
                        constexpr int fine=Steady::cell;
                        const uint8_t* same=f.steady.empty()?nullptr:f.steady.same.data()+
                            size_t(std::min((top+y)/fine,f.steady.rows-1))*f.steady.columns;
                        float part[cell/fine];
                        for(int i=0;i<cell/fine;++i)part[i]=same?a*same[std::min(cx*(cell/fine)+i,f.steady.columns-1)]/255:a;
                        // Out of focus the photosites of a block look elsewhere (Halves): put each where it looks.
                        const Offset half=aligned.halves.at(float(cx*cell+4),float(top+y));
                        if(half.x!=0 || half.y!=0){
                            // Between two photosites each gets its share.
                            const float down=j&1?half.y:-half.y;
                            const int lower=int(std::floor(down));
                            for(int row=0;row<2;++row){
                                const int k=y+lower+row;
                                const float share=row?down-lower:1-(down-lower);
                                if(k<0 || k>=h || share<.01f)continue;
                                V4* d=t.data.data()+size_t(k)*w; V4* m=t.weight.data()+size_t(k)*w;
                                for(int x=from;x<to;++x)if(const float v=raw[x];std::isfinite(v)){
                                    const float across=(x+dx)&1?half.x:-half.x;
                                    const int left=int(std::floor(across));
                                    const V4 one=share*part[(x-cx*cell)/fine]*of[(x+dx)&3];
                                    for(int side=0;side<2;++side){
                                        const int i=x+left+side;
                                        const float a=side?across-left:1-(across-left);
                                        if(i<0 || i>=w || a<.01f)continue;
                                        m[i]+=a*one; d[i]+=a*v*one;
                                    }
                                }
                            }
                            continue;
                        }
                        for(int x=from;x<to;++x)if(const float v=raw[x];std::isfinite(v)){
                            const V4 one=part[(x-cx*cell)/fine]*of[(x+dx)&3];
                            weight[x]+=one; data[x]+=one*v;
                        }
                    }
                }
            }
        }
        // Start from each colour's average over the nearest samples, and the brightness of each sample given those.
        t.blurData=t.data; t.blurWeight=t.weight;
        for(int k=0;k<2;++k){narrow(t.blurData,t.line,w,h);narrow(t.blurWeight,t.line,w,h);}
        for(size_t i=0;i<n;++i){
            const V4 mean=t.blurData[i]/(t.blurWeight[i]+1e-6f),off=t.data[i]-t.weight[i]*mean,W=t.weight[i];
            const float mass=W[0]+W[1]+W[2],lift=mass>1e-3f?(off[0]+off[1]+off[2])/mass:0;
            t.value[i]=mean+V4{lift,lift,lift,0};
        }
        // At first green bends three times less readily than red and blue bend from it.
        t.links.assign(size_t((w+1)/2)*((h+1)/2),Link{1.4f,-.6f,-.6f,.6f,0,.6f});
        for(int round=0;round<=rounds;++round){
            if(round)measure(t,w,h,cfaShift(phase)?2:1,shot,read);
            std::fill(t.change.begin(),t.change.end(),1.f);
            for(int sweep=0;sweep<most;++sweep){
                if(stopped())return;
                // Every cell at first, then those which change or have a neighbour that does.
                bool any=false;
                for(int cy=0;cy<ch;++cy)for(int cx=0;cx<cw;++cx){
                    bool live=sweep<sweeps;
                    for(int y=std::max(cy-1,0);!live && y<=std::min(cy+1,ch-1);++y)
                        for(int x=std::max(cx-1,0);x<=std::min(cx+1,cw-1);++x)live|=t.change[size_t(y)*cw+x]>1;
                    t.live[size_t(cy)*cw+cx]=live; any|=live;
                }
                if(!any)break;
                if(sweep+1>=sweeps)std::fill(t.change.begin(),t.change.end(),0.f);
                // Each place waits for the one before it. Four rows together, each two places behind the one above,
                // give the processor something to do meanwhile and the same result as one after the other.
                constexpr int together=4;
                for(int first=0;first<h;first+=together){
                    const int count=std::min(together,h-first);
                    struct Row { V4 *p,*u,*d,*uu,*dd; const V4 *weight,*data; const Link* links; size_t cells; V4 top; bool live; };
                    Row lines[together];
                    for(int k=0;k<count;++k){
                        const int y=first+k;
                        const auto at=[&](int j){return t.value.data()+size_t(mirror(j,h))*w;};
                        lines[k]={at(y),at(y-1),at(y+1),at(y-2),at(y+2),t.weight.data()+size_t(y)*w,t.data.data()+size_t(y)*w,
                                  t.links.data()+size_t(y/2)*((w+1)/2),size_t(y/cell)*cw,V4{},false};
                    }
                    const auto one=[&](const Row& o,int x,int l,int r,int ll,int rr){
                        V4* p=o.p;
                        const V4 q=(8*(p[l]+p[r]+o.u[x]+o.d[x])-2*(o.u[l]+o.u[r]+o.d[l]+o.d[r])-(p[ll]+p[rr]+o.uu[x]+o.dd[x]))*.05f;
                        const V4 W=o.weight[x],e=o.data[x]-W*q;
                        const Link& k=o.links[x/2];
                        const float a=k.gg+W[0],b=k.gr,c=k.gb,f=k.rr+W[1],g=k.rb,m=k.bb+W[2];
                        const float A=f*m-g*g,B=c*g-b*m,C=b*g-c*f,E=b*c-a*g;
                        const float det=1/(a*A+b*B+c*C);
                        const V4 next{A*e[0]+B*e[1]+C*e[2],B*e[0]+(a*m-c*c)*e[1]+E*e[2],C*e[0]+E*e[1]+(a*f-b*b)*e[2],0};
                        const V4 move=q+next*det-p[x];
                        p[x]+=over*move;
                        return move;
                    };
                    for(int column=0;column<w+2*(count-1);++column)for(int k=0;k<count;++k){
                        const int x=column-2*k;
                        if(x<0 || x>=w)continue;
                        Row& o=lines[k];
                        if(x%cell==0){o.live=t.live[o.cells+x/cell];o.top=V4{};}
                        if(!o.live)continue;
                        const V4 move=x>=2 && x<w-2?one(o,x,x-1,x+1,x-2,x+2)
                                                   :one(o,x,mirror(x-1,w),mirror(x+1,w),mirror(x-2,w),mirror(x+2,w));
                        const V4 size=move*move;
                        o.top=size>o.top?size:o.top;
                        if(x%cell==cell-1 || x==w-1){
                            const float light=o.p[x/cell*cell][0];
                            const float limit=settled*settled+settledNoise*settledNoise*(shot*std::max(0.f,light)+read);
                            float& change=t.change[o.cells+x/cell];
                            change=std::max(change,std::max({o.top[0],o.top[1],o.top[2]})/limit);
                        }
                    }
                }
            }
        }
        // Keep what stands out from the noise around it, and the local mean of the rest.
        auto &red=scratch[0],&blue=scratch[1],&power=scratch[2],&noise=scratch[3],&light=scratch[4];
        auto &contrast=scratch[5],&redLight=scratch[6],&blueLight=scratch[7],&tmp=scratch[8],&fine=scratch[9];
        for(int k=0;k<8;++k)scratch[k].resize(n);
        for(size_t i=0;i<n;++i){
            const V4 v=t.value[i]-t.value[i][0],W=t.weight[i];
            red[i]=v[1]; blue[i]=v[2]; power[i]=v[1]*v[1]+v[2]*v[2];
            noise[i]=W[0]+W[1]+W[2]; light[i]=t.value[i][0]+.25f*(v[1]+v[2]);
            contrast[i]=light[i]*light[i]; redLight[i]=v[1]*light[i]; blueLight[i]=v[2]*light[i];
        }
        fine=light;
        blur<1>(fine,tmp,w,h);
        for(size_t i=0;i<n;++i){const float d=light[i]-fine[i];fine[i]=d*d;}
        blur<2>(fine,tmp,w,h);
        for(int k=0;k<8;++k)blur(scratch[k],tmp,w,h);
        for(int y=first;y<last;++y)for(int x=0;x<w;++x){
            const size_t i=size_t(y-top)*w+x;
            const float spread=std::max(1e-12f,power[i]-red[i]*red[i]-blue[i]*blue[i]);
            const float varies=std::max(1e-12f,contrast[i]-light[i]*light[i]);
            const float a=redLight[i]-red[i]*light[i],c=blueLight[i]-blue[i]*light[i];
            const float alone=1-std::min(1.f,(a*a+c*c)/(varies*spread)); // share of the colour's variance
            const float expected=noiseShare*(shot*std::max(0.f,light[i])+read)/std::max(.05f,noise[i])+
                                 falseShare*fine[i]*alone*alone*alone;
            const float keep=std::max(0.f,1-expected/spread);
            const V4 v=t.value[i]-t.value[i][0];
            const float r=red[i]+keep*(v[1]-red[i]),b=blue[i]+keep*(v[2]-blue[i]);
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
            std::vector<float> scratch[10];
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
