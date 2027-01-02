#include "Draw.h"
#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#ifdef __ANDROID__
#include <GLES3/gl31.h>
#include <android/log.h>
#else
#include "HostGL.h"
#endif
namespace rawr::mfsr {
namespace {
constexpr unsigned ssbo=0x90D2,unpack=0x88EC,streamDraw=0x88E0,streamRead=0x88E1,bufferUpdate=0x0200;
constexpr unsigned fenceDone=0x9117,alreadySignaled=0x911A,conditionSatisfied=0x911C,flushCommands=1;
constexpr unsigned flat=0x0DE1,layered=0x8C1A;
constexpr unsigned r8=0x8229,r16f=0x822D,rg16f=0x822F,rg32f=0x8230,rg16i=0x8239,rgba16f=0x881A,rgba32f=0x8814;
constexpr unsigned red=0x1903,rg=0x8227,rgInteger=0x8228,rgba=0x1908;
constexpr unsigned ubyte=0x1401,sshort=0x1402,real=0x1406,half=0x140B;
constexpr int64_t maxOutputPixels=64'000'000; // twice the largest eligible input in each direction
constexpr int bandRows=256,tileColumns=1024;  // of the output; the screen needs the GPU between tiles too
const char* source=
#include "Draw.glsl.inc"
;
double now(){
    return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
enum Unit { Light, Votes, MeshNodes, TintBand, NodeBand, MoreBand, HalfNodes, TrailMap, Units };
// A band in flight: its inputs, its result and the fence that guards them.
struct Slot {
    unsigned pixels{},output{},textures[4]{}; // Light, TintBand, NodeBand, MoreBand
    GLsync fence{};
    int first{},last{};
};
struct Held {
    std::array<Slot,2> slots{};
    unsigned maps[4]{}; // Votes, MeshNodes, HalfNodes, TrailMap
    Held(){
        for(auto& s:slots){unsigned b[2];glGenBuffers(2,b);s.pixels=b[0];s.output=b[1];glGenTextures(4,s.textures);}
        glGenTextures(4,maps);
    }
    ~Held(){
        glUseProgram(0);
        glBindBuffer(unpack,0);
        for(auto& s:slots){
            if(s.fence)glDeleteSync(s.fence);
            const unsigned b[2]={s.pixels,s.output};
            glDeleteBuffers(2,b);
            glDeleteTextures(4,s.textures);
        }
        glDeleteTextures(4,maps);
    }
};
void texture(unsigned target,unsigned unit,unsigned id,unsigned format,int w,int h,int layers,bool smooth=false){
    glActiveTexture(0x84C0+unit);
    glBindTexture(target,id);
    if(target==layered)glTexStorage3D(target,1,format,w,h,layers); else glTexStorage2D(target,1,format,w,h);
    for(unsigned filter:{0x2800u,0x2801u})glTexParameteri(target,filter,smooth?0x2601:0x2600);
    for(unsigned wrap:{0x2802u,0x2803u})glTexParameteri(target,wrap,0x812F);
}
}
DrawGpu::DrawGpu(){
    const unsigned shader=glCreateShader(0x91B9);
    if(!shader)return;
    glShaderSource(shader,1,&source,nullptr);
    glCompileShader(shader);
    int ok=0;
    char log[2048]{};
    glGetShaderiv(shader,0x8B81,&ok);
    if(ok){
        program=glCreateProgram();
        glAttachShader(program,shader);
        glLinkProgram(program);
        glGetProgramiv(program,0x8B82,&ok);
        if(!ok){glGetProgramInfoLog(program,sizeof log,nullptr,log);glDeleteProgram(program);program=0;}
    }else glGetShaderInfoLog(shader,sizeof log,nullptr,log);
    glDeleteShader(shader);
    if(!program){
        error_=log;
        std::fprintf(stderr,"Draw shader: %s\n",log);
#ifdef __ANDROID__
        __android_log_print(ANDROID_LOG_ERROR,"RawrDraw","shader: %s",log);
#endif
    }
}
DrawGpu::~DrawGpu(){if(program)glDeleteProgram(program);}
bool DrawGpu::draw(Size s,Bayer phase,Scale scale,const Alignment& a,const Sink& sink,const std::atomic<bool>* cancel,Stats* stats) try {
    const double start=now();
    const Size out=outputSize(s,scale);
    if(!program || !sink || !out.w || int64_t(out.w)*out.h>maxOutputPixels || !drawable(s,phase,a) || glGetError())return false;
    const Tint& tint=a.tint;
    const int n=int(a.frames.size());
    Stats local{};
    // The tallest band decides the size of what every band uses.
    int lightRows=0;
    for(int y=0;y<out.h;y+=bandRows)lightRows=std::max(lightRows,bandOf(s,a,scale,y,std::min(out.h,y+bandRows)).height);
    const int tintRows=std::min(s.h,int(std::ceil(double(bandRows)*s.h/out.h))+4),nodeRows=std::min(tint.rows,tintRows/2+3);
    int widest=0,layers=0;
    glGetIntegerv(0x0D33,&widest); glGetIntegerv(0x88FF,&layers);
    if(s.w>widest || lightRows>widest || n>layers)return false;
    Held held;
    const size_t lightBytes=size_t(s.w)*lightRows*n*2,outputBytes=size_t(out.w)*std::min(bandRows,out.h)*16;
    for(auto& slot:held.slots){
        texture(layered,Light,slot.textures[0],r16f,s.w,lightRows,n);
        texture(flat,TintBand,slot.textures[1],rg16i,s.w,tintRows,1);
        texture(flat,NodeBand,slot.textures[2],rgba16f,tint.columns,nodeRows,1);
        texture(flat,MoreBand,slot.textures[3],rg16f,tint.columns,nodeRows,1);
        glBindBuffer(unpack,slot.pixels);
        glBufferData(unpack,ptrdiff_t(lightBytes),nullptr,streamDraw);
        glBindBuffer(ssbo,slot.output);
        glBufferData(ssbo,ptrdiff_t(outputBytes),nullptr,streamRead);
        local.bufferBytes+=2*lightBytes+outputBytes+size_t(s.w)*tintRows*4+size_t(tint.columns)*nodeRows*12;
    }
    glBindBuffer(unpack,0);
    glPixelStorei(0x0CF5,1);
    // What is the same for every band.
    const int meshW=(s.w+15)/16,meshH=(s.h+15)/16;
    texture(layered,Votes,held.maps[0],r8,s.w/Steady::cell,s.h/Steady::cell,n,true);
    texture(layered,MeshNodes,held.maps[1],rg32f,meshW,meshH,n);
    std::vector<Offset> nodes(size_t(meshW)*meshH);
    std::array<std::array<float,4>,maxFrames> frames{};
    for(int k=0;k<n;++k){
        const Frame& f=a.frames[k];
        frames[k]={f.dx,f.dy,f.quality,f.sharpness};
        if(f.quality==0 && size_t(k)!=a.anchor)continue;
        for(int y=0;y<meshH;++y)for(int x=0;x<meshW;++x)
            nodes[size_t(y)*meshW+x]=f.mesh.columns?f.mesh.residual[size_t(std::min(y,f.mesh.rows-1))*f.mesh.columns+std::min(x,f.mesh.columns-1)]:Offset{};
        glActiveTexture(0x84C0+MeshNodes);
        glTexSubImage3D(layered,0,0,0,k,meshW,meshH,1,rg,real,nodes.data());
        glActiveTexture(0x84C0+Votes);
        glTexSubImage3D(layered,0,0,0,k,s.w/Steady::cell,s.h/Steady::cell,1,red,ubyte,tint.votes[k].same.data());
    }
    const bool halves=!a.halves.empty(),trail=!tint.trail.empty();
    texture(flat,HalfNodes,held.maps[2],rg32f,halves?meshW:1,halves?meshH:1,1);
    if(halves)glTexSubImage2D(flat,0,0,0,meshW,meshH,rg,real,a.halves.shift.data());
    texture(flat,TrailMap,held.maps[3],rgba32f,trail?s.w/8:1,trail?s.h/8:1,1);
    if(trail)glTexSubImage2D(flat,0,0,0,s.w/8,s.h/8,rgba,real,tint.trail.data());
    static_assert(sizeof(Offset)==8 && sizeof(Tint::Node)==12 && Tint::trailPitch==8 && Mesh::pitch==16 && Halves::pitch==16 &&
                  Steady::cell==4 && Tint::pitch==2 && Tint::step==1/4096.f && Fringe::reach==3);
    glUseProgram(program);
    glUniform4i(0,s.w,s.h,out.w,out.h);
    glUniform4i(2,n,int(phase),int(a.anchor),(halves?1:0)+(a.fringe.any?2:0)+(trail?4:0));
    glUniform4f(4,a.fringe.red.x,a.fringe.red.y,a.fringe.red.grow,0);
    glUniform4f(5,a.fringe.blue.x,a.fringe.blue.y,a.fringe.blue.grow,0);
    glUniform4fv(8,n,frames[0].data());
    if(glGetError())return false;
    const auto stopped=[&]{return cancel && cancel->load(std::memory_order_relaxed);};
    // Wait for a band and hand it over.
    const auto retrieve=[&](Slot& slot){
        const double t=now();
        unsigned state=0;
        // In steps, so that a stuck or lost device cannot block forever.
        for(int i=0;i<20;++i){
            state=glClientWaitSync(slot.fence,flushCommands,500000000ull);
            if(state==alreadySignaled || state==conditionSatisfied || stopped())break;
        }
        glDeleteSync(slot.fence); slot.fence={};
        if(state!=alreadySignaled && state!=conditionSatisfied)return false;
        const double ready=now();
        local.waitMs+=ready-t;
        glBindBuffer(ssbo,slot.output);
        const auto* rows=static_cast<const std::array<float,4>*>(
            glMapBufferRange(ssbo,0,ptrdiff_t(size_t(out.w)*(slot.last-slot.first)*16),1));
        if(!rows)return false;
        const bool taken=sink(slot.first,slot.last,rows);
        const bool intact=glUnmapBuffer(ssbo) && !glGetError();
        local.sinkMs+=now()-ready;
        return taken && intact;
    };
    std::vector<std::array<_Float16,4>> nodeRow(size_t(tint.columns)*nodeRows);
    std::vector<std::array<_Float16,2>> moreRow(nodeRow.size());
    size_t next=0;
    for(int y=0;y<out.h;y+=bandRows){
        if(stopped())return false;
        Slot& slot=held.slots[next++%held.slots.size()];
        if(slot.fence && !retrieve(slot))return false;
        const double t=now();
        slot.first=y; slot.last=std::min(out.h,y+bandRows);
        Band band=bandOf(s,a,scale,slot.first,slot.last);
        // Every layer is as tall as the tallest band.
        band.height=lightRows;
        glBindBuffer(unpack,slot.pixels);
        auto* light=static_cast<_Float16*>(glMapBufferRange(unpack,0,ptrdiff_t(lightBytes),2|8)); // write, invalidate
        if(!light)return false;
        fillBand(s,phase,a,band,light);
        if(!glUnmapBuffer(unpack))return false;
        glActiveTexture(0x84C0+Light); glBindTexture(layered,slot.textures[0]);
        glTexSubImage3D(layered,0,0,0,0,s.w,lightRows,n,red,half,nullptr);
        glBindBuffer(unpack,0);
        const double from=(y+.5)*s.h/out.h-.5;
        const int tintTop=std::clamp(int(std::floor(from))-1,0,s.h-tintRows);
        glActiveTexture(0x84C0+TintBand); glBindTexture(flat,slot.textures[1]);
        glTexSubImage2D(flat,0,0,0,s.w,tintRows,rgInteger,sshort,tint.rb.data()+size_t(tintTop)*s.w*2);
        const int nodeTop=std::clamp(int(std::floor((from-.5)/2))-1,0,tint.rows-nodeRows);
        for(size_t i=0;i<nodeRow.size();++i){
            const auto& o=tint.nodes[size_t(nodeTop)*tint.columns+i];
            nodeRow[i]={o.light,o.gx,o.gy,o.spread}; moreRow[i]={o.sigma,o.flat};
        }
        glActiveTexture(0x84C0+NodeBand); glBindTexture(flat,slot.textures[2]);
        glTexSubImage2D(flat,0,0,0,tint.columns,nodeRows,rgba,half,nodeRow.data());
        glActiveTexture(0x84C0+MoreBand); glBindTexture(flat,slot.textures[3]);
        glTexSubImage2D(flat,0,0,0,tint.columns,nodeRows,rg,half,moreRow.data());
        glBindBufferBase(ssbo,0,slot.output);
        glUniform3i(3,tintTop,nodeTop,y);
        glUniform1iv(40,n,band.top.data());
        for(int x=0;x<out.w;x+=tileColumns){
            const int w=std::min(tileColumns,out.w-x);
            glUniform4i(1,x,y,w,slot.last-y);
            glDispatchCompute(unsigned(w+7)/8,unsigned(slot.last-y+7)/8,1);
            glFlush();
        }
        glMemoryBarrier(bufferUpdate);
        slot.fence=glFenceSync(fenceDone,0);
        glFlush();
        if(!slot.fence || glGetError())return false;
        local.fillMs+=now()-t;
    }
    for(size_t i=0;i<held.slots.size();++i){
        Slot& slot=held.slots[next++%held.slots.size()];
        if(stopped())return false;
        if(slot.fence && !retrieve(slot))return false;
    }
    local.totalMs=now()-start;
    if(stats)*stats=local;
    return true;
} catch(...){return false;}
}
