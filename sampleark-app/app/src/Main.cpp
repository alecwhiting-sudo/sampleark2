#include <juce_gui_extra/juce_gui_extra.h>

#include "MainComponent.h"
#include "SampleArkLookAndFeel.h"
#include "Theme.h"
#include "sampleark/Version.h"

namespace sa
{
class SampleArkApplication : public juce::JUCEApplication
{
public:
    SampleArkApplication() = default;

    const juce::String getApplicationName() override    { return "SampleArk"; }
    const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override          { return true; }

    void initialise (const juce::String& commandLine) override
    {
        juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);
        mainWindow = std::make_unique<MainWindow> (getApplicationName(), commandLine);
        juce::Logger::writeToLog ("SampleArk core v" + juce::String (sampleark::coreVersionString()));
    }

    void shutdown() override
    {
        mainWindow = nullptr;
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    }

    void systemRequestedQuit() override { quit(); }

    class MainWindow : public juce::DocumentWindow
    {
    public:
        MainWindow (juce::String name, const juce::String& commandLine)
            : DocumentWindow (name, sa::theme::colour::bg,
                              DocumentWindow::minimiseButton | DocumentWindow::closeButton)
        {
            setUsingNativeTitleBar (true);
            auto* mc = new MainComponent();
            setContentOwned (mc, true);
            setResizable (true, true);
            setResizeLimits (900, 560, 10000, 10000);
            fitToPrimaryScreen();

            // Auto-load a command-line path (e.g. "open with"); drag-drop is handled by
            // MainComponent (a FileDragAndDropTarget).
            auto path = commandLine.unquoted().trim();
            if (path.isNotEmpty())
            {
                juce::File f (path);
                if (f.existsAsFile())
                    mc->loadFile (f);
            }
        }

        // Open filling the primary screen's usable area (below the menu bar, clear of the Dock),
        // so the layout reflows to whatever screen the app is on. If that area is smaller than
        // the design size, the whole UI is scaled down first so nothing is cramped or cut off.
        void fitToPrimaryScreen()
        {
            constexpr int designW = 1380, designH = 860, titleBarAllowance = 32;
            const auto* primary = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
            if (primary == nullptr) { centreWithSize (getWidth(), getHeight()); setVisible (true); return; }

            const auto area = primary->userArea;
            const float scale = juce::jlimit (0.6f, 1.0f,
                                              juce::jmin ((float) area.getWidth()  / (float) designW,
                                                          (float) (area.getHeight() - titleBarAllowance) / (float) designH));
            if (scale < 0.999f)
                juce::Desktop::getInstance().setGlobalScaleFactor (scale);

            // re-read: with a global scale the display reports its area in scaled units
            const auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
            const auto user = d != nullptr ? d->userArea : area;

            setBounds (user);
            setVisible (true);
            // With a native title bar our bounds are the content area; take the window frame
            // back off so the title bar sits on screen instead of under the menu bar.
            if (auto* peer = getPeer())
                setBounds (peer->getFrameSize().subtractedFrom (user));
        }

        void closeButtonPressed() override
        {
            JUCEApplication::getInstance()->systemRequestedQuit();
        }

    private:
        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainWindow)
    };

private:
    SampleArkLookAndFeel lookAndFeel;
    std::unique_ptr<MainWindow> mainWindow;
};
}

START_JUCE_APPLICATION (sa::SampleArkApplication)
