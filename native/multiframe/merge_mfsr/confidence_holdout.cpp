#include "BurstFixture.h"
#include "Confidence.h"
int main(){
    std::puts("seed,mm,shutter,iso,n,old,gap,detail,contrast,eligible,fine,pass");
    for(auto& w:chart){w.phase+=.327*w.x; w.y*=-.54;}
    chart[8]={56,16,.061,1.4,0};
    for(int seed:{4,5}) for(int mm:{35,170,230,460}) for(int t:{8,4})
        for(int iso:{100,1600,6400,12800}) for(int n:{8,12}){
            std::vector<std::vector<float>> raw; std::vector<Frame> frames; std::vector<Offset> pos;
            simulate(seed,mm,t,iso,n,raw,frames,pos);
            Alignment a;
            if(!alignBurst(s,Bayer::RGGB,frames,a,0,{float(mm),1,{4080,3060}})) throw std::runtime_error("align");
            auto global=assess(a,Scale::Double);
            auto e=inspectPatch(s,Bayer::RGGB,a,80,26);
            std::vector<Pixel> row(2*s.w);
            Z high{},alias{};
            int count=0;
            auto w=chart[8];
            for(int y:{52,53,54,55,196,197,198,199}){
                if(!reconstructRow(s,Bayer::RGGB,a.frames,Scale::Double,Blend::Freeze,.004f,y,row,a.anchor,
                    Pooling::TextureTrial)) throw std::runtime_error("row");
                for(int x=64;x<256;++x){
                    auto v=row[x].linear;
                    double u=(x+.5)*.5-.5;
                    Z p=((v[0]+2.*v[1]+v[2])*.25-.5)*std::polar(1.,-tau*(w.x*u+w.y*((y+.5)*.5-.5))/96-w.phase);
                    high+=p; alias+=p*std::polar(1.,tau*u); ++count;
                }
            }
            bool ok=2*std::abs(high)/(count*w.amp*aperture(w,1))>=.15 &&
                std::abs(high)>=2*std::abs(alias) && std::abs(std::arg(high))<=tau/18;
            std::printf("%d,%d,%d,%d,%d,%d,%.5f,%.6f,%.6f,%d,%d,%d\n",seed,mm,t,iso,n,int(global.scale),
                e.greenGap,e.detail,e.contrast,e.eligible,e.fine(),ok);
        }
}
