#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "FxThrows.h"
#include "Knob.h"
#include "FlatButton.h"

namespace sa
{
// The Throws effect's controls: TO (Delay / Reverb / Mod FX), then the bar's 16 step buttons and, after
// them, SEND (level on a throw step) and LOW (level on the others). While playing, the step
// under the playhead is outlined.
class ThrowsEditor : public juce::Component
{
public:
    ThrowsEditor (std::function<std::vector<float>()> getParams,
                  std::function<void(int, float)> setParam,
                  std::function<bool(FxType)> isEffectOn,
                  std::function<int()> currentStep);          // -1 when not playing

    void refresh();
    static int preferredHeight();
    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;

private:
    std::function<std::vector<float>()> get;
    std::function<void(int, float)> set;
    std::function<bool(FxType)> effectOn;
    std::function<int()> step;

    juce::OwnedArray<FlatButton> toButtons, stepButtons;
    Knob sendK { "Send" }, lowK { "Low" };
};
}
