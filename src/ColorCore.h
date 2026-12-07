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
    if (ach <= 1e-6f) return {0.0f, 0.0f, 0.0f};
    auto f = [&](float v) { return std::max(ach - compress_distance((ach - v) / ach, thr, lim) * ach, 0.0f); };
    return {f(c.x), f(c.y), f(c.z)};
}

// ------------------------------------------------------------------ look parameters

struct Params {
    float exposure   = 0.0f;   // stops
    float blackLevel = 0.04f;  // output code value for scene black (0.04 = 4% on the waveform)
    float strength   = 1.0f;   // 0 = tone curve only, 1 = full colour look
};

// Tone: grey and highlight targets. Film stills: 99.5th percentile at ~80%, median ~35%.
static const float GREY_IN   = 0.18f;  // scene grey
static const float GREY_CODE = 0.42f;  // where scene grey lands (before the black-level pedestal)
static const float WHITE_CODE = 0.90f; // asymptote: the brightest highlights approach, never reach, 90%
static const float CONTRAST  = 1.35f;  // slope of the curve around grey

// Per-channel filmic curve (Michaelis-Menten / Naka-Rushton). Per channel on purpose:
// bright colours drift toward white the way film highlights do.
static inline float tone(float x)
{
    const float W = std::pow(WHITE_CODE, 2.4f);
    const float g = std::pow(GREY_CODE, 2.4f);
    const float m = GREY_IN * std::pow(W / g - 1.0f, 1.0f / CONTRAST);
    x = std::max(x, 0.0f);
    float xp = std::pow(x, CONTRAST);
    return W * xp / (xp + std::pow(m, CONTRAST));
}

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
    Vec3 disp = {tone(scene.x), tone(scene.y), tone(scene.z)};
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
