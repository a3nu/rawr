#include <cmath>
#include "Freeze.h"
#include <algorithm>
#include <bit>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <type_traits>
#ifdef __ANDROID__
#include <GLES3/gl31.h>
#include <android/log.h>
#else
#include "HostGL.h"
#endif
namespace rawr::mfsr {
namespace {
constexpr unsigned ssbo=0x90D2, dynamicCopy=0x88EA, storageBarrier=0x2000, updateBarrier=0x0200;
constexpr unsigned fenceDone=0x9117, alreadySignaled=0x911A, conditionSatisfied=0x911C, flushCommands=1;
constexpr uint32_t noSupport=0xffffffffu;
// Twice the largest eligible input in each direction.
constexpr int64_t maxOutputPixels=64'000'000;
const char* source=
#include "Freeze.glsl.inc"
;
double now(){
    return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
}
Freeze::Freeze(unsigned variant):variant_(variant) {
    // Half floats flip a nearest-site choice on quad samples with few frames (.12 off at one pixel): not offered.
    if(variant&~unsigned(kFreezeAllVariants) ||
       ((variant&kFreezeMixedTap) && (variant&(kFreezeCompactTap|kFreezeQuad))))return;
    const double start=now();
    std::string header="#version 310 es\n";
    if(variant&kFreezeCfaOutput)header+="#define CFA_OUTPUT\n";
    if(variant&kFreezeCompactTap)header+="#define TAP_COMPACT\n";
    if(variant&kFreezeMixedTap)header+="#define TAP_MIXED\n";
    if(variant&kFreezeQuad)header+="#define QUAD\n";
    if(variant&kFreezeTint)header+="#define TINT\n";
    unsigned shader=glCreateShader(0x91B9);
    if(!shader) return;
    const char* parts[]={header.c_str(),source};
    glShaderSource(shader,2,parts,nullptr);
    glCompileShader(shader);
    int ok=0;
    glGetShaderiv(shader,0x8B81,&ok);
    char log[2048]{};
    if(ok) {
        program=glCreateProgram();
        glAttachShader(program,shader);
        glLinkProgram(program);
        glGetProgramiv(program,0x8B82,&ok);
        if(!ok){
            glGetProgramInfoLog(program,sizeof log,nullptr,log);
            glDeleteProgram(program);program=0;
        }
    } else glGetShaderInfoLog(shader,sizeof log,nullptr,log);
    if(!program){
        error_=log;
        std::fprintf(stderr,"Freeze shader: %s\n",log);
#ifdef __ANDROID__
        __android_log_print(ANDROID_LOG_ERROR,"RawrFreeze","shader: %s",log);
#endif
    }
    glDeleteShader(shader);
    compileMs=now()-start;
}
Freeze::~Freeze(){ if(program) glDeleteProgram(program); }
namespace {
struct Meta {
    float shift[4];
    std::array<float,4> shot,read;
    int rect[4],mesh[4],node[4],same[4];
};
static_assert(sizeof(Meta)==112);
static_assert(Mesh::pitch==16 && Halves::pitch==16 && Steady::cell==4 && int(Blend::Blur)==0 && int(Blend::Freeze)==1,
              "Freeze.glsl.inc");
// One tile in flight: its inputs, its result and the fence that guards them.
struct Slot {
    unsigned input{}, meta{}, output{};
    size_t inputSize{}, metaSize{}, outputSize{};
    GLsync fence{};
    int x{}, y{}, w{}, h{};
    bool busy{};
};
struct Buffers {
    std::array<Slot,3> slots{};
    unsigned taps{};
    size_t tapSize{};
    bool reuse{};
    ~Buffers(){
        glUseProgram(0);
        for(auto& s:slots){
            if(s.fence)glDeleteSync(s.fence);
            unsigned ids[3]={s.input,s.meta,s.output};
            glDeleteBuffers(3,ids);
        }
        glDeleteBuffers(1,&taps);
    }
    // Without reuse every call reallocates, which is the Stage 19 behaviour.
    void fill(unsigned id,size_t& size,unsigned binding,size_t bytes,const void* data=nullptr){
        glBindBuffer(ssbo,id);
        if(!reuse || bytes>size){
            glBufferData(ssbo,bytes,data,dynamicCopy);
            size=bytes;
        } else if(data) glBufferSubData(ssbo,0,bytes,data);
        glBindBufferBase(ssbo,binding,id);
    }
    size_t bytes() const {
        size_t n=tapSize;
        for(auto& s:slots)n+=s.inputSize+s.metaSize+s.outputSize;
        return n;
    }
};
}
template<class T>
bool Freeze::run(Size s,Bayer phase,Scale scale,const Alignment& a,const Sink<T>& sink,
                 const std::atomic<bool>* cancel,FreezeStats* stats) try {
    constexpr bool cfa=std::is_same_v<T,float>;
    static_assert(sizeof(T)==(cfa?4:16));
    const double start=now();
    auto out=outputSize(s,scale);
    auto n=a.frames.size();
    if(!program || cfa!=bool(variant_&kFreezeCfaOutput) || !out.w || int64_t(out.w)*out.h>maxOutputPixels ||
       unsigned(phase)>7 || bool(cfaShift(phase))!=bool(variant_&kFreezeQuad) || n<minFrames || n>maxFrames || a.anchor>=n || glGetError())return false;
    const bool tinted=variant_&kFreezeTint;
    if(tinted && (a.tint.w!=s.w || a.tint.h!=s.h || a.tint.rb.size()!=size_t(s.w)*s.h*2))return false;
    if(a.blend!=Blend::Freeze)for(const auto& f:a.frames)if(f.quality>0 && f.steady.empty())return false;
    const Halves& halves=a.halves;
    if(!halves.empty() && (halves.columns!=(s.w+15)/16 || halves.rows!=(s.h+15)/16 ||
       halves.shift.size()!=size_t(halves.columns)*halves.rows))return false;
    for(const auto& h:halves.shift)if(!(std::abs(h.x)<=Halves::reach && std::abs(h.y)<=Halves::reach))return false;
    std::vector<Meta> meta(n);
    std::vector<float> input;
    for(size_t i=0;i<n;i++){
        auto& f=a.frames[i];
        auto& mesh=f.mesh;
        if(f.raw.size()!=size_t(s.w)*s.h || !(std::abs(f.dx)<=s.w && std::abs(f.dy)<=s.h) ||
           !(f.quality>=0 && f.quality<=1 && f.sharpness>0 && f.sharpness<=1) ||
           !f.noise.iso || mesh.columns<0 || mesh.rows<0 || mesh.columns>(s.w+15)/16 ||
           mesh.rows>(s.h+15)/16 || (mesh.columns==0)!=(mesh.rows==0) ||
           mesh.residual.size()!=size_t(mesh.columns)*mesh.rows ||
           (!f.steady.empty() && (f.steady.columns!=s.w/4 || f.steady.rows!=s.h/4 || s.w<8 || s.h<8 ||
                                  f.steady.same.size()!=size_t(s.w/4)*(s.h/4))))return false;
        for(int c=0;c<4;c++)if(!(f.noise.shot[c]>0 && f.noise.shot[c]<=1 &&
            f.noise.read[c]>=0 && f.noise.read[c]<=1))return false;
        meta[i]={{f.dx,f.dy,f.quality,f.sharpness},f.noise.shot,f.noise.read,{},
                 {mesh.columns,mesh.rows,0,f.noise.iso},{},{}};
        for(auto r:mesh.residual)if(!(std::abs(r.x)<=Mesh::reach && std::abs(r.y)<=Mesh::reach))return false;
    }
    const bool async=variant_&kFreezeAsyncReadback;
    const int depth=async?3:1;
    const int tileW=(variant_&kFreezeSmallTiles)?64:128, tileH=(variant_&kFreezeSmallTiles)?32:64;
    std::vector<T> tile(size_t(tileW)*tileH);
    const size_t tapStride=(variant_&kFreezeMixedTap)?48:(variant_&kFreezeCompactTap)?64:80;
    FreezeStats local{};
    local.compileMs=compileMs;
    Buffers buffers;
    buffers.reuse=async || (variant_&kFreezeReuseBuffers);
    for(int i=0;i<depth;i++){
        auto& slot=buffers.slots[i];
        unsigned ids[3];
        glGenBuffers(3,ids);
        slot.input=ids[0];slot.meta=ids[1];slot.output=ids[2];
    }
    glGenBuffers(1,&buffers.taps);
    glUseProgram(program);
    glUniform4i(0,s.w,s.h,out.w,out.h);
    glUniform1i(5,int(a.blend));
    // Wait for a tile, check it and hand it over. Mapped memory can be slow to read: copy it once.
    auto retrieve=[&](Slot& slot){
        double t=now();
        if(slot.fence){
            unsigned state=0;
            // One second steps, so a stuck or lost device cannot block forever.
            for(int i=0;i<10;i++){
                state=glClientWaitSync(slot.fence,flushCommands,1000000000ull);
                if(state==alreadySignaled || state==conditionSatisfied)break;
                if(cancel && cancel->load(std::memory_order_relaxed))return false;
            }
            glDeleteSync(slot.fence);slot.fence={};
            if(state!=alreadySignaled && state!=conditionSatisfied)return false;
        }
        double ready=now();
        local.waitMs+=ready-t;
        glBindBuffer(ssbo,slot.output);
        const size_t count=size_t(slot.w)*slot.h, bytes=count*sizeof(T);
        auto ptr=static_cast<const char*>(glMapBufferRange(ssbo,0,bytes,1));
        if(!ptr)return false;
        std::memcpy(tile.data(),ptr,bytes);
        if(!glUnmapBuffer(ssbo) || glGetError())return false;
        slot.busy=false;
        local.readbackBytes+=bytes;
        double checking=now();
        local.readbackMs+=checking-ready;
        for(size_t i=0;i<count;i++){
            const auto& p=tile[i];
            if constexpr(cfa){
                if(std::bit_cast<uint32_t>(p)==noSupport || !std::isfinite(p))return false;
            } else {
                if(!(p[3]>0) || !std::all_of(p.begin(),p.end(),[](float v){return std::isfinite(v);}))return false;
            }
        }
        const bool taken=sink(slot.x,slot.y,slot.w,slot.h,tile.data());
        local.checkMs+=now()-checking;
        return taken;
    };
    size_t next=0;
    for(int y=0;y<out.h;y+=tileH)for(int x=0;x<out.w;x+=tileW){
        if(cancel && cancel->load(std::memory_order_relaxed))return false;
        Slot& slot=buffers.slots[next++%depth];
        if(slot.busy && !retrieve(slot))return false;
        const int w=std::min(tileW,out.w-x),h=std::min(tileH,out.h-y);
        double t=now();
        input.clear();
        // The nodes of a grid `pitch` photosites apart that the tile's positions lie between.
        const auto nodes=[&](int* r,int pitch,int columns,int rows,const auto& put){
            const auto first=[&](int p,int raw,int target,int count){
                return std::clamp(int((double(p)*raw/target)/pitch-.5)-1,0,std::max(count-2,0));
            };
            const auto last=[&](int p,int raw,int target,int count){
                return std::clamp(int((double(p)*raw/target)/pitch-.5)+2,0,count-1);
            };
            const int left=first(x,s.w,out.w,columns),right=std::max(last(x+w,s.w,out.w,columns),std::min(left+1,columns-1));
            const int top=first(y,s.h,out.h,rows),bottom=std::max(last(y+h,s.h,out.h,rows),std::min(top+1,rows-1));
            r[0]=left;r[1]=top;r[2]=right-left+1;r[3]=int(input.size());
            for(int j=top;j<=bottom;j++)for(int i=left;i<=right;i++)put(size_t(j)*columns+i);
        };
        // Pack only the shifted rectangle and its interpolation halo per frame.
        for(size_t i=0;i<n;i++){
            auto& f=a.frames[i];
            auto& r=meta[i].rect;
            float most=0;
            if(f.mesh.columns)nodes(meta[i].node,16,f.mesh.columns,f.mesh.rows,[&](size_t k){
                const Offset o=f.mesh.residual[k];
                most=std::max({most,std::abs(o.x),std::abs(o.y)});
                input.push_back(o.x);input.push_back(o.y);
            });
            if(!f.steady.empty())nodes(meta[i].same,4,f.steady.columns,f.steady.rows,[&](size_t k){
                input.push_back(f.steady.same[k]/255.f);
            });
            // The guide's radius, the mesh offsets here and rounding.
            const int halo=reachOf(phase).side+3+int(std::ceil(most));
            auto edge=[](int p,int raw,int target,float delta,int pad){
                return std::clamp(int(std::floor(double(p)*raw/target+delta))+pad,0,raw);
            };
            r[0]=edge(x,s.w,out.w,f.dx,-halo);r[1]=edge(y,s.h,out.h,f.dy,-halo);
            r[2]=edge(x+w,s.w,out.w,f.dx,halo)-r[0];r[3]=int(input.size());
            int stop=edge(y+h,s.h,out.h,f.dy,halo);
            for(int j=r[1];j<stop;j++){
                auto start=f.raw.data()+size_t(j)*s.w+r[0];
                input.insert(input.end(),start,start+r[2]);
            }
        }
        int tintRect[4]{},halfRect[4]{};
        if(tinted && !halves.empty())nodes(halfRect,16,halves.columns,halves.rows,[&](size_t k){
            input.push_back(halves.shift[k].x);input.push_back(halves.shift[k].y);
        });
        if(tinted){
            const int pad=reachOf(phase).around+4+(halves.empty()?0:int(Halves::reach));
            const auto edge=[](int p,int raw,int target,int extra){
                return std::clamp(int(int64_t(p)*raw/target)+extra,0,raw);
            };
            const int left=edge(x,s.w,out.w,-pad),right=edge(x+w,s.w,out.w,pad);
            const int top=edge(y,s.h,out.h,-pad),bottom=edge(y+h,s.h,out.h,pad);
            tintRect[0]=left;tintRect[1]=top;tintRect[2]=right-left;tintRect[3]=int(input.size());
            for(int j=top;j<bottom;j++){
                const int16_t* from=a.tint.rb.data()+(size_t(j)*s.w+left)*2;
                for(int i=0;i<2*(right-left);i++)input.push_back(from[i]*Tint::step);
            }
        }
        if(input.empty())return false;
        double packed=now();
        local.packMs+=packed-t;
        buffers.fill(slot.input,slot.inputSize,0,input.size()*4,input.data());
        buffers.fill(slot.meta,slot.metaSize,1,n*sizeof(Meta),meta.data());
        // With the colour map two by two pixels share what is gathered.
        const int gatherW=tinted?(w+1)/2:w,gatherH=tinted?(h+1)/2:h;
        const size_t tapBytes=n*gatherW*gatherH*tapStride;
        buffers.fill(buffers.taps,buffers.tapSize,2,tapBytes);
        buffers.fill(slot.output,slot.outputSize,3,w*h*sizeof(T));
        if(glGetError())return false;
        double uploaded=now();
        local.uploadMs+=uploaded-packed;
        local.uploadBytes+=input.size()*4+n*sizeof(Meta);
        local.tapBytes+=tapBytes;
        local.peakBufferBytes=std::max<uint64_t>(local.peakBufferBytes,buffers.bytes());
        local.tiles++;
        glUniform4i(1,x,y,w,h);
        if(tinted){
            glUniform4i(3,tintRect[0],tintRect[1],tintRect[2],tintRect[3]);
            glUniform4i(4,halfRect[0],halfRect[1],halfRect[2],halfRect[3]);
        }
        for(int pass=0;pass<2;pass++){
            glUniform4i(2,int(n),int(phase),int(a.anchor),pass);
            glDispatchCompute(((pass?w:gatherW)+7)/8,((pass?h:gatherH)+7)/8,pass?1:n);
            glMemoryBarrier(storageBarrier|updateBarrier);
            if(glGetError())return false;
        }
        slot.x=x;slot.y=y;slot.w=w;slot.h=h;slot.busy=true;
        // The plain mapped path needs no fence; timing wants the wait apart.
        if(async || stats){
            slot.fence=glFenceSync(fenceDone,0);
            if(!slot.fence)return false;
            glFlush();
        }
        local.submitMs+=now()-uploaded;
        if(!async && !retrieve(slot))return false;
    }
    for(int i=0;i<depth;i++){
        Slot& slot=buffers.slots[next++%depth];
        if(cancel && cancel->load(std::memory_order_relaxed))return false;
        if(slot.busy && !retrieve(slot))return false;
    }
    local.totalMs=now()-start;
    if(stats)*stats=local;
    return true;
} catch(...){return false;}

// The whole output in one piece; nothing is published on failure.
template<class T>
bool Freeze::whole(Size s,Bayer phase,Scale scale,const Alignment& a,std::vector<T>& output,
                   const std::atomic<bool>* cancel,FreezeStats* stats) try {
    const auto out=outputSize(s,scale);
    if(!out.w || int64_t(out.w)*out.h>maxOutputPixels)return false;
    std::vector<T> candidate(size_t(out.w)*out.h);
    const auto copy=[&](int x,int y,int w,int h,const T* tile){
        for(int j=0;j<h;j++)std::copy_n(tile+size_t(j)*w,w,candidate.data()+size_t(y+j)*out.w+x);
        return true;
    };
    if(!run<T>(s,phase,scale,a,copy,cancel,stats))return false;
    output.swap(candidate);
    return true;
} catch(...){return false;}

bool Freeze::render(Size s,Bayer phase,Scale scale,const Alignment& a,std::vector<std::array<float,4>>& output,
                    const std::atomic<bool>* cancel,FreezeStats* stats) {
    return whole(s,phase,scale,a,output,cancel,stats);
}
bool Freeze::renderTiles(Size s,Bayer phase,Scale scale,const Alignment& a,const Sink<std::array<float,4>>& sink,
                         const std::atomic<bool>* cancel,FreezeStats* stats) {
    return sink && run<std::array<float,4>>(s,phase,scale,a,sink,cancel,stats);
}
bool Freeze::renderCfa(Size s,Bayer phase,Scale scale,const Alignment& a,std::vector<float>& output,
                       const std::atomic<bool>* cancel,FreezeStats* stats) {
    return whole(s,phase,scale,a,output,cancel,stats);
}
}
