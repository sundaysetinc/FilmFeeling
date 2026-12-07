# FilmFeeling

A film look for DaVinci Resolve, as an OFX plugin and as LUTs for on-set monitoring.
The look is built from tendencies measured in film stills you chose, compared against
Nikon ZR footage, not from film-stock data. See `docs/look-targets.md`.

- **Input:** DaVinci Wide Gamut / DaVinci Intermediate. Put a Color Space Transform to DWG/DI in
  front of it, from any camera.
- **Output:** Rec.709 Gamma 2.4. It is a display transform: put it on the last node and grade before it.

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
| Exposure | Exposure into the look, in stops |
| Contrast | Steepness of the tone curve around grey. Default 1.2 |
| Black Level | Output level of scene black, in % of the waveform. Default 4% |
| Look Strength | 0 = tone curve only, 1 = full colour look |
| Halation, Halation Radius | Red-orange glow around bright sources. Not in the LUTs |
| Grain, Grain Size | Grain, new every frame, strongest in the midtones. Not in the LUTs |

## On-set LUTs

The build also exports two 65-point `.cube` LUTs with the colour look at default settings:

- `FilmFeeling_Log3G10-RWG_to_Rec709.cube` for R3D / Log3G10 monitoring
- `FilmFeeling_DWG-DI_to_Rec709.cube` for use after a CST in Resolve

LUTs cannot carry halation or grain. On saturated oranges and teals the LUT can differ from the
plugin by a few 8-bit code values (measured: 95% of pixels within 4/255, worst 0.1% around 7/255);
the plugin itself is exact.

Custom settings: `make_lut log3g10 out.cube <exposure> <black%> <strength>`.

## Build locally

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

The OpenFX headers and support library (BSD licence) are fetched automatically.

## Layout

| Path | |
|---|---|
| `src/ColorCore.h` | The look, per pixel. Shared by the plugin, the LUT exporter and the preview tool |
| `src/Texture.h` | Halation and grain |
| `src/FilmFeelingPlugin.cpp` | OFX wrapper |
| `tools/make_lut.cpp` | `.cube` exporter |
| `tools/ff_raw.cpp`, `tools/preview.py` | Apply the look to Rec.709 stills for before/after previews |
| `analysis/` | Scripts that measured the reference stills |
| `docs/look-targets.md` | The measurements the look is tuned to |
