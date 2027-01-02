R"GLSL(#version 310 es
precision highp float;
precision highp int;
// drawRow in Draw.cpp, with the same numbers.
layout(local_size_x=8,local_size_y=8) in;
layout(binding=0) uniform highp sampler2DArray lightMap;  // samples without their colour: a band of every frame
layout(binding=1) uniform highp sampler2DArray voteMap;   // Tint::votes, between cells by the hardware
layout(binding=2) uniform highp sampler2DArray meshMap;   // Mesh::residual
layout(binding=3) uniform highp isampler2D tintMap;       // Tint::rb, a band
layout(binding=4) uniform highp sampler2D nodeMap;        // light, slope and spread of Tint::Node, a band
layout(binding=5) uniform highp sampler2D moreMap;        // and its sigma and flat
layout(binding=6) uniform highp sampler2D halfMap;        // Halves::shift
layout(binding=7) uniform highp sampler2D trailMap;       // Tint::trail
layout(std430,binding=0) writeonly buffer Out { vec4 result[]; };
layout(location=0) uniform ivec4 shape;  // input and output sizes
layout(location=1) uniform ivec4 tile;   // first output column and row, columns, rows
layout(location=2) uniform ivec4 opt;    // frames, CFA, anchor, flags: 1 halves, 2 fringe, 4 trail
layout(location=3) uniform ivec3 band;   // first row of tintMap, of nodeMap, and the band's first output row
layout(location=4) uniform vec4 red;     // Fringe: shift, magnification
layout(location=5) uniform vec4 blue;
layout(location=8) uniform vec4 frame[32]; // dx, dy, quality, sharpness
layout(location=40) uniform int top[32];   // first row of lightMap in each frame
int colour(ivec2 p){
    if((opt.y&4)!=0)p>>=1;
    int i=(((p.y&1)*2)+(p.x&1))^(opt.y&3);
    return (i>>1)+(i&1);
}
// Of a map whose first value lies at the origin: where to read, and how far between.
void between(vec2 q,ivec2 size,out ivec2 i,out vec2 t){
    q=clamp(q,vec2(0),vec2(size-1));
    i=min(ivec2(q),size-2);
    t=q-vec2(i);
}
vec4 mix4(vec4 a,vec4 b,vec4 c,vec4 d,vec2 t){return mix(mix(a,b,t.x),mix(c,d,t.x),t.y);}
vec4 readMap(highp sampler2D map,ivec2 i,vec2 t){
    return mix4(texelFetch(map,i,0),texelFetch(map,i+ivec2(1,0),0),texelFetch(map,i+ivec2(0,1),0),texelFetch(map,i+ivec2(1,1),0),t);
}
vec2 meshAt(int f,ivec2 i,vec2 t){
    vec2 a=texelFetch(meshMap,ivec3(i,f),0).xy,b=texelFetch(meshMap,ivec3(i+ivec2(1,0),f),0).xy;
    vec2 c=texelFetch(meshMap,ivec3(i+ivec2(0,1),f),0).xy,d=texelFetch(meshMap,ivec3(i+ivec2(1,1),f),0).xy;
    return mix(mix(a,b,t.x),mix(c,d,t.x),t.y);
}
vec2 apartOf(vec4 o,vec2 p){return clamp(o.xy+o.z*(p-.5*vec2(shape.xy)),-3.,3.);}
// What is summed over the samples.
float w,z,lo,hi;
vec2 m,xz;
vec3 mm;
vec2 here,slope,sides,reach,apart[3];
float inv,anis;
ivec2 meshI;
vec2 meshT;
bool add(int f,float weight){
    vec2 u=here+(frame[f].xy+meshAt(f,meshI,meshT));
    if(any(lessThan(u,vec2(-.5))) || any(greaterThan(u,vec2(shape.xy)-.5)))return false;
    ivec2 from=max(ivec2(ceil(u-reach)),ivec2(0)),to=min(ivec2(floor(u+reach)),shape.xy-1);
    for(int y=from.y;y<=to.y;y++)for(int x=from.x;x<=to.x;x++){
        ivec2 q=ivec2(x,y);
        vec2 d=vec2(q)-u+sides*vec2((q&1)*2-1);
        if((opt.w&2)!=0)d+=apart[colour(q)];
        float r=inv*dot(d,d);
        if(r>6.)continue;
        float g=dot(slope,d),k=weight*exp(-r-inv*anis*g*g);
        float v=texelFetch(lightMap,ivec3(x,y-top[f],f),0).x;
        w+=k;m+=k*d;mm+=k*d.xxy*d.xyy;
        z+=k*v;xz+=k*v*d;
        lo=min(lo,v);hi=max(hi,v);
    }
    return true;
}
void main(){
    ivec2 q=ivec2(gl_GlobalInvocationID.xy);
    if(any(greaterThanEqual(q,tile.zw)))return;
    ivec2 pix=tile.xy+q;
    here=(vec2(pix)+.5)*vec2(shape.xy)/vec2(shape.zw)-.5;
    ivec2 i;
    vec2 t;
    between((here-.5)*.5,shape.xy/2,i,t);
    i.y-=band.y;
    vec4 node=readMap(nodeMap,i,t),more=readMap(moreMap,i,t); // light, slope, spread; sigma, flat
    slope=node.yz;
    inv=.5/(node.w*node.w);
    anis=.22/(dot(slope,slope)+.0016);
    between((here+.5)/16.-.5,(shape.xy+15)/16,meshI,meshT);
    sides=(opt.w&1)!=0?readMap(halfMap,meshI,meshT).xy:vec2(0);
    apart[0]=apart[1]=apart[2]=vec2(0);
    if((opt.w&2)!=0){apart[0]=apartOf(red,here);apart[2]=apartOf(blue,here);}
    reach=sqrt(12.)*node.w+abs(sides)+max(abs(apart[0]),abs(apart[2]));
    w=z=0.;lo=1.e30;hi=-1.e30;m=xz=vec2(0);mm=vec3(0);
    float support=0.;
    vec3 at=vec3((here+.5)/vec2((shape.xy/4)*4),0.);
    for(int f=0;f<opt.x;f++){
        if(frame[f].z<=0.)continue;
        at.z=float(f);
        float vote=frame[f].z*textureLod(voteMap,at,0.).x-.004;
        if(vote>0. && add(f,vote*frame[f].w))support+=vote;
    }
    // Where next to nothing shows this place, as at the border of a shaken burst, the reference does.
    if(support<.05){add(opt.z,.05-support);support=.05;}
    float light=node.x;
    if(w>1.e-6){
        vec3 c=mm-m.xxy*m.xyy/w;
        c.xz+=(.006+more.x)*w;
        vec2 h=xz-m*z/w;
        vec2 s=vec2(c.z*h.x-c.y*h.y,c.x*h.y-c.y*h.x)/(c.x*c.z-c.y*c.y);
        light=clamp((z-dot(m,s))/w,lo,hi);
    }
    light=mix(light,node.x,more.y);
    between(here,shape.xy,i,t);
    i.y-=band.x;
    vec2 a=vec2(texelFetch(tintMap,i,0).xy),b=vec2(texelFetch(tintMap,i+ivec2(1,0),0).xy);
    vec2 c=vec2(texelFetch(tintMap,i+ivec2(0,1),0).xy),d=vec2(texelFetch(tintMap,i+ivec2(1,1),0).xy);
    vec2 rb=mix(mix(a,b,t.x),mix(c,d,t.x),t.y)/4096.;
    vec3 rgb=light+vec3(rb.x,-.5*(rb.x+rb.y),rb.y);
    if((opt.w&4)!=0){
        between((here+.5)/8.-.5,shape.xy/8,i,t);
        vec4 trail=readMap(trailMap,i,t);
        rgb=trail.xyz+trail.w*rgb;
    }
    result[(pix.y-band.z)*shape.z+pix.x]=vec4(rgb,support);
}
)GLSL"
