#pragma once

#include "FxRack.h"

// ===================== Assignable LFO: a drop-in block for any built-in effect =====================
//
// One LFO per effect that can be pointed at any of a chosen set of that effect's continuous
// params. It is stored as ordinary FxParams appended to the effect's param list, so it is
// undoable, copied into variations, recalled, and offered to transformers like any other param.
//
// To give another effect an LFO:
//   1. DSP + params: in fxInfo() wrap its FxInfo entry with
//          lfo::withLfo ({ "Name", { ...params... }, true }, { indices of params it may move })
//      That appends the LFO params and records where they start (FxInfo::lfoBase). FxRack::process
//      already runs the block for any effect that has one — nothing else to wire.
//   2. UI: DetailPanel builds an LfoEditor for any effect with lfoBase >= 0 — also automatic.
//   3. Optional: if a target needs a non-additive mapping (as Delay's Time does, in octaves),
//      read the modulated value in that effect's Proc.
//
// Mapping: the LFO ADDS `depth * shape(phase)` to the target's normalised (0..1) value each
// 64-sample block, unclamped — every Proc clamps its own params, and a proc that maps a param
// specially (Delay Time) can see the full swing. Depth 0 = off (the default), so adding an LFO
// never changes an existing sound until it is dialled in.
namespace sa::lfo
{
// Param offsets from FxInfo::lfoBase.
enum Param { pTarget = 0, pShape, pSync, pPolarity, pRate, pDepth, kNumParams };

enum class Shape { Sine, Triangle, SawDown, RampUp, Square, SampleHold, Drift };
enum class Polarity { Bipolar, Up, Down };   // around the knob / only above it / only below it

// Wraps an effect's info with an LFO that may move the listed params (indices into its params).
FxInfo withLfo (FxInfo base, std::vector<int> targets);

bool has (const FxInfo& info);
// The param the LFO currently drives (index into the slot's params), or -1 if none / depth 0.
int  targetParam (const FxInfo& info, const std::vector<float>& params);

// Human-readable readouts for the editor.
double      rateHz (float rate01);                                  // free: 0.05 .. 20 Hz (log)
double      cycleSeconds (const std::vector<float>& lfoParams, double tempoBpm);   // either mode
juce::String rateText (const FxInfo& info, const std::vector<float>& params, double tempoBpm);

// Shape value for a phase in [0,1), as -1..1. Random shapes need the block's state, so this
// evaluates them as a fixed pattern (good for drawing a preview).
float preview (Shape s, double phase);

// The LFO's offset at `samplePos` of a render (replays the block from the start, so it matches
// the audio exactly, random shapes included). For live displays; `seed` = the slot index.
float offsetAt (const FxInfo& info, const std::vector<float>& params, double sampleRate,
                double tempoBpm, int seed, int samplePos, int* targetOut = nullptr);

// Runs the LFO across a render. Deterministic (fixed random seed, phase starts at 0 each render)
// so preview playback and WRITE give the same audio.
class Block
{
public:
    void prepare (const FxInfo& info, double sampleRate, double tempoBpm, int seed);
    // Adds this block's LFO offset to the effective params `ep`, then advances by numSamples.
    void apply (std::vector<float>& ep, int numSamples);
    float offset (const std::vector<float>& ep);             // depth * shape now (0 when off)
    void  advance (const std::vector<float>& ep, int numSamples);
    int   target (const std::vector<float>& ep) const;       // param index the LFO moves

private:
    float shapeValue (Shape s);

    int    base = -1;
    std::vector<int> targets;
    double sr = 44100.0, tempo = 120.0, phase = 0.0;
    float  rndPrev = 0.0f, rndNext = 0.0f;   // S&H / Drift points
    juce::Random rng;
};
}
