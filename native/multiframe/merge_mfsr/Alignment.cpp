#include "Reference.h"
#include "Pair.h"
#include <algorithm>
#include <cmath>
#include <exception>
#include <limits>
#include <mutex>
#include <thread>

namespace rawr::mfsr {
double focalPixels(Size s,Geometry g) {
    if(s.w<=0 || s.h<=0 || !(g.equivalentMm>0) || !std::isfinite(g.equivalentMm) ||
       !(g.rawZoom>=1) || !std::isfinite(g.rawZoom)) return 0;
    if(g.fullRaw.w || g.fullRaw.h) {
        if(g.fullRaw.w<s.w || g.fullRaw.h<s.h) return 0;
        s=g.fullRaw;
    }
    return std::hypot(double(s.w),double(s.h))*g.equivalentMm*g.rawZoom/std::hypot(36.,24.);
}
int searchRadius(Size s,Geometry g,int stride,Size guide) {
    if(stride<=0) return 6;
    // Allow 5 mrad of angular excursion relative to the anchor. Keep the
    // existing minimum and bound cost and overlap, not the lens focal length.
    const int cap=std::clamp(std::min(guide.w,guide.h)/3,6,32);
    return int(std::clamp(std::ceil(.005*focalPixels(s,g)/stride),6.,double(cap)));
}
namespace {
constexpr int pitch = 32; // sensor pixels
}
Pyramid makePyramid(Size s,Bayer phase,const Frame& f,PyramidBackend* device) {
    Pyramid levels;
    if(device && device->build(s,phase,f,levels)) {
        int w=s.w/2,h=s.h/2;
        for(size_t i=0;i<levels.size() && i<5;++i,w/=2,h/=2) {
            const auto& l=levels[i];
            if(l.w!=w || l.h!=h || l.data.size()!=size_t(w)*h ||
               !std::all_of(l.data.begin(),l.data.end(),[](float v){return std::isfinite(v);})) break;
            if(std::min(w,h)<56 || i==4) {
                if(i+1==levels.size()) return levels;
                break;
            }
        }
    }
    levels.clear();
    Plane g(s.w/2,s.h/2);
    int a = 1 ^ cfaOrder(phase), b = 2 ^ cfaOrder(phase);
    auto green = [&](int x,int y,int i) { return f.raw[size_t(2*y+i/2)*s.w+2*x+i%2]; };
    // A quad sensor's 2x2 block is one colour: average it. The low pass below is zero at the spacing of the colours,
    // so what remains is the brightness of all of them.
    const bool quad=cfaShift(phase)>0;
    for (int y=0;y<g.h;++y) for (int x=0;x<g.w;++x)
        g.data[size_t(y)*g.w+x]=quad ? .25f*(green(x,y,0)+green(x,y,1)+green(x,y,2)+green(x,y,3))
                                     : .5f*(green(x,y,a)+green(x,y,b));
    // Symmetric low pass before matching and before each decimation.
    constexpr int k[]={1,4,6,4,1};
    for (int step=1;;step=2) {
        Plane tmp(g.w/step,g.h), out(tmp.w,g.h/step);
        for (int y=0;y<g.h;++y) for (int x=0;x<tmp.w;++x)
            for(int i=-2;i<=2;++i)
                tmp.data[size_t(y)*tmp.w+x]+=k[i+2]*g(std::clamp(x*step+i,0,g.w-1),y)/16;
        for (int y=0;y<out.h;++y) for (int x=0;x<out.w;++x)
            for(int i=-2;i<=2;++i)
                out.data[size_t(y)*out.w+x]+=k[i+2]*tmp(x,std::clamp(y*step+i,0,g.h-1))/16;
        levels.push_back(std::move(out));
        if (std::min(tmp.w,g.h/step)<56 || levels.size()==5) break;
        g=levels.back();
    }
    return levels;
}
namespace {
bool coarse(const Plane& a,const Plane& b,Offset& d) {
    double best=std::numeric_limits<double>::infinity();
    double costs[13][13]{};
    const int step=std::max(1,std::max(a.w,a.h)/192);
    for(int j=-6;j<=6;++j) for(int i=-6;i<=6;++i) {
        double cost=0;
        for(int y=6;y<a.h-6;y+=step) for(int x=6;x<a.w-6;x+=step)
            cost+=std::min(std::abs(a(x,y)-b(x+i,y+j)),.035f);
        costs[j+6][i+6]=cost;
        if(cost<best) { best=cost; d={float(i),float(j)}; }
    }
    // Repeated patterns can provide an excellent but non-unique match.
    for(int j=-6;j<=6;++j) for(int i=-6;i<=6;++i)
        if ((std::abs(i-d.x)>1 || std::abs(j-d.y)>1) && costs[j+6][i+6]<=best*1.03+1e-7)
            return false;
    return true;
}
// Robust Lucas-Kanade translation. Symmetric gradients reduce interpolation bias.
bool refine(const Plane& a,const Plane& b,Offset& d,int cx,int cy,int radius) {
    int stride=std::max(1,radius/128);
    for (int iter=0;iter<9;++iter) {
        double xx=0,xy=0,yy=0,xt=0,yt=0,weight=0;
        int n=0;
        for(int y=std::max(1,cy-radius);y<std::min(a.h-1,cy+radius);y+=stride)
            for(int x=std::max(1,cx-radius);x<std::min(a.w-1,cx+radius);x+=stride) {
                float u=x+d.x,v=y+d.y;
                if(u<1 || v<1 || u>=b.w-2 || v>=b.h-2) continue;
                float t=a(x,y)-b.sample(u,v);
                float gx=.25f*(a(x+1,y)-a(x-1,y)+b.sample(u+1,v)-b.sample(u-1,v));
                float gy=.25f*(a(x,y+1)-a(x,y-1)+b.sample(u,v+1)-b.sample(u,v-1));
                double w=1/(1+double(t)*t/.0004);
                xx+=w*gx*gx; xy+=w*gx*gy; yy+=w*gy*gy;
                xt+=w*gx*t; yt+=w*gy*t; weight+=w; ++n;
            }
        double det=xx*yy-xy*xy;
        if(n<60 || weight<.45*n || !(det>1e-7*n*(xx+yy))) return false;
        float dx=float((yy*xt-xy*yt)/det), dy=float((xx*yt-xy*xt)/det);
        if (!std::isfinite(dx) || !std::isfinite(dy)) return false;
        d.x+=std::clamp(dx,-.75f,.75f);
        d.y+=std::clamp(dy,-.75f,.75f);
        if(dx*dx+dy*dy<1e-6f) break;
    }
    return true;
}
// Evaluate the extended search on a common central region, then refine
// and score it on the same fine grid as the ordinary short-range solution.
bool extended(const Pyramid& a,const Pyramid& b,int radius,Offset& result) {
    const auto& p=a.back();
    const auto& q=b.back();
    const int stride=std::max(1,std::max(p.w,p.h)/96);
    double best=1e99;
    Offset seed{};
    for(int j=-radius;j<=radius;++j) for(int i=-radius;i<=radius;++i) {
        double cost=0;
        for(int y=radius;y<p.h-radius;y+=stride) {
            for(int x=radius;x<p.w-radius;x+=stride)
                cost+=std::min(.035f,std::abs(p(x,y)-q(x+i,y+j)));
            if(cost>best) break;
        }
        if(cost<best) { best=cost; seed={float(i),float(j)}; }
    }
    if(std::max(std::abs(seed.x),std::abs(seed.y))<6) return false;
    for(size_t k=a.size();k-->0;) {
        if(k+1<a.size()) { seed.x*=2; seed.y*=2; }
        const auto& grid=a[k];
        if(!refine(grid,b[k],seed,grid.w/2,grid.h/2,std::max(grid.w,grid.h))) return false;
    }
    result=seed;
    return true;
}
bool estimate(const Pyramid& a,const Pyramid& b,Frame& f,int radius) {
    Offset d{};
    bool ordinary=true;
    size_t levels=a.size();
    while(!coarse(a[levels-1],b[levels-1],d)) {
        if(levels==1) { ordinary=false; break; }
        --levels;
    }
    for(size_t k=levels;ordinary && k-->0;) {
        if(k+1<levels) { d.x*=2; d.y*=2; }
        const Plane& p=a[k];
        ordinary=refine(p,b[k],d,p.w/2,p.h/2,std::max(p.w,p.h));
    }
    // Repeating texture can make the coarsest level prefer a distant period.
    // Check a second candidate near the origin on the finer guide. Compare
    // robust residuals on the same overlap, without restricting the long path.
    if (ordinary && levels>1 && std::max(std::abs(d.x),std::abs(d.y))>4) {
        const Plane& p=a[0];
        const Plane& q=b[0];
        Offset alt{};
        // Seed the second refinement within four half-resolution pixels.
        // A direct zero-shift start can lie outside the convergence basin.
        double minCost=1e99;
        const int stride=std::max(1,std::max(p.w,p.h)/96);
        for(int j=-4;j<=4;++j) for(int i=-4;i<=4;++i) {
            double cost=0;
            for(int y=4;y<p.h-4;y+=stride) for(int x=4;x<p.w-4;x+=stride)
                cost+=std::min(.035f,std::abs(p(x,y)-q(x+i,y+j)));
            if(cost<minCost) { minCost=cost; alt={float(i),float(j)}; }
        }
        if (refine(p,q,alt,p.w/2,p.h/2,std::max(p.w,p.h))) {
            int step=std::max(1,std::max(p.w,p.h)/160);
            double original=0,other=0;
            int used=0;
            for(int y=0;y<p.h;y+=step) for(int x=0;x<p.w;x+=step) {
                auto inside=[&](Offset t) {
                    return x+t.x>=0 && y+t.y>=0 && x+t.x<p.w-1 && y+t.y<p.h-1;
                };
                if(!inside(d) || !inside(alt)) continue;
                auto loss=[&](Offset t) {
                    return std::min(.035f,std::abs(p(x,y)-q.sample(x+t.x,y+t.y)));
                };
                original+=loss(d);
                other+=loss(alt);
                ++used;
            }
            if (used>=60 && other<.95*original) d=alt;
        }
    }
    if(radius>6) {
        Offset far{};
        if(extended(a,b,radius,far)) {
            const auto& p=a.front();
            const auto& q=b.front();
            int inc=std::max(1,std::max(p.w,p.h)/128);
            double shortLoss=0,longLoss=0;
            double aa=0,bb=0,ab=0,sa=0,sb=0;
            size_t n=0;
            for(int y=0;y<p.h;y+=inc) for(int x=0;x<p.w;x+=inc) {
                auto inside=[&](Offset r) {
                    return x+r.x>=0 && y+r.y>=0 && x+r.x<p.w-1 && y+r.y<p.h-1;
                };
                if(!inside(far) || (ordinary && !inside(d))) continue;
                auto cost=[&](Offset r) { return std::min(.035f,std::abs(p(x,y)-q.sample(x+r.x,y+r.y))); };
                if(ordinary) shortLoss+=cost(d);
                longLoss+=cost(far); ++n;
                double u=p(x,y),v=q.sample(x+far.x,y+far.y);
                sa+=u; sb+=v; aa+=u*u; bb+=v*v; ab+=u*v;
            }
            // A distant periodic lookalike may beat a poor local fit. Require
            // positive normalized correlation over the entire shared overlap.
            double cov=n*ab-sa*sb,va=n*aa-sa*sa,vb=n*bb-sb*sb;
            if(n>=60 && va>0 && vb>0 && cov>.92*std::sqrt(va*vb) &&
               (!ordinary || longLoss<.85*shortLoss)) { d=far; ordinary=true; }
        }
    }
    if(!ordinary) return false;
    // Reject globally incoherent matches. Local occlusion is allowed.
    const auto& src=a.front();
    const auto& dst=b.front();
    double total=0, energy=0;
    size_t valid=0;
    int step=std::max(1,std::max(src.w,src.h)/160);
    for(int y=1;y<src.h-1;y+=step) for(int x=1;x<src.w-1;x+=step) {
        float u=x+d.x,v=y+d.y;
        if(u<1 || v<1 || u>=src.w-2 || v>=src.h-2) continue;
        double e=src(x,y)-dst.sample(u,v);
        total+=std::min(.0016,e*e);
        double gx=src(x+1,y)-src(x-1,y), gy=src(x,y+1)-src(x,y-1);
        energy+=gx*gx+gy*gy;
        ++valid;
    }
    if(valid<60 || total>valid*.0004+energy*.018) return false;
    f.dx=2*d.x; f.dy=2*d.y;
    Mesh& m=f.mesh;
    m.columns=(2*a[0].w+pitch-1)/pitch;
    m.rows=(2*a[0].h+pitch-1)/pitch;
    m.residual.resize(size_t(m.rows)*m.columns);
    for(int j=0;j<m.rows;++j) for(int i=0;i<m.columns;++i) {
        Offset q=d;
        if(!refine(a[0],b[0],q,i*16+8,j*16+8,13)) continue;
        Offset r{2*(q.x-d.x),2*(q.y-d.y)};
        // Avoid following independently moving foreground into the background warp.
        if(r.x*r.x+r.y*r.y<=1.5f*1.5f) m.residual[size_t(j)*m.columns+i]=r;
    }
    return true;
}
}
bool registerCandidate(Size s,Bayer phase,Geometry geometry,const Frame& reference,Frame& candidate,Pyramid& ref,PyramidBackend* device) {
    if(s.w<48 || s.h<48 || int64_t(s.w)*s.h>16000000 || unsigned(phase)>7 ||
       reference.raw.size()!=size_t(s.w)*s.h || candidate.raw.size()!=reference.raw.size()) return false;
    if(ref.empty()) ref=makePyramid(s,phase,reference,device);
    int radius=searchRadius(s,geometry,1<<ref.size(),{ref.back().w,ref.back().h});
    candidate.mesh={};
    return estimate(ref,makePyramid(s,phase,candidate,device),candidate,radius);
}
Offset Mesh::at(float x,float y) const {
    if(columns<=0 || rows<=0 || residual.size()!=size_t(columns)*rows ||
       !std::isfinite(x) || !std::isfinite(y)) return {};
    x=std::clamp((x+.5f)/pitch-.5f,0.f,float(columns-1));
    y=std::clamp((y+.5f)/pitch-.5f,0.f,float(rows-1));
    auto mix=[](Offset a,Offset b,float t) {
        return Offset{std::lerp(a.x,b.x,t),std::lerp(a.y,b.y,t)};
    };
    auto line=[&](int j) {
        size_t base=size_t(j)*columns;
        return mix(residual[base+int(x)],residual[base+std::min(int(x)+1,columns-1)],x-int(x));
    };
    return mix(line(int(y)),line(std::min(int(y)+1,rows-1)),y-int(y));
}
bool alignBurst(Size s,Bayer phase,std::span<const Frame> frames,Alignment& out,size_t preferred,Geometry geometry,
                const std::atomic<bool>* cancel,unsigned threads) {
    if(s.w<48 || s.h<48 || int64_t(s.w)*s.h>16000000 || unsigned(phase)>7 ||
       frames.size()<minFrames || frames.size()>maxFrames || preferred>=frames.size()) return false;
    Alignment result;
    for(const Frame& f:frames) {
        if(f.raw.size()!=size_t(s.w)*s.h || !(f.quality>=0 && f.quality<=1)) return false;
        bool valid=std::all_of(f.raw.begin(),f.raw.end(),[](float x){return std::isfinite(x);});
        result.frames.push_back({f.raw,0,0,valid?f.quality:0});
        result.frames.back().noise=f.noise;
    }
    auto& a=result.frames;
    result.anchor=a[preferred].quality>0?preferred:0;
    while(result.anchor<a.size() && !a[result.anchor].quality) ++result.anchor;
    if(result.anchor==a.size()) return false;
    auto ref=makePyramid(s,phase,a[result.anchor]);
    const int radius=searchRadius(s,geometry,1<<ref.size(),{ref.back().w,ref.back().h});
    // Each worker owns one frame at a time and only reads the reference pyramid.
    auto stopped=[&]{ return cancel && cancel->load(std::memory_order_relaxed); };
    std::atomic<size_t> next{0};
    std::exception_ptr failure;
    std::mutex failureLock;
    auto work=[&]{
        try {
            for(size_t i;!stopped() && (i=next.fetch_add(1))<a.size();)
                if(i!=result.anchor && a[i].quality && !estimate(ref,makePyramid(s,phase,a[i]),a[i],radius))
                    a[i].quality=0;
        } catch(...) {
            std::lock_guard guard(failureLock);
            if(!failure) failure=std::current_exception();
            next=a.size();
        }
    };
    if(!threads) threads=std::clamp(std::thread::hardware_concurrency(),1u,6u);
    std::vector<std::thread> workers;
    workers.reserve(std::min<size_t>(threads,a.size())-1);
    // A thread which cannot start only costs speed: the caller takes its share.
    try {
        while(workers.size()<workers.capacity()) workers.emplace_back(work);
    } catch(...) {}
    work();
    for(auto& t:workers) t.join();
    if(failure) std::rethrow_exception(failure);
    if(stopped()) return false;
    // Relative sharpness from the finest green differences the mosaic has: motion blur of a few photosites shows
    // there first. A global score cannot identify an entirely blurred burst.
    std::vector<double> scores(a.size());
    std::vector<double> doubt(a.size());
    double best=0,noisy=0;
    for(size_t i=0;i<a.size();++i) if(a[i].quality>0) {
        const Frame& f=a[i];
        const int step=2*std::max(1,std::max(s.w,s.h)/1024);
        const int fine=cfaShift(phase)?1:2; // the next green photosite
        const int pitch=2<<cfaShift(phase), parity=(cfaOrder(phase)==0 || cfaOrder(phase)==3)*pitch/2;
        const int stride=(step+pitch-1)/pitch*pitch;
        float shot=0,read=0;
        for(int k=0;k<4;++k) { shot+=.25f*f.noise.shot[k]; read+=.25f*f.noise.read[k]; }
        double noise=0;
        size_t count=0;
        for(int y=pitch;y<s.h-pitch;y+=stride) for(int x=pitch+parity;x<s.w-pitch;x+=stride) {
            auto m=f.raw.data()+size_t(y)*s.w+x;
            double gx=m[fine]-m[0], gy=m[fine*s.w]-m[0];
            scores[i]+=std::min(.25,gx*gx+gy*gy);
            // Two differences of two samples each: noise alone would make every frame look equally sharp.
            if(f.noise.iso) noise+=4*(shot*std::max(0.f,*m)+read);
            ++count;
        }
        scores[i]=std::max(0.,scores[i]-noise);
        doubt[i]=count?4*noise/std::sqrt(double(count)):0; // over three standard deviations of the noise's own sum
        noisy=std::max(noisy,noise);
        best=std::max(best,scores[i]);
    }
    for(size_t i=0;i<a.size();++i)
        // A scene with next to nothing above the noise says nothing about blur.
        if(best>.05*noisy) a[i].sharpness=std::clamp(float((scores[i]+doubt[i])/best)*1.15f,.05f,1.f);
    out=std::move(result);
    return true;
}
size_t dropSoft(Alignment& a,float below,size_t keep) {
    std::vector<size_t> soft;
    size_t left=0;
    for(size_t i=0;i<a.frames.size();++i) if(a.frames[i].quality>0) {
        ++left;
        if(i!=a.anchor && a.frames[i].sharpness<below) soft.push_back(i);
    }
    std::stable_sort(soft.begin(),soft.end(),[&](size_t i,size_t j){return a.frames[i].sharpness<a.frames[j].sharpness;});
    size_t dropped=0;
    for(size_t i:soft) if(left>keep) { a.frames[i].quality=0; --left; ++dropped; }
    return dropped;
}
}
