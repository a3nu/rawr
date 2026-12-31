#include "SpectralStream.h"
#include <stdexcept>
using namespace rawr::mfsr;
void check(bool ok){if(!ok)throw std::runtime_error("spectral guard");}
int main(){
    Size s{48,48};
    std::vector<float> flat(48*48,.125f);
    Frame f{flat};
    Alignment a;
    a.frames.assign(32,f);
    SpectralTile tile;
    check(!spectralTile(s,a.frames,24,24,tile));
    for(auto& q:a.frames){q.noise.iso=100; q.noise.shot.fill(.000025f);}
    check(spectralTile(s,a.frames,24,24,tile) && tile.flat>.49);
    check(!spectralTile(s,a.frames,0,0,tile) && tile.flat==0);
    int rows=0;
    check(streamSpectral(s,a,[&](int y,std::span<const Pixel> row){
        check(y==rows++ && row.size()==96);
        for(auto& p:row) for(float v:p.linear) check(std::abs(v-.125f)<1e-6f);
        return true;
    }));
    check(rows==96);
    check(!streamSpectral(s,a,[](int y,auto){return y<20;}));
    a.frames.push_back(f);
    check(!spectralTile(s,a.frames,24,24,tile));
}
