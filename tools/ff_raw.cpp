// ff_raw: apply the FilmFeeling look to a raw float image (for previews and tests).
// usage: ff_raw W H [exposure blackLevel strength halation grain grainSize frame contrast look output] < in.f32 > out.f32
// look: 0 Print, 1 Trichrome, 2 v3 (default). output: 0 Rec.709, 1 DWG/DI. Film LUTs are read from $FF_LUT_DIR.
// in : W*H*3 floats, DaVinci Wide Gamut / DaVinci Intermediate
// out: W*H*3 floats, Rec.709 gamma 2.4 code values
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "../src/ColorCore.h"
#include "../src/Texture.h"
#include "../src/FilmLut.h"
#include <string>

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
    const int look = int(arg(11, 2)), out = int(arg(12, 0));
    const bool film = look != 2, rec709 = !film || out == 0;
    ff::Lut3D lut; float lutBlack = 0;
    if (film) {
        const char* names[2][2] = {{"print_rec709.fflut", "print_dwg.fflut"}, {"trichrome_rec709.fflut", "trichrome_dwg.fflut"}};
        const char* dir = std::getenv("FF_LUT_DIR");
        std::string path = std::string(dir ? dir : ".") + "/" + names[look][out];
        if (!lut.load(path)) { std::fprintf(stderr, "cannot load %s\n", path.c_str()); return 1; }
        ff::Lut3D l709;
        if (!l709.load(std::string(dir ? dir : ".") + "/" + names[look][0])) return 1;
        lutBlack = ff::lut_black(l709);
    }
    ff::GrainParams gpLog = gp; gpLog.amount *= 0.5f;

    size_t n = size_t(w) * h * 3;
    std::vector<float> img(n);
    if (std::fread(img.data(), sizeof(float), n, stdin) != n) { std::fprintf(stderr, "short input\n"); return 1; }
    for (size_t i = 0; i < n; i += 3) {
        ff::Vec3 s = film ? ff::film_scene({img[i], img[i + 1], img[i + 2]}, p.exposure)
                          : ff::scene_linear({img[i], img[i + 1], img[i + 2]}, p);
        img[i] = s.x; img[i + 1] = s.y; img[i + 2] = s.z;
    }
    ff::apply_halation(img, w, h, float(w), hp);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            size_t i = (size_t(y) * w + x) * 3;
            ff::Vec3 c = film ? ff::film_render({img[i], img[i + 1], img[i + 2]}, lut, rec709, p.blackLevel, lutBlack)
                              : ff::render({img[i], img[i + 1], img[i + 2]}, p);
            c = ff::apply_grain(c, float(x), float(y), frame, rec709 ? gp : gpLog);
            img[i] = c.x; img[i + 1] = c.y; img[i + 2] = c.z;
        }
    std::fwrite(img.data(), sizeof(float), n, stdout);
    return 0;
}
