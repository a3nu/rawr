#include "tinydng.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>
struct Image {
    tinydng_config cfg{};
    tinydng_error error{};
    tinydng_context* ctx=tinydng_context_create(&cfg,&error);
    tinydng_document* doc=nullptr;
    tinydng_pixels pixels{};
    bool decode(const char* path){
        tinydng_open_options opts{};
        tinydng_decode_options decode{};
        return ctx && tinydng_open_file(ctx,path,&opts,&doc,&error)==TINYDNG_OK &&
            tinydng_decode_image(ctx,doc,0,&decode,&pixels,&error)==TINYDNG_OK &&
            pixels.data && pixels.samples_per_pixel==1 && pixels.bits_per_sample==16 &&
            pixels.size==2ull*pixels.width*pixels.height && pixels.size>0;
    }
    int code(size_t i) const {return pixels.data[2*i]+256*pixels.data[2*i+1];}
    ~Image(){
        if(pixels.data)tinydng_pixels_free(ctx,&pixels);
        if(doc)tinydng_document_destroy(ctx,doc);
        if(ctx)tinydng_context_destroy(ctx);
    }
};
int main(int argc,char** argv){
    Image a,b;
    if(argc!=3 || !a.decode(argv[1]) || !b.decode(argv[2]) ||
       a.pixels.width!=b.pixels.width || a.pixels.height!=b.pixels.height)return 2;
    size_t n=a.pixels.size/2,changed=0,overOne=0;
    int peak=0;
    double sq=0,bias=0;
    for(size_t i=0;i<n;i++){
        int delta=b.code(i)-a.code(i);
        changed+=delta!=0;
        overOne+=std::abs(delta)>1;
        peak=std::max(peak,std::abs(delta));
        sq+=double(delta)*delta;bias+=delta;
    }
    std::printf("%zu pixels, %zu changed, %zu over one code, peak %d, rms %.8f, signed mean %.8f\n",
                n,changed,overOne,peak,std::sqrt(sq/n),bias/n);
    return peak<=1 && std::sqrt(sq/n)<=.1 ? 0 : 1;
}
