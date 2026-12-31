#include <cmath>
#include "Freeze.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#ifdef __ANDROID__
#include <GLES3/gl31.h>
#else
#include "HostGL.h"
#endif
namespace rawr::mfsr {
namespace {
constexpr unsigned ssbo=0x90D2, dynamicCopy=0x88EA, storageBarrier=0x2000, updateBarrier=0x0200;
const char* source=
#include "Freeze.glsl.inc"
;
}
Freeze::Freeze() {
    unsigned shader=glCreateShader(0x91B9);
    if(!shader) return;
    glShaderSource(shader,1,&source,nullptr);
    glCompileShader(shader);
    int ok=0;
    glGetShaderiv(shader,0x8B81,&ok);
    if(ok) {
        program=glCreateProgram();
        glAttachShader(program,shader);
        glLinkProgram(program);
        glGetProgramiv(program,0x8B82,&ok);
        if(!ok){glDeleteProgram(program);program=0;}
    } else {
        char log[1024]{};
        glGetShaderInfoLog(shader,sizeof log,nullptr,log);
        std::fprintf(stderr,"%s\n",log);
    }
    glDeleteShader(shader);
}
Freeze::~Freeze(){ if(program) glDeleteProgram(program); }
namespace {
struct Meta {
    float shift[4];
    std::array<float,4> shot,read;
    int rect[4],mesh[4];
};
static_assert(sizeof(Meta)==80);
struct Buffers {
    unsigned ids[4]{};
    ~Buffers(){glUseProgram(0);glDeleteBuffers(4,ids);}
    void upload(int i,size_t bytes,const void* data=nullptr){
        glBindBuffer(ssbo,ids[i]);
        glBufferData(ssbo,bytes,data,dynamicCopy);
        glBindBufferBase(ssbo,i,ids[i]);
    }
};
}
bool Freeze::render(Size s,Bayer phase,Scale scale,const Alignment& a,
                    std::vector<std::array<float,4>>& output,const std::atomic<bool>* cancel) try {
    auto out=outputSize(s,scale);
    auto n=a.frames.size();
    if(!program || !out.w || int64_t(out.w)*out.h>12500000 || unsigned(phase)>3 ||
       n<minFrames || n>maxFrames || a.anchor>=n || glGetError())return false;
    std::vector<Meta> meta(n);
    std::vector<float> input;
    for(size_t i=0;i<n;i++){
        auto& f=a.frames[i];
        auto& mesh=f.mesh;
        if(f.raw.size()!=size_t(s.w)*s.h || !(std::abs(f.dx)<=s.w && std::abs(f.dy)<=s.h) ||
           !(f.quality>=0 && f.quality<=1 && f.sharpness>0 && f.sharpness<=1) ||
           !f.noise.iso || mesh.columns<0 || mesh.rows<0 || mesh.columns>(s.w+31)/32 ||
           mesh.rows>(s.h+31)/32 || (mesh.columns==0)!=(mesh.rows==0) ||
           mesh.residual.size()!=size_t(mesh.columns)*mesh.rows)return false;
        for(int c=0;c<4;c++)if(!(f.noise.shot[c]>0 && f.noise.shot[c]<=1 &&
            f.noise.read[c]>=0 && f.noise.read[c]<=1))return false;
        meta[i]={{f.dx,f.dy,f.quality,f.sharpness},f.noise.shot,f.noise.read,{},
                 {mesh.columns,mesh.rows,int(input.size()),f.noise.iso}};
        for(auto r:mesh.residual){
            if(!(std::abs(r.x)<=2 && std::abs(r.y)<=2))return false;
            input.push_back(r.x);input.push_back(r.y);
        }
    }
    const size_t prefix=input.size();
    std::vector<std::array<float,4>> candidate(size_t(out.w)*out.h);
    Buffers buffers;
    glGenBuffers(4,buffers.ids);
    glUseProgram(program);
    glUniform4i(0,s.w,s.h,out.w,out.h);
    for(int y=0;y<out.h;y+=64)for(int x=0;x<out.w;x+=128){
        if(cancel && cancel->load(std::memory_order_relaxed))return false;
        const int w=std::min(128,out.w-x),h=std::min(64,out.h-y);
        input.resize(prefix);
        // Pack only the shifted rectangle and its interpolation halo per frame.
        // Ten pixels cover radius six, mesh offsets up to two and rounding.
        for(size_t i=0;i<n;i++){
            auto& f=a.frames[i];
            auto& r=meta[i].rect;
            auto edge=[](int p,int raw,int target,float delta,int pad){
                return std::clamp(int(std::floor(double(p)*raw/target+delta))+pad,0,raw);
            };
            r[0]=edge(x,s.w,out.w,f.dx,-10);r[1]=edge(y,s.h,out.h,f.dy,-10);
            r[2]=edge(x+w,s.w,out.w,f.dx,10)-r[0];r[3]=int(input.size());
            int stop=edge(y+h,s.h,out.h,f.dy,10);
            for(int j=r[1];j<stop;j++){
                auto start=f.raw.data()+size_t(j)*s.w+r[0];
                input.insert(input.end(),start,start+r[2]);
            }
        }
        if(input.empty())return false;
        buffers.upload(0,input.size()*4,input.data());
        buffers.upload(1,n*sizeof(Meta),meta.data());
        buffers.upload(2,n*w*h*80);
        buffers.upload(3,w*h*16);
        if(glGetError())return false;
        glUniform4i(1,x,y,w,h);
        for(int pass=0;pass<2;pass++){
            glUniform4i(2,int(n),int(phase),int(a.anchor),pass);
            glDispatchCompute((w+7)/8,(h+7)/8,pass?1:n);
            glMemoryBarrier(storageBarrier|updateBarrier);
            if(glGetError())return false;
        }
        auto ptr=static_cast<const float*>(glMapBufferRange(ssbo,0,w*h*16,1));
        if(!ptr)return false;
        for(int j=0;j<h;j++)
            std::memcpy(candidate.data()+size_t(y+j)*out.w+x,ptr+j*w*4,w*16);
        if(!glUnmapBuffer(ssbo) || glGetError())return false;
    }
    for(auto& p:candidate)if(!(p[3]>0) || !std::all_of(p.begin(),p.end(),[](float v){return std::isfinite(v);}))return false;
    output.swap(candidate);
    return true;
} catch(...){return false;}
}
