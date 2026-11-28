#include "ThrowsEditor.h"
#include "Theme.h"
#include <cmath>

namespace sa
{
using namespace sa::theme;

namespace
{
    constexpr int kToRowH = 22, kGap = 10, kStepRowH = 70, kLabelW = 62, kNoteH = 16;
    juce::String pct (float v) { return juce::String (juce::roundToInt (v * 100.0f)) + "%"; }
}

int ThrowsEditor::preferredHeight() { return kToRowH + kGap + kStepRowH + kNoteH; }

ThrowsEditor::ThrowsEditor (std::function<std::vector<float>()> g, std::function<void(int, float)> s,
                            std::function<bool(FxType)> on, std::function<int()> st)
    : get (std::move (g)), set (std::move (s)), effectOn (std::move (on)), step (std::move (st))
{
    for (int o = 0; o < 3; ++o)
    {
        auto* b = new FlatButton (o == 0 ? "Delay" : o == 1 ? "Reverb" : "Mod FX");
        b->setFontSize (9.0f);
        b->onClick = [this, o] { set (throws::pTo, (float) o); };
        addAndMakeVisible (b);
        toButtons.add (b);
    }
    for (int i = 0; i < throws::kSteps; ++i)
    {
        auto* b = new FlatButton (juce::String (i + 1));
        b->setFontSize (8.5f);
        b->onClick = [this, i]
        {
            const auto p = get();
            set (throws::pStep0 + i, throws::stepOn (p, i) ? 0.0f : 1.0f);
        };
        b->setTooltip ("Step " + juce::String (i + 1) + " (beat " + juce::String (i / 4 + 1) + ") - click to throw on this 1/16");
        addAndMakeVisible (b);
        stepButtons.add (b);
    }
    for (auto* k : { &sendK, &lowK })
    {
        k->setCore (false);
        k->setValueField (true);
        k->valueText = [] (float v) { return v <= 0.0001f ? juce::String ("off") : pct (v); };
        addAndMakeVisible (*k);
    }
    sendK.onValueChange = [this] (float v) { set (throws::pSend, v); };
    lowK.onValueChange  = [this] (float v) { set (throws::pLow, v); };
    sendK.setDefault (0.8f);
    lowK.setDefault (0.0f);
    refresh();
}

void ThrowsEditor::refresh()
{
    const auto p = get();
    if ((int) p.size() < throws::kNumParams) return;
    sendK.setValue (p[(size_t) throws::pSend]);
    lowK.setValue (p[(size_t) throws::pLow]);
    const auto tt = throws::targetType (p);
    const int to = tt == FxType::Mod ? 2 : tt == FxType::Reverb ? 1 : 0;
    for (int o = 0; o < toButtons.size(); ++o)
    {
        const bool a = o == to;
        toButtons[o]->setColours (a ? colour::accent : colour::panelAlt, a ? colour::accentLight : colour::borderSubtle,
                                  a ? juce::Colour (0xff1a1410) : colour::dim);
    }
    for (int i = 0; i < stepButtons.size(); ++i)
    {
        const bool a = throws::stepOn (p, i);
        const bool downbeat = (i % 4) == 0;
        stepButtons[i]->setColours (a ? colour::accent : (downbeat ? colour::buttonNeutral2 : colour::panelAlt),
                                    a ? colour::accentLight : colour::borderSubtle,
                                    a ? juce::Colour (0xff1a1410) : colour::dim);
    }
    repaint();
}

void ThrowsEditor::resized()
{
    auto r = getLocalBounds();
    auto toRow = r.removeFromTop (kToRowH);
    toRow.removeFromLeft (kLabelW);
    for (auto* b : toButtons) { b->setBounds (toRow.removeFromLeft (60)); toRow.removeFromLeft (4); }

    r.removeFromTop (kGap);
    auto row = r.removeFromTop (kStepRowH);
    lowK.setBounds (row.removeFromRight (54));  row.removeFromRight (9);
    sendK.setBounds (row.removeFromRight (54)); row.removeFromRight (14);
    // 16 steps in four beats: a wider gap between beats
    const int beatGap = 8, stepGap = 3;
    const int w = juce::jmax (14, (row.getWidth() - 3 * beatGap - 12 * stepGap) / throws::kSteps);
    const int h = 40;
    int x = row.getX();
    for (int i = 0; i < stepButtons.size(); ++i)
    {
        stepButtons[i]->setBounds (x, row.getCentreY() - h / 2, w, h);
        x += w + ((i % 4) == 3 ? beatGap : stepGap);
    }
}

void ThrowsEditor::paint (juce::Graphics& g)
{
    const auto p = get();
    if ((int) p.size() < throws::kNumParams) return;
    g.setFont (monoFont (8.5f, true));
    g.setColour (colour::faint);
    g.drawText ("TO", 0, 0, kLabelW - 6, kToRowH, juce::Justification::centredLeft);

    // what it's doing / why it isn't
    const auto t = throws::targetType (p);
    const bool tOn = ! effectOn || effectOn (t);
    int n = 0;
    for (int i = 0; i < throws::kSteps; ++i) n += throws::stepOn (p, i) ? 1 : 0;
    const auto* last = toButtons.getLast();
    const auto note = ! tOn ? juce::String (fxInfo (t).name) + " is off - switch it on"
                    : n == 0 ? juce::String ("no steps on - click a step to throw")
                             : juce::String (n) + (n == 1 ? " throw" : " throws") + " a bar into the " + juce::String (fxInfo (t).name).toLowerCase();
    g.setColour (tOn && n > 0 ? colour::accent : colour::faint); g.setFont (monoFont (8.5f, tOn && n > 0));
    g.drawText (note, last->getRight() + 12, 0, getWidth() - last->getRight() - 12, kToRowH, juce::Justification::centredRight);

    // beat numbers over the step groups
    g.setColour (colour::faint2); g.setFont (monoFont (8.0f));
    for (int b = 0; b < 4; ++b)
    {
        const auto first = stepButtons[b * 4]->getBounds();
        g.drawText ("beat " + juce::String (b + 1), first.getX(), first.getY() - 14, 60, 12, juce::Justification::centredLeft);
    }
    // under the steps: what Send / Low mean
    const auto bottom = stepButtons[0]->getBounds().getBottom() + (kStepRowH - 40) / 2;
    g.setColour (colour::faint2);
    g.drawText ("lit steps set the effect's Send to SEND, the rest to LOW - its Send knob follows; Mix still sets dry/wet",
                0, bottom, getWidth(), kNoteH, juce::Justification::centredLeft);
}

void ThrowsEditor::paintOverChildren (juce::Graphics& g)
{
    const int s = step ? step() : -1;
    if (! juce::isPositiveAndBelow (s, stepButtons.size())) return;
    g.setColour (colour::ink);
    g.drawRoundedRectangle (stepButtons[s]->getBounds().toFloat().expanded (2.0f), 4.0f, 2.0f);
}
}
