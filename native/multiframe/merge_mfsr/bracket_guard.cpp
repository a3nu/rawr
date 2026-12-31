#include "Bracket.h"
#include <stdexcept>
#include <limits>
using namespace rawr::mfsr;
void check(bool ok){ if(!ok) throw std::runtime_error("bracket guard failed"); }
int main(){
    Size s{64,64};
    std::vector<float> left(4096,1.4f),right=left;
    double profile[]={.00001,1e-7,.00001,1e-7,.00001,1e-7,.00001,1e-7};
    Companion pair[]={{Frame{left},.5f},{Frame{right},.5f}};
    for(auto& c:pair) c.frame.noise=Noise::fromProfile(100,profile,2);
    std::vector<Pixel> row(64);
    Corrections edits;
    auto run=[&](float value,Blend mode=Blend::Freeze,float support=10){
        for(auto& p:row) p={{value,value,value},support};
        bool ok=supplement(s,Bayer::RGGB,Scale::Native,mode,32,row,pair,edits);
        check(ok==(mode==Blend::Freeze));
        check(row[0].linear[0]==value);
        return row[32].linear[0];
    };
    check(std::abs(run(1)-1.4f)<.0001f && edits.highlights>0);
    check(run(.4f)==.4f && run(1,Blend::Remove)==1 && run(1,Blend::Blur)==1);
    check(run(1,Blend::Freeze,2)==1);
    pair[1].frame.quality=0;
    check(run(1)==1);
    pair[1].frame.quality=1;
    for(float v:{1.8f,2.f,std::numeric_limits<float>::quiet_NaN()}){
        std::fill(right.begin(),right.end(),v);
        check(run(1)==1);
    }
    for(auto& c:pair){ c.ratio=2; c.frame.noise=Noise::fromProfile(100,profile,.5); }
    std::fill(left.begin(),left.end(),.031f);
    std::fill(right.begin(),right.end(),.031f);
    check(run(.035f)<.035f && edits.shadows>0);
    check(run(.12f)==.12f && edits.shadows==0);
}
