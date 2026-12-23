#include "Convolution.h"
#include "EffectTools.h"
#include "../instruments/Samples.h"
#include "Resources.h"

#include <juce_dsp/juce_dsp.h>

namespace ek
{
using namespace tools;

const juce::StringArray& ConvolutionReverb::spaces()
{
    // Only ever added to at the end: songs keep which one by its place
    static const juce::StringArray all { "Small Room", "Studio", "Chamber", "Concert Hall", "Cathedral", "Plate", "Spring", "Your own file",
                                         "Desert Canyon, short", "Desert Canyon", "Desert Canyon, long",
                                         "Stone Church", "York Minster", "Hamilton Mausoleum" };
    return all;
}

namespace
{
struct Shape
{
    float seconds;      // to fall by 60 dB, in the middle
    float lowRatio, highRatio; // how much longer the lows ring, and how much shorter the highs
    int reflections;    // early ones, before the tail is dense
    float roomMs;       // over which they come
    float preMs;        // before the first
    float onsetMs;      // for the tail to build up
    bool spring;
};

const Shape shapes[] {
    { 0.5f,  1.1f, 0.55f, 14,  25.0f,  1.0f,  3.0f, false }, // small room
    { 0.85f, 1.0f, 0.6f,  18,  40.0f,  3.0f,  6.0f, false }, // studio
    { 1.5f,  1.2f, 0.6f,  16,  45.0f,  6.0f, 15.0f, false }, // chamber
    { 2.4f,  1.3f, 0.5f,  12,  70.0f, 18.0f, 40.0f, false }, // concert hall
    { 5.5f,  1.4f, 0.4f,  10, 120.0f, 35.0f, 90.0f, false }, // cathedral
    { 2.0f,  0.8f, 0.85f,  0,   0.0f,  0.0f,  1.0f, false }, // plate
    { 2.2f,  0.6f, 0.5f,   0,   0.0f,  0.0f,  1.0f, true  }, // spring
};

/** Reads every convolution's impulse responses into shape, one thread for all of them. */
struct SharedQueue { juce::dsp::ConvolutionMessageQueue queue; };

/** A short fade at the end, and a longer one when it is shortened, so it never stops with a click. */
void fadeOut (juce::AudioBuffer<float>& b, double sr, float length)
{
    const auto n = b.getNumSamples();
    const auto fade = juce::jlimit (1, n, (int) (length < 0.999f ? 0.4 * n : 0.02 * sr));
    for (int ch = 0; ch < b.getNumChannels(); ++ch)
        for (int i = 0; i < fade; ++i)
            b.getWritePointer (ch)[n - fade + i] *= 0.5f + 0.5f * std::cos (juce::MathConstants<float>::pi * (float) i / (float) fade);
}
} // namespace

juce::AudioBuffer<float> ConvolutionReverb::makeSpace (int space, double sr, float length)
{
    const auto& s = shapes[juce::jlimit (0, (int) std::size (shapes) - 1, space)];
    length = juce::jlimit (0.1f, 1.0f, length);
    const auto seconds = juce::jmin (8.0, s.seconds * s.lowRatio * 1.15 + s.preMs * 0.001) * length;
    const auto n = juce::jmax (64, (int) (seconds * sr));
    juce::AudioBuffer<float> b (2, n);
    b.clear();

    for (int ch = 0; ch < 2; ++ch)
    {
        juce::Random random (1234 + space * 7 + ch); // the same every time, and different on each side
        auto* x = b.getWritePointer (ch);
        const auto pre = (int) (s.preMs * 0.001 * sr);

        // The tail: noise in three bands, each dying away in its own time
        OnePole lowSplit, highSplit;
        lowSplit.setCutoff (300.0f, sr);
        highSplit.setCutoff (3000.0f, sr);
        const auto fall = [&] (float ratio) { return std::exp (-6.91f / (s.seconds * ratio * (float) sr)); };
        const auto lowFall = fall (s.lowRatio), midFall = fall (1.0f), highFall = fall (s.highRatio);
        float gl = 1.0f, gm = 1.0f, gh = 1.0f;
        const auto onset = (float) (s.onsetMs * 0.001 * sr);
        for (int i = pre; i < n; ++i)
        {
            const auto w = random.nextFloat() * 2.0f - 1.0f;
            const auto low = lowSplit.low (w);
            const auto rest = w - low;
            const auto mid = highSplit.low (rest), high = rest - mid;
            const auto t = (float) (i - pre);
            x[i] = 0.25f * (low * gl + mid * gm + high * gh) * (1.0f - std::exp (-t / onset));
            gl *= lowFall; gm *= midFall; gh *= highFall;
        }

        // Early reflections: the walls, louder and sparser than what follows
        for (int r = 0; r < s.reflections; ++r)
        {
            const auto at = pre + (int) (random.nextFloat() * s.roomMs * 0.001f * (float) sr);
            const auto gain = (0.9f - 0.6f * (float) r / (float) s.reflections) * (random.nextBool() ? 1.0f : -1.0f);
            if (at + 1 < n) { x[at] += gain; x[at + 1] += 0.5f * gain; }
        }

        if (s.spring)
        {
            // Clicks that run up and down the spring, each smeared into a chirp by the allpasses, then a band
            // that a spring passes
            const auto trip = (int) ((0.031 + 0.002 * ch) * sr);
            const auto g = std::pow (10.0f, -3.0f * (float) trip / (s.seconds * (float) sr));
            auto a = 1.0f;
            for (int at = 0; at < n; at += trip, a *= g) x[at] += 0.8f * a * (at == 0 ? 1.0f : -1.0f);
            std::array<float, 24> z {};
            for (int i = 0; i < n; ++i)
            {
                auto v = x[i];
                for (auto& s1 : z) { const auto y = -0.65f * v + s1; s1 = v + 0.65f * y; v = y; }
                x[i] = v;
            }
            OnePole hp, lp1, lp2;
            hp.setCutoff (180.0f, sr); lp1.setCutoff (4200.0f, sr); lp2.setCutoff (4200.0f, sr);
            for (int i = 0; i < n; ++i) x[i] = lp2.low (lp1.low (hp.high (x[i])));
        }
    }
    fadeOut (b, sr, length);
    return b;
}

juce::AudioBuffer<float> ConvolutionReverb::recordedSpace (int space, double& sr, float length)
{
    // Canyon Soundings by Nathan Snider, CC0, and OpenAIR, CC BY 4.0: see resources/impulses
    struct Recording { const char* data; int size; };
    const Recording recordings[] { { Resources::CanyonShort_flac, Resources::CanyonShort_flacSize },
                                   { Resources::Canyon_flac, Resources::Canyon_flacSize },
                                   { Resources::CanyonLong_flac, Resources::CanyonLong_flacSize },
                                   { Resources::StoneChurch_flac, Resources::StoneChurch_flacSize },
                                   { Resources::Minster_flac, Resources::Minster_flacSize },
                                   { Resources::Mausoleum_flac, Resources::Mausoleum_flacSize } };
    juce::AudioBuffer<float> b;
    if (! isRecorded (space)) return b;
    const auto& r = recordings[(size_t) juce::jlimit (0, (int) std::size (recordings) - 1, space - ownSpace() - 1)];
    juce::FlacAudioFormat flac;
    const std::unique_ptr<juce::AudioFormatReader> reader (flac.createReaderFor (new juce::MemoryInputStream (r.data, (size_t) r.size, false), true));
    if (reader == nullptr || reader->sampleRate <= 0 || reader->lengthInSamples < 8) return b;
    sr = reader->sampleRate;
    length = juce::jlimit (0.1f, 1.0f, length);
    const auto kept = juce::jmax (8, (int) ((double) reader->lengthInSamples * length));
    b.setSize (2, kept);
    reader->read (&b, 0, kept, 0, true, true);
    if (reader->numChannels == 1) b.copyFrom (1, 0, b, 0, 0, kept);
    fadeOut (b, sr, length);
    return b;
}

namespace
{
class Space final : public ConvolutionReverb, private juce::Timer
{
public:
    Space() : ConvolutionReverb ({ "convolution", "Convolution Reverb", "Rooms, halls and spaces of your own", 0xffc3a7f2, false, "Convolution" }),
              convolution (juce::dsp::Convolution::NonUniform { 512 }, queue->queue)
    {
        space = &add (Param::choice ("space", "Space", spaces(), 3));
        length = &add (Param::percent ("length", "Length", 1.0f));
        predelay = &add (Param::linear ("predelay", "Pre-delay", 0.0f, 200.0f, 0.0f, "ms"));
        lowcut = &add (Param::logarithmic ("lowcut", "High-pass", 20.0f, 600.0f, 20.0f, "Hz"));
        highcut = &add (Param::logarithmic ("highcut", "Low-pass", 1000.0f, 20000.0f, 20000.0f, "Hz"));
        width = &add (Param::linear ("width", "Width", 0.0f, 150.0f, 100.0f, "%"));
        mix = &add (Param::percent ("mix", "Mix", 0.25f));
    }

    ~Space() override { stopTimer(); }

    std::vector<Page> panel() override
    {
        Graph g;
        g.type = Graph::Type::picture;
        g.live = true; // it changes once the space is made, a moment after it is chosen
        g.picture = [this] (juce::Graphics& gr, juce::Rectangle<float> r)
        {
            if (envelope.empty()) return;
            juce::Path p;
            p.startNewSubPath (r.getBottomLeft());
            for (size_t i = 0; i < envelope.size(); ++i)
                p.lineTo (r.getX() + r.getWidth() * (float) i / (float) (envelope.size() - 1), r.getBottom() - r.getHeight() * envelope[i]);
            p.lineTo (r.getBottomRight());
            p.closeSubPath();
            gr.setColour (juce::Colour (info.accent).withAlpha (0.35f));
            gr.fillPath (p);
            gr.setColour (juce::Colour (info.accent));
            gr.strokePath (p, juce::PathStrokeType (1.5f));
        };
        g.watched = { "space", "length" };
        return { { "Space", { { { "The space", 1.0f,
                                  { { { "space", "Space" }, { "length", "Length" }, { "predelay", "Pre-delay" }, { "mix", "Mix" } },
                                    { { "lowcut", "High-pass" }, { "highcut", "Low-pass" }, { "width", "Width" } } },
                                  g } } } } };
    }

    std::vector<FactoryPreset> factoryPresets() const override
    {
        return { { "Small Room", { { "space", 0 }, { "mix", 0.2f } } },
                 { "Live Studio", { { "space", 1 }, { "mix", 0.22f }, { "lowcut", 80.0f } } },
                 { "Warm Chamber", { { "space", 2 }, { "mix", 0.25f }, { "highcut", 7000.0f } } },
                 { "Concert Hall", { { "space", 3 }, { "mix", 0.28f }, { "predelay", 10.0f } } },
                 { "Short Hall", { { "space", 3 }, { "length", 0.5f }, { "mix", 0.25f } } },
                 { "Cathedral", { { "space", 4 }, { "mix", 0.35f }, { "lowcut", 60.0f } } },
                 { "Bright Plate", { { "space", 5 }, { "mix", 0.25f }, { "lowcut", 150.0f } } },
                 { "Spring Tank", { { "space", 6 }, { "mix", 0.3f }, { "width", 60.0f } } },
                 { "Desert Canyon", { { "space", 9 }, { "mix", 0.25f }, { "lowcut", 100.0f } } },
                 { "Canyon Echoes", { { "space", 10 }, { "mix", 0.35f }, { "predelay", 20.0f } } },
                 { "Parish Church", { { "space", 11 }, { "mix", 0.3f } } },
                 { "York Minster", { { "space", 12 }, { "mix", 0.3f }, { "lowcut", 100.0f } } },
                 { "Mausoleum", { { "space", 13 }, { "mix", 0.3f }, { "lowcut", 120.0f } } } };
    }

    juce::String madeBy() const override { return "Its spaces are made by EasyKeys itself; the Desert Canyon is from Canyon Soundings by Nathan Snider (CC0); the church, York Minster and Hamilton Mausoleum "
                                                    "are from www.openairlib.net, Audiolab, University of York, Damian T. Murphy (CC BY 4.0), shortened and made louder"; }

    juce::String status() const override
    {
        if (space->choiceIndex() != ownSpace()) return {};
        if (file.isEmpty()) return "Choose a recording of a space (an impulse response)";
        if (problem.isNotEmpty()) return problem;
        return "Your own: " + SampleStore::nameOfOwn (file);
    }

    Remedy remedy() const override { return space->choiceIndex() == ownSpace() ? Remedy::chooseImpulse : Remedy::none; }

    void setOwn (const juce::String& f) override
    {
        if (f == file) return;
        file = f;
        touched();
        build();
    }
    juce::String own() const override { return file; }
    int heardLength() const noexcept override { return heard.load (std::memory_order_relaxed); }

    double getTailLengthSeconds() const override { return 8.0; }

    void prepareToPlay (double sr, int maxBlock) override
    {
        if (sr != rate) made = {}; // made again for this rate; otherwise it keeps what it has
        rate = sr;
        convolution.prepare ({ sr, (juce::uint32) juce::jmax (1, maxBlock), 2 });
        wet.setSize (2, juce::jmax (1, maxBlock));
        for (auto& l : lines) l.prepare ((int) (sr * 0.21));
        mixSmooth.prepare (sr, mix->natural());
        widthSmooth.prepare (sr, width->natural() * 0.01f);
        delaySmooth.prepare (sr, predelay->natural() * 0.001f * (float) sr, 0.1);
        if (juce::MessageManager::existsAndIsCurrentThread()) build();
        if (! isTimerRunning()) startTimerHz (10);
    }

    void reset() override
    {
        convolution.reset();
        for (auto& l : lines) l.clear();
        for (auto* f : { &hp[0], &hp[1], &lp[0][0], &lp[0][1], &lp[1][0], &lp[1][1] }) f->z = 0.0f;
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        const auto n = buffer.getNumSamples();
        if (buffer.getNumChannels() < 2 || n > wet.getNumSamples()) return;
        const auto size = convolution.getCurrentIRSize();
        heard.store (size, std::memory_order_relaxed);

        // Delayed on its way in
        mixSmooth.setTargetValue (playable.load (std::memory_order_acquire) && size > 1 ? mix->natural() : 0.0f);
        widthSmooth.setTargetValue (width->natural() * 0.01f);
        delaySmooth.setTargetValue (predelay->natural() * 0.001f * (float) rate);
        for (int i = 0; i < n; ++i)
        {
            const auto d = delaySmooth.getNextValue();
            for (int ch = 0; ch < 2; ++ch)
            {
                lines[ch].write (buffer.getSample (ch, i));
                wet.setSample (ch, i, d < 1.0f ? buffer.getSample (ch, i) : lines[ch].at (d));
            }
        }

        juce::dsp::AudioBlock<float> block (wet.getArrayOfWritePointers(), 2, (size_t) n);
        convolution.process (juce::dsp::ProcessContextReplacing<float> (block));

        const auto cut = lowcut->natural(), top = highcut->natural();
        for (int ch = 0; ch < 2; ++ch) { hp[ch].setCutoff (cut, rate); lp[0][ch].setCutoff (top, rate); lp[1][ch].setCutoff (top, rate); }
        auto *l = buffer.getWritePointer (0), *r = buffer.getWritePointer (1);
        auto *wl = wet.getWritePointer (0), *wr = wet.getWritePointer (1);
        for (int i = 0; i < n; ++i)
        {
            float x[2] { wl[i], wr[i] };
            for (int ch = 0; ch < 2; ++ch)
            {
                if (cut > 20.5f) x[ch] = hp[ch].high (x[ch]);
                if (top < 19900.0f) x[ch] = lp[1][ch].low (lp[0][ch].low (x[ch]));
            }
            const auto w = widthSmooth.getNextValue();
            const auto mid = 0.5f * (x[0] + x[1]), side = 0.5f * (x[0] - x[1]) * w;
            const MixGains g (mixSmooth.getNextValue());
            l[i] = l[i] * g.dry + (mid + side) * g.wet * loudness;
            r[i] = r[i] * g.dry + (mid - side) * g.wet * loudness;
        }
    }

protected:
    void saveExtra (juce::XmlElement& xml) const override
    {
        if (file.isNotEmpty()) xml.createNewChildElement ("Impulse")->setAttribute ("file", file);
    }

    void loadExtra (const juce::XmlElement& xml) override
    {
        const auto* e = xml.getChildByName ("Impulse");
        setOwn (e != nullptr ? e->getStringAttribute ("file") : juce::String());
    }

private:
    /** What is heard, made again when what it is made from changes. Message thread. */
    struct Made
    {
        int space = -1; float length = 0.0f; juce::String file;
        bool operator== (const Made& o) const { return space == o.space && length == o.length && file == o.file; }
    };

    void timerCallback() override { build(); }

    void build()
    {
        if (rate <= 0.0) return;
        const auto s = space->choiceIndex();
        const Made want { s, std::round (length->natural() * 100.0f) / 100.0f, s == ownSpace() ? file : juce::String() };
        if (want == made) return;
        made = want;
        problem = {};

        juce::AudioBuffer<float> b;
        double from = rate;
        if (isRecorded (s)) b = recordedSpace (s, from, want.length);
        else if (s != ownSpace()) b = makeSpace (s, rate, want.length);
        else if (file.isNotEmpty() && ! read (b, from)) problem = "\"" + SampleStore::nameOfOwn (file) + "\" is missing from your recordings";
        if (b.getNumSamples() == 0)
        {
            playable.store (false, std::memory_order_release);
            envelope.clear();
            return;
        }
        drawn (b);
        convolution.loadImpulseResponse (std::move (b), from, juce::dsp::Convolution::Stereo::yes, juce::dsp::Convolution::Trim::no,
                                         juce::dsp::Convolution::Normalise::yes);
        playable.store (true, std::memory_order_release);
    }

    /** The player's own, up to 20 seconds of it, shortened as the Length says. */
    bool read (juce::AudioBuffer<float>& b, double& sr) const
    {
        if (juce::File::createLegalFileName (file) != file) return false; // a song from elsewhere can't point just anywhere
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (SampleStore::ownFolder().getChildFile (file)));
        if (reader == nullptr || reader->sampleRate <= 0 || reader->lengthInSamples < 8) return false;
        sr = reader->sampleRate;
        const auto n = (int) std::min (reader->lengthInSamples, (juce::int64) (20.0 * sr));
        const auto kept = juce::jmax (8, (int) (n * made.length));
        b.setSize (2, kept);
        reader->read (&b, 0, kept, 0, true, true);
        if (reader->numChannels == 1) b.copyFrom (1, 0, b, 0, 0, kept);
        fadeOut (b, sr, made.length);
        return true;
    }

    void drawn (const juce::AudioBuffer<float>& b)
    {
        constexpr int points = 96;
        envelope.assign (points, 0.0f);
        const auto per = juce::jmax (1, b.getNumSamples() / points);
        float top = 1.0e-9f;
        for (int i = 0; i < points; ++i)
            for (int ch = 0; ch < 2; ++ch)
                envelope[(size_t) i] = juce::jmax (envelope[(size_t) i], b.getMagnitude (ch, juce::jmin (i * per, b.getNumSamples() - 1), juce::jmin (per, b.getNumSamples() - i * per)));
        for (auto v : envelope) top = juce::jmax (top, v);
        for (auto& v : envelope) v = juce::jlimit (0.0f, 1.0f, 1.0f + juce::Decibels::gainToDecibels (v / top, -60.0f) / 60.0f);
    }

    static constexpr float loudness = 4.0f; // makes up for how quietly JUCE normalises a space

    juce::SharedResourcePointer<SharedQueue> queue;
    juce::dsp::Convolution convolution;
    Param *space, *length, *predelay, *lowcut, *highcut, *width, *mix;
    double rate = 0.0;
    juce::String file, problem;
    Made made;
    std::atomic<bool> playable { false };
    std::atomic<int> heard { 0 };
    std::vector<float> envelope;
    juce::AudioBuffer<float> wet;
    Line lines[2];
    OnePole hp[2], lp[2][2];
    Smooth mixSmooth, widthSmooth, delaySmooth;
};
} // namespace

std::unique_ptr<Module> createConvolution() { return std::make_unique<Space>(); }

} // namespace ek
