import numpy as np, colour, sys, os
from models import *
M709_DWG = colour.matrix_RGB_to_RGB("ITU-R BT.709", DWG)
RWG_DWG = colour.matrix_RGB_to_RGB("REDWideGamutRGB", DWG)
def log3g10_to_lin(y):
    a,b,c,g=0.224282,155.975327,0.01,15.1927
    return np.where(y<0, y/g, (10**(y/a)-1)/b) - c

class NeutralInverse:
    """Per-channel inverse of a model's grey-scale response: greys come back unchanged,
    the model's colour (dye/coupler crosstalk, saturation) stays. Output scene-linear DWG."""
    def __init__(self, f, lo=-6.0, hi=4.5):
        self.f, self.lo, self.hi = f, lo, hi
        s = np.linspace(lo, hi, 400); g = (0.18*2**s)[:,None]*np.ones(3)
        n = np.maximum(f(g) @ M709_DWG.T, 1e-7)
        self.s = s; self.logn = np.maximum.accumulate(np.log2(n), axis=0) + np.arange(400)[:,None]*1e-6
    def __call__(self, dwg):
        o = np.maximum(self.f(dwg) @ M709_DWG.T, 1e-7)
        st = np.stack([np.interp(np.log2(o[...,c]), self.logn[:,c], self.s) for c in range(3)], -1)
        y = np.maximum(dwg @ colour.RGB_COLOURSPACES[DWG].matrix_RGB_to_XYZ[1], 1e-9)
        sy = np.log2(y/0.18); st = st + (sy - np.clip(sy, self.lo, self.hi))[...,None]
        return 0.18*2**st

def soft_gamut(c, thr=0.8, lim=1.25, pw=1.2):
    ach = np.max(c, -1, keepdims=True); a = np.maximum(ach, 1e-10)
    d = (ach - c) / a
    with np.errstate(invalid='ignore'):
        return _soft(c, ach, a, d, thr, lim, pw)

def _soft(c, ach, a, d, thr, lim, pw):
    sc = (lim - thr) / (((1 - thr) / (lim - thr)) ** -pw - 1) ** (1 / pw)
    dc = np.where(d < thr, d, thr + (d - thr) / (1 + ((d - thr) / sc) ** pw) ** (1 / pw))
    return np.where(ach > 1e-10, ach - dc * a, 0)

def to709(o): return np.clip(soft_gamut(o), 0, 1) ** (1/2.4)

def write_fflut(path, table, n):
    """Binary LUT for the OFX plugin: 'FFLUT1' + 2 NUL bytes, int32 n, n^3*3 float32, red fastest."""
    with open(path, "wb") as f:
        f.write(b"FFLUT1\0\0"); f.write(np.int32(n).tobytes())
        f.write(np.ascontiguousarray(table.reshape(-1, 3), dtype="<f4").tobytes())

def write_cube(path, title, table, n, notes):
    with open(path,"w") as f:
        f.write(f'TITLE "{title}"\n')
        for l in notes: f.write(f"# {l}\n")
        f.write(f"LUT_3D_SIZE {n}\n")
        for v in table.reshape(-1,3): f.write(f"{v[0]:.6f} {v[1]:.6f} {v[2]:.6f}\n")

NOTES = ["Film data: spektrafilm by Andrea Volpato, https://github.com/andreavolpato/spektrafilm",
         "Licence: CC BY-SA 4.0 (see SPEKTRAFILM_LICENSE.txt). Modified: baked by FilmFeeling",
         "(github.com/sundaysetinc/FilmFeeling) for DaVinci Wide Gamut / Intermediate input."]
if __name__ == "__main__":
    out = sys.argv[1]; n = int(sys.argv[2]) if len(sys.argv)>2 else 65
    plugin_dir = sys.argv[3] if len(sys.argv)>3 else None    # also write .fflut files for the plugin
    os.makedirs(out, exist_ok=True)
    if plugin_dir: os.makedirs(plugin_dir, exist_ok=True)
    c = np.linspace(0,1,n); B,G,R = np.meshgrid(c,c,c,indexing='ij')
    code = np.stack([R,G,B],-1).reshape(-1,3)          # red fastest
    T = Trichrome(filters=((445,40),(535,40),(640,50)), gamma=0.7)
    looks = {"Print-250D-2383": lambda x: spektra(x), "Trichrome": lambda x: T(x)}
    inputs = {"DWG-DI": di_to_lin(code), "Log3G10-RWG": log3g10_to_lin(code) @ RWG_DWG.T}
    for lk, f in looks.items():
        inv = NeutralInverse(f)
        for ik, lin in inputs.items():
            o709 = to709(f(lin))
            write_cube(f"{out}/FilmFeeling_{lk}_{ik}_to_Rec709.cube", f"FilmFeeling {lk} {ik} to Rec709 g2.4", o709, n, NOTES)
            odi = lin_to_di(inv(lin))
            write_cube(f"{out}/FilmFeeling_{lk}_{ik}_to_DWG-DI.cube", f"FilmFeeling {lk} {ik} to DWG/DI (neutral-preserving)", odi, n, NOTES)
            if plugin_dir and ik == "DWG-DI":
                key = {"Print-250D-2383": "print", "Trichrome": "trichrome"}[lk]
                write_fflut(f"{plugin_dir}/{key}_rec709.fflut", o709, n)
                write_fflut(f"{plugin_dir}/{key}_dwg.fflut", odi, n)
            print("wrote", lk, ik, flush=True)
