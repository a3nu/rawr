#include "BurstFixture.h"
#include "Collector.h"
namespace {
void replay(int seed,int mm,int iso){
    int t=mm>=170?16:8;
    std::vector<std::vector<float>> raw;
    std::vector<Frame> frames; std::vector<Offset> pos;
    simulate(seed,mm,t,iso,32,raw,frames,pos);
    for(bool adaptive:{false,true}){
        CaptureOptions opt{32};
        opt.geometry={float(mm),1,{4080,3060}};
        opt.exposureMs=1000/t;
        opt.adaptive=adaptive;
        Collector c(s,Bayer::RGGB,opt);
        for(int i=0;i<32 && c.progress().end==End::Running;++i)
            c.offer(i,(i+1)*(opt.exposureMs+3),std::make_shared<std::vector<float>>(raw[i]),frames[i].noise);
        auto p=c.progress();
        if(!p.mergeable()) throw std::runtime_error("insufficient frames");
        auto batch=c.take();
        auto& a=batch.alignment;
        double texture=0,flat=0;
        int nt=0,nf=0;
        Z high{},alias{};
        auto w=chart[8];
        std::vector<Pixel> row(320);
        for(int y:{52,53,196,197,126,127}){
            if(!reconstructRow(s,Bayer::RGGB,a.frames,Scale::Double,Blend::Freeze,.004f,y,row,a.anchor))
                throw std::runtime_error("merge");
            for(int x=64;x<256;++x){
                auto rgb=row[x].linear;
                double l=(rgb[0]+2.*rgb[1]+rgb[2])*.25;
                if(y==126 || y==127){ flat+=std::pow(l-.12,2); ++nf; continue; }
                double u=x*.5-.25,v=y*.5-.25;
                for(int k=0;k<3;++k) texture+=std::pow(rgb[k]-reference(u,v,k,2),2);
                Z z=(l-.5)*std::polar(1.,-tau*(w.x*u+w.y*v)/96-w.phase);
                high+=z; alias+=z*std::polar(1.,tau*u); ++nt;
            }
        }
        bool pass=2*std::abs(high)>=.15*nt*w.amp*aperture(w,1) && std::abs(high)>=2*std::abs(alias) && std::abs(std::arg(high))<=tau/18;
        std::printf("%d,%d,%d,%d,%d,%zu,%zu,%.9f,%.9f,%d\n",seed,mm,t,iso,adaptive,p.tried,p.kept,std::sqrt(texture/(3*nt)),std::sqrt(flat/nf),pass);
    }
}
}
int main(int argc,char** argv){
    std::puts("seed,mm,shutter,iso,adaptive,tried,kept,texture,flat,pass");
    for(int seed:{0,1,12,13}) if(argc==1 || seed==std::stoi(argv[1]))
        for(int mm:{14,35,230,460}) for(int iso:{100,1600,6400,12800}) replay(seed,mm,iso);
}
