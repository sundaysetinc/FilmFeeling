# FilmFeeling

A film look for DaVinci Resolve, as an OFX plugin and as LUTs for on-set monitoring.

Three looks:

| Look | What it is |
|---|---|
| **Print (Vision3 250D > 2383)** (default) | Spectral simulation of Kodak Vision3 250D negative printed on Kodak 2383, from spektrafilm |
| **Trichrome** | Three narrow colour separations printed as three dye layers, as in dye-transfer and carbro prints. See `film_models/README.md` |
| **FilmFeeling v3** | The earlier look, tuned to tendencies measured in reference stills. See `docs/look-targets.md` |

Film data: [spektrafilm](https://github.com/andreavolpato/spektrafilm) by Andrea Volpato, CC BY-SA 4.0.

- **Input:** DaVinci Wide Gamut / DaVinci Intermediate. Put a Color Space Transform to DWG/DI in
  front of it, from any camera.
- **Output:** Rec.709 Gamma 2.4 (a display transform: put it on the last node and grade before it),
  or DaVinci Wide Gamut / Intermediate for Print and Trichrome, to use a different display transform
  after it. On DWG/DI output greys pass unchanged and only the film's colour is applied.

## Install (Mac)

1. Download `FilmFeeling-macOS.zip` from the repository's **Actions** tab: open the latest
   *Build macOS plugin* run and pick it from **Artifacts**. Unzip it.
2. Copy `FilmFeeling.ofx.bundle` into `/Library/OFX/Plugins/` (create the folder if it is missing).
3. The plugin is not notarised, so remove the download quarantine flag in Terminal:
   `sudo xattr -dr com.apple.quarantine /Library/OFX/Plugins/FilmFeeling.ofx.bundle`
4. Restart Resolve. The plugin appears under OpenFX → **FilmFeeling**.

## Use in Resolve

```
[CST: camera log -> DaVinci Wide Gamut / DaVinci Intermediate] -> [your grade] -> [FilmFeeling]
```

With colour management set to DaVinci YRGB Color Managed and a DWG/DI timeline, set the output
colour space to DWG/DI as well (the plugin does the display conversion), or work in plain DaVinci
YRGB with the CST node yourself.

| Control | What it does |
|---|---|
| Look | Print, Trichrome or FilmFeeling v3 |
| Output | Rec.709 Gamma 2.4 or DWG/DI (Print and Trichrome) |
| Exposure | Exposure into the look, in stops |
| Contrast | FilmFeeling v3 only. Steepness of the tone curve around grey. Default 1.2 |
| Black Level | Rec.709 output: level of the deepest black, in % of the waveform. Default 4% |
| Look Strength | FilmFeeling v3 only. 0 = tone curve only, 1 = full colour look |
| Halation, Halation Radius | Red-orange glow around bright sources. Not in the LUTs |
| Grain, Grain Size | Grain, new every frame, strongest in the midtones. Not in the LUTs |

## On-set LUTs

`LUTs/Film/` holds the Print and Trichrome looks, for DWG/DI or Log3G10/RWG input and Rec.709 or
DWG/DI output (8 files). They match the plugin at default settings, except that the plugin
remaps the black to the Black Level slider (the LUTs keep the print's own black, about 3-5%).

The FilmFeeling v3 LUTs:

The build also exports two 65-point `.cube` LUTs with the colour look at default settings:

- `FilmFeeling_Log3G10-RWG_to_Rec709.cube` for R3D / Log3G10 monitoring
- `FilmFeeling_DWG-DI_to_Rec709.cube` for use after a CST in Resolve

LUTs cannot carry halation or grain. On saturated oranges and teals the LUT can differ from the
plugin by a few 8-bit code values (measured: 95% of pixels within 4/255, worst 0.1% around 7/255);
the plugin itself is exact.

Custom settings: `make_lut log3g10 out.cube <exposure> <black%> <strength>`.

## Build locally

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DFILM_LUT_DIR=<fflut_dir>
cmake --build build -j
```

The OpenFX headers and support library (BSD licence) are fetched automatically. The Print and
Trichrome looks need their LUTs: bake them with `film_models/bake.py <cube_dir> 65 <fflut_dir>`
(see `film_models/README.md`) and configure with `-DFILM_LUT_DIR=<fflut_dir>`.

## Layout

| Path | |
|---|---|
| `src/ColorCore.h` | The look, per pixel. Shared by the plugin, the LUT exporter and the preview tool |
| `src/Texture.h` | Halation and grain |
| `src/FilmLut.h` | Loads and applies the film LUTs shipped in `Contents/Resources` |
| `src/FilmFeelingPlugin.cpp` | OFX wrapper |
| `film_models/` | The film models and the script that bakes their LUTs (GPL-3; data CC BY-SA 4.0) |
| `tools/make_lut.cpp` | `.cube` exporter |
| `tools/ff_raw.cpp`, `tools/preview.py` | Apply the look to Rec.709 stills for before/after previews |
| `analysis/` | Scripts that measured the reference stills |
| `docs/look-targets.md` | The measurements the look is tuned to |
