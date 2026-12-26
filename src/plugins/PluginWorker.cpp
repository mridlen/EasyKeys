#include "PluginWorker.h"
#include "ClapFormat.h"
#include <cstdio>
#if ! JUCE_WINDOWS
 #include <csignal>
 #include <unistd.h>
#endif

namespace ek
{

static const juce::String workerFlag ("--plugin-worker="), scanFlag ("--plugin-scan=");

std::function<void (juce::AudioPluginFormatManager&)> PluginWorker::extraFormats;
juce::File PluginWorker::helper;

juce::File PluginWorker::program()
{
    return helper != juce::File() ? helper : juce::File::getSpecialLocation (juce::File::currentExecutableFile);
}

void PluginWorker::addFormats (juce::AudioPluginFormatManager& m)
{
   #if JUCE_PLUGINHOST_VST3
    m.addFormat (std::make_unique<juce::VST3PluginFormat>());
   #endif
   #if JUCE_PLUGINHOST_LV2
    m.addFormat (std::make_unique<juce::LV2PluginFormat>());
   #endif
    m.addFormat (std::make_unique<ClapFormat>());
    if (extraFormats) extraFormats (m);
}

static juce::String valueOf (const juce::StringArray& arguments, const juce::String& flag)
{
    for (const auto& a : arguments) if (a.unquoted().startsWith (flag)) return a.unquoted().fromFirstOccurrenceOf (flag, false, false).unquoted();
    return {};
}

/** A folder of temporary files for this program alone. The program is ended without tidying up, and
    LV2 leaves files behind, so those of programs that have ended are cleared by the next. */
static void useOwnTemporaryFolder()
{
   #if ! JUCE_WINDOWS
    const auto all = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("easykeys-plugins");
    for (const auto& f : all.findChildFiles (juce::File::findDirectories, false))
        if (const auto pid = f.getFileName().getIntValue(); pid > 0 && kill (pid, 0) != 0 && errno == ESRCH)
            f.deleteRecursively();
    const auto mine = all.getChildFile (juce::String (getpid()));
    if (mine.createDirectory()) setenv ("TMPDIR", mine.getFullPathName().toRawUTF8(), 1);
   #endif
}

bool PluginWorker::isWorker (const juce::StringArray& a) { return valueOf (a, workerFlag).isNotEmpty() || valueOf (a, scanFlag).isNotEmpty(); }

std::unique_ptr<PluginWorker> PluginWorker::start (const juce::StringArray& a)
{
   #if JUCE_MAC
    juce::Process::setDockIconVisible (false);
   #endif
    useOwnTemporaryFolder();
    if (const auto* log = getenv ("EASYKEYS_PLUGIN_LOG"); log != nullptr && *log != 0) // what plugins say, for finding out why one ends
        if (! std::freopen (log, "a", stderr)) return nullptr;
    if (const auto request = valueOf (a, scanFlag); request.isNotEmpty())
    {
        juce::MessageManager::callAsync ([request] { scan (juce::File (request)); });
        return nullptr;
    }
    const juce::File f (valueOf (a, workerFlag));
    if (f.getSize() < (juce::int64) sizeof (PluginShared)) juce::Process::terminate();
    return std::unique_ptr<PluginWorker> (new PluginWorker (f));
}

/** Plugins do as they like when they are looked at, even crash. So the answer is a file, and no
    file is an answer too. */
void PluginWorker::scan (const juce::File& request)
{
    juce::StringArray lines;
    request.readLines (lines);
    juce::AudioPluginFormatManager formats;
    addFormats (formats);
    juce::XmlElement found ("Found");
    for (auto* format : formats.getFormats())
    {
        if (format->getName() != lines[0]) continue;
        juce::OwnedArray<juce::PluginDescription> all;
        format->findAllTypesForFile (all, lines[1]);
        for (auto* d : all) found.addChildElement (d->createXml().release());
    }
    const auto answer = request.withFileExtension ("xml"), half = request.withFileExtension ("part");
    if (found.writeTo (half)) half.moveFileTo (answer);
    juce::Process::terminate(); // without letting the plugin tidy up, as some crash there
}

//==============================================================================
static PluginShared& map (std::unique_ptr<juce::MemoryMappedFile>& m, const juce::File& f)
{
    m = std::make_unique<juce::MemoryMappedFile> (f, juce::MemoryMappedFile::readWrite);
    if (m->getData() == nullptr) juce::Process::terminate();
    return *static_cast<PluginShared*> (m->getData());
}

PluginWorker::PluginWorker (const juce::File& f)
    : Thread ("Plugin messages"), shared (map (memory, f)), go (f.getFileName() + "a", false), done (f.getFileName() + "b", false), post (shared.toHost, shared.toPlugin)
{
    if (! go.isValid() || ! done.isValid()) juce::Process::terminate();
    addFormats (formats);
    midi.ensureSize (PluginShared::maxMidi);
    shared.isAttached = 1;
    startThread();
    sound = std::thread ([this] { makeSound(); });
}

PluginWorker::~PluginWorker() { juce::Process::terminate(); } // whoever started it has what it needs

void PluginWorker::run()
{
    juce::uint32 beat = 0;
    auto lastSeen = juce::Time::getMillisecondCounter();
    while (! threadShouldExit())
    {
        ++shared.pluginBeat;
        auto any = false;
        post.pump ([&] (PluginMessage type, juce::MemoryInputStream& in)
        {
            const juce::ScopedLock l (lock);
            arrived.push_back ({ type, {} });
            in.readIntoMemoryBlock (arrived.back().data);
            any = true;
        });
        const auto now = juce::Time::getMillisecondCounter();
        {
            const juce::ScopedLock l (lock);
            any = any || ! moved.empty();
        }
        if (const auto t = changedAt.load(); any || (t != 0 && now - t > 300)) triggerAsyncUpdate();

        if (const auto b = shared.hostBeat.load(); b != beat) { beat = b; lastSeen = now; }
        if (shared.quits != 0 || now - lastSeen > 10000) juce::Process::terminate(); // EasyKeys is done with it, or gone
        wait (5);
    }
}

void PluginWorker::handleAsyncUpdate()
{
    std::vector<Arrived> now;
    std::set<int> told, byHost; // the others were moved in its window
    {
        const juce::ScopedLock l (lock);
        now.swap (arrived);
        told.swap (moved);
    }
    for (auto& a : now)
    {
        juce::MemoryInputStream in (a.data, false);
        switch (a.type)
        {
            case PluginMessage::load: load (in); break;
            case PluginMessage::prepare:
                number = in.readInt();
                rate = in.readDouble();
                block = in.readInt();
                if (plugin != nullptr) prepare();
                break;
            case PluginMessage::parameter:
            {
                const auto i = in.readInt();
                const auto v = in.readFloat();
                if (plugin == nullptr || ! juce::isPositiveAndBelow (i, plugin->getParameters().size())) break;
                plugin->getParameters()[i]->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, v));
                told.insert (i);
                byHost.insert (i);
                changedAt = juce::jmax (1u, juce::Time::getMillisecondCounter());
                break;
            }
            case PluginMessage::state:
                quietUntil = juce::Time::getMillisecondCounter() + 1000;
                if (plugin == nullptr) firstState = a.data;
                else
                {
                    plugin->setStateInformation (a.data.getData(), (int) a.data.getSize());
                    for (int i = 0; i < plugin->getParameters().size(); ++i) { told.insert (i); byHost.insert (i); }
                }
                break;
            case PluginMessage::showWindow: showWindow(); break;
            case PluginMessage::loaded: case PluginMessage::failed: case PluginMessage::windowClosed: break; // only go the other way
        }
    }
    if (plugin == nullptr) return;
    {
        const juce::ScopedLock l (lock);
        for (const auto i : byHost) moved.erase (i); // it says so as it happens
    }

    // A change of its own program moves most of them, which isn't anything to point out
    const auto isQuiet = (juce::int32) (juce::Time::getMillisecondCounter() - quietUntil.load()) < 0;
    const auto fromWindow = ! isQuiet && told.size() - byHost.size() <= 8;
    for (const auto i : told)
    {
        auto* p = plugin->getParameters()[i];
        if (p == nullptr) continue;
        juce::MemoryOutputStream m;
        m.writeInt (i);
        m.writeFloat (p->getValue());
        m.writeString (p->getCurrentValueAsText());
        m.writeBool (fromWindow && byHost.count (i) == 0);
        post.send (PluginMessage::parameter, m);
    }
    if (const auto t = changedAt.load(); t != 0 && juce::Time::getMillisecondCounter() - t > 300)
    {
        changedAt = 0;
        sayState();
    }
}

void PluginWorker::sayState()
{
    juce::MemoryBlock s;
    plugin->getStateInformation (s);
    juce::MemoryOutputStream m;
    m.write (s.getData(), s.getSize());
    post.send (PluginMessage::state, m);
}

void PluginWorker::load (juce::MemoryInputStream& in)
{
    juce::PluginDescription d;
    const auto xml = juce::parseXML (in.readString());
    if (const auto n = in.readInt64(); n > 0) in.readIntoMemoryBlock (firstState, (juce::pointer_sized_int) n); // not ssize_t, which Windows lacks
    if (xml == nullptr || ! d.loadFromXml (*xml)) return use (nullptr, "It isn't known what to load");
    formats.createPluginInstanceAsync (d, rate, block, [this] (std::unique_ptr<juce::AudioPluginInstance> p, const juce::String& problem) { use (std::move (p), problem); });
}

void PluginWorker::use (std::unique_ptr<juce::AudioPluginInstance> p, const juce::String& problem)
{
    if (p == nullptr)
    {
        juce::MemoryOutputStream m;
        m.writeString (problem.isEmpty() ? "It couldn't be loaded" : problem);
        post.send (PluginMessage::failed, m);
        return;
    }

    // One stereo output, and an input for an effect. Where it doesn't agree it keeps what it has, and the first two channels count.
    auto layout = p->getBusesLayout();
    for (auto* buses : { &layout.inputBuses, &layout.outputBuses })
        for (int i = 0; i < buses->size(); ++i) buses->getReference (i) = i == 0 ? juce::AudioChannelSet::stereo() : juce::AudioChannelSet::disabled();
    if (! p->setBusesLayout (layout))
    {
        layout = p->getBusesLayout();
        if (! layout.outputBuses.isEmpty()) layout.outputBuses.getReference (0) = juce::AudioChannelSet::stereo();
        p->setBusesLayout (layout);
    }
    p->setPlayHead (this);
    if (! firstState.isEmpty()) p->setStateInformation (firstState.getData(), (int) firstState.getSize());
    firstState.reset();
    plugin = std::move (p);
    prepare();
    quietUntil = juce::Time::getMillisecondCounter() + 1000; // what it says about itself now isn't news
    plugin->addListener (this);

    juce::MemoryOutputStream m;
    const auto& all = plugin->getParameters();
    m.writeInt (all.size());
    for (auto* x : all)
    {
        const auto* known = dynamic_cast<juce::HostedAudioProcessorParameter*> (x);
        m.writeString (known != nullptr ? known->getParameterID() : juce::String (x->getParameterIndex()));
        m.writeString (x->getName (64));
        m.writeString (x->getCurrentValueAsText());
        m.writeFloat (x->getValue());
        m.writeFloat (x->getDefaultValue());
        m.writeInt (x->isAutomatable() ? (x->isBoolean() ? 2 : x->isDiscrete() && x->getNumSteps() < 1000 ? x->getNumSteps() : 0) : -1);
    }
    m.writeBool (plugin->hasEditor());
    post.send (PluginMessage::loaded, m);
}

namespace
{
    struct Window final : juce::DocumentWindow
    {
        Window (const juce::String& name, std::function<void()> closed) : DocumentWindow (name, juce::Colours::black, closeButton), onClose (std::move (closed)) {}
        void closeButtonPressed() override { onClose(); }
        std::function<void()> onClose;
    };
}

void PluginWorker::showWindow()
{
    if (window == nullptr && plugin != nullptr && plugin->hasEditor())
    {
        // The window is made, and made what it will be, before the plugin is asked for what goes in it:
        // some plugins look at the display as they start, and at the window, which mustn't then be
        // made again under them.
        auto w = std::make_unique<Window> (plugin->getName(), [this] { juce::MessageManager::callAsync ([this] { closeWindow(); }); });
        w->setUsingNativeTitleBar (true);
        w->setAlwaysOnTop (true); // like a plugin's window in any other program, it stays above EasyKeys
        if (auto* editor = plugin->createEditorAndMakeActive())
        {
            const auto resizable = editor->isResizable();
            w->setResizable (resizable, false);
            w->setContentOwned (editor, true);
            w->centreWithSize (w->getWidth(), w->getHeight());
            window = std::move (w);
        }
    }
    if (window == nullptr) { post.send (PluginMessage::windowClosed, {}); return; }
    window->setVisible (true);
    window->toFront (true);
}

void PluginWorker::closeWindow()
{
    window = nullptr; // its editor with it
    post.send (PluginMessage::windowClosed, {});
}

void PluginWorker::prepare()
{
    const juce::ScopedLock l (using_);
    if (isPrepared) plugin->releaseResources();
    plugin->setRateAndBufferSizeDetails (rate, block);
    plugin->prepareToPlay (rate, block);
    isPrepared = true;
    buffer.setSize (juce::jmax (2, plugin->getTotalNumInputChannels(), plugin->getTotalNumOutputChannels()), PluginShared::maxFrames);
    shared.ready.store ((juce::uint32) number, std::memory_order_release);
}

//==============================================================================
void PluginWorker::makeSound()
{
    const juce::ScopedNoDenormals noDenormals;
    Urgency::join();
    for (;;)
    {
        go.wait (0.2);
        const auto asked = shared.asked.load (std::memory_order_acquire);
        if (asked == shared.answered.load (std::memory_order_relaxed)) continue;

        const auto n = juce::jlimit (0, PluginShared::maxFrames, shared.frames);
        {
            const juce::ScopedLock l (using_); // only waits while it is being prepared, when nobody listens
            midi.clear();
            for (int at = 0; at + 8 <= juce::jmin (shared.midiBytes, PluginShared::maxMidi);)
            {
                int time = 0, size = 0;
                memcpy (&time, shared.midi + at, 4);
                memcpy (&size, shared.midi + at + 4, 4);
                if (size <= 0 || at + 8 + size > PluginShared::maxMidi) break;
                midi.addEvent (shared.midi + at + 8, size, time);
                at += 8 + size;
            }
            buffer.clear();
            const auto hasInput = plugin->getTotalNumInputChannels() > 0;
            const auto outs = plugin->getTotalNumOutputChannels();
            for (int ch = 0; ch < 2 && hasInput; ++ch) buffer.copyFrom (ch, 0, shared.audio[ch], n);
            if (const auto r = shared.resets.load (std::memory_order_relaxed); r != resets) { resets = r; plugin->reset(); }

            // The song's time. Without a song it goes on from where it was.
            const auto bpm = std::isfinite (shared.tempo) && shared.tempo > 0.0 ? shared.tempo : 120.0;
            tempo = bpm;
            beatsInBar = juce::jlimit (1, 32, shared.beatsInBar);
            if (std::isfinite (shared.beat) && shared.beat >= 0.0) beat = shared.beat;

            // In pieces no longer than it was told to expect
            for (int from = 0; from < n; from += block)
            {
                const auto m = juce::jmin (block, n - from);
                juce::AudioBuffer<float> part (buffer.getArrayOfWritePointers(), buffer.getNumChannels(), from, m);
                juce::MidiBuffer notes;
                if (n > block) notes.addEvents (midi, from, m, -from);
                {
                    const juce::ScopedLock l2 (plugin->getCallbackLock());
                    if (plugin->isSuspended()) part.clear();
                    else                       plugin->processBlock (part, n > block ? notes : midi);
                }
                played += m;
                beat = beat.load() + m / rate * bpm / 60.0;
            }
            for (int ch = 0; ch < 2; ++ch)
                if (outs > 0) juce::FloatVectorOperations::copy (shared.audio[ch], buffer.getReadPointer (juce::jmin (ch, outs - 1)), n);
                else          juce::FloatVectorOperations::clear (shared.audio[ch], n);
        }
        shared.answered.store (asked, std::memory_order_release);
        done.ring();
    }
}

void PluginWorker::audioProcessorParameterChanged (juce::AudioProcessor*, int i, float)
{
    const auto now = juce::Time::getMillisecondCounter();
    {
        const juce::ScopedLock l (lock);
        moved.insert (i);
    }
    if ((juce::int32) (now - quietUntil.load()) > 0) changedAt = juce::jmax (1u, now);
}

void PluginWorker::audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&)
{
    const auto now = juce::Time::getMillisecondCounter();
    if ((juce::int32) (now - quietUntil.load()) > 0) changedAt = juce::jmax (1u, now);
}

juce::Optional<juce::AudioPlayHead::PositionInfo> PluginWorker::getPosition() const
{
    PositionInfo p;
    const auto samples = played.load();
    const auto seconds = (double) samples / rate;
    p.setTimeInSamples (samples);
    p.setTimeInSeconds (seconds);
    const auto bar = beatsInBar.load();
    const auto now = beat.load();
    p.setBpm (tempo.load());
    p.setPpqPosition (now);
    p.setPpqPositionOfLastBarStart (std::floor (now / bar) * bar);
    p.setTimeSignature (TimeSignature { bar, 4 });
    p.setIsPlaying (true);
    return p;
}

} // namespace ek
