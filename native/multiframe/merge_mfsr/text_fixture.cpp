#include "Reference.h"
#include <cstdio>
#include <stdexcept>
using namespace rawr::mfsr;
int main(int argc, char** argv){
    std::FILE* offsets = argc>=2 ? std::fopen(argv[1],"rb") : nullptr;
    if(argc>3 || (argc>=2 && !offsets)) return 5;
    constexpr Size s{96,64};
    float key[2];
    while(std::fread(key,sizeof key,1,stdin)==1){
        double a=key[0]/4e6, coeff[]={1.1*a,9*1.21*a*a,a,9*a*a,a,9*a*a,1.25*a,9*1.5625*a*a};
        std::vector<float> raw(12*s.w*s.h);
        if(std::fread(raw.data(),sizeof(float),raw.size(),stdin)!=raw.size()) return 2;
        std::vector<Frame> frames;
        for(int i=0;i<12;++i){
            Frame f{{raw.data()+i*s.w*s.h,s.w*s.h}};
            f.noise=Noise::fromProfile(int(key[0]),coeff);
            frames.push_back(f);
        }
        Alignment aligned;
        if(!alignBurst(s,Bayer::RGGB,frames,aligned,0,{key[1],1,{4080,3060}})) return 3;
        if(offsets) for(auto& frame:aligned.frames){
            if(argc==3){
                if(frame.mesh.residual.empty()) frame.mesh={3,2,std::vector<Offset>(6)};
                if(frame.mesh.columns!=3 || frame.mesh.rows!=2) return 7;
                for(auto& node:frame.mesh.residual){
                    float delta[2];
                    if(std::fread(delta,sizeof(float),2,offsets)!=2) return 8;
                    node.x+=delta[0];
                    node.y+=delta[1];
                }
                continue;
            }
            float d[2];
            if(std::fread(d,sizeof(float),2,offsets)!=2) return 6;
            frame.dx+=d[0];
            frame.dy+=d[1];
        }
        for(auto& f:aligned.frames) for(int y=0;y<s.h;++y) for(int x=0;x<s.w;++x){
            auto m=f.mesh.at(x,y);
            float v[]={f.dx+m.x,f.dy+m.y,f.quality};
            std::fwrite(v,sizeof v,1,stdout);
        }
        for(auto scale:{Scale::OneAndHalf,Scale::Double}){
            int z=scale==Scale::Double?4:3;
            std::vector<Pixel> row(48*z);
            for(int j=10*z;j<22*z;++j){
                if(!reconstructRow(s,Bayer::RGGB,aligned.frames,scale,Blend::Freeze,.004f,j,row,0)) return 4;
                for(auto& p:row) std::fwrite(p.linear.data(),sizeof(float),3,stdout);
            }
        }
    }
}
