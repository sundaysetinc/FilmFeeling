// ff_raw: apply the FilmFeeling look to a raw float image (for previews and tests).
// usage: ff_raw W H [exposure blackLevel strength halation grain grainSize frame contrast] < in.f32 > out.f32
// in : W*H*3 floats, DaVinci Wide Gamut / DaVinci Intermediate
// out: W*H*3 floats, Rec.709 gamma 2.4 code values
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "../src/ColorCore.h"
#include "../src/Texture.h"

int main(int argc, char** argv)
{
    if (argc < 3) { std::fprintf(stderr, "usage: ff_raw W H [exp black strength halation grain grainSize frame]\n"); return 1; }
    int w = std::atoi(argv[1]), h = std::atoi(argv[2]);
    auto arg = [&](int i, float d) { return argc > i ? float(std::atof(argv[i])) : d; };
    ff::Params p; p.exposure = arg(3, 0); p.blackLevel = arg(4, 0.04f); p.strength = arg(5, 1);
    ff::HalationParams hp; hp.amount = arg(6, 0);
    ff::GrainParams gp; gp.amount = arg(7, 0); gp.size = arg(8, 1.5f);
    uint32_t frame = uint32_t(arg(9, 0));
    p.contrast = arg(10, 1.2f);

    size_t n = size_t(w) * h * 3;
    std::vector<float> img(n);
    if (std::fread(img.data(), sizeof(float), n, stdin) != n) { std::fprintf(stderr, "short input\n"); return 1; }
    for (size_t i = 0; i < n; i += 3) {
        ff::Vec3 s = ff::scene_linear({img[i], img[i + 1], img[i + 2]}, p);
        img[i] = s.x; img[i + 1] = s.y; img[i + 2] = s.z;
    }
    ff::apply_halation(img, w, h, float(w), hp);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            size_t i = (size_t(y) * w + x) * 3;
            ff::Vec3 c = ff::render({img[i], img[i + 1], img[i + 2]}, p);
            c = ff::apply_grain(c, float(x), float(y), frame, gp);
            img[i] = c.x; img[i + 1] = c.y; img[i + 2] = c.z;
        }
    std::fwrite(img.data(), sizeof(float), n, stdout);
    return 0;
}
