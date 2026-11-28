#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "FxLfo.h"
#include "Knob.h"
#include "FlatButton.h"

namespace sa
{
// The LFO section of an effect's controls: RATE + DEPTH knobs, a preview of the wave as it will
// move the target, and TO / SHAPE / SYNC / POLAR rows. Talks to the slot only through the three
// callbacks, so it drops into any effect editor whose FxInfo has an LFO (see FxLfo.h).
class LfoEditor : public juce::Component
{
public:
    LfoEditor (const FxInfo& info,
               std::function<std::vector<float>()> getParams,   // the slot's current params
               std::function<void(int, float)> setParam,        // (param index, value) -> engine
               std::function<double()> tempoBpm);

    void refresh();                        // sync knobs + button looks to the slot
    static int preferredHeight();
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Group { int param; juce::String label; juce::OwnedArray<FlatButton> buttons; };

    const FxInfo& info;
    std::function<std::vector<float>()> get;
    std::function<void(int, float)> set;
    std::function<double()> tempo;

    Knob rateK { "Rate" }, depthK { "Depth" };
    std::vector<std::unique_ptr<Group>> groups;
    juce::Rectangle<int> previewArea;
};
}
