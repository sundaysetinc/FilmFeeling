#!/usr/bin/env python3
"""Per-image tone and colour statistics for a folder of Rec.709 stills, plus the median across them."""
import sys, glob, os, numpy as np
from PIL import Image
sys.path.insert(0, os.path.dirname(__file__))
from analyze_refs import linear_to_oklab, decode_rec709_display, circ_mean_deg, ang_diff

def stats(path):
    im = Image.open(path).convert("RGB"); im.thumbnail((1200, 1200))
    v = np.asarray(im, dtype=np.float32).reshape(-1, 3) / 255
    luma = v @ np.array([0.2126, 0.7152, 0.0722])          # Rec.709 Y' (waveform %)
    lab = linear_to_oklab(decode_rec709_display(v))
    L, a, b = lab.T; C = np.hypot(a, b); H = np.degrees(np.arctan2(b, a)) % 360
    s = {}
    for p in (0.5, 2, 50, 98, 99.5): s[f"Y'p{p}"] = np.percentile(luma, p) * 100
    # neutral tint by band (near-grey pixels), in OkLab a/b x1000
    for band, lo, hi in (("shad", 0, .2), ("mid", .2, .6), ("high", .6, 1.01)):
        sel = (C < 0.02) & (luma >= lo) & (luma < hi)
        s[f"{band}_a"] = a[sel].mean() * 1000 if sel.sum() > 300 else np.nan
        s[f"{band}_b"] = b[sel].mean() * 1000 if sel.sum() > 300 else np.nan
    # chroma by luma band (all pixels)
    for band, lo, hi in (("shad", 0, .2), ("mid", .2, .6), ("high", .6, 1.01)):
        sel = (luma >= lo) & (luma < hi)
        s[f"C_{band}"] = np.median(C[sel]) * 100 if sel.sum() > 300 else np.nan
    s["C_p95"] = np.percentile(C, 95) * 100
    # where key hue families sit (circular mean hue) and how saturated their vivid part is
    for name, lo, hi in (("skin/orange", 30, 80), ("yellow", 80, 115), ("green", 115, 165), ("sky/cyan-blue", 190, 270)):
        sel = (C > 0.03) & (H >= lo) & (H < hi)
        if sel.sum() > 500:
            s[f"h_{name}"] = circ_mean_deg(H[sel]); s[f"C90_{name}"] = np.percentile(C[sel], 90) * 100
        else:
            s[f"h_{name}"] = s[f"C90_{name}"] = np.nan
    return s

files = sorted(glob.glob(os.path.join(sys.argv[1], "*")), key=lambda f: (len(f), f))
rows = {os.path.basename(f): stats(f) for f in files}
keys = list(next(iter(rows.values())))
print("image   " + " ".join(f"{k[:11]:>11}" for k in keys))
for n, s in rows.items():
    print(f"{n:7} " + " ".join(f"{s[k]:11.1f}" for k in keys))
print("MEDIAN  " + " ".join(f"{np.nanmedian([s[k] for s in rows.values()]):11.1f}" for k in keys))
print("IQR     " + " ".join(f"{np.subtract(*np.nanpercentile([s[k] for s in rows.values()], [75, 25])):11.1f}" for k in keys))
