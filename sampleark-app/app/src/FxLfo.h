#pragma once

#include "FxRack.h"

// ===================== LFO: its own effect layer in the chain =====================
//
// The LFO is an FX RACK slot (FxType::Lfo) like any other: switch it on with its LED, drag it
// anywhere in the chain (its position doesn't change what it does - it makes no sound itself),
// and point it at one parameter of another effect. Its settings are ordinary FxParams, so they
// are undoable, copied into variations, recalled, and offered to transformers.
//
// Mapping: each 64-sample block the LFO ADDS `depth * shape(phase)` to the target's normalised
// (0..1) value, unclamped - every Proc clamps its own params, and a proc that maps a param
// specially (Delay Time steps synced divisions / glides in octaves) can see the full swing.
//
// To let the LFO reach another effect or param, add it to targets() in FxLfo.cpp.
namespace sa::lfo
{
// The LFO slot's params, in order.
enum Param { pFx = 0, pParam, pShape, pSync, pPolarity, pRate, pDepth, kNumParams };

enum class Shape { Sine, Triangle, SawDown, RampUp, Square, SampleHold, Drift };
enum class Polarity { Bipolar, Up, Down };   // around the knob / only above it / only below it

// What the LFO may move: per effect, the param indices on offer (TO row, then PARAM row).
struct TargetFx { FxType type; std::vector<int> params; };
const std::vector<TargetFx>& targets();
constexpr int kMaxTargetParams = 6;

FxInfo info();                               // the LFO effect's FxInfo (FxRack's fxInfo table)

struct Target { FxType type = FxType::Delay; int param = -1; };
Target target (const std::vector<float>& lfoParams);               // what TO / PARAM select
juce::String paramLabel (FxType type, int param);                   // "Time", "Send", ...
bool  active (const FxSlot& lfoSlot);                               // on and depth > 0

// Readouts.
double       rateHz (float rate01);                                 // free: 0.05 .. 20 Hz (log)
double       cycleSeconds (const std::vector<float>& lfoParams, double tempoBpm);
juce::String rateText (const std::vector<float>& lfoParams, double tempoBpm);
juce::String summary (const std::vector<float>& lfoParams);         // "-> delay time - sine 1bar"

// Shape value for a phase in [0,1), as -1..1. Random shapes need the block's state, so this
// evaluates them as a fixed pattern (good for drawing a preview).
float preview (Shape s, double phase);

// The LFO's offset at `samplePos` of a render (replays the block from the start, so it matches
// the audio exactly, random shapes included). For live displays.
float offsetAt (const std::vector<float>& lfoParams, double sampleRate, double tempoBpm, int samplePos);

// Runs the LFO across a render. Deterministic (fixed random seed, phase starts at 0 each render)
// so preview playback and WRITE give the same audio.
class Block
{
public:
    void  prepare (double sampleRate, double tempoBpm);
    float offset (const std::vector<float>& lfoParams);      // depth * shape now (0 when depth 0)
    void  advance (const std::vector<float>& lfoParams, int numSamples);

private:
    float shapeValue (Shape s);

    double sr = 44100.0, tempo = 120.0, phase = 0.0;
    float  rndPrev = 0.0f, rndNext = 0.0f;   // S&H / Drift points
    juce::Random rng;
};
}
