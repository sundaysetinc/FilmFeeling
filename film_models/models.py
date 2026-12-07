"""Film models evaluated on DaVinci Wide Gamut linear RGB.
print_250d_2383: spektrafilm Vision3 250D -> 2383 (data: Andrea Volpato, CC BY-SA 4.0).
trichrome: three narrow-band separations -> 3 dye layers (subtractive), viewed in D65."""
import json, numpy as np, colour
from spektrafilm.runtime.params_builder import digest_params, init_params
from spektrafilm.runtime.pipeline import SimulationPipeline
from spektrafilm.utils.gamut_compression import OutputGamutCompressSpec
from spektrafilm.utils.spectral_upsampling import (rgb_to_raw_hanatos2025, compute_hanatos2025_tc_lut,
                                                   HANATOS2025_NO_ADAPTATION)
from spektrafilm.model.illuminants import standard_illuminant

import os, spektrafilm
PROF = os.path.join(os.path.dirname(spektrafilm.__file__), 'data', 'profiles') + os.sep
WL = np.arange(380, 781, 5.0)
DWG = "DaVinci Wide Gamut"

def lin_to_di(x):
    A, B, C, M, CUT = 0.0075, 7.0, 0.07329248, 10.44426855, 0.00262409
    return np.where(x <= CUT, x * M, (np.log2(np.maximum(x, CUT) + A) + B) * C)
def di_to_lin(y):
    A, B, C, M, LC = 0.0075, 7.0, 0.07329248, 10.44426855, 0.02740668
    return np.where(y <= LC, y / M, 2 ** (y / C - B) - A)

_pipes = {}
def spektra(rgb_dwg, film="kodak_vision3_250d", prn="kodak_2383", out_cs="ITU-R BT.709"):
    key = (film, prn, out_cs)
    if key not in _pipes:
        p = init_params(film_profile=film, print_profile=prn)
        p.debug.lut_mode = True
        p.io.input_color_space = DWG; p.io.output_color_space = out_cs
        p.io.input_cctf_decoding = False; p.io.output_cctf_encoding = False
        p.io.output_gamut_compress = OutputGamutCompressSpec(algorithm="off")
        _pipes[key] = SimulationPipeline(digest_params(p))
    sh = rgb_dwg.shape
    x = np.asarray(rgb_dwg, np.float32).reshape(1, -1, 3)
    return np.asarray(_pipes[key].process(x)).reshape(sh)

# ------------------------------------------------------------------ trichrome
def band(center, width, edge=8.0):
    lo, hi = center - width / 2, center + width / 2
    return 1 / (1 + np.exp(-(WL - lo) / edge)) * (1 / (1 + np.exp((WL - hi) / edge)))

def load_dyes(stock):
    d = json.load(open(PROF + stock + '.json'))['data']
    cd = np.nan_to_num(np.array(d['channel_density'], float))
    cd = np.clip(cd, 0, None)
    return cd / cd.max(axis=0)            # unit peak C, M, Y

def print_curve():
    """2383 neutral-ish S curve, as a function of log10 exposure (mean of the 3 layers)."""
    d = json.load(open(PROF + 'kodak_2383.json'))['data']
    le = np.array(d['log_exposure'], float); dc = np.nan_to_num(np.array(d['density_curves'], float))
    return le, dc.mean(axis=1)

class Trichrome:
    def __init__(self, filters=((450, 70), (540, 70), (635, 90)), dyes="kodak_2383",
                 gamma=0.55, dmax_scale=1.0, view="D65"):
        # separation sensitivities: blue, green, red bands -> yellow, magenta, cyan dyes
        b, g, r = (band(c, w) for c, w in filters)
        self.sens = np.stack([r, g, b], axis=1)                     # R G B order -> C M Y layers
        self.tc = compute_hanatos2025_tc_lut(self.sens, HANATOS2025_NO_ADAPTATION)
        self.dye = load_dyes(dyes) * dmax_scale                     # (81,3) C M Y
        self.le, self.dc = print_curve()
        self.gamma = gamma
        ill = standard_illuminant(view)
        self.ill = ill / ill.max()
        cmfs = colour.MSDS_CMFS['CIE 1931 2 Degree Standard Observer'].copy().align(colour.SpectralShape(380, 780, 5))
        self.cmfs = cmfs.values
        self.Yw = (self.ill * self.cmfs[:, 1]).sum()
        self.grey_raw = self._raw(np.full((1, 1, 3), 0.18))[0, 0]
        # find per-layer exposure offsets so scene grey prints neutral (D65 chromaticity) at density ~0.85
        self.off = np.zeros(3)
        self._balance()
        self._balance_scale()

    def _raw(self, rgb):
        return rgb_to_raw_hanatos2025(rgb, self.sens, DWG, False, "D65", tc_lut=self.tc)

    def _xyz(self, D):
        T = 10 ** (-(D @ self.dye.T))                             # (..., 81)
        return (T * self.ill) @ self.cmfs / self.Yw

    def _balance(self, target_Y=0.18):
        wxy = np.array(colour.XYZ_to_xy((self.ill) @ self.cmfs))
        # start: grey -> print density that gives target_Y
        x0 = np.interp(-np.log10(target_Y), self.dc, self.le)
        self.off = np.full(3, x0)
        for _ in range(200):
            D = np.interp(self.off, self.le, self.dc)
            xyz = self._xyz(D[None])[0]
            # desired: neutral with luminance target; adjust each layer via its main channel
            rgb = colour.XYZ_to_RGB(xyz, "ITU-R BT.709")
            err = np.log10(np.maximum(rgb, 1e-6) / target_Y)       # R<-C, G<-M, B<-Y
            self.off += 0.3 * err
        self.grey_out = rgb

    def _balance_scale(self):
        # per-layer density curves that keep every scene grey neutral (as a balanced print process does)
        self.sgrid = np.linspace(-10, 10, 161)                       # log10 exposure rel. grey
        Dm = np.interp(self.off.mean() - self.gamma * self.sgrid, self.le, self.dc)  # mean curve
        wxy = colour.XYZ_to_xy(self.ill @ self.cmfs)
        curves = np.zeros((len(self.sgrid), 3))
        D = np.stack([np.interp(self.off[c] - self.gamma * self.sgrid, self.le, self.dc) for c in range(3)], 1)
        for i in range(len(self.sgrid)):
            d = D[i].copy(); tY = 10 ** (-Dm[i])
            for _ in range(100):
                xyz = self._xyz(d[None])[0]
                rgb = colour.XYZ_to_RGB(xyz, "ITU-R BT.709", illuminant=wxy)
                d += 0.5 * np.log10(np.maximum(rgb, 1e-7) / tY)
            curves[i] = d
        self.curves = curves

    def _density(self, raw):
        logE = np.log10(np.maximum(raw / self.grey_raw, 1e-10))
        if not hasattr(self, 'curves'):
            return np.interp(self.off - self.gamma * logE, self.le, self.dc)
        return np.stack([np.interp(logE[..., c], self.sgrid, self.curves[:, c]) for c in range(3)], -1)

    def __call__(self, rgb_dwg, out_cs="ITU-R BT.709"):
        raw = self._raw(np.asarray(rgb_dwg, float).reshape(1, -1, 3))[0]
        D = self._density(raw)
        xyz = self._xyz(D)
        o = colour.XYZ_to_RGB(xyz, out_cs, illuminant=colour.XYZ_to_xy(self.ill @ self.cmfs))
        return o.reshape(np.shape(rgb_dwg))
