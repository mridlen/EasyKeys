#include "PinSynthModule.h"
#include <numeric>

namespace ek
{

static const char* const rowIds[] { "osc1Sine", "osc1Ramp", "osc2Square", "osc2Triangle", "osc3Square", "osc3Triangle", "noise", "ring", "filter",
                                    "trapezoid", "envelope", "spring", "stickX", "stickY", "keys", "touch", "wheel" };
static const char* const columnIds[] { "Out1", "Out2", "Pitch1", "Pitch2", "Pitch3", "RingA", "RingB", "Filter", "Cutoff", "Envelope", "Spring", "Level", "Trigger" };
static_assert (std::size (rowIds) == PinSynthModule::numRows && std::size (columnIds) == PinSynthModule::numColumns);

const juce::StringArray& PinSynthModule::rowNames()
{
    static const juce::StringArray names { "Osc 1 sine", "Osc 1 ramp", "Osc 2 square", "Osc 2 tri", "Osc 3 square", "Osc 3 tri", "Noise", "Ring",
                                           "Filter", "Trapezoid", "Envelope", "Spring", "Stick X", "Stick Y", "Keys", "Touch", "Wheel" };
    return names;
}

const juce::StringArray& PinSynthModule::columnNames()
{
    static const juce::StringArray names { "Out 1", "Out 2", "Osc 1", "Osc 2", "Osc 3", "Ring A", "Ring B", "Filter", "Cutoff", "Env", "Spring", "Level", "Trig" };
    return names;
}

juce::String PinSynthModule::pinId (int row, int column) { return juce::String (rowIds[row]) + "To" + columnIds[column]; }

PinSynthModule::PinSynthModule() : Module ({ "pin", "Pin Synth", "A pin board joins anything to anything, for drones, effects and strange voices", 0xff6fb0d8, true })
{
    // Wired from the start as a plain synth: two oscillators into the filter, through the envelope to both outputs
    std::array<std::array<float, numColumns>, numRows> wired {};
    wired[osc1Ramp][filterIn] = 0.8f;
    wired[osc2Square][filterIn] = 0.4f;
    wired[filter][envelopeIn] = 1.0f;
    wired[envelope][out1] = wired[envelope][out2] = 1.0f;
    wired[trapezoid][cutoffIn] = 0.5f;
    for (int r = 0; r < numRows; ++r)
        for (int c = 0; c < numColumns; ++c)
            pin[(size_t) r][(size_t) c] = &add (Param::percent (pinId (r, c), rowNames()[r] + " to " + columnNames()[c], wired[(size_t) r][(size_t) c]));

    for (int i = 0; i < 3; ++i)
    {
        auto& o = osc[(size_t) i];
        const auto id = "osc" + juce::String (i + 1), name = "Osc " + juce::String (i + 1);
        o.semi = &add (Param::linear (id + "Semi", name + " semitones", -36.0f, 36.0f, i == 2 ? -12.0f : 0.0f, "st"));
        o.fine = &add (Param::linear (id + "Fine", name + " fine tune", -50.0f, 50.0f, i == 1 ? 6.0f : 0.0f, "ct"));
        o.shape = &add (Param::percent (id + "Shape", name + (i == 0 ? " shape" : " width"), 0.5f));
        o.keys = &add (Param::toggle (id + "Keys", name + " follows the keys", true));
    }
    slow = &add (Param::toggle ("osc3Slow", "Osc 3 slow, to sweep the others", false));
    auto colour = Param::linear ("noiseColour", "Noise colour", -100.0f, 100.0f, 0.0f, "%");
    colour.bipolar = true;
    noiseColour = &add (std::move (colour));

    cutoff = &add (Param::logarithmic ("cutoff", "Cutoff", 20.0f, 18000.0f, 1200.0f, "Hz"));
    resonance = &add (Param::percent ("resonance", "Response", 0.2f));
    keyFollow = &add (Param::percent ("keyFollow", "Key follow", 0.5f));

    trapAttack = &add (Param::logarithmic ("trapAttack", "Attack", 1.0f, 5000.0f, 4.0f, "ms"));
    auto on = Param::logarithmic ("trapOn", "On", 1.0f, 5000.0f, 1.0f, "ms");
    on.toText = [f = on.toText] (float n) { return n <= 0.0f ? juce::String ("None") : f (n); };
    trapOn = &add (std::move (on));
    trapDecay = &add (Param::logarithmic ("trapDecay", "Decay", 2.0f, 10000.0f, 400.0f, "ms"));
    auto off = Param::logarithmic ("trapOff", "Off", 5.0f, 10000.0f, 10000.0f, "ms");
    off.toText = [f = off.toText] (float n) { return n >= 1.0f ? juce::String ("Once") : f (n); }; // all the way: no repeats
    trapOff = &add (std::move (off));
    trapHeld = &add (Param::toggle ("trapHeld", "Stays on while the key is down", true));

    auto x = Param::linear ("stickX", "Stick left and right", -1.0f, 1.0f, 0.0f, "", 2);
    x.bipolar = true;
    stickXParam = &add (std::move (x));
    auto y = Param::linear ("stickY", "Stick down and up", -1.0f, 1.0f, 0.0f, "", 2);
    y.bipolar = true;
    stickYParam = &add (std::move (y));
    springTime = &add (Param::percent ("springTime", "Spring length", 0.5f));
    springTone = &add (Param::percent ("springTone", "Spring brightness", 0.5f));

    mode = &add (Param::choice ("mode", "Voices", { "Chords", "One note", "Legato" }, 0));
    drone = &add (Param::toggle ("drone", "Drone: keeps sounding when let go", false));
    auto g = Param::logarithmic ("glide", "Glide", 2.0f, 2500.0f, 2.0f, "ms");
    g.toText = [f = g.toText] (float n) { return n <= 0.0f ? juce::String ("Off") : f (n); };
    glide = &add (std::move (g));
    bendRange = &add (Param::linear ("bendRange", "Pitch wheel range", 1.0f, 12.0f, 2.0f, "st"));
    release = &add (Param::logarithmic ("release", "Outputs close over", 5.0f, 8000.0f, 300.0f, "ms"));
    volume = &add (Param::linear ("volume", "Volume", -24.0f, 12.0f, 0.0f, "dB", 1));

    // Keeps the lower half of what there is at double rate
    for (int i = 0; i < taps; ++i)
    {
        const auto t = (float) (i - taps / 2), pi = juce::MathConstants<float>::pi;
        const auto sinc = t == 0.0f ? 0.5f : std::sin (0.5f * pi * t) / (pi * t);
        const auto w = 2.0f * pi * (float) (i + 1) / (float) (taps + 1);
        kernel[(size_t) i] = sinc * (0.42f - 0.5f * std::cos (w) + 0.08f * std::cos (2.0f * w));
    }
    const auto sum = std::accumulate (kernel.begin(), kernel.end(), 0.0f);
    for (auto& k : kernel) k /= sum;
}

juce::StringArray PinSynthModule::pins() const
{
    juce::StringArray lines;
    for (int r = 0; r < numRows; ++r)
        for (int c = 0; c < numColumns; ++c)
            if (const auto v = pin[(size_t) r][(size_t) c]->get(); v > 0.0f)
                lines.add (rowNames()[r] + " to " + columnNames()[c] + " (" + juce::String (juce::roundToInt (v * 100.0f)) + "%)");
    return lines;
}

std::vector<Page> PinSynthModule::panel()
{
    Graph board;
    board.type = Graph::Type::matrix;
    board.heardColumn = false;
    board.rowNameWidth = 98.0f;
    board.rowNames = rowNames();
    board.columnNames = columnNames();
    for (int r = 0; r < numRows; ++r)
        for (int c = 0; c < numColumns; ++c) board.cells.add (pinId (r, c));
    board.watched = board.cells;

    Graph stick;
    stick.type = Graph::Type::picture;
    stick.dragX = "stickX";
    stick.dragY = "stickY";
    stick.watched = { "stickX", "stickY" };
    stick.picture = [this] (juce::Graphics& g, juce::Rectangle<float> r)
    {
        const auto accent = juce::Colour (info.accent);
        const auto side = juce::jmin (r.getWidth(), r.getHeight());
        const auto box = r.withSizeKeepingCentre (side, side).reduced (4.0f);
        g.setColour (accent.withAlpha (0.12f));
        g.fillRoundedRectangle (box, 6.0f);
        g.setColour (accent.withAlpha (0.35f));
        g.drawLine (box.getCentreX(), box.getY(), box.getCentreX(), box.getBottom(), 1.0f);
        g.drawLine (box.getX(), box.getCentreY(), box.getRight(), box.getCentreY(), 1.0f);
        const juce::Point<float> at { box.getX() + box.getWidth() * stickXParam->get(), box.getBottom() - box.getHeight() * stickYParam->get() };
        g.setColour (accent.withAlpha (0.5f));
        g.drawLine ({ box.getCentre(), at }, 3.0f);
        g.setColour (accent);
        g.fillEllipse (juce::Rectangle<float> (18.0f, 18.0f).withCentre (at));
    };

    Graph shape;
    shape.type = Graph::Type::picture;
    shape.watched = { "trapAttack", "trapOn", "trapDecay", "trapOff" };
    shape.picture = [this] (juce::Graphics& g, juce::Rectangle<float> r)
    {
        // Each part as wide as its time, on a root scale so that short and long both show
        const auto width = [] (const Param* p) { return std::sqrt (juce::jmax (1.0f, p->natural())); };
        const auto repeats = trapOff->get() < 1.0f;
        const float parts[] { width (trapAttack), width (trapOn) + 8.0f, width (trapDecay), repeats ? width (trapOff) : 25.0f };
        const auto total = parts[0] + parts[1] + parts[2] + parts[3];
        auto area = r.reduced (4.0f, 8.0f);
        auto x = area.getX();
        const auto step = [&] (float w) { return x += area.getWidth() * w / total; };
        juce::Path p;
        p.startNewSubPath (x, area.getBottom());
        p.lineTo (step (parts[0]), area.getY());
        p.lineTo (step (parts[1]), area.getY());
        p.lineTo (step (parts[2]), area.getBottom());
        p.lineTo (step (parts[3]), area.getBottom());
        const auto accent = juce::Colour (info.accent);
        g.setColour (accent.withAlpha (0.18f));
        auto filled = p;
        filled.closeSubPath();
        g.fillPath (filled);
        g.setColour (accent);
        g.strokePath (p, juce::PathStrokeType (2.0f));
        if (repeats)
        {
            g.setColour (accent.withAlpha (0.6f));
            g.setFont (13.0f);
            g.drawText ("and again", area.removeFromRight (area.getWidth() * parts[3] / total + 30.0f).removeFromTop (18.0f), juce::Justification::centredRight);
        }
    };

    const auto oscillator = [] (int i) -> Section
    {
        const auto id = "osc" + juce::String (i);
        std::vector<std::vector<Control>> lines { { { id + "Keys", "Keys" } } };
        if (i == 3) lines[0].push_back ({ "osc3Slow", "Slow" });
        lines.push_back ({ { id + "Semi", "Semitones" }, { id + "Fine", "Fine" }, { id + "Shape", i == 1 ? "Shape" : "Width" } });
        return { "Osc " + juce::String (i), 1.0f, lines };
    };

    return {
        { "Pin board", {
            { { "Pins: down the side what comes out, across where it goes. Tap to place a pin, drag it up or down for how much", 1.0f, {}, board } } } },
        { "Sources", {
            { oscillator (1), oscillator (2), oscillator (3) },
            { { "Noise", 0.6f, { { { "noiseColour", "Colour" } } } },
              { "Filter: sings on its own near the top of Response", 1.4f, { { { "cutoff", "Cutoff" }, { "resonance", "Response" }, { "keyFollow", "Key follow" } } } } } } },
        { "Envelope and stick", {
            { { "Trapezoid: the keys or Trig start it; below Once, Off starts it again", 1.4f,
                { { { "trapHeld", "Held" } }, { { "trapAttack", "Attack" }, { "trapOn", "On" }, { "trapDecay", "Decay" }, { "trapOff", "Off" } } }, shape },
              { "Stick: drag for Stick X and Y", 0.8f, {}, stick } },
            { { "Spring", 0.7f, { { { "springTime", "Length" }, { "springTone", "Brightness" } } } },
              { "Voices", 1.6f, { { { "mode", "" }, { "drone", "Drone" } },
                                  { { "glide", "Glide" }, { "bendRange", "Pitch wheel" }, { "release", "Release" }, { "volume", "Volume" } } } } } } }
    };
}

//==============================================================================
/** A falling ramp, without the sharp corner that would fold back as whistles. */
static float ramp (float phase, float step)
{
    auto x = 1.0f - 2.0f * phase;
    if (phase < step)             { const auto t = phase / step;          x -= 1.0f - t * (2.0f - t); }
    else if (phase > 1.0f - step) { const auto t = (phase - 1.0f) / step; x += 1.0f + t * (2.0f + t); }
    return x;
}

/** High for 1 - width of each turn: the difference of two ramps, which has no offset whatever the width. */
static float pulse (float phase, float width, float step)
{
    auto other = phase + width;
    if (other >= 1.0f) other -= 1.0f;
    return 0.8f * (ramp (phase, step) - ramp (other, step));
}

/** Up until width, then down: a triangle that leans. */
static float triangle (float phase, float width)
{
    return phase < width ? -1.0f + 2.0f * phase / width : 1.0f - 2.0f * (phase - width) / (1.0f - width);
}

float PinSynthModule::random()
{
    seed = seed * 1664525u + 1013904223u;
    return (float) (juce::int32) seed * 4.6566129e-10f;
}

float PinSynthModule::springStep (float in)
{
    // A delay fed back through a chain of allpasses, which smear each echo into the spring's chirp
    const auto size = (int) springLine.size();
    if (size == 0) return 0.0f;
    const auto length = juce::jlimit (2, size - 1, (int) (rate * 0.031f));
    const auto delayed = springLine[(size_t) ((springAt - length + size) % size)];
    auto x = in + delayed * (0.25f + 0.65f * springTime->get());
    for (auto& z : chirp) // first-order allpasses
    {
        const auto y = -0.62f * x + z;
        z = x + 0.62f * y;
        x = y;
    }
    springDamp += (x - springDamp) * (0.08f + 0.6f * springTone->get());
    springLine[(size_t) springAt] = std::tanh (springDamp);
    springAt = (springAt + 1) % size;
    return delayed;
}

//==============================================================================
void PinSynthModule::prepareToPlay (double sr, int)
{
    rate = 2.0f * (float) sr;
    springLine.assign ((size_t) (rate * 0.04f) + 4, 0.0f); // a little more than the longest echo
    bend = wheelNow = 0.0f;
    pedal = false;
    fresh = true;
    seed = 7;
    for (auto& v : voices)
    {
        v = {};
        for (auto& p : v.phase) p = 0.5f + 0.5f * random();
    }
    reset();
}

void PinSynthModule::reset()
{
    numHeld = 0;
    playing = mode->choiceIndex();
    for (auto& v : voices) rest (v);
    for (auto& h : history) h.fill (0.0f);
    dc.fill (0.0f);
    quiet = 1 << 20;
    std::fill (springLine.begin(), springLine.end(), 0.0f);
    chirp.fill (0.0f);
    springOut = springDamp = springFeed = 0.0f;
    busy = false;
}

void PinSynthModule::rest (Voice& v)
{
    v.gate = v.sounding = false;
    v.trap = {};
    v.stages.fill (0.0f);
    v.out.fill (0.0f);
    v.fade = v.dark = v.lastTrigger = 0.0f;
}

void PinSynthModule::start (Voice& v, int key, int strength, bool again)
{
    v.key = key;
    v.goal = (float) key;
    if (glide->natural() <= 2.0f || ! v.sounding) v.note = v.goal; // otherwise it glides from where it was
    if (! again) return;                                            // legato: only the pitch moves
    v.velocity = (float) strength / 127.0f;
    v.trap.start();
    v.gate = v.sounding = true;
    v.age = ++strikes;
}

void PinSynthModule::playKey (int key, int strength)
{
    // The same key again, else a resting voice, else the one that was let go or struck first
    auto* best = &voices[0];
    const auto rank = [key] (const Voice& v) { return v.sounding && v.key == key ? 0 : ! v.sounding ? 1 : ! v.gate ? 2 : 3; };
    for (auto& v : voices)
        if (const auto a = rank (v), b = rank (*best); a < b || (a == b && v.age < best->age)) best = &v;
    start (*best, key, strength, true);
}

void PinSynthModule::releaseUnheld()
{
    if (drone->isOn()) return; // a drone sounds until it is switched off
    for (auto& v : voices)
        if (v.gate && std::none_of (held.begin(), held.begin() + numHeld, [&] (const Held& h) { return h.key == v.key; })) v.gate = false;
}

void PinSynthModule::toNewest (bool pressed)
{
    auto& v = voices[0];
    if (numHeld == 0) { if (! drone->isOn()) v.gate = false; return; }
    const auto& newest = held[(size_t) numHeld - 1];
    const auto smooth = mode->choiceIndex() == legato && v.gate && v.trap.stage != Trapezoid::idle;
    if (pressed || v.key != newest.key || ! v.gate) start (v, newest.key, newest.velocity, ! smooth);
}

void PinSynthModule::handle (const juce::MidiMessage& m)
{
    const auto drop = [this] (auto gone)
    {
        const auto end = std::remove_if (held.begin(), held.begin() + numHeld, gone);
        numHeld = (int) (end - held.begin());
    };
    const auto isChords = mode->choiceIndex() == chords;
    if (m.isNoteOn())
    {
        drop ([&] (const Held& h) { return h.key == m.getNoteNumber(); });
        if (numHeld == (int) held.size()) drop ([first = held[0].key] (const Held& h) { return h.key == first; });
        held[(size_t) numHeld++] = { m.getNoteNumber(), m.getVelocity(), true };
        if (isChords) { playKey (m.getNoteNumber(), m.getVelocity()); releaseUnheld(); }
        else          toNewest (true);
    }
    else if (m.isNoteOff())
    {
        if (pedal) { for (auto& h : held) if (h.key == m.getNoteNumber()) h.down = false; return; }
        drop ([&] (const Held& h) { return h.key == m.getNoteNumber(); });
        if (isChords) releaseUnheld(); else toNewest (false);
    }
    else if (m.isSustainPedalOn()) pedal = true;
    else if (m.isSustainPedalOff())
    {
        pedal = false;
        drop ([] (const Held& h) { return ! h.down; });
        if (isChords) releaseUnheld(); else toNewest (false);
    }
    else if (m.isPitchWheel())         bend = (float) (m.getPitchWheelValue() - 8192) / 8192.0f;
    else if (m.isControllerOfType (1)) wheelNow = (float) m.getControllerValue() / 127.0f;
    else if (m.isAllNotesOff())        { numHeld = 0; for (auto& v : voices) v.gate = false; }
    else if (m.isAllSoundOff())        { pedal = false; reset(); }
}

void PinSynthModule::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const auto total = buffer.getNumSamples();
    float* out[] { buffer.getWritePointer (0), buffer.getWritePointer (buffer.getNumChannels() > 1 ? 1 : 0) };

    if (const auto p = mode->choiceIndex(); p != playing)
    {
        playing = p;
        numHeld = 0;
        for (auto& v : voices) v.gate = false;
    }
    if (! drone->isOn()) // switched off: what is no longer held is let go
    {
        if (mode->choiceIndex() == chords) releaseUnheld();
        else if (numHeld == 0) voices[0].gate = false;
    }

    enum { cutoffAt, responseAt, xAt, yAt };
    const std::array<float, 4> set { std::log2 (cutoff->natural()), resonance->get(), stickXParam->natural(), stickYParam->natural() };
    if (std::exchange (fresh, false)) now = set;

    // The pins placed, read once a block. What goes to a pitch or the cutoff is finer near nothing and wide at the top.
    struct Link { int row, column; float weight; };
    std::array<Link, (size_t) numRows * numColumns> links;
    int numLinks = 0;
    auto levelPinned = false;
    for (int r = 0; r < numRows; ++r)
        for (int c = 0; c < numColumns; ++c)
            if (const auto v = pin[(size_t) r][(size_t) c]->get(); v > 0.0f)
            {
                const auto isPitch = c == pitch1 || c == pitch2 || c == pitch3;
                const auto weight = isPitch ? 36.0f * v * v : c == cutoffIn ? 8.0f * v * v : v;
                links[(size_t) numLinks++] = { r, c, weight };
                levelPinned = levelPinned || c == level;
            }

    struct Tune { bool keys; float offset, shape; };
    std::array<Tune, 3> tunes {};
    for (size_t i = 0; i < 3; ++i)
        tunes[i] = { osc[i].keys->isOn(), osc[i].semi->natural() + osc[i].fine->natural() * 0.01f, juce::jlimit (0.05f, 0.95f, osc[i].shape->get()) };
    const auto isSlow = slow->isOn();

    const auto stepOf = [this] (float ms) { return 1.0f - std::exp (-1.0f / (juce::jmax (0.05f, ms) * 0.001f * rate)); };
    const auto pi = juce::MathConstants<float>::pi, twoPi = 2.0f * pi;
    const auto knob = stepOf (12.0f);
    const auto slide = glide->natural() <= 2.0f ? 1.0f : stepOf (glide->natural() / 3.0f);
    const auto opening = stepOf (2.0f), closing = stepOf (release->natural() / 4.6f);
    const auto loud = 0.32f * juce::Decibels::decibelsToGain (volume->natural());
    const auto blockDc = 1.0f - std::exp (-2.0f * pi * 8.0f / rate);
    const auto darkStep = 1.0f - std::exp (-twoPi * 700.0f / rate);
    const auto colour = noiseColour->natural() * 0.01f;
    const auto track = keyFollow->get(), semis = bendRange->natural();
    const auto rising = 1.0f / juce::jmax (1.0f, trapAttack->natural() * 0.001f * rate);
    const auto falling = 1.0f / juce::jmax (1.0f, trapDecay->natural() * 0.001f * rate);
    const auto onFor = trapOn->natural() * 0.001f, offFor = trapOff->natural() * 0.001f, tick = 1.0f / rate;
    const auto repeats = trapOff->get() < 1.0f, holds = trapHeld->isOn(), isDrone = drone->isOn();

    auto event = midi.begin();
    for (int i = 0; i < total; ++i)
    {
        for (; event != midi.end() && (*event).samplePosition <= i; ++event) handle ((*event).getMessage());

        auto any = false;
        for (auto& v : voices)
        {
            if (v.sounding && ! v.gate && v.fade < 1.0e-5f) rest (v);
            any = any || v.sounding;
        }
        quiet = any ? 0 : quiet + 1;
        if (quiet > taps)
        {
            if (quiet == taps + 1) // all at rest: so is the spring
            {
                std::fill (springLine.begin(), springLine.end(), 0.0f);
                chirp.fill (0.0f);
                springOut = springDamp = 0.0f;
                dc.fill (0.0f);
            }
            out[0][i] = out[1][i] = 0.0f;
            continue;
        }
        for (size_t k = 0; k < now.size(); ++k) now[k] += (set[k] - now[k]) * knob;

        float sums[2][2] {};
        for (int twice = 0; twice < 2; ++twice)
        {
            springFeed = 0.0f;
            for (auto& v : voices)
            {
                if (! v.sounding) continue;
                auto& s = v.out; // each row as it was a moment ago

                // Where every pin takes it
                std::array<float, numColumns> d {};
                for (int k = 0; k < numLinks; ++k)
                {
                    const auto& l = links[(size_t) k];
                    d[(size_t) l.column] += s[(size_t) l.row] * l.weight;
                }

                v.note += (v.goal - v.note) * slide;

                // Three oscillators
                for (size_t o = 0; o < 3; ++o)
                {
                    const auto& t = tunes[o];
                    const auto pitch = (t.keys ? v.note + bend * semis : 60.0f) + t.offset + d[pitch1 + o];
                    const auto hz = 440.0f * std::exp2 ((pitch - 69.0f) / 12.0f) / (o == 2 && isSlow ? 256.0f : 1.0f);
                    const auto step = juce::jlimit (1.0e-8f, 0.24f, hz / rate);
                    auto& phase = v.phase[o];
                    phase += step;
                    if (phase >= 1.0f) phase -= 1.0f;
                    if (o == 0)
                    {
                        // The sine leans as its shape moves from the middle
                        const auto bent = phase < t.shape ? 0.5f * phase / t.shape : 0.5f + 0.5f * (phase - t.shape) / (1.0f - t.shape);
                        s[osc1Sine] = std::sin (twoPi * bent);
                        s[osc1Ramp] = ramp (phase, step);
                    }
                    else
                    {
                        s[o == 1 ? osc2Square : osc3Square] = pulse (phase, t.shape, step);
                        s[o == 1 ? osc2Triangle : osc3Triangle] = triangle (phase, t.shape);
                    }
                }

                // Noise, darker or brighter
                const auto white = random();
                v.dark += (white - v.dark) * darkStep;
                s[noise] = colour < 0.0f ? white * (1.0f + colour) - 3.0f * colour * v.dark : white + 0.8f * colour * (white - v.dark);

                // Bounded, as it can be fed back into itself; jlimit would let a NaN through, and it would stay
                const auto product = d[ringA] * d[ringB];
                s[ring] = std::isfinite (product) ? juce::jlimit (-2.0f, 2.0f, product) : 0.0f;

                // The filter: four poles solved together, which ring and then sing as Response comes up
                const auto octaves = now[cutoffAt] + track * (v.note - 60.0f) / 12.0f + d[cutoffIn];
                const auto k4 = 4.6f * std::pow (now[responseAt], 0.9f);
                const auto g = std::tan (pi * juce::jlimit (20.0f, 0.2f * rate, std::exp2 (octaves)) / rate);
                const auto G = g / (1.0f + g);
                const auto S = (G * G * G * v.stages[0] + G * G * v.stages[1] + G * v.stages[2] + v.stages[3]) / (1.0f + g);
                const auto x = d[filterIn] + 1.0e-4f * white; // a breath, so that it can start singing alone
                auto y = std::tanh ((0.5f * (1.0f + 0.5f * k4) * x - k4 * S) / (1.0f + k4 * G * G * G * G));
                for (auto& st : v.stages)
                {
                    const auto vv = G * (y - st);
                    y = vv + st;
                    st = y + vv;
                }
                s[filter] = y;

                // The trapezoid: up, on, down, off, and again if Off is short of Once
                if (d[trigger] > 0.3f && v.lastTrigger <= 0.3f) v.trap.start();
                v.lastTrigger = d[trigger];
                auto& tr = v.trap;
                switch (tr.stage)
                {
                    case Trapezoid::attack:
                        if ((tr.level += rising) >= 1.0f) { tr.level = 1.0f; tr.stage = Trapezoid::on; tr.waited = 0.0f; }
                        break;
                    case Trapezoid::on:
                        tr.waited += tick;
                        if (! (holds && v.gate) && tr.waited >= onFor) tr.stage = Trapezoid::decay;
                        break;
                    case Trapezoid::decay:
                        if ((tr.level -= falling) <= 0.0f) { tr.level = 0.0f; tr.stage = Trapezoid::off; tr.waited = 0.0f; }
                        break;
                    case Trapezoid::off:
                        tr.waited += tick;
                        if (! repeats) tr.stage = Trapezoid::idle;
                        else if (tr.waited >= offFor && (v.gate || isDrone)) tr.start();
                        break;
                    case Trapezoid::idle: break;
                }
                s[trapezoid] = tr.level;
                s[envelope] = juce::jlimit (-4.0f, 4.0f, d[envelopeIn] * tr.level);

                s[spring] = springOut;
                s[stickX] = now[xAt];
                s[stickY] = now[yAt];
                s[keys] = (v.note - 60.0f) / 24.0f;
                s[touch] = v.velocity;
                s[wheel] = wheelNow;
                springFeed += d[springIn];

                // The outputs, opened by the keys and by what is pinned into Level
                v.fade += ((v.gate ? 1.0f : 0.0f) - v.fade) * (v.gate ? opening : closing);
                const auto gain = (levelPinned ? juce::jlimit (0.0f, 1.0f, d[level]) : 1.0f) * v.fade;
                sums[0][twice] += juce::jlimit (-4.0f, 4.0f, d[out1]) * gain;
                sums[1][twice] += juce::jlimit (-4.0f, 4.0f, d[out2]) * gain;
            }
            springOut = springStep (springFeed);
        }

        at = (at + 2) & 63;
        for (size_t ch = 0; ch < 2; ++ch)
        {
            auto& h = history[ch];
            h[(size_t) ((at - 1) & 63)] = sums[ch][0];
            h[(size_t) at] = sums[ch][1];
            float sum = 0.0f;
            for (int t = 0; t < taps; ++t) sum += kernel[(size_t) t] * h[(size_t) ((at - t) & 63)];
            dc[ch] += (sum - dc[ch]) * blockDc;
            out[ch][i] = 4.0f * std::tanh ((sum - dc[ch]) * loud * 0.25f); // left alone below full scale; however it is pinned, never wild
        }
    }
    for (; event != midi.end(); ++event) handle ((*event).getMessage());
    busy.store (std::any_of (voices.begin(), voices.end(), [] (const Voice& v) { return v.sounding; }), std::memory_order_relaxed);
}

//==============================================================================
const std::vector<PinSynthSound>& pinSynthSounds()
{
    // The default pins, pulled out by sounds that don't want them
    #define PIN_UNWIRED { "osc1RampToFilter", 0 }, { "osc2SquareToFilter", 0 }, { "filterToEnvelope", 0 }, { "envelopeToOut1", 0 }, { "envelopeToOut2", 0 }, { "trapezoidToCutoff", 0 }
    enum { chords, oneNote, legato };
    static const std::vector<PinSynthSound> sounds {
        // Played from the keys
        { "Pin Board Lead", "Pin Synth leads", { { "mode", legato }, { "glide", 40 }, { "cutoff", 1600 }, { "resonance", 0.35f }, { "trapezoidToCutoff", 0.55f },
            { "osc3Slow", 1 }, { "osc3Keys", 0 }, { "osc3Semi", 7 }, { "osc3TriangleToPitch1", 0.12f }, { "osc3TriangleToPitch2", 0.12f }, { "volume", -2 } } },
        { "Singing Filter", "Pin Synth leads", { PIN_UNWIRED, { "filterToEnvelope", 1 }, { "envelopeToOut1", 1 }, { "envelopeToOut2", 1 }, { "resonance", 1 },
            { "cutoff", 260 }, { "keyFollow", 1 }, { "trapAttack", 30 }, { "osc3Slow", 1 }, { "osc3Keys", 0 }, { "osc3Semi", 5 }, { "osc3TriangleToCutoff", 0.08f },
            { "mode", legato }, { "glide", 60 }, { "envelopeToSpring", 0.35f }, { "springToOut1", 0.3f }, { "springToOut2", 0.3f }, { "volume", 8 } } },
        { "Sine Whistle", "Pin Synth leads", { PIN_UNWIRED, { "osc1SineToEnvelope", 1 }, { "envelopeToOut1", 0.9f }, { "envelopeToOut2", 0.9f }, { "osc1Semi", 12 },
            { "trapAttack", 60 }, { "osc3Slow", 1 }, { "osc3Keys", 0 }, { "osc3Semi", 10 }, { "osc3TriangleToPitch1", 0.1f }, { "mode", legato }, { "glide", 90 },
            { "envelopeToSpring", 0.3f }, { "springToOut2", 0.35f }, { "volume", -3 } } },
        { "Leaning Sine Bass", "Pin Synth basses", { PIN_UNWIRED, { "osc1SineToFilter", 1 }, { "osc1RampToFilter", 0.25f }, { "filterToEnvelope", 1 }, { "envelopeToOut1", 1 },
            { "envelopeToOut2", 1 }, { "osc1Semi", -12 }, { "osc1Shape", 0.2f }, { "cutoff", 700 }, { "trapezoidToCutoff", 0.35f }, { "trapDecay", 300 },
            { "trapHeld", 0 }, { "trapOn", 200 }, { "mode", oneNote }, { "volume", 4 } } },
        { "Square Pin Bass", "Pin Synth basses", { { "osc1Semi", -12 }, { "osc2Semi", -12 }, { "osc2Shape", 0.3f }, { "osc2SquareToFilter", 0.8f }, { "osc1RampToFilter", 0.5f },
            { "cutoff", 350 }, { "resonance", 0.45f }, { "trapezoidToCutoff", 0.6f }, { "trapDecay", 600 }, { "trapOn", 30 }, { "trapHeld", 0 }, { "mode", oneNote },
            { "release", 80 }, { "volume", 9 } } },
        { "Wooden Keys", "Pin Synth keys", { { "osc2SquareToFilter", 0 }, { "osc2TriangleToFilter", 0.6f }, { "osc2Semi", 12 }, { "cutoff", 500 }, { "trapezoidToCutoff", 0.6f },
            { "trapDecay", 700 }, { "trapHeld", 0 }, { "trapOn", 5 }, { "release", 500 }, { "touchToCutoff", 0.4f }, { "volume", 6 } } },
        { "Stick Brass", "Pin Synth brass", { { "osc2Semi", 0 }, { "osc2Fine", 8 }, { "osc2SquareToFilter", 0.6f }, { "cutoff", 400 }, { "trapAttack", 120 },
            { "trapezoidToCutoff", 0.7f }, { "stickYToCutoff", 0.6f }, { "stickXToPitch1", 0.15f }, { "volume", 1 } } },
        { "Ring Bell", "Pin Synth bells", { PIN_UNWIRED, { "osc1SineToRingA", 1 }, { "osc2TriangleToRingB", 1 }, { "osc2Semi", 19 }, { "osc2Fine", 35 }, { "ringToEnvelope", 1 },
            { "osc1SineToEnvelope", 0.3f }, { "envelopeToOut1", 1 }, { "envelopeToOut2", 1 }, { "trapAttack", 1 }, { "trapOn", 1 }, { "trapHeld", 0 }, { "trapDecay", 3500 },
            { "release", 3000 }, { "envelopeToSpring", 0.4f }, { "springToOut1", 0.35f }, { "springToOut2", 0.35f }, { "volume", 1 } } },
        { "Clangour", "Pin Synth bells", { PIN_UNWIRED, { "osc2SquareToRingA", 1 }, { "osc1SineToRingB", 1 }, { "osc1Semi", 7 }, { "osc1Fine", 28 }, { "osc2Semi", -5 },
            { "ringToFilter", 1 }, { "filterToEnvelope", 1 }, { "envelopeToOut1", 1 }, { "envelopeToOut2", 1 }, { "cutoff", 3000 }, { "resonance", 0.5f },
            { "trapAttack", 1 }, { "trapOn", 1 }, { "trapHeld", 0 }, { "trapDecay", 2000 }, { "release", 1800 }, { "envelopeToSpring", 0.5f },
            { "springToOut1", 0.4f }, { "springToOut2", 0.4f }, { "volume", 4 } } },
        { "Spring Pluck", "Pin Synth keys", { { "osc2SquareToFilter", 0.3f }, { "cutoff", 600 }, { "trapezoidToCutoff", 0.75f }, { "trapAttack", 1 }, { "trapOn", 1 },
            { "trapHeld", 0 }, { "trapDecay", 900 }, { "release", 1200 }, { "envelopeToSpring", 0.7f }, { "springToOut1", 0.55f }, { "springToOut2", 0.55f },
            { "springTime", 0.7f }, { "volume", 6 } } },

        // Drones: they keep going when let go, until Drone is switched off or another key is played
        { "Low Drone", "Pin Synth drones", { PIN_UNWIRED, { "drone", 1 }, { "osc1RampToFilter", 0.7f }, { "osc2SquareToFilter", 0.5f }, { "osc2Semi", 7 }, { "osc2Fine", 4 },
            { "filterToOut1", 0.9f }, { "filterToOut2", 0.9f }, { "cutoff", 400 }, { "resonance", 0.55f }, { "osc3Slow", 1 }, { "osc3Keys", 0 }, { "osc3Semi", -20 },
            { "osc3TriangleToCutoff", 0.35f }, { "filterToSpring", 0.3f }, { "springToOut1", 0.25f }, { "springToOut2", 0.25f }, { "mode", oneNote }, { "volume", 0 } } },
        { "Beating Fifths", "Pin Synth drones", { PIN_UNWIRED, { "drone", 1 }, { "osc1SineToOut1", 0.6f }, { "osc2TriangleToOut2", 0.6f }, { "osc2Semi", 7 }, { "osc2Fine", 3 },
            { "osc3Semi", -5 }, { "osc3TriangleToOut1", 0.35f }, { "osc3TriangleToOut2", 0.35f }, { "mode", oneNote }, { "release", 2000 }, { "volume", -2 } } },
        { "Self Oscillating Drone", "Pin Synth drones", { PIN_UNWIRED, { "drone", 1 }, { "resonance", 1 }, { "keyFollow", 1 }, { "cutoff", 262 }, { "filterToOut1", 0.8f },
            { "filterToOut2", 0.8f }, { "filterToSpring", 0.4f }, { "springToOut1", 0.35f }, { "springToOut2", 0.35f }, { "springToFilter", 0.15f },
            { "osc3Slow", 1 }, { "osc3Keys", 0 }, { "osc3Semi", -10 }, { "osc3TriangleToCutoff", 0.06f }, { "mode", oneNote }, { "volume", 3 } } },
        { "Spring Feedback Drone", "Pin Synth drones", { PIN_UNWIRED, { "drone", 1 }, { "osc1SineToSpring", 0.4f }, { "springToFilter", 1 }, { "filterToSpring", 0.6f },
            { "filterToOut1", 0.8f }, { "filterToOut2", 0.8f }, { "cutoff", 900 }, { "resonance", 0.75f }, { "springTime", 0.85f }, { "springTone", 0.3f },
            { "stickXToCutoff", 0.5f }, { "mode", oneNote }, { "volume", 0 } } },

        // Effects: the board's own
        { "Repeating Blips", "Pin Synth effects", { { "trapAttack", 2 }, { "trapOn", 15 }, { "trapDecay", 60 }, { "trapOff", 120 }, { "trapHeld", 0 }, { "osc1Semi", 24 },
            { "cutoff", 2000 }, { "resonance", 0.5f }, { "envelopeToSpring", 0.4f }, { "springToOut1", 0.3f }, { "springToOut2", 0.3f }, { "mode", oneNote }, { "volume", 7 } } },
        { "Noise Surf", "Pin Synth effects", { PIN_UNWIRED, { "noiseToFilter", 1 }, { "filterToEnvelope", 1 }, { "envelopeToOut1", 1 }, { "envelopeToOut2", 0.7f },
            { "noiseColour", -40 }, { "cutoff", 500 }, { "resonance", 0.6f }, { "osc3Slow", 1 }, { "osc3Keys", 0 }, { "osc3Semi", -30 }, { "osc3TriangleToCutoff", 0.55f },
            { "trapAttack", 1500 }, { "trapDecay", 3000 }, { "release", 3000 }, { "envelopeToSpring", 0.3f }, { "springToOut2", 0.3f }, { "volume", 9 } } },
        { "Robot Voice", "Pin Synth effects", { { "osc3Slow", 1 }, { "osc3Keys", 0 }, { "osc3Semi", 20 }, { "osc3SquareToPitch1", 0.35f }, { "osc3SquareToCutoff", 0.4f },
            { "osc2SquareToFilter", 0 }, { "cutoff", 900 }, { "resonance", 0.6f }, { "mode", oneNote }, { "volume", 0 } } },
        { "Space Siren", "Pin Synth effects", { PIN_UNWIRED, { "osc1SineToEnvelope", 1 }, { "envelopeToOut1", 1 }, { "envelopeToOut2", 1 }, { "osc3Slow", 1 }, { "osc3Keys", 0 },
            { "osc3Semi", -4 }, { "osc3TriangleToPitch1", 0.55f }, { "osc1Semi", 12 }, { "envelopeToSpring", 0.5f }, { "springToOut1", 0.4f }, { "springToOut2", 0.4f },
            { "mode", oneNote }, { "volume", -3 } } },
        { "Joystick Zap", "Pin Synth effects", { PIN_UNWIRED, { "osc2SquareToFilter", 1 }, { "filterToEnvelope", 1 }, { "envelopeToOut1", 1 }, { "envelopeToOut2", 1 },
            { "trapezoidToPitch2", 0.75f }, { "trapAttack", 1 }, { "trapOn", 1 }, { "trapHeld", 0 }, { "trapDecay", 400 }, { "release", 200 }, { "stickYToPitch2", 0.4f },
            { "stickXToCutoff", 0.5f }, { "cutoff", 3000 }, { "mode", oneNote }, { "volume", 8 } } },
        { "Ring Chatter", "Pin Synth effects", { PIN_UNWIRED, { "osc1SineToRingA", 1 }, { "osc3SquareToRingB", 1 }, { "osc3Slow", 1 }, { "osc3Keys", 0 }, { "osc3Semi", 24 },
            { "ringToEnvelope", 1 }, { "envelopeToOut1", 1 }, { "envelopeToOut2", 1 }, { "osc1Semi", 12 }, { "volume", 2 } } },
        { "Thunder Sheet", "Pin Synth effects", { PIN_UNWIRED, { "noiseToFilter", 1 }, { "filterToEnvelope", 1 }, { "envelopeToOut1", 1 }, { "envelopeToOut2", 1 },
            { "noiseColour", -90 }, { "cutoff", 160 }, { "resonance", 0.3f }, { "trapezoidToCutoff", 0.45f }, { "trapAttack", 8 }, { "trapOn", 1 }, { "trapHeld", 0 },
            { "trapDecay", 3500 }, { "release", 3500 }, { "envelopeToSpring", 0.7f }, { "springToOut1", 0.6f }, { "springToOut2", 0.6f }, { "springTime", 0.8f },
            { "volume", 8 } } },
        { "Random Ripples", "Pin Synth effects", { PIN_UNWIRED, { "osc1SineToFilter", 1 }, { "filterToEnvelope", 1 }, { "envelopeToOut1", 1 }, { "envelopeToOut2", 1 },
            { "osc1Semi", 24 }, { "noiseToPitch1", 0.2f }, { "noiseColour", -100 }, { "trapAttack", 1 }, { "trapOn", 1 }, { "trapDecay", 90 }, { "trapOff", 70 },
            { "trapHeld", 0 }, { "cutoff", 5000 }, { "envelopeToSpring", 0.5f }, { "springToOut1", 0.4f }, { "springToOut2", 0.4f }, { "volume", 1 } } },

        // Pads
        { "Pinned Strings", "Pin Synth pads", { { "osc2SquareToFilter", 0 }, { "osc2Shape", 0.5f }, { "osc2TriangleToFilter", 0 },
            { "osc1RampToFilter", 0.6f }, { "osc3Semi", 0 }, { "osc3Fine", 9 }, { "osc3SquareToFilter", 0.4f }, { "osc3Shape", 0.35f }, { "cutoff", 1400 },
            { "trapezoidToCutoff", 0.2f }, { "trapAttack", 600 }, { "release", 1500 }, { "envelopeToSpring", 0.35f }, { "springToOut1", 0.3f }, { "springToOut2", 0.3f },
            { "volume", 0 } } },
        { "Wheel Sweep Pad", "Pin Synth pads", { { "osc2Fine", 9 }, { "osc2SquareToFilter", 0.6f }, { "cutoff", 300 }, { "resonance", 0.45f }, { "trapezoidToCutoff", 0.2f },
            { "wheelToCutoff", 0.85f }, { "trapAttack", 900 }, { "release", 1800 }, { "osc3Slow", 1 }, { "osc3Keys", 0 }, { "osc3Semi", -12 },
            { "osc3TriangleToCutoff", 0.15f }, { "envelopeToSpring", 0.3f }, { "springToOut1", 0.25f }, { "springToOut2", 0.25f }, { "volume", 3 } } },

        { "Twin Pin Lead", "Pin Synth leads", { { "osc2Semi", 0 }, { "osc2Fine", 11 }, { "osc2SquareToFilter", 0.7f }, { "cutoff", 1300 }, { "resonance", 0.4f },
            { "trapezoidToCutoff", 0.4f }, { "trapDecay", 700 }, { "mode", legato }, { "glide", 55 }, { "osc3Slow", 1 }, { "osc3Keys", 0 }, { "osc3Semi", 6 },
            { "osc3TriangleToPitch1", 0.08f }, { "osc3TriangleToPitch2", 0.08f } } },
        { "Ring Pin Lead", "Pin Synth leads", { PIN_UNWIRED, { "osc1RampToRingA", 1 }, { "osc2TriangleToRingB", 1 }, { "osc2Semi", 12 }, { "osc2Fine", 0 },
            { "ringToFilter", 1 }, { "filterToEnvelope", 1 }, { "envelopeToOut1", 1 }, { "envelopeToOut2", 1 }, { "cutoff", 2800 }, { "resonance", 0.3f },
            { "mode", legato }, { "glide", 40 }, { "osc1SineToFilter", 0.3f } } },
        { "Bent Triangle Lead", "Pin Synth leads", { PIN_UNWIRED, { "osc2TriangleToFilter", 1 }, { "osc2Shape", 0.2f }, { "osc2Fine", 0 }, { "filterToEnvelope", 1 },
            { "envelopeToOut1", 1 }, { "envelopeToOut2", 1 }, { "osc1SineToPitch2", 0.12f }, { "osc1Semi", 12 }, { "cutoff", 3500 }, { "mode", legato }, { "glide", 60 },
            { "trapAttack", 20 } } },
        { "Bubbling Pin Lead", "Pin Synth leads", { { "osc3Slow", 1 }, { "osc3Keys", 0 }, { "osc3Semi", 14 }, { "osc3SquareToCutoff", 0.35f }, { "cutoff", 900 },
            { "resonance", 0.6f }, { "trapezoidToCutoff", 0.2f }, { "mode", legato }, { "glide", 35 }, { "osc2SquareToFilter", 0.4f } } },
        { "Fifth Pin", "Pin Synth leads", { { "osc2Semi", 7 }, { "osc2Fine", 0 }, { "osc2SquareToFilter", 0.5f }, { "cutoff", 1700 }, { "resonance", 0.25f },
            { "trapezoidToCutoff", 0.45f }, { "trapDecay", 500 }, { "mode", oneNote }, { "glide", 20 }, { "envelopeToSpring", 0.25f }, { "springToOut1", 0.2f },
            { "springToOut2", 0.2f } } },
        { "Screaming Pin", "Pin Synth leads", { { "osc1RampToFilter", 1 }, { "osc2SquareToFilter", 1 }, { "filterToFilter", 0.4f }, { "cutoff", 1500 },
            { "resonance", 0.7f }, { "trapezoidToCutoff", 0.5f }, { "mode", legato }, { "glide", 70 } } },
        { "Hollow Reed Pin", "Pin Synth leads", { PIN_UNWIRED, { "osc2SquareToFilter", 1 }, { "osc2Fine", 0 }, { "osc2Shape", 0.12f }, { "filterToEnvelope", 1 },
            { "envelopeToOut1", 1 }, { "envelopeToOut2", 1 }, { "cutoff", 2200 }, { "resonance", 0.2f }, { "trapAttack", 40 }, { "release", 140 },
            { "noiseToFilter", 0.06f }, { "mode", legato }, { "glide", 25 } } },
        { "Stick Bender", "Pin Synth leads", { { "stickXToPitch1", 0.3f }, { "stickXToPitch2", 0.3f }, { "stickYToCutoff", 0.6f }, { "cutoff", 1100 },
            { "resonance", 0.4f }, { "mode", legato }, { "glide", 45 }, { "osc3Slow", 1 }, { "osc3Keys", 0 }, { "osc3Semi", 6 }, { "wheelToCutoff", 0.4f } } },
        { "Audio Rate Pin", "Pin Synth leads", { { "osc1SineToCutoff", 0.4f }, { "osc1RampToFilter", 0 }, { "osc2SquareToFilter", 0.9f }, { "osc2Fine", 0 },
            { "osc1Semi", 12 }, { "cutoff", 1500 }, { "resonance", 0.4f }, { "trapezoidToCutoff", 0.25f }, { "mode", oneNote }, { "glide", 30 } } },

        { "Round Pin Bass", "Pin Synth basses", { PIN_UNWIRED, { "osc1SineToFilter", 0.8f }, { "osc1RampToFilter", 0.4f }, { "osc1Semi", -12 }, { "filterToEnvelope", 1 },
            { "envelopeToOut1", 1 }, { "envelopeToOut2", 1 }, { "cutoff", 450 }, { "trapezoidToCutoff", 0.4f }, { "trapDecay", 220 }, { "trapHeld", 0 }, { "trapOn", 150 },
            { "mode", oneNote }, { "release", 80 } } },
        { "Ring Floor", "Pin Synth basses", { PIN_UNWIRED, { "osc1SineToRingA", 1 }, { "osc2SquareToRingB", 1 }, { "osc1Semi", -12 }, { "osc2Semi", -24 },
            { "osc2Fine", 0 }, { "ringToFilter", 1 }, { "osc1SineToFilter", 0.4f }, { "filterToEnvelope", 1 }, { "envelopeToOut1", 1 }, { "envelopeToOut2", 1 },
            { "cutoff", 700 }, { "trapezoidToCutoff", 0.3f }, { "mode", oneNote }, { "release", 90 } } },
        { "Rubber Pins", "Pin Synth basses", { { "osc1Semi", -12 }, { "osc2Semi", -12 }, { "osc2Fine", 0 }, { "osc2SquareToFilter", 0.5f }, { "cutoff", 220 },
            { "resonance", 0.7f }, { "trapezoidToCutoff", 0.55f }, { "trapDecay", 180 }, { "trapOn", 10 }, { "trapHeld", 1 }, { "mode", oneNote }, { "release", 90 } } },
        { "Buzz Saw Bass", "Pin Synth basses", { { "osc1Semi", -12 }, { "osc2Semi", -12 }, { "osc2Fine", 18 }, { "osc2SquareToFilter", 0.8f }, { "noiseToFilter", 0.05f },
            { "cutoff", 700 }, { "resonance", 0.25f }, { "trapezoidToCutoff", 0.3f }, { "mode", oneNote }, { "release", 70 }, { "glide", 25 } } },
        { "Spring Bass", "Pin Synth basses", { { "osc1Semi", -12 }, { "osc2Semi", -24 }, { "cutoff", 900 }, { "resonance", 0.3f }, { "trapezoidToCutoff", 0.5f },
            { "trapDecay", 250 }, { "trapOn", 20 }, { "trapHeld", 0 }, { "envelopeToSpring", 0.45f }, { "springToOut1", 0.36f }, { "springToOut2", 0.36f },
            { "springTime", 0.3f }, { "mode", oneNote }, { "release", 120 } } },
        { "Snarling Pin Bass", "Pin Synth basses", { { "osc1Semi", -12 }, { "osc2Semi", -12 }, { "osc2SquareToCutoff", 0.35f }, { "osc2SquareToFilter", 0.3f },
            { "cutoff", 500 }, { "resonance", 0.55f }, { "trapezoidToCutoff", 0.35f }, { "mode", oneNote }, { "release", 80 } } },
        { "Triangle Floor", "Pin Synth basses", { PIN_UNWIRED, { "osc2TriangleToFilter", 1 }, { "osc2Semi", -12 }, { "osc2Fine", 0 }, { "filterToEnvelope", 1 },
            { "envelopeToOut1", 1 }, { "envelopeToOut2", 1 }, { "cutoff", 900 }, { "trapezoidToCutoff", 0.15f }, { "mode", oneNote }, { "release", 100 }, { "glide", 40 } } },

        { "Glass Pins", "Pin Synth keys", { PIN_UNWIRED, { "osc1SineToEnvelope", 0.9f }, { "osc2TriangleToEnvelope", 0.35f }, { "osc2Semi", 24 }, { "osc2Fine", 0 },
            { "envelopeToOut1", 1 }, { "envelopeToOut2", 1 }, { "trapAttack", 1 }, { "trapOn", 1 }, { "trapHeld", 0 }, { "trapDecay", 1200 }, { "release", 900 },
            { "envelopeToSpring", 0.4f }, { "springToOut1", 0.32f }, { "springToOut2", 0.32f } } },
        { "Felted Pins", "Pin Synth keys", { { "osc1RampToFilter", 0.7f }, { "osc2SquareToFilter", 0 }, { "osc2TriangleToFilter", 0.7f }, { "osc2Fine", 3 },
            { "cutoff", 350 }, { "trapezoidToCutoff", 0.5f }, { "trapAttack", 1 }, { "trapOn", 1 }, { "trapHeld", 0 }, { "trapDecay", 1500 }, { "release", 350 },
            { "touchToCutoff", 0.5f } } },
        { "Nickel Clavinet", "Pin Synth keys", { { "osc2SquareToFilter", 0.9f }, { "osc1RampToFilter", 0 }, { "osc2Shape", 0.15f }, { "osc2Fine", 0 }, { "cutoff", 800 },
            { "resonance", 0.5f }, { "trapezoidToCutoff", 0.6f }, { "trapAttack", 1 }, { "trapOn", 1 }, { "trapHeld", 0 }, { "trapDecay", 420 }, { "release", 70 },
            { "touchToCutoff", 0.4f } } },
        { "Pin Harpsichord", "Pin Synth keys", { { "osc2SquareToFilter", 0.6f }, { "osc2Shape", 0.1f }, { "osc2Semi", 12 }, { "osc2Fine", 0 }, { "cutoff", 5000 },
            { "trapezoidToCutoff", 0.2f }, { "trapAttack", 1 }, { "trapOn", 1 }, { "trapHeld", 0 }, { "trapDecay", 1100 }, { "release", 90 }, { "envelopeToSpring", 0.2f },
            { "springToOut1", 0.16f }, { "springToOut2", 0.16f } } },
        { "Electric Pinball", "Pin Synth keys", { PIN_UNWIRED, { "osc1SineToEnvelope", 1 }, { "osc2TriangleToPitch1", 0.1f }, { "osc2Semi", 24 }, { "osc2Fine", 0 },
            { "envelopeToOut1", 1 }, { "envelopeToOut2", 1 }, { "trapAttack", 1 }, { "trapOn", 1 }, { "trapHeld", 0 }, { "trapDecay", 1700 }, { "release", 280 },
            { "touchToPitch1", 0 }, { "envelopeToSpring", 0.2f }, { "springToOut1", 0.16f }, { "springToOut2", 0.16f } } },
        { "Wound Down Piano", "Pin Synth keys", { { "osc2Fine", 22 }, { "osc2SquareToFilter", 0.3f }, { "cutoff", 600 }, { "trapezoidToCutoff", 0.5f },
            { "trapAttack", 1 }, { "trapOn", 1 }, { "trapHeld", 0 }, { "trapDecay", 1800 }, { "release", 400 }, { "osc3Slow", 1 }, { "osc3Keys", 0 }, { "osc3Semi", -6 },
            { "osc3TriangleToPitch1", 0.05f }, { "osc3TriangleToPitch2", 0.07f }, { "envelopeToSpring", 0.3f }, { "springToOut1", 0.24f }, { "springToOut2", 0.24f } } },
        { "Bottle Keys", "Pin Synth keys", { PIN_UNWIRED, { "osc1SineToFilter", 1 }, { "noiseToFilter", 0.25f }, { "filterToEnvelope", 1 }, { "envelopeToOut1", 1 },
            { "envelopeToOut2", 1 }, { "cutoff", 700 }, { "resonance", 0.6f }, { "keyFollow", 1 }, { "trapAttack", 1 }, { "trapOn", 1 }, { "trapHeld", 0 },
            { "trapDecay", 500 }, { "release", 300 }, { "osc1Semi", 12 } } },
        { "Pin Organ", "Pin Synth keys", { PIN_UNWIRED, { "osc1SineToEnvelope", 0.8f }, { "osc2TriangleToEnvelope", 0.4f }, { "osc2Semi", 12 }, { "osc2Fine", 0 },
            { "osc3TriangleToEnvelope", 0.3f }, { "osc3Semi", 19 }, { "envelopeToOut1", 1 }, { "envelopeToOut2", 1 }, { "release", 70 }, { "trapAttack", 3 } } },
        { "Muted Pin Guitar", "Pin Synth keys", { { "osc1RampToFilter", 1 }, { "osc2SquareToFilter", 0.3f }, { "osc2Shape", 0.2f }, { "cutoff", 450 },
            { "resonance", 0.25f }, { "trapezoidToCutoff", 0.55f }, { "trapAttack", 1 }, { "trapOn", 1 }, { "trapHeld", 0 }, { "trapDecay", 180 }, { "release", 90 },
            { "touchToCutoff", 0.4f } } },
        { "Zither Of Pins", "Pin Synth keys", { { "osc2Semi", 12 }, { "osc2Fine", 5 }, { "osc2SquareToFilter", 0.3f }, { "osc3Semi", 0 }, { "osc3Fine", -8 },
            { "osc3TriangleToFilter", 0.5f }, { "cutoff", 1400 }, { "trapezoidToCutoff", 0.4f }, { "trapAttack", 1 }, { "trapOn", 1 }, { "trapHeld", 0 },
            { "trapDecay", 1400 }, { "release", 1200 }, { "envelopeToSpring", 0.5f }, { "springToOut1", 0.4f }, { "springToOut2", 0.4f } } },

        { "Cold Bell", "Pin Synth bells", { PIN_UNWIRED, { "osc1SineToRingA", 1 }, { "osc2TriangleToRingB", 1 }, { "osc1Semi", 12 }, { "osc2Semi", 17 },
            { "osc2Fine", 12 }, { "ringToEnvelope", 1 }, { "envelopeToOut1", 1 }, { "envelopeToOut2", 1 }, { "trapAttack", 1 }, { "trapOn", 1 }, { "trapHeld", 0 },
            { "trapDecay", 2500 }, { "release", 2200 }, { "envelopeToSpring", 0.5f }, { "springToOut1", 0.4f }, { "springToOut2", 0.4f } } },
        { "Church In A Can", "Pin Synth bells", { PIN_UNWIRED, { "osc1SineToEnvelope", 0.6f }, { "osc2TriangleToRingA", 1 }, { "osc1SineToRingB", 1 }, { "osc1Semi", -12 },
            { "osc2Semi", 3 }, { "osc2Fine", 40 }, { "ringToEnvelope", 0.8f }, { "envelopeToOut1", 1 }, { "envelopeToOut2", 1 }, { "trapAttack", 1 }, { "trapOn", 1 },
            { "trapHeld", 0 }, { "trapDecay", 4500 }, { "release", 3500 }, { "envelopeToSpring", 0.6f }, { "springToOut1", 0.48f }, { "springToOut2", 0.48f },
            { "springTime", 0.8f } } },
        { "Sheet Metal Bell", "Pin Synth bells", { PIN_UNWIRED, { "osc1SineToPitch2", 0.5f }, { "osc1Semi", 19 }, { "osc1Fine", 22 }, { "osc2TriangleToEnvelope", 1 },
            { "osc2Fine", 0 }, { "envelopeToOut1", 1 }, { "envelopeToOut2", 1 }, { "trapAttack", 1 }, { "trapOn", 1 }, { "trapHeld", 0 }, { "trapDecay", 1500 },
            { "release", 1300 }, { "envelopeToSpring", 0.4f }, { "springToOut1", 0.32f }, { "springToOut2", 0.32f } } },
        { "Tiny Triangle", "Pin Synth bells", { PIN_UNWIRED, { "osc1SineToRingA", 1 }, { "osc2SquareToRingB", 1 }, { "osc1Semi", 31 }, { "osc2Semi", 36 },
            { "osc2Fine", 30 }, { "ringToEnvelope", 1 }, { "envelopeToOut1", 1 }, { "envelopeToOut2", 1 }, { "trapAttack", 1 }, { "trapOn", 1 }, { "trapHeld", 0 },
            { "trapDecay", 1100 }, { "release", 1000 }, { "envelopeToSpring", 0.3f }, { "springToOut1", 0.24f }, { "springToOut2", 0.24f } } },
        { "Wind Chime Pins", "Pin Synth bells", { PIN_UNWIRED, { "osc1SineToEnvelope", 0.8f }, { "osc3TriangleToEnvelope", 0.5f }, { "osc3Semi", 16 }, { "osc3Fine", 30 },
            { "osc1Semi", 12 }, { "envelopeToOut1", 1 }, { "envelopeToOut2", 1 }, { "trapAttack", 1 }, { "trapOn", 1 }, { "trapHeld", 0 }, { "trapDecay", 1700 },
            { "release", 1700 }, { "noiseToPitch1", 0.02f }, { "envelopeToSpring", 0.6f }, { "springToOut1", 0.48f }, { "springToOut2", 0.48f } } },
        { "Pin Gamelan", "Pin Synth bells", { PIN_UNWIRED, { "osc1SineToRingA", 1 }, { "osc2TriangleToRingB", 1 }, { "osc2Semi", 8 }, { "osc2Fine", 45 },
            { "ringToFilter", 1 }, { "osc1SineToFilter", 0.4f }, { "filterToEnvelope", 1 }, { "envelopeToOut1", 1 }, { "envelopeToOut2", 1 }, { "cutoff", 2500 },
            { "resonance", 0.3f }, { "trapAttack", 1 }, { "trapOn", 1 }, { "trapHeld", 0 }, { "trapDecay", 1300 }, { "release", 900 } } },

        { "Pin Fanfare", "Pin Synth brass", { { "osc2Fine", 7 }, { "osc2SquareToFilter", 0.4f }, { "cutoff", 600 }, { "trapAttack", 45 }, { "trapezoidToCutoff", 0.6f },
            { "release", 200 }, { "trapDecay", 300 } } },
        { "Muted Pin Horn", "Pin Synth brass", { PIN_UNWIRED, { "osc1RampToFilter", 1 }, { "filterToEnvelope", 1 }, { "envelopeToOut1", 1 }, { "envelopeToOut2", 1 },
            { "cutoff", 500 }, { "resonance", 0.35f }, { "trapAttack", 90 }, { "trapezoidToCutoff", 0.4f }, { "release", 180 }, { "mode", legato }, { "glide", 25 } } },
        { "Fifths Of Brass Pins", "Pin Synth brass", { { "osc2Semi", 7 }, { "osc2Fine", 2 }, { "osc2SquareToFilter", 0.4f }, { "cutoff", 450 }, { "trapAttack", 70 },
            { "trapezoidToCutoff", 0.65f }, { "release", 250 }, { "envelopeToSpring", 0.2f }, { "springToOut1", 0.16f }, { "springToOut2", 0.16f } } },

        { "Quiet Pin Pad", "Pin Synth pads", { { "osc1RampToFilter", 0.6f }, { "osc2SquareToFilter", 0 }, { "osc2TriangleToFilter", 0.7f }, { "osc2Fine", 10 },
            { "cutoff", 700 }, { "resonance", 0.15f }, { "trapezoidToCutoff", 0.15f }, { "trapAttack", 900 }, { "release", 2200 }, { "envelopeToSpring", 0.4f },
            { "springToOut1", 0.32f }, { "springToOut2", 0.32f } } },
        { "Ring Of Mist", "Pin Synth pads", { PIN_UNWIRED, { "osc1SineToRingA", 1 }, { "osc3TriangleToRingB", 1 }, { "osc3Semi", 7 }, { "osc3Fine", 4 },
            { "ringToFilter", 0.8f }, { "osc2TriangleToFilter", 0.4f }, { "filterToEnvelope", 1 }, { "envelopeToOut1", 1 }, { "envelopeToOut2", 1 }, { "cutoff", 1500 },
            { "trapAttack", 1200 }, { "release", 2800 }, { "envelopeToSpring", 0.55f }, { "springToOut1", 0.44f }, { "springToOut2", 0.44f } } },
        { "Slow Pin Tide", "Pin Synth pads", { { "osc2Fine", 13 }, { "osc2SquareToFilter", 0.4f }, { "osc3Slow", 1 }, { "osc3Keys", 0 }, { "osc3Semi", -32 },
            { "osc3TriangleToCutoff", 0.45f }, { "cutoff", 600 }, { "resonance", 0.35f }, { "trapezoidToCutoff", 0 }, { "trapAttack", 700 }, { "release", 2000 },
            { "envelopeToSpring", 0.35f }, { "springToOut1", 0.28f }, { "springToOut2", 0.28f } } },
        { "Pinned Choir", "Pin Synth pads", { PIN_UNWIRED, { "osc2SquareToFilter", 0.8f }, { "osc2Shape", 0.2f }, { "osc2Fine", 0 }, { "osc1RampToFilter", 0.4f },
            { "filterToEnvelope", 1 }, { "envelopeToOut1", 1 }, { "envelopeToOut2", 1 }, { "cutoff", 1000 }, { "resonance", 0.6f }, { "trapAttack", 500 },
            { "release", 1500 }, { "osc3Slow", 1 }, { "osc3Keys", 0 }, { "osc3Semi", 3 }, { "osc3TriangleToPitch2", 0.05f }, { "envelopeToSpring", 0.4f },
            { "springToOut1", 0.32f }, { "springToOut2", 0.32f } } },
        { "Noise In The Wires", "Pin Synth pads", { { "osc2SquareToFilter", 0.4f }, { "noiseToFilter", 0.4f }, { "noiseColour", -30 }, { "cutoff", 900 },
            { "resonance", 0.6f }, { "trapezoidToCutoff", 0.2f }, { "trapAttack", 1500 }, { "release", 3000 }, { "envelopeToSpring", 0.4f }, { "springToOut1", 0.32f },
            { "springToOut2", 0.32f } } },
        { "Octave Pin Pad", "Pin Synth pads", { { "osc2Semi", 12 }, { "osc2Fine", 7 }, { "osc2SquareToFilter", 0.3f }, { "osc3Semi", -12 }, { "osc3Fine", 4 },
            { "osc3TriangleToFilter", 0.7f }, { "cutoff", 1000 }, { "trapezoidToCutoff", 0.2f }, { "trapAttack", 650 }, { "release", 1900 }, { "envelopeToSpring", 0.25f },
            { "springToOut1", 0.2f }, { "springToOut2", 0.2f } } },
        { "Spring Water Pad", "Pin Synth pads", { { "osc2Fine", 9 }, { "osc2SquareToFilter", 0.3f }, { "cutoff", 1300 }, { "trapAttack", 800 }, { "release", 2500 },
            { "trapezoidToCutoff", 0.1f }, { "envelopeToSpring", 0.9f }, { "springToOut1", 0.8f }, { "springToOut2", 0.8f }, { "springTime", 0.9f }, { "springTone", 0.7f } } },

        { "Power Station", "Pin Synth drones", { { "osc1Semi", -24 }, { "osc2Semi", -24 }, { "osc2Fine", 14 }, { "osc2SquareToFilter", 0.7f }, { "osc3Semi", -12 },
            { "osc3Fine", -8 }, { "osc3SquareToFilter", 0.4f }, { "cutoff", 350 }, { "resonance", 0.4f }, { "trapezoidToCutoff", 0 }, { "trapAttack", 1500 },
            { "release", 4000 } } },
        { "Slow Magnet", "Pin Synth drones", { PIN_UNWIRED, { "osc1SineToRingA", 1 }, { "osc3TriangleToRingB", 1 }, { "osc3Slow", 1 }, { "osc3Keys", 0 },
            { "osc3Semi", -20 }, { "osc1Semi", -12 }, { "ringToEnvelope", 1 }, { "osc2TriangleToEnvelope", 0.4f }, { "osc2Semi", -12 }, { "osc2Fine", 6 },
            { "envelopeToOut1", 1 }, { "envelopeToOut2", 1 }, { "trapAttack", 1200 }, { "release", 3500 }, { "envelopeToSpring", 0.5f }, { "springToOut1", 0.4f },
            { "springToOut2", 0.4f } } },
        { "Swarm On A Board", "Pin Synth drones", { { "osc2Fine", 25 }, { "osc2SquareToFilter", 0.6f }, { "osc3Semi", 0 }, { "osc3Fine", -22 },
            { "osc3SquareToFilter", 0.6f }, { "noiseToPitch1", 0.03f }, { "cutoff", 1200 }, { "resonance", 0.5f }, { "trapezoidToCutoff", 0 }, { "trapAttack", 1000 },
            { "release", 2500 }, { "envelopeToSpring", 0.3f }, { "springToOut1", 0.24f }, { "springToOut2", 0.24f } } },
        { "Turning Drone", "Pin Synth drones", { { "osc1Semi", -12 }, { "osc2Semi", -5 }, { "osc2Fine", 2 }, { "osc2SquareToFilter", 0.5f }, { "osc3Slow", 1 },
            { "osc3Keys", 0 }, { "osc3Semi", -36 }, { "osc3TriangleToCutoff", 0.5f }, { "osc3SquareToLevel", 0 }, { "cutoff", 500 }, { "resonance", 0.6f },
            { "trapezoidToCutoff", 0 }, { "trapAttack", 900 }, { "release", 3000 } } },
        { "Ring Drone", "Pin Synth drones", { PIN_UNWIRED, { "osc1RampToRingA", 1 }, { "osc2SquareToRingB", 1 }, { "osc1Semi", -24 }, { "osc2Semi", -17 },
            { "osc2Fine", 9 }, { "ringToFilter", 1 }, { "filterToEnvelope", 1 }, { "envelopeToOut1", 1 }, { "envelopeToOut2", 1 }, { "cutoff", 900 },
            { "resonance", 0.4f }, { "osc3Slow", 1 }, { "osc3Keys", 0 }, { "osc3Semi", -34 }, { "osc3TriangleToCutoff", 0.35f }, { "trapAttack", 1500 }, { "release", 3500 } } },

        { "Pin Sequencer", "Pin Synth sequences", { { "osc3Slow", 1 }, { "osc3Keys", 0 }, { "osc3Semi", 4 }, { "osc3SquareToPitch1", 0.3f },
            { "osc3SquareToPitch2", 0.3f }, { "cutoff", 900 }, { "resonance", 0.5f }, { "trapOff", 60 }, { "trapHeld", 0 }, { "trapOn", 10 }, { "trapDecay", 90 },
            { "trapAttack", 1 }, { "mode", oneNote }, { "release", 80 } } },
        { "Stumbling Steps", "Pin Synth sequences", { { "trapAttack", 1 }, { "trapOn", 1 }, { "trapDecay", 110 }, { "trapOff", 70 }, { "trapHeld", 0 },
            { "noiseToPitch1", 0.12f }, { "noiseToPitch2", 0.12f }, { "noiseColour", -100 }, { "cutoff", 1300 }, { "resonance", 0.45f }, { "mode", oneNote },
            { "release", 100 } } },
        { "Wooden Sequence", "Pin Synth sequences", { PIN_UNWIRED, { "osc2TriangleToFilter", 1 }, { "osc2Semi", 12 }, { "osc2Fine", 0 }, { "filterToEnvelope", 1 },
            { "envelopeToOut1", 1 }, { "envelopeToOut2", 1 }, { "cutoff", 1000 }, { "resonance", 0.5f }, { "trapezoidToCutoff", 0.4f }, { "trapAttack", 1 },
            { "trapOn", 1 }, { "trapDecay", 70 }, { "trapOff", 90 }, { "trapHeld", 0 }, { "mode", oneNote }, { "envelopeToSpring", 0.2f }, { "springToOut1", 0.16f },
            { "springToOut2", 0.16f } } },
        { "Motor Rhythm", "Pin Synth sequences", { { "trapAttack", 2 }, { "trapOn", 40 }, { "trapDecay", 30 }, { "trapOff", 45 }, { "trapHeld", 0 }, { "osc1Semi", -12 },
            { "osc2Semi", -12 }, { "osc2SquareToFilter", 0.6f }, { "cutoff", 500 }, { "resonance", 0.3f }, { "trapezoidToCutoff", 0.6f }, { "mode", oneNote },
            { "release", 60 } } },
        { "Slow Pin Pulse", "Pin Synth sequences", { { "trapAttack", 200 }, { "trapOn", 50 }, { "trapDecay", 350 }, { "trapOff", 150 }, { "trapHeld", 0 },
            { "osc2Fine", 9 }, { "osc2SquareToFilter", 0.4f }, { "cutoff", 500 }, { "resonance", 0.4f }, { "trapezoidToCutoff", 0.5f }, { "envelopeToSpring", 0.4f },
            { "springToOut1", 0.32f }, { "springToOut2", 0.32f }, { "release", 700 } } },
        { "Two Speed Pins", "Pin Synth sequences", { { "osc3Slow", 1 }, { "osc3Keys", 0 }, { "osc3Semi", 2 }, { "osc3SquareToCutoff", 0.4f }, { "trapAttack", 1 },
            { "trapOn", 5 }, { "trapDecay", 80 }, { "trapOff", 60 }, { "trapHeld", 0 }, { "osc2Semi", 7 }, { "osc2Fine", 0 }, { "osc2SquareToFilter", 0.5f },
            { "cutoff", 1000 }, { "resonance", 0.55f }, { "mode", oneNote }, { "envelopeToSpring", 0.25f }, { "springToOut1", 0.2f }, { "springToOut2", 0.2f } } },
        { "Ring Tone Row", "Pin Synth sequences", { PIN_UNWIRED, { "osc1SineToRingA", 1 }, { "osc2SquareToRingB", 1 }, { "osc2Semi", 5 }, { "osc2Fine", 15 },
            { "ringToEnvelope", 1 }, { "envelopeToOut1", 1 }, { "envelopeToOut2", 1 }, { "trapAttack", 1 }, { "trapOn", 1 }, { "trapDecay", 120 }, { "trapOff", 110 },
            { "trapHeld", 0 }, { "osc3Slow", 1 }, { "osc3Keys", 0 }, { "osc3Semi", -8 }, { "osc3TriangleToPitch1", 0.35f }, { "mode", oneNote },
            { "envelopeToSpring", 0.3f }, { "springToOut1", 0.24f }, { "springToOut2", 0.24f } } },

        { "Bouncing Ball", "Pin Synth effects", { PIN_UNWIRED, { "osc1SineToEnvelope", 1 }, { "trapezoidToPitch1", 0.4f }, { "envelopeToOut1", 1 },
            { "envelopeToOut2", 1 }, { "trapAttack", 1 }, { "trapOn", 1 }, { "trapDecay", 90 }, { "trapOff", 160 }, { "trapHeld", 0 }, { "osc1Semi", -12 },
            { "mode", oneNote }, { "envelopeToSpring", 0.3f }, { "springToOut1", 0.24f }, { "springToOut2", 0.24f }, { "release", 200 } } },
        { "Leaking Pipe", "Pin Synth effects", { PIN_UNWIRED, { "noiseToFilter", 0.3f }, { "filterToEnvelope", 1 }, { "envelopeToOut1", 1 }, { "envelopeToOut2", 1 },
            { "cutoff", 900 }, { "resonance", 1 }, { "trapezoidToCutoff", 0.5f }, { "trapAttack", 1 }, { "trapOn", 1 }, { "trapDecay", 40 }, { "trapOff", 220 },
            { "trapHeld", 0 }, { "noiseToCutoff", 0.2f }, { "noiseColour", -90 }, { "envelopeToSpring", 0.7f }, { "springToOut1", 0.56f }, { "springToOut2", 0.56f } } },
        { "Failing Generator", "Pin Synth effects", { { "osc1Semi", -24 }, { "osc2Semi", -24 }, { "osc2Fine", 20 }, { "osc2SquareToFilter", 1 }, { "osc3Slow", 1 },
            { "osc3Keys", 0 }, { "osc3Semi", 8 }, { "osc3SquareToLevel", 0.5f }, { "noiseToPitch2", 0.08f }, { "cutoff", 1100 }, { "resonance", 0.5f },
            { "trapAttack", 400 }, { "release", 1200 } } },
        { "Laser Harp Strike", "Pin Synth effects", { PIN_UNWIRED, { "osc1RampToFilter", 1 }, { "filterToEnvelope", 1 }, { "envelopeToOut1", 1 }, { "envelopeToOut2", 1 },
            { "trapezoidToPitch1", 0.9f }, { "trapAttack", 1 }, { "trapOn", 1 }, { "trapHeld", 0 }, { "trapDecay", 160 }, { "release", 250 }, { "cutoff", 4500 },
            { "resonance", 0.4f }, { "envelopeToSpring", 0.6f }, { "springToOut1", 0.48f }, { "springToOut2", 0.48f }, { "mode", oneNote } } },
        { "Insects At Night", "Pin Synth effects", { PIN_UNWIRED, { "osc2SquareToRingA", 1 }, { "osc1SineToRingB", 1 }, { "osc1Semi", 34 }, { "osc2Semi", 30 },
            { "osc3Slow", 1 }, { "osc3Keys", 0 }, { "osc3Semi", 18 }, { "osc3SquareToLevel", 0.7f }, { "ringToEnvelope", 1 }, { "envelopeToOut1", 1 },
            { "envelopeToOut2", 1 }, { "trapAttack", 300 }, { "release", 900 }, { "envelopeToSpring", 0.2f }, { "springToOut1", 0.16f }, { "springToOut2", 0.16f } } },
        { "Foghorn", "Pin Synth effects", { PIN_UNWIRED, { "osc1RampToFilter", 1 }, { "osc2SquareToFilter", 0.6f }, { "osc1Semi", -24 }, { "osc2Semi", -24 },
            { "osc2Fine", 16 }, { "filterToEnvelope", 1 }, { "envelopeToOut1", 1 }, { "envelopeToOut2", 1 }, { "cutoff", 350 }, { "resonance", 0.35f },
            { "trapAttack", 350 }, { "release", 1500 }, { "envelopeToSpring", 0.7f }, { "springToOut1", 0.56f }, { "springToOut2", 0.56f }, { "springTime", 0.9f },
            { "mode", oneNote } } },
        { "Crossed Lines", "Pin Synth effects", { PIN_UNWIRED, { "osc1SineToPitch2", 0.7f }, { "osc2TriangleToPitch1", 0.7f }, { "osc1SineToEnvelope", 0.7f },
            { "osc2SquareToEnvelope", 0.3f }, { "osc1Semi", 5 }, { "osc2Semi", -3 }, { "envelopeToOut1", 1 }, { "envelopeToOut2", 1 }, { "trapAttack", 30 },
            { "release", 500 }, { "envelopeToSpring", 0.3f }, { "springToOut1", 0.24f }, { "springToOut2", 0.24f }, { "mode", oneNote } } },
        { "Old Modem", "Pin Synth effects", { PIN_UNWIRED, { "osc2SquareToFilter", 1 }, { "osc2Semi", 24 }, { "osc3Slow", 1 }, { "osc3Keys", 0 }, { "osc3Semi", 22 },
            { "osc3SquareToPitch2", 0.35f }, { "noiseToFilter", 0.3f }, { "noiseToPitch2", 0.1f }, { "filterToEnvelope", 1 }, { "envelopeToOut1", 1 },
            { "envelopeToOut2", 1 }, { "cutoff", 2600 }, { "resonance", 0.4f }, { "release", 60 }, { "mode", oneNote } } },
        { "Tape Stop", "Pin Synth effects", { { "osc2Fine", 6 }, { "osc2SquareToFilter", 0.6f }, { "cutoff", 2000 }, { "trapezoidToPitch1", 0.6f },
            { "trapezoidToPitch2", 0.6f }, { "trapAttack", 1 }, { "trapOn", 300 }, { "trapDecay", 2500 }, { "trapHeld", 0 }, { "trapezoidToCutoff", 0.4f },
            { "release", 600 }, { "mode", oneNote } } },
        { "Kick And Spring", "Pin Synth effects", { PIN_UNWIRED, { "osc1SineToEnvelope", 1 }, { "osc1Semi", -24 }, { "trapezoidToPitch1", 0.7f }, { "trapAttack", 1 },
            { "trapOn", 1 }, { "trapHeld", 0 }, { "trapDecay", 130 }, { "release", 160 }, { "envelopeToOut1", 1 }, { "envelopeToOut2", 1 }, { "envelopeToSpring", 0.6f },
            { "springToOut1", 0.48f }, { "springToOut2", 0.48f }, { "springTime", 0.4f }, { "mode", oneNote }, { "keysToPitch1", 0 } } },
        { "Whispering Spring", "Pin Synth effects", { PIN_UNWIRED, { "noiseToSpring", 0.8f }, { "springToFilter", 1 }, { "filterToEnvelope", 1 }, { "envelopeToOut1", 1 },
            { "envelopeToOut2", 1 }, { "cutoff", 1200 }, { "resonance", 0.5f }, { "osc3Slow", 1 }, { "osc3Keys", 0 }, { "osc3Semi", -30 },
            { "osc3TriangleToCutoff", 0.5f }, { "trapAttack", 900 }, { "release", 2500 }, { "springTime", 0.9f } } },
        { "Haywire", "Pin Synth effects", { { "osc1RampToPitch2", 0.6f }, { "osc2SquareToPitch1", 0.4f }, { "osc2SquareToFilter", 1 }, { "osc3Slow", 1 },
            { "osc3Keys", 0 }, { "osc3Semi", -10 }, { "osc3TriangleToPitch2", 0.4f }, { "cutoff", 1800 }, { "resonance", 0.7f }, { "filterToCutoff", 0.3f },
            { "envelopeToSpring", 0.4f }, { "springToOut1", 0.32f }, { "springToOut2", 0.32f }, { "mode", oneNote }, { "release", 300 } } },

        { "Sprung Toy Piano", "Pin Synth keys", { PIN_UNWIRED, { "osc2TriangleToEnvelope", 1 }, { "osc2Semi", 24 }, { "osc2Fine", 0 }, { "osc1SineToEnvelope", 0.2f },
            { "osc1Semi", 31 }, { "envelopeToOut1", 1 }, { "envelopeToOut2", 1 }, { "trapAttack", 1 }, { "trapOn", 1 }, { "trapHeld", 0 }, { "trapDecay", 420 },
            { "release", 350 }, { "envelopeToSpring", 0.5f }, { "springToOut1", 0.4f }, { "springToOut2", 0.4f }, { "springTime", 0.3f } } },
        { "Kalimba On Pins", "Pin Synth keys", { PIN_UNWIRED, { "osc1SineToEnvelope", 1 }, { "osc2TriangleToRingA", 1 }, { "osc1SineToRingB", 1 }, { "osc2Semi", 29 },
            { "ringToEnvelope", 0.25f }, { "envelopeToOut1", 1 }, { "envelopeToOut2", 1 }, { "trapAttack", 1 }, { "trapOn", 1 }, { "trapHeld", 0 }, { "trapDecay", 650 },
            { "release", 550 }, { "osc1Semi", 12 } } },

        { "Feedback Flute", "Pin Synth leads", { PIN_UNWIRED, { "osc1SineToFilter", 1 }, { "filterToPitch1", 0.35f }, { "filterToEnvelope", 1 }, { "envelopeToOut1", 1 },
            { "envelopeToOut2", 1 }, { "osc1Semi", 12 }, { "cutoff", 1500 }, { "resonance", 0.3f }, { "noiseToFilter", 0.25f }, { "trapAttack", 50 }, { "release", 200 },
            { "mode", legato }, { "glide", 45 }, { "envelopeToSpring", 0.25f }, { "springToOut1", 0.2f }, { "springToOut2", 0.2f } } },
        { "Hard Edged Pin", "Pin Synth leads", { PIN_UNWIRED, { "osc2SquareToOut1", 0 }, { "osc2SquareToFilter", 1 }, { "osc3SquareToFilter", 0.6f }, { "osc3Semi", 0 },
            { "osc3Fine", 13 }, { "osc3Shape", 0.3f }, { "filterToEnvelope", 1 }, { "envelopeToOut1", 1 }, { "envelopeToOut2", 1 }, { "cutoff", 3500 },
            { "resonance", 0.15f }, { "trapezoidToCutoff", 0.25f }, { "trapDecay", 300 }, { "mode", oneNote }, { "glide", 15 }, { "release", 120 } } },

        { "Plucked Pins", "Pin Synth plucks", { { "osc2SquareToFilter", 0.4f }, { "osc2Fine", 9 }, { "cutoff", 700 }, { "resonance", 0.35f },
            { "trapezoidToCutoff", 0.55f }, { "trapAttack", 1 }, { "trapOn", 1 }, { "trapHeld", 0 }, { "trapDecay", 350 }, { "release", 300 },
            { "envelopeToSpring", 0.2f }, { "springToOut1", 0.16f }, { "springToOut2", 0.16f } } },
        { "Rubber Band Pin", "Pin Synth plucks", { PIN_UNWIRED, { "osc1RampToFilter", 1 }, { "filterToEnvelope", 1 }, { "envelopeToOut1", 1 }, { "envelopeToOut2", 1 },
            { "trapezoidToPitch1", 0.06f }, { "cutoff", 500 }, { "resonance", 0.55f }, { "trapezoidToCutoff", 0.5f }, { "trapAttack", 1 }, { "trapOn", 1 },
            { "trapHeld", 0 }, { "trapDecay", 260 }, { "release", 220 }, { "touchToCutoff", 0.4f } } },
        { "Stony Pluck", "Pin Synth plucks", { PIN_UNWIRED, { "osc1SineToRingA", 1 }, { "osc2TriangleToRingB", 1 }, { "osc2Semi", 7 }, { "osc2Fine", 0 },
            { "ringToFilter", 0.7f }, { "osc1SineToFilter", 0.6f }, { "filterToEnvelope", 1 }, { "envelopeToOut1", 1 }, { "envelopeToOut2", 1 }, { "cutoff", 1800 },
            { "resonance", 0.25f }, { "trapAttack", 1 }, { "trapOn", 1 }, { "trapHeld", 0 }, { "trapDecay", 300 }, { "release", 260 } } },

        { "Deep Clock", "Pin Synth bells", { PIN_UNWIRED, { "osc1SineToEnvelope", 0.7f }, { "osc2TriangleToRingA", 1 }, { "osc3TriangleToRingB", 1 }, { "osc1Semi", -12 },
            { "osc2Semi", 6 }, { "osc2Fine", 20 }, { "osc3Semi", 14 }, { "osc3Fine", 8 }, { "ringToEnvelope", 0.6f }, { "envelopeToOut1", 1 }, { "envelopeToOut2", 1 },
            { "trapAttack", 1 }, { "trapOn", 1 }, { "trapHeld", 0 }, { "trapDecay", 3500 }, { "release", 3000 }, { "envelopeToSpring", 0.55f }, { "springToOut1", 0.44f },
            { "springToOut2", 0.44f } } },

        { "Trapezoid Vowel", "Pin Synth leads", { { "osc1RampToFilter", 0.9f }, { "osc2SquareToFilter", 0.3f }, { "osc2Fine", 0 }, { "cutoff", 550 },
            { "resonance", 0.8f }, { "trapAttack", 90 }, { "trapDecay", 250 }, { "trapezoidToCutoff", 0.5f }, { "filterToCutoff", 0.1f }, { "mode", oneNote },
            { "glide", 25 }, { "release", 160 } } },

        { "Deep Cavern Drone", "Pin Synth drones", { PIN_UNWIRED, { "osc2TriangleToFilter", 1 }, { "osc2Semi", -24 }, { "osc3TriangleToFilter", 0.7f },
            { "osc3Semi", -17 }, { "osc3Fine", 5 }, { "noiseToFilter", 0.15f }, { "noiseColour", -70 }, { "filterToEnvelope", 1 }, { "envelopeToOut1", 1 },
            { "envelopeToOut2", 1 }, { "cutoff", 700 }, { "resonance", 0.5f }, { "trapAttack", 2000 }, { "release", 4500 }, { "envelopeToSpring", 0.7f },
            { "springToOut1", 0.56f }, { "springToOut2", 0.56f }, { "springTime", 0.95f } } },
    };
    #undef PIN_UNWIRED
    return sounds;
}

} // namespace ek
