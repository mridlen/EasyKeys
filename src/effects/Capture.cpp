#include "CaptureChecks.h" // before the library
#include "Capture.h"
#include "../instruments/Samples.h"

#include <juce_cryptography/juce_cryptography.h>

// Neural Amp Modeler Core by Steven Atkinson (MIT), which runs the networks
#include <NAM/container.h>
#include <NAM/convnet.h>
#include <NAM/get_dsp.h>
#include <NAM/linear.h>
#include <NAM/lstm.h>
#include <NAM/sequential.h>
#include <NAM/wavenet/model.h>

namespace ek
{
namespace
{
/** Makes one sample rate of another as the samples come, with a windowed sinc. */
class Resampler
{
public:
    void prepare (double from, double to, int mostIn)
    {
        step = from / to;
        const auto cut = juce::jmin (1.0, to / from) * 0.94;
        table.resize ((size_t) ((phases + 1) * taps));
        for (int p = 0; p <= phases; ++p)
        {
            auto sum = 0.0;
            for (int t = 0; t < taps; ++t)
            {
                const auto x = (double) (t - taps / 2 + 1) - (double) p / phases;
                const auto w = 0.5 + 0.5 * std::cos (juce::MathConstants<double>::pi * juce::jlimit (-1.0, 1.0, x / (taps / 2)));
                const auto s = std::abs (x) < 1.0e-9 ? cut : std::sin (juce::MathConstants<double>::pi * cut * x) / (juce::MathConstants<double>::pi * x);
                sum += at (p, t) = (float) (w * s);
            }
            for (int t = 0; t < taps; ++t) at (p, t) /= (float) sum;
        }
        kept.assign ((size_t) (mostIn + 4 * taps), 0.0f);
        count = taps; // of silence before the first
        place = 0.0;
    }

    void push (const float* x, int n) noexcept
    {
        jassert (count + n <= (int) kept.size());
        std::copy (x, x + n, kept.begin() + count);
        count += n;
    }

    /** As many as there are, up to `most`. */
    int pull (float* out, int most) noexcept
    {
        int made = 0;
        while (made < most && (int) place + taps <= count)
        {
            const auto i = (int) place;
            const auto p = (place - i) * phases;
            const auto row = (int) p;
            const auto f = (float) (p - row);
            auto a = 0.0f, b = 0.0f;
            for (int t = 0; t < taps; ++t) { a += kept[(size_t) (i + t)] * at (row, t); b += kept[(size_t) (i + t)] * at (row + 1, t); }
            out[made++] = a + f * (b - a);
            place += step;
        }
        const auto gone = juce::jmin ((int) place, count);
        std::copy (kept.begin() + gone, kept.begin() + count, kept.begin());
        count -= gone;
        place -= gone;
        return made;
    }

private:
    static constexpr int taps = 24, phases = 128;
    float& at (int p, int t) { return table[(size_t) (p * taps + t)]; }
    std::vector<float> table, kept;
    int count = 0;
    double step = 1.0, place = 0.0;
};

/** The kinds of network. Each says so by itself when the program starts, but in a library that is only part of it if
    something asks for it by name, as this does. */
void knowAllKinds()
{
    static const bool done = []
    {
        auto& all = nam::ConfigParserRegistry::instance();
        const std::pair<const char*, nam::ConfigParserFunction> kinds[] {
            { "WaveNet", nam::wavenet::create_config }, { "LSTM", nam::lstm::create_config }, { "ConvNet", nam::convnet::create_config },
            { "Linear", nam::linear::create_config }, { "Sequential", nam::sequential::create_config }, { "SlimmableContainer", nam::container::create_config } };
        for (const auto& [name, make] : kinds) if (! all.has (name)) all.registerParser (name, make);
        return true;
    }();
    juce::ignoreUnused (done);
}
} // namespace

/** Whether every size in the description of a network is one that there may be. */
static bool isSensible (const nlohmann::json& j, int depth = 0)
{
    if (depth > 32) return false;
    if (j.is_array()) return std::all_of (j.begin(), j.end(), [depth] (const auto& x) { return isSensible (x, depth + 1); });
    if (! j.is_object()) return true;
    static const juce::StringArray sizes { "input_size", "condition_size", "in_channels", "out_channels", "channels", "bottleneck", "head_size", "hidden_size", "num_layers", "kernel_size",
                                           "kernel_sizes", "dilations", "receptive_field", "groups", "groups_input", "groups_input_mixin", "allowed_channels", "sample_rate" };
    const std::function<bool (const nlohmann::json&, bool)> fine = [&fine] (const nlohmann::json& v, bool isSize)
    {
        if (v.is_array()) return std::all_of (v.begin(), v.end(), [&] (const auto& x) { return fine (x, isSize); });
        if (! v.is_number()) return true;
        const auto x = v.template get<double>();
        return std::isfinite (x) && std::abs (x) <= 1048576.0 && (! isSize || x >= 1.0);
    };
    for (const auto& [key, value] : j.items())
        if (key != "weights" && key != "metadata")
            if (! fine (value, sizes.contains (juce::String (key))) || ! isSensible (value, depth + 1)) return false;
    return true;
}

struct Capture::Engine
{
    std::unique_ptr<nam::DSP> model;
    float gain = 1.0f;
    double rate = 48000.0;
    bool same = true;
    int most = 0;
    Resampler in, out;
    std::vector<float> there, back;

    void prepare (double sampleRate, int maxBlock)
    {
        same = std::abs (sampleRate - rate) < 0.5;
        const auto biggest = same ? maxBlock : (int) std::ceil (maxBlock * rate / sampleRate) + 4;
        most = maxBlock;
        there.assign ((size_t) biggest, 0.0f);
        back.assign ((size_t) biggest, 0.0f);
        model->ResetAndPrewarm (rate, biggest);
        if (same) return;
        in.prepare (sampleRate, rate, maxBlock);
        out.prepare (rate, sampleRate, biggest + 8);
        const std::array<float, 4> silence {}; // so that there is always enough to give back
        out.push (silence.data(), 4);
    }

    void run (float* x, float* y, int n) { NAM_SAMPLE* a[] { x }; NAM_SAMPLE* b[] { y }; model->process (a, b, n); }
};

Capture::Capture (std::unique_ptr<Engine> e) : engine (std::move (e)) {}
Capture::~Capture() = default;

juce::File Capture::folder() { return SampleStore::ownFolder().getSiblingFile ("My amplifiers"); }

juce::String Capture::nameOf (const juce::String& file) { return file.upToLastOccurrenceOf ("-", false, false); }

std::unique_ptr<Capture::Engine> Capture::read (const juce::File& f, bool& hasCabinet, juce::String& problem)
{
    const auto name = f.getFileName().quoted();
    problem = {};
    if (! f.existsAsFile()) { problem = name + " isn't there"; return {}; }
    if (f.getSize() > 64 * 1024 * 1024) { problem = name + " is too big"; return {}; }
    try
    {
        knowAllKinds();
        const auto text = f.loadFileAsString().toStdString();
        const auto json = nlohmann::json::parse (text);
        if (! isSensible (json)) { problem = name + " isn't a capture that EasyKeys can play"; return {}; }
        auto e = std::make_unique<Engine>();
        e->model = nam::get_dsp (json, nam::DspLoadOptions { false });
        if (e->model == nullptr) { problem = name + " isn't a capture that EasyKeys can play"; return {}; }
        if (e->model->NumInputChannels() != 1 || e->model->NumOutputChannels() != 1) { problem = name + " has more than one input or output"; return {}; }
        if (const auto sr = e->model->GetExpectedSampleRate(); sr > 0.0) e->rate = sr;
        if (! std::isfinite (e->rate) || e->rate < 8000.0 || e->rate > 384000.0) { problem = name + " has an unusual sample rate"; return {}; }
        // They come at all loudnesses, and most say how loud
        if (e->model->HasLoudness()) e->gain = juce::Decibels::decibelsToGain ((float) juce::jlimit (-40.0, 40.0, -18.0 - e->model->GetLoudness()));
        if (const auto meta = json.find ("metadata"); meta != json.end() && meta->is_object())
            if (const auto kind = meta->find ("gear_type"); kind != meta->end() && kind->is_string())
                hasCabinet = juce::String (kind->get<std::string>()).containsIgnoreCase ("cab");
        return e;
    }
    catch (const std::exception&) {} // what it says is for programmers
    problem = name + " isn't a capture that EasyKeys can play (a .nam file)";
    return {};
}

std::shared_ptr<Capture> Capture::open (const juce::String& file, double sampleRate, int maxBlock, juce::String& problem)
{
    if (juce::File::createLegalFileName (file) != file) { problem = "That isn't one of your captures"; return {}; } // a song from elsewhere can't point just anywhere
    auto cab = false;
    auto e = read (folder().getChildFile (file), cab, problem);
    if (e == nullptr) return {};
    try { e->prepare (sampleRate, maxBlock); }
    catch (const std::exception&) { problem = nameOf (file).quoted() + " can't be played"; return {}; }
    std::shared_ptr<Capture> c (new Capture (std::move (e)));
    c->hasCabinet = cab;
    c->openedAt = sampleRate;
    return c;
}

juce::Result Capture::import (const juce::File& f, juce::String& name)
{
    auto cab = false;
    juce::String problem;
    const auto e = read (f, cab, problem);
    if (e == nullptr) return juce::Result::fail (problem);
    try // once through, as some of what may be wrong shows only then
    {
        e->prepare (e->rate, 512);
        std::vector<float> x (512, 0.01f), y (512);
        for (int n : { 512, 1, 300 }) e->run (x.data(), y.data(), n);
        for (auto v : y) if (! std::isfinite (v)) return juce::Result::fail (f.getFileName().quoted() + " makes no sound that can be played");
    }
    catch (const std::exception&) { return juce::Result::fail (f.getFileName().quoted() + " isn't a capture that EasyKeys can play"); }
    const auto stem = juce::File::createLegalFileName (f.getFileNameWithoutExtension()).trim().substring (0, 80);
    name = (stem.isEmpty() ? "Capture" : stem) + "-" + juce::SHA256 (f).toHexString().substring (0, 12) + ".nam";
    const auto to = folder().getChildFile (name);
    if (to.existsAsFile()) return juce::Result::ok();
    if (! folder().createDirectory()) return juce::Result::fail ("Can't write to " + folder().getFullPathName());
    juce::TemporaryFile temp (to);
    return f.copyFileTo (temp.getFile()) && temp.overwriteTargetFileWithTemporary() ? juce::Result::ok() : juce::Result::fail ("Can't write to " + folder().getFullPathName());
}

void Capture::process (float* x, int n) noexcept
{
    try { play (x, n); }
    catch (const std::exception&) { juce::FloatVectorOperations::clear (x, n); } // it was tried when it was opened, so this never comes
}

void Capture::play (float* x, int n)
{
    auto& e = *engine;
    for (int done = 0; done < n;)
    {
        const auto now = juce::jmin (n - done, e.most);
        auto* p = x + done;
        if (e.same)
        {
            e.run (p, e.there.data(), now);
            for (int i = 0; i < now; ++i) p[i] = e.gain * e.there[(size_t) i];
        }
        else
        {
            e.in.push (p, now);
            const auto m = e.in.pull (e.there.data(), (int) e.there.size());
            if (m > 0) e.run (e.there.data(), e.back.data(), m);
            e.out.push (e.back.data(), m);
            const auto got = e.out.pull (p, now);
            for (int i = 0; i < got; ++i) p[i] *= e.gain;
            for (int i = got; i < now; ++i) p[i] = 0.0f;
        }
        done += now;
    }
}

} // namespace ek
