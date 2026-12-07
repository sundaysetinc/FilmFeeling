# Film models (spektrafilm)

Bakes 65-point LUTs from two physical film models, for DaVinci Wide Gamut / Intermediate or
RED Log3G10 / REDWideGamutRGB input.

| Look | What it is |
|---|---|
| `Print-250D-2383` | spektrafilm's spectral simulation of Kodak Vision3 250D negative printed on Kodak 2383 |
| `Trichrome` | Three narrow-band colour separations (blue 445 nm, green 535 nm, red 640 nm, 40-50 nm wide), each turned into one dye layer (yellow, magenta, cyan, using the 2383 dye spectra) through the 2383 print curve, balanced so every grey stays neutral, viewed under D65. A model of dye-transfer / carbro trichrome printing |

Each look comes with two outputs:

- `..._to_Rec709.cube`: the finished print, Rec.709 gamma 2.4. Use as the display transform.
- `..._to_DWG-DI.cube`: the film's colour without its tone curve. Every grey comes back unchanged
  (scene-linear DWG / DaVinci Intermediate), so another DRT can follow it. Built by inverting the
  model's grey-scale response channel by channel. Highlights above +4.5 stops and shadows below
  -6 stops keep the colour the print gives them at those limits.

Build: `python bake.py <out_dir> 65` with spektrafilm installed
(`pip install -r requirements.txt` then `pip install --no-deps git+https://github.com/andreavolpato/spektrafilm@3bb2c2d2801ff68b92019cf1dbcbb133d60832bc`).

## Licences

The code in this folder uses spektrafilm and is GPL-3.0. The film data and every LUT baked from it are
CC BY-SA 4.0: film data by Andrea Volpato, https://github.com/andreavolpato/spektrafilm, modified
by FilmFeeling. See `SPEKTRAFILM_LICENSE.txt`. The LUTs carry this notice in their headers.
