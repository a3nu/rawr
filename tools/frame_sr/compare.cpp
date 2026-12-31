#include "Reference.h"
#include <ctime>
#include <cstdio>
#include <random>
#include <stdexcept>
namespace rawr::mfsr {
bool oldRow(Size,Bayer,std::span<const Frame>,Scale,Blend,float,int,std::span<Pixel>,size_t,Pooling);
}
using namespace rawr::mfsr;
int main(){
    Size s{96,64};
    std::mt19937 rng(183);
    std::vector<std::vector<float>> raw(32,std::vector<float>(s.w*s.h));
    std::vector<Frame> burst;
    for(auto& data:raw){
        for(auto& v:data)v=.35f+.2f*std::generate_canonical<float,24>(rng);
        Frame f{data};
        f.dx=(int(rng()%200)-100)*.01f;
        f.dy=(int(rng()%200)-100)*.01f;
        f.noise.iso=800;f.noise.shot.fill(.0002f);f.noise.read.fill(.000001f);
        burst.push_back(f);
    }
    burst.front().dx=burst.front().dy=0;
    burst[4].quality=0;
    double times[2]={};
    int checked=0;
    for(auto n:{12,30,32}) for(int c=0;c<4;++c) for(int k=0;k<3;++k){
        auto out=outputSize(s,Scale(k));
        std::vector<Pixel> rows[2]={std::vector<Pixel>(out.w),std::vector<Pixel>(out.w)};
        for(int y:{0,out.h/3,out.h/2,out.h-1}){
            for(int j=0;j<2;++j){
                int b=(j+c+k)%2;
                auto start=std::clock();
                if(!(b?reconstructRow:oldRow)(s,Bayer(c),std::span<const Frame>(burst.data(),n),
                    Scale(k),Blend::Freeze,.004f,y,rows[b],0,Pooling::Adaptive))throw std::runtime_error("row");
                times[b]+=double(std::clock()-start)/CLOCKS_PER_SEC;
            }
            for(int i=0;i<out.w;++i){
                auto& a=rows[0][i];auto& b=rows[1][i];
                if(a.linear!=b.linear||a.support!=b.support||a.diversity!=b.diversity||a.uncertain!=b.uncertain)
                    throw std::runtime_error("mismatch");
                ++checked;
            }
        }
    }
    std::printf("PASS %d pixels, baseline %.4f s, candidate %.4f s, CPU ratio %.3fx\n",checked,times[0],times[1],times[0]/times[1]);
}
