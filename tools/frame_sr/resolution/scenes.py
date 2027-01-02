# /// script
# requires-python = ">=3.10"
# dependencies = ["numpy", "scipy", "pillow"]
# ///
"""Coloured scenes after the owner's phone photos: a door, printed packaging with a pink cone, foliage and hair.

uv run --no-project tools/frame_sr/resolution/scenes.py OUT_DIR
Writes NAME.scene for the capture program (256 8 ...) and NAME_t.npy, the truth at twice the sensor's pixels.
"""
import sys
from pathlib import Path
import numpy as np
from PIL import Image,ImageDraw,ImageFont
from scipy import ndimage as ndi
S,K=256,8;B=S*K
OUT=Path(sys.argv[1]);OUT.mkdir(parents=True,exist_ok=True)
F='/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf'; f=lambda n:ImageFont.truetype(F,int(n*K))
def C(c): return (np.array(c)/255)**2.2
def save(n,v,b):
    w=np.stack([ndi.gaussian_filter(v[...,c].astype(np.float32),b*K) for c in range(3)],-1).astype(np.float32); w.tofile(OUT/f'{n}.scene')
    k=K//2;m=B//k; np.save(OUT/f'{n}_t.npy',w.reshape(m,k,m,k,3).mean((1,3)))
# door: near vertical frames, sharp lens
im=Image.new('RGB',(B,B),(196,196,186));d=ImageDraw.Draw(im)
def strip(x,w,t,c): d.polygon([(x*K,0),((x+w)*K,0),((x+w+t)*K,B),((x+t)*K,B)],fill=c)
strip(25,34,.7,(92,55,42));strip(59,8,.7,(190,202,214));strip(67,38,.7,(60,75,88))
for y in(60,110,112,170): d.rectangle([67.5*K,y*K,105*K,(y+6)*K],fill=(110,128,142))
strip(105,10,2.5,(92,104,116));strip(115,24,2.5,(178,186,204)); d.ellipse([121*K,60*K,133*K,72*K],fill=(205,200,185)); d.ellipse([122*K,130*K,132*K,140*K],fill=(50,25,20))
strip(139,20,8,(150,165,170));strip(165,6,20,(190,60,90));strip(180,12,30,(200,70,100));strip(215,3,-10,(30,30,30));strip(230,1.5,3,(30,30,30));strip(240,3,0,(40,90,50))
save('door',C(np.asarray(im,np.float32)),.45)
# cup: saturated graphics, and the pink cone
im=Image.new('RGB',(B,B),(175,25,28));d=ImageDraw.Draw(im)
def el(x,y,a,b,c): d.ellipse([(x-a)*K,(y-b)*K,(x+a)*K,(y+b)*K],fill=c)
d.text((14*K,10*K),'Merry',fill=(40,130,90),font=f(15),stroke_width=int(1.5*K),stroke_fill=(215,200,190)); d.text((36*K,28*K),'Polismas',fill=(150,45,90),font=f(14),stroke_width=int(1.5*K),stroke_fill=(215,190,200))
el(50,85,32,22,(200,120,160));el(50,78,26,8,(165,30,95));el(38,86,5,5,(230,220,225));el(62,86,5,5,(230,220,225));el(38,86,2,3,(30,60,50));el(62,86,2,3,(30,60,50));d.line([(40*K,98*K),(60*K,98*K)],fill=(120,20,60),width=K)
el(100,95,24,24,(50,110,160));el(100,102,20,12,(220,205,215));el(93,82,5,6,(215,225,230));el(107,82,5,6,(215,225,230));el(93,82,2,3,(25,50,70));el(107,82,2,3,(25,50,70));el(88,108,2.5,2.5,(230,170,40))
d.rectangle([130*K,0,B,130*K],fill=(215,140,45));el(200,40,45,35,(15,110,45));d.rectangle([180*K,20*K,190*K,45*K],fill=(230,230,235));d.text((181*K,18*K),'B6',fill=(20,20,30),font=f(7))
d.text((195*K,26*K),'KODOMO',fill=(225,230,225),font=f(8));d.text((178*K,48*K),'Orange',fill=(200,50,60),font=f(11),stroke_width=K,stroke_fill=(235,225,220));d.text((150*K,100*K),'Toothpaste 180g',fill=(190,45,50),font=f(7))
d.rectangle([0,130*K,B,B],fill=(165,163,158));d.polygon([(0,200*K),(95*K,140*K),(140*K,235*K),(0,225*K)],fill=(190,85,100));d.polygon([(95*K,140*K),(110*K,137*K),(160*K,240*K),(140*K,235*K)],fill=(170,175,185));d.text((40*K,175*K),'LION',fill=(50,50,40),font=f(9))
d.rectangle([180*K,140*K,B,B],fill=(65,65,68));
for i in range(6): d.line([((185+i*12)*K,140*K),((192+i*12)*K,B)],fill=[(180,150,100),(200,40,40),(40,90,190),(230,200,40),(30,120,60),(220,220,220)][i],width=int(2.5*K))
save('cup',C(np.asarray(im,np.float32)),.6)
# foliage: overlapping leaves with veins; hair: fine curved strands; both at three depths of contrast
r=np.random.default_rng(3);im=Image.new('RGB',(B,B),(22,32,14));d=ImageDraw.Draw(im)
for i in range(2600):
    x,y=r.uniform(0,B,2);a=r.uniform(0,6.3);L=r.uniform(3,13)*K*(1-.5*i/2600);w=L*r.uniform(.2,.42);c=np.array([70,110,30])*r.uniform(.4,1.7)+np.array([r.uniform(0,35),0,0])
    u=np.array([np.cos(a),np.sin(a)]);v=np.array([-u[1],u[0]]);p=[(x,y)+u*L*t+v*w*np.sin(np.pi*t)*s for s,ts in((1,np.linspace(0,1,9)),(-1,np.linspace(1,0,9))) for t in ts]
    d.polygon([tuple(q) for q in p],fill=tuple(int(min(255,k)) for k in c)); d.line([(x,y),tuple((x,y)+u*L)],fill=tuple(int(min(255,k*1.35+8)) for k in c),width=max(1,int(.35*K)))
save('foliage',C(np.asarray(im,np.float32)),.45)
im=Image.new('RGB',(B,B),(178,140,115));d=ImageDraw.Draw(im)
for i in range(1500):
    x=r.uniform(-60,B+60);a=r.normal(0,.12);k=r.normal(0,.00012);t=np.arange(0,B+40,24);c=np.array([88,58,38])*r.uniform(.35,1.9)
    d.line([tuple(q) for q in np.stack([x+a*t+k*t*t,t],1)],fill=tuple(int(min(255,z)) for z in c),width=int(r.uniform(.35,1.1)*K))
save('hair',C(np.asarray(im,np.float32)),.45)
# rim: a blown window strip between a grey frame and a pale one, as a lens draws it: with a soft foot
im=Image.new('RGB',(B,B),(70,76,90));d=ImageDraw.Draw(im)
strip(60,45,.4,(150,154,172));strip(117,8,.4,(150,160,170));strip(125,30,.6,(216,224,212));strip(155,2,.6,(150,160,150));strip(157,28,.6,(220,228,216));strip(185,30,.6,(214,220,206));strip(215,45,.6,(200,204,190))
v=C(np.asarray(im,np.float32)); m=Image.new('L',(B,B));d=ImageDraw.Draw(m)
for x in(105,188): d.polygon([(x*K,0),((x+12)*K,0),((x+12.5)*K,B),((x+.5)*K,B)],fill=255)
m=np.asarray(m,np.float32)[...,None]/255
save('rim',v*(1-m)+4*m,.9)
# glint: the foliage with small mirrors of the sky on its leaves, up to several times white
v=np.fromfile(OUT/'foliage.scene',np.float32).reshape(B,B,3);m=np.zeros((B,B),np.float32)
for i in range(500):
    x,y=r.uniform(8*K,B-8*K,2);a=r.uniform(.9,2.2);L=r.uniform(.8,3.5)*K;w=L*r.uniform(.25,.6);R=int(L+2)
    yy,xx=np.mgrid[-R:R+1,-R:R+1];u=xx*np.cos(a)+yy*np.sin(a);t=-xx*np.sin(a)+yy*np.cos(a)
    q=m[int(y)-R:int(y)+R+1,int(x)-R:int(x)+R+1];q[(u/L)**2+(t/w)**2<1]=r.uniform(.25,1)**2*3
save('glint',v*(m[...,None]==0)+m[...,None]*np.array([.92,1,1.05],np.float32),.5)
