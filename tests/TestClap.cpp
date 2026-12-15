// A CLAP plugin for the tests: a file with two plugins in it, a sine and an effect that makes
// things louder. It keeps count of anything EasyKeys asks of it from the wrong thread, and says so in
// what it saves: level, octave up, mistakes, timer ticks and calls on the main thread, as floats.

#include <clap/clap.h>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <new>

namespace
{
const char* instrumentFeatures[] { CLAP_PLUGIN_FEATURE_INSTRUMENT, CLAP_PLUGIN_FEATURE_SYNTHESIZER, nullptr };
const char* effectFeatures[] { CLAP_PLUGIN_FEATURE_AUDIO_EFFECT, CLAP_PLUGIN_FEATURE_DELAY, nullptr };
const clap_plugin_descriptor descriptors[] {
    { CLAP_VERSION_INIT, "easykeys.test.sine", "Test sine", "Nobody", "", "", "", "1.0", "A sine for the tests", instrumentFeatures },
    { CLAP_VERSION_INIT, "easykeys.test.louder", "Test louder", "Nobody", "", "", "", "1.0", "Twice as loud at its usual level", effectFeatures } };

constexpr clap_id levelId = 7, octaveId = 9;
constexpr int turnsItself = 5; // a key, as a hand in its window would

struct Plugin
{
    clap_plugin plugin {};
    const clap_host* host = nullptr;
    const clap_host_thread_check* threads = nullptr;
    const clap_host_params* hostParams = nullptr;
    const clap_host_timer_support* hostTimers = nullptr;
    bool isEffect = false;
    double rate = 48000.0, phase = 0.0, level = 0.5, octave = 0.0;
    int note = -1;
    clap_id timer = CLAP_INVALID_ID;
    std::atomic<int> mistakes { 0 }, ticks { 0 }, callbacks { 0 };

    void onMain() { if (threads != nullptr && ! threads->is_main_thread (host)) ++mistakes; }
    void onAudio() { if (threads != nullptr && ! threads->is_audio_thread (host)) ++mistakes; }

    void take (const clap_event_header& e, const clap_output_events* out)
    {
        if (e.space_id != CLAP_CORE_EVENT_SPACE_ID) return;
        if (e.type == CLAP_EVENT_PARAM_VALUE)
        {
            const auto& v = reinterpret_cast<const clap_event_param_value&> (e);
            if (v.param_id == levelId) level = v.value;
            if (v.param_id == octaveId) octave = v.value;
        }
        else if (e.type == CLAP_EVENT_NOTE_ON || e.type == CLAP_EVENT_NOTE_OFF)
        {
            const auto& n = reinterpret_cast<const clap_event_note&> (e);
            if (e.type == CLAP_EVENT_NOTE_OFF) { if (n.key == note) note = -1; return; }
            if (n.key != turnsItself) { note = n.key; return; }
            octave = octave > 0.5 ? 0.0 : 1.0;
            clap_event_param_value said {};
            said.header = { sizeof (said), e.time, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0 };
            said.param_id = octaveId;
            said.note_id = said.port_index = said.channel = said.key = -1;
            said.value = octave;
            if (out != nullptr) out->try_push (out, &said.header);
        }
    }
};

Plugin& of (const clap_plugin* p) { return *static_cast<Plugin*> (p->plugin_data); }

//==============================================================================
const clap_plugin_params params {
    [] (const clap_plugin* p) -> uint32_t { of (p).onMain(); return 2; },
    [] (const clap_plugin* p, uint32_t i, clap_param_info* info)
    {
        of (p).onMain();
        if (i > 1) return false;
        *info = {};
        info->id = i == 0 ? levelId : octaveId;
        info->flags = CLAP_PARAM_IS_AUTOMATABLE | (i == 1 ? CLAP_PARAM_IS_STEPPED : 0);
        snprintf (info->name, sizeof (info->name), "%s", i == 0 ? "Level" : "Octave up");
        info->min_value = 0.0;
        info->max_value = 1.0;
        info->default_value = i == 0 ? 0.5 : 0.0;
        return true;
    },
    [] (const clap_plugin* p, clap_id id, double* v)
    {
        of (p).onMain();
        if (id != levelId && id != octaveId) return false;
        *v = id == levelId ? of (p).level : of (p).octave;
        return true;
    },
    [] (const clap_plugin* p, clap_id id, double v, char* text, uint32_t size)
    {
        of (p).onMain();
        if (id == levelId) snprintf (text, size, "%d %%", (int) std::lround (v * 100.0));
        else snprintf (text, size, "%s", v > 0.5 ? "On" : "Off");
        return true;
    },
    [] (const clap_plugin* p, clap_id id, const char* text, double* v)
    {
        of (p).onMain();
        if (id == levelId) { *v = atof (text) / 100.0; return true; }
        *v = strcmp (text, "On") == 0 ? 1.0 : 0.0;
        return true;
    },
    [] (const clap_plugin* p, const clap_input_events* in, const clap_output_events* out)
    {
        for (uint32_t i = 0; i < in->size (in); ++i) of (p).take (*in->get (in, i), out);
    } };

const clap_plugin_state state {
    [] (const clap_plugin* p, const clap_ostream* s)
    {
        auto& self = of (p);
        self.onMain();
        const float v[] { (float) self.level, (float) self.octave, (float) self.mistakes.load(), (float) self.ticks.load(), (float) self.callbacks.load() };
        return s->write (s, v, sizeof (v)) == (int64_t) sizeof (v);
    },
    [] (const clap_plugin* p, const clap_istream* s)
    {
        auto& self = of (p);
        self.onMain();
        float v[5] {};
        size_t got = 0;
        while (got < sizeof (v))
        {
            const auto n = s->read (s, reinterpret_cast<char*> (v) + got, sizeof (v) - got);
            if (n <= 0) break;
            got += (size_t) n;
        }
        if (got < 8) return false;
        self.level = v[0];
        self.octave = v[1];
        if (self.hostParams != nullptr) self.hostParams->rescan (self.host, CLAP_PARAM_RESCAN_VALUES);
        return true;
    } };

const clap_plugin_audio_ports audioPorts {
    [] (const clap_plugin* p, bool isInput) -> uint32_t { return isInput && ! of (p).isEffect ? 0 : 1; },
    [] (const clap_plugin*, uint32_t i, bool, clap_audio_port_info* info)
    {
        if (i != 0) return false;
        *info = {};
        snprintf (info->name, sizeof (info->name), "Main");
        info->flags = CLAP_AUDIO_PORT_IS_MAIN;
        info->channel_count = 2;
        info->port_type = CLAP_PORT_STEREO;
        info->in_place_pair = CLAP_INVALID_ID;
        return true;
    } };

const clap_plugin_note_ports notePorts {
    [] (const clap_plugin* p, bool isInput) -> uint32_t { return isInput && ! of (p).isEffect ? 1 : 0; },
    [] (const clap_plugin*, uint32_t i, bool, clap_note_port_info* info)
    {
        if (i != 0) return false;
        *info = {};
        info->supported_dialects = CLAP_NOTE_DIALECT_CLAP | CLAP_NOTE_DIALECT_MIDI;
        info->preferred_dialect = CLAP_NOTE_DIALECT_CLAP;
        snprintf (info->name, sizeof (info->name), "Notes");
        return true;
    } };

const clap_plugin_timer_support timerSupport { [] (const clap_plugin* p, clap_id) { of (p).onMain(); ++of (p).ticks; } };

//==============================================================================
const clap_plugin* create (const clap_host* host, int which)
{
    auto* self = new Plugin();
    self->host = host;
    self->isEffect = which == 1;
    auto& p = self->plugin;
    p.desc = &descriptors[which];
    p.plugin_data = self;
    p.init = [] (const clap_plugin* p)
    {
        auto& self = of (p);
        self.threads = static_cast<const clap_host_thread_check*> (self.host->get_extension (self.host, CLAP_EXT_THREAD_CHECK));
        self.hostParams = static_cast<const clap_host_params*> (self.host->get_extension (self.host, CLAP_EXT_PARAMS));
        self.hostTimers = static_cast<const clap_host_timer_support*> (self.host->get_extension (self.host, CLAP_EXT_TIMER_SUPPORT));
        self.onMain();
        if (self.hostTimers != nullptr) self.hostTimers->register_timer (self.host, 20, &self.timer);
        return true;
    };
    p.destroy = [] (const clap_plugin* p)
    {
        auto* self = &of (p);
        self->onMain();
        if (self->hostTimers != nullptr && self->timer != CLAP_INVALID_ID) self->hostTimers->unregister_timer (self->host, self->timer);
        delete self;
    };
    p.activate = [] (const clap_plugin* p, double rate, uint32_t, uint32_t)
    {
        of (p).onMain();
        of (p).rate = rate;
        of (p).host->request_callback (of (p).host);
        return true;
    };
    p.deactivate = [] (const clap_plugin* p) { of (p).onMain(); };
    p.start_processing = [] (const clap_plugin* p) { of (p).onAudio(); return true; };
    p.stop_processing = [] (const clap_plugin* p) { of (p).onAudio(); };
    p.reset = [] (const clap_plugin* p) { of (p).onAudio(); of (p).note = -1; };
    p.process = [] (const clap_plugin* p, const clap_process* process) -> clap_process_status
    {
        auto& self = of (p);
        self.onAudio();
        const auto* in = process->in_events;
        uint32_t next = 0;
        const auto events = in->size (in);
        auto* out = process->audio_outputs[0].data32;
        for (uint32_t i = 0; i < process->frames_count; ++i)
        {
            for (; next < events && in->get (in, next)->time <= i; ++next) self.take (*in->get (in, next), process->out_events);
            if (self.isEffect)
            {
                for (int ch = 0; ch < 2; ++ch) out[ch][i] = process->audio_inputs[0].data32[ch][i] * (float) self.level * 2.0f;
                continue;
            }
            auto v = 0.0f;
            if (self.note >= 0)
            {
                self.phase += 440.0 * std::pow (2.0, (self.note - 69) / 12.0) * (self.octave > 0.5 ? 2.0 : 1.0) / self.rate;
                v = (float) (self.level * std::sin (2.0 * 3.14159265358979323846 * self.phase));
            }
            out[0][i] = out[1][i] = v;
        }
        return CLAP_PROCESS_CONTINUE;
    };
    p.get_extension = [] (const clap_plugin* p, const char* id) -> const void*
    {
        if (strcmp (id, CLAP_EXT_PARAMS) == 0) return &params;
        if (strcmp (id, CLAP_EXT_STATE) == 0) return &state;
        if (strcmp (id, CLAP_EXT_AUDIO_PORTS) == 0) return &audioPorts;
        if (strcmp (id, CLAP_EXT_NOTE_PORTS) == 0 && ! of (p).isEffect) return &notePorts;
        if (strcmp (id, CLAP_EXT_TIMER_SUPPORT) == 0) return &timerSupport;
        return nullptr;
    };
    p.on_main_thread = [] (const clap_plugin* p) { of (p).onMain(); ++of (p).callbacks; };
    return &p;
}

const clap_plugin_factory factory {
    [] (const clap_plugin_factory*) -> uint32_t { return 2; },
    [] (const clap_plugin_factory*, uint32_t i) -> const clap_plugin_descriptor* { return i < 2 ? &descriptors[i] : nullptr; },
    [] (const clap_plugin_factory*, const clap_host* host, const char* id) -> const clap_plugin*
    {
        if (! clap_version_is_compatible (host->clap_version)) return nullptr;
        for (int i = 0; i < 2; ++i) if (strcmp (id, descriptors[i].id) == 0) return create (host, i);
        return nullptr;
    } };
}

extern "C" CLAP_EXPORT const clap_plugin_entry clap_entry {
    CLAP_VERSION_INIT,
    [] (const char*) { return true; },
    [] {},
    [] (const char* id) -> const void* { return strcmp (id, CLAP_PLUGIN_FACTORY_ID) == 0 ? &factory : nullptr; } };
