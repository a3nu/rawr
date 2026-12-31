#include "Spectral.h"
#include <algorithm>
#include <complex>
#include <numbers>
namespace rawr::mfsr {
namespace {
using C=std::complex<double>;
constexpr double tau=2*std::numbers::pi;
C wave(double x){return std::polar(1.,tau*x);}
double clip(double v){return std::clamp(v,0.,1.);}
double window(double x){return .5+.5*std::cos(tau*x/24);}
struct Sample {
    double dx,dy,variance;
    int index;
    C obs[24][24]{};
};
struct Transform {
    C forward[24][24],reverse[24][48];
    Transform(){
        for(int k=0;k<24;++k){
            for(int x=0;x<24;++x) forward[k][x]=wave(-(k-12)*(x-12)/24.);
            for(int x=0;x<48;++x) reverse[k][x]=wave((k-12)*x/48.);
        }
    }
};
const Transform table;
// Solve (H* H + ridge I) L = H* for all columns simultaneously.
struct Fit {
    C weight[4][maxFrames]{},gram[4][4]{};
    double noise[4]{};
    void init(const std::vector<Sample>& p,int sx,int sy,int half){
        C a[4][4]{};
        for(size_t i=0;i<p.size();++i){
            if(half>=0 && p[i].index%2!=half) continue;
            for(int k=0;k<4;++k)
                weight[k][i]=wave((k&1?sx*p[i].dx:0)+(k&2?sy*p[i].dy:0));
            for(int k=0;k<4;++k) for(int j=0;j<4;++j)
                a[k][j]+=weight[k][i]*std::conj(weight[j][i]);
        }
        for(int k=0;k<4;++k){
            for(int j=0;j<4;++j) gram[k][j]=a[k][j]/double(p.size());
            a[k][k]+=.55;
        }
        for(int k=0;k<4;++k){
            C inv=1./a[k][k];
            for(C& z:a[k]) z*=inv;
            for(C& z:weight[k]) z*=inv;
            for(int j=0;j<4;++j) if(j!=k){
                C f=a[j][k];
                for(int l=0;l<4;++l) a[j][l]-=f*a[k][l];
                for(size_t i=0;i<p.size();++i) weight[j][i]-=f*weight[k][i];
            }
        }
        for(int k=0;k<4;++k) for(size_t i=0;i<p.size();++i)
            noise[k]+=81*p[i].variance*std::norm(weight[k][i]);
    }
};
}
bool spectralTile(Size s,std::span<const Frame> frames,int x,int y,SpectralTile& tile){
    tile={};
    if(s.w<24 || s.h<24 || int64_t(s.w)*s.h>16000000 || x<12 || y<12 ||
       x>s.w-12 || y>s.h-12 || frames.size()<minFrames || frames.size()>maxFrames) return false;
    std::vector<Sample> p;
    p.reserve(frames.size());
    std::vector<double> contrast;
    double drift=0,anchor=0,mean=0,ax=0,ay=0,dx=0,dy=0;
    C vx{},vy{};
    for(size_t i=0;i<frames.size();++i){
        auto& f=frames[i];
        auto m=f.mesh.at(x,y);
        double u=f.dx+m.x,v=f.dy+m.y;
        if(!(f.quality>0 && std::abs(u)<s.w && std::abs(v)<s.h)){
            if(!i) return false;
            continue;
        }
        if(f.raw.size()!=size_t(s.w)*s.h || !f.noise.iso) return false;
        int l=x+int(std::nearbyint(u)),t=y+int(std::nearbyint(v));
        if(l<12 || t<12 || l>s.w-12 || t>s.h-12){
            if(!i) return false;
            continue;
        }
        auto& b=p.emplace_back();
        b.index=int(i); b.dx=u-(l-x); b.dy=v-(t-y);
        double z[24][24],avg=0,moment=0,h=0,g=0,power=0;
        for(int j=0;j<24;++j) for(int k=0;k<24;++k){
            double q=f.raw[(t+j-12)*s.w+l+k-12];
            if(!std::isfinite(q)) return false;
            z[j][k]=q;
            double w=window(k-12)*window(j-12);
            avg+=w*q; h+=q*w*(k-12); g+=q*w*(j-12); moment+=w*(k-12)*(k-12);
        }
        avg/=144;
        if(!i) anchor=avg;
        drift=std::max(drift,std::abs(avg-anchor));
        mean+=avg; ax+=h/moment; ay+=g/moment;
        dx+=b.dx; dy+=b.dy; vx+=wave(b.dx); vy+=wave(b.dy);
        // Match the fixture profile, using normalized green-site coefficients.
        b.variance=1.09*f.noise.shot[1]*std::max(.01,avg)+11./9*f.noise.read[1];
        if(!(b.variance>0 && std::isfinite(b.variance))) return false;
        C tmp[24][24]{};
        for(int j=0;j<24;++j) for(int k=0;k<24;++k){
            double q=z[j][k]-avg;
            power+=q*q;
            q*=window(k-12)*window(j-12);
            for(int a=0;a<24;++a) tmp[j][a]+=q*table.forward[a][k];
        }
        contrast.push_back(power/(576*b.variance)-1);
        for(int j=0;j<24;++j) for(int k=0;k<24;++k){
            for(int a=0;a<24;++a) b.obs[j][k]+=tmp[a][k]*table.forward[j][a];
            b.obs[j][k]*=wave(((k-12)*b.dx+(j-12)*b.dy)/24);
        }
    }
    if(p.size()<6) return false;
    double n=p.size();
    std::sort(contrast.begin(),contrast.end());
    double live=.5*(contrast[p.size()/2]+contrast[(p.size()-1)/2]);
    double gate=clip((live-.35)/1.5)*clip((.05-drift)/.025)*
                clip((.92-std::max(std::abs(vx),std::abs(vy))/n)/.2);
    tile.flat=.5*clip((.22-live)/.16)*clip((.015-drift)/.01);
    ax/=n; ay/=n;
    C field[48][48]{},tmp[48][24]{};
    if(gate>0) for(int sx:{-1,1}) for(int sy:{-1,1}){
        Fit fit[3];
        for(int a=0;a<3;++a) fit[a].init(p,sx,sy,a-1);
        for(int j=0;j<12;++j) for(int i=0;i<12;++i){
            int x0=sx>0?i-12:i,y0=sy>0?j-12:j;
            C signal[4]{};
            for(int k=0;k<4;++k){
                C z[3]{};
                for(int a=0;a<3;++a) for(size_t l=0;l<p.size();++l)
                    z[a]+=fit[a].weight[k][l]*p[l].obs[y0+12][x0+12];
                double stable=clip(2*std::real(z[1]*std::conj(z[2]))/(std::norm(z[1])+std::norm(z[2])+1e-15));
                signal[k]=z[0]*stable*clip(1-2.5*fit[0].noise[k]/(std::norm(z[0])+1e-15));
            }
            for(int k=0;k<4;++k){
                int a=x0+(k&1?24*sx:0),b=y0+(k&2?24*sy:0);
                C q=signal[k];
                for(int l=0;l<4;++l) if(l!=k) q-=.70*fit[0].gram[k][l]*signal[l];
                double r=std::hypot(a,b)/24;
                field[(b+48)%48][(a+48)%48]=q*clip((r-.22)/.20)*clip((.82-r)/.14)*wave(-(a+b)/96.);
            }
        }
    }
    if(gate>0) for(int j=0;j<48;++j) for(int i=0;i<24;++i)
        for(int k=0;k<48;++k) tmp[j][i]+=field[j][k]*table.reverse[i][k];
    for(int j=0;j<24;++j) for(int i=0;i<24;++i){
        double u=i*.5-6.25,v=j*.5-6.25;
        C q{};
        if(gate>0) for(int k=0;k<48;++k) q+=tmp[k][i]*table.reverse[j][k];
        tile.add[j][i]=tile.flat*((mean+ax*dx+ay*dy)/n+ax*u+ay*v)+
            .65*gate*q.real()/(576*window(u)*window(v));
    }
    return true;
}
}
