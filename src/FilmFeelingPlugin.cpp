// FilmFeelingPlugin.cpp - OFX wrapper around ColorCore.h (colour look) and Texture.h
// (halation, grain). Input: DaVinci Wide Gamut / DaVinci Intermediate. Output: Rec.709 gamma 2.4.

#include <algorithm>
#include <memory>
#include <thread>
#include <vector>
#include <cmath>

#include "ofxsImageEffect.h"
#include "ColorCore.h"
#include "Texture.h"

#define kPluginName "FilmFeeling"
#define kPluginGrouping "FilmFeeling"
#define kPluginIdentifier "com.sundayset.FilmFeeling"
#define kPluginVersionMajor 1
#define kPluginVersionMinor 0

namespace {

const char* kExposure = "exposure";
const char* kBlack = "blackLevel";
const char* kStrength = "strength";
const char* kContrast = "contrast";
const char* kHalation = "halation";
const char* kHalRadius = "halationRadius";
const char* kGrain = "grain";
const char* kGrainSize = "grainSize";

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
        exposure_ = fetchDoubleParam(kExposure);
        black_ = fetchDoubleParam(kBlack);
        strength_ = fetchDoubleParam(kStrength);
        contrast_ = fetchDoubleParam(kContrast);
        halation_ = fetchDoubleParam(kHalation);
        halRadius_ = fetchDoubleParam(kHalRadius);
        grain_ = fetchDoubleParam(kGrain);
        grainSize_ = fetchDoubleParam(kGrainSize);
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
                    ff::Vec3 s = px ? ff::scene_linear({px[0], px[1], px[2]}, p) : ff::Vec3{0, 0, 0};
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
                    ff::Vec3 c = ff::render({s[0], s[1], s[2]}, p);
                    // Grain positions in full-resolution pixels so grain size holds at any render scale.
                    c = ff::apply_grain(c, float(x / sx), float(y / sy), frame, gp);
                    const float* sp = static_cast<const float*>(src->getPixelAddress(x, y));
                    d[0] = c.x; d[1] = c.y; d[2] = c.z; d[3] = sp ? sp[3] : 1.0f;
                }
        });
    }

private:
    OFX::Clip* dstClip_;
    OFX::Clip* srcClip_;
    OFX::DoubleParam *exposure_, *black_, *strength_, *contrast_, *halation_, *halRadius_, *grain_, *grainSize_;
};

class FilmFeelingFactory : public OFX::PluginFactoryHelper<FilmFeelingFactory> {
public:
    FilmFeelingFactory() : OFX::PluginFactoryHelper<FilmFeelingFactory>(kPluginIdentifier, kPluginVersionMajor, kPluginVersionMinor) {}

    void describe(OFX::ImageEffectDescriptor& desc) override
    {
        desc.setLabels(kPluginName, kPluginName, kPluginName);
        desc.setPluginGrouping(kPluginGrouping);
        desc.setPluginDescription("Film look. Input: DaVinci Wide Gamut / DaVinci Intermediate. Output: Rec.709 Gamma 2.4.");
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
        param(kExposure, "Exposure", "Exposure into the look, in stops.", 0.0, -4.0, 4.0);
        param(kContrast, "Contrast", "Steepness of the tone curve around grey. 1.0 = base curve.", 1.2, 0.7, 2.0);
        param(kBlack, "Black Level", "Output level of scene black, in % of the waveform.", 4.0, 0.0, 15.0);
        param(kStrength, "Look Strength", "0 = tone curve only, 1 = full colour look.", 1.0, 0.0, 1.5);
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
