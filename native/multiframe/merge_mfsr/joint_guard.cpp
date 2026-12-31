// Isolate reconstruction from registration with exact subpixel motion.
// One 0.25 cycle/pixel low-contrast grating and one moving foreground.
#include "Reference.h"
#include <cmath>
#include <cstdio>
#include <string_view>
#include <random>
#include <stdexcept>
using namespace rawr::mfsr;
int main(int argc,char** argv){
    const bool compare=argc==2 && std::string_view(argv[1])=="--texture";
    constexpr Size s{144,96};
    constexpr double tau=6.283185307179586;
    std::puts("seed,colour,iso,amplitude,blend,adaptive,contrast,background_error,anchor_error");
    for(int seed:{592,1053,7087}) for(int colour:{0,1}) for(int iso:{100,1600,6400,12800}) for(double amp:{.003,.012,.05}) {
        std::mt19937 gen(seed);
        std::uniform_real_distribution<float> shift(-1,1);
        std::normal_distribution<double> normal;
        double shot=iso/4000000.;
        double params[8];
        for(int k=0;k<4;++k){params[2*k]=shot;params[2*k+1]=9*shot*shot;}
        auto noise=Noise::fromProfile(iso,params);
        std::vector<std::vector<float>> data(12,std::vector<float>(s.w*s.h));
        std::vector<Frame> frames;
        for(int i=0;i<12;++i){
            float dx=i?shift(gen):0,dy=i?shift(gen):0;
            for(int y=0;y<s.h;++y) for(int x=0;x<s.w;++x){
                double u=x-dx,v=y-dy;
                double sign=colour?1-((x&1)+(y&1)):1;
                double value=v<50?.24+sign*amp*std::cos(tau*u/4):.24;
                if(v>=55 && v<85 && u>=28+i*7 && u<44+i*7) value=.7;
                std::poisson_distribution<int> photons(value/shot);
                data[i][s.w*y+x]=photons(gen)*shot+3*shot*normal(gen);
            }
            frames.push_back(Frame{data[i],dx,dy}); frames.back().noise=noise;
        }
        for(auto blend:{Blend::Freeze,Blend::Remove,Blend::Blur}) {
            std::vector<Pixel> stored;
            for(auto pooling:{compare?Pooling::Adaptive:Pooling::Previous,compare?Pooling::TextureTrial:Pooling::Adaptive}) {
                std::vector<Pixel> row(2*s.w);
                int n=0,m=0,k=0,index=0;
                double corr=0,bg=0,fg=0;
                for(int y:{26,38,50,62,74,128,143,154}){
                    if(!reconstructRow(s,Bayer::RGGB,frames,Scale::Double,blend,.004f,y,row,0,pooling))
                        throw std::runtime_error("failed row");
                    for(int x=48;x<240;++x){
                        double u=(x+.5)/2-.5;
                        auto rgb=row[x].linear;
                        double l=(rgb[0]+2*rgb[1]+rgb[2])*.25;
                        if(y<100){corr+=(colour?(rgb[0]-rgb[2])*.5:l-.24)*std::cos(tau*u/4); ++n;}
                        else if(u>31 && u<41){fg+=std::abs(l-.7); ++k;}
                        else if(u>50){bg+=std::abs(l-.24); ++m;}
                        if(pooling==(compare?Pooling::Adaptive:Pooling::Previous)) stored.push_back(row[x]);
                        else if(blend==Blend::Blur && rgb!=stored[index++].linear)
                            throw std::runtime_error("blur changed");
                    }
                }
                std::printf("%d,%d,%d,%.3f,%d,%d,%.7f,%.7f,%.7f\n",seed,colour,iso,amp,int(blend),int(pooling),2*corr/n,bg/m,fg/k);
            }
        }
    }
}
