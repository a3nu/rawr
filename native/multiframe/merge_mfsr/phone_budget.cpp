#include "Reference.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <chrono>
#include <iostream>
#include <sys/resource.h>
#include <thread>
using namespace rawr::mfsr;
int main(){
    constexpr Size sensor{4080,3060}, crop{2040,1530};
    constexpr int workers=6;
    using Clock=std::chrono::steady_clock;
    std::vector<std::vector<float>> buffers(12);
    std::vector<Frame> frames;
    auto start=Clock::now();
    for(int i=0;i<12;++i){
        auto& a=buffers[i];
        a.resize(sensor.w*sensor.h);
        std::vector<float> x1(sensor.w),x2(sensor.w),y1(sensor.h),y2(sensor.h);
        for(int x=0;x<sensor.w;++x){double u=x+(i%4)*.25;x1[x]=std::sin(.14*u+.00001*u*u);x2[x]=std::cos(.042*u);}
        for(int y=0;y<sensor.h;++y){double v=y+(i/4)/3.;y1[y]=std::cos(.17*v+.00001*v*v);y2[y]=std::sin(.065*v);}
        for(int y=0;y<sensor.h;++y) for(int x=0;x<sensor.w;++x)
            a[y*sensor.w+x]=.42f+.2f*x1[x]*y1[y]+.07f*x2[x]+.05f*y2[y];
    }
    auto capture=Clock::now();
    for(auto& a:buffers){
        for(int y=0;y<crop.h;++y)
            std::copy_n(a.data()+(y+764)*sensor.w+1020,crop.w,a.data()+y*crop.w);
        a.resize(crop.w*crop.h);
        Frame frame{{a.data(),a.size()}};
        double coeff[]={.0002,1e-6,.0002,1e-6,.0002,1e-6,.0002,1e-6};
        frame.noise=Noise::fromProfile(800,coeff);
        frames.push_back(frame);
    }
    Alignment aligned;
    if(!alignBurst(crop,Bayer::RGGB,frames,aligned,0,{230,1,sensor}))return 1;
    auto begin=Clock::now();
    auto decision=assess(aligned,Scale::Double);
    std::cout<<"usable "<<decision.usable<<" coverage "<<decision.coverage<<" input_ms "
             <<std::chrono::duration<double,std::milli>(capture-start).count()<<" crop_align_ms "
             <<std::chrono::duration<double,std::milli>(begin-capture).count()<<std::endl;
    if(decision.scale!=Scale::Double || decision.usable<8) return 2;
    std::vector<uint16_t> output(sensor.w*sensor.h*3);
    std::atomic<int> next{0};
    auto work=[&](){
        std::vector<Pixel> line(sensor.w);
        for(int y;(y=next.fetch_add(1))<sensor.h;){
            if(!reconstructRow(crop,Bayer::RGGB,aligned.frames,Scale::Double,Blend::Freeze,.004f,y,line,aligned.anchor))std::abort();
            for(int x=0;x<sensor.w;++x)for(int c=0;c<3;++c)
                output[(y*sensor.w+x)*3+c]=uint16_t(std::clamp(line[x].linear[c],0.f,1.f)*65535+.5f);
        }
    };
    std::vector<std::thread> threads;
    for(int i=0;i<workers;i++)threads.emplace_back(work);
    for(auto& t:threads)t.join();
    auto end=Clock::now();
    rusage r{};getrusage(RUSAGE_SELF,&r);
    uint64_t sum=0;for(auto v:output)sum+=v;
    std::cout<<"workers "<<workers<<" pixels "<<output.size()/3<<" merge_ms "
             <<std::chrono::duration<double,std::milli>(end-begin).count()<<" peak_KiB "<<r.ru_maxrss
             <<" sum "<<sum<<std::endl;
    return sum==0;
}
