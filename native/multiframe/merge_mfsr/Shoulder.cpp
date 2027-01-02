#include "Shoulder.h"
#include <algorithm>
#include <cmath>
#include <thread>
namespace rawr::mfsr {
float Shoulder::at(float x,float y) const {
    x=std::clamp((x+.5f)/cell-.5f,0.f,columns-1.f);
    y=std::clamp((y+.5f)/cell-.5f,0.f,rows-1.f);
    const int i=std::min(int(x),columns-2),j=std::min(int(y),rows-2);
    const float a=x-i,b=y-j;
    const float* p=near.data()+size_t(j)*columns+i;
    const float* q=p+columns;
    return (p[0]*(1-a)+p[1]*a)*(1-b)+(q[0]*(1-a)+q[1]*a)*b;
}
void Shoulder::find(Size s,Bayer phase,const std::array<float,3>& clip,std::span<const Frame> frames) {
    *this={};
    if(s.w<2*cell || s.h<2*cell)return;
    const float white=std::min({clip[0],clip[1],clip[2]});
    if(!(white>0) || !std::isfinite(clip[0]+clip[1]+clip[2]))return;
    columns=s.w/cell; rows=s.h/cell;
    std::vector<uint8_t> mark(size_t(columns)*rows);
    bool any=false;
    for(const Frame& f:frames)if(f.quality>0 && f.raw.size()==size_t(s.w)*s.h){
        const int dx=int(std::lround(f.dx)),dy=int(std::lround(f.dy));
        for(int y=0;y<s.h;++y){
            const float* p=f.raw.data()+size_t(y)*s.w;
            float limit[4];
            for(int x=0;x<4;++x)limit[x]=.97f*clip[cfaColour(phase,x,y)];
            for(int x=0;x+4<=s.w;x+=4){
                if(!((p[x]>=limit[0])|(p[x+1]>=limit[1])|(p[x+2]>=limit[2])|(p[x+3]>=limit[3])))continue;
                const int i=(x+2-dx)/cell,j=(y-dy)/cell;
                if(x+2<dx || y<dy || i>=columns || j>=rows)continue;
                mark[size_t(j)*columns+i]=1; any=true;
            }
        }
    }
    if(!any)return;
    // Three cells wider, then softened over two: still whole one cell off a clipped one.
    const auto pass=[&](std::vector<float>& v,int reach,bool mean){
        std::vector<float> tmp(v.size());
        for(int turn=0;turn<2;++turn){
            for(int y=0;y<rows;++y)for(int x=0;x<columns;++x){
                float t=0;
                for(int k=-reach;k<=reach;++k){
                    const float n=turn?v[size_t(std::clamp(y+k,0,rows-1))*columns+x]:v[size_t(y)*columns+std::clamp(x+k,0,columns-1)];
                    t=mean?t+n:std::max(t,n);
                }
                tmp[size_t(y)*columns+x]=mean?t/(2*reach+1):t;
            }
            v.swap(tmp);
        }
    };
    near.assign(mark.begin(),mark.end());
    pass(near,3,false); pass(near,2,true);
    knee=start*white;
    for(int c=0;c<3;++c)slope[c]=(white-knee)/(clip[c]-knee);
}
void Shoulder::press(Size s,Bayer phase,const Frame& f,std::span<float> raw,unsigned threads) const {
    if(near.empty() || raw.size()!=size_t(s.w)*s.h)return;
    if(!threads)threads=std::clamp(std::thread::hardware_concurrency(),1u,4u);
    const auto work=[&](unsigned t){
        for(int y=int(size_t(s.h)*t/threads),end=int(size_t(s.h)*(t+1)/threads);y<end;++y){
            float* p=raw.data()+size_t(y)*s.w;
            for(int x=0;x<s.w;++x)if(p[x]>knee){
                const auto r=f.mesh.at(x-f.dx,y-f.dy);
                p[x]=knee+(p[x]-knee)*(1+at(x-f.dx-r.x,y-f.dy-r.y)*(slope[cfaColour(phase,x,y)]-1));
            }
        }
    };
    std::vector<std::thread> pool;
    for(unsigned t=1;t<threads;++t)pool.emplace_back(work,t);
    work(0);
    for(auto& t:pool)t.join();
}
}
