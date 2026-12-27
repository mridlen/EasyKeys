#include "../plugins/PluginWorker.h"
#include "../core/Version.h"

namespace ek
{

/** The program that runs a plugin for the plugin of EasyKeys, or finds out what is in a file.
    The application does this itself; a plugin can't start itself, as it lives in a DAW, so it
    carries this along in its bundle. */
class Worker final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override    { return "EasyKeys worker"; }
    const juce::String getApplicationVersion() override { return version(); }
    bool moreThanOneInstanceAllowed() override          { return true; }

    void initialise (const juce::String&) override
    {
        const auto arguments = getCommandLineParameterArray();
        if (! PluginWorker::isWorker (arguments))
        {
            setApplicationReturnValue (1); // not for starting by hand
            quit();
            return;
        }
        worker = PluginWorker::start (arguments);
    }

    void shutdown() override { worker = nullptr; }
    void systemRequestedQuit() override { quit(); }

private:
    std::unique_ptr<PluginWorker> worker;
};

} // namespace ek

START_JUCE_APPLICATION (ek::Worker)
