#include "Spectral.h"
#include <cstdio>
#include <stdexcept>
using namespace rawr::mfsr;
int main(){
    std::vector<float> input(5+12*(50+160*128)+3*4*192*6+4);
    while(auto count=std::fread(input.data(),sizeof(float),input.size(),stdin)){
        if(count!=input.size()) throw std::runtime_error("record");
        double output[3][4][192]{};
        for(int patch=0;patch<24;++patch){
            std::vector<Frame> frames;
            auto p=input.data()+5;
            for(int i=0;i<12;++i){
                Frame f{{p+50,160*128},p[2+2*patch],p[3+2*patch],p[0]};
                f.noise.iso=int(input[3]);
                f.noise.shot.fill(input[3]/4000000.f);
                f.noise.read.fill(9*f.noise.shot[1]*f.noise.shot[1]);
                frames.push_back(f);
                p+=50+160*128;
            }
            int b=patch/8,a=patch%8;
            SpectralTile tile;
            spectralTile({160,128},frames,38+12*a,b==0?26:b==1?98:64,tile);
            for(int j=0;j<4;++j) for(int i=0;i<24;++i){
                auto q=p+6*((b*4+j)*192+a*24+i);
                output[b][j][a*24+i]=tile.correction(i,j+12,(q[0]+2.*q[1]+q[2])*.25);
            }
        }
        if(std::fwrite(output,sizeof output,1,stdout)!=1) return 1;
    }
}
