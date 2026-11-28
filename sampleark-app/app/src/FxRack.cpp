#include "FxRack.h"
#include "FxLfo.h"
#include <cmath>
#include <memory>

namespace sa
{
const FxInfo& fxInfo (FxType t)
{
    static const FxInfo infos[] = {
        { "Distortion",  {{"drive","Drive",0.55f},{"tone","Tone",0.5f},{"mix","Mix",0.7f}}, true },
        { "Bitcrush",    {{"bits","Bits",0.45f},{"rate","Rate",0.5f},{"mix","Mix",0.6f}}, true },
        { "Compression", {{"thr","Thresh",0.45f},{"ratio","Ratio",0.5f},{"atk","Attack",0.3f},{"rel","Release",0.5f},{"makeup","Makeup",0.25f}}, true },
        lfo::withLfo ({ "Delay", {{"time","Time",0.4f},{"fb","Feedbk",0.45f},{"lp","LP",0.7f},{"hp","HP",0.15f},{"mix","Mix",0.3f},{"sync","Sync",0.0f,{"Free","1/4","1/8","1/8.","1/16"}},{"mode","Mode",0.0f,{"Mono","Ping","Mid"}},
                                  {"change","Change",0.0f,{"Auto","Cut","Tape","Pitch","Spill"}},{"slew","Slew",0.05f}}, true },
                      { 0, 1, 2, 3, 4 }),   // LFO -> Time / Feedbk / LP / HP / Mix (Slew only acts
                                             // while Time moves, so it isn't an LFO target)
        { "Reverb",      {{"size","Size",0.6f},{"decay","Decay",0.5f},{"mix","Mix",0.28f}}, true },
        { "Filter",      {{"cut","Cutoff",0.66f},{"res","Reso",0.42f},{"env","Env",0.0f},{"type","Type",0.0f,{"LP","BP","HP"}},{"mix","Mix",1.0f}}, true },
        { "Limiter",     {{"ceil","Ceiling",0.85f},{"rel","Release",0.4f},{"makeup","Makeup",0.0f}}, true },
        { "Autopan",     {{"rate","Rate",0.5f},{"depth","Depth",0.45f},{"phase","Phase",0.0f}}, true },
    };
    return infos[(int) t];
}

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
    slotArray[0] = FxSlot (FxType::Distortion,  true);
    slotArray[1] = FxSlot (FxType::Bitcrush,    true);
    slotArray[2] = FxSlot (FxType::Compression, false);
    slotArray[3] = FxSlot (FxType::Delay,       true);
    slotArray[4] = FxSlot (FxType::Reverb,      true);
    slotArray[5] = FxSlot (FxType::Filter,      true);
    slotArray[6] = FxSlot (FxType::Limiter,     true);
    slotArray[7] = FxSlot (FxType::Autopan,     false);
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
    void prepare (double, double, const std::vector<float>&) override { y[0]=y[1]=0.0f; }
    void process (juce::AudioBuffer<float>& buf, int start, int num, const std::vector<float>& p) override
    {
        const float drive = juce::jlimit (0.0f, 1.0f, p[0]);
        const float tone  = juce::jlimit (0.0f, 1.0f, p[1]);
        const float mix   = juce::jlimit (0.0f, 1.0f, p[2]);
        const double k = 1.0 + drive * 24.0, nk = std::tanh (k);
        const float a = 0.05f + tone * 0.95f;
        for (int ch = 0; ch < buf.getNumChannels() && ch < 2; ++ch)
        {
            auto* d = buf.getWritePointer (ch);
            float Y = y[ch];
            for (int n = start; n < start + num; ++n)
            {
                const float x = d[n];
                const float wet = (float) (std::tanh (x * k) / nk);
                Y += a * (wet - Y);
                d[n] = x * (1.0f - mix) + Y * mix;
            }
            y[ch] = Y;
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
            const float monoIn = (x0 + x1) * 0.5f;
            float wet0 = 0.0f, wet1 = 0.0f;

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
                    wet0 = fL; wL = std::tanh (x0 + fL * fb);
                    float fR = 0.0f;
                    if (stereo) { fR = (float) svf (rR, vo.l1R, vo.l2R, vo.h1R, vo.h2R); wet1 = fR; }
                    wR = std::tanh (x1 + fR * fb);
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
                        vo.L[(size_t) wp] = std::tanh (x0 * in + fL * fb);
                        if (stereo)
                        {
                            const float fR = (float) svf (readVoice (vo, vo.R), vo.l1R, vo.l2R, vo.h1R, vo.h2R);
                            wet1 += fR;
                            vo.R[(size_t) wp] = std::tanh (x1 * in + fR * fb);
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
        float grPeak = 0.0f;
        for (int ch = 0; ch < buf.getNumChannels() && ch < 2; ++ch)
        {
            auto* d = buf.getWritePointer (ch);
            double E = envDb[ch];
            for (int n = start; n < start + num; ++n)
            {
                const float x = d[n];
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
    void prepare (double s, double, const std::vector<float>&) override { rev.setSampleRate (s); rev.reset(); }
    void process (juce::AudioBuffer<float>& buf, int start, int num, const std::vector<float>& p) override
    {
        const float size  = juce::jlimit (0.0f, 1.0f, p[0]);
        const float decay = juce::jlimit (0.0f, 1.0f, p.size() > 1 ? p[1] : 0.5f);
        const float mix   = juce::jlimit (0.0f, 1.0f, p.size() > 2 ? p[2] : 0.28f);
        juce::Reverb::Parameters rp;
        rp.roomSize   = 0.3f + size * 0.7f;
        rp.damping    = juce::jlimit (0.0f, 1.0f, 1.0f - decay * 0.9f);
        rp.wetLevel   = mix;
        rp.dryLevel   = 1.0f - mix;
        rp.width      = 1.0f;
        rp.freezeMode = 0.0f;
        rev.setParameters (rp);
        if (buf.getNumChannels() >= 2)
            rev.processStereo (buf.getWritePointer (0) + start, buf.getWritePointer (1) + start, num);
        else
            rev.processMono (buf.getWritePointer (0) + start, num);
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
        default: return nullptr;
    }
}
} // namespace

void FxRack::process (juce::AudioBuffer<float>& buffer, double sampleRate, double tempoBpm,
                      const FxModulation& mod, const FxMeterSink* meter) const
{
    // Build the active chain (in order) with fresh, prepared processors.
    struct Entry { int slot; std::unique_ptr<Proc> proc; lfo::Block lfo; };
    std::vector<Entry> chain;
    for (int i = 0; i < kNumSlots; ++i)
    {
        const auto& s = slotArray[i];
        if (! s.on || ! fxInfo (s.type).implemented) continue;
        if (auto pr = makeProc (s.type))
        {
            pr->prepare (sampleRate, tempoBpm, s.params);
            Entry e { i, std::move (pr), {} };
            e.lfo.prepare (fxInfo (s.type), sampleRate, tempoBpm, i);
            chain.push_back (std::move (e));
        }
    }

    const int N = buffer.getNumSamples();
    for (int start = 0; start < N; start += kBlock)
    {
        const int num = juce::jmin (kBlock, N - start);

        if (mod.preGain) { const float gp = mod.preGain (start); if (gp != 1.0f) buffer.applyGain (start, num, gp); }

        for (auto& e : chain)
        {
            const auto& info = fxInfo (slotArray[e.slot].type);
            std::vector<float> ep = slotArray[e.slot].params;     // effective (modulated) params for this block
            for (int pi = 0; pi < (int) ep.size(); ++pi)
            {
                if (pi < (int) info.params.size() && info.params[pi].isSeg()) continue;   // discrete: leave as-is
                const float add = mod.paramAdd ? mod.paramAdd (e.slot, pi, start) : 0.0f;
                ep[pi] = juce::jlimit (0.0f, 1.0f, ep[pi] + add);
            }
            e.lfo.apply (ep, num);                                 // assignable LFO (no-op if none / depth 0)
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
