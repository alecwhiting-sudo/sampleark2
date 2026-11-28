#include "FxRack.h"
#include "FxLfo.h"
#include "FxThrows.h"
#include <cmath>
#include <memory>

namespace sa
{
const FxInfo& fxInfo (FxType t)
{
    static const FxInfo infos[] = {
        { "Distortion",  {{"drive","Drive",0.15f},{"tone","Tone",0.6f},{"mix","Mix",0.3f},{"level","Level",0.0f,{"Off","Match"}}}, true },
        { "Bitcrush",    {{"bits","Bits",0.6f},{"rate","Rate",0.97f},{"mix","Mix",0.3f}}, true },   // mild: 10-bit, rate / 2, 30%
        { "Compression", {{"thr","Thresh",0.45f},{"ratio","Ratio",0.5f},{"atk","Attack",0.3f},{"rel","Release",0.5f},{"makeup","Makeup",0.25f},{"in","Input",0.5f}}, true },
        { "Delay", {{"time","Time",0.4f},{"fb","Feedbk",0.45f},{"lp","LP",0.7f},{"hp","HP",0.15f},{"mix","Mix",0.3f},{"sync","Sync",0.0f,{"Free","1/4","1/8","1/8.","1/16"}},{"mode","Mode",0.0f,{"Mono","Ping","Mid"}},
                   {"change","Change",0.0f,{"Auto","Cut","Tape","Pitch","Spill"}},{"slew","Slew",0.05f},{"send","Send",1.0f}}, true },
        { "Reverb",      {{"size","Size",0.6f},{"decay","Decay",0.5f},{"mix","Mix",0.28f},{"send","Send",1.0f}}, true },
        { "Filter",      {{"cut","Cutoff",0.66f},{"res","Reso",0.42f},{"env","Env",0.0f},{"type","Type",0.0f,{"LP","BP","HP"}},{"mix","Mix",1.0f}}, true },
        { "Limiter",     {{"ceil","Ceiling",0.85f},{"rel","Release",0.4f},{"makeup","Makeup",0.0f}}, true },
        { "Autopan",     {{"rate","Rate",0.5f},{"depth","Depth",0.45f},{"phase","Phase",0.0f}}, true },
        { "Ducker",      {{"depth","Depth",0.7f},{"hold","Hold",0.3f},{"rel","Release",0.45f},{"every","Every",0.0f,{"Beat","2 beats","Bar","2 bars"}}}, true },
        lfo::info(),      // LFO layer: moves a param of another effect (FxLfo.h)
        throws::info(),   // step-sequenced send into Delay / Reverb / Mod FX (FxThrows.h)
        { "Mod FX",      {{"rate","Rate",0.4f},{"depth","Depth",0.5f},{"time","Time",0.4f},{"fb","Feedbk",0.25f},{"mix","Mix",0.5f},
                          {"mode","Mode",0.0f,{"Chorus","Flange","Delay"}},{"send","Send",1.0f}}, true },
    };
    return infos[(int) t];
}

double duckerFloorGain (float depth)   { return juce::Decibels::decibelsToGain (duckerDepthDb (depth)); }
double duckerDepthDb (float depth)     { const float d = juce::jlimit (0.0f, 1.0f, depth); return d >= 0.999f ? -100.0 : -36.0 * d; }
double duckerReleaseSeconds (float v)  { return 0.02 * std::pow (100.0, (double) juce::jlimit (0.0f, 1.0f, v)); }   // 20 ms .. 2 s
double duckerEveryBeats (float seg)    { static const double b[] = { 1.0, 2.0, 4.0, 8.0 }; return b[juce::jlimit (0, 3, (int) std::round (seg))]; }
double duckerHoldSeconds (float v)     { const double c = juce::jlimit (0.0f, 1.0f, v); return c * c; }   // 0 .. 1 s
// Recovery after a hit, in dB from the floor back to 0. One smooth curve over hold + release:
// during Hold it eases off the floor (x^4, so it mostly stays down but the bottom is rounded,
// not square), then Release eases out to 0 dB, with the two joined at matching slope.
double duckerGain (double t, float depth, double hold, double rel)
{
    const double floorDb = juce::jmax (-60.0, duckerDepthDb (depth));   // a full mute curves up from -60
    const double T = hold + rel;
    double r = 1.0;
    if (t <= 0.0) r = 0.0;
    else if (t < T)
    {
        const double u = t / T, h = hold / T;
        const double a = h / (2.0 - h);                                 // recovered by the end of Hold
        if (u < h) { const double w = u / h; r = a * w * w * w * w; }
        else       { const double v = (u - h) / (1.0 - h); r = 1.0 - (1.0 - a) * (1.0 - v) * (1.0 - v); }
    }
    if (r <= 0.0 && duckerDepthDb (depth) < -99.0) return 0.0;         // full depth: silent at the hit
    return juce::Decibels::decibelsToGain (floorDb * (1.0 - r), -200.0);
}

static double logRange (double lo, double hi, float v) { return lo * std::pow (hi / lo, (double) juce::jlimit (0.0f, 1.0f, v)); }
static int    modMode  (int m) { return juce::jlimit (0, 2, m); }
double modRateHz (int m, float v)
{
    static const double lo[] = { 0.1, 0.03, 0.1 }, hi[] = { 3.0, 2.0, 6.0 };
    return logRange (lo[modMode (m)], hi[modMode (m)], v);
}
double modTimeMs (int m, float v)
{
    static const double lo[] = { 7.0, 0.3, 40.0 }, hi[] = { 30.0, 6.0, 300.0 };
    return logRange (lo[modMode (m)], hi[modMode (m)], v);
}
double modDepthMs (int m, float v)
{
    static const double hi[] = { 6.0, 4.0, 3.0 };
    return hi[modMode (m)] * juce::jlimit (0.0f, 1.0f, v);
}
double modFeedback (int m, float v)
{
    static const double hi[] = { 0.5, 0.95, 0.75 };
    return hi[modMode (m)] * juce::jlimit (0.0f, 1.0f, v);
}

double compInputDb (float norm) { return -10.0 + 20.0 * (double) juce::jlimit (0.0f, 1.0f, norm); }   // -10 .. +10 dB

double compRatio (float norm)
{
    static const double notches[kCompRatioNotches] = { 1.0, 1.25, 1.5, 1.75, 2.0, 2.5, 3.0, 4.0,
                                                       5.0, 6.0, 8.0, 10.0, 12.0, 16.0, 20.0 };
    const double x = juce::jlimit (0.0, 1.0, (double) norm) * (kCompRatioNotches - 1);
    const int i = juce::jmin (kCompRatioNotches - 2, (int) x);
    return notches[i] + (notches[i + 1] - notches[i]) * (x - i);
}

float compRatioSnap (float norm)
{
    const int i = juce::roundToInt (juce::jlimit (0.0f, 1.0f, norm) * (kCompRatioNotches - 1));
    return (float) i / (float) (kCompRatioNotches - 1);
}

FxSlot::FxSlot (FxType t, bool isOn) : type (t), on (isOn)
{
    for (auto& pr : fxInfo (t).params)
        params.push_back (pr.def);
}

FxRack::FxRack()
{
    // A fresh start: every effect off (switch on what you want), Distortion and Bitcrush on mild
    // settings, and the two that make no sound - LFO and Throws - last in the chain.
    slotArray[0]  = FxSlot (FxType::Distortion,  false);
    slotArray[1]  = FxSlot (FxType::Bitcrush,    false);
    slotArray[2]  = FxSlot (FxType::Compression, false);
    slotArray[3]  = FxSlot (FxType::Delay,       false);
    slotArray[4]  = FxSlot (FxType::Reverb,      false);
    slotArray[5]  = FxSlot (FxType::Filter,      false);
    slotArray[6]  = FxSlot (FxType::Ducker,      false);
    slotArray[7]  = FxSlot (FxType::Limiter,     false);
    slotArray[8]  = FxSlot (FxType::Autopan,     false);
    slotArray[9]  = FxSlot (FxType::Mod,         false);
    slotArray[10] = FxSlot (FxType::Lfo,         false);
    slotArray[11] = FxSlot (FxType::Throws,      false);
}

const char* tailModeName (TailMode m)
{
    switch (m)
    {
        case TailMode::Off:  return "OFF";
        case TailMode::Full: return "FULL";
        case TailMode::Time: return "TIME";
        case TailMode::Mult: return "xLOOP";
    }
    return "?";
}

// Log-mapped knobs: fine control down at the short/small end where it matters, still reaching a
// useful maximum. 0.566 (the FxSlot default) lands on ~0.5 s / ~x0.60.
double tailAmountSeconds  (float v) { return 0.01 * std::pow (1000.0, juce::jlimit (0.0f, 1.0f, v)); }   // 10 ms .. 10 s
double tailAmountMultiple (float v) { return 0.05 * std::pow (80.0,   juce::jlimit (0.0f, 1.0f, v)); }   // x0.05 .. x4

bool fxProducesTail (FxType t) { return t == FxType::Delay || t == FxType::Reverb; }

double naturalTailSeconds (const FxSlot& slot, double tempoBpm)
{
    if (! slot.on) return 0.0;

    if (slot.type == FxType::Delay && slot.params.size() > 4 && slot.params[4] > 0.001f)   // mix > 0
    {
        const double dt = delayTimeSeconds (slot.params, tempoBpm);
        const double fb = juce::jlimit (0.05, 0.95, (double) slot.params[1] * 0.95);
        return dt * (std::log (0.001) / std::log (fb));                  // repeats to ~-60 dB
    }
    if (slot.type == FxType::Reverb && slot.params.size() > 2 && slot.params[2] > 0.001f)  // mix > 0
    {
        const double size  = juce::jlimit (0.0f, 1.0f, slot.params[0]);
        const double decay = slot.params.size() > 1 ? juce::jlimit (0.0f, 1.0f, slot.params[1]) : 0.5;
        return 0.6 + size * 1.4 + decay * 2.0;                           // ~0.6 .. 4 s
    }
    return 0.0;
}

TailGrant tailGrant (const FxSlot& slot, double tempoBpm, double regionSeconds)
{
    if (! slot.on || ! fxProducesTail (slot.type))
        return {};

    switch (slot.tailMode)
    {
        case TailMode::Off:  return {};
        case TailMode::Full: return { naturalTailSeconds (slot, tempoBpm), false };
        // Exact lengths are honoured even when the effect is currently dry — the user asked for a
        // sample of this length, and a mix knob passing through zero shouldn't resize it.
        case TailMode::Time: return { tailAmountSeconds (slot.tailAmount), true };
        case TailMode::Mult: return { tailAmountMultiple (slot.tailAmount) * juce::jmax (0.0, regionSeconds), true };
    }
    return {};
}

double FxRack::naturalTail (double tempoBpm) const
{
    double sec = 0.0;
    for (const auto& s : slotArray)
        sec = juce::jmax (sec, sa::naturalTailSeconds (s, tempoBpm));
    return juce::jlimit (0.0, kTailCapSeconds, sec);
}

TailGrant FxRack::outputGrant (double tempoBpm, double regionSeconds) const
{
    // Longest claim wins, and carries its own exactness — same "whichever effect rings longest
    // sets the length" rule the app has always used, now filtered by each slot's tail mode.
    TailGrant best;
    for (const auto& s : slotArray)
    {
        const TailGrant g = sa::tailGrant (s, tempoBpm, regionSeconds);
        if (g.seconds > best.seconds) best = g;
    }
    best.seconds = juce::jlimit (0.0, kTailCapSeconds, best.seconds);
    return best;
}

void FxRack::setTailMode (int slot, TailMode m)
{
    if (juce::isPositiveAndBelow (slot, kNumSlots))
        slotArray[(size_t) slot].tailMode = m;
}

void FxRack::setTailAmount (int slot, float amount01)
{
    if (juce::isPositiveAndBelow (slot, kNumSlots))
        slotArray[(size_t) slot].tailAmount = juce::jlimit (0.0f, 1.0f, amount01);
}

void FxRack::toggleBypass (int slot)
{
    if (juce::isPositiveAndBelow (slot, kNumSlots))
        slotArray[slot].on = ! slotArray[slot].on;
}

void FxRack::move (int from, int to)
{
    from = juce::jlimit (0, kNumSlots - 1, from);
    to   = juce::jlimit (0, kNumSlots - 1, to);
    if (from == to) return;

    FxSlot moved = slotArray[from];
    if (from < to) for (int i = from; i < to; ++i) slotArray[i] = slotArray[i + 1];
    else           for (int i = from; i > to; --i) slotArray[i] = slotArray[i - 1];
    slotArray[to] = moved;
}

void FxRack::setParam (int slot, int paramIndex, float value)
{
    if (juce::isPositiveAndBelow (slot, kNumSlots)
        && juce::isPositiveAndBelow (paramIndex, (int) slotArray[slot].params.size()))
        slotArray[slot].params[paramIndex] = value;
}

double delayTimeSeconds (const std::vector<float>& p, double tempoBpm)
{
    const float time = p.empty() ? 0.4f : juce::jlimit (0.0f, 1.0f, p[0]);
    const int sync = (int) std::round (p.size() > 5 ? p[5] : 0.0f);
    if (sync <= 0)
        return 0.001 * (1.0 + time * 999.0);                 // free: 1..1000 ms
    const double beat = 60.0 / juce::jmax (1.0, tempoBpm);   // 1/4 note in seconds
    return delaySyncBeats (sync) * beat;                     // 1/4, 1/8, 1/8., 1/16
}

int delaySyncIndexForRank (int rank)
{
    static const int byLength[kDelaySyncSteps] = { 4, 2, 3, 1 };   // 1/16, 1/8, 1/8., 1/4
    return byLength[juce::jlimit (0, kDelaySyncSteps - 1, rank)];
}

int delaySyncRank (int syncIndex)
{
    for (int r = 0; r < kDelaySyncSteps; ++r)
        if (delaySyncIndexForRank (r) == syncIndex) return r;
    return -1;
}

int delayModulatedSyncIndex (int baseSync, double dev)
{
    const int baseRank = juce::jmax (0, delaySyncRank (baseSync));
    const int steps = (int) std::lround (juce::jlimit (-1.0, 1.0, dev) * 2.0 * (kDelaySyncSteps - 1));
    return delaySyncIndexForRank (juce::jlimit (0, kDelaySyncSteps - 1, baseRank + steps));
}

double delaySlewMs (float v) { const double c = juce::jlimit (0.0f, 1.0f, v); return 2000.0 * c * c; }   // 0 .. 2 s

double delaySyncBeats (int sync)
{
    return (sync == 1) ? 1.0 : (sync == 2) ? 0.5 : (sync == 3) ? 0.75 : 0.25;
}

// ---------------- effect DSP: stateful block-processors ----------------
// Each effect carries its state across blocks, so params can vary per block (modulation)
// while filter/delay state stays continuous. Same per-sample math as before -> with static
// params the output matches the old whole-buffer code.
namespace
{
constexpr int kBlock = 64;

struct Proc
{
    virtual ~Proc() = default;
    virtual void prepare (double sr, double tempo, const std::vector<float>& base) = 0;
    virtual void process (juce::AudioBuffer<float>& buf, int start, int num, const std::vector<float>& p) = 0;
    // Peak gain reduction (dB, >= 0) applied during the most recent process() block. Dynamics
    // processors override this to feed the editor's GR meter; everything else reports 0.
    virtual float lastGrDb() const { return 0.0f; }
};

// Send: how much of the input goes INTO an effect (Delay / Reverb / Mod FX), separate from its
// dry/wet Mix. Read from the effect's Send param every block (knob, LFO, transformers, Throws),
// ramped over 3 ms; what is already inside keeps ringing when it drops. At 100% (the default)
// it is exactly 1, so the effect sounds as it did before Send existed.
struct SendGain
{
    float g = 1.0f, target = 1.0f, a = 1.0f;
    bool first = true;
    void prepare (double sr) { a = (float) (1.0 - std::exp (-1.0 / (0.003 * sr))); g = target = 1.0f; first = true; }
    void set (const std::vector<float>& p, int idx)
    {
        target = juce::jlimit (0.0f, 1.0f, idx < (int) p.size() ? p[(size_t) idx] : 1.0f);
        if (first) { g = target; first = false; }      // a render starts at its first value
    }
    float next() { g += a * (target - g); return g; }
    bool unity() const { return g == 1.0f && target == 1.0f; }
};

struct FilterProc : Proc
{
    double sr = 44100.0, aAtk = 0.0, aRel = 0.0, ic1[2] = {0,0}, ic2[2] = {0,0};
    float envf[2] = {0,0};
    void prepare (double s, double, const std::vector<float>&) override
    {
        sr = s; ic1[0]=ic1[1]=ic2[0]=ic2[1]=0.0; envf[0]=envf[1]=0.0f;
        aAtk = 1.0 - std::exp (-1.0 / (0.005 * sr));
        aRel = 1.0 - std::exp (-1.0 / (0.080 * sr));
    }
    void process (juce::AudioBuffer<float>& buf, int start, int num, const std::vector<float>& p) override
    {
        const double cut = juce::jlimit (0.0f, 1.0f, p[0]);
        const double res = juce::jlimit (0.0f, 1.0f, p[1]);
        const float  env = juce::jlimit (0.0f, 1.0f, p.size() > 2 ? p[2] : 0.0f);
        const int type = (int) std::round (p.size() > 3 ? p[3] : 0.0f);
        const double mix = juce::jlimit (0.0f, 1.0f, p.size() > 4 ? p[4] : 1.0f);   // dry/wet
        const double baseFc = juce::jlimit (20.0, sr * 0.45, 20.0 * std::pow (1000.0, cut));
        const double k = 1.0 / (0.5 + res * 9.5);
        for (int ch = 0; ch < buf.getNumChannels() && ch < 2; ++ch)
        {
            auto* d = buf.getWritePointer (ch);
            double i1 = ic1[ch], i2 = ic2[ch]; float E = envf[ch];
            for (int n = start; n < start + num; ++n)
            {
                const double x = d[n];
                const float rect = std::abs ((float) x);
                E += (rect > E ? aAtk : aRel) * (rect - E);
                double fc = juce::jlimit (20.0, sr * 0.45, baseFc * std::pow (2.0, (double) (env * 4.0f * E)));
                const double g = std::tan (juce::MathConstants<double>::pi * fc / sr);
                const double a1 = 1.0 / (1.0 + g * (g + k)), a2 = g * a1, a3 = g * a2;
                const double v3 = x - i2, v1 = a1 * i1 + a2 * v3, v2 = i2 + a2 * i1 + a3 * v3;
                i1 = 2.0 * v1 - i1; i2 = 2.0 * v2 - i2;
                const double wet = (type == 0) ? v2 : (type == 2 ? (x - k * v1 - v2) : v1);
                d[n] = (float) (x + mix * (wet - x));
            }
            ic1[ch] = i1; ic2[ch] = i2; envf[ch] = E;
        }
    }
};

struct DistortionProc : Proc
{
    float y[2] = {0,0};
    // LEVEL Match: follow input and output loudness (~300 ms RMS, channels linked) and scale the
    // output so it sits at the input's level - drive changes the colour, not the volume.
    double envIn = 0.0, envOut = 0.0, envA = 0.0, g = 1.0;
    void prepare (double s, double, const std::vector<float>&) override
    {
        y[0]=y[1]=0.0f; envIn = envOut = 0.0; g = 1.0;
        envA = 1.0 - std::exp (-1.0 / (0.3 * s));
    }
    void process (juce::AudioBuffer<float>& buf, int start, int num, const std::vector<float>& p) override
    {
        const float drive = juce::jlimit (0.0f, 1.0f, p[0]);
        const float tone  = juce::jlimit (0.0f, 1.0f, p[1]);
        const float mix   = juce::jlimit (0.0f, 1.0f, p[2]);
        const bool match  = p.size() > 3 && std::round (p[3]) >= 1.0f;
        const double k = 1.0 + drive * 24.0, nk = std::tanh (k);
        const float a = 0.05f + tone * 0.95f;
        const int nch = juce::jmin (2, buf.getNumChannels());
        float* d[2] = { buf.getWritePointer (0), nch > 1 ? buf.getWritePointer (1) : nullptr };
        for (int n = start; n < start + num; ++n)
        {
            double eIn = 0.0, eOut = 0.0;
            for (int ch = 0; ch < nch; ++ch)
            {
                const float x = d[ch][n];
                const float wet = (float) (std::tanh (x * k) / nk);
                y[ch] += a * (wet - y[ch]);
                const float o = x * (1.0f - mix) + y[ch] * mix;
                eIn += (double) x * x; eOut += (double) o * o;
                d[ch][n] = o;
            }
            if (! match) continue;
            envIn  += envA * (eIn  - envIn);
            envOut += envA * (eOut - envOut);
            if (envIn > 1.0e-10 && envOut > 1.0e-12)                   // hold the gain through silence
                g = juce::jlimit (0.05, 4.0, std::sqrt (envIn / envOut));
            for (int ch = 0; ch < nch; ++ch) d[ch][n] = (float) (d[ch][n] * g);
        }
    }
};

struct BitcrushProc : Proc
{
    float held[2] = {0,0}; long long cnt[2] = {0,0};
    void prepare (double, double, const std::vector<float>&) override { held[0]=held[1]=0.0f; cnt[0]=cnt[1]=0; }
    void process (juce::AudioBuffer<float>& buf, int start, int num, const std::vector<float>& p) override
    {
        const float bits = juce::jlimit (0.0f, 1.0f, p[0]);
        const float rate = juce::jlimit (0.0f, 1.0f, p[1]);
        const float mix  = juce::jlimit (0.0f, 1.0f, p[2]);
        const double levels = std::pow (2.0, 1.0 + bits * 15.0);
        const int hold = 1 + (int) std::round ((1.0f - rate) * 31.0f);
        for (int ch = 0; ch < buf.getNumChannels() && ch < 2; ++ch)
        {
            auto* d = buf.getWritePointer (ch);
            float H = held[ch]; long long C = cnt[ch];
            for (int n = start; n < start + num; ++n)
            {
                const float x = d[n];
                if (C % hold == 0)
                    H = (float) (std::round ((x * 0.5 + 0.5) * (levels - 1.0)) / (levels - 1.0) * 2.0 - 1.0);
                ++C;
                d[n] = x * (1.0f - mix) + H * mix;
            }
            held[ch] = H; cnt[ch] = C;
        }
    }
};

// Delay. What happens to audio ALREADY in the loop when modulation (LFO / transformers) moves
// the time is the CHANGE param:
//   Auto   synced -> Cut, free -> a ~5 ms Tape glide (the original behaviour, bit-exact)
//   Cut    the read tap jumps to the new time with a crossfade (SLEW, min 2 ms): repeats change
//          rhythm at once and keep their pitch
//   Tape   the read tap glides to the new time (SLEW): the loop bends in pitch while it moves,
//          then settles back to normal pitch
//   Pitch  varispeed tape: the loop is a fixed length of "tape" whose speed sets the time, so
//          what is already in it is REPITCHED by the time ratio and keeps that pitch as it
//          repeats (1/8 -> 1/16 = an octave up); new input is recorded and played at the same
//          speed, so it comes out at normal pitch. SLEW ramps the speed.
//   Spill  the old echoes ring out at the old time while new input repeats at the new time
//          (up to 4 overlapping delay voices; the oldest is reused)
// The set time (knob / sync) is fixed for a render; CHANGE only matters while modulated.
struct DelayProc : Proc
{
    static constexpr double kMaxOctaves = 2.0;   // free Time swings up to 2 octaves (x4)
    static constexpr int    kVoices = 4;
    enum Change { chAuto = 0, chCut, chTape, chPitch, chSpill };

    struct Voice
    {
        std::vector<float> L, R;
        double l1L=0,l2L=0,h1L=0,h2L=0, l1R=0,l2R=0,h1R=0,h2R=0;   // LP/HP in the feedback path
        double D = 1.0, Dfrom = 1.0;           // read distance (samples); crossfade source
        int    xf = 0;                         // crossfade samples left
        long long fresh = (1LL << 60);         // samples written since (re)start: older reads are silent
        float  in = 1.0f, inStep = 0.0f;       // input gain (Spill fades a retired voice's input out)
        bool   used = false;
        long long retiredAt = -1;
    };

    double sr = 44100.0, beatSec = 0.5, baseTime = 0.4, glideA = 0.0, autoA = 0.0, slewMs = 5.0;
    int cap = 2, ds = 1, wp = 0, syncIdx = 0, xfLen = 1, autoXf = 1, change = chAuto, active = 0;
    long long clock = 0;
    Voice v[kVoices];

    // Pitch (varispeed): fractional tape write head, speed and anti-alias filters
    double tapeW = 0.0, speed = 1.0, speedTarget = 1.0, speedA = 0.0;
    float  lastWL = 0.0f, lastWR = 0.0f;
    double aaR[4] = {0,0,0,0}, aaW[4] = {0,0,0,0};   // (ic1,ic2) x L/R: read-side and write-side LP

    // per-block filter coefficients
    double kQ = 1.0 / 1.3, a1L=0,a2L=0,a3L=0, a1H=0,a2H=0,a3H=0;
    bool lpA = false, hpA = false;

    SendGain send;                                // what is written INTO the delay (dry untouched)

    void prepare (double s, double tempo, const std::vector<float>& base) override
    {
        sr = s;
        baseTime = base.empty() ? 0.4 : base[0];
        syncIdx  = (int) std::round (base.size() > 5 ? base[5] : 0.0f);
        change   = juce::jlimit (0, (int) chSpill, (int) std::round (base.size() > 7 ? base[7] : 0.0f));
        slewMs   = sa::delaySlewMs (base.size() > 8 ? base[8] : 0.05f);
        beatSec  = 60.0 / juce::jmax (1.0, tempo);
        ds  = juce::jmax (1, (int) (sa::delayTimeSeconds (base, tempo) * sr));
        autoXf = juce::jmax (1, (int) (0.010 * sr));                     // Auto/synced: 10 ms crossfade
        autoA  = 1.0 - std::exp (-1.0 / (0.005 * sr));                   // Auto/free: ~5 ms glide
        send.prepare (sr);
        setSlew (slewMs);
        cap = (int) std::ceil (ds * std::pow (2.0, kMaxOctaves)) + 4;   // free x4 / synced 1/16 -> 1/4
        const int voices = (change == chSpill) ? kVoices : 1;
        for (int i = 0; i < kVoices; ++i)
        {
            v[i] = Voice();
            if (i < voices) { v[i].L.assign ((size_t) cap, 0.0f); v[i].R.assign ((size_t) cap, 0.0f); }
        }
        v[0].used = true; v[0].D = v[0].Dfrom = (double) ds;
        active = 0; wp = 0; clock = 0;
        tapeW = 0.0; speed = speedTarget = 1.0; lastWL = lastWR = 0.0f;
        for (int i = 0; i < 4; ++i) aaR[i] = aaW[i] = 0.0;
    }

    void setSlew (double ms)
    {
        slewMs = ms;
        xfLen  = juce::jmax (1, (int) (juce::jmax (2.0, ms) * 0.001 * sr));          // Cut crossfade
        glideA = 1.0 - std::exp (-1.0 / (juce::jmax (1.0, ms) * 0.001 * sr));       // Tape glide
        speedA = glideA;                                                              // Pitch speed ramp
    }

    // Fractional read `d` samples behind write position `w` in a line of length cap.
    float tap (const std::vector<float>& line, int w, double d) const
    {
        double rp = (double) w - d;
        while (rp < 0.0) rp += cap;
        const int i0 = (int) rp;
        const float fr = (float) (rp - i0);
        const float a = line[(size_t) (i0 % cap)];
        if (fr == 0.0f) return a;
        return a + fr * (line[(size_t) ((i0 + 1) % cap)] - a);
    }
    // Voice read: silent beyond what it has written since (re)start, crossfading after a Cut.
    float readVoice (const Voice& vo, const std::vector<float>& line) const
    {
        const float now = vo.D <= (double) vo.fresh ? tap (line, wp, vo.D) : 0.0f;
        if (vo.xf <= 0) return now;
        const float old = (float) vo.xf / (float) (change == chAuto ? autoXf : xfLen);
        const float prev = vo.Dfrom <= (double) vo.fresh ? tap (line, wp, vo.Dfrom) : 0.0f;
        return now + old * (prev - now);
    }
    // Tape read at a fractional tape position.
    float tapeRead (const std::vector<float>& line, double pos) const
    {
        while (pos < 0.0) pos += cap;
        while (pos >= cap) pos -= cap;
        const int i0 = (int) pos;
        const float fr = (float) (pos - i0);
        const float a = line[(size_t) i0];
        return a + fr * (line[(size_t) ((i0 + 1) % cap)] - a);
    }

    double svf (double s, double& l1, double& l2, double& h1, double& h2) const
    {
        if (lpA) { const double v3=s-l2, v1=a1L*l1+a2L*v3, v2=l2+a2L*l1+a3L*v3; l1=2*v1-l1; l2=2*v2-l2; s=v2; }
        if (hpA) { const double w3=s-h2, w1=a1H*h1+a2H*w3, w2=h2+a2H*h1+a3H*w3; h1=2*w1-h1; h2=2*w2-h2; s=s-kQ*w1-w2; }
        return s;
    }
    // 2-pole low-pass (TPT SVF, Q 0.7) for varispeed anti-aliasing.
    static float lp2 (float x, double g, double& ic1, double& ic2)
    {
        const double k = 1.414, a1 = 1.0 / (1.0 + g * (g + k)), a2 = g * a1, a3 = g * a2;
        const double v3 = x - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0 * v1 - ic1; ic2 = 2.0 * v2 - ic2;
        return (float) v2;
    }

    // The read distance this block's modulation asks for (samples).
    double targetDelay (const std::vector<float>& p) const
    {
        const double dev = juce::jlimit (-1.0, 1.0, (double) (p.empty() ? baseTime : p[0]) - baseTime);
        if (syncIdx > 0)
        {
            const int idx = sa::delayModulatedSyncIndex (syncIdx, dev);
            const double t = (idx == syncIdx) ? (double) ds : (double) (int) (sa::delaySyncBeats (idx) * beatSec * sr);
            return juce::jlimit (1.0, (double) cap - 2.0, t);
        }
        return juce::jlimit (1.0, (double) cap - 2.0, ds * std::pow (2.0, dev * kMaxOctaves));
    }

    void startSpillVoice (double D)
    {
        int pick = -1; long long oldest = (1LL << 62);
        for (int i = 0; i < kVoices; ++i)
            if (i != active && ! v[i].used) { pick = i; break; }
        if (pick < 0)
            for (int i = 0; i < kVoices; ++i)
                if (i != active && v[i].retiredAt < oldest) { oldest = v[i].retiredAt; pick = i; }
        auto& old = v[active];
        old.inStep = -1.0f / (float) autoXf; old.retiredAt = clock;       // stop feeding it (10 ms)
        auto& nv = v[pick];
        nv.l1L=nv.l2L=nv.h1L=nv.h2L=nv.l1R=nv.l2R=nv.h1R=nv.h2R=0.0;
        nv.D = nv.Dfrom = D; nv.xf = 0; nv.fresh = 0; nv.used = true; nv.retiredAt = -1;
        nv.in = 0.0f; nv.inStep = 1.0f / (float) autoXf;
        active = pick;
    }

    void process (juce::AudioBuffer<float>& buf, int start, int num, const std::vector<float>& p) override
    {
        const float fb  = juce::jlimit (0.0f, 1.0f, p[1]) * 0.95f;
        const float lp  = juce::jlimit (0.0f, 1.0f, p.size() > 2 ? p[2] : 1.0f);
        const float hp  = juce::jlimit (0.0f, 1.0f, p.size() > 3 ? p[3] : 0.0f);
        const float mix = juce::jlimit (0.0f, 1.0f, p.size() > 4 ? p[4] : 0.3f);
        const int mode = (int) std::round (p.size() > 6 ? p[6] : 0.0f);
        const double pi = juce::MathConstants<double>::pi;
        const double lpFc = juce::jlimit (20.0, sr * 0.45, 20.0 * std::pow (1000.0, (double) lp));
        const double hpFc = juce::jlimit (20.0, sr * 0.45, 20.0 * std::pow (500.0,  (double) hp));
        { const double g = std::tan (pi * lpFc / sr); a1L = 1.0/(1.0+g*(g+kQ)); a2L = g*a1L; a3L = g*a2L; }
        { const double g = std::tan (pi * hpFc / sr); a1H = 1.0/(1.0+g*(g+kQ)); a2H = g*a1H; a3H = g*a2H; }
        lpA = (lp < 0.999f); hpA = (hp > 0.001f);
        setSlew (sa::delaySlewMs (p.size() > 8 ? p[8] : 0.05f));      // transformers may move it
        send.set (p, 9);

        // ---- how this block's target time is reached
        const double target = targetDelay (p);
        const bool synced = syncIdx > 0;
        int eff = change;
        if (eff == chAuto) eff = synced ? chCut : chTape;
        const bool autoMode = (change == chAuto);
        auto& av = v[active];
        if (clock == 0)
        {
            // Where the modulation starts is not a change: begin the render already there.
            av.D = av.Dfrom = target;
            speed = speedTarget = juce::jlimit (0.25, 4.0, (double) ds / target);
        }
        if (eff == chCut && std::abs (target - av.D) > 0.5)
        { av.Dfrom = av.D; av.D = target; av.xf = autoMode ? autoXf : xfLen; }
        if (eff == chSpill && std::abs (target - av.D) > 0.03 * av.D)
            startSpillVoice (target);
        if (eff == chPitch) speedTarget = juce::jlimit (0.25, 4.0, (double) ds / target);
        const double gA = autoMode ? autoA : glideA;

        const bool stereo = buf.getNumChannels() >= 2;
        const bool ping = stereo && mode != 0;
        const float width = (mode == 1) ? 1.0f : 0.35f;
        auto* d0 = buf.getWritePointer (0);
        auto* d1 = stereo ? buf.getWritePointer (1) : nullptr;

        // anti-alias corner for varispeed (per block, from the target speed)
        const double aaG = std::tan (pi * juce::jlimit (20.0, sr * 0.45, sr * 0.45 * juce::jmin (1.0, 1.0 / juce::jmax (0.25, speed))) / sr);
        const double aaWG = std::tan (pi * juce::jlimit (20.0, sr * 0.45, sr * 0.45 * juce::jmin (1.0, speed)) / sr);

        for (int n = start; n < start + num; ++n)
        {
            const float x0 = d0[n], x1 = stereo ? d1[n] : 0.0f;
            float wet0 = 0.0f, wet1 = 0.0f;
            const float sg = send.next();
            const float s0 = x0 * sg, s1 = x1 * sg;                       // what goes into the line
            const float monoIn = (s0 + s1) * 0.5f;

            if (eff == chPitch)
            {
                // ---- varispeed tape: read (ds tape-samples behind), then record at the new speed
                speed += speedA * (speedTarget - speed);
                auto& vo = v[0];
                const double rp = tapeW + speed - (double) ds;
                float rL = tapeRead (vo.L, rp), rR = stereo ? tapeRead (vo.R, rp) : 0.0f;
                if (speed > 1.001) { rL = lp2 (rL, aaG, aaR[0], aaR[1]); if (stereo) rR = lp2 (rR, aaG, aaR[2], aaR[3]); }
                float wL, wR;
                if (! ping)
                {
                    const float fL = (float) svf (rL, vo.l1L, vo.l2L, vo.h1L, vo.h2L);
                    wet0 = fL; wL = std::tanh (s0 + fL * fb);
                    float fR = 0.0f;
                    if (stereo) { fR = (float) svf (rR, vo.l1R, vo.l2R, vo.h1R, vo.h2R); wet1 = fR; }
                    wR = std::tanh (s1 + fR * fb);
                }
                else
                {
                    const float fL = (float) svf (rL, vo.l1L, vo.l2L, vo.h1L, vo.h2L);
                    const float fR = (float) svf (rR, vo.l1R, vo.l2R, vo.h1R, vo.h2R);
                    wL = std::tanh (monoIn + fR * fb);
                    wR = std::tanh (fL * fb);
                    wet0 = fL * (0.5f + 0.5f * width) + fR * (0.5f - 0.5f * width);
                    wet1 = fR * (0.5f + 0.5f * width) + fL * (0.5f - 0.5f * width);
                }
                if (speed < 0.999) { wL = lp2 (wL, aaWG, aaW[0], aaW[1]); wR = lp2 (wR, aaWG, aaW[2], aaW[3]); }
                // write every tape cell the head passes this sample, interpolating the input
                const double newW = tapeW + speed;
                for (double k = std::floor (tapeW) + 1.0; k <= newW; k += 1.0)
                {
                    const float fr = (float) ((k - tapeW) / speed);
                    int ki = (int) std::fmod (k, (double) cap);
                    vo.L[(size_t) ki] = lastWL + fr * (wL - lastWL);
                    vo.R[(size_t) ki] = lastWR + fr * (wR - lastWR);
                }
                lastWL = wL; lastWR = wR;
                tapeW = newW;
                if (tapeW >= cap * 64.0) tapeW -= cap * 32.0;           // keep it small; cap-aligned
            }
            else
            {
                for (int i = 0; i < kVoices; ++i)
                {
                    auto& vo = v[i];
                    if (! vo.used) continue;
                    if (eff == chTape) vo.D += gA * (target - vo.D);
                    const float in = vo.in;
                    if (! ping)
                    {
                        const float fL = (float) svf (readVoice (vo, vo.L), vo.l1L, vo.l2L, vo.h1L, vo.h2L);
                        wet0 += fL;
                        vo.L[(size_t) wp] = std::tanh (s0 * in + fL * fb);
                        if (stereo)
                        {
                            const float fR = (float) svf (readVoice (vo, vo.R), vo.l1R, vo.l2R, vo.h1R, vo.h2R);
                            wet1 += fR;
                            vo.R[(size_t) wp] = std::tanh (s1 * in + fR * fb);
                        }
                    }
                    else
                    {
                        const float fL = (float) svf (readVoice (vo, vo.L), vo.l1L, vo.l2L, vo.h1L, vo.h2L);
                        const float fR = (float) svf (readVoice (vo, vo.R), vo.l1R, vo.l2R, vo.h1R, vo.h2R);
                        vo.L[(size_t) wp] = std::tanh (monoIn * in + fR * fb);
                        vo.R[(size_t) wp] = std::tanh (fL * fb);
                        wet0 += fL * (0.5f + 0.5f * width) + fR * (0.5f - 0.5f * width);
                        wet1 += fR * (0.5f + 0.5f * width) + fL * (0.5f - 0.5f * width);
                    }
                    if (vo.xf > 0) --vo.xf;
                    if (vo.inStep != 0.0f)
                    {
                        vo.in = juce::jlimit (0.0f, 1.0f, vo.in + vo.inStep);
                        if (vo.in <= 0.0f || vo.in >= 1.0f) vo.inStep = 0.0f;
                    }
                    if (vo.fresh < (1LL << 60)) ++vo.fresh;
                }
                wp = (wp + 1) % cap;
            }

            d0[n] = x0 * (1.0f - mix) + wet0 * mix;
            if (stereo) d1[n] = x1 * (1.0f - mix) + wet1 * mix;
            ++clock;
        }
    }
};

// Feed-forward compressor: peak detector -> dB gain reduction with attack/release + gentle
// auto makeup. Per-channel detection (fine for one-shots; no stereo-image concern worth linking).
struct CompressionProc : Proc
{
    double sr = 44100.0;
    float envDb[2] = {0,0};
    float grBlockDb = 0.0f;     // peak gain reduction over the last block (for the GR meter)
    void prepare (double s, double, const std::vector<float>&) override { sr = s; envDb[0]=envDb[1]=0.0f; grBlockDb=0.0f; }
    float lastGrDb() const override { return grBlockDb; }
    void process (juce::AudioBuffer<float>& buf, int start, int num, const std::vector<float>& p) override
    {
        const float thr = juce::jlimit (0.0f, 1.0f, p[0]);
        const float rat = juce::jlimit (0.0f, 1.0f, p[1]);
        const float atk = juce::jlimit (0.0f, 1.0f, p.size() > 2 ? p[2] : 0.3f);
        const float rel = juce::jlimit (0.0f, 1.0f, p.size() > 3 ? p[3] : 0.5f);
        const float mk  = juce::jlimit (0.0f, 1.0f, p.size() > 4 ? p[4] : 0.25f);
        const double thrDb  = -48.0 * (1.0 - thr);                      // thr=1 -> 0 dB (none), thr=0 -> -48 dB
        const double ratio  = compRatio (rat);                          // 1:1 .. 20:1, notched
        const double atkSec = 0.0001 * std::pow (1000.0, (double) atk); // 0.1 .. 100 ms
        const double relSec = 0.01   * std::pow (100.0,  (double) rel); // 10 .. 1000 ms
        const double aA = 1.0 - std::exp (-1.0 / (atkSec * sr));
        const double aR = 1.0 - std::exp (-1.0 / (relSec * sr));
        const float  makeup = (float) std::pow (10.0, (mk * 24.0) / 20.0);   // user makeup: 0 .. +24 dB
        const float  inGain = (float) juce::Decibels::decibelsToGain (compInputDb (p.size() > 5 ? p[5] : 0.5f));   // before detection
        float grPeak = 0.0f;
        for (int ch = 0; ch < buf.getNumChannels() && ch < 2; ++ch)
        {
            auto* d = buf.getWritePointer (ch);
            double E = envDb[ch];
            for (int n = start; n < start + num; ++n)
            {
                const float x = d[n] * inGain;
                const double lvlDb = 20.0 * std::log10 (juce::jmax (1.0e-6f, std::abs (x)));
                const double grTarget = (lvlDb > thrDb) ? (lvlDb - thrDb) * (1.0 - 1.0 / ratio) : 0.0;
                E += ((grTarget > E) ? aA : aR) * (grTarget - E);
                grPeak = juce::jmax (grPeak, (float) E);
                d[n] = (float) (x * std::pow (10.0, -E / 20.0)) * makeup;   // makeup is the final stage
            }
            envDb[ch] = (float) E;
        }
        grBlockDb = grPeak;
    }
};

// Reverb via JUCE's Freeverb. size -> room, decay -> (less) damping, mix -> wet/dry.
struct ReverbProc : Proc
{
    juce::Reverb rev;
    // Send below 100%: the input is copied, the copy scaled by the (smoothed) send and reverberated
    // wet-only, then mixed with the dry at Mix - so the tail already in the reverb rings on when
    // the send drops. At 100% it runs in place exactly as it always has.
    SendGain send;
    bool viaSend = false;
    std::vector<float> tL, tR;
    void prepare (double s, double, const std::vector<float>&) override
    {
        rev.setSampleRate (s); rev.reset();
        send.prepare (s); viaSend = false;
        tL.assign (256, 0.0f); tR.assign (256, 0.0f);
    }
    void process (juce::AudioBuffer<float>& buf, int start, int num, const std::vector<float>& p) override
    {
        const float size  = juce::jlimit (0.0f, 1.0f, p[0]);
        const float decay = juce::jlimit (0.0f, 1.0f, p.size() > 1 ? p[1] : 0.5f);
        const float mix   = juce::jlimit (0.0f, 1.0f, p.size() > 2 ? p[2] : 0.28f);
        send.set (p, 3);
        if (! send.unity()) viaSend = true;            // once moved, stay on the send path (no switch clicks)
        juce::Reverb::Parameters rp;
        rp.roomSize   = 0.3f + size * 0.7f;
        rp.damping    = juce::jlimit (0.0f, 1.0f, 1.0f - decay * 0.9f);
        rp.wetLevel   = mix;
        rp.dryLevel   = viaSend ? 0.0f : 1.0f - mix;
        rp.width      = 1.0f;
        rp.freezeMode = 0.0f;
        rev.setParameters (rp);
        const bool stereo = buf.getNumChannels() >= 2;
        if (! viaSend)
        {
            if (stereo) rev.processStereo (buf.getWritePointer (0) + start, buf.getWritePointer (1) + start, num);
            else        rev.processMono (buf.getWritePointer (0) + start, num);
            return;
        }
        if ((int) tL.size() < num) { tL.resize ((size_t) num); tR.resize ((size_t) num); }
        auto* d0 = buf.getWritePointer (0) + start;
        auto* d1 = stereo ? buf.getWritePointer (1) + start : nullptr;
        for (int n = 0; n < num; ++n)
        {
            const float sg = send.next();
            tL[(size_t) n] = d0[n] * sg;
            tR[(size_t) n] = stereo ? d1[n] * sg : 0.0f;
        }
        if (stereo) rev.processStereo (tL.data(), tR.data(), num);
        else        rev.processMono (tL.data(), num);
        for (int n = 0; n < num; ++n)
        {
            d0[n] = d0[n] * (1.0f - mix) + tL[(size_t) n];
            if (stereo) d1[n] = d1[n] * (1.0f - mix) + tR[(size_t) n];
        }
    }
};

// Brickwall-ish limiter: linked (max of channels) peak, instant attack, smoothed release, hard clamp.
struct LimiterProc : Proc
{
    double sr = 44100.0;
    float g = 1.0f;
    float grBlockDb = 0.0f;     // peak gain reduction over the last block (for the GR meter)
    void prepare (double s, double, const std::vector<float>&) override { sr = s; g = 1.0f; grBlockDb = 0.0f; }
    float lastGrDb() const override { return grBlockDb; }
    void process (juce::AudioBuffer<float>& buf, int start, int num, const std::vector<float>& p) override
    {
        const float ceilDb = (juce::jlimit (0.0f, 1.0f, p[0]) - 1.0f) * 18.0f; // -18 .. 0 dBFS
        const float ceil   = (float) std::pow (10.0, ceilDb / 20.0);
        const float rel  = juce::jlimit (0.0f, 1.0f, p.size() > 1 ? p[1] : 0.4f);
        const float mk   = juce::jlimit (0.0f, 1.0f, p.size() > 2 ? p[2] : 0.0f);
        const double relSec = 0.005 * std::pow (200.0, (double) rel);         // 5 .. 1000 ms
        const float aR = (float) (1.0 - std::exp (-1.0 / (relSec * sr)));
        const float makeup = (float) std::pow (10.0, (mk * 24.0) / 20.0);     // user makeup: 0 .. +24 dB (final trim)
        auto* dL = buf.getWritePointer (0);
        auto* dR = buf.getNumChannels() > 1 ? buf.getWritePointer (1) : nullptr;
        float grPeak = 0.0f;
        for (int n = start; n < start + num; ++n)
        {
            const float peak = dR ? juce::jmax (std::abs (dL[n]), std::abs (dR[n])) : std::abs (dL[n]);
            const float target = (peak > ceil) ? ceil / peak : 1.0f;
            if (target < g) g = target;                  // instant attack
            else            g += aR * (target - g);      // release
            grPeak = juce::jmax (grPeak, -20.0f * std::log10 (juce::jmax (1.0e-6f, g)));
            dL[n] = juce::jlimit (-ceil, ceil, dL[n] * g) * makeup;
            if (dR) dR[n] = juce::jlimit (-ceil, ceil, dR[n] * g) * makeup;
        }
        grBlockDb = grPeak;
    }
};

// Equal-power auto-panner (needs stereo). rate -> LFO Hz, depth -> sweep, phase -> LFO offset.
struct AutopanProc : Proc
{
    double sr = 44100.0, phase = 0.0;
    void prepare (double s, double, const std::vector<float>&) override { sr = s; phase = 0.0; }
    void process (juce::AudioBuffer<float>& buf, int start, int num, const std::vector<float>& p) override
    {
        if (buf.getNumChannels() < 2) return;
        const float rate  = juce::jlimit (0.0f, 1.0f, p[0]);
        const float depth = juce::jlimit (0.0f, 1.0f, p.size() > 1 ? p[1] : 0.45f);
        const float ph    = juce::jlimit (0.0f, 1.0f, p.size() > 2 ? p[2] : 0.0f);
        const double rateHz = 0.05 * std::pow (200.0, (double) rate);    // 0.05 .. 10 Hz
        const double inc = juce::MathConstants<double>::twoPi * rateHz / sr;
        const double off = juce::MathConstants<double>::twoPi * (double) ph;
        const double halfPi = juce::MathConstants<double>::halfPi;
        auto* dL = buf.getWritePointer (0);
        auto* dR = buf.getWritePointer (1);
        for (int n = start; n < start + num; ++n)
        {
            const double pan = 0.5 + 0.5 * depth * std::sin (phase + off);   // 0..1
            dL[n] *= (float) (std::cos (pan * halfPi) * 1.4142135623730951);  // *sqrt2 -> unity at centre
            dR[n] *= (float) (std::sin (pan * halfPi) * 1.4142135623730951);
            phase += inc;
            if (phase > juce::MathConstants<double>::twoPi) phase -= juce::MathConstants<double>::twoPi;
        }
    }
};

// Tempo ducker: a "sidechain" dip on every beat / 2 beats / bar / 2 bars from the start of the
// sample, held down for Hold, then a slew back up over Release. The dip is ramped in over 6 ms *before* each hit
// (the grid is known, so this is free lookahead) so the hit lands fully ducked and never clicks.
struct DuckerProc : Proc
{
    double sr = 44100.0, beatSec = 0.5;
    long long clock = 0;
    void prepare (double s, double tempo, const std::vector<float>&) override
    {
        sr = s; beatSec = 60.0 / juce::jmax (1.0, tempo); clock = 0;
    }
    void process (juce::AudioBuffer<float>& buf, int start, int num, const std::vector<float>& p) override
    {
        const float  depth  = p.empty() ? 0.7f : p[0];
        const double floorG = sa::duckerGain (0.0, depth, 0.0, 1.0);
        const double hold   = sa::duckerHoldSeconds (p.size() > 1 ? p[1] : 0.3f) * sr;
        const double relS   = sa::duckerReleaseSeconds (p.size() > 2 ? p[2] : 0.45f) * sr;
        const double every  = sa::duckerEveryBeats (p.size() > 3 ? p[3] : 0.0f) * beatSec * sr;
        const double att    = 0.006 * sr;
        const int nch = juce::jmin (2, buf.getNumChannels());
        for (int n = start; n < start + num; ++n, ++clock)
        {
            const double t = std::fmod ((double) clock, every);               // since the last hit
            double g = sa::duckerGain (t / sr, depth, hold / sr, relS / sr);   // hold down, then slew back up
            const double toNext = every - t;
            if (toNext < att)                                                 // fade into the next hit
            {
                const double f = 0.5 - 0.5 * std::cos (juce::MathConstants<double>::pi * (1.0 - toNext / att));
                g += (floorG - g) * f;
            }
            for (int ch = 0; ch < nch; ++ch) buf.getWritePointer (ch)[n] *= (float) g;
        }
    }
};

// Mod FX: one modulated delay line per channel. Chorus (7-30 ms, gentle sweep), Flange (0.3-6 ms,
// strong feedback for the comb sweep) and Delay (40-300 ms slapback / doubler with a slight wobble
// and a darker feedback). The right channel's sweep runs a quarter-cycle ahead for width. Base time
// is smoothed (~10 ms) so the LFO / transformers can move it without zipper noise. Throws gate what
// goes IN to the line; the dry sound is never touched.
struct ModProc : Proc
{
    double sr = 44100.0, phase = 0.0, baseS = -1.0, smA = 0.0, toneA = 0.0;
    int cap = 2, wp = 0;
    std::vector<float> line[2];
    float lpz[2] = { 0, 0 };
    SendGain send;
    void prepare (double s, double, const std::vector<float>&) override
    {
        sr = s; phase = 0.0; baseS = -1.0; wp = 0; lpz[0] = lpz[1] = 0.0f;
        cap = (int) std::ceil (0.32 * sr) + 4;                 // 300 ms + sweep
        for (auto& l : line) l.assign ((size_t) cap, 0.0f);
        smA   = 1.0 - std::exp (-1.0 / (0.010 * sr));
        toneA = 1.0 - std::exp (-2.0 * juce::MathConstants<double>::pi * 4500.0 / sr);
        send.prepare (sr);
    }

    float tap (const std::vector<float>& l, double d) const
    {
        double rp = (double) wp - d;
        while (rp < 0.0) rp += cap;
        const int i0 = (int) rp;
        const float fr = (float) (rp - i0);
        const float a = l[(size_t) (i0 % cap)], b = l[(size_t) ((i0 + 1) % cap)];
        return a + fr * (b - a);
    }

    void process (juce::AudioBuffer<float>& buf, int start, int num, const std::vector<float>& p) override
    {
        const int mode = (int) std::round (p.size() > 5 ? p[5] : 0.0f);
        const double rate  = sa::modRateHz (mode, p[0]);
        const double depth = sa::modDepthMs (mode, p.size() > 1 ? p[1] : 0.5f) * 0.001 * sr;
        const double baseT = sa::modTimeMs (mode, p.size() > 2 ? p[2] : 0.4f) * 0.001 * sr;
        const float  fb    = (float) sa::modFeedback (mode, p.size() > 3 ? p[3] : 0.25f);
        send.set (p, 6);
        const float  mix   = juce::jlimit (0.0f, 1.0f, p.size() > 4 ? p[4] : 0.5f);
        if (baseS < 0.0) baseS = baseT;
        const int nch = juce::jmin (2, buf.getNumChannels());
        const double inc = rate / sr, twoPi = juce::MathConstants<double>::twoPi;
        for (int n = start; n < start + num; ++n)
        {
            baseS += smA * (baseT - baseS);
            const float sg = send.next();
            for (int ch = 0; ch < nch; ++ch)
            {
                auto* d = buf.getWritePointer (ch);
                const double sw = 0.5 + 0.5 * std::sin (twoPi * (phase + 0.25 * ch));
                const double dl = juce::jlimit (1.0, (double) cap - 2.0, baseS + depth * sw);
                float wet = tap (line[ch], dl);
                if (mode == kModDelay) { lpz[ch] += (float) toneA * (wet - lpz[ch]); wet = lpz[ch]; }   // darker repeats
                const float x = d[n];
                line[ch][(size_t) wp] = std::tanh (x * sg + wet * fb);
                d[n] = x * (1.0f - mix) + wet * mix;
            }
            wp = (wp + 1) % cap;
            phase += inc;
            if (phase >= 1.0) phase -= 1.0;
        }
    }
};

std::unique_ptr<Proc> makeProc (sa::FxType t)
{
    switch (t)
    {
        case sa::FxType::Filter:      return std::make_unique<FilterProc>();
        case sa::FxType::Distortion:  return std::make_unique<DistortionProc>();
        case sa::FxType::Bitcrush:    return std::make_unique<BitcrushProc>();
        case sa::FxType::Delay:       return std::make_unique<DelayProc>();
        case sa::FxType::Compression: return std::make_unique<CompressionProc>();
        case sa::FxType::Reverb:      return std::make_unique<ReverbProc>();
        case sa::FxType::Limiter:     return std::make_unique<LimiterProc>();
        case sa::FxType::Autopan:     return std::make_unique<AutopanProc>();
        case sa::FxType::Ducker:      return std::make_unique<DuckerProc>();
        case sa::FxType::Mod:         return std::make_unique<ModProc>();
        default: return nullptr;
    }
}
} // namespace

void FxRack::process (juce::AudioBuffer<float>& buffer, double sampleRate, double tempoBpm,
                      const FxModulation& mod, const FxMeterSink* meter) const
{
    // Build the active chain (in order) with fresh, prepared processors.
    struct Entry { int slot; std::unique_ptr<Proc> proc; };
    std::vector<Entry> chain;
    int lfoSlot = -1;                                             // the LFO layer, if on
    int throwsSlot = -1;                                          // the Throws unit, if on
    for (int i = 0; i < kNumSlots; ++i)
    {
        const auto& s = slotArray[i];
        if (s.type == FxType::Lfo)    { if (s.on) lfoSlot = i; continue; }      // makes no sound itself
        if (s.type == FxType::Throws) { if (s.on) throwsSlot = i; continue; }   // nor does this
        if (! s.on || ! fxInfo (s.type).implemented) continue;
        if (auto pr = makeProc (s.type))
        {
            pr->prepare (sampleRate, tempoBpm, s.params);
            chain.push_back ({ i, std::move (pr) });
        }
    }
    lfo::Block lfoBlock;
    lfoBlock.prepare (sampleRate, tempoBpm);

    // A slot's params for this block: knob + transformers (clamped; discrete params left as-is).
    auto effective = [&] (int slot, int start)
    {
        const auto& info = fxInfo (slotArray[slot].type);
        std::vector<float> ep = slotArray[slot].params;
        for (int pi = 0; pi < (int) ep.size(); ++pi)
        {
            if (pi < (int) info.params.size() && info.params[pi].isSeg()) continue;
            const float add = mod.paramAdd ? mod.paramAdd (slot, pi, start) : 0.0f;
            ep[pi] = juce::jlimit (0.0f, 1.0f, ep[pi] + add);
        }
        return ep;
    };

    const int N = buffer.getNumSamples();
    for (int start = 0; start < N; start += kBlock)
    {
        const int num = juce::jmin (kBlock, N - start);

        if (mod.preGain) { const float gp = mod.preGain (start); if (gp != 1.0f) buffer.applyGain (start, num, gp); }

        // The LFO for this block (transformers may move its rate / depth too).
        float lfoOff = 0.0f;
        lfo::Target lfoTgt;
        if (lfoSlot >= 0)
        {
            const auto lp = effective (lfoSlot, start);
            lfoOff = lfoBlock.offset (lp);
            lfoTgt = lfo::target (lp);
            lfoBlock.advance (lp, num);
        }

        // Throws: this block's Send for its Delay / Reverb / Mod FX (by 1/16 step of the bar).
        float throwSend = 1.0f;
        FxType throwTo = FxType::Delay;
        if (throwsSlot >= 0)
        {
            const auto tp = effective (throwsSlot, start);
            throwTo = throws::targetType (tp);
            throwSend = throws::sendFor (tp, throws::stepAt (start, sampleRate, tempoBpm));
        }

        for (auto& e : chain)
        {
            std::vector<float> ep = effective (e.slot, start);    // effective (modulated) params for this block
            if (throwsSlot >= 0 && slotArray[e.slot].type == throwTo)   // Throws plays the effect's Send
            {
                const int sp = throws::sendParam (throwTo);
                if (juce::isPositiveAndBelow (sp, (int) ep.size())) ep[(size_t) sp] = throwSend;
            }
            if (lfoOff != 0.0f && slotArray[e.slot].type == lfoTgt.type && juce::isPositiveAndBelow (lfoTgt.param, (int) ep.size()))
                ep[(size_t) lfoTgt.param] += lfoOff;               // unclamped: the proc clamps / maps it
            e.proc->process (buffer, start, num, ep);

            if (meter && meter->capture)   // post-effect output peak + this effect's gain reduction
            {
                float outPeak = 0.0f;
                for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                {
                    const auto* d = buffer.getReadPointer (ch);
                    for (int n = start; n < start + num; ++n) outPeak = juce::jmax (outPeak, std::abs (d[n]));
                }
                meter->capture (e.slot, start, outPeak, e.proc->lastGrDb());
            }
        }

        if (mod.postGain) { const float gp = mod.postGain (start); if (gp != 1.0f) buffer.applyGain (start, num, gp); }
    }
}
}
