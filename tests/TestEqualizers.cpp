// The EQ with 31 sliders and the parametric one.

#include "Tests.h"
#include "core/SavedFormat.h"
#include "effects/Equalizers.h"
#include "ui/EffectViews.h"
#include "ui/ModulePanel.h"

using tools::Shape;

/** What goes through an effect, the same on both sides, in blocks of a size that isn't a power of two either. */
static std::vector<float> through (Module& m, const std::vector<float>& x, int block = 100, const std::function<void (int)>& perBlock = {})
{
    std::vector<float> y;
    juce::AudioBuffer<float> b (2, block);
    juce::MidiBuffer none;
    for (size_t i = 0; i + (size_t) block <= x.size(); i += (size_t) block)
    {
        if (perBlock) perBlock ((int) (i / (size_t) block));
        for (int ch = 0; ch < 2; ++ch) b.copyFrom (ch, 0, x.data() + i, block);
        m.process (b, none);
        y.insert (y.end(), b.getReadPointer (0), b.getReadPointer (0) + block);
    }
    return y;
}

/** What it does to one frequency, in dB, from how it answers a click. */
static double measured (const std::vector<float>& ring, double hz, double sr)
{
    std::complex<double> sum;
    for (size_t i = 0; i < ring.size(); ++i) sum += (double) ring[i] * std::polar (1.0, -juce::MathConstants<double>::twoPi * hz * (double) i / sr);
    return 20.0 * std::log10 (1.0e-9 + std::abs (sum));
}
static std::vector<float> click (double sr, double seconds = 2.0) { std::vector<float> x ((size_t) (sr * seconds)); x[0] = 1.0f; return x; }
static std::vector<float> noiseOf (size_t n, float level = 0.2f) { juce::Random r (3); std::vector<float> x (n); for (auto& v : x) v = level * (2.0f * r.nextFloat() - 1.0f); return x; }
static std::vector<float> toneOf (double hz, size_t n, float level = 0.5f) { std::vector<float> x (n); for (size_t i = 0; i < n; ++i) x[i] = level * (float) std::sin (juce::MathConstants<double>::twoPi * hz * (double) i / 48000.0); return x; }
/** The sharpest corner in it: a click is one, however soft the sound around it. */
static float corner (const std::vector<float>& x, size_t from = 2)
{
    float most = 0;
    for (auto i = juce::jmax<size_t> (2, from); i < x.size(); ++i) most = juce::jmax (most, std::abs (x[i] - 2.0f * x[i - 1] + x[i - 2]));
    return most;
}

EK_TEST ("the EQ with 31 sliders")
{
    const auto eq = createSliderEq();
    std::vector<Param*> bands;
    for (int i = 0; i < thirds::count; ++i) bands.push_back (&eq->param (thirds::idOf (i)));
    check (bands.size() == 31 && thirds::labelOf (0) == "20" && thirds::labelOf (18) == "1.25k" && thirds::labelOf (30) == "20k" && thirds::labelOf (29) == "16k", "a third of an octave apart, from 20 Hz to 20 kHz");
    check (eq->factoryPresets().size() >= 6, "has ready-made presets");

    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        const auto at = " at " + juce::String (sr);
        const auto set = [&] (const std::function<float (int)>& db) { eq->apply ({}); for (int i = 0; i < 31; ++i) bands[(size_t) i]->set (Module::positionOf (*bands[(size_t) i], db (i))); eq->prepare (sr, 100); };
        set ([] (int) { return 0.0f; });
        const auto noise = noiseOf (48000);
        check (through (*eq, noise) == std::vector<float> (noise.begin(), noise.begin() + 48000), "flat, nothing is touched, to the last bit" + at);

        set ([] (int) { return 6.0f; });
        auto ring = through (*eq, click (sr));
        auto worst = 0.0;
        for (double f = 20.0; f < 20000.0; f *= 1.03) worst = juce::jmax (worst, std::abs (measured (ring, f, sr) - 6.0));
        check (worst < 0.6, "all up by 6 dB is 6 dB everywhere, not more: off by " + juce::String (worst, 2) + at);

        set ([] (int i) { return i == 17 ? 12.0f : 0.0f; });
        ring = through (*eq, click (sr));
        check (std::abs (measured (ring, 1000, sr) - 12.0) < 0.1 && std::abs (measured (ring, 1250, sr)) < 0.2 && std::abs (measured (ring, 800, sr)) < 0.2 && std::abs (measured (ring, 100, sr)) < 0.1, "one alone leaves its neighbours where they are" + at);

        juce::Random r (5);
        std::array<float, 31> wild;
        for (auto& v : wild) v = 24.0f * r.nextFloat() - 12.0f;
        set ([&] (int i) { return wild[(size_t) i]; });
        ring = through (*eq, click (sr, 4.0));
        worst = 0.0;
        for (int i = 0; i < 31; ++i) worst = juce::jmax (worst, std::abs (measured (ring, thirds::places[i], sr) - (double) wild[(size_t) i]));
        check (worst < 0.5, "wild settings come out as they are shown: off by " + juce::String (worst, 2) + at);
        set ([] (int i) { return i % 2 == 0 ? 12.0f : -12.0f; }); // the hardest there is
        ring = through (*eq, click (sr, 4.0));
        worst = 0.0;
        for (int i = 0; i < 31; ++i) worst = juce::jmax (worst, std::abs (measured (ring, thirds::places[i], sr) - (i % 2 == 0 ? 12.0 : -12.0)));
        check (worst < 1.5, "even up and down in turn: off by " + juce::String (worst, 2) + at);
    }

    eq->apply ({});
    bands[17]->set (1.0f);
    check (bands[17]->text() == "+12.0 dB" && bands[17]->natural() == 12.0f, bands[17]->text());
    eq->param ("range").set (0.0f);
    check (bands[17]->text() == "+6.0 dB" && bands[17]->natural() == 6.0f, "the range goes for all of them: " + bands[17]->text());

    // A rate that has no room for the highest
    eq->prepare (22050, 100);
    for (auto* b : bands) b->set (1.0f);
    const auto y = through (*eq, noiseOf (22050));
    check (std::all_of (y.begin(), y.end(), [] (float v) { return std::isfinite (v) && std::abs (v) < 4.0f; }), "a low sample rate is fine");

    // Moving them doesn't click: no sharper than the tone that is turned up
    eq->apply ({});
    eq->prepare (48000, 100);
    juce::Random r (7);
    const auto moved = through (*eq, toneOf (200, 96000, 0.2f), 100, [&] (int b) { if (b % 20 == 7) for (auto* p : bands) p->set (r.nextFloat()); });
    std::cout << "sharpest corner " << corner (toneOf (200, 96000, 0.2f)) << ", and with sliders thrown about " << corner (moved) << std::endl;
    check (corner (moved) < 0.01f, "sliders don't click: " + juce::String (corner (moved), 4));
}

EK_TEST ("the parametric EQ")
{
    ParametricEq eq;
    check (eq.bands().size() == 4 && eq.extraParams().size() == 20 && eq.params().size() == 2, "it starts with four bands, and only those are there");
    check (ParametricEq::noteAt (440) == "A4" && ParametricEq::noteAt (261.6) == "C4" && ParametricEq::noteAt (27.5) == "A0" && ParametricEq::noteAt (20000) == "D#10", "notes: " + ParametricEq::noteAt (20000));
    eq.band (0)->hz->set (Module::positionOf (*eq.band (0)->hz, 440));
    check (eq.band (0)->hz->text() == "440 Hz (A4)", eq.band (0)->hz->text());

    const auto only = [&] (Shape::Kind k, double hz, double db, double octaves)
    {
        for (auto* b : eq.bands()) eq.removeBand (b->number);
        return eq.addBand (k, hz, db, octaves);
    };
    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        const auto at = " at " + juce::String (sr);
        eq.apply ({});
        eq.prepare (sr, 100);
        const auto noise = noiseOf (48000);
        check (through (eq, noise) == std::vector<float> (noise.begin(), noise.begin() + 48000), "flat, nothing is touched, to the last bit" + at);
        for (int k = 0; k < Shape::numKinds; ++k)
            for (double hz : { 20.0, 300.0, 5000.0, 20000.0 })
                for (double width : { 0.1, 1.0, 4.0 })
                {
                    only ((Shape::Kind) k, hz, -9.0, width);
                    eq.prepare (sr, 100);
                    const auto ring = through (eq, click (sr, hz < 100.0 ? 8.0 : 1.0));
                    auto worst = 0.0;
                    for (double f = 21.0; f < 20000.0; f *= 1.4)
                    {
                        const auto drawn = 20.0 * std::log10 (std::abs (eq.response (f)) + 1.0e-9), is = measured (ring, f, sr);
                        if (drawn > -50.0) worst = juce::jmax (worst, std::abs (drawn - is));
                    }
                    check (worst < 0.15, juce::String (Shape::names[k]) + " at " + juce::String (hz) + " Hz, " + juce::String (width) + " octaves wide, sounds as it is drawn: off by " + juce::String (worst, 3) + at);
                }
        // What each kind is
        const auto db = [&] (double f) { return 20.0 * std::log10 (std::abs (eq.response (f)) + 1.0e-9); };
        only (Shape::band, 1000, 12, 1);
        check (std::abs (db (1000) - 12) < 0.01 && std::abs (db (1000 / std::sqrt (2.0)) - 6) < 0.3 && std::abs (db (1000 * std::sqrt (2.0)) - 6) < 0.3, "a band is as wide as it says, where half of its gain is left" + at);
        only (Shape::lowShelf, 1000, 12, 2);  check (std::abs (db (25) - 12) < 0.1 && std::abs (db (1000) - 6) < 0.1 && std::abs (db (18000)) < 0.1, "low shelf" + at);
        only (Shape::highShelf, 1000, 12, 2); check (std::abs (db (18000) - 12) < 0.1 && std::abs (db (1000) - 6) < 0.1 && std::abs (db (25)) < 0.1, "high shelf" + at);
        only (Shape::lowPass, 1000, 0, 1.9);  check (std::abs (db (30)) < 0.1 && std::abs (db (1000) + 3) < 0.1 && db (8000) < -35, "low pass" + at);
        only (Shape::highPass, 1000, 0, 1.9); check (std::abs (db (15000)) < 0.1 && std::abs (db (1000) + 3) < 0.1 && db (125) < -35, "high pass" + at);
        only (Shape::bandPass, 1000, 0, 1);   check (std::abs (db (1000)) < 0.01 && db (100) < -15 && db (10000) < -15, "band pass" + at);
        only (Shape::notch, 1000, 0, 1);      check (db (1000) < -100 && std::abs (db (100)) < 0.3, "notch" + at);
        only (Shape::allPass, 1000, 0, 1);    check (std::abs (db (100)) < 0.001 && std::abs (db (1000)) < 0.001 && std::abs (std::abs (std::arg (eq.response (1000))) - juce::MathConstants<double>::pi) < 0.01, "all-pass turns the phase and nothing else" + at);
    }

    // Each has its own switch, and one that is off is as if it weren't there
    eq.prepare (48000, 100);
    auto* one = only (Shape::band, 1000, 12, 1);
    eq.addBand (Shape::band, 4000, -12, 1);
    one->on->set (0.0f);
    eq.prepare (48000, 100);
    auto ring = through (eq, click (48000));
    check (std::abs (measured (ring, 1000, 48000)) < 1.0 && std::abs (measured (ring, 4000, 48000) + 12) < 0.1, "a band can be switched off by itself");

    // As many as there can be, and what follows a controller stays with its band
    for (auto* b : eq.bands()) eq.removeBand (b->number);
    for (int i = 0; i < ParametricEq::most; ++i) eq.addBand (Shape::band, 30.0 * std::pow (1.1, i), i % 2 == 0 ? 10 : -10, 0.5);
    check (eq.bands().size() == 64 && eq.addBand (Shape::band, 1000) == nullptr && eq.extraParams().size() == 320, "64 bands, and no more");
    eq.band (40)->gain->learn (Param::codeOf (1, 21));
    eq.removeBand (10);
    check (eq.band (10) == nullptr && eq.band (40)->gain->learned.code == Param::codeOf (1, 21), "one goes, and the others stay as they were");
    auto* again = eq.addBand (Shape::notch, 500);
    check (again != nullptr && again->number == 10 && again->hz->learned.code < 0, "another takes its place, as new");
    {
        const auto state = eq.saveState();
        check (state->toString().length() < 30000, "a full one is saved in " + juce::String (state->toString().length()) + " letters");
        ParametricEq other;
        other.loadState (*state);
        check (other.saveState()->toString() == state->toString() && other.band (40)->gain->learned.code == Param::codeOf (1, 21), "and comes back the same");
        other.apply ({});
        check (other.bands().size() == 4, "a fresh start has four");
        for (auto* b : other.bands()) other.removeBand (b->number);
        ParametricEq third;
        third.loadState (*other.saveState());
        check (third.bands().empty(), "none at all comes back as none");
        ParametricEq fresh;
        check (fresh.saveState()->toString().length() < 1500, "a new one takes little room: " + juce::String (fresh.saveState()->toString().length()));
    }
    eq.prepare (48000, 100);
    const auto y = through (eq, noiseOf (480000, 0.05f));
    check (std::all_of (y.begin(), y.end(), [] (float v) { return std::isfinite (v) && std::abs (v) < 8.0f; }), "64 bands stay steady");
   #if ! defined (EASYKEYS_SLOWED)
    const auto clock = std::clock();
    through (eq, noiseOf (480000, 0.05f), 128);
    const auto cost = (double) (std::clock() - clock) / CLOCKS_PER_SEC / 10.0;
    std::cout << "64 bands take " << juce::String (cost * 100.0, 2) << "% of a processor" << std::endl;
    check (cost < 0.15, "and don't cost too much: " + juce::String (cost * 100.0, 2) + "%");
   #endif

    // Adding, taking out, switching, sweeping and changing kinds while it plays
    eq.apply ({});
    eq.prepare (48000, 100);
    juce::Random r (11);
    const auto tone = toneOf (150, 240000, 0.2f);
    const auto busy = through (eq, tone, 100, [&] (int b)
    {
        if (b % 13 != 5) return;
        const auto all = eq.bands();
        auto* some = all.empty() ? nullptr : all[(size_t) r.nextInt ((int) all.size())];
        switch (r.nextInt (5))
        {
            case 0: if (all.size() < 6) eq.addBand ((Shape::Kind) r.nextInt (Shape::numKinds), 30.0 * std::pow (400.0, r.nextDouble()), 24 * r.nextDouble() - 12, 0.3 + 2 * r.nextDouble()); break;
            case 1: if (some != nullptr) eq.removeBand (some->number); break;
            case 2: if (some != nullptr) some->on->set (some->on->isOn() ? 0.0f : 1.0f); break;
            case 3: if (some != nullptr) some->hz->set (r.nextFloat()); break;
            default: if (some != nullptr) some->kind->set (r.nextFloat()); break;
        }
    });
    std::cout << "sharpest corner " << corner (tone) << ", and with everything changing " << corner (busy) << std::endl;
    check (corner (busy) < 0.01f, "nothing of that clicks: " + juce::String (corner (busy), 4));

    for (const auto& p : eq.factoryPresets())
    {
        eq.applyPreset (p);
        check (! eq.bands().empty() && std::abs (eq.response (1000)) > 1.0e-6, p.name + " has bands");
    }
    Chain c;
    check (c.addEffect ("parameq", 0) != nullptr && c.addEffect ("eq31", 0) != nullptr, "both are among the effects");
    check (c.saveState()->getIntAttribute ("format") == 5, "a sound with one needs an EasyKeys that has it");
}

EK_TEST ("the EQs on screen")
{
    const auto mouse = [] (juce::Component& c, juce::Point<float> at, juce::Point<float> down, juce::ModifierKeys mods, int clicks = 1)
    {
        const auto now = juce::Time::getCurrentTime();
        return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at, mods, juce::MouseInputSource::defaultPressure, 0, 0, 0, 0, &c, &c, now, down, now, clicks, at != down);
    };
    const juce::ModifierKeys press (juce::ModifierKeys::leftButtonModifier);
    {
        const auto eq = createSliderEq();
        ModulePanel panel (*eq);
        panel.setSize (1000, 480);
        FadersView* view = nullptr;
        std::vector<juce::Component*> bars;
        std::function<void (juce::Component&)> look = [&] (juce::Component& c)
        {
            for (auto* child : c.getChildren())
            {
                if (auto* v = dynamic_cast<FadersView*> (child)) view = v;
                if (auto* p = dynamic_cast<ParamControl*> (child); p != nullptr && p->controlled().spec.id.startsWith ("hz")) bars.push_back (child);
                look (*child);
            }
        };
        look (panel);
        check (view != nullptr && bars.size() == 31, "a slider for each band, that can learn");
        if (bars.size() == 31)
        {
            check (bars[0]->getWidth() >= 24 && bars[0]->getHeight() > 200, "big enough to hold: " + bars[0]->getBounds().toString());
            // One stroke from the first to the last
            auto& first = *bars[0];
            const juce::Point<float> from ((float) first.getWidth() * 0.5f, 10.0f);
            const auto to = first.getLocalPoint (bars[30], juce::Point<float> (5.0f, (float) first.getHeight() - 28.0f));
            first.mouseDown (mouse (first, from, from, press));
            first.mouseDrag (mouse (first, to, from, press));
            first.mouseUp (mouse (first, to, from, press));
            const auto& p = eq->params();
            check (p[1]->get() > 0.97f && std::abs (p[16]->get() - 0.5f) < 0.06f && p[31]->get() < 0.03f, "a stroke across sets them all: " + p[1]->text() + ", " + p[16]->text() + ", " + p[31]->text());
            first.mouseDoubleClick (mouse (first, from, from, press, 2));
            check (p[1]->get() == 0.5f, "a double-click puts one back");
        }
    }
    ParametricEq eq;
    BandsView view (eq, juce::Colours::white);
    view.setSize (900, 420);
    const auto turn = [] { juce::MessageManager::getInstance()->runDispatchLoopUntil (120); };
    for (auto* b : eq.bands()) if (b->number > 0) eq.removeBand (b->number);
    auto* b = eq.band (0);
    b->kind->set (Module::positionOf (*b->kind, Shape::band));
    view.choose (0);
    const auto at = view.placeOf (*b);
    const auto hz = b->hz->natural();
    view.mouseDown (mouse (view, at, at, press));
    view.mouseDrag (mouse (view, at.translated (100, -50), at, press));
    view.mouseUp (mouse (view, at.translated (100, -50), at, press));
    check (b->hz->natural() > 1.5f * hz && b->gain->natural() > 3.0f && view.placeOf (*b).getDistanceFrom (at.translated (100, -50)) < 2.0f, "a point goes where it is dragged: " + b->hz->text() + ", " + b->gain->text());
    b->width->reset();
    const auto width = b->width->get(), gain = b->gain->get();
    const auto here = view.placeOf (*b);
    view.mouseDown (mouse (view, here, here, press));
    view.mouseDrag (mouse (view, here.translated (30, -40), here, press.withFlags (juce::ModifierKeys::altModifier)));
    view.mouseUp (mouse (view, here, here, press));
    check (b->width->get() > width + 0.05f && b->gain->get() == gain, "with a key held it is the bandwidth");
    juce::MouseWheelDetails wheel { 0.0f, 0.2f, false, false, false };
    const auto wider = b->width->get();
    view.mouseWheelMove (mouse (view, here, here, {}), wheel);
    check (b->width->get() > wider, "and so it is with the wheel");
    const juce::Point<float> empty (600, 60);
    view.mouseDoubleClick (mouse (view, empty, empty, press, 2));
    check (eq.bands().size() == 2 && view.chosen() == 1 && view.placeOf (*eq.band (1)).getDistanceFrom (empty) < 2.0f, "a double-click adds a band there");
    view.showFull (true);
    const auto large = view.placeOf (*eq.band (1)).y;
    view.showFull (false);
    check (large > view.placeOf (*eq.band (1)).y, "the full view has more room");
    eq.removeBand (1); turn();
    check (view.chosen() == 0, "one that is gone is no longer chosen");
    eq.removeBand (0); turn();
    check (view.chosen() == -1, "and none is fine");
    view.createComponentSnapshot (view.getLocalBounds());
}
