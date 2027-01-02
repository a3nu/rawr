R"GLSL(precision highp float;
precision highp int;
layout(local_size_x=8,local_size_y=8) in;
layout(location=0) uniform ivec4 shape; // input and output sizes
layout(location=1) uniform ivec4 tile;  // output origin and extent
layout(location=2) uniform ivec4 opt;   // count, CFA, anchor, pass
#ifdef TINT
layout(location=3) uniform ivec4 tintRect; // first photosite of the map, its pitch, offset in the input array
layout(location=4) uniform ivec4 halfRect; // the same of Halves; pitch 0: none
#endif
layout(location=5) uniform int blend; // as Blend
struct Meta {
    vec4 shift; // dx, dy, quality, sharpness
    vec4 shot,readVar;
    ivec4 rect; // input origin, pitch, first sample
    ivec4 mesh; // dimensions, unused, ISO
    ivec4 node; // what of the mesh this tile holds: first node, pitch, offset in float array
    ivec4 same; // the same of Steady; pitch 0: none
};
struct Tap {
    vec4 guide;   // RGB and local sigma
    vec4 wide;    // RGB and variance
    vec4 sum;     // RGB and gradient x
    vec4 mass;    // RGB and gradient y
    vec4 point;   // source coordinates, quality, vote
};
layout(std430,binding=0) readonly buffer InputData {float src[];};
layout(std430,binding=1) readonly buffer Geometry {Meta meta[];};
#if defined(TAP_COMPACT) || defined(TAP_MIXED)
// The vote is transient and the source position is cheap to recompute, so
// neither is stored. guide.w (sigma) below zero marks a rejected sample.
#ifdef TAP_MIXED
// guide decides motion agreement and stays FP32. The rest are FP16 pairs and
// wide.w is stored as a deviation. 48 bytes with std430 alignment.
struct Stored { vec4 guide; uvec2 wide,sum,mass; };
#else
struct Stored { vec4 guide,wide,sum,mass; };
#endif
layout(std430,binding=2) buffer Gathered {Stored taps[];};
#else
layout(std430,binding=2) buffer Gathered {Tap taps[];};
#endif
#ifdef CFA_OUTPUT
layout(std430,binding=3) writeonly buffer OutputData {uint outputBits[];};
#else
layout(std430,binding=3) writeonly buffer OutputData {vec4 outputData[];};
#endif
float luma(vec3 v){return dot(v,vec3(.25,.5,.25));}
float peak(vec3 v){return max(v.r,max(v.g,v.b));}
// The same numbers as Reach in Reference.h.
#ifdef QUAD
#define BROAD .05
#define GRADIENT .0016
#define NEAR .9
#define AROUND 2
#define NARROW 1.5
#define CUT 13.
#define SIDE 7
#else
#define BROAD .18
#define GRADIENT .021
#define NEAR 1.5
#define AROUND 1
#define NARROW 3.125
#define CUT 10.
#define SIDE 5
#endif
#ifdef TINT
// Tint::at in Reference.cpp. The photosites around the output position are read once.
#ifdef QUAD
#define APART 2 // Halves::reach: how far from where they lie the photosites can look
#else
#define APART 0
#endif
#define PATCH (2*(AROUND+APART)+4)
vec2 patchRb[PATCH*PATCH];
ivec2 patchAt;
void loadTint(vec2 p){
    int reach=AROUND+(halfRect.z==0?0:APART);
    patchAt=ivec2(floor(p))-reach-1;
    for(int y=0;y<2*reach+4;y++)for(int x=0;x<2*reach+4;x++){
        ivec2 d=clamp(patchAt+ivec2(x,y),ivec2(0),shape.xy-1)-tintRect.xy;
        int i=tintRect.w+2*(d.y*tintRect.z+d.x);
        patchRb[y*PATCH+x]=vec2(src[i],src[i+1]);
    }
}
vec3 tintAt(vec2 p){
    p=clamp(p,vec2(0),vec2(shape.xy-1));
    ivec2 i=min(ivec2(p),shape.xy-2);
    vec2 t=p-vec2(i);
    i=clamp(i-patchAt,ivec2(0),ivec2(PATCH-2));
    int k=i.y*PATCH+i.x;
    vec2 v=mix(mix(patchRb[k],patchRb[k+1],t.x),mix(patchRb[k+PATCH],patchRb[k+PATCH+1],t.x),t.y);
    return vec3(v.x,-.5*(v.x+v.y),v.y);
}
#endif
int siteColour(ivec2 p){
    int i=(((p.y&1)*2)+(p.x&1))^(opt.y&3);
    return (i>>1)+(i&1);
}
int colour(ivec2 p){
#ifdef QUAD
    p>>=1;
#endif
    return siteColour(p);
}
vec2 residual(ivec4 m,ivec2 q){
    int i=m.w+2*((q.y-m.y)*m.z+q.x-m.x);
    return vec2(src[i],src[i+1]);
}
// Between the nodes of a mesh of `size` nodes, 16 photosites apart, of which the tile holds `m`.
vec2 meshAt(ivec4 m,ivec2 size,vec2 p){
    vec2 q=clamp((p+.5)/16.-.5,vec2(0),vec2(size-1));
    ivec2 a=ivec2(q),b=min(a+1,size-1);
    vec2 t=fract(q);
    return mix(mix(residual(m,a),residual(m,ivec2(b.x,a.y)),t.x),
               mix(residual(m,ivec2(a.x,b.y)),residual(m,b),t.x),t.y);
}
vec2 sourcePosition(Meta m,vec2 p){
    return p+(m.shift.xy+(m.mesh.x==0?vec2(0):meshAt(m.node,m.mesh.xy,p)));
}
// Steady::at.
float steadyAt(ivec4 m,vec2 p){
    if(m.z==0)return 1.;
    ivec2 size=shape.xy/4;
    p=clamp((p+.5)/4.-.5,vec2(0),vec2(size-1));
    ivec2 i=min(ivec2(p),size-2);
    vec2 t=p-vec2(i);
    int k=m.w+(i.y-m.y)*m.z+i.x-m.x;
    return mix(mix(src[k],src[k+1],t.x),mix(src[k+m.z],src[k+m.z+1],t.x),t.y);
}
vec2 outputPosition(ivec2 q){
    return (vec2(tile.xy+q)+.5)*vec2(shape.xy)/vec2(shape.zw)-.5;
}
float sampleAt(ivec4 r,ivec2 p){
    ivec2 d=p-r.xy;
    return src[r.w+d.y*r.z+d.x];
}
// With the colour map two by two output pixels share what is gathered: only broad averages are used from it. Votes and
// source positions are then each pixel's own, as in the smaller layouts.
#if defined(TAP_COMPACT) || defined(TAP_MIXED) || defined(TINT)
#define OWN_POINT
float votes[32];
// Recomputed exactly as in the gathering pass.
vec4 ownPoint(int f,float quality){
    ivec2 q=ivec2(gl_GlobalInvocationID.xy);
    return vec4(sourcePosition(meta[f],outputPosition(q)),quality,votes[f]);
}
#endif
#if defined(TAP_COMPACT) || defined(TAP_MIXED)
#ifdef TAP_MIXED
uvec2 pack4(vec4 v){return uvec2(packHalf2x16(v.xy),packHalf2x16(v.zw));}
vec4 unpack4(uvec2 v){return vec4(unpackHalf2x16(v.x),unpackHalf2x16(v.y));}
void reject(int id){taps[id].guide=vec4(0,0,0,-1);}
void store(int id,vec4 guide,vec4 wide,vec4 sum,vec4 mass){
    wide.w=sqrt(wide.w);
    taps[id]=Stored(guide,pack4(wide),pack4(sum),pack4(mass));
}
float sigmaAt(int i){return taps[i].guide.w;}
#else
void reject(int id){taps[id].guide=vec4(0,0,0,-1);}
void store(int id,vec4 guide,vec4 wide,vec4 sum,vec4 mass){
    taps[id]=Stored(guide,wide,sum,mass);
}
float sigmaAt(int i){return taps[i].guide.w;}
#endif
float quality(int i,int f){return sigmaAt(i)<0.?0.:meta[f].shift.z;}
vec4 pointAt(int i,int f){return ownPoint(f,quality(i,f));}
Tap loadTap(int i,int f){
    Stored s=taps[i];
#ifdef TAP_MIXED
    vec4 wide=unpack4(s.wide);
    wide.w*=wide.w;
    return Tap(s.guide,wide,unpack4(s.sum),unpack4(s.mass),pointAt(i,f));
#else
    return Tap(s.guide,s.wide,s.sum,s.mass,pointAt(i,f));
#endif
}
#else
void reject(int id){taps[id].point=vec4(0);}
void store(int id,vec4 guide,vec4 wide,vec4 sum,vec4 mass){
    taps[id].guide=guide;taps[id].wide=wide;taps[id].sum=sum;taps[id].mass=mass;
}
float quality(int i,int f){return taps[i].point.z;}
#ifdef TINT
vec4 pointAt(int i,int f){return ownPoint(f,quality(i,f));}
Tap loadTap(int i,int f){Tap t=taps[i];t.point=pointAt(i,f);return t;}
#else
float vote(int i,int f){return taps[i].point.w;}
void setVote(int i,int f,float w){taps[i].point.w=w;}
vec4 pointAt(int i,int f){return taps[i].point;}
Tap loadTap(int i,int f){return taps[i];}
#endif
#endif
#ifdef OWN_POINT
float vote(int i,int f){return votes[f];}
void setVote(int i,int f,float w){votes[f]=w;}
#endif
void storePoint(int id,vec4 point){
#if !defined(TAP_COMPACT) && !defined(TAP_MIXED)
    taps[id].point=point;
#endif
}
#ifdef CFA_OUTPUT
// Only the channel which the CFA site keeps is written. All ones means no support.
void emit(int pix,vec3 rgb,float support){
    ivec2 q=ivec2(gl_GlobalInvocationID.xy);
    outputBits[pix]=support>0.?floatBitsToUint(rgb[siteColour(tile.xy+q)]):0xffffffffu;
}
#else
void emit(int pix,vec3 rgb,float support){outputData[pix]=vec4(rgb,support);}
#endif
void collect(int id,int frame,vec2 p){
    Meta m=meta[frame];
    vec2 u=sourcePosition(m,p);
    reject(id);
    if(m.shift.z==0. || any(lessThan(u,vec2(-.5))) ||
       any(greaterThan(u,vec2(shape.xy)-.5)))return;
    ivec2 cell=ivec2(floor(u));
    vec3 guide=vec3(0),den=vec3(0),sum=vec3(0),mass=vec3(0),wide=vec3(0),wd=vec3(0);
    vec2 grad=vec2(0);
    float second=0.;
    vec2 kernel[2*SIDE+2];
    for(int k=0;k<2*SIDE+2;k++){
        vec2 d=u-vec2(cell+k-SIDE);
        kernel[k]=exp(-BROAD*d*d);
    }
    for(int y=max(0,cell.y-SIDE);y<=min(shape.y-1,cell.y+SIDE+1);y++)
    for(int x=max(0,cell.x-SIDE);x<=min(shape.x-1,cell.x+SIDE+1);x++){
        ivec2 q=ivec2(x,y);
        float v=sampleAt(m.rect,q);
        int c=colour(q);
        vec2 d=vec2(q)-u;
        float r=dot(d,d);
        float broad=kernel[x-cell.x+SIDE].x*kernel[y-cell.y+SIDE].y;
        float w=sqrt(broad);
        grad+=d*broad*v*GRADIENT;
        wide[c]+=w*v;wd[c]+=w;
        guide[c]+=broad*v;den[c]+=broad;
        second+=broad*v*v;
        if(r<CUT){
            float k=exp(-NARROW*r);
            sum[c]+=k*v;mass[c]+=k;
        }
    }
    if(any(lessThanEqual(mass,vec3(0))))return;
    guide/=den;
    float variance=max(0.,(second-dot(den,guide*guide))/dot(den,vec3(1)));
    float noise=0.;
    for(int k=0;k<4;k++)noise+=m.shot[k]*max(0.,guide[siteColour(ivec2(k%2,k/2))])+m.readVar[k];
    store(id,vec4(guide,sqrt(.25*noise)),vec4(wide/wd,variance),
          vec4(sum,grad.x),vec4(mass,grad.y));
    storePoint(id,vec4(u,m.shift.z,0.));
}
void combine(int pix,int tap,int stride){
    int ref=-1,count=0;
    for(int f=0;f<opt.x;f++)if(quality(tap+stride*f,f)>0.){
        if(ref<0||f==opt.z)ref=f;
        count++;
    }
    emit(pix,vec3(0),0.);
    if(ref<0)return;
    vec4 anchor=loadTap(tap+stride*ref,ref).guide;
    vec2 place=outputPosition(ivec2(gl_GlobalInvocationID.xy));
    bool revealed=blend!=1;
    vec3 rgb=vec3(0),den=vec3(0),every=vec3(0),kept=vec3(0);
    float support=0.,var=0.,total=0.,all=0.;
    for(int f=0;f<opt.x;f++){
        int i=tap+stride*f;
#ifdef OWN_POINT
        votes[f]=0.;
#endif
        if(quality(i,f)<=0.)continue;
        Tap a=loadTap(i,f);
        float tol=.035+4.*min(.02,length(vec2(a.guide.w,anchor.w))*.70710678);
        float d=max(.31*peak(abs(a.guide.xyz-anchor.xyz)),abs(luma(a.guide.xyz)-luma(anchor.xyz)));
        float e=min(1.,d/tol);
        float w=a.point.z;
        if(!revealed)w*=(1.-e*e)*(1.-e*e);
        if(w>0. && (revealed || ref==opt.z))w*=steadyAt(meta[f].same,place);
        all+=a.point.z;every+=a.point.z*a.guide.xyz;kept+=w*a.guide.xyz;
        rgb+=w*a.sum.xyz;den+=w*a.mass.xyz;support+=w;
        w*=meta[f].shift.w;
        setVote(i,f,w);
        var+=w*max(1.e-10,a.guide.w*a.guide.w);total+=w;
    }
    if(support<=0.){
        // Nothing else shows this place, as at the border of a shaken burst.
        Tap a=loadTap(tap+stride*ref,ref);
        float w=quality(tap+stride*ref,ref);
        rgb=w*a.sum.xyz;den=w*a.mass.xyz;support=w;kept=w*a.guide.xyz;
        w*=meta[ref].shift.w;
        setVote(tap+stride*ref,ref,w);
        var=w*max(1.e-10,a.guide.w*a.guide.w);total=w;
    }
    float share=support/all;
    every/=all;kept/=support;
    rgb/=den;
#ifndef TINT
    if(count==1){emit(pix,rgb,support);return;}
#endif
    float meanVar=var/total;
    float sw=0.,sq=0.,ind=0.,textureEnergy=0.;
    vec3 guide=vec3(0),wide=vec3(0);
    vec2 grad=vec2(0),cs=vec2(0),sn=vec2(0);
    for(int f=0;f<opt.x;f++){
        int i=tap+stride*f;
        if(quality(i,f)<=0. || vote(i,f)<=0.)continue;
        Tap a=loadTap(i,f);
        float v=a.guide.w*a.guide.w;
        float w=a.point.w*clamp(meanVar/max(1.e-10,v),.25,4.);
        setVote(i,f,w);
        sw+=w;sq+=w*w;ind+=w*w*v;textureEnergy+=w*(a.wide.w-v);
        guide+=w*a.guide.xyz;wide+=w*a.wide.xyz;
        grad+=w*vec2(a.sum.w,a.mass.w);
        vec2 angle=6.283185307*fract(a.point.xy);
        cs+=w*cos(angle);sn+=w*sin(angle);
    }
    guide/=sw;wide/=sw;
    float residualVar=ind/(sw*sw);
    float snr=max(0.,textureEnergy/sw)/max(1.e-10,residualVar);
    float sigma=mix(sqrt(residualVar),min(sqrt(residualVar),.004),snr/(snr+1.));
    float coverage=clamp((2.-(length(vec2(cs.x,sn.x))+length(vec2(cs.y,sn.y)))/sw)*1.35,0.,1.)
                  *clamp((sw*sw/sq-1.)/3.,0.,1.);
    float spread=.31+.17*(1.-coverage)+min(.12,2.5*sigma);
    float inv=.5/(spread*spread),anis=.22/(dot(grad,grad)+.0016*sw*sw);
    float mid=luma(guide),lo=1.e30,hi=-1.e30;
    vec3 nearSum=vec3(0),mass=vec3(0);
    float weight=0.,z=0.;
    vec2 mu=vec2(0),xz=vec2(0);
    vec3 moment=vec3(0);
#ifdef TINT
    vec2 here=outputPosition(ivec2(gl_GlobalInvocationID.xy));
    loadTint(here);
    vec2 sides=halfRect.z==0?vec2(0):meshAt(halfRect,(shape.xy+15)/16,here);
#endif
    for(int f=0;f<opt.x;f++){
        int i=tap+stride*f;
        if(quality(i,f)<=0. || vote(i,f)<=0.)continue;
        vec4 pt=pointAt(i,f);
        ivec2 cell=ivec2(floor(pt.xy));
        for(int y=max(0,cell.y-AROUND);y<=min(shape.y-1,cell.y+1+AROUND);y++)
        for(int x=max(0,cell.x-AROUND);x<=min(shape.x-1,cell.x+1+AROUND);x++){
            ivec2 q=ivec2(x,y);
            int c=colour(q);
            float v=sampleAt(meta[f].rect,q);
            vec2 u=vec2(q)-pt.xy;
#ifdef TINT
            u+=sides*vec2((q&1)*2-1);
#endif
            float g=dot(grad,u),r=dot(u,u);
            float k=pt.w*exp(-inv*(r+anis*g*g));
#ifdef TINT
            float h=v-tintAt(here+u)[c];
#else
            float h=v-guide[c]+mid;
#endif
            weight+=k;mu+=k*u;moment+=k*u.xxy*u.xyy;
            z+=k*h;xz+=k*u*h;
            lo=min(lo,h);hi=max(hi,h);
#ifndef TINT
            float wc=pt.w*exp(-NEAR*r);
            nearSum[c]+=wc*v;mass[c]+=wc;
#endif
        }
    }
    if(weight>=1.e-9){
        vec3 cov=moment-mu.xxy*mu.xyy/weight;
        cov.xz+=(.006+sigma)*weight;
        vec2 rhs=xz-mu*z/weight;
        vec2 slope=vec2(cov.z*rhs.x-cov.y*rhs.y,cov.x*rhs.y-cov.y*rhs.x)/(cov.x*cov.z-cov.y*cov.y);
        float light=clamp((z-dot(mu,slope))/weight,lo,hi);
#ifdef TINT
        rgb=light+tintAt(here);
#else
        vec3 col=mix(guide,nearSum/max(mass,vec3(1.e-20)),greaterThan(mass,vec3(.03*sw)));
        vec3 diff=col-luma(col)-(guide-mid);
        rgb=mix(rgb,light+guide-mid+clamp((abs(diff)-.025-2.*sigma)*9.,0.,.9)*diff,.7+.3*coverage);
#endif
    }
    float t=1./(1.+snr);
    rgb=mix(rgb,guide,.6*t*t);
    if(sw*sw>=4.*sq){
        float gate=max(0.,1.-peak(abs(wide-guide))/max(1.e-6,sigma));
        rgb=mix(rgb,wide+(luma(rgb)-luma(wide)),.32*t*t*t*gate);
    }
    if(blend==0)rgb=every+share*(rgb-kept);
    emit(pix,rgb,support);
}
void main(){
    ivec2 q=ivec2(gl_GlobalInvocationID.xy);
    // Tiles start at even positions.
#ifdef TINT
    ivec2 cells=(tile.zw+1)>>1;
    int part=1;
#else
    ivec2 cells=tile.zw;
    int part=0;
#endif
    int stride=cells.x*cells.y;
    if(opt.w==0){
        if(any(greaterThanEqual(q,cells)))return;
        int f=int(gl_GlobalInvocationID.z);
#ifdef TINT
        vec2 p=(vec2(tile.xy+2*q)+1.)*vec2(shape.xy)/vec2(shape.zw)-.5;
#else
        vec2 p=outputPosition(q);
#endif
        collect(q.y*cells.x+q.x+stride*f,f,p);
    }else{
        if(any(greaterThanEqual(q,tile.zw)))return;
        combine(q.y*tile.z+q.x,(q.y>>part)*cells.x+(q.x>>part),stride);
    }
}
)GLSL"
