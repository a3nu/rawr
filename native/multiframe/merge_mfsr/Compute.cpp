#include "Compute.h"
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
constexpr const char* source=R"(#version 310 es
precision highp float;
precision highp int;
layout(local_size_x=8,local_size_y=8) in;
layout(std430,binding=0) readonly buffer InputPlane { float src[]; };
layout(std430,binding=1) writeonly buffer OutputPlane { float dst[]; };
layout(location=0) uniform ivec4 params; // input width, height, pass, phase/stride
void main() {
    ivec2 p=ivec2(gl_GlobalInvocationID.xy);
    ivec2 n=params.xy;
    int passId=params.z;
    int arg=params.w;
    if(passId==0) {
        if(any(greaterThanEqual(p,n/2))) return;
        int base=2*(p.y*n.x+p.x);
        int a=1^arg,b=2^arg;
        dst[p.y*(n.x/2)+p.x]=0.5*(src[base+(a/2)*n.x+a%2]+src[base+(b/2)*n.x+b%2]);
        return;
    }
    ivec2 stride=passId==1?ivec2(arg,1):ivec2(1,arg);
    ivec2 outSize=n/stride;
    if(any(greaterThanEqual(p,outSize))) return;
    float sum=0.0;
    for(int i=-2;i<=2;i++){
        ivec2 q=clamp(p*stride+(passId==1?ivec2(i,0):ivec2(0,i)),ivec2(0),n-1);
        float k=i==0?6.0:(abs(i)==1?4.0:1.0);
        sum+=k*src[q.y*n.x+q.x]/16.0;
    }
    dst[p.y*outSize.x+p.x]=sum;
}
)";
struct Scratch {
    unsigned ids[3]{};
    ~Scratch(){ glUseProgram(0); glDeleteBuffers(3,ids); }
};
}
Compute::Compute() {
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
Compute::~Compute(){ if(program) glDeleteProgram(program); }
bool Compute::build(Size s,Bayer phase,const Frame& f,Pyramid& out) {
    if(!program || s.w<4 || s.h<4 || s.w>65536 || s.h>65536 ||
       int64_t(s.w)*s.h>16000000 || f.raw.size()!=size_t(s.w)*s.h ||
       unsigned(phase)>3 || glGetError()) return false;
    Scratch t;
    glGenBuffers(3,t.ids);
    glUseProgram(program);
    int w=s.w/2,h=s.h/2;
    for(int i=0;i<3;++i) {
        glBindBuffer(ssbo,t.ids[i]);
        glBufferData(ssbo,i?size_t(w)*h*sizeof(float):f.raw.size_bytes(),
                     i?nullptr:f.raw.data(),dynamicCopy);
    }
    if(glGetError()) return false;
    auto dispatch=[&](int input,int output,int width,int height,int pass,int arg,int ow,int oh) {
        glBindBufferBase(ssbo,0,t.ids[input]);
        glBindBufferBase(ssbo,1,t.ids[output]);
        glUniform4i(0,width,height,pass,arg);
        glDispatchCompute((ow+7)/8,(oh+7)/8,1);
        glMemoryBarrier(storageBarrier|updateBarrier);
        return !glGetError();
    };
    if(!dispatch(0,1,s.w,s.h,0,int(phase),w,h)) return false;
    Pyramid result;
    for(int step=1;;step=2) {
        if(!dispatch(1,2,w,h,1,step,w/step,h) ||
           !dispatch(2,1,w/step,h,2,step,w/step,h/step)) return false;
        w/=step; h/=step;
        auto& plane=result.emplace_back(w,h);
        glBindBuffer(ssbo,t.ids[1]);
        size_t bytes=plane.data.size()*sizeof(float);
        void* data=glMapBufferRange(ssbo,0,bytes,1);
        if(!data) return false;
        std::memcpy(plane.data.data(),data,bytes);
        if(!glUnmapBuffer(ssbo) || glGetError()) return false;
        if(std::min(w,h)<56 || result.size()==5) break;
    }
    out=std::move(result);
    return true;
}
}
