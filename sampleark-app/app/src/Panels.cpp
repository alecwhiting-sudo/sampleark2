#include "Panels.h"
#include "Theme.h"
#include "AudioEngine.h"
#include "Variations.h"
#include "FxLfo.h"
#include <cmath>

using namespace sa::theme;
using juce::Colour;
using juce::Graphics;
using juce::Rectangle;
using juce::String;
using juce::Justification;

namespace
{
// ---- shared drawing helpers ----

void drawPanel (Graphics& g, Rectangle<float> r, Colour fill, Colour border,
                float radius = (float) dim::panelRadius)
{
    g.setColour (fill);
    g.fillRoundedRectangle (r, radius);
    g.setColour (border);
    g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
}

// Mono uppercase section label, e.g. SOURCE / FX RACK / VARIATIONS.
void sectionLabel (Graphics& g, const String& text, Rectangle<int> r, Colour c,
                   float size = 10.0f, Justification j = Justification::centredLeft)
{
    g.setColour (c);
    g.setFont (monoFont (size, true));
    g.drawText (text.toUpperCase(), r, j);
}

// A pseudo-button: rounded plate + centred mono label. M0 has no interaction.
void pseudoButton (Graphics& g, Rectangle<float> r, const String& text,
                   Colour fill, Colour border, Colour textCol, float fontSize = 11.0f)
{
    g.setColour (fill);
    g.fillRoundedRectangle (r, (float) dim::ctrlRadius);
    if (! border.isTransparent())
    {
        g.setColour (border);
        g.drawRoundedRectangle (r.reduced (0.5f), (float) dim::ctrlRadius, 1.0f);
    }
    g.setColour (textCol);
    g.setFont (monoFont (fontSize, true));
    g.drawText (text, r, Justification::centred);
}

// Knob: dark dial with a value arc and an indicator line. value in 0..1.
void drawKnob (Graphics& g, Rectangle<float> dial, float value, bool accent)
{
    const auto cx = dial.getCentreX();
    const auto cy = dial.getCentreY();
    const auto rad = dial.getWidth() * 0.5f;

    // dial body
    g.setColour (Colour (0xff1a1916));
    g.fillEllipse (dial);
    g.setColour (Colour (0xff34322e));
    g.drawEllipse (dial.reduced (0.5f), 1.0f);

    const float a0 = juce::degreesToRadians (-135.0f);
    const float a1 = juce::degreesToRadians (135.0f);
    const float av = a0 + value * (a1 - a0);
    const float trackR = rad - 2.0f;

    // value arc
    juce::Path arc;
    arc.addCentredArc (cx, cy, trackR, trackR, 0.0f, a0, av, true);
    g.setColour (accent ? colour::accent : Colour (0xff8a847c));
    g.strokePath (arc, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved,
                                             juce::PathStrokeType::rounded));

    // indicator line
    const float ix = cx + std::sin (av) * (rad - 5.0f);
    const float iy = cy - std::cos (av) * (rad - 5.0f);
    g.setColour (colour::ink);
    g.drawLine (cx, cy, ix, iy, 2.0f);
}

// A labelled knob cell sitting on a (optionally core-tinted) plate.
void knobCell (Graphics& g, Rectangle<int> cell, int knobSize, float value,
               const String& label, bool core)
{
    auto r = cell.toFloat();
    drawPanel (g, r, core ? colour::accentTint : colour::panelAlt,
               core ? colour::accent.withAlpha (0.45f) : colour::borderSubtle);

    auto top = cell.removeFromTop (cell.getHeight() - 14);
    Rectangle<float> dial ((float) top.getCentreX() - knobSize * 0.5f,
                           (float) top.getCentreY() - knobSize * 0.5f + 2.0f,
                           (float) knobSize, (float) knobSize);
    drawKnob (g, dial, value, core);

    g.setColour (core ? colour::accent : colour::faint);
    g.setFont (monoFont (8.0f));
    g.drawText (label, cell, Justification::centred);
}

// Deterministic percussive-looking waveform (no randomness → stable across repaints).
void drawWaveform (Graphics& g, Rectangle<float> area, int nBars,
                   float startFrac, float endFrac, Colour on, Colour off, float seed = 0.0f)
{
    const float w = area.getWidth() / (float) nBars;
    const float midY = area.getCentreY();
    const float h = area.getHeight();
    for (int i = 0; i < nBars; ++i)
    {
        const float t = (float) i / (float) nBars;
        float env = std::exp (-t * 4.0f);
        if (i < 3) env *= 0.25f + 0.75f * ((float) i / 3.0f);
        const float texture = 0.45f + 0.55f * std::abs (std::sin ((i + 1) * 12.9898f + seed));
        float v = juce::jlimit (0.04f, 1.0f, env * texture);
        const float bh = juce::jmax (2.0f, v * h);
        const bool inTrim = (t >= startFrac && t <= endFrac);
        g.setColour (inTrim ? on : off);
        g.fillRect (area.getX() + i * w, midY - bh * 0.5f, juce::jmax (1.0f, w - 0.0f), bh);
    }
}

// Beat grid fitted to a lane spanning spanSeconds; downbeats (bar starts) brighter.
void drawTempoGrid (Graphics& g, Rectangle<float> w, double spanSeconds, double tempo)
{
    if (spanSeconds <= 0.0 || tempo <= 0.0) return;
    const double beat = 60.0 / tempo;
    const int n = (int) (spanSeconds / beat);
    if (n > 600) return;   // too dense to be useful
    for (int i = 1; i <= n; ++i)
    {
        const float x = w.getX() + (float) (i * beat / spanSeconds) * w.getWidth();
        const bool downbeat = (i % 4 == 0);
        g.setColour (downbeat ? Colour (0x30ffffff) : Colour (0x12ffffff));
        g.fillRect (x, w.getY(), 1.0f, w.getHeight());
    }
}

// Centred peak bars across a wave-area rect (same style for SOURCE + OUTPUT so they read alike).
void drawPeakBars (Graphics& g, juce::Rectangle<float> w, const std::vector<float>& peaks)
{
    const float midY = w.getCentreY(), h = w.getHeight();
    const int cols = (int) peaks.size();
    for (int i = 0; i < cols; ++i)
    {
        const float bh = juce::jmax (1.0f, peaks[(size_t) i] * h);
        g.fillRect (w.getX() + (float) i, midY - bh * 0.5f, 1.0f, bh);
    }
}

// Draw a transformer's shape across a wave-area rect: optional beat grid, the curve, and a
// playhead line at the current output position. Shared by the TRANSFORMERS panel and the
// SAMPLE overlay so both align with the audio. `outLen` = total output seconds.
void drawTransformerShape (Graphics& g, juce::Rectangle<float> wa, const sa::Transformer& t,
                           double outLen, double tempo, double posSec, bool playing, bool drawGrid)
{
    if (drawGrid)
    {
        const double gridSpan = (t.basis == 1)
            ? ((t.rateDiv <= 0) ? 1.0 / juce::jmax (0.01f, t.freqHz) : sa::transRateSeconds (t.rateDiv, tempo))
            : outLen;
        drawTempoGrid (g, wa, gridSpan, tempo);
    }

    juce::Path path;
    for (int i = 0; i < sa::kCurvePoints; ++i)
    {
        const float x = wa.getX() + (float) i / (float) (sa::kCurvePoints - 1) * wa.getWidth();
        const float y = wa.getBottom() - t.curve[(size_t) i] * wa.getHeight();
        if (i == 0) path.startNewSubPath (x, y); else path.lineTo (x, y);
    }
    g.setColour (t.on ? colour::accent : colour::faint);
    g.strokePath (path, juce::PathStrokeType (2.0f));

    if (outLen > 0.0)   // playhead: where playback is up to (cyclic wraps within one cycle)
    {
        double f;
        if (t.basis == 1)
        {
            const double cyc = (t.rateDiv <= 0) ? 1.0 / juce::jmax (0.01f, t.freqHz) : sa::transRateSeconds (t.rateDiv, tempo);
            const double ph = (cyc > 0.0 ? posSec / cyc : 0.0) + (double) t.phase;
            f = ph - std::floor (ph);
        }
        else f = juce::jlimit (0.0, 1.0, posSec / outLen);

        const float px = wa.getX() + (float) f * wa.getWidth();
        g.setColour (playing ? colour::accentLight2 : Colour (0x66e9e7e2));
        g.fillRect (px, wa.getY(), playing ? 1.5f : 1.0f, wa.getHeight());
    }
}

// Per-effect editor graph drawn from the slot's live parameters.
void drawFxGraph (Graphics& g, Rectangle<float> a, const sa::FxSlot& slot,
                  const std::vector<float>* paramsOverride = nullptr, double delaySeconds = -1.0,
                  double tempoBpm = 120.0)
{
    const auto& p = (paramsOverride != nullptr && paramsOverride->size() == slot.params.size())
                        ? *paramsOverride : slot.params;
    auto X = [&] (float t) { return a.getX() + t * a.getWidth(); };
    auto Y = [&] (float v) { return a.getY() + (1.0f - v) * a.getHeight(); };
    const int N = 72;
    juce::Path path;

    switch (slot.type)
    {
        case sa::FxType::Filter:
        {
            const float cut = p[0], res = p[1];
            const int ty = (int) std::round (p.size() > 3 ? p[3] : 0.0f);
            for (int i = 0; i <= N; ++i)
            {
                const float x = (float) i / N;
                float m = (ty == 0) ? (x < cut ? 1.0f : juce::jmax (0.0f, 1.0f - (x - cut) * 4.5f))
                        : (ty == 2) ? (x > cut ? 1.0f : juce::jmax (0.0f, 1.0f - (cut - x) * 4.5f))
                                    : juce::jmax (0.0f, 1.0f - std::abs (x - cut) / 0.16f);
                m += res * 0.5f * std::exp (-std::pow ((x - cut) / 0.045f, 2.0f));
                const float mix = p.size() > 4 ? p[4] : 1.0f;      // dry/wet flattens the curve toward unity
                m = 1.0f + mix * (m - 1.0f);
                m = juce::jlimit (0.0f, 1.25f, m);
                const float px = X (x), py = Y (m / 1.25f);
                if (i == 0) path.startNewSubPath (px, py); else path.lineTo (px, py);
            }
            g.setColour (colour::accent.withAlpha (0.35f));
            g.fillRect (X (cut), a.getY(), 1.0f, a.getHeight());
            g.setColour (colour::accent); g.strokePath (path, juce::PathStrokeType (2.2f));
            break;
        }
        case sa::FxType::Distortion:
        {
            const float k = 1.0f + p[0] * 9.0f;
            for (int i = 0; i <= N; ++i)
            {
                const float x = (float) i / N, inp = x * 2.0f - 1.0f;
                const float out = (float) (std::tanh (inp * k) / std::tanh (k));
                const float px = X (x), py = Y (out * 0.46f + 0.5f);
                if (i == 0) path.startNewSubPath (px, py); else path.lineTo (px, py);
            }
            g.setColour (colour::accent); g.strokePath (path, juce::PathStrokeType (2.0f));
            break;
        }
        case sa::FxType::Bitcrush:
        {
            const int lv = juce::jmax (2, (int) std::round (2 + p[0] * 12));
            const int hold = juce::jmax (1, (int) std::round ((1 - p[1]) * 6) + 1);
            for (int i = 0; i <= N; ++i)
            {
                const int si = (i / hold) * hold;
                const float raw = std::sin ((float) si / N * juce::MathConstants<float>::pi * 4.0f);
                const float q = std::round ((raw * 0.5f + 0.5f) * (lv - 1)) / (lv - 1);
                const float px = X ((float) i / N), py = Y (q * 0.8f + 0.1f);
                if (i == 0) path.startNewSubPath (px, py); else path.lineTo (px, py);
            }
            g.setColour (colour::accent); g.strokePath (path, juce::PathStrokeType (1.6f));
            break;
        }
        case sa::FxType::Delay:
        {
            // Echo spacing from the time actually sounding (synced divisions step, free glides),
            // on the Free knob's 1..1000 ms scale.
            const float tNorm = delaySeconds > 0.0 ? (float) juce::jlimit (0.0, 1.0, (delaySeconds * 1000.0 - 1.0) / 999.0) : p[0];
            const float sp = 0.09f + tNorm * 0.16f, dec = 0.5f + p[1] * 0.45f;
            float x = 0.07f, h = 0.82f;
            for (int i = 0; i < 7 && x < 0.98f; ++i)
            {
                g.setColour (i == 0 ? colour::accent : colour::accent.withAlpha (0.7f));
                g.drawLine (X (x), a.getBottom(), X (x), Y (h), i == 0 ? 2.4f : 2.0f);
                x += sp; h *= dec;
            }
            break;
        }
        case sa::FxType::Compression:
        {
            const float thr = p[0], rat = p[1];
            const double thrDb = -48.0 * (1.0 - thr), ratio = sa::compRatio (rat);
            for (int i = 0; i <= N; ++i)
            {
                const float x = (float) i / N;                       // input amplitude 0..1
                const double inDb = 20.0 * std::log10 (juce::jmax (1.0e-3f, x));
                const double outDb = inDb > thrDb ? thrDb + (inDb - thrDb) / ratio : inDb;
                const float out = (float) std::pow (10.0, outDb / 20.0);
                const float px = X (x), py = Y (out);
                if (i == 0) path.startNewSubPath (px, py); else path.lineTo (px, py);
            }
            g.setColour (colour::faint); g.drawLine (X (0), Y (0), X (1), Y (1), 0.6f);  // unity ref
            const float tx = (float) std::pow (10.0, thrDb / 20.0);
            g.setColour (colour::accent.withAlpha (0.35f)); g.fillRect (X (tx), a.getY(), 1.0f, a.getHeight());
            g.setColour (colour::accent); g.strokePath (path, juce::PathStrokeType (2.0f));
            break;
        }
        case sa::FxType::Limiter:
        {
            const float ceil = 0.2f + p[0] * 0.8f;
            for (int i = 0; i <= N; ++i)
            {
                const float x = (float) i / N, out = juce::jmin (x, ceil);
                const float px = X (x), py = Y (out);
                if (i == 0) path.startNewSubPath (px, py); else path.lineTo (px, py);
            }
            g.setColour (colour::accent.withAlpha (0.35f)); g.fillRect (a.getX(), Y (ceil), a.getWidth(), 1.0f);
            g.setColour (colour::accent); g.strokePath (path, juce::PathStrokeType (2.0f));
            break;
        }
        case sa::FxType::Reverb:
        {
            const float size = p[0], decay = p.size() > 1 ? p[1] : 0.5f;
            const float k = 5.5f - decay * 4.5f - size * 0.5f;       // slower decay = longer tail
            for (int i = 0; i <= N; ++i)
            {
                const float x = (float) i / N;
                const float env = std::exp (-x * k);
                const float px = X (x), py = Y (env);
                if (i == 0) path.startNewSubPath (px, py); else path.lineTo (px, py);
            }
            path.lineTo (X (1), Y (0)); path.lineTo (X (0), Y (0)); path.closeSubPath();
            g.setColour (colour::accent.withAlpha (0.18f)); g.fillPath (path);
            g.setColour (colour::accent); g.strokePath (path, juce::PathStrokeType (2.0f));
            break;
        }
        case sa::FxType::Mod:
        {
            // The delay time sweeping over two cycles of the internal LFO, on a 0..max-ms scale
            // for the mode (base line + sweep), so Time lifts it and Depth widens it.
            const int mode = (int) std::round (p.size() > 5 ? p[5] : 0.0f);
            const double maxMs = sa::modTimeMs (mode, 1.0f) + sa::modDepthMs (mode, 1.0f);
            const double base = sa::modTimeMs (mode, p.size() > 2 ? p[2] : 0.4f);
            const double dep  = sa::modDepthMs (mode, p.size() > 1 ? p[1] : 0.5f);
            g.setColour (colour::accent.withAlpha (0.35f));
            g.fillRect (a.getX(), Y ((float) (base / maxMs)), a.getWidth(), 1.0f);
            for (int i = 0; i <= N; ++i)
            {
                const double x = (double) i / N;
                const double ms = base + dep * (0.5 + 0.5 * std::sin (juce::MathConstants<double>::twoPi * 2.0 * x));
                const float px = X ((float) x), py = Y ((float) (ms / maxMs));
                if (i == 0) path.startNewSubPath (px, py); else path.lineTo (px, py);
            }
            g.setColour (colour::accent); g.strokePath (path, juce::PathStrokeType (2.0f));
            break;
        }
        case sa::FxType::Throws:
        {
            // One bar: the send level on each 1/16 (lit = SEND, the rest = LOW).
            for (int b = 0; b <= 4; ++b)
            {
                g.setColour (colour::faint);
                g.fillRect (X ((float) b / 4.0f), a.getY(), 1.0f, a.getHeight());
            }
            for (int st = 0; st < sa::throws::kSteps; ++st)
            {
                const float lv = sa::throws::sendFor (p, st);
                const float x0 = X ((float) st / 16.0f) + 2.0f, x1 = X ((float) (st + 1) / 16.0f) - 2.0f;
                const auto bar = juce::Rectangle<float>::leftTopRightBottom (x0, Y (lv * 0.9f), x1, a.getBottom());
                g.setColour (sa::throws::stepOn (p, st) ? colour::accent : colour::accent.withAlpha (0.25f));
                g.fillRect (bar);
            }
            break;
        }
        case sa::FxType::Lfo:
        {
            // The wave over two bars at the current tempo (or two cycles when free), scaled by depth
            // and placed by polarity around the knob line in the middle.
            const double beatSec = 60.0 / juce::jmax (1.0, tempoBpm);
            const double cyc = sa::lfo::cycleSeconds (p, tempoBpm);
            const bool synced = std::round (p[(size_t) sa::lfo::pSync]) > 0.5f;
            const double cycles = synced ? 8.0 * beatSec / cyc : 2.0;
            if (synced)
                for (int b = 0; b <= 8; ++b)                                 // beat grid, bars brighter
                {
                    g.setColour (b % 4 == 0 ? colour::faint : colour::borderSubtle);
                    g.fillRect (X ((float) b / 8.0f), a.getY(), 1.0f, a.getHeight());
                }
            g.setColour (colour::faint); g.drawLine (a.getX(), Y (0.5f), a.getRight(), Y (0.5f), 0.6f);
            const auto shape = (sa::lfo::Shape) (int) std::round (p[(size_t) sa::lfo::pShape]);
            const int pol = (int) std::round (p[(size_t) sa::lfo::pPolarity]);
            const float depth = juce::jmax (0.05f, p[(size_t) sa::lfo::pDepth]);
            const int M = juce::jmax (N, (int) a.getWidth());
            for (int i = 0; i <= M; ++i)
            {
                float v = sa::lfo::preview (shape, cycles * i / M);
                if (pol == 1) v = 0.5f * (v + 1.0f);
                if (pol == 2) v = -0.5f * (v + 1.0f);
                const float px = X ((float) i / M), py = Y (0.5f + 0.45f * depth * v);
                if (i == 0) path.startNewSubPath (px, py); else path.lineTo (px, py);
            }
            g.setColour (colour::accent); g.strokePath (path, juce::PathStrokeType (2.0f));
            break;
        }
        case sa::FxType::Ducker:
        {
            // Gain over two bars at the current tempo: a dip on each hit, slewing back up.
            const double beatSec = 60.0 / juce::jmax (1.0, tempoBpm);
            const double span = 8.0 * beatSec;
            const double every = sa::duckerEveryBeats (p.size() > 3 ? p[3] : 0.0f) * beatSec;
            const double rel = sa::duckerReleaseSeconds (p.size() > 2 ? p[2] : 0.45f);
            const double fl = sa::duckerFloorGain (p[0]);
            const double hold = sa::duckerHoldSeconds (p.size() > 1 ? p[1] : 0.3f);
            for (int b = 0; b <= 8; ++b)                                     // beat grid, bars brighter
            {
                g.setColour (b % 4 == 0 ? colour::faint : colour::borderSubtle);
                g.fillRect (X ((float) b / 8.0f), a.getY(), 1.0f, a.getHeight());
            }
            const int M = juce::jmax (N, (int) a.getWidth());
            for (int i = 0; i <= M; ++i)
            {
                const double t = std::fmod (span * i / M, every);
                const double gain = sa::duckerGain (t, p[0], hold, rel);
                const float px = X ((float) i / M), py = Y ((float) gain * 0.9f + 0.05f);
                if (i == 0) path.startNewSubPath (px, py); else path.lineTo (px, py);
            }
            g.setColour (colour::accent.withAlpha (0.35f)); g.fillRect (a.getX(), Y ((float) fl * 0.9f + 0.05f), a.getWidth(), 1.0f);
            g.setColour (colour::accent); g.strokePath (path, juce::PathStrokeType (2.0f));
            break;
        }
        case sa::FxType::Autopan:
        {
            const float rate = p[0], depth = p.size() > 1 ? p[1] : 0.45f;
            const float cycles = 1.0f + rate * 4.0f;
            for (int i = 0; i <= N; ++i)
            {
                const float x = (float) i / N;
                const float v = 0.5f + 0.5f * depth * std::sin (x * juce::MathConstants<float>::twoPi * cycles);
                const float px = X (x), py = Y (v);
                if (i == 0) path.startNewSubPath (px, py); else path.lineTo (px, py);
            }
            g.setColour (colour::faint); g.drawLine (a.getX(), Y (0.5f), a.getRight(), Y (0.5f), 0.6f);
            g.setColour (colour::accent); g.strokePath (path, juce::PathStrokeType (2.0f));
            break;
        }
        default: break;
    }
}
} // namespace

namespace sa
{
// ===================== TEMPO FIELD (M6) =====================
TempoField::TempoField()
{
    setEditable (false, true, false);           // double-click to type
    setJustificationType (Justification::centred);
    setFont (monoFont (13.0f, true));
    setColour (juce::Label::textColourId, colour::ink);
    setColour (juce::Label::textWhenEditingColourId, colour::ink);
    setColour (juce::Label::backgroundWhenEditingColourId, colour::well);
    setColour (juce::Label::outlineWhenEditingColourId, colour::accent);
    setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
    setTooltip ("Session tempo: drag or scroll (Shift = fine), double-click to type");
    setBpm (120.0);
}

void TempoField::setBpm (double b)
{
    bpm = b;
    if (! isBeingEdited()) setText (b > 0.0 ? juce::String (b, 1) : juce::String ("--"), juce::dontSendNotification);
}

void TempoField::setDragEnabled (bool b)
{
    dragEnabled = b;
    setMouseCursor (b ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::IBeamCursor);
    setTooltip (b ? "Session tempo: drag or scroll (Shift = fine), double-click to type"
                  : "The loop's original tempo (detected). Double-click to type");
}

void TempoField::mouseDown (const juce::MouseEvent& e) { dragStartBpm = bpm; juce::Label::mouseDown (e); }

void TempoField::mouseDrag (const juce::MouseEvent& e)
{
    if (! dragEnabled) return;
    const double perPx = e.mods.isShiftDown() ? 0.1 : 0.34;      // ~3 px per BPM, Shift = 0.1 / px
    const double v = std::round ((dragStartBpm - e.getDistanceFromDragStartY() * perPx) * 10.0) / 10.0;
    if (onBpm && v != bpm) onBpm (v);
}

void TempoField::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (! dragEnabled) { juce::Label::mouseWheelMove (e, w); return; }
    // Same conventions as juce::Slider: macOS "natural scrolling" arrives flagged isReversed and
    // must be flipped back (else scrolling down RAISES the tempo), and Shift+wheel on a Mac
    // arrives as horizontal scroll. A trackpad sends a stream of tiny deltas, so accumulate and
    // step once per wheel-notch's worth instead of once per event.
    float d = std::abs (w.deltaX) > std::abs (w.deltaY) ? -w.deltaX : w.deltaY;
    if (w.isReversed) d = -d;
    wheelAcc += d;
    constexpr float kNotch = 0.1f;
    int steps = 0;
    while (wheelAcc >=  kNotch) { wheelAcc -= kNotch; ++steps; }
    while (wheelAcc <= -kNotch) { wheelAcc += kNotch; --steps; }
    if (steps == 0) return;
    const double step = e.mods.isShiftDown() ? 0.1 : 1.0;
    if (onBpm) onBpm (bpm + steps * step);
}

void TempoField::textWasEdited()
{
    const double v = getText().retainCharacters ("0123456789.").getDoubleValue();
    if (v > 0.0 && onBpm) onBpm (v);
    setBpm (bpm);                                                   // engine echoes the clamped value
}

// ===================== ORIGINAL TEMPO (PITCH tab) =====================
OriginalTempo::OriginalTempo()
{
    field.setDragEnabled (false);
    field.setFont (monoFont (12.0f, true));
    field.onBpm = [this] (double v) { if (onBpm) onBpm (v); };
    addAndMakeVisible (field);
    for (auto* b : { &halfB, &dblB })
    {
        b->setFontSize (9.0f);
        b->setColours (colour::buttonNeutral2, colour::borderSubtle, colour::dim);
        addAndMakeVisible (b);
    }
    halfB.setTooltip ("Detected double-time? Halve it");
    dblB.setTooltip ("Detected half-time? Double it");
    halfB.onClick = [this] { if (onBpm && field.getText() != "--") onBpm (field.getText().getDoubleValue() * 0.5); };
    dblB.onClick  = [this] { if (onBpm && field.getText() != "--") onBpm (field.getText().getDoubleValue() * 2.0); };
}

void OriginalTempo::resized()
{
    auto r = getLocalBounds().reduced (4, 0);
    r.removeFromTop (14);                                   // caption (painted)
    auto top = r.removeFromTop (24);
    field.setBounds (top);
    r.removeFromTop (4);
    auto bot = r.removeFromTop (20);
    halfB.setBounds (bot.removeFromLeft (bot.getWidth() / 2 - 2));
    bot.removeFromLeft (4);
    dblB.setBounds (bot);
}

void OriginalTempo::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (colour::panelAlt); g.fillRoundedRectangle (r, 4.0f);
    g.setColour (colour::borderSubtle); g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.0f);
    g.setColour (colour::faint); g.setFont (monoFont (8.0f));
    g.drawText ("DETECTED BPM", getLocalBounds().removeFromTop (16), Justification::centred);
    g.setColour (juce::Colour (0xff111110));
    g.fillRoundedRectangle (field.getBounds().toFloat(), 3.0f);
}

// ===================== TARGET TEMPO (PITCH tab) =====================
TargetTempo::TargetTempo()
{
    field.setFont (monoFont (13.0f, true));
    field.setColour (juce::Label::textColourId, colour::accent);
    field.setTooltip ("Target tempo: the speed the loop plays and is written at. Double-click to type, drag or scroll to nudge");
    field.onBpm = [this] (double v) { if (onBpm) onBpm (v); };
    addAndMakeVisible (field);
    for (auto* b : { &downB, &upB })
    {
        b->setFontSize (12.0f);
        b->setColours (colour::buttonNeutral2, colour::borderSubtle, colour::dim);
        b->setRepeatSpeed (400, 70);
        addAndMakeVisible (b);
    }
    downB.onClick = [this] { if (onBpm) onBpm (std::round (current) - 1.0); };
    upB.onClick   = [this] { if (onBpm) onBpm (std::round (current) + 1.0); };
}

void TargetTempo::resized()
{
    auto r = getLocalBounds().reduced (4, 0);
    r.removeFromTop (14);                                   // caption (painted)
    field.setBounds (r.removeFromTop (24));
    r.removeFromTop (4);
    auto bot = r.removeFromTop (20);
    downB.setBounds (bot.removeFromLeft (bot.getWidth() / 2 - 2));
    bot.removeFromLeft (4);
    upB.setBounds (bot);
}

void TargetTempo::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (live ? colour::accentTint : colour::panelAlt); g.fillRoundedRectangle (r, 4.0f);
    g.setColour (live ? colour::accent.withAlpha (0.45f) : colour::borderSubtle);
    g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.0f);
    g.setColour (live ? colour::accent : colour::faint); g.setFont (monoFont (8.0f));
    g.drawText ("TARGET BPM", getLocalBounds().removeFromTop (16), Justification::centred);
    g.setColour (juce::Colour (0xff111110));
    g.fillRoundedRectangle (field.getBounds().toFloat(), 3.0f);
}

// ===================== TOP BAR =====================
TopBar::TopBar()
{
    for (auto* btn : { &tempoDown, &tempoUp })
    {
        btn->setFontSize (12.0f);
        btn->setColours (colour::buttonNeutral2, Colour (0xff3a3833), colour::dim);
        addAndMakeVisible (btn);
    }
    tempoDown.onClick = [this] { if (onTempo && engine) onTempo (std::round (engine->tempo()) - 1.0); };
    tempoUp.onClick   = [this] { if (onTempo && engine) onTempo (std::round (engine->tempo()) + 1.0); };
    tempoDown.setRepeatSpeed (400, 70);
    tempoUp.setRepeatSpeed (400, 70);
    detectB.setFontSize (9.0f);
    detectB.setColours (colour::buttonNeutral2, Colour (0xff3a3833), colour::dim);
    detectB.setTooltip ("Detect the tempo of the trimmed region. Click again for the double / half alternatives");
    detectB.onClick = [this] { if (onDetect) onDetect(); };
    addAndMakeVisible (detectB);
    tempoField.onBpm = [this] (double v) { if (onTempo) onTempo (v); };
    addAndMakeVisible (tempoField);

    playB.setColours (colour::playBg, colour::playBorder, colour::playText);
    stopB.setColours (colour::buttonNeutral, colour::border, Colour (0xffbfbcb5));
    loopB.setColours (colour::buttonNeutral, colour::border, Colour (0xffbfbcb5));
    loadB.setColours (colour::buttonNeutral2, Colour (0xff4a4640), Colour (0xff8c8980));
    loadB.setFontSize (10.5f);
    audioB.setColours (colour::buttonNeutral2, Colour (0xff4a4640), Colour (0xff8c8980));
    audioB.setFontSize (9.5f);
    prefsB.setColours (colour::buttonNeutral2, Colour (0xff4a4640), Colour (0xff8c8980));
    prefsB.setFontSize (9.5f);
    for (auto* btn : { &undoB, &redoB }) btn->setFontSize (9.0f);
    setHistory (false, false);
    undoB.onClick = [this] { if (onUndo) onUndo(); };
    redoB.onClick = [this] { if (onRedo) onRedo(); };
    for (auto* btn : { &playB, &stopB, &loopB, &loadB, &audioB, &prefsB, &undoB, &redoB }) addAndMakeVisible (btn);
    playB.onClick = [this] { if (onPlay) onPlay(); };
    stopB.onClick = [this] { if (onStop) onStop(); };
    loopB.onClick = [this] { if (onLoop) onLoop(); };
    loadB.onClick = [this] { if (onLoad) onLoad(); };
    audioB.onClick = [this] { if (onAudio) onAudio(); };
    prefsB.onClick = [this] { if (onPrefs) onPrefs(); };

    FlatButton* vb[] = { &vSample, &vTrans, &vFx, &vMut, &vVars };
    for (int i = 0; i < 5; ++i)
    {
        vb[i]->setFontSize (8.5f);
        vb[i]->onClick = [this, i] { if (onView) onView (i); };
        addAndMakeVisible (vb[i]);
    }
    vInputs.setFontSize (8.5f);
    vInputs.onClick = [this] { if (onView) onView (5); };   // zone 5; shown first in the row
    addAndMakeVisible (vInputs);

    everyBox.addItem ("Off", 1);
    everyBox.addItem ("1/4", 2);
    everyBox.addItem ("1/2", 3);
    everyBox.addItem ("Bar", 4);
    everyBox.setSelectedId (1, juce::dontSendNotification);
    everyBox.setColour (juce::ComboBox::backgroundColourId, colour::well2);
    everyBox.setColour (juce::ComboBox::textColourId, colour::ink);
    everyBox.setColour (juce::ComboBox::outlineColourId, colour::borderSubtle2);
    everyBox.setColour (juce::ComboBox::arrowColourId, colour::faint);
    everyBox.onChange = [this] { if (onEvery) onEvery (everyBox.getSelectedId()); };
    addAndMakeVisible (everyBox);
}

juce::Rectangle<int> TopBar::tempoChip() const
{
    const int btnH = 28;
    return { getWidth() - 12 - 210, (getHeight() - btnH) / 2, 210, btnH };
}

void TopBar::refresh()
{
    if (engine != nullptr) tempoField.setBpm (engine->tempo());
    detectB.setEnabled (engine != nullptr && engine->hasFile());
    const bool on = (engine != nullptr && engine->isLoopOn());
    loopB.setColours (on ? colour::accent : colour::buttonNeutral,
                      on ? colour::accentLight : colour::border,
                      on ? Colour (0xff1a1410) : Colour (0xffbfbcb5));
    repaint();
}

void TopBar::setHistory (bool canUndo, bool canRedo)
{
    auto look = [] (FlatButton& b, bool live)
    {
        b.setColours (colour::buttonNeutral2,
                      live ? Colour (0xff4a4640) : colour::borderSubtle,
                      live ? Colour (0xff8c8980) : colour::faint2);
    };
    look (undoB, canUndo);
    look (redoB, canRedo);
}

void TopBar::flashMessage (const juce::String& m)
{
    flash = m;
    flashUntil = juce::Time::getMillisecondCounter() + 1800;
    repaint();
}

void TopBar::tickFlash()
{
    if (flash.isNotEmpty() && juce::Time::getMillisecondCounter() > flashUntil)
    {
        flash.clear();
        repaint();
    }
}

void TopBar::setViewLit (int zone, bool lit)
{
    FlatButton* vb[] = { &vSample, &vTrans, &vFx, &vMut, &vVars, &vInputs };
    if (zone < 0 || zone > 5) return;
    vb[zone]->setColours (lit ? colour::accent : colour::buttonNeutral2,
                          lit ? colour::accentLight : colour::borderSubtle,
                          lit ? Colour (0xff1a1410) : colour::faint);
}

void TopBar::resized()
{
    const int btnH = 28;
    const int midY = (getHeight() - btnH) / 2;
    auto cv = [&] (Rectangle<int> a) { return a.withSizeKeepingCentre (a.getWidth(), btnH); };

    auto r = getLocalBounds().reduced (12, 0);
    playB.setBounds (cv (r.removeFromLeft (78)));
    r.removeFromLeft (9);
    stopB.setBounds (cv (r.removeFromLeft (64)));
    r.removeFromLeft (9);
    loopB.setBounds (cv (r.removeFromLeft (60)));
    r.removeFromLeft (21); // gap + divider + gap (divider drawn in paint)
    loadB.setBounds (cv (r.removeFromLeft (140)));
    r.removeFromLeft (8);
    audioB.setBounds (cv (r.removeFromLeft (56)));   // audio-interface selector
    r.removeFromLeft (4);
    prefsB.setBounds (cv (r.removeFromLeft (56)));   // preferences (folders), saved across launches
    r.removeFromLeft (8);
    undoB.setBounds (cv (r.removeFromLeft (38)));
    r.removeFromLeft (4);
    redoB.setBounds (cv (r.removeFromLeft (38)));

    // view toggles (show/hide major zones); INPUTS sits first per design
    r.removeFromLeft (12);
    vInputs.setBounds (r.removeFromLeft (56).withSizeKeepingCentre (56, 22));
    r.removeFromLeft (3);
    FlatButton* vb[] = { &vSample, &vTrans, &vFx, &vMut, &vVars };
    const int vw[] = { 44, 50, 30, 40, 44 };
    for (int i = 0; i < 5; ++i)
    {
        vb[i]->setBounds (r.removeFromLeft (vw[i]).withSizeKeepingCentre (vw[i], 22));
        r.removeFromLeft (3);
    }

    // EVERY combo sits just left of the TEMPO chip
    const int tempoX = getWidth() - 12 - 210;
    everyBox.setBounds (tempoX - 12 - 84, midY + 2, 84, 24);

    // TEMPO chip: label | - | value | + | DETECT
    auto ti = tempoChip().reduced (8, 0);
    ti.removeFromLeft (40);                                   // "TEMPO" (painted)
    detectB.setBounds (ti.removeFromRight (52).reduced (0, 4));
    ti.removeFromRight (4);
    tempoDown.setBounds (ti.removeFromLeft (20).reduced (0, 5));
    tempoUp.setBounds (ti.removeFromRight (20).reduced (0, 5));
    tempoField.setBounds (ti);
}

void TopBar::paint (Graphics& g)
{
    g.setColour (colour::panelAlt); g.fillRect (getLocalBounds());
    g.setColour (juce::Colours::black); g.fillRect (0, getHeight() - 1, getWidth(), 1);

    const int btnH = 28;
    const int midY = (getHeight() - btnH) / 2;

    // divider between LOOP and LOAD
    g.setColour (Colour (0xff3a3833));
    g.fillRect (loopB.getRight() + 10, (getHeight() - 24) / 2, 1, 24);

    // "PLAY EVERY" label left of the combo
    g.setColour (colour::faint); g.setFont (monoFont (8.5f, true));
    g.drawText ("PLAY EVERY", juce::Rectangle<int> (everyBox.getX() - 80, midY, 76, btnH),
                Justification::centredRight);

    // TEMPO chip (right): the session tempo. Controls are child components (see resized()).
    auto tempo = tempoChip().toFloat();
    drawPanel (g, tempo, colour::well2, colour::borderSubtle2, (float) dim::ctrlRadius);
    g.setColour (colour::faint); g.setFont (monoFont (9.0f, true));
    g.drawText ("TEMPO", tempo.reduced (8, 0).removeFromLeft (40), Justification::centredLeft);

    // filename chip (between the view toggles and the EVERY label) — driven by the engine
    const int chipRight = everyBox.getX() - 80 - 8;
    const int chipLeft = vVars.getRight() + 12;
    Rectangle<int> chipI (chipLeft, midY, chipRight - chipLeft, btnH);
    auto chip = chipI.toFloat();
    drawPanel (g, chip, colour::well2, colour::borderSubtle2, (float) dim::ctrlRadius);
    auto ci = chip.reduced (13, 0);
    const bool has = (engine != nullptr && engine->hasFile());
    auto fileName = [&] { return has ? engine->fileName() : juce::String ("no sample loaded"); };

    // The name is what this chip is for. When the toolbar is tight the name takes the whole chip
    // rather than being truncated to make room for the meta line — sample rate and depth are also
    // in the SAMPLE header, the filename is nowhere else. A history flash briefly takes the chip
    // over in that case, since undo feedback matters more than the name for the second it shows.
    if (ci.getWidth() < 240.0f)
    {
        if (flash.isNotEmpty())
        {
            g.setColour (colour::accent); g.setFont (monoFont (10.0f, true));
            g.drawText (flash, ci, Justification::centredLeft);
        }
        else
        {
            g.setColour (has ? colour::ink : colour::faint); g.setFont (monoFont (12.0f));
            g.drawText (fileName(), ci, Justification::centredLeft);
        }
        return;
    }

    const float nameW = juce::jlimit (90.0f, 180.0f, ci.getWidth() - 150.0f);
    g.setColour (has ? colour::ink : colour::faint); g.setFont (monoFont (12.0f));
    g.drawText (fileName(), ci.removeFromLeft (nameW), Justification::centredLeft);
    if (flash.isNotEmpty())
    {
        g.setColour (colour::accent); g.setFont (monoFont (10.0f, true));
        g.drawText (flash, ci, Justification::centredLeft);
    }
    else if (has)
    {
        const double fileSecs = engine->sampleRate() > 0.0 ? engine->lengthFrames() / engine->sampleRate() : 0.0;
        g.setColour (colour::faint); g.setFont (monoFont (10.0f));
        g.drawText (juce::String (fileSecs, 2) + "s   "
                    + juce::String (engine->sampleRate() / 1000.0, 1) + " kHz - "
                    + juce::String (engine->bitDepth()) + "b",
                    ci, Justification::centredLeft);
    }
    else
    {
        g.setColour (colour::faint2); g.setFont (monoFont (10.0f));
        g.drawText ("drop a .wav or click LOAD SAMPLE", ci, Justification::centredLeft);
    }
}

// ===================== SAMPLE (SOURCE / OUTPUT / BOTH) =====================
juce::Rectangle<int> SourcePanel::toggleBounds() const
{
    auto inner = getLocalBounds().reduced (13, 11);
    auto header = inner.removeFromTop (18);
    return header.removeFromRight (128).withSizeKeepingCentre (128, 15);
}

juce::Rectangle<int> SourcePanel::stereoToggleBounds() const
{
    auto t = toggleBounds();
    return { t.getX() - 10 - 92, t.getY(), 92, t.getHeight() };
}

juce::Rectangle<int> SourcePanel::allBounds() const
{
    auto s = stereoToggleBounds();
    return { s.getX() - 10 - 34, s.getY(), 34, s.getHeight() };
}

juce::Rectangle<int> SourcePanel::fitBounds() const
{
    auto a = allBounds();
    return { a.getX() - 4 - 34, a.getY(), 34, a.getHeight() };
}

juce::Rectangle<float> SourcePanel::fullRect (juce::Rectangle<float> w) const
{
    const double span = juce::jmax (1.0e-9, viewEnd - viewStart);
    return { w.getX() - (float) (viewStart / span) * w.getWidth(), w.getY(),
             w.getWidth() / (float) span, w.getHeight() };
}

double SourcePanel::fracAtX (juce::Rectangle<float> w, float x) const
{
    return viewStart + (double) ((x - w.getX()) / juce::jmax (1.0f, w.getWidth())) * (viewEnd - viewStart);
}

double SourcePanel::minViewSpan() const
{
    // Deepest zoom: ~32 samples across the lane — enough to put the start on a single sample.
    const auto n = engine != nullptr ? engine->lengthFrames() : 0;
    return n > 32 ? 32.0 / (double) n : 1.0;
}

void SourcePanel::setView (double start, double end)
{
    const double span = juce::jlimit (minViewSpan(), 1.0, end - start);
    start = juce::jlimit (0.0, 1.0 - span, start);
    viewStart = start;
    viewEnd   = start + span;
    repaint();
}

void SourcePanel::zoomAround (double anchorFrac, double factor)
{
    if (factor <= 0.0) return;
    const double span = viewEnd - viewStart;
    const double newSpan = juce::jlimit (minViewSpan(), 1.0, span / factor);
    // keep the sample under the pointer where it is on screen
    const double rel = span > 0.0 ? (anchorFrac - viewStart) / span : 0.5;
    setView (anchorFrac - rel * newSpan, anchorFrac - rel * newSpan + newSpan);
}

void SourcePanel::fitToRegion()
{
    if (engine == nullptr || ! engine->hasFile()) return;
    const auto& p = engine->prep();
    const double r = juce::jmax (minViewSpan(), p.endFrac - p.startFrac);
    const double pad = r * 0.05;
    setView (p.startFrac - pad, p.startFrac + r + pad);
    if (viewMode == 1) { viewMode = 2; repaint(); }   // FIT means "show me the source"
}

void SourcePanel::showAll() { setView (0.0, 1.0); }

void SourcePanel::toggleFit()
{
    if (engine == nullptr || ! engine->hasFile()) return;
    const double s0 = viewStart, s1 = viewEnd;
    fitToRegion();
    const bool wasFitted = std::abs (viewStart - s0) < 1.0e-9 && std::abs (viewEnd - s1) < 1.0e-9;
    if (wasFitted) showAll();
}

void SourcePanel::syncViewToSource()
{
    if (engine == nullptr) return;
    if (engine->fileName() != viewName || engine->lengthFrames() != viewFrames)
    {
        viewName   = engine->fileName();
        viewFrames = engine->lengthFrames();
        viewStart = 0.0; viewEnd = 1.0;
    }
}

juce::Rectangle<float> SourcePanel::sourceWaveArea() const
{
    if (viewMode == 1) return {};   // output-only: no source lane
    auto inner = getLocalBounds().toFloat().reduced (13.0f, 11.0f);
    inner.removeFromTop (18.0f);
    inner.removeFromTop (9.0f);
    auto well = inner;
    if (viewMode == 2)              // both: source is the top lane
        well = well.removeFromTop (well.getHeight() * 0.5f - 3.0f);
    return well.reduced (8.0f, 6.0f);
}

juce::Rectangle<float> SourcePanel::outputWaveArea() const
{
    if (viewMode == 0) return {};   // source-only: no output lane
    auto inner = getLocalBounds().toFloat().reduced (13.0f, 11.0f);
    inner.removeFromTop (18.0f);
    inner.removeFromTop (9.0f);
    auto well = inner;
    if (viewMode == 2)              // both: output is the bottom lane
    {
        well.removeFromTop (well.getHeight() * 0.5f - 3.0f);
        well.removeFromTop (6.0f);
    }
    return well.reduced (8.0f, 6.0f);
}

void SourcePanel::drawTransformerOverlay (Graphics& g, juce::Rectangle<float> w)
{
    if (engine == nullptr || overlayTrans < 0 || overlayTrans >= sa::kNumTransformers) return;
    const auto& t = engine->transformers()[(size_t) overlayTrans];
    drawTransformerShape (g, w, t, engine->lengthSeconds(), engine->tempo(),
                          engine->positionSeconds(), engine->isPlaying(), false);   // lane already drew the grid
    g.setColour (colour::accent.withAlpha (0.85f)); g.setFont (monoFont (7.5f, true));
    g.drawText ("TRANS " + juce::String (overlayTrans + 1), w.toNearestInt().reduced (3), Justification::topRight);
}

bool SourcePanel::editOverlayAt (const juce::MouseEvent& e)
{
    if (engine == nullptr || overlayTrans < 0 || overlayTrans >= sa::kNumTransformers) return false;
    auto w = outputWaveArea();
    if (w.isEmpty() || ! w.contains (e.position)) return false;
    const float fx = juce::jlimit (0.0f, 1.0f, (e.position.x - w.getX()) / w.getWidth());
    const float fy = juce::jlimit (0.0f, 1.0f, 1.0f - (e.position.y - w.getY()) / w.getHeight());
    auto t = engine->transformers()[(size_t) overlayTrans];
    const int idx = juce::jlimit (0, sa::kCurvePoints - 1, (int) std::round (fx * (sa::kCurvePoints - 1)));
    t.curve[(size_t) idx] = fy;
    if (idx > 0) t.curve[(size_t) (idx - 1)] = (t.curve[(size_t) (idx - 1)] + fy) * 0.5f;
    if (idx < sa::kCurvePoints - 1) t.curve[(size_t) (idx + 1)] = (t.curve[(size_t) (idx + 1)] + fy) * 0.5f;
    t.shapeType = -1;
    engine->setTransformer (overlayTrans, t);
    return true;
}

void SourcePanel::drawSource (Graphics& g, juce::Rectangle<float> lane)
{
    drawPanel (g, lane, colour::well, colour::borderSubtle, 3.0f);
    auto w = lane.reduced (8.0f, 6.0f);

    // Zoomed, `full` is the whole file at the current zoom — wider than the lane, overhanging
    // it — and everything is clipped to the lane.
    juce::Graphics::ScopedSaveState clipState (g);
    g.reduceClipRegion (lane.getSmallestIntegerContainer());
    const auto full = fullRect (w);

    const auto& p = engine->prep();
    const float xStart = full.getX() + (float) p.startFrac * full.getWidth();
    const float xEnd   = full.getX() + (float) p.endFrac   * full.getWidth();

    // Waveform: combined (summed peaks) or stereo (L band over R band). OUTPUT stays combined.
    // Peaks come from the visible window only, one column per pixel of the lane.
    const int cols = juce::jmax (1, (int) w.getWidth());
    if (stereoView && engine->sourceChannels() >= 2)
    {
        auto topB = w.withHeight (w.getHeight() * 0.5f - 1.0f);
        auto botB = w.withTrimmedTop (w.getHeight() * 0.5f + 1.0f);
        g.setColour (Colour (0x10ffffff));
        g.fillRect (topB.getX(), topB.getCentreY(), topB.getWidth(), 1.0f);
        g.fillRect (botB.getX(), botB.getCentreY(), botB.getWidth(), 1.0f);
        g.setColour (colour::waveOn);
        drawPeakBars (g, topB, engine->sourcePeaks (cols, 0, viewStart, viewEnd));
        drawPeakBars (g, botB, engine->sourcePeaks (cols, 1, viewStart, viewEnd));
    }
    else
    {
        g.setColour (Colour (0x10ffffff));
        g.fillRect (w.getX(), w.getCentreY(), w.getWidth(), 1.0f);
        g.setColour (colour::waveOn);
        drawPeakBars (g, w, engine->sourcePeaks (cols, -1, viewStart, viewEnd));
    }

    // With a known loop tempo the SOURCE grid is the loop's own beat, anchored at the trim start
    // (so DETECT visibly lines the grid up with the hits); otherwise the session grid from 0.
    const double srcGridSecs = juce::jmax (1.0, (double) engine->lengthFrames()) / engine->sampleRate();
    if (p.loopBpm > 0.0)
        drawTempoGrid (g, full.withLeft (xStart), srcGridSecs * (1.0 - p.startFrac), p.loopBpm);
    else
        drawTempoGrid (g, full, srcGridSecs, engine->tempo());

    g.setColour (Colour (0xaa161513));
    g.fillRect (lane.getX(), lane.getY(), juce::jmax (0.0f, xStart - lane.getX()), lane.getHeight());
    g.fillRect (xEnd, lane.getY(), juce::jmax (0.0f, lane.getRight() - xEnd), lane.getHeight());

    const double srcSecs = juce::jmax (1.0, (double) engine->lengthFrames()) / engine->sampleRate();
    const float fiPx = (float) (p.fadeInMs  * 0.001 / srcSecs) * full.getWidth();
    const float foPx = (float) (p.fadeOutMs * 0.001 / srcSecs) * full.getWidth();
    g.setColour (colour::accent.withAlpha (0.7f));
    if (fiPx > 1.0f) g.drawLine (xStart, lane.getBottom(), xStart + fiPx, lane.getY(), 1.2f);
    if (foPx > 1.0f) g.drawLine (xEnd - foPx, lane.getY(), xEnd, lane.getBottom(), 1.2f);

    g.setColour (colour::accent);
    g.fillRect (xStart, lane.getY(), 2.0f, lane.getHeight());
    g.fillRect (xEnd - 2.0f, lane.getY(), 2.0f, lane.getHeight());
    g.fillRect (xStart, lane.getY(), 7.0f, 5.0f);
    g.fillRect (xEnd - 7.0f, lane.getY(), 7.0f, 5.0f);

    // playhead = dry-region progress (freezes at the trim end while the tail rings on)
    const double dry = engine->dryRegionSeconds();
    if (dry > 0.0)
    {
        const float f = juce::jlimit (0.0f, 1.0f, (float) (engine->positionSeconds() / dry));
        const float px = xStart + f * (xEnd - xStart);
        g.setColour (engine->isPlaying() ? colour::accentLight2 : Colour (0x66e9e7e2));
        g.fillRect (px, lane.getY(), engine->isPlaying() ? 1.5f : 1.0f, lane.getHeight());
    }

    if (! isZoomed()) return;

    // Where the view sits in the whole file: a thin strip along the bottom of the lane with the
    // trim region tinted and the visible window outlined.
    auto ov = juce::Rectangle<float> (w.getX(), lane.getBottom() - 6.0f, w.getWidth(), 4.0f);
    g.setColour (Colour (0xcc161513)); g.fillRect (ov.expanded (0.0f, 1.0f));
    g.setColour (Colour (0x26ffffff)); g.fillRect (ov);
    g.setColour (colour::accent.withAlpha (0.45f));
    g.fillRect (ov.getX() + (float) p.startFrac * ov.getWidth(), ov.getY(),
                juce::jmax (1.0f, (float) (p.endFrac - p.startFrac) * ov.getWidth()), ov.getHeight());
    g.setColour (colour::ink.withAlpha (0.85f));
    g.drawRect (ov.getX() + (float) viewStart * ov.getWidth(), ov.getY() - 1.0f,
                juce::jmax (3.0f, (float) (viewEnd - viewStart) * ov.getWidth()), ov.getHeight() + 2.0f, 1.0f);

    // A trim handle scrolled out of view: an arrow at that edge says which way it is.
    g.setColour (colour::accent); g.setFont (monoFont (8.0f, true));
    const int ty = (int) lane.getY() + 12;
    if (xStart < w.getX())                     g.drawText ("< START", (int) w.getX(), ty, 60, 10, Justification::left);
    if (xEnd   > w.getRight())                 g.drawText ("END >", (int) w.getRight() - 60, ty, 60, 10, Justification::right);
    if (xEnd   < w.getX())                     g.drawText ("< END", (int) w.getX(), ty + 11, 60, 10, Justification::left);
    if (xStart > w.getRight())                 g.drawText ("START >", (int) w.getRight() - 60, ty + 11, 60, 10, Justification::right);

    // zoom factor + the visible time span
    const double z = 1.0 / (viewEnd - viewStart);
    g.setColour (colour::faint); g.setFont (monoFont (8.0f, true));
    g.drawText ("ZOOM x" + juce::String (z, z < 10.0 ? 1 : 0) + "   "
                + juce::String (viewStart * srcSecs, 3) + " - " + juce::String (viewEnd * srcSecs, 3) + "s",
                juce::Rectangle<int> ((int) w.getRight() - 220, (int) lane.getY() + 2, 220, 10), Justification::topRight);
}

void SourcePanel::drawOutput (Graphics& g, juce::Rectangle<float> lane)
{
    drawPanel (g, lane, colour::well, colour::borderSubtle, 3.0f);
    auto w = lane.reduced (8.0f, 6.0f);

    // The lane spans the published sample PLUS whatever ring-out was computed and cut off, so a
    // tail the user has switched off (or shortened) stays visible as a ghost behind the cut line
    // instead of silently vanishing.
    const double out   = engine->lengthSeconds();
    const double ghost = engine->discardedTailSeconds();
    const double total = out + ghost;
    const bool   showGhost = (ghost > 0.005 && total > 0.0);
    auto wOut = showGhost ? w.withWidth (w.getWidth() * (float) (out / total)) : w;

    // Same Stereo/Combined choice as the SOURCE lane (gated on the source's channel count).
    const int cols = juce::jmax (1, (int) wOut.getWidth());
    g.setColour (colour::accentLight2);   // the "printed" result, warm
    if (stereoView && engine->sourceChannels() >= 2)
    {
        auto topB = wOut.withHeight (wOut.getHeight() * 0.5f - 1.0f);
        auto botB = wOut.withTrimmedTop (wOut.getHeight() * 0.5f + 1.0f);
        g.setColour (Colour (0x10ffffff));
        g.fillRect (topB.getX(), topB.getCentreY(), topB.getWidth(), 1.0f);
        g.fillRect (botB.getX(), botB.getCentreY(), botB.getWidth(), 1.0f);
        g.setColour (colour::accentLight2);
        drawPeakBars (g, topB, engine->outputPeaks (cols, 0));
        drawPeakBars (g, botB, engine->outputPeaks (cols, 1));
    }
    else
    {
        g.setColour (Colour (0x10ffffff));
        g.fillRect (wOut.getX(), wOut.getCentreY(), wOut.getWidth(), 1.0f);
        g.setColour (colour::accentLight2);
        drawPeakBars (g, wOut, engine->outputPeaks (cols, -1));
    }

    if (showGhost)
    {
        auto wGhost = w.withTrimmedLeft (wOut.getWidth());
        const int gcols = juce::jmax (1, (int) wGhost.getWidth());
        g.setColour (Colour (0x10ffffff));
        g.fillRect (wGhost.getX(), wGhost.getCentreY(), wGhost.getWidth(), 1.0f);
        g.setColour (colour::accentLight2.withAlpha (0.22f));   // computed, not published
        drawPeakBars (g, wGhost, engine->discardedTailPeaks (gcols));
        g.setColour (colour::accent.withAlpha (0.55f));         // the cut
        g.fillRect (wGhost.getX() - 1.0f, lane.getY(), 1.0f, lane.getHeight());
        g.setFont (monoFont (8.0f, true));
        g.drawText ("tail cut  " + juce::String (ghost, 2) + "s",
                    wGhost.withTrimmedLeft (4.0f).toNearestInt(), Justification::centredLeft);
    }

    drawTempoGrid (g, w, juce::jmax (0.001, total), engine->tempo());

    const double tot = out;   // the published sample: region + granted tail
    if (tot > 0.0)
    {
        // OUTPUT fade ramps (anchored to the dynamic ends)
        const auto& pp = engine->prep();
        const float fiPx = (float) (pp.outFadeInMs * 0.001 / tot) * wOut.getWidth();
        const float foPx = (float) (juce::jmax (0.003, pp.outFadeOutMs * 0.001) / tot) * wOut.getWidth();
        g.setColour (colour::accent.withAlpha (0.7f));
        if (fiPx > 1.0f) g.drawLine (wOut.getX(), wOut.getBottom(), wOut.getX() + fiPx, wOut.getY(), 1.2f);
        if (foPx > 1.0f) g.drawLine (wOut.getRight() - foPx, wOut.getY(), wOut.getRight(), wOut.getBottom(), 1.2f);

        const float f = juce::jlimit (0.0f, 1.0f, (float) (engine->positionSeconds() / tot));
        const float px = wOut.getX() + f * wOut.getWidth();
        g.setColour (engine->isPlaying() ? colour::accent : Colour (0x66e9e7e2));
        g.fillRect (px, lane.getY(), engine->isPlaying() ? 1.5f : 1.0f, lane.getHeight());
    }

    // background re-render in progress
    if (engine->isRenderBusy())
    {
        g.setColour (Colour (0xcc141312));
        g.fillRect (lane.reduced (1.0f));
        g.setColour (colour::accent); g.setFont (monoFont (10.0f, true));
        g.drawText ("redrawing...", lane.toNearestInt(), Justification::centred);
    }

    drawTransformerOverlay (g, wOut);   // active transformer curve over the output (Overlay view)
}

void SourcePanel::paint (Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    drawPanel (g, b, colour::panel, colour::border);
    auto inner = b.reduced (13.0f, 11.0f);
    const bool has = (engine != nullptr && engine->hasFile());
    syncViewToSource();

    auto header = inner.removeFromTop (18.0f).toNearestInt();
    sectionLabel (g, "SAMPLE", header.removeFromLeft (70), colour::dim);
    g.setColour (has ? colour::accent : colour::faint2);
    g.fillEllipse ((float) header.getX() - 56.0f, (float) header.getCentreY() - 3.5f, 7.0f, 7.0f);

    // INPUT | OUT | BOTH view toggle
    auto tg = toggleBounds();
    const char* modes[] = { "INPUT", "OUT", "BOTH" };
    const int segW[] = { 48, 34, 46 };
    for (int i = 0; i < 3; ++i)
    {
        auto seg = tg.removeFromLeft (segW[i]);
        const bool a = (i == viewMode);
        pseudoButton (g, seg.toFloat(), modes[i],
                      a ? colour::accent : colour::buttonNeutral2,
                      a ? colour::accentLight : colour::borderSubtle,
                      a ? Colour (0xff1a1410) : colour::faint, 8.0f);
    }

    // STEREO / COMBINED channel-display toggle (affects the SOURCE lane only; OUTPUT is always combined)
    const bool canStereo = (has && engine->sourceChannels() >= 2);
    pseudoButton (g, stereoToggleBounds().toFloat(), stereoView ? "STEREO" : "COMBINED",
                  colour::buttonNeutral2, colour::borderSubtle,
                  canStereo ? colour::ink : colour::faint, 8.0f);

    // FIT / ALL: zoom the SOURCE lane to the trim region (+5% either side) or the whole file.
    // ALL lights while zoomed, as the way back.
    if (has)
    {
        pseudoButton (g, fitBounds().toFloat(), "FIT", colour::buttonNeutral2, colour::borderSubtle,
                      colour::ink, 8.0f);
        const bool z = isZoomed();
        pseudoButton (g, allBounds().toFloat(), "ALL",
                      z ? colour::accent : colour::buttonNeutral2,
                      z ? colour::accentLight : colour::borderSubtle,
                      z ? Colour (0xff1a1410) : colour::faint, 8.0f);
    }

    // Source facts, then what the render currently publishes: region + granted tail = the length
    // that plays, exports and gets written.
    juce::String info ("no sample loaded");
    if (has)
    {
        const double outSecs = engine->lengthSeconds();
        const double dry     = engine->dryRegionSeconds();
        const double rate = engine->playbackRate();      // M6: speed of the pitch/tempo stage
        juce::String rateTag = std::abs (rate - 1.0) > 1.0e-6 ? "  x" + juce::String (rate, 3) : juce::String();
        const auto& pp = engine->prep();
        if (pp.followTempo && pp.loopBpm > 0.0)                 // the retime, in the user's terms
            rateTag = "  " + juce::String (pp.loopBpm, 1) + " -> " + juce::String (engine->tempo(), 1) + " BPM" + rateTag;
        info = juce::String (engine->sampleRate() / 1000.0, 1) + " kHz / "
             + juce::String (engine->bitDepth()) + "-bit" + rateTag + "  -  OUT "
             + juce::String (outSecs, 2) + "s  (" + juce::String (dry, 2) + " + "
             + juce::String (juce::jmax (0.0, outSecs - dry), 2) + " tail)";
    }
    g.setColour (colour::faint); g.setFont (monoFont (9.0f));
    g.drawText (info, header.withTrimmedRight (136 + 10 + 92 + 10 + 72), Justification::centredRight);

    inner.removeFromTop (9.0f);
    auto well = inner;

    if (! has)
    {
        drawPanel (g, well, colour::well, colour::borderSubtle, 3.0f);
        auto w = well.reduced (8.0f, 6.0f);
        g.setColour (colour::border.withAlpha (0.6f));
        g.drawRoundedRectangle (w.reduced (10.0f), 4.0f, 1.0f);
        g.setColour (colour::faint); g.setFont (monoFont (11.0f));
        g.drawText ("drop a .wav file here  -  or click LOAD SAMPLE",
                    w.toNearestInt(), Justification::centred);
        return;
    }

    auto laneLabel = [&] (juce::Rectangle<float> lane, const char* t)
    {
        g.setColour (colour::faint); g.setFont (monoFont (7.5f, true));
        g.drawText (t, juce::Rectangle<int> ((int) lane.getX() + 4, (int) lane.getY() + 2, 60, 10),
                    Justification::topLeft);
    };

    if (viewMode == 0)       { drawSource (g, well); }
    else if (viewMode == 1)  { drawOutput (g, well); laneLabel (well, "OUTPUT"); }
    else
    {
        auto top = well.removeFromTop (well.getHeight() * 0.5f - 3.0f);
        well.removeFromTop (6.0f);
        drawSource (g, top);   laneLabel (top, "SOURCE");
        drawOutput (g, well);  laneLabel (well, "OUTPUT");
    }
}

void SourcePanel::mouseDown (const juce::MouseEvent& e)
{
    if (engine == nullptr || ! engine->hasFile()) return;
    if (toggleBounds().contains (e.getPosition()))   // view toggle
    {
        const int rel = e.x - toggleBounds().getX();
        viewMode = rel < 48 ? 0 : (rel < 82 ? 1 : 2);
        repaint();
        return;
    }
    if (stereoToggleBounds().contains (e.getPosition())) { stereoView = ! stereoView; repaint(); return; }
    if (fitBounds().contains (e.getPosition())) { fitToRegion(); return; }
    if (allBounds().contains (e.getPosition())) { showAll(); return; }
    if (editOverlayAt (e)) { dragHandle = 0; return; }   // Overlay view: draw the curve on the output
    auto w = sourceWaveArea();
    if (w.isEmpty() || ! w.toFloat().expanded (0.0f, 6.0f).contains (e.position)) { dragHandle = 0; return; }
    const auto& p = engine->prep();
    const auto full = fullRect (w);
    const float xStart = full.getX() + (float) p.startFrac * full.getWidth();
    const float xEnd   = full.getX() + (float) p.endFrac   * full.getWidth();
    dragHandle = (std::abs (e.position.x - xStart) <= std::abs (e.position.x - xEnd)) ? 1 : 2;
    mouseDrag (e);
}

void SourcePanel::mouseDrag (const juce::MouseEvent& e)
{
    if (engine == nullptr || ! engine->hasFile()) return;
    if (dragHandle == 0) { editOverlayAt (e); return; }   // continue drawing the overlay curve
    auto w = sourceWaveArea();
    if (w.isEmpty()) return;
    const float frac = (float) juce::jlimit (0.0, 1.0, fracAtX (w, e.position.x));
    const auto& p = engine->prep();
    if (dragHandle == 1) engine->setTrim (frac, p.endFrac);
    else                 engine->setTrim (p.startFrac, frac);
}

void SourcePanel::mouseMove (const juce::MouseEvent& e)
{
    auto w = sourceWaveArea();
    if (engine == nullptr || ! engine->hasFile() || w.isEmpty())
    {
        setMouseCursor (juce::MouseCursor::NormalCursor);
        return;
    }
    const auto& p = engine->prep();
    const auto full = fullRect (w);
    const float xStart = full.getX() + (float) p.startFrac * full.getWidth();
    const float xEnd   = full.getX() + (float) p.endFrac   * full.getWidth();
    const bool nearHandle = w.toFloat().expanded (0.0f, 6.0f).contains (e.position)
                            && std::min (std::abs (e.position.x - xStart), std::abs (e.position.x - xEnd)) < 8.0f;
    setMouseCursor (nearHandle ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
}

void SourcePanel::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wh)
{
    // The pointer is the focus: over the SOURCE waveform the gesture zooms/scrolls it; anywhere
    // else (header, OUTPUT lane) it goes to the parent as before.
    auto w = sourceWaveArea();
    if (engine == nullptr || ! engine->hasFile() || w.isEmpty()
        || ! w.expanded (8.0f, 6.0f).contains (e.position))
    {
        juce::Component::mouseWheelMove (e, wh);
        return;
    }

    const double anchor = juce::jlimit (0.0, 1.0, fracAtX (w, e.position.x));
    if (e.mods.isCommandDown() || e.mods.isCtrlDown())
    {
        // Zoom is a value, not content: flip macOS natural scrolling back (as TempoField does)
        // so scrolling up always zooms in.
        float d = std::abs (wh.deltaX) > std::abs (wh.deltaY) ? -wh.deltaX : wh.deltaY;
        if (wh.isReversed) d = -d;
        zoomAround (anchor, std::exp ((double) d * 2.5));
        return;
    }

    // Scroll pans the content, so take the deltas as the OS sends them (like a juce::Viewport):
    // a trackpad swipe follows the fingers and a plain mouse wheel's vertical turn pans sideways.
    const float d = std::abs (wh.deltaX) > std::abs (wh.deltaY) ? wh.deltaX : wh.deltaY;
    const double span = viewEnd - viewStart;
    setView (viewStart - d * span, viewEnd - d * span);
}

void SourcePanel::mouseMagnify (const juce::MouseEvent& e, float scaleFactor)
{
    auto w = sourceWaveArea();
    if (engine == nullptr || ! engine->hasFile() || w.isEmpty()
        || ! w.expanded (8.0f, 6.0f).contains (e.position))
    {
        juce::Component::mouseMagnify (e, scaleFactor);
        return;
    }
    zoomAround (juce::jlimit (0.0, 1.0, fracAtX (w, e.position.x)), (double) scaleFactor);
}

// ===================== TRANSFORMERS (M3a) =====================
TransformerPanel::TransformerPanel()
{
    for (int i = 0; i < kNumTransformers; ++i)
    {
        auto* btn = new FlatButton (juce::String (i + 1));
        btn->setFontSize (8.5f);
        btn->onClick = [this, i] { active = i; if (onActiveChanged) onActiveChanged (i); refresh(); };
        addAndMakeVisible (btn);
        laneBtns.add (btn);
    }

    viewBtn.setFontSize (8.5f);
    viewBtn.onClick = [this] { overlay = ! overlay; viewBtn.setButtonText (overlay ? "Separate" : "Overlay");
                               if (onOverlayToggle) onOverlayToggle (overlay); resized(); refresh(); };
    addAndMakeVisible (viewBtn);

    auto editActive = [this] (std::function<void (Transformer&)> fn)
    {
        if (engine == nullptr) return;
        auto t = engine->transformers()[(size_t) active];
        fn (t);
        engine->setTransformer (active, t);
    };

    onBtn.setFontSize (9.0f);
    onBtn.onClick = [this, editActive] { editActive ([] (Transformer& t) { t.on = ! t.on; }); };
    addAndMakeVisible (onBtn);

    basisOne.setFontSize (8.5f); basisCyc.setFontSize (8.5f);
    basisOne.onClick = [this, editActive] { editActive ([] (Transformer& t) { t.basis = 0; }); };
    basisCyc.onClick = [this, editActive] { editActive ([] (Transformer& t) { t.basis = 1; }); };
    addAndMakeVisible (basisOne); addAndMakeVisible (basisCyc);

    auto styleCombo = [] (juce::ComboBox& c)
    {
        c.setColour (juce::ComboBox::backgroundColourId, colour::well2);
        c.setColour (juce::ComboBox::textColourId, colour::ink);
        c.setColour (juce::ComboBox::outlineColourId, colour::borderSubtle2);
        c.setColour (juce::ComboBox::arrowColourId, colour::faint);
    };
    styleCombo (targetBox); styleCombo (shapeBox); styleCombo (rateBox);

    for (int s = 0; s < kNumShapes; ++s) shapeBox.addItem (shapeName (s), s + 1);
    shapeBox.addItem ("Drawn", kNumShapes + 1);
    shapeBox.onChange = [this, editActive]
    {
        const int id = shapeBox.getSelectedId();
        if (id >= 1 && id <= kNumShapes) editActive ([id] (Transformer& t) { t.applyShape (id - 1); });
    };
    addAndMakeVisible (shapeBox);

    const char* rates[] = { "Free", "1/1", "1/2", "1/4", "1/8", "1/16" };
    for (int i = 0; i < 6; ++i) rateBox.addItem (rates[i], i + 1);
    rateBox.onChange = [this, editActive] { const int d = rateBox.getSelectedId() - 1; editActive ([d] (Transformer& t) { t.rateDiv = d; }); };
    addAndMakeVisible (rateBox);

    freqKnob.setCore (false);
    freqKnob.onValueChange = [this, editActive] (float v) { const float hz = 0.1f * std::pow (200.0f, v); editActive ([hz] (Transformer& t) { t.freqHz = hz; t.rateDiv = 0; }); };   // turning Freq engages Free-Hz
    freqKnob.valueText = [] (float v) { const float hz = 0.1f * std::pow (200.0f, v); return hz < 10.0f ? juce::String (hz, 1) + " Hz" : juce::String (juce::roundToInt (hz)) + " Hz"; };
    freqKnob.setValueField (true);
    addAndMakeVisible (freqKnob);
    phaseKnob.setCore (false);
    phaseKnob.onValueChange = [this, editActive] (float v) { editActive ([v] (Transformer& t) { t.phase = v; }); };
    phaseKnob.valueText = [] (float v) { return juce::String (juce::roundToInt (v * 360.0f)) + juce::String::fromUTF8 ("\xc2\xb0"); };
    phaseKnob.setValueField (true);
    addAndMakeVisible (phaseKnob);

    targetBox.onChange = [this, editActive]
    {
        const int id = targetBox.getSelectedId();
        if (id >= 1 && id <= (int) targetRefs.size())
        {
            const auto r = targetRefs[(size_t) (id - 1)];
            editActive ([r] (Transformer& t) { t.kind = (TransTarget) r.kind; t.slot = r.slot; t.param = r.param; });
        }
    };
    addAndMakeVisible (targetBox);

    depthKnob.setCore (true);
    depthKnob.onValueChange = [this, editActive] (float v) { editActive ([v] (Transformer& t) { t.depth = v; }); };
    depthKnob.valueText = [] (float v) { return juce::String (juce::roundToInt (v * 100.0f)) + "%"; };
    depthKnob.setValueField (true);
    addAndMakeVisible (depthKnob);
}

void TransformerPanel::rebuildTargets()
{
    targetRefs.clear();
    targetBox.clear (juce::dontSendNotification);
    int id = 1;
    targetRefs.push_back ({ 1, 0, 0 }); targetBox.addItem ("Pre-Amp (in)",  id++);
    targetRefs.push_back ({ 2, 0, 0 }); targetBox.addItem ("Post-Amp (out)", id++);
    if (engine == nullptr) return;
    const auto& slots = engine->rack().slots();
    for (int s = 0; s < kNumSlots; ++s)
    {
        const auto& info = fxInfo (slots[s].type);
        if (! info.implemented) continue;
        for (int p = 0; p < (int) info.params.size(); ++p)
        {
            if (info.params[p].isSeg()) continue;                       // skip discrete
            if (slots[s].type == FxType::Delay && p == 0) continue;     // skip delay time
            targetRefs.push_back ({ 0, s, p });
            targetBox.addItem (juce::String (s + 1) + " " + info.name + " " + info.params[p].label, id++);
        }
    }
}

juce::Rectangle<float> TransformerPanel::graphBounds() const
{
    if (overlay) return {};
    auto inner = getLocalBounds().reduced (13, 9);
    inner.removeFromTop (18 + 6);        // header + gap
    inner.removeFromBottom (74 + 6);     // controls band + gap
    return inner.toFloat();
}

void TransformerPanel::refresh()
{
    if (engine == nullptr) return;
    rebuildTargets();   // keep the target list (labels + slot indices) in sync after a reorder
    const auto& t = engine->transformers()[(size_t) active];

    for (int i = 0; i < laneBtns.size(); ++i)
    {
        const bool on  = engine->transformers()[(size_t) i].on;
        const bool act = (i == active);
        // Active (displayed) lane = bright orange; other ON lanes = faded orange so the user can
        // see which selected transformer is currently shown; OFF lanes stay neutral.
        const Colour bg     = act ? colour::accent : on ? colour::accent.withAlpha (0.34f) : colour::buttonNeutral2;
        const Colour border = act ? colour::accentLight2 : on ? colour::accent.withAlpha (0.55f) : colour::borderSubtle;
        const Colour text   = act ? Colour (0xff1a1410) : on ? colour::accentLight2 : colour::faint;
        laneBtns[i]->setColours (bg, border, text);
    }
    auto lit = [] (FlatButton& b, bool on)
    {
        b.setColours (on ? colour::accent : colour::buttonNeutral2,
                      on ? colour::accentLight : colour::borderSubtle,
                      on ? Colour (0xff1a1410) : colour::faint);
    };
    lit (onBtn, t.on); lit (basisOne, t.basis == 0); lit (basisCyc, t.basis == 1);
    lit (viewBtn, overlay);

    for (int i = 0; i < (int) targetRefs.size(); ++i)
    {
        const auto& r = targetRefs[(size_t) i];
        if ((int) t.kind == r.kind && (r.kind != 0 || (r.slot == t.slot && r.param == t.param)))
        { targetBox.setSelectedId (i + 1, juce::dontSendNotification); break; }
    }
    shapeBox.setSelectedId (t.shapeType >= 0 ? t.shapeType + 1 : kNumShapes + 1, juce::dontSendNotification);
    rateBox.setSelectedId (t.rateDiv + 1, juce::dontSendNotification);
    depthKnob.setValue (t.depth);
    freqKnob.setValue (juce::jlimit (0.0f, 1.0f, std::log (juce::jmax (0.1f, t.freqHz) / 0.1f) / std::log (200.0f)));
    phaseKnob.setValue (t.phase);

    const bool cyc = (t.basis == 1);
    rateBox.setVisible (cyc);
    freqKnob.setVisible (cyc); phaseKnob.setVisible (cyc);
    freqKnob.setInert (! cyc);    // live in cyclic; turning it switches the rate to Free-Hz
    phaseKnob.setInert (! cyc);
    repaint();
}

void TransformerPanel::resized()
{
    auto inner = getLocalBounds().reduced (13, 9);
    auto header = inner.removeFromTop (18);
    auto lanes = header.removeFromRight (8 * 22 + 7 * 2);
    for (auto* b : laneBtns) { b->setBounds (lanes.removeFromLeft (22).withSizeKeepingCentre (22, 16)); lanes.removeFromLeft (2); }
    header.removeFromRight (8);
    viewBtn.setBounds (header.removeFromRight (64).withSizeKeepingCentre (64, 16));

    // Controls band runs the full width UNDERNEATH the graph: knobs on the right, combos +
    // toggles on the left. The graph (separate mode) fills everything above this band.
    auto controls = inner.removeFromBottom (74);
    auto knobs = controls.removeFromRight (172);
    depthKnob.setBounds (knobs.removeFromLeft (52).withSizeKeepingCentre (52, 70)); knobs.removeFromLeft (8);
    freqKnob.setBounds (knobs.removeFromLeft (52).withSizeKeepingCentre (52, 70)); knobs.removeFromLeft (8);
    phaseKnob.setBounds (knobs.removeFromLeft (52).withSizeKeepingCentre (52, 70));
    controls.removeFromRight (16);

    targetBox.setBounds (controls.removeFromTop (22).removeFromLeft (300)); controls.removeFromTop (4);
    shapeBox.setBounds (controls.removeFromTop (22).removeFromLeft (220)); controls.removeFromTop (4);
    auto br = controls.removeFromTop (22);
    onBtn.setBounds (br.removeFromLeft (34).withSizeKeepingCentre (34, 22)); br.removeFromLeft (6);
    basisOne.setBounds (br.removeFromLeft (46)); br.removeFromLeft (3);
    basisCyc.setBounds (br.removeFromLeft (46)); br.removeFromLeft (8);
    rateBox.setBounds (br.removeFromLeft (62).withSizeKeepingCentre (62, 22));
}

void TransformerPanel::paint (Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    drawPanel (g, b, colour::panel, colour::border);
    sectionLabel (g, "TRANSFORMERS", getLocalBounds().reduced (13, 9).removeFromTop (14).removeFromLeft (150), colour::dim, 9.0f);
    if (engine == nullptr) return;

    if (! overlay)
    {
        auto gb = graphBounds();
        drawPanel (g, gb, colour::well, colour::borderSubtle, 3.0f);
        auto wa = gb.reduced (8.0f, 6.0f);   // same inset the SAMPLE waveform uses -> time axes line up
        g.setColour (Colour (0x10ffffff)); g.fillRect (wa.getX(), wa.getCentreY(), wa.getWidth(), 1.0f);
        const auto& t = engine->transformers()[(size_t) active];
        drawTransformerShape (g, wa, t, engine->lengthSeconds(), engine->tempo(),
                              engine->positionSeconds(), engine->isPlaying(), true);
        g.setColour (colour::faint2); g.setFont (monoFont (8.0f));
        g.drawText ("drag to draw", wa.toNearestInt().reduced (3), Justification::topLeft);
    }
    else
    {
        auto hint = getLocalBounds().reduced (13, 9); hint.removeFromTop (22);
        g.setColour (colour::faint2); g.setFont (monoFont (8.5f));
        g.drawText ("curve drawn over the OUTPUT waveform above", hint.removeFromTop (14), Justification::centredLeft);
    }
}

void TransformerPanel::mouseDown (const juce::MouseEvent& e) { drawCurveTo (e); }
void TransformerPanel::mouseDrag (const juce::MouseEvent& e) { drawCurveTo (e); }

void TransformerPanel::drawCurveTo (const juce::MouseEvent& e)
{
    if (overlay) return;
    if (engine == nullptr) return;
    auto wa = graphBounds().reduced (8.0f, 6.0f);
    if (! wa.contains (e.position)) return;
    const float fx = juce::jlimit (0.0f, 1.0f, (e.position.x - wa.getX()) / wa.getWidth());
    const float fy = juce::jlimit (0.0f, 1.0f, 1.0f - (e.position.y - wa.getY()) / wa.getHeight());
    auto t = engine->transformers()[(size_t) active];
    const int idx = juce::jlimit (0, kCurvePoints - 1, (int) std::round (fx * (kCurvePoints - 1)));
    t.curve[(size_t) idx] = fy;
    if (idx > 0) t.curve[(size_t) (idx - 1)] = (t.curve[(size_t) (idx - 1)] + fy) * 0.5f;   // smooth gaps
    if (idx < kCurvePoints - 1) t.curve[(size_t) (idx + 1)] = (t.curve[(size_t) (idx + 1)] + fy) * 0.5f;
    t.shapeType = -1;   // user-drawn now
    engine->setTransformer (active, t);
}

// ===================== PREP (M2 interactive) =====================
PrepPanel::PrepPanel()
{
    const char* names[] = { "TRIM", "SHAPE", "PITCH" };
    for (int i = 0; i < 3; ++i)
    {
        auto* t = new FlatButton (names[i]);
        t->setFontSize (9.0f);
        t->onClick = [this, i] { mode = i; buildMode(); };
        addAndMakeVisible (t);
        tabs.add (t);
    }
    applyLooks();
}

void PrepPanel::buildMode()
{
    knobs.clear();
    toggles.clear();
    startK = endK = fiK = foK = ofiK = ofoK = gainK = nullptr;
    transK = tuneK = formK = nullptr;
    origT.reset();
    targetT.reset();
    normT = warpT = resampT = followT = nullptr;
    if (engine == nullptr) return;

    const auto& p = engine->prep();
    auto addKnob = [this] (const char* lbl, float val, bool core, std::function<void(float)> cb) -> Knob*
    {
        auto* k = new Knob (lbl);
        k->setCore (core);
        k->setValue (val);
        k->setValueField (true);
        k->onValueChange = std::move (cb);
        addAndMakeVisible (k);
        knobs.add (k);
        return k;
    };
    auto addToggle = [this] (const char* lbl, std::function<void()> cb) -> FlatButton*
    {
        auto* btn = new FlatButton (lbl);
        btn->setFontSize (9.5f);
        btn->onClick = std::move (cb);
        addAndMakeVisible (btn);
        toggles.add (btn);
        return btn;
    };

    if (mode == 0) // TRIM
    {
        startK = addKnob ("Start", (float) p.startFrac, true,
                          [this] (float v) { engine->setTrim (v, engine->prep().endFrac); });
        endK   = addKnob ("End", (float) p.endFrac, true,
                          [this] (float v) { engine->setTrim (engine->prep().startFrac, v); });
        addKnob ("Transient", 0.5f, false, [] (float) {})->setInert (true);  // M2-later
        auto ms = [] (double scale) { return [scale] (float v) { return juce::String (juce::roundToInt (v * scale)) + " ms"; }; };
        fiK = addKnob ("Fade In",  (float) (p.fadeInMs  / 250.0), false,
                       [this] (float v) { engine->setFadeInMs (v * 250.0); });
        fiK->valueText = ms (250.0);
        foK = addKnob ("Fade Out", (float) (p.fadeOutMs / 250.0), false,
                       [this] (float v) { engine->setFadeOutMs (v * 250.0); });
        foK->valueText = ms (250.0);
        ofiK = addKnob ("Fade In 2",  (float) (p.outFadeInMs  / 500.0), false,
                        [this] (float v) { engine->setOutFadeInMs (v * 500.0); });
        ofiK->valueText = ms (500.0);
        ofoK = addKnob ("Fade Out 2", (float) (p.outFadeOutMs / 4000.0), false,
                        [this] (float v) { engine->setOutFadeOutMs (v * 4000.0); });
        ofoK->valueText = ms (4000.0);
        addToggle ("Auto-Detect", [] {})                                     // M2-later
            ->setColours (colour::panelAlt, colour::borderSubtle, colour::faint2);
    }
    else if (mode == 1) // SHAPE
    {
        gainK = addKnob ("Gain", (float) ((p.gainDb + 24.0) / 48.0), true,
                         [this] (float v) { engine->setGainDb (v * 48.0 - 24.0); });
        gainK->valueText = [] (float v) { return juce::String (v * 48.0f - 24.0f, 1) + " dB"; };
        addKnob ("Attack", 0.12f, true, [] (float) {})->setInert (true);    // M2-later
        addKnob ("Hold", 0.34f, false, [] (float) {})->setInert (true);
        addKnob ("Release", 0.42f, false, [] (float) {})->setInert (true);
        normT = addToggle ("Normalize", [this] { engine->setNormalize (! engine->prep().normalize); });
    }
    else // PITCH (M6): pitch + the region's own tempo, then how the change is made.
    {
        transK = addKnob ("Transpose", (float) ((p.transposeSemis + 24.0) / 48.0), true,
                          [this] (float v) { engine->setTransposeSemis (v * 48.0 - 24.0); });
        transK->valueText = [] (float v) { const int st = juce::roundToInt (v * 48.0f - 24.0f);
                                           return (st > 0 ? "+" : "") + juce::String (st) + " st"; };
        tuneK = addKnob ("Tune", (float) ((p.tuneCents + 100.0) / 200.0), false,
                         [this] (float v) { engine->setTuneCents (v * 200.0 - 100.0); });
        tuneK->valueText = [] (float v) { const int c = juce::roundToInt (v * 200.0f - 100.0f);
                                          return (c > 0 ? "+" : "") + juce::String (c) + " ct"; };
        formK = addKnob ("Formant", (float) ((p.formantSemis + 12.0) / 24.0), false,
                         [this] (float v) { engine->setFormantSemis (v * 24.0 - 12.0); });
        formK->valueText = [] (float v) { return juce::String (v * 24.0f - 12.0f, 1); };
        origT = std::make_unique<OriginalTempo>();
        origT->setBpm (p.loopBpm);
        origT->onBpm = [this] (double v) { engine->setLoopBpm (v); };
        addAndMakeVisible (*origT);
        // DETECTED -> TARGET: setting a target always retimes the loop (Follow on).
        targetT = std::make_unique<TargetTempo>();
        targetT->setBpm (engine->tempo());
        targetT->onBpm = [this] (double v)
        {
            engine->setTempo (v);
            if (engine->prep().loopBpm > 0.0 && ! engine->prep().followTempo) engine->setFollowTempo (true);
        };
        addAndMakeVisible (*targetT);
        warpT   = addToggle ("Warp",     [this] { engine->setTimeMode (0); });
        resampT = addToggle ("Resample", [this] { engine->setTimeMode (1); });
        warpT->setEnabled (sampleark::warpAvailable());
        warpT->setTooltip (sampleark::warpAvailable()
                               ? "Pitch-preserving: tempo and pitch move independently"
                               : "Pitch-preserving warp: engine not chosen yet (quality bake-off pending)");
        resampT->setTooltip ("Old-school sampler: speed and pitch move together");
    }

    applyLooks();
    resized();
    repaint();
}

void PrepPanel::applyLooks()
{
    for (int i = 0; i < tabs.size(); ++i)
    {
        const bool a = (i == mode);
        tabs[i]->setColours (a ? colour::accent : colour::buttonNeutral2,
                             a ? colour::accentLight : Colour (0xff38352f),
                             a ? Colour (0xff1a1410) : colour::faint);
    }
    auto lit = [] (FlatButton* b, bool on)
    {
        if (b == nullptr) return;
        b->setColours (on ? colour::accentTint : colour::buttonNeutral2,
                       on ? colour::accent : colour::borderSubtle,
                       on ? colour::accent : colour::faint);
    };
    if (engine != nullptr)
    {
        const auto& p = engine->prep();
        lit (normT, p.normalize);
        lit (warpT, p.timeMode == 0 && sampleark::warpAvailable());
        lit (resampT, p.timeMode == 1 || ! sampleark::warpAvailable());
        lit (followT, p.followTempo && p.loopBpm > 0.0);
        if (followT != nullptr) followT->setEnabled (p.loopBpm > 0.0 || p.followTempo);
        if (formK != nullptr) formK->setInert (! (sampleark::warpAvailable() && p.timeMode == 0));
    }
}

void PrepPanel::refresh()
{
    if (engine == nullptr) return;
    const auto& p = engine->prep();
    if (startK) startK->setValue ((float) p.startFrac);
    if (endK)   endK->setValue ((float) p.endFrac);
    if (fiK)    fiK->setValue ((float) (p.fadeInMs / 250.0));
    if (foK)    foK->setValue ((float) (p.fadeOutMs / 250.0));
    if (ofiK)   ofiK->setValue ((float) (p.outFadeInMs / 500.0));
    if (ofoK)   ofoK->setValue ((float) (p.outFadeOutMs / 4000.0));
    if (gainK)  gainK->setValue ((float) ((p.gainDb + 24.0) / 48.0));
    if (transK) transK->setValue ((float) ((p.transposeSemis + 24.0) / 48.0));
    if (tuneK)  tuneK->setValue ((float) ((p.tuneCents + 100.0) / 200.0));
    if (formK)  formK->setValue ((float) ((p.formantSemis + 12.0) / 24.0));
    if (origT)  origT->setBpm (p.loopBpm);
    if (targetT) { targetT->setBpm (engine->tempo()); targetT->setLive (p.loopBpm > 0.0 && p.followTempo); }
    applyLooks();
}

void PrepPanel::resized()
{
    auto inner = getLocalBounds().reduced (13, 9);
    auto left = inner.removeFromLeft (188);
    left.removeFromTop (18);                 // PREP label (painted)
    auto tabsRow = left.removeFromTop (24);
    for (auto* t : tabs) { t->setBounds (tabsRow.removeFromLeft (58)); tabsRow.removeFromLeft (4); }

    inner.removeFromLeft (12 + 1 + 12);      // gap + divider + gap
    auto row = inner.removeFromTop (70);
    for (auto* k : knobs) { k->setBounds (row.removeFromLeft (52)); row.removeFromLeft (6); }
    if (origT != nullptr)   { origT->setBounds (row.removeFromLeft (86)); row.removeFromLeft (16); }   // gap: "->" painted
    if (targetT != nullptr) { targetT->setBounds (row.removeFromLeft (92)); row.removeFromLeft (6); }
    row.removeFromLeft (4);
    if (origT != nullptr)
    {
        // PITCH is the widest tab: stack Warp over Resample in one column so the row fits the panel
        auto col = row.removeFromLeft (92).withSizeKeepingCentre (92, 66);
        const int th = (col.getHeight() - 6) / juce::jmax (1, (int) toggles.size());
        for (auto* t : toggles) { t->setBounds (col.removeFromTop (th)); col.removeFromTop (6); }
        return;
    }
    for (auto* t : toggles) { t->setBounds (row.removeFromLeft (80).withSizeKeepingCentre (80, 38)); row.removeFromLeft (6); }
}

void PrepPanel::paint (Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    drawPanel (g, b, colour::panel, colour::border);
    sectionLabel (g, "PREP", getLocalBounds().reduced (13, 9).removeFromLeft (188).removeFromTop (12),
                  colour::faint, 9.0f);
    g.setColour (colour::borderSubtle2);
    g.fillRect (13 + 188 + 12, 12, 1, getHeight() - 24);

    if (origT != nullptr && targetT != nullptr)        // DETECTED -> TARGET
    {
        const auto a = origT->getBounds(), b = targetT->getBounds();
        g.setColour (colour::accent); g.setFont (monoFont (11.0f, true));
        g.drawText ("->", juce::Rectangle<int> (a.getRight(), a.getY() + 14, b.getX() - a.getRight(), 24), Justification::centred);
    }
}

// ===================== FX RACK (M3 interactive) =====================
int RackPanel::maxScroll() const
{
    const int contentH = kNumSlots * dim::fxRowH;
    const int viewH = getHeight() - 39;
    return juce::jmax (0, contentH - viewH);
}

int RackPanel::rowAt (juce::Point<int> p) const
{
    if (p.y < 39) return -1;
    const int r = (p.y - 39 + scrollY) / dim::fxRowH;
    return (r >= 0 && r < kNumSlots) ? r : -1;
}

void RackPanel::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    const int prev = scrollY;
    scrollY = juce::jlimit (0, maxScroll(), scrollY - juce::roundToInt (w.deltaY * (float) dim::fxRowH * 3.0f));
    if (scrollY != prev) repaint();
}

void RackPanel::paint (Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    drawPanel (g, b, colour::panel, colour::border);

    auto header = getLocalBounds().removeFromTop (38).reduced (12, 0);
    sectionLabel (g, "FX RACK", header.removeFromLeft (120), colour::accent);
    g.setColour (colour::faint); g.setFont (monoFont (8.5f));
    g.drawText ("IN -> OUT - drag to reorder", header, Justification::centredRight);
    g.setColour (colour::borderSubtle);
    g.fillRect (0.0f, 38.0f, (float) getWidth(), 1.0f);

    if (engine == nullptr) return;
    const auto& slots = engine->rack().slots();
    const int selectedIdx = engine->selectedSlot();

    scrollY = juce::jlimit (0, maxScroll(), scrollY);
    Graphics::ScopedSaveState clip (g);
    g.reduceClipRegion (0, 39, getWidth(), getHeight() - 39);   // keep rows out of the header

    int y = 39 - scrollY;
    for (int i = 0; i < kNumSlots; ++i)
    {
        const auto& slot = slots[i];
        const auto& info = fxInfo (slot.type);
        const bool on = slot.on;
        const bool impl = info.implemented;
        const bool sel = (i == selectedIdx);

        auto rowR = Rectangle<int> (0, y, getWidth(), dim::fxRowH - 1);
        if (sel) { g.setColour (colour::accentTint); g.fillRect (rowR); g.setColour (colour::accent); g.fillRect (rowR.removeFromLeft (3)); }
        else      rowR.removeFromLeft (3);
        g.setColour (colour::hairline);
        g.fillRect (0, y + dim::fxRowH - 1, getWidth(), 1);

        auto row = rowR.reduced (9, 0);
        g.setColour (colour::faint2); g.setFont (monoFont (12.0f));
        g.drawText ("::", row.removeFromLeft (14), Justification::centred);
        row.removeFromLeft (4);
        auto led = row.removeFromLeft (13).withSizeKeepingCentre (13, 13).toFloat();
        g.setColour (on ? colour::accent : Colour (0xff1a1916));
        g.fillEllipse (led);
        g.setColour (on ? colour::accentLight : Colour (0xff3a3833));
        g.drawEllipse (led.reduced (0.5f), 1.0f);
        row.removeFromLeft (8);
        g.setColour (sel ? colour::accent : (on ? colour::dim : Colour (0xff4f4c47)));
        g.setFont (monoFont (10.0f, sel));
        g.drawText (String (i + 1), row.removeFromLeft (14), Justification::centred);
        row.removeFromLeft (4);
        pseudoButton (g, row.removeFromRight (20).withSizeKeepingCentre (20, 20).toFloat(), "<>",
                      colour::buttonNeutral2, Colour (0xff38352f), colour::faint, 9.0f);
        row.removeFromRight (6);
        auto badge = row.removeFromRight (40).withSizeKeepingCentre (40, 16).toFloat();
        drawPanel (g, badge, colour::buttonNeutral2, Colour (0xff34322e), 2.0f);
        g.setColour (impl ? colour::faint : Colour (0xff4f4c47)); g.setFont (monoFont (7.5f, true));
        g.drawText ("CORE", badge, Justification::centred);

        // name + summary (live params for implemented effects; "v1.5" for placeholders)
        String sub;
        if (impl && slot.type == FxType::Lfo)
            sub = lfo::summary (slot.params);
        else if (impl && slot.type == FxType::Throws)
            sub = throws::summary (slot.params);
        else if (impl)
        {
            sub = String (info.params[0].label).toLowerCase() + " " + String (juce::roundToInt (slot.params[0] * 100));
            if (info.params.size() >= 2)
                sub += " - " + String (info.params[1].label).toLowerCase() + " " + String (juce::roundToInt (slot.params[1] * 100));
        }
        else sub = "passthrough - v1.5";

        auto txt = row;
        g.setColour (! impl ? colour::faint2 : (on ? (sel ? colour::ink : Colour (0xffcfccc4)) : colour::faint2));
        g.setFont (uiFont (11.5f, true));
        g.drawText (info.name, txt.removeFromTop (txt.getHeight() / 2), Justification::bottomLeft);
        g.setColour (colour::faint); g.setFont (monoFont (8.0f));
        g.drawText (sub, txt, Justification::topLeft);

        y += dim::fxRowH;
    }

    // Scrollbar thumb when the stack overflows.
    if (const int ms = maxScroll(); ms > 0)
    {
        const float viewH = (float) (getHeight() - 39);
        const float contentH = (float) (kNumSlots * dim::fxRowH);
        const float thumbH = juce::jmax (24.0f, viewH * viewH / contentH);
        const float thumbY = 39.0f + (viewH - thumbH) * (float) scrollY / (float) ms;
        g.setColour (Colour (0x33ffffff));
        g.fillRoundedRectangle ((float) getWidth() - 5.0f, thumbY, 3.0f, thumbH, 1.5f);
    }
}

void RackPanel::mouseDown (const juce::MouseEvent& e)
{
    if (engine == nullptr) return;
    const int row = rowAt (e.getPosition());
    if (row < 0) return;
    const int x = e.x;
    if (x < 24)        { engine->selectSlot (row); dragRow = row; }   // handle -> reorder
    else if (x < 46)   { engine->rackToggleBypass (row); }           // LED -> bypass
    else               { engine->selectSlot (row); }                 // row -> select
}

void RackPanel::mouseDrag (const juce::MouseEvent& e)
{
    if (engine == nullptr || dragRow < 0) return;
    const int target = juce::jlimit (0, kNumSlots - 1, (e.getPosition().y - 39 + scrollY) / dim::fxRowH);
    if (target != dragRow) { engine->rackMove (dragRow, target); dragRow = target; }
}

void RackPanel::mouseUp (const juce::MouseEvent&)
{
    dragRow = -1;
}

// ===================== EFFECT EDITOR (M3 interactive) =====================
// Sync option index of a Delay slot (0 = Free).
static int delaySyncIdx (const FxSlot& s)
{
    return s.type == FxType::Delay ? (int) std::round (s.params.size() > 5 ? s.params[5] : 0.0f) : 0;
}

// Where a knob sits for a param. A synced Delay's Time knob shows the division (notched), not
// the Free time it keeps underneath.
static float knobPosition (const FxSlot& s, int pi)
{
    if (s.type == FxType::Delay && pi == 0 && delaySyncIdx (s) > 0)
        return (float) juce::jmax (0, delaySyncRank (delaySyncIdx (s))) / (float) (kDelaySyncSteps - 1);
    return s.params[(size_t) pi];
}

void DetailPanel::buildEditor()
{
    knobs.clear();
    segButtons.clear();
    knobParamIndex.clear();
    segParams.clear();
    segCounts.clear();
    tailButtons.clear();
    tailKnob.reset();
    lfoEditor.reset();
    throwsEditor.reset();
    if (engine == nullptr) { builtSlot = -1; return; }

    powerB.setFontSize (9.0f);
    powerB.onClick = [this] { if (engine != nullptr) engine->rackToggleBypass (engine->selectedSlot()); };
    addAndMakeVisible (powerB);

    const int sel = engine->selectedSlot();
    builtSlot = sel;
    builtType = (int) engine->rack().slots()[(size_t) sel].type;
    scrollY = 0;   // start each effect's editor at the top
    const auto& slot = engine->rack().slots()[sel];
    const auto& info = fxInfo (slot.type);

    const int numMain = (slot.type == FxType::Lfo || slot.type == FxType::Throws) ? 0 : (int) info.params.size();   // own editors
    std::vector<int> order;                                  // knob order on screen (= param order, except:)
    for (int i = 0; i < numMain; ++i) order.push_back (i);
    if (slot.type == FxType::Compression && numMain > 5)     // Input (appended param 5) leads, as in signal flow
    { order.erase (order.begin() + 5); order.insert (order.begin(), 5); }
    // Send (appended last) sits just before Mix, as on a mixer: how much goes in, then dry/wet.
    if (const int sp = throws::sendParam (slot.type); sp >= 0 && sp < numMain)
    {
        const int mixP = slot.type == FxType::Reverb ? 2 : 4;
        order.erase (std::find (order.begin(), order.end(), sp));
        order.insert (std::find (order.begin(), order.end(), mixP), sp);
    }
    for (int i : order)
    {
        const auto& pr = info.params[i];
        if (pr.isSeg())
        {
            segParams.push_back (i);
            segCounts.push_back ((int) pr.options.size());
            for (int o = 0; o < (int) pr.options.size(); ++o)
            {
                auto* btn = new FlatButton (pr.options[o]);
                btn->setFontSize (9.0f);
                btn->onClick = [this, sel, i, o] { engine->rackSetParam (sel, i, (float) o); };
                addAndMakeVisible (btn);
                segButtons.add (btn);
            }
        }
        else
        {
            auto* k = new Knob (pr.label);
            k->setCore (false);
            k->setValue (knobPosition (slot, i));
            k->setValueField (true);
            // dB readouts for the dynamics gain controls.
            if (slot.type == FxType::Limiter && i == 0)
                k->valueText = [] (float v) { return juce::String (juce::roundToInt ((v - 1.0f) * 18.0f)) + " dB"; };   // ceiling
            else if (slot.type == FxType::Compression && i == 1)                                                   // ratio
            {
                k->valueText = [] (float v)   // "1.25:1", "4:1"
                {
                    return juce::String (sa::compRatio (v), 2).trimCharactersAtEnd ("0").trimCharactersAtEnd (".") + ":1";
                };
                k->snap = sa::compRatioSnap;
            }
            else if (slot.type == FxType::Delay && i == 0)                                                         // time
            {
                // Free: 1..1000 ms. Synced: the knob steps through the divisions (shortest first)
                // and reads out the synced time in ms; the Free time is kept for when you return.
                k->valueText = [this] (float) -> juce::String
                {
                    if (engine == nullptr) return {};
                    const auto& s = engine->rack().slots()[(size_t) engine->selectedSlot()];
                    // live while playing (follows the LFO / transformers), else the set time
                    const double live = engine->liveDelaySeconds (engine->selectedSlot());
                    return juce::String (juce::roundToInt ((live > 0.0 ? live : sa::delayTimeSeconds (s.params, engine->tempo())) * 1000.0)) + " ms";
                };
                k->snap = [this] (float v)
                {
                    if (engine == nullptr || delaySyncIdx (engine->rack().slots()[(size_t) engine->selectedSlot()]) <= 0) return v;
                    return (float) juce::roundToInt (v * (kDelaySyncSteps - 1)) / (float) (kDelaySyncSteps - 1);
                };
                k->onValueChange = [this, sel] (float v)
                {
                    const auto& s = engine->rack().slots()[(size_t) sel];
                    if (delaySyncIdx (s) > 0)
                        engine->rackSetParam (sel, 5, (float) delaySyncIndexForRank (juce::roundToInt (v * (kDelaySyncSteps - 1))));
                    else
                        engine->rackSetParam (sel, 0, v);
                };
            }
            else if (slot.type == FxType::Delay && i == 8)                                                         // slew
                k->valueText = [] (float v)
                {
                    const double ms = sa::delaySlewMs (v);
                    return ms >= 1000.0 ? juce::String (ms / 1000.0, 2) + " s" : juce::String (juce::roundToInt (ms)) + " ms";
                };
            else if (slot.type == FxType::Compression && i == 5)                                                   // input gain
                k->valueText = [] (float v)
                {
                    const int db = juce::roundToInt (sa::compInputDb (v));
                    return (db > 0 ? "+" : "") + juce::String (db) + " dB";
                };
            else if (slot.type == FxType::Compression && i == 0)                                                   // threshold
                k->valueText = [] (float v) { return juce::String (juce::roundToInt (-48.0f * (1.0f - v))) + " dB"; };
            else if (slot.type == FxType::Mod && i <= 3)                // rate / depth / time / feedback, in the mode's units
                k->valueText = [this, i] (float v) -> juce::String
                {
                    if (engine == nullptr) return {};
                    const auto& s = engine->rack().slots()[(size_t) engine->selectedSlot()];
                    const int mode = (int) std::round (s.params.size() > 5 ? s.params[5] : 0.0f);
                    if (i == 0) { const double hz = sa::modRateHz (mode, v); return juce::String (hz, hz < 1.0 ? 2 : 1) + " Hz"; }
                    if (i == 1) return juce::String (sa::modDepthMs (mode, v), 1) + " ms";
                    if (i == 2) { const double ms = sa::modTimeMs (mode, v); return juce::String (ms, ms < 10.0 ? 1 : 0) + " ms"; }
                    return juce::String (juce::roundToInt (sa::modFeedback (mode, v) * 100.0)) + "%";
                };
            else if (slot.type == FxType::Ducker && i == 0)                                                        // depth
                k->valueText = [] (float v)
                {
                    const double db = sa::duckerDepthDb (v);
                    return db <= -99.0 ? juce::String ("mute") : juce::String (juce::roundToInt (db)) + " dB";
                };
            else if (slot.type == FxType::Ducker && (i == 1 || i == 2))                                           // hold / release
                k->valueText = [i] (float v)
                {
                    const double ms = (i == 2 ? sa::duckerReleaseSeconds (v) : sa::duckerHoldSeconds (v)) * 1000.0;
                    return ms >= 1000.0 ? juce::String (ms / 1000.0, 2) + " s" : juce::String (juce::roundToInt (ms)) + " ms";
                };
            else if (i == throws::sendParam (slot.type))                                                          // send
                k->valueText = [] (float v) { return v <= 0.0001f ? juce::String ("none") : juce::String (juce::roundToInt (v * 100.0f)) + "% in"; };
            else if ((slot.type == FxType::Delay && i == 4) || (slot.type == FxType::Reverb && i == 2)
                     || (slot.type == FxType::Mod && i == 4))                                                     // mix
                k->valueText = [] (float v) { return juce::String (juce::roundToInt (v * 100.0f)) + "% wet"; };
            else if (slot.type == FxType::Filter && i == 4)
                k->valueText = [] (float v) { return juce::String (juce::roundToInt (v * 100.0f)) + "% wet"; };
            else if ((slot.type == FxType::Compression && i == 4) || (slot.type == FxType::Limiter && i == 2))
                k->valueText = [] (float v) { return "+" + juce::String (juce::roundToInt (v * 24.0f)) + " dB"; };       // makeup
            const int idx = i;
            if (! k->onValueChange)
                k->onValueChange = [this, sel, idx] (float v) { engine->rackSetParam (sel, idx, v); };
            if (! info.implemented) k->setInert (true);
            addAndMakeVisible (k);
            knobs.add (k);
            knobParamIndex.push_back (i);
        }
    }
    // TAIL row: Delay and Reverb decide whether (and by how much) they may push the sample past
    // the trimmed region. The ring-out is rendered either way — this only sets where it stops.
    if (fxProducesTail (slot.type))
    {
        for (int m = 0; m <= (int) TailMode::Mult; ++m)
        {
            auto* btn = new FlatButton (tailModeName ((TailMode) m));
            btn->setFontSize (9.0f);
            btn->onClick = [this, sel, m] { engine->rackSetTailMode (sel, (TailMode) m); };
            addAndMakeVisible (btn);
            tailButtons.add (btn);
        }
        tailKnob = std::make_unique<Knob> ("Tail");
        tailKnob->setCore (false);
        tailKnob->setValue (slot.tailAmount);
        tailKnob->setValueField (true);
        tailKnob->valueText = [this] (float v) -> juce::String
        {
            if (engine == nullptr) return {};
            const auto& s = engine->rack().slots()[engine->selectedSlot()];
            if (s.tailMode == TailMode::Time) return juce::String (juce::roundToInt (tailAmountSeconds (v) * 1000.0)) + " ms";
            if (s.tailMode == TailMode::Mult) return "x" + juce::String (tailAmountMultiple (v), 2);
            return s.tailMode == TailMode::Off ? juce::String ("none") : juce::String ("natural");
        };
        tailKnob->onValueChange = [this, sel] (float v) { engine->rackSetTailAmount (sel, v); };
        addAndMakeVisible (*tailKnob);
    }
    if (slot.type == FxType::Lfo)
    {
        lfoEditor = std::make_unique<LfoEditor> (
            [this, sel] { return engine->rack().slots()[(size_t) sel].params; },
            [this, sel] (int pi, float v) { engine->rackSetParam (sel, pi, v); },
            [this] { return engine->tempo(); },
            [this] (FxType t)
            {
                for (const auto& s : engine->rack().slots()) if (s.type == t) return s.on;
                return false;
            });
        addAndMakeVisible (*lfoEditor);
    }

    if (slot.type == FxType::Throws)
    {
        throwsEditor = std::make_unique<ThrowsEditor> (
            [this, sel] { return engine->rack().slots()[(size_t) sel].params; },
            [this, sel] (int pi, float v) { engine->rackSetParam (sel, pi, v); },
            [this] (FxType t)
            {
                for (const auto& s : engine->rack().slots()) if (s.type == t) return s.on;
                return false;
            },
            [this] { return engine->liveThrowStep(); });
        addAndMakeVisible (*throwsEditor);
    }

    applyEditorLooks();
    resized();
    repaint();
}

void DetailPanel::applyPowerLook()
{
    if (engine == nullptr) return;
    const bool on = engine->rack().slots()[(size_t) engine->selectedSlot()].on;
    powerB.setButtonText (on ? "ON" : "OFF");
    powerB.setColours (on ? colour::accent : colour::buttonNeutral2,
                       on ? colour::accentLight : Colour (0xff3a3833),
                       on ? Colour (0xff1a1410) : colour::faint);
    powerB.setTooltip (on ? "Effect on - click to bypass (same as the LED in the FX RACK)"
                          : "Effect bypassed - click to switch on");
}

void DetailPanel::applyEditorLooks()
{
    if (engine == nullptr) return;
    const auto& slot = engine->rack().slots()[engine->selectedSlot()];
    applyPowerLook();
    if (lfoEditor != nullptr) lfoEditor->refresh();
    if (throwsEditor != nullptr) throwsEditor->refresh();

    for (int m = 0; m < tailButtons.size(); ++m)
    {
        const bool a = (m == (int) slot.tailMode);
        tailButtons[m]->setColours (a ? colour::accent : colour::panelAlt,
                                    a ? colour::accentLight : colour::borderSubtle,
                                    a ? Colour (0xff1a1410) : colour::dim);
    }
    if (tailKnob != nullptr)
    {
        const bool dialled = (slot.tailMode == TailMode::Time || slot.tailMode == TailMode::Mult);
        tailKnob->setInert (! dialled);   // OFF/FULL need no amount
        tailKnob->setValue (slot.tailAmount);
    }

    if (segButtons.isEmpty()) return;
    int btn = 0;
    for (size_t grp = 0; grp < segParams.size(); ++grp)
    {
        const int active = (int) std::round (slot.params[(size_t) segParams[grp]]);
        for (int o = 0; o < segCounts[grp] && btn < segButtons.size(); ++o, ++btn)
        {
            const bool a = (o == active);
            segButtons[btn]->setColours (a ? colour::accent : colour::panelAlt,
                                         a ? colour::accentLight : colour::borderSubtle,
                                         a ? Colour (0xff1a1410) : colour::dim);
        }
    }
}

void DetailPanel::refresh()
{
    if (engine == nullptr) return;
    // Undo, redo and variation recall can reorder the rack, so the built slot may now hold a
    // different effect with a different parameter list — rebuild rather than sync onto it.
    if (engine->selectedSlot() != builtSlot
        || (int) engine->rack().slots()[(size_t) engine->selectedSlot()].type != builtType)
    { buildEditor(); return; }
    const auto& slot = engine->rack().slots()[engine->selectedSlot()];
    for (int i = 0; i < knobs.size(); ++i)
        knobs[i]->setValue (knobPosition (slot, knobParamIndex[(size_t) i]));
    applyEditorLooks();
    repaint();
}

bool DetailPanel::updateLive()
{
    if (engine == nullptr || knobs.isEmpty()) return false;
    const int sel = engine->selectedSlot();
    if (sel != builtSlot) return false;
    const bool on = engine->isPlaying() && engine->isSlotModulated (sel);
    if (! on)
    {
        bool had = false;
        for (auto* k : knobs) { had |= k->isLive(); k->setLive (-1.0f); }
        return had;
    }
    const auto& slot = engine->rack().slots()[(size_t) sel];
    const auto lp = engine->liveParams (sel);
    for (int i = 0; i < knobs.size(); ++i)
    {
        const int pi = knobParamIndex[(size_t) i];
        if (pi < 0 || pi >= (int) lp.size()) continue;
        float v = lp[(size_t) pi];
        if (slot.type == FxType::Delay && pi == 0)   // Time: from the time actually sounding
        {
            if (delaySyncIdx (slot) > 0)
                v = (float) juce::jmax (0, delaySyncRank (engine->liveDelaySyncIndex (sel))) / (float) (kDelaySyncSteps - 1);
            else
                v = (float) juce::jlimit (0.0, 1.0, (engine->liveDelaySeconds (sel) * 1000.0 - 1.0) / 999.0);
        }
        // only knobs the modulation actually moves go live
        knobs[i]->setLive (std::abs (v - knobPosition (slot, pi)) > 1.0e-4f || knobs[i]->isLive() ? v : -1.0f);
    }
    return true;
}

int DetailPanel::graphHeight() const
{
    // Squeeze toward 200 when the panel is tall; floor at 120 so the controls
    // (not the graph) are what scrolls when the panel is short.
    const int avail = getHeight() - 39 - 24;     // header + top/bottom (12 each) margins
    return juce::jlimit (120, 200, avail - (12 + knobRowH() + extraControlsH()));
}

int DetailPanel::contentHeight() const
{
    return 39 + 12 + graphHeight() + 12 + knobRowH() + extraControlsH() + 12;   // header + margins + graph + controls
}

int DetailPanel::knobRowH() const
{
    return (knobs.isEmpty() && tailKnob == nullptr) ? 0 : 70;   // the LFO has no knob row of its own
}

int DetailPanel::extraControlsH() const
{
    int h = 0;
    for (size_t grp = 0; grp < segParams.size(); ++grp) h += 8 + 24;
    if (! tailButtons.isEmpty()) h += 8 + 24;
    if (lfoEditor != nullptr)    h += (knobRowH() > 0 ? 14 : 0) + LfoEditor::preferredHeight();
    if (throwsEditor != nullptr) h += ThrowsEditor::preferredHeight();
    return h;
}

int DetailPanel::maxScroll() const
{
    return juce::jmax (0, contentHeight() - getHeight());
}

void DetailPanel::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    const int prev = scrollY;
    scrollY = juce::jlimit (0, maxScroll(), scrollY - juce::roundToInt (w.deltaY * 120.0f));
    if (scrollY != prev) { resized(); repaint(); }
}

void DetailPanel::resized()
{
    scrollY = juce::jlimit (0, maxScroll(), scrollY);
    powerB.setBounds (13, 10, 40, 18);            // fixed: same spot in every effect's header
    auto body = getLocalBounds().withTrimmedTop (39).reduced (13, 12);
    body.setY (body.getY() - scrollY);
    body.setHeight (contentHeight());            // natural height so rows below land correctly
    body.removeFromTop (graphHeight());
    body.removeFromTop (12);
    auto row = body.removeFromTop (knobRowH());
    // 54 px knobs, 9 px apart; squeezed (down to 46 / 3) when an effect has more than fit.
    const int nKnobs = knobs.size() + (tailKnob != nullptr ? 1 : 0);
    int kw = 54, kg = 9;
    if (nKnobs * kw + (nKnobs - 1) * kg > row.getWidth())
    {
        kg = 3;
        kw = juce::jmax (46, (row.getWidth() - (nKnobs - 1) * kg) / juce::jmax (1, nKnobs));
    }
    for (auto* k : knobs) { k->setBounds (row.removeFromLeft (kw)); row.removeFromLeft (kg); }
    if (tailKnob != nullptr) { tailKnob->setBounds (row.removeFromLeft (kw)); row.removeFromLeft (kg); }
    int sb = 0;
    for (size_t grp = 0; grp < segParams.size(); ++grp)
    {
        body.removeFromTop (8);
        auto segRow = body.removeFromTop (24);
        segRow.removeFromLeft (62);   // label space (drawn in paint)
        for (int o = 0; o < segCounts[grp] && sb < segButtons.size(); ++o, ++sb)
        {
            segButtons[sb]->setBounds (segRow.removeFromLeft (44));
            segRow.removeFromLeft (4);
        }
    }
    if (! tailButtons.isEmpty())
    {
        body.removeFromTop (8);
        auto tailRow = body.removeFromTop (24);
        tailRow.removeFromLeft (62);              // label space (drawn in paint)
        for (auto* b : tailButtons)
        {
            b->setBounds (tailRow.removeFromLeft (44));
            tailRow.removeFromLeft (4);
        }
    }
    if (throwsEditor != nullptr)
        throwsEditor->setBounds (body.removeFromTop (ThrowsEditor::preferredHeight()));
    if (lfoEditor != nullptr)
    {
        if (knobRowH() > 0) body.removeFromTop (14);
        lfoEditor->setBounds (body.removeFromTop (LfoEditor::preferredHeight()));
    }
}

void DetailPanel::paintOverChildren (Graphics& g)
{
    // While a synced Delay's Time is being stepped, ring the division that is sounding now.
    if (engine == nullptr) return;
    const int liveIdx = engine->liveDelaySyncIndex (engine->selectedSlot());
    if (liveIdx <= 0) return;
    int btn = 0;
    for (size_t grp = 0; grp < segParams.size(); ++grp)
    {
        if (segParams[grp] == 5 && btn + liveIdx < segButtons.size())
        {
            auto r = segButtons[btn + liveIdx]->getBounds().toFloat().expanded (2.0f);
            g.setColour (colour::accentLight);
            g.drawRoundedRectangle (r, 4.0f, 2.0f);
            return;
        }
        btn += segCounts[grp];
    }
}

juce::Rectangle<float> DetailPanel::graphBounds() const
{
    auto body = getLocalBounds().withTrimmedTop (39).reduced (13, 12);
    body.setY (body.getY() - scrollY);
    return body.removeFromTop (graphHeight()).toFloat();
}

void DetailPanel::mouseDown (const juce::MouseEvent& e) { handleGraphDrag (e); }
void DetailPanel::mouseDrag (const juce::MouseEvent& e) { handleGraphDrag (e); }

// Drag anywhere on the graph as an alternative to the knobs. X/Y map to the two most
// musical params per effect.
void DetailPanel::handleGraphDrag (const juce::MouseEvent& e)
{
    if (engine == nullptr) return;
    const auto gb = graphBounds();
    if (! gb.contains (e.position)) return;

    const int sel = engine->selectedSlot();
    const auto& slot = engine->rack().slots()[sel];
    if (! fxInfo (slot.type).implemented) return;

    const float nx = juce::jlimit (0.0f, 1.0f, (e.position.x - gb.getX()) / gb.getWidth());
    const float ny = juce::jlimit (0.0f, 1.0f, 1.0f - (e.position.y - gb.getY()) / gb.getHeight());

    switch (slot.type)
    {
        case FxType::Filter:     engine->rackSetParam (sel, 0, nx); engine->rackSetParam (sel, 1, ny); break; // cutoff / reso
        case FxType::Distortion: engine->rackSetParam (sel, 0, ny); engine->rackSetParam (sel, 1, nx); break; // drive / tone
        case FxType::Bitcrush:   engine->rackSetParam (sel, 0, ny); engine->rackSetParam (sel, 1, nx); break; // bits / rate
        case FxType::Mod:        engine->rackSetParam (sel, 0, nx); engine->rackSetParam (sel, 1, ny); break; // rate / depth
        case FxType::Throws:     // X picks a step and turns it on, Y = send
        {
            const int st = juce::jlimit (0, throws::kSteps - 1, (int) (nx * throws::kSteps));
            engine->rackSetParam (sel, throws::pStep0 + st, 1.0f);
            engine->rackSetParam (sel, throws::pSend, ny);
            break;
        }
        case FxType::Lfo:        // X = rate (free only), Y = depth
            if (std::round (slot.params[(size_t) lfo::pSync]) < 0.5f) engine->rackSetParam (sel, lfo::pRate, nx);
            engine->rackSetParam (sel, lfo::pDepth, ny);
            break;
        case FxType::Ducker:     engine->rackSetParam (sel, 0, 1.0f - ny); engine->rackSetParam (sel, 2, nx); break; // depth (drag down) / release
        case FxType::Delay:   // X = time (free) or division (synced), Y = feedback
        {
            const int syncIdx = (int) std::round (slot.params.size() > 5 ? slot.params[5] : 0.0f);
            if (syncIdx <= 0) engine->rackSetParam (sel, 0, nx);
            else
            {
                const int idx = delaySyncIndexForRank (juce::roundToInt (nx * (kDelaySyncSteps - 1)));
                if (idx != syncIdx) engine->rackSetParam (sel, 5, (float) idx);   // X flicks the division
            }
            engine->rackSetParam (sel, 1, ny);
            break;
        }
        default: break;
    }
}

void DetailPanel::paint (Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    drawPanel (g, b, colour::panel, colour::border);
    if (engine == nullptr) return;

    const auto& slot = engine->rack().slots()[engine->selectedSlot()];
    const auto& info = fxInfo (slot.type);
    const bool impl = info.implemented;

    auto header = getLocalBounds().removeFromTop (38).reduced (13, 0);
    header.removeFromLeft (40 + 10);              // ON/OFF button (a child component)
    g.setColour (slot.on ? colour::ink : colour::faint); g.setFont (monoFont (11.0f, true));
    g.drawText (info.name, header.removeFromLeft (90), Justification::centredLeft);
    auto badge = header.removeFromLeft (64).withSizeKeepingCentre (60, 16).toFloat();
    drawPanel (g, badge, colour::buttonNeutral2, Colour (0xff34322e), 2.0f);
    g.setColour (colour::faint); g.setFont (monoFont (7.5f, true));
    g.drawText ("BUILT-IN", badge, Justification::centred);
    juce::String hint = impl ? "drag the graph or knobs" : "full effect in v1.5";
    bool hintAccent = false;
    if (impl && slot.type == FxType::Delay)
    {
        const double sec = sa::delayTimeSeconds (slot.params, engine->tempo());
        const int syncIdx = (int) std::round (slot.params.size() > 5 ? slot.params[5] : 0.0f);
        hint = (syncIdx <= 0 ? juce::String ("free  ") : (juce::String (info.params[5].options[syncIdx]) + "  "))
             + juce::String (juce::roundToInt (sec * 1000.0)) + " ms";
        const int liveIdx = engine->liveDelaySyncIndex (engine->selectedSlot());   // LFO / transformer stepping
        if (liveIdx > 0 && liveIdx != syncIdx)
        {
            hint = juce::String (info.params[5].options[syncIdx]) + "  ->  now " + info.params[5].options[liveIdx] + "  "
                 + juce::String (juce::roundToInt (delaySyncBeats (liveIdx) * 60000.0 / juce::jmax (1.0, engine->tempo()))) + " ms";
            if ((int) std::round (slot.params.size() > 7 ? slot.params[7] : 0.0f) == 3)   // Pitch: the loop's interval
            {
                const int st = juce::roundToInt (12.0 * std::log2 (delaySyncBeats (syncIdx) / delaySyncBeats (liveIdx)));
                hint << "  " << (st > 0 ? "+" : "") << st << " st";
            }
        }
        hintAccent = true;
    }
    g.setColour (hintAccent ? colour::accent : colour::faint); g.setFont (monoFont (8.5f, hintAccent));
    g.drawText (hint, header, Justification::centredRight);

    g.setColour (colour::borderSubtle);
    g.fillRect (0.0f, 38.0f, (float) getWidth(), 1.0f);

    {
        Graphics::ScopedSaveState clip (g);
        g.reduceClipRegion (0, 39, getWidth(), getHeight() - 39);   // scrolled content stays below the header

        auto graph = graphBounds();
        const bool dyn = impl && (slot.type == FxType::Compression || slot.type == FxType::Limiter);
        juce::Rectangle<float> meterArea;
        if (dyn) { meterArea = graph.removeFromRight (90.0f); graph.removeFromRight (10.0f); }   // OUT + GR meters
        drawPanel (g, graph, colour::well, colour::borderSubtle, 3.0f);
        g.setColour (Colour (0x0dffffff));
        g.fillRect (graph.getX(), graph.getCentreY(), graph.getWidth(), 1.0f);
        g.fillRect (graph.getCentreX(), graph.getY(), 1.0f, graph.getHeight());

        if (impl)
        {
            // While playing, morph the graph with the transformer modulation at the playhead.
            const bool morphing = engine->isSlotModulated (engine->selectedSlot()) && engine->isPlaying();
            std::vector<float> live;
            if (morphing) live = engine->liveParams (engine->selectedSlot());
            drawFxGraph (g, graph, slot, morphing ? &live : nullptr,
                         slot.type == FxType::Delay ? engine->liveDelaySeconds (engine->selectedSlot()) : -1.0,
                         engine->tempo());

            if (morphing)
            {
                auto tag = graph.withTrimmedTop (4.0f).withTrimmedRight (6.0f).removeFromTop (12).removeFromRight (54);
                g.setColour (colour::accent); g.setFont (monoFont (8.0f, true));
                g.drawText ("~ LIVE", tag, Justification::centredRight);
            }
        }
        else
        {
            g.setColour (colour::faint); g.setFont (monoFont (11.0f));
            g.drawText ("passthrough - full effect arrives in v1.5", graph.toNearestInt(), Justification::centred);
        }

        // Output-level + gain-reduction meters for the dynamics processors. Live at the playhead
        // while playing; otherwise hold the peak/max from the last render.
        if (dyn)
        {
            const int    s       = engine->selectedSlot();
            const bool   playing = engine->isPlaying();
            const int    pos     = (int) (engine->positionSeconds() * engine->sampleRate());
            const double nowMs   = juce::Time::getMillisecondCounterHiRes();
            const float  peakOut = engine->meterPeakOutDb (s);   // absolute hold line (whole render)
            const float  maxGr   = engine->meterMaxGrDb   (s);

            if (meterSlot != s) { meterSlot = s; outPeakDb = -120.0f; grPeakDb = 0.0f; outStampMs = grStampMs = nowMs; clipStampMs = -1.0e9; }

            const float outInst = playing ? engine->meterOutDbAt (s, pos) : peakOut;
            const float grInst  = playing ? engine->meterGrDbAt  (s, pos) : maxGr;

            // Peak-hold ballistics: jump to a new peak, hold ~1 s, then decay — so the bar and the
            // readout pause on the recent max instead of jiggling every frame. Stopped = static hold.
            auto ballistic = [&] (float inst, float& peak, double& stamp, float floorDb) -> float
            {
                if (! playing) return inst;
                const double since = nowMs - stamp;
                float decayed = (since <= 1000.0) ? peak : peak - 24.0f * (float) ((since - 1000.0) / 1000.0);
                decayed = juce::jmax (decayed, floorDb);
                if (inst >= decayed) { peak = inst; stamp = nowMs; return inst; }
                return decayed;
            };
            const float outShow = ballistic (outInst, outPeakDb, outStampMs, -120.0f);
            const float grShow  = ballistic (grInst,  grPeakDb,  grStampMs,   0.0f);

            // Clipping warning: within 2 dB of 0 dBFS -> red glow that lingers ~1 s after the peak.
            if (playing && outInst >= -2.0f) clipStampMs = nowMs;
            const float glow = playing ? (float) juce::jlimit (0.0, 1.0, 1.0 - (nowMs - clipStampMs) / 1000.0)
                                       : (peakOut >= -2.0f ? 1.0f : 0.0f);

            auto bar = [&] (juce::Rectangle<float> c, const char* lab, float frac, bool downward,
                            Colour fill, juce::String txt, float holdFrac, float glowAmt)
            {
                auto labR = c.removeFromBottom (12);
                auto valR = c.removeFromBottom (13); c.removeFromBottom (2);
                if (glowAmt > 0.0f) { g.setColour (Colour (0xffe2483a).withAlpha (0.55f * glowAmt)); g.fillRoundedRectangle (c.expanded (3.0f), 4.0f); }
                drawPanel (g, c, colour::well2, glowAmt > 0.0f ? Colour (0xffe2483a) : colour::borderSubtle, 2.0f);
                auto inner = c.reduced (2.0f);
                frac = juce::jlimit (0.0f, 1.0f, frac);
                auto f = inner; auto fillR = downward ? f.removeFromTop (inner.getHeight() * frac)
                                                      : f.removeFromBottom (inner.getHeight() * frac);
                g.setColour (glowAmt > 0.5f ? Colour (0xffe2483a) : fill); g.fillRect (fillR);
                holdFrac = juce::jlimit (0.0f, 1.0f, holdFrac);               // absolute peak/max hold line
                const float hy = downward ? inner.getY() + inner.getHeight() * holdFrac
                                          : inner.getBottom() - inner.getHeight() * holdFrac;
                g.setColour (fill.brighter (0.5f)); g.fillRect (inner.getX(), hy - 0.5f, inner.getWidth(), 1.0f);
                g.setColour (colour::faint); g.setFont (monoFont (8.0f, true)); g.drawText (lab, labR, Justification::centred);
                g.setColour (glowAmt > 0.5f ? Colour (0xffe2483a) : colour::ink); g.setFont (monoFont (8.5f, true)); g.drawText (txt, valR, Justification::centred);
            };

            auto col   = meterArea;
            auto outCol = col.removeFromLeft (col.getWidth() * 0.5f).reduced (3.0f, 0.0f);
            auto grCol  = col.reduced (3.0f, 0.0f);
            const float outFrac = juce::jlimit (0.0f, 1.0f, (outShow + 48.0f) / 48.0f);   // -48..0 dBFS
            const float pkFrac  = juce::jlimit (0.0f, 1.0f, (peakOut + 48.0f) / 48.0f);
            const float grSpan  = 18.0f;                                                  // 0..-18 dB GR
            bar (outCol, "OUT", outFrac, false, colour::accent,
                 outShow <= -119.0f ? juce::String ("--") : juce::String (juce::roundToInt (outShow)),
                 pkFrac, glow);
            bar (grCol, "GR", grShow / grSpan, true, Colour (0xffd49a52),
                 grShow < 0.05f ? juce::String ("0") : "-" + juce::String (juce::roundToInt (grShow)),
                 maxGr / grSpan, 0.0f);
        }

        // segmented control labels (Type / Sync / Mode) to the left of each group
        int sb = 0;
        for (size_t grp = 0; grp < segParams.size(); ++grp)
        {
            if (sb < segButtons.size())
            {
                auto first = segButtons[sb]->getBounds();
                g.setColour (colour::faint); g.setFont (monoFont (8.5f, true));
                g.drawText (info.params[(size_t) segParams[grp]].label,
                            juce::Rectangle<int> (13, first.getY(), first.getX() - 13 - 4, first.getHeight()),
                            Justification::centredLeft);
            }
            sb += segCounts[grp];
        }

        // TAIL row label + what the current mode does to the sample length.
        if (! tailButtons.isEmpty())
        {
            auto first = tailButtons[0]->getBounds();
            g.setColour (colour::faint); g.setFont (monoFont (8.5f, true));
            g.drawText ("Tail", juce::Rectangle<int> (13, first.getY(), first.getX() - 13 - 4, first.getHeight()),
                        Justification::centredLeft);

            const auto& last = tailButtons.getLast()->getBounds();
            const char* note = slot.tailMode == TailMode::Off  ? "stops at the region - tail still computed"
                             : slot.tailMode == TailMode::Full ? "extends by its natural ring-out"
                             : slot.tailMode == TailMode::Time ? "extends by exactly the dialled time"
                                                               : "extends by a multiple of the region";
            g.setColour (colour::faint2); g.setFont (monoFont (8.0f));
            g.drawText (note, juce::Rectangle<int> (last.getRight() + 10, last.getY(),
                                                    getWidth() - last.getRight() - 20, last.getHeight()),
                        Justification::centredLeft);
        }
    }

    // Scrollbar thumb when the controls overflow.
    if (const int ms = maxScroll(); ms > 0)
    {
        const float viewH = (float) (getHeight() - 39);
        const float contentH = (float) (contentHeight() - 39);
        const float thumbH = juce::jmax (24.0f, viewH * viewH / contentH);
        const float thumbY = 39.0f + (viewH - thumbH) * (float) scrollY / (float) ms;
        g.setColour (Colour (0x33ffffff));
        g.fillRoundedRectangle ((float) getWidth() - 5.0f, thumbY, 3.0f, thumbH, 1.5f);
    }
}

// ===================== MUTATE AFFECTS =====================
void MutateStrip::paint (Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    // One framed "MUTATE" module (accent border) so DEPTH + AFFECTS read as a single
    // driver -> targets system rather than two unrelated rows of buttons.
    drawPanel (g, b, colour::panelAlt2, colour::accent.withAlpha (0.30f));

    auto area = getLocalBounds();

    // module legend
    auto title = area.removeFromTop (16).reduced (12, 0);
    g.setColour (colour::accent); g.setFont (monoFont (9.0f, true));
    g.drawText ("MUTATE", title.withTrimmedTop (2), Justification::topLeft);

    area = area.reduced (12, 0);
    area.removeFromBottom (7);

    // DEPTH = one continuous mutation-severity scale; Gentle/Vibing/Massive/Unsafe are
    // named zones along it. This IS the old "amount" knob — a single value, two reads:
    // drag the handle for fine control, or click a zone to snap. (Interaction lands later.)
    auto depthRow = area.removeFromTop (24);
    g.setColour (colour::faint); g.setFont (monoFont (8.5f, true));
    g.drawText ("DEPTH", depthRow.removeFromLeft (60), Justification::centredLeft);
    depthRow.removeFromLeft (6);
    auto pctArea = depthRow.removeFromRight (42);
    depthRow.removeFromRight (8);
    auto track = depthRow.withSizeKeepingCentre (depthRow.getWidth(), 22).toFloat();
    trackRect = track;   // cache for dragging
    drawPanel (g, track, colour::well2, colour::borderSubtle, 4.0f);

    const float severity = depth; // live mutation-severity value
    const char* zones[] = { "Gentle", "Vibing", "Massive", "Unsafe" };
    const int activeZone = juce::jlimit (0, 3, (int) (severity * 4.0f));
    auto fill = track.reduced (1.5f);
    g.setColour (colour::accent.withAlpha (0.16f));
    g.fillRoundedRectangle (fill.withWidth (fill.getWidth() * severity), 3.0f); // "how hard" fill
    const float zw = track.getWidth() / 4.0f;
    for (int i = 0; i < 4; ++i)
    {
        auto z = track.withX (track.getX() + i * zw).withWidth (zw);
        const bool active = (i == activeZone);
        g.setColour (active ? colour::accent : colour::faint);
        g.setFont (monoFont (8.5f, active));
        g.drawText (zones[i], z.toNearestInt(), Justification::centred);
        if (i > 0) { g.setColour (colour::borderSubtle); g.drawLine (z.getX(), track.getY() + 3.0f, z.getX(), track.getBottom() - 3.0f, 1.0f); }
    }
    const float apexX = track.getX() + severity * track.getWidth(); // handle = funnel apex
    g.setColour (colour::accent);
    g.fillRect (apexX - 1.0f, track.getY() - 2.0f, 2.0f, track.getHeight() + 4.0f);
    g.fillEllipse (apexX - 4.0f, track.getY() - 4.0f, 8.0f, 8.0f);
    g.setFont (monoFont (9.5f, true));
    g.drawText (String (juce::roundToInt (severity * 100)) + "%", pctArea, Justification::centred);

    // AFFECTS row (the targets)
    auto affectsRow = area.removeFromBottom (24);
    g.setColour (colour::faint); g.setFont (monoFont (8.5f, true));
    g.drawText ("AFFECTS", affectsRow.removeFromLeft (60), Justification::centredLeft);
    affectsRow.removeFromLeft (6);

    // FUNNEL: the selected depth fans down and spreads across the whole affects span.
    auto funnel = area; // middle band between the two rows
    const float topY = (float) funnel.getY();
    const float botY = (float) funnel.getBottom() - 1.0f;
    const float ax0 = (float) affectsRow.getX();
    const float ax1 = (float) affectsRow.getRight();
    juce::Path fp;
    fp.startNewSubPath (apexX - 7.0f, topY);
    fp.lineTo (apexX + 7.0f, topY);
    fp.lineTo (ax1, botY);
    fp.lineTo (ax0, botY);
    fp.closeSubPath();
    g.setColour (colour::accent.withAlpha (0.10f));
    g.fillPath (fp);
    g.setColour (colour::accent.withAlpha (0.45f));
    g.drawLine (apexX - 7.0f, topY, ax0, botY, 1.2f);
    g.drawLine (apexX + 7.0f, topY, ax1, botY, 1.2f);
    // small downward chevron at the apex (force pushing down)
    g.setColour (colour::accent);
    g.drawLine (apexX - 3.5f, topY + 0.5f, apexX, topY + 4.0f, 1.4f);
    g.drawLine (apexX + 3.5f, topY + 0.5f, apexX, topY + 4.0f, 1.4f);

    // affects chips (lit = enabled scope)
    auto r = affectsRow;
    const char* chips[] = { "Everything", "Plug-ins", "Filter", "Envelopes", "Dynamics",
                            "Crossfades", "Timing", "Pitch", "Mangle", "Tail" };
    for (int i = 0; i < 10; ++i)
    {
        const String label (chips[i]);
        const int w = label.length() * 6 + 18; // mono ~6px/char at 9px
        auto chip = r.removeFromLeft (w).withSizeKeepingCentre (w, 22); r.removeFromLeft (6);
        chipRects[i] = chip;
        if (scopeFlags[i])
            pseudoButton (g, chip.toFloat(), label, colour::accent, colour::accentLight, Colour (0xff1a1410), 9.0f);
        else
            pseudoButton (g, chip.toFloat(), label, colour::accentTint.withAlpha (0.12f),
                          colour::accent.withAlpha (0.4f), Colour (0xffcf9a6a), 9.0f);
    }
}

void MutateStrip::mouseDown (const juce::MouseEvent& e)
{
    for (int i = 0; i < 10; ++i)
        if (chipRects[i].contains (e.getPosition()))
        {
            if (i == 0)   // Everything is the master: turn it on, clear the rest
            {
                scopeFlags[0] = true;
                for (int k = 1; k < 10; ++k) scopeFlags[k] = false;
            }
            else
            {
                scopeFlags[i] = ! scopeFlags[i];
                scopeFlags[0] = false;                       // a specific scope means "not Everything"
                bool anySpecific = false;
                for (int k = 1; k < 10; ++k) anySpecific |= scopeFlags[k];
                if (! anySpecific) scopeFlags[0] = true;     // none left -> back to Everything
            }
            repaint();
            if (onChanged) onChanged();
            return;
        }
    mouseDrag (e);   // otherwise treat as a depth-slider grab
}

void MutateStrip::mouseDrag (const juce::MouseEvent& e)
{
    if (trackRect.isEmpty()) return;
    if (! trackRect.expanded (4.0f, 10.0f).contains (e.position)) return;
    depth = juce::jlimit (0.0f, 1.0f, (e.position.x - trackRect.getX()) / trackRect.getWidth());
    repaint();
    if (onChanged) onChanged();
}

// ===================== VARIATIONS (M4) =====================
int VariationsPanel::maxScroll() const
{
    const int total = vars ? (int) vars->size() : 0;
    const int viewH = getHeight() - listTop() - footerH();
    return juce::jmax (0, total * dim::varRowH - viewH);
}

int VariationsPanel::rowAt (juce::Point<int> p) const
{
    if (p.y < listTop() || p.y >= getHeight() - footerH()) return -1;
    const int r = (p.y - listTop() + scrollY) / dim::varRowH;
    const int total = vars ? (int) vars->size() : 0;
    return (r >= 0 && r < total) ? r : -1;
}

// Top footer row is split: MUTATE (left) + "+ ADD THIS" (right). Bottom row: WRITE + PLAY ALL.
juce::Rectangle<int> VariationsPanel::mutateBtn() const { const int ft = getHeight() - footerH(); const int w = getWidth() - 28; return { 14, ft + 12, juce::roundToInt (w * 0.60f), 42 }; }
juce::Rectangle<int> VariationsPanel::addBtn()    const { const int ft = getHeight() - footerH(); const int w = getWidth() - 28; const int mw = juce::roundToInt (w * 0.60f); return { 14 + mw + 8, ft + 12, w - mw - 8, 42 }; }
juce::Rectangle<int> VariationsPanel::playAllBtn() const { const int ft = getHeight() - footerH(); return { getWidth() - 14 - 110, ft + 64, 110, 24 }; }
juce::Rectangle<int> VariationsPanel::writeBtn()  const { const int ft = getHeight() - footerH(); return { 14, ft + 64, (getWidth() - 28) - 110 - 8, 24 }; }

void VariationsPanel::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    const int prev = scrollY;
    scrollY = juce::jlimit (0, maxScroll(), scrollY - juce::roundToInt (w.deltaY * (float) dim::varRowH * 3.0f));
    if (scrollY != prev) repaint();
}

void VariationsPanel::mouseDown (const juce::MouseEvent& e)
{
    if (mutateBtn().contains (e.getPosition()))  { if (onMutate) onMutate(); return; }
    if (addBtn().contains (e.getPosition()))     { if (onAddThis) onAddThis(); return; }
    if (writeBtn().contains (e.getPosition()))   { if (onWrite) onWrite(); return; }
    if (playAllBtn().contains (e.getPosition())) { if (onPlayAll) onPlayAll(); return; }

    const int row = rowAt (e.getPosition());
    if (row < 0) return;
    const int W = getWidth();
    if (e.x >= W - 13 - 22)                                   { if (onToggleMute) onToggleMute (row); }    // M
    else if (e.x >= 13 + 24 + 8 && e.x < 13 + 24 + 8 + 22)   { if (onToggleSelect) onToggleSelect (row); } // KEEP, beside play
    else                                                     { if (onRecall) onRecall (row); }             // recall recipe + audition
}

void VariationsPanel::paint (Graphics& g)
{
    g.setColour (colour::panelAlt);
    g.fillRect (getLocalBounds());

    const int total = vars ? (int) vars->size() : 0;
    int selected = 0, candidates = 0;
    if (vars) for (auto& v : *vars) { if (v.selected) ++selected; if (! v.baseline) ++candidates; }

    // header
    auto header = getLocalBounds().removeFromTop (48).reduced (14, 0);
    g.setColour (juce::Colours::black); g.fillRect (0, 47, getWidth(), 1);
    sectionLabel (g, "VARIATIONS", header.removeFromLeft (110), colour::dim, 11.0f);
    g.setColour (colour::faint); g.setFont (monoFont (9.5f));
    g.drawText (status.isNotEmpty() ? status : (String (candidates) + " candidates"),
                header.removeFromLeft (130), Justification::centredLeft);
    // favourited / in the list — no cap, so the right-hand number is just how many there are
    g.setColour (selected > 0 ? colour::success : colour::faint); g.setFont (monoFont (13.0f, true));
    g.drawText (String (selected) + " / " + String (total), header.removeFromRight (60), Justification::centredRight);
    header.removeFromRight (8);
    g.setColour (colour::faint); g.setFont (monoFont (9.0f));
    g.drawText ("FAVOURITES", header.removeFromRight (78), Justification::centredRight);

    // list (scrolled, clipped between header and footer)
    {
        Graphics::ScopedSaveState clip (g);
        g.reduceClipRegion (0, listTop(), getWidth(), getHeight() - listTop() - footerH());

        if (total == 0)
        {
            g.setColour (colour::faint2); g.setFont (monoFont (10.0f));
            g.drawText ("press MUTATE to generate variations",
                        juce::Rectangle<int> (0, listTop(), getWidth(), 40), Justification::centred);
        }

        int y = listTop() - scrollY;
        for (int i = 0; i < total; ++i, y += dim::varRowH)
        {
            const auto& v = (*vars)[(size_t) i];
            juce::Rectangle<int> rowR (0, y, getWidth(), dim::varRowH);
            const bool sel = v.selected;
            const bool active = (i == activeRow);
            const bool base = v.baseline;
            if (base)        { g.setColour (Colour (0xff211f1b)); g.fillRect (rowR); }     // pinned-anchor tint
            else if (sel)    { g.setColour (colour::accentTint.withAlpha (0.07f)); g.fillRect (rowR); }
            if (active)      { g.setColour (colour::accent.withAlpha (0.12f)); g.fillRect (rowR); }   // LIVE row
            g.setColour (active ? colour::accentLight : (sel ? colour::accent : juce::Colours::transparentBlack));
            g.fillRect (rowR.getX(), rowR.getY(), 3, rowR.getHeight());
            g.setColour (colour::hairline); g.fillRect (rowR.getX(), rowR.getBottom() - 1, rowR.getWidth(), 1);

            auto row = rowR.reduced (13, 0);
            auto play = row.removeFromLeft (24).withSizeKeepingCentre (24, 24).toFloat();
            g.setColour (active ? colour::accent : colour::buttonNeutral2); g.fillEllipse (play);
            g.setColour (active ? colour::accentLight : Colour (0xff3a3833)); g.drawEllipse (play.reduced (0.5f), 1.0f);
            g.setColour (active ? Colour (0xff1a1410) : Colour (0xffa8a59d)); g.setFont (uiFont (8.0f));
            g.drawText (active ? "*" : ">", play, Justification::centred);
            row.removeFromLeft (8);
            auto fav = row.removeFromLeft (22).withSizeKeepingCentre (22, 22).toFloat();   // KEEP, beside play
            g.setColour (sel ? colour::accent.withAlpha (0.25f) : colour::buttonNeutral2); g.fillEllipse (fav);
            g.setColour (sel ? colour::accent : Colour (0xff38352f)); g.drawEllipse (fav.reduced (0.5f), 1.0f);
            row.removeFromLeft (9);
            g.setColour (active ? colour::accentLight : (sel ? colour::accent : colour::faint));
            g.setFont (monoFont (10.0f, sel || active || base));
            g.drawText (String (v.number).paddedLeft ('0', 2), row.removeFromLeft (18), Justification::centred);
            row.removeFromLeft (9);

            auto mute = row.removeFromRight (22).withSizeKeepingCentre (22, 22).toFloat();
            drawPanel (g, mute, v.muted ? colour::accentTint : colour::buttonNeutral2, Colour (0xff38352f), 4.0f);
            g.setColour (v.muted ? colour::accent : Colour (0xff4a4843)); g.setFont (monoFont (9.0f, true));
            g.drawText ("M", mute, Justification::centred);
            row.removeFromRight (8);
            g.setColour (sel ? Colour (0xffcfccc4) : colour::faint); g.setFont (monoFont (10.0f));
            g.drawText (v.name, row.removeFromRight (104), Justification::centredLeft);

            // mini-waveform from the candidate's peaks
            auto wv = row.toFloat().reduced (4.0f, 8.0f);
            const auto& pk = v.peaks;
            if (! pk.empty() && wv.getWidth() > 2.0f)
            {
                g.setColour ((sel ? colour::accent : colour::faint).withAlpha (v.muted ? 0.3f : 1.0f));
                const int cols = (int) wv.getWidth();
                for (int c = 0; c < cols; ++c)
                {
                    const int pi = juce::jlimit (0, (int) pk.size() - 1, c * (int) pk.size() / juce::jmax (1, cols));
                    const float bh = juce::jmax (1.0f, pk[(size_t) pi] * wv.getHeight());
                    g.fillRect (wv.getX() + (float) c, wv.getCentreY() - bh * 0.5f, 1.0f, bh);
                }
            }
        }
    }

    // footer
    const int ft = getHeight() - footerH();
    g.setColour (colour::panelAlt2); g.fillRect (0, ft, getWidth(), footerH());
    g.setColour (juce::Colours::black); g.fillRect (0, ft, getWidth(), 1);

    auto gen = mutateBtn().toFloat();
    drawPanel (g, gen, colour::buttonNeutral2, colour::accent);
    g.setColour (colour::accent); g.setFont (monoFont (12.5f, true));
    g.drawText ("MUTATE", gen.removeFromLeft (gen.getWidth() * 0.46f), Justification::centred);
    g.setColour (Colour (0xff8c8980)); g.setFont (monoFont (8.5f));
    g.drawText (mutateInfo.isNotEmpty() ? mutateInfo : (candidates > 0 ? (String (candidates) + " candidates") : "generate a batch"),
                gen, Justification::centred);

    // capture the live settings as a new variation
    pseudoButton (g, addBtn().toFloat(), "+ ADD THIS",
                  colour::buttonNeutral2, colour::accent.withAlpha (0.6f), colour::accentLight, 10.5f);

    int favs = 0;
    if (vars != nullptr) for (const auto& v : *vars) if (v.selected) ++favs;
    pseudoButton (g, writeBtn().toFloat(), favs > 0 ? "WRITE SELECTED  ->" : "WRITE THIS SOUND  ->",
                  colour::accent, colour::accentLight, Colour (0xff1a1410), 11.0f);
    pseudoButton (g, playAllBtn().toFloat(), playlistActive ? "STOP ALL" : "PLAY ALL",
                  playlistActive ? colour::accent : colour::buttonNeutral,
                  playlistActive ? colour::accentLight : colour::border,
                  playlistActive ? Colour (0xff1a1410) : Colour (0xffbfbcb5), 10.5f);
}

// ===================== INPUTS browser (M3b) =====================
namespace { constexpr int kInRowH = 28; }

InputsPanel::InputsPanel()
{
    // The starting folder comes from the owner (MainComponent, via AppSettings) — listing a
    // placeholder here first would trip a macOS folder-access prompt for a folder never shown.
}

void InputsPanel::setFolder (const juce::File& f)
{
    if (! f.isDirectory()) return;
    folder = f;
    scrollY = 0;
    refreshListing();
    repaint();
}

void InputsPanel::refreshListing()
{
    dirs.clear(); files.clear();
    if (folder.isDirectory())
    {
        dirs  = folder.findChildFiles (juce::File::findDirectories, false);
        files = folder.findChildFiles (juce::File::findFiles, false, "*.wav;*.aif;*.aiff");
        auto byName = [] (const juce::File& a, const juce::File& b) { return a.getFileName().compareIgnoreCase (b.getFileName()) < 0; };
        std::sort (dirs.begin(),  dirs.end(),  byName);
        std::sort (files.begin(), files.end(), byName);
    }
    const auto parent = folder.getParentDirectory();
    hasParent = (parent.isDirectory() && parent != folder);
}

int InputsPanel::rowCount() const { return (hasParent ? 1 : 0) + dirs.size() + files.size(); }

int InputsPanel::maxScroll() const
{
    return juce::jmax (0, rowCount() * kInRowH - (getHeight() - listTop()));
}

int InputsPanel::rowAt (juce::Point<int> p) const
{
    if (p.y < listTop()) return -1;
    const int r = (p.y - listTop() + scrollY) / kInRowH;
    return (r >= 0 && r < rowCount()) ? r : -1;
}

juce::Rectangle<int> InputsPanel::folderBtnBounds() const
{
    return juce::Rectangle<int> (getWidth() - 13 - 64, 11, 64, 18);
}

void InputsPanel::activateRow (int row)
{
    if (row < 0) return;
    if (hasParent && row == 0) { setFolder (folder.getParentDirectory()); return; }
    const int di = row - (hasParent ? 1 : 0);
    if (di < dirs.size()) { setFolder (dirs[di]); return; }
    const int fi = di - dirs.size();
    if (fi >= 0 && fi < files.size())
    {
        loaded = files[fi];
        if (onLoadFile) onLoadFile (loaded);
        repaint();
    }
}

void InputsPanel::step (int dir)
{
    if (files.isEmpty()) return;
    const int cur = files.indexOf (loaded);
    const int next = (cur < 0) ? (dir > 0 ? 0 : files.size() - 1)
                               : juce::jlimit (0, files.size() - 1, cur + dir);
    loaded = files[next];
    if (onLoadFile) onLoadFile (loaded);

    const int y = ((hasParent ? 1 : 0) + dirs.size() + next) * kInRowH;   // keep it visible
    const int viewH = getHeight() - listTop();
    if (y < scrollY) scrollY = y;
    else if (y + kInRowH > scrollY + viewH) scrollY = y + kInRowH - viewH;
    scrollY = juce::jlimit (0, maxScroll(), scrollY);
    repaint();
}

void InputsPanel::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    const int prev = scrollY;
    scrollY = juce::jlimit (0, maxScroll(), scrollY - juce::roundToInt (w.deltaY * (float) kInRowH * 3.0f));
    if (scrollY != prev) repaint();
}

void InputsPanel::mouseMove (const juce::MouseEvent& e)
{
    const int r = rowAt (e.getPosition());
    if (r != hoverRow) { hoverRow = r; repaint(); }
}

void InputsPanel::mouseDown (const juce::MouseEvent& e)
{
    if (folderBtnBounds().contains (e.getPosition()))
    {
        // Files are selectable too (a folder-only picker greys every file out, which reads as
        // "can't see my WAVs"): picking a sample opens its folder and loads it.
        chooser = std::make_unique<juce::FileChooser> ("Choose a samples folder (or a sample in it)", folder, "*.wav;*.aif;*.aiff");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories
                                  | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& fc)
                              {
                                  auto d = fc.getResult();
                                  if (d.isDirectory()) { setFolder (d); return; }
                                  if (! d.existsAsFile()) return;
                                  setFolder (d.getParentDirectory());
                                  loaded = d;
                                  if (onLoadFile) onLoadFile (d);
                                  repaint();
                              });
        return;
    }
    activateRow (rowAt (e.getPosition()));
}

void InputsPanel::paint (Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    drawPanel (g, b, colour::panel, colour::border);
    sectionLabel (g, "INPUTS", getLocalBounds().reduced (13, 11).removeFromTop (14).removeFromLeft (80), colour::accent);

    pseudoButton (g, folderBtnBounds().toFloat(), "FOLDER", colour::buttonNeutral2, Colour (0xff4a4640), colour::faint, 8.0f);

    g.setColour (colour::faint); g.setFont (monoFont (8.5f));
    g.drawText (folder.getFullPathName(), 13, 30, getWidth() - 26, 14, Justification::centredLeft, true);

    g.setColour (colour::borderSubtle);
    g.fillRect (0.0f, (float) listTop() - 4.0f, (float) getWidth(), 1.0f);

    if (rowCount() == 0)
    {
        g.setColour (colour::faint2); g.setFont (monoFont (10.0f));
        g.drawText (folder == juce::File() ? "no folder chosen - click FOLDER, or set a default in PREFS"
                                           : "no audio files in this folder",
                    getLocalBounds().withTrimmedTop (listTop()), Justification::centredTop, true);
        return;
    }

    Graphics::ScopedSaveState clip (g);
    g.reduceClipRegion (0, listTop(), getWidth(), getHeight() - listTop());

    int y = listTop() - scrollY;
    auto drawRow = [&] (const String& text, bool isDir, bool isParent, bool sel, int rowIdx)
    {
        Rectangle<int> rr (0, y, getWidth(), kInRowH - 1);
        if (sel)                     { g.setColour (colour::accentTint); g.fillRect (rr); g.setColour (colour::accent); g.fillRect (rr.removeFromLeft (3)); }
        else if (rowIdx == hoverRow) { g.setColour (Colour (0x14ffffff)); g.fillRect (rr); rr.removeFromLeft (3); }
        else                           rr.removeFromLeft (3);
        g.setColour (colour::hairline); g.fillRect (0, y + kInRowH - 1, getWidth(), 1);

        auto row = rr.reduced (10, 0);
        g.setColour (isDir ? colour::accentLight2 : colour::faint2);
        g.setFont (monoFont (9.0f, true));
        g.drawText (isParent ? "[..]" : (isDir ? "[+]" : "~"), row.removeFromLeft (22), Justification::centredLeft);
        g.setColour (sel ? colour::ink : (isDir ? Colour (0xffcfccc4) : colour::dim));
        g.setFont (uiFont (11.0f, sel));
        g.drawText (text, row, Justification::centredLeft);
        y += kInRowH;
    };

    int idx = 0;
    if (hasParent) { drawRow ("..", true, true, false, idx); ++idx; }
    for (auto& d : dirs)  { drawRow (d.getFileName(), true,  false, false, idx); ++idx; }
    for (auto& f : files) { drawRow (f.getFileName(), false, false, f == loaded, idx); ++idx; }

    if (const int ms = maxScroll(); ms > 0)
    {
        const float viewH = (float) (getHeight() - listTop());
        const float contentH = (float) (rowCount() * kInRowH);
        const float thumbH = juce::jmax (24.0f, viewH * viewH / contentH);
        const float thumbY = (float) listTop() + (viewH - thumbH) * (float) scrollY / (float) ms;
        g.setColour (Colour (0x33ffffff));
        g.fillRoundedRectangle ((float) getWidth() - 5.0f, thumbY, 3.0f, thumbH, 1.5f);
    }
}
}
