#pragma once

#include "FxRack.h"

// ============ Throws: a step-sequenced send into the Delay, Reverb or Mod FX ============
//
// An FX RACK slot (FxType::Throws) that makes no sound itself. It sets how much signal is SENT
// INTO the Delay, Reverb or Mod FX on each 1/16 step of the bar (16 steps, counted from the start of the
// sample at the current tempo, repeating every bar): steps switched on send at the SEND level,
// the rest at the LOW level (default 0 = nothing goes in). It does this by playing the effect's
// own Send param (which then shows it live): only what goes IN is switched, so a throw's echoes /
// reverb tail ring on after the step ends, and the effect's dry/wet Mix works as usual. Changes
// ramp over 3 ms so a throw never clicks.
namespace sa::throws
{
enum Param { pTo = 0, pSend, pLow, pStep0, kSteps = 16, kNumParams = pStep0 + kSteps };

FxInfo info();                                           // FxRack's fxInfo table entry
FxType targetType (const std::vector<float>& p);         // Delay, Reverb or Mod
bool   stepOn (const std::vector<float>& p, int step);   // step 0..15
int    stepAt (long long samplePos, double sampleRate, double tempoBpm);   // 0..15 within the bar
float  sendFor (const std::vector<float>& p, int step);  // send gain 0..1 on that step
juce::String summary (const std::vector<float>& p);      // "-> delay - 2 throws - send 80"
// The target's Send param: Throws sets it each step (so the Send knob shows it live).
int sendParam (FxType t);
}
