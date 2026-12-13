#include "../library/PatchLibrary.h"
#include "../ui/MainView.h"

namespace ek
{

class Window final : public juce::DocumentWindow
{
public:
    Window (MainView* view, juce::PropertiesFile& s)
        : DocumentWindow ("EasyKeys", theme::background, allButtons), settings (s)
    {
        setUsingNativeTitleBar (true);
        setContentOwned (view, true);
        setResizable (true, false);
        setResizeLimits (800, 500, 10000, 10000);
        if (! restoreWindowStateFromString (settings.getValue ("window")))
        {
            const auto screen = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
            const auto area = screen != nullptr ? screen->userBounds.reduced (20.0f, 30.0f).toNearestInt() : juce::Rectangle<int> (1280, 800);
            const auto scale = juce::jmin (1.0f, (float) area.getWidth() / 1280.0f, (float) area.getHeight() / 800.0f);
            centreWithSize (juce::roundToInt (1280.0f * scale), juce::roundToInt (800.0f * scale));
        }
        setVisible (true);
    }
    ~Window() override { settings.setValue ("window", getWindowStateAsString()); }
    void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }

private:
    juce::PropertiesFile& settings;
};

class Application final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override    { return "EasyKeys"; }
    const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override          { return false; }

    void initialise (const juce::String&) override
    {
        juce::PropertiesFile::Options o;
        o.applicationName = "EasyKeys";
       #if JUCE_LINUX || JUCE_BSD
        o.folderName = ".config/EasyKeys"; // JUCE puts this directly in the home folder
       #else
        o.folderName = "EasyKeys";
       #endif
        o.filenameSuffix = ".settings";
        o.osxLibrarySubFolder = "Application Support";
        settings = std::make_unique<juce::PropertiesFile> (o);

        keysplit = std::make_unique<Keysplit>();
        library = std::make_unique<PatchLibrary> (settings->getFile().getParentDirectory().getChildFile ("Sounds"));
        host = std::make_unique<AudioHost> (*keysplit);

        // Read before the view exists: the view saves the session, device included
        const auto device = settings->getXmlValue ("audioDevice");
        auto* view = new MainView (*keysplit, *host, *library, settings.get());
        window = std::make_unique<Window> (view, *settings);
        view->setAudioProblem (host->start (device.get()));
    }

    void shutdown() override
    {
        window = nullptr;
        host = nullptr;
        library = nullptr;
        keysplit = nullptr;
        if (settings) settings->saveIfNeeded();
        settings = nullptr;
    }

    void systemRequestedQuit() override { quit(); }

private:
    std::unique_ptr<juce::PropertiesFile> settings;
    std::unique_ptr<Keysplit> keysplit;
    std::unique_ptr<PatchLibrary> library;
    std::unique_ptr<AudioHost> host;
    std::unique_ptr<Window> window;
};

} // namespace ek

START_JUCE_APPLICATION (ek::Application)
