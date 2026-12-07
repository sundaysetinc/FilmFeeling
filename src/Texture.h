// Texture.h - halation and grain. These depend on neighbouring pixels or on the frame
// number, so they cannot go into a LUT: on-set LUTs carry the colour look only.

#pragma once
#include <cstdint>
#include <vector>
#include <cmath>
#include <algorithm>
#include "ColorCore.h"

namespace ff {

static inline int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

// ------------------------------------------------------------------ halation
// Light that passes through the emulsion, reflects off the film base and re-exposes the
// red (and a little of the green) layer around bright sources. Works in scene-linear.

struct HalationParams {
    float amount = 0.0f;     // 0..1
    float radius = 0.006f;   // glow reach as a fraction of frame width (0.006 = 23 px at UHD)
    float threshold = 1.0f;  // scene-linear level where halation starts (~2.5 stops over grey)
};

// One horizontal + one vertical box pass; called three times it approximates a Gaussian.
static inline void box_blur(std::vector<float>& img, std::vector<float>& tmp, int w, int h, int r)
{
    if (r < 1) return;
    tmp.resize(img.size());
    const float norm = 1.0f / float(2 * r + 1);
    for (int y = 0; y < h; y++) {
        const float* row = &img[size_t(y) * w];
        float* out = &tmp[size_t(y) * w];
        float acc = 0.0f;
        for (int i = -r; i <= r; i++) acc += row[clampi(i, 0, w - 1)];
        for (int x = 0; x < w; x++) {
            out[x] = acc * norm;
            acc += row[std::min(x + r + 1, w - 1)] - row[std::max(x - r, 0)];
        }
    }
    for (int x = 0; x < w; x++) {
        float acc = 0.0f;
        for (int i = -r; i <= r; i++) acc += tmp[size_t(clampi(i, 0, h - 1)) * w + x];
        for (int y = 0; y < h; y++) {
            img[size_t(y) * w + x] = acc * norm;
            acc += tmp[size_t(std::min(y + r + 1, h - 1)) * w + x] - tmp[size_t(std::max(y - r, 0)) * w + x];
        }
    }
}

// scene: interleaved RGB scene-linear Rec.709, modified in place.
// frameWidth: full-resolution frame width, so the radius matches at any render scale.
static inline void apply_halation(std::vector<float>& scene, int w, int h, float pixelsPerFrameWidth,
                                  const HalationParams& hp)
{
    if (hp.amount <= 0.0f) return;
    std::vector<float> mask(size_t(w) * h), tmp;
    for (size_t i = 0; i < mask.size(); i++) {
        const float* c = &scene[i * 3];
        float y = 0.2126f * c[0] + 0.7152f * c[1] + 0.0722f * c[2];
        mask[i] = std::max(y - hp.threshold, 0.0f);
    }
    int r = std::max(1, int(std::lround(hp.radius * pixelsPerFrameWidth / 3.0f)));  // 3 passes
    for (int pass = 0; pass < 3; pass++) box_blur(mask, tmp, w, h, r);
    for (size_t i = 0; i < mask.size(); i++) {
        float g = mask[i] * hp.amount;
        scene[i * 3 + 0] += g;
        scene[i * 3 + 1] += g * 0.30f;
        scene[i * 3 + 2] += g * 0.04f;
    }
}

// ------------------------------------------------------------------ grain
// Value noise from an integer hash, new every frame. Strength peaks in the midtones, as
// in film, where it is most visible; near black and white it fades.

struct GrainParams {
    float amount = 0.0f;  // 0..1
    float size = 1.5f;    // grain size in full-resolution pixels
};

static inline uint32_t hash3(uint32_t x, uint32_t y, uint32_t z)
{
    uint32_t h = x * 0x8da6b343u ^ y * 0xd8163841u ^ z * 0xcb1ab31fu;
    h ^= h >> 16; h *= 0x7feb352du; h ^= h >> 15; h *= 0x846ca68bu; h ^= h >> 16;
    return h;
}
static inline float hnoise(int x, int y, uint32_t seed)   // roughly Gaussian, mean 0, sd ~0.4
{
    uint32_t h = hash3(uint32_t(x), uint32_t(y), seed);
    return ((h & 0xffff) + (h >> 16)) * (1.0f / 65535.0f) - 1.0f;
}
static inline float value_noise(float x, float y, uint32_t seed)
{
    int xi = int(std::floor(x)), yi = int(std::floor(y));
    float fx = x - xi, fy = y - yi;
    fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
    float a = hnoise(xi, yi, seed), b = hnoise(xi + 1, yi, seed);
    float c = hnoise(xi, yi + 1, seed), d = hnoise(xi + 1, yi + 1, seed);
    return (a + (b - a) * fx) + ((c + (d - c) * fx) - (a + (b - a) * fx)) * fy;
}

// code: display code value RGB (0..1). (fx, fy): position in full-resolution pixels.
static inline Vec3 apply_grain(Vec3 code, float fx, float fy, uint32_t frame, const GrainParams& gp)
{
    if (gp.amount <= 0.0f) return code;
    float s = std::max(gp.size, 0.5f);
    float u = fx / s, v = fy / s;
    uint32_t base = frame * 4u;
    float nl = value_noise(u, v, base);
    float nr = value_noise(u + 17.3f, v, base + 1), ng = value_noise(u, v + 31.7f, base + 2),
          nb = value_noise(u + 53.1f, v + 7.9f, base + 3);
    float y = 0.2126f * code.x + 0.7152f * code.y + 0.0722f * code.z;
    float amp = gp.amount * 0.09f * (0.25f + 3.0f * y * (1.0f - y));
    return {clamp01(code.x + amp * (0.75f * nl + 0.35f * nr)),
            clamp01(code.y + amp * (0.75f * nl + 0.35f * ng)),
            clamp01(code.z + amp * (0.75f * nl + 0.45f * nb))};
}

} // namespace ff
