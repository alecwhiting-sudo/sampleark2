// fx_lfo_test.cpp — headless checks for the assignable LFO block (FxLfo.h) on the Delay.
//
// Drives FxRack::process directly: depth 0 leaves the sound untouched, every target / shape /
// sync / polarity combination renders finite audio that differs from the dry LFO-off render,
// and renders are deterministic (preview == WRITE). Exit code 0 = all pass.
#include "FxRack.h"
#include "FxLfo.h"
#include <cstdio>
#include <cmath>
#include <set>

using namespace sa;

static int failures = 0;
static void check (bool ok, const char* what) { std::printf ("%s  %s\n", ok ? "PASS" : "FAIL", what); if (! ok) ++failures; }

static juce::AudioBuffer<float> source()
{
    juce::AudioBuffer<float> b (2, 44100);
    juce::Random r (3);
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < b.getNumSamples(); ++i)
            b.setSample (c, i, i < 22050 ? (r.nextFloat() * 2.0f - 1.0f) * 0.5f : 0.0f);
    return b;
}

static FxRack delayOnly()
{
    FxRack rack;
    for (int i = 0; i < kNumSlots; ++i) rack.slots()[(size_t) i].on = (rack.slots()[(size_t) i].type == FxType::Delay);
    return rack;
}

static int delaySlot (const FxRack& r)
{
    for (int i = 0; i < kNumSlots; ++i) if (r.slots()[(size_t) i].type == FxType::Delay) return i;
    return -1;
}

static juce::AudioBuffer<float> render (const FxRack& rack)
{
    auto b = source();
    rack.process (b, 44100.0, 120.0);
    return b;
}

static double diff (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
{
    double d = 0.0;
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < a.getNumSamples(); ++i) d = std::max (d, (double) std::abs (a.getSample (c, i) - b.getSample (c, i)));
    return d;
}

static bool finite (const juce::AudioBuffer<float>& a)
{
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < a.getNumSamples(); ++i) if (! std::isfinite (a.getSample (c, i)) || std::abs (a.getSample (c, i)) > 4.0f) return false;
    return true;
}

int main()
{
    const auto& info = fxInfo (FxType::Delay);
    check (lfo::has (info) && info.lfoBase == 7 && (int) info.params.size() == 7 + lfo::kNumParams, "Delay carries an LFO block after its 7 params");
    check (fxInfo (FxType::Reverb).lfoBase < 0, "effects without one report no LFO");

    auto rack = delayOnly();
    const int s = delaySlot (rack);
    const int b = info.lfoBase;
    const auto off = render (rack);

    // a non-zero rate/shape with depth 0 must change nothing
    rack.setParam (s, b + lfo::pRate, 0.9f); rack.setParam (s, b + lfo::pShape, 4.0f);
    check (diff (render (rack), off) == 0.0, "depth 0 is bit-identical to no LFO");

    bool allFinite = true, allDiffer = true, allDeterministic = true;
    for (int t = 0; t < (int) info.lfoTargets.size(); ++t)
        for (int sh = 0; sh < 7; ++sh)
            for (int sy : { 0, 3, 7 })
                for (int pol = 0; pol < 3; ++pol)
                {
                    auto r = delayOnly();
                    r.setParam (s, b + lfo::pTarget, (float) t);   r.setParam (s, b + lfo::pShape, (float) sh);
                    r.setParam (s, b + lfo::pSync, (float) sy);    r.setParam (s, b + lfo::pPolarity, (float) pol);
                    r.setParam (s, b + lfo::pRate, 0.6f);          r.setParam (s, b + lfo::pDepth, 0.5f);
                    const auto a1 = render (r), a2 = render (r);
                    allFinite &= finite (a1);
                    allDiffer &= diff (a1, off) > 1.0e-4;
                    allDeterministic &= diff (a1, a2) == 0.0;
                    if (! finite (a1) || diff (a1, off) <= 1.0e-4)
                        std::printf ("   target %d shape %d sync %d polar %d: finite %d diff %g\n", t, sh, sy, pol, (int) finite (a1), diff (a1, off));
                }
    check (allFinite,        "every target/shape/sync/polarity renders finite, bounded audio");
    check (allDiffer,        "every combination audibly moves the sound");
    check (allDeterministic, "renders are deterministic (preview == WRITE)");

    // Time modulation also works on a synced delay (time comes from tempo, LFO swings it in octaves)
    auto r = delayOnly();
    r.setParam (s, 5, 2.0f);   // Sync 1/8
    const auto syncedOff = render (r);
    r.setParam (s, b + lfo::pTarget, 0.0f); r.setParam (s, b + lfo::pDepth, 0.2f);
    check (diff (render (r), syncedOff) > 1.0e-4, "Time LFO moves a tempo-synced delay");

    // Synced Time modulation STEPS between divisions: fire clicks through a
    // 100%-wet, no-feedback synced delay with a sine LFO on Time, and every echo must land exactly
    // one division (1/16, 1/8, 1/8., 1/4 at 120 BPM) after its impulse — never in between.
    for (const float depth : { 0.5f, 0.1f })
    {
        auto st = delayOnly();
        st.setParam (s, 1, 0.0f);  st.setParam (s, 2, 1.0f);  st.setParam (s, 3, 0.0f);  st.setParam (s, 4, 1.0f);
        st.setParam (s, 5, 2.0f);                                    // Sync 1/8
        st.setParam (s, b + lfo::pTarget, 0.0f);  st.setParam (s, b + lfo::pShape, depth > 0.3f ? 1.0f : 0.0f);   // Tri sweep / Sine
        st.setParam (s, b + lfo::pSync, 0.0f);    st.setParam (s, b + lfo::pRate, 0.2f);   // ~6 s cycle
        st.setParam (s, b + lfo::pDepth, depth);
        const double sr = 44100.0;
        // a click every 0.55 s (longer than the longest division, so each echo has one source)
        const int gap = (int) (0.55 * sr);
        juce::AudioBuffer<float> x (2, 60 * gap);
        x.clear();
        for (int k = 0; k < 60; ++k) for (int c = 0; c < 2; ++c) x.setSample (c, k * gap, 0.5f);
        st.process (x, sr, 120.0);
        std::set<int> divs;
        for (int r = 0; r < kDelaySyncSteps; ++r) divs.insert ((int) (delaySyncBeats (delaySyncIndexForRank (r)) * 0.5 * sr));
        bool onGrid = true; std::set<int> seen;
        for (int i = 0; i < x.getNumSamples(); ++i)
            if (std::abs (x.getSample (0, i)) > 1.0e-5f)
            {
                const int off = i % gap;
                bool hit = false;
                for (int d : divs) if (std::abs (off - d) <= 1) { hit = true; seen.insert (d); }
                if (! hit) { onGrid = false; std::printf ("   echo off the grid at %d samples\n", off); break; }
            }
        { std::printf ("   depth %.1f divisions seen:", depth); for (int d : seen) std::printf (" %d", d); std::printf ("\n"); }
        check (onGrid, depth > 0.3f ? "synced Time LFO (50% tri) only lands on whole divisions"
                                    : "synced Time LFO (10% depth) only lands on whole divisions");
        check (seen.size() >= (depth > 0.3f ? 4u : 2u),
               depth > 0.3f ? "  50% tri sweep reaches every division" : "  10% depth still flicks to a neighbour");
    }
    {
        // The live display replays the same LFO: offsetAt must equal what the render applied.
        auto r = delayOnly();
        r.setParam (s, b + lfo::pShape, 5.0f);  r.setParam (s, b + lfo::pDepth, 0.7f);  r.setParam (s, b + lfo::pRate, 0.8f);
        const auto& p = r.slots()[(size_t) s].params;
        lfo::Block blk; blk.prepare (info, 44100.0, 120.0, s);
        bool same = true;
        for (int start = 0; start < 44100 * 3; start += 64)
        {
            std::vector<float> ep = p;
            blk.apply (ep, 64);
            const float rendered = ep[0] - p[0];
            if (start % 4096 == 0 && std::abs (lfo::offsetAt (info, p, 44100.0, 120.0, s, start) - rendered) > 1.0e-6f) same = false;
        }
        check (same, "live LFO display matches the rendered LFO (S&H, random)");
    }

    std::printf ("\n%s\n", failures == 0 ? "ALL PASS" : "FAILURES");
    return failures == 0 ? 0 : 1;
}
