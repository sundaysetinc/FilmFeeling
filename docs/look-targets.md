# Film reference stills: first measurements (15 stills, no baseline yet)

Source: `refs/film/1-15.jpg`, measured with `image_stats.py`. Values are absolute, not yet relative to ZR footage.
Brightness is Rec.709 luma in waveform % (0-100). Colour is OkLab (a: -green/+magenta, b: -blue/+yellow; x1000), chroma x100.

| Tendency | Median | Agreement |
|---|---|---|
| Highlights stop short of white: 99.5th percentile luma | 79.5% (max 90%) | 15/15 below 91% |
| 98th percentile luma | 75.5% | |
| Median luma (scenes sit low-mid) | 34.5% | |
| Black level, 0.5th percentile | 3.8% | inconsistent: 0% to 15.6% |
| Saturation peaks in the mids, lower in shadows | 2.3 vs 3.6 | 14/15 |
| Saturation lower in highlights than mids | 3.0 vs 3.6 | 13/15 |
| Neutral shadows lean warm (b > 0) | +5.6 | 14/15 |
| Neutral mids lean warm (b > 0) | +5.1 | 14/15 |
| Neutral mids lean green (a < 0) | -5.2 | 11/15 |
| Neutral highlights lean green (a < 0) | -7.6 | 10/13 |
| Neutral highlights warm or cool | +3.6 | inconsistent |
| Skies sit cyan/teal rather than blue (hue < 230) | 222 deg | 9/13 with sky |
| Overall chroma, 95th percentile | 6.4 | IQR 1.9 |

Caveats: different films, eras, scans and grades; JPEG sources; hue placement of foliage/skin/sky is content-dependent until compared with the ZR baseline.

## Comparison with ZR baseline (4 stills, `refs/zr/`, standard CST to Rec.709)

| Measure | Film (15) | ZR (4) | Gap |
|---|---|---|---|
| Black, 0.5th pct luma | 3.8% | 0.1% | film blacks slightly lifted (but film is inconsistent) |
| 98th / 99.5th pct luma | 75.5 / 79.5% | 80.7 / 83.6% | film highlights ~4-5% lower |
| Median luma | 34.5% | 30.1% | similar |
| Neutral mids a / b | -5.2 / +5.1 | -2.7 / +2.6 | film greys about twice as warm-olive |
| Neutral shadows b | +5.6 | +3.4 | film shadows warmer |
| Chroma shadows / mids / highlights | 2.3 / 3.6 / 3.0 | 2.8 / 3.1 / 2.8 | film: less in shadows, more in mids |
| Vivid yellow chroma (90th pct) | 6.1 | 10.6 | ZR yellows much more saturated (yellow taxi: film 6.5, ZR 10.2) |
| Green hue / vivid chroma | 127 deg / 5.4 | 136 deg / 6.9 | film greens more yellow, less saturated |
| Sky hue | 222 deg | 245 deg | film skies cyan/teal, ZR skies blue |
| Skin/orange hue | 61 deg | 66 deg | small, film slightly redder |

Only 4 ZR stills: treat the gaps as direction, not exact size.
