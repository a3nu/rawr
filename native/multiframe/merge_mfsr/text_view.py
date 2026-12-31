from text_chart import chart,down
from text_refine import refine
import numpy as np,sys,base64
from pathlib import Path
root=Path(sys.argv[1])
print("""<!doctype html><meta charset=utf-8><title>RAWR Frame • Text test</title>
<style>body{margin:4% auto;max-width:1050px;background:#141719;color:#eee;font:16px system-ui}canvas{display:block;width:100%;image-rendering:pixelated;margin:5px 0 15px}select{padding:8px;margin:10px}p{color:#c1cacb}</style>
<h1>RAWR Frame · Small print</h1><p>Simulated 12-frame bursts at 230 mm. All examples use a shared square-root display curve. Pixel enlargement reveals the sampled data. Reference lettering was withheld from the reconstruction.</p>
<select id="casePick"></select><select id="isoPick"><option>100</option><option>1600</option><option>6400</option><option>12800</option></select>
<select id="sizePick"><option>1.5</option><option selected>2</option></select> ×
<div id="charts"></div><script>const sets={};""")
for seed in [0,2]:
    for kind in range(5):
        target=chart(seed,kind)
        key=str(seed)+str(kind)
        name=('Sans' if not seed else 'Serif')+' · '+['Print','Colour','Shadow','Bright','Blank'][kind]
        print(f'casePick.add(new Option("{name}","{key}"));')
        with open(root/(key+'.raw'),'rb') as src,open(root/(key+'.bin'),'rb') as f:
            for _ in range(8):
                iso,mm=np.fromfile(src,'f',2).astype(int)
                raw=np.fromfile(src,'f',12*64*96).reshape(12,64,96)
                flow=np.fromfile(f,'f',12*64*96*3).reshape(12,64,96,3)
                for z in [1.5,2]:
                    base=np.fromfile(f,'f',int(z*z*24*96*3)).reshape(int(z*24),int(z*96),3).astype(float)
                    if mm!=230:continue
                    sets=[base,refine(base,raw,flow,iso,z,True,True),down(target[240:528],int(12/z))]
                    val=[base64.b64encode(np.rint(255*np.sqrt(im.clip(0,1))).astype('uint8').tobytes()).decode() for im in sets]
                    print(f'sets["{key}-{iso}-{z}"]={val};')
print("""function show(){
charts.replaceChildren()
const z=+sizePick.value
sets[casePick.value+'-'+isoPick.value+'-'+z].forEach((s,i)=>{
const c=document.createElement('canvas')
c.width=z*96
c.height=z*24
const ctx=c.getContext('2d'),im=ctx.createImageData(c.width,c.height),a=atob(s)
for(let j=0;j<a.length/3;j++){for(let k=0;k<3;k++)im.data[4*j+k]=a.charCodeAt(3*j+k)
im.data[4*j+3]=255}
ctx.putImageData(im,0,0)
charts.append(['Base merge','Selective correction','Reference at output size'][i],c)
})}
document.onchange=show
show()</script>""")
