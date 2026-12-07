// make_lut: export the FilmFeeling colour look (no halation, no grain) as a 65-point .cube LUT.
// usage: make_lut <input: dwg | log3g10> <out.cube> [exposure blackLevel%% strength contrast]
//   dwg     : DaVinci Wide Gamut / DaVinci Intermediate input (use after a CST in Resolve)
//   log3g10 : RED Log3G10 / REDWideGamutRGB input (camera / monitor LUT for R3D)
// Output is always Rec.709 gamma 2.4.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "../src/ColorCore.h"

static float log3g10_to_lin(float x)
{
    const float a = 0.224282f, b = 155.975327f, c = 0.01f, g = 15.1927f;
    return (x < 0.0f ? x / g : (std::pow(10.0f, x / a) - 1.0f) / b) - c;
}
static const float RWG_TO_DWG[9] = {1.046183501f, -0.082175325f, 0.035991824f,
                                    0.002998821f,  0.96228146f,  0.034719719f,
                                    0.018301335f, -0.16802076f,  1.149719424f};

int main(int argc, char** argv)
{
    if (argc < 3) { std::fprintf(stderr, "usage: make_lut dwg|log3g10 out.cube [exposure black%% strength contrast]\n"); return 1; }
    const bool red = std::strcmp(argv[1], "log3g10") == 0;
    if (!red && std::strcmp(argv[1], "dwg") != 0) { std::fprintf(stderr, "input must be dwg or log3g10\n"); return 1; }
    ff::Params p;
    if (argc > 3) p.exposure = float(std::atof(argv[3]));
    if (argc > 4) p.blackLevel = float(std::atof(argv[4])) / 100.0f;
    if (argc > 5) p.strength = float(std::atof(argv[5]));
    if (argc > 6) p.contrast = float(std::atof(argv[6]));

    FILE* f = std::fopen(argv[2], "w");
    if (!f) { std::perror(argv[2]); return 1; }
    const int N = 65;
    std::fprintf(f, "TITLE \"FilmFeeling %s to Rec.709, contrast %.2f\"\n", red ? "Log3G10/RWG" : "DWG/DI", p.contrast);
    std::fprintf(f, "# exposure %.2f, black level %.1f%%, strength %.2f, contrast %.2f. Colour look only: no halation or grain.\n",
                 p.exposure, p.blackLevel * 100, p.strength, p.contrast);
    std::fprintf(f, "LUT_3D_SIZE %d\n", N);
    for (int b = 0; b < N; b++)
        for (int g = 0; g < N; g++)
            for (int r = 0; r < N; r++) {       // red varies fastest
                ff::Vec3 in = {r / float(N - 1), g / float(N - 1), b / float(N - 1)};
                if (red) {
                    ff::Vec3 lin = ff::mul(RWG_TO_DWG, {log3g10_to_lin(in.x), log3g10_to_lin(in.y), log3g10_to_lin(in.z)});
                    in = {ff::lin_to_di(lin.x), ff::lin_to_di(lin.y), ff::lin_to_di(lin.z)};
                }
                ff::Vec3 o = ff::process(in, p);
                std::fprintf(f, "%.6f %.6f %.6f\n", o.x, o.y, o.z);
            }
    std::fclose(f);
    return 0;
}
