#include "Fringe.h"
#include <algorithm>
#include <cmath>
#include <thread>
namespace rawr::mfsr {
namespace {
constexpr int half=24,margin=12,around=4,side=2*(half+margin); // a window, and what its smoothing and shifts need beyond it
constexpr int acrossMost=32,downMost=24;             // windows looked at, at most
constexpr size_t framesMost=8;
constexpr float alikeLeast=.75f;
constexpr float least=.15f;                          // photosites; less than this is not worth a correction
constexpr int fewest=6;                              // windows that must agree
// What one window says about one colour: the shift, and how surely in each direction.
struct Saying { double x{},y{},dx{},dy{},xx{},xy{},yy{}; bool good=false; int part=0; };
struct Work {
    std::vector<float> sum[3],mass[3],square[3],plane,more[8],tmp;
    std::vector<uint8_t> blown;
};
void smooth(std::vector<float>& v,std::vector<float>& tmp,const float* k,int reach) {
    tmp.resize(v.size());
    for(int y=0;y<side;++y)for(int x=0;x<side;++x){
        float t=0;
        for(int i=-reach;i<=reach;++i)t+=k[i+reach]*v[size_t(y)*side+std::clamp(x+i,0,side-1)];
        tmp[size_t(y)*side+x]=t;
    }
    for(int y=0;y<side;++y)for(int x=0;x<side;++x){
        float t=0;
        for(int i=-reach;i<=reach;++i)t+=k[i+reach]*tmp[size_t(std::clamp(y+i,0,side-1))*side+x];
        v[size_t(y)*side+x]=t;
    }
}
void box(const std::vector<float>& in,std::vector<float>& out,std::vector<float>& tmp) {
    tmp.assign(in.size(),0); out.assign(in.size(),0);
    for(int y=0;y<side;++y)for(int i=-around;i<=around;++i){
        const float* p=in.data()+size_t(y)*side+i; float* q=tmp.data()+size_t(y)*side;
        for(int x=around;x<side-around;++x)q[x]+=p[x];
    }
    for(int y=around;y<side-around;++y)for(int i=-around;i<=around;++i){
        const float* p=tmp.data()+size_t(y+i)*side; float* q=out.data()+size_t(y)*side;
        for(int x=around;x<side-around;++x)q[x]+=p[x];
    }
    constexpr float one=1.f/((2*around+1)*(2*around+1));
    for(float& v:out)v*=one;
}
// red(p) = a green(p+d) + b by least squares, with a and b of each place's own: one window holds edges of many colours.
// Red is taken only where it was sampled: filters of one colour lie too far apart to fill in what is between them.
Saying compare(Work& t,int colour,float shot,float read) {
    const auto& g=t.plane; const auto &sum=t.sum[colour],&mass=t.mass[colour],&square=t.square[colour];
    constexpr size_t n=size_t(side)*side;
    auto &warped=t.more[0],&product=t.more[1],&mg=t.more[2],&mo=t.more[3],&gg=t.more[4],&go=t.more[5],&oo=t.more[6],&m=t.more[7];
    warped.resize(n); product.resize(n);
    box(mass,m,t.tmp); box(sum,mo,t.tmp); box(square,oo,t.tmp);
    for(size_t i=0;i<n;++i)if(m[i]>0){mo[i]/=m[i];oo[i]=oo[i]/m[i]-mo[i]*mo[i];}
    Saying out;
    float dx=0,dy=0;
    for(int turn=0;turn<7;++turn){
        for(int y=0;y<side;++y)for(int x=0;x<side;++x){
            const float u=std::clamp(x+dx,0.f,side-1.001f),v=std::clamp(y+dy,0.f,side-1.001f);
            const int i=int(u),j=int(v); const float a=u-i,b=v-j; const float* p=g.data()+size_t(j)*side+i;
            warped[size_t(y)*side+x]=(p[0]*(1-a)+p[1]*a)*(1-b)+(p[side]*(1-a)+p[side+1]*a)*b;
        }
        for(size_t i=0;i<n;++i)product[i]=mass[i]*warped[i];
        box(product,mg,t.tmp);
        for(size_t i=0;i<n;++i)product[i]*=warped[i];
        box(product,gg,t.tmp);
        for(size_t i=0;i<n;++i)product[i]=warped[i]*sum[i];
        box(product,go,t.tmp);
        double A=0,B=0,C=0,P=0,Q=0,used=0,all=0;
        for(int y=margin;y<side-margin;++y)for(int x=margin;x<side-margin;++x){
            const size_t i=size_t(y)*side+x;
            if(t.blown[i] || !(mass[i]>0) || !(m[i]>0))continue;
            all+=1;
            const float light=mg[i]/m[i],vg=gg[i]/m[i]-light*light,cov=go[i]/m[i]-light*mo[i];
            const float noise=shot*std::max(0.f,mo[i])+read,vo=oo[i]-noise;
            if(!(vg>2e-5f && vo>2e-5f && vo>noise))continue;
            // Where the colours do not go together there is nothing to compare; an edge in one of them alone says nothing.
            const float alike=cov*cov/(vg*vo);
            if(alike<alikeLeast)continue;
            const float w=(std::min(alike,1.f)-alikeLeast)/(vo+noise+1e-4f),a=cov/vg;
            const float X=.5f*a*(warped[i+1]-warped[i-1]),Y=.5f*a*(warped[i+side]-warped[i-side]);
            const float e=sum[i]-mass[i]*(mo[i]+a*(warped[i]-light));
            A+=w*mass[i]*X*X; B+=w*mass[i]*X*Y; C+=w*mass[i]*Y*Y; P+=w*X*e; Q+=w*Y*e; used+=1;
        }
        if(used<100 || used<.03*all || !(A+C>0))return out;
        const double ridge=2e-3*(A+C),det=(A+ridge)*(C+ridge)-B*B;
        const double sx=((C+ridge)*P-B*Q)/det,sy=((A+ridge)*Q-B*P)/det;
        dx+=float(std::clamp(sx,-.6,.6)); dy+=float(std::clamp(sy,-.6,.6));
        if(std::abs(dx)>Fringe::reach || std::abs(dy)>Fringe::reach)return out;
        if(turn>=2 && sx*sx+sy*sy<4e-4)return {0,0,dx,dy,A,B,C,true};
    }
    return out;
}
// A shift for the whole picture and a magnification about its centre, robustly. `part`: every other window, or all (2).
bool fit(const std::vector<Saying>& all,int part,double out[3]) {
    out[0]=out[1]=out[2]=0;
    const auto used=[&](size_t i){return all[i].good && (part==2 || all[i].part==part);};
    int good=0;
    for(size_t i=0;i<all.size();++i)good+=used(i);
    if(good<fewest)return false;
    for(int turn=0;turn<12;++turn){
        double M[3][4]{};
        // Without evidence: no shift, and least of all a magnification.
        M[0][0]=M[1][1]=5; M[2][2]=20;
        for(size_t i=0;i<all.size();++i)if(used(i)){
            const Saying& s=all[i];
            const double ex=s.dx-out[0]-out[2]*s.x,ey=s.dy-out[1]-out[2]*s.y;
            const double off=(s.xx*ex*ex+2*s.xy*ex*ey+s.yy*ey*ey)/(s.xx+s.yy);
            const double w=turn?1/((1+off/.01)*(1+off/.01)):1;
            const double a=w*s.xx,b=w*s.xy,c=w*s.yy,rx=a*s.dx+b*s.dy,ry=b*s.dx+c*s.dy;
            const double kx=a*s.x+b*s.y,ky=b*s.x+c*s.y;
            M[0][0]+=a; M[0][1]+=b; M[0][2]+=kx; M[0][3]+=rx;
            M[1][1]+=c; M[1][2]+=ky; M[1][3]+=ry;
            M[2][2]+=s.x*kx+s.y*ky; M[2][3]+=s.x*rx+s.y*ry;
        }
        M[1][0]=M[0][1]; M[2][0]=M[0][2]; M[2][1]=M[1][2];
        for(int i=0;i<3;++i){
            if(!(std::abs(M[i][i])>1e-9))return false;
            for(int j=0;j<3;++j)if(j!=i){const double f=M[j][i]/M[i][i];for(int k=i;k<4;++k)M[j][k]-=f*M[i][k];}
        }
        for(int i=0;i<3;++i)out[i]=M[i][3]/M[i][i];
    }
    // A good part of what was measured has to support it.
    int close=0;
    for(size_t i=0;i<all.size();++i)if(used(i)){
        const Saying& s=all[i];
        const double ex=s.dx-out[0]-out[2]*s.x,ey=s.dy-out[1]-out[2]*s.y;
        close+=(s.xx*ex*ex+2*s.xy*ex*ey+s.yy*ey*ey)/(s.xx+s.yy)<.04;
    }
    return 10*close>3*good;
}
// A lens does the same everywhere: two halves of the windows, each on its own, have to tell the same.
bool agree(const std::vector<Saying>& all,double out[3]) {
    double a[3],b[3];
    if(!fit(all,2,out) || !fit(all,0,a) || !fit(all,1,b))return false;
    const double apart=std::hypot(a[0]-b[0],a[1]-b[1]),size=std::hypot(out[0],out[1]);
    return apart<.05+.12*size && std::abs(a[2]-b[2])<.3;
}
}
Fringe findFringe(Size s,Bayer phase,const Alignment& aligned,const std::array<float,3>& clip,unsigned threads) {
    if(s.w<side+8 || s.h<side+8 || aligned.frames.empty())return {};
    std::vector<const Frame*> frames{&aligned.frames[aligned.anchor]};
    for(const auto& f:aligned.frames)if(&f!=frames[0] && f.quality>0 && frames.size()<framesMost)frames.push_back(&f);
    const int across=std::min(acrossMost,(s.w-side)/half+1),down=std::min(downMost,(s.h-side)/half+1);
    std::vector<Saying> say[2];
    for(auto& v:say)v.resize(size_t(across)*down);
    const bool quad=cfaShift(phase)>0;
    const float sigma=quad?1.5f:.9f;
    const int reach=quad?5:3;
    float kernel[11];
    for(int i=-reach;i<=reach;++i)kernel[i+reach]=std::exp(-.5f*i*i/(sigma*sigma));
    // Noise of red and of blue.
    std::array<float,2> shot{},read{};
    for(int k=0;k<4;++k)for(int c=0;c<2;++c)if(const int at=k^cfaOrder(phase);(at>>1)+(at&1)==2*c){shot[c]=frames[0]->noise.shot[k];read[c]=frames[0]->noise.read[k];}
    const auto window=[&](int i,int j,Work& t){
        const int left=across>1?int(int64_t(i)*(s.w-side)/(across-1)):0,top=down>1?int(int64_t(j)*(s.h-side)/(down-1)):0;
        for(int c=0;c<3;++c){t.sum[c].assign(size_t(side)*side,0);t.mass[c].assign(size_t(side)*side,0);t.square[c].assign(size_t(side)*side,0);}
        t.blown.assign(size_t(side)*side,0);
        for(const Frame* f:frames){
            const auto r=f->mesh.at(left+side/2.f,top+side/2.f);
            const int dx=int(std::lround(f->dx+r.x)),dy=int(std::lround(f->dy+r.y));
            if(f->steady.at(left+side/2.f,top+side/2.f)<.5f)continue;
            // Out of focus the photosites of a block look elsewhere.
            const auto apart=aligned.halves.at(left+side/2.f,top+side/2.f);
            const int ox=int(std::lround(apart.x)),oy=int(std::lround(apart.y));
            for(int y=std::max(0,-top-dy);y<std::min(side,s.h-top-dy);++y){
                const float* p=f->raw.data()+size_t(top+y+dy)*s.w+left+dx;
                for(int x=std::max(0,-left-dx);x<std::min(side,s.w-left-dx);++x){
                    const int c=cfaColour(phase,left+x+dx,top+y+dy);
                    const int u=x+((left+x+dx)&1?ox:-ox),v=y+((top+y+dy)&1?oy:-oy);
                    if(u<0 || v<0 || u>=side || v>=side)continue;
                    const size_t at=size_t(v)*side+u;
                    t.sum[c][at]+=p[x]; t.mass[c][at]+=1; t.square[c][at]+=p[x]*p[x];
                    if(p[x]>.9f*clip[c])t.blown[at]=1;
                }
            }
        }
        // What is blown in one colour shows another edge in it than in the others.
        constexpr int wide=5;
        auto& b=t.blown; std::vector<uint8_t> row(b.size());
        for(int y=0;y<side;++y)for(int x=0;x<side;++x)if(b[size_t(y)*side+x])
            for(int k=std::max(0,x-wide);k<=std::min(side-1,x+wide);++k)row[size_t(y)*side+k]=1;
        b.assign(b.size(),0);
        for(int y=0;y<side;++y)for(int x=0;x<side;++x)if(row[size_t(y)*side+x])
            for(int k=std::max(0,y-wide);k<=std::min(side-1,y+wide);++k)b[size_t(k)*side+x]=1;
        t.plane=t.sum[1]; auto& weight=t.more[0]; weight=t.mass[1];
        smooth(t.plane,t.tmp,kernel,reach); smooth(weight,t.tmp,kernel,reach);
        for(size_t k=0;k<t.plane.size();++k)t.plane[k]/=std::max(weight[k],1e-6f);
        for(int c:{0,2}){
            auto& o=say[c/2][size_t(j)*across+i];
            o=compare(t,c,shot[c/2],read[c/2]);
            // In picture heights, so that a magnification weighs as much as a shift.
            o.x=(left+side/2.-s.w/2.)/s.h; o.y=(top+side/2.-s.h/2.)/s.h; o.part=(i/2+j/2)&1;
        }
    };
    threads=std::clamp(threads?threads:std::thread::hardware_concurrency(),1u,4u);
    std::vector<std::thread> pool;
    const auto work=[&](unsigned k){
        Work t;
        for(int j=0;j<down;++j)for(int i=0;i<across;++i)if(unsigned(j*across+i)%threads==k)window(i,j,t);
    };
    for(unsigned k=1;k<threads;++k)pool.emplace_back(work,k);
    work(0);
    for(auto& t:pool)t.join();
    Fringe out;
    for(int c=0;c<2;++c){
        double v[3];
        if(!agree(say[c],v))continue;
        Fringe::One one{float(v[0]),float(v[1]),float(v[2]/s.h)};
        const float far=std::hypot(.5f*s.w,.5f*s.h)*std::abs(one.grow);
        if(std::hypot(one.x,one.y)+far<least)continue;
        (c?out.blue:out.red)=one;
        out.any=true;
    }
    out.x=.5f*s.w; out.y=.5f*s.h;
    return out;
}
}
