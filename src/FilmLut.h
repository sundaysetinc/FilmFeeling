// FilmLut.h - 3D LUTs baked from the spektrafilm film models (film_models/bake.py), shipped in the
// bundle's Contents/Resources folder. Input: DaVinci Intermediate code values.
// LUT data: CC BY-SA 4.0, film data by Andrea Volpato (github.com/andreavolpato/spektrafilm).
//
// File format (.fflut): 8 bytes "FFLUT1\0\0", int32 n, then n*n*n*3 float32, red varying fastest.

#pragma once
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <string>
#include <vector>
#include <cmath>
#include "ColorCore.h"

#if defined(__APPLE__) || defined(__linux__)
#include <dlfcn.h>
#endif

namespace ff {

struct Lut3D {
    int n = 0;
    std::vector<float> t;   // n^3 * 3
    bool ok() const { return n >= 2 && t.size() == size_t(n) * n * n * 3; }

    bool load(const std::string& path)
    {
        FILE* f = std::fopen(path.c_str(), "rb");
        if (!f) return false;
        char magic[8]; int32_t size = 0;
        bool good = std::fread(magic, 1, 8, f) == 8 && std::memcmp(magic, "FFLUT1", 6) == 0 &&
                    std::fread(&size, 4, 1, f) == 1 && size >= 2 && size <= 129;
        if (good) {
            t.resize(size_t(size) * size * size * 3);
            good = std::fread(t.data(), sizeof(float), t.size(), f) == t.size();
        }
        std::fclose(f);
        n = good ? size : 0;
        if (!good) t.clear();
        return good;
    }

    const float* at(int r, int g, int b) const { return &t[((size_t(b) * n + g) * n + r) * 3]; }

    // Tetrahedral interpolation; input clamped to [0, 1].
    Vec3 apply(Vec3 c) const
    {
        const float s = float(n - 1);
        float fr = clamp01(c.x) * s, fg = clamp01(c.y) * s, fb = clamp01(c.z) * s;
        int r0 = std::min(int(fr), n - 2), g0 = std::min(int(fg), n - 2), b0 = std::min(int(fb), n - 2);
        float dr = fr - r0, dg = fg - g0, db = fb - b0;
        const float* c000 = at(r0, g0, b0);
        const float* c111 = at(r0 + 1, g0 + 1, b0 + 1);
        const float *A, *B; float w0, w1, w2, w3;
        if (dr >= dg) {
            if (dg >= db)      { A = at(r0 + 1, g0, b0); B = at(r0 + 1, g0 + 1, b0); w0 = 1 - dr; w1 = dr - dg; w2 = dg - db; w3 = db; }
            else if (dr >= db) { A = at(r0 + 1, g0, b0); B = at(r0 + 1, g0, b0 + 1); w0 = 1 - dr; w1 = dr - db; w2 = db - dg; w3 = dg; }
            else               { A = at(r0, g0, b0 + 1); B = at(r0 + 1, g0, b0 + 1); w0 = 1 - db; w1 = db - dr; w2 = dr - dg; w3 = dg; }
        } else {
            if (db >= dg)      { A = at(r0, g0, b0 + 1); B = at(r0, g0 + 1, b0 + 1); w0 = 1 - db; w1 = db - dg; w2 = dg - dr; w3 = dr; }
            else if (db >= dr) { A = at(r0, g0 + 1, b0); B = at(r0, g0 + 1, b0 + 1); w0 = 1 - dg; w1 = dg - db; w2 = db - dr; w3 = dr; }
            else               { A = at(r0, g0 + 1, b0); B = at(r0 + 1, g0 + 1, b0); w0 = 1 - dg; w1 = dg - dr; w2 = dr - db; w3 = db; }
        }
        return {w0 * c000[0] + w1 * A[0] + w2 * B[0] + w3 * c111[0],
                w0 * c000[1] + w1 * A[1] + w2 * B[1] + w3 * c111[1],
                w0 * c000[2] + w1 * A[2] + w2 * B[2] + w3 * c111[2]};
    }
};

// Folder holding this binary's bundle resources: <bundle>/Contents/Resources/
static inline std::string resources_dir()
{
#if defined(__APPLE__) || defined(__linux__)
    Dl_info info;
    if (dladdr(reinterpret_cast<void*>(&resources_dir), &info) && info.dli_fname) {
        std::string p(info.dli_fname);                 // .../Contents/MacOS/FilmFeeling.ofx
        size_t a = p.find_last_of('/');
        if (a != std::string::npos) {
            size_t b = p.find_last_of('/', a - 1);      // .../Contents
            if (b != std::string::npos) return p.substr(0, b) + "/Resources/";
        }
    }
#endif
    return "";
}

// ------------------------------------------------------------------ film-look pipeline

// Step 1: DWG/DI -> scene-linear DWG with exposure. Halation is added to this.
static inline Vec3 film_scene(Vec3 di, float exposure)
{
    const float e = std::exp2(exposure);
    return {di_to_lin(di.x) * e, di_to_lin(di.y) * e, di_to_lin(di.z) * e};
}

// Step 2: scene-linear DWG -> LUT output.
// Rec.709 output: gamma 2.4 code values, black remapped so the print's own black (lutBlack)
// lands on blackLevel. DWG output: DaVinci Intermediate, greys unchanged.
static inline Vec3 film_render(Vec3 scene, const Lut3D& lut, bool rec709, float blackLevel, float lutBlack)
{
    Vec3 o = lut.apply({lin_to_di(scene.x), lin_to_di(scene.y), lin_to_di(scene.z)});
    if (!rec709) return o;
    const float k = (1.0f - blackLevel) / std::max(1.0f - lutBlack, 1e-3f);
    auto f = [&](float v) { return clamp01(blackLevel + (v - lutBlack) * k); };
    return {f(o.x), f(o.y), f(o.z)};
}

// Luma of the LUT's output for the darkest input (DI 0): the print's maximum density.
static inline float lut_black(const Lut3D& lut)
{
    Vec3 b = lut.apply({0, 0, 0});
    return 0.2126f * b.x + 0.7152f * b.y + 0.0722f * b.z;
}

} // namespace ff
