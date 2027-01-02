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
struct Trail { std::array<float,3> every{},kept{}; float all{},voting{}; };
struct Strip {
    std::vector<V4> value,data; // green, red and blue; sums of weighted samples per colour
    std::vector<V4> weight;
    std::vector<V4> own,mixed;  // squares of the changes of each colour with their number, and products
    std::vector<Link> links;    // per two by two photosites
    std::vector<V4> blurData,blurWeight,line;
    std::vector<Cells> still,moving;
    std::vector<std::array<int,2>> shift;
    std::vector<Trail> trail;
    std::vector<Offset> rest; // what rounding left of it
    std::vector<float> mean,square;
    std::vector<float> agree,worth,change;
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
    std::vector<size_t> index{aligned.anchor};
    for(size_t i=0;i<aligned.frames.size();++i)
        if(i!=aligned.anchor && aligned.frames[i].quality>0){frames.push_back(&aligned.frames[i]);index.push_back(i);}
    for(const Frame* f:frames)if(f->raw.size()!=size_t(s.w)*s.h)return false;
    float shot=0,read=0;
    for(int k=0;k<4;++k){shot+=.25f*frames[0]->noise.shot[k];read+=.25f*frames[0]->noise.read[k];}
    Tint result;
    result.w=s.w; result.h=s.h;
    result.rb.resize(size_t(s.w)*s.h*2);
    result.columns=s.w/Tint::pitch; result.rows=s.h/Tint::pitch;
    result.nodes.resize(size_t(result.columns)*result.rows);
    result.votes.resize(aligned.frames.size());
    for(const size_t i:index){
        auto& v=result.votes[i];
        v.columns=s.w/Steady::cell; v.rows=s.h/Steady::cell;
        v.same.resize(size_t(v.columns)*v.rows);
    }
    static_assert(Tint::trailPitch==cell && cell==2*Steady::cell);
    const int trailColumns=s.w/cell,trailRows=s.h/cell;
    if(aligned.blend==Blend::Blur)result.trail.resize(size_t(trailColumns)*trailRows);
    const int strips=(s.h+rows-1)/rows;
    const auto stopped=[&]{return cancel && cancel->load(std::memory_order_relaxed);};
    // Which colour a photosite measures, as green, red and blue; either mosaic repeats after four.
    V4 filter[4][4]{};
    for(int y=0;y<4;++y)for(int x=0;x<4;++x){
        constexpr int slot[]={1,0,2};
        filter[y][x][slot[cfaColour(phase,x,y)]]=1;
    }
    // Where between the photosites each frame lies, per node of the mesh: cosine and sine across and down.
    const int turnColumns=(s.w+Mesh::pitch-1)/Mesh::pitch,turnRows=(s.h+Mesh::pitch-1)/Mesh::pitch;
    std::vector<std::vector<std::array<float,4>>> phases(frames.size());
    for(size_t k=0;k<frames.size();++k){
        phases[k].resize(size_t(turnColumns)*turnRows);
        for(int y=0;y<turnRows;++y)for(int x=0;x<turnColumns;++x){
            const float px=x*Mesh::pitch+.5f*Mesh::pitch,py=y*Mesh::pitch+.5f*Mesh::pitch;
            const auto r=frames[k]->mesh.at(px,py);
            const float a=6.2831853f*(frames[k]->dx+r.x),b=6.2831853f*(frames[k]->dy+r.y);
            phases[k][size_t(y)*turnColumns+x]={std::cos(a),std::sin(a),std::cos(b),std::sin(b)};
        }
    }
    // Samples go to the nearest photosite: those which lie off it blur the edges and count less.
    const auto near=[](float x,float y){return std::exp(-6.f*(x*x+y*y));};
    constexpr float doubtful=.5f;
    const float mosaic=cfaShift(phase)?.5f:.25f;
    const auto solve=[&](int strip,Strip& t,std::vector<float>* scratch){
        // Whole cells, so that no strip judges movement differently from its neighbour.
        const int first=strip*rows,last=std::min(first+rows,s.h);
        const int top=std::max(0,first-overlap),bottom=std::min(s.h,last+overlap),h=bottom-top,w=s.w;
        const size_t n=size_t(w)*h;
        t.data.assign(n,V4{}); t.weight.assign(n,V4{}); t.value.assign(n,V4{});
        const int cw=(w+cell-1)/cell,ch=(h+cell-1)/cell;
        t.agree.resize(size_t(cw)*ch); t.worth.resize(size_t(cw)*ch); t.change.resize(t.agree.size()); t.live.resize(t.agree.size());
        t.still.resize(t.agree.size()); t.moving.resize(t.agree.size()); t.shift.resize(size_t(cw)*h); t.rest.resize(size_t(cw)*h);
        t.trail.assign(result.trail.empty()?0:size_t(std::max(0,std::min(last/cell,trailRows)-first/cell))*trailColumns,Trail{});
        constexpr int slotOf[]={1,0,2}; // green comes first in the sums
        for(size_t k=0;k<frames.size();++k){
            const Frame& f=*frames[k];
            // The mesh changes over 32 photosites: once per cell across is enough.
            for(int y=0;y<h;++y)for(int x=0;x<cw;++x){
                const auto r=f.mesh.at(float(std::min(x*cell+4,w-1)),float(top+y));
                const int dx=int(std::lround(f.dx+r.x)),dy=int(std::lround(f.dy+r.y));
                t.shift[size_t(y)*cw+x]={dx,dy}; t.rest[size_t(y)*cw+x]={dx-f.dx-r.x,dy-f.dy-r.y};
            }
            auto& cells=k?t.moving:t.still;
            std::fill(cells.begin(),cells.end(),Cells{});
            // The sample nearest to each photosite of the reference. First pass: colours per cell; second: add them.
            for(int pass=0;pass<2;++pass){
                if(pass && k){
                    for(int cy=0;cy<ch;++cy)for(int cx=0;cx<cw;++cx){
                        const size_t i=size_t(cy)*cw+cx;
                        const Cells &was=t.still[i],&is=t.moving[i];
                        // Past the frame's border it shows nothing here, and must not count as agreeing.
                        if(!(is.count[0]+is.count[1]+is.count[2]>0)){t.agree[i]=t.worth[i]=0;continue;}
                        const auto mean=[](const Cells& c){
                            const V4 v=c.sum/(c.count+1e-6f);
                            return .25f*(2*v[0]+v[1]+v[2]);
                        };
                        float colour=0;
                        for(int c=0;c<3;++c)if(is.count[c]>0 && was.count[c]>0)
                            colour=std::max(colour,std::abs(is.sum[c]/is.count[c]-was.sum[c]/was.count[c]));
                        const bool whole=is.count[0]>0 && is.count[1]>0 && is.count[2]>0 && was.count[0]>0 && was.count[1]>0 && was.count[2]>0;
                        const float light=mean(was);
                        // An edge through the cell moves its average with the part of a photosite the frames lie apart.
                        const auto step=[&](int x,int y){
                            return x<0 || y<0 || x>=cw || y>=ch?0.f:std::abs(mean(t.still[size_t(y)*cw+x])-light);
                        };
                        const Offset rest=t.rest[size_t(std::min(cy*cell+cell/2,h-1))*cw+cx];
                        const float across=step(cx-1,cy)+step(cx+1,cy),down=step(cx,cy-1)+step(cx,cy+1);
                        const float free=(across*(std::abs(rest.x)+mosaic)+down*(std::abs(rest.y)+mosaic))/cell;
                        // One colour alone can show another part of the edge, as its samples lie apart.
                        const float d=whole?std::max(.31f*colour,std::abs(mean(is)-light)):colour;
                        const float noisy=.035f+4*std::min(.02f,std::sqrt(shot*std::max(0.f,light)+read));
                        const auto same=[&](float by){const float e=std::min(1.f,std::max(0.f,by)/noisy);return (1-e*e)*(1-e*e);};
                        t.agree[i]=aligned.blend==Blend::Freeze?same(d-free)*f.sharpness:f.sharpness;
                        // For the colour map a frame whose samples show another part of an edge is worth less, not nothing.
                        t.worth[i]=t.agree[i]*(doubtful+(1-doubtful)*same(colour));
                    }
                }else if(pass){
                    std::fill(t.agree.begin(),t.agree.end(),f.sharpness);
                    std::fill(t.worth.begin(),t.worth.end(),f.sharpness);
                }
                if(pass){
                    auto& votes=result.votes[index[k]];
                    for(int y=first/Steady::cell;y<std::min(last/Steady::cell,votes.rows);++y)for(int x=0;x<votes.columns;++x){
                        const size_t at=size_t(y)*votes.columns+x;
                        const float a=t.agree[size_t((y*Steady::cell-top)/cell)*cw+x*Steady::cell/cell]/f.sharpness;
                        votes.same[at]=uint8_t(a*(f.steady.empty()?255:f.steady.same[at])+.5f);
                    }
                    if(!result.trail.empty())for(int y=first/cell;y<std::min(last/cell,trailRows);++y)for(int x=0;x<trailColumns;++x){
                        const Cells& c=(k?t.moving:t.still)[size_t(y-top/cell)*cw+x];
                        if(!(c.count[0]>0 && c.count[1]>0 && c.count[2]>0))continue;
                        const uint8_t* v=votes.same.data()+size_t(2*y)*votes.columns+2*x;
                        const float w=f.quality*(v[0]+v[1]+v[votes.columns]+v[votes.columns+1])/1020.f;
                        Trail& sum=t.trail[size_t(y-first/cell)*trailColumns+x];
                        const V4 mean=c.sum/c.count;
                        for(int i=0;i<3;++i){sum.every[i]+=f.quality*mean[slotOf[i]];sum.kept[i]+=w*mean[slotOf[i]];}
                        sum.all+=f.quality; sum.voting+=w;
                    }
                }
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
                    }else if(const float a=t.worth[at];a>0){
                        V4* data=t.data.data()+size_t(y)*w; V4* weight=t.weight.data()+size_t(y)*w;
                        // Per cell of the movement map, two to a cell here.
                        constexpr int fine=Steady::cell;
                        const uint8_t* same=f.steady.empty()?nullptr:f.steady.same.data()+
                            size_t(std::min((top+y)/fine,f.steady.rows-1))*f.steady.columns;
                        float part[cell/fine];
                        for(int i=0;i<cell/fine;++i)part[i]=same?a*same[std::min(cx*(cell/fine)+i,f.steady.columns-1)]/255:a;
                        // Out of focus the photosites of a block look elsewhere (Halves): put each where it looks.
                        const Offset half=aligned.halves.at(float(cx*cell+4),float(top+y));
                        if(half.x!=0 || half.y!=0 || aligned.fringe.any){
                            // The same for the colours a lens sets apart. To the nearest photosite, counting what the frame
                            // lies off it: the frames then spread every colour equally, where sharing a sample out would
                            // soften some colours more than others.
                            const float mx=float(cx*cell+4),my=float(top+y);
                            const Offset rest=t.rest[size_t(y)*cw+cx],apart[3]{aligned.fringe.at(0,mx,my),{},aligned.fringe.at(2,mx,my)};
                            struct Place { int left,lower; float weight; } places[4];
                            for(int i=0;i<4;++i){
                                const Offset& o=apart[cfaColour(phase,i,j&3)];
                                const float x=rest.x+(i&1?half.x:-half.x)+o.x,y=rest.y+(j&1?half.y:-half.y)+o.y;
                                const int left=int(std::lround(x)),lower=int(std::lround(y));
                                places[i]={left,lower,near(x-left,y-lower)};
                            }
                            for(int x=from;x<to;++x)if(const float v=raw[x];std::isfinite(v)){
                                const auto& [left,lower,weight]=places[(x+dx)&3];
                                const int i=x+left,k=y+lower;
                                if(i<0 || i>=w || k<0 || k>=h)continue;
                                const V4 one=weight*part[(x-cx*cell)/fine]*of[(x+dx)&3];
                                const size_t at=size_t(k)*w+i;
                                t.weight[at]+=one; t.data[at]+=v*one;
                            }
                            continue;
                        }
                        const Offset rest=t.rest[size_t(y)*cw+cx];
                        const float share=near(rest.x,rest.y);
                        for(int x=from;x<to;++x)if(const float v=raw[x];std::isfinite(v)){
                            const V4 one=share*part[(x-cx*cell)/fine]*of[(x+dx)&3];
                            weight[x]+=one; data[x]+=one*v;
                        }
                    }
                }
            }
        }
        for(size_t i=0;i<t.trail.size();++i){
            const Trail& v=t.trail[i];
            auto& to=result.trail[size_t(first/cell)*trailColumns+i];
            to={0,0,0,1};
            if(!(v.all>0 && v.voting>0))continue;
            to[3]=v.voting/v.all;
            for(int c=0;c<3;++c)to[c]=(v.every[c]-v.kept[c])/v.all;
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
        // What the drawing has to know of the brightness around each place.
        {
            auto &mean=t.mean,&square=t.square,&tmp=scratch[8];
            mean.resize(n); square.resize(n);
            for(size_t i=0;i<n;++i){
                const V4 v=t.value[i];
                mean[i]=.25f*(2*v[0]+v[1]+v[2]); square[i]=mean[i]*mean[i];
            }
            // About as far as the mosaic needs to see every colour.
            if(cfaShift(phase))for(auto* v:{&mean,&square}){blur<3>(*v,tmp,w,h);blur<3>(*v,tmp,w,h);}
            else for(auto* v:{&mean,&square}){blur<2>(*v,tmp,w,h);blur<2>(*v,tmp,w,h);}
            constexpr int p=Tint::pitch;
            for(int y=first/p;y<std::min((last+p-1)/p,result.rows);++y)for(int x=0;x<result.columns;++x){
                const auto of=[&](const std::vector<float>& v,int i,int j){
                    i=std::clamp(i,0,w-p); j=std::clamp(j-top,0,h-p);
                    const float* q=v.data()+size_t(j)*w+i;
                    return .25f*(q[0]+q[1]+q[w]+q[w+1]);
                };
                const float light=of(mean,p*x,p*y);
                const float gx=(of(mean,p*x+2,p*y)-of(mean,p*x-2,p*y))/4,gy=(of(mean,p*x,p*y+2)-of(mean,p*x,p*y-2))/4;
                // How many frames agree here, and how evenly they lie between the photosites.
                float sum=0,squares=0,cs[2]{},sn[2]{};
                const int vx=std::min(x*p/Steady::cell,result.votes[index[0]].columns-1),vy=std::min(y*p/Steady::cell,result.votes[index[0]].rows-1);
                for(size_t k=0;k<frames.size();++k){
                    const float a=frames[k]->quality*frames[k]->sharpness*result.votes[index[k]].same[size_t(vy)*result.votes[index[0]].columns+vx]/255.f;
                    if(!(a>0))continue;
                    sum+=a; squares+=a*a;
                    const auto& turn=phases[k][size_t(std::min(y*p/Mesh::pitch,turnRows-1))*turnColumns+std::min(x*p/Mesh::pitch,turnColumns-1)];
                    cs[0]+=a*turn[0]; sn[0]+=a*turn[1]; cs[1]+=a*turn[2]; sn[1]+=a*turn[3];
                }
                sum=std::max(sum,1e-3f); squares=std::max(squares,1e-6f);
                const float many=std::max(1.f,sum*sum/squares);
                const float coverage=std::clamp((2-(std::hypot(cs[0],sn[0])+std::hypot(cs[1],sn[1]))/sum)*1.35f,0.f,1.f)*
                                     std::clamp((many-1)/3,0.f,1.f);
                const float left=std::max(1e-10f,(shot*std::max(0.f,light)+read)/many);
                const float stands=std::max(0.f,of(square,p*x,p*y)-light*light-1.5f*left)/left;
                const float sigma=std::lerp(std::sqrt(left),std::min(std::sqrt(left),.004f),stands/(stands+1));
                auto& node=result.nodes[size_t(y)*result.columns+x];
                node.light=_Float16(light); node.gx=_Float16(gx); node.gy=_Float16(gy); node.sigma=_Float16(sigma);
                node.spread=_Float16(.31f+.17f*(1-coverage)+std::min(.12f,2.5f*sigma));
                node.flat=_Float16(.6f/((1+stands)*(1+stands)));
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
