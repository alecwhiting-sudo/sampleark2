#include "Variations.h"
#include "FxLfo.h"
#include "FxThrows.h"
#include <cmath>

namespace sa
{
const char* scopeName (Scope s)
{
    switch (s)
    {
        case Scope::Everything: return "Everything";
        case Scope::Plugins:    return "Plug-ins";
        case Scope::Filter:     return "Filter";
        case Scope::Envelopes:  return "Envelopes";
        case Scope::Dynamics:   return "Dynamics";
        case Scope::Crossfades: return "Crossfades";
        case Scope::Timing:     return "Timing";
        case Scope::Pitch:      return "Pitch";
        case Scope::Mangle:     return "Mangle";
        case Scope::Tail:       return "Tail";
        default:                return "?";
    }
}

const char* depthZoneName (float lvl)
{
    return lvl < 0.25f ? "Gentle" : lvl < 0.5f ? "Vibing" : lvl < 0.75f ? "Massive" : "Unsafe";
}

namespace
{
bool on (const ScopeMask& m, Scope s) { return m[(size_t) s]; }

// The AFFECTS facet a given (effect, param) belongs to (Arch05 category table). This is finer
// than per-effect: e.g. a distortion's tone is Filter, its mix is Plug-ins.
Scope categoryScope (FxType type, int pi)
{
    if (type == FxType::Lfo)
        return pi == lfo::pSync || pi == lfo::pRate ? Scope::Timing : Scope::Plugins;   // the LFO layer
    switch (type)
    {
        case FxType::Distortion:  return pi == 0 ? Scope::Mangle : pi == 1 ? Scope::Filter : Scope::Plugins;
        case FxType::Bitcrush:    return pi <= 1 ? Scope::Mangle : Scope::Plugins;
        case FxType::Compression: return (pi == 2 || pi == 3) ? Scope::Envelopes : Scope::Dynamics;   // atk/rel = envelope
        case FxType::Filter:      return pi == 4 ? Scope::Plugins : Scope::Filter;   // mix = Plug-ins, like the other mixes
        case FxType::Delay:       return (pi == 0 || pi == 5) ? Scope::Timing
                                       : (pi == 2 || pi == 3) ? Scope::Filter            // LP/HP tone
                                       : (pi == 6 || pi == 7) ? Scope::Plugins           // mode / change
                                       : pi == 8              ? Scope::Timing            // slew
                                                             : Scope::Tail;             // feedback/mix
        case FxType::Reverb:      return Scope::Tail;
        case FxType::Limiter:     return pi == 1 ? Scope::Envelopes : Scope::Dynamics;   // release = envelope
        case FxType::Autopan:     return pi == 0 ? Scope::Timing : Scope::Plugins;
        case FxType::Throws:      return pi >= throws::pStep0 ? Scope::Timing : Scope::Tail;   // steps / send levels
        case FxType::Mod:         return pi == 2 ? Scope::Timing : pi == 3 ? Scope::Tail : Scope::Plugins;
        case FxType::Ducker:      return pi == 0 ? Scope::Dynamics : pi <= 2 ? Scope::Envelopes : Scope::Timing;   // depth / hold+release / every
        default:                  return Scope::Plugins;
    }
}

// Is (effect, param) eligible to mutate under the chosen scopes?
bool paramInScope (FxType type, int pi, const ScopeMask& m)
{
    if (on (m, Scope::Everything) || on (m, Scope::Plugins)) return true;
    return on (m, categoryScope (type, pi));
}

struct Range { float lo, hi; };

// Per-parameter MUSICAL range (the safe sub-range Gentle..Massive stay within). At Unsafe the
// engine expands toward the absolute 0..1 limits ("danger zone"). Default = full range; only the
// parameters with a genuine danger zone are narrowed (Arch05 metadata, normalised units).
Range musicalRange (FxType type, int pi)
{
    if (type == FxType::Lfo && pi == lfo::pDepth)
        return { 0.0f, 0.35f };                                      // LFO depth: a wobble, not a warble

    switch (type)
    {
        case FxType::Filter:      if (pi == 1) return { 0.0f, 0.6f };  break;   // reso > 0.6 self-oscillates
        case FxType::Distortion:  if (pi == 0) return { 0.0f, 0.7f };  break;   // drive past 0.7 = full destroy
        case FxType::Bitcrush:    if (pi <= 1) return { 0.25f, 1.0f }; break;   // very low bits/rate = gated noise
        case FxType::Delay:       if (pi == 1) return { 0.0f, 0.6f };           // feedback past 0.6 = runaway
                                  if (pi == 9) return { 0.6f, 1.0f };  break;   // send
        case FxType::Mod:         if (pi == 3) return { 0.0f, 0.7f };           // flange feedback near max = ringing
                                  if (pi == 6) return { 0.6f, 1.0f };  break;   // send: never mutated to nothing
        case FxType::Reverb:      if (pi == 1) return { 0.0f, 0.75f };          // decay past 0.75 = endless wash
                                  if (pi == 3) return { 0.6f, 1.0f };  break;   // send
        case FxType::Compression: if (pi == 0) return { 0.2f, 1.0f };           // very low thresh = over-compress
                                  if (pi == 5) return { 0.35f, 0.65f };         // input: +/-3 dB nudges
                                  if (pi == 1) return { 0.0f, 0.8f };  break;   // ratio
        case FxType::Limiter:     if (pi == 0) return { 0.4f, 1.0f };  break;   // very low ceiling = brick-wall
        default: break;
    }
    return { 0.0f, 1.0f };
}

// Per-param swing magnitude (fraction of the available range) by depth, through the Arch05 matrix
// anchors: 0/0.10/0.30/0.70/1.0 at zone edges 0/0.25/0.5/0.75/1.0.
float zoneMag (float lvl)
{
    return lvl < 0.25f ? juce::jmap (lvl, 0.0f,  0.25f, 0.0f,  0.10f)
         : lvl < 0.50f ? juce::jmap (lvl, 0.25f, 0.50f, 0.10f, 0.30f)
         : lvl < 0.75f ? juce::jmap (lvl, 0.50f, 0.75f, 0.30f, 0.70f)
         :               juce::jmap (lvl, 0.75f, 1.00f, 0.70f, 1.00f);
}
}

void mutate (Variation& v, const Variation& base, juce::uint32 seed, float level01, const ScopeMask& scope)
{
    // Copying the rack carries each slot's tail mode + amount across untouched — variations keep
    // whatever length policy the user set rather than mutating their sample durations. (The Tail
    // AFFECTS scope below is a different thing: it re-rolls reverb/delay feedback and mix.)
    v.prep  = base.prep;
    v.rack  = base.rack;
    v.trans = base.trans;
    v.seed  = seed;

    juce::Random rng ((juce::int64) seed);
    const float lvl    = juce::jlimit (0.0f, 1.0f, level01);
    const float mag    = zoneMag (lvl);                       // swing as a fraction of the available range
    const float danger = lvl <= 0.75f ? 0.0f : (lvl - 0.75f) / 0.25f;   // Unsafe: 0..1 into the absolute range
    auto bip = [&rng] { return rng.nextFloat() * 2.0f - 1.0f; };

    // Effect parameters: each continuous param is re-rolled within the range its depth permits —
    // the musical sub-range for Gentle..Massive, expanding toward the absolute limits at Unsafe.
    for (int s = 0; s < kNumSlots; ++s)
    {
        auto& slot = v.rack.slots()[(size_t) s];
        const auto& info = fxInfo (slot.type);
        if (! info.implemented) continue;
        if (slot.type == FxType::Limiter) continue;   // the limiter is a safety net — never mutated

        for (int pi = 0; pi < (int) slot.params.size(); ++pi)
        {
            if (! paramInScope (slot.type, pi, scope)) continue;
            if (slot.type == FxType::Distortion && pi == 3) continue;   // LEVEL Match is the user's call
            if (slot.type == FxType::Lfo && (pi == lfo::pFx || pi == lfo::pParam)) continue;   // where it points is the user's call
            if (slot.type == FxType::Throws && pi == throws::pTo) continue;
            const bool seg = pi < (int) info.params.size() && info.params[pi].isSeg();
            if (seg)
            {
                // Discrete type-switch is structural: rare at Vibing, likely Massive+ (never Gentle).
                const int opts = (int) info.params[pi].options.size();
                if (opts > 1 && lvl > 0.25f && rng.nextFloat() < (lvl - 0.25f) * 0.6f)
                    slot.params[(size_t) pi] = (float) rng.nextInt (opts);
            }
            else
            {
                const Range mr = musicalRange (slot.type, pi);
                const float base = slot.params[(size_t) pi];
                float lo = mr.lo * (1.0f - danger);                    // expand toward 0..1 at Unsafe
                float hi = mr.hi + (1.0f - mr.hi) * danger;
                lo = juce::jmin (lo, base); hi = juce::jmax (hi, base); // never clamp away the user's base
                const float span = juce::jmax (1.0e-4f, hi - lo);
                slot.params[(size_t) pi] = juce::jlimit (lo, hi, base + bip() * mag * span);
            }
        }

        // Structural ops are gated to Massive+ (none at Gentle/Vibing), more likely toward Unsafe.
        const bool structuralScope = on (scope, Scope::Everything) || on (scope, Scope::Plugins);
        if (structuralScope && lvl > 0.5f && rng.nextFloat() < (lvl - 0.5f) * 0.5f)
            slot.on = ! slot.on;                                       // random bypass
    }
    if ((on (scope, Scope::Everything) || on (scope, Scope::Plugins)) && lvl > 0.5f
        && rng.nextFloat() < (lvl - 0.5f) * 0.6f)
    {
        // Random reorder (Massive+), but never move the safety limiter or shuffle anything across
        // it — so it stays put as the final clamp.
        int limIdx = -1; for (int s = 0; s < kNumSlots; ++s) if (v.rack.slots()[(size_t) s].type == FxType::Limiter) limIdx = s;
        const int from = rng.nextInt (kNumSlots), to = rng.nextInt (kNumSlots);
        const bool crossesLimiter = limIdx >= 0 && (from == limIdx || to == limIdx || (from < limIdx) != (to < limIdx));
        if (! crossesLimiter) v.rack.move (from, to);
    }

    // Transformer curves: reshape the ones that are ON. Severity controls the character —
    //   Gentle  : a coherent whole-curve drift (±5–10%), shape unchanged.
    //   Vibing+ : a smooth random "difference curve" pushes different parts of the curve by
    //             different amounts — ≈±5% (Vibing), ±10% (Massive), ±25% (Unsafe).
    // All clamped to 0..1. Each ON transformer gets its own independent randomness.
    {
        // per-point variation amplitude by severity zone (continuous between zone centres)
        const float varyAmt = lvl < 0.375f ? juce::jmap (lvl, 0.0f,   0.375f, 0.0f,  0.05f)
                            : lvl < 0.625f ? juce::jmap (lvl, 0.375f, 0.625f, 0.05f, 0.10f)
                            :                juce::jmap (lvl, 0.625f, 1.0f,   0.10f, 0.25f);

        for (auto& t : v.trans)
        {
            if (! t.on) continue;
            const int tslot = juce::jlimit (0, kNumSlots - 1, t.slot);
            if (t.kind == TransTarget::EffectParam && v.rack.slots()[(size_t) tslot].type == FxType::Limiter)
                continue;   // leave modulation of the safety limiter untouched too
            const bool inScope = on (scope, Scope::Everything)
                || (t.kind == TransTarget::EffectParam
                        ? paramInScope (v.rack.slots()[(size_t) tslot].type, t.param, scope)
                        : on (scope, Scope::Plugins));   // pre/post-amp transformers
            if (! inScope) continue;
            if ((int) t.curve.size() != kCurvePoints) continue;

            // coherent whole-curve drift — strongest at Gentle, eased back as per-point grows
            const float gShift = (rng.nextBool() ? 1.0f : -1.0f)
                               * (0.05f + rng.nextFloat() * 0.05f) * (1.0f - 0.4f * lvl);

            // smooth random difference curve: a few random anchors interpolated across the curve
            constexpr int kAnchors = 8;
            float anchor[kAnchors + 1];
            for (int a = 0; a <= kAnchors; ++a) anchor[a] = bip() * varyAmt;

            for (int i = 0; i < kCurvePoints; ++i)
            {
                const float fp = (float) i / (float) (kCurvePoints - 1) * (float) kAnchors;
                const int   k  = juce::jmin (kAnchors - 1, (int) fp);
                const float d  = anchor[k] + (anchor[k + 1] - anchor[k]) * (fp - (float) k);
                t.curve[(size_t) i] = juce::jlimit (0.0f, 1.0f, t.curve[(size_t) i] + gShift + d);
            }
            t.shapeType = -1;   // now a custom (mutated) curve, not a clean preset
        }
    }

    // Pitch scope (Arch05 matrix): Gentle ±10 cents · Vibing ±1 semitone · Massive ±5–7 semitones
    // (+ formant, Warp only) · Unsafe octave jumps. Skipped when the region is tempo-locked in
    // Resample mode: there pitch IS tempo, and a detuned candidate would drift off the grid.
    const bool lockedToTempo = v.prep.followTempo && v.prep.loopBpm > 0.0
                            && ! sampleark::engineForMode (v.prep.timeMode).preservesPitch();
    if ((on (scope, Scope::Everything) || on (scope, Scope::Pitch)) && ! lockedToTempo && lvl > 0.0f)
    {
        double semis = v.prep.transposeSemis, cents = v.prep.tuneCents;
        if (lvl < 0.25f)
            cents += bip() * 10.0 * (lvl / 0.25f);
        else if (lvl < 0.5f)
        {
            semis += std::round (bip() * 1.0);
            cents += bip() * 15.0;
        }
        else if (lvl < 0.75f)
        {
            semis += std::round (bip() * juce::jmap (lvl, 0.5f, 0.75f, 2.0f, 7.0f));
            cents += bip() * 20.0;
        }
        else
        {
            if (rng.nextFloat() < 0.5f) semis += rng.nextBool() ? 12.0 : -12.0;     // octave jump
            else                        semis += std::round (bip() * 12.0);
            cents += bip() * 50.0;
        }
        v.prep.transposeSemis = juce::jlimit (-24.0, 24.0, semis);
        v.prep.tuneCents      = juce::jlimit (-100.0, 100.0, std::round (cents));
        if (lvl >= 0.5f && v.prep.timeMode == 0 && sampleark::warpAvailable())
            v.prep.formantSemis = juce::jlimit (-12.0, 12.0, v.prep.formantSemis + bip() * (lvl < 0.75f ? 3.0 : 12.0));
    }

    // Crossfade scope -> source fades; Envelope scope -> output fade tail.
    if (on (scope, Scope::Everything) || on (scope, Scope::Crossfades))
    {
        v.prep.fadeInMs  = juce::jmax (0.0, v.prep.fadeInMs  + bip() * mag * 40.0);
        v.prep.fadeOutMs = juce::jmax (0.0, v.prep.fadeOutMs + bip() * mag * 60.0);
    }
    if (on (scope, Scope::Everything) || on (scope, Scope::Envelopes))
        v.prep.outFadeOutMs = juce::jmax (0.0, v.prep.outFadeOutMs + bip() * mag * 200.0);
}
}
