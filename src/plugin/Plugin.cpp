#include "Plugin.h"
#include "../core/SavedFormat.h"
#include "../app/Folders.h"
#include "../plugins/PluginWorker.h"

namespace ek
{

/** Shows the screen, which the processor keeps, and gives it back when the DAW closes it. */
class PluginEditor final : public juce::AudioProcessorEditor
{
public:
    explicit PluginEditor (PluginProcessor& p) : AudioProcessorEditor (p), owner (p)
    {
        addAndMakeVisible (owner.view());
        setResizable (true, false); // by the DAW's window: a corner of its own would cover the screen
        setResizeLimits (800, 500, 10000, 10000);
        auto size = owner.editorSize;
        if (size.x <= 0 || size.y <= 0)
        {
            // As the application's window first opens: the whole panel, smaller if the screen is
            const auto* screen = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
            const auto area = screen != nullptr ? screen->userBounds.reduced (60.0f, 90.0f).toNearestInt() : juce::Rectangle<int> (1280, 800);
            const auto most = juce::jmin ((float) area.getWidth() / MainView::nominalWidth, (float) area.getHeight() / MainView::nominalHeight);
            const auto wanted = owner.usualScale();
            const auto scale = juce::jlimit (0.625f, 2.0f, juce::jmin (wanted > 0.0f ? wanted : 1.0f, most));
            size = sizeFor (scale);
        }
        setSize (size.x, size.y);
        owner.view().windowScale = [this] { return juce::jmin ((float) getWidth() / MainView::nominalWidth, (float) getHeight() / MainView::nominalHeight); };
        owner.view().setWindowScale = [this] (float scale)
        {
            // Kept even if the DAW doesn't follow: it is what it is told when the window is opened next
            const auto to = sizeFor (scale);
            setSize (to.x, to.y);
            owner.editorSize = to;
            owner.setUsualScale (scale);
        };
    }

    ~PluginEditor() override
    {
        owner.view().windowScale = nullptr;
        owner.view().setWindowScale = nullptr;
        removeChildComponent (&owner.view());
    }

    static juce::Point<int> sizeFor (float scale) { return { juce::roundToInt (MainView::nominalWidth * scale), juce::roundToInt (MainView::nominalHeight * scale) }; }

    void paint (juce::Graphics& g) override { g.fillAll (theme::background); }

    void resized() override
    {
        owner.view().setBounds (getLocalBounds());
        owner.editorSize = { getWidth(), getHeight() };
    }

private:
    PluginProcessor& owner;
};

//==============================================================================
PluginProcessor::PluginProcessor()
    : AudioProcessor (BusesProperties()
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                          .withInput ("Input", juce::AudioChannelSet::stereo(), false)) // for microphones and the vocoder
{
    JUCE_ASSERT_MESSAGE_THREAD

    // The worker that runs other plugins is carried in the bundle, beside this
   #if JUCE_WINDOWS
    constexpr auto helperName = "easykeys-worker.exe";
   #else
    constexpr auto helperName = "easykeys-worker";
   #endif
    PluginWorker::helper = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getSiblingFile (helperName);

    // The same sounds, songs and plugins as the application
    folder = settingsOptions().getDefaultFile().getParentDirectory();
    if (PluginList::settings == juce::File()) PluginList::settings = folder.getChildFile ("Plugins.xml");
    song = std::make_unique<Song>();
    library = std::make_unique<PatchLibrary> (folder.getChildFile ("Sounds"));
    songs = std::make_unique<SongLibrary> (folder.getChildFile ("Songs"));
    host = std::make_unique<AudioHost> (*song, AudioHost::Kind::plugin);
    host->dawName = juce::PluginHostType().getHostDescription();
    screen = std::make_unique<MainView> (*song, *host, *library, *songs, &session);

    // Once for all the EasyKeys in this DAW: they share the list
    static bool scanned = false;
    if (! std::exchange (scanned, true)) juce::SharedResourcePointer<PluginList>()->scan();
}

PluginProcessor::~PluginProcessor()
{
    JUCE_ASSERT_MESSAGE_THREAD
    screen = nullptr;
    host = nullptr;
    songs = nullptr;
    library = nullptr;
    song = nullptr;
}

bool PluginProcessor::isBusesLayoutSupported (const BusesLayout& layout) const
{
    const auto out = layout.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::stereo() && out != juce::AudioChannelSet::mono()) return false;
    const auto in = layout.getMainInputChannelSet();
    return in.isDisabled() || in == juce::AudioChannelSet::stereo() || in == juce::AudioChannelSet::mono();
}

void PluginProcessor::prepareToPlay (double sampleRate, int maxBlock)
{
    host->prepare (sampleRate, maxBlock);
}

void PluginProcessor::releaseResources() { host->release(); }

void PluginProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    AudioHost::DawPosition at;
    if (auto* head = getPlayHead())
        if (const auto p = head->getPosition())
        {
            if (const auto bpm = p->getBpm()) { at.known = true; at.bpm = *bpm; }
            if (const auto ppq = p->getPpqPosition()) { at.quarterNotes = *ppq; at.plays = p->getIsPlaying(); }
            if (const auto sig = p->getTimeSignature(); sig && sig->denominator == 4) at.beatsInBar = sig->numerator;
        }
    host->setDawPosition (at);

    // The inputs are the first channels of the outputs; each piece is read before it is written
    host->process (buffer.getArrayOfReadPointers(), getTotalNumInputChannels(),
                   buffer.getArrayOfWritePointers(), getTotalNumOutputChannels(), buffer.getNumSamples(), &midi);
    for (int ch = getTotalNumOutputChannels(); ch < buffer.getNumChannels(); ++ch) buffer.clear (ch, 0, buffer.getNumSamples());
    midi.clear(); // none goes out
}

juce::AudioProcessorEditor* PluginProcessor::createEditor() { return new PluginEditor (*this); }

// Not among the program's settings, which it may be writing at the same time
juce::File PluginProcessor::scaleFile() const { return folder.getChildFile ("Plugin window.txt"); }
float PluginProcessor::usualScale() const { return scaleFile().loadFileAsString().getFloatValue(); }
void PluginProcessor::setUsualScale (float scale) { scaleFile().replaceWithText (juce::String (scale)); }

//==============================================================================
static constexpr auto stateTag = "EasyKeys";

void PluginProcessor::getStateInformation (juce::MemoryBlock& data)
{
    std::shared_ptr<const juce::XmlElement> notYet;
    {
        const juce::ScopedLock l (arrivedLock);
        if (! newer.isEmpty()) { data = newer; return; }
        notYet = arrived;
    }
    // Kept up to date by the screen every second or two; brought fully up to date when that can be done here
    if (notYet == nullptr && juce::MessageManager::getInstance()->isThisTheMessageThread()) screen->saveSession();
    juce::XmlElement state (stateTag);
    state.setAttribute ("version", 1);
    if (editorSize.x > 0) { state.setAttribute ("width", editorSize.x); state.setAttribute ("height", editorSize.y); }
    state.addChildElement (notYet != nullptr ? new juce::XmlElement (*notYet) : session.createXml ("Session").release()); // what it was given last, if that isn't loaded yet
    copyXmlToBinary (state, data);
}

/** The song and the set in it are text within the session, so they have to be looked at by themselves. */
static bool isNewerProject (const juce::XmlElement& state)
{
    if (state.getIntAttribute ("version") > 1) return true;
    const auto* session = state.getChildByName ("Session");
    if (session == nullptr) return false;
    juce::PropertySet values;
    values.restoreFromXml (*session);
    for (auto* key : { "song", "set" })
        if (const auto xml = values.getXmlValue (key); xml != nullptr && saved::isNewer (*xml)) return true;
    return false;
}

void PluginProcessor::setStateInformation (const void* data, int size)
{
    const auto state = getXmlFromBinary (data, size);
    if (state == nullptr || ! state->hasTagName (stateTag)) return;
    if (isNewerProject (*state))
    {
        {
            const juce::ScopedLock l (arrivedLock);
            newer.replaceAll (data, (size_t) size);
            arrived = nullptr;
        }
        juce::MessageManager::callAsync ([view = juce::Component::SafePointer<MainView> (screen.get())]
        {
            if (view != nullptr) view->setAudioProblem ("This project is from a newer EasyKeys: update this one to open it. Changes made here are not saved in the project");
        });
        return;
    }
    const auto* inIt = state->getChildByName ("Session");
    if (inIt == nullptr) return;

    editorSize = { state->getIntAttribute ("width"), state->getIntAttribute ("height") };
    // Both at once on the message thread: in between, the screen would save the old song over it
    const std::shared_ptr<const juce::XmlElement> copy = std::make_shared<juce::XmlElement> (*inIt);
    {
        const juce::ScopedLock l (arrivedLock);
        arrived = copy;
        newer.reset();
    }
    const auto reload = [this, view = juce::Component::SafePointer<MainView> (screen.get()), copy]
    {
        if (view == nullptr) return; // this has gone too
        {
            const juce::ScopedLock l (arrivedLock);
            if (arrived != copy) return; // another came after it
            arrived = nullptr;
        }
        session.restoreFromXml (*copy);
        view->reloadSession();
    };
    if (juce::MessageManager::getInstance()->isThisTheMessageThread()) reload();
    else juce::MessageManager::callAsync (reload);
}

} // namespace ek

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new ek::PluginProcessor(); }
