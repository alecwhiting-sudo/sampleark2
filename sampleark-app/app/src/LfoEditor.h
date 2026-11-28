#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "FxLfo.h"
#include "Knob.h"
#include "FlatButton.h"

namespace sa
{
// The LFO effect's controls: RATE + DEPTH knobs, a preview of the wave as it will move the
// target, and TO (effect) / PARAM / SHAPE / SYNC / POLAR rows. PARAM relabels for the chosen
// effect. Talks to the slot only through the callbacks.
class LfoEditor : public juce::Component
{
public:
    LfoEditor (std::function<std::vector<float>()> getParams,   // the LFO slot's current params
               std::function<void(int, float)> setParam,        // (param index, value) -> engine
               std::function<double()> tempoBpm,
               std::function<bool(FxType)> isEffectOn);          // is the target effect switched on?

    void refresh();                        // sync knobs + button looks to the slot
    static int preferredHeight();
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Group { int param; juce::String label; juce::OwnedArray<FlatButton> buttons; };

    std::function<std::vector<float>()> get;
    std::function<void(int, float)> set;
    std::function<double()> tempo;
    std::function<bool(FxType)> effectOn;

    Knob rateK { "Rate" }, depthK { "Depth" };
    std::vector<std::unique_ptr<Group>> groups;
    juce::Rectangle<int> previewArea;
    int shownParams = -1;                  // PARAM buttons currently laid out
};
}
