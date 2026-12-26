#include "PluckedModule.h"
#include "../effects/EffectTools.h"

namespace ek
{

using tools::twoPi;

namespace
{
enum GuitarBody { steel, nylon, electric, semi };
enum BassBody { solidBass, fretless, upright };
enum Plucker { fingers, plectrum, thumb };
enum Hands { automatic, chords, lead };

struct Tuning { const char* name; int strings; int open[6]; };
constexpr Tuning guitarTunings[] {
    { "Standard", 6, { 40, 45, 50, 55, 59, 64 } }, { "Drop D", 6, { 38, 45, 50, 55, 59, 64 } }, { "Half step down", 6, { 39, 44, 49, 54, 58, 63 } },
    { "Open G", 6, { 38, 43, 50, 55, 59, 62 } }, { "DADGAD", 6, { 38, 45, 50, 55, 57, 62 } }, { "Baritone", 6, { 35, 40, 45, 50, 54, 59 } } };
constexpr Tuning bassTunings[] {
    { "Four strings", 4, { 28, 33, 38, 43, 0, 0 } }, { "Drop D", 4, { 26, 33, 38, 43, 0, 0 } }, { "Five strings", 5, { 23, 28, 33, 38, 43, 0 } }, { "Six strings", 6, { 23, 28, 33, 38, 43, 48 } } };

juce::StringArray namesOf (const Tuning* t, int n) { juce::StringArray a; for (int i = 0; i < n; ++i) a.add (t[i].name); return a; }
constexpr int numGuitarTunings = 6, numBassTunings = 4, mostFrets = 24;

float luck (int n)
{
    auto h = (juce::uint32) n * 2654435761u;
    h ^= h >> 15; h *= 2246822519u; h ^= h >> 13; h *= 3266489917u; h ^= h >> 16;
    return (float) (h >> 8) / 8388608.0f - 1.0f;
}
} // namespace

juce::StringArray PluckedModule::wayNames()
{
    return { "Plain", "Palm mute", "Dead note", "Harmonic", "Pinch harmonic", "Slide", "Strum down", "Strum up", "Muted strum" };
}

PluckedModule::PluckedModule (Kind k)
    : Module (k == Kind::guitar ? ModuleInfo { "guitar", "Modelled Guitar", "Six strings, a hand on the neck and one that plucks, worked out as you play", 0xffe3a35c, true, "Guitar" }
                                : ModuleInfo { "bass", "Modelled Bass", "Electric, fretless and upright basses, worked out as you play", 0xff8fb5e0, true, "Bass" }),
      kind (k)
{
    const auto isBass = kind == Kind::bass;
    instrument = &add (Param::choice ("instrument", "Instrument", isBass ? juce::StringArray { "Electric", "Fretless", "Upright" } : juce::StringArray { "Steel-string", "Nylon-string", "Electric", "Semi-hollow" }, 0));
    tuning = &add (Param::choice ("tuning", "Tuning", isBass ? namesOf (bassTunings, numBassTunings) : namesOf (guitarTunings, numGuitarTunings), 0));
    twelve = isBass ? nullptr : &add (Param::toggle ("twelve", "Twelve strings", false));
    capo = isBass ? nullptr : &add (Param::linear ("capo", "Capo", 0.0f, 9.0f, 0.0f, ""));
    plucker = &add (Param::choice ("plucker", "Plucked with", { "Fingers", isBass ? "Plectrum" : "Plectrum", isBass ? "Slap" : "Thumb" }, isBass ? fingers : plectrum));
    place = &add (Param::linear ("place", "Place", 3.0f, 50.0f, isBass ? 18.0f : 16.0f, "%", 1));
    hardness = &add (Param::percent ("hardness", "Hardness", 0.5f));
    ring = &add (Param::logarithmic ("ring", "Ring", 0.1f, 5.0f, 1.0f, "x"));
    bright = &add (Param::percent ("bright", "New strings", 0.6f));
    stiffness = &add (Param::percent ("stiffness", "Stiffness", 0.35f));
    buzz = &add (Param::percent ("buzz", "Fret buzz", 0.1f));
    noises = &add (Param::percent ("noises", "Hand noises", 0.3f));
    pickup = &add (Param::choice ("pickup", "Pickup", isBass ? juce::StringArray { "Neck", "Both", "Bridge" } : juce::StringArray { "Neck", "Neck + middle", "Middle", "Middle + bridge", "Bridge" }, isBass ? 0 : 1));
    humbucker = &add (Param::toggle ("humbucker", "Humbucker", isBass));
    pickupTone = &add (Param::percent ("tone", "Tone", isBass ? 0.7f : 0.9f));
    wood = &add (Param::percent ("wood", "Body", 0.6f));
    mute = &add (Param::percent ("mute", "Palm mute", 0.0f));

    hands = &add (Param::choice ("hands", "Play", { "Automatic", "Chords", "One string" }, automatic));
    joins = &add (Param::choice ("joins", "Joined notes", { "Hammer-on", "Slide", "By touch" }, 0));
    slideMs = &add (Param::logarithmic ("slideMs", "Slide time", 10.0f, 800.0f, 90.0f, "ms"));
    strum = &add (Param::choice ("strum", "Strum", { "Off", "Down", "Up", "In turn", "By touch" }, 0));
    strumMs = &add (Param::logarithmic ("strumMs", "Strum time", 4.0f, 400.0f, 45.0f, "ms"));
    softly = &add (Param::choice ("softly", "Played softly", { "Plain", "Palm mute", "Dead note" }, 0));
    strongly = &add (Param::choice ("strongly", "Played hard", { "Plain", "Pinch harmonic", "Slide into it", "Pop" }, 0));
    juce::StringArray places { "Off" };
    for (int c = 12; c <= 108; c += 12) places.add ("From " + juce::MidiMessage::getMidiNoteName (c, true, true, 4));
    switches = &add (Param::choice ("switches", "Key switches", places, 0));
    latches = &add (Param::toggle ("latches", "They stay on", false));
    bendRange = &add (Param::linear ("bendRange", "Bend", 0.0f, 12.0f, 2.0f, "st"));
    wheelTo = &add (Param::choice ("wheelTo", "Mod wheel", { "Vibrato", "Palm mute", "Whammy bar" }, 0));
    vibratoRate = &add (Param::logarithmic ("vibratoRate", "Vibrato", 2.0f, 9.0f, 5.0f, "Hz"));
    release = &add (Param::logarithmic ("release", "Release", 10.0f, 5000.0f, 70.0f, "ms"));
    volume = &add (Param::linear ("volume", "Volume", -24.0f, 12.0f, 0.0f, "dB", 1));
    for (auto& f : shownFret) f = -1;
    for (auto& l : shownLoud) l = 0.0f;
    setUp();
}

std::vector<Page> PluckedModule::panel()
{
    Graph g;
    g.type = Graph::Type::picture;
    g.live = true;
    g.watched = { "instrument", "tuning" };
    if (capo != nullptr) g.watched.add ("capo");
    g.picture = [this] (juce::Graphics& to, juce::Rectangle<float> r)
    {
        // The neck, as the player sees it, with a finger wherever a string is held
        r = r.reduced (12.0f, 3.0f);
        const auto& t = kind == Kind::bass ? bassTunings[juce::jlimit (0, numBassTunings - 1, tuning->choiceIndex())] : guitarTunings[juce::jlimit (0, numGuitarTunings - 1, tuning->choiceIndex())];
        const auto accentColour = juce::Colour (info.accent);
        const auto neck = r.withTrimmedLeft (26.0f);
        const auto fretX = [&] (float f) { return neck.getX() + neck.getWidth() * (1.0f - std::pow (2.0f, -f / 12.0f)) / 0.75f; };
        const auto row = r.getHeight() / (float) t.strings;
        to.setColour (juce::Colours::white.withAlpha (0.06f));
        to.fillRect (neck);
        for (int f = 0; f <= mostFrets; ++f)
        {
            to.setColour (juce::Colours::white.withAlpha (f == 0 ? 0.6f : kind == Kind::bass && instrument->choiceIndex() != solidBass ? 0.06f : 0.2f));
            to.fillRect (fretX ((float) f), neck.getY(), f == 0 ? 3.0f : 1.0f, neck.getHeight());
        }
        const auto clamp = capoFret();
        if (clamp > 0)
        {
            to.setColour (accentColour.withAlpha (0.8f));
            to.fillRoundedRectangle (fretX ((float) clamp) - 7.0f, neck.getY(), 6.0f, neck.getHeight(), 3.0f);
        }
        to.setColour (juce::Colours::white.withAlpha (0.12f));
        for (int f : { 3, 5, 7, 9, 15, 17, 19, 21 }) to.fillEllipse (juce::Rectangle<float> (7, 7).withCentre ({ 0.5f * (fretX ((float) f) + fretX ((float) f - 1.0f)), neck.getCentreY() }));
        for (int d : { -1, 1 }) to.fillEllipse (juce::Rectangle<float> (7, 7).withCentre ({ 0.5f * (fretX (12.0f) + fretX (11.0f)), neck.getCentreY() + (float) d * neck.getHeight() * 0.22f }));
        to.setFont (juce::FontOptions (juce::jmin (13.0f, row * 1.4f)));
        for (int s = 0; s < t.strings; ++s)
        {
            const auto y = r.getBottom() - row * ((float) s + 0.5f);
            const auto lit = juce::jlimit (0.0f, 1.0f, 1.0f + 0.3f * std::log10 (shownLoud[(size_t) s].load (std::memory_order_relaxed) + 1.0e-6f));
            to.setColour (accentColour.withAlpha (0.35f + 0.65f * lit));
            to.fillRect (neck.getX(), y - 0.5f, neck.getWidth(), 1.0f + 0.4f * (float) (t.strings - s));
            to.setColour (juce::Colours::white.withAlpha (0.55f));
            to.drawText (juce::MidiMessage::getMidiNoteName (t.open[s] + clamp, true, false, 4), juce::Rectangle<float> (r.getX(), y - 9.0f, 22.0f, 18.0f), juce::Justification::centredLeft);
            const auto f = shownFret[(size_t) s].load (std::memory_order_relaxed);
            if (f > 0 && f + clamp <= mostFrets)
            {
                to.setColour (accentColour);
                to.fillEllipse (juce::Rectangle<float> (12, 12).withCentre ({ 0.5f * (fretX ((float) (f + clamp)) + fretX ((float) (f + clamp) - 1.0f)), y }));
            }
        }
    };
    std::vector<Control> first { { "instrument", "" }, { "tuning", "Tuning" } };
    if (twelve != nullptr) { first.push_back ({ "twelve", "Twelve strings" }); first.push_back ({ "capo", "Capo" }); }

    // Which key does what, in words, for the place that is chosen
    Graph keys;
    keys.type = Graph::Type::picture;
    keys.watched = { "switches" };
    keys.picture = [this] (juce::Graphics& to, juce::Rectangle<float> r)
    {
        r = r.reduced (8.0f, 4.0f);
        const auto at = switches->choiceIndex();
        to.setFont (juce::FontOptions (14.0f));
        to.setColour (juce::Colours::white.withAlpha (0.55f));
        if (at == 0) { to.drawFittedText ("Off: every key plays a note. Choose where they are, so that they are clear of what you play: another end of the keyboard, or another keyboard.", r.toNearestInt(), juce::Justification::centred, 3); return; }
        const auto names = wayNames();
        const auto w = r.getWidth() / (float) numWays;
        for (int i = 0; i < numWays; ++i)
        {
            const auto cell = juce::Rectangle<float> (r.getX() + w * (float) i, r.getY(), w, r.getHeight()).reduced (2.0f);
            to.setColour (juce::Colour (info.accent).withAlpha (0.14f));
            to.fillRoundedRectangle (cell, 4.0f);
            to.setColour (juce::Colours::white.withAlpha (0.85f));
            to.drawFittedText (juce::MidiMessage::getMidiNoteName (12 * at + i, true, true, 4) + "\n" + names[i], cell.toNearestInt().reduced (3), juce::Justification::centred, 3, 0.7f);
        }
    };
    return { { info.brief, {
                 { { "Instrument", 1.0f, { first } } },
                 { { "Plucking", 1.0f, { { { "plucker", "" }, { "place", "Place" }, { "hardness", "Hardness" }, { "mute", "Palm mute" } } } },
                   { "Strings", 1.0f, { { { "ring", "Ring" }, { "bright", "New strings" }, { "stiffness", "Stiffness" }, { "buzz", "Buzz" } } } } },
                 { { kind == Kind::bass ? "Pickups, but for the upright" : "Pickups, for the electrics", 1.2f, { { { "pickup", "" }, { "humbucker", "Humbucker" }, { "tone", "Tone" } } } },
                   { "Output", 0.8f, { { { "wood", "Body" }, { "noises", "Noises" }, { "volume", "Volume" } } } } } } },
             { "Playing", {
                 { { "Notes", 1.0f, { { { "hands", "Play" }, { "release", "Release" } }, { { "joins", "Joined notes" }, { "slideMs", "Slide" } } } },
                   { "Strumming", 1.0f, { { { "strum", "Strum" }, { "strumMs", "Time" } }, { { "softly", "Softly" }, { "strongly", "Hard" } } } } },
                 { { "The neck, and the hand on it", 1.0f, { { { "bendRange", "Bend" }, { "wheelTo", "Wheel" }, { "vibratoRate", "Vibrato" } } }, g } } } },
             { "Key switches", { { { "Keys that change how the others are played", 1.0f, { { { "switches", "Where" }, { "latches", "They stay on" } } }, keys } } } } };
}

//==============================================================================
float PluckedModule::random() { seed = seed * 1664525u + 1013904223u; return (float) (seed >> 8) / 8388608.0f - 1.0f; }

int PluckedModule::stringsUsed() const { return used; }
bool PluckedModule::isBusy() const noexcept { return busy.load (std::memory_order_relaxed) > 0; }

void PluckedModule::Wire::clear()
{
    std::fill (wave.begin(), wave.end(), 0.0f);
    low = 0.0f;
    for (auto& a : ap) a = 0.0f;
}

void PluckedModule::setUp()
{
    const auto want = tuning->choiceIndex(), clamp = capoFret();
    if (want == tuned && clamp == clamped) return;
    tuned = want;
    clamped = clamp; // it shortens every string alike, so "open" is from there up
    const auto& t = kind == Kind::bass ? bassTunings[juce::jlimit (0, numBassTunings - 1, want)] : guitarTunings[juce::jlimit (0, numGuitarTunings - 1, want)];
    used = t.strings;
    for (int i = 0; i < numStrings; ++i) strings[(size_t) i].open = i < used ? t.open[i] + clamp : 0;
}

void PluckedModule::prepareToPlay (double sr, int)
{
    rate = (float) sr;
    const auto lowestHz = kind == Kind::bass ? 18.0f : 36.0f;
    const auto length = (size_t) juce::nextPowerOfTwo ((int) (rate / lowestHz) + 16);
    for (auto& s : strings)
    {
        for (int c = 0; c < courses; ++c)
        {
            s.wire[c].wave.assign (length, 0.0f);
            s.wire[c].mask = (int) length - 1;
        }
        s.plucked.assign (length, 0.0f);
    }
    loud.reset (sr, 0.03); loud.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (volume->natural()));
    woody.reset (sr, 0.03); woody.setCurrentAndTargetValue (wood->get());
    bodyFor = toneWas = -1.0f;
    bend = wheel = press = 0.0f;
    pedal = false;
    tuned = -1;
    setUp();
    reset();
}

void PluckedModule::reset()
{
    seed = 5;
    lfo = 0.0f;
    strokeUp = false;
    for (auto& s : strings)
    {
        if (s.plucked.empty()) continue;
        if (s.sounding) { for (auto& w : s.wire) w.clear(); std::fill (s.plucked.begin(), s.plucked.end(), 0.0f); }
        s.sounding = s.down = s.held = false;
        s.key = s.before = s.fret = -1;
        s.pluck = s.pluckLow = s.squeak = 0.0f;
        s.pulses = s.pulseIn = 0;
        s.damp = s.dampGoal = 1.0f;
    }
    for (auto& m : body) m.x = m.y = 0.0f;
    for (auto& c : coil) c = 0.0f;
    lowCut[0] = lowCut[1] = airLow = chest = 0.0f;
    heldKeys.fill (0.0f);
    numHeld = numWaiting = 0;
    chordAt = -1;
    wayNow = latched = normal;
    hand = 0;
    for (auto& f : shownFret) f = -1;
    for (auto& l : shownLoud) l = 0.0f;
    busy = 0;
}

/** The coefficient of the filters that let high partials round sooner than low ones, as in a stiff wire: partial n is
    then at n f (1 + B n^2)^0.5. B is about what it was in recordings with the knob where it starts. Found by halving,
    at a partial in the middle of those that matter. */
float PluckedModule::stiffFor (float hz) const
{
    const auto type = instrument->choiceIndex();
    const auto isBass = kind == Kind::bass;
    const auto much = stiffness->get() / 0.35f;
    const auto b = (isBass ? (type == upright ? 5.0e-5f : 1.1e-4f) : type == nylon ? 7.0e-5f : 1.8e-4f) * much * much * std::exp2 (juce::jmax (0.0f, hz / 330.0f - 1.0f));
    const auto period = rate / hz;
    const auto n = juce::jlimit (3.0f, 20.0f, 3500.0f / hz);
    const auto at = twoPi * juce::jmin (0.35f, n / period), first = twoPi / period;
    const auto wanted = period * 0.5f * b * (n * n - 1.0f); // samples by which the higher one is early
    const auto takes = [] (float a, float w) { const auto z = std::polar (1.0f, -w); return -std::arg ((a + z) / (1.0f + a * z)) / w; };
    auto low = 0.0f, high = juce::jmin (0.94f, 1.0f - 2.0f / (1.0f + 0.35f * period / (float) bends)); // the wire has to stay long enough
    if (high <= 0.0f) return 0.0f;
    for (int i = 0; i < 12; ++i)
    {
        const auto a = 0.5f * (low + high);
        ((float) bends * (takes (-a, first) - takes (-a, at)) < wanted ? low : high) = a;
    }
    return -low;
}

/** Works out what a round trip loses, and how long the wire has to be for the note to be in tune after that.
    The times are those of recordings (tools/pluck/strings.py): the lowest partials last the longest, and from a corner
    up all of them die away about as fast. A string also swings across the way it was plucked: a tenth as much and
    less, but it is that which is heard at the end, as the body takes less from it. That is the second wire, unless
    there are twelve strings. */
void PluckedModule::tuneWire (String& s, int course, bool jump)
{
    auto& w = s.wire[course];
    const auto which = (int) (&s - strings.data());
    const auto type = instrument->choiceIndex();
    const auto isBass = kind == Kind::bass, isNylon = ! isBass && type == nylon, isUpright = isBass && type == upright, isAcoustic = isBass ? isUpright : type <= nylon;
    const auto isPair = twelve != nullptr && twelve->isOn(), isAcross = course == 1 && ! isPair;
    const auto octave = isPair && course == 1 && which < 4 ? 12.0f : 0.0f, off = isAcross ? 0.4f : course == 1 ? 6.0f + 2.0f * luck (which) : 0.0f; // cents
    const auto note = s.noteWas + octave + off / 100.0f;
    const auto hz = 440.0f * std::pow (2.0f, (note - 69.0f) / 12.0f);
    const auto period = juce::jlimit (4.0f, (float) w.mask - 6.0f, rate / hz);

    // Seconds to die away by 60 dB: the lowest partials, and those above the corner
    struct Dies { float whole, from, octaves, high, corner; };
    const auto isWound = note < (type == nylon ? 55.0f : 58.0f);
    const auto dies = isBass ? (isUpright ? Dies { 2.6f, 33.0f, 40.0f / 12.0f, 0.6f, 500.0f } : type == fretless ? Dies { 7.0f, 50.0f, 1.5f, 0.9f, 500.0f } : Dies { 11.0f, 55.0f, 1.2f, 1.3f, 600.0f })
                    : isNylon ? Dies { 6.0f, 40.0f, 2.0f, 0.45f, 3000.0f }
                    : type == steel ? Dies { 7.5f, 50.0f, 2.2f, 0.8f, 1200.0f }
                    : type == semi ? Dies { 7.5f, 60.0f, 14.0f / 12.0f, 0.62f, isWound ? 700.0f : 1500.0f }
                                   : Dies { 9.0f, 62.0f, 14.0f / 12.0f, 0.7f, isWound ? 700.0f : 1500.0f };
    const auto blend = [] (float from, float to, float amount) { return from * std::pow (to / from, amount); };
    const auto rises = (note - dies.from) / 12.0f / dies.octaves; // electric strings and basses last as long up to there
    const auto isEven = isBass ? ! isUpright : type >= electric;
    const auto longer = ring->natural() * (isAcross ? (isAcoustic ? 2.2f : 3.5f) : 1.0f);
    auto whole = dies.whole * std::exp2 (-(isEven ? juce::jmax (0.0f, rises) : rises)) * longer;
    auto high = dies.high * std::exp2 (-0.25f * juce::jmax (0.0f, rises)) * ring->natural() * (isAcross ? 2.5f : 1.0f) * std::pow (6.0f, bright->get() - 0.6f);
    high = 1.0f / juce::jmax (1.0f / 60.0f, 1.0f / high - 1.0f / whole); // both take their part
    auto corner = dies.corner * std::pow (3.0f, bright->get() - 0.6f);
    const auto damp = std::sqrt (juce::jlimit (0.0f, 1.0f, s.dampWas));
    whole = blend (whole, juce::jmin (whole, isBass ? 0.09f : 0.05f), damp);
    high = blend (high, juce::jmin (high, 0.01f), damp);

    const auto turn = twoPi / period;
    w.loses = 1.0f - std::exp (-6.9f * period / rate / high);
    w.dull = std::exp (-twoPi * juce::jlimit (0.7f * hz, 0.4f * rate, corner) / rate);
    if (jump) w.stiff = stiffFor (hz); // not while it sounds, or it would click

    using C = std::complex<float>;
    const auto z = std::polar (1.0f, -turn);
    const auto filter = 1.0f - w.loses * (1.0f - (1.0f - w.dull) / (C (1.0f) - w.dull * z));
    const auto pass = (w.stiff + z) / (C (1.0f) + w.stiff * z);
    w.keep = juce::jmin (0.99995f, std::exp (-6.9f * period / rate / whole) / std::abs (filter));
    w.goal = juce::jmax (3.0f, period + (std::arg (filter) + (float) bends * std::arg (pass)) / turn);
    if (jump) w.delay = w.goal;
}

void PluckedModule::retune (String& s)
{
    const auto isSmooth = kind == Kind::bass && instrument->choiceIndex() != solidBass;
    // Sliding over frets goes in steps; where there are none, it doesn't
    const auto fretted = isSmooth || s.pace >= 1.0f ? s.note : std::round (s.note);
    const auto shake = std::sin (twoPi * lfo) * ((wheelTo->choiceIndex() == 0 ? wheel : 0.0f) * 0.55f + press * 0.4f);
    const auto dive = wheelTo->choiceIndex() == 2 ? -12.0f * wheel : 0.0f;
    const auto want = fretted + s.tight + shake + dive + bend * bendRange->natural();
    if (std::abs (want - s.noteWas) > 1.0e-4f || std::abs (s.damp - s.dampWas) > 1.0e-3f)
    {
        s.noteWas = want;
        s.dampWas = s.damp;
        for (int c = 0; c < courses; ++c) tuneWire (s, c, false);
    }
}

int PluckedModule::stringFor (int key) const
{
    auto best = 0;
    auto least = 1.0e9f;
    for (int i = 0; i < used; ++i)
    {
        const auto& s = strings[(size_t) i];
        const auto fret = key - s.open;
        if (fret < 0 && i > 0) continue; // only the lowest is slackened for what is below it
        auto cost = fret <= 0 ? 0.5f : std::abs ((float) fret - ((float) hand + 1.5f));
        if (fret > mostFrets) cost += 200.0f + (float) fret;
        if (s.down || s.held) cost += 60.0f;
        else if (s.sounding) cost += 1.5f;
        if (s.key == key && s.sounding) cost = -1.0f; // the same note again is on the same string
        if (cost < least) { least = cost; best = i; }
    }
    return best;
}

void PluckedModule::later (int string, int fret, int key, float velocity, int way, double ms)
{
    if (numWaiting >= (int) queue.size()) return;
    queue[(size_t) numWaiting++] = { string, fret, key, velocity, way, clockNow + (juce::int64) (ms * 0.001 * rate) };
}

void PluckedModule::play (int i, int fret, int key, float velocity, int way)
{
    auto& s = strings[(size_t) i];
    const auto isBass = kind == Kind::bass;
    const auto type = instrument->choiceIndex(), with = plucker->choiceIndex();
    const auto isAcoustic = isBass ? type == upright : type <= nylon;
    const auto wasSounding = s.sounding;
    auto pops = isBass && with == thumb && velocity > 0.8f;
    auto slidesIn = false;
    if (way == normal)
    {
        if (velocity < 0.36f && softly->choiceIndex() > 0) way = softly->choiceIndex() == 1 ? palmMute : dead;
        if (velocity > 0.87f)
        {
            if (strongly->choiceIndex() == 1) way = pinch;
            if (strongly->choiceIndex() == 2) slidesIn = true;
            if (strongly->choiceIndex() == 3) pops = true;
        }
    }
    if (way == slide) { slidesIn = true; way = normal; }

    // The hand moves along the neck, and is heard doing it on the wound strings
    if (fret > 0)
    {
        const auto was = hand;
        if (fret < hand) hand = fret;
        if (fret > hand + 3) hand = fret - 3;
        const auto moved = std::abs (hand - was);
        if (moved > 2 && i < (isBass ? 6 : 4) && wasSounding && noises->get() > 0.0f && ! (isBass && type != solidBass))
        {
            s.squeak = 0.05f * noises->get() * juce::jmin (1.0f, (float) moved / 7.0f) * (isAcoustic ? 1.0f : 0.4f);
            s.squeakTone = 1.0f - std::exp (-twoPi * (1400.0f + 220.0f * (float) moved) / rate);
        }
    }

    s.fret = fret; s.key = key; s.before = -1;
    s.way = way;
    s.down = true; s.held = false; s.sounding = true;
    s.since = clockNow;
    s.to = (float) (s.open + fret);
    s.note = slidesIn ? s.to - (fret >= 3 ? 2.0f : 1.0f) : s.to;
    s.pace = slidesIn ? 2.0f / (slideMs->natural() * 0.001f * rate) : 1.0f;
    s.tight = 0.1f * velocity * velocity * (isBass ? 0.7f : 1.0f);
    const auto muted = juce::jmax (mute->get(), wheelTo->choiceIndex() == 1 ? wheel : 0.0f);
    s.damp = s.dampGoal = way == dead || way == mutedStroke ? 0.94f : juce::jmax (muted, way == palmMute ? 0.55f : 0.0f) * 0.8f;
    s.noteWas = s.note + s.tight; s.dampWas = s.damp;
    if (! wasSounding) { for (auto& w : s.wire) w.clear(); std::fill (s.plucked.begin(), s.plucked.end(), 0.0f); s.pluckLow = 0.0f; }
    for (int c = 0; c < courses; ++c) tuneWire (s, c, true);

    // What plucks it: how long it touches, how sharp it is, and how much noise it makes
    const auto hard = hardness->get();
    const auto feel = 0.35f + 0.65f * velocity;
    auto seconds = with == plectrum ? 0.0004f : with == thumb && ! isBass ? 0.0018f : 0.0011f;
    auto cutoff = (with == plectrum ? 3200.0f : with == thumb && ! isBass ? 700.0f : 1300.0f) * std::pow (6.0f, hard - 0.5f) * std::pow (feel, 1.3f) * 1.05f;
    s.noise = with == plectrum ? 0.35f : 0.12f;
    auto size = 1.0f;
    const auto slaps = isBass && with == thumb && ! pops;
    if (slaps) { seconds = 0.0009f; cutoff *= 2.6f; size = 1.25f; }
    if (pops) { seconds = 0.00035f; cutoff *= 4.0f; size = 1.2f; }
    // From recordings: nails and strings of gut are quicker than they feel, a finger on an upright is slower
    const auto isNylon = ! isBass && type == nylon;
    if (with == fingers && isNylon) { seconds *= 0.5f; cutoff *= 2.0f; }
    else if (isBass && type == upright) { seconds *= 1.5f; cutoff *= 0.55f; }
    else if (isBass) { seconds *= 0.3f; cutoff *= with == fingers ? 3.2f : with == plectrum ? 2.6f : 3.0f; }
    else if (! isBass && with == plectrum && type >= electric) cutoff *= 0.75f;
    seconds *= std::pow (0.4f, hard - 0.5f);
    s.pluck = 1.0f;
    s.pluckStep = 1.0f / juce::jmax (4.0f, seconds * rate);
    s.pluckSoft = 1.0f - std::exp (-twoPi * juce::jmin (cutoff, 0.4f * rate) / rate);
    // As loud at any sample rate, where a pluck goes into the string in more or fewer pieces (it was set by ear at 48 kHz),
    const auto perSample = rate / 48000.0f;
    // for a slow pluck as for a quick one, and for a low string as for a high one
    const auto evens = std::pow (juce::jlimit (0.2f, 5.0f, 1300.0f / cutoff), 0.55f);
    s.pluckSize = size * std::pow (velocity, 1.35f) * s.pluckStep * perSample * 26.0f * evens * std::sqrt (440.0f / (440.0f * std::pow (2.0f, (s.to - 69.0f) / 12.0f))) * 0.5f;
    s.bite = slaps ? 0.75f : pops ? 0.95f : 0.0f;

    const auto spot = slaps ? 0.42f : pops ? 0.12f : juce::jlimit (0.02f, 0.5f, place->natural() * 0.01f * std::pow (2.0f, (float) juce::jmax (0, fret) / 24.0f));
    for (int c = 0; c < courses; ++c) s.wire[c].comb = juce::jlimit (1, (int) s.plucked.size() - 2, (int) (spot * s.wire[c].delay));

    s.pulses = 1; s.pulseGap = 0;
    if (way == harmonic || way == pinch)
    {
        // As many pushes in a turn as the harmonic's number leave only that and its multiples
        s.pulses = way == harmonic ? 2 : 4;
        s.pulseGap = (int) (s.wire[0].delay / (float) s.pulses);
        s.pluckSize *= way == harmonic ? 0.75f : 0.6f;
        if (way == harmonic) for (int c = 0; c < courses; ++c) s.wire[c].comb = juce::jmax (1, (int) (0.13f * s.wire[c].delay));
        s.noise = way == pinch ? 0.6f : 0.05f;
    }
    // Touched before it is plucked again
    s.choking = wasSounding;
    s.pulseIn = wasSounding ? (int) (0.0025f * rate) : 0;
    s.quiet = 0;
    s.peak = 0.0f;
}

void PluckedModule::join (String& s, int fret, int key, float velocity, bool slides)
{
    const auto goesUp = fret > s.fret;
    s.before = s.key == key ? -1 : s.key;
    s.key = key; s.fret = fret;
    s.to = (float) (s.open + fret);
    s.down = true; s.held = false;
    s.quiet = 0;
    if (slides)
    {
        s.pace = juce::jmax (0.5f, std::abs (s.to - s.note)) / (slideMs->natural() * 0.001f * rate);
        if (kind == Kind::guitar || instrument->choiceIndex() == solidBass) { s.squeak = juce::jmax (s.squeak, 0.012f * noises->get()); s.squeakTone = 0.25f; }
        return;
    }
    s.note = s.to; s.pace = 1.0f;
    const auto perSample = rate / 48000.0f; // as in strike()
    // A finger coming down is a small blow; one going away plucks a little
    s.pluck = 1.0f;
    s.pluckStep = 1.0f / juce::jmax (4.0f, 0.0007f * rate);
    s.pluckSoft = 1.0f - std::exp (-twoPi * (goesUp ? 1700.0f : 2300.0f) / rate);
    s.pluckSize = (goesUp ? 0.45f : 0.7f) * std::pow (velocity, 1.2f) * s.pluckStep * perSample * 9.0f * std::pow (2.0f, -(s.to - 69.0f) / 24.0f);
    s.noise = 0.1f;
    s.pulses = 1; s.pulseIn = 0; s.choking = false;
    if (fret > 0) hand = juce::jlimit (juce::jmax (0, fret - 3), fret, hand);
}

void PluckedModule::letGo (String& s)
{
    s.held = false;
    s.fret = -1;
    s.dampGoal = 1.0f;
    if (noises->get() > 0.0f && s.sounding) { s.squeak = juce::jmax (s.squeak, 0.004f * noises->get()); s.squeakTone = 0.3f; }
}

int PluckedModule::switchFor (int key) const
{
    const auto at = switches->choiceIndex();
    return at > 0 && key >= 12 * at && key < 12 * at + numWays ? key - 12 * at : -1;
}

/** The keys that are down, on as many strings as a hand can hold them on, one after another. */
void PluckedModule::strumNow (bool up, bool muted, float velocity)
{
    auto lowest = -1, highest = -1, count = 0, kinds = 0;
    std::array<bool, 12> wanted {};
    for (int k = 0; k < 128; ++k)
        if (heldKeys[(size_t) k] > 0.0f)
        {
            if (lowest < 0) lowest = k;
            highest = k;
            ++count;
            if (! wanted[(size_t) (k % 12)]) ++kinds;
            wanted[(size_t) (k % 12)] = true;
        }
    constexpr auto unplayed = -1000;
    std::array<int, numStrings> frets; frets.fill (unplayed);
    if (count == 0)
    {
        if (! muted) return;
        for (int i = 0; i < used; ++i) frets[(size_t) i] = 0; // a hand laid over the strings
    }
    else if (kinds < 3)
    {
        // One or two notes: as they are
        for (int k = 127, i = used - 1; k >= 0 && i >= 0; --k)
            if (heldKeys[(size_t) k] > 0.0f)
            {
                while (i > 0 && k < strings[(size_t) i].open) --i;
                frets[(size_t) i] = k - strings[(size_t) i].open; // below 0 only on the lowest, which is slackened for it
                --i;
            }
    }
    else
    {
        auto best = -1.0e9f;
        for (int base = 0; base <= 12; ++base)
        {
            std::array<int, numStrings> f; f.fill (unplayed);
            std::array<bool, 12> got {};
            auto begun = false;
            auto score = -0.35f * (float) base;
            auto top = 0;
            for (int i = 0; i < used; ++i)
            {
                const auto open = strings[(size_t) i].open;
                auto found = -1;
                if (base <= 3 && wanted[(size_t) (open % 12)]) found = 0;
                for (int x = juce::jmax (1, base); x <= juce::jmax (1, base) + 3 && found != 0; ++x)
                    if (found < 0 && wanted[(size_t) ((open + x) % 12)] && (begun || (open + x) % 12 == lowest % 12)) found = x;
                if (! begun && found >= 0 && (open + found) % 12 != lowest % 12) found = -1; // nothing below the bass note
                if (found < 0) { if (begun) score -= 4.0f; continue; }
                begun = true;
                f[(size_t) i] = found;
                got[(size_t) ((open + found) % 12)] = true;
                top = open + found;
                score += 1.0f;
            }
            for (int p = 0; p < 12; ++p) if (wanted[(size_t) p] && ! got[(size_t) p]) score -= 5.0f;
            score -= 0.12f * (float) std::abs (top - highest);
            if (score > best) { best = score; frets = f; }
        }
    }

    auto many = 0;
    for (auto f : frets) many += f != unplayed ? 1 : 0;
    const auto step = many > 1 ? strumMs->natural() / (float) (many - 1) : 0.0f;
    numWaiting = 0;
    auto nth = 0;
    for (int n = 0; n < used; ++n)
    {
        const auto i = up ? used - 1 - n : n;
        if (frets[(size_t) i] == unplayed) continue;
        if (up && nth >= 5) break; // coming back up, the lowest is often missed
        const auto v = juce::jlimit (0.02f, 1.0f, velocity * (0.93f + 0.07f * random()) * (up ? 1.0f - 0.05f * (float) nth : 0.92f + 0.02f * (float) nth));
        later (i, frets[(size_t) i], chordKey, v, muted ? mutedStroke : wayNow <= harmonic ? wayNow : normal, (double) step * nth * (1.0 + 0.08 * random()));
        ++nth;
    }
    busy.store (juce::jmax (1, busy.load()), std::memory_order_relaxed);
}

void PluckedModule::noteOn (int key, float velocity)
{
    if (const auto way = switchFor (key); way >= 0)
    {
        if (way >= downStroke) { strumNow (way == upStroke, way == mutedStroke, velocity); return; }
        wayNow = way;
        if (latches->isOn()) latched = way;
        return;
    }
    const auto downBefore = numHeld;
    if (heldKeys[(size_t) key] <= 0.0f) ++numHeld;
    heldKeys[(size_t) key] = juce::jmax (0.01f, velocity);
    lastVelocity = velocity;

    if (strum->choiceIndex() > 0)
    {
        if (chordAt < 0) chordAt = clockNow; // the others of the chord are about to come
        return;
    }

    // Onto a string that sounds already, without plucking it again
    const auto how = hands->choiceIndex();
    if (how != chords && downBefore > 0)
    {
        String* on = nullptr;
        for (int i = 0; i < used; ++i) { auto& s = strings[(size_t) i]; if (s.sounding && s.down && s.key >= 0 && (on == nullptr || s.since > on->since)) on = &s; }
        if (on != nullptr)
        {
            const auto apart = std::abs (key - on->key), fret = key - on->open;
            const auto may = how == lead ? fret >= 0 && fret <= mostFrets && apart <= 12
                                         : downBefore == 1 && apart <= 4 && fret >= 0 && fret <= mostFrets && clockNow - on->since > (juce::int64) (0.08f * rate);
            if (may)
            {
                const auto slides = wayNow == slide || joins->choiceIndex() == 1 || (joins->choiceIndex() == 2 && velocity > 0.7f);
                on->since = clockNow;
                join (*on, fret, key, velocity, slides);
                return;
            }
            if (how == lead) { on->down = false; letGo (*on); }
        }
    }
    const auto i = stringFor (key);
    play (i, key - strings[(size_t) i].open, key, velocity, wayNow);
}

void PluckedModule::noteOff (int key)
{
    if (const auto way = switchFor (key); way >= 0)
    {
        if (way < downStroke && ! latches->isOn() && wayNow == way) wayNow = latched = normal;
        return;
    }
    if (heldKeys[(size_t) key] > 0.0f) { heldKeys[(size_t) key] = 0.0f; numHeld = juce::jmax (0, numHeld - 1); }
    for (int i = 0; i < used; ++i)
    {
        auto& s = strings[(size_t) i];
        if (! s.down) continue;
        if (s.key == chordKey) { if (numHeld > 0) continue; }
        else if (s.key != key) { if (s.before == key) s.before = -1; continue; }
        else if (s.before >= 0 && heldKeys[(size_t) s.before] > 0.0f)
        {
            // Pulled off, back to the key that is still down
            const auto back = s.before;
            join (s, back - s.open, back, lastVelocity, joins->choiceIndex() == 1);
            s.before = -1;
            continue;
        }
        s.down = false;
        if (pedal) s.held = true; else letGo (s);
    }
}

void PluckedModule::handle (const juce::MidiMessage& m)
{
    if (m.isNoteOn()) noteOn (m.getNoteNumber(), m.getFloatVelocity());
    else if (m.isNoteOff()) noteOff (m.getNoteNumber());
    else if (m.isControllerOfType (64))
    {
        pedal = m.getControllerValue() >= 64;
        if (! pedal) for (auto& s : strings) if (s.held) letGo (s);
    }
    else if (m.isControllerOfType (1)) wheel = (float) m.getControllerValue() / 127.0f;
    else if (m.isPitchWheel()) bend = (float) (m.getPitchWheelValue() - 8192) / 8192.0f;
    else if (m.isChannelPressure()) press = (float) m.getChannelPressureValue() / 127.0f;
    else if (m.isAllNotesOff())
    {
        heldKeys.fill (0.0f); numHeld = numWaiting = 0; chordAt = -1; wayNow = latched;
        for (auto& s : strings) if (s.down || s.held) { s.down = false; letGo (s); }
    }
    else if (m.isAllSoundOff()) { pedal = false; reset(); }
}

void PluckedModule::run (String& s, float* out, int n)
{
    const auto isBass = kind == Kind::bass;
    const auto type = instrument->choiceIndex();
    const auto isAcoustic = isBass ? type == upright : type <= nylon;
    const auto isSmooth = isBass && type != solidBass;

    // Where the note is going, how firmly it is damped, and how sharp it still is
    if (s.note != s.to)
    {
        const auto by = s.pace * (float) n;
        s.note = std::abs (s.to - s.note) <= by ? s.to : s.note + (s.to > s.note ? by : -by);
        if (s.note == s.to) s.pace = 1.0f;
    }
    s.damp += (s.dampGoal - s.damp) * (1.0f - std::exp (-(float) n / (release->natural() * 0.001f * rate)));
    if (std::abs (s.dampGoal - s.damp) < 2.0e-3f) s.damp = s.dampGoal;
    s.tight *= std::exp (-(float) n / (0.12f * rate));
    if (s.tight < 1.0e-4f) s.tight = 0.0f;
    if (std::abs (s.noteWas) > 0.0f) retune (s);

    // The pickups, as far from the bridge as they are on the body, whatever the finger makes of the length
    struct Tap { float at, gain; };
    Tap taps[4]; int numTaps = 0;
    if (! isAcoustic)
    {
        const auto shorter = std::pow (2.0f, juce::jlimit (0.0f, 2.0f, (s.noteWas - (float) s.open) / 12.0f));
        const auto two = humbucker->isOn();
        const auto add = [&] (float from, float gain)
        {
            const auto at = juce::jmin (0.96f, from * shorter);
            taps[numTaps++] = { at, gain * (two ? 0.62f : 1.0f) };
            if (two) taps[numTaps++] = { juce::jmin (0.97f, (from + 0.028f) * shorter), gain * 0.62f };
        };
        const auto p = pickup->choiceIndex();
        if (isBass) { if (p <= 1) add (0.19f, p == 1 ? 0.65f : 0.9f); if (p >= 1) add (0.075f, p == 1 ? 0.95f : 1.5f); }
        else        { if (p <= 1) add (0.25f, p == 1 ? 0.65f : 0.9f); if (p >= 1 && p <= 3) add (0.155f, p == 2 ? 1.05f : 0.7f); if (p >= 3) add (0.065f, p == 3 ? 1.0f : 1.7f); }
    }

    const auto across = twelve != nullptr && twelve->isOn() ? 1.0f : 0.07f; // how much the second wire gets
    const auto rattles = juce::jmax (s.bite, buzz->get() * 0.8f + (isSmooth ? 0.25f : 0.0f));
    const auto ringMask = (int) s.plucked.size() - 1;
    const auto squeakFall = std::exp (-1.0f / (0.06f * rate));
    float slope[courses];
    for (int c = 0; c < courses; ++c) slope[c] = (s.wire[c].goal - s.wire[c].delay) / (float) n * (s.pace < 1.0f && ! isSmooth ? 0.35f : 1.0f);
    auto most = 0.0f;
    for (int i = 0; i < n; ++i)
    {
        auto push = 0.0f;
        if (s.pulseIn > 0) --s.pulseIn;
        else if (s.pluck > 0.0f)
        {
            s.choking = false;
            push = s.pluckSize * (0.5f - 0.5f * std::cos (twoPi * s.pluck)) * (1.0f + s.noise * random());
            s.pluck -= s.pluckStep;
            if (s.pluck <= 0.0f && --s.pulses > 0) { s.pluck = 1.0f; s.pulseIn = juce::jmax (0, s.pulseGap - (int) (1.0f / s.pluckStep) - 1); }
        }
        s.pluckLow += (push - s.pluckLow) * s.pluckSoft;
        auto in = s.pluckLow;
        if (s.squeak > 1.0e-5f)
        {
            s.squeakLow += (random() - s.squeakLow) * s.squeakTone;
            in += s.squeakLow * s.squeak * 0.6f;
            s.squeak *= squeakFall;
        }
        s.pluckedAt = (s.pluckedAt + 1) & ringMask;
        s.plucked[(size_t) s.pluckedAt] = in;

        auto sum = 0.0f;
        for (int c = 0; c < courses; ++c)
        {
            auto& w = s.wire[c];
            auto* wave = w.wave.data();
            w.delay += slope[c];
            const auto d = w.delay - 1.0f; // as the newest is a sample old by now
            const auto whole = (int) d;
            const auto f = d - (float) whole;
            const auto y0 = wave[(w.at - whole + 1) & w.mask], y1 = wave[(w.at - whole) & w.mask], y2 = wave[(w.at - whole - 1) & w.mask], y3 = wave[(w.at - whole - 2) & w.mask];
            auto x = -f * (f - 1.0f) * (f - 2.0f) / 6.0f * y0 + (f + 1.0f) * (f - 1.0f) * (f - 2.0f) * 0.5f * y1
                     - (f + 1.0f) * f * (f - 2.0f) * 0.5f * y2 + (f + 1.0f) * f * (f - 1.0f) / 6.0f * y3;
            w.low = x + w.dull * (w.low - x);
            x = (x - w.loses * (x - w.low)) * w.keep;
            for (int k = 0; k < 2 * bends; k += 2)
            {
                const auto y = w.stiff * (x - w.ap[k + 1]) + w.ap[k];
                w.ap[k] = x; w.ap[k + 1] = y;
                x = y;
            }
            if (s.choking) x *= 0.3f;
            x += (c == 0 ? 1.0f : across) * (in - s.plucked[(size_t) ((s.pluckedAt - w.comb) & ringMask)]);
            if (rattles > 0.0f && (c == 0 || across == 1.0f))
            {
                // It comes down on the frets, or on the wood where there are none
                s.peak = juce::jmax (std::abs (x), s.peak * 0.99997f);
                const auto from = juce::jmax (0.02f, s.peak * (1.0f - 0.55f * rattles));
                if (x > from) x = from + (x - from) * (1.0f - 0.6f * rattles);
            }
            w.at = (w.at + 1) & w.mask;
            wave[w.at] = x;

            if (isAcoustic) sum += x;
            else
            {
                const auto half = 0.5f * w.delay;
                const auto read = [&] (float at) { const auto a = (int) at; const auto part = at - (float) a; const auto p = wave[(w.at - a) & w.mask], q = wave[(w.at - a - 1) & w.mask]; return p + part * (q - p); };
                for (int t = 0; t < numTaps; ++t) sum += taps[t].gain * (read (half * (1.0f - taps[t].at)) - read (half * (1.0f + taps[t].at)));
            }
        }
        out[i] += sum;
        most = juce::jmax (most, std::abs (sum));
    }
    if (s.pace >= 1.0f || isSmooth) for (int c = 0; c < courses; ++c) s.wire[c].delay = s.wire[c].goal;
    const auto which = (size_t) (&s - strings.data());
    shownLoud[which].store (juce::jmax (most, shownLoud[which].load (std::memory_order_relaxed) * 0.995f), std::memory_order_relaxed);

    s.quiet = most < 3.0e-5f && s.pluck <= 0.0f && s.squeak <= 1.0e-5f ? s.quiet + n : 0;
    if ((float) s.quiet > 2.2f * s.wire[0].delay + (float) chunk)
    {
        for (auto& w : s.wire) w.clear();
        std::fill (s.plucked.begin(), s.plucked.end(), 0.0f);
        s.pluckLow = 0.0f;
        s.sounding = false;
        shownLoud[which] = 0.0f;
    }
}

void PluckedModule::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const auto total = buffer.getNumSamples();
    auto* l = buffer.getWritePointer (0);
    auto* r = buffer.getWritePointer (1);
    const auto isBass = kind == Kind::bass;
    const auto type = instrument->choiceIndex();
    const auto isAcoustic = isBass ? type == upright : type <= nylon;
    if (tuned != tuning->choiceIndex() || clamped != capoFret())
    {
        reset(); // the strings are changed
        setUp();
    }
    if (bodyFor != (float) type)
    {
        bodyFor = (float) type;
        // The air in the body and its top have the lowest resonances; above them there are many, close together
        static constexpr float steelLow[] { 101, 192, 228, 292, 387, 436 }, nylonLow[] { 96, 178, 235, 310, 372, 455 }, solidLow[] { 160, 240, 330, 420, 560, 700 }, semiLow[] { 128, 210, 290, 352, 440, 560 }, uprightLow[] { 62, 98, 112, 166, 221, 285 };
        const auto* low = isBass ? (type == upright ? uprightLow : solidLow) : type == steel ? steelLow : type == nylon ? nylonLow : type == semi ? semiLow : solidLow;
        auto hz = low[5];
        for (int i = 0; i < bodyModes; ++i)
        {
            auto& m = body[(size_t) i];
            const auto n = i + 100 * type + (isBass ? 1000 : 0);
            hz = i < 6 ? low[i] : hz * (1.075f + 0.03f * luck (n));
            const auto seconds = (i < 6 ? 0.24f : 0.13f) * std::pow (hz / 150.0f, -0.35f);
            const auto turns = std::exp (-6.9f / (seconds * rate)), w = twoPi * juce::jmin (hz, 0.45f * rate) / rate;
            m.c = turns * std::cos (w); m.s = turns * std::sin (w);
            const auto size = (1.0f - turns) * 2.2f * (i < 3 ? 1.5f : 0.9f + 0.5f * luck (n + 50)) * (i % 2 == 0 ? 1.0f : -1.0f) * (hz > 600.0f && isAcoustic && type != steel ? 0.4f : 1.0f);
            const auto apart = i < 2 ? 0.0f : 0.75f * luck (n + 77);
            m.left = size * (1.0f + apart); m.right = size * (1.0f - apart);
        }
    }
    const auto toneAt = pickupTone->get() + (humbucker->isOn() ? 2.0f : 0.0f);
    if (toneWas != toneAt)
    {
        toneWas = toneAt;
        const auto t = pickupTone->get(), top = (isBass ? 3600.0f * 2.5f : 4600.0f) * (humbucker->isOn() ? 0.68f : 1.0f);
        coilG = std::tan (juce::MathConstants<float>::pi * juce::jmin (0.45f * rate, 450.0f * std::pow (top / 450.0f, t)) / rate);
        coilK = 1.3f - 0.8f * t;
    }
    // One kind about as loud as another
    static constexpr float guitarLevels[] { 3.4f, 2.4f, 1.9f, 1.8f }, bassLevels[] { 1.7f, 1.4f, 2.9f };
    const auto evenly = isBass ? bassLevels[(size_t) juce::jlimit (0, 2, instrument->choiceIndex())] : guitarLevels[(size_t) juce::jlimit (0, 3, instrument->choiceIndex())];
    loud.setTargetValue (juce::Decibels::decibelsToGain (volume->natural()));
    woody.setTargetValue (wood->get());
    const auto cut = twoPi * (isBass ? 22.0f : 55.0f) / rate;
    const auto airy = 1.0f - std::exp (-twoPi * 1800.0f / rate);
    // How much of the string's lows, of all of it and of its highs is heard as it is, next to the body's own notes
    static constexpr float bodySends[][3] { { 1.0f, 0.3f, 0.9f }, { 2.5f, 0.07f, 0.75f }, { 2.0f, 0.035f, 0.0f } };
    const auto* sends = bodySends[isBass ? 2 : type == nylon ? 1 : 0];
    const auto chesty = 1.0f - std::exp (-twoPi * (isBass ? 90.0f : 220.0f) / rate);
    const auto level = isAcoustic ? (isBass ? 0.30f : 0.26f) : isBass ? 0.30f : 0.30f;

    auto event = midi.begin();
    for (int done = 0; done < total;)
    {
        for (; event != midi.end() && (*event).samplePosition <= done; ++event) handle ((*event).getMessage());
        if (chordAt >= 0 && clockNow - chordAt > (juce::int64) (0.016f * rate))
        {
            chordAt = -1;
            const auto way = strum->choiceIndex();
            const auto up = way == 2 || (way == 3 && strokeUp) || (way == 4 && lastVelocity < 0.5f);
            strokeUp = ! up;
            strumNow (up, false, lastVelocity);
        }
        for (int w = 0; w < numWaiting;)
        {
            if (queue[(size_t) w].at > clockNow) { ++w; continue; }
            const auto now = queue[(size_t) w];
            for (int k = w; k + 1 < numWaiting; ++k) queue[(size_t) k] = queue[(size_t) k + 1];
            --numWaiting;
            play (now.string, now.fret, now.key, now.velocity, now.way);
            auto& s = strings[(size_t) now.string];
            if (numHeld == 0) { s.down = false; if (pedal) s.held = true; else if (now.way != mutedStroke) letGo (s); } // the chord was only tapped
        }
        auto n = juce::jmin (chunk, total - done);
        if (event != midi.end()) n = juce::jlimit (1, n, (*event).samplePosition - done);
        lfo += vibratoRate->natural() * (float) n / rate; lfo -= std::floor (lfo);

        float mono[chunk] {};
        for (int i = 0; i < used; ++i) if (strings[(size_t) i].sounding) run (strings[(size_t) i], mono, n);
        for (int i = 0; i < n; ++i)
        {
            auto x = mono[i] * level;
            lowCut[0] += (x - lowCut[0]) * cut; x -= lowCut[0];
            if (! isAcoustic)
            {
                const auto high = (x - (coilK + coilG) * coil[0] - coil[1]) / (1.0f + coilG * (coilG + coilK));
                const auto band = coilG * high + coil[0], low = coilG * band + coil[1];
                coil[0] = coilG * high + band; coil[1] = coilG * band + low;
                x = low;
            }
            auto a = 0.0f, b = 0.0f;
            for (auto& m : body)
            {
                const auto p = m.x + x;
                m.x = m.c * p - m.s * m.y;
                m.y = m.s * p + m.c * m.y;
                a += m.left * m.y; b += m.right * m.y;
            }
            // Wood sends out highs more easily than lows; pickups hardly hear the wood
            airLow += (x - airLow) * airy;
            chest += (x - chest) * chesty;
            const auto w = woody.getNextValue(), g = loud.getNextValue() * evenly;
            const auto direct = isAcoustic ? (sends[0] * chest + sends[1] * x + sends[2] * (x - airLow)) * (1.25f - 0.5f * w) : x;
            const auto share = isAcoustic ? 1.7f * w : (! isBass && type == semi ? 0.6f : 0.12f) * w;
            l[done + i] = g * (direct + a * share);
            r[done + i] = g * (direct + b * share);
        }
        done += n;
        clockNow += n;
    }
    for (; event != midi.end(); ++event) handle ((*event).getMessage());
    for (int i = 0; i < numStrings; ++i) shownFret[(size_t) i].store (strings[(size_t) i].down || strings[(size_t) i].held ? strings[(size_t) i].fret : -1, std::memory_order_relaxed);
    busy.store ((numWaiting > 0 || chordAt >= 0) ? 1 : 0, std::memory_order_relaxed);
}

//==============================================================================
const std::vector<PluckedSound>& guitarSounds()
{
    enum { clean, tweed, british, leadAmp, bassAmp, acousticAmp };
    enum { none, small, open1, open2, closed4 };
    enum { neckPickup, neckMiddle, middlePickup, middleBridge, bridgePickup };
    enum { byHammer, bySlide, byTouch };
    static const std::vector<PluckedSound> sounds {
        { "Modelled Guitar", "Acoustic guitars", {} },
        { "Fingerpicked Steel", "Acoustic guitars", { { "plucker", fingers }, { "place", 22 }, { "hardness", 0.55f }, { "noises", 0.4f }, { "volume", 1 } } },
        { "Strummed Steel", "Acoustic guitars", { { "strum", 3 }, { "strumMs", 38 }, { "hands", chords }, { "place", 14 }, { "hardness", 0.6f }, { "volume", 0 } } },
        { "Twelve-String", "Acoustic guitars", { { "twelve", 1 }, { "bright", 0.75f }, { "volume", -6 } } },
        { "Twelve-String Strums", "Acoustic guitars", { { "twelve", 1 }, { "strum", 3 }, { "strumMs", 55 }, { "hands", chords }, { "bright", 0.7f }, { "volume", -5 } } },
        { "Nylon", "Acoustic guitars", { { "instrument", nylon }, { "plucker", fingers }, { "place", 20 }, { "volume", 2 } } },
        { "Bossa Nylon", "Acoustic guitars", { { "instrument", nylon }, { "plucker", thumb }, { "place", 28 }, { "hardness", 0.55f }, { "noises", 0.45f }, { "volume", 5 } } },
        { "Flamenco", "Acoustic guitars", { { "instrument", nylon }, { "plucker", fingers }, { "place", 8 }, { "hardness", 0.85f }, { "bright", 0.8f }, { "buzz", 0.35f }, { "strumMs", 70 }, { "volume", 3 } } },
        { "Open-Tuned Folk", "Acoustic guitars", { { "tuning", 4 }, { "plucker", fingers }, { "ring", 1.6f }, { "release", 600 }, { "noises", 0.4f } } },
        { "Old Parlour Guitar", "Acoustic guitars", { { "bright", 0.25f }, { "wood", 0.85f }, { "plucker", thumb }, { "hardness", 0.6f }, { "buzz", 0.25f }, { "volume", 2 } } },
        { "Soft Is Muted", "Acoustic guitars", { { "softly", 1 }, { "strongly", 2 }, { "hardness", 0.6f } } },

        { "Clean Electric", "Electric guitars", { { "instrument", electric } } },
        { "Warm Neck Pickup", "Electric guitars", { { "instrument", electric }, { "pickup", neckPickup }, { "humbucker", 1 }, { "tone", 0.55f }, { "plucker", fingers } } },
        { "Bright Bridge Pickup", "Electric guitars", { { "instrument", electric }, { "pickup", bridgePickup }, { "place", 9 }, { "tone", 1 }, { "volume", -3 } } },
        { "Between the Pickups", "Electric guitars", { { "instrument", electric }, { "pickup", middleBridge }, { "tone", 1 } } },
        { "Jazz Box", "Electric guitars", { { "instrument", semi }, { "pickup", neckPickup }, { "humbucker", 1 }, { "tone", 0.4f }, { "plucker", thumb }, { "hardness", 0.6f }, { "bright", 0.35f }, { "wood", 0.8f }, { "volume", 3 } } },
        { "Palm-Muted Funk", "Electric guitars", { { "instrument", electric }, { "mute", 0.45f }, { "pickup", neckMiddle }, { "volume", 4 } } },
        { "Pinched When Hard", "Electric guitars", { { "instrument", electric }, { "strongly", 1 }, { "pickup", bridgePickup }, { "ring", 1.5f }, { "volume", -2 } } },
        { "Baritone Twang", "Electric guitars", { { "instrument", electric }, { "tuning", 5 }, { "pickup", bridgePickup }, { "place", 8 }, { "stiffness", 0.45f }, { "wheelTo", 2 }, { "volume", -3 } } },
        { "Bottleneck", "Electric guitars", { { "instrument", semi }, { "tuning", 3 }, { "hands", lead }, { "joins", bySlide }, { "slideMs", 160 }, { "ring", 1.6f }, { "plucker", fingers } } },

        // These bring an amplifier with them
        { "Sparkling Combo", "Guitars with an amplifier", { { "instrument", electric }, { "pickup", neckMiddle } }, { { "model", clean }, { "gain", 0.3f }, { "treble", 0.62f }, { "cabinet", open2 } } },
        { "Edge of Breakup", "Guitars with an amplifier", { { "instrument", electric }, { "pickup", neckPickup } }, { { "model", tweed }, { "gain", 0.5f }, { "power", 0.45f }, { "sag", 0.5f }, { "cabinet", open1 } } },
        { "Blues Lead", "Guitars with an amplifier", { { "instrument", semi }, { "pickup", neckPickup }, { "humbucker", 1 }, { "hands", lead }, { "joins", byTouch } }, { { "model", tweed }, { "gain", 0.75f }, { "middle", 0.65f }, { "power", 0.6f }, { "sag", 0.6f }, { "cabinet", open1 }, { "level", -2 } } },
        { "Crunch Rhythm", "Guitars with an amplifier", { { "instrument", electric }, { "pickup", bridgePickup }, { "humbucker", 1 }, { "softly", 1 } }, { { "model", british }, { "gain", 0.5f }, { "middle", 0.6f }, { "power", 0.5f }, { "cabinet", closed4 }, { "level", -2 } } },
        { "Rock Lead", "Guitars with an amplifier", { { "instrument", electric }, { "pickup", bridgePickup }, { "humbucker", 1 }, { "hands", lead }, { "strongly", 1 }, { "ring", 2 } }, { { "model", british }, { "gain", 0.85f }, { "middle", 0.7f }, { "power", 0.6f }, { "gate", 0.15f }, { "cabinet", closed4 }, { "level", -3 } } },
        { "Singing Lead", "Guitars with an amplifier", { { "instrument", electric }, { "pickup", neckPickup }, { "humbucker", 1 }, { "hands", lead }, { "joins", byTouch }, { "ring", 3 }, { "release", 140 } }, { { "model", leadAmp }, { "gain", 0.65f }, { "middle", 0.7f }, { "treble", 0.42f }, { "gate", 0.15f }, { "cabinet", closed4 }, { "place", 0.5f }, { "level", -4 } } },
        { "Drop-D Metal", "Guitars with an amplifier", { { "instrument", electric }, { "tuning", 1 }, { "pickup", bridgePickup }, { "humbucker", 1 }, { "softly", 1 }, { "hardness", 0.75f } }, { { "model", leadAmp }, { "gain", 0.85f }, { "bass", 0.65f }, { "middle", 0.3f }, { "treble", 0.62f }, { "presence", 0.55f }, { "sag", 0.05f }, { "gate", 0.45f }, { "cabinet", closed4 }, { "level", -4 } } },
    };
    return sounds;
}

const std::vector<PluckedSound>& bassSounds()
{
    enum { neckPickup, both, bridgePickup };
    enum { bassAmp = 4 };
    enum { none, small, open1, open2, closed4, fifteen, eightTen };
    static const std::vector<PluckedSound> sounds {
        { "Modelled Bass", "Modelled basses", {} },
        { "Picked Bass", "Modelled basses", { { "plucker", plectrum }, { "place", 12 }, { "hardness", 0.55f }, { "tone", 0.85f }, { "volume", 2 } } },
        { "Bridge Growl", "Modelled basses", { { "pickup", bridgePickup }, { "humbucker", 0 }, { "place", 10 }, { "bright", 0.75f }, { "tone", 0.8f }, { "volume", -2 } } },
        { "Old Flatwounds", "Modelled basses", { { "bright", 0.12f }, { "tone", 0.4f }, { "place", 24 }, { "ring", 0.6f }, { "volume", 2 } } },
        { "Palm-Muted Thump", "Modelled basses", { { "mute", 0.4f }, { "bright", 0.3f }, { "tone", 0.5f }, { "volume", 4 } } },
        { "Slap and Pop", "Modelled basses", { { "plucker", thumb }, { "pickup", both }, { "humbucker", 0 }, { "bright", 0.95f }, { "tone", 1 }, { "hardness", 0.6f }, { "volume", -2 } } },
        { "Five-String Fingers", "Modelled basses", { { "tuning", 2 }, { "pickup", both }, { "bright", 0.65f } } },
        { "Fretless", "Modelled basses", { { "instrument", fretless }, { "pickup", bridgePickup }, { "place", 13 }, { "hands", lead }, { "joins", 1 }, { "slideMs", 60 }, { "volume", 2 } } },
        { "Singing Fretless", "Modelled basses", { { "instrument", fretless }, { "pickup", both }, { "buzz", 0.35f }, { "hands", lead }, { "joins", 1 }, { "slideMs", 110 }, { "ring", 1.6f }, { "bright", 0.7f } } },
        { "Upright", "Modelled basses", { { "instrument", upright }, { "place", 26 }, { "wood", 0.7f }, { "volume", 0 } } },
        { "Walking Upright", "Modelled basses", { { "instrument", upright }, { "place", 20 }, { "hardness", 0.65f }, { "wood", 0.6f }, { "buzz", 0.25f }, { "noises", 0.5f }, { "ring", 0.8f }, { "volume", 0 } } },
        { "Dub", "Modelled basses", { { "plucker", fingers }, { "place", 35 }, { "tone", 0.25f }, { "bright", 0.2f }, { "ring", 0.8f }, { "volume", 4 } } },
        { "Combo Bass", "Basses with an amplifier", { { "pickup", neckPickup } }, { { "model", bassAmp }, { "gain", 0.35f }, { "bass", 0.55f }, { "cabinet", fifteen } } },
        { "Driven Rock Bass", "Basses with an amplifier", { { "plucker", plectrum }, { "pickup", both }, { "place", 11 } }, { { "model", bassAmp }, { "gain", 0.75f }, { "middle", 0.6f }, { "power", 0.55f }, { "cabinet", eightTen }, { "level", -2 } } },
        { "Fuzzed Out", "Basses with an amplifier", { { "pickup", bridgePickup }, { "hands", lead }, { "ring", 2 } }, { { "model", 3 }, { "gain", 0.75f }, { "bass", 0.8f }, { "middle", 0.6f }, { "treble", 0.4f }, { "cabinet", eightTen }, { "gate", 0.2f }, { "level", -4 } } },
    };
    return sounds;
}

} // namespace ek
