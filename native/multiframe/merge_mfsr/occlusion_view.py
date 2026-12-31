"""Offline viewer for numerical simulations. Identical display curve in JS."""
import base64
import json
from pathlib import Path
import sys
import numpy as np


root = Path(sys.argv[1])
cases={}
def pack(im):
    return base64.b64encode(np.rint(im*65535).astype('<u2').tobytes()).decode()
examples = {'Diagonal crossing':'diagonal','Thin post':'post','Reversing motion':'return',
            'Colour detail':'colour','Crossing without roll':'cross','Camera roll':'roll','Static':'still'}
for label,key in examples.items():
    for seed in [3,1,2]:
        for iso in [800,12800]:
            with np.load(root/(key+str(seed))/f'example{iso}.npz') as f:
                images={name:pack(f[name][8:40,16:176]) for name in
                        ['before','weighted','gated','fallback','hard','truth']}
                images['mask']=pack(np.repeat(f['strength'][8:40,16:176,None],3,axis=2))
            cases.setdefault(label,{})[f'{seed}-{iso}']=images
print("""<!doctype html><html lang="en"><meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>RAWR Frame • Moving subject comparison</title><style>
body{background:#141718;color:#e8eaea;font:16px system-ui;margin:4% auto;padding:0 18px;max-width:930px}
h1{font-weight:580;letter-spacing:-1px;margin:8px 0}small{color:#9ad5bf;letter-spacing:2px}
p{color:#b3bdbc;line-height:1.55}select{background:#252b2b;color:white;border:1px solid #546461;
border-radius:6px;padding:8px;font:inherit;max-width:100%}
nav{display:flex;gap:14px;flex-wrap:wrap}label{display:grid;gap:5px;font-size:14px}
canvas{display:block;width:100%;image-rendering:pixelated;margin:8px 0 18px}
h2{font-size:16px;font-weight:500}footer{font-size:14px;color:#adbcba}</style>
<small>RAWR FRAME &nbsp; / &nbsp; MFSR 15</small><h1>Moving subject comparison</h1>
<p>Simulated 12-frame bursts · 230 mm motion profile · 2× output</p>
<nav><label>Scene<select id="scene"></select></label>
<label>Burst<select id="seed"><option value="3">Validation</option><option value="1">Development A</option><option value="2">Development B</option></select></label>
<label>ISO<select id="iso"><option>800</option><option>12800</option></select></label>
<label>Method<select id="mode"><option value="gated">Stage 15 · Regional</option>
<option value="weighted">Soft weights everywhere</option><option value="hard">Hard rejection</option>
<option value="fallback">Native fallback</option></select></label>
<label>Exposure<select id="gain"><option value="1">0 EV</option><option value="2">+1 EV</option>
<option value="4">+2 EV</option></select></label></nav><main></main>
<footer>The map shows where the regional method changes the Stage 14 blend. White allows full replacement. Black preserves Stage 14. The map is independent of the method dropdown. The reference comes from the simulation and is used for scoring only.</footer>
<script>const cases=""")
print(json.dumps(cases))
print(""";const pick=id=>document.getElementById(id);
for(const name of Object.keys(cases))pick('scene').add(new Option(name,name));
function draw(){
const z=2,data=cases[pick('scene').value][pick('seed').value+'-'+pick('iso').value];
const dst=document.querySelector('main');dst.replaceChildren();
const decode=key=>new Uint16Array(Uint8Array.from(atob(data[key]),c=>c.charCodeAt(0)).buffer);
const a=decode('before'), b=decode(pick('mode').value), t=decode('truth');
const mask=decode("mask");const gain=Number(pick('gain').value);
for(const [title,img] of [['Stage 14',a],['Selected method',b],['Reference',t],['Regional blend map',null]]){
const h=document.createElement('h2');h.textContent=title;
const c=document.createElement('canvas');c.width=80*z;c.height=16*z;
const ctx=c.getContext('2d'), pixels=ctx.createImageData(c.width,c.height);
for(let i=0;i<c.width*c.height;i++){
for(let j=0;j<3;j++){const k=i*3+j;
const v=(img?gain*img[k]:mask[k])/65535;
pixels.data[4*i+j]=255*(v<=.0031308?12.92*v:1.055*v**(1/2.4)-.055);}
pixels.data[4*i+3]=255;}
ctx.putImageData(pixels,0,0);dst.append(h,c);}}
document.querySelector('nav').onchange=draw;draw();</script></html>""")
