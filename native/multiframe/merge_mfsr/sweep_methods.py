"""Deterministic alternatives operating on Stage 11 intermediates."""
import numpy as np
from scipy.ndimage import gaussian_filter, median_filter

L = np.array([.25,.5,.25])

def candidates(im,mask,iso,z,u,v,sigma,step,safe):
    def blur(x,r):
        return gaussian_filter(x,(r*z,r*z)+( (0,) if x.ndim==3 else ()))
    y = im@L
    def shift(d):
        return im+np.clip(d,-im.min(2),1-im.max(2))[...,None]
    def change(d):
        return np.clip(im+d,0,1)
    yield 'stage11', im
    yield 'stage9', safe
    m = blur(y,1)
    var = np.maximum(blur(y*y,1)-m*m,0)
    sd = np.sqrt(var)
    snr = sd/(sigma+.0001)
    stable = (~mask).astype(float)
    strength = np.clip((snr-.55)/1.8,0,1)
    # Additional RAW detail with different split-frame consistency rules.
    avg = .5*(u+v)
    coherence = np.clip(2*u*v/(u*u+v*v+.08*sigma**2+1e-12),0,1)
    for name,d in [('repeat',step),('mean',avg),('harmonic',avg*coherence),
                   ('soft',np.sign(avg)*np.maximum(abs(avg)-.35*sigma,0)),
                   ('coarse',blur(avg,.65)),('fine',avg-blur(avg,.65))]:
        yield name, shift(stable*strength*np.clip(d,-.25*sd,.25*sd))
    # Luma detail controls and noise shrinkage.
    fine = y-blur(y,.52)
    mid = y-m-fine
    yield 'unsharp',shift(.4*fine)
    yield 'bands',shift(stable*strength*(.35*fine+.14*mid))
    yield 'median',shift(.4*(median_filter(y,3)-y))
    yield 'wiener',shift((m-y)*np.minimum(1,.16*sigma**2/(var+1e-10)))
    yield 'softwave',shift(-np.clip(fine,-.12*sigma,.12*sigma))
    # Along-edge smoothing favours the pair nearest the centre.
    pad = np.pad(y,1,mode='reflect')
    def offset(j,i):
        return pad[1+j:1+j+y.shape[0],1+i:1+i+y.shape[1]]
    pairs = [(offset(j,i),offset(-j,-i)) for j,i in [(0,1),(1,0),(1,1),(1,-1)]]
    w = np.array([1/((a-y)**2+(b-y)**2+.2*sigma**2+1e-10) for a,b in pairs])
    directional = np.average([.5*(a+b)-y for a,b in pairs],axis=0,weights=w)
    yield 'direction',shift(.65*directional)
    # Colour noise control. The guided slope predicts local colour
    # differences from brightness, leaving the high frequency luma intact.
    c = im-y[...,None]
    cm = blur(c,1)
    cv = np.maximum(blur(c*c,1)-cm*cm,0)
    cov = blur(c*y[...,None],1)-cm*m[...,None]
    eps = (.35*sigma)**2+1e-8
    slope = cov/(var+eps)[...,None]
    pred = cm+(y-m)[...,None]*slope
    residual = np.maximum(cv-cov*slope,0).mean(2)
    shrink = np.minimum(1,.22*sigma**2/(residual+1e-9))
    guided = (pred-c)*shrink[...,None]
    yield 'chroma',change(cm-c)
    yield 'guided',change(pred-c)
    yield 'adaptive',change(guided)
    yield 'wide',change(blur(c,2)-c)
    # Combined controls. Guard against clipping and temporal drift.
    low = np.clip(1-snr/1.5,0,1)
    denoise = low*(.4*directional-.55*fine-.22*mid)
    crisp = stable*strength*np.clip(.8*avg*coherence+.22*fine,-.25*sd,.25*sd)
    for name,d in [('smooth',denoise),('crisp',crisp),('dual',denoise+crisp),
                   ('balanced',denoise+.5*crisp)]:
        yield name,change(guided+d[...,None])
    yield 'guarded',change(stable[...,None]*(guided+(denoise+crisp)[...,None]))
    # Second pass on development data. Separate flat-region noise control,
    # fine brightness residuals and colour correction. No scene labels.
    hf = avg-blur(avg,.65)
    band = stable*strength*np.clip(hf,-.25*sd,.25*sd)
    flat = np.clip((.58-blur(snr,1.4))/.24,0,1)
    light = np.clip((m-.10)/.16,0,1)
    # Strong chroma variations may be genuine edges. Reduce the step there.
    neutral = np.clip(1-np.sqrt(cv.mean(2))/(.028+.8*sigma),0,1)
    tint = guided*neutral[...,None]
    quiet = flat*denoise
    for name,delta in [('tint',tint),('flat_only',quiet[...,None]),
                       ('light_band',(light*band)[...,None]),
                       ('restricted',tint+quiet[...,None]),
                       ('select',tint+(quiet+.75*light*band)[...,None]),
                       ('select_half',tint+(quiet+.375*light*band)[...,None]),
                       ('select_full',tint+(quiet+light*band)[...,None])]:
        yield name,change(stable[...,None]*delta)
