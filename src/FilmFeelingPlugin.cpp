// FilmFeelingPlugin.cpp - OFX wrapper. Looks: two film models baked to 3D LUTs (FilmLut.h, data
// CC BY-SA 4.0 from spektrafilm by Andrea Volpato) and the original FilmFeeling v3 look (ColorCore.h).
// Halation and grain: Texture.h. Input: DaVinci Wide Gamut / DaVinci Intermediate.
// Output: Rec.709 gamma 2.4, or DWG/DI for a different display transform.

#include <algorithm>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <cmath>

#include "ofxsImageEffect.h"
#include "ColorCore.h"
#include "Texture.h"
#include "FilmLut.h"

#define kPluginName "FilmFeeling"
#define kPluginGrouping "FilmFeeling"
#define kPluginIdentifier "com.sundayset.FilmFeeling"
#define kPluginVersionMajor 1
#define kPluginVersionMinor 1

namespace {

const char* kLook = "look";
const char* kOutput = "output";
const char* kExposure = "exposure";
const char* kBlack = "blackLevel";
const char* kStrength = "strength";
const char* kContrast = "contrast";
const char* kHalation = "halation";
const char* kHalRadius = "halationRadius";
const char* kGrain = "grain";
const char* kGrainSize = "grainSize";

enum Look { kLookPrint = 0, kLookTrichrome = 1, kLookV3 = 2 };
enum Output { kOutRec709 = 0, kOutDWG = 1 };

// The four film LUTs, loaded once from the bundle's Resources folder.
struct FilmLuts {
    ff::Lut3D lut[2][2];       // [look][output]
    float black[2] = {0, 0};   // print black of each look's Rec.709 LUT
    bool ok = false;
    std::string error;
};
const FilmLuts& film_luts()
{
    static FilmLuts L;
    static std::once_flag once;
    std::call_once(once, [] {
        const std::string dir = ff::resources_dir();
        const char* names[2][2] = {{"print_rec709.fflut", "print_dwg.fflut"},
                                   {"trichrome_rec709.fflut", "trichrome_dwg.fflut"}};
        L.ok = true;
        for (int l = 0; l < 2; l++)
            for (int o = 0; o < 2; o++)
                if (!L.lut[l][o].load(dir + names[l][o])) {
                    L.ok = false;
                    L.error = "FilmFeeling: missing film data " + dir + names[l][o] + ". Reinstall the plugin.";
                }
        if (L.ok)
            for (int l = 0; l < 2; l++) L.black[l] = ff::lut_black(L.lut[l][kOutRec709]);
    });
    return L;
}

// Run fn(y0, y1) over rows on all cores.
template <class F>
void parallel_rows(int y0, int y1, F fn)
{
    int n = std::max(1u, std::thread::hardware_concurrency());
    int rows = y1 - y0;
    n = std::min(n, std::max(rows, 1));
    std::vector<std::thread> pool;
    for (int i = 0; i < n; i++) {
        int a = y0 + rows * i / n, b = y0 + rows * (i + 1) / n;
        pool.emplace_back([=] { fn(a, b); });
    }
    for (auto& t : pool) t.join();
}

class FilmFeelingEffect : public OFX::ImageEffect {
public:
    explicit FilmFeelingEffect(OfxImageEffectHandle handle) : ImageEffect(handle)
    {
        dstClip_ = fetchClip(kOfxImageEffectOutputClipName);
        srcClip_ = fetchClip(kOfxImageEffectSimpleSourceClipName);
        look_ = fetchChoiceParam(kLook);
        output_ = fetchChoiceParam(kOutput);
        exposure_ = fetchDoubleParam(kExposure);
        black_ = fetchDoubleParam(kBlack);
        strength_ = fetchDoubleParam(kStrength);
        contrast_ = fetchDoubleParam(kContrast);
        halation_ = fetchDoubleParam(kHalation);
        halRadius_ = fetchDoubleParam(kHalRadius);
        grain_ = fetchDoubleParam(kGrain);
        grainSize_ = fetchDoubleParam(kGrainSize);
        updateEnabled();
    }

    void changedParam(const OFX::InstanceChangedArgs&, const std::string& name) override
    {
        if (name == kLook || name == kOutput) updateEnabled();
    }

    // Contrast and Look Strength belong to the v3 look; Black Level and the Rec.709 grain
    // apply to Rec.709 output. Grey out the controls that do nothing.
    void updateEnabled()
    {
        int look = 0, out = 0;
        look_->getValue(look);
        output_->getValue(out);
        const bool v3 = look == kLookV3;
        contrast_->setEnabled(v3);
        strength_->setEnabled(v3);
        output_->setEnabled(!v3);
        black_->setEnabled(v3 || out == kOutRec709);
    }

    void render(const OFX::RenderArguments& args) override
    {
        std::unique_ptr<OFX::Image> dst(dstClip_->fetchImage(args.time));
        std::unique_ptr<OFX::Image> src(srcClip_->fetchImage(args.time));
        if (!dst || !src) OFX::throwSuiteStatusException(kOfxStatFailed);
        if (src->getPixelDepth() != OFX::eBitDepthFloat || dst->getPixelDepth() != OFX::eBitDepthFloat ||
            src->getPixelComponents() != OFX::ePixelComponentRGBA ||
            dst->getPixelComponents() != OFX::ePixelComponentRGBA)
            OFX::throwSuiteStatusException(kOfxStatErrFormat);

        const double t = args.time;
        int look = 0, out = 0;
        look_->getValueAtTime(t, look);
        output_->getValueAtTime(t, out);
        const bool film = look != kLookV3;
        const bool rec709 = !film || out == kOutRec709;
        const FilmLuts* luts = nullptr;
        if (film) {
            luts = &film_luts();
            if (!luts->ok) {
                setPersistentMessage(OFX::Message::eMessageError, "", luts->error);
                OFX::throwSuiteStatusException(kOfxStatFailed);
            }
        }
        ff::Params p;
        p.exposure = float(exposure_->getValueAtTime(t));
        p.blackLevel = float(black_->getValueAtTime(t)) / 100.0f;
        p.strength = float(strength_->getValueAtTime(t));
        p.contrast = float(contrast_->getValueAtTime(t));
        ff::HalationParams hp;
        hp.amount = float(halation_->getValueAtTime(t));
        hp.radius = float(halRadius_->getValueAtTime(t)) / 1000.0f;
        ff::GrainParams gp;
        gp.amount = float(grain_->getValueAtTime(t));
        gp.size = float(grainSize_->getValueAtTime(t));
        ff::GrainParams gpLog = gp;
        gpLog.amount *= 0.5f;

        // Work on the whole source image (tiles are disabled), so halation sees its neighbours.
        const OfxRectI sb = src->getBounds();
        const int w = sb.x2 - sb.x1, h = sb.y2 - sb.y1;
        if (w <= 0 || h <= 0) return;
        const double sx = args.renderScale.x > 0 ? args.renderScale.x : 1.0;
        const double sy = args.renderScale.y > 0 ? args.renderScale.y : 1.0;
        const OfxRectD rod = srcClip_->getRegionOfDefinition(t);
        const float fullWidthPx = float((rod.x2 - rod.x1) * sx);   // frame width at this render scale

        std::vector<float> scene(size_t(w) * h * 3);
        parallel_rows(0, h, [&](int a, int b) {
            for (int y = a; y < b; y++)
                for (int x = 0; x < w; x++) {
                    const float* px = static_cast<const float*>(src->getPixelAddress(sb.x1 + x, sb.y1 + y));
                    ff::Vec3 s = {0, 0, 0};
                    if (px) s = film ? ff::film_scene({px[0], px[1], px[2]}, p.exposure)
                                     : ff::scene_linear({px[0], px[1], px[2]}, p);
                    float* o = &scene[(size_t(y) * w + x) * 3];
                    o[0] = s.x; o[1] = s.y; o[2] = s.z;
                }
        });

        ff::apply_halation(scene, w, h, fullWidthPx, hp);

        const OfxRectI rw = args.renderWindow;
        const uint32_t frame = uint32_t(std::lround(t));
        parallel_rows(rw.y1, rw.y2, [&](int a, int b) {
            for (int y = a; y < b; y++)
                for (int x = rw.x1; x < rw.x2; x++) {
                    float* d = static_cast<float*>(dst->getPixelAddress(x, y));
                    if (!d) continue;
                    const int ix = x - sb.x1, iy = y - sb.y1;
                    if (ix < 0 || iy < 0 || ix >= w || iy >= h) { d[0] = d[1] = d[2] = d[3] = 0; continue; }
                    const float* s = &scene[(size_t(iy) * w + ix) * 3];
                    ff::Vec3 c = film ? ff::film_render({s[0], s[1], s[2]}, luts->lut[look][out], rec709,
                                                        p.blackLevel, luts->black[look])
                                      : ff::render({s[0], s[1], s[2]}, p);
                    // Grain positions in full-resolution pixels so grain size holds at any render scale.
                    // On DWG/DI output the grain is added to the log signal at half strength.
                    c = ff::apply_grain(c, float(x / sx), float(y / sy), frame, rec709 ? gp : gpLog);
                    const float* sp = static_cast<const float*>(src->getPixelAddress(x, y));
                    d[0] = c.x; d[1] = c.y; d[2] = c.z; d[3] = sp ? sp[3] : 1.0f;
                }
        });
    }

private:
    OFX::Clip* dstClip_;
    OFX::Clip* srcClip_;
    OFX::ChoiceParam *look_, *output_;
    OFX::DoubleParam *exposure_, *black_, *strength_, *contrast_, *halation_, *halRadius_, *grain_, *grainSize_;
};

class FilmFeelingFactory : public OFX::PluginFactoryHelper<FilmFeelingFactory> {
public:
    FilmFeelingFactory() : OFX::PluginFactoryHelper<FilmFeelingFactory>(kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor) {}

    void describe(OFX::ImageEffectDescriptor& desc) override
    {
        desc.setLabels(kPluginName, kPluginName, kPluginName);
        desc.setPluginGrouping(kPluginGrouping);
        desc.setPluginDescription("Film look. Input: DaVinci Wide Gamut / DaVinci Intermediate. "
                                  "Output: Rec.709 Gamma 2.4 or DWG/DI. Film data: spektrafilm by Andrea Volpato "
                                  "(github.com/andreavolpato/spektrafilm), CC BY-SA 4.0.");
        desc.addSupportedContext(OFX::eContextFilter);
        desc.addSupportedContext(OFX::eContextGeneral);
        desc.addSupportedBitDepth(OFX::eBitDepthFloat);
        desc.setSingleInstance(false);
        desc.setHostFrameThreading(false);
        desc.setSupportsMultiResolution(false);
        desc.setSupportsTiles(false);
        desc.setTemporalClipAccess(false);
        desc.setRenderTwiceAlways(false);
        desc.setSupportsMultipleClipPARs(false);
        desc.setRenderThreadSafety(OFX::eRenderFullySafe);
    }

    void describeInContext(OFX::ImageEffectDescriptor& desc, OFX::ContextEnum) override
    {
        OFX::ClipDescriptor* src = desc.defineClip(kOfxImageEffectSimpleSourceClipName);
        src->addSupportedComponent(OFX::ePixelComponentRGBA);
        src->setSupportsTiles(false);
        OFX::ClipDescriptor* dst = desc.defineClip(kOfxImageEffectOutputClipName);
        dst->addSupportedComponent(OFX::ePixelComponentRGBA);
        dst->setSupportsTiles(false);

        OFX::PageParamDescriptor* page = desc.definePageParam("Controls");
        auto param = [&](const char* name, const char* label, const char* hint, double def, double lo, double hi) {
            OFX::DoubleParamDescriptor* d = desc.defineDoubleParam(name);
            d->setLabels(label, label, label);
            d->setHint(hint);
            d->setDefault(def);
            d->setRange(lo, hi);
            d->setDisplayRange(lo, hi);
            page->addChild(*d);
        };
        OFX::ChoiceParamDescriptor* lk = desc.defineChoiceParam(kLook);
        lk->setLabels("Look", "Look", "Look");
        lk->setHint("Print: Kodak Vision3 250D negative printed on 2383 (spectral simulation). "
                    "Trichrome: three-colour separations printed in three dyes, as in dye-transfer and carbro prints. "
                    "FilmFeeling v3: the earlier look tuned to the reference stills.");
        lk->appendOption("Print (Vision3 250D > 2383)");
        lk->appendOption("Trichrome");
        lk->appendOption("FilmFeeling v3");
        lk->setDefault(kLookPrint);
        page->addChild(*lk);
        OFX::ChoiceParamDescriptor* op = desc.defineChoiceParam(kOutput);
        op->setLabels("Output", "Output", "Output");
        op->setHint("Rec.709: the finished print. DWG/DI: the film's colour with greys unchanged, "
                    "for a different display transform after this node. Print and Trichrome only.");
        op->appendOption("Rec.709 Gamma 2.4");
        op->appendOption("DaVinci Wide Gamut / Intermediate");
        op->setDefault(kOutRec709);
        page->addChild(*op);
        param(kExposure, "Exposure", "Exposure into the look, in stops.", 0.0, -4.0, 4.0);
        param(kContrast, "Contrast", "FilmFeeling v3 only. Steepness of the tone curve around grey. 1.0 = base curve.", 1.2, 0.7, 2.0);
        param(kBlack, "Black Level", "Rec.709 output: level of the deepest black, in % of the waveform.", 4.0, 0.0, 15.0);
        param(kStrength, "Look Strength", "FilmFeeling v3 only. 0 = tone curve only, 1 = full colour look.", 1.0, 0.0, 1.5);
        param(kHalation, "Halation", "Red glow around bright sources. Post only: not included in LUTs.", 0.0, 0.0, 1.0);
        param(kHalRadius, "Halation Radius", "Glow reach, in thousandths of the frame width (6 = 23 px at UHD).", 6.0, 1.0, 20.0);
        param(kGrain, "Grain", "Grain amount. Post only: not included in LUTs.", 0.0, 0.0, 1.0);
        param(kGrainSize, "Grain Size", "Grain size in pixels at full resolution.", 1.5, 0.5, 5.0);
    }

    OFX::ImageEffect* createInstance(OfxImageEffectHandle handle, OFX::ContextEnum) override
    {
        return new FilmFeelingEffect(handle);
    }
};

} // namespace

namespace OFX { namespace Plugin {
void getPluginIDs(OFX::PluginFactoryArray& ids)
{
    static FilmFeelingFactory factory;
    ids.push_back(&factory);
}
}} // namespace OFX::Plugin
