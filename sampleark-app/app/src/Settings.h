#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "FlatButton.h"

namespace sa
{
// User preferences that outlive the session, in one human-readable file every instance of the
// app reads:
//   macOS   ~/Library/Application Support/SampleArk/SampleArk.settings
//   Windows %APPDATA%\SampleArk\SampleArk.settings
// Each change is saved straight away and each read reloads the file first, so a second window
// or a fresh launch sees what the last one chose.
class AppSettings
{
public:
    AppSettings();

    // Where loading a sample starts: INPUTS browser + LOAD SAMPLE. The default input folder if
    // set and present, else NONE (juce::File()): the app lists no folder you haven't chosen,
    // because listing ~/Music or home makes macOS prompt for Apple Music / Desktop / Documents
    // access and blocks startup until answered. (The native open/save dialogs don't prompt.)
    juce::File inputStartFolder();

    // Where writing starts (WRITE THIS SOUND / Cmd+E and WRITE SELECTED): the last folder you
    // wrote to, else the default output folder, else the home folder.
    juce::File outputStartFolder();
    void noteOutputFolder (const juce::File& dir);   // call after a successful write

    juce::File defaultInputFolder();
    juce::File defaultOutputFolder();
    juce::File lastOutputFolder();
    void setDefaultInputFolder  (const juce::File& dir);   // juce::File() clears it
    void setDefaultOutputFolder (const juce::File& dir);
    void clearLastOutputFolder();

    juce::File settingsFile() const;

private:
    juce::File folderFor (const juce::String& key);
    void setFolder (const juce::String& key, const juce::File& dir);
    static juce::File fallbackFolder();

    std::unique_ptr<juce::PropertiesFile> props;
};

// PREFS window: the three folders, each with CHOOSE / CLEAR, plus where the settings live.
class PrefsComponent : public juce::Component
{
public:
    // currentInputs = the INPUTS browser's folder, offered as "USE CURRENT" for the input default.
    PrefsComponent (AppSettings&, std::function<juce::File()> currentInputs,
                    std::function<void(const juce::File&)> onInputDefaultChanged);
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Row
    {
        juce::String title, hint;
        std::function<juce::File()> get;
        std::function<void(const juce::File&)> set;
        std::unique_ptr<FlatButton> choose, clear, extra;   // extra = USE CURRENT (input row only)
    };
    void chooseFor (Row&);
    Row& addRow (juce::String title, juce::String hint, std::function<juce::File()> get,
                 std::function<void(const juce::File&)> set);

    AppSettings& settings;
    std::vector<std::unique_ptr<Row>> rows;
    FlatButton revealB { "SHOW IN FINDER" };
    std::unique_ptr<juce::FileChooser> chooser;
};
}
