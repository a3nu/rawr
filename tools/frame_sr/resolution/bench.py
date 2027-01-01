# /// script
# requires-python = ">=3.10"
# dependencies = ["numpy", "scipy", "pillow", "colour-demosaicing"]
# ///
"""Does MFSR add real detail, or only enlarge? Simulated bursts of text, asphalt and woven fabric, scored against the scene.

uv run --no-project tools/frame_sr/resolution/bench.py CAPTURE_BINARY OUT_DIR [--quick]
"""
import json, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import numpy as np
from PIL import Image, ImageDraw, ImageFont
from scipy import ndimage as ndi

SIDE, SUPER, EDGE = 256, 8, 24
BIG = SIDE * SUPER
FONTS = ["/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSerif-Bold.ttf"]

def text():
    im = Image.new("L", (BIG, BIG), 205)
    d, y, k = ImageDraw.Draw(im), 40, 0
    words = "RAWR 1984 quick foxes jump; B8 S5 mW il1 rn m &%$ 0O6 dbqp ".split()
    while y < BIG - 40:
        size = [5.0, 6.0, 7.5, 10.0][k % 4] * SUPER          # letter height in photosites
        font = ImageFont.truetype(FONTS[k // 4 % 2], int(size))
        line = " ".join(words[(k * 3 + i) % len(words)] for i in range(40))
        ink = [25, 25, 120, 25][k // 2 % 4]
        d.text((30, y), line, fill=ink, font=font)
        y += int(size * 1.35); k += 1
    g = np.asarray(im, np.float32)[..., None] / 255
    # The lower third is coloured print: red, blue and yellow on white, white on green.
    v, h = np.repeat(g, 3, 2), BIG // 12
    k = ((.8 - g) / .8).clip(0, 1)
    for i, (ink, paper) in enumerate((([.60, .05, .06], [.8] * 3), ([.05, .12, .55], [.8] * 3), ([.75, .6, .08], [.8] * 3), ([.8] * 3, [.05, .35, .12]))):
        y0 = BIG - (4 - i) * h
        v[y0:y0 + h] = (np.array(paper) * (1 - k) + np.array(ink) * k)[y0:y0 + h]
    return v.astype(np.float32)

def asphalt(rng):
    # Stones of many sizes with their own brightness and tint, in dark binder, plus sand.
    owner = np.full((BIG, BIG), 1e9, np.float32); v = np.full((BIG, BIG, 3), .10, np.float32)
    for radius, count in ((3.2, 900), (1.6, 4200), (.8, 15000)):
        r = radius * SUPER
        for cx, cy, a, e, lum, tint in zip(rng.uniform(0, BIG, count), rng.uniform(0, BIG, count), rng.uniform(0, 3.14, count),
                                          rng.uniform(.55, 1, count), rng.uniform(.06, .55, count), rng.normal(0, .05, count)):
            x0, x1, y0, y1 = (int(max(0, min(BIG, t))) for t in (cx - r, cx + r + 1, cy - r, cy + r + 1))
            yy, xx = np.mgrid[y0:y1, x0:x1]
            u = (xx - cx) * np.cos(a) + (yy - cy) * np.sin(a); w = -(xx - cx) * np.sin(a) + (yy - cy) * np.cos(a)
            m = (u / r) ** 2 + (w / (r * e)) ** 2 < 1
            v[y0:y1, x0:x1][m] = lum * np.array([1 + tint, 1, 1 - tint])
    return v + (ndi.gaussian_filter(rng.normal(0, 1, (BIG, BIG)), 2) * .12)[..., None].astype(np.float32)

def fabric(rng):
    # Plain weave, threads a little over two photosites apart and wandering, in three dyes.
    y, x = np.mgrid[0:BIG, 0:BIG].astype(np.float32) / SUPER
    bend = ndi.zoom(rng.normal(0, 1, (2, 9, 9)), (1, BIG / 9, BIG / 9), order=3).astype(np.float32)
    a, b = np.radians(17), np.radians(107)
    p = 1.55 + .5 * x / SIDE                                    # thread spacing, in photosites
    u = (x * np.cos(a) + y * np.sin(a) + bend[0] * .6) / p; w = (x * np.cos(b) + y * np.sin(b) + bend[1] * .6) / p
    over = np.sign(np.sin(np.pi * u) * np.sin(np.pi * w))
    warp, weft = np.abs(np.cos(np.pi * u)), np.abs(np.cos(np.pi * w))
    shade = np.where(over > 0, .15 + .45 * warp, .10 + .35 * weft)
    dye = np.stack([np.full((BIG, BIG, 3), 1.) * c for c in ([1, .97, .9], [.95, .55, .5], [.5, .65, .95])])
    return (shade[..., None] * np.choose((y // (SIDE / 3)).astype(int).clip(0, 2)[..., None], dye)).astype(np.float32)

def boxes(v, k):
    n = v.shape[0] // k
    return v[:n * k, :n * k].reshape(n, k, n, k, -1).mean((1, 3))

def lanczos2(v):  # an enlargement as any photo editor does it
    return np.stack([np.asarray(Image.fromarray(v[..., c].astype(np.float32), "F").resize((2 * v.shape[1], 2 * v.shape[0]), Image.LANCZOS))
                     for c in range(3)], -1)

def luma(v): return v @ np.array([.25, .5, .25])

def score(v, truth):
    e = 2 * EDGE
    a, t = (q[e:-e, e:-e] for q in (v, truth))
    la, lt = luma(a), luma(t)
    win = np.hanning(la.shape[0])[:, None] * np.hanning(la.shape[0])[None]
    A, T = (np.fft.fft2((q - q.mean()) * win) for q in (la, lt))
    f = np.fft.fftfreq(la.shape[0], .5)                          # cycles per sensor photosite
    r = np.hypot(f[:, None], f[None])
    frc = []
    for lo in np.arange(.05, 1., .05):
        m = (r >= lo) & (r < lo + .05)
        frc.append((lo + .025, float(np.real((A[m] * T[m].conj()).sum()) / np.sqrt((abs(A[m]) ** 2).sum() * (abs(T[m]) ** 2).sum()))))
    limit = next((x for x, c in frc if c < .5), 1.)
    beyond = (r > .5) & (r < .8)
    fine = float(np.real((A[beyond] * T[beyond].conj()).sum()) / np.sqrt((abs(A[beyond]) ** 2).sum() * (abs(T[beyond]) ** 2).sum()))
    chroma = np.stack([a[..., 0] - a[..., 1], a[..., 2] - a[..., 1]]) - np.stack([t[..., 0] - t[..., 1], t[..., 2] - t[..., 1]])
    return dict(error=100 * float(np.sqrt(((la - lt) ** 2).mean())), false_colour=100 * float(np.sqrt((chroma ** 2).mean())),
                limit=round(limit, 3), fine=fine, frc=frc)

def demosaic(first):
    from colour_demosaicing import demosaicing_CFA_Bayer_Menon2007 as menon
    return np.asarray(menon(first, "RGGB"), np.float32)

def main():
    capture, out = Path(sys.argv[1]).resolve(), Path(sys.argv[2]); out.mkdir(parents=True, exist_ok=True)
    quick = "--quick" in sys.argv
    rng = np.random.default_rng(5)
    scenes = {"text": text(), "asphalt": asphalt(rng), "weave": fabric(rng)}
    # Cloth as it is photographed: with a printed label. "weave" has nothing but repeating threads, the aligner's worst case.
    scenes["fabric"] = scenes["weave"].copy()
    w, h = int(BIG * .42), int(BIG * .3)
    scenes["fabric"][BIG // 2:BIG // 2 + h, BIG // 3:BIG // 3 + w] = scenes["text"][:h, :w]
    jobs = []
    for name, sharp in scenes.items():
        for lens, blur in (("sharp", .35), ("soft", .8)):
            v = np.stack([ndi.gaussian_filter(sharp[..., c], blur * SUPER) for c in range(3)], -1).clip(0, 1).astype(np.float32)
            v.tofile(out / f"{name}_{lens}.scene"); np.save(out / f"{name}_{lens}_truth.npy", boxes(v, SUPER // 2))
            np.save(out / f"{name}_{lens}_perfect.npy", boxes(v, SUPER).astype(np.float32))
            if quick and lens == "soft": continue
            for iso, shot, n in ((100, 1e-4, 12), (800, 8e-4, 12), (3200, 3.2e-3, 24)):
                if quick and iso != 100: continue
                for layout in ("bayer", "quad", "remosaic"): jobs.append((name, lens, iso, shot, n, layout))
    def run(job):
        name, lens, iso, shot, n, layout = job
        stem = out / f"{name}_{lens}_{iso}_{layout}"
        used, drift = subprocess.run([capture, out / f"{name}_{lens}.scene", str(SIDE), str(SUPER), layout, str(shot), str(n), "3", stem],
                                  check=True, capture_output=True, text=True).stdout.split()
        truth = np.load(out / f"{name}_{lens}_truth.npy")
        rows = {}
        if layout != "quad":                                   # an ordinary demosaicer needs Bayer
            first = np.fromfile(f"{stem}.first", np.float32).reshape(SIDE, SIDE)
            rows["one frame, enlarged"] = lanczos2(demosaic(first))
        rows["stack at 1x, enlarged"] = lanczos2(np.fromfile(f"{stem}.stack", np.float32).reshape(SIDE, SIDE, 3))
        rows["perfect 12 MP photo, enlarged"] = lanczos2(np.load(out / f"{name}_{lens}_perfect.npy"))
        rows["MFSR 2x"] = np.fromfile(f"{stem}.sr", np.float32).reshape(2 * SIDE, 2 * SIDE, 3)
        for k, v in rows.items(): np.save(f"{stem}_{k.split(',')[0].replace(' ', '_')}.npy", v.astype(np.float32))
        return dict(scene=name, lens=lens, iso=iso, frames=n, used=int(used), drift=float(drift), layout=layout, rows={k: score(v, truth) for k, v in rows.items()})
    with ThreadPoolExecutor(2) as pool: results = list(pool.map(run, jobs))
    (out / "results.json").write_text(json.dumps(results, indent=1))
    print(f"{'scene':8} {'lens':5} {'ISO':>4} {'input':8} {'used':>5} {'align':>5}  {'method':30} {'error':>6} {'colour':>6} {'limit':>6} {'fine':>6}")
    for r in results:
        for k, s in r["rows"].items():
            print(f"{r['scene']:8} {r['lens']:5} {r['iso']:4} {r['layout']:8} {r['used']:2}/{r['frames']:2} {r['drift']:5.2f}  {k:30} {s['error']:6.2f} {s['false_colour']:6.2f} {s['limit']:6.3f} {s['fine']:6.2f}")

main()
