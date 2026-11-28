#include "Settings.h"
#include "Theme.h"

namespace sa
{
using namespace sa::theme;

namespace
{
    const char* kDefaultInput  = "defaultInputFolder";
    const char* kDefaultOutput = "defaultOutputFolder";
    const char* kLastOutput    = "lastOutputFolder";
}

AppSettings::AppSettings()
{
    juce::PropertiesFile::Options o;
    o.applicationName     = "SampleArk";
    o.folderName          = "SampleArk";
    o.filenameSuffix      = ".settings";
    o.osxLibrarySubFolder = "Application Support";
    o.storageFormat       = juce::PropertiesFile::storeAsXML;   // readable / hand-editable
    o.millisecondsBeforeSaving = -1;                            // we save explicitly, at once
    props = std::make_unique<juce::PropertiesFile> (o);
}

juce::File AppSettings::settingsFile() const { return props->getFile(); }

juce::File AppSettings::fallbackFolder()
{
    // Home, not Music: touching ~/Music triggers the macOS Apple Music / media-library prompt.
    return juce::File::getSpecialLocation (juce::File::userHomeDirectory);
}

juce::File AppSettings::folderFor (const juce::String& key)
{
    props->reload();   // pick up what another instance saved since
    const auto path = props->getValue (key);
    if (path.isEmpty() || ! juce::File::isAbsolutePath (path)) return {};
    return juce::File (path);
}

void AppSettings::setFolder (const juce::String& key, const juce::File& dir)
{
    props->reload();
    if (dir == juce::File()) props->removeValue (key);
    else                     props->setValue (key, dir.getFullPathName());
    props->saveIfNeeded();
}

juce::File AppSettings::defaultInputFolder()  { return folderFor (kDefaultInput); }
juce::File AppSettings::defaultOutputFolder() { return folderFor (kDefaultOutput); }
juce::File AppSettings::lastOutputFolder()    { return folderFor (kLastOutput); }

void AppSettings::setDefaultInputFolder  (const juce::File& d) { setFolder (kDefaultInput, d); }
void AppSettings::setDefaultOutputFolder (const juce::File& d) { setFolder (kDefaultOutput, d); }
void AppSettings::clearLastOutputFolder()                      { setFolder (kLastOutput, {}); }
void AppSettings::noteOutputFolder (const juce::File& d)       { if (d.isDirectory()) setFolder (kLastOutput, d); }

juce::File AppSettings::inputStartFolder()
{
    auto d = defaultInputFolder();
    return d.isDirectory() ? d : juce::File();
}

juce::File AppSettings::outputStartFolder()
{
    // a folder that has since been deleted or unplugged falls through to the next choice
    auto last = lastOutputFolder();
    if (last.isDirectory()) return last;
    auto def = defaultOutputFolder();
    return def.isDirectory() ? def : fallbackFolder();
}

// ===================== PREFS window =====================
namespace { constexpr int kRowH = 62, kPad = 18; }

PrefsComponent::PrefsComponent (AppSettings& s, std::function<juce::File()> currentInputs,
                                std::function<void(const juce::File&)> onInputDefaultChanged)
    : settings (s)
{
    auto& in = addRow ("DEFAULT INPUT FOLDER", "Where INPUTS and LOAD SAMPLE start. Blank = INPUTS stays empty until you pick a folder.",
                       [this] { return settings.defaultInputFolder(); },
                       [this, onInputDefaultChanged] (const juce::File& f)
                       {
                           settings.setDefaultInputFolder (f);
                           if (onInputDefaultChanged) onInputDefaultChanged (settings.inputStartFolder());
                       });
    in.extra = std::make_unique<FlatButton> ("USE CURRENT");
    in.extra->onClick = [this, &in, currentInputs] { if (currentInputs) { in.set (currentInputs()); repaint(); } };

    addRow ("LAST OUTPUT FOLDER", "Writing opens here first. Set by each write; CLEAR to fall back to the default.",
            [this] { return settings.lastOutputFolder(); },
            [this] (const juce::File& f) { f == juce::File() ? settings.clearLastOutputFolder() : settings.noteOutputFolder (f); });

    addRow ("DEFAULT OUTPUT FOLDER", "Used when there is no last output folder. Blank = home folder.",
            [this] { return settings.defaultOutputFolder(); },
            [this] (const juce::File& f) { settings.setDefaultOutputFolder (f); });

    for (auto& r : rows)
        for (auto* b : { r->choose.get(), r->clear.get(), r->extra.get() })
            if (b != nullptr) { b->setFontSize (9.0f); b->setColours (colour::buttonNeutral2, colour::borderSubtle, colour::ink); addAndMakeVisible (b); }

    revealB.setFontSize (9.0f);
    revealB.setColours (colour::buttonNeutral2, colour::borderSubtle, colour::ink);
    revealB.onClick = [this]
    {
        auto f = settings.settingsFile();
        if (f.existsAsFile()) f.revealToUser(); else f.getParentDirectory().revealToUser();
    };
    addAndMakeVisible (revealB);

    setSize (560, kPad * 2 + (int) rows.size() * kRowH + 52);
}

PrefsComponent::Row& PrefsComponent::addRow (juce::String title, juce::String hint, std::function<juce::File()> get,
                                             std::function<void(const juce::File&)> set)
{
    auto r = std::make_unique<Row>();
    r->title = std::move (title); r->hint = std::move (hint);
    r->get = std::move (get); r->set = std::move (set);
    r->choose = std::make_unique<FlatButton> ("CHOOSE...");
    r->clear  = std::make_unique<FlatButton> ("CLEAR");
    auto* raw = r.get();
    r->choose->onClick = [this, raw] { chooseFor (*raw); };
    r->clear->onClick  = [this, raw] { raw->set ({}); repaint(); };
    rows.push_back (std::move (r));
    return *raw;
}

void PrefsComponent::chooseFor (Row& r)
{
    auto start = r.get();
    if (! start.isDirectory()) start = juce::File::getSpecialLocation (juce::File::userHomeDirectory);
    chooser = std::make_unique<juce::FileChooser> ("Choose " + r.title.toLowerCase(), start);
    // Files stay clickable (picking one uses its folder) so the folder's contents aren't greyed out.
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories
                              | juce::FileBrowserComponent::canSelectFiles,
        [this, &r] (const juce::FileChooser& fc)
        {
            auto d = fc.getResult();
            if (d.existsAsFile()) d = d.getParentDirectory();
            if (d.isDirectory()) { r.set (d); repaint(); }
        });
}

void PrefsComponent::resized()
{
    int y = kPad;
    for (auto& r : rows)
    {
        auto line = juce::Rectangle<int> (kPad, y + 22, getWidth() - kPad * 2, 22);
        r->clear->setBounds (line.removeFromRight (58)); line.removeFromRight (6);
        r->choose->setBounds (line.removeFromRight (78));
        if (r->extra) { line.removeFromRight (6); r->extra->setBounds (line.removeFromRight (86)); }
        y += kRowH;
    }
    revealB.setBounds (getWidth() - kPad - 120, getHeight() - kPad - 22, 120, 22);
}

void PrefsComponent::paint (juce::Graphics& g)
{
    g.fillAll (colour::panel);
    int y = kPad;
    for (auto& r : rows)
    {
        g.setColour (colour::dim); g.setFont (monoFont (9.5f, true));
        g.drawText (r->title, kPad, y, getWidth() - kPad * 2, 14, juce::Justification::centredLeft);

        // the path, in a well to the left of the buttons
        const int btnLeft = (r->extra ? r->extra->getX() : r->choose->getX()) - 8;
        auto well = juce::Rectangle<int> (kPad, y + 22, btnLeft - kPad, 22);
        g.setColour (colour::well); g.fillRoundedRectangle (well.toFloat(), 3.0f);
        g.setColour (colour::borderSubtle); g.drawRoundedRectangle (well.toFloat().reduced (0.5f), 3.0f, 1.0f);
        const auto f = r->get();
        const bool set = f != juce::File();
        const bool missing = set && ! f.isDirectory();
        g.setColour (missing ? colour::accent : (set ? colour::ink : colour::faint));
        g.setFont (monoFont (10.0f));
        g.drawText (set ? f.getFullPathName() + (missing ? "  (missing)" : "") : juce::String ("(not set)"),
                    well.reduced (8, 0), juce::Justification::centredLeft, true);

        g.setColour (colour::faint); g.setFont (monoFont (8.5f));
        g.drawText (r->hint, kPad, y + 46, getWidth() - kPad * 2, 12, juce::Justification::centredLeft, true);
        y += kRowH;
    }

    g.setColour (colour::faint); g.setFont (monoFont (8.5f));
    g.drawText ("Settings file: " + settings.settingsFile().getFullPathName(),
                kPad, getHeight() - kPad - 22, revealB.getX() - kPad - 8, 22, juce::Justification::centredLeft, true);
}
}
