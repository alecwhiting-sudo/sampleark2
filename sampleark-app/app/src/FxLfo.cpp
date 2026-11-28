#include "FxLfo.h"
#include <cmath>

namespace sa::lfo
{
namespace
{
    const std::vector<const char*> kFxNames    = { "Delay", "Filter", "Reverb", "Bitcrush", "Autopan", "Mod FX" };
    const std::vector<const char*> kParamSlots = { "1", "2", "3", "4", "5", "6" };   // relabelled per target
    const std::vector<const char*> kShapeNames = { "Sine", "Tri", "Saw", "Ramp", "Sqr", "S&H", "Drift" };
    const std::vector<const char*> kSyncNames  = { "Free", "4bar", "2bar", "1bar", "1/2", "1/4", "1/8", "1/16" };
    const double kSyncBeats[] = { 0.0, 16.0, 8.0, 4.0, 2.0, 1.0, 0.5, 0.25 };   // cycle length in beats
    const std::vector<const char*> kPolarityNames = { "+/-", "Up", "Down" };

    int seg (const std::vector<float>& p, int i, int count)
    {
        return juce::jlimit (0, count - 1, (int) std::round (i < (int) p.size() ? p[(size_t) i] : 0.0f));
    }
    float val (const std::vector<float>& p, int i, float def)
    {
        return i < (int) p.size() ? p[(size_t) i] : def;
    }
}

const std::vector<TargetFx>& targets()
{
    // Order must match kFxNames. Distortion, Compression, Limiter and Ducker are not offered.
    static const std::vector<TargetFx> t = {
        { FxType::Delay,    { 0, 1, 2, 3, 9, 4 } },   // Time, Feedbk, LP, HP, Send, Mix
        { FxType::Filter,   { 0, 1, 2, 4 } },      // Cutoff, Reso, Env, Mix
        { FxType::Reverb,   { 3, 2 } },            // Send, Mix
        { FxType::Bitcrush, { 0, 1, 2 } },         // Bits, Rate, Mix
        { FxType::Autopan,  { 0, 1, 2 } },         // Rate, Depth, Phase
        { FxType::Mod,      { 0, 1, 2, 3, 6, 4 } },   // Rate, Depth, Time, Feedbk, Send, Mix
    };
    return t;
}

FxInfo info()
{
    // Default: a gentle one-bar sine on the Filter cutoff. The slot itself starts off.
    return { "LFO", { { "fx",     "To",     1.0f, kFxNames },
                      { "param",  "Param",  0.0f, kParamSlots },
                      { "shape",  "Shape",  0.0f, kShapeNames },
                      { "sync",   "Sync",   3.0f, kSyncNames },
                      { "polar",  "Polar",  0.0f, kPolarityNames },
                      { "rate",   "Rate",   0.45f },
                      { "depth",  "Depth",  0.3f } }, true };
}

Target target (const std::vector<float>& p)
{
    const auto& t = targets();
    const auto& fx = t[(size_t) seg (p, pFx, (int) t.size())];
    return { fx.type, fx.params[(size_t) seg (p, pParam, (int) fx.params.size())] };
}

juce::String paramLabel (FxType type, int param)
{
    const auto& ps = fxInfo (type).params;
    return juce::isPositiveAndBelow (param, (int) ps.size()) ? juce::String (ps[(size_t) param].label) : juce::String();
}

bool active (const FxSlot& s)
{
    return s.type == FxType::Lfo && s.on && val (s.params, pDepth, 0.0f) > 0.0001f;
}

double rateHz (float r) { return 0.05 * std::pow (400.0, (double) juce::jlimit (0.0f, 1.0f, r)); }

double cycleSeconds (const std::vector<float>& p, double tempoBpm)
{
    const int s = seg (p, pSync, (int) kSyncNames.size());
    if (s == 0) return 1.0 / rateHz (val (p, pRate, 0.45f));
    return kSyncBeats[s] * 60.0 / juce::jmax (1.0, tempoBpm);
}

juce::String rateText (const std::vector<float>& p, double tempoBpm)
{
    const int s = seg (p, pSync, (int) kSyncNames.size());
    const double hz = 1.0 / cycleSeconds (p, tempoBpm);
    const juce::String hzText = hz >= 10.0 ? juce::String (hz, 1) + " Hz" : juce::String (hz, 2) + " Hz";
    return s == 0 ? hzText : juce::String (kSyncNames[(size_t) s]) + "  " + hzText;
}

juce::String summary (const std::vector<float>& p)
{
    const auto t = target (p);
    const int s = seg (p, pSync, (int) kSyncNames.size());
    return ("-> " + juce::String (fxInfo (t.type).name) + " " + paramLabel (t.type, t.param) + " - "
            + kShapeNames[(size_t) seg (p, pShape, (int) kShapeNames.size())] + " "
            + (s == 0 ? juce::String (rateHz (val (p, pRate, 0.45f)), 2) + "hz" : juce::String (kSyncNames[(size_t) s]))).toLowerCase();
}

float preview (Shape s, double ph)
{
    ph -= std::floor (ph);
    switch (s)
    {
        case Shape::Sine:       return (float) std::sin (juce::MathConstants<double>::twoPi * ph);
        case Shape::Triangle:   return (float) (ph < 0.5 ? 4.0 * ph - 1.0 : 3.0 - 4.0 * ph);
        case Shape::SawDown:    return (float) (1.0 - 2.0 * ph);
        case Shape::RampUp:     return (float) (2.0 * ph - 1.0);
        case Shape::Square:     return ph < 0.5 ? 1.0f : -1.0f;
        case Shape::SampleHold: { static const float steps[] = { 0.6f, -0.3f, 0.9f, -0.8f }; return steps[(int) (ph * 4.0) & 3]; }
        case Shape::Drift:      return (float) (0.7 * std::sin (juce::MathConstants<double>::twoPi * ph)
                                              + 0.3 * std::sin (juce::MathConstants<double>::twoPi * ph * 3.0 + 1.0));
    }
    return 0.0f;
}

void Block::prepare (double sampleRate, double tempoBpm)
{
    sr = sampleRate; tempo = tempoBpm; phase = 0.0;
    rng.setSeed ((juce::int64) 0x5A17);
    rndPrev = rng.nextFloat() * 2.0f - 1.0f;
    rndNext = rng.nextFloat() * 2.0f - 1.0f;
}

float Block::shapeValue (Shape s)
{
    if (s == Shape::SampleHold) return rndPrev;
    if (s == Shape::Drift)      return rndPrev + (rndNext - rndPrev) * (float) (0.5 - 0.5 * std::cos (juce::MathConstants<double>::pi * phase));
    return preview (s, phase);
}

float Block::offset (const std::vector<float>& p)
{
    if ((int) p.size() < kNumParams) return 0.0f;
    const float depth = juce::jlimit (0.0f, 1.0f, p[(size_t) pDepth]);
    if (depth <= 0.0001f) return 0.0f;
    const auto shape = (Shape) seg (p, pShape, (int) kShapeNames.size());
    const auto pol   = (Polarity) seg (p, pPolarity, (int) kPolarityNames.size());
    float v = shapeValue (shape);                              // -1..1
    if (pol == Polarity::Up)   v = 0.5f * (v + 1.0f);          //  0..1
    if (pol == Polarity::Down) v = -0.5f * (v + 1.0f);         // -1..0
    return depth * v;
}

void Block::advance (const std::vector<float>& p, int numSamples)
{
    if ((int) p.size() < kNumParams) return;
    // Advances even at depth 0, so turning the depth up mid-render joins a running LFO.
    phase += (double) numSamples / (cycleSeconds (p, tempo) * sr);
    while (phase >= 1.0)
    {
        phase -= 1.0;
        rndPrev = rndNext;
        rndNext = rng.nextFloat() * 2.0f - 1.0f;
    }
}

float offsetAt (const std::vector<float>& p, double sampleRate, double tempoBpm, int samplePos)
{
    if ((int) p.size() < kNumParams) return 0.0f;
    Block b;
    b.prepare (sampleRate, tempoBpm);
    constexpr int kRenderBlock = 64;                           // FxRack::process block size
    for (int start = 0; start + kRenderBlock <= samplePos; start += kRenderBlock)
        b.advance (p, kRenderBlock);
    return b.offset (p);
}
}
