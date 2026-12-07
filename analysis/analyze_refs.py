#!/usr/bin/env python3
"""
analyze_refs.py - find the colour tendencies your reference movies have in common.

Folder layout:
    refs/<movie-name>/*.png|jpg|tif     one folder per movie (frame grabs, Rec.709)
    refs/_baseline/*                     optional: your own footage, plain Rec.709 conversion

For every movie it measures, in OkLab (a perceptual colour space):
  - hue vs saturation   : do the saturated pixels of a hue sit at a different hue than its pale ones?
  - hue vs brightness   : do the dark pixels of a hue sit at a different hue than its bright ones?
  - density             : are the saturated pixels of a hue darker than its pale ones?
  - saturation rolloff  : how saturated a hue is in shadows vs highlights
  - neutral tint        : the colour cast of near-grey pixels in shadows / mids / highlights
  - tone                : black level, midtone and highlight percentiles of lightness

A tendency is reported as COMMON when at least --agree of the movies point the same way,
each clearly above its own noise (estimated by leaving one image out at a time), and the
median size is above a minimum. With a baseline, every value is measured
relative to the baseline first, which separates "the look" from "what is in the frame".

Usage:
    python3 analyze_refs.py refs/ --out report
"""
import argparse, json, math, os, sys
import numpy as np
from PIL import Image

EXTS = {".png", ".jpg", ".jpeg", ".tif", ".tiff", ".bmp", ".webp"}

# Hue bins on the OkLab hue circle (degrees). Skin mostly falls in red/orange.
HUE_BINS = [("magenta", 330, 5), ("red", 5, 45), ("orange", 45, 80), ("yellow", 80, 115),
            ("green", 115, 165), ("cyan", 165, 230), ("blue", 230, 290), ("purple", 290, 330)]
BIN_NAMES = [b[0] for b in HUE_BINS]

MIN_PIXELS = 400          # per hue bin per movie, below this the bin is skipped
SAMPLES_PER_IMAGE = 80000 # every image gets equal weight within its movie
CHROMA_FLOOR = 0.025      # below this a pixel has no meaningful hue
WINDOW = 40.0             # half-width of each soft hue window, degrees
Z_MIN = 2.0               # a movie only votes when its value is this many standard errors from 0
NEUTRAL_MAX = 0.03        # pixels counted as "near grey" for tint
THRESH = {"hue_vs_sat": 2.0, "hue_vs_light": 2.0, "density": 0.01, "sat_rolloff": 0.05,
          "tint": 0.002, "tone": 0.01}


# ------------------------------------------------------------------ colour maths
def decode_rec709_display(v):
    """Frame grabs are display-referred Rec.709 (BT.1886, gamma 2.4)."""
    return np.power(np.clip(v, 0, 1), 2.4)


def linear_to_oklab(rgb):
    M1 = np.array([[0.4122214708, 0.5363325363, 0.0514459929],
                   [0.2119034982, 0.6806995451, 0.1073969566],
                   [0.0883024619, 0.2817188376, 0.6299787005]])
    M2 = np.array([[0.2104542553, 0.7936177850, -0.0040720468],
                   [1.9779984951, -2.4285922050, 0.4505937099],
                   [0.0259040371, 0.7827717662, -0.8086757660]])
    lms = np.cbrt(rgb @ M1.T)
    return lms @ M2.T


def circ_mean_deg(h, w=None):
    r = np.deg2rad(h)
    w = np.ones_like(r) if w is None else w
    return math.degrees(math.atan2((np.sin(r) * w).sum(), (np.cos(r) * w).sum())) % 360


def ang_diff(a, b):
    """Signed a - b in degrees, in (-180, 180]."""
    return (a - b + 180) % 360 - 180


def hue_name(h):
    h %= 360
    for name, lo, hi in HUE_BINS:
        if (lo <= h < hi) if lo < hi else (h >= lo or h < hi):
            return name
    return "?"


def in_bin(h, lo, hi):
    return (h >= lo) & (h < hi) if lo < hi else (h >= lo) | (h < hi)


# ------------------------------------------------------------------ loading
def load_movie(folder, rng):
    """Returns one OkLab pixel array per image (equal sample count per image)."""
    files = sorted(f for f in os.listdir(folder) if os.path.splitext(f)[1].lower() in EXTS)
    images = []
    for f in files:
        img = Image.open(os.path.join(folder, f)).convert("RGB")
        img.thumbnail((1600, 1600))
        px = np.asarray(img, dtype=np.float32).reshape(-1, 3) / 255.0
        idx = rng.choice(len(px), size=min(SAMPLES_PER_IMAGE, len(px)), replace=len(px) < SAMPLES_PER_IMAGE)
        images.append(linear_to_oklab(decode_rec709_display(px[idx])))
    return images


# ------------------------------------------------------------------ measurements
def measure(lab):
    L, a, b = lab[:, 0], lab[:, 1], lab[:, 2]
    C = np.hypot(a, b)
    H = np.degrees(np.arctan2(b, a)) % 360
    m = {}

    q = np.percentile(L, [1, 5, 50, 95, 99])
    for name, v in zip(["black_p1", "shadow_p5", "median", "highlight_p95", "white_p99"], q):
        m[f"tone/{name}"] = float(v)

    neutral = C < NEUTRAL_MAX
    for band, lo, hi in [("shadows", 0.0, 0.4), ("mids", 0.4, 0.75), ("highlights", 0.75, 1.01)]:
        sel = neutral & (L >= lo) & (L < hi)
        if sel.sum() >= MIN_PIXELS:
            m[f"tint/{band}/a(+magenta -green)"] = float(a[sel].mean())
            m[f"tint/{band}/b(+yellow -blue)"] = float(b[sel].mean())

    chromatic = C >= CHROMA_FLOOR
    for name, lo, hi in HUE_BINS:
        centre = ((lo + (hi if hi > lo else hi + 360)) / 2) % 360
        d = np.abs(ang_diff(H, centre))
        w = np.where(chromatic & (d < WINDOW), np.cos(np.pi / 2 * d / WINDOW) ** 2, 0.0)
        sel = w > 0.05
        if sel.sum() < MIN_PIXELS:
            continue
        h, c, l, w = H[sel], C[sel], L[sel], w[sel]
        c_lo, c_hi = np.percentile(c, [33.3, 66.7])
        l_lo, l_hi = np.percentile(l, [33.3, 66.7])
        pale, vivid = c <= c_lo, c >= c_hi
        dark, bright = l <= l_lo, l >= l_hi
        m[f"hue_vs_sat/{name}"] = ang_diff(circ_mean_deg(h[vivid], w[vivid]), circ_mean_deg(h[pale], w[pale]))
        m[f"hue_vs_light/{name}"] = ang_diff(circ_mean_deg(h[dark], w[dark]), circ_mean_deg(h[bright], w[bright]))
        m[f"density/{name}"] = float(np.average(l[vivid], weights=w[vivid]) - np.average(l[pale], weights=w[pale]))
        m[f"sat_rolloff/{name}"] = float(math.log2(np.average(c[dark], weights=w[dark]) /
                                                   np.average(c[bright], weights=w[bright])))
    return m


# ------------------------------------------------------------------ wording
def describe(key, v):
    kind, *rest = key.split("/")
    hue = rest[0] if rest else ""
    if kind in ("hue_vs_sat", "hue_vs_light"):
        centre = {n: ((lo + (hi if hi > lo else hi + 360)) / 2) % 360 for n, lo, hi in HUE_BINS}[hue]
        toward = hue_name(centre + (40 if v > 0 else -40))
        cond = "as it saturates" if kind == "hue_vs_sat" else "in its darker values"
        return f"{hue} leans toward {toward} {cond} ({v:+.1f} deg)"
    if kind == "density":
        return f"vivid {hue} is {'darker' if v < 0 else 'brighter'} than pale {hue} ({v:+.3f} L)"
    if kind == "sat_rolloff":
        return f"{hue} is {'more' if v > 0 else 'less'} saturated in shadows than highlights ({v:+.2f} stops of chroma)"
    if kind == "tint":
        band, axis = rest
        if axis.startswith("a"):
            return f"{band} neutrals lean {'magenta' if v > 0 else 'green'} ({v:+.4f} a)"
        return f"{band} neutrals lean {'warm/yellow' if v > 0 else 'cool/blue'} ({v:+.4f} b)"
    if kind == "tone":
        return f"{hue} lightness {v:+.3f}"
    return f"{key} {v:+.3f}"


# ------------------------------------------------------------------ main
def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("refs")
    ap.add_argument("--out", default="report")
    ap.add_argument("--agree", type=float, default=0.75, help="fraction of movies that must agree")
    ap.add_argument("--seed", type=int, default=1)
    args = ap.parse_args()
    rng = np.random.default_rng(args.seed)

    def measure_with_se(images):
        full = measure(np.concatenate(images))
        if len(images) < 3:
            return full, {}
        loo = [measure(np.concatenate(images[:i] + images[i + 1:])) for i in range(len(images))]
        se = {}
        for k in full:
            v = np.array([m[k] for m in loo if k in m])
            if len(v) == len(images):
                se[k] = float(np.sqrt((len(v) - 1) / len(v) * ((v - v.mean()) ** 2).sum()))
        return full, se

    movies, baseline, base_se = {}, None, {}
    for d in sorted(os.listdir(args.refs)):
        path = os.path.join(args.refs, d)
        if not os.path.isdir(path):
            continue
        images = load_movie(path, rng)
        if not images:
            continue
        print(f"  {d}: {len(images)} images", file=sys.stderr)
        if len(images) < 3:
            print(f"    warning: {d} has fewer than 3 images, its noise cannot be estimated", file=sys.stderr)
        if d == "_baseline":
            baseline, base_se = measure_with_se(images)
        else:
            movies[d] = measure_with_se(images)
    if len(movies) < 2:
        sys.exit("Need at least two movie folders.")

    keys = sorted(set().union(*(m for m, _ in movies.values())))
    rows = []
    for k in keys:
        if baseline is not None and k not in baseline:
            continue  # no baseline to compare against: cannot separate look from content
        vals, votes = {}, []
        for mv, (m, se) in movies.items():
            if k not in m:
                continue
            v = m[k] - (baseline[k] if baseline else 0.0)
            s_ = math.hypot(se.get(k, 0.0), base_se.get(k, 0.0))
            vals[mv] = v
            votes.append(np.sign(v) if s_ > 0 and abs(v) / s_ >= Z_MIN else 0.0)
        if len(vals) < 2:
            continue
        med = float(np.median(list(vals.values())))
        sign = np.sign(med)
        agree = float(np.mean(np.array(votes) == sign)) if sign != 0 else 0.0
        thr = THRESH[k.split("/")[0]]
        common = agree >= args.agree and abs(med) >= thr
        rows.append({"key": k, "median": med, "agree": agree, "n": len(vals), "common": bool(common),
                     "per_movie": vals, "text": describe(k, med)})

    os.makedirs(args.out, exist_ok=True)
    with open(os.path.join(args.out, "tendencies.json"), "w") as f:
        json.dump({"relative_to_baseline": baseline is not None, "movies": list(movies), "rows": rows}, f, indent=1)

    rel = "relative to your baseline footage" if baseline else "absolute (no baseline: content and look are mixed)"
    lines = [f"# Reference tendencies\n", f"Movies: {', '.join(movies)}  \nValues are {rel}.\n",
             "## Common to your references\n"]
    common = sorted([r for r in rows if r["common"] and not r["key"].startswith("tone/")],
                    key=lambda r: -r["agree"])
    lines += [f"- {r['text']} — {r['agree']*100:.0f}% of movies agree (above noise)" for r in common] or ["- none passed the threshold"]
    lines += ["\n## Tone (median across movies)\n"]
    lines += [f"- {r['key'].split('/')[1]}: {r['median']:+.3f}" for r in rows if r["key"].startswith("tone/")]
    lines += ["\n## Not consistent across movies\n"]
    lines += [f"- {r['text']} — only {r['agree']*100:.0f}% agree" for r in rows
              if not r["common"] and not r["key"].startswith("tone/") and abs(r["median"]) >= THRESH[r["key"].split('/')[0]]]
    with open(os.path.join(args.out, "report.md"), "w") as f:
        f.write("\n".join(lines) + "\n")
    print("\n".join(lines))


if __name__ == "__main__":
    main()
