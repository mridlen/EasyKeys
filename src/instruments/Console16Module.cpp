#include "Console16Module.h"

namespace ek
{

const std::array<Console16Module::Arrangement, 8>& Console16Module::arrangements()
{
    static const std::array<Arrangement, 8> all { {
        { { { 0, 1, 2, 4 } }, 8 },       // 1 > 2 > 3 > 4
        { { { 0, 0, 3, 4 } }, 8 },       // 1 and 2 > 3 > 4
        { { { 0, 0, 2, 5 } }, 8 },       // 1, and 2 > 3, > 4
        { { { 0, 1, 0, 6 } }, 8 },       // 1 > 2, and 3, > 4
        { { { 0, 1, 0, 4 } }, 10 },      // 1 > 2, 3 > 4
        { { { 0, 1, 1, 1 } }, 14 },      // 1 > 2, 3 and 4
        { { { 0, 1, 0, 0 } }, 14 },      // 1 > 2, 3, 4
        { { { 0, 0, 0, 0 } }, 15 },      // all side by side
    } };
    return all;
}

Console16Module::Console16Module()
    : ChipModule ({ "console16", "16-Bit Console", "Four-operator FM and square waves: game music around 1990", 0xff5fb0ff, true }, numChannels, {})
{
    algorithm = &add (Param::choice ("algorithm", "Arrangement", { "1 > 2 > 3 > 4", "(1 + 2) > 3 > 4", "(1 + (2 > 3)) > 4", "((1 > 2) + 3) > 4", "1 > 2, 3 > 4", "1 > (2, 3, 4)", "1 > 2, 3, 4", "1, 2, 3, 4" }, 4));
    feedback = &add (Param::linear ("feedback", "Operator 1 into itself", 0.0f, 7.0f, 3.0f, "", 1));
    juce::StringArray ratios { "0.5" };
    for (int i = 1; i <= 15; ++i) ratios.add (juce::String (i));
    static constexpr float levels[numOps] { 0.55f, 0.9f, 0.5f, 0.9f };
    for (int i = 0; i < numOps; ++i)
    {
        const auto n = juce::String (i + 1), name = "Operator " + n + " ";
        auto& o = p[(size_t) i];
        o.ratio = &add (Param::choice ("ratio" + n, name + "ratio", ratios, 1));
        o.detune = &add (Param::linear ("detune" + n, name + "detune", -3.0f, 3.0f, 0.0f, "", 1));
        o.level = &add (Param::percent ("level" + n, name + "level", levels[i]));
        o.adsr[0] = &add (Param::logarithmic ("attack" + n, name + "attack", 1.0f, 8000.0f, 1.0f, "ms"));
        o.adsr[1] = &add (Param::logarithmic ("decay" + n, name + "decay", 5.0f, 20000.0f, 600.0f, "ms"));
        o.adsr[2] = &add (Param::percent ("sustain" + n, name + "sustain", 0.5f));
        auto s = Param::logarithmic ("fade" + n, name + "fades while held", 50.0f, 30000.0f, 30000.0f, "ms");
        s.toText = [f = s.toText] (float v) { return v >= 1.0f ? juce::String ("Never") : f (v); };
        o.fade = &add (std::move (s));
        o.adsr[3] = &add (Param::logarithmic ("release" + n, name + "release", 5.0f, 10000.0f, 150.0f, "ms"));
        o.touch = &add (Param::percent ("touch" + n, name + "touch", 0.0f));
    }
    keyScale = &add (Param::percent ("keyScale", "High keys are shorter", 0.3f));
    tremolo = &add (Param::percent ("tremolo", "Tremolo", 0.0f));
    tremoloRate = &add (Param::logarithmic ("tremoloRate", "Tremolo speed", 0.5f, 72.0f, 5.6f, "Hz"));
    tremoloTo = &add (Param::choice ("tremoloTo", "Tremolo moves", { "The sound", "Operator 1", "Operator 2", "Operator 3", "Operator 4" }, 0));
    grit = &add (Param::percent ("grit", "Grit of the converter", 0.4f));
    soften = &add (Param::toggle ("soften", "Softened, as the first model was", false));
    place = &add (Param::choice ("place", "Channels are heard", { "In the middle", "Left and right in turn", "Left, middle and right in turn" }, 0));

    square = &add (Param::percent ("square", "Square waves", 0.0f));
    squareTune = &add (Param::linear ("squareTune", "Square tune", -36.0f, 36.0f, 0.0f, "st"));
    squareDetune = &add (Param::linear ("squareDetune", "Second square apart", 0.0f, 50.0f, 8.0f, "ct"));
    squareAdsr[0] = &add (Param::logarithmic ("squareAttack", "Square attack", 1.0f, 3000.0f, 1.0f, "ms"));
    squareAdsr[1] = &add (Param::logarithmic ("squareDecay", "Square decay", 5.0f, 8000.0f, 300.0f, "ms"));
    squareAdsr[2] = &add (Param::percent ("squareSustain", "Square sustain", 0.4f));
    squareAdsr[3] = &add (Param::logarithmic ("squareRelease", "Square release", 5.0f, 5000.0f, 100.0f, "ms"));
    noise = &add (Param::percent ("noise", "Noise", 0.0f));
    noisePitch = &add (Param::logarithmic ("noisePitch", "Noise pitch", 200.0f, 60000.0f, 7000.0f, "Hz"));
    noiseDecay = &add (Param::logarithmic ("noiseDecay", "Noise decay", 10.0f, 3000.0f, 100.0f, "ms"));
    addPlaying (5.6f);
}

std::vector<Page> Console16Module::panel()
{
    const auto one = [] (Control c) { Cell cell; cell.controls = { std::move (c) }; return cell; };
    Section ops { "Operators", 3.1f, {} };
    ops.ruled = true;
    ops.columns = { 28, 66, 56, 56, 56, 56, 56, 56, 56, 56 };
    for (int i = 0; i < numOps; ++i)
    {
        const auto n = juce::String (i + 1);
        Cell number;
        number.text = n;
        ops.grid.push_back ({ number, one ({ "ratio" + n, "" }), one ({ "detune" + n, "Detune" }), one ({ "level" + n, "Level" }), one ({ "attack" + n, "Attack" }), one ({ "decay" + n, "Decay" }),
                              one ({ "sustain" + n, "Sustain" }), one ({ "fade" + n, "Fades" }), one ({ "release" + n, "Release" }), one ({ "touch" + n, "Touch" }) });
    }

    Graph shape;
    shape.type = Graph::Type::picture;
    shape.watched = { "algorithm" };
    shape.picture = [this] (juce::Graphics& g, juce::Rectangle<float> r)
    {
        // Those that are heard at the bottom, and above each what bends it
        const auto& a = arrangements()[(size_t) juce::jlimit (0, 7, algorithm->choiceIndex())];
        const auto accent = juce::Colour (info.accent);
        std::array<int, numOps> row {};
        for (int i = numOps - 1; i >= 0; --i)
            for (int to = i + 1; to < numOps; ++to)
                if ((a.bentBy[(size_t) to] & (1 << i)) != 0) row[(size_t) i] = juce::jmax (row[(size_t) i], row[(size_t) to] + 1);
        const auto rows = *std::max_element (row.begin(), row.end()) + 1;
        std::array<juce::Point<float>, numOps> at;
        for (int level = 0; level < rows; ++level)
        {
            const auto count = (int) std::count (row.begin(), row.end(), level);
            int k = 0;
            for (int i = 0; i < numOps; ++i)
                if (row[(size_t) i] == level)
                    at[(size_t) i] = { r.getX() + r.getWidth() * ((float) k++ + 0.5f) / (float) count, r.getBottom() - r.getHeight() * ((float) level + 0.5f) / (float) rows };
        }
        g.setColour (accent.withAlpha (0.5f));
        for (int to = 0; to < numOps; ++to)
            for (int i = 0; i < to; ++i)
                if ((a.bentBy[(size_t) to] & (1 << i)) != 0) g.drawLine ({ at[(size_t) i], at[(size_t) to] }, 2.0f);
        const auto size = juce::jmin (24.0f, r.getHeight() / (float) rows - 3.0f);
        for (int i = 0; i < numOps; ++i)
        {
            const auto box = juce::Rectangle<float> (size, size).withCentre (at[(size_t) i]);
            const auto isHeard = (a.heard & (1 << i)) != 0;
            g.setColour (isHeard ? accent : accent.darker (1.2f));
            g.fillRoundedRectangle (box, 4.0f);
            g.setColour (isHeard ? juce::Colours::black : juce::Colours::white);
            g.setFont (juce::jmin (15.0f, size - 2.0f));
            g.drawText (juce::String (i + 1), box, juce::Justification::centred);
        }
    };
    Section arrangement { "Arrangement", 1.0f, { { { "algorithm", "" } }, { { "feedback", "1 to itself" }, { "keyScale", "Keys" } }, { { "tremolo", "Tremolo" }, { "tremoloRate", "Speed" }, { "tremoloTo", "Moves" } } }, shape };
    return { { "FM", { { ops, arrangement } } },
             { "Squares", {
                 { { "Square waves: a pair of them, from the other chip", 2.0f,
                     { { { "square", "Level" }, { "squareTune", "Tune" }, { "squareDetune", "Apart" }, { "squareAttack", "Attack" }, { "squareDecay", "Decay" }, { "squareSustain", "Sustain" }, { "squareRelease", "Release" } } } } },
                 { { "Noise", 1.0f, { {}, { { "noise", "Level" }, { "noisePitch", "Pitch" }, { "noiseDecay", "Decay" } } } },
                   { "Output", 1.0f, { { { "place", "" }, { "soften", "Softened" } }, { { "grit", "Grit" } } } } } } },
             ornamentPage(), playingPage() };
}

//==============================================================================
void Console16Module::quieten (int n)
{
    auto& s = sounds[(size_t) n];
    for (auto& o : s.ops) { o.contour.level = 0.0f; o.contour.rising = false; o.out = 0.0f; o.phase = 0.0f; o.held = 1.0f; }
    s.before = s.hiss = s.low = 0.0f;
    s.squares.fill (0.0f);
    s.psg.level = 0.0f;
    s.psg.rising = false;
}

void Console16Module::strike (int n, bool afresh)
{
    auto& s = sounds[(size_t) n];
    if (! afresh) return;
    s.side = nextSide++;
    if (nextSide >= 6) nextSide = 0;
    for (auto& o : s.ops) { o.contour.rising = true; o.held = 1.0f; }
    s.psg.rising = true;
    s.hiss = 1.0f;
}

void Console16Module::newBlock()
{
    all.arrangement = &arrangements()[(size_t) juce::jlimit (0, 7, algorithm->choiceIndex())];
    const auto fb = feedback->natural();
    all.feedback = fb < 0.05f ? 0.0f : 0.5f * std::exp2 (fb - 7.0f);
    all.keyScale = keyScale->get();
    all.tremolo = tremolo->get();
    all.tremoloTo = tremoloTo->choiceIndex() - 1;
    all.tremoloStep = tremoloRate->natural() / rate;
    all.grit = grit->get();
    all.soften = soften->isOn() ? 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 2840.0f / rate) : 1.0f;
    all.place = place->choiceIndex();
    all.square = square->get();
    all.tune = std::round (squareTune->natural());
    all.apart = 0.01f * squareDetune->natural();
    all.noise = noise->get();
    all.noiseStep = noisePitch->natural() / rate;
    all.noiseFade = stepOf (noiseDecay->natural() / 3.0f);
    int heard = 0;
    for (int i = 0; i < numOps; ++i) heard += (all.arrangement->heard >> i) & 1;
    all.heard = 1.0f / std::sqrt ((float) heard);
    for (size_t i = 0; i < numOps; ++i)
    {
        const auto level = p[i].level->get();
        now[i] = { p[i].ratio->choiceIndex() == 0 ? 0.5f : (float) p[i].ratio->choiceIndex(), p[i].detune->natural(),
                   level <= 0.0f ? 0.0f : juce::Decibels::decibelsToGain (-48.0f * (1.0f - level)), // a chip's levels go by decibels
                   p[i].fade->get() >= 1.0f ? 0.0f : stepOf (p[i].fade->natural() / 3.0f), p[i].touch->get() };
        for (auto& s : sounds) setContour (s.ops[i].contour, p[i].adsr);
    }
    for (auto& s : sounds) setContour (s.psg, squareAdsr);
}

static float softSquare (float phase, float step) noexcept
{
    const auto edge = [step] (float t) // t from -0.5 to 0.5, where it jumps from -1 to 1
    {
        if (t >= 0.0f && t < step) { const auto u = t / step; return u * (2.0f - u) - 1.0f; }
        if (t < 0.0f && t > -step) { const auto u = t / step; return u * (2.0f + u) + 1.0f; }
        return 0.0f;
    };
    const auto around = [] (float t) { return t - std::floor (t + 0.5f); };
    return (phase < 0.5f ? 1.0f : -1.0f) + edge (around (phase)) - edge (around (phase - 0.5f));
}

ChipModule::Sides Console16Module::render (int n, float pitch, bool& finished)
{
    auto& s = sounds[(size_t) n];
    const auto& key = keyOf (n);
    const auto hz = hzOf (pitch);
    // Higher keys run through their envelopes faster
    const auto faster = all.keyScale > 0.0f ? std::exp2 (all.keyScale * (key.goal - 60.0f) / 12.0f) : 1.0f;
    if (n <= lastChannel) tremoloTurn += all.tremoloStep; // once a sample, by the first channel that sounds
    lastChannel = n;
    tremoloTurn -= std::floor (tremoloTurn);
    const auto dip = 1.0f - all.tremolo * 2.0f * std::abs (tremoloTurn - 0.5f);

    finished = true;
    std::array<float, numOps> out {};
    float sum = 0.0f;
    for (size_t i = 0; i < numOps; ++i)
    {
        auto& o = s.ops[i];
        const auto& q = now[i];
        const auto isHeard = (all.arrangement->heard & (1 << i)) != 0;

        auto& c = o.contour;
        const auto was = c;
        c.decay = juce::jmin (0.5f, c.decay * faster);
        c.release = juce::jmin (0.5f, c.release * faster);
        c.sustain *= o.held;
        const auto level = c.next (key.gate);
        if (! c.rising && key.gate) o.held -= o.held * juce::jmin (0.5f, q.fade * faster);
        c.decay = was.decay; c.release = was.release; c.sustain = was.sustain;

        o.phase += juce::jlimit (1.0e-7f, 0.45f, (hz * q.ratio + q.detune * 0.45f) / rate);
        o.phase -= std::floor (o.phase);
        float bent = i == 0 ? all.feedback * (o.out + s.before) : 0.0f;
        for (size_t from = 0; from < i; ++from)
            if ((all.arrangement->bentBy[i] & (1 << from)) != 0) bent += 2.0f * out[from];
        if (i == 0) s.before = o.out;
        out[i] = o.out = std::sin (juce::MathConstants<float>::twoPi * (o.phase + bent)) * level * q.level * (1.0f - q.touch * (1.0f - key.velocity)) * (all.tremoloTo == (int) i ? dip : 1.0f);
        if (isHeard)
        {
            sum += o.out;
            if (level > 1.0e-5f && q.level > 0.0f) finished = false;
        }
    }
    sum *= all.heard * (all.tremoloTo < 0 ? dip : 1.0f);

    if (all.grit > 0.0f)
    {
        // The converter has nine bits, and a gap where the wave crosses the middle
        const auto rough = std::round (sum * 255.0f) / 255.0f + (sum > 0.0f ? 0.045f : -0.045f) * juce::jmin (1.0f, std::abs (sum) * 40.0f);
        sum += all.grit * (rough - sum);
    }

    float other = 0.0f;
    const auto level = s.psg.next (key.gate);
    if (all.square > 0.0f)
    {
        if (level > 1.0e-5f) finished = false;
        for (size_t k = 0; k < 2; ++k)
        {
            const auto step = juce::jlimit (1.0e-6f, 0.25f, hzOf (pitch + all.tune + (k == 0 ? 0.0f : all.apart)) / rate);
            s.squares[k] += step;
            s.squares[k] -= std::floor (s.squares[k]);
            other += 0.35f * softSquare (s.squares[k], step);
        }
        other *= level * all.square;
    }
    if (all.noise > 0.0f)
    {
        s.hiss -= s.hiss * (key.gate ? all.noiseFade : juce::jmax (all.noiseFade, 4.0f / (0.01f * rate)));
        if (s.hiss > 1.0e-5f) finished = false;
        s.hissTurn += all.noiseStep;
        while (s.hissTurn >= 1.0f)
        {
            s.hissTurn -= 1.0f;
            s.bits = (s.bits >> 1) | (((s.bits ^ (s.bits >> 3)) & 1u) << 15);
            s.hissNow = (s.bits & 1u) != 0 ? 1.0f : -1.0f;
        }
        other += 0.6f * all.noise * s.hiss * s.hissNow;
    }

    auto x = 0.3f * (sum + other);
    s.low += (x - s.low) * all.soften;
    x = s.low;
    // Each side is on or off
    const auto side = all.place == 0 ? 1 : all.place == 1 ? (s.side % 2) * 2 : s.side % 3;
    return { side == 2 ? 0.0f : x, side == 0 ? 0.0f : x };
}

//==============================================================================
const std::vector<Console16Sound>& console16Sounds()
{
    enum { chain4, twoIntoChain, split3, joined3, twoPairs, oneIntoThree, pairAndTwo, sideBySide };
    enum { middle, leftRight, leftMiddleRight };
    enum { inChords, single, singleJoined };
    enum { none, halfUp, above, slideUp, flick, below, fifthOctave, mordent, turn, trill, major, minor, majorFall, minorFall, seventh, suspended, octaves, fallingOctaves, mine };
    static const std::vector<Console16Sound> sounds {
        // Basses
        { "Zone One Bass", "16-Bit Console basses", { { "algorithm", chain4 }, { "feedback", 5 }, { "ratio1", 1 }, { "level1", 0.62f }, { "ratio2", 3 }, { "level2", 0.45f }, { "ratio3", 1 }, { "level3", 0.7f }, { "ratio4", 1 }, { "decay1", 300 }, { "decay2", 120 }, { "decay3", 350 }, { "sustain1", 0.2f }, { "sustain2", 0.1f }, { "sustain3", 0.3f }, { "sustain4", 0.6f }, { "release4", 60 }, { "touch3", 0.4f }, { "mode", single } } },
        { "Slap Cartridge", "16-Bit Console basses", { { "algorithm", joined3 }, { "feedback", 4 }, { "ratio1", 5 }, { "level1", 0.6f }, { "ratio2", 1 }, { "level2", 0.65f }, { "ratio3", 9 }, { "level3", 0.45f }, { "decay1", 60 }, { "decay2", 250 }, { "decay3", 40 }, { "sustain1", 0 }, { "sustain2", 0.15f }, { "sustain3", 0 }, { "decay4", 700 }, { "sustain4", 0.35f }, { "release4", 50 }, { "touch2", 0.5f }, { "mode", single }, { "volume", 1 } } },
        { "Street Synth Bass", "16-Bit Console basses", { { "algorithm", twoPairs }, { "feedback", 6 }, { "ratio1", 1 }, { "level1", 0.68f }, { "ratio3", 2 }, { "level3", 0.6f }, { "ratio4", 1 }, { "detune4", 2 }, { "decay1", 400 }, { "decay3", 200 }, { "sustain1", 0.3f }, { "sustain3", 0.1f }, { "release2", 60 }, { "release4", 60 }, { "mode", singleJoined }, { "glide", 40 } } },
        { "Boss Rush Bass", "16-Bit Console basses", { { "algorithm", split3 }, { "feedback", 7 }, { "ratio1", 1 }, { "level1", 0.7f }, { "ratio2", 1 }, { "level2", 0.55f }, { "ratio3", 2 }, { "level3", 0.6f }, { "sustain1", 0.7f }, { "sustain4", 0.7f }, { "release4", 50 }, { "grit", 0.8f }, { "mode", single }, { "volume", -1 } } },

        // Leads
        { "Checkpoint Lead", "16-Bit Console leads", { { "algorithm", twoPairs }, { "feedback", 5 }, { "ratio1", 2 }, { "level1", 0.6f }, { "ratio2", 1 }, { "ratio3", 2 }, { "level3", 0.55f }, { "ratio4", 1 }, { "detune2", 2 }, { "detune4", -2 }, { "sustain1", 0.6f }, { "sustain2", 0.8f }, { "sustain3", 0.6f }, { "sustain4", 0.8f }, { "vibrato", 0.35f }, { "ornament", halfUp }, { "ornamentSpeed", 40 }, { "mode", single } } },
        { "Rock Zone Guitar", "16-Bit Console leads", { { "algorithm", chain4 }, { "feedback", 7 }, { "ratio1", 1 }, { "level1", 0.68f }, { "ratio2", 3 }, { "level2", 0.5f }, { "ratio3", 1 }, { "level3", 0.72f }, { "ratio4", 1 }, { "sustain1", 0.8f }, { "sustain2", 0.7f }, { "sustain3", 0.8f }, { "sustain4", 0.8f }, { "vibrato", 0.4f }, { "vibratoDelay", 400 }, { "grit", 0.8f }, { "ornament", above }, { "ornamentSpeed", 30 }, { "mode", singleJoined }, { "glide", 35 } } },
        { "Square Hero", "16-Bit Console leads", { { "level2", 0 }, { "level4", 0 }, { "square", 0.9f }, { "squareDetune", 10 }, { "squareSustain", 0.7f }, { "vibrato", 0.4f }, { "ornament", flick }, { "ornamentSpeed", 50 }, { "mode", single }, { "volume", 2 } } },
        { "Crystal Whistle", "16-Bit Console leads", { { "algorithm", pairAndTwo }, { "feedback", 1 }, { "ratio1", 2 }, { "level1", 0.35f }, { "ratio2", 2 }, { "ratio3", 4 }, { "level3", 0.6f }, { "ratio4", 1 }, { "level4", 0.5f }, { "attack2", 40 }, { "attack3", 60 }, { "attack4", 40 }, { "sustain2", 0.8f }, { "sustain3", 0.5f }, { "sustain4", 0.7f }, { "vibrato", 0.45f }, { "ornament", mordent } } },

        // Keys and bells
        { "Bonus Stage Bells", "16-Bit Console keys", { { "algorithm", twoPairs }, { "feedback", 2 }, { "ratio1", 7 }, { "level1", 0.6f }, { "ratio2", 2 }, { "ratio3", 11 }, { "level3", 0.5f }, { "ratio4", 4 }, { "level4", 0.8f }, { "decay1", 900 }, { "decay2", 2600 }, { "decay3", 400 }, { "decay4", 1600 }, { "sustain1", 0 }, { "sustain2", 0 }, { "sustain3", 0 }, { "sustain4", 0 }, { "release2", 1500 }, { "release4", 1000 }, { "place", leftMiddleRight }, { "volume", 2 } } },
        { "Arcade Piano", "16-Bit Console keys", { { "algorithm", twoPairs }, { "feedback", 4 }, { "ratio1", 1 }, { "level1", 0.62f }, { "ratio2", 1 }, { "ratio3", 5 }, { "level3", 0.42f }, { "ratio4", 1 }, { "detune4", 1.5f }, { "decay1", 700 }, { "decay2", 1800 }, { "decay3", 150 }, { "decay4", 1500 }, { "sustain1", 0.1f }, { "sustain2", 0.1f }, { "sustain3", 0 }, { "sustain4", 0.1f }, { "touch1", 0.5f }, { "touch3", 0.6f }, { "release2", 200 }, { "release4", 200 }, { "keyScale", 0.5f }, { "volume", 2 } } },
        { "Tine Cartridge", "16-Bit Console keys", { { "algorithm", oneIntoThree }, { "feedback", 1 }, { "ratio1", 14 }, { "level1", 0.42f }, { "ratio2", 1 }, { "ratio3", 1 }, { "detune3", 2 }, { "ratio4", 2 }, { "level4", 0.6f }, { "decay1", 120 }, { "sustain1", 0 }, { "decay2", 2200 }, { "decay3", 2200 }, { "decay4", 1200 }, { "sustain2", 0 }, { "sustain3", 0 }, { "sustain4", 0 }, { "touch1", 0.6f }, { "release2", 250 }, { "release3", 250 }, { "release4", 250 }, { "volume", 3 } } },
        { "Funk Clav Chip", "16-Bit Console keys", { { "algorithm", split3 }, { "feedback", 6 }, { "ratio1", 3 }, { "level1", 0.6f }, { "ratio2", 4 }, { "level2", 0.5f }, { "ratio3", 1 }, { "level3", 0.65f }, { "decay1", 200 }, { "decay2", 150 }, { "decay3", 500 }, { "sustain1", 0.1f }, { "sustain2", 0 }, { "sustain3", 0.3f }, { "decay4", 900 }, { "sustain4", 0.2f }, { "release4", 30 }, { "touch3", 0.5f }, { "volume", 2 } } },
        { "Chip Organ", "16-Bit Console keys", { { "algorithm", sideBySide }, { "feedback", 2 }, { "ratio1", 1 }, { "level1", 0.85f }, { "ratio2", 2 }, { "level2", 0.8f }, { "ratio3", 3 }, { "level3", 0.7f }, { "ratio4", 6 }, { "level4", 0.6f }, { "sustain1", 1 }, { "sustain2", 1 }, { "sustain3", 1 }, { "sustain4", 0.7f }, { "release1", 40 }, { "release2", 40 }, { "release3", 40 }, { "release4", 40 }, { "vibrato", 0.2f }, { "vibratoDelay", 0 } } },

        // Brass, strings and pads
        { "Victory Brass", "16-Bit Console brass and pads", { { "algorithm", twoPairs }, { "feedback", 5 }, { "level1", 0.66f }, { "level3", 0.6f }, { "detune2", 2 }, { "detune4", -2 }, { "attack1", 60 }, { "attack2", 25 }, { "attack3", 90 }, { "attack4", 30 }, { "sustain1", 0.7f }, { "sustain2", 0.8f }, { "sustain3", 0.6f }, { "sustain4", 0.8f }, { "touch1", 0.4f }, { "touch3", 0.4f }, { "release2", 120 }, { "release4", 120 } } },
        { "Emerald Strings", "16-Bit Console brass and pads", { { "algorithm", twoPairs }, { "feedback", 6 }, { "level1", 0.58f }, { "level3", 0.56f }, { "ratio3", 1 }, { "detune1", 1 }, { "detune2", 3 }, { "detune4", -3 }, { "attack1", 300 }, { "attack2", 250 }, { "attack3", 400 }, { "attack4", 350 }, { "sustain1", 0.8f }, { "sustain2", 0.9f }, { "sustain3", 0.8f }, { "sustain4", 0.9f }, { "release2", 700 }, { "release4", 800 }, { "vibrato", 0.25f } } },
        { "Underwater Pad", "16-Bit Console brass and pads", { { "algorithm", oneIntoThree }, { "feedback", 0 }, { "ratio1", 2 }, { "level1", 0.4f }, { "ratio2", 1 }, { "ratio3", 1 }, { "ratio4", 2 }, { "level4", 0.6f }, { "detune2", 3 }, { "detune3", -3 }, { "attack1", 1500 }, { "attack2", 700 }, { "attack3", 900 }, { "attack4", 1200 }, { "sustain1", 0.8f }, { "sustain2", 0.8f }, { "sustain3", 0.8f }, { "sustain4", 0.6f }, { "release2", 1500 }, { "release3", 1500 }, { "release4", 1500 }, { "tremolo", 0.3f }, { "tremoloRate", 1 }, { "soften", 1 }, { "place", leftMiddleRight }, { "volume", 2 } } },
        { "Ghost House", "16-Bit Console brass and pads", { { "algorithm", joined3 }, { "feedback", 3 }, { "ratio1", 3 }, { "level1", 0.4f }, { "ratio2", 1 }, { "level2", 0.45f }, { "ratio3", 7 }, { "level3", 0.35f }, { "attack4", 400 }, { "attack2", 900 }, { "attack3", 1500 }, { "sustain4", 0.8f }, { "sustain3", 0.7f }, { "release4", 1200 }, { "vibrato", 0.5f }, { "vibratoDelay", 0 }, { "vibratoRate", 4 } } },

        // Arpeggios, drums and effects
        { "Ring Collector", "16-Bit Console arpeggios and effects", { { "algorithm", twoPairs }, { "ratio1", 4 }, { "level1", 0.5f }, { "ratio2", 4 }, { "ratio3", 6 }, { "level3", 0.45f }, { "ratio4", 4 }, { "decay2", 900 }, { "decay4", 900 }, { "sustain2", 0 }, { "sustain4", 0 }, { "release2", 600 }, { "release4", 600 }, { "ornament", mine }, { "ornamentLength", 2 }, { "ornamentSpeed", 16 }, { "ornament1", -8 }, { "ornament2", -5 }, { "volume", 3 } } },
        { "Special Stage", "16-Bit Console arpeggios and effects", { { "ornament", major }, { "ornamentLoops", 1 }, { "ornamentFollow", 3 }, { "feedback", 4 }, { "level1", 0.58f }, { "ratio3", 2 }, { "decay2", 900 }, { "decay4", 900 }, { "sustain2", 0.4f }, { "sustain4", 0.4f }, { "square", 0.4f }, { "squareTune", 12 }, { "release2", 250 }, { "release4", 250 } } },
        { "Log Drum Tom", "16-Bit Console arpeggios and effects", { { "algorithm", joined3 }, { "ratio1", 1 }, { "level1", 0.55f }, { "ratio2", 0 }, { "level2", 0.55f }, { "ratio3", 3 }, { "level3", 0.4f }, { "decay1", 80 }, { "decay2", 120 }, { "decay3", 40 }, { "sustain1", 0 }, { "sustain2", 0 }, { "sustain3", 0 }, { "decay4", 350 }, { "sustain4", 0 }, { "release4", 250 }, { "pitchDrop", 14 }, { "pitchDropTime", 90 }, { "volume", 4 } } },
        { "Cartridge Kick", "16-Bit Console arpeggios and effects", { { "algorithm", chain4 }, { "feedback", 6 }, { "level1", 0.5f }, { "level2", 0.4f }, { "level3", 0.5f }, { "ratio4", 0 }, { "decay1", 30 }, { "decay2", 30 }, { "decay3", 60 }, { "sustain1", 0 }, { "sustain2", 0 }, { "sustain3", 0 }, { "decay4", 300 }, { "sustain4", 0 }, { "release4", 250 }, { "pitchDrop", 30 }, { "pitchDropTime", 70 }, { "volume", 5 } } },
        { "Hat and Snare", "16-Bit Console arpeggios and effects", { { "algorithm", chain4 }, { "feedback", 7 }, { "ratio1", 15 }, { "level1", 0.95f }, { "ratio2", 11 }, { "level2", 0.8f }, { "ratio3", 7 }, { "level3", 0.7f }, { "ratio4", 1 }, { "decay4", 180 }, { "sustain4", 0 }, { "release4", 120 }, { "noise", 0.8f }, { "noisePitch", 20000 }, { "noiseDecay", 200 }, { "volume", 1 } } },
        { "Power Down", "16-Bit Console arpeggios and effects", { { "algorithm", twoIntoChain }, { "feedback", 6 }, { "ratio1", 3 }, { "level1", 0.6f }, { "ratio2", 5 }, { "level2", 0.5f }, { "ratio3", 1 }, { "level3", 0.6f }, { "decay4", 1500 }, { "sustain4", 0 }, { "release4", 900 }, { "pitchDrop", 36 }, { "pitchDropTime", 1200 }, { "tremolo", 0.6f }, { "tremoloRate", 14 }, { "volume", 3 } } },

        { "Highway Bass", "16-Bit Console basses", { { "algorithm", chain4 }, { "feedback", 4 }, { "ratio1", 1 }, { "level1", 0.5f }, { "decay1", 250 },
            { "sustain1", 0.2f }, { "ratio2", 2 }, { "level2", 0.45f }, { "decay2", 150 }, { "sustain2", 0 }, { "ratio3", 1 }, { "level3", 0.6f }, { "decay3", 400 },
            { "sustain3", 0.3f }, { "ratio4", 1 }, { "sustain4", 0.7f }, { "release4", 50 }, { "grit", 0.6f }, { "mode", single } } },
        { "Round Zone Bass", "16-Bit Console basses", { { "algorithm", twoPairs }, { "feedback", 1 }, { "ratio1", 1 }, { "level1", 0.5f }, { "decay1", 200 },
            { "sustain1", 0.1f }, { "ratio2", 1 }, { "sustain2", 0.7f }, { "release2", 60 }, { "ratio3", 0 }, { "level3", 0.35f }, { "ratio4", 0 }, { "level4", 0.6f },
            { "sustain4", 0.7f }, { "release4", 60 }, { "mode", singleJoined }, { "glide", 40 } } },
        { "Factory Bass", "16-Bit Console basses", { { "algorithm", split3 }, { "feedback", 6 }, { "ratio1", 3 }, { "level1", 0.55f }, { "decay1", 100 },
            { "sustain1", 0.1f }, { "ratio2", 1 }, { "level2", 0.6f }, { "decay2", 250 }, { "sustain2", 0.3f }, { "ratio3", 1 }, { "level3", 0.55f }, { "decay3", 180 },
            { "sustain3", 0.2f }, { "ratio4", 0 }, { "sustain4", 0.8f }, { "release4", 50 }, { "mode", single }, { "grit", 0.7f } } },
        { "Pluck Zone Bass", "16-Bit Console basses", { { "algorithm", joined3 }, { "feedback", 3 }, { "ratio1", 7 }, { "level1", 0.4f }, { "decay1", 40 },
            { "sustain1", 0 }, { "ratio2", 1 }, { "level2", 0.55f }, { "decay2", 160 }, { "sustain2", 0 }, { "ratio3", 1 }, { "level3", 0.5f }, { "decay3", 120 },
            { "sustain3", 0 }, { "ratio4", 1 }, { "decay4", 700 }, { "sustain4", 0.2f }, { "release4", 60 }, { "mode", single } } },

        { "Desert Lead", "16-Bit Console leads", { { "algorithm", twoPairs }, { "feedback", 3 }, { "ratio1", 3 }, { "level1", 0.45f }, { "sustain1", 0.5f },
            { "ratio2", 1 }, { "sustain2", 0.8f }, { "ratio3", 1 }, { "level3", 0.6f }, { "sustain3", 0.7f }, { "ratio4", 1 }, { "detune4", 3 }, { "sustain4", 0.8f },
            { "vibrato", 0.4f }, { "mode", singleJoined }, { "glide", 45 } } },
        { "Synth Hero", "16-Bit Console leads", { { "algorithm", chain4 }, { "feedback", 6 }, { "ratio1", 1 }, { "level1", 0.6f }, { "sustain1", 0.8f }, { "ratio2", 1 },
            { "level2", 0.4f }, { "sustain2", 0.7f }, { "ratio3", 2 }, { "level3", 0.6f }, { "sustain3", 0.7f }, { "ratio4", 1 }, { "sustain4", 0.85f },
            { "release4", 120 }, { "square", 0.3f }, { "squareSustain", 0.7f }, { "vibrato", 0.35f }, { "mode", single } } },
        { "Sync Lead Chip", "16-Bit Console leads", { { "algorithm", split3 }, { "feedback", 5 }, { "ratio1", 2 }, { "level1", 0.5f }, { "sustain1", 0.6f },
            { "ratio2", 5 }, { "level2", 0.55f }, { "decay2", 500 }, { "sustain2", 0.2f }, { "ratio3", 1 }, { "level3", 0.6f }, { "sustain3", 0.6f }, { "ratio4", 1 },
            { "sustain4", 0.8f }, { "ornament", slideUp }, { "ornamentSpeed", 50 }, { "vibrato", 0.3f }, { "mode", single } } },
        { "Harmonica Chip", "16-Bit Console leads", { { "algorithm", twoPairs }, { "feedback", 6 }, { "ratio1", 2 }, { "level1", 0.5f }, { "attack1", 30 },
            { "sustain1", 0.7f }, { "ratio2", 1 }, { "attack2", 30 }, { "sustain2", 0.8f }, { "ratio3", 4 }, { "level3", 0.4f }, { "attack3", 30 }, { "sustain3", 0.6f },
            { "ratio4", 1 }, { "detune4", -2 }, { "attack4", 35 }, { "sustain4", 0.8f }, { "tremolo", 0.2f }, { "vibrato", 0.25f }, { "soften", 0.3f } } },
        { "Pan Flute Chip", "16-Bit Console leads", { { "algorithm", pairAndTwo }, { "feedback", 0 }, { "ratio1", 1 }, { "level1", 0.3f }, { "decay1", 80 },
            { "sustain1", 0.1f }, { "ratio2", 1 }, { "attack2", 35 }, { "sustain2", 0.8f }, { "release2", 180 }, { "ratio3", 2 }, { "level3", 0.25f }, { "attack3", 45 },
            { "sustain3", 0.4f }, { "ratio4", 3 }, { "level4", 0.15f }, { "attack4", 30 }, { "sustain4", 0.2f }, { "noise", 0.15f }, { "noisePitch", 9000 },
            { "noiseDecay", 120 }, { "vibrato", 0.3f } } },

        { "Snow Stage Bells", "16-Bit Console keys", { { "algorithm", twoPairs }, { "feedback", 1 }, { "ratio1", 4 }, { "level1", 0.45f }, { "decay1", 500 },
            { "sustain1", 0 }, { "ratio2", 1 }, { "decay2", 1500 }, { "sustain2", 0 }, { "release2", 1200 }, { "ratio3", 14 }, { "level3", 0.35f }, { "decay3", 200 },
            { "sustain3", 0 }, { "ratio4", 2 }, { "level4", 0.7f }, { "decay4", 1200 }, { "sustain4", 0 }, { "release4", 1000 }, { "place", leftRight } } },
        { "Cartridge Clavinet", "16-Bit Console keys", { { "algorithm", chain4 }, { "feedback", 7 }, { "ratio1", 1 }, { "level1", 0.6f }, { "decay1", 200 },
            { "sustain1", 0.1f }, { "ratio2", 3 }, { "level2", 0.5f }, { "decay2", 150 }, { "sustain2", 0 }, { "ratio3", 4 }, { "level3", 0.5f }, { "decay3", 250 },
            { "sustain3", 0 }, { "ratio4", 1 }, { "decay4", 900 }, { "sustain4", 0 }, { "release4", 60 }, { "touch", 0.6f } } },
        { "Marimba Zone", "16-Bit Console keys", { { "algorithm", pairAndTwo }, { "feedback", 0 }, { "ratio1", 4 }, { "level1", 0.4f }, { "decay1", 60 },
            { "sustain1", 0 }, { "ratio2", 1 }, { "decay2", 400 }, { "sustain2", 0 }, { "release2", 300 }, { "ratio3", 4 }, { "level3", 0.4f }, { "decay3", 120 },
            { "sustain3", 0 }, { "ratio4", 10 }, { "level4", 0.2f }, { "decay4", 50 }, { "sustain4", 0 }, { "touch", 0.6f } } },
        { "Electric Harp Chip", "16-Bit Console keys", { { "algorithm", twoPairs }, { "feedback", 4 }, { "ratio1", 2 }, { "level1", 0.5f }, { "decay1", 300 },
            { "sustain1", 0 }, { "ratio2", 1 }, { "decay2", 1400 }, { "sustain2", 0 }, { "release2", 900 }, { "ratio3", 3 }, { "level3", 0.4f }, { "decay3", 200 },
            { "sustain3", 0 }, { "ratio4", 1 }, { "detune4", 3 }, { "decay4", 1500 }, { "sustain4", 0 }, { "release4", 900 }, { "place", leftRight } } },
        { "Music Shop Piano", "16-Bit Console keys", { { "algorithm", twoPairs }, { "feedback", 3 }, { "ratio1", 1 }, { "level1", 0.5f }, { "decay1", 900 },
            { "sustain1", 0 }, { "ratio2", 1 }, { "decay2", 2200 }, { "sustain2", 0 }, { "release2", 200 }, { "ratio3", 7 }, { "level3", 0.35f }, { "decay3", 250 },
            { "sustain3", 0 }, { "ratio4", 1 }, { "detune4", -3 }, { "decay4", 2000 }, { "sustain4", 0 }, { "release4", 200 }, { "touch", 0.6f }, { "soften", 0.3f } } },
        { "Church Cartridge", "16-Bit Console keys", { { "algorithm", sideBySide }, { "feedback", 3 }, { "ratio1", 0 }, { "level1", 0.7f }, { "sustain1", 1 },
            { "ratio2", 1 }, { "level2", 0.8f }, { "sustain2", 1 }, { "ratio3", 2 }, { "level3", 0.7f }, { "sustain3", 1 }, { "ratio4", 4 }, { "level4", 0.55f },
            { "sustain4", 1 }, { "touch", 0 }, { "tremolo", 0 }, { "soften", 0.4f } } },

        { "Zone Clear Horns", "16-Bit Console brass and pads", { { "algorithm", twoPairs }, { "feedback", 5 }, { "ratio1", 1 }, { "level1", 0.6f }, { "attack1", 40 },
            { "decay1", 500 }, { "sustain1", 0.6f }, { "ratio2", 1 }, { "attack2", 25 }, { "sustain2", 0.8f }, { "release2", 150 }, { "ratio3", 1 }, { "level3", 0.55f },
            { "attack3", 60 }, { "decay3", 500 }, { "sustain3", 0.6f }, { "ratio4", 1 }, { "detune4", 3 }, { "attack4", 30 }, { "sustain4", 0.8f }, { "release4", 150 } } },
        { "Morning Zone Pad", "16-Bit Console brass and pads", { { "algorithm", oneIntoThree }, { "feedback", 2 }, { "ratio1", 1 }, { "level1", 0.35f },
            { "attack1", 900 }, { "sustain1", 0.7f }, { "ratio2", 1 }, { "detune2", 2 }, { "attack2", 500 }, { "sustain2", 0.8f }, { "release2", 1500 }, { "ratio3", 2 },
            { "detune3", -2 }, { "level3", 0.7f }, { "attack3", 700 }, { "sustain3", 0.7f }, { "release3", 1500 }, { "ratio4", 3 }, { "level4", 0.4f }, { "attack4", 900 },
            { "sustain4", 0.6f }, { "release4", 1500 }, { "place", leftMiddleRight }, { "soften", 0.4f } } },
        { "Chip Choir", "16-Bit Console brass and pads", { { "algorithm", twoPairs }, { "feedback", 2 }, { "ratio1", 2 }, { "level1", 0.35f }, { "attack1", 200 },
            { "sustain1", 0.6f }, { "ratio2", 1 }, { "attack2", 180 }, { "sustain2", 0.9f }, { "release2", 600 }, { "ratio3", 5 }, { "level3", 0.25f }, { "attack3", 300 },
            { "sustain3", 0.5f }, { "ratio4", 1 }, { "detune4", 3 }, { "attack4", 200 }, { "sustain4", 0.9f }, { "release4", 600 }, { "vibrato", 0.25f },
            { "place", leftRight }, { "soften", 0.5f } } },
        { "Heavy Cloud Zone", "16-Bit Console brass and pads", { { "algorithm", joined3 }, { "feedback", 6 }, { "ratio1", 1 }, { "level1", 0.5f }, { "attack1", 600 },
            { "sustain1", 0.7f }, { "ratio2", 1 }, { "detune2", 3 }, { "level2", 0.45f }, { "attack2", 700 }, { "sustain2", 0.7f }, { "ratio3", 0 }, { "level3", 0.5f },
            { "attack3", 900 }, { "sustain3", 0.7f }, { "ratio4", 1 }, { "attack4", 500 }, { "sustain4", 0.9f }, { "release4", 1800 }, { "soften", 0.4f } } },

        { "Minor Zone Arp", "16-Bit Console arpeggios and effects", { { "ornament", minor }, { "ornamentLoops", 1 }, { "ornamentSpeed", 50 }, { "algorithm", twoPairs },
            { "feedback", 3 }, { "ratio1", 2 }, { "level1", 0.5f }, { "decay1", 400 }, { "sustain1", 0.2f }, { "ratio2", 1 }, { "decay2", 900 }, { "sustain2", 0.4f },
            { "ratio3", 1 }, { "level3", 0.5f }, { "sustain3", 0.4f }, { "ratio4", 2 }, { "level4", 0.6f }, { "decay4", 800 }, { "sustain4", 0.3f }, { "release2", 200 },
            { "release4", 200 } } },
        { "Falling Stage", "16-Bit Console arpeggios and effects", { { "ornament", majorFall }, { "ornamentLoops", 1 }, { "ornamentFollow", 5 },
            { "algorithm", pairAndTwo }, { "feedback", 2 }, { "ratio1", 5 }, { "level1", 0.4f }, { "decay1", 200 }, { "sustain1", 0 }, { "ratio2", 1 },
            { "sustain2", 0.5f }, { "ratio3", 2 }, { "level3", 0.5f }, { "sustain3", 0.4f }, { "ratio4", 4 }, { "level4", 0.3f }, { "sustain4", 0.3f },
            { "place", leftMiddleRight } } },
        { "Boss Defeated", "16-Bit Console arpeggios and effects", { { "algorithm", chain4 }, { "feedback", 7 }, { "ratio1", 1 }, { "level1", 0.9f }, { "decay1", 1500 },
            { "sustain1", 0.3f }, { "ratio2", 2 }, { "level2", 0.8f }, { "decay2", 1500 }, { "sustain2", 0.3f }, { "ratio3", 1 }, { "level3", 0.8f }, { "decay3", 1500 },
            { "sustain3", 0.2f }, { "ratio4", 0 }, { "decay4", 2500 }, { "sustain4", 0 }, { "release4", 900 }, { "noise", 0.6f }, { "noisePitch", 2500 },
            { "noiseDecay", 1500 }, { "pitchDrop", 12 }, { "pitchDropTime", 1500 } } },
        { "Laser Cartridge", "16-Bit Console arpeggios and effects", { { "algorithm", twoPairs }, { "feedback", 4 }, { "ratio1", 1 }, { "level1", 0.5f },
            { "sustain1", 0.5f }, { "ratio2", 2 }, { "decay2", 350 }, { "sustain2", 0 }, { "ratio3", 3 }, { "level3", 0.5f }, { "sustain3", 0.4f }, { "ratio4", 1 },
            { "decay4", 350 }, { "sustain4", 0 }, { "pitchDrop", 30 }, { "pitchDropTime", 180 } } },
        { "Bubble Zone", "16-Bit Console arpeggios and effects", { { "algorithm", sideBySide }, { "feedback", 0 }, { "ratio1", 2 }, { "level1", 1 }, { "decay1", 300 },
            { "sustain1", 0 }, { "ratio2", 2 }, { "level2", 0 }, { "ratio3", 4 }, { "level3", 0.6f }, { "decay3", 150 }, { "sustain3", 0 }, { "ratio4", 2 },
            { "level4", 0 }, { "pitchDrop", -12 }, { "pitchDropTime", 70 }, { "place", leftRight }, { "touch", 0.5f } } },
        { "Extra Life Jingle", "16-Bit Console arpeggios and effects", { { "ornament", mine }, { "ornamentLength", 6 }, { "ornamentSpeed", 11 }, { "ornament1", 0 },
            { "ornament2", 7 }, { "ornament3", 12 }, { "ornament4", 9 }, { "ornament5", 16 }, { "ornament6", 19 }, { "algorithm", twoPairs }, { "feedback", 2 },
            { "ratio1", 2 }, { "level1", 0.45f }, { "decay1", 500 }, { "sustain1", 0.2f }, { "ratio2", 1 }, { "decay2", 1800 }, { "sustain2", 0.3f }, { "release2", 400 },
            { "ratio3", 3 }, { "level3", 0.4f }, { "decay3", 300 }, { "sustain3", 0 }, { "ratio4", 2 }, { "level4", 0.6f }, { "decay4", 1200 }, { "sustain4", 0.2f },
            { "release4", 400 } } },
        { "Engine Zone", "16-Bit Console arpeggios and effects", { { "algorithm", chain4 }, { "feedback", 7 }, { "ratio1", 0 }, { "level1", 0.7f }, { "sustain1", 1 },
            { "ratio2", 1 }, { "level2", 0.5f }, { "sustain2", 1 }, { "ratio3", 0 }, { "level3", 0.6f }, { "sustain3", 1 }, { "ratio4", 0 }, { "sustain4", 1 },
            { "release4", 300 }, { "vibrato", 0.5f }, { "vibratoRate", 14 }, { "vibratoDelay", 0 }, { "mode", singleJoined }, { "glide", 400 } } },

        { "Turbo Lead", "16-Bit Console leads", { { "algorithm", joined3 }, { "feedback", 6 }, { "ratio1", 1 }, { "level1", 0.5f }, { "sustain1", 0.7f }, { "ratio2", 2 },
            { "level2", 0.45f }, { "decay2", 600 }, { "sustain2", 0.3f }, { "ratio3", 3 }, { "level3", 0.45f }, { "sustain3", 0.5f }, { "ratio4", 1 },
            { "sustain4", 0.85f }, { "release4", 100 }, { "square", 0.35f }, { "squareTune", 12 }, { "squareSustain", 0.6f }, { "vibrato", 0.35f },
            { "mode", singleJoined }, { "glide", 35 }, { "grit", 0.6f } } },
        { "Glass Racer", "16-Bit Console leads", { { "algorithm", sideBySide }, { "feedback", 4 }, { "ratio1", 1 }, { "level1", 1 }, { "sustain1", 0.7f },
            { "ratio2", 3 }, { "level2", 0.8f }, { "decay2", 500 }, { "sustain2", 0.2f }, { "ratio3", 2 }, { "detune3", 2 }, { "level3", 0.95f }, { "sustain3", 0.5f },
            { "ratio4", 6 }, { "level4", 0.6f }, { "decay4", 300 }, { "sustain4", 0 }, { "vibrato", 0.4f }, { "vibratoDelay", 300 }, { "mode", single } } },
    };
    return sounds;
}

} // namespace ek
