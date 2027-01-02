#include "Reference.h"
#include <algorithm>
#include <cmath>

namespace rawr::mfsr {
bool eligible(Size s) {
    const auto n = int64_t(s.w) * s.h;
    return s.w > 0 && s.h > 0 && n >= 8000000 && n <= 16000000;
}
Size outputSize(Size s, Scale scale) {
    if (s.w < 4 || s.h < 4 || s.w > 65536 || s.h > 65536) return {};
    switch (scale) {
        case Scale::Native: return s;
        case Scale::OneAndHalf: return {s.w * 3 / 2, s.h * 3 / 2};
        case Scale::Double: return {s.w * 2, s.h * 2};
    }
    return {};
}
namespace {
constexpr size_t limit = maxFrames;
struct Sample {
    RGB guide{}, sum{}, weight{}, wide{};
    float contrast2{},localSigma{},quality{},u{},v{},gx{},gy{},vote{};
};
// A broad guide for motion decisions, and a separate narrow gather of actual CFA samples.
// Never interpolate a frame to the output grid before accumulating its raw samples.
Sample gather(Size s, Bayer cfa, const Frame& f, float x, float y,bool adaptive) {
    Sample a{};
    const auto local = f.mesh.at(x,y);
    x += f.dx + local.x;
    y += f.dy + local.y;
    if (!std::isfinite(x) || !std::isfinite(y) || x < -.5f || y < -.5f || x > s.w-.5f || y > s.h-.5f || !f.quality) return a;
    RGB den{},wideDen{};
    const Reach reach=reachOf(cfa);
    int ix = int(std::floor(x)), iy = int(std::floor(y));
    a.u=x; a.v=y;
    const int side=reach.side,span=2*side+2;
    float wx[2*maxSide+2],wy[2*maxSide+2],bx[2*maxSide+2]{},by[2*maxSide+2]{};
    for(int k=0;k<span;++k) {
        float dx=x-(ix+k-side),dy=y-(iy+k-side);
        wx[k]=std::exp(-reach.broad*dx*dx);
        wy[k]=std::exp(-reach.broad*dy*dy);
        if(adaptive) { bx[k]=std::sqrt(wx[k]); by[k]=std::sqrt(wy[k]); }
    }
    // Interior hot path. Keep the same raster summation order and kernels.
    // Outside the central 8x8 square the narrow kernel is identically zero.
    if(adaptive && f.noise.iso && side==5 && ix>=5 && iy>=5 && ix+6<s.w && iy+6<s.h) {
        constexpr int rgb[] = {0,1,1,2};
        const int parity=((iy-5)&1)*2+((ix-5)&1);
        for(int j=0;j<12;++j){
            const auto* src=f.raw.data()+size_t(iy+j-5)*s.w+ix-5;
            const int base=parity^((j&1)*2)^int(cfa);
            float dy=y-(iy+j-5);
            #if defined(__GNUC__) && !defined(__clang__)
            #pragma GCC unroll 12
            #endif
            for(int i=0;i<12;++i){
                float v=src[i];
                if(!std::isfinite(v)) continue;
                int c=rgb[base^(i&1)];
                float dx=x-(ix+i-5), broad=wx[i]*wy[j], w=bx[i]*by[j];
                a.gx+=-dx*broad*v*reach.gradient;
                a.gy+=-dy*broad*v*reach.gradient;
                a.wide[c]+=w*v;
                wideDen[c]+=w;
                a.guide[c]+=broad*v;
                a.contrast2+=broad*v*v;
                den[c]+=broad;
                if(i>=2 && i<10 && j>=2 && j<10){
                    float d=dx*dx+dy*dy;
                    if(d<reach.cut){
                        float narrow=std::exp(-reach.narrow*d);
                        a.sum[c]+=narrow*v;
                        a.weight[c]+=narrow;
                    }
                }
            }
        }
    } else
    for (int j = std::max(0,iy-side); j <= std::min(s.h-1,iy+side+1); ++j) {
        for (int i = std::max(0,ix-side); i <= std::min(s.w-1,ix+side+1); ++i) {
            int c = cfaColour(cfa,i,j);
            float v = f.raw[size_t(j)*s.w+i];
            if (!std::isfinite(v)) continue;
            float d = (x-i)*(x-i)+(y-j)*(y-j);
            float broad=wx[i-ix+side]*wy[j-iy+side], narrow=d<reach.cut?std::exp(-reach.narrow*d):0;
            a.gx+=(i-x)*broad*v*reach.gradient;
            a.gy+=(j-y)*broad*v*reach.gradient;
            if(adaptive) {
                float w=bx[i-ix+side]*by[j-iy+side];
                a.wide[c]+=w*v;
                wideDen[c]+=w;
            }
            a.guide[c] += broad*v;
            if(f.noise.iso) a.contrast2+=broad*v*v;
            den[c] += broad;
            a.sum[c] += narrow*v;
            a.weight[c] += narrow;
        }
    }
    for (int c=0;c<3;++c) {
        if (den[c] <= 0 || a.weight[c] <= 0) return {};
        a.guide[c] /= den[c];
        if(adaptive) a.wide[c]/=wideDen[c];
    }
    if(f.noise.iso) {
        // Within-channel variance avoids interpreting a colour cast as texture.
        for(int c=0;c<3;++c) a.contrast2-=den[c]*a.guide[c]*a.guide[c];
        a.contrast2=std::max(0.f,a.contrast2/(den[0]+den[1]+den[2]));
    }
    a.quality = f.quality;
    return a;
}
// Joint local linear fit. Estimate low-frequency channel offsets separately;
// share high-frequency structure across CFA sites. Regularize sparse support.
struct Fit {
    double w{},x{},y{},xx{},xy{},yy{},z{},xz{},yz{};
    void add(double a,double b,double v,double k) {
        w+=k; x+=k*a; y+=k*b; xx+=k*a*a; xy+=k*a*b; yy+=k*b*b;
        z+=k*v; xz+=k*a*v; yz+=k*b*v;
    }
    double value(double ridge) const {
        double a=xx-x*x/w+ridge*w,b=xy-x*y/w,c=yy-y*y/w+ridge*w;
        double u=xz-x*z/w,v=yz-y*z/w;
        return (z-(x*(c*u-b*v)+y*(a*v-b*u))/(a*c-b*b))/w;
    }
};
float luma(RGB v) { return .25f*(v[0]+2*v[1]+v[2]); }
void fuse(Size s,Bayer phase,std::span<const Frame> frames,const std::array<Sample,limit>& a,
          float sigma,Pixel& p,bool narrow,bool separate,const Tint* tint,float ox,float oy,Offset half) {
    RGB guide{};
    double cx=0,sx=0,cy=0,sy=0,sw=0,sq=0;
    float gx=0,gy=0;
    for(size_t i=0;i<frames.size();++i) if(a[i].vote>0) {
        const auto& t=a[i];
        double w=t.vote;
        sw+=w; sq+=w*w;
        for(int c=0;c<3;++c) guide[c]+=w*t.guide[c];
        gx+=w*t.gx; gy+=w*t.gy;
        cx+=w*std::cos(6.283185307*t.u); sx+=w*std::sin(6.283185307*t.u);
        cy+=w*std::cos(6.283185307*t.v); sy+=w*std::sin(6.283185307*t.v);
    }
    if(sw<=0) return;
    for(auto& c:guide) c/=sw;
    double dx=1-std::hypot(cx,sx)/sw,dy=1-std::hypot(cy,sy)/sw;
    double coverage=std::clamp((dx+dy)*1.35,0.,1.)*std::clamp((sw*sw/sq-1)/3.,0.,1.);
    p.diversity=float(coverage);
    double spread=.31+.17*(1-coverage)+std::min(.12,2.5*sigma);
    if(narrow) spread-=.06*coverage;
    double inv=.5/(spread*spread);
    double anis=.22/(gx*gx+gy*gy+.0016*sw*sw);
    float mid=luma(guide);
    Fit fit,channel[3];
    RGB near{},mass{};
    double lo=1e30,hi=-1e30;
    const Reach reach=reachOf(phase);
    for(size_t i=0;i<frames.size();++i) if(a[i].vote>0) {
        auto& t=a[i];
        int ix=int(std::floor(t.u)), iy=int(std::floor(t.v));
        for(int y=std::max(0,iy-reach.around);y<=std::min(s.h-1,iy+1+reach.around);++y)
            for(int x=std::max(0,ix-reach.around);x<=std::min(s.w-1,ix+1+reach.around);++x) {
                double v=frames[i].raw[size_t(y)*s.w+x];
                if(!std::isfinite(v)) continue;
                int c=cfaColour(phase,x,y);
                double u=x-t.u+(x&1?half.x:-half.x),b=y-t.v+(y&1?half.y:-half.y);
                double g=gx*u+gy*b;
                double k=t.vote*std::exp(-inv*(u*u+b*b+anis*g*g));
                double z=tint ? v-tint->at(ox+float(u),oy+float(b))[c] : v-guide[c]+mid;
                fit.add(u,b,z,k);
                // Estimate colour gradients only from measurements of the same CFA colour.
                if(separate) channel[c].add(u,b,v,t.vote*std::exp(-(c==1?4.0:2.6)*(u*u+b*b)));
                lo=std::min(lo,z); hi=std::max(hi,z);
                double wc=t.vote*std::exp(-reach.near*(u*u+b*b));
                near[c]+=wc*v; mass[c]+=wc;
            }
    }
    if(fit.w<1e-9) return;
    double light=std::clamp(fit.value(.006+sigma),lo,hi);
    if(tint) {
        const auto colour=tint->at(ox,oy);
        for(int c=0;c<3;++c) p.linear[c]=float(light)+colour[c];
        return;
    }
    RGB colour=guide;
    for(int c=0;c<3;++c) if(mass[c]>.03*sw) colour[c]=near[c]/mass[c];
    float chroma=luma(colour);
    RGB independent{};
    float blend=0;
    if(separate && p.diversity>.5f){
        float confidence=1;
        for(int c=0;c<3;++c){
            const auto& q=channel[c];
            if(q.w<.04*sw){confidence=0;break;}
            // Reject ill-conditioned fits when samples lie along a line.
            double xx=q.xx/q.w-std::pow(q.x/q.w,2),yy=q.yy/q.w-std::pow(q.y/q.w,2);
            double xy=q.xy/q.w-q.x*q.y/(q.w*q.w);
            double minor=.5*(xx+yy-std::hypot(xx-yy,2*xy));
            confidence=std::min(confidence,float(std::clamp(minor/.06,0.,1.)));
            independent[c]=float(std::clamp(q.value(.018+sigma),double(guide[c])-.35,double(guide[c])+.35));
        }
        float strength=0;
        for(int c:{0,2}) strength=std::max(strength,std::abs((independent[c]-independent[1])-(guide[c]-guide[1])));
        blend=.85f*confidence*std::clamp((strength-.012f-2*sigma)*24.f,0.f,1.f);
    }
    for(int c=0;c<3;++c) {
        // Keep strong colour transitions. Shrink weak, phase-dependent chroma.
        float diff=colour[c]-chroma-(guide[c]-mid);
        float mix=std::clamp((std::abs(diff)-.025f-2*sigma)*9.f,0.f,.9f);
        float value=float(light)+guide[c]-mid+mix*diff;
        p.linear[c]=std::lerp(p.linear[c],value,.7f+.3f*p.diversity);
        if(blend>0) p.linear[c]=std::lerp(p.linear[c],independent[c],blend);
    }
}
float agreement(const Sample& a, const Sample& b, float tolerance) {
    float d = 0;
    for (int c=0;c<3;++c) d = std::max(d,std::abs(a.guide[c]-b.guide[c]));
    // A single colour can alias at half the sensor sampling frequency.
    d=std::max(.31f*d,std::abs(luma(a.guide)-luma(b.guide)));
    float t = std::min(1.f,d/tolerance);
    return (1-t*t)*(1-t*t);
}
}
bool reconstructRow(Size s, Bayer cfa, std::span<const Frame> frames, Scale scale,
                    Blend mode, float sigma, int y, std::span<Pixel> row, size_t anchor, Pooling pooling,
                    const Tint* tint, const Halves* halves) {
    if (halves && (halves->empty() || !tint)) halves=nullptr;
    if (tint && (tint->empty() || tint->w!=s.w || tint->h!=s.h || tint->rb.size()!=size_t(s.w)*s.h*2)) tint=nullptr;
    Size out = outputSize(s,scale);
    size_t n = frames.size();
    if (n<minFrames || n>limit || anchor>=n || y<0 || y>=out.h || row.size()!=size_t(out.w) ||
        unsigned(cfa)>7 || unsigned(mode)>2 || !std::isfinite(sigma) || sigma<0) return false;
    for (const auto& f : frames)
        if (f.raw.size()!=size_t(s.w)*s.h || !std::isfinite(f.dx) || !std::isfinite(f.dy) ||
            !(f.sharpness>0 && f.sharpness<=1) || !(f.quality>=0 && f.quality<=1)) return false;
    const bool profiled=std::any_of(frames.begin(),frames.end(),[](const Frame& f){return f.noise.iso>0;});
    const bool adaptive=profiled && pooling!=Pooling::Previous;
    // With the colour map only broad averages are used of what is gathered: two by two output pixels share it.
    const int part=tint?2:1;
    std::array<Sample,limit> gathered{};
    for (int x=0;x<out.w;++x) {
        if(x%part==0) for (size_t i=0;i<n;++i)
            gathered[i]=gather(s,cfa,frames[i],(x/part*part+.5f*part)*s.w/out.w-.5f,
                               (y/part*part+.5f*part)*s.h/out.h-.5f,adaptive);
        std::array<Sample,limit> a=gathered;
        size_t first=n, count=0;
        for (size_t i=0;i<n;++i) {
            if (a[i].quality>0) {
                if(tint) {
                    const float px=(x+.5f)*s.w/out.w-.5f,py=(y+.5f)*s.h/out.h-.5f;
                    const auto local=frames[i].mesh.at(px,py);
                    a[i].u=px+(frames[i].dx+local.x); a[i].v=py+(frames[i].dy+local.y);
                }
                first=std::min(first,i);
                ++count;
            }
        }
        if (!count) return false;
        if(profiled) for(size_t i=0;i<n;++i) if(a[i].quality>0) {
            const Noise& model=frames[i].noise;
            auto& t=a[i];
            t.localSigma=sigma;
            if(!model.iso) t.contrast2=1; // unknown profile, avoid declaring flat
            if(model.iso) {
                // Estimate from the broad guide, never from the raw sample being weighted.
                constexpr int color[]={0,1,1,2};
                float variance=0;
                for(int k=0;k<4;++k) variance+=model.variance(k,t.guide[color[k^cfaOrder(cfa)]]);
                t.localSigma=std::sqrt(.25f*variance);
            }
        }
        auto agree=[&](size_t i,size_t j) {
            // Bound motion tolerance even when the signal is very noisy.
            float local=profiled?std::min(.02f,std::hypot(a[i].localSigma,a[j].localSigma)*.70710678f):sigma;
            return agreement(a[i],a[j],.035f+4*local);
        };
        size_t ref=a[anchor].quality>0 ? anchor : first;
        Pixel p{};
        // What most frames show, see reveal(). Blur takes its detail from that too, and adds the average of all frames for
        // what moved. The two meet in the broad guides, so nothing changes where every frame agreed.
        const bool revealed=mode!=Blend::Freeze && !frames[first].steady.empty(), trail=mode==Blend::Blur && revealed;
        if (mode==Blend::Remove && !revealed) {
            // An occluder can be present in the reference itself. Vote independently
            // at every output location, then weight only members of the winning group.
            float best=0;
            size_t candidate=ref;
            for (size_t i=0;i<n;++i) if (a[i].quality>0) {
                float votes=0;
                for (size_t j=0;j<n;++j) if (a[j].quality>0)
                    votes+=agree(i,j);
                if (votes>best) { best=votes; candidate=i; }
            }
            p.uncertain=count<2 || best<=.5f*count;
            if (!p.uncertain) ref=candidate;
        }
        bool moving=false;
        if (mode==Blend::Blur && !trail) for (size_t i=0;i<n;++i)
            if (a[i].quality>0 && agree(i,ref)<.5f) moving=true;
        RGB den{};
        for (size_t i=0;i<n;++i) if (a[i].quality>0) {
            float w=a[i].quality;
            if (mode!=Blend::Blur && !revealed) w*=p.uncertain ? float(i==ref) : agree(i,ref);
            if ((revealed || (mode==Blend::Freeze && ref==anchor)) && w>0)
                w*=frames[i].steady.at((x+.5f)*s.w/out.w-.5f,(y+.5f)*s.h/out.h-.5f);
            p.support+=w;
            a[i].vote=w*frames[i].sharpness;
            for (int c=0;c<3;++c) {
                // Equal exposure durations must contribute equally to a motion trail,
                // regardless of which CFA phase is nearest in a particular frame.
                float k=moving ? w/a[i].weight[c] : w;
                p.linear[c]+=k*a[i].sum[c];
                den[c]+=k*a[i].weight[c];
            }
        }
        if(!(p.support>0)) {
            // Nothing else shows this place, as at the border of a shaken burst.
            p.support=a[ref].quality; a[ref].vote=p.support*frames[ref].sharpness;
            for (int c=0;c<3;++c) { p.linear[c]=p.support*a[ref].sum[c]; den[c]=p.support*a[ref].weight[c]; }
        }
        RGB every{},kept{};
        float share=1;
        if(trail) {
            float all=0;
            for (size_t i=0;i<n;++i) if (a[i].quality>0) {
                all+=a[i].quality;
                const float w=a[i].vote/frames[i].sharpness;
                for (int c=0;c<3;++c) { every[c]+=a[i].quality*a[i].guide[c]; kept[c]+=w*a[i].guide[c]; }
            }
            share=p.support/all;
            for (int c=0;c<3;++c) { every[c]/=all; kept[c]/=p.support; }
        }
        for (int c=0;c<3;++c) p.linear[c]/=den[c];
        if(!moving && !p.uncertain && (count>1 || tint)) {
            float local=sigma,flatMix=0,wideMix=0;
            bool reliableTexture=false;
            if(profiled) {
                double var=0,total=0;
                for(size_t i=0;i<n;++i) if(a[i].vote>0) {
                    double v=std::max(1.e-10,double(a[i].localSigma)*a[i].localSigma);
                    var+=v*a[i].vote; total+=a[i].vote;
                }
                if(total>0) {
                    local=float(std::sqrt(var/total));
                    for(size_t i=0;i<n;++i) if(a[i].vote>0) {
                        float v=std::max(1.e-10f,a[i].localSigma*a[i].localSigma);
                        a[i].vote*=std::clamp(local*local/v,.25f,4.f);
                    }
                }
                double sum=0,squares=0,independent=0,texture=0;
                for(size_t i=0;i<n;++i) {
                    double w=a[i].vote,v=double(a[i].localSigma)*a[i].localSigma;
                    sum+=w; squares+=w*w;
                    independent+=w*w*v;
                    texture+=w*(a[i].contrast2-v);
                }
                if(sum>0 && squares>0) {
                    // Provisional estimate under independent noise. Protect
                    // detail where signal variance exceeds the merged noise.
                    double residual=independent/(sum*sum);
                    double snr2=std::max(0.,texture/sum)/std::max(residual,1.e-10);
                    reliableTexture=snr2>=4 && sum*sum>=4*squares;
                    // When little spatial contrast survives the estimated noise
                    // floor, pool a bounded fraction of the aligned guide.
                    flatMix=float(.6/((1+snr2)*(1+snr2)));
                    // Limit the extra smoothing to static regions with at
                    // least four effective observations. Preserve motion trails.
                    if(adaptive && mode!=Blend::Blur && sum*sum>=4*squares)
                        wideMix=float(.32/std::pow(1+snr2,3));
                    float base=float(std::sqrt(residual));
                    local=std::lerp(base,std::min(base,sigma),float(snr2/(snr2+1)));
                }
            }
            fuse(s,cfa,frames,a,local,p,scale!=Scale::Native && (pooling==Pooling::NarrowTrial ||
                 (pooling==Pooling::TextureTrial && reliableTexture && mode==Blend::Freeze)),
                 pooling==Pooling::ColourTrial && reliableTexture && mode==Blend::Freeze && scale!=Scale::Native,
                 tint,(x+.5f)*s.w/out.w-.5f,(y+.5f)*s.h/out.h-.5f,
                 halves?halves->at((x+.5f)*s.w/out.w-.5f,(y+.5f)*s.h/out.h-.5f):Offset{});
            if(flatMix>0) {
                RGB pooled{},wide{}; float weight=0;
                for(size_t i=0;i<n;++i) if(a[i].vote>0) {
                    weight+=a[i].vote;
                    for(int c=0;c<3;++c) {
                        pooled[c]+=a[i].vote*a[i].guide[c];
                        wide[c]+=a[i].vote*a[i].wide[c];
                    }
                }
                if(weight>0) for(int c=0;c<3;++c)
                    p.linear[c]=std::lerp(p.linear[c],pooled[c]/weight,flatMix);
                if(wideMix>0 && weight>0) {
                    // Gate all channels together at boundaries to avoid colour bleed.
                    float gap=0;
                    for(int c=0;c<3;++c) gap=std::max(gap,std::abs(wide[c]-pooled[c])/weight);
                    float gate=std::max(0.f,1-gap/std::max(1.e-6f,local));
                    // Adjust chroma only. Preserve the reconstructed luminance
                    // even when subtle texture falls below the noise floor.
                    float delta=luma(p.linear)-luma(wide)/weight;
                    for(int c=0;c<3;++c)
                        p.linear[c]=std::lerp(p.linear[c],wide[c]/weight+delta,wideMix*gate);
                }
            }
        }
        if(trail) for(int c=0;c<3;++c) p.linear[c]=every[c]+share*(p.linear[c]-kept[c]);
        row[x]=p;
    }
    return true;
}
}
