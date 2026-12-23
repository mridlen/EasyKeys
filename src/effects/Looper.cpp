#include "Effects.h"
#include "EffectTools.h"

namespace ek
{
namespace
{
using namespace tools;

/** Records what comes in, goes round with it, and adds more on top. One press moves it on: record, play, add,
    play... so that one footswitch does it all. Another stops it, and clears it when it has stopped. */
class Looper final : public Module
{
public:
    enum State { empty, waiting, recording, closing, playing, adding, stopped };

    Looper() : Module ({ "looper", "Looper", "Records what you play and goes round with it", 0xffff7f8f })
    {
        press = &add (Param::toggle ("press", "Record, play, add", false));
        stop = &add (Param::toggle ("stop", "Stop, then clear", false));
        length = &add (Param::choice ("length", "Loop length", { "As recorded", "Whole beats", "Whole bars of 4" }, 0));
        start = &add (Param::choice ("start", "Recording starts", { "At once", "When I play" }, 0));
        after = &add (Param::choice ("after", "Then it", { "Plays", "Goes on adding" }, 0));
        turned = &add (Param::toggle ("turned", "Backwards", false));
        fade = &add (Param::percent ("fade", "Older layers fade", 0.0f));
        tone = &add (Param::logarithmic ("tone", "Loop tone", 300.0f, 20000.0f, 20000.0f, "Hz"));
        level = &add (Param::percent ("level", "Loop level", 0.8f));
    }

    bool isBusy() const noexcept override { const auto s = state.load (std::memory_order_relaxed); return s != empty && s != stopped; }

    std::vector<Page> panel() override
    {
        Graph g;
        g.type = Graph::Type::picture;
        g.live = true;
        g.picture = [this] (juce::Graphics& to, juce::Rectangle<float> r)
        {
            r = r.reduced (10.0f, 6.0f);
            const auto s = state.load();
            const auto colour = s == recording || s == closing || s == adding ? juce::Colour (0xffff5a5a) : s == playing ? juce::Colour (0xff7fe08a) : juce::Colours::white.withAlpha (0.5f);
            auto ring = r.removeFromLeft (r.getHeight()).reduced (5.0f);
            to.setColour (juce::Colours::white.withAlpha (0.12f));
            to.drawEllipse (ring, 5.0f);
            juce::Path p;
            p.addCentredArc (ring.getCentreX(), ring.getCentreY(), ring.getWidth() * 0.5f, ring.getHeight() * 0.5f, 0.0f, 0.0f, twoPi * juce::jlimit (0.0f, 1.0f, shownAt.load()), true);
            to.setColour (colour);
            to.strokePath (p, juce::PathStrokeType (5.0f));
            static const char* const says[] { "Empty. Press to record", "Play, and it records", "Recording. Press to close the loop", "Recording to the end of the beat or bar", "Playing. Press to add", "Adding. Press to only play", "Stopped. Press to play, Stop again to clear" };
            to.setFont (juce::FontOptions (15.0f));
            to.setColour (juce::Colours::white.withAlpha (0.85f));
            auto text = r.reduced (12.0f, 0.0f);
            const auto seconds = shownSeconds.load();
            to.drawFittedText (juce::String (says[(size_t) s]) + (seconds > 0.0f ? "\n" + juce::String (seconds, 1) + " s" : juce::String()), text.toNearestInt(), juce::Justification::centredLeft, 3);
        };
        return { { "Looper", { { { "Teach both switches to pedals with MIDI learn. A loop lasts up to a minute, and isn't saved", 1.0f,
            { { { "press", "Record, play, add" }, { "stop", "Stop, clear" }, { "turned", "Backwards" } },
              { { "length", "Length" }, { "start", "Starts" }, { "after", "Then it" }, { "fade", "Older fade" }, { "tone", "Tone" }, { "level", "Level" } } }, g } } } } };
    }

    std::vector<FactoryPreset> factoryPresets() const override
    {
        return { { "Plain Loop", {} },
                 { "In Time, By Bars", { { "length", 2 } } },
                 { "Hands Free", { { "start", 1 }, { "after", 1 }, { "length", 1 } } },
                 { "Fading Layers", { { "after", 1 }, { "fade", 0.35f }, { "tone", 6000 } } },
                 { "Tape Behind You", { { "after", 1 }, { "fade", 0.2f }, { "tone", 2500 }, { "level", 0.6f } } },
                 { "Backwards", { { "turned", 1 } } } };
    }

    void prepareToPlay (double sr, int) override
    {
        // Zeroed by the system as it is first touched, so that only what is recorded takes memory
        most = (int) (sr * 60.0);
        seam = juce::jmax (32, (int) (sr * 0.006));
        for (auto& s : sides) s.calloc ((size_t) (most + seam));
        lv.prepare (sr, level->get());
        play.prepare (sr, 0.0f, 0.01);
        put.prepare (sr, 0.0f, 0.006);
        forget();
        pressWas = press->isOn(); stopWas = stop->isOn();
    }

    void reset() override
    {
        // Switched off and on again it keeps the loop, but waits
        if (state == playing || state == adding) { state = stopped; at = 0; }
        else if (state != stopped) forget();
        play.setCurrentAndTargetValue (0.0f); put.setCurrentAndTargetValue (0.0f);
        for (auto& f : low) f.clear();
        pressWas = press->isOn(); stopWas = stop->isOn();
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        const auto n = buffer.getNumSamples();
        if (settled.exchange (false)) { pressWas = press->isOn(); stopWas = stop->isOn(); } // a preset is no press
        if (stop->isOn() != stopWas) { stopWas = ! stopWas; halt(); }
        if (press->isOn() != pressWas) { pressWas = ! pressWas; go(); }
        lv.setTargetValue (level->get());
        if (toneWas != tone->natural()) { toneWas = tone->natural(); for (auto& f : low) f.set (Biquad::lowPass, toneWas, 0.707f, 0.0f, getSampleRate()); }
        const auto isOpen = toneWas > 19500.0f;
        const auto keep = 1.0f - 0.9f * fade->get();
        const auto back = turned->isOn();
        float* out[] { buffer.getWritePointer (0), buffer.getWritePointer (1) };

        for (int i = 0; i < n; ++i)
        {
            const float in[2] { out[0][i], out[1][i] };
            if (state == waiting && std::abs (in[0]) + std::abs (in[1]) > 0.004f) { state = recording; at = 0; }
            if (state == recording || state == closing)
            {
                const auto g = at < seam ? (float) at / (float) seam : 1.0f;
                for (size_t ch = 0; ch < 2; ++ch) sides[ch][at] = g * in[ch];
                ++at;
                if (state == closing ? at >= size : at >= most) { if (state != closing) size = most; close (0); }
                continue;
            }
            const auto sounding = play.getNextValue(), writing = put.getNextValue(), loud = lv.getNextValue();
            if (size <= 0 || (state != playing && state != adding && sounding <= 0.0f)) continue;
            const auto place = back ? size - 1 - at : at;
            for (size_t ch = 0; ch < 2; ++ch)
            {
                auto& kept = sides[ch][place];
                // The end of the first round fades into its beginning, so that there is no seam
                if (tail < seam) kept += in[ch] * (1.0f - (float) tail / (float) seam);
                auto wet = kept;
                if (writing > 0.0f) kept = juce::jlimit (-4.0f, 4.0f, kept * (1.0f - writing * (1.0f - keep)) + writing * in[ch]);
                if (! isOpen) wet = low[ch].tick (0, wet);
                out[ch][i] = in[ch] + sounding * loud * wet;
            }
            if (tail < seam) ++tail;
            if (++at >= size) at = 0;
        }
        shownAt = size > 0 ? (float) at / (float) size : state == recording ? (float) std::fmod ((double) at / getSampleRate() / 4.0, 1.0) : 0.0f;
        shownSeconds = (float) ((size > 0 ? size : state == recording ? at : 0) / getSampleRate());
    }

protected:
    void replaced() override { settled = true; }

private:
    void forget()
    {
        state = empty;
        at = size = 0;
        tail = seam;
        shownAt = shownSeconds = 0.0f;
    }
    /** The loop is whole: `extra` samples were recorded past its end. */
    void close (int extra)
    {
        for (int i = 0; i < juce::jmin (extra, seam); ++i)
            for (auto& s : sides) s[i] += s[size + i] * (1.0f - (float) i / (float) seam);
        tail = juce::jmin (seam, extra); // the rest of the fade is still being played
        at = extra % juce::jmax (1, size);
        const auto adds = after->choiceIndex() == 1;
        state = adds ? adding : playing;
        play.setCurrentAndTargetValue (1.0f);
        put.setTargetValue (adds ? 1.0f : 0.0f);
    }
    void go()
    {
        switch (state.load())
        {
            case empty:     state = start->choiceIndex() == 1 ? waiting : recording; at = 0; break;
            case waiting:   state = empty; break;
            case recording:
            {
                if (at < 2 * seam) { forget(); break; } // too short to be meant
                const auto unit = length->choiceIndex() == 0 ? 0.0 : (length->choiceIndex() == 1 ? 1.0 : 4.0) * 60.0 / juce::jmax (1.0, clock.tempo.load (std::memory_order_relaxed)) * getSampleRate();
                size = at;
                if (unit > 0.0)
                {
                    // To the nearest: a little late, it is cut; a little early, it goes on to the end of it
                    size = (int) std::round (juce::jmax (1.0, std::round (at / unit)) * unit);
                    while (size > most && size > (int) unit) size -= (int) unit;
                    size = juce::jmin (size, most);
                }
                if (at < size) state = closing; else close (at - size);
                break;
            }
            case closing:   break;
            case playing:   state = adding; put.setTargetValue (1.0f); break;
            case adding:    state = playing; put.setTargetValue (0.0f); break;
            case stopped:   state = playing; at = 0; play.setTargetValue (1.0f); break;
            default: break;
        }
    }
    void halt()
    {
        if (state == playing || state == adding) { state = stopped; play.setTargetValue (0.0f); put.setTargetValue (0.0f); }
        else forget();
    }

    Param *press, *stop, *length, *start, *after, *turned, *fade, *tone, *level;
    juce::HeapBlock<float> sides[2];
    int most = 0, seam = 288, size = 0, at = 0, tail = 288;
    bool pressWas = false, stopWas = false;
    float toneWas = -1.0f;
    Biquad low[2];
    Smooth lv, play, put;
    std::atomic<State> state { empty };
    std::atomic<bool> settled { false };
    std::atomic<float> shownAt { 0.0f }, shownSeconds { 0.0f };
};
} // namespace

std::unique_ptr<Module> createLooper() { return std::make_unique<Looper>(); }

} // namespace ek
