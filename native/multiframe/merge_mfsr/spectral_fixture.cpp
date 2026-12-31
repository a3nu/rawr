#include "BurstFixture.h"
namespace {
void emit(float v){if(std::fwrite(&v,sizeof v,1,stdout)!=1) throw std::runtime_error("write");}
void run(int seed,int mm,int t,int iso,int scene){
    chart[8]=scene==1?Wave{52,-21,.055,.88,0}:Wave{58,9,.074,2.71,0};
    if(scene==5) chart[8]={51,35,.058,1.29,0};
    if(scene==6) chart[8]={62,-8,.009,2.1,0};
    if(scene==7) chart[8]={54,19,.062,1.4,0};
    if(scene==2) chart[8].amp=0;
    if(scene==3) chart[8]={55,12,.066,1.4,1.7};
    std::vector<std::vector<float>> raw; std::vector<Frame> frames; std::vector<Offset> pos;
    if(scene==6) for(int j=0;j<8;++j) chart[j].amp*=.045;
    if(scene==7) for(int j=0;j<8;++j) chart[j].phase+=.2;
     simulate(seed,scene==9?0:mm,t,iso,12,raw,frames,pos);
    if(scene==8) for(int i=0;i<12;++i)
        for(int y=0;y<s.h;++y) for(int x=0;x<s.w;++x) {
            if(std::abs(y-64-pos[i].y)<16)
                raw[i][y*s.w+x]+=.38f*std::clamp(x-pos[i].x-79.5f,0.f,1.f);
        }
    if(scene==4) for(int i=0;i<12;++i)
        for(int y=0;y<s.h;++y) for(int x=0;x<s.w;++x)
            if(std::abs(y-64-pos[i].y)<14 && std::abs(x-pos[i].x-55-4*i)<8)
                raw[i][y*s.w+x]+=.5f;
    Alignment a;
    if(!alignBurst(s,Bayer::RGGB,frames,a,0,{float(mm),1,{4080,3060}})) throw std::runtime_error("alignment");
    for(int v:{seed,mm,t,iso,scene}) emit(v);
    for(auto& f:a.frames){
        emit(f.quality); emit(f.sharpness);
        for(int y:{26,98,64}) for(int x=38;x<128;x+=12){
            auto m=f.mesh.at(x,y);
            emit(f.dx+m.x); emit(f.dy+m.y);
        }
        if(std::fwrite(f.raw.data(),sizeof(float),f.raw.size(),stdout)!=f.raw.size()) throw std::runtime_error("write");
    }
    std::vector<Pixel> row(320);
    for(int cy:{26,98,64}) for(int y=2*cy;y<2*cy+4;++y){
        if(!reconstructRow(s,Bayer::RGGB,a.frames,Scale::Double,Blend::Freeze,.004f,y,row,a.anchor)) throw std::runtime_error("row");
        for(int x=64;x<256;++x){
            double u=(x+.5)/2-.5,v=(y+.5)/2-.5;
            for(float q:row[x].linear) emit(q);
            for(int c=0;c<3;++c) emit(cy==64 && scene==8?.12+.38*std::clamp(2*(u-79.75),0.,1.):cy==64?.12+(scene==4 && u>=47.5 && u<62.5?.5:0):reference(u,v,c,2));
        }
    }
    for(double v:{chart[8].x,chart[8].y,chart[8].phase,chart[8].amp*aperture(chart[8],1)}) emit(v);
    if(scene==7) for(int j=0;j<8;++j) chart[j].phase-=.2;
    if(scene==6) for(int j=0;j<8;++j) chart[j].amp/=.045;
}
}
int main(int argc,char** argv){
    if(argc!=2) return 1;
    int scene=std::stoi(argv[1]);
    for(int seed:{0,1,6,7,10,11}) for(int mm:{35,170,230,460}) for(int t:{8,4}) for(int iso:{100,1600,6400,12800})
        if(scene==0?seed<2:scene>=5?seed>=10:seed==6 || seed==7) run(seed,mm,t,iso,scene);
}
