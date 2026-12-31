"""Offline viewer for numerical simulations. Identical display curve in JS."""
import base64
import json
from pathlib import Path
import sys
import numpy as np
from sweep_methods import candidates

root = Path(sys.argv[1])
cases={}
def pack(im):
    return base64.b64encode(np.rint(im*65535).astype('<u2').tobytes()).decode()
examples = {'Foliage':'leaves2','Fabric':'weave2','Hair':'hair2','Brick':'brick2',
            'Colour stripes':'colourgrid2','Dim texture':'night2','Bark':'bark2',
            'Frequency sweep':'chirp2','Flat shadow':'flat3','Moving object':'motion2',
            'Repeating motion':'jitter2','Print':'20','Colour type':'21','Shadow type':'22'}
for label,key in examples.items():
    for scale in (1.5,2.):
        i=7 if key.isdigit() else 6
        with np.load(root/f'{key}_{i}_{scale}.npz') as f:
            inputs=dict(f)
        target=inputs.pop('truth')
        assert int(inputs.pop('mm'))==230 and int(inputs['iso'])==12800
        crop=np.s_[int(scale*4):int(scale*20),int(scale*8):int(scale*88)]
        images={name:pack(a[crop]) for name,a in candidates(**inputs)
                if name in ['stage11','select_half','select_full','unsharp','adaptive','fine']}
        images['target']=pack(target[crop])
        cases.setdefault(label,{})[str(float(scale))]=images
print("""<!doctype html><html lang="en"><meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>RAWR Frame • Detail comparison</title><style>
body{background:#141718;color:#e8eaea;font:16px system-ui;margin:4% auto;padding:0 18px;max-width:930px}
h1{font-weight:580;letter-spacing:-1px;margin:8px 0}small{color:#9ad5bf;letter-spacing:2px}
p{color:#b3bdbc;line-height:1.55}select{background:#252b2b;color:white;border:1px solid #546461;
border-radius:6px;padding:8px;font:inherit;max-width:100%}
nav{display:flex;gap:14px;flex-wrap:wrap}label{display:grid;gap:5px;font-size:14px}
canvas{display:block;width:100%;image-rendering:pixelated;margin:8px 0 18px}
h2{font-size:16px;font-weight:500}footer{font-size:14px;color:#adbcba}</style>
<small>RAWR FRAME &nbsp; / &nbsp; MFSR 12</small><h1>Detail comparison</h1>
<p>Simulated 12-frame bursts · 230 mm motion profile · ISO 12,800</p>
<nav><label>Scene<select id="scene"></select></label>
<label>Scale<select id="scale"><option value="2.0">2×</option><option value="1.5">1.5×</option></select></label>
<label>Method<select id="mode"><option value="select_half">Stage 12 · Conservative</option>
<option value="select_full">Full strength</option><option value="unsharp">Unsharp mask</option>
<option value="adaptive">Adaptive colour</option><option value="fine">Fine residual</option></select></label>
<label>Exposure<select id="gain"><option value="1">0 EV</option><option value="2">+1 EV</option>
<option value="4">+2 EV</option></select></label></nav><main></main>
<footer>All images use the same display curve. The last panel shows absolute differences in linear RGB multiplied by 16 before display. Brighter areas show larger edits. The reference is available only for scoring. Motion crops here include more background than the numerical scoring region.</footer>
<script>const cases=""")
print(json.dumps(cases))
print(""";const pick=id=>document.getElementById(id);
for(const name of Object.keys(cases))pick('scene').add(new Option(name,name));
function draw(){
const z=Number(pick('scale').value), data=cases[pick('scene').value][z.toFixed(1)];
const dst=document.querySelector('main');dst.replaceChildren();
const decode=key=>new Uint16Array(Uint8Array.from(atob(data[key]),c=>c.charCodeAt(0)).buffer);
const a=decode('stage11'), b=decode(pick('mode').value), t=decode('target');
const gain=Number(pick('gain').value);
for(const [title,img] of [['Stage 11',a],['Selected method',b],['Reference',t],['Change ×16',null]]){
const h=document.createElement('h2');h.textContent=title;
const c=document.createElement('canvas');c.width=80*z;c.height=16*z;
const ctx=c.getContext('2d'), pixels=ctx.createImageData(c.width,c.height);
for(let i=0;i<c.width*c.height;i++){
for(let j=0;j<3;j++){const k=i*3+j;
const v=(img?gain*img[k]:16*Math.abs(a[k]-b[k]))/65535;
pixels.data[4*i+j]=255*(v<=.0031308?12.92*v:1.055*v**(1/2.4)-.055);}
pixels.data[4*i+3]=255;}
ctx.putImageData(pixels,0,0);dst.append(h,c);}}
document.querySelector('nav').onchange=draw;draw();</script></html>""")
