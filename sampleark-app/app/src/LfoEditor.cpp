#include "LfoEditor.h"
#include "Theme.h"
#include <cmath>

namespace sa
{
using namespace sa::theme;

namespace
{
    constexpr int kTitleH = 18, kKnobRowH = 70, kSegRowH = 22, kGap = 6, kLabelW = 62, kRows = 5;
}

int LfoEditor::preferredHeight() { return kTitleH + kGap + kKnobRowH + kRows * (kGap + kSegRowH); }

LfoEditor::LfoEditor (std::function<std::vector<float>()> g, std::function<void(int, float)> s,
                      std::function<double()> t, std::function<bool(FxType)> on)
    : get (std::move (g)), set (std::move (s)), tempo (std::move (t)), effectOn (std::move (on))
{
    for (auto* k : { &rateK, &depthK })
    {
        k->setCore (false);
        k->setValueField (true);
        addAndMakeVisible (*k);
    }
    rateK.valueText  = [this] (float) { return lfo::rateText (get(), tempo ? tempo() : 120.0); };
    depthK.valueText = [] (float v)   { return v <= 0.0001f ? juce::String ("off") : juce::String (juce::roundToInt (v * 100.0f)) + "%"; };
    rateK.onValueChange  = [this] (float v) { set (lfo::pRate, v); };
    depthK.onValueChange = [this] (float v) { set (lfo::pDepth, v); };
    rateK.setDefault (0.45f);
    depthK.setDefault (0.3f);

    const auto info = lfo::info();
    const std::pair<int, const char*> rows[] = { { lfo::pFx, "TO" }, { lfo::pParam, "PARAM" }, { lfo::pShape, "SHAPE" },
                                                 { lfo::pSync, "SYNC" }, { lfo::pPolarity, "POLAR" } };
    for (auto [pi, label] : rows)
    {
        auto grp = std::make_unique<Group>();
        grp->param = pi;
        grp->label = label;
        const auto& opts = info.params[(size_t) pi].options;
        for (int o = 0; o < (int) opts.size(); ++o)
        {
            auto* btn = new FlatButton (opts[(size_t) o]);
            btn->setFontSize (8.5f);
            btn->onClick = [this, pi, o]
            {
                set (pi, (float) o);
                if (pi == lfo::pFx) set (lfo::pParam, 0.0f);   // a new effect starts on its first param
            };
            addAndMakeVisible (btn);
            grp->buttons.add (btn);
        }
        groups.push_back (std::move (grp));
    }
    refresh();
}

void LfoEditor::refresh()
{
    const auto p = get();
    if ((int) p.size() < lfo::kNumParams) return;

    rateK.setValue (p[(size_t) lfo::pRate]);
    depthK.setValue (p[(size_t) lfo::pDepth]);
    rateK.setInert (std::round (p[(size_t) lfo::pSync]) > 0.5f);   // synced: the tempo sets the rate
    rateK.repaint();

    // PARAM row: one button per param the chosen effect offers, named after it.
    const auto tgt = lfo::target (p);
    const auto& fx = lfo::targets()[(size_t) juce::jlimit (0, (int) lfo::targets().size() - 1, (int) std::round (p[(size_t) lfo::pFx]))];
    for (auto& g : groups)
        if (g->param == lfo::pParam)
        {
            for (int o = 0; o < g->buttons.size(); ++o)
            {
                const bool used = o < (int) fx.params.size();
                g->buttons[o]->setVisible (used);
                if (used) g->buttons[o]->setButtonText (lfo::paramLabel (fx.type, fx.params[(size_t) o]));
            }
            if (shownParams != (int) fx.params.size()) { shownParams = (int) fx.params.size(); resized(); }
        }

    const bool live = p[(size_t) lfo::pDepth] > 0.0001f;
    for (auto& g : groups)
    {
        const int active = (g->param == lfo::pParam)
                               ? (int) std::distance (fx.params.begin(), std::find (fx.params.begin(), fx.params.end(), tgt.param))
                               : (int) std::round (p[(size_t) g->param]);
        for (int o = 0; o < g->buttons.size(); ++o)
        {
            const bool a = (o == active);
            g->buttons[o]->setColours (a ? (live ? colour::accent : colour::accentTint) : colour::panelAlt,
                                       a ? colour::accentLight : colour::borderSubtle,
                                       a ? (live ? juce::Colour (0xff1a1410) : colour::accent) : colour::dim);
        }
    }
    repaint();
}

void LfoEditor::resized()
{
    auto r = getLocalBounds();
    r.removeFromTop (kTitleH + kGap);
    auto knobs = r.removeFromTop (kKnobRowH);
    rateK.setBounds (knobs.removeFromLeft (54)); knobs.removeFromLeft (9);
    depthK.setBounds (knobs.removeFromLeft (54)); knobs.removeFromLeft (12);
    previewArea = knobs.withTrimmedBottom (6).withTrimmedTop (4);

    for (auto& g : groups)
    {
        r.removeFromTop (kGap);
        auto row = r.removeFromTop (kSegRowH);
        row.removeFromLeft (kLabelW);
        int n = 0;
        for (auto* btn : g->buttons) if (btn->isVisible()) ++n;
        const int w = juce::jmin (g->param == lfo::pFx || g->param == lfo::pParam ? 60 : 44,
                                  (row.getWidth() - 4 * (n - 1)) / juce::jmax (1, n));
        for (auto* btn : g->buttons)
        {
            if (! btn->isVisible()) continue;
            btn->setBounds (row.removeFromLeft (w)); row.removeFromLeft (4);
        }
    }
}

void LfoEditor::paint (juce::Graphics& g)
{
    const auto p = get();
    if ((int) p.size() < lfo::kNumParams) return;

    // title: "-> Delay Time   1bar 0.50 Hz", or why it isn't moving anything
    const float depth = p[(size_t) lfo::pDepth];
    const auto tgt = lfo::target (p);
    const bool tgtOn = ! effectOn || effectOn (tgt.type);
    const bool live = depth > 0.0001f && tgtOn;
    const juce::String dest = juce::String ("-> ") + fxInfo (tgt.type).name + " " + lfo::paramLabel (tgt.type, tgt.param);
    g.setColour (live ? colour::accent : colour::faint); g.setFont (monoFont (9.5f, true));
    g.drawText (dest, 0, 0, getWidth() / 2 + 40, kTitleH, juce::Justification::centredLeft);
    g.setFont (monoFont (8.5f, live));
    g.drawText (depth <= 0.0001f ? juce::String ("off - raise DEPTH to start")
                : ! tgtOn       ? juce::String (fxInfo (tgt.type).name) + " is off - switch it on"
                                : lfo::rateText (p, tempo ? tempo() : 120.0),
                getWidth() / 2, 0, getWidth() / 2, kTitleH, juce::Justification::centredRight);

    // preview: two cycles of the wave, scaled by depth and placed by polarity around the knob line
    auto pa = previewArea.toFloat();
    if (pa.getWidth() > 20.0f)
    {
        g.setColour (colour::well); g.fillRoundedRectangle (pa, 3.0f);
        g.setColour (colour::borderSubtle); g.drawRoundedRectangle (pa.reduced (0.5f), 3.0f, 1.0f);
        g.setColour (juce::Colour (0x14ffffff)); g.fillRect (pa.getX(), pa.getCentreY(), pa.getWidth(), 1.0f);   // knob position

        const auto shape = (lfo::Shape) (int) std::round (p[(size_t) lfo::pShape]);
        const int  pol   = (int) std::round (p[(size_t) lfo::pPolarity]);
        const float amp  = juce::jmax (0.08f, depth);          // a faint shape stays visible at depth 0
        juce::Path path;
        const auto inner = pa.reduced (6.0f, 5.0f);
        const int cols = (int) inner.getWidth();
        for (int c = 0; c <= cols; ++c)
        {
            float v = lfo::preview (shape, 2.0 * c / juce::jmax (1, cols));
            if (pol == 1) v = 0.5f * (v + 1.0f);
            if (pol == 2) v = -0.5f * (v + 1.0f);
            const float y = inner.getCentreY() - v * amp * inner.getHeight() * 0.5f;
            if (c == 0) path.startNewSubPath (inner.getX(), y); else path.lineTo (inner.getX() + (float) c, y);
        }
        g.setColour (live ? colour::accent : colour::faint2);
        g.strokePath (path, juce::PathStrokeType (1.5f));
    }

    // row labels
    int y = kTitleH + kGap + kKnobRowH;
    g.setFont (monoFont (8.5f, true));
    for (auto& grp : groups)
    {
        y += kGap;
        g.setColour (colour::faint);
        g.drawText (grp->label, 0, y, kLabelW - 6, kSegRowH, juce::Justification::centredLeft);
        y += kSegRowH;
    }
}
}
