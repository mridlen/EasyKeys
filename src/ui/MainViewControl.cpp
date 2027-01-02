// What another program can do, through the control server (app/ControlServer). Each command does what the player
// would do with the same buttons, so the song shows that it has changed and is saved as usual. Layouts, parts and
// effects are numbered from 1, as on the screen.

#include "MainView.h"
#include "../effects/Arpeggiator.h"
#include "../effects/DelayAdvanced.h"
#include "../effects/Equalizers.h"
#include "../effects/Sequencer.h"

namespace ek
{

namespace
{
    using Obj = juce::DynamicObject::Ptr;
    Obj object() { return new juce::DynamicObject(); }
    juce::var done (Obj o = object()) { o->setProperty ("ok", true); return juce::var (o.get()); }
    juce::var failed (const juce::String& why)
    {
        auto o = object();
        o->setProperty ("ok", false);
        o->setProperty ("error", why);
        return juce::var (o.get());
    }
    bool has (const juce::var& r, const char* name) { return r.hasProperty (name) && ! r[name].isVoid(); }
    juce::String text (const juce::var& r, const char* name) { return has (r, name) ? r[name].toString().trim() : juce::String(); }
    bool flag (const juce::var& r, const char* name) { return has (r, name) && (bool) r[name]; }

    juce::var describe (const Param& p)
    {
        auto o = object();
        o->setProperty ("id", p.spec.id);
        o->setProperty ("name", p.spec.name);
        o->setProperty ("text", p.text());
        o->setProperty ("normalised", p.get());
        if (p.spec.kind == Param::Kind::continuous)
        {
            o->setProperty ("kind", "number");
            o->setProperty ("value", p.natural());
            o->setProperty ("min", p.spec.toNatural (0.0f));
            o->setProperty ("max", p.spec.toNatural (1.0f));
        }
        else if (p.spec.kind == Param::Kind::toggle && p.spec.steps == 2)
        {
            o->setProperty ("kind", "switch");
            o->setProperty ("value", p.isOn());
        }
        else
        {
            o->setProperty ("kind", "choice");
            o->setProperty ("value", p.choiceIndex());
            juce::Array<juce::var> choices;
            for (int i = 0; i < p.spec.steps; ++i) choices.add (p.spec.toText ((float) i / (float) juce::jmax (1, p.spec.steps - 1)));
            o->setProperty ("choices", choices);
        }
        return juce::var (o.get());
    }

    /** Sets it from what was asked: a number in the units on the panel (a choice counts from 0), a choice's
        name, true or false for a switch, or "normalised" from 0 to 1. */
    juce::String setParam (Param& p, const juce::var& r)
    {
        const auto steps = juce::jmax (1, p.spec.steps - 1);
        float to = 0.0f;
        if (has (r, "normalised")) to = (float) (double) r["normalised"];
        else if (! has (r, "value")) return "Say what to set it to, with \"value\"";
        else if (const auto& v = r["value"]; p.spec.kind != Param::Kind::continuous)
        {
            if (v.isBool()) to = (bool) v ? 1.0f : 0.0f;
            else if (v.isString() && ! v.toString().containsOnly ("-0123456789."))
            {
                const auto wanted = v.toString().trim();
                int found = -1;
                for (int i = 0; i <= steps && found < 0; ++i)
                    if (p.spec.toText ((float) i / (float) steps).equalsIgnoreCase (wanted)) found = i;
                if (found < 0 && p.spec.steps == 2 && (wanted.equalsIgnoreCase ("on") || wanted.equalsIgnoreCase ("off"))) found = wanted.equalsIgnoreCase ("on") ? 1 : 0;
                if (found < 0) return "\"" + wanted + "\" is not one of the choices of " + p.spec.name;
                to = (float) found / (float) steps;
            }
            else to = (float) juce::jlimit (0, steps, (int) std::round ((double) v)) / (float) steps;
        }
        else
        {
            if (! (v.isDouble() || v.isInt() || v.isInt64() || (v.isString() && v.toString().containsOnly ("-0123456789. "))))
                return "\"value\" must be a number for " + p.spec.name;
            const auto value = (float) (double) v;
            float lo = 0.0f, hi = 1.0f; // as Module::apply does: the panel's units back to where they are
            for (int i = 0; i < 24; ++i) { const auto mid = 0.5f * (lo + hi); (p.spec.toNatural (mid) < value ? lo : hi) = mid; }
            to = value <= p.spec.toNatural (0.0f) ? 0.0f : hi;
        }
        p.beginChangeGesture();
        p.set (to);
        p.endChangeGesture();
        return {};
    }

    const char* const help[] {
        "status: the song, its layouts and the parts of the one playing",
        "instruments: what can be played",
        "sounds {instrument?, search?, limit?}: the list of sounds",
        "play-sound {name, category?, part?}: as clicking it in the list",
        "play-instrument {name, part?}: with the sound it last had",
        "modules {part?}: the part's instrument, arpeggiator, sequencer and effects",
        "params {part?, module?}: settings of a module: \"instrument\" (the default), \"arpeggiator\", \"sequencer\", an effect's position or id, "
            "\"part\" (its keys, level, pan...), \"song\" (tempo, click, volume) or \"layout\" (its level)",
        "set {part?, module?, param, value | normalised}: value in the units shown; a choice by name or number from 0; true/false for a switch",
        "switch {part?, module, on}: switches an effect, the arpeggiator or the sequencer on or off",
        "play {on?}: starts or stops the sequencers of every sound",
        "patterns, load-pattern {part?, name}: ready-made beats and lines for the sequencer",
        "effect-types: the effects there are. With \"part\": \"mix\", the commands about effects, their settings, presets and pedals are for those on the whole song",
        "add-effect {part?, type, position?}, remove-effect {part?, position}, move-effect {part?, from, to}",
        "pedal-types: the pedals there are; pedals {part?, board?}: those on a board, and its scenes. \"board\" is the effect's position, needed only if there are several. "
            "A pedal is a module too, as \"2.3\" or \"pedalboard.3\": the third on the board that is the second effect",
        "add-pedal {part?, board?, type, position?}, remove-pedal {part?, board?, position}, move-pedal {part?, board?, from, to}, scene {part?, board?, scene, name?}",
        "bands {part?, effect?}: those of a parametric EQ, whose settings are b1hz, b1gain, b1width, b1kind and b1on for the first, and so on. \"effect\" is its position, needed only if there are several",
        "add-band {part?, effect?, hz, gain?, width?, kind?}, remove-band {part?, effect?, band}",
        "put-inside {part?, effect?, place, type}: an effect in the repeats of an advanced delay, from 1 to 3; without a type it is taken out. It is a module too, as \"2.3\" or \"delayadv.3\"",
        "presets {part?, module?}, load-preset {part?, module?, name}, save-preset {part?, module?, name, replace?}",
        "save-sound {part?, name, replace?}, save-keysplit {name, replace?}",
        "select-part {part}, add-part {where: layer | left | right | linked}, remove-part {part}, unlink-part {part}, move-part {part?, to}",
        "select-layout {layout}, add-layout {copy?}, rename-layout {layout?, name}, move-layout {layout?, to}, remove-layout {layout?}",
        "songs, open-song {name, discard?}, new-song {discard?}, save-song {name?, replace?}",
    };
}

juce::var MainView::control (const juce::var& r)
{
    const auto what = text (r, "do");
    const auto layoutAt = [&] (Layout*& l) -> juce::String
    {
        l = &song.current();
        if (! has (r, "layout")) return {};
        const auto i = (int) r["layout"] - 1;
        if (! juce::isPositiveAndBelow (i, (int) song.layouts().size())) return "There is no layout " + r["layout"].toString();
        l = song.layouts()[(size_t) i];
        return {};
    };
    // The part asked for becomes the one being worked on, as clicking its tab would
    // "mix" is the whole song, for the commands about effects
    const auto isMix = text (r, "part").trim().equalsIgnoreCase ("mix");
    const auto choosePart = [&] (bool effectsWillDo = false) -> juce::String
    {
        if (isMix && ! effectsWillDo) return "The whole song has only effects: say which part";
        if (isMix) { if (! showsMix()) editMix(); return {}; }
        if (! has (r, "part")) { if (! showsPart()) select (*part); return {}; }
        const auto& parts = keysplit().parts();
        const auto i = (int) r["part"] - 1;
        if (! juce::isPositiveAndBelow (i, (int) parts.size())) return "There is no part " + r["part"].toString() + " in this layout";
        if (part != parts[(size_t) i] || ! showsPart()) select (*parts[(size_t) i]);
        return {};
    };
    const auto chosenChain = [&]() -> Chain& { return isMix ? song.mix : part->sound(); };
    struct Target { Module* module = nullptr; std::vector<Param*> params; juce::String name, error; };
    const auto target = [&]() -> Target
    {
        Target t;
        if (t.error = choosePart (true); t.error.isNotEmpty()) return t;
        auto& chain = chosenChain();
        const auto which = r["module"];
        const auto name = which.toString().trim();
        if (isMix && (which.isVoid() || name.equalsIgnoreCase ("instrument") || name.equalsIgnoreCase ("part"))) { t.error = "The whole song has only effects: say which, by its position or its id"; return t; }
        if (which.isVoid() || name.equalsIgnoreCase ("instrument")) t.module = &chain.instrument();
        else if (name.equalsIgnoreCase ("arpeggiator")) t.module = chain.arpeggiator();
        else if (name.equalsIgnoreCase ("sequencer")) t.module = chain.sequencer();
        else if (name.equalsIgnoreCase ("part")) t.module = part;
        else if (name.equalsIgnoreCase ("song"))
        {
            t.params = { &song.tempo, &song.decimalTempo, &song.beatsInBar, &song.click, &song.clickLevel, &song.level, &song.keysLevel };
            t.name = "Song";
            return t;
        }
        else if (name.equalsIgnoreCase ("layout"))
        {
            t.params = { &song.current().level };
            t.name = song.current().name;
            return t;
        }
        else if (name.containsChar ('.')) // a pedal: 2.3 is the third on the board that is the second effect
        {
            const auto board = name.upToFirstOccurrenceOf (".", false, false);
            const auto i = board.getIntValue() - 1, k = name.fromFirstOccurrenceOf (".", false, false).getIntValue() - 1;
            // Or an effect inside an advanced delay's repeats, by its place
            auto* d = juce::isPositiveAndBelow (i, chain.numEffects()) ? dynamic_cast<DelayAdvanced*> (&chain.effectAt (i)) : nullptr;
            for (int e = 0; e < chain.numEffects() && d == nullptr && board == "delayadv"; ++e) d = dynamic_cast<DelayAdvanced*> (&chain.effectAt (e));
            if (d != nullptr)
            {
                t.module = juce::isPositiveAndBelow (k, DelayAdvanced::numInside) ? d->inside (k).get() : nullptr;
                if (t.module == nullptr) { t.error = "There is no effect " + name; return t; }
                t.params = t.module->params();
                t.name = t.module->info.name;
                return t;
            }
            auto* b = juce::isPositiveAndBelow (i, chain.numEffects()) ? dynamic_cast<Pedalboard*> (&chain.effectAt (i)) : nullptr;
            for (int e = 0; e < chain.numEffects() && b == nullptr && board == "pedalboard"; ++e) b = dynamic_cast<Pedalboard*> (&chain.effectAt (e));
            if (b == nullptr || ! juce::isPositiveAndBelow (k, (int) b->pedals().size())) { t.error = "There is no pedal " + name; return t; }
            const auto& p = *b->pedals()[(size_t) k];
            t.module = p.module.get();
            t.params = t.module->params();
            t.name = p.type.name;
            return t;
        }
        else if (which.isInt() || which.isDouble() || name.containsOnly ("0123456789"))
        {
            const auto i = (int) which - 1;
            if (! juce::isPositiveAndBelow (i, chain.numEffects())) { t.error = "There is no effect " + name; return t; }
            t.module = &chain.effectAt (i);
        }
        else
            for (int i = 0; i < chain.numEffects() && t.module == nullptr; ++i)
                if (chain.effectAt (i).info.id.equalsIgnoreCase (name)) t.module = &chain.effectAt (i);
        if (t.module == nullptr) { t.error = "There is no \"" + name + (isMix ? "\" on the whole song" : "\" in this part"); return t; }
        t.params = t.module->params();
        for (auto* p : t.module->extraParams()) t.params.push_back (p);
        t.name = t.module == part ? juce::String ("Part") : t.module->displayName();
        return t;
    };
    const auto changed = [this] (bool rebuild = false)
    {
        if (rebuild && showsMix()) editMix();
        else if (rebuild && input == nullptr) { strip = nullptr; select (*part); }
        refreshNames();
        layouts.update();
        layouts.setEdited (isEdited());
    };
    const auto mayReplace = [&] (bool exists) -> juce::String
    {
        return exists && ! flag (r, "replace") ? "There is one of that name already: send \"replace\": true to save over it" : juce::String();
    };
    const auto mayLeave = [&]() -> juce::String
    {
        return isEdited() && ! flag (r, "discard") ? "This song has changes that are not saved: save-song first, or send \"discard\": true" : juce::String();
    };

    if (what.isEmpty() || what == "help")
    {
        juce::Array<juce::var> lines;
        for (auto* h : help) lines.add (h);
        auto o = object();
        o->setProperty ("commands", lines);
        return done (o);
    }

    if (what == "status")
    {
        auto o = object();
        o->setProperty ("song", song.name);
        o->setProperty ("edited", isEdited());
        o->setProperty ("tempo", song.tempo.natural());
        juce::Array<juce::var> layoutList, partList;
        for (int i = 0; i < (int) song.layouts().size(); ++i)
        {
            auto l = object();
            l->setProperty ("layout", i + 1);
            l->setProperty ("name", song.layouts()[(size_t) i]->name);
            l->setProperty ("playing", song.layouts()[(size_t) i] == &song.current());
            layoutList.add (juce::var (l.get()));
        }
        const auto& parts = keysplit().parts();
        for (int i = 0; i < (int) parts.size(); ++i)
        {
            auto* p = parts[(size_t) i];
            auto o2 = object();
            o2->setProperty ("part", i + 1);
            o2->setProperty ("sound", p->soundName);
            o2->setProperty ("category", p->soundCategory);
            o2->setProperty ("instrument", p->sound().instrument().displayName());
            o2->setProperty ("lowKey", p->lowKey());
            o2->setProperty ("highKey", p->highKey());
            o2->setProperty ("keyboard", p->keyboard());
            o2->setProperty ("channel", p->channel());
            o2->setProperty ("noKeyboard", p->isDeaf());
            o2->setProperty ("edited", p->isEdited());
            juce::Array<juce::var> links;
            for (auto* q : keysplit().linkedTo (*p)) links.add ((int) (std::find (parts.begin(), parts.end(), q) - parts.begin()) + 1);
            o2->setProperty ("linkedTo", links);
            o2->setProperty ("selected", p == part);
            partList.add (juce::var (o2.get()));
        }
        o->setProperty ("layouts", layoutList);
        o->setProperty ("keysplit", keysplit().name);
        o->setProperty ("parts", partList);
        return done (o);
    }

    if (what == "instruments")
    {
        juce::Array<juce::var> list;
        for (const auto& name : library.instruments())
        {
            auto o = object();
            o->setProperty ("name", name);
            o->setProperty ("group", library.groupOf (name));
            list.add (juce::var (o.get()));
        }
        auto o = object();
        o->setProperty ("instruments", list);
        return done (o);
    }

    if (what == "sounds")
    {
        const auto instrument = text (r, "instrument");
        const auto words = juce::StringArray::fromTokens (text (r, "search"), true);
        const auto limit = has (r, "limit") ? juce::jmax (1, (int) r["limit"]) : 500;
        juce::Array<juce::var> list;
        int found = 0;
        for (const auto& e : library.entries())
        {
            if (instrument.isNotEmpty() && ! e.instrument.equalsIgnoreCase (instrument)) continue;
            const auto all = e.name + " " + e.category;
            if (! std::all_of (words.begin(), words.end(), [&] (const juce::String& w) { return all.containsIgnoreCase (w); })) continue;
            if (++found > limit) continue;
            auto o = object();
            o->setProperty ("name", e.name);
            o->setProperty ("category", e.category);
            o->setProperty ("instrument", e.isKeysplit ? juce::String ("keysplit") : e.instrument);
            list.add (juce::var (o.get()));
        }
        auto o = object();
        o->setProperty ("sounds", list);
        o->setProperty ("found", found);
        return done (o);
    }

    if (what == "play-sound")
    {
        if (const auto e = choosePart(); e.isNotEmpty()) return failed (e);
        const auto name = text (r, "name"), category = text (r, "category");
        auto i = category.isNotEmpty() ? library.indexOf (name, category) : -1;
        for (int k = 0; i < 0 && k < (int) library.entries().size(); ++k)
            if (library.entries()[(size_t) k].name.equalsIgnoreCase (name)
                && (category.isEmpty() || library.entries()[(size_t) k].category.equalsIgnoreCase (category))) i = k;
        if (i < 0) return failed ("There is no sound \"" + name + "\"" + (category.isEmpty() ? juce::String() : " in \"" + category + "\""));
        loadSound (i);
        changed();
        auto o = object();
        o->setProperty ("sound", part->soundName);
        o->setProperty ("category", part->soundCategory);
        return done (o);
    }

    if (what == "play-instrument")
    {
        if (const auto e = choosePart(); e.isNotEmpty()) return failed (e);
        const auto name = text (r, "name");
        const auto i = library.instruments().indexOf (name, true);
        if (i < 0) return failed ("There is no instrument \"" + name + "\": see instruments");
        playInstrument (library.instruments()[i]);
        changed();
        auto o = object();
        o->setProperty ("sound", part->soundName);
        return done (o);
    }

    if (what == "modules")
    {
        if (const auto e = choosePart (true); e.isNotEmpty()) return failed (e);
        auto& chain = chosenChain();
        const auto entry = [] (const Module& m, const juce::String& as)
        {
            auto o = object();
            o->setProperty ("module", as);
            o->setProperty ("id", m.info.id);
            o->setProperty ("name", m.displayName());
            o->setProperty ("on", m.enabled.load());
            return juce::var (o.get());
        };
        juce::Array<juce::var> list;
        if (! isMix) list.add (entry (chain.instrument(), "instrument"));
        if (auto* arp = chain.arpeggiator()) list.add (entry (*arp, "arpeggiator"));
        if (auto* seq = chain.sequencer()) list.add (entry (*seq, "sequencer"));
        for (int i = 0; i < chain.numEffects(); ++i) list.add (entry (chain.effectAt (i), juce::String (i + 1)));
        auto o = object();
        o->setProperty ("modules", list);
        return done (o);
    }

    if (what == "params" || what == "set")
    {
        const auto t = target();
        if (t.error.isNotEmpty()) return failed (t.error);
        if (what == "params")
        {
            juce::Array<juce::var> list;
            for (auto* p : t.params) list.add (describe (*p));
            auto o = object();
            o->setProperty ("module", t.name);
            o->setProperty ("params", list);
            return done (o);
        }
        const auto id = text (r, "param");
        const auto p = std::find_if (t.params.begin(), t.params.end(), [&] (Param* q) { return q->spec.id == id; });
        if (p == t.params.end()) return failed (t.name + " has no setting \"" + id + "\": see params");
        if (const auto e = setParam (**p, r); e.isNotEmpty()) return failed (e);
        if (t.module == part) splitView.update (part);
        changed();
        auto o = object();
        o->setProperty ("param", describe (**p));
        return done (o);
    }

    if (what == "switch")
    {
        const auto t = target();
        if (t.error.isNotEmpty()) return failed (t.error);
        if (t.module == nullptr || t.module == part || t.module == &part->sound().instrument()) return failed ("Only an effect, the arpeggiator or the sequencer switches on and off");
        t.module->enabled = flag (r, "on");
        changed (true);
        return done();
    }

    if (what == "play")
    {
        setPlaying (! has (r, "on") || flag (r, "on"));
        return done();
    }

    if (what == "patterns")
    {
        juce::Array<juce::var> list;
        for (const auto& p : Sequencer::readyMade()) list.add (juce::String (p.name));
        auto o = object();
        o->setProperty ("patterns", list);
        return done (o);
    }

    if (what == "load-pattern")
    {
        if (const auto e = choosePart(); e.isNotEmpty()) return failed (e);
        const auto name = text (r, "name");
        for (const auto& p : Sequencer::readyMade())
            if (name.equalsIgnoreCase (p.name))
            {
                auto& s = *part->sound().sequencer();
                s.useAll (p);
                s.enabled = true;
                changed (true);
                return done();
            }
        return failed ("There is no pattern \"" + name + "\": see patterns");
    }

    if (what == "effect-types")
    {
        juce::Array<juce::var> list;
        for (const auto& info : Chain::effectTypes())
        {
            auto o = object();
            o->setProperty ("type", info.id);
            o->setProperty ("name", info.name);
            list.add (juce::var (o.get()));
        }
        auto o = object();
        o->setProperty ("effects", list);
        return done (o);
    }

    if (what == "pedal-types")
    {
        juce::Array<juce::var> list;
        for (const auto& t : pedalTypes())
        {
            auto o = object();
            o->setProperty ("type", t.id);
            o->setProperty ("name", t.name);
            o->setProperty ("group", t.group);
            o->setProperty ("what", t.blurb);
            o->setProperty ("inTheStyleOf", t.like);
            list.add (juce::var (o.get()));
        }
        auto o = object();
        o->setProperty ("pedals", list);
        return done (o);
    }

    if (what == "pedals" || what == "add-pedal" || what == "remove-pedal" || what == "move-pedal" || what == "scene")
    {
        if (const auto e = choosePart (true); e.isNotEmpty()) return failed (e);
        auto& chain = chosenChain();
        Pedalboard* board = nullptr;
        for (int i = 0; i < chain.numEffects() && board == nullptr; ++i)
            if (! has (r, "board") || (int) r["board"] - 1 == i) board = dynamic_cast<Pedalboard*> (&chain.effectAt (i));
        if (board == nullptr) return failed (has (r, "board") ? "That effect isn't a pedalboard" : "There is no pedalboard in this part: add-effect with the type pedalboard");
        const auto n = (int) board->pedals().size();
        if (what == "add-pedal")
        {
            if (pedalType (text (r, "type")) == nullptr) return failed ("There is no pedal \"" + text (r, "type") + "\": see pedal-types");
            if (board->addPedal (text (r, "type"), has (r, "position") ? juce::jlimit (0, n, (int) r["position"] - 1) : n) == nullptr) return failed ("There is no room for another pedal");
        }
        if (what == "remove-pedal")
        {
            const auto at = (int) r["position"] - 1;
            if (! juce::isPositiveAndBelow (at, n)) return failed ("There is no pedal " + r["position"].toString());
            board->removePedal (at);
        }
        if (what == "move-pedal")
        {
            const auto from = (int) r["from"] - 1, to = (int) r["to"] - 1;
            if (! juce::isPositiveAndBelow (from, n) || ! juce::isPositiveAndBelow (to, n)) return failed ("Give \"from\" and \"to\", from 1 to " + juce::String (n));
            board->movePedal (from, to);
        }
        if (what == "scene")
        {
            const auto i = (int) r["scene"] - 1;
            if (! juce::isPositiveAndBelow (i, Pedalboard::numScenes)) return failed ("\"scene\" is from 1 to " + juce::String (Pedalboard::numScenes));
            board->chooseScene (i);
            if (has (r, "name")) board->nameScene (i, text (r, "name"));
        }
        if (what != "pedals") changed();
        juce::Array<juce::var> list, scenes;
        for (const auto& p : board->pedals())
        {
            auto o = object();
            o->setProperty ("type", p->type.id);
            o->setProperty ("name", p->type.name);
            o->setProperty ("on", p->module->enabled.load());
            list.add (juce::var (o.get()));
        }
        for (int i = 0; i < Pedalboard::numScenes; ++i) if (board->isSceneUsed (i)) { auto o = object(); o->setProperty ("scene", i + 1); o->setProperty ("name", board->sceneName (i)); scenes.add (juce::var (o.get())); }
        auto o = object();
        o->setProperty ("pedals", list);
        o->setProperty ("scenes", scenes);
        o->setProperty ("scene", board->scene() + 1);
        return done (o);
    }

    if (what == "bands" || what == "add-band" || what == "remove-band" || what == "put-inside")
    {
        if (const auto e = choosePart (true); e.isNotEmpty()) return failed (e);
        auto& chain = chosenChain();
        ParametricEq* eq = nullptr;
        DelayAdvanced* delay = nullptr;
        for (int i = 0; i < chain.numEffects(); ++i)
        {
            if (has (r, "effect") && (int) r["effect"] - 1 != i) continue;
            if (eq == nullptr) eq = dynamic_cast<ParametricEq*> (&chain.effectAt (i));
            if (delay == nullptr) delay = dynamic_cast<DelayAdvanced*> (&chain.effectAt (i));
        }
        if (what == "put-inside")
        {
            if (delay == nullptr) return failed ("There is no advanced delay there: add-effect with the type delayadv");
            const auto place = (int) r["place"] - 1;
            if (! juce::isPositiveAndBelow (place, DelayAdvanced::numInside)) return failed ("\"place\" is from 1 to " + juce::String (DelayAdvanced::numInside));
            if (delay->putInside (place, text (r, "type")) == nullptr && text (r, "type").isNotEmpty()) return failed ("\"" + text (r, "type") + "\" can't go inside a delay");
            changed();
            return done();
        }
        if (eq == nullptr) return failed ("There is no parametric EQ there: add-effect with the type parameq");
        if (what == "add-band")
        {
            auto kind = (int) tools::Shape::band;
            if (has (r, "kind"))
            {
                kind = -1;
                for (int k = 0; k < tools::Shape::numKinds; ++k) if (text (r, "kind").equalsIgnoreCase (tools::Shape::names[k])) kind = k;
                if (kind < 0) return failed ("There is no kind \"" + text (r, "kind") + "\"");
            }
            if (! has (r, "hz")) return failed ("Say where, with \"hz\"");
            if (eq->addBand ((tools::Shape::Kind) kind, (double) r["hz"], has (r, "gain") ? (double) r["gain"] : 0.0, has (r, "width") ? (double) r["width"] : 1.0) == nullptr)
                return failed ("There is no room for another band");
        }
        if (what == "remove-band")
        {
            if (eq->band ((int) r["band"] - 1) == nullptr) return failed ("There is no band " + r["band"].toString());
            eq->removeBand ((int) r["band"] - 1);
        }
        if (what != "bands") changed();
        juce::Array<juce::var> list;
        for (auto* b : eq->bands())
        {
            auto o = object();
            o->setProperty ("band", b->number + 1);
            o->setProperty ("kind", b->kind->text());
            o->setProperty ("on", b->on->isOn());
            o->setProperty ("hz", b->hz->natural());
            o->setProperty ("gain", b->gain->natural());
            o->setProperty ("width", b->width->natural());
            list.add (juce::var (o.get()));
        }
        auto o = object();
        o->setProperty ("bands", list);
        return done (o);
    }

    if (what == "add-effect" || what == "remove-effect" || what == "move-effect")
    {
        if (const auto e = choosePart (true); e.isNotEmpty()) return failed (e);
        auto& chain = chosenChain();
        const auto n = chain.numEffects();
        if (what == "add-effect")
        {
            const auto type = text (r, "type");
            const auto& types = Chain::effectTypes();
            if (std::none_of (types.begin(), types.end(), [&] (const ModuleInfo& i) { return i.id == type; })) return failed ("There is no effect \"" + type + "\": see effect-types");
            const auto at = has (r, "position") ? juce::jlimit (0, n, (int) r["position"] - 1) : n;
            if (chain.addEffect (type, at) == nullptr) return failed ("There is no room for another effect");
        }
        else if (what == "remove-effect")
        {
            const auto at = (int) r["position"] - 1;
            if (! juce::isPositiveAndBelow (at, n)) return failed ("There is no effect " + r["position"].toString());
            chain.removeEffect (at);
        }
        else
        {
            const auto from = (int) r["from"] - 1, to = (int) r["to"] - 1;
            if (! juce::isPositiveAndBelow (from, n) || ! juce::isPositiveAndBelow (to, n)) return failed ("Give \"from\" and \"to\", from 1 to " + juce::String (n));
            chain.moveEffect (from, to);
        }
        changed (true);
        return done();
    }

    if (what == "presets" || what == "load-preset" || what == "save-preset")
    {
        const auto t = target();
        if (t.error.isNotEmpty()) return failed (t.error);
        if (t.module == nullptr || t.module == part) return failed ("Presets are for an instrument or an effect");
        const auto name = text (r, "name");
        if (what == "presets")
        {
            juce::Array<juce::var> list;
            for (const auto& p : library.presetsOf (PatchLibrary::presetKey (*t.module))) list.add (p);
            juce::Array<juce::var> ready;
            for (const auto& p : t.module->factoryPresets()) ready.add (p.name);
            auto o = object();
            o->setProperty ("presets", list);
            o->setProperty ("readyMade", ready);
            return done (o);
        }
        if (what == "load-preset")
        {
            // The player's own come first; then those that come with it
            const auto ready = t.module->factoryPresets();
            const auto it = std::find_if (ready.begin(), ready.end(), [&] (const auto& p) { return p.name == name; });
            if (it != ready.end() && ! library.presetExists (name, PatchLibrary::presetKey (*t.module)))
            {
                t.module->applyPreset (*it);
                if (const auto* shown = dynamic_cast<ModulePanel*> (panel.get()); shown != nullptr && &shown->shows() == t.module)
                    show (*t.module, shown->currentPage());
            }
            else if (! loadPreset (*t.module, name)) return failed ("There is no preset \"" + name + "\" for " + t.name);
        }
        else
        {
            if (const auto e = mayReplace (library.presetExists (name, PatchLibrary::presetKey (*t.module))); e.isNotEmpty()) return failed (e);
            if (const auto e = savePreset (*t.module, name); e.failed()) return failed (e.getErrorMessage());
        }
        changed();
        return done();
    }

    if (what == "save-sound" || what == "save-keysplit")
    {
        if (const auto e = choosePart(); e.isNotEmpty()) return failed (e);
        const auto name = text (r, "name");
        const auto isKeysplit = what == "save-keysplit";
        const auto isOpen = isKeysplit ? keysplit().name == name : part->soundPart().soundCategory == PatchLibrary::userCategory && part->soundPart().soundName == name;
        if (const auto e = mayReplace (! isOpen && library.exists (name, isKeysplit)); e.isNotEmpty()) return failed (e);
        const auto saved = isKeysplit ? library.save (name, keysplit()) : library.save (name, part->sound());
        if (saved.failed()) return failed (saved.getErrorMessage());
        if (isKeysplit) keysplit().name = name;
        else
        {
            part->soundPart().soundName = name;
            part->soundPart().soundCategory = PatchLibrary::userCategory;
            part->soundPart().markClean();
        }
        browser.refresh();
        changed();
        return done();
    }

    if (what == "select-part")
    {
        if (const auto e = choosePart(); e.isNotEmpty()) return failed (e);
        changed();
        return done();
    }

    if (what == "add-part")
    {
        const auto where = text (r, "where").toLowerCase();
        const auto kind = where == "left" ? PartTabs::NewPart::left : where == "right" ? PartTabs::NewPart::right : PartTabs::NewPart::layer;
        if (where.isNotEmpty() && where != "left" && where != "right" && where != "layer" && where != "linked") return failed ("\"where\" is layer, left, right or linked");
        if (! showsPart()) select (*part);
        Part* p = nullptr;
        if (where == "linked")
        {
            if (song.room() > 0) p = keysplit().addLinked (*part);
            if (p != nullptr) partsChanged (*p);
        }
        else p = addPart (kind);
        if (p == nullptr) return failed ("There is no room for another sound");
        changed();
        auto o = object();
        const auto& parts = keysplit().parts();
        o->setProperty ("part", (int) (std::find (parts.begin(), parts.end(), p) - parts.begin()) + 1);
        return done (o);
    }

    if (what == "unlink-part")
    {
        if (const auto e = choosePart(); e.isNotEmpty()) return failed (e);
        if (! part->isLinked()) return failed ("That part isn't linked");
        keysplit().unlink (*part);
        changed();
        return done();
    }

    if (what == "move-part")
    {
        // To another place in the order, from 1; a linked sound's ranges go together, the first at "to"
        if (const auto e = choosePart(); e.isNotEmpty()) return failed (e);
        const auto most = (int) keysplit().parts().size() - (int) keysplit().movesWith (*part).size() + 1;
        const auto to = (int) r["to"];
        if (to < 1 || to > most) return failed ("\"to\" is from 1 to " + juce::String (most));
        if (keysplit().movePart (*part, to - 1)) partsChanged (*part);
        changed();
        return done();
    }

    if (what == "remove-part")
    {
        if (! has (r, "part")) return failed ("Say which part, from 1");
        if (keysplit().parts().size() < 2) return failed ("The last part stays");
        if (const auto e = choosePart(); e.isNotEmpty()) return failed (e);
        auto* gone = part;
        keysplit().removePart (*gone);
        partsChanged (*keysplit().parts().front());
        changed();
        return done();
    }

    if (what == "select-layout" || what == "rename-layout" || what == "move-layout" || what == "remove-layout")
    {
        Layout* l = nullptr;
        if (const auto e = layoutAt (l); e.isNotEmpty()) return failed (e);
        if (what == "select-layout") selectLayout (song.indexOf (*l));
        else if (what == "rename-layout")
        {
            const auto name = text (r, "name");
            if (name.isEmpty()) return failed ("Give it a name");
            l->name = name;
        }
        else if (what == "move-layout")
        {
            const auto to = (int) r["to"] - 1;
            if (! juce::isPositiveAndBelow (to, (int) song.layouts().size())) return failed ("\"to\" is from 1 to " + juce::String ((int) song.layouts().size()));
            song.moveLayout (*l, to);
        }
        else
        {
            if (song.layouts().size() < 2) return failed ("The last layout stays");
            song.removeLayout (*l);
            leaveInput();
            layoutsChanged();
        }
        changed();
        return done();
    }

    if (what == "add-layout")
    {
        if ((int) song.layouts().size() >= Song::maxLayouts) return failed ("A song has at most " + juce::String (Song::maxLayouts) + " layouts");
        auto* l = addLayout (flag (r, "copy"));
        if (l == nullptr) return failed ("There is no room for another layout");
        changed();
        auto o = object();
        o->setProperty ("layout", song.indexOf (*l) + 1);
        return done (o);
    }

    if (what == "songs")
    {
        juce::Array<juce::var> list;
        for (const auto& name : songs.names()) list.add (name);
        auto o = object();
        o->setProperty ("songs", list);
        return done (o);
    }

    if (what == "open-song" || what == "new-song")
    {
        if (const auto e = mayLeave(); e.isNotEmpty()) return failed (e);
        const auto name = what == "new-song" ? juce::String() : text (r, "name");
        if (what == "open-song" && ! songs.names().contains (name)) return failed ("There is no song \"" + name + "\": see songs");
        if (sets.isRunning()) return failed ("A set list is playing: leave it first");
        openSong (name);
        if (what == "open-song" && song.name != name) return failed ("\"" + name + "\" could not be read");
        changed();
        return done();
    }

    if (what == "save-song")
    {
        const auto name = has (r, "name") ? text (r, "name") : song.name;
        if (name.isEmpty()) return failed ("This song has no name yet: give one");
        if (const auto e = mayReplace (name != song.name && songs.exists (name)); e.isNotEmpty()) return failed (e);
        if (const auto saved = songs.save (name, song); saved.failed()) return failed (saved.getErrorMessage());
        cleanSong = song.saveState()->toString();
        remember (name);
        changed();
        return done();
    }

    return failed ("There is no command \"" + what + "\": send {\"do\": \"help\"}");
}

juce::Result MainView::allowControl (bool on)
{
    if (host.isPlugin()) return juce::Result::fail ("Only the EasyKeys program can be controlled by other programs");
    auto result = juce::Result::ok();
    if (! on) controlServer = nullptr;
    else if (controlServer == nullptr)
    {
        juce::Component::SafePointer<MainView> self (this);
        controlServer = std::make_unique<ControlServer> (ControlServer::defaultInfoFile(), [self] (const juce::var& request)
        {
            return self != nullptr ? self->control (request) : failed ("EasyKeys is closing");
        });
        if (result = controlServer->start(); result.failed()) controlServer = nullptr;
    }
    if (settings != nullptr) settings->setValue ("controlAllowed", controlServer != nullptr);
    return result;
}

} // namespace ek
