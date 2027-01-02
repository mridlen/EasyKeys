#include "DelayAdvanced.h"
#include "../core/Chain.h"
#include <queue>

namespace ek
{
using namespace tools;

namespace
{
enum Unit { time, sampleCount, sixteenths, triplets };
enum Direction { forwards, backwards, bothInTurn };
enum Step { filters, effects, feedbacks };
constexpr Step orders[6][3] { { filters, effects, feedbacks }, { effects, filters, feedbacks }, { filters, feedbacks, effects },
                              { effects, feedbacks, filters }, { feedbacks, filters, effects }, { feedbacks, effects, filters } };
constexpr int longestSeconds[] { 2, 5, 10, 20 };
constexpr const char *lineIds[] { "l", "m", "r" }, *lineNames[] { "Left", "Middle", "Right" };

double lengthOf (int unit, double n)
{
    switch (unit)
    {
        case time:        return std::pow (20000.0, n);                         // 1 ms to 20 s
        case sampleCount: return std::round (40.0 * std::pow (2400.0, n));      // to 96000
        default:          return 1.0 + std::round (31.0 * n);                   // to two bars of sixteenths
    }
}

/** Untouched up to some way below the limit, and then round, never above it. */
float limited (float x, float most)
{
    const auto a = std::abs (x), knee = 0.6f * most;
    return a <= knee ? x : std::copysign (knee + (most - knee) * std::tanh ((a - knee) / (most - knee)), x);
}
} // namespace

std::unique_ptr<Module> createDelayAdvanced() { return std::make_unique<DelayAdvanced>(); }

//==============================================================================
DelayAdvanced::Tape::Tape (int count)
{
    const auto size = juce::nextPowerOfTwo (count);
    for (auto& line : x) line.calloc (size); // memory that is given out only as it is written to
    mask = size - 1;
}

float DelayAdvanced::Tape::at (size_t line, double t) const noexcept
{
    const auto i = (juce::int64) std::floor (t);
    if (i + 2 < from) return 0.0f;
    const auto get = [&] (juce::int64 k) { return k < from ? 0.0f : x[line][(size_t) (k & mask)]; };
    const auto f = (float) (t - (double) i);
    const auto b = get (i);
    if (f == 0.0f) return b;
    const auto a = get (i - 1), c = get (i + 1), d = get (i + 2);
    return b + 0.5f * f * (c - a + f * (2.0f * a - 5.0f * b + 4.0f * c - d + f * (3.0f * (b - c) + d - a)));
}

void DelayAdvanced::Head::start (Voice v, double span, double rate)
{
    old = now;
    now = v;
    speed = 0.0;
    fade = length = juce::jmax (8, (int) juce::jmin (0.01 * rate, v.backwards || old.backwards ? span * 0.25 : rate)); // a turned stretch has to fit it in
}

float DelayAdvanced::Head::next (const Tape& tape, size_t line, juce::int64 t, double delay, double span, double phase, int direction, double shift, double glide, double rate)
{
    if (direction == forwards)
    {
        place = -1.0;
        if (now.backwards) start ({ delay, false }, span, rate);
        else if (const auto off = delay - now.delay; off != 0.0)
        {
            if (glide <= 0.0) { if (fade == 0) start ({ delay, false }, span, rate); }
            else if (std::abs (off) < 0.05 && std::abs (speed) < 0.01) { now.delay = delay; speed = 0.0; }
            else
            {
                speed += (juce::jlimit (-0.9, 0.9, off * glide) - speed) / (0.005 * rate); // bends, but never turns round, and starts and ends gently
                now.delay = juce::jmax ((double) nearest, now.delay + speed);
            }
        }
    }
    else
    {
        // The time is cut into pieces as long as the line, and each is played the other way round
        const auto at = ((double) t + phase * span) / span, turn = std::floor (at), here = at - turn;
        if (here < place || place < 0.0)
        {
            const auto isBack = direction == backwards || (juce::int64) turn % 2 == 0;
            start ({ isBack ? (double) nearest + 2.0 * std::round (here * span) : juce::jmax ((double) nearest, span), isBack }, span, rate);
        }
        place = here;
    }
    auto y = tape.at (line, (double) t - now.delay - shift);
    if (fade > 0)
    {
        const auto w = 0.5f + 0.5f * std::cos (juce::MathConstants<float>::pi * (float) fade / (float) length); // from nothing to all
        y = w * y + (1.0f - w) * tape.at (line, (double) t - old.delay - shift);
        if (old.backwards) old.delay += 2.0;
        --fade;
    }
    if (now.backwards) now.delay += 2.0;
    return y;
}

//==============================================================================
DelayAdvanced::DelayAdvanced() : Module ({ "delayadv", "Delay (Advanced)", "Three lines that feed each other", 0xffd58cff, false, "Delay+" })
{
    for (size_t i = 0; i < numLines; ++i)
    {
        auto& p = lines[i];
        const juce::String id (lineIds[i]), name = juce::String (lineNames[i]) + " ";
        const auto side = (float) i - 1.0f;
        p.unit = &add (Param::choice (id + "Unit", name + "length in", { "Time", "Samples", "1/16 notes", "1/16 triplets" }, time));
        Param::Spec s;
        s.id = id + "Length"; s.name = name + "length";
        s.defaultValue = std::log (375.0f) / std::log (20000.0f);
        s.toNatural = [unit = p.unit] (float n) { return (float) lengthOf (unit->choiceIndex(), n); };
        s.toText = [unit = p.unit] (float n)
        {
            const auto u = unit->choiceIndex();
            const auto v = lengthOf (u, n);
            if (u == time) return v < 1000.0 ? juce::String (v, v < 10.0 ? 2 : v < 100.0 ? 1 : 0) + " ms" : juce::String (v / 1000.0, 2) + " s";
            return juce::String ((int) v) + (u == sampleCount ? " smp" : u == sixteenths ? "/16" : "/16 T");
        };
        p.length = &add (std::move (s));
        p.phase = &add (Param::percent (id + "Phase", name + "phase", 0.0f));
        p.feedback = &add (Param::percent (id + "Feedback", name + "repeats", 0.35f));
        p.level = &add (Param::percent (id + "Level", name + "level", i == middle ? 0.0f : 1.0f));
        p.pan = &add (Param::linear (id + "Pan", name + "pan", -100.0f, 100.0f, 100.0f * side, "%"));
        p.input = &add (Param::percent (id + "Input", name + "input", 1.0f));
        p.balance = &add (Param::linear (id + "Balance", name + "input from", -100.0f, 100.0f, 100.0f * side, "%"));
        p.filter = &add (Param::choice (id + "Filter", name + "filter", { "None", "Low pass", "High pass", "Band pass", "Notch" }, 0));
        p.cutoff = &add (Param::logarithmic (id + "Cutoff", name + "cutoff", 20.0f, 20000.0f, 4000.0f, "Hz"));
        p.resonance = &add (Param::percent (id + "Resonance", name + "resonance", 0.0f));
        p.stages = &add (Param::choice (id + "Stages", name + "filters in a row", { "1", "2", "3", "4", "5", "6", "7", "8" }, 0));
        p.limit = &add (Param::linear (id + "Limit", name + "saturation limit", -30.0f, 6.0f, 0.0f, "dB", 1));
    }
    pre = &add (Param::linear ("pre", "Gain before", -24.0f, 12.0f, 0.0f, "dB", 1));
    joins = &add (Param::choice ("joins", "What is played", { "Joins the repeats", "Pushes them aside" }, 0));
    leftToRight = &add (Param::percent ("leftToRight", "Left to right", 0.0f));
    rightToLeft = &add (Param::percent ("rightToLeft", "Right to left", 0.0f));
    const auto degrees = juce::String (juce::CharPointer_UTF8 ("\xc2\xb0"));
    turnLR = &add (Param::linear ("turnLR", "Turn left and right", -180.0f, 180.0f, 0.0f, degrees));
    turnLM = &add (Param::linear ("turnLM", "Turn left and middle", -180.0f, 180.0f, 0.0f, degrees));
    turnMR = &add (Param::linear ("turnMR", "Turn middle and right", -180.0f, 180.0f, 0.0f, degrees));
    const juce::StringArray ways { "Forwards", "Backwards", "Back and forth" };
    heard = &add (Param::choice ("heard", "What is heard", ways, forwards));
    back = &add (Param::choice ("back", "What is fed back", ways, forwards));
    order = &add (Param::choice ("order", "Order", { "Filter, effects, feedback", "Effects, filter, feedback", "Filter, feedback, effects",
                                                     "Effects, feedback, filter", "Feedback, filter, effects", "Feedback, effects, filter" }, 0));
    dry = &add (Param::fader ("dry", "Dry"));
    auto w = Param::fader ("wet", "Echoes");
    w.defaultValue = std::cbrt (0.25f); // -6 dB
    wet = &add (std::move (w));
    Param::Spec slow;
    slow.id = "inertia"; slow.name = "Inertia";
    slow.toNatural = [] (float n) { return 3.0f * n * n; };
    slow.toText = [] (float n) { const auto s = 3.0f * n * n; return n < 0.02f ? juce::String ("Jumps") : s < 1.0f ? juce::String (juce::roundToInt (s * 1000.0f)) + " ms" : juce::String (s, 2) + " s"; };
    inertia = &add (std::move (slow));
    wobble = &add (Param::percent ("wobble", "Wobble", 0.0f));
    wobbleRate = &add (Param::logarithmic ("wobbleRate", "Wobble speed", 0.05f, 10.0f, 0.6f, "Hz"));
    duck = &add (Param::percent ("duck", "Ducking", 0.0f));
    freeze = &add (Param::toggle ("freeze", "Freeze", false));
    longest = &add (Param::choice ("longest", "Longest", { "2 s", "5 s", "10 s", "20 s" }, 0));
    longest->addListener (this);
    publish();
    rows.take();
}

DelayAdvanced::~DelayAdvanced() { stopTimer(); longest->removeListener (this); }

//==============================================================================
std::vector<ModuleInfo> DelayAdvanced::canBeInside()
{
    std::vector<ModuleInfo> v;
    for (const auto& t : Chain::effectTypes())
        if (! juce::StringArray { "delayadv", "pedalboard", "looper", "vocoder-effect", "amp", "convolution" }.contains (t.id)) v.push_back (t);
    return v;
}

Module* DelayAdvanced::putInside (int place, const juce::String& type)
{
    if (! juce::isPositiveAndBelow (place, numInside)) return nullptr;
    std::shared_ptr<Module> fresh;
    if (type.isNotEmpty())
    {
        const auto all = canBeInside();
        if (std::none_of (all.begin(), all.end(), [&] (const ModuleInfo& t) { return t.id == type; })) return nullptr;
        fresh = Chain::makeEffect (type);
        for (auto* p : fresh->params()) follow (*p); // a change to one is a change to the delay
        follow (fresh->onOff);
    }
    {
        const std::scoped_lock l (making);
        if (fresh != nullptr && preparedRate > 0.0) fresh->prepare (preparedRate, chunk);
        places[(size_t) place] = fresh;
        publish();
    }
    touched();
    return fresh.get();
}

void DelayAdvanced::publish()
{
    auto next = std::make_shared<Row>();
    next->places = places;
    rows.give (std::move (next));
}

std::vector<Module*> DelayAdvanced::inner() const
{
    rows.tidy(); // asked for all the time, so that what was taken out doesn't stay in memory
    std::vector<Module*> v;
    for (const auto& p : places) if (p != nullptr) v.push_back (p.get());
    return v;
}

void DelayAdvanced::makeTape()
{
    if (preparedRate <= 0.0) return;
    const auto seconds = longestSeconds[longest->choiceIndex()];
    if (const auto now = tapes.latest(); now != nullptr && now->seconds == seconds && now->rate == preparedRate) return;
    auto t = std::make_shared<Tape> ((int) (2.0 * seconds * preparedRate) + 16384); // playing backwards goes twice as far back
    t->seconds = seconds;
    t->rate = preparedRate;
    tapes.give (std::move (t));
}

void DelayAdvanced::parameterValueChanged (int, float)
{
    if (juce::MessageManager::existsAndIsCurrentThread()) timerCallback();
}

void DelayAdvanced::timerCallback()
{
    const std::scoped_lock l (making);
    makeTape();
}

//==============================================================================
double DelayAdvanced::samplesOf (int line, double rate) const
{
    const auto& p = lines[(size_t) line];
    const double v = p.length->natural(), beat = 60.0 / juce::jmax (1.0, clock.tempo.load (std::memory_order_relaxed));
    const auto unit = p.unit->choiceIndex();
    const auto s = unit == time ? v * 0.001 * rate : unit == sampleCount ? v : v * beat * rate * (unit == sixteenths ? 0.25 : 1.0 / 6.0);
    return std::round (juce::jlimit ((double) nearest, longestSeconds[longest->choiceIndex()] * rate, s)); // whole ones, so that what goes round loses nothing
}

double DelayAdvanced::secondsOf (int line) const
{
    const auto rate = getSampleRate() > 0.0 ? getSampleRate() : 48000.0;
    return samplesOf (line, rate) / rate;
}

/** To the first from the second. */
void DelayAdvanced::matrix (std::array<std::array<float, numLines>, numLines>& m) const
{
    using M = std::array<std::array<float, numLines>, numLines>;
    M all { { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } } };
    const auto turn = [&all] (size_t a, size_t b, float degrees)
    {
        if (degrees == 0.0f) return;
        const auto c = std::cos (degrees * twoPi / 360.0f), s = std::sin (degrees * twoPi / 360.0f);
        const auto was = all;
        for (size_t k = 0; k < numLines; ++k)
        {
            all[a][k] = c * was[a][k] - s * was[b][k];
            all[b][k] = s * was[a][k] + c * was[b][k];
        }
    };
    turn (left, right, std::round (turnLR->natural()));
    turn (left, middle, std::round (turnLM->natural()));
    turn (middle, right, std::round (turnMR->natural()));
    M gains {};
    for (size_t i = 0; i < numLines; ++i) gains[i][i] = lines[i].feedback->get();
    gains[right][left] = leftToRight->get();
    gains[left][right] = rightToLeft->get();
    for (size_t to = 0; to < numLines; ++to)
        for (size_t from = 0; from < numLines; ++from)
        {
            m[to][from] = 0.0f;
            for (size_t k = 0; k < numLines; ++k) m[to][from] += gains[to][k] * all[k][from];
        }
}

std::vector<DelayAdvanced::Echo> DelayAdvanced::echoes (double upTo) const
{
    std::array<std::array<float, numLines>, numLines> m;
    matrix (m);
    double length[numLines];
    for (int i = 0; i < numLines; ++i) length[i] = secondsOf (i);
    const auto later = [] (const Echo& a, const Echo& b) { return a.at > b.at; };
    std::priority_queue<Echo, std::vector<Echo>, decltype (later)> coming (later);
    for (int i = 0; i < numLines; ++i) if (const auto in = lines[(size_t) i].input->get(); in > 0.0f) coming.push ({ 0.0, i, in });
    std::vector<Echo> all;
    for (int n = 0; n < 600 && ! coming.empty(); ++n)
    {
        const auto e = coming.top();
        coming.pop();
        const auto i = (size_t) e.line;
        if (const Echo h { e.at + length[i] * (1.0 - lines[i].phase->get()), e.line, std::abs (e.level) * lines[i].level->get() }; h.at <= upTo && h.level > 0.01) all.push_back (h);
        if (e.at + length[i] > upTo) continue;
        for (size_t to = 0; to < numLines; ++to)
            if (const auto level = e.level * m[to][i]; std::abs (level) > 0.02) coming.push ({ e.at + length[i], (int) to, level });
    }
    return all;
}

//==============================================================================
bool DelayAdvanced::isBusy() const noexcept
{
    if (freeze->isOn()) return true;
    // An echo may be longer in coming than a sound is given to fall silent
    return quiet < (int) (2.0 * juce::jmax (samples[0], samples[1], samples[2])) + 4096;
}

void DelayAdvanced::prepareToPlay (double sr, int)
{
    const std::scoped_lock l (making);
    preparedRate = sr;
    makeTape();
    tapes.take();
    rows.take();
    for (const auto& p : places) if (p != nullptr) p->prepare (sr, chunk);
    work.setSize (2 * numLines, chunk);
    for (auto& line : sections) for (auto& s : line) s.prepare (sr);
    aimFilters (true);
    seen = changeCount();
    std::array<std::array<float, numLines>, numLines> m;
    matrix (m);
    for (size_t i = 0; i < numLines; ++i)
    {
        const auto& p = lines[i];
        samples[i] = samplesOf ((int) i, sr);
        hears[i] = feeds[i] = {};
        hears[i].now.delay = juce::jmax ((double) nearest, std::round (samples[i] * (1.0 - p.phase->get())));
        feeds[i].now.delay = samples[i];
        for (size_t k = 0; k < numLines; ++k) mixes[i][k].jump (m[i][k]);
        ins[i].jump (p.input->get());
        balances[i].jump (p.balance->natural() * 0.01f);
        const MixGains pan (p.pan->get());
        outL[i].jump (p.level->get() * pan.dry);
        outR[i].jump (p.level->get() * pan.wet);
        limits[i].jump (juce::Decibels::decibelsToGain (p.limit->natural()));
    }
    preNow.jump (juce::Decibels::decibelsToGain (pre->natural()));
    dryNow.jump (dry->natural());
    wetNow.jump (wet->natural());
    duckNow.jump (duck->get());
    joinNow.jump ((float) joins->choiceIndex());
    hold.jump (freeze->isOn() ? 1.0f : 0.0f);
    round = heardDoor = {};
    reset();
    if (! isTimerRunning()) startTimerHz (10);
}

void DelayAdvanced::reset()
{
    if (auto* t = tapes.current()) t->from = when;
    for (auto& line : sections) for (auto& s : line) s.clear();
    if (const auto* r = rows.current()) for (const auto& p : r->places) if (p != nullptr) p->reset();
    loud = 0.0f;
    press.jump (0.0f);
    quiet = Silence::most;
}

void DelayAdvanced::aimFilters (bool jump)
{
    static constexpr Shape::Kind kinds[] { Shape::band, Shape::lowPass, Shape::highPass, Shape::bandPass, Shape::notch };
    for (size_t i = 0; i < numLines; ++i)
    {
        const auto& p = lines[i];
        const auto kind = kinds[p.filter->choiceIndex()];
        const auto count = p.filter->choiceIndex() == 0 ? 0 : p.stages->choiceIndex() + 1;
        // However many there are in a row, they ring as much as one would
        constexpr auto plain = juce::MathConstants<double>::sqrt2 * 0.5;
        const auto isCut = kind == Shape::lowPass || kind == Shape::highPass;
        const auto q = isCut ? plain * std::pow (10.0 / plain, p.resonance->get() / juce::jmax (1, count)) : 0.5 * std::pow (30.0, p.resonance->get());
        const auto shape = Shape::of (kind, p.cutoff->natural(), 1.0 / q, 0.0, getSampleRate());
        for (size_t k = 0; k < mostStages; ++k)
        {
            auto& s = sections[i][k];
            if ((int) k >= count) { if (jump) s.jumpTo (shape.flat()); else s.fadeOut(); }
            else if (jump)        s.jumpTo (shape);
            else                  s.aim (shape);
        }
    }
}

void DelayAdvanced::filter (float* const* x, int n)
{
    for (size_t i = 0; i < numLines; ++i) for (auto& s : sections[i]) s.run (x + i, 1, n);
}

void DelayAdvanced::goInside (float* const* x, int n, const float* open)
{
    const auto* r = rows.current();
    if (r == nullptr) return;
    float* both[] { x[left], x[right] };
    juce::AudioBuffer<float> b (both, 2, n);
    for (const auto& p : r->places)
    {
        if (p == nullptr) continue;
        for (auto* side : both) juce::FloatVectorOperations::multiply (side, open, n); // at each, as the one before may still sound when this is new
        p->clock.set (clock);
        p->process (b, none);
        none.clear();
        if (! isFinite (b)) { b.clear(); p->reset(); }
    }
}

void DelayAdvanced::across (float* const* x, int n, const float* pressed)
{
    for (int k = 0; k < n; ++k)
    {
        const float in[] { x[0][k], x[1][k], x[2][k] };
        const auto aside = 1.0f - joinNow.next() * pressed[k];
        for (size_t to = 0; to < numLines; ++to)
        {
            auto y = 0.0f;
            for (size_t from = 0; from < numLines; ++from) y += mixes[to][from].next() * in[from];
            x[to][k] = limited (y * aside, limits[to].next());
        }
    }
}

void DelayAdvanced::run (float* l, float* r, int n)
{
    auto& tape = *tapes.current();
    const auto sr = getSampleRate();
    auto* const* w = work.getArrayOfWritePointers();
    float* const* x = w;              // what goes round
    float* const* kept = w + numLines; // the same as it was read

    // How loud it is played, for what gives way to it
    const auto peak = juce::jmax (juce::FloatVectorOperations::findMaximum (l, n), -juce::FloatVectorOperations::findMinimum (l, n),
                                  juce::FloatVectorOperations::findMaximum (r, n), -juce::FloatVectorOperations::findMinimum (r, n));
    loud += (juce::jmin (4.0f, peak) - loud) * (1.0f - std::exp (-(float) n / ((peak > loud ? 0.005f : 0.25f) * (float) sr)));
    press.aim (juce::jmin (1.0f, loud * 4.0f), 1.0f, n);
    float pressed[chunk];
    for (int k = 0; k < n; ++k) pressed[k] = press.next();

    swing += wobbleRate->natural() * n / sr;
    swing -= std::floor (swing);
    const auto depth = wobble->get() * wobble->get() * 0.004 * sr * (1.0f - hold.now);
    const auto glide = inertia->get() < 0.02f ? 0.0 : 1.0 / (juce::jmax (0.02f, inertia->natural()) * sr);
    const auto fed = back->choiceIndex(), listened = heard->choiceIndex();
    std::array<double, numLines> sway;
    for (size_t i = 0; i < numLines; ++i)
    {
        sway[i] = depth * (1.0 + std::sin (juce::MathConstants<double>::twoPi * (swing + (double) i / 3.0)));
        const auto by = (sway[i] - swayed[i]) / n;
        for (int k = 0; k < n; ++k)
            kept[i][k] = feeds[i].next (tape, i, when + k, samples[i], samples[i], 0.0, fed, swayed[i] + by * k, glide, sr);
    }

    // What goes inside starts from nothing after a change, as what comes out does
    float open[chunk], heardOpen[chunk];
    for (int k = 0; k < n; ++k)
    {
        open[k] = round.next(); heardOpen[k] = heardDoor.next();
        for (size_t i = 0; i < numLines; ++i) x[i][k] = open[k] * kept[i][k];
    }

    for (const auto step : orders[order->choiceIndex()])
    {
        if (step == filters) filter (x, n);
        if (step == effects) goInside (x, n, open);
        if (step == feedbacks) across (x, n, pressed);
    }

    auto most = 0.0f, sum = 0.0f;
    for (int k = 0; k < n; ++k)
    {
        const auto h = hold.next(), g = preNow.next() * (1.0f - h) * heardOpen[k];
        for (size_t i = 0; i < numLines; ++i)
        {
            const auto b = balances[i].next();
            const auto in = g * ins[i].next() * 0.5f * ((1.0f - b) * l[k] + (1.0f + b) * r[k]);
            const auto again = h * kept[i][k] + (1.0f - h) * open[k] * x[i][k]; // frozen, it goes round as it is
            const auto y = limited (in + again, 4.0f);
            most = juce::jmax (most, std::abs (y));
            sum += y;
            tape.x[i][(size_t) ((when + k) & tape.mask)] = y;
        }
    }
    if (! std::isfinite (sum)) // something that is no number got in, and would go round for ever
    {
        tape.from = when + n;
        for (auto& line : sections) for (auto& s : line) s.clear();
        most = 0.0f;
    }
    if (most > 1.0e-5f) quiet = 0; else quiet += n;

    for (int k = 0; k < n; ++k) kept[left][k] = kept[right][k] = 0.0f;
    for (size_t i = 0; i < numLines; ++i)
    {
        const auto by = (sway[i] - swayed[i]) / n;
        const double phase = lines[i].phase->get(), delay = juce::jmax ((double) nearest, std::round (samples[i] * (1.0 - phase)));
        for (int k = 0; k < n; ++k)
        {
            const auto y = hears[i].next (tape, i, when + k, delay, samples[i], phase, listened, swayed[i] + by * k, glide, sr);
            kept[left][k] += outL[i].next() * y;
            kept[right][k] += outR[i].next() * y;
        }
        swayed[i] = sway[i];
    }
    for (int k = 0; k < n; ++k)
    {
        const auto d = dryNow.next(), e = wetNow.next() * heardOpen[k] * (1.0f - duckNow.next() * pressed[k]);
        l[k] = d * l[k] + e * kept[left][k];
        r[k] = d * r[k] + e * kept[right][k];
    }
    when += n;
}

void DelayAdvanced::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    const auto sr = getSampleRate();
    if (tapes.current() == nullptr) return;
    if (const auto now = changeCount(); now != seen) { seen = now; aimFilters (false); }
    for (int i = 0; i < numLines; ++i) samples[(size_t) i] = juce::jmin (samplesOf (i, sr), tapes.current()->seconds * sr);
    std::array<std::array<float, numLines>, numLines> m;
    matrix (m);

    for (int from = 0; from < buffer.getNumSamples(); from += chunk)
    {
        const auto n = juce::jmin (chunk, buffer.getNumSamples() - from);
        // Other effects inside, or lines of another length, change what is heard from one sample to the next, so it is quiet for a moment
        if (rows.hasNew() && round.now <= 0.0f) rows.take();
        if (tapes.hasNew() && round.now <= 0.0f && heardDoor.now <= 0.0f) tapes.take()->from = when;
        const auto quick = (float) (1.0 / (0.005 * sr));
        round.step = rows.hasNew() || tapes.hasNew() ? -quick : quick;
        heardDoor.step = tapes.hasNew() ? -quick : quick;
        const auto share = [&] (double seconds) { return 1.0f - (float) std::exp (-n / (seconds * sr)); };
        const auto a = share (0.01);
        for (size_t i = 0; i < numLines; ++i)
        {
            const auto& p = lines[i];
            for (size_t k = 0; k < numLines; ++k) mixes[i][k].aim (m[i][k], a, n);
            ins[i].aim (p.input->get(), a, n);
            balances[i].aim (p.balance->natural() * 0.01f, a, n);
            const MixGains pan (p.pan->get());
            outL[i].aim (p.level->get() * pan.dry, a, n);
            outR[i].aim (p.level->get() * pan.wet, a, n);
            limits[i].aim (juce::Decibels::decibelsToGain (p.limit->natural()), a, n);
        }
        preNow.aim (juce::Decibels::decibelsToGain (pre->natural()), a, n);
        dryNow.aim (dry->natural(), a, n);
        wetNow.aim (wet->natural(), a, n);
        duckNow.aim (duck->get(), a, n);
        joinNow.aim ((float) joins->choiceIndex(), a, n);
        hold.aim (freeze->isOn() ? 1.0f : 0.0f, a, n);
        run (buffer.getWritePointer (0, from), buffer.getWritePointer (1, from), n);
    }
}

//==============================================================================
std::vector<Page> DelayAdvanced::panel()
{
    const auto row = [] (const juce::String& id, const juce::String& name, std::vector<Control> controls)
    {
        std::vector<Cell> cells;
        cells.push_back ({ {}, name });
        for (auto& c : controls) { c.param = id + c.param; cells.push_back ({ { c } }); }
        return cells;
    };
    ek::Section table { "The three lines", 1.0f, {} }, filterTable { "A filter in each line's repeats", 2.2f, {} };
    table.columns = { 54, 124, 84, 84, 84, 84, 84, 84, 84 };
    filterTable.columns = { 54, 120, 84, 84, 70, 84 };
    table.ruled = filterTable.ruled = true;
    for (size_t i = 0; i < numLines; ++i)
    {
        table.grid.push_back (row (lineIds[i], lineNames[i], { { "Unit", "", { "Time", "Samples", "1/16", "1/16 trip." } }, { "Length", "Length" }, { "Phase", "Phase" }, { "Feedback", "Repeats" }, { "Level", "Level" },
                                                               { "Pan", "Pan" }, { "Input", "Input" }, { "Balance", "Input from" } }));
        filterTable.grid.push_back (row (lineIds[i], lineNames[i], { { "Filter", "" }, { "Cutoff", "Cutoff" }, { "Resonance", "Resonance" }, { "Stages", "In a row" }, { "Limit", "Limit" } }));
    }

    Graph g;
    g.type = Graph::Type::picture;
    g.live = true; // the tempo moves it too
    g.picture = [this] (juce::Graphics& to, juce::Rectangle<float> r)
    {
        static constexpr double spans[] { 0.5, 1.0, 2.0, 4.0, 8.0, 16.0, 32.0, 64.0 };
        const auto most = juce::jmax (secondsOf (left), secondsOf (right), lines[middle].level->get() > 0.0f ? secondsOf (middle) : 0.0) * 5.0;
        auto span = spans[7];
        for (auto s : spans) if (s >= most) { span = s; break; }
        const auto names = r.removeFromLeft (52.0f), marks = r.removeFromBottom (14.0f);
        to.setFont (13.0f);
        for (int i = 0; i <= 8; ++i)
        {
            const auto x = r.getX() + r.getWidth() * (float) i / 8.0f;
            to.setColour (juce::Colours::white.withAlpha (0.08f));
            to.fillRect (x, r.getY(), 1.0f, r.getHeight());
            to.setColour (juce::Colours::white.withAlpha (0.4f));
            if (i % 2 == 0 && i < 8) to.drawText (juce::String (span * i / 8.0, span < 1.0 ? 3 : span < 4.0 ? 2 : 1) + " s", juce::Rectangle<float> (x + 3.0f, marks.getY(), 60.0f, marks.getHeight()), juce::Justification::centredLeft);
        }
        const auto h = r.getHeight() / (float) numLines;
        for (int i = 0; i < numLines; ++i)
        {
            to.setColour (juce::Colours::white.withAlpha (lines[(size_t) i].level->get() > 0.0f ? 0.6f : 0.25f));
            to.drawText (lineNames[i], names.withTop (r.getY() + h * (float) i).withHeight (h), juce::Justification::centredLeft);
            to.setColour (juce::Colours::white.withAlpha (0.15f));
            to.fillRect (r.getX(), r.getY() + h * (float) (i + 1) - 1.0f, r.getWidth(), 1.0f);
        }
        for (const auto& e : echoes (span))
        {
            const auto height = juce::jmax (2.0f, (h - 4.0f) * (float) juce::jmin (1.0, std::sqrt (e.level)));
            to.setColour (juce::Colour (info.accent).withRotatedHue (0.12f * (float) (e.line - 1)).withAlpha (0.35f + 0.6f * (float) juce::jmin (1.0, e.level)));
            to.fillRoundedRectangle (r.getX() + r.getWidth() * (float) (e.at / span), r.getY() + h * (float) (e.line + 1) - 1.0f - height, 4.0f, height, 1.5f);
        }
    };
    Graph slots;
    slots.type = Graph::Type::inside;

    return { { "Lines", { { { "The echoes of a short sound", 2.6f, {}, g }, { "Levels", 1.0f, { { { "pre", "Gain before" }, { "dry", "Dry" }, { "wet", "Echoes" } } } } }, { table } } },
             { "Repeats", { { filterTable, { "From line to line", 1.0f, { { { "leftToRight", "L to R" }, { "rightToLeft", "R to L" } }, { { "turnLR", "Turn L R" }, { "turnLM", "Turn L M" }, { "turnMR", "Turn M R" } }, { { "order", "", { "Filt, fx, fb", "Fx, filt, fb", "Filt, fb, fx", "Fx, fb, filt", "Fb, filt, fx", "Fb, fx, filt" } } } } } } } },
             { "Inside", { { { "Effects that left and right go through each time round", 1.0f, {}, slots } } } },
             { "Movement", { { { "Direction", 1.0f, { { { "heard", "What is heard" } }, { { "back", "What is fed back" } }, { { "joins", "Playing" } } } },
                               { "Hold", 1.0f, { { { "freeze", "Freeze" } }, { { "longest", "Longest length" } } } } },
                             { { "Movement", 1.0f, { { { "inertia", "Inertia" }, { "wobble", "Wobble" }, { "wobbleRate", "Wobble speed" }, { "duck", "Ducking" } } } } } } } };
}

//==============================================================================
void DelayAdvanced::replacing()
{
    const std::scoped_lock l (making);
    if (std::all_of (places.begin(), places.end(), [] (const auto& p) { return p == nullptr; })) return;
    for (auto& p : places) p = nullptr;
    publish();
}

void DelayAdvanced::saveExtra (juce::XmlElement& xml) const
{
    for (int i = 0; i < numInside; ++i)
        if (const auto& p = places[(size_t) i]; p != nullptr)
        {
            auto* e = xml.createNewChildElement ("Inside");
            e->setAttribute ("place", i + 1);
            e->addChildElement (p->saveState().release());
        }
}

void DelayAdvanced::loadExtra (const juce::XmlElement& xml)
{
    for (auto* e : xml.getChildWithTagNameIterator ("Inside"))
        if (const auto* m = e->getChildByName ("Module"))
            if (auto* p = putInside (e->getIntAttribute ("place") - 1, m->getStringAttribute ("id"))) p->loadState (*m);
}

//==============================================================================
namespace
{
struct ReadyInside { const char* type; Module::Settings settings {}; };
struct Ready { const char *group, *name; Module::Settings settings; std::vector<ReadyInside> inside {}; };

const std::vector<Ready>& readyDelays()
{
    enum { noFilter, low, high, bandOnly, without };
    static const std::vector<Ready> all {
        { "Plain", "Clean Stereo", { { "lLength", 375 }, { "rLength", 500 } } },
        { "Plain", "Left, Then Right", { { "lLength", 500 }, { "rLength", 500 }, { "rPhase", 0.5f }, { "lBalance", 0 }, { "rBalance", 0 }, { "lFeedback", 0.45f }, { "rFeedback", 0.45f } } },
        { "Plain", "Tape, Well Used", { { "lLength", 420 }, { "rLength", 432 }, { "lFilter", low }, { "rFilter", low }, { "lCutoff", 2800 }, { "rCutoff", 2600 }, { "lFeedback", 0.5f }, { "rFeedback", 0.5f },
                                         { "lLimit", -12 }, { "rLimit", -12 }, { "wobble", 0.35f }, { "inertia", 0.35f } } },
        { "Plain", "Quiet While You Play", { { "lLength", 450 }, { "rLength", 600 }, { "lFeedback", 0.5f }, { "rFeedback", 0.5f }, { "duck", 0.85f }, { "wet", 0.5f } } },
        { "In time", "Dotted Eighths", { { "lUnit", sixteenths }, { "rUnit", sixteenths }, { "lLength", 3 }, { "rLength", 3 }, { "lFeedback", 0.45f }, { "rFeedback", 0.45f }, { "lFilter", high }, { "rFilter", high }, { "lCutoff", 180 }, { "rCutoff", 180 } } },
        { "In time", "Three Against Four", { { "lUnit", sixteenths }, { "rUnit", sixteenths }, { "lLength", 3 }, { "rLength", 4 }, { "lFeedback", 0.5f }, { "rFeedback", 0.5f } } },
        { "In time", "Three Lines, Three Lengths", { { "lUnit", sixteenths }, { "mUnit", sixteenths }, { "rUnit", sixteenths }, { "lLength", 3 }, { "mLength", 4 }, { "rLength", 5 }, { "mLevel", 0.8f }, { "lFeedback", 0.5f }, { "mFeedback", 0.4f }, { "rFeedback", 0.5f },
                                                      { "lFilter", low }, { "mFilter", bandOnly }, { "rFilter", high }, { "lCutoff", 2500 }, { "mCutoff", 1200 }, { "rCutoff", 900 } } },
        { "In time", "Round and Round", { { "lUnit", sixteenths }, { "mUnit", sixteenths }, { "rUnit", sixteenths }, { "lLength", 2 }, { "mLength", 2 }, { "rLength", 2 }, { "lBalance", 0 }, { "lInput", 1 }, { "mInput", 0 }, { "rInput", 0 }, { "mLevel", 1 },
                                          { "lFeedback", 0.8f }, { "mFeedback", 0.8f }, { "rFeedback", 0.8f }, { "turnLM", 90 }, { "turnMR", 90 } } },
        { "In time", "Triplets Falling", { { "lUnit", triplets }, { "rUnit", triplets }, { "lLength", 2 }, { "rLength", 4 }, { "lFeedback", 0.55f }, { "rFeedback", 0.55f }, { "lFilter", low }, { "rFilter", low }, { "lCutoff", 1800 }, { "rCutoff", 1800 }, { "leftToRight", 0.25f } } },
        { "Backwards", "Turned Around", { { "heard", backwards }, { "lLength", 800 }, { "rLength", 800 }, { "lFeedback", 0.3f }, { "rFeedback", 0.3f } } },
        { "Backwards", "Back and Forth", { { "heard", bothInTurn }, { "back", bothInTurn }, { "lLength", 600 }, { "rLength", 450 }, { "lFeedback", 0.55f }, { "rFeedback", 0.55f } } },
        { "Backwards", "Only Now and Then", { { "back", backwards }, { "lUnit", sixteenths }, { "rUnit", sixteenths }, { "lLength", 6 }, { "rLength", 8 }, { "lFeedback", 0.6f }, { "rFeedback", 0.6f } } },
        { "Filtered", "Sinking", { { "lLength", 330 }, { "rLength", 440 }, { "lFeedback", 0.75f }, { "rFeedback", 0.75f }, { "lFilter", low }, { "rFilter", low }, { "lCutoff", 1500 }, { "rCutoff", 1300 }, { "lStages", 1 }, { "rStages", 1 } } },
        { "Filtered", "Thinning Out", { { "lLength", 300 }, { "rLength", 410 }, { "lFeedback", 0.75f }, { "rFeedback", 0.75f }, { "lFilter", high }, { "rFilter", high }, { "lCutoff", 700 }, { "rCutoff", 900 } } },
        { "Filtered", "Dub Siren Echo", { { "lUnit", sixteenths }, { "rUnit", sixteenths }, { "lLength", 3 }, { "rLength", 6 }, { "lFeedback", 0.85f }, { "rFeedback", 0.8f }, { "lFilter", bandOnly }, { "rFilter", bandOnly }, { "lCutoff", 900 }, { "rCutoff", 1100 },
                                          { "lResonance", 0.2f }, { "rResonance", 0.2f }, { "lLimit", -9 }, { "rLimit", -9 }, { "inertia", 0.4f } } },
        { "Filtered", "Singing Pipes", { { "lUnit", sampleCount }, { "rUnit", sampleCount }, { "lLength", 218 }, { "rLength", 327 }, { "lFeedback", 0.93f }, { "rFeedback", 0.93f }, { "lFilter", low }, { "rFilter", low }, { "lCutoff", 6000 }, { "rCutoff", 6000 }, { "wet", 0.5f } } },
        { "With effects inside", "Climbing", { { "lLength", 380 }, { "rLength", 520 }, { "lFeedback", 0.6f }, { "rFeedback", 0.6f }, { "lFilter", low }, { "rFilter", low }, { "lCutoff", 5000 }, { "rCutoff", 5000 } },
            { { "harmonizer", { { "semi1", 12 }, { "level1", 1 }, { "level2", 0 }, { "dry", 0 } } } } },
        { "With effects inside", "Falling by Fifths", { { "lLength", 450 }, { "rLength", 600 }, { "lFeedback", 0.65f }, { "rFeedback", 0.65f } }, { { "harmonizer", { { "semi1", -7 }, { "level1", 1 }, { "level2", 0 }, { "dry", 0 } } } } },
        { "With effects inside", "Into the Fog", { { "lLength", 500 }, { "rLength", 700 }, { "lFeedback", 0.55f }, { "rFeedback", 0.55f }, { "turnLR", 35 } }, { { "reverb", { { "mix", 0.6f } } } } },
        { "With effects inside", "Wearing Down", { { "lLength", 360 }, { "rLength", 360 }, { "lFeedback", 0.7f }, { "rFeedback", 0.7f }, { "turnLR", 90 } }, { { "crusher" }, { "chorus", { { "mix", 0.4f } } } } } };
    return all;
}
} // namespace

std::vector<Module::FactoryPreset> DelayAdvanced::factoryPresets() const
{
    std::vector<FactoryPreset> v;
    for (const auto& r : readyDelays()) v.push_back ({ r.name, r.settings, r.group });
    return v;
}

void DelayAdvanced::applyPreset (const FactoryPreset& preset)
{
    apply (preset.settings); // which also empties the places
    for (const auto& r : readyDelays())
        if (preset.name == r.name)
            for (size_t i = 0; i < r.inside.size(); ++i)
                if (auto* m = putInside ((int) i, r.inside[i].type)) m->apply (r.inside[i].settings);
}

} // namespace ek
