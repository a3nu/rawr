#include "Reference.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>
using namespace rawr::mfsr;
void check(bool ok, const char* label) {
    if (!ok) { std::fprintf(stderr,"FAIL %s\n",label); std::exit(1); }
}
bool near(float a,float b) { return std::abs(a-b)<.0001f; }
int main() {
    check(eligible({4000,2000}) && eligible({4000,4000}) && eligible({4080,3060}) &&
          !eligible({3999,2000}) && !eligible({4001,4000}) && !eligible({8160,6120}),"resolution");
    constexpr Size s{48,32};
    std::vector<std::vector<float>> data(8,std::vector<float>(s.w*s.h,.8f));
    std::vector<Frame> frames;
    for (auto& v:data) frames.push_back({v});
    for (int i=0;i<3;++i)
        for (int y=6;y<26;++y) for (int x=5;x<22;++x) data[i][y*s.w+x]=.2f;
    for (Scale scale:{Scale::Native,Scale::OneAndHalf,Scale::Double}) {
        Size o=outputSize(s,scale);
        std::vector<Pixel> row(o.w);
        auto probe=[&](Blend mode,size_t anchor=0) {
            check(reconstructRow(s,Bayer::RGGB,frames,scale,mode,.002f,o.h/2,row,anchor),"row");
            check(near(row[3*o.w/4].support,8),"background retains all eight");
            return row[o.w/4];
        };
        Pixel a=probe(Blend::Freeze), b=probe(Blend::Remove), c=probe(Blend::Blur);
        check(near(a.support,3) && near(a.linear[1],.2f),"freeze");
        check(near(b.support,5) && near(b.linear[1],.8f) && !b.uncertain,"remove");
        check(near(c.support,8) && near(c.linear[1],.575f),"blur");
        check(near(probe(Blend::Freeze,5).linear[1],.8f),"selected anchor");
        std::printf("%dx%d Freeze %.3f Remove %.3f Blur %.3f background 8/8\n",
                    o.w,o.h,a.linear[1],b.linear[1],c.linear[1]);
    }
    std::vector<Pixel> row(s.w);
    auto run=[&](Blend m) { return reconstructRow(s,Bayer::RGGB,frames,Scale::Native,m,0,16,row); };
    frames[3].raw=data[0];
    check(run(Blend::Remove) && row[12].uncertain && near(row[12].linear[1],.2f),"tie");
    for(int i=0;i<4;++i) frames[i].quality=0;
    check(run(Blend::Freeze) && near(row[12].linear[1],.8f),"first usable");
    for(auto& f:frames) f.quality=0;
    check(!run(Blend::Freeze),"empty support");
    frames[0].raw={};
    check(!run(Blend::Freeze),"short buffer");
    constexpr RGB target{.15f,.4f,.75f};
    for(int phase=0;phase<4;++phase) {
        for(int y=0;y<s.h;++y) for(int x=0;x<s.w;++x) {
            int p=((y%2)*2+x%2)^phase;
            data[0][y*s.w+x]=target[p==0?0:p==3?2:1];
        }
        std::array<Frame,4> flat; flat.fill(Frame{data[0]});
        check(!reconstructRow(s,Bayer(phase),{flat.data(),3},Scale::Native,Blend::Freeze,0,0,row),"minimum");
        check(reconstructRow(s,Bayer(phase),flat,Scale::Native,Blend::Freeze,0,0,row),"phase");
        for (auto pixel:row) for(int c=0;c<3;++c) check(near(pixel.linear[c],target[c]),"CFA colour");
    }
    // Samples of a known sinusoid above the single red plane's Nyquist frequency.
    // Hold input count constant and collapse the offsets for the control.
    auto error=[&](bool diverse) {
        auto scene=[](float x){ return .5f+.12f*std::sin(2*3.14159265f*.32f*x); };
        for(int i=0;i<8;++i) {
            float shift=diverse ? (i%4)*.5f : 0;
            frames[i]={data[i],shift,0};
            for(int y=0;y<s.h;++y) for(int x=0;x<s.w;++x)
                data[i][y*s.w+x]=scene(x-shift);
        }
        row.resize(96);
        check(reconstructRow(s,Bayer::RGGB,frames,Scale::Double,Blend::Freeze,.003f,32,row),"texture");
        float mse=0;
        for(int x=12;x<84;++x) {
            float e=row[x].linear[0]-scene((x+.5f)/2-.5f);
            mse+=e*e;
        }
        return std::sqrt(mse/72);
    };
    float still=error(false), shifted=error(true);
    std::printf("Red sinusoid RMSE identical positions %.5f, diverse %.5f\n",still,shifted);
    check(shifted<.7f*still,"subpixel reconstruction");
    Alignment plan;
    plan.frames.resize(8);
    check(assess(plan,Scale::Double).scale==Scale::Native,"no phase diversity");
    for(int i=0;i<8;++i) plan.frames[i].dx=plan.frames[i].dy=.5f*(i%2);
    check(assess(plan,Scale::Double).scale==Scale::Native,"diagonal-only phases");
    for(int i=0;i<8;++i) plan.frames[i].dy=.5f*((i/2)%2);
    check(assess(plan,Scale::Double).scale==Scale::Double,"balanced phases");
    check(assess(plan,Scale::OneAndHalf).scale==Scale::OneAndHalf,"no upgrade");
    plan.frames.resize(4);
    check(assess(plan,Scale::Double).scale==Scale::OneAndHalf,"four frames");
    plan.frames[0].quality=0;
    check(assess(plan,Scale::Double).scale==Scale::Native,"three usable");
    std::puts("PASS");
}
