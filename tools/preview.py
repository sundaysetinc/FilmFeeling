#!/usr/bin/env python3
"""
Preview the look on Rec.709 stills (e.g. footage already through a CST to Rec.709).

The stills are display-referred, so they are first turned back into approximate
DWG / DaVinci Intermediate by undoing a generic tone curve (grey at 42%, white at 100%).
This is an approximation of the CST's tone mapping, good enough to judge colour and
roughly judge tone; final judgement belongs in Resolve on the real footage.

usage: preview.py ff_raw_binary out_dir still1.png [still2 ...] [--halation 0.3 --grain 0.4]
"""
import argparse, os, subprocess, numpy as np
from PIL import Image

DWG_FROM_709 = np.array([[0.562767456, 0.323516589, 0.113715955],
                         [0.077754635, 0.749577346, 0.172668019],
                         [0.0646692,   0.191998692, 0.743332108]])

def lin_to_di(x):
    A, B, C, M, CUT = 0.0075, 7.0, 0.07329248, 10.44426855, 0.00262409
    return np.where(x <= CUT, x * M, (np.log2(np.maximum(x, CUT) + A) + B) * C)

def undo_tone(code, white=1.0, grey=0.42, grey_in=0.18, p=1.35):
    """Inverse of y = W x^p / (x^p + m^p) in display-linear."""
    W, g = white ** 2.4, grey ** 2.4
    m = grey_in * (W / g - 1) ** (1 / p)
    y = np.clip(code, 0, 0.995) ** 2.4
    return m * (y / (W - y)) ** (1 / p)

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("binary"); ap.add_argument("out"); ap.add_argument("stills", nargs="+")
    ap.add_argument("--exposure", type=float, default=0); ap.add_argument("--black", type=float, default=0.04)
    ap.add_argument("--strength", type=float, default=1); ap.add_argument("--halation", type=float, default=0)
    ap.add_argument("--grain", type=float, default=0); ap.add_argument("--grain-size", type=float, default=1.5)
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    for path in a.stills:
        im = Image.open(path).convert("RGB")
        v = np.asarray(im, dtype=np.float32) / 255
        h, w, _ = v.shape
        di = lin_to_di(undo_tone(v) @ DWG_FROM_709.T).astype(np.float32)
        args = [a.binary, str(w), str(h), str(a.exposure), str(a.black), str(a.strength),
                str(a.halation), str(a.grain), str(a.grain_size), "0"]
        out = subprocess.run(args, input=di.tobytes(), capture_output=True, check=True).stdout
        res = (np.clip(np.frombuffer(out, np.float32).reshape(h, w, 3), 0, 1) * 255 + 0.5).astype(np.uint8)
        name = os.path.splitext(os.path.basename(path))[0]
        Image.fromarray(res).save(os.path.join(a.out, f"{name}_look.png"))
        pair = np.concatenate([(v * 255).astype(np.uint8), res], axis=0)   # before above, after below
        Image.fromarray(pair).save(os.path.join(a.out, f"{name}_before_after.jpg"), quality=92)
        print("wrote", name)

if __name__ == "__main__":
    main()
