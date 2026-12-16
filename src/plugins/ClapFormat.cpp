#if defined (__linux__) || defined (__FreeBSD__)
 #define JUCE_GUI_BASICS_INCLUDE_XHEADERS 1 // to reach the display, below
#endif
#include "ClapFormat.h"
#include <clap/clap.h>
#include <map>
#include <mutex>
#if ! JUCE_WINDOWS
 #include <poll.h>
#endif
#include <juce_gui_extra/juce_gui_extra.h>
#if JUCE_WINDOWS
 #include <windows.h> // after JUCE, as elsewhere
#endif

namespace ek
{

namespace
{
    //==========================================================================
    /** A loaded file. They stay loaded until the program ends: some plugins don't survive being
        unloaded, and the program only ever has the one plugin. */
    struct Module
    {
        juce::DynamicLibrary library;
        const clap_plugin_entry* entry = nullptr;
        const clap_plugin_factory* factory = nullptr;

        static Module* open (const juce::File& file, juce::String& problem)
        {
            static std::mutex lock;
            static std::map<juce::String, std::unique_ptr<Module>> all;
            const std::scoped_lock l (lock);
            const auto path = file.getFullPathName();
            if (auto it = all.find (path); it != all.end()) return it->second.get();

            auto binary = file;
           #if JUCE_MAC
            if (file.isDirectory()) binary = file.getChildFile ("Contents/MacOS/" + file.getFileNameWithoutExtension());
           #endif
            auto m = std::make_unique<Module>();
           #if JUCE_WINDOWS
            // Windows answers a file that isn't a program with a box for someone to click, which stops everything
            // until they do: so it is looked at first, and the box is turned off for anything else wrong with it
            if (char start[2] {}; binary.createInputStream() == nullptr || binary.createInputStream()->read (start, 2) != 2 || start[0] != 'M' || start[1] != 'Z')
            {
                problem = "It isn't a CLAP plugin that EasyKeys understands";
                return nullptr;
            }
            DWORD before = 0;
            SetThreadErrorMode (SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX, &before);
            const auto opened = m->library.open (binary.getFullPathName());
            SetThreadErrorMode (before, nullptr);
           #else
            const auto opened = m->library.open (binary.getFullPathName());
           #endif
            if (! opened) { problem = "The plugin's file couldn't be opened"; return nullptr; }
            m->entry = static_cast<const clap_plugin_entry*> (m->library.getFunction ("clap_entry"));
            if (m->entry == nullptr || ! clap_version_is_compatible (m->entry->clap_version)) { problem = "It isn't a CLAP plugin that EasyKeys understands"; return nullptr; }
            if (! m->entry->init (path.toRawUTF8())) { problem = "The plugin wouldn't start"; return nullptr; }
            m->factory = static_cast<const clap_plugin_factory*> (m->entry->get_factory (CLAP_PLUGIN_FACTORY_ID));
            if (m->factory == nullptr) { problem = "The file has no plugins in it"; return nullptr; }
            return (all[path] = std::move (m)).get();
        }
    };

    bool has (const clap_plugin_descriptor& d, const char* feature)
    {
        for (auto* f = d.features; f != nullptr && *f != nullptr; ++f)
            if (strcmp (*f, feature) == 0) return true;
        return false;
    }

    juce::PluginDescription describe (const clap_plugin_descriptor& d, const juce::File& file, int count)
    {
        juce::PluginDescription p;
        p.name = juce::String::fromUTF8 (d.name);
        p.descriptiveName = juce::String::fromUTF8 (d.description != nullptr ? d.description : d.name);
        p.manufacturerName = juce::String::fromUTF8 (d.vendor != nullptr ? d.vendor : "");
        p.version = juce::String::fromUTF8 (d.version != nullptr ? d.version : "");
        p.pluginFormatName = "CLAP";
        p.fileOrIdentifier = file.getFullPathName();
        p.uniqueId = p.deprecatedUid = ClapFormat::numberFor (juce::String::fromUTF8 (d.id));
        p.isInstrument = has (d, CLAP_PLUGIN_FEATURE_INSTRUMENT);
        p.numInputChannels = p.isInstrument ? 0 : 2;
        p.numOutputChannels = 2;
        p.hasSharedContainer = count > 1;
        p.lastFileModTime = file.getLastModificationTime();
        p.lastInfoUpdateTime = juce::Time::getCurrentTime();

        // Named as other formats name them, so that the plugin browser sorts them alike
        static const std::pair<const char*, const char*> kinds[] {
            { CLAP_PLUGIN_FEATURE_SYNTHESIZER, "Synth" }, { CLAP_PLUGIN_FEATURE_SAMPLER, "Sampler" }, { CLAP_PLUGIN_FEATURE_DRUM_MACHINE, "Drum" },
            { CLAP_PLUGIN_FEATURE_REVERB, "Reverb" }, { CLAP_PLUGIN_FEATURE_DELAY, "Delay" }, { CLAP_PLUGIN_FEATURE_DISTORTION, "Distortion" },
            { CLAP_PLUGIN_FEATURE_COMPRESSOR, "Dynamics" }, { CLAP_PLUGIN_FEATURE_LIMITER, "Dynamics" }, { CLAP_PLUGIN_FEATURE_EQUALIZER, "EQ" },
            { CLAP_PLUGIN_FEATURE_FILTER, "Filter" }, { CLAP_PLUGIN_FEATURE_CHORUS, "Modulation" }, { CLAP_PLUGIN_FEATURE_FLANGER, "Modulation" },
            { CLAP_PLUGIN_FEATURE_PHASER, "Modulation" }, { CLAP_PLUGIN_FEATURE_ANALYZER, "Analyzer" } };
        p.category = p.isInstrument ? "Instrument" : "Fx";
        for (const auto& [feature, name] : kinds)
            if (has (d, feature)) { p.category << "|" << name; break; }
        return p;
    }

    /** Which thread the plugin is being called from, as CLAP asks. The sound is made on a thread of
        its own, and the few calls CLAP wants from there that a host makes elsewhere are made while
        nothing else plays. */
    thread_local int playing = 0;
    struct AsAudioThread
    {
        AsAudioThread() { ++playing; }
        ~AsAudioThread() { --playing; }
    };

    #if JUCE_LINUX || JUCE_BSD
    constexpr auto windowApi = CLAP_WINDOW_API_X11;
    #elif JUCE_WINDOWS
    constexpr auto windowApi = CLAP_WINDOW_API_WIN32;
    #else
    constexpr auto windowApi = CLAP_WINDOW_API_COCOA;
    #endif

    class ClapInstance;

    //==========================================================================
    struct ClapParameter final : juce::AudioPluginInstance::HostedParameter
    {
        ClapParameter (ClapInstance& o, const clap_param_info& i, double now) : owner (o), info (i), value (toNormal (now)) {}

        juce::String getParameterID() const override { return juce::String ((juce::int64) info.id); }
        float getValue() const override { return value; }
        void setValue (float v) override;
        float getDefaultValue() const override { return toNormal (info.default_value); }
        juce::String getName (int length) const override { return juce::String::fromUTF8 (info.name).substring (0, length); }
        juce::String getLabel() const override { return {}; }
        int getNumSteps() const override { return isStepped() ? juce::jmax (2, (int) std::lround (info.max_value - info.min_value) + 1) : juce::AudioProcessor::getDefaultNumParameterSteps(); }
        bool isDiscrete() const override { return isStepped(); }
        bool isBoolean() const override { return isStepped() && std::lround (info.max_value - info.min_value) == 1; }
        bool isAutomatable() const override { return (info.flags & CLAP_PARAM_IS_AUTOMATABLE) != 0 && (info.flags & (CLAP_PARAM_IS_HIDDEN | CLAP_PARAM_IS_READONLY)) == 0; }
        juce::String getText (float v, int length) const override;
        float getValueForText (const juce::String& text) const override;

        bool isStepped() const { return (info.flags & CLAP_PARAM_IS_STEPPED) != 0; }
        double toPlain (float v) const
        {
            const auto plain = info.min_value + (info.max_value - info.min_value) * (double) v;
            return isStepped() ? std::round (plain) : plain;
        }
        float toNormal (double plain) const
        {
            const auto range = info.max_value - info.min_value;
            return range > 0.0 ? (float) juce::jlimit (0.0, 1.0, (plain - info.min_value) / range) : 0.0f;
        }

        ClapInstance& owner;
        const clap_param_info info;
        std::atomic<float> value;
    };

    //==========================================================================
    /** A list of events for the plugin, kept in one block so that playing allocates nothing. */
    struct EventsIn
    {
        EventsIn() { store.resize (128 * 1024); at.reserve (4096); }

        template <typename Event> Event* add()
        {
            const auto size = (sizeof (Event) + 7) & ~(size_t) 7;
            if (used + size > store.size() || at.size() == at.capacity()) return nullptr; // too many at once: the rest are let go
            auto* e = new (store.data() + used) Event {};
            at.push_back ((juce::uint32) used);
            used += size;
            e->header.size = sizeof (Event);
            e->header.space_id = CLAP_CORE_EVENT_SPACE_ID;
            return e;
        }
        void clear() { used = 0; at.clear(); }

        clap_input_events list { this,
            [] (const clap_input_events* l) { return (juce::uint32) static_cast<const EventsIn*> (l->ctx)->at.size(); },
            [] (const clap_input_events* l, juce::uint32 i) -> const clap_event_header*
            {
                const auto& self = *static_cast<const EventsIn*> (l->ctx);
                return i < self.at.size() ? reinterpret_cast<const clap_event_header*> (self.store.data() + self.at[i]) : nullptr;
            } };

        std::vector<std::byte> store;
        std::vector<juce::uint32> at;
        size_t used = 0;
    };

    //==========================================================================
    class ClapInstance final : public juce::AudioPluginInstance
    {
    public:
        /** Made in two steps, because the plugin's ports are needed for the instance's buses. */
        struct Core
        {
            clap_host host {};
            const clap_plugin* plugin = nullptr;
            ClapInstance* owner = nullptr;
            std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
            std::atomic<bool> callbackWanted { false }, restartWanted { false }, flushWanted { false };
            int ins = 0, outs = 0; // the channels of the first ports
            bool isReady = false; // its init() has returned

            /** Timers and files to watch, which a plugin may ask for before there is an instance. */
            struct Tick final : juce::Timer
            {
                Tick (Core& c, clap_id i) : core (c), id (i) {}
                void timerCallback() override { if (auto* t = core.extension<clap_plugin_timer_support> (CLAP_EXT_TIMER_SUPPORT)) t->on_timer (core.plugin, id); }
                Core& core;
                const clap_id id;
            };
            std::map<clap_id, std::unique_ptr<Tick>> timers;
            clap_id nextTimer = 1;
            std::map<int, clap_posix_fd_flags_t> fds;

            template <typename Extension> const Extension* extension (const char* id) const
            {
                return isReady ? static_cast<const Extension*> (plugin->get_extension (plugin, id)) : nullptr;
            }

            void watch (int fd, clap_posix_fd_flags_t flags)
            {
                fds[fd] = flags;
               #if JUCE_LINUX || JUCE_BSD
                const auto mask = (short) (((flags & CLAP_POSIX_FD_READ) != 0 ? POLLIN : 0) | ((flags & CLAP_POSIX_FD_WRITE) != 0 ? POLLOUT : 0) | ((flags & CLAP_POSIX_FD_ERROR) != 0 ? POLLERR : 0));
                juce::LinuxEventLoop::registerFdCallback (fd, [this, alive = alive, fd] (int)
                {
                    if (! *alive) return;
                    if (const auto it = fds.find (fd); it != fds.end())
                        if (auto* f = extension<clap_plugin_posix_fd_support> (CLAP_EXT_POSIX_FD_SUPPORT)) f->on_fd (plugin, fd, it->second);
                }, mask);
               #endif
            }
            void unwatch (int fd)
            {
                fds.erase (fd);
               #if JUCE_LINUX || JUCE_BSD
                juce::LinuxEventLoop::unregisterFdCallback (fd);
               #endif
            }

            ~Core() // also when it never got as far as an instance
            {
                *alive = false;
                while (! fds.empty()) unwatch (fds.begin()->first);
                timers.clear();
            }
        };

        static std::unique_ptr<ClapInstance> make (const juce::PluginDescription& d, juce::String& problem)
        {
            auto* module = Module::open (juce::File (d.fileOrIdentifier), problem);
            if (module == nullptr) return nullptr;
            const clap_plugin_descriptor* found = nullptr;
            for (juce::uint32 i = 0; i < module->factory->get_plugin_count (module->factory); ++i)
                if (auto* x = module->factory->get_plugin_descriptor (module->factory, i); x != nullptr && ClapFormat::numberFor (juce::String::fromUTF8 (x->id)) == d.uniqueId)
                    found = x;
            if (found == nullptr) { problem = "The plugin isn't in its file any more"; return nullptr; }

            auto core = std::make_unique<Core>();
            fillHost (*core);
            core->plugin = module->factory->create_plugin (module->factory, &core->host, found->id);
            if (core->plugin == nullptr) { problem = "The plugin wouldn't start"; return nullptr; }
            if (! core->plugin->init (core->plugin)) { core->plugin->destroy (core->plugin); problem = "The plugin wouldn't start"; return nullptr; }
            core->isReady = true;

            if (auto* ports = static_cast<const clap_plugin_audio_ports*> (core->plugin->get_extension (core->plugin, CLAP_EXT_AUDIO_PORTS)))
                for (auto isInput : { true, false })
                    if (clap_audio_port_info info {}; ports->count (core->plugin, isInput) > 0 && ports->get (core->plugin, 0, isInput, &info))
                        (isInput ? core->ins : core->outs) = (int) juce::jmin (info.channel_count, 2u);
            return std::unique_ptr<ClapInstance> (new ClapInstance (std::move (core), describe (*found, juce::File (d.fileOrIdentifier), 1)));
        }

        ~ClapInstance() override
        {
            *core->alive = false;
            releaseResources();
            core->plugin->destroy (core->plugin);
        }

        //======================================================================
        void fillInPluginDescription (juce::PluginDescription& d) const override { d = description; }
        const juce::String getName() const override { return description.name; }
        double getTailLengthSeconds() const override { return 0.0; }
        bool acceptsMidi() const override { return notePorts != nullptr && notePorts->count (core->plugin, true) > 0; }
        bool producesMidi() const override { return false; }
        int getNumPrograms() override { return 1; }
        int getCurrentProgram() override { return 0; }
        void setCurrentProgram (int) override {}
        const juce::String getProgramName (int) override { return {}; }
        void changeProgramName (int, const juce::String&) override {}

        bool isBusesLayoutSupported (const BusesLayout& l) const override
        {
            return l.getMainInputChannels() == core->ins && l.getMainOutputChannels() == core->outs;
        }

        //======================================================================
        void prepareToPlay (double rate, int block) override
        {
            releaseResources();
            maxFrames = juce::jmax (1, block);
            sampleRate = rate;

            // Every port the plugin has gets a buffer, though only the first of each way is heard
            portBuffers.clear();
            portPointers.clear();
            inputs.clear();
            outputs.clear();
            if (auto* ports = static_cast<const clap_plugin_audio_ports*> (core->plugin->get_extension (core->plugin, CLAP_EXT_AUDIO_PORTS)))
                for (auto isInput : { true, false })
                    for (juce::uint32 i = 0; i < ports->count (core->plugin, isInput); ++i)
                    {
                        clap_audio_port_info info {};
                        if (! ports->get (core->plugin, i, isInput, &info)) info.channel_count = 0;
                        auto& b = portBuffers.emplace_back ((int) info.channel_count, maxFrames);
                        b.clear();
                        (isInput ? inputs : outputs).push_back ({});
                    }
            portPointers.resize (portBuffers.size());
            for (size_t i = 0; i < portBuffers.size(); ++i)
            {
                auto& b = portBuffers[i];
                for (int ch = 0; ch < b.getNumChannels(); ++ch) portPointers[i].push_back (b.getWritePointer (ch));
                auto& to = i < inputs.size() ? inputs[i] : outputs[i - inputs.size()];
                to.data32 = portPointers[i].data();
                to.channel_count = (juce::uint32) b.getNumChannels();
            }

            isActive = core->plugin->activate (core->plugin, rate, 1, (juce::uint32) maxFrames);
            if (auto* latency = static_cast<const clap_plugin_latency*> (core->plugin->get_extension (core->plugin, CLAP_EXT_LATENCY)); latency != nullptr && isActive)
                setLatencySamples ((int) latency->get (core->plugin));
        }

        void releaseResources() override
        {
            if (! isActive) return;
            if (isProcessing)
            {
                const AsAudioThread a; // the sound waits for this, so here is where it would play
                core->plugin->stop_processing (core->plugin);
                isProcessing = false;
            }
            core->plugin->deactivate (core->plugin);
            isActive = false;
        }

        void reset() override
        {
            if (! isActive) return;
            const AsAudioThread a;
            core->plugin->reset (core->plugin);
        }

        void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
        {
            const AsAudioThread a;
            const auto n = buffer.getNumSamples();
            const auto inChannels = getTotalNumInputChannels(), outChannels = getTotalNumOutputChannels();
            if (! isActive || n > maxFrames) { buffer.clear(); return; }
            if (! isProcessing) isProcessing = core->plugin->start_processing (core->plugin);
            if (! isProcessing) { buffer.clear(); return; }

            events.clear();
            addChanges();
            addTransport();
            addNotes (midi);

            // Copied, as CLAP lets a plugin take its input and output to be apart
            for (auto& in : inputs)
                for (juce::uint32 ch = 0; ch < in.channel_count; ++ch) juce::FloatVectorOperations::clear (in.data32[ch], n);
            if (! inputs.empty())
                for (juce::uint32 ch = 0; ch < inputs[0].channel_count && (int) ch < inChannels; ++ch)
                    juce::FloatVectorOperations::copy (inputs[0].data32[ch], buffer.getReadPointer ((int) ch), n);

            clap_process p {};
            p.steady_time = played;
            p.frames_count = (juce::uint32) n;
            p.transport = &transport;
            p.audio_inputs = inputs.data();
            p.audio_inputs_count = (juce::uint32) inputs.size();
            p.audio_outputs = outputs.data();
            p.audio_outputs_count = (juce::uint32) outputs.size();
            p.in_events = &events.list;
            p.out_events = &eventsOut;
            const auto status = core->plugin->process (core->plugin, &p);
            played += n;

            buffer.clear();
            if (status == CLAP_PROCESS_ERROR || outputs.empty()) return;
            for (int ch = 0; ch < outChannels && ch < buffer.getNumChannels(); ++ch)
                if ((juce::uint32) ch < outputs[0].channel_count) buffer.copyFrom (ch, 0, outputs[0].data32[ch], n);
        }
        using AudioProcessor::processBlock;

        //======================================================================
        void getStateInformation (juce::MemoryBlock& to) override
        {
            to.reset();
            if (state == nullptr) return;
            const clap_ostream out { &to, [] (const clap_ostream* s, const void* data, uint64_t size) -> int64_t
            {
                static_cast<juce::MemoryBlock*> (s->ctx)->append (data, (size_t) size);
                return (juce::int64) size;
            } };
            if (! state->save (core->plugin, &out)) to.reset();
        }

        void setStateInformation (const void* data, int size) override
        {
            if (state == nullptr || size <= 0) return;
            juce::MemoryInputStream from (data, (size_t) size, false);
            const clap_istream in { &from, [] (const clap_istream* s, void* to, uint64_t n) -> int64_t
            {
                return static_cast<juce::MemoryInputStream*> (s->ctx)->read (to, (int) juce::jmin<juce::uint64> (n, 1 << 30));
            } };
            state->load (core->plugin, &in);
            readValues();
        }

        //======================================================================
        bool hasEditor() const override { return gui != nullptr && (gui->is_api_supported (core->plugin, windowApi, false) || gui->is_api_supported (core->plugin, windowApi, true)); }
        juce::AudioProcessorEditor* createEditor() override;

        /** Changes from EasyKeys, for the plugin. */
        void send (const ClapParameter& p, double plain)
        {
            {
                const juce::SpinLock::ScopedLockType l (changesLock);
                const auto w = changesFifo.write (1);
                if (w.blockSize1 > 0) changes[(size_t) w.startIndex1] = { p.info.id, p.info.cookie, plain };
            }
            if (! isActive) flushNow(); // nothing plays to take it
        }

        juce::String textFor (const ClapParameter& p, double plain) const
        {
            if (char text[256] {}; playing == 0 && params != nullptr && params->value_to_text (core->plugin, p.info.id, plain, text, sizeof (text)))
                return juce::String::fromUTF8 (text);
            return p.isStepped() ? juce::String (juce::roundToInt (plain)) : juce::String (plain, 2);
        }

        bool plainFor (const ClapParameter& p, const juce::String& text, double& plain) const
        {
            return playing == 0 && params != nullptr && params->text_to_value (core->plugin, p.info.id, text.toRawUTF8(), &plain);
        }

        std::function<void (int, int)> onResize; // asked by the plugin, in its own pixels
        const clap_plugin_gui* gui = nullptr;
        const clap_plugin* plugin() const { return core->plugin; }

    private:
        ClapInstance (std::unique_ptr<Core> c, juce::PluginDescription d)
            : AudioPluginInstance (busesFor (*c)), core (std::move (c)), description (std::move (d))
        {
            core->owner = this;
            auto* p = core->plugin;
            params = static_cast<const clap_plugin_params*> (p->get_extension (p, CLAP_EXT_PARAMS));
            state = static_cast<const clap_plugin_state*> (p->get_extension (p, CLAP_EXT_STATE));
            notePorts = static_cast<const clap_plugin_note_ports*> (p->get_extension (p, CLAP_EXT_NOTE_PORTS));
            gui = static_cast<const clap_plugin_gui*> (p->get_extension (p, CLAP_EXT_GUI));
            if (notePorts != nullptr && notePorts->count (p, true) > 0)
                if (clap_note_port_info info {}; notePorts->get (p, 0, true, &info))
                    noteDialect = info.preferred_dialect == CLAP_NOTE_DIALECT_CLAP || (info.supported_dialects & CLAP_NOTE_DIALECT_MIDI) == 0 ? CLAP_NOTE_DIALECT_CLAP : CLAP_NOTE_DIALECT_MIDI,
                    takesMidi = (info.supported_dialects & CLAP_NOTE_DIALECT_MIDI) != 0;

            if (params != nullptr)
                for (juce::uint32 i = 0; i < params->count (p); ++i)
                    if (clap_param_info info {}; params->get_info (p, i, &info))
                    {
                        double now = info.default_value;
                        params->get_value (p, info.id, &now);
                        auto x = std::make_unique<ClapParameter> (*this, info, now);
                        byId[info.id] = x.get();
                        addHostedParameter (std::move (x));
                    }
            eventsOut.ctx = this;
            eventsOut.try_push = [] (const clap_output_events* l, const clap_event_header* e) { static_cast<ClapInstance*> (l->ctx)->heard (*e); return true; };
        }

        static BusesProperties busesFor (const Core& c)
        {
            BusesProperties b;
            const auto set = [] (int n) { return n == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo(); };
            if (c.ins > 0) b = b.withInput ("In", set (c.ins));
            if (c.outs > 0) b = b.withOutput ("Out", set (c.outs));
            return b;
        }

        //======================================================================
        void addChanges()
        {
            const auto r = changesFifo.read (changesFifo.getNumReady());
            r.forEach ([&] (int i)
            {
                if (auto* e = events.add<clap_event_param_value>())
                {
                    e->header.type = CLAP_EVENT_PARAM_VALUE;
                    e->param_id = changes[(size_t) i].id;
                    e->cookie = changes[(size_t) i].cookie;
                    e->note_id = e->port_index = e->channel = e->key = -1;
                    e->value = changes[(size_t) i].value;
                }
            });
        }

        void addTransport()
        {
            transport = {};
            transport.header = { sizeof (transport), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_TRANSPORT, 0 };
            transport.tempo = 120.0;
            transport.tsig_num = transport.tsig_denom = 4;
            transport.flags = CLAP_TRANSPORT_HAS_TEMPO | CLAP_TRANSPORT_HAS_BEATS_TIMELINE | CLAP_TRANSPORT_HAS_SECONDS_TIMELINE | CLAP_TRANSPORT_HAS_TIME_SIGNATURE;
            if (auto* head = getPlayHead())
                if (const auto at = head->getPosition())
                {
                    if (const auto bpm = at->getBpm()) transport.tempo = *bpm;
                    if (const auto sig = at->getTimeSignature()) { transport.tsig_num = (juce::uint16) sig->numerator; transport.tsig_denom = (juce::uint16) sig->denominator; }
                    const auto beats = at->getPpqPosition().orFallback (0.0), seconds = at->getTimeInSeconds().orFallback (0.0);
                    const auto barBeats = transport.tsig_num * 4.0 / juce::jmax<int> (1, transport.tsig_denom);
                    transport.song_pos_beats = (clap_beattime) std::llround (beats * (double) CLAP_BEATTIME_FACTOR);
                    transport.song_pos_seconds = (clap_sectime) std::llround (seconds * (double) CLAP_SECTIME_FACTOR);
                    transport.bar_number = (juce::int32) std::floor (beats / barBeats);
                    transport.bar_start = (clap_beattime) std::llround (transport.bar_number * barBeats * (double) CLAP_BEATTIME_FACTOR);
                    if (at->getIsPlaying()) transport.flags |= CLAP_TRANSPORT_IS_PLAYING;
                }
        }

        void addNotes (const juce::MidiBuffer& midi)
        {
            if (notePorts == nullptr || noteDialect == 0) return;
            for (const auto m : midi)
            {
                const auto& msg = m.getMessage();
                const auto time = (juce::uint32) juce::jmax (0, m.samplePosition);
                if ((msg.isNoteOn() || msg.isNoteOff()) && noteDialect == CLAP_NOTE_DIALECT_CLAP)
                {
                    if (auto* e = events.add<clap_event_note>())
                    {
                        e->header.time = time;
                        e->header.type = msg.isNoteOn() ? CLAP_EVENT_NOTE_ON : CLAP_EVENT_NOTE_OFF;
                        e->note_id = -1;
                        e->port_index = 0;
                        e->channel = (juce::int16) (msg.getChannel() - 1);
                        e->key = (juce::int16) msg.getNoteNumber();
                        e->velocity = msg.getFloatVelocity();
                    }
                }
                else if (takesMidi && msg.isSysEx())
                {
                    if (auto* e = events.add<clap_event_midi_sysex>())
                    {
                        e->header.time = time;
                        e->header.type = CLAP_EVENT_MIDI_SYSEX;
                        e->buffer = m.data;
                        e->size = (juce::uint32) m.numBytes;
                    }
                }
                else if (takesMidi && m.numBytes <= 3)
                {
                    if (auto* e = events.add<clap_event_midi>())
                    {
                        e->header.time = time;
                        e->header.type = CLAP_EVENT_MIDI;
                        for (int i = 0; i < m.numBytes; ++i) e->data[i] = m.data[i];
                    }
                }
            }
        }

        /** What the plugin says back: a hand in its window moving a control, mostly. */
        void heard (const clap_event_header& e)
        {
            if (e.space_id != CLAP_CORE_EVENT_SPACE_ID || e.type != CLAP_EVENT_PARAM_VALUE) return;
            const auto& v = reinterpret_cast<const clap_event_param_value&> (e);
            if (auto it = byId.find (v.param_id); it != byId.end())
            {
                const auto normal = it->second->toNormal (v.value);
                it->second->value = normal;
                it->second->sendValueChangedMessageToListeners (normal);
            }
        }

        void flushNow()
        {
            if (params == nullptr || isActive) return;
            events.clear();
            addChanges();
            params->flush (core->plugin, &events.list, &eventsOut);
        }

        void readValues()
        {
            if (params == nullptr) return;
            for (auto& [id, p] : byId)
                if (double now = 0.0; params->get_value (core->plugin, id, &now))
                    if (const auto normal = p->toNormal (now); normal != p->value.load())
                    {
                        p->value = normal;
                        p->sendValueChangedMessageToListeners (normal);
                    }
        }

        void restart()
        {
            const juce::ScopedLock l (getCallbackLock());
            if (! isActive) return;
            prepareToPlay (sampleRate, maxFrames);
        }

        //======================================================================
        // What EasyKeys offers the plugin
        static ClapInstance::Core& coreOf (const clap_host* h) { return *static_cast<Core*> (h->host_data); }
        static void later (Core& c, std::function<void (ClapInstance&)> f)
        {
            juce::MessageManager::callAsync ([alive = c.alive, &c, f = std::move (f)] { if (*alive && c.owner != nullptr) f (*c.owner); });
        }

        static void fillHost (Core& c)
        {
            c.host.clap_version = CLAP_VERSION;
            c.host.host_data = &c;
            c.host.name = "EasyKeys";
            c.host.vendor = "EasyKeys";
            c.host.url = "";
            c.host.version = "1";
            c.host.get_extension = [] (const clap_host*, const char* id) -> const void*
            {
                const auto is = [id] (const char* x) { return strcmp (id, x) == 0; };
                if (is (CLAP_EXT_THREAD_CHECK)) return threadCheck();
                if (is (CLAP_EXT_LOG)) return log();
                if (is (CLAP_EXT_PARAMS)) return hostParams();
                if (is (CLAP_EXT_STATE)) return hostState();
                if (is (CLAP_EXT_LATENCY)) return hostLatency();
                if (is (CLAP_EXT_AUDIO_PORTS)) return hostAudioPorts();
                if (is (CLAP_EXT_NOTE_PORTS)) return hostNotePorts();
                if (is (CLAP_EXT_GUI)) return hostGui();
                if (is (CLAP_EXT_TIMER_SUPPORT)) return hostTimers();
               #if JUCE_LINUX || JUCE_BSD
                if (is (CLAP_EXT_POSIX_FD_SUPPORT)) return hostFds();
               #endif
                return nullptr;
            };
            c.host.request_restart = [] (const clap_host* h)
            {
                auto& c = coreOf (h);
                if (! c.restartWanted.exchange (true)) later (c, [&c] (ClapInstance& o) { c.restartWanted = false; o.restart(); });
            };
            c.host.request_process = [] (const clap_host*) {}; // it always plays
            c.host.request_callback = [] (const clap_host* h)
            {
                auto& c = coreOf (h);
                if (! c.callbackWanted.exchange (true)) later (c, [&c] (ClapInstance&) { c.callbackWanted = false; c.plugin->on_main_thread (c.plugin); });
            };
        }

        static const void* threadCheck() { static const clap_host_thread_check x {
            [] (const clap_host*) { return playing == 0 && juce::MessageManager::existsAndIsCurrentThread(); },
            [] (const clap_host*) { return playing > 0; } }; return &x; }
        static const void* log() { static const clap_host_log x { [] (const clap_host*, clap_log_severity, const char* message) { juce::ignoreUnused (message); DBG ("CLAP: " << message); } }; return &x; }
        static const void* hostParams() { static const clap_host_params x {
            [] (const clap_host* h, clap_param_rescan_flags flags)
            {
                if ((flags & (CLAP_PARAM_RESCAN_VALUES | CLAP_PARAM_RESCAN_TEXT | CLAP_PARAM_RESCAN_ALL)) != 0)
                    if (auto* o = coreOf (h).owner) o->readValues(); // a new list of them isn't taken until it is loaded again
            },
            [] (const clap_host*, clap_id, clap_param_clear_flags) {},
            [] (const clap_host* h)
            {
                auto& c = coreOf (h);
                if (! c.flushWanted.exchange (true)) later (c, [&c] (ClapInstance& o) { c.flushWanted = false; o.flushNow(); });
            } }; return &x; }
        static const void* hostState() { static const clap_host_state x { [] (const clap_host* h)
        {
            later (coreOf (h), [] (ClapInstance& o) { o.updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true)); });
        } }; return &x; }
        static const void* hostLatency() { static const clap_host_latency x { [] (const clap_host* h) { coreOf (h).host.request_restart (h); } }; return &x; }
        static const void* hostAudioPorts() { static const clap_host_audio_ports x { [] (const clap_host*, juce::uint32) { return false; }, [] (const clap_host*, juce::uint32) {} }; return &x; }
        static const void* hostNotePorts() { static const clap_host_note_ports x { [] (const clap_host*) -> juce::uint32 { return CLAP_NOTE_DIALECT_CLAP | CLAP_NOTE_DIALECT_MIDI; }, [] (const clap_host*, juce::uint32) {} }; return &x; }
        static const void* hostGui() { static const clap_host_gui x {
            [] (const clap_host*) {},
            [] (const clap_host* h, juce::uint32 w, juce::uint32 height)
            {
                later (coreOf (h), [w, height] (ClapInstance& o) { if (o.onResize) o.onResize ((int) w, (int) height); });
                return true;
            },
            [] (const clap_host*) { return false; },
            [] (const clap_host*) { return false; },
            [] (const clap_host*, bool) {} }; return &x; }

        //======================================================================
        static const void* hostTimers() { static const clap_host_timer_support x {
            [] (const clap_host* h, juce::uint32 ms, clap_id* id)
            {
                if (id == nullptr) return false;
                auto& c = coreOf (h);
                *id = c.nextTimer++;
                auto& t = c.timers[*id] = std::make_unique<Core::Tick> (c, *id);
                t->startTimer ((int) juce::jlimit (10u, 1000u, ms));
                return true;
            },
            [] (const clap_host* h, clap_id id)
            {
                auto& c = coreOf (h);
                const auto it = c.timers.find (id);
                if (it == c.timers.end()) return false;
                it->second->stopTimer();
                juce::MessageManager::callAsync ([gone = std::shared_ptr<Core::Tick> (std::move (it->second))] {}); // it may be asking from its own tick
                c.timers.erase (it);
                return true;
            } }; return &x; }

       #if JUCE_LINUX || JUCE_BSD
        static const void* hostFds() { static const clap_host_posix_fd_support x {
            [] (const clap_host* h, int fd, clap_posix_fd_flags_t flags)
            {
                auto& c = coreOf (h);
                if (c.fds.count (fd) != 0) return false;
                c.watch (fd, flags);
                return true;
            },
            [] (const clap_host* h, int fd, clap_posix_fd_flags_t flags)
            {
                auto& c = coreOf (h);
                if (c.fds.count (fd) == 0) return false;
                c.unwatch (fd);
                c.watch (fd, flags);
                return true;
            },
            [] (const clap_host* h, int fd)
            {
                auto& c = coreOf (h);
                if (c.fds.count (fd) == 0) return false;
                c.unwatch (fd);
                return true;
            } }; return &x; }
       #endif

        //======================================================================
        std::unique_ptr<Core> core;
        const juce::PluginDescription description;
        const clap_plugin_params* params = nullptr;
        const clap_plugin_state* state = nullptr;
        const clap_plugin_note_ports* notePorts = nullptr;
        std::map<clap_id, ClapParameter*> byId;
        juce::uint32 noteDialect = 0;
        bool takesMidi = false;

        struct Change { clap_id id; void* cookie; double value; };
        juce::SpinLock changesLock;
        juce::AbstractFifo changesFifo { 1024 };
        std::array<Change, 1024> changes {};

        double sampleRate = 48000.0;
        int maxFrames = 512;
        bool isActive = false, isProcessing = false;
        juce::int64 played = 0;
        std::vector<juce::AudioBuffer<float>> portBuffers;
        std::vector<std::vector<float*>> portPointers;
        std::vector<clap_audio_buffer> inputs, outputs;
        EventsIn events;
        clap_output_events eventsOut {};
        clap_event_transport transport {};

        friend struct ClapParameter;
    };

    void ClapParameter::setValue (float v)
    {
        value = v;
        owner.send (*this, toPlain (v));
    }
    juce::String ClapParameter::getText (float v, int length) const { return owner.textFor (*this, toPlain (v)).substring (0, length); }
    float ClapParameter::getValueForText (const juce::String& text) const
    {
        double plain = 0.0;
        return owner.plainFor (*this, text, plain) ? toNormal (plain) : toNormal (text.getDoubleValue());
    }

    //==========================================================================
    /** The plugin's own window, inside one of EasyKeys's. Where it can only have a window of its own,
        that opens beside this. */
    class ClapEditor final : public juce::AudioProcessorEditor
    {
    public:
        explicit ClapEditor (ClapInstance& o) : AudioProcessorEditor (o), owner (o), gui (*o.gui), plugin (o.plugin())
        {
            isFloating = ! gui.is_api_supported (plugin, windowApi, false);
            make();
            if (isMade && ! isFloating)
            {
                juce::uint32 w = 0, h = 0;
                if (gui.get_size (plugin, &w, &h)) setSize (logical ((int) w), logical ((int) h));
                setResizable (gui.can_resize (plugin), false);
               #if JUCE_LINUX || JUCE_BSD
                addAndMakeVisible (embed);
               #endif
            }
            else
            {
                setSize (360, 80);
                if (isMade)
                {
                    gui.suggest_title (plugin, o.getName().toRawUTF8());
                    gui.show (plugin);
                }
            }
            o.onResize = [this] (int w, int h)
            {
                const juce::ScopedValueSetter<bool> s (isAsked, true);
                setSize (logical (w), logical (h));
            };
        }

        ~ClapEditor() override
        {
            owner.onResize = nullptr;
            if (isMade) gui.destroy (plugin);
            owner.editorBeingDeleted (this);
        }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (juce::Colours::black);
            if (! isFloating) return;
            g.setColour (juce::Colours::white);
            g.drawFittedText (isMade ? "The plugin's window is open separately." : "The plugin's window couldn't be opened.", getLocalBounds().reduced (12), juce::Justification::centred, 2);
        }

        void resized() override
        {
            if (! isMade || isFloating) return;
           #if JUCE_LINUX || JUCE_BSD
            embed.setBounds (getLocalBounds());
            if (isAttached && ! isAsked && gui.can_resize (plugin))
            {
                auto w = (juce::uint32) physical (getWidth()), h = (juce::uint32) physical (getHeight());
                gui.adjust_size (plugin, &w, &h);
                gui.set_size (plugin, w, h);
            }
            if (isAttached) embed.updateEmbeddedBounds();
           #endif
        }

    private:
        void make()
        {
            isMade = gui.create (plugin, windowApi, isFloating);
           #if ! JUCE_MAC
            if (isMade && ! isFloating)
            {
                if (auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()) scale = display->scale;
                if (! gui.set_scale (plugin, scale)) scale = 1.0;
            }
           #endif
        }

        /** EasyKeys's window can be made again as it is set up, which takes what is inside it along. So
            the plugin is given its place only once the window shows, and is made again with it. */
        struct Watcher final : juce::ComponentMovementWatcher
        {
            explicit Watcher (ClapEditor& e) : ComponentMovementWatcher (&e), editor (e) {}
            void componentMovedOrResized (bool, bool) override {}
            void componentPeerChanged() override { editor.peerChanged(); }
            void componentVisibilityChanged() override { editor.attach(); }
            using ComponentMovementWatcher::componentMovedOrResized;
            using ComponentMovementWatcher::componentVisibilityChanged;
            ClapEditor& editor;
        };

        void peerChanged()
        {
            if (isAttached)
            {
                gui.destroy (plugin);
                isAttached = false;
                make();
            }
            attach();
        }

        void attach()
        {
           #if JUCE_LINUX || JUCE_BSD
            if (isAttached || ! isMade || isFloating || getPeer() == nullptr || ! isShowing()) return;
            clap_window w {};
            w.api = windowApi;
            w.x11 = (clap_xwnd) embed.getHostWindowID();
            if (w.x11 == 0) return;

            // The plugin has a connection of its own to the display, which mustn't hear of this window
            // before the display does: asked about it too soon, it is told there's no such window, and
            // X11 ends the program.
            if (auto* display = juce::XWindowSystem::getInstance()->getDisplay())
                juce::X11Symbols::getInstance()->xSync (display, False);
            isAttached = gui.set_parent (plugin, &w);
            if (! isAttached) return;
            gui.show (plugin);
            embed.updateEmbeddedBounds();
           #endif
        }

        int logical (int pixels) const { return juce::jmax (10, juce::roundToInt (pixels / scale)); }
        int physical (int size) const { return juce::roundToInt (size * scale); }

        ClapInstance& owner;
        const clap_plugin_gui& gui;
        const clap_plugin* plugin;
        double scale = 1.0;
        bool isFloating = false, isMade = false, isAttached = false, isAsked = false;
       #if JUCE_LINUX || JUCE_BSD
        juce::XEmbedComponent embed { juce::XEmbedComponentOptions{}.withWantsKeyboardFocus (true).withAllowForeignWidgetToResizeComponent (false).withIgnoreXembedMapped() };
       #endif
        Watcher watcher { *this }; // last, as it can call on all the rest
    };

    juce::AudioProcessorEditor* ClapInstance::createEditor() { return hasEditor() ? new ClapEditor (*this) : nullptr; }
}

//==============================================================================
void ClapFormat::findAllTypesForFile (juce::OwnedArray<juce::PluginDescription>& to, const juce::String& path)
{
    juce::String problem;
    const juce::File file (path);
    auto* module = Module::open (file, problem);
    if (module == nullptr) return;
    const auto count = (int) module->factory->get_plugin_count (module->factory);
    for (int i = 0; i < count; ++i)
        if (auto* d = module->factory->get_plugin_descriptor (module->factory, (juce::uint32) i); d != nullptr && d->id != nullptr && d->name != nullptr)
            to.add (new juce::PluginDescription (describe (*d, file, count)));
}

juce::StringArray ClapFormat::searchPathsForPlugins (const juce::FileSearchPath& places, bool recursive, bool)
{
    juce::StringArray all;
    for (int i = 0; i < places.getNumPaths(); ++i)
        for (const auto& e : juce::RangedDirectoryIterator (places[i], recursive, "*.clap", juce::File::findFilesAndDirectories, juce::File::FollowSymlinks::noCycles))
        {
           #if ! JUCE_MAC
            if (e.isDirectory()) continue; // a folder named so, not a plugin
           #endif
            all.addIfNotAlreadyThere (e.getFile().getFullPathName());
        }
    all.sort (false);
    return all;
}

juce::FileSearchPath ClapFormat::getDefaultLocationsToSearch()
{
    // As the CLAP standard lists them, after any the person has named
   #if JUCE_WINDOWS
    juce::FileSearchPath p (juce::SystemStats::getEnvironmentVariable ("CLAP_PATH", {}));
    p.add (juce::File::getSpecialLocation (juce::File::windowsLocalAppData).getChildFile ("Programs/Common/CLAP"));
    p.add (juce::File::getSpecialLocation (juce::File::globalApplicationsDirectory).getChildFile ("Common Files/CLAP"));
   #elif JUCE_MAC
    juce::FileSearchPath p (juce::SystemStats::getEnvironmentVariable ("CLAP_PATH", {}).replace (":", ";"));
    p.add (juce::File ("~/Library/Audio/Plug-Ins/CLAP"));
    p.add (juce::File ("/Library/Audio/Plug-Ins/CLAP"));
   #else
    juce::FileSearchPath p (juce::SystemStats::getEnvironmentVariable ("CLAP_PATH", {}).replace (":", ";"));
    p.add (juce::File ("~/.clap"));
    p.add (juce::File ("/usr/lib/clap"));
   #endif
    return p;
}

void ClapFormat::createPluginInstance (const juce::PluginDescription& d, double, int, PluginCreationCallback done)
{
    juce::String problem;
    auto p = ClapInstance::make (d, problem);
    if (p == nullptr) return done (nullptr, problem.isEmpty() ? "It couldn't be loaded" : problem);
    done (std::move (p), {});
}

} // namespace ek
