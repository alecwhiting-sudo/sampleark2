#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "Theme.h"
#include <cmath>

namespace sa
{
// Interactive rotary knob in the SampleArk style: vertical-drag to turn (≈170px = full
// 0->1, per Arch04; Shift = fine, 10x slower), double-click to reset to default. Sits on an optional core-tinted
// plate with a label beneath. Value is normalised 0..1; callers map to real units.
class Knob : public juce::Component
{
public:
    explicit Knob (juce::String labelText) : label (std::move (labelText)) {}

    void setValue (float v, bool notify = false)
    {
        value = juce::jlimit (0.0f, 1.0f, v);
        if (notify && onValueChange) onValueChange (value);
        repaint();
    }
    float getValue() const noexcept { return value; }
    // Where modulation (LFO / transformer) has the param right now, or < 0 for none. While set,
    // the pointer, arc and readout follow it and a tick on the rim marks the set value.
    void setLive (float v)
    {
        const float nv = v < 0.0f ? -1.0f : juce::jlimit (0.0f, 1.0f, v);
        if (std::abs (nv - live) > 1.0e-5f) { live = nv; repaint(); }
    }
    bool isLive() const noexcept { return live >= 0.0f; }
    void setDefault (float d)       { defaultValue = d; }
    void setCore (bool c)           { core = c; repaint(); }
    void setLabel (juce::String l)  { label = std::move (l); repaint(); }
    void setInert (bool i)          { inert = i; repaint(); }   // not-yet-wired: dimmed, no input
    void setValueField (bool b)     { valueField = b; repaint(); }   // persistent readout box under the label

    std::function<void(float)> onValueChange;
    std::function<juce::String(float)> valueText;   // 0..1 -> readout (e.g. "1.8 Hz")
    // Optional notches: the dragged value is snapped through this before it is set (e.g. the
    // compressor's ratio switch). The drag itself accumulates unsnapped, so slow drags still
    // reach the next notch.
    std::function<float(float)> snap;

    void mouseEnter (const juce::MouseEvent&) override { hovering = true;  repaint(); }
    void mouseExit  (const juce::MouseEvent&) override { hovering = false; repaint(); }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (inert) return;
        dragging = true;
        dragStartY = e.position.y;
        dragStartValue = value;
        repaint();
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (inert) return;
        // Incremental, so Shift (fine: 1/10 speed) can be pressed or released mid-drag without a jump.
        const float dv = (dragStartY - e.position.y) / 170.0f * (e.mods.isShiftDown() ? 0.1f : 1.0f);
        dragStartY = e.position.y;
        dragStartValue = juce::jlimit (0.0f, 1.0f, dragStartValue + dv);
        const float next = snap ? snap (dragStartValue) : dragStartValue;
        if (next != value) setValue (next, true);
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        if (inert) return;
        dragging = false;
        repaint();
    }
    void mouseDoubleClick (const juce::MouseEvent&) override
    {
        if (inert) return;
        setValue (defaultValue, true);
    }

    void paint (juce::Graphics& g) override
    {
        using namespace sa::theme;
        auto r = getLocalBounds().toFloat();

        // plate
        g.setColour (core ? colour::accentTint : colour::panelAlt);
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (core ? colour::accent.withAlpha (0.45f) : colour::borderSubtle);
        g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.0f);

        const bool showField = valueField;              // value box even without a custom formatter
        const int botH = showField ? 28 : 16;          // name (+ value box when fielded)
        auto bottom = getLocalBounds().removeFromBottom (botH);
        const float size = (float) juce::jmin (getWidth() - 12, getHeight() - (botH + 6));
        juce::Rectangle<float> dial ((float) getWidth() * 0.5f - size * 0.5f,
                                     (float) (getHeight() - botH) * 0.5f - size * 0.5f + 2.0f,
                                     size, size);

        g.setColour (juce::Colour (0xff1a1916));
        g.fillEllipse (dial);
        g.setColour (juce::Colour (0xff34322e));
        g.drawEllipse (dial.reduced (0.5f), 1.0f);

        const float a0 = juce::degreesToRadians (-135.0f);
        const float a1 = juce::degreesToRadians (135.0f);
        const bool showLive = live >= 0.0f && ! dragging;
        const float shown = showLive ? live : value;
        const float av = a0 + shown * (a1 - a0);
        const float rad = dial.getWidth() * 0.5f;

        juce::Path arc;
        arc.addCentredArc (dial.getCentreX(), dial.getCentreY(), rad - 2.0f, rad - 2.0f,
                           0.0f, a0, av, true);
        g.setColour (showLive ? colour::accentLight : core ? colour::accent : juce::Colour (0xff8a847c));
        g.strokePath (arc, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved,
                                                 juce::PathStrokeType::rounded));

        const float ix = dial.getCentreX() + std::sin (av) * (rad - 5.0f);
        const float iy = dial.getCentreY() - std::cos (av) * (rad - 5.0f);
        g.setColour (colour::ink);
        g.drawLine (dial.getCentreX(), dial.getCentreY(), ix, iy, 2.0f);
        if (showLive)   // the set value: a tick just outside the rim
        {
            const float ab = a0 + value * (a1 - a0);
            g.setColour (colour::ink.withAlpha (0.75f));
            g.drawLine (dial.getCentreX() + std::sin (ab) * (rad + 1.0f), dial.getCentreY() - std::cos (ab) * (rad + 1.0f),
                        dial.getCentreX() + std::sin (ab) * (rad + 5.0f), dial.getCentreY() - std::cos (ab) * (rad + 5.0f), 1.5f);
        }

        g.setColour (core ? colour::accent : colour::faint);
        g.setFont (monoFont (8.0f));
        if (showField)
        {
            auto nameR = bottom.removeFromTop (12);
            g.drawFittedText (label, nameR, juce::Justification::centred, 1);
            auto valR = bottom.reduced (1, 1).toFloat();   // persistent value box
            g.setColour (juce::Colour (0xff111110));
            g.fillRoundedRectangle (valR, 3.0f);
            g.setColour (colour::borderSubtle);
            g.drawRoundedRectangle (valR.reduced (0.5f), 3.0f, 1.0f);
            g.setColour (showLive ? colour::accentLight : core ? colour::accent : colour::ink);
            g.setFont (monoFont (9.0f, true));
            const juce::String vt = valueText ? valueText (shown) : juce::String (juce::roundToInt (shown * 100.0f));
            g.drawText (vt, valR.toNearestInt(), juce::Justification::centred);
        }
        else
            g.drawFittedText (label, bottom, juce::Justification::centred, 2);   // wraps long names

        if (inert)   // veil to read as disabled / not-yet-wired
        {
            g.setColour (colour::panel.withAlpha (0.58f));
            g.fillRoundedRectangle (r, 4.0f);
        }
        else if (! showField && valueText && (hovering || dragging))   // hover/drag pill for plain knobs
        {
            const juce::String vt = valueText (shown);
            g.setFont (monoFont (8.5f, true));
            const float tw = juce::jmax (28.0f, g.getCurrentFont().getStringWidthFloat (vt) + 8.0f);
            juce::Rectangle<float> pill ((float) getWidth() * 0.5f - tw * 0.5f, dial.getY() - 5.0f, tw, 13.0f);
            pill = pill.constrainedWithin (r);
            g.setColour (juce::Colour (0xff000000).withAlpha (0.82f));
            g.fillRoundedRectangle (pill, 3.0f);
            g.setColour (colour::accent);
            g.drawText (vt, pill, juce::Justification::centred);
        }
    }

private:
    juce::String label;
    float live = -1.0f;
    float value = 0.5f, defaultValue = 0.5f;
    bool core = true;
    bool inert = false;
    bool valueField = false;
    bool hovering = false, dragging = false;
    float dragStartY = 0.0f, dragStartValue = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Knob)
};
}
