#include <sys/resource.h>
#include "Stream.h"
#include <chrono>
#include <fstream>
#include <iostream>
#include <string>
#include <unistd.h>
using namespace rawr::mfsr;
long rss() {
    long total=0,pages=0;
    std::ifstream("/proc/self/statm")>>total>>pages;
    return pages*sysconf(_SC_PAGESIZE);
}
int measureBurst(PyramidBackend* device){
    Size s{4000,4000};
    CaptureOptions options{32}; options.device=device;
    Collector c(s,Bayer::RGGB,options);
    std::weak_ptr<const std::vector<float>> weak;
    std::cout<<"start "<<rss()<<std::endl;
    for(int i=0;i<32;++i) {
        auto a=std::make_shared<std::vector<float>>(16000000);
        uint32_t v=13;
        for(float& x:*a) { v=v*1664525u+1013904223u; x=float(v>>16)/65536; }
        weak=a;
        auto result=c.offer(i,i*125,std::move(a));
        std::cout<<i+1<<" frames "<<rss()<<" reject "<<int(result)<<std::endl;
        if(result!=Reject::None) return 1;
    }
    using Clock=std::chrono::steady_clock;
    Clock::time_point last;
    bool ok=streamRows(c.take(),s,Bayer::RGGB,Scale::Double,Blend::Freeze,.004f,
        [&](int y,std::span<const Pixel> row) {
            if(row.size()!=8000) std::abort();
            last=Clock::now();
            return y<1;
        });
    auto ms=std::chrono::duration<double,std::milli>(Clock::now()-last).count();
    rusage usage{}; getrusage(RUSAGE_SELF,&usage); std::cout<<"peak bytes "<<usage.ru_maxrss*1024L<<std::endl;
    std::cout<<"after "<<rss()<<" release ms "<<ms<<std::endl;
    return ok || !weak.expired() || last==Clock::time_point{};
}
#ifndef COMPUTE_STRESS
int main(){return measureBurst(nullptr);}
#endif
