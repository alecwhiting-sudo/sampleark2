#include "FxLfo.h"
#include <cmath>

namespace sa::lfo
{
namespace
{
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

FxInfo withLfo (FxInfo info, std::vector<int> targets)
{
    std::vector<const char*> targetNames;
    for (int t : targets) targetNames.push_back (info.params[(size_t) t].label);

    info.lfoBase    = (int) info.params.size();
    info.lfoTargets = std::move (targets);
    // Order must match lfo::Param.
    info.params.push_back ({ "lfoTarget", "LFO To",    0.0f, targetNames });
    info.params.push_back ({ "lfoShape",  "LFO Shape", 0.0f, kShapeNames });
    info.params.push_back ({ "lfoSync",   "LFO Sync",  0.0f, kSyncNames });
    info.params.push_back ({ "lfoPolar",  "LFO Polar", 0.0f, kPolarityNames });
    info.params.push_back ({ "lfoRate",   "LFO Rate",  0.45f });
    info.params.push_back ({ "lfoDepth",  "LFO Depth", 0.0f });   // 0 = off
    return info;
}

bool has (const FxInfo& info) { return info.lfoBase >= 0 && ! info.lfoTargets.empty(); }

int targetParam (const FxInfo& info, const std::vector<float>& p)
{
    if (! has (info) || val (p, info.lfoBase + pDepth, 0.0f) <= 0.0001f) return -1;
    return info.lfoTargets[(size_t) seg (p, info.lfoBase + pTarget, (int) info.lfoTargets.size())];
}

double rateHz (float r) { return 0.05 * std::pow (400.0, (double) juce::jlimit (0.0f, 1.0f, r)); }

static double cycleSecondsAt (const std::vector<float>& p, int base, double tempoBpm)
{
    const int s = seg (p, base + pSync, (int) kSyncNames.size());
    if (s == 0) return 1.0 / rateHz (val (p, base + pRate, 0.45f));
    return kSyncBeats[s] * 60.0 / juce::jmax (1.0, tempoBpm);
}

double cycleSeconds (const std::vector<float>& lfoParams, double tempoBpm)
{
    return cycleSecondsAt (lfoParams, 0, tempoBpm);
}

juce::String rateText (const FxInfo& info, const std::vector<float>& p, double tempoBpm)
{
    if (! has (info)) return {};
    const int s = seg (p, info.lfoBase + pSync, (int) kSyncNames.size());
    const double hz = 1.0 / cycleSecondsAt (p, info.lfoBase, tempoBpm);
    const juce::String hzText = hz >= 10.0 ? juce::String (hz, 1) + " Hz" : juce::String (hz, 2) + " Hz";
    return s == 0 ? hzText : juce::String (kSyncNames[(size_t) s]) + "  " + hzText;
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

void Block::prepare (const FxInfo& info, double sampleRate, double tempoBpm, int seed)
{
    base = has (info) ? info.lfoBase : -1;
    targets = info.lfoTargets;
    sr = sampleRate; tempo = tempoBpm; phase = 0.0;
    rng.setSeed ((juce::int64) (0x5A17 + seed * 7919));
    rndPrev = rng.nextFloat() * 2.0f - 1.0f;
    rndNext = rng.nextFloat() * 2.0f - 1.0f;
}

float Block::shapeValue (Shape s)
{
    if (s == Shape::SampleHold) return rndPrev;
    if (s == Shape::Drift)      return rndPrev + (rndNext - rndPrev) * (float) (0.5 - 0.5 * std::cos (juce::MathConstants<double>::pi * phase));
    return preview (s, phase);
}

int Block::target (const std::vector<float>& ep) const
{
    return targets[(size_t) seg (ep, base + pTarget, (int) targets.size())];
}

float Block::offset (const std::vector<float>& ep)
{
    if (base < 0 || base + kNumParams > (int) ep.size()) return 0.0f;
    const float depth = juce::jlimit (0.0f, 1.0f, ep[(size_t) (base + pDepth)]);
    if (depth <= 0.0001f) return 0.0f;
    const auto shape = (Shape) seg (ep, base + pShape, (int) kShapeNames.size());
    const auto pol   = (Polarity) seg (ep, base + pPolarity, (int) kPolarityNames.size());
    float v = shapeValue (shape);                              // -1..1
    if (pol == Polarity::Up)   v = 0.5f * (v + 1.0f);          //  0..1
    if (pol == Polarity::Down) v = -0.5f * (v + 1.0f);         // -1..0
    return depth * v;
}

void Block::advance (const std::vector<float>& ep, int numSamples)
{
    if (base < 0 || base + kNumParams > (int) ep.size()) return;
    // Advances even at depth 0, so turning the depth up mid-render joins a running LFO.
    phase += (double) numSamples / (cycleSecondsAt (ep, base, tempo) * sr);
    while (phase >= 1.0)
    {
        phase -= 1.0;
        rndPrev = rndNext;
        rndNext = rng.nextFloat() * 2.0f - 1.0f;
    }
}

void Block::apply (std::vector<float>& ep, int numSamples)
{
    if (base < 0 || base + kNumParams > (int) ep.size()) return;
    const float off = offset (ep);
    if (off != 0.0f)
    {
        const int t = target (ep);
        if (juce::isPositiveAndBelow (t, base)) ep[(size_t) t] += off;
    }
    advance (ep, numSamples);
}

float offsetAt (const FxInfo& info, const std::vector<float>& params, double sampleRate,
                double tempoBpm, int seed, int samplePos, int* targetOut)
{
    if (targetOut != nullptr) *targetOut = -1;
    if (! has (info) || (int) params.size() < info.lfoBase + kNumParams) return 0.0f;
    Block b;
    b.prepare (info, sampleRate, tempoBpm, seed);
    constexpr int kRenderBlock = 64;                           // FxRack::process block size
    for (int start = 0; start + kRenderBlock <= samplePos; start += kRenderBlock)
        b.advance (params, kRenderBlock);
    if (targetOut != nullptr) *targetOut = b.target (params);
    return b.offset (params);
}
}
