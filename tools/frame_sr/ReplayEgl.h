#include "HostGL.h"
extern "C" {
void* eglGetDisplay(void*);
unsigned eglInitialize(void*,int*,int*);
unsigned eglChooseConfig(void*,const int*,void**,int,int*);
void* eglCreateContext(void*,void*,void*,const int*);
unsigned eglMakeCurrent(void*,void*,void*,void*);
unsigned eglDestroyContext(void*,void*);
unsigned eglTerminate(void*);
}
struct ReplayEgl {
    void* d=eglGetDisplay(nullptr);
    void* ctx=nullptr;
    bool start(){
        if(!d || !eglInitialize(d,nullptr,nullptr))return false;
        int attrs[]={0x3040,64,0x3033,1,0x3038},n=0;
        void* config=nullptr;
        if(!eglChooseConfig(d,attrs,&config,1,&n)||n!=1)return false;
        int version[]={0x3098,3,0x3038};
        ctx=eglCreateContext(d,config,nullptr,version);
        return ctx && eglMakeCurrent(d,nullptr,nullptr,ctx);
    }
    ~ReplayEgl(){
        if(ctx){eglMakeCurrent(d,nullptr,nullptr,nullptr);eglDestroyContext(d,ctx);}
        if(d)eglTerminate(d);
    }
};
