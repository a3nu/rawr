#include "Draw.h"
#include <algorithm>
#include <cmath>
#include <thread>
namespace rawr::mfsr {
namespace {
// The same numbers as in Draw.glsl.inc.
constexpr float anisotropy=.22f,flatSlope=.0016f; // how much narrower across detail than along it, and the slope where that starts
constexpr float cut=6,widest=.62f;                // samples of weight below exp(-cut) are left out; the largest Node::spread
constexpr float least=.004f,enough=.05f;           // a vote that counts, and the sum of votes below which the reference fills in
struct Sum { float w{},x{},y{},xx{},xy{},yy{},z{},xz{},yz{},lo=1e30f,hi=-1e30f; };
// The plane through the samples, at its middle. `ridge` keeps it flat where they lie on one side.
float middle(const Sum& s,float ridge) {
    const float mx=s.x/s.w,my=s.y/s.w;
    const float a=s.xx-s.x*mx+ridge*s.w,b=s.xy-s.x*my,c=s.yy-s.y*my+ridge*s.w;
    const float u=s.xz-mx*s.z,v=s.yz-my*s.z,det=a*c-b*b;
    return std::clamp((s.z-(s.x*(c*u-b*v)+s.y*(a*v-b*u))/det)/s.w,s.lo,s.hi);
}
}
bool drawable(Size s,Bayer phase,const Alignment& a) {
    const Tint& t=a.tint;
    if(s.w<48 || s.h<48 || unsigned(phase)>7 || a.frames.empty() || a.frames.size()>maxFrames || a.anchor>=a.frames.size() ||
       t.w!=s.w || t.h!=s.h || t.rb.size()!=size_t(s.w)*s.h*2 || t.columns!=s.w/Tint::pitch || t.rows!=s.h/Tint::pitch ||
       t.nodes.size()!=size_t(t.columns)*t.rows || t.votes.size()!=a.frames.size())return false;
    if((a.blend==Blend::Blur)==t.trail.empty())return false;
    if(!t.trail.empty() && t.trail.size()!=size_t(s.w/Tint::trailPitch)*(s.h/Tint::trailPitch))return false;
    const Halves& h=a.halves;
    if(!h.empty() && (h.columns!=(s.w+15)/16 || h.rows!=(s.h+15)/16 || h.shift.size()!=size_t(h.columns)*h.rows))return false;
    for(const auto& o:h.shift)if(!(std::abs(o.x)<=Halves::reach && std::abs(o.y)<=Halves::reach))return false;
    for(const auto* o:{&a.fringe.red,&a.fringe.blue})if(!(std::isfinite(o->x) && std::isfinite(o->y) && std::isfinite(o->grow)))return false;
    for(size_t i=0;i<a.frames.size();++i){
        const Frame& f=a.frames[i];
        if(!(f.quality>=0 && f.quality<=1))return false;
        if(f.quality==0 && i!=a.anchor)continue;
        const Mesh& m=f.mesh;
        const Steady& v=t.votes[i];
        if(f.raw.size()!=size_t(s.w)*s.h || !(std::abs(f.dx)<=s.w && std::abs(f.dy)<=s.h) ||
           !(f.sharpness>0 && f.sharpness<=1) || m.columns<0 || m.rows<0 || m.columns>(s.w+15)/16 || m.rows>(s.h+15)/16 ||
           (m.columns==0)!=(m.rows==0) || m.residual.size()!=size_t(m.columns)*m.rows ||
           v.columns!=s.w/Steady::cell || v.rows!=s.h/Steady::cell || v.same.size()!=size_t(v.columns)*v.rows)return false;
        for(const auto& o:m.residual)if(!(std::abs(o.x)<=Mesh::reach && std::abs(o.y)<=Mesh::reach))return false;
    }
    return true;
}
Band bandOf(Size s,const Alignment& aligned,Scale scale,int first,int last) {
    const Size out=outputSize(s,scale);
    float most=0;
    for(const auto& f:aligned.frames)if(f.quality>0)for(const auto& o:f.mesh.residual)most=std::max(most,std::abs(o.y));
    most+=std::sqrt(2*cut)*widest+(aligned.halves.empty()?0:float(Halves::reach))+(aligned.fringe.any?Fringe::reach:0);
    const int pad=int(std::ceil(most))+1;
    const float from=(first+.5f)*s.h/out.h-.5f,to=(last-.5f)*s.h/out.h-.5f;
    Band b{first,last,int(std::ceil(to-from))+2*pad+2,{}};
    for(const auto& f:aligned.frames)b.top.push_back(int(std::floor(from+f.dy))-pad);
    return b;
}
void fillBand(Size s,Bayer phase,const Alignment& aligned,const Band& band,_Float16* light,unsigned threads) {
    const Tint& tint=aligned.tint;
    if(!threads)threads=std::clamp(std::thread::hardware_concurrency(),1u,4u);
    const auto line=[&](const Frame& f,int y,_Float16* to){
        if(y<0 || y>=s.h){std::fill_n(to,s.w,_Float16(0));return;}
        constexpr int step=8; // what moves the samples changes slowly
        const float* p=f.raw.data()+size_t(y)*s.w;
        for(int left=0;left<s.w;left+=step){
            const float mx=left+.5f*step,my=float(y);
            const auto r=f.mesh.at(mx-f.dx,my-f.dy);
            const float ax=-f.dx-r.x,ay=-f.dy-r.y;
            const Offset half=aligned.halves.at(mx+ax,my+ay);
            for(int i=0;i<4;++i){
                const int c=cfaColour(phase,i,y&3);
                const Offset a=aligned.fringe.at(c,mx+ax,my+ay);
                const float ox=ax+a.x+(i&1?half.x:-half.x),v=y+ay+a.y+(y&1?half.y:-half.y);
                const int from=int(std::floor(left+i+ox)),top=int(std::floor(v));
                if(from<0 || from+step>=s.w || top<0 || top+1>=s.h || left+step>s.w){
                    for(int x=left+i;x<std::min(left+step,s.w);x+=4)to[x]=_Float16(p[x]-tint.at(x+ox,v)[c]);
                    continue;
                }
                // Inside, without looking at the edges again: the same as Tint::at.
                const float a1=left+i+ox-from,b1=v-top;
                const float k[4]={(1-a1)*(1-b1)*Tint::step,a1*(1-b1)*Tint::step,(1-a1)*b1*Tint::step,a1*b1*Tint::step};
                const int16_t* q=tint.rb.data()+(size_t(top)*s.w+from)*2;
                const int16_t* d=q+size_t(s.w)*2;
                for(int n=0;n<step;n+=4,q+=8,d+=8){
                    const auto of=[&](int e){return k[0]*q[e]+k[1]*q[e+2]+k[2]*d[e]+k[3]*d[e+2];};
                    const float t=c==0?of(0):c==2?of(1):-.5f*(of(0)+of(1));
                    to[left+i+n]=_Float16(p[left+i+n]-t);
                }
            }
        }
    };
    const size_t frames=aligned.frames.size(),lines=frames*band.height;
    const auto work=[&](unsigned t){
        for(size_t k=lines*t/threads;k<lines*(t+1)/threads;++k){
            const size_t f=k/band.height;
            const int j=int(k%band.height);
            if(aligned.frames[f].quality>0 || f==aligned.anchor)line(aligned.frames[f],band.top[f]+j,light+k*s.w);
        }
    };
    std::vector<std::thread> pool;
    for(unsigned t=1;t<threads;++t)pool.emplace_back(work,t);
    work(0);
    for(auto& t:pool)t.join();
}
bool drawRow(Size s,Bayer phase,const Alignment& aligned,Scale scale,const Band& band,const _Float16* samples,int y,std::span<Pixel> row) {
    const Size out=outputSize(s,scale);
    const Tint& tint=aligned.tint;
    if(y<band.first || y>=band.last || row.size()!=size_t(out.w) || tint.nodes.empty() || tint.votes.size()!=aligned.frames.size() ||
       band.top.size()!=aligned.frames.size())return false;
    for(int x=0;x<out.w;++x){
        const float px=(x+.5f)*s.w/out.w-.5f,py=(y+.5f)*s.h/out.h-.5f;
        // Between the nodes.
        const float nx=std::clamp((px-.5f)/Tint::pitch,0.f,float(tint.columns-1)),ny=std::clamp((py-.5f)/Tint::pitch,0.f,float(tint.rows-1));
        const int i=std::min(int(nx),tint.columns-2),j=std::min(int(ny),tint.rows-2);
        const float a=nx-i,b=ny-j;
        const auto* n=tint.nodes.data()+size_t(j)*tint.columns+i;
        const auto read=[&](_Float16 Tint::Node::* v){
            return (float(n[0].*v)*(1-a)+float(n[1].*v)*a)*(1-b)+(float(n[tint.columns].*v)*(1-a)+float(n[tint.columns+1].*v)*a)*b;
        };
        const float gx=read(&Tint::Node::gx),gy=read(&Tint::Node::gy),spread=read(&Tint::Node::spread),sigma=read(&Tint::Node::sigma);
        const float inv=.5f/(spread*spread),anis=anisotropy/(gx*gx+gy*gy+flatSlope);
        const Offset half=aligned.halves.at(px,py);
        const Offset apart[3]{aligned.fringe.at(0,px,py),{},aligned.fringe.at(2,px,py)};
        // How far the samples can lie that count.
        const float far=std::sqrt(2*cut)*spread;
        const float ex=far+std::abs(half.x)+std::max(std::abs(apart[0].x),std::abs(apart[2].x));
        const float ey=far+std::abs(half.y)+std::max(std::abs(apart[0].y),std::abs(apart[2].y));
        Sum sum;
        float support=0;
        const auto add=[&](size_t index,float w){
            const Frame& f=aligned.frames[index];
            const auto r=f.mesh.at(px,py);
            const float u=px+(f.dx+r.x),v=py+(f.dy+r.y);
            if(!(u>=-.5f && v>=-.5f && u<=s.w-.5f && v<=s.h-.5f))return false;
            const _Float16* from=samples+index*band.height*s.w;
            for(int q=std::max(int(std::ceil(v-ey)),0);q<=std::min(int(std::floor(v+ey)),s.h-1);++q)
                for(int p=std::max(int(std::ceil(u-ex)),0);p<=std::min(int(std::floor(u+ex)),s.w-1);++p){
                    const Offset& o=apart[aligned.fringe.any?cfaColour(phase,p,q):1];
                    const float ux=p-u+(p&1?half.x:-half.x)+o.x,uy=q-v+(q&1?half.y:-half.y)+o.y,d=inv*(ux*ux+uy*uy);
                    if(d>cut)continue;
                    const float g=gx*ux+gy*uy,k=w*std::exp(-d-inv*anis*g*g);
                    const float z=float(from[size_t(q-band.top[index])*s.w+p]);
                    sum.w+=k; sum.x+=k*ux; sum.y+=k*uy; sum.xx+=k*ux*ux; sum.xy+=k*ux*uy; sum.yy+=k*uy*uy;
                    sum.z+=k*z; sum.xz+=k*ux*z; sum.yz+=k*uy*z;
                    sum.lo=std::min(sum.lo,z); sum.hi=std::max(sum.hi,z);
                }
            return true;
        };
        for(size_t k=0;k<aligned.frames.size();++k)if(const Frame& f=aligned.frames[k];f.quality>0){
            const float w=f.quality*tint.votes[k].at(px,py)-least;
            if(w>0 && add(k,w*f.sharpness))support+=w;
        }
        // Where next to nothing shows this place, as at the border of a shaken burst, the reference does.
        if(support<enough){add(aligned.anchor,enough-support);support=enough;}
        const float light=sum.w>1e-6f?middle(sum,.006f+sigma):read(&Tint::Node::light);
        const float shown=std::lerp(light,read(&Tint::Node::light),read(&Tint::Node::flat));
        const auto colour=tint.at(px,py);
        Pixel p{};
        for(int c=0;c<3;++c)p.linear[c]=shown+colour[c];
        p.support=support;
        if(!tint.trail.empty()){
            constexpr int pitch=Tint::trailPitch;
            const int columns=s.w/pitch,rows=s.h/pitch;
            const float tx=std::clamp((px+.5f)/pitch-.5f,0.f,float(columns-1)),ty=std::clamp((py+.5f)/pitch-.5f,0.f,float(rows-1));
            const int i=std::min(int(tx),columns-2),j=std::min(int(ty),rows-2);
            const float a=tx-i,b=ty-j;
            const auto* t=tint.trail.data()+size_t(j)*columns+i;
            const auto of=[&](int c){return (t[0][c]*(1-a)+t[1][c]*a)*(1-b)+(t[columns][c]*(1-a)+t[columns+1][c]*a)*b;};
            for(int c=0;c<3;++c)p.linear[c]=of(c)+of(3)*p.linear[c];
        }
        row[x]=p;
    }
    return true;
}
}
