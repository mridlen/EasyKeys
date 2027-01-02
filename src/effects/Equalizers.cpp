#include "Equalizers.h"

// The EQ with 31 sliders, and the one with as many bands as are wanted

namespace ek
{
using namespace tools;

//==============================================================================
namespace thirds
{
juce::String idOf (int band) { return "hz" + juce::String ((int) places[band]); }
juce::String labelOf (int band)
{
    const auto hz = places[band];
    if (hz < 1000.0) return juce::String ((int) hz); // 31.5 goes by 31 on most
    const auto k = juce::String (hz / 1000.0, 2);
    return k.trimCharactersAtEnd ("0").trimCharactersAtEnd (".") + "k";
}

static constexpr double octaves = 0.5; // wide enough to join with their neighbours, and narrow enough to be told apart

/** What a band does, in decibels times ln (10) / 10 and before the logarithm: the power it lets through, `away` being the distance squared. */
static double power (double away, double damping, double A)
{
    const auto flat = (1.0 - away) * (1.0 - away), d = damping * damping * away;
    return (flat + d * A * A) / (flat + d / (A * A));
}

void Solver::prepare (double sr)
{
    rate = sr;
    used = 0;
    while (used < count && places[used] < 0.48 * sr) ++used;
    const auto at = [sr] (int i) { return std::tan (juce::MathConstants<double>::pi * places[i] / sr); };
    for (int j = 0; j < used; ++j)
    {
        damping[(size_t) j] = Shape::dampingFor (Shape::band, octaves, places[j], sr);
        for (int i = 0; i < used; ++i) away[(size_t) i][(size_t) j] = juce::square (at (i) / at (j));
    }
    // How much of each filter's decibels arrives at each place, and the inverse of that
    auto m = std::make_unique<std::array<std::array<double, 2 * count>, count>>();
    const auto A = std::pow (10.0, 6.0 / 40.0);
    for (size_t i = 0; i < (size_t) used; ++i)
        for (size_t j = 0; j < (size_t) used; ++j)
        {
            (*m)[i][j] = 10.0 * std::log10 (power (away[i][j], damping[j], A)) / 6.0;
            (*m)[i][j + (size_t) used] = i == j ? 1.0 : 0.0;
        }
    for (size_t p = 0; p < (size_t) used; ++p)
    {
        auto best = p;
        for (auto i = p; i < (size_t) used; ++i) if (std::abs ((*m)[i][p]) > std::abs ((*m)[best][p])) best = i;
        std::swap ((*m)[p], (*m)[best]);
        const auto by = 1.0 / (*m)[p][p];
        for (auto& v : (*m)[p]) v *= by;
        for (size_t i = 0; i < (size_t) used; ++i)
            if (const auto f = (*m)[i][p]; i != p && f != 0.0)
                for (size_t j = 0; j < 2 * (size_t) used; ++j) (*m)[i][j] -= f * (*m)[p][j];
    }
    for (size_t i = 0; i < (size_t) used; ++i) for (size_t j = 0; j < (size_t) used; ++j) inverse[i][j] = (*m)[i][j + (size_t) used];
}

void Solver::solve (const std::array<double, count>& wanted, std::array<double, count>& set) const
{
    set.fill (0.0);
    const auto n = (size_t) used;
    if (std::all_of (wanted.begin(), wanted.begin() + used, [] (double v) { return v == 0.0; })) return;
    std::array<double, count> A, missing;
    for (int turn = 0; turn < 5; ++turn) // the decibels of a filter aren't quite in proportion to its own, so a few times over
    {
        for (size_t j = 0; j < n; ++j) A[j] = std::pow (10.0, set[j] / 40.0);
        for (size_t i = 0; i < n; ++i)
        {
            auto p = 1.0;
            for (size_t j = 0; j < n; ++j) p *= power (away[i][j], damping[j], A[j]);
            missing[i] = wanted[i] - 10.0 * std::log10 (p);
        }
        for (size_t j = 0; j < n; ++j)
        {
            auto by = 0.0;
            for (size_t i = 0; i < n; ++i) by += inverse[j][i] * missing[i];
            set[j] = juce::jlimit (-36.0, 36.0, set[j] + by);
        }
    }
    for (size_t j = 0; j < n; ++j) if (std::abs (set[j]) < 0.003) set[j] = 0.0; // far from any slider that is moved
}

Shape Solver::shapeOf (int j, double db) const { return Shape::of (Shape::band, places[j], damping[(size_t) j], db, rate); }

double Solver::response (const std::array<double, count>& set, double hz) const
{
    std::complex<double> all (1.0);
    for (int j = 0; j < used; ++j) if (set[(size_t) j] != 0.0) all *= shapeOf (j, set[(size_t) j]).at (hz, rate);
    return 20.0 * std::log10 (std::abs (all));
}
} // namespace thirds

//==============================================================================
class SliderEq final : public Module
{
public:
    SliderEq() : Module ({ "eq31", "EQ (31-Band)", "A slider for every third of an octave", 0xff6fd1c4, false, "EQ 31" })
    {
        range = &add (Param::choice ("range", "Range", { "6 dB", "12 dB" }, 1));
        for (int i = 0; i < thirds::count; ++i)
        {
            Param::Spec s;
            s.id = thirds::idOf (i);
            s.name = (thirds::places[i] < 1000.0 ? juce::String (thirds::places[i]) + " Hz" : juce::String (thirds::places[i] / 1000.0) + " kHz");
            s.defaultValue = 0.5f;
            s.bipolar = true;
            s.toNatural = [r = range] (float n) { return (2.0f * n - 1.0f) * (r->choiceIndex() == 0 ? 6.0f : 12.0f); };
            s.toText = [r = range] (float n)
            {
                const auto v = (2.0f * n - 1.0f) * (r->choiceIndex() == 0 ? 6.0f : 12.0f);
                return (v > 0.05f ? "+" : "") + juce::String (v, 1) + " dB";
            };
            bands[(size_t) i] = &add (std::move (s));
        }
        level = &add (Param::linear ("level", "Level", -12.0f, 12.0f, 0.0f, "dB", 1));
    }

    std::vector<Page> panel() override
    {
        Graph g;
        g.type = Graph::Type::faders;
        for (int i = 0; i < thirds::count; ++i) { g.bars.add (thirds::idOf (i)); g.columnNames.add (thirds::labelOf (i)); }
        g.watched = { "range" };
        return { { "EQ", { { { "Draw across the sliders, or move one", 10.0f, {}, g }, { "All of it", 1.3f, { { { "level", "Level" } }, { { "range", "" } } } } } } } };
    }

    std::vector<FactoryPreset> factoryPresets() const override
    {
        return { { "Smile", { { "hz31", 3 }, { "hz40", 4 }, { "hz50", 5 }, { "hz63", 5 }, { "hz80", 4.5f }, { "hz100", 3.5f }, { "hz125", 2.5f }, { "hz160", 1 }, { "hz315", -1 }, { "hz400", -2 }, { "hz500", -2.5f },
                              { "hz630", -2.5f }, { "hz800", -2 }, { "hz1000", -1 }, { "hz2500", 1 }, { "hz3150", 2 }, { "hz4000", 2.5f }, { "hz5000", 3 }, { "hz6300", 3.5f }, { "hz8000", 4 }, { "hz10000", 4 }, { "hz12500", 4 }, { "hz16000", 3.5f } } },
                 { "Less Boom", { { "hz80", -1 }, { "hz100", -2.5f }, { "hz125", -4 }, { "hz160", -5 }, { "hz200", -4.5f }, { "hz250", -3 }, { "hz315", -1.5f } } },
                 { "Less Boxy", { { "hz250", -1.5f }, { "hz315", -3.5f }, { "hz400", -5 }, { "hz500", -5 }, { "hz630", -3.5f }, { "hz800", -1.5f } } },
                 { "Softer Edge", { { "hz1600", -1 }, { "hz2000", -2.5f }, { "hz2500", -4 }, { "hz3150", -5 }, { "hz4000", -4.5f }, { "hz5000", -3 }, { "hz6300", -1.5f } } },
                 { "Words Come Forward", { { "hz80", -6 }, { "hz100", -4 }, { "hz125", -2 }, { "hz250", -2 }, { "hz315", -2 }, { "hz1600", 2 }, { "hz2000", 3.5f }, { "hz2500", 4.5f }, { "hz3150", 4.5f }, { "hz4000", 3 } } },
                 { "Air", { { "hz6300", 1 }, { "hz8000", 2 }, { "hz10000", 3.5f }, { "hz12500", 5 }, { "hz16000", 6 }, { "hz20000", 6 } } },
                 { "Deep", { { "hz25", 2 }, { "hz31", 4 }, { "hz40", 6 }, { "hz50", 6 }, { "hz63", 5 }, { "hz80", 3 }, { "hz100", 1.5f } } },
                 { "Small Radio", { { "hz20", -12 }, { "hz25", -12 }, { "hz31", -12 }, { "hz40", -12 }, { "hz50", -12 }, { "hz63", -12 }, { "hz80", -12 }, { "hz100", -12 }, { "hz125", -11 }, { "hz160", -9 }, { "hz200", -6 }, { "hz250", -3 },
                                    { "hz800", 2 }, { "hz1000", 4 }, { "hz1250", 5 }, { "hz1600", 5 }, { "hz2000", 4 }, { "hz2500", 1 }, { "hz3150", -3 }, { "hz4000", -7 }, { "hz5000", -10 }, { "hz6300", -12 }, { "hz8000", -12 },
                                    { "hz10000", -12 }, { "hz12500", -12 }, { "hz16000", -12 }, { "hz20000", -12 } } } };
    }

    void prepareToPlay (double sr, int) override
    {
        solver.prepare (sr);
        for (auto& s : sections) s.prepare (sr);
        loud.prepare (sr, juce::Decibels::decibelsToGain (level->natural()));
        read();
        solver.solve (wanted, set);
        for (int i = 0; i < thirds::count; ++i) sections[(size_t) i].jumpTo (i < solver.bands() ? solver.shapeOf (i, set[(size_t) i]) : Shape {});
    }
    void reset() override { for (auto& s : sections) s.clear(); }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        if (read())
        {
            solver.solve (wanted, set);
            for (int i = 0; i < solver.bands(); ++i) sections[(size_t) i].aim (solver.shapeOf (i, set[(size_t) i]));
        }
        for (auto& s : sections) s.run (buffer.getArrayOfWritePointers(), 2, buffer.getNumSamples());
        loud.setTargetValue (juce::Decibels::decibelsToGain (level->natural()));
        loud.applyGain (buffer, buffer.getNumSamples());
    }
    using AudioProcessor::processBlock;

private:
    bool read() // whether any has moved
    {
        auto moved = false;
        for (size_t i = 0; i < bands.size(); ++i)
            if (const auto v = (double) bands[i]->natural(); v != wanted[i]) { wanted[i] = v; moved = true; }
        return moved;
    }

    std::array<Param*, thirds::count> bands {};
    Param *range, *level;
    thirds::Solver solver;
    std::array<double, thirds::count> wanted {}, set {};
    std::array<tools::Section, thirds::count> sections;
    Smooth loud;
};

std::unique_ptr<Module> createSliderEq() { return std::make_unique<SliderEq>(); }

//==============================================================================
juce::String ParametricEq::noteAt (double hz)
{
    static constexpr const char* names[] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const auto key = juce::roundToInt (69.0 + 12.0 * std::log2 (juce::jmax (1.0, hz) / 440.0)); // the highest have none on a keyboard
    return juce::String (names[((key % 12) + 12) % 12]) + juce::String ((int) std::floor (key / 12.0) - 1);
}

ParametricEq::ParametricEq() : Module ({ "parameq", "EQ (Parametric)", "Up to 64 bands, each of any kind", 0xff8fd18a, false, "EQ Par" })
{
    level = &add (Param::linear ("level", "Level", -24.0f, 24.0f, 0.0f, "dB", 1));
    phase = &add (Param::toggle ("phase", "Show phase", false));
    usual();
}

ParametricEq::Band& ParametricEq::made (int i)
{
    auto& b = pool[(size_t) i];
    if (b != nullptr) return *b;
    b = std::make_unique<Band>();
    b->number = i;
    const auto id = "b" + juce::String (i + 1), name = "Band " + juce::String (i + 1) + " ";
    const auto own = [this] (std::unique_ptr<Param>& p, Param::Spec s) { p = std::make_unique<Param> (std::move (s)); follow (*p); };
    own (b->on, Param::toggle (id + "on", name + "on", true));
    juce::StringArray kinds;
    for (auto* n : Shape::names) kinds.add (n);
    own (b->kind, Param::choice (id + "kind", name + "kind", kinds, Shape::band));
    auto hz = Param::logarithmic (id + "hz", name + "frequency", 20.0f, 20000.0f, 1000.0f, "Hz");
    hz.toText = [natural = hz.toNatural] (float n)
    {
        const auto v = (double) natural (n);
        return (v < 1000.0 ? juce::String (v, v < 100.0 ? 1 : 0) + " Hz" : juce::String (v / 1000.0, 2) + " kHz") + " (" + noteAt (v) + ")";
    };
    own (b->hz, std::move (hz));
    own (b->gain, Param::linear (id + "gain", name + "gain", -24.0f, 24.0f, 0.0f, "dB", 1));
    own (b->width, Param::logarithmic (id + "width", name + "bandwidth", 0.02f, 4.0f, 1.0f, "oct"));
    return *b;
}

void ParametricEq::use (int i, Kind kind, double hz, double db, double octaves)
{
    auto& b = made (i);
    b.on->set (1.0f);
    b.kind->set (positionOf (*b.kind, (float) kind));
    b.hz->set (positionOf (*b.hz, (float) hz));
    b.gain->set (positionOf (*b.gain, (float) db));
    b.width->set (positionOf (*b.width, (float) octaves));
    playing[(size_t) i] = &b;
}

void ParametricEq::usual()
{
    for (auto& p : playing) p = nullptr;
    use (0, Shape::lowShelf, 100, 0, 2);
    use (1, Shape::band, 300, 0, 1);
    use (2, Shape::band, 1000, 0, 1);
    use (3, Shape::highShelf, 5000, 0, 2);
    touched();
}

std::vector<ParametricEq::Band*> ParametricEq::bands() const
{
    std::vector<Band*> v;
    for (const auto& p : playing) if (auto* b = p.load()) v.push_back (b);
    return v;
}

ParametricEq::Band* ParametricEq::band (int i) const { return juce::isPositiveAndBelow (i, most) ? playing[(size_t) i].load() : nullptr; }

ParametricEq::Band* ParametricEq::addBand (Kind kind, double hz, double db, double octaves)
{
    for (int i = 0; i < most; ++i)
        if (playing[(size_t) i].load() == nullptr)
        {
            use (i, kind, hz, db, octaves);
            touched();
            return playing[(size_t) i];
        }
    return nullptr;
}

void ParametricEq::removeBand (int i)
{
    auto* b = band (i);
    if (b == nullptr) return;
    playing[(size_t) i] = nullptr;
    for (auto* p : b->all()) p->forget(); // the others stay with what moves them
    touched();
}

std::vector<Param*> ParametricEq::extraParams() const
{
    std::vector<Param*> v;
    for (auto* b : bands()) for (auto* p : b->all()) v.push_back (p);
    return v;
}

Shape ParametricEq::shapeOf (const Band& b, double sr)
{
    const auto kind = b.kindNow();
    const double hz = b.hz->natural(), db = b.gain->natural();
    return Shape::of (kind, hz, Shape::dampingFor (kind, b.width->natural(), hz, sr), std::abs (db) < 0.005 ? 0.0 : db, sr);
}

std::complex<double> ParametricEq::response (double hz, const Band* only) const
{
    const auto sr = getSampleRate() > 0.0 ? getSampleRate() : 48000.0;
    if (only != nullptr) return shapeOf (*only, sr).at (hz, sr);
    std::complex<double> all (1.0);
    for (auto* b : bands()) if (b->on->isOn()) all *= shapeOf (*b, sr).at (hz, sr);
    return all;
}

std::vector<Page> ParametricEq::panel()
{
    Graph g;
    g.type = Graph::Type::bands;
    return { { "EQ", { { { "Double-click to add a band, drag it, and turn the wheel for its width", 10.0f, {}, g }, { "All of it", 1.3f, { { { "level", "Level" } }, { { "phase", "Phase" } } } } } } } };
}

void ParametricEq::prepareToPlay (double sr, int)
{
    for (size_t i = 0; i < sections.size(); ++i)
    {
        sections[i].prepare (sr);
        const auto* b = playing[i].load();
        sections[i].jumpTo (b != nullptr && b->on->isOn() ? shapeOf (*b, sr) : Shape {});
    }
    loud.prepare (sr, juce::Decibels::decibelsToGain (level->natural()));
}

void ParametricEq::reset() { for (auto& s : sections) s.clear(); }

void ParametricEq::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    if (const auto now = changeCount(); now != seen)
    {
        seen = now;
        for (size_t i = 0; i < sections.size(); ++i)
        {
            // One that is off or gone glides to doing nothing
            const auto* b = playing[i].load();
            if (b != nullptr && b->on->isOn()) sections[i].aim (shapeOf (*b, getSampleRate()));
            else                               sections[i].fadeOut();
        }
    }
    for (auto& s : sections) s.run (buffer.getArrayOfWritePointers(), 2, buffer.getNumSamples());
    loud.setTargetValue (juce::Decibels::decibelsToGain (level->natural()));
    loud.applyGain (buffer, buffer.getNumSamples());
}

//==============================================================================
static constexpr const char* savedAs[] { "on", "kind", "hz", "gain", "width" };

void ParametricEq::saveExtra (juce::XmlElement& xml) const
{
    const auto all = bands();
    xml.setAttribute ("bands", (int) all.size()); // none at all is something else than not saying
    for (auto* b : all)
    {
        auto* e = xml.createNewChildElement ("Band");
        e->setAttribute ("number", b->number + 1);
        size_t i = 0;
        for (auto* p : b->all())
        {
            const juce::String name (savedAs[i++]);
            if (p == b->kind.get()) e->setAttribute (name, Shape::names[b->kindNow()]); // by name, so that the list can grow
            else                    e->setAttribute (name, p->get());
            p->saveLearned (*e, "cc" + name);
        }
    }
}

void ParametricEq::loadExtra (const juce::XmlElement& xml)
{
    if (! xml.hasAttribute ("bands")) return; // the usual ones
    isLoaded = true;
    for (auto& p : playing) p = nullptr;
    for (auto* e : xml.getChildWithTagNameIterator ("Band"))
    {
        const auto i = e->getIntAttribute ("number") - 1;
        if (! juce::isPositiveAndBelow (i, most)) continue;
        auto& b = made (i);
        size_t n = 0;
        for (auto* p : b.all())
        {
            const juce::String name (savedAs[n++]);
            if (p == b.kind.get())
            {
                auto kind = (int) Shape::band;
                for (int k = 0; k < Shape::numKinds; ++k) if (e->getStringAttribute (name) == Shape::names[k]) kind = k;
                p->set (positionOf (*p, (float) kind));
            }
            else
            {
                const auto v = (float) e->getDoubleAttribute (name, p->spec.defaultValue);
                p->set (std::isfinite (v) ? v : p->spec.defaultValue);
            }
            if (e->hasAttribute ("cc" + name)) p->loadLearned (*e, "cc" + name);
        }
        playing[(size_t) i] = &b;
    }
    for (int i = 0; i < most; ++i) if (pool[(size_t) i] != nullptr && band (i) == nullptr) for (auto* p : pool[(size_t) i]->all()) p->forget();
}

//==============================================================================
namespace
{
struct ReadyBand { Shape::Kind kind; double hz, db, octaves; };
struct ReadyEq { const char* name; std::vector<ReadyBand> bands; };

const std::vector<ReadyEq>& readyEqs()
{
    static const std::vector<ReadyEq> all {
        { "Clear the Lows", { { Shape::highPass, 90, 0, 1.9 }, { Shape::band, 300, -2, 1.5 } } },
        { "Vocal", { { Shape::highPass, 110, 0, 1.9 }, { Shape::band, 280, -3, 1.2 }, { Shape::band, 3200, 2.5, 1.4 }, { Shape::highShelf, 10000, 3, 2 } } },
        { "Acoustic Guitar", { { Shape::highPass, 80, 0, 1.9 }, { Shape::band, 200, -3, 1 }, { Shape::band, 2500, 1.5, 1.5 }, { Shape::highShelf, 9000, 2.5, 2 } } },
        { "Bass That Is Heard", { { Shape::highPass, 32, 0, 1.9 }, { Shape::band, 80, 2.5, 1.2 }, { Shape::band, 300, -3, 1.3 }, { Shape::band, 900, 3, 1.2 }, { Shape::lowPass, 9000, 0, 1.9 } } },
        { "Piano in a Band", { { Shape::highPass, 120, 0, 1.9 }, { Shape::band, 350, -3.5, 1.5 }, { Shape::band, 2200, 2, 1.5 }, { Shape::highShelf, 8000, 2, 2 } } },
        { "Warmer", { { Shape::lowShelf, 180, 2.5, 2 }, { Shape::band, 3500, -1.5, 2 }, { Shape::highShelf, 9000, -2, 2 } } },
        { "Brighter", { { Shape::lowShelf, 150, -1.5, 2 }, { Shape::highShelf, 5000, 4, 2 } } },
        { "Steep Low Cut", { { Shape::highPass, 120, 0, 2.47 }, { Shape::highPass, 120, 0, 1.9 }, { Shape::highPass, 120, 0, 0.74 } } }, // three that together make a sixth-order Butterworth
        { "Hum at 50 Hz", { { Shape::notch, 50, 0, 0.1 }, { Shape::notch, 100, 0, 0.07 }, { Shape::notch, 150, 0, 0.05 }, { Shape::notch, 200, 0, 0.04 }, { Shape::notch, 250, 0, 0.03 } } },
        { "Hum at 60 Hz", { { Shape::notch, 60, 0, 0.1 }, { Shape::notch, 120, 0, 0.07 }, { Shape::notch, 180, 0, 0.05 }, { Shape::notch, 240, 0, 0.04 }, { Shape::notch, 300, 0, 0.03 } } },
        { "Telephone", { { Shape::highPass, 400, 0, 1.9 }, { Shape::highPass, 400, 0, 1.9 }, { Shape::band, 1400, 5, 1.2 }, { Shape::lowPass, 3000, 0, 1.9 }, { Shape::lowPass, 3000, 0, 1.9 } } },
        { "Hollow", { { Shape::notch, 400, 0, 1 }, { Shape::notch, 1200, 0, 0.8 }, { Shape::notch, 3600, 0, 0.6 } } },
        { "Phase Only", { { Shape::allPass, 200, 0, 1.5 }, { Shape::allPass, 800, 0, 1.5 }, { Shape::allPass, 3200, 0, 1.5 } } } };
    return all;
}
} // namespace

std::vector<Module::FactoryPreset> ParametricEq::factoryPresets() const
{
    std::vector<FactoryPreset> v;
    for (const auto& e : readyEqs()) v.push_back ({ e.name, {} });
    return v;
}

void ParametricEq::applyPreset (const FactoryPreset& preset)
{
    for (const auto& e : readyEqs())
    {
        if (preset.name != e.name) continue;
        level->reset();
        for (auto& p : playing) p = nullptr;
        for (size_t i = 0; i < e.bands.size(); ++i) use ((int) i, e.bands[i].kind, e.bands[i].hz, e.bands[i].db, e.bands[i].octaves);
        touched();
        return;
    }
}

std::unique_ptr<Module> createParametricEq() { return std::make_unique<ParametricEq>(); }

} // namespace ek
