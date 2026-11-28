// fx_lfo_test.cpp — headless checks for the LFO layer (FxLfo.h) driving the Delay, plus other
// rack effects (Delay CHANGE, Distortion LEVEL, Ducker, Compression Input).
//
// Drives FxRack::process directly: depth 0 leaves the sound untouched, every target / shape /
// sync / polarity combination renders finite audio that differs from the dry LFO-off render,
// and renders are deterministic (preview == WRITE). Exit code 0 = all pass.
#include "FxRack.h"
#include "FxLfo.h"
#include "FxThrows.h"
#include <cstdio>
#include <cmath>
#include <set>
#include <algorithm>
#include <string>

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

static int slotOf (const FxRack& r, FxType t)
{
    for (int i = 0; i < kNumSlots; ++i) if (r.slots()[(size_t) i].type == t) return i;
    return -1;
}

// Delay + the LFO layer on, the LFO pointed at Delay Time with depth 0 (so it does nothing yet).
static FxRack delayOnly()
{
    FxRack rack;
    for (int i = 0; i < kNumSlots; ++i)
    {
        const auto t = rack.slots()[(size_t) i].type;
        rack.slots()[(size_t) i].on = (t == FxType::Delay || t == FxType::Lfo);
    }
    const int ls = slotOf (rack, FxType::Lfo);
    rack.setParam (ls, lfo::pFx, 0.0f);      // Delay
    rack.setParam (ls, lfo::pParam, 0.0f);   // Time
    rack.setParam (ls, lfo::pDepth, 0.0f);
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
    const auto lfoInfo = fxInfo (FxType::Lfo);
    check ((int) lfoInfo.params.size() == lfo::kNumParams && ! FxRack().slots()[(size_t) slotOf (FxRack(), FxType::Lfo)].on,
           "the LFO is its own rack slot, off by default");
    check ((int) fxInfo (FxType::Delay).params.size() == 10 && std::string (fxInfo (FxType::Delay).params[9].label) == "Send",
           "Delay carries no LFO params (9 + its Send)");
    {
        bool ok = true;
        std::set<int> offered;
        for (const auto& t : lfo::targets()) offered.insert ((int) t.type);
        for (auto t : { FxType::Distortion, FxType::Compression, FxType::Limiter, FxType::Ducker }) ok &= offered.count ((int) t) == 0;
        for (auto t : { FxType::Delay, FxType::Filter, FxType::Reverb, FxType::Bitcrush, FxType::Autopan }) ok &= offered.count ((int) t) == 1;
        for (const auto& t : lfo::targets()) if (t.type == FxType::Reverb) ok &= t.params == std::vector<int> { 3, 2 };
        for (const auto& t : lfo::targets()) if (t.type == FxType::Delay)  ok &= std::find (t.params.begin(), t.params.end(), 9) != t.params.end();
        check (ok, "targets: Delay, Filter, Reverb (Send + Mix), Bitcrush, Autopan, Mod FX - not Distortion / Comp / Limiter / Ducker");
    }

    auto rack = delayOnly();
    const int s = delaySlot (rack);
    const int ls = slotOf (rack, FxType::Lfo);
    const auto off = render (rack);
    const auto& info = fxInfo (FxType::Delay);
    (void) info;

    // a non-zero rate/shape with depth 0 must change nothing
    rack.setParam (ls, lfo::pRate, 0.9f); rack.setParam (ls, lfo::pShape, 4.0f);
    check (diff (render (rack), off) == 0.0, "depth 0 is bit-identical to no LFO");
    {
        auto r = delayOnly(); r.setParam (ls, lfo::pDepth, 0.5f);
        r.slots()[(size_t) ls].on = false;
        check (diff (render (r), off) == 0.0, "LFO slot switched off = no LFO");
        auto moved = delayOnly(); moved.setParam (ls, lfo::pDepth, 0.5f);
        auto first = moved; first.move (ls, 0);                                     // slide it to the top of the chain
        check (diff (render (moved), render (first)) == 0.0, "the LFO's position in the chain doesn't change the sound");
    }

    bool allFinite = true, allDiffer = true, allDeterministic = true;
    for (int t = 0; t < 5; ++t)
        for (int sh = 0; sh < 7; ++sh)
            for (int sy : { 0, 3, 7 })
                for (int pol = 0; pol < 3; ++pol)
                {
                    // (t == 4 is Send: run it from 30% so every shape moves it off the 100% reference)
                    auto r = delayOnly();
                    if (t == 4) r.setParam (s, 9, 0.3f);
                    r.setParam (ls, lfo::pParam, (float) t);   r.setParam (ls, lfo::pShape, (float) sh);
                    r.setParam (ls, lfo::pSync, (float) sy);    r.setParam (ls, lfo::pPolarity, (float) pol);
                    r.setParam (ls, lfo::pRate, 0.6f);          r.setParam (ls, lfo::pDepth, 0.5f);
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
    r.setParam (ls, lfo::pParam, 0.0f); r.setParam (ls, lfo::pDepth, 0.2f);
    check (diff (render (r), syncedOff) > 1.0e-4, "Time LFO moves a tempo-synced delay");

    // Synced Time modulation STEPS between divisions: fire clicks through a
    // 100%-wet, no-feedback synced delay with a sine LFO on Time, and every echo must land exactly
    // one division (1/16, 1/8, 1/8., 1/4 at 120 BPM) after its impulse — never in between.
    for (const float depth : { 0.5f, 0.1f })
    {
        auto st = delayOnly();
        st.setParam (s, 1, 0.0f);  st.setParam (s, 2, 1.0f);  st.setParam (s, 3, 0.0f);  st.setParam (s, 4, 1.0f);
        st.setParam (s, 5, 2.0f);                                    // Sync 1/8
        st.setParam (ls, lfo::pParam, 0.0f);  st.setParam (ls, lfo::pShape, depth > 0.3f ? 1.0f : 0.0f);   // Tri sweep / Sine
        st.setParam (ls, lfo::pSync, 0.0f);    st.setParam (ls, lfo::pRate, 0.2f);   // ~6 s cycle
        st.setParam (ls, lfo::pDepth, depth);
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
        r.setParam (ls, lfo::pShape, 5.0f);  r.setParam (ls, lfo::pDepth, 0.7f);  r.setParam (ls, lfo::pRate, 0.8f);
        const auto& p = r.slots()[(size_t) ls].params;
        lfo::Block blk; blk.prepare (44100.0, 120.0);
        bool same = true;
        for (int start = 0; start < 44100 * 3; start += 64)
        {
            const float rendered = blk.offset (p);
            blk.advance (p, 64);
            if (start % 4096 == 0 && std::abs (lfo::offsetAt (p, 44100.0, 120.0, start) - rendered) > 1.0e-6f) same = false;
        }
        check (same, "live LFO display matches the rendered LFO (S&H, random)");
    }

    // ---------- CHANGE: what happens to audio already in the loop when Time steps ----------
    // Synced 1/8 at 120 BPM (250 ms) for the first 2 s, then the LFO (square, Up) drops it to
    // 1/16 (125 ms). Change = param 7 (Auto, Cut, Tape, Pitch, Spill).
    {
        const double sr = 44100.0;
        auto setup = [&] (int changeMode)
        {
            auto r = delayOnly();
            r.setParam (s, 1, 0.75f); r.setParam (s, 2, 1.0f); r.setParam (s, 3, 0.0f); r.setParam (s, 4, 1.0f);
            r.setParam (s, 5, 4.0f);                                   // Sync 1/16 (the set time)
            r.setParam (s, 7, (float) changeMode);
            r.setParam (s, 8, 0.0f);                                   // Slew 0: instant
            r.setParam (ls, lfo::pParam, 0.0f); r.setParam (ls, lfo::pShape, 4.0f);   // Sqr
            r.setParam (ls, lfo::pPolarity, 1.0f);                  // Up: first half +1 step (1/8), then 0 (1/16)
            r.setParam (ls, lfo::pSync, 3.0f);                      // 1 bar = 2 s at 120 -> half = 1 s ... use 2bar
            r.setParam (ls, lfo::pSync, 2.0f);                      // 2 bars = 4 s: 1/8 for 2 s, then 1/16
            r.setParam (ls, lfo::pDepth, 0.17f);
            return r;
        };
        auto goertzel = [&] (const juce::AudioBuffer<float>& x, double hz, double t0, double t1)
        {
            const int a = (int) (t0 * sr), z = (int) (t1 * sr);
            const double w = 2.0 * juce::MathConstants<double>::pi * hz / sr, c = 2.0 * std::cos (w);
            double s1 = 0, s2 = 0;
            for (int i = a; i < z; ++i) { const double s0 = x.getSample (0, i) + c * s1 - s2; s2 = s1; s1 = s0; }
            return std::sqrt (s1 * s1 + s2 * s2 - c * s1 * s2) / (z - a);
        };
        auto burst = [&] (double at)
        {
            juce::AudioBuffer<float> x (2, (int) (3.2 * sr)); x.clear();
            for (int i = 0; i < (int) (0.1 * sr); ++i)
                for (int c = 0; c < 2; ++c)
                    x.setSample (c, (int) (at * sr) + i, 0.4f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 440.0 * i / sr));
            return x;
        };

        // A 440 Hz burst at the start, recirculating at 250 ms; after the step to 125 ms:
        auto pitchRun = burst (0.0);  setup (3).process (pitchRun, sr, 120.0);
        const double p880 = goertzel (pitchRun, 880.0, 2.1, 3.1), p440 = goertzel (pitchRun, 440.0, 2.1, 3.1);
        std::printf ("   Pitch: after the step 880 Hz %.5f vs 440 Hz %.5f\n", p880, p440);
        check (p880 > 4.0 * p440, "Pitch: halving the time repitches the loop an octave up");

        auto cutRun = burst (0.0);    setup (1).process (cutRun, sr, 120.0);
        const double c880 = goertzel (cutRun, 880.0, 2.1, 3.1), c440 = goertzel (cutRun, 440.0, 2.1, 3.1);
        check (c440 > 4.0 * c880, "Cut: the loop keeps its pitch after the step");

        // New input after the step comes out at normal pitch in Pitch mode
        auto fresh = burst (2.3);     setup (3).process (fresh, sr, 120.0);
        const double f440 = goertzel (fresh, 440.0, 2.42, 3.1), f880 = goertzel (fresh, 880.0, 2.42, 3.1);
        check (f440 > 4.0 * f880, "Pitch: input recorded after the step keeps its pitch");

        // Spill: with a click at 0, echoes after the step stay on the old 250 ms grid (the new
        // voice gets no input); Cut moves them to the 125 ms grid.
        auto clicks = [&] (int changeMode)
        {
            juce::AudioBuffer<float> x (2, (int) (3.2 * sr)); x.clear();
            x.setSample (0, 0, 0.6f); x.setSample (1, 0, 0.6f);
            auto r = setup (changeMode); r.setParam (s, 1, 0.8f);
            r.process (x, sr, 120.0);
            bool offOld = false, any = false;
            const int grid = (int) (0.25 * sr);
            for (int i = (int) (2.05 * sr); i < x.getNumSamples(); ++i)
                if (std::abs (x.getSample (0, i)) > 1.0e-4f)
                {
                    any = true;
                    const int m = i % grid;
                    if (m > 3 && m < grid - 3) offOld = true;
                }
            return std::pair<bool, bool> (any, offOld);
        };
        const auto spill = clicks (4), cut = clicks (1);
        check (spill.first && ! spill.second, "Spill: old echoes ring out on the old timing");
        check (cut.first && cut.second,       "Cut: echoes move to the new timing");

        bool det = true;
        for (int m = 0; m <= 4; ++m)
        {
            auto a = burst (0.0), c = burst (0.0);
            setup (m).process (a, sr, 120.0); setup (m).process (c, sr, 120.0);
            det &= diff (a, c) == 0.0 && finite (a);
        }
        check (det, "every CHANGE mode is deterministic and bounded");
    }

    std::printf ("\n%s\n", failures == 0 ? "ALL PASS" : "FAILURES");

    // ---- Distortion LEVEL Match: output loudness stays at the input's, at any drive
    {
        FxRack dr;
        int ds = -1;
        for (int i = 0; i < kNumSlots; ++i)
        {
            auto& sl = dr.slots()[(size_t) i];
            sl.on = (sl.type == FxType::Distortion);
            if (sl.on) ds = i;
        }
        auto rmsDb = [] (const juce::AudioBuffer<float>& a, int from, int to)
        {
            double e = 0.0;
            for (int c = 0; c < 2; ++c) for (int i = from; i < to; ++i) e += (double) a.getSample (c, i) * a.getSample (c, i);
            return 10.0 * std::log10 (e / (2.0 * (to - from)) + 1e-20);
        };
        juce::AudioBuffer<float> in (2, 88200);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < in.getNumSamples(); ++i)
                in.setSample (c, i, 0.1f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 110.0 * i / 44100.0));
        const double inDb = rmsDb (in, 22050, 88200);
        bool matched = true, offLouder = true;
        for (float drive : { 0.2f, 0.55f, 1.0f })
        {
            dr.setParam (ds, 0, drive);
            dr.setParam (ds, 3, 0.0f);
            auto raw = in; dr.process (raw, 44100.0, 120.0);
            dr.setParam (ds, 3, 1.0f);
            auto m = in; dr.process (m, 44100.0, 120.0);
            const double rawDb = rmsDb (raw, 22050, 88200), mDb = rmsDb (m, 22050, 88200);
            std::printf ("      drive %.2f: in %.1f dB  off %.1f dB  match %.1f dB\n", drive, inDb, rawDb, mDb);
            matched   &= std::abs (mDb - inDb) < 0.5 && finite (m);
            offLouder &= rawDb > inDb + 3.0;
        }
        check (offLouder, "Distortion LEVEL Off: drive raises the level (as before)");
        check (matched,   "Distortion LEVEL Match: output within 0.5 dB of the input at every drive");
    }

    // ---- Ducker: dips on the chosen grid from the sample start, slews back up over Release
    {
        FxRack dk;
        int us = -1;
        for (int i = 0; i < kNumSlots; ++i)
        {
            auto& sl = dk.slots()[(size_t) i];
            sl.on = (sl.type == FxType::Ducker);
            if (sl.on) us = i;
        }
        check (us >= 0 && ! FxRack().slots()[(size_t) us].on, "Ducker sits in the chain, off by default");
        const double sr = 44100.0, bpm = 120.0, beat = 0.5 * sr;           // 22050 samples a beat
        auto gainAt = [&] (int every, float rel, std::vector<int> at, float hold = 0.0f)
        {
            dk.setParam (us, 0, 0.5f);                                      // -18 dB
            dk.setParam (us, 1, hold);
            dk.setParam (us, 2, rel);
            dk.setParam (us, 3, (float) every);
            juce::AudioBuffer<float> b (2, (int) (9 * beat));
            for (int c = 0; c < 2; ++c) for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (c, i, 0.5f);
            dk.process (b, sr, bpm);
            std::vector<double> db;
            for (int i : at) db.push_back (juce::Decibels::gainToDecibels (b.getSample (0, i) / 0.5f));
            return db;
        };
        const int B = (int) beat;
        auto e = gainAt (0, 0.3f, { 0, B, B + B / 2, 2 * B - 1 });         // every beat, ~80 ms release
        check (std::abs (e[0] + 18.0) < 0.2 && std::abs (e[1] + 18.0) < 0.2, "Beat: -18 dB dip on the start and on beat 2");
        check (std::abs (e[2]) < 0.1, "Beat: back up to 0 dB well before the next hit");
        auto t = gainAt (1, 0.3f, { B, 2 * B });                           // every 2 beats
        check (std::abs (t[0]) < 0.1 && std::abs (t[1] + 18.0) < 0.2, "2 beats: beat 2 untouched, beat 3 ducked");
        auto br = gainAt (2, 0.3f, { 2 * B, 4 * B });                      // bar
        check (std::abs (br[0]) < 0.1 && std::abs (br[1] + 18.0) < 0.2, "Bar: ducks on the bar line only");
        auto tb = gainAt (3, 0.3f, { 4 * B, 8 * B });                      // 2 bars
        check (std::abs (tb[0]) < 0.1 && std::abs (tb[1] + 18.0) < 0.2, "2 bars: ducks every other bar line");
        auto fast = gainAt (0, 0.3f, { B / 8 }), slow = gainAt (0, 0.9f, { B / 8 });
        check (slow[0] < fast[0] - 3.0, "longer Release recovers more slowly");
        // Hold 0.3 = 90 ms: mostly down through the hold (curving gently off the floor), then up
        auto h = gainAt (0, 0.3f, { (int) (0.03 * sr), (int) (0.085 * sr), (int) (0.2 * sr) }, 0.3f);
        auto h0 = gainAt (0, 0.3f, { (int) (0.085 * sr) }, 0.0f);
        std::printf ("      hold 90 ms: 30 ms %.1f dB, 85 ms %.1f dB, 200 ms %.1f dB; no hold at 85 ms %.1f dB\n", h[0], h[1], h[2], h0[0]);
        check (h[0] < -17.5 && h[1] < -11.0 && h0[0] > -3.0, "Hold keeps it down (85 ms in: < -11 dB held vs ~0 dB without)");
        check (h[1] > h[0] + 0.5, "the hold curves off the floor, not flat");
        check (h[2] > -0.5, "after Hold, Release brings it back up");
        bool smooth = true;                                                // no step > 0.02 per sample
        {
            dk.setParam (us, 0, 0.9f); dk.setParam (us, 1, 0.2f); dk.setParam (us, 2, 0.0f); dk.setParam (us, 3, 0.0f);
            juce::AudioBuffer<float> b (1, 3 * B);
            for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (0, i, 0.5f);
            dk.process (b, sr, bpm);
            for (int i = 1; i < b.getNumSamples(); ++i)
                smooth &= std::abs (b.getSample (0, i) - b.getSample (0, i - 1)) < 0.02f;
        }
        check (smooth, "deep dip + shortest release still ramps (no clicks)");
    }

    // ---- Compression Input: -10 .. +10 dB before the detector; centre is the old sound
    {
        FxRack cr;
        int cs = -1;
        for (int i = 0; i < kNumSlots; ++i)
        {
            auto& sl = cr.slots()[(size_t) i];
            sl.on = (sl.type == FxType::Compression);
            if (sl.on) cs = i;
        }
        check ((int) fxInfo (FxType::Compression).params.size() == 6 && cr.slots()[(size_t) cs].params[5] == 0.5f, "Compression Input defaults to 0 dB");
        auto level = [&] (float in, float thr)
        {
            cr.setParam (cs, 0, thr); cr.setParam (cs, 4, 0.0f); cr.setParam (cs, 5, in);
            juce::AudioBuffer<float> b (2, 22050);
            for (int c = 0; c < 2; ++c) for (int i = 0; i < b.getNumSamples(); ++i)
                b.setSample (c, i, 0.1f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * i / 44100.0));
            cr.process (b, 44100.0, 120.0);
            return juce::Decibels::gainToDecibels (b.getMagnitude (11025, 11025));
        };
        const double flat = level (0.5f, 1.0f), lo = level (0.0f, 1.0f), hi = level (1.0f, 1.0f);   // thr 0 dB: no compression
        std::printf ("      input -10/0/+10 dB, no compression: %.1f / %.1f / %.1f dB\n", lo, flat, hi);
        check (std::abs (lo - (flat - 10.0)) < 0.3 && std::abs (hi - (flat + 10.0)) < 0.3, "Input scales the level by -10 / +10 dB");
        const double c0 = level (0.5f, 0.6f), c1 = level (1.0f, 0.6f);                              // thr -19 dB
        check (c1 - c0 < 6.0 && c1 > c0, "driving the Input into the threshold compresses more (+10 dB in -> less than +6 dB out)");
    }

    // ---- the LFO reaches every offered param of every offered effect, and only that effect
    {
        bool allMove = true, othersUntouched = true;
        for (int f = 0; f < (int) lfo::targets().size(); ++f)
        {
            const auto& tf = lfo::targets()[(size_t) f];
            for (int pi = 0; pi < (int) tf.params.size(); ++pi)
            {
                FxRack r;
                const int ts = slotOf (r, tf.type), lsl = slotOf (r, FxType::Lfo);
                for (int i = 0; i < kNumSlots; ++i) r.slots()[(size_t) i].on = (i == ts || i == lsl);
                if (tf.type == FxType::Reverb) r.setParam (ts, 2, 0.5f);           // some send to move
                if (tf.type == FxType::Autopan) r.setParam (ts, 1, 0.6f);
                r.setParam (lsl, lfo::pFx, (float) f); r.setParam (lsl, lfo::pParam, (float) pi);
                r.setParam (lsl, lfo::pShape, 1.0f);  r.setParam (lsl, lfo::pSync, 0.0f);
                r.setParam (lsl, lfo::pRate, 0.7f);   r.setParam (lsl, lfo::pDepth, 0.6f);
                auto dry = r; dry.setParam (lsl, lfo::pDepth, 0.0f);
                const double d = diff (render (r), render (dry));
                if (d <= 1.0e-4) { allMove = false; std::printf ("   %s param %d: no change\n", fxInfo (tf.type).name, tf.params[(size_t) pi]); }
                // pointed at an effect that is off: nothing happens
                r.slots()[(size_t) ts].on = false; dry.slots()[(size_t) ts].on = false;
                othersUntouched &= diff (render (r), render (dry)) == 0.0;
            }
        }
        check (allMove, "the LFO moves every offered param (Delay, Filter, Reverb Send + Mix, Bitcrush, Autopan, Mod FX)");
        check (othersUntouched, "pointed at an effect that's off, the LFO changes nothing");
    }

    // ---- Throws: step-gated send into Delay / Reverb / Mod FX
    {
        const double sr = 44100.0, bpm = 120.0;
        const int step = (int) (0.125 * sr);                                 // a 1/16 at 120 = 125 ms
        // clicks on every 1/16 for one bar, then silence for the tails
        juce::AudioBuffer<float> clicks (2, 32 * step);
        clicks.clear();
        for (int k = 0; k < 16; ++k) for (int c = 0; c < 2; ++c) clicks.setSample (c, k * step, 0.5f);

        for (auto tgt : { FxType::Delay, FxType::Reverb, FxType::Mod })
        {
            FxRack r;
            const int ts = slotOf (r, tgt), th = slotOf (r, FxType::Throws);
            for (int i = 0; i < kNumSlots; ++i) r.slots()[(size_t) i].on = (i == ts || i == th);
            r.setParam (th, throws::pTo, tgt == FxType::Delay ? 0.0f : tgt == FxType::Reverb ? 1.0f : 2.0f);
            for (int st = 0; st < throws::kSteps; ++st) r.setParam (th, throws::pStep0 + st, st == 4 ? 1.0f : 0.0f);   // only step 5
            r.setParam (th, throws::pSend, 1.0f); r.setParam (th, throws::pLow, 0.0f);
            // Mix 50%: Throws plays the Send, Mix still sets dry / wet
            if (tgt == FxType::Delay)  { r.setParam (ts, 0, 0.3f); r.setParam (ts, 1, 0.5f); r.setParam (ts, 4, 0.5f); }   // ~300 ms
            if (tgt == FxType::Reverb) r.setParam (ts, 2, 0.5f);
            if (tgt == FxType::Mod)    { r.setParam (ts, 5, 2.0f); r.setParam (ts, 2, 0.5f); r.setParam (ts, 3, 0.4f); r.setParam (ts, 4, 0.5f); }   // Delay mode
            auto x = clicks; r.process (x, sr, bpm);
            auto noThrow = r; for (int st = 0; st < throws::kSteps; ++st) noThrow.setParam (th, throws::pStep0 + st, 0.0f);
            auto y = clicks; noThrow.process (y, sr, bpm);
            auto wetOnly = [&] (const juce::AudioBuffer<float>& b, int from, int to)
            {
                double e = 0.0;   // energy excluding the click samples themselves
                for (int i = from; i < to; ++i) if (i % step > 2) e += (double) b.getSample (0, i) * b.getSample (0, i);
                return e;
            };
            const char* nm = fxInfo (tgt).name;
            std::printf ("      %s: wet before step 5 %.2e, after throw %.2e, tail past bar %.2e; no-throw total %.2e\n", nm,
                         wetOnly (x, 0, 4 * step), wetOnly (x, 4 * step, 16 * step), wetOnly (x, 16 * step, 32 * step), wetOnly (y, 0, 32 * step));
            const bool gated = wetOnly (x, 0, 4 * step) < 1.0e-6 && wetOnly (x, 4 * step, 16 * step) > 1.0e-4;
            const bool silentOff = wetOnly (y, 0, 32 * step) < 1.0e-6;
            bool dryKept = true;                                              // dry at (1 - Mix), as always
            for (int k = 0; k < 16; ++k) dryKept &= std::abs (y.getSample (0, k * step) - 0.25f) < 1.0e-3f;
            check (gated && silentOff && dryKept,
                   tgt == FxType::Delay ? "Throws -> Delay Send: only the lit step goes in, dry/wet Mix unchanged"
                 : tgt == FxType::Reverb ? "Throws -> Reverb Send: only the lit step goes in"
                                        : "Throws -> Mod FX Send: only the lit step goes in");
            if (tgt != FxType::Mod)
                check (wetOnly (x, 6 * step, 16 * step) > 1.0e-6, "  the throw rings on after its step ends (a send, not a mute)");
        }
        // no Throws unit -> Delay sounds exactly as before
        FxRack a; const int ds = slotOf (a, FxType::Delay);
        for (int i = 0; i < kNumSlots; ++i) a.slots()[(size_t) i].on = (i == ds);
        auto b = a; b.slots()[(size_t) slotOf (b, FxType::Throws)].on = false;
        auto x1 = clicks; a.process (x1, sr, bpm);
        auto x2 = clicks; b.process (x2, sr, bpm);
        check (diff (x1, x2) == 0.0, "Throws off = Delay unchanged");
        // a higher SEND throws louder echoes
        {
            FxRack r; const int ts = slotOf (r, FxType::Delay), th = slotOf (r, FxType::Throws);
            for (int i = 0; i < kNumSlots; ++i) r.slots()[(size_t) i].on = (i == ts || i == th);
            r.setParam (ts, 4, 0.5f);
            auto echo = [&] (float send)
            {
                r.setParam (th, throws::pSend, send);
                auto x = clicks; r.process (x, sr, bpm);
                double e = 0.0; for (int i = 4 * step + 10; i < 16 * step; ++i) if (i % step > 2) e += (double) x.getSample (0, i) * x.getSample (0, i);
                return e;
            };
            check (echo (1.0f) > echo (0.3f) * 4.0, "Throws SEND sets how loud the thrown echoes are");
        }
    }

    // ---- Mod FX: every mode renders, sounds different from dry, is deterministic; LFO reaches it
    {
        FxRack m; const int ms = slotOf (m, FxType::Mod);
        for (int i = 0; i < kNumSlots; ++i) m.slots()[(size_t) i].on = (i == ms);
        check (! FxRack().slots()[(size_t) ms].on, "Mod FX sits in the chain, off by default");
        bool ok = true;
        auto dry = source();
        for (int mode = 0; mode < 3; ++mode)
        {
            m.setParam (ms, 5, (float) mode);
            for (float fb : { 0.0f, 1.0f })
            {
                m.setParam (ms, 3, fb);
                const auto a1 = render (m), a2 = render (m);
                ok &= finite (a1) && diff (a1, dry) > 1.0e-3 && diff (a1, a2) == 0.0;
            }
        }
        check (ok, "Mod FX: Chorus / Flange / Delay at min and max feedback are finite, audible, deterministic");
        check (sa::modTimeMs (kModChorus, 0.4f) > 7.0 && sa::modTimeMs (kModChorus, 0.4f) < 30.0
               && sa::modTimeMs (kModFlange, 0.4f) < 6.0 && sa::modTimeMs (kModDelay, 0.4f) >= 40.0,
               "the same Time knob sits in each mode's usual range (chorus 7-30, flange 0.3-6, delay 40-300 ms)");
        bool lfoOk = false;
        for (int f = 0; f < (int) lfo::targets().size(); ++f)
            if (lfo::targets()[(size_t) f].type == FxType::Mod) lfoOk = lfo::targets()[(size_t) f].params.size() == 6;
        check (lfoOk, "the LFO can move Mod FX Rate, Depth, Time, Feedbk, Send and Mix");
    }

    // ---- a fresh start: everything off, LFO + Throws last, Distortion / Bitcrush mild
    {
        FxRack f;
        bool allOff = true;
        for (const auto& sl : f.slots()) allOff &= ! sl.on;
        check (allOff, "fresh rack: every effect starts off");
        check (f.slots()[(size_t) kNumSlots - 2].type == FxType::Lfo && f.slots()[(size_t) kNumSlots - 1].type == FxType::Throws,
               "fresh rack: LFO and Throws are last in the chain");
        const auto& d = f.slots()[(size_t) slotOf (f, FxType::Distortion)].params;
        const auto& b = f.slots()[(size_t) slotOf (f, FxType::Bitcrush)].params;
        check (d[0] <= 0.2f && d[2] <= 0.35f && b[0] >= 0.55f && b[1] >= 0.9f && b[2] <= 0.35f,
               "fresh rack: Distortion and Bitcrush start mild");
    }

    // ---- Send: separate from Mix; dropping it lets the tail ring on (unlike pulling Mix down)
    {
        const double sr = 44100.0;
        FxRack r; const int rv = slotOf (r, FxType::Reverb), ls = slotOf (r, FxType::Lfo);
        for (int i = 0; i < kNumSlots; ++i) r.slots()[(size_t) i].on = (i == rv || i == ls);
        r.setParam (rv, 0, 0.8f); r.setParam (rv, 1, 0.7f); r.setParam (rv, 2, 1.0f);      // big, 100% wet
        // LFO square on Send, synced 1 bar at 120 (2 s): send full for 1 s, then 0
        r.setParam (ls, lfo::pFx, 2.0f); r.setParam (ls, lfo::pParam, 0.0f);              // Reverb -> Send
        r.setParam (ls, lfo::pShape, 4.0f); r.setParam (ls, lfo::pSync, 3.0f); r.setParam (ls, lfo::pDepth, 1.0f);
        juce::AudioBuffer<float> x (2, (int) (2.0 * sr));
        juce::Random rnd (9);
        for (int c = 0; c < 2; ++c) for (int i = 0; i < x.getNumSamples(); ++i) x.setSample (c, i, (rnd.nextFloat() * 2.0f - 1.0f) * 0.3f);
        r.process (x, sr, 120.0);
        auto rms = [&] (double t0, double t1)
        {
            double e = 0.0; const int a = (int) (t0 * sr), b = (int) (t1 * sr);
            for (int i = a; i < b; ++i) e += (double) x.getSample (0, i) * x.getSample (0, i);
            return std::sqrt (e / (b - a));
        };
        const double during = rms (0.5, 0.95), justAfter = rms (1.02, 1.2), later = rms (1.7, 1.95);
        std::printf ("      reverb, LFO cuts Send at 1 s: rms %.4f before, %.4f just after, %.4f later\n", during, justAfter, later);
        check (justAfter > during * 0.2 && later < justAfter, "LFO on Reverb Send: the tail rings on after the send drops");

        FxRack d; const int ds = slotOf (d, FxType::Delay);
        for (int i = 0; i < kNumSlots; ++i) d.slots()[(size_t) i].on = (i == ds);
        d.setParam (ds, 4, 0.5f); d.setParam (ds, 9, 0.0f);                                // Send 0
        auto y = source(); d.process (y, sr, 120.0);
        bool dryOnly = true; const auto src = source();
        for (int i = 0; i < y.getNumSamples(); i += 37) dryOnly &= std::abs (y.getSample (0, i) - 0.5f * src.getSample (0, i)) < 1.0e-4f;
        check (dryOnly, "Delay Send 0: nothing goes in, Mix still sets the dry level");
        check (fxInfo (FxType::Delay).params[9].def == 1.0f && fxInfo (FxType::Reverb).params[3].def == 1.0f
               && fxInfo (FxType::Mod).params[6].def == 1.0f, "Send defaults to 100% (existing sounds unchanged)");
    }

    return failures == 0 ? 0 : 1;
}
