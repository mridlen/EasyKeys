#include "Console8Module.h"

namespace ek
{

static constexpr float duties[] { 0.125f, 0.25f, 0.5f, 0.75f };

Console8Module::Console8Module()
    : ChipModule ({ "console8", "8-Bit Console", "Two pulses, a triangle and noise: game music of the 1980s", 0xffff7a6b, true }, 8, "One chip")
{
    for (int i = 0; i < 2; ++i)
    {
        const auto n = juce::String (i + 1), name = "Pulse " + n + " ";
        duty[i] = &add (Param::choice ("duty" + n, name + "width", { "12.5%", "25%", "50%", "75%" }, i == 0 ? 2 : 1));
        tune[i] = &add (Param::linear ("tune" + n, name + "tune", -36.0f, 36.0f, 0.0f, "st"));
        fine[i] = &add (Param::linear ("fine" + n, name + "fine tune", -50.0f, 50.0f, 0.0f, "ct"));
        level[i] = &add (Param::percent ("level" + n, name + "level", i == 0 ? 0.8f : 0.0f));
    }
    startDuty = &add (Param::choice ("startDuty", "Pulses start as", { "Themselves", "12.5%", "25%", "50%" }, 0));
    startTime = &add (Param::logarithmic ("startTime", "For the first", 8.0f, 400.0f, 33.0f, "ms"));
    adsr[0] = &add (Param::logarithmic ("attack", "Attack", 1.0f, 3000.0f, 1.0f, "ms"));
    adsr[1] = &add (Param::logarithmic ("decay", "Decay", 5.0f, 8000.0f, 400.0f, "ms"));
    adsr[2] = &add (Param::percent ("sustain", "Sustain", 0.6f));
    adsr[3] = &add (Param::logarithmic ("release", "Release", 5.0f, 5000.0f, 60.0f, "ms"));
    stepped = &add (Param::toggle ("stepped", "Volume in sixteen steps", true));
    echo = &add (Param::linear ("echo", "Pulse 2 echoes pulse 1 after", 0.0f, 500.0f, 0.0f, "ms"));

    triLevel = &add (Param::percent ("triangle", "Triangle level", 0.0f));
    triTune = &add (Param::linear ("triangleTune", "Triangle tune", -36.0f, 36.0f, -12.0f, "st"));
    auto s = Param::logarithmic ("triangleTime", "Triangle plays for", 20.0f, 3000.0f, 3000.0f, "ms");
    s.toText = [f = s.toText] (float n) { return n >= 1.0f ? juce::String ("Held") : f (n); };
    triLength = &add (std::move (s));
    noiseLevel = &add (Param::percent ("noise", "Noise level", 0.0f));
    noisePitch = &add (Param::linear ("noisePitch", "Noise pitch", 0.0f, 15.0f, 11.0f, "", 0));
    noiseShort = &add (Param::toggle ("noiseShort", "Metallic noise", false));
    noiseFollow = &add (Param::toggle ("noiseFollow", "Noise follows the keys", false));
    auto t = Param::logarithmic ("noiseDecay", "Noise decay", 10.0f, 3000.0f, 120.0f, "ms");
    t.toText = [f = t.toText] (float n) { return n >= 1.0f ? juce::String ("Held") : f (n); };
    noiseDecay = &add (std::move (t));
    chipTuning = &add (Param::toggle ("chipTuning", "The chip's own tuning", false));
    addPlaying();

    // The chips that some cartridges had beside the console's own. All silent unless asked for
    const juce::StringArray widths { "6%", "12.5%", "19%", "25%", "31%", "37.5%", "44%", "50%" };
    const char* const ids[] { "pulse3", "pulse4", "saw", "disk", "short" };
    const char* const names[] { "Pulse 3 ", "Pulse 4 ", "Saw ", "Disk wave ", "Short wave " };
    for (int i = 0; i < 5; ++i)
    {
        const juce::String id (ids[i]), name (names[i]);
        if (i < 2) moreWidth[i] = &add (Param::choice (id + "Width", name + "width", widths, i == 0 ? 7 : 4));
        moreTune[i] = &add (Param::linear (id + "Tune", name + "tune", -36.0f, 36.0f, 0.0f, "st"));
        moreFine[i] = &add (Param::linear (id + "Fine", name + "fine tune", -50.0f, 50.0f, 0.0f, "ct"));
        moreLevel[i] = &add (Param::percent (id, name + "level", 0.0f));
    }
    auto withoutMine = chip::waveNames();
    withoutMine.removeString ("My own");
    diskWave = &add (Param::choice ("diskWave", "Disk wave", withoutMine, 9));
    diskBend = &add (Param::percent ("diskBend", "Disk wave is bent", 0.0f));
    diskBendRate = &add (Param::logarithmic ("diskBendRate", "Speed of the bending", 0.5f, 800.0f, 6.0f, "Hz"));
    diskBendFollow = &add (Param::toggle ("diskBendFollow", "Its bending follows the keys", false));
    shortWave = &add (Param::choice ("shortWave", "Short wave", withoutMine, 2));
    shortLength = &add (Param::choice ("shortLength", "Steps of the short wave", { "32 steps", "16 steps", "8 steps", "4 steps" }, 1));
}

std::vector<Page> Console8Module::panel()
{
    const auto one = [] (Control c) { Cell cell; cell.controls = { std::move (c) }; return cell; };
    const auto text = [] (const char* t) { Cell cell; cell.text = t; return cell; };
    Section pulses { "Pulses", 460.0f, {} }, envelope { "Their volume", 330.0f, {} };
    pulses.ruled = true;
    pulses.columns = { 28, 86, 60, 60, 60, 96, 60 };
    envelope.columns = { 80, 80, 80, 80 };
    pulses.grid = { { text ("1"), one ({ "duty1", "" }), one ({ "tune1", "Tune" }), one ({ "fine1", "Fine" }), one ({ "level1", "Level" }), one ({ "startDuty", "", { "Same", "12.5%", "25%", "50%" } }), one ({ "startTime", "At first" }) },
                    { text ("2"), one ({ "duty2", "" }), one ({ "tune2", "Tune" }), one ({ "fine2", "Fine" }), one ({ "level2", "Level" }), text ("Echo of 1"), one ({ "echo", "After" }) } };
    envelope.grid = { { one ({ "attack", "Attack" }), one ({ "decay", "Decay" }), one ({ "sustain", "Sustain" }), one ({ "release", "Release" }) } };
    envelope.corner = { "stepped", "16 steps" };
    return { { "Chip", {
                 { pulses, envelope },
                 { { "Triangle", 1.0f, { { { "chipTuning", "The chip's own tuning" } }, { { "triangle", "Level" }, { "triangleTune", "Tune" }, { "triangleTime", "Plays for" } } } },
                   { "Noise", 1.0f, { { { "noiseShort", "Metallic" }, { "noiseFollow", "Follows keys" } }, { { "noise", "Level" }, { "noisePitch", "Pitch" }, { "noiseDecay", "Decay" } } } } } } },
             { "Cartridge", {
                 { { "Three more channels: two pulses with eight widths, and a saw", 1.0f, {
                     { { "pulse3Width", "" }, { "pulse4Width", "" } },
                     { { "pulse3", "Pulse 3" }, { "pulse3Tune", "Tune" }, { "pulse3Fine", "Fine" }, { "pulse4", "Pulse 4" }, { "pulse4Tune", "Tune" }, { "pulse4Fine", "Fine" }, { "saw", "Saw" }, { "sawTune", "Tune" }, { "sawFine", "Fine" } } } } },
                 { { "The disk drive's wave, which can be bent", 1.0f, { { { "diskWave", "" }, { "diskBendFollow", "Follows keys" } }, { { "disk", "Level" }, { "diskTune", "Tune" }, { "diskFine", "Fine" }, { "diskBend", "Bent" }, { "diskBendRate", "Speed" } } } },
                   { "Short wave", 0.7f, { { { "shortWave", "" }, { "shortLength", "" } }, { { "short", "Level" }, { "shortTune", "Tune" }, { "shortFine", "Fine" } } } } } } },
             ornamentPage(), playingPage() };
}

//==============================================================================
void Console8Module::quieten (int n)
{
    auto& s = sounds[(size_t) n];
    s.pulses = {};
    s.volume.fill (0.0f);
    s.contour.level = 0.0f;
    s.contour.rising = false;
    for (auto& f : s.frames) f.volume = 0.0f;
    s.left = 0;
    s.frameTurn = 1.0f;
    s.triangle = s.hiss = s.noiseLevel = 0.0f;
    s.more = {};
    s.moreVolume.fill (0.0f);
}

void Console8Module::strike (int n, bool afresh)
{
    if (! afresh) return;
    auto& s = sounds[(size_t) n];
    s.contour.rising = true;
    s.noiseLevel = 1.0f;
}

void Console8Module::newBlock()
{
    static constexpr float periods[] { 4068, 2034, 1016, 762, 508, 380, 254, 202, 160, 128, 96, 64, 32, 16, 8, 4 };
    for (int i = 0; i < 2; ++i)
    {
        now.duty[i] = duties[juce::jlimit (0, 3, duty[i]->choiceIndex())];
        now.tune[i] = std::round (tune[i]->natural()) + 0.01f * fine[i]->natural();
        now.level[i] = level[i]->get();
    }
    now.startDuty = startDuty->choiceIndex() == 0 ? 0.0f : duties[juce::jlimit (0, 2, startDuty->choiceIndex() - 1)];
    now.startTime = startTime->natural() * 0.001f;
    now.stepped = stepped->isOn();
    now.echo = juce::jlimit (0, numFrames - 2, juce::roundToInt (echo->natural() * 0.001f * frameHz));
    now.tri = triLevel->get();
    now.triTune = std::round (triTune->natural());
    now.triTime = triLength->get() >= 1.0f ? 1.0e9f : triLength->natural() * 0.001f;
    now.noise = noiseLevel->get();
    now.noiseHz = 1789773.0f / periods[juce::jlimit (0, 15, juce::roundToInt (noisePitch->natural()))];
    now.noiseFade = noiseDecay->get() >= 1.0f ? 0.0f : stepOf (noiseDecay->natural() / 3.0f);
    now.isShort = noiseShort->isOn();
    now.follows = noiseFollow->isOn();
    now.chipTuned = chipTuning->isOn();
    for (auto& s : sounds) setContour (s.contour, adsr);

    now.anyMore = false;
    for (int i = 0; i < 5; ++i)
    {
        now.moreTune[i] = std::round (moreTune[i]->natural()) + 0.01f * moreFine[i]->natural();
        now.moreLevel[i] = moreLevel[i]->get();
        now.anyMore = now.anyMore || now.moreLevel[i] > 0.0f;
        if (i < 2) now.moreWidth[i] = (float) (moreWidth[i]->choiceIndex() + 1) / 16.0f;
    }
    if (! now.anyMore) return;
    const auto fill = [] (chip::Wave& to, int which, int steps, int heights)
    {
        const auto& from = chip::waves()[(size_t) which].second;
        const auto each = chip::waveSteps / steps;
        auto middle = 0.0f;
        for (int i = 0; i < steps; ++i)
        {
            auto sum = 0.0f;
            for (int k = 0; k < each; ++k) sum += from[(size_t) (i * each + k)] / (float) each;
            to[(size_t) i] = chip::rounded (sum, heights);
            middle += to[(size_t) i] / (float) steps;
        }
        for (int i = 0; i < steps; ++i) to[(size_t) i] -= middle;
    };
    fill (now.disk, diskWave->choiceIndex(), 32, 64);
    now.shortSteps = 32 >> shortLength->choiceIndex();
    fill (now.small, shortWave->choiceIndex(), now.shortSteps, 16);
    now.bend = 2.0f * diskBend->get() * diskBend->get();
    now.bendStep = diskBendRate->natural() / rate;
    now.bendFollows = diskBendFollow->isOn();
}

float Console8Module::tuned (float hz, int perTurn) const noexcept
{
    if (! now.chipTuned) return hz;
    const auto count = 1789773.0f / (float) perTurn; // the clock, over how much of it a turn takes at the least
    return count / (1.0f + juce::jlimit (7.0f, 2047.0f, std::round (count / hz) - 1.0f));
}

ChipModule::Sides Console8Module::render (int n, float pitch, bool& finished)
{
    auto& s = sounds[(size_t) n];
    const auto& key = keyOf (n);
    const auto isShared = playMode() == shared;
    const auto ease = 1.0f / (0.0007f * rate); // so that steps in volume don't click

    // The volume of the pulses, sixteen steps of it, and both their pitches as they were for the echo
    const auto level = s.contour.next (key.gate);
    s.frameTurn += frameHz / rate;
    if (s.frameTurn >= 1.0f)
    {
        s.frameTurn -= 1.0f;
        s.frame = (s.frame + 1) % numFrames;
        s.frames[(size_t) s.frame].volume = now.stepped ? std::round (level * 15.0f) / 15.0f : level;
        s.frames[(size_t) s.frame].pitch = pitch;
        s.left = level > 1.0e-3f || key.gate ? now.echo + 8 : juce::jmax (0, s.left - 1);
    }
    s.frames[(size_t) s.frame].pitch = pitch;

    float sum = 0.0f;
    for (int i = 0; i < 2; ++i)
    {
        const auto& f = s.frames[(size_t) ((s.frame - (i == 1 && ! isShared ? now.echo : 0) + numFrames) % numFrames)];
        const auto width = now.startDuty > 0.0f && key.since < now.startTime ? now.startDuty : now.duty[i];
        const auto step = juce::jlimit (1.0e-6f, 0.25f, tuned (hzOf (f.pitch + now.tune[i]), 16) / rate);
        auto& o = s.pulses[(size_t) i];
        o.next (step, width, -1.0f);
        auto& v = s.volume[(size_t) i];
        const auto target = isShared && i != n ? 0.0f : f.volume * now.level[i];
        v += (target - v) * ease;
        sum += 0.8f * v * (o.pulse - (2.0f * width - 1.0f));
    }

    // The triangle has no volume, only on and off. Sixteen steps down and sixteen up; what is heard is the
    // middle of each sample's stretch of them, so that they don't whistle.
    if (now.tri > 0.0f || s.triangle > 0.0f)
    {
        const auto on = key.gate && key.since < now.triTime && (! isShared || n == 2);
        s.triangle += ((on ? now.tri : 0.0f) - s.triangle) * ease;
        if (! on && s.triangle < 1.0e-4f) s.triangle = 0.0f;
        const auto step = (double) juce::jlimit (1.0e-6f, 0.25f, tuned (hzOf (pitch + now.triTune), 32) / rate) * 32.0;
        const auto height = [] (int k) { k &= 31; return (float) (k < 16 ? 15 - k : k - 16) / 7.5f - 1.0f; };
        auto from = s.steps, togo = step;
        float area = 0.0f;
        while (togo > 1.0e-9)
        {
            const auto k = std::floor (from), part = juce::jmin (togo, k + 1.0 - from);
            area += height ((int) k) * (float) part;
            from = part < togo ? k + 1.0 : from + part;
            togo -= part;
        }
        s.steps = from >= 32.0 ? from - 32.0 : from;
        sum += 1.2f * s.triangle * area / (float) step;
    }

    if (now.noise > 0.0f || s.hiss > 0.0f)
    {
        const auto hz = juce::jlimit (50.0f, 460000.0f, now.follows ? now.noiseHz * std::exp2 ((pitch - 60.0f) / 12.0f) : now.noiseHz);
        s.noiseTurn += hz / rate;
        float got = 0.0f;
        int count = 0;
        while (s.noiseTurn >= 1.0f)
        {
            s.noiseTurn -= 1.0f;
            const auto in = (s.bits ^ (s.bits >> (now.isShort ? 6 : 1))) & 1u;
            s.bits = (s.bits >> 1) | (in << 14);
            got += (s.bits & 1u) != 0 ? 1.0f : -1.0f;
            ++count;
        }
        if (count > 0) s.noiseNow = got / (float) count;
        s.noiseLevel -= s.noiseLevel * now.noiseFade;
        auto v = key.gate && (! isShared || n == 0) ? s.noiseLevel : 0.0f; // sharing, it goes with the first key
        if (now.stepped) v = std::round (v * 15.0f) / 15.0f;
        s.hiss += (v * now.noise - s.hiss) * ease;
        if (v <= 0.0f && s.hiss < 1.0e-4f) s.hiss = 0.0f;
        sum += 0.7f * s.hiss * s.noiseNow;
    }

    const auto moreHeard = [&s] { return *std::max_element (s.moreVolume.begin(), s.moreVolume.end()) >= 1.0e-4f; };
    if (now.anyMore || moreHeard())
    {
        const auto volume = s.frames[(size_t) s.frame].volume;
        for (size_t i = 0; i < 5; ++i)
        {
            auto& v = s.moreVolume[i];
            v += (volume * now.moreLevel[i] - v) * ease;
            if (v < 1.0e-5f) continue;
            const auto step = juce::jlimit (1.0e-6f, 0.25f, tuned (hzOf (pitch + now.moreTune[i]), i == 2 ? 14 : 16) / rate);
            if (i < 2)
            {
                s.more[i].next (step, now.moreWidth[i], -1.0f);
                sum += 0.8f * v * (s.more[i].pulse - (2.0f * now.moreWidth[i] - 1.0f));
            }
            else if (i == 2) // it adds up in seven steps, and falls
                sum += 0.9f * v * chip::stretch ([] (int k) { return (float) (k - 3) / 3.0f; }, 7, s.moreAt[0], (double) step * 7.0);
            else if (i == 3)
            {
                s.bendTurn += now.bendFollows ? now.bendStep * std::exp2 ((pitch - 60.0f) / 12.0f) : now.bendStep;
                s.bendTurn -= std::floor (s.bendTurn);
                const auto bent = juce::jmax (0.02f, 1.0f + now.bend * (1.0f - 4.0f * std::abs (s.bendTurn - 0.5f)));
                sum += 0.9f * v * chip::stretch ([this] (int k) { return now.disk[(size_t) (k & 31)]; }, 32, s.moreAt[1], (double) juce::jmin (0.25f, step * bent) * 32.0);
            }
            else
            {
                if (s.moreAt[2] >= (double) now.shortSteps) s.moreAt[2] = 0.0;
                sum += 0.9f * v * chip::stretch ([this] (int k) { return now.small[(size_t) (k & 31)]; }, now.shortSteps, s.moreAt[2], (double) step * now.shortSteps);
            }
        }
    }

    finished = s.left == 0 && s.volume[0] < 1.0e-4f && s.volume[1] < 1.0e-4f && s.triangle <= 0.0f && s.hiss <= 0.0f && ! moreHeard();
    sum *= 0.28f;
    return { sum, sum };
}

//==============================================================================
const std::vector<Console8Sound>& console8Sounds()
{
    enum { eighth, quarter, halfWide, threeQuarters };
    enum { themselves, startEighth, startQuarter, startHalf };
    enum { inChords, single, singleJoined, threeKeys };
    enum { none, halfUp, above, slideUp, flick, below, fifthOctave, mordent, turn, trill, major, minor, majorFall, minorFall, seventh, suspended, octaves, fallingOctaves, mine };
    static const std::vector<Console8Sound> sounds {
        // Leads
        { "Hero Lead", "8-Bit Console leads", { { "duty1", quarter }, { "level2", 0.45f }, { "duty2", quarter }, { "echo", 130 }, { "sustain", 0.7f }, { "vibrato", 0.35f }, { "ornament", halfUp }, { "ornamentSpeed", 40 }, { "mode", single } } },
        { "Square and True", "8-Bit Console leads", { { "duty1", halfWide }, { "startDuty", startEighth }, { "startTime", 30 }, { "sustain", 0.65f }, { "vibrato", 0.4f }, { "vibratoDelay", 300 }, { "volume", -1 } } },
        { "Castle Lead", "8-Bit Console leads", { { "duty1", eighth }, { "level2", 0.6f }, { "duty2", halfWide }, { "fine2", 9 }, { "decay", 250 }, { "sustain", 0.5f }, { "release", 180 }, { "ornament", flick }, { "ornamentSpeed", 60 }, { "vibrato", 0.3f }, { "mode", single } } },
        { "Side Scroller", "8-Bit Console leads", { { "duty1", quarter }, { "ornament", slideUp }, { "ornamentSpeed", 50 }, { "level2", 0.6f }, { "tune2", 12 }, { "sustain", 0.6f }, { "glide", 30 }, { "vibrato", 0.3f }, { "mode", singleJoined } } },
        { "Triangle Flute", "8-Bit Console leads", { { "level1", 0 }, { "triangle", 0.9f }, { "triangleTune", 12 }, { "ornament", above }, { "ornamentSpeed", 45 }, { "vibrato", 0.45f }, { "vibratoDelay", 200 }, { "volume", -1 } } },

        // Ornaments that make chords of one voice
        { "Major Flicker", "8-Bit Console arpeggios", { { "ornament", major }, { "ornamentLoops", 1 }, { "ornamentSpeed", 60 }, { "duty1", quarter }, { "decay", 700 }, { "sustain", 0.4f }, { "release", 200 }, { "volume", 1 } } },
        { "Minor Flicker", "8-Bit Console arpeggios", { { "ornament", minor }, { "ornamentLoops", 1 }, { "ornamentSpeed", 60 }, { "duty1", quarter }, { "decay", 700 }, { "sustain", 0.4f }, { "release", 200 }, { "volume", 1 } } },
        { "Treasure Found", "8-Bit Console arpeggios", { { "ornament", mine }, { "ornamentLength", 6 }, { "ornamentSpeed", 14 }, { "ornament1", -12 }, { "ornament2", -8 }, { "ornament3", -5 }, { "ornament4", 0 }, { "ornament5", 4 }, { "ornament6", 7 }, { "level2", 0.5f }, { "duty2", eighth }, { "echo", 200 }, { "decay", 1500 }, { "sustain", 0.4f }, { "release", 300 } } },
        { "Waterfall", "8-Bit Console arpeggios", { { "ornament", minorFall }, { "ornamentLoops", 1 }, { "ornamentFollow", 5 }, { "duty1", eighth }, { "level2", 0.5f }, { "duty2", eighth }, { "echo", 250 }, { "attack", 200 }, { "sustain", 0.7f }, { "release", 600 }, { "volume", -1 } } },
        { "Broken Octaves", "8-Bit Console arpeggios", { { "ornament", octaves }, { "ornamentLoops", 1 }, { "ornamentFollow", 3 }, { "duty1", halfWide }, { "triangle", 0.6f }, { "sustain", 0.7f }, { "mode", single } } },

        // Basses
        { "Underground", "8-Bit Console basses", { { "level1", 0 }, { "triangle", 1 }, { "triangleTune", -12 }, { "mode", single }, { "volume", 1 } } },
        { "Pick Triangle", "8-Bit Console basses", { { "level1", 0.35f }, { "duty1", eighth }, { "tune1", -12 }, { "decay", 90 }, { "sustain", 0 }, { "triangle", 1 }, { "triangleTune", -12 }, { "mode", single } } },
        { "Boss Bass", "8-Bit Console basses", { { "duty1", quarter }, { "tune1", -12 }, { "level2", 0.7f }, { "duty2", halfWide }, { "tune2", -12 }, { "fine2", 12 }, { "triangle", 0.7f }, { "triangleTune", -24 }, { "decay", 300 }, { "sustain", 0.5f }, { "release", 40 }, { "mode", single } } },
        { "Tom and Bass", "8-Bit Console basses", { { "level1", 0 }, { "triangle", 1 }, { "triangleTune", -12 }, { "pitchDrop", 24 }, { "pitchDropTime", 40 }, { "noise", 0.4f }, { "noisePitch", 9 }, { "noiseDecay", 60 }, { "mode", single } } },

        // Keys and the whole chip
        { "Village Keys", "8-Bit Console keys", { { "duty1", halfWide }, { "decay", 500 }, { "sustain", 0.1f }, { "release", 150 }, { "triangle", 0.35f }, { "triangleTune", 0 }, { "triangleTime", 150 }, { "volume", 2 } } },
        { "Pipe Bells", "8-Bit Console keys", { { "duty1", eighth }, { "tune1", 12 }, { "level2", 0.4f }, { "duty2", halfWide }, { "tune2", 24 }, { "decay", 1200 }, { "sustain", 0 }, { "release", 900 }, { "ornament", below }, { "ornamentSpeed", 100 }, { "volume", -2 } } },
        { "Three Keys, One Console", "8-Bit Console keys", { { "mode", threeKeys }, { "duty1", quarter }, { "level2", 0.8f }, { "duty2", halfWide }, { "triangle", 0.9f }, { "triangleTune", -12 }, { "vibrato", 0.25f }, { "ornament", halfUp }, { "ornamentSpeed", 60 }, { "sustain", 0.6f } } },
        { "Soft Save Screen", "8-Bit Console keys", { { "duty1", halfWide }, { "level2", 0.6f }, { "duty2", halfWide }, { "fine2", 7 }, { "attack", 350 }, { "sustain", 0.6f }, { "release", 700 }, { "stepped", 0 }, { "vibrato", 0.25f } } },

        // Drums and effects
        { "Closed Hat", "8-Bit Console drums and effects", { { "level1", 0 }, { "noise", 1 }, { "noisePitch", 14 }, { "noiseDecay", 60 }, { "volume", 4.5f } } },
        { "Console Snare", "8-Bit Console drums and effects", { { "level1", 0 }, { "noise", 1 }, { "noisePitch", 10 }, { "noiseDecay", 200 }, { "triangle", 0.8f }, { "triangleTune", 0 }, { "triangleTime", 40 }, { "pitchDrop", 12 }, { "pitchDropTime", 40 }, { "volume", -2 } } },
        { "Console Kick", "8-Bit Console drums and effects", { { "level1", 0 }, { "triangle", 1 }, { "triangleTune", -24 }, { "triangleTime", 170 }, { "pitchDrop", 36 }, { "pitchDropTime", 90 }, { "noise", 0.5f }, { "noisePitch", 7 }, { "noiseDecay", 20 }, { "volume", 1 } } },
        { "Extra Coin", "8-Bit Console drums and effects", { { "duty1", halfWide }, { "tune1", 24 }, { "ornament", mine }, { "ornamentLength", 1 }, { "ornament1", -5 }, { "ornamentSpeed", 12 }, { "decay", 900 }, { "sustain", 0 }, { "release", 600 }, { "volume", 3 } } },
        { "Big Jump", "8-Bit Console drums and effects", { { "duty1", halfWide }, { "startDuty", startQuarter }, { "pitchDrop", -24 }, { "pitchDropTime", 300 }, { "decay", 450 }, { "sustain", 0 }, { "release", 250 }, { "volume", 4 } } },
        { "Robot Teeth", "8-Bit Console drums and effects", { { "level1", 0.3f }, { "duty1", eighth }, { "noise", 0.9f }, { "noiseShort", 1 }, { "noiseFollow", 1 }, { "noisePitch", 10 }, { "noiseDecay", 3000 }, { "sustain", 0.8f }, { "volume", -1 } } },
        { "Fortress Blast", "8-Bit Console drums and effects", { { "level1", 0 }, { "noise", 1 }, { "noisePitch", 6 }, { "noiseFollow", 1 }, { "pitchDrop", 30 }, { "pitchDropTime", 500 }, { "noiseDecay", 1400 }, { "volume", 1 } } },

        { "Princess Lead", "8-Bit Console leads", { { "duty1", halfWide }, { "triangle", 0.4f }, { "triangleTune", 0 }, { "decay", 600 }, { "sustain", 0.4f },
            { "release", 120 }, { "vibrato", 0.25f }, { "vibratoDelay", 400 }, { "echo", 180 } } },
        { "Racing Lead", "8-Bit Console leads", { { "duty1", eighth }, { "level2", 0.7f }, { "duty2", eighth }, { "fine2", 14 }, { "sustain", 0.8f }, { "vibrato", 0.3f },
            { "mode", singleJoined }, { "glide", 45 } } },
        { "Dungeon Solo", "8-Bit Console leads", { { "duty1", threeQuarters }, { "startDuty", startEighth }, { "startTime", 60 }, { "sustain", 0.7f },
            { "ornament", below }, { "ornamentSpeed", 45 }, { "vibrato", 0.4f }, { "mode", single } } },
        { "Octave Hero", "8-Bit Console leads", { { "duty1", quarter }, { "level2", 0.5f }, { "duty2", halfWide }, { "tune2", -12 }, { "sustain", 0.75f },
            { "ornament", flick }, { "ornamentSpeed", 55 }, { "mode", single }, { "glide", 15 } } },
        { "Night Sky Whistle", "8-Bit Console leads", { { "level1", 0 }, { "triangle", 0.9f }, { "triangleTune", 24 }, { "attack", 30 }, { "release", 220 },
            { "vibrato", 0.5f }, { "vibratoRate", 5 }, { "ornament", none }, { "echo", 220 } } },

        { "Seventh Heaven", "8-Bit Console arpeggios", { { "ornament", seventh }, { "ornamentLoops", 1 }, { "ornamentSpeed", 55 }, { "duty1", eighth }, { "decay", 900 },
            { "sustain", 0.35f }, { "release", 250 } } },
        { "Suspended Pixel", "8-Bit Console arpeggios", { { "ornament", suspended }, { "ornamentLoops", 1 }, { "ornamentSpeed", 50 }, { "duty1", halfWide },
            { "sustain", 0.5f }, { "release", 180 }, { "echo", 160 } } },
        { "Major Tumble", "8-Bit Console arpeggios", { { "ornament", majorFall }, { "ornamentLoops", 1 }, { "ornamentSpeed", 40 }, { "duty1", quarter },
            { "level2", 0.4f }, { "duty2", eighth }, { "tune2", 12 }, { "decay", 800 }, { "sustain", 0.3f }, { "release", 250 } } },
        { "Menu Cursor", "8-Bit Console arpeggios", { { "ornament", octaves }, { "ornamentLoops", 0 }, { "ornamentSpeed", 45 }, { "duty1", quarter }, { "decay", 180 },
            { "sustain", 0 }, { "release", 60 } } },

        { "Square Floor Bass", "8-Bit Console basses", { { "duty1", halfWide }, { "tune1", -12 }, { "level2", 0.5f }, { "duty2", halfWide }, { "tune2", -12 },
            { "fine2", 7 }, { "decay", 300 }, { "sustain", 0.4f }, { "release", 40 }, { "mode", single } } },
        { "Growl Pixel Bass", "8-Bit Console basses", { { "duty1", eighth }, { "tune1", -24 }, { "triangle", 0.8f }, { "triangleTune", -12 }, { "decay", 350 },
            { "sustain", 0.5f }, { "release", 50 }, { "mode", single } } },
        { "Slap Pixel", "8-Bit Console basses", { { "duty1", quarter }, { "tune1", -12 }, { "noise", 0.4f }, { "noisePitch", 13 }, { "noiseDecay", 25 },
            { "startDuty", startEighth }, { "startTime", 20 }, { "decay", 220 }, { "sustain", 0.15f }, { "release", 40 }, { "mode", single } } },
        { "Sliding Tri Bass", "8-Bit Console basses", { { "level1", 0.45f }, { "triangle", 1 }, { "triangleTune", -12 }, { "glide", 90 }, { "mode", singleJoined },
            { "release", 60 }, { "pitchDrop", 0 }, { "duty1", eighth }, { "tune1", -12 }, { "attack", 20 } } },

        { "Pixel Harpsichord", "8-Bit Console keys", { { "duty1", eighth }, { "level2", 0.5f }, { "duty2", eighth }, { "tune2", 12 }, { "decay", 500 }, { "sustain", 0 },
            { "release", 120 }, { "touch", 0.1f } } },
        { "Rain On Pixels", "8-Bit Console keys", { { "duty1", quarter }, { "decay", 220 }, { "sustain", 0 }, { "release", 200 }, { "echo", 260 }, { "level2", 0.35f },
            { "duty2", eighth }, { "tune2", 19 } } },
        { "Toy Organ", "8-Bit Console keys", { { "duty1", quarter }, { "level2", 0.5f }, { "duty2", eighth }, { "tune2", 19 }, { "triangle", 0.6f },
            { "triangleTune", 0 }, { "sustain", 1 }, { "release", 40 }, { "touch", 0 }, { "stepped", 0 } } },
        { "Sleepy Village", "8-Bit Console keys", { { "duty1", halfWide }, { "attack", 40 }, { "decay", 1200 }, { "sustain", 0.3f }, { "release", 500 },
            { "vibrato", 0.2f }, { "vibratoRate", 4.5f }, { "echo", 320 }, { "stepped", 0 } } },
        { "Marimba Pixel", "8-Bit Console keys", { { "level1", 0.35f }, { "duty1", halfWide }, { "triangle", 0.9f }, { "triangleTune", 0 }, { "triangleTime", 160 },
            { "decay", 90 }, { "sustain", 0 }, { "release", 80 } } },

        { "Open Hat", "8-Bit Console drums and effects", { { "level1", 0 }, { "noise", 0.9f }, { "noisePitch", 14 }, { "noiseDecay", 400 }, { "release", 300 },
            { "sustain", 0.5f } } },
        { "Power Up", "8-Bit Console drums and effects", { { "ornament", mine }, { "ornamentLength", 8 }, { "ornamentSpeed", 45 }, { "ornament1", 0 }, { "ornament2", 4 },
            { "ornament3", 7 }, { "ornament4", 12 }, { "ornament5", 5 }, { "ornament6", 9 }, { "ornament7", 12 }, { "ornament8", 17 }, { "duty1", quarter },
            { "sustain", 0.6f }, { "release", 120 } } },
        { "Falling In A Pit", "8-Bit Console drums and effects", { { "pitchDrop", 30 }, { "pitchDropTime", 900 }, { "duty1", halfWide }, { "decay", 1200 },
            { "sustain", 0 }, { "release", 200 } } },
        { "Metal Door", "8-Bit Console drums and effects", { { "level1", 0.3f }, { "duty1", eighth }, { "tune1", -24 }, { "noise", 0.9f }, { "noiseShort", 1 },
            { "noisePitch", 5 }, { "noiseDecay", 500 }, { "decay", 400 }, { "sustain", 0 }, { "release", 200 } } },
        { "Alien March", "8-Bit Console drums and effects", { { "duty1", eighth }, { "tune1", -24 }, { "ornament", mine }, { "ornamentLoops", 1 }, { "ornamentLength", 4 },
            { "ornamentSpeed", 5 }, { "ornament1", 0 }, { "ornament2", -2 }, { "ornament3", -4 }, { "ornament4", -5 }, { "sustain", 0.6f }, { "release", 30 },
            { "mode", single } } },
        { "Rocket Launch", "8-Bit Console drums and effects", { { "noise", 1 }, { "level1", 0 }, { "noisePitch", 6 }, { "noiseDecay", 3000 }, { "attack", 400 },
            { "sustain", 1 }, { "release", 900 } } },

        { "Pocket Trumpet", "8-Bit Console leads", { { "duty1", eighth }, { "startDuty", startHalf }, { "startTime", 90 }, { "attack", 15 }, { "sustain", 0.75f },
            { "release", 70 }, { "ornament", slideUp }, { "ornamentSpeed", 60 }, { "vibrato", 0.35f }, { "vibratoDelay", 350 }, { "mode", single }, { "level2", 0.4f }, { "duty2", quarter }, { "tune2", -12 } } },

        // With what cartridges and the disk drive added
        { "Vampire's Violin", "8-Bit Console with a cartridge", { { "level1", 0 }, { "saw", 0.8f }, { "pulse3", 0.5f }, { "pulse3Width", 3 }, { "pulse3Fine", 7 }, { "sustain", 0.8f }, { "vibrato", 0.4f }, { "ornament", slideUp }, { "mode", single } } },
        { "Three Extra Channels", "8-Bit Console with a cartridge", { { "level1", 0.4f }, { "duty1", quarter }, { "pulse3", 0.6f }, { "pulse3Width", 7 }, { "pulse3Fine", -7 }, { "pulse4", 0.6f }, { "pulse4Width", 2 }, { "pulse4Tune", 12 }, { "saw", 0.5f }, { "sawTune", -12 }, { "sustain", 0.6f }, { "vibrato", 0.2f } } },
        { "Whip Bass", "8-Bit Console with a cartridge", { { "level1", 0 }, { "saw", 0.9f }, { "sawTune", -24 }, { "triangle", 0.7f }, { "triangleTune", -12 }, { "decay", 350 }, { "sustain", 0.5f }, { "mode", single } } },
        { "Six Percent Lead", "8-Bit Console with a cartridge", { { "level1", 0 }, { "pulse3", 0.9f }, { "pulse3Width", 0 }, { "pulse4", 0.6f }, { "pulse4Width", 4 }, { "pulse4Fine", 10 }, { "sustain", 0.7f }, { "vibrato", 0.35f }, { "glide", 30 }, { "mode", singleJoined } } },
        { "Castle Organ Cartridge", "8-Bit Console with a cartridge", { { "level1", 0.5f }, { "duty1", halfWide }, { "pulse3", 0.6f }, { "pulse3Tune", 12 }, { "pulse4", 0.5f }, { "pulse4Width", 7 }, { "pulse4Tune", 19 }, { "saw", 0.4f }, { "sustain", 1 }, { "release", 30 }, { "touch", 0 } } },
        { "Saw String Pad", "8-Bit Console with a cartridge", { { "level1", 0 }, { "saw", 0.7f }, { "pulse3", 0.5f }, { "pulse3Width", 5 }, { "pulse3Fine", 9 }, { "pulse4", 0.5f }, { "pulse4Width", 3 }, { "pulse4Fine", -9 }, { "attack", 350 }, { "sustain", 0.8f }, { "release", 600 }, { "stepped", 0 } } },
        { "Disk Drive Bell", "8-Bit Console with a cartridge", { { "level1", 0 }, { "disk", 0.95f }, { "diskWave", 0 }, { "diskBend", 0.6f }, { "diskBendRate", 700 }, { "diskBendFollow", 1 }, { "decay", 1500 }, { "sustain", 0 }, { "release", 1000 }, { "stepped", 0 } } },
        { "Side B Flute", "8-Bit Console with a cartridge", { { "level1", 0 }, { "disk", 0.95f }, { "diskWave", 1 }, { "diskBend", 0.12f }, { "diskBendRate", 6 }, { "attack", 40 }, { "sustain", 0.85f }, { "release", 120 }, { "ornament", above }, { "ornamentSpeed", 50 }, { "mode", single } } },
        { "Fountain On Disk", "8-Bit Console with a cartridge", { { "level1", 0 }, { "disk", 0.9f }, { "diskWave", 9 }, { "ornament", minorFall }, { "ornamentLoops", 1 }, { "ornamentFollow", 5 }, { "sustain", 0.7f }, { "release", 500 } } },
        { "Growling Disk Bass", "8-Bit Console with a cartridge", { { "level1", 0 }, { "disk", 1 }, { "diskWave", 14 }, { "diskTune", -12 }, { "diskBend", 0.55f }, { "diskBendRate", 131 }, { "diskBendFollow", 1 }, { "sustain", 0.8f }, { "mode", single } } },
        { "Disk Choir", "8-Bit Console with a cartridge", { { "level1", 0 }, { "disk", 0.9f }, { "diskWave", 12 }, { "diskBend", 0.1f }, { "diskBendRate", 5 }, { "attack", 250 }, { "sustain", 0.8f }, { "release", 600 }, { "stepped", 0 }, { "short", 0.3f }, { "shortWave", 13 }, { "shortTune", 12 } } },
        { "Eight Steps", "8-Bit Console with a cartridge", { { "level1", 0 }, { "short", 0.95f }, { "shortWave", 2 }, { "shortLength", 2 }, { "decay", 700 }, { "sustain", 0.5f }, { "ornament", flick }, { "vibrato", 0.3f } } },
        { "Short Wave Marimba", "8-Bit Console with a cartridge", { { "level1", 0.25f }, { "duty1", eighth }, { "short", 0.95f }, { "shortWave", 14 }, { "decay", 350 }, { "sustain", 0 }, { "release", 250 } } },
        { "Everything Plugged In", "8-Bit Console with a cartridge", { { "level1", 0.5f }, { "duty1", quarter }, { "level2", 0.4f }, { "fine2", 8 }, { "triangle", 0.5f }, { "triangleTune", -12 }, { "saw", 0.4f }, { "sawFine", -6 }, { "disk", 0.4f }, { "diskTune", 12 }, { "short", 0.4f }, { "shortWave", 11 }, { "sustain", 0.6f }, { "release", 150 } } },
        { "Bent Out Of Shape", "8-Bit Console with a cartridge", { { "level1", 0 }, { "disk", 1 }, { "diskWave", 18 }, { "diskBend", 0.9f }, { "diskBendRate", 11 }, { "decay", 1500 }, { "sustain", 0.4f }, { "release", 400 } } },
    };
    return sounds;
}

} // namespace ek
