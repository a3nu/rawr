#include "BurstFixture.h"
#include "Confidence.h"
int main(){
    {
        std::vector<float> flat(s.w*s.h,.2f);
        Alignment a;
        for(int i=0;i<8;++i) a.frames.push_back(Frame{flat});
        if(inspectPatch(s,Bayer::RGGB,a,80,64).usable) throw std::runtime_error("missing profile");
        double pairs[]={.001,.00001,.001,.00001,.001,.00001,.001,.00001};
        for(auto& f:a.frames) f.noise=Noise::fromProfile(800,pairs);
        for(auto phase:{Bayer::RGGB,Bayer::GRBG,Bayer::GBRG,Bayer::BGGR}){
            auto e=inspectPatch(s,phase,a,80,64);
            if(e.usable!=8 || e.sampled || e.textured || e.fine()) throw std::runtime_error("flat repeated");
            if(inspectPatch(s,phase,a,1,1).eligible) throw std::runtime_error("border");
        }
    }
    std::puts("seed,mm,shutter,iso,n,coverage,old,usable,effective,gap,detail,contrast,spread,sampled,textured,eligible,flat");
    for(int seed=0;seed<4;++seed) {
        if(seed==2) for(auto& w:chart){w.phase+=.413*w.x; w.y*=-.81;}
        for(int mm:{35,170,230,460}) for(int t:{8,4}) for(int iso:{100,1600,6400,12800}) for(int n:{8,12}){
            std::vector<std::vector<float>> raw; std::vector<Frame> frames; std::vector<Offset> pos;
            simulate(seed,mm,t,iso,n,raw,frames,pos);
            Alignment a;
            if(!alignBurst(s,Bayer::RGGB,frames,a,0,{float(mm),1,{4080,3060}})) throw std::runtime_error("align");
            auto global=assess(a,Scale::Double);
            auto e=inspectPatch(s,Bayer::RGGB,a,80,26);
            auto smooth=inspectPatch(s,Bayer::RGGB,a,80,64);
            std::printf("%d,%d,%d,%d,%d,%.5f,%d,%d,%.4f,%.5f,%.6f,%.6f,%.6f,%d,%d,%d,%d\n",
                seed,mm,t,iso,n,global.coverage,int(global.scale),e.usable,e.effective,e.greenGap,e.detail,e.contrast,
                e.flowSpread,e.sampled,e.textured,e.eligible,smooth.eligible);
        }
    }
}
