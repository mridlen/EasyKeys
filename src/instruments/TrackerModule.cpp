#include "ChipModule.h"
#include "Later.h"
#include "Recordings.h"
#include "Samples.h"

namespace ek
{
namespace
{
/** The note of a recording, as a key with a fraction, or below 0 if it hasn't got one: how far apart its waves are, where it is
    loudest (YIN, by de Cheveigne and Kawahara). */
float noteOf (const Recording& r)
{
    const auto rate = r.rate, size = (double) r.size();
    const auto longest = (int) (rate / 40.0), shortest = juce::jmax (2, (int) (rate / 2000.0)), window = longest;
    if (size < 3.0 * longest) return -1.0f;
    std::vector<float> notes;
    // Several places, of which the middle one counts
    for (const auto part : { 0.05, 0.12, 0.2, 0.3, 0.4, 0.5, 0.6 })
    {
        const auto from = (int) (part * (size - 2.0 * longest)) + 1;
        const auto* x = r.samples.data() + from;
        std::vector<float> apart ((size_t) longest + 1, 1.0f);
        double sum = 0, power = 0;
        for (int i = 0; i < window; ++i) power += (double) x[i] * x[i];
        if (power / window < 250.0 * 250.0) continue; // nothing there
        for (int lag = 1; lag <= longest; ++lag)
        {
            double d = 0;
            for (int i = 0; i < window; i += 2) { const auto e = (double) x[i] - x[i + lag]; d += e * e; }
            sum += d;
            apart[(size_t) lag] = sum > 0.0 ? (float) (d * lag / sum) : 1.0f;
        }
        auto best = -1;
        for (int lag = shortest; lag < longest; ++lag)
            if (apart[(size_t) lag] < 0.15f) { while (lag + 1 < longest && apart[(size_t) lag + 1] < apart[(size_t) lag]) ++lag; best = lag; break; }
        if (best < 2) continue;
        const auto a = apart[(size_t) best - 1], b = apart[(size_t) best], c = apart[(size_t) best + 1], bend = a - 2.0f * b + c;
        const auto lag = (float) best + (std::abs (bend) > 1.0e-9f ? juce::jlimit (-0.5f, 0.5f, 0.5f * (a - c) / bend) : 0.0f);
        notes.push_back (69.0f + 12.0f * std::log2 ((float) rate / lag / 440.0f));
    }
    if (notes.size() < 2) return -1.0f;
    std::sort (notes.begin(), notes.end());
    return notes[notes.size() / 2];
}

/** One recording over the whole keyboard, as the trackers of the home computers played it: a part of it goes round and round while the
    key is held, and it can be as rough as it was then. */
class Tracker final : public ChipModule, public TakesRecording, private juce::Timer
{
public:
    enum Loop { off, forward, backAndForth };
    enum Smoothing { none, straight, rounded, clean };

    Tracker() : ChipModule ({ "tracker", "Tracker Sampler", "One recording over the whole keyboard, as the trackers played it", 0xffe0c04f, true, "Tracker" }, 8, {})
    {
        juce::StringArray names { "Your own" };
        names.addArray (Recording::shortNames());
        source = &add (Param::choice ("source", "Recording", names, 1));
        root = &add (Param::linear ("root", "Its note", 0.0f, 127.0f, 60.0f, "", 0));
        rootFine = &add (Param::linear ("rootFine", "Its note, finely", -50.0f, 50.0f, 0.0f, "ct"));
        start = &add (Param::percent ("start", "Starts at", 0.0f));
        loopStart = &add (Param::percent ("loopStart", "Loop starts at", 0.4f));
        loopEnd = &add (Param::percent ("loopEnd", "Loop ends at", 0.9f));
        finish = &add (Param::percent ("end", "Ends at", 1.0f));
        loop = &add (Param::choice ("loop", "While a key is held", { "Once", "Goes round", "Back and forth" }, forward));
        neat = &add (Param::toggle ("neat", "Loop without a click", true));
        backwards = &add (Param::toggle ("backwards", "Backwards", false));
        wholly = &add (Param::toggle ("wholly", "Plays to its end when a key is let go", false));
        slices = &add (Param::choice ("slices", "Keys choose", { "The pitch", "One of 8 slices", "One of 16 slices" }, 0));
        adsr[0] = &add (Param::logarithmic ("attack", "Attack", 1.0f, 5000.0f, 1.0f, "ms"));
        adsr[1] = &add (Param::logarithmic ("decay", "Decay", 5.0f, 20000.0f, 2000.0f, "ms"));
        adsr[2] = &add (Param::percent ("sustain", "Sustain", 1.0f));
        adsr[3] = &add (Param::logarithmic ("release", "Release", 5.0f, 10000.0f, 150.0f, "ms"));
        for (auto& s : shown) s.store (-1.0f);
        smoothing = &add (Param::choice ("smoothing", "Between its samples", { "Steps", "Straight lines", "Rounded off", "Clean" }, clean));
        bits = &add (Param::linear ("bits", "Bits", 3.0f, 16.0f, 16.0f, "", 0));
        lowRate = &add (Param::logarithmic ("lowRate", "Recorded at", 2000.0f, 48000.0f, 48000.0f, "Hz"));
        tone = &add (Param::logarithmic ("tone", "Low-pass", 200.0f, 20000.0f, 20000.0f, "Hz"));
        spread = &add (Param::percent ("spread", "Voices left and right", 0.0f));
        echo = &add (Param::percent ("echo", "Echo", 0.0f));
        echoTime = &add (Param::linear ("echoTime", "Echo after", 16.0f, 240.0f, 144.0f, "ms", 0));
        echoBack = &add (Param::percent ("echoBack", "Echo repeats", 0.45f));
        addPlaying (6.0f);
    }
    ~Tracker() override { stopTimer(); }

    void chosen() override
    {
        isChosen = true;
        makeEcho();
        build();
        if (juce::MessageManager::getInstanceWithoutCreating() != nullptr && ! isTimerRunning()) startTimerHz (10);
    }

    /** One that the player has chosen: its note is looked for. */
    void setOwn (const juce::String& f) override
    {
        take (f);
        source->set (0.0f);
        build();
        if (heard == nullptr) return;
        const auto note = noteOf (*heard);
        const auto near = note < 0.0f ? 60.0f : std::round (note);
        root->set (positionOf (*root, near));
        rootFine->set (positionOf (*rootFine, note < 0.0f ? 0.0f : 100.0f * (note - near)));
        found = note >= 0.0f;
    }
    juce::String own() const override { return file; }
    juce::String asksFor() const override { return "Choose a recording to play"; }
    Remedy remedy() const override { return source->choiceIndex() == 0 ? Remedy::chooseRecording : Remedy::none; }
    juce::String status() const override
    {
        if (source->choiceIndex() != 0) return {};
        if (file.isEmpty()) return "Choose a recording to play";
        if (heard == nullptr) return "\"" + SampleStore::nameOfOwn (file) + "\" is missing from your recordings";
        return "Your own: " + SampleStore::nameOfOwn (file) + (found ? juce::String() : juce::String (". No note was found in it: set it by ear"));
    }

    std::vector<Page> panel() override
    {
        Graph g;
        g.type = Graph::Type::picture;
        g.live = true;
        g.markers = { "start", "loopStart", "loopEnd", "end" };
        g.watched = { "source", "start", "loopStart", "loopEnd", "end", "loop", "slices" };
        g.picture = [this] (juce::Graphics& to, juce::Rectangle<float> r)
        {
            const auto accent = juce::Colour (info.accent);
            const auto x = [&r] (float place) { return r.getX() + place * r.getWidth(); };
            const auto a = start->get(), b = juce::jmax (a, finish->get()), c = juce::jlimit (a, b, loopStart->get()), d = juce::jlimit (c, b, loopEnd->get());
            const auto loops = loop->choiceIndex() != off;
            if (loops)
            {
                to.setColour (accent.withAlpha (0.12f));
                to.fillRect (juce::Rectangle<float>::leftTopRightBottom (x (c), r.getY(), x (d), r.getBottom()));
            }
            for (size_t i = 0; i < outline.size(); ++i)
            {
                const auto place = (float) i / (float) outline.size();
                const auto h = juce::jmax (0.5f, 0.42f * r.getHeight() * outline[i]);
                to.setColour (accent.withAlpha (place < a || place > b ? 0.15f : 0.6f));
                to.fillRect (x (place), r.getCentreY() - h, juce::jmax (1.0f, r.getWidth() / (float) outline.size() - 1.0f), 2.0f * h);
            }
            if (const auto parts = 8 * slices->choiceIndex(); parts > 0)
            {
                to.setColour (juce::Colours::white.withAlpha (0.25f));
                for (int i = 1; i < parts; ++i) to.fillRect (x (a + (b - a) * (float) i / (float) parts), r.getY(), 1.0f, r.getHeight());
            }
            const auto mark = [&] (float place, const char* name, bool low)
            {
                to.setColour (juce::Colours::white.withAlpha (0.8f));
                to.fillRect (x (place) - 0.75f, r.getY(), 1.5f, r.getHeight());
                to.setFont (13.0f);
                const auto atRight = place > 0.9f;
                to.drawText (name, juce::Rectangle<float> (atRight ? x (place) - 74.0f : x (place) + 4.0f, low ? r.getBottom() - 16.0f : r.getY(), 70.0f, 16.0f), atRight ? juce::Justification::centredRight : juce::Justification::centredLeft);
            };
            mark (a, "Start", false);
            mark (b, "End", false);
            if (loops) { mark (c, "Loop", true); mark (d, "Loop's end", true); }
            to.setColour (juce::Colours::white);
            for (const auto& s : shown)
                if (const auto place = s.load (std::memory_order_relaxed); place >= 0.0f) to.fillEllipse (juce::Rectangle<float> (6, 6).withCentre ({ x (place), r.getCentreY() }));
        };
        return { { "Recording", {
                     { { "The recording: drag its start, its end and the loop", 1.0f, { { { "source", "" }, { "root", "Its note" }, { "rootFine", "Finely" }, { "loop", "" }, { "neat", "Neat loop" }, { "backwards", "Backwards" } } }, g } },
                     { { "Volume", 1.2f, { { { "attack", "Attack" }, { "decay", "Decay" }, { "sustain", "Sustain" }, { "release", "Release" } } } },
                       { "Keys", 1.0f, { { { "slices", "" }, { "wholly", "To its end" } } } } } } },
                 { "Machine", {
                     { { "How rough it is", 1.0f, { { { "smoothing", "" }, { "bits", "Bits" }, { "lowRate", "Recorded at" }, { "tone", "Low-pass" }, { "spread", "Left, right" } } } } },
                     { { "Echo", 1.0f, { { { "echo", "Level" }, { "echoTime", "After" }, { "echoBack", "Repeats" } } } } } } },
                 ornamentPage(), playingPage() };
    }

    void prepareToPlay (double sampleRate, int maxBlock) override
    {
        ChipModule::prepareToPlay (sampleRate, maxBlock);
        cardRate = (float) sampleRate;
        if (isChosen) makeEcho();
    }
    void reset() override
    {
        ChipModule::reset();
        clearEcho();
        for (auto& s : shown) s.store (-1.0f);
        dip = 1.0f;
    }
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer& midi) override
    {
        ChipModule::processBlock (b, midi);
        for (size_t i = 0; i < shown.size(); ++i) shown[i].store (keyOf ((int) i).sounding && playing != nullptr ? (float) (voices[i].at / (double) playing->size()) : -1.0f, std::memory_order_relaxed);
        addEcho (b);
    }
    using AudioProcessor::processBlock;

protected:
    void replaced() override { if (isChosen) build(); }
    void saveExtra (juce::XmlElement& xml) const override
    {
        ChipModule::saveExtra (xml);
        if (file.isNotEmpty()) xml.createNewChildElement ("Recording")->setAttribute ("file", file);
    }
    void loadExtra (const juce::XmlElement& xml) override
    {
        ChipModule::loadExtra (xml);
        const auto* e = xml.getChildByName ("Recording");
        take (e != nullptr ? e->getStringAttribute ("file") : juce::String());
    }

private:
    struct Voice
    {
        Contour contour;
        double at = 1.0;
        bool begun = false, ended = false, back = false;
        std::array<float, 2> low {};
        double first = 0.0, last = 0.0; // of the slice
    };

    void take (const juce::String& f) { if (f == file) return; file = f; found = true; touched(); built = -1; }

    void quieten (int n) override { voices[(size_t) n] = {}; }
    void strike (int n, bool afresh) override
    {
        if (! afresh) return;
        auto& v = voices[(size_t) n];
        v.contour.rising = true;
        v.begun = v.ended = v.back = false;
    }

    void newBlock() override
    {
        // Another recording: what is heard goes away first
        const auto* next = wanted.load (std::memory_order_acquire);
        now.leaves = next != playing;
        if (now.leaves)
        {
            auto any = false;
            for (int n = 0; n < mostVoices; ++n) any = any || keyOf (n).sounding;
            if (! any || playing == nullptr || dip <= 0.001f)
            {
                playing = next;
                inUse.store (playing, std::memory_order_release);
                now.leaves = false;
                for (auto& v : voices) v.begun = false;
                looped = { -1.0f, -1.0f };
            }
        }
        now.fade = 1.0f / (0.003f * rate);
        if (playing == nullptr) return;

        const auto size = (double) playing->size() - 2.0;
        const auto a = start->get(), b = juce::jmax (a, finish->get());
        now.first = 1.0 + a * size;
        now.last = juce::jmax (now.first + 8.0, 1.0 + b * size);
        now.loop = loop->choiceIndex();
        now.back = backwards->isOn();
        now.wholly = wholly->isOn();
        now.parts = 8 * slices->choiceIndex();
        if (const std::array<float, 2> want { juce::jlimit (a, b, loopStart->get()), juce::jlimit (a, b, loopEnd->get()) }; want != looped || neat->isOn() != wasNeat)
        {
            looped = want;
            wasNeat = neat->isOn();
            now.loopFrom = 1.0 + want[0] * size;
            now.loopTo = juce::jmax (now.loopFrom + 16.0, 1.0 + want[1] * size);
            if (now.loopTo > size) { now.loopTo = size; now.loopFrom = juce::jmin (now.loopFrom, size - 16.0); }
            if (wasNeat) neaten (size);
        }
        now.smoothing = smoothing->choiceIndex();
        const auto b1 = std::round (bits->natural());
        now.heights = b1 >= 16.0f ? 0.0f : std::exp2 (b1 - 1.0f) / 32000.0f;
        now.grid = juce::jmax (1.0, playing->rate / (double) lowRate->natural());
        now.tone = tone->get() >= 1.0f ? 1.0f : 1.0f - std::exp (-juce::MathConstants<float>::twoPi * tone->natural() / rate);
        now.spread = spread->get();
        now.pitch = (double) (std::round (root->natural()) + 0.01f * rootFine->natural());
        now.gain = 1.35f * playing->strength;
        for (auto& v : voices) setContour (v.contour, adsr);
    }

    /** Ends the loop where what comes next is most like what comes after its start, near to where it was put. */
    void neaten (double size)
    {
        const auto* x = playing->samples.data();
        const auto from = (int) now.loopFrom, to = (int) now.loopTo;
        constexpr int like = 48;
        const auto reach = juce::jmin (1200, (to - from) / 3);
        if (reach < 8 || from < like + 1) return;
        auto best = to;
        auto least = std::numeric_limits<double>::max();
        for (int k = to - reach; k <= to + reach; ++k)
        {
            if (k + like >= (int) size) break;
            double d = 0;
            for (int i = -like; i < like; i += 3) { const auto e = (double) x[from + i] - x[k + i]; d += e * e; }
            if (d < least) { least = d; best = k; }
        }
        now.loopTo = best;
    }

    /** What is at one place of the recording, as the machine had it: fewer bits, and fewer samples in a second. */
    float node (double k) const noexcept
    {
        const auto place = juce::jlimit (0.0, (double) playing->size() - 1.0, k * now.grid);
        auto x = playing->at (place);
        if (now.grid > 1.5) x = 0.5f * (x + playing->at (juce::jmin (place + 0.5 * now.grid, (double) playing->size() - 1.0)));
        return now.heights > 0.0f ? std::round (x * now.heights) / now.heights : x;
    }
    float read (double at, double step) const noexcept
    {
        if (now.smoothing == clean && now.grid <= 1.0 && now.heights <= 0.0f) return playing->at (juce::jlimit (0.0, (double) playing->size() - 1.0, at));
        const auto p = at / now.grid, k = std::floor (p);
        const auto f = (float) (p - k);
        if (now.smoothing == none)
        {
            // Steps, of which each sample hears its share
            const auto wide = (float) (step / now.grid);
            const auto here = node (k);
            return f >= wide || wide >= 1.0f ? here : node (k - 1.0) + (here - node (k - 1.0)) * (f / wide);
        }
        if (now.smoothing == straight) { const auto a = node (k); return a + f * (node (k + 1.0) - a); }
        const auto a = node (k - 1.0), b = node (k), c = node (k + 1.0), d = node (k + 2.0);
        if (now.smoothing == rounded)
        {
            // A bell over four of them, which takes some of the treble away, as the console's chip did
            const auto g = 1.0f - f;
            return (g * g * g * a + (3.0f * f * f * f - 6.0f * f * f + 4.0f) * b + (3.0f * g * g * g - 6.0f * g * g + 4.0f) * c + f * f * f * d) / 6.0f;
        }
        const auto c1 = 0.5f * (c - a), c2 = a - 2.5f * b + 2.0f * c - 0.5f * d, c3 = 0.5f * (d - a) + 1.5f * (b - c);
        return ((c3 * f + c2) * f + c1) * f + b;
    }

    Sides render (int n, float pitch, bool& finished) override
    {
        auto& v = voices[(size_t) n];
        const auto& key = keyOf (n);
        if (now.leaves) dip = juce::jmax (0.0f, dip - now.fade * 0.125f);
        else if (dip < 1.0f) dip = juce::jmin (1.0f, dip + now.fade);
        const auto level = v.contour.next (key.gate || (now.wholly && ! v.ended));
        finished = level < 1.0e-4f || v.ended || playing == nullptr;
        if (playing == nullptr) return {};

        if (! v.begun)
        {
            v.begun = true;
            v.first = now.first;
            v.last = now.last;
            if (now.parts > 0)
            {
                const auto part = (((int) std::round (key.goal) - 36) % now.parts + now.parts) % now.parts;
                const auto wide = (now.last - now.first) / now.parts;
                v.first = now.first + wide * part;
                v.last = v.first + wide;
            }
            v.back = now.back;
            v.at = v.back ? v.last : v.first;
        }
        if (v.ended) return {};
        const auto up = now.parts > 0 ? (double) (pitch - key.goal) : (double) pitch - now.pitch; // slices keep their own
        const auto step = juce::jlimit (1.0e-5, 64.0, playing->rate / (double) rate * std::exp2 (up / 12.0));
        auto x = read (v.at, step) * now.gain;

        // On to the next place. A loop that goes round, or back and forth
        v.at += v.back ? -step : step;
        const auto loops = now.loop != off && now.parts == 0;
        if (loops)
        {
            const auto wide = now.loopTo - now.loopFrom;
            if (now.loop == forward)
            {
                if (! v.back && v.at >= now.loopTo) v.at -= wide * std::ceil ((v.at - now.loopTo + 1.0e-9) / wide);
                if (v.back && v.at < now.loopFrom) v.at += wide * std::ceil ((now.loopFrom - v.at) / wide);
            }
            else if (! v.back && v.at >= now.loopTo) { v.back = true; v.at = juce::jmax (now.loopFrom, 2.0 * now.loopTo - v.at); }
            else if (v.back && v.at < now.loopFrom) { v.back = false; v.at = juce::jmin (now.loopTo, 2.0 * now.loopFrom - v.at); }
        }
        else
        {
            // The last moments fade, so that an end in the middle of something doesn't click
            const auto left = (v.back ? v.at - v.first : v.last - v.at) / step;
            const auto ease = 0.002 * rate;
            if (left < ease) x *= (float) juce::jmax (0.0, left / ease);
            if (left <= 0.0) v.ended = true;
        }
        if (now.tone < 1.0f)
        {
            v.low[0] += (x - v.low[0]) * now.tone;
            v.low[1] += (v.low[0] - v.low[1]) * now.tone;
            x = v.low[1];
        }
        x *= level * dip;
        // The home computer had its channels hard on one side or the other
        const auto side = n % 4 == 0 || n % 4 == 3 ? -1.0f : 1.0f;
        return { x * (1.0f - 0.85f * now.spread * juce::jmax (0.0f, side)), x * (1.0f - 0.85f * now.spread * juce::jmax (0.0f, -side)) };
    }

    //==============================================================================
    void makeEcho()
    {
        const auto wanted_ = (size_t) (0.25f * cardRate) + 8;
        if (cardRate <= 0.0f || line[0].size() == wanted_) return;
        const juce::ScopedLock l (getCallbackLock());
        for (auto& x : line) x.assign (wanted_, 0.0f);
        lineAt = 0;
        rings = 0;
    }
    void clearEcho() { for (auto& x : line) std::fill (x.begin(), x.end(), 0.0f); echoLow.fill (0.0f); rings = 0; }

    void addEcho (juce::AudioBuffer<float>& b)
    {
        const auto size = (int) line[0].size(), n = b.getNumSamples();
        const auto level = echo->get(), back = 0.85f * echoBack->get();
        if (size == 0 || (level <= 0.0f && rings == 0)) return;
        const auto after = juce::jlimit (1, size - 1, (int) (0.001f * echoTime->natural() * cardRate));
        const auto dark = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 4500.0f / cardRate);
        auto loudest = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            const auto from = (lineAt - after + size) % size;
            for (size_t ch = 0; ch < 2; ++ch)
            {
                auto* out = b.getWritePointer ((int) ch);
                echoLow[ch] += (line[ch][(size_t) from] - echoLow[ch]) * dark;
                line[ch][(size_t) lineAt] = out[i] + back * echoLow[ch];
                loudest = juce::jmax (loudest, std::abs (line[ch][(size_t) lineAt]));
                out[i] += level * echoLow[ch];
            }
            lineAt = (lineAt + 1) % size;
        }
        if (loudest > 1.0e-5f) rings = size;
        else if (rings > 0) { rings = juce::jmax (0, rings - n); if (rings == 0) clearEcho(); }
    }

    /** Makes or reads what is chosen, if it isn't there yet. Message thread. */
    void timerCallback() override { build(); }
    void build()
    {
        if (! isChosen) return;
        const auto* used = inUse.load (std::memory_order_acquire); // what the audio thread has let go of may go
        std::erase_if (kept, [&] (const auto& k) { return k.get() != used && k != heard; });
        const auto which = source->choiceIndex();
        if (which == built) return;
        built = which;
        heard = which == 0 ? Recording::own (file) : Recording::madeShort (which - 1);
        if (heard != nullptr) kept.push_back (heard);
        outline.assign (heard != nullptr ? 220 : 0, 0.0f);
        for (size_t i = 0; i < outline.size(); ++i)
        {
            const auto per = juce::jmax (1, heard->size() / (int) outline.size());
            for (int k = 0; k < per; k += 1 + per / 200) outline[i] = juce::jmax (outline[i], std::abs ((float) heard->samples[(size_t) juce::jmin (heard->size() - 1, (int) i * per + k)]) / 32000.0f);
        }
        wanted.store (heard.get(), std::memory_order_release);
    }

    Param *source, *root, *rootFine, *start, *loopStart, *loopEnd, *finish, *loop, *neat, *backwards, *wholly, *slices, *adsr[4], *smoothing, *bits, *lowRate, *tone, *spread, *echo, *echoTime, *echoBack;

    // Message thread
    juce::String file;
    bool isChosen = false, found = true;
    int built = -1;
    std::shared_ptr<const Recording> heard;
    std::vector<std::shared_ptr<const Recording>> kept; // until the audio thread no longer uses them
    std::vector<float> outline;
    // Both
    std::atomic<const Recording*> wanted { nullptr }, inUse { nullptr };
    std::array<std::atomic<float>, mostVoices> shown;
    // Audio thread
    const Recording* playing = nullptr;
    std::array<Voice, mostVoices> voices;
    float cardRate = 0.0f, dip = 1.0f;
    std::array<float, 2> looped { -1.0f, -1.0f };
    bool wasNeat = false;
    std::array<std::vector<float>, 2> line;
    std::array<float, 2> echoLow {};
    int lineAt = 0, rings = 0;
    struct
    {
        double first, last, loopFrom, loopTo, grid, pitch;
        int loop, parts, smoothing;
        float heights, tone, spread, gain, fade;
        bool back, wholly, leaves;
    } now {};
};
} // namespace

std::unique_ptr<Module> createTracker() { return std::make_unique<Tracker>(); }

const std::vector<LaterSound>& trackerSounds()
{
    enum { own, strings, choir, hit, stab, piano, tines, slap, guitar, pipe, kick, snare, breakBeat };
    enum { once, round, backAndForth };
    enum { steps, straight, rounded, clean };
    enum { inChords, single, singleJoined };
    enum { none, halfUp, above, slideUp, flick, below, fifthOctave, mordent, turn, trill, major, minor, majorFall, minorFall, seventh, suspended, octaves, fallingOctaves, mine };
    static const std::vector<LaterSound> sounds {
        // The home computer: eight bits, steps, and its channels on two sides
        { "Tracker Sampler", "Tracker Sampler: home computer", { { "source", strings }, { "smoothing", steps }, { "bits", 8 }, { "lowRate", 16700 }, { "tone", 7000 }, { "spread", 0.4f }, { "loopStart", 0.35f }, { "loopEnd", 0.9f }, { "release", 300 }, { "attack", 20 } } },
        { "Eight-Bit Choir", "Tracker Sampler: home computer", { { "source", choir }, { "smoothing", steps }, { "bits", 8 }, { "lowRate", 11000 }, { "tone", 5500 }, { "spread", 0.5f }, { "loopStart", 0.3f }, { "release", 400 }, { "attack", 40 } } },
        { "Orchestra Hit", "Tracker Sampler: home computer", { { "source", hit }, { "loop", once }, { "smoothing", steps }, { "bits", 8 }, { "lowRate", 14000 }, { "wholly", 1 } } },
        { "Rave Stab", "Tracker Sampler: home computer", { { "source", stab }, { "loop", once }, { "smoothing", steps }, { "bits", 8 }, { "lowRate", 16700 }, { "decay", 600 }, { "sustain", 0.4f } } },
        { "Module Piano", "Tracker Sampler: home computer", { { "source", piano }, { "loop", once }, { "smoothing", steps }, { "bits", 8 }, { "lowRate", 12000 }, { "tone", 6000 }, { "release", 200 } } },
        { "Three-Bit Slap", "Tracker Sampler: home computer", { { "source", slap }, { "loop", once }, { "smoothing", steps }, { "bits", 4 }, { "lowRate", 9000 }, { "release", 80 }, { "mode", single } } },
        { "Arpeggio Of One Sample", "Tracker Sampler: home computer", { { "source", tines }, { "smoothing", steps }, { "bits", 8 }, { "lowRate", 11000 }, { "ornament", minor }, { "ornamentLoops", 1 }, { "ornamentSpeed", 50 }, { "loopStart", 0.2f }, { "loopEnd", 0.6f }, { "decay", 1500 }, { "sustain", 0.4f } } },
        { "Guitar On A Disk", "Tracker Sampler: home computer", { { "source", guitar }, { "smoothing", steps }, { "bits", 7 }, { "lowRate", 13000 }, { "loopStart", 0.4f }, { "spread", 0.6f }, { "vibrato", 0.25f }, { "vibratoDelay", 500 }, { "release", 90 } } },
        { "Tiny Loop Lead", "Tracker Sampler: home computer", { { "source", guitar }, { "smoothing", steps }, { "bits", 8 }, { "lowRate", 16700 }, { "start", 0.3f }, { "loopStart", 0.3f }, { "loopEnd", 0.32f }, { "vibrato", 0.35f }, { "ornament", slideUp }, { "mode", singleJoined }, { "glide", 40 } } },

        // The console: rounded off, with an echo
        { "Console Strings", "Tracker Sampler: console", { { "source", strings }, { "smoothing", rounded }, { "bits", 12 }, { "lowRate", 16000 }, { "loopStart", 0.35f }, { "echo", 0.5f }, { "echoTime", 176 }, { "echoBack", 0.5f }, { "attack", 90 }, { "release", 500 } } },
        { "Console Pan Pipe", "Tracker Sampler: console", { { "source", pipe }, { "smoothing", rounded }, { "bits", 12 }, { "lowRate", 22000 }, { "loopStart", 0.45f }, { "echo", 0.45f }, { "echoTime", 208 }, { "vibrato", 0.2f }, { "vibratoDelay", 300 }, { "release", 200 } } },
        { "Console Electric Piano", "Tracker Sampler: console", { { "source", tines }, { "loop", once }, { "smoothing", rounded }, { "bits", 11 }, { "lowRate", 18000 }, { "echo", 0.4f }, { "echoTime", 128 }, { "release", 300 } } },
        { "Console Slap Bass", "Tracker Sampler: console", { { "source", slap }, { "loop", once }, { "smoothing", rounded }, { "bits", 12 }, { "lowRate", 16000 }, { "echo", 0.2f }, { "echoTime", 96 }, { "release", 90 }, { "mode", single } } },
        { "Underwater Choir", "Tracker Sampler: console", { { "source", choir }, { "smoothing", rounded }, { "bits", 12 }, { "lowRate", 9000 }, { "loop", backAndForth }, { "echo", 0.6f }, { "echoTime", 240 }, { "echoBack", 0.65f }, { "attack", 200 }, { "release", 900 }, { "vibrato", 0.15f } } },
        { "Console Orchestra Hit", "Tracker Sampler: console", { { "source", hit }, { "loop", once }, { "smoothing", rounded }, { "bits", 12 }, { "lowRate", 14000 }, { "wholly", 1 }, { "echo", 0.5f }, { "echoTime", 160 } } },

        // Clean
        { "Clean Strings", "Tracker Sampler: clean", { { "source", strings }, { "loopStart", 0.35f }, { "attack", 60 }, { "release", 400 } } },
        { "Clean Piano", "Tracker Sampler: clean", { { "source", piano }, { "loop", once }, { "release", 250 } } },
        { "Clean Guitar", "Tracker Sampler: clean", { { "source", guitar }, { "loopStart", 0.45f }, { "loop", backAndForth }, { "release", 120 } } },
        { "Backwards Piano", "Tracker Sampler: clean", { { "source", piano }, { "loop", once }, { "backwards", 1 }, { "end", 0.5f }, { "echo", 0.4f }, { "echoTime", 200 } } },
        { "Backwards Chord", "Tracker Sampler: clean", { { "source", stab }, { "loop", once }, { "backwards", 1 }, { "release", 300 }, { "echo", 0.3f } } },

        // Drums
        { "Bass Drum On Every Key", "Tracker Sampler: drums", { { "source", kick }, { "loop", once }, { "wholly", 1 }, { "smoothing", steps }, { "bits", 8 }, { "lowRate", 16700 } } },
        { "Snare On Every Key", "Tracker Sampler: drums", { { "source", snare }, { "loop", once }, { "wholly", 1 }, { "smoothing", steps }, { "bits", 8 }, { "lowRate", 16700 } } },
        { "Break In 16 Slices", "Tracker Sampler: drums", { { "source", breakBeat }, { "loop", once }, { "slices", 2 }, { "smoothing", steps }, { "bits", 8 }, { "lowRate", 16700 }, { "volume", 2 } } },
        { "Break In 8 Slices", "Tracker Sampler: drums", { { "source", breakBeat }, { "loop", once }, { "slices", 1 }, { "smoothing", rounded }, { "bits", 12 }, { "lowRate", 22000 }, { "echo", 0.25f }, { "volume", 2 } } },
        { "Break Goes Round", "Tracker Sampler: drums", { { "source", breakBeat }, { "loopStart", 0 }, { "loopEnd", 1 }, { "neat", 0 }, { "smoothing", steps }, { "bits", 8 }, { "lowRate", 16700 }, { "release", 30 } } },
    };
    return sounds;
}

} // namespace ek
