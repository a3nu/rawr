#include "Reference.h"
#include "Pair.h"
#include <algorithm>
#include <cmath>
#include <cstring>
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
constexpr int pitch = Mesh::pitch; // sensor pixels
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
// What `b` shows at whole steps from x, y: w by h values, all the same part of a pixel off the grid. Inside b only.
void patchOf(const Plane& b,float x,float y,int w,int h,float* to) {
    const int i=int(x),j=int(y);
    const float u=x-i,v=y-j,k[4]={(1-u)*(1-v),u*(1-v),(1-u)*v,u*v};
    for(int n=0;n<h;++n,to+=w){
        const float* p=&b.data[size_t(j+n)*b.w+i];
        const float* q=p+b.w;
        for(int m=0;m<w;++m)to[m]=k[0]*p[m]+k[1]*p[m+1]+k[2]*q[m]+k[3]*q[m+1];
    }
}
// refine() for a window that lies inside both pictures: every place is interpolated once, eight at a time.
bool refineInside(const Plane& a,const Plane& b,Offset& d,int cx,int cy,int radius,bool& left) {
    typedef float V8 __attribute__((vector_size(32)));
    constexpr int most=16;
    const int side=2*radius,wide=side+2;
    float patch[(2*most+2)*(2*most+2)+8]{}; // the last reads of a row reach beyond it
    left=false;
    for(int iter=0;iter<9;++iter){
        const float u0=cx-radius-1+d.x,v0=cy-radius-1+d.y;
        if(!(u0>=0 && v0>=0 && u0+wide<b.w-1 && v0+wide<b.h-1)){left=true;return false;}
        patchOf(b,u0,v0,wide,wide,patch);
        double sum[6]{};
        for(int y=0;y<side;++y){
            const float* p=&a.data[size_t(cy-radius+y)*a.w+cx-radius];
            const float* q=patch+size_t(y+1)*wide+1;
            V8 xx{},xy{},yy{},xt{},yt{},weight{};
            for(int x=0;x<side;x+=8){
                V8 v[10];
                const float* from[]={p,q,p+1,p-1,q+1,q-1,p+a.w,p-a.w,q+wide,q-wide};
                for(int i=0;i<10;++i)std::memcpy(&v[i],from[i]+x,sizeof(V8));
                const V8 t=v[0]-v[1],gx=.25f*(v[2]-v[3]+v[4]-v[5]),gy=.25f*(v[6]-v[7]+v[8]-v[9]);
                V8 w=1/(1+t*t/.0004f);
                for(int i=side-x;i<8;++i)w[i]=0;
                xx+=w*gx*gx; xy+=w*gx*gy; yy+=w*gy*gy; xt+=w*gx*t; yt+=w*gy*t; weight+=w;
            }
            int k=0;
            for(const V8* v:{&xx,&xy,&yy,&xt,&yt,&weight}){for(int i=0;i<8;++i)sum[k]+=(*v)[i];++k;}
        }
        const auto [xx,xy,yy,xt,yt,weight]=sum;
        const int n=side*side;
        const double det=xx*yy-xy*xy;
        if(n<60 || weight<.45*n || !(det>1e-7*n*(xx+yy)))return false;
        const float dx=float((yy*xt-xy*yt)/det),dy=float((xx*yt-xy*xt)/det);
        if(!std::isfinite(dx) || !std::isfinite(dy))return false;
        d.x+=std::clamp(dx,-.75f,.75f);
        d.y+=std::clamp(dy,-.75f,.75f);
        if(dx*dx+dy*dy<1e-5f)break;
    }
    return true;
}
bool refine(const Plane& a,const Plane& b,Offset& d,int cx,int cy,int radius) {
    // Eight values are read at a time: the last reach a little beyond the window.
    if(radius<=16 && cx-radius>=1 && cy-radius>=1 && cx+radius+8<a.w && cy+radius+1<a.h){
        const Offset was=d;
        bool left;
        if(refineInside(a,b,d,cx,cy,radius,left))return true;
        if(!left)return false;
        d=was;
    }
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
    // The lens and the shutter bend the view smoothly: measured at every other node.
    constexpr int wide=2*pitch;
    const int columns=(2*a[0].w+wide-1)/wide,rows=(2*a[0].h+wide-1)/wide;
    std::vector<Offset> nodes(size_t(columns)*rows);
    for(int j=0;j<rows;++j) for(int i=0;i<columns;++i) {
        Offset q=d;
        if(!refine(a[0],b[0],q,i*(wide/2)+wide/4,j*(wide/2)+wide/4,13)) continue;
        Offset r{2*(q.x-d.x),2*(q.y-d.y)};
        // Avoid following independently moving foreground into the background warp.
        if(r.x*r.x+r.y*r.y<=1.5f*1.5f) nodes[size_t(j)*columns+i]=r;
    }
    for(int j=0;j<m.rows;++j) for(int i=0;i<m.columns;++i) {
        const float x=std::clamp(.5f*i-.25f,0.f,float(columns-1)),y=std::clamp(.5f*j-.25f,0.f,float(rows-1));
        const int x0=int(x),y0=int(y),x1=std::min(x0+1,columns-1),y1=std::min(y0+1,rows-1);
        const float u=x-x0,v=y-y0;
        const auto mix=[&](float Offset::* c) {
            return std::lerp(std::lerp(nodes[size_t(y0)*columns+x0].*c,nodes[size_t(y0)*columns+x1].*c,u),
                             std::lerp(nodes[size_t(y1)*columns+x0].*c,nodes[size_t(y1)*columns+x1].*c,u),v);
        };
        m.residual[size_t(j)*m.columns+i]={mix(&Offset::x),mix(&Offset::y)};
    }
    return true;
}
// Leaves, people and water move on their own. Where the frame does not show what the anchor shows, look for it nearby
// and bend the mesh there. What is found only proposes: compare() judges the result like everything else.
bool track(const Pyramid& a,const Pyramid& b,Frame& f) {
    constexpr int reach=3;      // steps of the coarse search, four photosites each
    constexpr int window=8;     // half the side of what is matched, in guide pixels
    constexpr float limit=Mesh::reach;
    if(a.size()<2)return false;
    Mesh& m=f.mesh;
    const Steady& steady=f.steady;
    const Plane &p=a[1],&q=b[1];
    const std::vector<Offset> before=m.residual;
    bool any=false;
    for(int j=0;j<m.rows;++j)for(int i=0;i<m.columns;++i){
        int sum=0,count=0;
        const int per=pitch/Steady::cell;
        for(int y=j*per-1;y<=j*per+per;++y)for(int x=i*per-1;x<=i*per+per;++x)
            if(x>=0 && y>=0 && x<steady.columns && y<steady.rows){sum+=steady.same[size_t(y)*steady.columns+x];++count;}
        if(!count || sum>200*count)continue;
        const Offset was=before[size_t(j)*m.columns+i];
        const float sx=.25f*(f.dx+was.x),sy=.25f*(f.dy+was.y);
        const int cx=(i*pitch+pitch/2)/4,cy=(j*pitch+pitch/2)/4,side=window/2;
        if(cx-side<0 || cy-side<0 || cx+side>=p.w || cy+side>=p.h)continue;
        float best=1e9; Offset to{};
        // Interpolated once where the whole search stays inside.
        constexpr int span=window+2*reach+1;
        float seen[span*span];
        const float u0=cx-side+sx-reach,v0=cy-side+sy-reach;
        const bool inside=u0>=0 && v0>=0 && u0+span<q.w-1 && v0+span<q.h-1;
        if(inside)patchOf(q,u0,v0,span,span,seen);
        for(int v=-reach;v<=reach;++v)for(int u=-reach;u<=reach;++u){
            // Things leave and enter at the picture's edge: what this frame does not show is no candidate.
            if(!(cx-side+sx+u>=0 && cy-side+sy+v>=0 && cx+side+sx+u<=q.w-1 && cy+side+sy+v<=q.h-1))continue;
            float cost=0;
            if(inside)for(int y=0;y<=window;y+=2)for(int x=0;x<=window;x+=2)
                cost+=std::abs(p(cx-side+x,cy-side+y)-seen[(y+v+reach)*span+x+u+reach]);
            else for(int y=cy-side;y<=cy+side;y+=2)for(int x=cx-side;x<=cx+side;x+=2)
                cost+=std::abs(p(x,y)-q.sample(x+sx+u,y+sy+v));
            if(cost<best){best=cost;to={float(u),float(v)};}
        }
        if(!(best<1e9f))continue;
        Offset fine{2*(sx+to.x),2*(sy+to.y)};
        const Offset from=fine;
        if(!refine(a[0],b[0],fine,2*cx,2*cy,window))continue;
        if(std::hypot(fine.x-from.x,fine.y-from.y)>2.5f)continue;
        const Offset r{2*fine.x-f.dx,2*fine.y-f.dy};
        if(std::abs(r.x)>limit || std::abs(r.y)>limit)continue;
        m.residual[size_t(j)*m.columns+i]=r; any=true;
    }
    return any;
}
// The difference between the two guides against what a small displacement and the noise explain: independent of contrast,
// so that a dark leaf moving in the shade counts as much as one in the sun.
Steady compare(const Plane& a,const Plane& b,const Frame& f,bool quad) {
    constexpr float still=.35f*.5f;     // displacement taken for the alignment's own error, in guide pixels
    constexpr float doubt=2.5f,other=5; // ratio of the squares where the weight starts to fall, and where it ends
    constexpr float floor=1e-6f;
    Steady out;
    out.columns=a.w/2; out.rows=a.h/2;
    const int w=out.columns,h=out.rows;
    float shot=0,read=0;
    for(int k=0;k<4;++k){shot+=.25f*f.noise.shot[k];read+=.25f*f.noise.read[k];}
    // What the guide's average and low pass leave of the variance of one sample, for two frames.
    const float left=2*(70.f/256)*(70.f/256)*(quad?.25f:.5f);
    std::vector<float> wrong(size_t(w)*h),allowed(wrong.size());
    for(int y=0;y<2*h;++y){
        const int up=std::max(y-1,0),down=std::min(y+1,a.h-1);
        for(int cx=0;cx<w;++cx){
            const auto r=f.mesh.at(4*cx+1.5f,2*y+.5f);
            const float dx=.5f*(f.dx+r.x),dy=.5f*(f.dy+r.y);
            float d=0,e=0;
            for(int x=2*cx;x<2*cx+2;++x){
                const float u=x+dx,v=y+dy,here=a(x,y);
                if(!(u>=0 && v>=0 && u<=b.w-1 && v<=b.h-1))continue; // no opinion
                const float t=here-b.sample(u,v);
                const float gx=.5f*(a(std::min(x+1,a.w-1),y)-a(std::max(x-1,0),y)),gy=.5f*(a(x,down)-a(x,up));
                d+=t*t; e+=still*still*(gx*gx+gy*gy)+left*(shot*std::max(0.f,here)+read)+floor;
            }
            wrong[size_t(y/2)*w+cx]+=d; allowed[size_t(y/2)*w+cx]+=e;
        }
    }
    out.same.resize(wrong.size());
    for(int y=0;y<h;++y)for(int x=0;x<w;++x){
        float d=0,e=0;
        for(int j=std::max(y-1,0);j<=std::min(y+1,h-1);++j)for(int i=std::max(x-1,0);i<=std::min(x+1,w-1);++i){
            d+=wrong[size_t(j)*w+i]; e+=allowed[size_t(j)*w+i];
        }
        out.same[size_t(y)*w+x]=uint8_t(255*std::clamp((other-d/std::max(e,1e-12f))/(other-doubt),0.f,1.f)+.5f);
    }
    return out;
}
}
namespace {
// The guide's brightness per cell, where the anchor has it.
std::vector<float> viewOf(const Plane& g,const Frame& f) {
    const int w=g.w/2,h=g.h/2;
    std::vector<float> out(size_t(w)*h,std::numeric_limits<float>::quiet_NaN());
    for(int y=0;y<h;++y)for(int x=0;x<w;++x){
        const auto r=f.mesh.at(4*x+1.5f,4*y+1.5f);
        const float u=2*x+.5f+.5f*(f.dx+r.x),v=2*y+.5f+.5f*(f.dy+r.y);
        if(u<.5f || v<.5f || u>g.w-1.5f || v>g.h-1.5f)continue;
        // The mean of the cell's four guide pixels.
        out[size_t(y)*w+x]=.25f*(g.sample(u-.5f,v-.5f)+g.sample(u+.5f,v-.5f)+g.sample(u-.5f,v+.5f)+g.sample(u+.5f,v+.5f));
    }
    return out;
}
}
namespace {
// The two halves of every block as images of their own, compared place by place.
Halves halvesOf(Size s,const Frame& f,unsigned threads) {
    constexpr int window=12; // half the side, in blocks
    constexpr int pitch=2*Halves::pitch; // measured at every other node
    constexpr float least=.25f; // what sharp detail alone can pretend
    const int w=s.w/2,h=s.h/2;
    const auto half=[&](int side,bool across){
        Plane raw(w,h),tmp(w,h),out(w,h);
        for(int y=0;y<h;++y)for(int x=0;x<w;++x){
            const float* p=f.raw.data()+size_t(2*y)*s.w+2*x;
            raw.data[size_t(y)*w+x]=across?.5f*(p[side]+p[s.w+side]):.5f*(p[side*s.w]+p[side*s.w+1]);
        }
        // As in the guide: the colours of neighbouring blocks cancel.
        constexpr int k[]={1,4,6,4,1};
        for(int y=0;y<h;++y)for(int x=0;x<w;++x){
            float t=0; for(int i=-2;i<=2;++i)t+=k[i+2]*raw(std::clamp(x+i,0,w-1),y);
            tmp.data[size_t(y)*w+x]=t/16;
        }
        for(int y=0;y<h;++y)for(int x=0;x<w;++x){
            float t=0; for(int i=-2;i<=2;++i)t+=k[i+2]*tmp(x,std::clamp(y+i,0,h-1));
            out.data[size_t(y)*w+x]=t/16;
        }
        return out;
    };
    Halves out;
    out.columns=(s.w+Halves::pitch-1)/Halves::pitch; out.rows=(s.h+Halves::pitch-1)/Halves::pitch;
    const Plane left=half(0,true),right=half(1,true),top=half(0,false),bottom=half(1,false);
    // The blur is as wide as it is high, so one shift fits both directions: a straight edge tells it too.
    const auto solve=[&](int cx,int cy,float& apart){
        // As far inside as the largest shift and its gradient reach.
        constexpr int edge=int(Halves::reach)+3;
        const int x0=std::max(edge,cx-window),x1=std::min(w-1-edge,cx+window),y0=std::max(edge,cy-window),y1=std::min(h-1-edge,cy+window);
        // Half a block apart as they lie.
        float d=-.5f;
        for(int turn=0;turn<9;++turn){
            double gg=0,gt=0,weight=0; int n=0;
            const auto add=[&](float t,float g){
                const double k=1/(1+double(t)*t/.0004);
                gg+=k*g*g; gt+=k*g*t; weight+=k; ++n;
            };
            for(int y=y0;y<=y1;++y)for(int x=x0+((y-y0)&1);x<=x1;x+=2){
                add(left(x,y)-right.sample(x+d,y),.25f*(left(x+1,y)-left(x-1,y)+right.sample(x+d+1,y)-right.sample(x+d-1,y)));
                add(top(x,y)-bottom.sample(x,y+d),.25f*(top(x,y+1)-top(x,y-1)+bottom.sample(x,y+d+1)-bottom.sample(x,y+d-1)));
            }
            if(n<60 || weight<.45*n || !(gg>2e-7*n))return false;
            const float step=std::clamp(float(gt/gg),-.75f,.75f);
            d+=step;
            if(std::abs(d+.5f)>Halves::reach+1)return false;
            if(step*step<1e-6f)break;
        }
        apart=std::clamp(-d-.5f,-Halves::reach,Halves::reach);
        return true;
    };
    const int columns=(s.w+pitch-1)/pitch,rows=(s.h+pitch-1)/pitch;
    std::vector<float> found(size_t(columns)*rows,std::numeric_limits<float>::quiet_NaN()),kept(found.size());
    const auto work=[&](int from,int to){
        for(int j=from;j<to;++j)for(int i=0;i<columns;++i)
            if(float v;solve(i*(pitch/2)+pitch/4,j*(pitch/2)+pitch/4,v))found[size_t(j)*columns+i]=v;
    };
    threads=std::clamp(threads?threads:std::thread::hardware_concurrency(),1u,4u);
    std::vector<std::thread> pool;
    for(unsigned t=1;t<threads;++t)pool.emplace_back(work,int(rows*t/threads),int(rows*(t+1)/threads));
    work(0,int(rows/threads));
    for(auto& t:pool)t.join();
    // The middle of each three by three: one odd window says nothing.
    bool shifted=false;
    for(int j=0;j<rows;++j)for(int i=0;i<columns;++i){
        float v[9]; int n=0;
        for(int y=std::max(j-1,0);y<=std::min(j+1,rows-1);++y)for(int x=std::max(i-1,0);x<=std::min(i+1,columns-1);++x)
            if(const float k=found[size_t(y)*columns+x];!std::isnan(k))v[n++]=k;
        if(n<4)continue;
        for(int k=1;k<n;++k)for(int m=k;m>0 && v[m]<v[m-1];--m)std::swap(v[m],v[m-1]);
        // A shift changes slowly from place to place; what detail pretends does not.
        if(v[n-1-n/4]-v[n/4]>.5f*std::abs(v[n/2]))continue;
        // Fades in, so that sharp places keep their grid.
        kept[size_t(j)*columns+i]=std::clamp((std::abs(v[n/2])-least)/least,0.f,1.f)*v[n/2];
        shifted|=kept[size_t(j)*columns+i]!=0;
    }
    out.shift.resize(size_t(out.columns)*out.rows);
    for(int j=0;j<out.rows;++j)for(int i=0;i<out.columns;++i){
        const float x=std::clamp(.5f*i-.25f,0.f,columns-1.f),y=std::clamp(.5f*j-.25f,0.f,rows-1.f);
        const int l=int(x),t=int(y),next=std::min(l+1,columns-1),low=std::min(t+1,rows-1);
        const float a=x-l,b=y-t;
        const float v=std::lerp(std::lerp(kept[size_t(t)*columns+l],kept[size_t(t)*columns+next],a),
                                std::lerp(kept[size_t(low)*columns+l],kept[size_t(low)*columns+next],a),b);
        out.shift[size_t(j)*out.columns+i]={v,v};
    }
    if(!shifted)out={};
    return out;
}
}
Offset Halves::at(float x,float y) const {
    if(shift.empty())return {};
    x=std::clamp((x+.5f)/pitch-.5f,0.f,float(columns-1));
    y=std::clamp((y+.5f)/pitch-.5f,0.f,float(rows-1));
    const int i=int(x),j=int(y),r=std::min(i+1,columns-1),d=std::min(j+1,rows-1);
    const float a=x-i,b=y-j;
    const Offset &p=shift[size_t(j)*columns+i],&q=shift[size_t(j)*columns+r],&u=shift[size_t(d)*columns+i],&v=shift[size_t(d)*columns+r];
    return {std::lerp(std::lerp(p.x,q.x,a),std::lerp(u.x,v.x,a),b),std::lerp(std::lerp(p.y,q.y,a),std::lerp(u.y,v.y,a),b)};
}
void reveal(Size s,Alignment& a) {
    constexpr float still=.35f/Steady::cell; // displacement taken for the alignment's own error, in cells
    constexpr float doubt=2.5f,other=5,floor=4e-6f;
    const int w=s.w/Steady::cell,h=s.h/Steady::cell;
    const size_t n=size_t(w)*h;
    std::vector<Frame*> frames;
    for(auto& f:a.frames)if(f.quality>0 && f.view.size()==n)frames.push_back(&f);
    if(frames.size()<3){for(auto& f:a.frames)f.view.clear();a.blend=Blend::Freeze;return;}
    std::vector<float> usual(n);
    std::vector<float> wrong(n),ratio(n),best(n,std::numeric_limits<float>::infinity());
    std::vector<uint8_t> nearest(n,255);
    std::array<float,maxFrames> v;
    for(size_t i=0;i<n;++i){
        size_t count=0;
        for(const Frame* f:frames)if(std::isfinite(f->view[i]))v[count++]=f->view[i];
        if(!count){usual[i]=0;continue;}
        std::nth_element(v.begin(),v.begin()+count/2,v.begin()+count);
        usual[i]=v[count/2];
    }
    float shot=0,read=0;
    for(int k=0;k<4;++k){shot+=.25f*frames[0]->noise.shot[k];read+=.25f*frames[0]->noise.read[k];}
    std::vector<float> allowed(n);
    for(int y=0;y<h;++y)for(int x=0;x<w;++x){
        const size_t i=size_t(y)*w+x;
        const float gx=.5f*(usual[size_t(y)*w+std::min(x+1,w-1)]-usual[size_t(y)*w+std::max(x-1,0)]);
        const float gy=.5f*(usual[size_t(std::min(y+1,h-1))*w+x]-usual[size_t(std::max(y-1,0))*w+x]);
        // A cell averages some ten samples.
        allowed[i]=still*still*(gx*gx+gy*gy)+.1f*(shot*std::max(0.f,usual[i])+read)+floor;
    }
    const auto around=[&](const std::vector<float>& p,int x,int y){
        float sum=0;
        for(int j=std::max(y-1,0);j<=std::min(y+1,h-1);++j)for(int i=std::max(x-1,0);i<=std::min(x+1,w-1);++i)
            sum+=p[size_t(j)*w+i];
        return sum;
    };
    for(size_t k=0;k<frames.size();++k){
        Frame& f=*frames[k];
        for(size_t i=0;i<n;++i){const float d=f.view[i]-usual[i];wrong[i]=std::isfinite(d)?d*d:1.f;}
        f.steady.columns=w; f.steady.rows=h; f.steady.same.resize(n);
        for(int y=0;y<h;++y)for(int x=0;x<w;++x){
            const size_t i=size_t(y)*w+x;
            const float q=around(wrong,x,y)/around(allowed,x,y);
            f.steady.same[i]=uint8_t(255*std::clamp((other-q)/(other-doubt),0.f,1.f)+.5f);
            if(std::isfinite(f.view[i]) && q<best[i]){best[i]=q;nearest[i]=uint8_t(k);}
        }
    }
    // No frame shows exactly the usual: the one nearest to it has to do.
    for(size_t i=0;i<n;++i)if(nearest[i]<frames.size())frames[nearest[i]]->steady.same[i]=255;
    for(auto& f:a.frames)f.view=std::vector<float>();
}
float Steady::at(float x,float y) const {
    if(same.empty())return 1;
    x=std::clamp((x+.5f)/cell-.5f,0.f,float(columns-1));
    y=std::clamp((y+.5f)/cell-.5f,0.f,float(rows-1));
    const int i=std::min(int(x),std::max(columns-2,0)),j=std::min(int(y),std::max(rows-2,0));
    const float a=x-i,b=y-j;
    const auto* p=same.data()+size_t(j)*columns+i;
    const auto* q=p+(rows>1?columns:0);
    const int r=columns>1;
    return ((p[0]*(1-a)+p[r]*a)*(1-b)+(q[0]*(1-a)+q[r]*a)*b)/255;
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
                const std::atomic<bool>* cancel,unsigned threads,Blend blend) {
    if(s.w<48 || s.h<48 || int64_t(s.w)*s.h>16000000 || unsigned(phase)>7 ||
       frames.size()<minFrames || frames.size()>maxFrames || preferred>=frames.size()) return false;
    Alignment result;
    result.blend=blend;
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
    if(cfaShift(phase)) result.halves=halvesOf(s,a[result.anchor],threads);
    const int radius=searchRadius(s,geometry,1<<ref.size(),{ref.back().w,ref.back().h});
    if(blend!=Blend::Freeze) a[result.anchor].view=viewOf(ref[0],a[result.anchor]);
    // Each worker owns one frame at a time and only reads the reference pyramid.
    auto stopped=[&]{ return cancel && cancel->load(std::memory_order_relaxed); };
    std::atomic<size_t> next{0};
    std::exception_ptr failure;
    std::mutex failureLock;
    auto work=[&]{
        try {
            for(size_t i;!stopped() && (i=next.fetch_add(1))<a.size();)
                if(i!=result.anchor && a[i].quality) {
                    const auto guide=makePyramid(s,phase,a[i]);
                    if(!estimate(ref,guide,a[i],radius)) a[i].quality=0;
                    else if(blend!=Blend::Freeze) a[i].view=viewOf(guide[0],a[i]);
                    else if(a[i].noise.iso) {
                        a[i].steady=compare(ref[0],guide[0],a[i],cfaShift(phase)>0);
                        if(track(ref,guide,a[i])) a[i].steady=compare(ref[0],guide[0],a[i],cfaShift(phase)>0);
                    }
                }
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
