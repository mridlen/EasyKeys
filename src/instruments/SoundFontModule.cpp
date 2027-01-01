#include "Later.h"
#include "PolyModule.h"
#include "Recordings.h"
#include "SoundFont.h"

namespace ek
{
namespace
{
using Zone = SoundFont::Zone;
using S = SoundFont::Setting;

float secondsOf (int timecents) { return timecents <= -12000 ? 0.0f : std::exp2 ((float) juce::jmin (8000, timecents) / 1200.0f); }
float hzOf (int cents) { return 8.176f * std::exp2 ((float) juce::jlimit (-16000, 14000, cents) / 1200.0f); }

/** Plays the instruments in a SoundFont. Without one it has a few of its own, so that there is something to hear. */
class SoundFontPlayer final : public PolyModule, public TakesSoundFont, private juce::Timer
{
public:
    SoundFontPlayer() : PolyModule ({ "soundfont", "SoundFont Player", "Plays the instruments in a SoundFont: a file ending in .sf2 or .sf3", 0xff8fc98a, true, "SoundFont" })
    {
        auto names = Recording::shortNames();
        while (names.size() > numOwn - 1) names.remove (names.size() - 1);
        names.add ("Drum kit");
        ownNames = names;
        builtIn = &add (Param::choice ("builtIn", "Built-in instrument", names, 0));
        octave = &add (Param::linear ("transpose", "Transpose", -24.0f, 24.0f, 0.0f, "st", 0));
        tune = &add (Param::linear ("tune", "Tune", -50.0f, 50.0f, 0.0f, "ct"));
        attack = &add (Param::linear ("attack", "Attack", -100.0f, 100.0f, 0.0f, "%"));
        release = &add (Param::linear ("release", "Release", -100.0f, 100.0f, 0.0f, "%"));
        bright = &add (Param::linear ("bright", "Brightness", -48.0f, 48.0f, 0.0f, "st"));
        touch = &add (Param::percent ("touch", "Touch", 1.0f));
        width = &add (Param::percent ("width", "Width", 1.0f));
        vibrato = &add (Param::percent ("vibrato", "Vibrato", 0.0f));
        wheelVibrato = &add (Param::percent ("wheelVibrato", "Wheel to vibrato", 0.5f));
        bendRange = &add (Param::linear ("bendRange", "Bend", 0.0f, 24.0f, 2.0f, "st"));
        volume = &add (Param::linear ("volume", "Volume", -24.0f, 24.0f, 0.0f, "dB", 1));
    }
    ~SoundFontPlayer() override { stopTimer(); }

    void chosen() override { isChosen = true; build(); if (juce::MessageManager::getInstanceWithoutCreating() != nullptr && ! isTimerRunning()) startTimerHz (10); }

    juce::Result setFont (const juce::File& f) override
    {
        std::shared_ptr<SoundFont> next;
        if (const auto r = SoundFont::open (f, next); r.failed()) return r;
        path = f.getFullPathName();
        opened = std::move (next);
        choose (0);
        return juce::Result::ok();
    }
    juce::Result play (const juce::File& f, const SoundFont::Listed& which) override
    {
        if (opened == nullptr || opened->file != f || opened->changed != f.getLastModificationTime())
        {
            std::shared_ptr<SoundFont> next;
            if (const auto r = SoundFont::open (f, next); r.failed()) return r;
            opened = std::move (next);
        }
        path = f.getFullPathName();
        bank = which.bank; program = which.program; instrumentName = which.name;
        if (! find()) return juce::Result::fail ("\"" + which.name + "\" is no longer in " + f.getFileName());
        choose (index);
        return juce::Result::ok();
    }
    void closeFont() override
    {
        if (path.isEmpty()) return;
        path = instrumentName = juce::String();
        opened = nullptr;
        bank = program = index = 0;
        changed = true;
        build();
    }
    juce::File font() const override { return opened != nullptr ? opened->file : juce::File(); }
    Remedy remedy() const override { return Remedy::chooseSoundFont; }
    juce::String status() const override
    {
        const auto missing = path.isNotEmpty() && opened == nullptr;
        if (missing) return "\"" + nameOf (path) + "\" isn't where it was. Choose it again, or put it in " + folder().getFullPathName();
        if (opened == nullptr) return "Its own few instruments. Choose a SoundFont for more";
        if (heard == nullptr) return "There is nothing to play in this instrument of " + opened->file.getFileName();
        return opened->file.getFileName() + ": " + juce::String (heard->zones.size()) + " recordings, " + juce::String (juce::jmax (1, juce::roundToInt ((double) heard->bytes() / 1.0e6))) + " MB in memory";
    }

    std::vector<Page> panel() override
    {
        Graph g;
        g.type = Graph::Type::list;
        g.items = [this]
        {
            if (opened == nullptr) return path.isNotEmpty() ? juce::StringArray() : ownNames;
            juce::StringArray names;
            for (const auto& p : opened->list) names.add ((p.bank > 0 ? juce::String (p.bank) + "/" : juce::String()) + juce::String (p.program + 1) + "   " + p.name);
            return names;
        };
        g.chosen = [this] { return opened == nullptr ? builtIn->choiceIndex() : index; };
        g.choose = [this] (int i) { choose (i); };
        return { { "Instruments", {
                     { { "Instruments", 1.4f, {}, g },
                       { "Sound", 1.0f, { { { "transpose", "Transpose" }, { "tune", "Tune" }, { "bright", "Bright" } }, { { "attack", "Attack" }, { "release", "Release" }, { "width", "Width" } },
                                          { { "vibrato", "Vibrato" }, { "wheelVibrato", "Wheel" }, { "bendRange", "Bend" } }, { { "touch", "Touch" }, { "volume", "Volume" } } } } } } } };
    }

protected:
    void replaced() override { if (isChosen) build(); }
    void saveExtra (juce::XmlElement& xml) const override
    {
        if (path.isEmpty()) return;
        auto* e = xml.createNewChildElement ("SoundFont");
        e->setAttribute ("file", path);
        e->setAttribute ("bank", bank);
        e->setAttribute ("program", program);
        e->setAttribute ("name", instrumentName);
    }
    void loadExtra (const juce::XmlElement& xml) override
    {
        const auto* e = xml.getChildByName ("SoundFont");
        const auto to = e != nullptr ? e->getStringAttribute ("file") : juce::String();
        if (to != path || (to.isNotEmpty() && opened == nullptr))
        {
            path = to;
            opened = nullptr;
            // Where it was, or else among EasyKeys' own
            if (path.isNotEmpty())
                for (const auto& f : { juce::File::isAbsolutePath (path) ? juce::File (path) : juce::File(), folder().getChildFile (juce::File::createLegalFileName (nameOf (path))) })
                    if (f.existsAsFile() && SoundFont::open (f, opened).wasOk()) break;
        }
        bank = e != nullptr ? e->getIntAttribute ("bank") : 0;
        program = e != nullptr ? e->getIntAttribute ("program") : 0;
        instrumentName = e != nullptr ? e->getStringAttribute ("name") : juce::String();
        index = 0;
        if (opened != nullptr) find();
        changed = true;
    }

private:
    static constexpr int numOwn = 10, numVoices = 64;
    static juce::String nameOf (const juce::String& p) { return p.fromLastOccurrenceOf ("/", false, false).fromLastOccurrenceOf ("\\", false, false); } // from any system

    /** By its numbers and its name, or by its numbers alone if the file has changed. */
    bool find()
    {
        for (const auto byName : { true, false })
            for (size_t i = 0; i < opened->list.size(); ++i)
                if (const auto& p = opened->list[i]; p.bank == bank && p.program == program && (! byName || p.name == instrumentName)) { index = (int) i; return true; }
        return false;
    }

    void choose (int i)
    {
        if (opened == nullptr) { if (path.isEmpty()) builtIn->set (positionOf (*builtIn, (float) i)); build(); return; }
        if (! juce::isPositiveAndBelow (i, (int) opened->list.size())) return;
        index = i;
        const auto& p = opened->list[(size_t) i];
        bank = p.bank; program = p.program; instrumentName = p.name;
        changed = true;
        touched();
        build();
    }

    //==============================================================================
    /** An envelope in the shape that the specification has: up in a straight line, and down evenly in decibels, or for the other one
        evenly. */
    struct Envelope
    {
        enum Stage { waits, rises, holds, falls, stays, leaves, over };
        Stage stage = waits;
        float level = 0.0f, dB = 0.0f, since = 0.0f;
        float delay = 0, attack = 0, hold = 0, decay = 1, sustain = 0, release = 1; // seconds; sustain in dB below, or a level
        bool isLoudness = true;

        void next (float seconds) noexcept
        {
            since += seconds;
            if (stage == waits) { if (since < delay) return; since -= delay; stage = rises; }
            if (stage == rises)
            {
                if (since < attack) { level = since / attack; dB = 0.0f; return; }
                since -= attack; stage = holds; level = 1.0f; dB = 0.0f;
            }
            if (stage == holds) { if (since < hold) return; since = 0.0f; stage = falls; }
            if (stage == falls)
            {
                if (isLoudness) { dB -= 100.0f * seconds / juce::jmax (0.001f, decay); if (dB <= -sustain) { dB = -sustain; stage = stays; } level = juce::Decibels::decibelsToGain (dB, -100.0f); }
                else { level -= seconds / juce::jmax (0.001f, decay); if (level <= sustain) { level = sustain; stage = stays; } }
                if (isLoudness && dB <= -96.0f) stage = over;
            }
            else if (stage == leaves)
            {
                if (isLoudness) { dB -= 100.0f * seconds / juce::jmax (0.004f, release); level = juce::Decibels::decibelsToGain (dB, -100.0f); if (dB <= -96.0f) stage = over; }
                else level = juce::jmax (0.0f, level - seconds / juce::jmax (0.004f, release));
            }
        }
        void letGo() noexcept
        {
            if (stage >= leaves) return;
            if (stage <= rises) dB = juce::Decibels::gainToDecibels (level, -100.0f);
            stage = leaves;
        }
    };
    struct Voice
    {
        const Zone* zone = nullptr;
        int key = 0;
        bool held = false;
        juce::int64 age = 0;
        double at = 0;
        float cents = 0, gain = 0, was = 0, pan = 0, cutoff = 13500, q = 0;
        float left = 0, right = 0;
        Envelope loud, other;
        float modTurn = 0, vibTurn = 0, since = 0;
        float z1 = 0, z2 = 0;
        bool quick = false; // being cut off by another of its class
    };

    void ready() override {}
    void silence() override
    {
        for (auto& v : voices) v = {};
        clock = 0;
        dip = 1.0f;
        playing = wanted.load (std::memory_order_acquire);
        inUse.store (playing, std::memory_order_release);
    }

    void press_ (int key, float velocity) override
    {
        if (playing == nullptr) return;
        const auto hard = juce::jlimit (1, 127, juce::roundToInt (velocity * 127.0f));
        const auto note = juce::jlimit (0, 127, key + juce::roundToInt (octave->natural()));
        ++clock;
        // The same key again lets go of itself
        for (auto& v : voices) if (v.zone != nullptr && v.key == key && v.held) { v.held = false; v.loud.letGo(); v.other.letGo(); }
        for (const auto& z : playing->zones)
        {
            if (note < z.lowKey || note > z.highKey || hard < z.lowVelocity || hard > z.highVelocity) continue;
            const auto group = (int) z.set[S::exclusiveClass];
            if (group != 0) for (auto& v : voices) if (v.zone != nullptr && v.age != clock && (int) v.zone->set[S::exclusiveClass] == group) v.quick = true;
            begin (z, key, note, hard);
        }
    }
    void letGo (int key) override { for (auto& v : voices) if (v.zone != nullptr && v.key == key && v.held) { v.held = false; v.loud.letGo(); v.other.letGo(); } }

    void begin (const Zone& z, int key, int note, int hard)
    {
        Voice* v = nullptr;
        for (auto& x : voices) if (x.zone == nullptr) { v = &x; break; }
        if (v == nullptr) // the quietest of those that were let go, or the oldest
        {
            v = &voices[0];
            for (auto& x : voices)
                if (x.held != v->held ? ! x.held : x.held ? x.age < v->age : x.was < v->was) v = &x;
        }
        *v = {};
        const auto& s = z.set;
        if (s[S::fixedKey] >= 0 && s[S::fixedKey] < 128) note = s[S::fixedKey];
        if (s[S::fixedVelocity] > 0 && s[S::fixedVelocity] < 128) hard = s[S::fixedVelocity];
        v->zone = &z;
        v->key = key;
        v->held = true;
        v->age = clock;
        v->at = z.start;
        v->cents = (float) ((note - z.root) * (int) s[S::scaleTuning] + 100 * (int) s[S::coarseTune] + (int) s[S::fineTune] + z.correction);
        const auto soft = -20.0f * std::log10 ((float) hard / 127.0f); // from the curve of the specification, 0 to 96 dB
        v->gain = juce::Decibels::decibelsToGain (-0.04f * (float) juce::jlimit (0, 1440, (int) s[S::attenuation]) - touch->get() * 2.0f * soft * z.velocityToLoudness / 960.0f, -120.0f);
        v->pan = juce::jlimit (-1.0f, 1.0f, (float) s[S::panned] / 500.0f);
        v->cutoff = (float) s[S::filterHz] + touch->get() * z.velocityToFilter * (1.0f - (float) hard / 127.0f);
        v->q = juce::jlimit (0.0f, 96.0f, 0.1f * (float) s[S::filterQ]);
        const auto keyed = [note] (int time, int byKey) { return time <= -12000 ? time : time + (60 - note) * byKey; };
        const auto scale = [] (const Param* p) { return std::exp2 (0.05f * p->natural()); }; // up to 32 times
        v->loud = { Envelope::waits, 0, 0, 0, secondsOf (s[S::volDelay]), secondsOf (s[S::volAttack]) * scale (attack) + juce::jmax (0.0f, 0.002f * attack->natural()),
                    secondsOf (keyed (s[S::volHold], s[S::keyToVolHold])), secondsOf (keyed (s[S::volDecay], s[S::keyToVolDecay])), juce::jlimit (0.0f, 144.0f, 0.1f * (float) s[S::volSustain]),
                    secondsOf (s[S::volRelease]) * scale (release) + juce::jmax (0.0f, 0.01f * release->natural()), true };
        v->other = { Envelope::waits, 0, 0, 0, secondsOf (s[S::modDelay]), secondsOf (s[S::modAttack]), secondsOf (keyed (s[S::modHold], s[S::keyToModHold])),
                     secondsOf (keyed (s[S::modDecay], s[S::keyToModDecay])), 1.0f - juce::jlimit (0.0f, 1.0f, 0.001f * (float) s[S::modSustain]), secondsOf (s[S::modRelease]), false };
    }

    void render (float* l, float* r, int n) override
    {
        const auto* next = wanted.load (std::memory_order_acquire);
        if (next != playing)
        {
            auto any = false;
            for (auto& v : voices) any = any || v.zone != nullptr;
            if (! any || dip <= 0.0f)
            {
                for (auto& v : voices) v = {};
                playing = next;
                inUse.store (playing, std::memory_order_release);
            }
        }
        const auto dipTo = next != playing ? juce::jmax (0.0f, dip - 0.15f) : 1.0f, dipFrom = dip;
        const auto seconds = (float) n / rate;
        const auto shift = 100.0f * bend * bendRange->natural() + tune->natural();
        const auto wide = width->get(), vibratoNow = 50.0f * (vibrato->get() + wheel * wheelVibrato->get());
        const auto triangle = [] (float turn) { return turn < 0.25f ? 4.0f * turn : turn < 0.75f ? 2.0f - 4.0f * turn : 4.0f * turn - 4.0f; };

        for (auto& v : voices)
        {
            if (v.zone == nullptr) continue;
            const auto& z = *v.zone;
            const auto& s = z.set;
            v.since += seconds;
            v.loud.next (seconds);
            v.other.next (seconds);
            const auto turn = [&] (float& t, int delayAt, int speedAt)
            {
                if (v.since < secondsOf (s[(size_t) delayAt])) return 0.0f;
                t += juce::jmin (0.5f, hzOf (s[(size_t) speedAt]) * seconds);
                t -= std::floor (t);
                return triangle (t);
            };
            const auto wave = turn (v.modTurn, S::modLfoDelay, S::modLfoSpeed), shake = turn (v.vibTurn, S::vibLfoDelay, S::vibLfoSpeed);
            const auto cents = v.cents + shift + wave * (float) s[S::modLfoToPitch] + shake * ((float) s[S::vibLfoToPitch] + vibratoNow) + v.other.level * (float) s[S::modEnvToPitch];
            const auto step = z.sample->rate / (double) rate * std::exp2 (juce::jlimit (-120.0f, 72.0f, cents / 100.0f) / 12.0);

            // The filter only where there is one
            const auto cut = v.cutoff + 100.0f * bright->natural() + wave * (float) s[S::modLfoToFilter] + v.other.level * (float) s[S::modEnvToFilter];
            const auto filters = cut < 13400.0f || v.q > 0.5f;
            float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
            if (filters)
            {
                const auto w = juce::MathConstants<float>::twoPi * juce::jlimit (30.0f, 0.45f * rate, hzOf ((int) cut)) / rate;
                const auto alpha = std::sin (w) / (2.0f * std::pow (10.0f, (v.q - 3.01f) / 20.0f)), c = std::cos (w), a0 = 1.0f + alpha;
                const auto down = std::pow (10.0f, -0.025f * v.q); // the more it rings the quieter it is
                b1 = (1.0f - c) / a0 * down; b0 = b2 = 0.5f * b1;
                a1 = -2.0f * c / a0; a2 = (1.0f - alpha) / a0;
            }

            auto to = v.gain * v.loud.level * (s[S::modLfoToVolume] != 0 ? juce::Decibels::decibelsToGain (-0.1f * wave * (float) s[S::modLfoToVolume]) : 1.0f);
            if (v.quick) to = juce::jmax (0.0f, v.was - v.gain * seconds / 0.005f);
            const auto side = v.pan * wide;
            const auto left = 0.5f * std::sqrt (1.0f - side), right = 0.5f * std::sqrt (1.0f + side);
            const auto mode = (int) s[S::sampleModes] & 3;
            const auto loops = mode == 1 || (mode == 3 && v.held);
            const auto* data = z.sample->data.data() + SoundFont::Sample::before;
            auto ended = v.loud.stage == Envelope::over || (v.quick && to <= 0.0f);
            for (int i = 0; i < n; ++i)
            {
                const auto k = (int) v.at;
                const auto f = (float) (v.at - k);
                // Round the corner of a loop what comes next is at its start
                const auto here = [&] (int p) { return (float) data[loops && p >= z.loopEnd ? z.loopStart + (p - z.loopEnd) % (z.loopEnd - z.loopStart) : juce::jmin (p, z.end)]; };
                const auto a = (float) data[k - 1], b = here (k), c = here (k + 1), d = here (k + 2);
                const auto c1 = 0.5f * (c - a), c2 = a - 2.5f * b + 2.0f * c - 0.5f * d, c3 = 0.5f * (d - a) + 1.5f * (b - c);
                auto x = (((c3 * f + c2) * f + c1) * f + b) * (1.0f / 32768.0f);
                if (filters)
                {
                    const auto y = b0 * x + v.z1;
                    v.z1 = b1 * x - a1 * y + v.z2;
                    v.z2 = b2 * x - a2 * y;
                    x = y;
                }
                const auto along = (float) (i + 1) / (float) n;
                x *= (v.was + (to - v.was) * along) * (dipFrom + (dipTo - dipFrom) * along);
                l[i] += left * x;
                r[i] += right * x;
                v.at += step;
                if (loops) { if (v.at >= (double) z.loopEnd) v.at = z.loopStart + std::fmod (v.at - z.loopStart, (double) (z.loopEnd - z.loopStart)); }
                else if (v.at >= (double) z.end - 1.0) { ended = true; break; }
            }
            if (std::abs (v.z1) + std::abs (v.z2) < 1.0e-12f) v.z1 = v.z2 = 0.0f;
            v.was = to;
            if (ended) v = {};
        }
        dip = dipTo;
    }

    //==============================================================================
    /** Those that come with it, from the short recordings that EasyKeys makes itself. */
    static std::shared_ptr<const SoundFont::Instrument> makeOwn (int which)
    {
        auto r = std::make_shared<SoundFont::Instrument>();
        const auto zone = [&] (int recording, int root, int low, int high, bool loops, int releaseCents, int loud)
        {
            const auto from = Recording::madeShort (recording);
            if (from == nullptr) return;
            auto s = std::make_shared<SoundFont::Sample>();
            s->rate = from->rate;
            s->data.assign ((size_t) from->size() + SoundFont::Sample::before + SoundFont::Sample::after, 0);
            for (int i = 0; i < from->size(); ++i) s->data[(size_t) (i + SoundFont::Sample::before)] = from->samples[(size_t) i + 1];
            Zone z;
            z.set.fill (0);
            z.set[S::filterHz] = 13500;
            for (const auto i : { S::modLfoDelay, S::vibLfoDelay, S::modDelay, S::modAttack, S::modHold, S::modDecay, S::modRelease, S::volDelay, S::volAttack, S::volHold, S::volDecay }) z.set[(size_t) i] = -12000;
            z.set[S::volRelease] = (juce::int16) releaseCents;
            z.set[S::scaleTuning] = 100;
            z.set[S::fixedKey] = z.set[S::fixedVelocity] = -1;
            z.set[S::attenuation] = (juce::int16) loud;
            z.lowKey = low; z.highKey = high; z.root = root;
            z.end = s->size();
            if (loops)
            {
                // Its second half goes round, over into itself, a whole number of turns at C4 so that it stays in tune
                const auto turn = s->rate / 261.6256;
                const auto length = (int) std::round (std::floor (0.45 * z.end / turn) * turn);
                z.loopEnd = z.end - (int) (0.05 * s->rate);
                z.loopStart = z.loopEnd - length;
                auto* x = s->data.data() + SoundFont::Sample::before;
                const auto over = juce::jmin (length / 2, z.loopStart - 1);
                for (int i = 0; i < over; ++i)
                {
                    const auto f = (float) i / (float) over;
                    auto& to = x[z.loopEnd - over + i];
                    to = (juce::int16) juce::roundToInt (juce::jlimit (-32767.0f, 32767.0f, (float) to * std::sqrt (1.0f - f) + (float) x[z.loopStart - over + i] * std::sqrt (f)));
                }
                z.set[S::sampleModes] = 1;
            }
            z.sample = std::move (s);
            r->zones.push_back (std::move (z));
        };
        r->name = "Built in";
        if (which < numOwn - 1)
        {
            const auto sustains = which == 0 || which == 1 || which == 7 || which == 8;
            zone (which, 60, 0, 127, sustains, sustains ? -1800 : -2800, 0);
        }
        else
        {
            zone (9, 36, 0, 37, false, 1200, 0);
            zone (10, 40, 38, 47, false, 1200, 60);
            zone (11, 48, 48, 127, false, 0, 40); // and a bar of all of it, over the rest
        }
        return r;
    }

    void timerCallback() override { build(); }
    void build()
    {
        if (! isChosen) return;
        const auto* used = inUse.load (std::memory_order_acquire); // what the audio thread has let go of may go
        std::erase_if (kept, [&] (const auto& k) { return k.get() != used && k != heard; });
        const auto which = path.isEmpty() ? builtIn->choiceIndex() : -1;
        if (which == built && ! changed) return;
        built = which;
        changed = false;
        heard = which >= 0 ? makeOwn (which) : opened != nullptr ? opened->load (index) : nullptr;
        if (heard != nullptr) kept.push_back (heard);
        wanted.store (heard.get(), std::memory_order_release);
    }

    Param *builtIn, *octave, *tune, *attack, *release, *bright, *touch, *width, *vibrato, *wheelVibrato, *bendRange;

    // Message thread
    juce::StringArray ownNames;
    juce::String path, instrumentName;
    int bank = 0, program = 0, index = 0, built = -2;
    bool isChosen = false, changed = false;
    std::shared_ptr<SoundFont> opened;
    std::shared_ptr<const SoundFont::Instrument> heard;
    std::vector<std::shared_ptr<const SoundFont::Instrument>> kept; // until the audio thread no longer uses them
    // Both
    std::atomic<const SoundFont::Instrument*> wanted { nullptr }, inUse { nullptr };
    // Audio thread
    const SoundFont::Instrument* playing = nullptr;
    std::array<Voice, numVoices> voices;
    juce::int64 clock = 0;
    float dip = 1.0f;
};
} // namespace

std::unique_ptr<Module> createSoundFontPlayer() { return std::make_unique<SoundFontPlayer>(); }

const std::vector<LaterSound>& soundFontSounds()
{
    static const std::vector<LaterSound> sounds {
        { "SoundFont Player", "SoundFont Player", { { "builtIn", 0 }, { "attack", 20 }, { "release", 20 } } },
        { "Little Choir", "SoundFont Player", { { "builtIn", 1 }, { "attack", 30 }, { "release", 25 } } },
        { "Little Orchestra Hit", "SoundFont Player", { { "builtIn", 2 } } },
        { "Little Chord Stab", "SoundFont Player", { { "builtIn", 3 } } },
        { "Little Piano", "SoundFont Player", { { "builtIn", 4 } } },
        { "Little Electric Piano", "SoundFont Player", { { "builtIn", 5 } } },
        { "Little Slap Bass", "SoundFont Player", { { "builtIn", 6 }, { "transpose", -12 } } },
        { "Little Guitar", "SoundFont Player", { { "builtIn", 7 }, { "bright", -6 } } },
        { "Little Pan Pipe", "SoundFont Player", { { "builtIn", 8 }, { "vibrato", 0.15f } } },
        { "Little Drum Kit", "SoundFont Player", { { "builtIn", 9 } } },
    };
    return sounds;
}

} // namespace ek
