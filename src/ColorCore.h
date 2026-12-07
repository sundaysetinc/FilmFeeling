// ColorCore.h - the FilmFeeling look, per pixel.
//
// Input : DaVinci Wide Gamut / DaVinci Intermediate (scene-referred)
// Output: Rec.709 primaries, gamma 2.4 (display-referred, 0..1)
//
// Everything here is a pure function of one pixel, so the same code drives the OFX
// plugin, the .cube LUT exporter and the preview tool, and the three always agree.
//
// The look targets come from measuring 15 film stills against Nikon ZR footage
// (see docs/look-targets.md). Each block below says which measurement it answers.

#pragma once
#include <cmath>
#include <algorithm>

namespace ff {

struct Vec3 { float x, y, z; };

static inline Vec3 v3(float x, float y, float z) { return {x, y, z}; }
static inline Vec3 mul(const float m[9], Vec3 c)
{
    return {m[0] * c.x + m[1] * c.y + m[2] * c.z,
            m[3] * c.x + m[4] * c.y + m[5] * c.z,
            m[6] * c.x + m[7] * c.y + m[8] * c.z};
}
static inline float clamp01(float v) { return std::min(std::max(v, 0.0f), 1.0f); }
static inline float smooth(float e0, float e1, float x)
{
    float t = clamp01((x - e0) / (e1 - e0));
    return t * t * (3.0f - 2.0f * t);
}

// ------------------------------------------------------------------ colour spaces

static inline float di_to_lin(float t)
{
    const float A = 0.0075f, B = 7.0f, C = 0.07329248f, M = 10.44426855f, LOG_CUT = 0.02740668f;
    return t <= LOG_CUT ? t / M : std::exp2(t / C - B) - A;
}
static inline float lin_to_di(float x)
{
    const float A = 0.0075f, B = 7.0f, C = 0.07329248f, M = 10.44426855f, LIN_CUT = 0.00262409f;
    return x <= LIN_CUT ? x * M : (std::log2(x + A) + B) * C;
}

static const float DWG_TO_709[9] = { 1.89861490f, -0.79217618f, -0.10643872f,
                                    -0.16894879f,  1.48897575f, -0.32002697f,
                                    -0.12153916f, -0.31567585f,  1.43721501f};

// OkLab, from linear Rec.709 (display-referred here, so values stay in 0..1).
static inline Vec3 lin709_to_oklab(Vec3 c)
{
    float l = 0.4122214708f * c.x + 0.5363325363f * c.y + 0.0514459929f * c.z;
    float m = 0.2119034982f * c.x + 0.6806995451f * c.y + 0.1073969566f * c.z;
    float s = 0.0883024619f * c.x + 0.2817188376f * c.y + 0.6299787005f * c.z;
    l = std::cbrt(l); m = std::cbrt(m); s = std::cbrt(s);
    return {0.2104542553f * l + 0.7936177850f * m - 0.0040720468f * s,
            1.9779984951f * l - 2.4285922050f * m + 0.4505937099f * s,
            0.0259040371f * l + 0.7827717662f * m - 0.8086757660f * s};
}
static inline Vec3 oklab_to_lin709(Vec3 c)
{
    float l = c.x + 0.3963377774f * c.y + 0.2158037573f * c.z;
    float m = c.x - 0.1055613458f * c.y - 0.0638541728f * c.z;
    float s = c.x - 0.0894841775f * c.y - 1.2914855480f * c.z;
    l = l * l * l; m = m * m * m; s = s * s * s;
    return { 4.0767416621f * l - 3.3077115913f * m + 0.2309699292f * s,
            -1.2684380046f * l + 2.6097574011f * m - 0.3413193965f * s,
            -0.0041960863f * l - 0.7034186147f * m + 1.7076147010f * s};
}

// Bring out-of-gamut (negative) Rec.709 values in smoothly. Distance-based compression in the
// style of the ACES reference gamut compression: each channel's distance from the brightest
// channel is compressed so it stays below 1 (channel >= 0). Unlike mixing toward luminance,
// it cannot collapse saturated blues to black (DWG's blue primary has negative luminance).
static inline float compress_distance(float d, float thr = 0.75f, float lim = 1.6f)
{
    const float pw = 1.2f;   // distance lim maps to exactly 1
    if (d < thr) return d;
    const float s = (lim - thr) / std::pow(std::pow((1.0f - thr) / (lim - thr), -pw) - 1.0f, 1.0f / pw);
    const float x = (d - thr) / s;
    return thr + s * x / std::pow(1.0f + std::pow(x, pw), 1.0f / pw);
}
static inline Vec3 soft_gamut(Vec3 c, float thr = 0.75f, float lim = 1.6f)
{
    float ach = std::max(c.x, std::max(c.y, c.z));
    if (ach <= 1e-12f) return {0.0f, 0.0f, 0.0f};
    auto f = [&](float v) { return std::max(ach - compress_distance((ach - v) / ach, thr, lim) * ach, 0.0f); };
    return {f(c.x), f(c.y), f(c.z)};
}

// ------------------------------------------------------------------ look parameters

struct Params {
    float exposure   = 0.0f;   // stops
    float blackLevel = 0.04f;  // output code value for scene black (0.04 = 4% on the waveform)
    float strength   = 1.0f;   // 0 = tone curve only, 1 = full colour look
    float contrast   = 1.2f;   // scales stops around grey: 1.0 = base curve, 1.2 = 20% steeper
};

// Tone: output level for each stop of exposure relative to 18% grey, in % of the waveform at
// the default 4% black level. Shadows settle onto the black level within ~5 stops under grey
// (deep but not crushed); highlights roll off toward ~92% and never clip.
// Interpolated with a monotone cubic, so the curve never reverses and has no kinks.
static const int TONE_N = 20;
static const float TONE_STOPS[TONE_N] = {-10, -8, -7, -6, -5, -4, -3, -2, -1, 0,
                                          1,  2,  3,  4,  5,  6,  7,  8, 10, 14};
static const float TONE_PCT[TONE_N]   = {4.0f, 4.2f, 4.5f, 5.0f, 6.0f, 8.0f, 12.0f, 18.5f, 28.0f, 39.0f,
                                         51.5f, 63.0f, 71.5f, 78.0f, 82.5f, 85.5f, 87.5f, 89.0f, 90.5f, 92.0f};

// Code value (0..1) before the black-level pedestal, for scene-linear x.
static inline float tone_code(float x, float contrast = 1.0f)
{
    if (x <= 0.0f) return 0.0f;
    const float st = contrast * std::log2(x / 0.18f);   // contrast pivots on grey
    auto g = [](int i) { return (TONE_PCT[i] - 4.0f) / 96.0f; };
    if (st <= TONE_STOPS[0]) return 0.0f;
    if (st >= TONE_STOPS[TONE_N - 1]) return g(TONE_N - 1);
    int i = 0;
    while (st > TONE_STOPS[i + 1]) i++;
    // Fritsch-Carlson tangents (monotone cubic Hermite).
    auto secant = [&](int k) { return (g(k + 1) - g(k)) / (TONE_STOPS[k + 1] - TONE_STOPS[k]); };
    auto tangent = [&](int k) {
        if (k == 0) return secant(0);
        if (k == TONE_N - 1) return secant(TONE_N - 2);
        float d0 = secant(k - 1), d1 = secant(k);
        if (d0 * d1 <= 0.0f) return 0.0f;
        return 2.0f / (1.0f / d0 + 1.0f / d1);   // harmonic mean keeps it monotone
    };
    const float h = TONE_STOPS[i + 1] - TONE_STOPS[i], t = (st - TONE_STOPS[i]) / h;
    const float t2 = t * t, t3 = t2 * t;
    return (2 * t3 - 3 * t2 + 1) * g(i) + (t3 - 2 * t2 + t) * h * tangent(i) +
           (-2 * t3 + 3 * t2) * g(i + 1) + (t3 - t2) * h * tangent(i + 1);
}

// Per channel on purpose: bright colours drift toward white the way film highlights do.
// Returns display-linear (gamma 2.4 decoded) so the colour look can work in OkLab.
static inline float tone(float x, float contrast = 1.0f) { return std::pow(tone_code(x, contrast), 2.4f); }

// Hue window: 1 at the centre, 0 at +-halfWidth (degrees), smooth in between.
static inline float hue_window(float h, float centre, float halfWidth)
{
    float d = std::fabs(std::remainder(h - centre, 360.0f));
    if (d >= halfWidth) return 0.0f;
    float c = std::cos(1.5707963f * d / halfWidth);
    return c * c;
}

// Piecewise-linear lookup over (L, value) knots.
template <int N>
static inline float knots(const float (&k)[N][2], float L)
{
    if (L <= k[0][0]) return k[0][1];
    for (int i = 1; i < N; i++)
        if (L <= k[i][0]) {
            float t = (L - k[i - 1][0]) / (k[i][0] - k[i - 1][0]);
            return k[i - 1][1] + t * (k[i][1] - k[i - 1][1]);
        }
    return k[N - 1][1];
}

// The colour look, in display-referred OkLab (the space the measurements were made in).
static inline Vec3 colour_look(Vec3 lab, float strength)
{
    float L = lab.x;
    float C = std::hypot(lab.y, lab.z);
    float h = std::atan2(lab.z, lab.y) * 57.2957795f;

    // Saturation by brightness. Film: less in shadows (2.3 vs ZR 2.8), more in mids (3.6 vs 3.1).
    // The tone curve itself removes saturation (measured: x0.94 in mids, x0.82 in highlights),
    // so mids and highlights get that back; shadows are reduced on top of it.
    static const float SAT_BY_L[6][2] = {{0.00f, 0.88f}, {0.22f, 0.92f}, {0.38f, 1.18f},
                                         {0.70f, 1.22f}, {0.90f, 1.22f}, {1.00f, 1.05f}};
    float chromaScale = knots(SAT_BY_L, L);

    // Hue-specific moves (centre, half-width, hue shift deg, chroma factor). The chroma factors
    // multiply with SAT_BY_L, so the net yellow is ~0.58 and net green ~0.78, the measured gaps.
    //   yellow: film 6.1 vs ZR 10.6 chroma            -> much less saturated
    //   green : film 127 deg vs ZR 136, less saturated -> toward yellow, less saturated
    //   blue  : film skies 222 deg vs ZR 245           -> toward cyan
    //   orange/skin: film 61 vs ZR 66                  -> slightly toward red
    static const float MOVES[4][4] = {{ 98.0f, 35.0f,   0.0f, 0.42f},
                                      {138.0f, 30.0f,  -8.0f, 0.70f},
                                      {245.0f, 35.0f, -15.0f, 1.00f},
                                      { 60.0f, 20.0f,  -3.0f, 1.00f}};
    float hueShift = 0.0f;
    for (const auto& mv : MOVES) {
        float w = hue_window(h, mv[0], mv[1]);
        hueShift += w * mv[2];
        chromaScale *= 1.0f + w * (mv[3] - 1.0f);
    }

    chromaScale = 1.0f + strength * (chromaScale - 1.0f);
    float hr = (h + strength * hueShift) * 0.0174532925f;
    float a = C * chromaScale * std::cos(hr);
    float b = C * chromaScale * std::sin(hr);

    // Neutral balance by brightness. Film greys are about twice as warm-olive as the ZR's.
    float shadowW = 1.0f - smooth(0.25f, 0.45f, L);
    float highW   = smooth(0.65f, 0.85f, L);
    float midW    = 1.0f - shadowW - highW;
    a += strength * (midW * -0.0025f + highW * -0.0020f);
    b += strength * (shadowW * 0.0025f + midW * 0.0025f);
    return {L, a, b};
}

// ------------------------------------------------------------------ the pipeline

// Step 1: DWG/DI -> scene-linear Rec.709 (exposure applied). Halation is added here.
static inline Vec3 scene_linear(Vec3 di, const Params& p)
{
    Vec3 lin = {di_to_lin(di.x), di_to_lin(di.y), di_to_lin(di.z)};
    float e = std::exp2(p.exposure);
    Vec3 c = soft_gamut(mul(DWG_TO_709, lin));
    return {c.x * e, c.y * e, c.z * e};
}

// Step 2: scene-linear Rec.709 -> display Rec.709 gamma 2.4 code values. Grain is added after.
static inline Vec3 render(Vec3 scene, const Params& p)
{
    Vec3 disp = {tone(scene.x, p.contrast), tone(scene.y, p.contrast), tone(scene.z, p.contrast)};
    Vec3 lab = colour_look(lin709_to_oklab(disp), p.strength);
    // Output gamut: compress instead of clipping. Distance 1 (a channel at zero) is only reached
    // by colours far outside Rec.709, so saturated colours roll off smoothly and the look
    // stays smooth enough for a 65-point LUT to reproduce.
    Vec3 out = soft_gamut(oklab_to_lin709(lab), 0.75f, 1.8f);
    const float inv = 1.0f / 2.4f;
    float bl = p.blackLevel;
    auto enc = [&](float v) { return bl + (1.0f - bl) * std::pow(clamp01(v), inv); };
    return {enc(out.x), enc(out.y), enc(out.z)};
}

static inline Vec3 process(Vec3 di, const Params& p) { return render(scene_linear(di, p), p); }

} // namespace ff
