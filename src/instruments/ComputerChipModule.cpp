#include "ComputerChipModule.h"

namespace ek
{

ComputerChipModule::ComputerChipModule()
    : ChipModule ({ "computer8", "8-Bit Computer", "Three oscillators and a filter: the home computer music of the 1980s", 0xff9f93ff, true }, 8, "One chip")
{
    for (int i = 0; i < numOscs; ++i)
    {
        const auto n = juce::String (i + 1), name = "Oscillator " + n + " ";
        auto& o = p[(size_t) i];
        o.wave = &add (Param::choice ("wave" + n, name + "wave", { "Triangle", "Saw", "Pulse", "Noise", "Triangle and pulse", "Saw and pulse", "Triangle and saw" }, i == 2 ? triangle : pulse));
        o.tune = &add (Param::linear ("tune" + n, name + "tune", -36.0f, 36.0f, i == 2 ? -12.0f : 0.0f, "st"));
        o.fine = &add (Param::linear ("fine" + n, name + "fine tune", -50.0f, 50.0f, i == 1 ? 6.0f : 0.0f, "ct"));
        o.width = &add (Param::percent ("width" + n, name + "pulse width", 0.5f));
        o.level = &add (Param::percent ("level" + n, name + "level", i == 0 ? 0.8f : 0.0f));
        o.adsr[0] = &add (Param::logarithmic ("attack" + n, name + "attack", 2.0f, 8000.0f, 2.0f, "ms"));
        o.adsr[1] = &add (Param::logarithmic ("decay" + n, name + "decay", 6.0f, 24000.0f, 300.0f, "ms"));
        o.adsr[2] = &add (Param::percent ("sustain" + n, name + "sustain", 0.6f));
        o.adsr[3] = &add (Param::logarithmic ("release" + n, name + "release", 6.0f, 24000.0f, 120.0f, "ms"));
        const auto from = "oscillator " + juce::String (i == 0 ? 3 : i);
        o.ring = &add (Param::toggle ("ring" + n, name + "rung by " + from, false));
        o.sync = &add (Param::toggle ("sync" + n, name + "synced to " + from, false));
        o.filtered = &add (Param::toggle ("filtered" + n, name + "goes through the filter", true));
    }
    sweepDepth = &add (Param::percent ("sweep", "Pulse width sweep", 0.0f));
    sweepRate = &add (Param::logarithmic ("sweepRate", "Pulse width sweep speed", 0.05f, 20.0f, 0.6f, "Hz"));
    startWave = &add (Param::choice ("startWave", "Oscillator 1 starts as", { "Itself", "Noise", "Pulse", "Triangle", "Saw" }, 0));
    startTime = &add (Param::logarithmic ("startTime", "For the first", 5.0f, 200.0f, 20.0f, "ms"));

    model = &add (Param::choice ("model", "Chip", { "Early, dark", "Late, clean" }, 0));
    filterType = &add (Param::choice ("filterType", "Filter", { "Low-pass", "Band-pass", "High-pass", "Low and high", "Low and band" }, 0));
    cutoff = &add (Param::logarithmic ("cutoff", "Cutoff", 30.0f, 12000.0f, 3000.0f, "Hz"));
    resonance = &add (Param::percent ("resonance", "Resonance", 0.3f));
    envelope = &add (Param::linear ("envelope", "Envelope to filter", -100.0f, 100.0f, 0.0f, "%"));
    filterAttack = &add (Param::logarithmic ("filterAttack", "Filter attack", 1.0f, 4000.0f, 1.0f, "ms"));
    filterDecay = &add (Param::logarithmic ("filterDecay", "Filter decay", 10.0f, 8000.0f, 350.0f, "ms"));
    keyFollow = &add (Param::percent ("keyFollow", "Key follow", 0.3f));
    wobbleDepth = &add (Param::percent ("wobble", "Filter wobble", 0.0f));
    wobbleRate = &add (Param::logarithmic ("wobbleRate", "Filter wobble speed", 0.05f, 20.0f, 1.0f, "Hz"));
    addPlaying();
}

std::vector<Page> ComputerChipModule::panel()
{
    const auto one = [] (Control c) { Cell cell; cell.controls = { std::move (c) }; return cell; };
    const auto two = [] (Control a, Control b) { Cell cell; cell.controls = { std::move (a), std::move (b) }; return cell; };
    Section oscs { "Oscillators", 1.0f, {} };
    oscs.ruled = true;
    oscs.columns = { 28, 118, 54, 54, 54, 54, 54, 54, 54, 54, 78, 78 };
    for (int i = 0; i < numOscs; ++i)
    {
        const auto n = juce::String (i + 1);
        Cell number, wave = one ({ "wave" + n, "", { "Triangle", "Saw", "Pulse", "Noise", "Tri + pulse", "Saw + pulse", "Tri + saw" } });
        number.text = n;
        const auto by = juce::String (i == 0 ? 3 : i);
        oscs.grid.push_back ({ number, wave, one ({ "tune" + n, "Tune" }), one ({ "fine" + n, "Fine" }), one ({ "width" + n, "Width" }), one ({ "level" + n, "Level" }),
                               one ({ "attack" + n, "Attack" }), one ({ "decay" + n, "Decay" }), one ({ "sustain" + n, "Sustain" }), one ({ "release" + n, "Release" }),
                               two ({ "ring" + n, "Ring " + by }, { "sync" + n, "Sync " + by }), one ({ "filtered" + n, "Filter" }) });
    }
    return { { "Chip", {
                 { oscs } } },
             { "Filter and widths", {
                 { { "Filter", 1.0f, { { { "model", "" }, { "filterType", "" } },
                                       { { "cutoff", "Cutoff" }, { "resonance", "Resonance" }, { "envelope", "Envelope" }, { "filterAttack", "Attack" }, { "filterDecay", "Decay" },
                                         { "keyFollow", "Key follow" }, { "wobble", "Wobble" }, { "wobbleRate", "Speed" } } } } },
                 { { "Widths, and how 1 starts", 1.0f, { { { "startWave", "Starts" } }, { { "startTime", "For" }, { "sweep", "Sweep" }, { "sweepRate", "Speed" } } } } } } },
             ornamentPage(), playingPage() };
}

//==============================================================================
void ComputerChipModule::quieten (int n)
{
    auto& s = sounds[(size_t) n];
    for (auto& o : s.osc) { o.contour.level = 0.0f; o.contour.rising = false; o.turning = {}; o.before = 0.0f; }
    s.filterLevel = s.s1 = s.s2 = 0.0f;
    s.filterRising = false;
    s.sweep = s.wobble = 0.0f;
    s.tick = 0;
}

void ComputerChipModule::strike (int n, bool afresh)
{
    if (! afresh) return;
    auto& s = sounds[(size_t) n];
    for (auto& o : s.osc) o.contour.rising = true;
    s.filterRising = true;
}

void ComputerChipModule::newBlock()
{
    for (size_t i = 0; i < numOscs; ++i)
    {
        now[i] = { p[i].wave->choiceIndex(), std::round (p[i].tune->natural()) + 0.01f * p[i].fine->natural(), 0.04f + 0.92f * p[i].width->get(), p[i].level->get(),
                   p[i].ring->isOn(), p[i].sync->isOn(), p[i].filtered->isOn() };
        for (auto& s : sounds) setContour (s.osc[i].contour, p[i].adsr);
    }
    const auto isEarly = model->choiceIndex() == 0;
    static constexpr int starts[] { -1, noise, pulse, triangle, saw };
    all.sweepDepth = 0.45f * sweepDepth->get();
    all.sweepStep = sweepRate->natural() / rate;
    all.startWave = starts[juce::jlimit (0, 4, startWave->choiceIndex())];
    all.startTime = startTime->natural() * 0.001f;
    all.type = filterType->choiceIndex();
    all.cutoff = std::log2 (cutoff->natural());
    all.damping = (isEarly ? 1.6f : 1.42f) - (isEarly ? 1.3f : 1.3f) * resonance->get();
    all.envelope = envelope->natural() * 0.01f * 7.0f;
    all.rise = 1.0f / juce::jmax (1.0f, filterAttack->natural() * 0.001f * rate);
    all.fall = stepOf (filterDecay->natural() / 3.0f);
    all.follow = keyFollow->get();
    all.wobble = 2.5f * wobbleDepth->get();
    all.wobbleStep = wobbleRate->natural() / rate;
    all.drive = isEarly ? 1.7f : 0.0f;
}

/** `width` is where the pulse falls. `other` is the turn of the oscillator that rings this one. */
float ComputerChipModule::waveOf (int wave, Osc& o, float width, bool ringing, float other) noexcept
{
    const auto t = o.before;
    // Ringing turns the triangle over whenever the other one is in its second half
    const auto second = (t >= 0.5f) != (ringing && other >= 0.5f);
    const auto part = 2.0f * t - (t >= 0.5f ? 1.0f : 0.0f);
    const auto tri = second ? 1.0f - part : part;
    switch (wave)
    {
        case triangle: return 2.0f * tri - 1.0f;
        case saw:      return -o.turning.saw;
        case pulse:    return 0.8f * (o.turning.pulse - (2.0f * width - 1.0f));
        case noise:    return o.noiseNow;
        // The chip joins two waves bit by bit, which comes out thin and hollow
        case trianglePulse: return 2.4f * ((t < width ? tri : 0.0f) - (width < 0.5f ? width * width : 0.5f - (1.0f - width) * (1.0f - width)));
        case sawPulse:      return 2.4f * ((t < width ? t : 0.0f) - 0.5f * width * width);
        default:            return 2.8f * ((float) ((int) (tri * 4095.0f) & (int) (t * 4095.0f)) / 4095.0f - 0.25f);
    }
}

ChipModule::Sides ComputerChipModule::render (int n, float pitch, bool& finished)
{
    auto& s = sounds[(size_t) n];
    const auto& key = keyOf (n);
    s.sweep += all.sweepStep;
    s.sweep -= std::floor (s.sweep);
    const auto swing = all.sweepDepth * (4.0f * std::abs (s.sweep - 0.5f) - 1.0f);

    float through = 0.0f, past = 0.0f;
    finished = true;
    const float turnedLast = s.osc[2].turning.turned; // the first hears the third a sample late
    for (size_t i = 0; i < numOscs; ++i)
    {
        auto& o = s.osc[i];
        const auto& q = now[i];
        const auto& other = s.osc[i == 0 ? 2 : i - 1];
        const auto step = juce::jlimit (1.0e-6f, 0.25f, hzOf (pitch + q.tune) / rate);
        const auto width = juce::jlimit (0.03f, 0.97f, q.width + swing);
        o.before = o.turning.phase;
        o.turning.next (step, width, q.sync ? (i == 0 ? turnedLast : other.turning.turned) : -1.0f);

        const auto level = o.contour.next (key.gate);
        const auto isHeard = playMode() != shared || (int) i == n;
        if (! isHeard || q.level <= 0.0f) continue;
        if (level > 1.0e-5f) finished = false;

        o.noiseTurn += 16.0f * step;
        while (o.noiseTurn >= 1.0f)
        {
            o.noiseTurn -= 1.0f;
            auto& b = o.bits;
            b = ((b << 1) | (((b >> 22) ^ (b >> 17)) & 1u)) & 0x7fffffu;
            static constexpr int taken[] { 20, 18, 14, 11, 9, 5, 2, 0 };
            int value = 0;
            for (auto bit : taken) value = value * 2 + (int) ((b >> bit) & 1u);
            o.noiseNow = (float) value / 127.5f - 1.0f;
        }
        const auto wave = i == 0 && all.startWave >= 0 && key.since < all.startTime ? all.startWave : q.wave;
        const auto x = waveOf (wave, o, width, q.ring, other.before) * level * q.level;
        (q.filtered ? through : past) += x;
    }

    if (s.filterRising) { s.filterLevel += all.rise; if (s.filterLevel >= 1.0f) { s.filterLevel = 1.0f; s.filterRising = false; } }
    else s.filterLevel -= s.filterLevel * all.fall;
    s.wobble += all.wobbleStep;
    s.wobble -= std::floor (s.wobble);
    if ((s.tick++ & 3) == 0)
    {
        const auto octaves = all.cutoff + all.envelope * s.filterLevel + all.follow * (pitch - 60.0f) / 12.0f + all.wobble * (4.0f * std::abs (s.wobble - 0.5f) - 1.0f);
        s.g = std::tan (juce::MathConstants<float>::pi * juce::jlimit (20.0f, 0.2f * rate, std::exp2 (octaves)) / rate);
    }
    // The early chip's filter is overdriven by what goes into it
    if (all.drive > 0.0f) through = std::tanh (all.drive * through + 0.15f) / all.drive - 0.0876f;
    const auto a1 = 1.0f / (1.0f + s.g * (s.g + all.damping));
    const auto high = (through - (all.damping + s.g) * s.s1 - s.s2) * a1;
    const auto band = s.g * high + s.s1, low = s.g * band + s.s2;
    s.s1 = s.g * high + band;
    s.s2 = s.g * band + low;
    const float types[] { low, band, high, low + high, low + band };
    const auto y = 0.3f * (types[juce::jlimit (0, 4, all.type)] + past);
    return { y, y };
}

//==============================================================================
const std::vector<ComputerChipSound>& computerChipSounds()
{
    enum { triangle, saw, pulse, noise, trianglePulse, sawPulse, triangleSaw };
    enum { itself, asNoise, asPulse, asTriangle, asSaw };
    enum { early, late };
    enum { lowPass, bandPass, highPass, lowHigh, lowBand };
    enum { inChords, single, singleJoined, threeKeys };
    enum { none, halfUp, above, slideUp, flick, below, fifthOctave, mordent, turn, trill, major, minor, majorFall, minorFall, seventh, suspended, octaves, fallingOctaves, mine };
    static const std::vector<ComputerChipSound> sounds {
        // Leads
        { "Loader Lead", "8-Bit Computer leads", { { "width1", 0.3f }, { "sweep", 0.5f }, { "sweepRate", 0.5f }, { "level2", 0.6f }, { "width2", 0.4f }, { "fine2", 8 }, { "vibrato", 0.35f }, { "cutoff", 5000 }, { "ornament", halfUp }, { "ornamentSpeed", 40 }, { "mode", single } } },
        { "Demo Party", "8-Bit Computer leads", { { "wave1", saw }, { "level2", 0.7f }, { "wave2", pulse }, { "tune2", 12 }, { "width2", 0.25f }, { "sweep", 0.4f }, { "ornament", flick }, { "ornamentSpeed", 30 }, { "vibrato", 0.4f }, { "glide", 40 }, { "mode", single }, { "model", late }, { "cutoff", 7000 } } },
        { "Sync Scream", "8-Bit Computer leads", { { "wave1", saw }, { "sync1", 1 }, { "tune1", 7 }, { "tune3", 0 }, { "level3", 0 }, { "pitchDrop", 5 }, { "pitchDropTime", 300 }, { "vibrato", 0.3f }, { "cutoff", 6000 }, { "resonance", 0.5f }, { "mode", single } } },
        { "Hollow Whistle", "8-Bit Computer leads", { { "wave1", triangle }, { "level1", 1 }, { "tune1", 12 }, { "level2", 0.25f }, { "wave2", trianglePulse }, { "tune2", 24 }, { "attack1", 30 }, { "release1", 250 }, { "vibrato", 0.45f }, { "vibratoDelay", 350 }, { "ornament", mordent }, { "ornamentSpeed", 25 }, { "volume", 2 } } },
        { "Thin Reed", "8-Bit Computer leads", { { "wave1", sawPulse }, { "width1", 0.6f }, { "sweep", 0.6f }, { "sweepRate", 1.2f }, { "attack1", 15 }, { "sustain1", 0.8f }, { "vibrato", 0.35f }, { "filterType", bandPass }, { "cutoff", 1800 }, { "ornament", turn }, { "volume", 5 } } },

        // Ornaments that make chords of one voice
        { "One Voice Major", "8-Bit Computer arpeggios", { { "ornament", major }, { "ornamentLoops", 1 }, { "ornamentSpeed", 50 }, { "width1", 0.35f }, { "sweep", 0.5f }, { "sustain1", 0.7f }, { "release1", 200 } } },
        { "One Voice Minor", "8-Bit Computer arpeggios", { { "ornament", minor }, { "ornamentLoops", 1 }, { "ornamentSpeed", 50 }, { "width1", 0.35f }, { "sweep", 0.5f }, { "sustain1", 0.7f }, { "release1", 200 } } },
        { "Shimmer Chord", "8-Bit Computer arpeggios", { { "ornament", seventh }, { "ornamentLoops", 1 }, { "ornamentSpeed", 60 }, { "wave1", saw }, { "level2", 0.5f }, { "tune2", 12 }, { "attack1", 60 }, { "attack2", 200 }, { "release1", 900 }, { "release2", 900 }, { "cutoff", 1500 }, { "wobble", 0.5f }, { "wobbleRate", 0.3f }, { "resonance", 0.5f } } },
        { "Octave Engine", "8-Bit Computer arpeggios", { { "ornament", octaves }, { "ornamentLoops", 1 }, { "ornamentFollow", 3 }, { "wave1", saw }, { "tune1", -12 }, { "envelope", 45 }, { "cutoff", 500 }, { "resonance", 0.6f }, { "filterDecay", 200 }, { "mode", single } } },
        { "Falling Minor", "8-Bit Computer arpeggios", { { "ornament", minorFall }, { "ornamentLoops", 1 }, { "ornamentSpeed", 25 }, { "wave1", trianglePulse }, { "width1", 0.7f }, { "level2", 0.4f }, { "width2", 0.2f }, { "decay1", 900 }, { "sustain1", 0.3f }, { "decay2", 500 }, { "sustain2", 0 }, { "volume", 3 } } },

        // Basses
        { "Filter Fall Bass", "8-Bit Computer basses", { { "wave1", saw }, { "tune1", -12 }, { "level2", 0.6f }, { "tune2", -12 }, { "width2", 0.4f }, { "sweep", 0.3f }, { "cutoff", 220 }, { "envelope", 60 }, { "filterDecay", 260 }, { "resonance", 0.7f }, { "release1", 60 }, { "release2", 60 }, { "mode", single }, { "volume", 2 } } },
        { "Pulse Mover", "8-Bit Computer basses", { { "tune1", -12 }, { "width1", 0.2f }, { "sweep", 0.8f }, { "sweepRate", 0.8f }, { "cutoff", 1200 }, { "envelope", 25 }, { "resonance", 0.4f }, { "sustain1", 0.7f }, { "release1", 50 }, { "mode", single } } },
        { "Kicked Bass", "8-Bit Computer basses", { { "wave1", pulse }, { "startWave", asNoise }, { "startTime", 14 }, { "tune1", -12 }, { "pitchDrop", 24 }, { "pitchDropTime", 45 }, { "cutoff", 1500 }, { "decay1", 350 }, { "sustain1", 0.4f }, { "release1", 60 }, { "mode", single }, { "volume", 1 } } },
        { "Deep Triangle", "8-Bit Computer basses", { { "wave1", triangle }, { "level1", 1 }, { "tune1", -12 }, { "level2", 0.35f }, { "wave2", triangleSaw }, { "tune2", -12 }, { "cutoff", 900 }, { "sustain1", 0.8f }, { "release1", 80 }, { "release2", 60 }, { "mode", singleJoined }, { "glide", 50 }, { "volume", 2 } } },

        // Keys, pads and bells
        { "Cassette Keys", "8-Bit Computer keys", { { "width1", 0.4f }, { "sweep", 0.4f }, { "decay1", 900 }, { "sustain1", 0.15f }, { "release1", 250 }, { "level2", 0.4f }, { "tune2", 12 }, { "decay2", 400 }, { "sustain2", 0 }, { "cutoff", 2500 }, { "envelope", 20 }, { "ornament", below }, { "ornamentSpeed", 60 }, { "volume", 2 } } },
        { "Ring Bells", "8-Bit Computer keys", { { "wave1", triangle }, { "level1", 1 }, { "ring1", 1 }, { "tune1", 12 }, { "tune3", 19 }, { "fine3", 12 }, { "decay1", 2500 }, { "sustain1", 0 }, { "release1", 1800 }, { "filtered1", 0 }, { "volume", 1 } } },
        { "Slow Tape Pad", "8-Bit Computer keys", { { "width1", 0.5f }, { "sweep", 0.8f }, { "sweepRate", 0.25f }, { "level2", 0.7f }, { "wave2", saw }, { "fine2", 12 }, { "attack1", 700 }, { "attack2", 900 }, { "sustain1", 0.8f }, { "sustain2", 0.8f }, { "release1", 1500 }, { "release2", 1500 }, { "cutoff", 1400 }, { "wobble", 0.35f }, { "wobbleRate", 0.2f }, { "resonance", 0.4f } } },
        { "Three Keys, One Chip", "8-Bit Computer keys", { { "mode", threeKeys }, { "level1", 0.9f }, { "wave1", pulse }, { "level2", 0.8f }, { "wave2", saw }, { "level3", 1 }, { "wave3", triangle }, { "tune3", 0 }, { "fine2", 0 }, { "sweep", 0.5f }, { "ornament", halfUp }, { "ornamentSpeed", 50 } } },

        // Drums and effects
        { "Tape Kick", "8-Bit Computer drums and effects", { { "wave1", triangle }, { "level1", 1 }, { "startWave", asNoise }, { "startTime", 12 }, { "tune1", -24 }, { "pitchDrop", 36 }, { "pitchDropTime", 70 }, { "decay1", 260 }, { "sustain1", 0 }, { "release1", 200 }, { "filtered1", 0 }, { "volume", 2 } } },
        { "Tape Snare", "8-Bit Computer drums and effects", { { "wave1", noise }, { "startWave", asTriangle }, { "startTime", 18 }, { "tune1", 12 }, { "pitchDrop", 12 }, { "pitchDropTime", 60 }, { "decay1", 220 }, { "sustain1", 0 }, { "release1", 180 }, { "cutoff", 9000 }, { "volume", 5 } } },
        { "Laser Shot", "8-Bit Computer drums and effects", { { "wave1", pulse }, { "pitchDrop", 48 }, { "pitchDropTime", 350 }, { "decay1", 400 }, { "sustain1", 0 }, { "release1", 300 }, { "cutoff", 8000 }, { "volume", 4 } } },
        { "Game Over", "8-Bit Computer drums and effects", { { "ornament", mine }, { "ornamentLength", 8 }, { "ornamentSpeed", 8 }, { "ornament1", 12 }, { "ornament2", 11 }, { "ornament3", 9 }, { "ornament4", 7 }, { "ornament5", 5 }, { "ornament6", 4 }, { "ornament7", 2 }, { "ornament8", -1 }, { "sweep", 0.6f }, { "vibrato", 0.6f }, { "vibratoDelay", 900 }, { "mode", single } } },
        { "Wind in the Disk", "8-Bit Computer drums and effects", { { "wave1", noise }, { "tune1", 12 }, { "attack1", 900 }, { "sustain1", 0.8f }, { "release1", 1600 }, { "filterType", bandPass }, { "cutoff", 900 }, { "resonance", 0.85f }, { "wobble", 0.6f }, { "wobbleRate", 0.2f }, { "volume", 4 } } },

        { "Cracktro Lead", "8-Bit Computer leads", { { "wave1", pulse }, { "width1", 0.2f }, { "sweep", 0.8f }, { "sweepRate", 2.5f }, { "level2", 0.6f },
            { "wave2", pulse }, { "fine2", 14 }, { "width2", 0.3f }, { "vibrato", 0.4f }, { "cutoff", 8000 }, { "mode", singleJoined }, { "glide", 30 } } },
        { "Ring Lead", "8-Bit Computer leads", { { "ring1", 1 }, { "wave1", triangle }, { "tune3", 7 }, { "level3", 0 }, { "vibrato", 0.3f }, { "cutoff", 7000 },
            { "sustain1", 0.8f }, { "release1", 200 }, { "mode", single } } },
        { "Solo Filter", "8-Bit Computer leads", { { "wave1", saw }, { "cutoff", 900 }, { "resonance", 0.8f }, { "envelope", 40 }, { "filterDecay", 400 },
            { "vibrato", 0.35f }, { "vibratoDelay", 300 }, { "sustain1", 0.8f }, { "mode", singleJoined }, { "glide", 60 } } },
        { "Triangle Saw Voice", "8-Bit Computer leads", { { "wave1", triangleSaw }, { "level2", 0.5f }, { "wave2", triangle }, { "tune2", 12 }, { "sustain1", 0.7f },
            { "vibrato", 0.4f }, { "attack1", 20 }, { "release1", 180 }, { "cutoff", 5000 }, { "ornament", above }, { "ornamentSpeed", 40 } } },
        { "Fifth Loader", "8-Bit Computer leads", { { "wave1", pulse }, { "width1", 0.4f }, { "level2", 0.6f }, { "wave2", pulse }, { "tune2", 7 }, { "fine2", 0 },
            { "width2", 0.4f }, { "sweep", 0.3f }, { "sustain1", 0.7f }, { "sustain2", 0.7f }, { "cutoff", 6000 }, { "mode", single }, { "glide", 20 } } },

        { "Seventh Sector", "8-Bit Computer arpeggios", { { "ornament", seventh }, { "ornamentLoops", 1 }, { "ornamentSpeed", 50 }, { "wave1", saw }, { "cutoff", 3000 },
            { "resonance", 0.5f }, { "sustain1", 0.6f }, { "release1", 250 } } },
        { "Suspended Load", "8-Bit Computer arpeggios", { { "ornament", suspended }, { "ornamentLoops", 1 }, { "ornamentSpeed", 50 }, { "width1", 0.5f },
            { "sweep", 0.6f }, { "sweepRate", 0.3f }, { "cutoff", 5000 }, { "sustain1", 0.7f }, { "release1", 300 } } },
        { "Major Rain", "8-Bit Computer arpeggios", { { "ornament", majorFall }, { "ornamentLoops", 1 }, { "ornamentSpeed", 25 }, { "wave1", trianglePulse },
            { "width1", 0.4f }, { "decay1", 900 }, { "sustain1", 0.2f }, { "release1", 300 } } },
        { "Resonant Chord", "8-Bit Computer arpeggios", { { "ornament", minor }, { "ornamentLoops", 1 }, { "ornamentSpeed", 50 }, { "wave1", saw }, { "cutoff", 500 },
            { "resonance", 0.9f }, { "envelope", 50 }, { "filterDecay", 900 }, { "sustain1", 0.7f }, { "release1", 200 } } },
        { "Fifths Of Tape", "8-Bit Computer arpeggios", { { "ornament", fifthOctave }, { "ornamentLoops", 1 }, { "ornamentSpeed", 40 }, { "width1", 0.15f },
            { "level2", 0.5f }, { "wave2", pulse }, { "tune2", -12 }, { "sustain1", 0.6f }, { "release1", 180 }, { "cutoff", 6000 } } },

        { "Resonant Tape Bass", "8-Bit Computer basses", { { "wave1", saw }, { "tune1", -12 }, { "cutoff", 350 }, { "resonance", 0.8f }, { "envelope", 55 },
            { "filterDecay", 200 }, { "sustain1", 0.5f }, { "release1", 60 }, { "mode", single } } },
        { "Square Disk Bass", "8-Bit Computer basses", { { "width1", 0.15f }, { "tune1", -12 }, { "startWave", asNoise }, { "startTime", 15 }, { "cutoff", 2200 },
            { "envelope", 25 }, { "filterDecay", 150 }, { "sustain1", 0.4f }, { "release1", 50 }, { "mode", single }, { "level2", 0.6f }, { "tune2", -24 } } },
        { "Sync Bass Computer", "8-Bit Computer basses", { { "sync1", 1 }, { "wave1", saw }, { "tune1", -5 }, { "tune3", -12 }, { "level3", 0 }, { "cutoff", 2500 },
            { "decay1", 250 }, { "sustain1", 0.3f }, { "release1", 50 }, { "mode", single } } },
        { "Fat Two Voice Bass", "8-Bit Computer basses", { { "wave1", saw }, { "tune1", -12 }, { "level2", 0.8f }, { "wave2", pulse }, { "tune2", -24 },
            { "width2", 0.4f }, { "cutoff", 700 }, { "resonance", 0.4f }, { "envelope", 35 }, { "filterDecay", 300 }, { "sustain1", 0.5f }, { "sustain2", 0.5f },
            { "mode", singleJoined }, { "glide", 40 } } },
        { "Wobble Disk", "8-Bit Computer basses", { { "wave1", saw }, { "tune1", -12 }, { "wobble", 0.7f }, { "wobbleRate", 4 }, { "cutoff", 600 }, { "resonance", 0.7f },
            { "sustain1", 0.9f }, { "release1", 80 }, { "mode", singleJoined }, { "glide", 40 } } },

        { "Computer Harpsi", "8-Bit Computer keys", { { "width1", 0.12f }, { "level2", 0.5f }, { "wave2", pulse }, { "tune2", 12 }, { "width2", 0.1f }, { "decay1", 700 },
            { "sustain1", 0 }, { "decay2", 500 }, { "sustain2", 0 }, { "release1", 150 }, { "release2", 150 }, { "cutoff", 9000 } } },
        { "Triangle Bells", "8-Bit Computer keys", { { "wave1", triangle }, { "ring1", 1 }, { "tune3", 19 }, { "level3", 0 }, { "decay1", 1200 }, { "sustain1", 0 },
            { "release1", 900 }, { "cutoff", 9000 } } },
        { "Soft Disk Pad", "8-Bit Computer keys", { { "wave1", triangleSaw }, { "level2", 0.6f }, { "wave2", saw }, { "fine2", 10 }, { "attack1", 500 },
            { "attack2", 700 }, { "sustain1", 0.7f }, { "sustain2", 0.7f }, { "release1", 1500 }, { "release2", 1800 }, { "cutoff", 1400 }, { "resonance", 0.2f },
            { "sweep", 0.3f } } },
        { "Bandpass Strings", "8-Bit Computer keys", { { "wave1", saw }, { "level2", 0.8f }, { "wave2", saw }, { "fine2", 12 }, { "filterType", bandPass },
            { "cutoff", 1500 }, { "resonance", 0.4f }, { "attack1", 250 }, { "attack2", 300 }, { "sustain1", 0.8f }, { "sustain2", 0.8f }, { "release1", 700 },
            { "release2", 800 } } },
        { "Pulse Accordion", "8-Bit Computer keys", { { "width1", 0.3f }, { "level2", 0.7f }, { "wave2", pulse }, { "fine2", 16 }, { "width2", 0.35f }, { "attack1", 40 },
            { "attack2", 40 }, { "sustain1", 0.9f }, { "sustain2", 0.9f }, { "release1", 80 }, { "release2", 80 }, { "cutoff", 5000 } } },
        { "Quiet Terminal", "8-Bit Computer keys", { { "wave1", trianglePulse }, { "width1", 0.5f }, { "decay1", 500 }, { "sustain1", 0.1f }, { "release1", 300 },
            { "cutoff", 2500 }, { "model", late }, { "touch", 0.6f } } },

        { "Disk Tom", "8-Bit Computer drums and effects", { { "wave1", triangle }, { "startWave", asNoise }, { "startTime", 15 }, { "pitchDrop", 14 },
            { "pitchDropTime", 180 }, { "decay1", 350 }, { "sustain1", 0 }, { "release1", 200 }, { "cutoff", 5000 } } },
        { "Computer Clap", "8-Bit Computer drums and effects", { { "wave1", noise }, { "filterType", bandPass }, { "cutoff", 1800 }, { "resonance", 0.4f },
            { "decay1", 180 }, { "sustain1", 0 }, { "release1", 120 }, { "tune1", 24 } } },
        { "Reading Sectors", "8-Bit Computer drums and effects", { { "wave1", noise }, { "ornament", trill }, { "ornamentLoops", 1 }, { "ornamentSpeed", 14 },
            { "sustain1", 0.7f }, { "release1", 40 }, { "filterType", bandPass }, { "cutoff", 2500 }, { "resonance", 0.7f }, { "wobble", 0.5f }, { "wobbleRate", 6 } } },
        { "Robot Greeting", "8-Bit Computer drums and effects", { { "ring1", 1 }, { "wave1", triangle }, { "tune3", -17 }, { "level3", 0 }, { "ornament", turn },
            { "ornamentSpeed", 9 }, { "filterType", lowBand }, { "cutoff", 1500 }, { "resonance", 0.6f }, { "sustain1", 0.8f }, { "release1", 80 }, { "mode", single } } },
        { "Depth Charge", "8-Bit Computer drums and effects", { { "wave1", noise }, { "tune1", -12 }, { "cutoff", 700 }, { "resonance", 0.4f }, { "envelope", -40 },
            { "filterDecay", 1500 }, { "decay1", 2500 }, { "sustain1", 0 }, { "release1", 1200 }, { "pitchDrop", 24 }, { "pitchDropTime", 1200 } } },
        { "Teleport", "8-Bit Computer drums and effects", { { "wave1", pulse }, { "sync1", 1 }, { "tune3", 0 }, { "level3", 0 }, { "pitchDrop", -36 },
            { "pitchDropTime", 800 }, { "sweep", 1 }, { "sweepRate", 9 }, { "decay1", 1200 }, { "sustain1", 0 }, { "release1", 300 }, { "cutoff", 8000 } } },
    };
    return sounds;
}

} // namespace ek
