#include "BurstFixture.h"
#include "Spectral.h"
namespace {
void trial(int seed,int mm,int iso,int n){
    const int t=mm>=170?16:8;
    chart[8]=seed%2?Wave{53,19,.061,1.18,0}:Wave{59,-11,.058,2.04,0};
    if(seed==22) chart[8].amp=0;
    if(seed==23) chart[8].hue=1.6;
    std::vector<std::vector<float>> raw;
    std::vector<Frame> frames;
    std::vector<Offset> centres;
    simulate(seed,mm,t,iso,n+2,raw,frames,centres);
    Alignment a;
    if(!alignBurst(s,Bayer::RGGB,{frames.data(),size_t(n)},a,0,{float(mm),1,{4080,3060}}))
        throw std::runtime_error("alignment");
    SpectralTile tile;
    bool ok=spectralTile(s,a.frames,80,26,tile);
    double pred[2][24][24][3]{},err[2]{},loss[2]{};
    std::vector<Pixel> row(320);
    for(int y=0;y<24;++y){
        if(!reconstructRow(s,Bayer::RGGB,a.frames,Scale::Double,Blend::Freeze,.004f,y+40,row,a.anchor))
            throw std::runtime_error("row");
        for(int x=0;x<24;++x){
            auto rgb=row[148+x].linear;
            double delta=tile.correction(x,y,(rgb[0]+2.*rgb[1]+rgb[2])*.25);
            for(int c=0;c<3;++c) for(int h=0;h<2;++h){
                double v=pred[h][y][x][c]=rgb[c]+h*delta;
                err[h]+=std::pow(v-reference(73.75+.5*x,19.75+.5*y,c,2),2);
            }
        }
    }
    // Only the evaluator sees the two extra frames and their ideal shake paths.
    double px=5100.*mm/std::hypot(36.,24.)*145e-6;
    auto path=[&](int i){return Path(px,seed*.617+i*(1./t+.003),1./t,.93+seed*1.99,.35);};
    auto anchor=path(0);
    int count=0;
    for(int i=n;i<n+2;++i){
        auto p=path(i);
        for(int y=10;y<45;++y) for(int x=55;x<105;++x){
            double val[2]{};
            int c=(x&1)+(y&1),hits=0;
            for(int k=0;k<32;++k) for(double u:{-.25,.25}) for(double v:{-.25,.25}){
                double tx=2*(x+anchor.mx-p.x[k]+u-73.75),ty=2*(y+anchor.my-p.y[k]+v-19.75);
                if(tx<0 || ty<0 || tx>=23 || ty>=23) continue;
                int l=int(tx),j=int(ty);
                for(int h=0;h<2;++h){
                    auto line=[&](int r){return std::lerp(pred[h][r][l][c],pred[h][r][l+1][c],tx-l);};
                    val[h]+=std::lerp(line(j),line(j+1),ty-j);
                }
                ++hits;
            }
            if(hits!=128) continue;
            for(int h=0;h<2;++h) loss[h]+=std::pow(val[h]/128-raw[i][y*s.w+x],2);
            ++count;
        }
    }
    if(!count) throw std::runtime_error("no overlap");
    std::printf("%d,%d,%d,%d,%d,%d,%.9f,%.9f,%.9f,%.9f\n",seed,mm,iso,n,ok,count,
        std::sqrt(err[0]/1728),std::sqrt(err[1]/1728),std::sqrt(loss[0]/count),std::sqrt(loss[1]/count));
}
}
int main(int argc,char** argv){
    std::puts("seed,mm,iso,n,valid,samples,base,corrected,hold_base,hold_corrected");
    for(int seed:{20,21,22,23}) if(argc==1 || seed==std::stoi(argv[1]))
        for(int mm:{14,35,230,460}) for(int iso:{100,1600,6400,12800})
            for(int n:{12,32}) trial(seed,mm,iso,n);
}
