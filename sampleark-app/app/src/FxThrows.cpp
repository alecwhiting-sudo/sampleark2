#include "FxThrows.h"
#include <cmath>

namespace sa::throws
{
FxInfo info()
{
    static const std::vector<const char*> offOn = { "-", "x" };
    // The steps are params like any other (undo, variations, recall). Steps 5 and 13 (the
    // backbeats, beats 2 and 4) start switched on.
    static const char* ids[kSteps]    = { "s1","s2","s3","s4","s5","s6","s7","s8","s9","s10","s11","s12","s13","s14","s15","s16" };
    static const char* labels[kSteps] = { "Step 1","Step 2","Step 3","Step 4","Step 5","Step 6","Step 7","Step 8",
                                          "Step 9","Step 10","Step 11","Step 12","Step 13","Step 14","Step 15","Step 16" };
    FxInfo i { "Throws", { { "to",   "To",   0.0f, { "Delay", "Reverb", "Mod FX" } },
                           { "send", "Send", 0.8f },
                           { "low",  "Low",  0.0f } }, true };
    for (int s = 0; s < kSteps; ++s)
        i.params.push_back ({ ids[s], labels[s], (s == 4 || s == 12) ? 1.0f : 0.0f, offOn });
    return i;
}

FxType targetType (const std::vector<float>& p)
{
    const int t = p.empty() ? 0 : juce::jlimit (0, 2, (int) std::round (p[(size_t) pTo]));
    return t == 2 ? FxType::Mod : t == 1 ? FxType::Reverb : FxType::Delay;
}

bool stepOn (const std::vector<float>& p, int step)
{
    const int i = pStep0 + juce::jlimit (0, kSteps - 1, step);
    return i < (int) p.size() && p[(size_t) i] >= 0.5f;
}

int stepAt (long long pos, double sr, double tempo)
{
    const double stepLen = 0.25 * 60.0 / juce::jmax (1.0, tempo) * sr;   // a 1/16 note in samples
    return (int) ((long long) std::floor ((double) pos / stepLen) % kSteps);
}

float sendFor (const std::vector<float>& p, int step)
{
    const int i = stepOn (p, step) ? pSend : pLow;
    return juce::jlimit (0.0f, 1.0f, i < (int) p.size() ? p[(size_t) i] : 0.0f);
}

juce::String summary (const std::vector<float>& p)
{
    int n = 0;
    for (int s = 0; s < kSteps; ++s) n += stepOn (p, s) ? 1 : 0;
    return ("-> " + juce::String (fxInfo (targetType (p)).name) + " - " + juce::String (n)
            + (n == 1 ? " throw" : " throws") + " - send " + juce::String (juce::roundToInt ((p.size() > 1 ? p[1] : 0.0f) * 100.0f))).toLowerCase();
}

int sendParam (FxType t)
{
    return t == FxType::Delay ? 9 : t == FxType::Reverb ? 3 : t == FxType::Mod ? 6 : -1;
}
}
