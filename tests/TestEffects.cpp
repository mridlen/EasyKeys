// The effects, each by itself and in a chain.

#include "Tests.h"

EK_TEST ("limiter")
{
    auto lim = createLimiter();
    const auto run = [&] (bool ahead, float ceilingDb, const std::function<float (int)>& wave, int n, std::vector<float>& outL, std::vector<float>& outR)
    {
        lim->apply ({ { "ceiling", ceilingDb }, { "lookahead", ahead ? 1.0f : 0.0f } });
        lim->prepare (48000.0, 64);
        outL.clear(); outR.clear();
        juce::AudioBuffer<float> b (2, 64); juce::MidiBuffer none;
        for (int start = 0; start < n; start += 64)
        {
            for (int i = 0; i < 64; ++i) { b.setSample (0, i, wave (start + i)); b.setSample (1, i, 0.5f * wave (start + i)); }
            lim->process (b, none);
            for (int i = 0; i < 64; ++i) { outL.push_back (b.getSample (0, i)); outR.push_back (b.getSample (1, i)); }
        }
    };
    const auto sine = [] (float level) { return [level] (int i) { return level * std::sin (0.05f * (float) i); }; };
    std::vector<float> l, r;
    for (const bool ahead : { false, true })
    {
        const juce::String how = ahead ? " (looking ahead)" : "";
        const auto delay = ahead ? 48 : 0;
        run (ahead, -1.0f, sine (0.5f), 48000, l, r);
        bool same = true;
        for (int i = delay; i < 48000; ++i) same = same && std::abs (l[(size_t) i] - sine (0.5f) (i - delay)) < 1e-6f;
        check (same, "under the ceiling, nothing changes" + how);

        // A burst far over the ceiling, in a quiet sound
        const auto c = juce::Decibels::decibelsToGain (-3.0f);
        const auto burst = [&] (int i) { return (i >= 12000 && i < 12480 ? 4.0f : 0.2f) * std::sin (0.05f * (float) i); };
        run (ahead, -3.0f, burst, 48000, l, r);
        float loudest = 0.0f, ratio = 0.0f; bool finite = true;
        for (size_t i = 0; i < l.size(); ++i)
        {
            finite = finite && std::isfinite (l[i]) && std::isfinite (r[i]);
            loudest = juce::jmax (loudest, std::abs (l[i]), std::abs (r[i]));
            if (std::abs (l[i]) > 0.05f) ratio = juce::jmax (ratio, std::abs (r[i] / l[i] - 0.5f));
        }
        check (finite && loudest <= c + 1e-5f && loudest > 0.8f * c, "a burst comes out at the ceiling, no higher" + how + ": " + juce::String (loudest));
        check (ratio < 0.01f, "both sides are turned down together" + how);
        float after = 0.0f;
        for (int i = 40000; i < 48000; ++i) after = juce::jmax (after, std::abs (l[(size_t) i]));
        check (after > 0.19f, "and lets go after it" + how);
    }
    // Looking ahead turns down before the peak arrives, rather than at it; with none, at it
    std::vector<float> l2, r2;
    const auto step = [] (int i) { return i < 4800 ? 0.1f : 2.0f; };
    run (true, -1.0f, step, 9600, l2, r2);
    const auto c1 = juce::Decibels::decibelsToGain (-1.0f);
    check (l2[4800 + 47] < 0.06f && std::abs (l2[4800 + 60] - c1) < 0.02f * c1,
           "looking ahead, the sound is already turned down when a loud step arrives, a millisecond later");
    run (false, -1.0f, step, 9600, l2, r2);
    check (std::abs (l2[4799] - 0.1f) < 1e-6f && std::abs (l2[4800] - c1) < 1e-4f, "with none, at the moment it arrives");
    // Settings that make no sense don't make a noise
    lim->param ("ceiling").set (0.0f); lim->param ("release").set (0.0f);
    juce::AudioBuffer<float> b (2, 64); juce::MidiBuffer none;
    b.clear(); b.setSample (0, 3, std::numeric_limits<float>::infinity());
    lim->process (b, none);
    check (std::isfinite (b.getMagnitude (0, 0, 64)) && std::isfinite (b.getMagnitude (1, 0, 64)), "the lowest settings, and a sample that is no number, are fine");
}

EK_TEST ("adding, swapping and removing effects")
{
    const auto names = [] (const Chain& c) { juce::StringArray n; for (int i = 0; i < c.numEffects(); ++i) n.add (c.effectAt (i).info.id); return n.joinIntoString (" "); };
    Chain c, d;
    check (names (c) == "drive eq chorus delay reverb limiter" && Chain::effectTypes().size() == 28, "starts with the usual ones, and a limiter last");
    check (c.effectAt (5).enabled && ! c.effectAt (0).enabled && Chain (Chain::Source::audioInput).effectAt (5).enabled, "the limiter is on, for an input too");
    check (c.copyEffect (0) != nullptr && names (c) == "drive drive eq chorus delay reverb limiter", "two drives");
    c.effectAt (0).param ("amount").set (0.2f); c.effectAt (1).param ("amount").set (0.9f);
    check (c.effectAt (0).param ("amount").get() == 0.2f && c.effectAt (1).param ("amount").get() == 0.9f, "each with its own settings");
    auto* copy = c.copyEffect (1);
    check (copy != nullptr && copy->param ("amount").get() == 0.9f && c.positionOf (*copy) == 2, "a copy has the same settings");
    c.removeEffect (2);
    auto* wah = c.swapEffect (2, "wah");
    check (wah != nullptr && wah->enabled && names (c) == "drive drive wah chorus delay reverb limiter" && c.positionOf (*wah) == 2, "swaps");
    {
        Chain f;
        auto* added = f.addEffect ("phaser", f.numEffects());
        check (added != nullptr && names (f) == "drive eq chorus delay reverb phaser limiter", "added at the end, it goes before the limiter, which stays last");
        f.addEffect ("tremolo", 0);
        check (names (f).startsWith ("tremolo") && names (f).endsWith ("limiter"), "and anywhere else where it is put");
    }
    d.loadState (*c.saveState());
    check (names (d) == names (c) && d.saveState()->toString() == c.saveState()->toString(), "comes back from a file");
    check (c.addEffect ("nonsense", 0) == nullptr && c.swapEffect (99, "eq") == nullptr && c.swapEffect (0, "synth") == nullptr, "refuses what there isn't");
    while (c.addEffect ("eq", 3) != nullptr) {}
    check (c.numEffects() == Chain::maxEffects && c.copyEffect (0) == nullptr, "ten at most");
    while (c.numEffects() > 0) c.removeEffect (0);
    d.loadState (*c.saveState());
    check (d.numEffects() == 0 && render (d, 0.3, 0.5).rms > 0.005f, "none at all is fine too");

    // Files from before there was a choice list every effect, whether it is on or not
    const auto older = juce::parseXML ("<Chain><Module id='chorus' enabled='0'/><Module id='drive'/><Module id='later'/><Module id='eq' enabled='0'/><Module id='delay' enabled='0'/><Module id='reverb'/></Chain>");
    c.loadState (*older);
    check (names (c) == "chorus drive eq delay reverb" && ! c.effectAt (0).enabled && c.effectAt (1).enabled, "older files keep theirs, and later ones what is known: " + names (c));

    // Something that was removed must not come back with its old echoes or settings
    Chain e; effectsOff (e);
    auto& first = effect (e, "delay"); first.enabled = true; first.param ("mix").set (1.0f);
    render (e, 0.3, 0.4);
    e.removeEffect (e.positionOf (first));
    render (e, 0.1, 0.1);
    auto* again = e.addEffect ("delay", 0);
    check (again->param ("mix").get() == again->param ("mix").spec.defaultValue, "an effect that is added again is as new");

    // Changing the chain again and again while playing, also faster than it can follow
    Chain f; effectsOff (f);
    f.synth().param ("FilterCutoff").set (0.35f);
    const auto calm = render (f, 2.0, 2.0).maxStep;
    while (f.numEffects() > 0) f.removeEffect (0);
    juce::Random rnd (8);
    const auto busy = render (f, 3.0, 3.0, 48000, 256, { 48, 60, 64, 67 }, [&] (int b)
    {
        if (b % 12 != 0) return;
        for (int k = rnd.nextInt (3); k >= 0; --k)
            switch (rnd.nextInt (3))
            {
                case 0: if (f.numEffects() < 2) f.addEffect (rnd.nextBool() ? "chorus" : "eq", rnd.nextInt (5)); break; // each chorus makes it louder
                case 1: f.removeEffect (rnd.nextInt (juce::jmax (1, f.numEffects()))); break;
                default: f.swapEffect (rnd.nextInt (juce::jmax (1, f.numEffects())), rnd.nextBool() ? "eq" : "chorus"); break;
            }
    });
    std::cout << "largest sample step: steady " << calm << ", while changing the chain " << busy.maxStep << std::endl;
    check (busy.finite && busy.maxStep < calm * 3.0f, "changing the chain is click-free");

    // The same for effects that remember, as one may hand its echoes to another
    for (int seed = 0; seed < 12; ++seed)
    {
        juce::Random other (seed);
        while (f.numEffects() > 0) f.removeEffect (0);
        f.addEffect ("chorus", 0); f.addEffect ("delay", 1);
        const auto most = render (f, 1.5, 1.5, 48000, 256, { 48, 60, 64, 67 }, [&] (int b)
        {
            if (b % 15 != 5) return;
            if (other.nextBool()) f.moveEffect (0, 1); else f.swapEffect (other.nextInt (2), other.nextBool() ? "chorus" : "delay");
        }).maxStep;
        check (most < calm * 3.0f, "moving echoes about is click-free: " + juce::String (most));
    }

    for (int k = 0; k < 400; ++k) // far more than the pool holds, without sound and so without any being let go
    {
        while (f.numEffects() > 0) f.removeEffect (0);
        for (int i = 0; i < 10; ++i) check (f.addEffect (Chain::effectTypes()[(size_t) rnd.nextInt (10)].id, i) != nullptr, "there is always one to be had");
    }
    check (render (f, 0.2, 0.3).finite, "and they work");
}

EK_TEST ("vocoder")
{
    /** Plays notes for `held` seconds while somebody sings, or nobody does. */
    const auto play = [] (Chain& c, Singer* singer, std::vector<int> notes, double held, double total, double sr = 48000.0, int block = 256,
                          std::function<void (int)> perBlock = {})
    {
        c.prepare (sr, block);
        std::vector<float> voice ((size_t) block);
        juce::AudioBuffer<float> out (2, block);
        Render r;
        float last = 0; double sum = 0;
        const auto blocks = (int) (total * sr / block), off = (int) (held * sr / block);
        for (int b = 0; b < blocks; ++b)
        {
            juce::MidiBuffer m;
            if (b == 0)   for (auto n : notes) m.addEvent (juce::MidiMessage::noteOn (1, n, 0.8f), 5 % block);
            if (b == off) for (auto n : notes) m.addEvent (juce::MidiMessage::noteOff (1, n), 17 % block);
            if (perBlock) perBlock (b);
            VoiceFeed feed;
            feed.count = 1; feed.live = true;
            if (singer != nullptr) { singer->sing (voice.data(), block); feed.signal[0] = voice.data(); }
            c.render (out, m, feed);
            for (int i = 0; i < block; ++i)
            {
                const auto x = out.getSample (0, i);
                if (! std::isfinite (x) || ! std::isfinite (out.getSample (1, i))) r.finite = false;
                r.peak = juce::jmax (r.peak, std::abs (x)); r.maxStep = juce::jmax (r.maxStep, std::abs (x - last));
                last = x; sum += x * x;
                r.left.push_back (x);
            }
            r.tail = out.getMagnitude (0, block);
        }
        r.rms = (float) std::sqrt (sum / (double) (blocks * block));
        return r;
    };

    Chain c; effectsOff (c);
    auto& v = c.vocoder();
    c.use (v);
    auto ah = Singer::ah(), ee = Singer::ee();

    check (play (c, nullptr, { 48, 60, 64 }, 0.5, 0.5).peak == 0.0f, "without a voice it is silent");
    check (play (c, &ah, {}, 0.5, 0.5).peak < 1.0e-4f, "without keys too");
    auto r = play (c, &ah, { 57 }, 1.0, 1.0);
    const auto pitch = pitchOf (r.left, 48000);
    check (std::abs (pitch - 220.0) < 2.5, "the keys choose the pitch, not the singer: " + juce::String (pitch));
    const auto e = play (c, &ee, { 57 }, 1.0, 1.0);
    const auto ratio = [&] (const std::vector<float>& x) { return shareNear (x, 2500, 48000) / shareNear (x, 900, 48000); };
    std::cout << "2500 Hz against 900 Hz: ah " << ratio (r.left) << ", ee " << ratio (e.left) << std::endl;
    check (ratio (e.left) > 8.0 * ratio (r.left), "ah and ee are told apart");
    r = play (c, &ah, { 48, 60, 64 }, 0.5, 2.0);
    check (r.peak > 0.05f && r.tail < 1.0e-4f, "stops when the keys are let go");
    r = play (c, &ah, { 48 }, 2.0, 2.0, 48000, 256, [&] (int b) { ah.silent = b > 90; });
    check (r.tail < 1.0e-3f, "and when the singer stops: " + juce::String (r.tail, 6));
    ah.silent = false;

    // Voice shift moves the vowel, not the note
    v.param ("formant").set (1.0f);
    r = play (c, &ah, { 45 }, 1.0, 1.0);
    v.param ("formant").set (0.0f);
    const auto deep = play (c, &ah, { 45 }, 1.0, 1.0);
    check (ratio (r.left) > 3.0 * ratio (deep.left) && std::abs (pitchOf (r.left, 48000) - 110.0) < 2.0, "voice shift");
    v.param ("formant").reset();

    // Every sound, at a level like the other instruments'
    for (int i = 0; i < (int) library.entries().size(); ++i)
    {
        const auto& entry = library.entries()[(size_t) i];
        if (entry.vocoder < 0) continue;
        v.setVoice (2);
        check (library.load (i, c) && &c.instrument() == &v && v.voice() == 2, "loads " + entry.name + " without changing who sings");
        v.setVoice (0);
        const auto one = play (c, &ah, { 60 }, 1.5, 1.5), chord = play (c, &ah, { 48, 55, 60, 64, 67 }, 1.5, 1.5);
        std::cout << entry.name << ": one note rms " << one.rms << " peak " << one.peak << ", chord rms " << chord.rms << " peak " << chord.peak << std::endl;
        check (one.finite && chord.finite && chord.rms > 0.04f && chord.rms < 0.25f && chord.peak < 1.2f, "level of " + entry.name);
    }

    // No clicks
    for (auto* p : v.params()) p->reset();
    v.param ("consonants").set (0.0f);
    v.param ("bright").set (0.0f);
    const auto calm = play (c, &ah, { 36, 43 }, 3.0, 3.0).maxStep;
    const auto busy = play (c, &ah, { 36, 43 }, 3.0, 3.0, 48000, 256, [&] (int b)
    {
        if (b % 40 == 0) v.param ("bands").set ((float) (b / 40 % 3) * 0.5f);
        if (b % 25 == 0) v.param ("formant").set (b / 25 % 2 ? 0.4f : 0.6f);
        if (b % 60 == 0) v.param ("volume").set (b / 60 % 2 ? 0.4f : 0.66f);
        if (b % 70 == 0) c.use (b / 70 % 2 ? (Module&) c.fm() : v);
    }).maxStep;
    std::cout << "largest sample step: steady " << calm << ", while changing things " << busy << std::endl;
    check (busy < calm * 2.0f, "changing things is click-free");
    c.use (v);

    // Extremes, and more keys than it has notes
    std::vector<int> all; for (int n = 20; n < 127; n += 5) all.push_back (n);
    for (float x : { 0.0f, 1.0f })
        for (double sr : { 44100.0, 192000.0 })
        {
            for (auto* p : v.params()) p->set (x);
            v.setVoice (0);
            Singer loud ({ 750.0f, 1150.0f, 2600.0f }, 130.0, sr);
            r = play (c, &loud, all, 0.5, 1.0, sr, 64);
            check (r.finite && r.peak < 30.0f, "stable at " + juce::String (x) + ", peak " + juce::String (r.peak));
        }
    for (auto* p : v.params()) p->reset();

    v.param ("bands").set (1.0f);
    const auto start = workedMs();
    play (c, &ah, all, 5.0, 5.0);
    judgeCost ("vocoder, 24 bands, 12 notes", (workedMs() - start) / 50.0, 13);
}

EK_TEST ("vocoder effect")
{
    constexpr int block = 256;
    auto ah = Singer::ah(), ee = Singer::ee();
    /** What comes out for a sound that goes in: 0 a saw at 110 Hz, 1 a sine at 220 Hz, 2 silence. */
    const auto run = [&] (Module& e, Singer* singer, int sound, double seconds, double sr = 48000.0, std::function<void (int)> perBlock = {}, bool isPlayed = true)
    {
        auto& v = dynamic_cast<VocoderEffect&> (e);
        std::vector<float> voice ((size_t) block);
        juce::AudioBuffer<float> out (2, block);
        juce::MidiBuffer none;
        Render r;
        double sum = 0, phase = 0; float last = 0; juce::int64 count = 0;
        for (int b = 0; b < (int) (seconds * sr / block); ++b)
        {
            if (perBlock) perBlock (b);
            VoiceFeed feed; feed.live = true; feed.isPlayed = isPlayed;
            if (singer != nullptr) { singer->sing (voice.data(), block); feed.count = 1; feed.signal[0] = voice.data(); }
            for (int i = 0; i < block; ++i)
            {
                phase += (sound == 1 ? 220.0 : 110.0) / sr; if (phase >= 1.0) phase -= 1.0;
                const auto x = sound == 0 ? 0.3f * (float) (1.0 - 2.0 * phase) : sound == 1 ? 0.3f * (float) std::sin (juce::MathConstants<double>::twoPi * phase) : 0.0f;
                out.setSample (0, i, x); out.setSample (1, i, x);
            }
            v.listenTo (feed, true);
            e.process (out, none);
            for (int i = 0; i < block; ++i)
            {
                const auto x = out.getSample (0, i);
                if (! std::isfinite (x) || ! std::isfinite (out.getSample (1, i))) r.finite = false;
                r.peak = juce::jmax (r.peak, std::abs (x)); r.maxStep = juce::jmax (r.maxStep, std::abs (x - last));
                last = x; r.left.push_back (x);
                if (b > 40) { sum += x * x; ++count; }
            }
            r.tail = out.getMagnitude (0, block);
        }
        r.rms = (float) std::sqrt (sum / (double) juce::jmax ((juce::int64) 1, count));
        return r;
    };
    auto made = createVocoder();
    auto& e = *made;
    const auto fresh = [&] { for (auto* p : e.params()) p->reset(); e.prepare (48000, block); };
    fresh();
    const auto a = run (e, &ah, 0, 1.0); fresh();
    const auto i = run (e, &ee, 0, 1.0);
    const auto ratio = [&] (const std::vector<float>& x) { return shareNear (x, 2500, 48000) / shareNear (x, 900, 48000); };
    check (ratio (i.left) > 8.0 * ratio (a.left), "ah and ee are told apart");
    check (std::abs (pitchOf (a.left, 48000) - 110.0) < 1.5, "at the pitch of the sound, not the singer's");
    fresh();
    check (run (e, &ah, 2, 0.5).peak == 0.0f, "no sound, no words");
    fresh();
    const auto open = run (e, nullptr, 0, 0.5);
    check (std::abs (open.peak - 0.3f) < 0.01f && e.remedy() == Module::Remedy::addVoice && e.status().isNotEmpty(), "without any voice the sound goes through, and it asks for one");
    fresh(); ah.silent = true;
    check (run (e, &ah, 0, 1.0).tail < 1.0e-3f, "a singer who is silent makes silence");
    ah.silent = false;
    fresh(); e.param ("mix").set (0.0f); e.prepare (48000, block);
    check (std::abs (run (e, &ah, 0, 0.5).tail - 0.3f) < 0.01f, "at a mix of 0% nothing changes");

    // The level stays near that of what goes in
    for (int n = 0; n < 4; ++n)
    {
        fresh(); e.param ("bands").set ((float) n / 3.0f); e.prepare (48000, block);
        const auto x = run (e, &ah, 0, 1.0);
        std::cout << e.param ("bands").text() << " bands: rms " << x.rms << " peak " << x.peak << " (0.173 went in)" << std::endl;
        check (x.finite && x.rms > 0.06f && x.rms < 0.4f && x.peak < 1.5f, "level with " + e.param ("bands").text() + " bands: " + juce::String (x.rms));
    }
    for (const auto& p : e.factoryPresets())
    {
        fresh(); e.apply (p.settings); e.prepare (48000, block);
        const auto x = run (e, &ah, 0, 1.0);
        std::cout << p.name << ": rms " << x.rms << " peak " << x.peak << std::endl;
        check (x.finite && x.rms > 0.05f && x.rms < 0.4f && x.peak < 1.5f, "level of " + p.name);
    }

    // No clicks when things change, a voice coming and going among them
    fresh(); e.param ("consonants").set (0.0f); e.prepare (48000, block);
    const auto calm = juce::jmax (0.6f, run (e, &ah, 0, 1.0).maxStep); // the saw itself jumps by that
    const auto busy = run (e, &ah, 0, 3.0, 48000, [&] (int b)
    {
        if (b % 40 == 0) e.param ("bands").set ((float) (b / 40 % 4) / 3.0f);
        if (b % 25 == 0) e.param ("formant").set (b / 25 % 2 ? 0.4f : 0.6f);
        if (b % 60 == 0) e.param ("mix").set (b / 60 % 2 ? 0.4f : 1.0f);
    }).maxStep;
    check (busy < calm * 2.0f, "changing things is click-free: " + juce::String (calm) + ", " + juce::String (busy));

    for (float x : { 0.0f, 1.0f })
        for (double sr : { 44100.0, 192000.0 })
            for (int sound : { 0, 1, 2 })
            {
                for (auto* p : e.params()) p->set (x);
                e.param ("voice").reset(); e.prepare (sr, block);
                Singer loud ({ 750.0f, 1150.0f, 2600.0f }, 130.0, sr);
                const auto y = run (e, &loud, sound, 0.5, sr);
                check (y.finite && y.peak < 60.0f, "stable at " + juce::String (x) + ", peak " + juce::String (y.peak));
            }

    // In a song: on an organ, following its input, saved with the sound, and not on an input itself
    Song s; s.prepare (48000, block);
    auto& c = s.current().keysplit.parts()[0]->chain;
    effectsOff (c);
    c.use (c.organ());
    auto* v = dynamic_cast<VocoderEffect*> (c.addEffect ("vocoder-effect", 0));
    check (v != nullptr, "it can be added");
    juce::AudioBuffer<float> in (2, block), out (2, block);
    const auto play = [&] (double seconds, int note = 0)
    {
        float peak = 0;
        for (int b = 0; b < (int) (seconds * 48000 / block); ++b)
        {
            juce::MidiBuffer m; if (b == 0 && note > 0) m.addEvent (juce::MidiMessage::noteOn (1, note, 0.8f), 0);
            in.clear(); ah.sing (in.getWritePointer (1), block);
            s.render (out, m, { in.getArrayOfReadPointers(), 2 });
            peak = out.getMagnitude (0, block);
        }
        return peak;
    };
    play (0.1);
    check (play (0.5, 48) > 0.01f && v->remedy() == Module::Remedy::addVoice, "an organ is heard while it asks for a voice");
    auto* guitar = s.addInput (AudioInput::Kind::guitar);
    auto* voice = s.addInput (AudioInput::Kind::voice);
    voice->param ("mute").set (1.0f);
    s.inputsLive = true;
    check (play (0.7) < 0.01f && v->status().isEmpty(), "a guitar that isn't played says nothing");
    v->setVoice (1);
    check (play (0.7) > 0.005f, "a muted voice reaches it");
    s.removeInput (*guitar);
    check (v->voice() == 0 && play (0.7) > 0.005f, "and does after another input is removed");
    const auto saved = s.saveState();
    check (s.loadState (*saved) && s.saveState()->toString() == saved->toString(), "a song remembers it");
    s.stopped();

    Chain forInput (Chain::Source::audioInput);
    forInput.prepare (48000, block);
    auto* there = forInput.addEffect ("vocoder-effect", 0);
    juce::MidiBuffer none; for (int b = 0; b < 20; ++b) forInput.render (out, none);
    check (there != nullptr && there->remedy() == Module::Remedy::none && there->status().isNotEmpty(), "on an input it says where it belongs");
}

EK_TEST ("vocoder in a song")
{
    constexpr int block = 256;
    Song s; s.prepare (48000, block);
    auto& c = s.current().keysplit.parts()[0]->chain;
    effectsOff (c);
    c.use (c.vocoder());
    auto& v = c.vocoder();
    juce::AudioBuffer<float> in (2, block), out (2, block);
    auto ah = Singer::ah();
    const auto play = [&] (double seconds, int note = 0)
    {
        float peak = 0;
        for (int b = 0; b < (int) (seconds * 48000 / block); ++b)
        {
            juce::MidiBuffer m; if (b == 0 && note > 0) m.addEvent (juce::MidiMessage::noteOn (1, note, 0.8f), 0);
            in.clear(); ah.sing (in.getWritePointer (1), block); // on the second socket
            s.render (out, m, { in.getArrayOfReadPointers(), 2 });
            peak = out.getMagnitude (0, block);
        }
        return peak;
    };
    play (0.1); // the instrument has changed by the time a key goes down
    check (play (0.3, 57) == 0.0f && v.remedy() == Module::Remedy::addVoice && v.status().isNotEmpty(), "asks for a voice");
    auto* guitar = s.addInput (AudioInput::Kind::guitar);
    auto* voice = s.addInput (AudioInput::Kind::voice);
    voice->param ("mute").set (1.0f);
    play (0.3);
    check (v.remedy() == Module::Remedy::inputsLive, "says that inputs are off");
    s.inputsLive = true;
    check (play (0.5) < 0.01f && v.status().isEmpty() && v.remedy() == Module::Remedy::none, "the guitar says nothing");
    v.setVoice (1);
    check (play (0.5) > 0.02f, "a muted voice still reaches the vocoder");
    s.removeInput (*guitar);
    check (v.voice() == 0 && play (0.5) > 0.02f, "and does after another input is removed");
    const auto saved = s.saveState();
    check (s.loadState (*saved) && s.saveState()->toString() == saved->toString(), "a song remembers its vocoder");
    check (&s.current().keysplit.parts()[0]->chain.instrument() == &s.current().keysplit.parts()[0]->chain.vocoder(), "as the instrument");
    play (0.1, 57);
    check (play (0.5) > 0.02f, "and it sings after loading");
    s.inputsLive = false; play (0.5);
    check (play (0.1) < 1.0e-4f, "silent when inputs go off");
    auto& now = s.current().keysplit.parts()[0]->chain.vocoder();
    now.setVoice (3); play (0.1);
    check (now.status().contains ("4th") && now.remedy() == Module::Remedy::none, now.status());
    s.stopped();
}

EK_TEST ("effects")
{
for (auto* id : { "compressor", "wah", "drive", "eq", "phaser", "chorus", "rotary", "tremolo", "delay", "reverb", "flanger", "crusher", "shifter", "harmonizer", "shimmer", "graindelay", "color", "filter", "eq31", "parameq", "delayadv" })
{
    Chain c; effectsOff (c);
    // The FM synth plays the same every time, so any difference is the effect's doing
    c.fm().load (DxVoice());
    c.use (c.fm());
    const auto difference = [] (const Render& x, const Render& y)
    {
        float d = 0;
        for (size_t i = 0; i < x.left.size(); ++i) d = juce::jmax (d, std::abs (x.left[i] - y.left[i]));
        return d;
    };
    render (c, 0.5, 1.0);
    const auto dry = render (c, 0.5, 1.0);
    auto& fx = effect (c, id);
    check (difference (dry, render (c, 0.5, 1.0)) < 1.0e-4f, "plays the same twice");
    fx.enabled = true;
    if (juce::String (id) == "eq") fx.param ("low").set (1.0f);
    if (juce::String (id) == "eq31") fx.param ("hz200").set (1.0f);
    if (juce::String (id) == "parameq") fx.extraParams()[3]->set (1.0f); // the low shelf's gain
    const auto wet = render (c, 0.5, 1.0);
    check (wet.finite && difference (dry, wet) > 0.005f, juce::String (id) + " changes the sound");
    c.use (c.synth());
    std::cout << id << ": rms " << dry.rms << " -> " << wet.rms << std::endl;

    for (float v : { 0.0f, 1.0f }) // extremes must stay stable and die away
        for (double sr : { 44100.0, 96000.0 })
        {
            for (auto* p : fx.params()) p->set (v);
            const auto r = render (c, 0.5, 3.0, sr, 64);
            check (r.finite && r.peak < 20.0f, juce::String (id) + " stable at " + juce::String (v) + ", peak " + juce::String (r.peak));
        }
}

{
    Chain c; effectsOff (c);
    auto& rv = effect (c, "reverb"); rv.enabled = true; rv.param ("mix").set (1.0f);
    const auto r = render (c, 0.3, 8.0);
    check (r.tail < 2.0e-3f, "2 s reverb has died away after 8 s: " + juce::String (r.tail, 6));
}
}

EK_TEST ("compressor, wah, phaser and tremolo")
{
    /** Runs an effect by itself over something, half a second for settling first. */
    const auto through = [] (Module& m, auto signal, double seconds, std::vector<std::pair<int, int>> controls = {})
    {
        m.enabled = true;
        m.prepare (48000, 64);
        std::vector<float> left, right;
        juce::AudioBuffer<float> b (2, 64);
        for (int k = 0; k < juce::roundToInt (seconds * 750); ++k)
        {
            juce::MidiBuffer midi;
            if (k == 0) for (auto [cc, v] : controls) midi.addEvent (juce::MidiMessage::controllerEvent (1, cc, v), 0);
            for (int i = 0; i < 64; ++i) { const auto x = (float) signal (k * 64 + i); b.setSample (0, i, x); b.setSample (1, i, x); }
            m.process (b, midi);
            left.insert (left.end(), b.getReadPointer (0), b.getReadPointer (0) + 64);
            right.insert (right.end(), b.getReadPointer (1), b.getReadPointer (1) + 64);
        }
        return std::pair (left, right);
    };
    const auto rms = [] (const std::vector<float>& x, double from, double to)
    {
        double s = 0; const auto a = (size_t) (from * 48000), b = juce::jmin (x.size(), (size_t) (to * 48000));
        for (auto i = a; i < b; ++i) s += x[i] * x[i];
        return std::sqrt (s / (double) (b - a));
    };
    const auto tone = [] (double hz, double size) { return [=] (int i) { return size * std::sin (juce::MathConstants<double>::twoPi * hz * i / 48000.0); }; };
    const auto db = [] (double g) { return 20.0 * std::log10 (g); };
    const auto set = [] (Module& m, const char* id, float natural) // in the units on the panel
    {
        auto& p = m.param (id); float lo = 0, hi = 1;
        for (int i = 0; i < 24; ++i) { const auto mid = 0.5f * (lo + hi); (p.spec.toNatural (mid) < natural ? lo : hi) = mid; }
        p.set (hi);
    };

    auto comp = createCompressor();
    set (*comp, "threshold", -20); set (*comp, "ratio", 4); set (*comp, "makeup", 0);
    const auto change = [&] (double level) { const auto size = std::pow (10.0, level / 20.0); return db (rms (through (*comp, tone (500, size), 1.5).first, 1.0, 1.5) / (size * std::sqrt (0.5))); };
    check (std::abs (change (-40)) < 0.1, "leaves soft sounds alone");
    check (std::abs (change (0) + 15.0) < 1.0, "turns loud ones down by its ratio: " + juce::String (change (0)) + " dB"); // 20 over, a quarter stays
    check (std::abs (change (-10) + 7.5) < 1.0, "and those in between: " + juce::String (change (-10)) + " dB");

    auto trem = createTremolo();
    set (*trem, "rate", 5); trem->param ("depth").set (1.0f);
    auto [l, r] = through (*trem, tone (1000, 0.5), 2.0);
    int dips = 0; bool low = false; double least = 1, most = 0;
    for (double t = 1.0; t < 2.0; t += 0.005)
    {
        const auto now = rms (l, t, t + 0.005); least = juce::jmin (least, now); most = juce::jmax (most, now);
        if (now < 0.1 && ! low) { ++dips; low = true; } else if (now > 0.25) low = false;
    }
    check (dips == 5 && least < 0.02 && most > 0.3 && l == r, "pulses five times a second: " + juce::String (dips));
    trem->param ("kind").set (0.5f);
    std::tie (l, r) = through (*trem, tone (1000, 0.5), 1.2);
    double together = 0; for (double t = 1.0; t < 1.2; t += 0.005) together = juce::jmax (together, juce::jmin (rms (l, t, t + 0.005), rms (r, t, t + 0.005)));
    check (rms (l, 1.0, 1.2) > 0.2 && rms (r, 1.0, 1.2) > 0.2 && together < 0.3, "or goes from side to side");

    auto wah = createWah();
    wah->param ("mode").set (0.5f); set (*wah, "position", 0); set (*wah, "amount", 100);
    const auto at = [&] (double hz, int pedal, int cc) { return rms (through (*wah, tone (hz, 0.2), 0.6, { { cc, pedal } }).first, 0.4, 0.6); };
    for (int cc : { 1, 4, 11 })
        check (at (330, 0, cc) > 2.0 * at (2640, 0, cc) && at (2640, 127, cc) > 2.0 * at (330, 127, cc), "the pedal moves the peak, controller " + juce::String (cc));
    wah->param ("mode").set (0.0f);
    const auto loud = through (*wah, tone (2000, 0.5), 0.5).first, soft = through (*wah, tone (2000, 0.005), 0.5).first;
    check (rms (loud, 0.3, 0.5) / 0.5 > 2.0 * rms (soft, 0.3, 0.5) / 0.005, "playing harder opens it");

    auto phaser = createPhaser();
    phaser->param ("depth").set (0.0f); phaser->param ("feedback").set (0.0f);
    double deepest = 1.0, highest = 0.0;
    for (double hz = 150; hz < 5000; hz *= 1.03) { const auto g = rms (through (*phaser, tone (hz, 0.2), 0.3).first, 0.2, 0.3) / (0.2 * std::sqrt (0.5)); deepest = juce::jmin (deepest, g); highest = juce::jmax (highest, g); }
    check (deepest < 0.12 && highest > 0.9 && highest < 1.5, "has notches: from " + juce::String (deepest) + " to " + juce::String (highest));
    phaser->param ("depth").set (1.0f); phaser->param ("feedback").set (1.0f); phaser->param ("stages").set (1.0f);
    const auto wild = through (*phaser, tone (300, 0.8), 4.0).first;
    check (*std::max_element (wild.begin(), wild.end()) < 6.0f, "holds together with full feedback");

    // Every control may be moved while playing
    for (auto* m : { comp.get(), trem.get(), wah.get(), phaser.get() })
    {
        for (auto* p : m->params()) p->reset();
        m->prepare (48000, 64);
        const auto play = [&] (bool turning)
        {
            juce::Random rnd (4);
            juce::AudioBuffer<float> b (2, 64); juce::MidiBuffer none;
            float before = 0, step = 0;
            for (int k = 0; k < 3000; ++k)
            {
                for (int i = 0; i < 64; ++i) { const auto x = (float) tone (150, 0.3) (k * 64 + i); b.setSample (0, i, x); b.setSample (1, i, x); }
                if (turning && k % 60 == 0 && k > 0) for (auto* p : m->params()) if (p->spec.id != "peak" && p->spec.id != "makeup") p->set (rnd.nextFloat());
                m->process (b, none);
                for (int i = 0; i < 64; ++i) { if (k > 100) step = juce::jmax (step, std::abs (b.getSample (0, i) - before)); before = b.getSample (0, i); }
            }
            return step;
        };
        const auto calm = play (false), busy = play (true);
        std::cout << m->info.id << ": largest sample step steady " << calm << ", while turning everything " << busy << std::endl;
        check (busy < 0.06f, m->info.id + " is click-free");
    }
}

EK_TEST ("effects that color")
{
    constexpr int second = 48000;
    const auto run = [] (Module& m, const std::function<float (int)>& wave, double seconds)
    {
        m.enabled = true;
        m.prepare (48000, 64);
        std::vector<float> out;
        juce::AudioBuffer<float> b (2, 64); juce::MidiBuffer none;
        for (int k = 0; k < juce::roundToInt (seconds * 750); ++k)
        {
            for (int i = 0; i < 64; ++i) { const auto x = wave (k * 64 + i); b.setSample (0, i, x); b.setSample (1, i, x); }
            m.process (b, none);
            out.insert (out.end(), b.getReadPointer (0), b.getReadPointer (0) + 64);
        }
        return out;
    };
    const auto tone = [] (double hz, double size) { return [=] (int i) { return (float) (size * std::sin (juce::MathConstants<double>::twoPi * hz * i / 48000.0)); }; };
    /** How loud one frequency is, over a second in which it goes round a whole number of times. */
    const auto part = [] (const std::vector<float>& x, int from, double hz)
    {
        std::complex<double> sum;
        for (int i = 0; i < second; ++i) sum += (double) x[(size_t) (from + i)] * std::polar (1.0, -juce::MathConstants<double>::twoPi * hz * i / 48000.0);
        return 2.0 * std::abs (sum) / second;
    };
    const auto rms = [] (const std::vector<float>& x, int from, int to)
    {
        double s = 0;
        for (int i = from; i < to; ++i) s += x[(size_t) i] * x[(size_t) i];
        return std::sqrt (s / (to - from));
    };
    /** The even and odd overtones of a tone, against the tone itself. */
    const auto overtones = [&] (Module& m, double hz, double size)
    {
        const auto x = run (m, tone (hz, size), 2.0);
        const auto note = part (x, second, hz);
        return std::pair (std::hypot (part (x, second, hz * 2), part (x, second, hz * 4)) / note, std::hypot (part (x, second, hz * 3), part (x, second, hz * 5)) / note);
    };
    const auto all = [] (std::pair<double, double> p) { return std::hypot (p.first, p.second); };
    const auto isSame = [] (const std::vector<float>& x, const std::function<float (int)>& wave)
    {
        for (size_t i = 0; i < x.size(); ++i) if (std::abs (x[i] - wave ((int) i)) > 1.0e-6f) return false;
        return true;
    };

    // The compressor's characters
    auto comp = createCompressor();
    {
        auto older = comp->saveState();
        for (auto* id : { "character", "color", "lowcut" })
            for (auto* c : older->getChildIterator()) if (c->getStringAttribute ("id") == id) { older->removeChildElement (c, true); break; }
        comp->apply ({ { "character", 3 }, { "color", 1 }, { "lowcut", 200 } });
        comp->loadState (*older);
        check (comp->param ("character").text() == "Clean" && comp->param ("lowcut").text() == "Off", "an older save stays clean, and hears the lows");
        comp->apply ({ { "makeup", 0 }, { "color", 1 } });
        check (isSame (run (*comp, tone (300, 0.01), 0.5), tone (300, 0.01)), "clean, it leaves what is under the threshold exactly as it was, whatever Color says");
    }
    for (int k = 0; k < comp->param ("character").spec.steps; ++k)
    {
        const auto with = [&, k] (float color, double size)
        {
            comp->apply ({ { "character", (float) k }, { "color", color }, { "threshold", -24 }, { "ratio", 3 }, { "makeup", 0 } });
            return all (overtones (*comp, 1000, size));
        };
        const auto name = comp->param ("character").spec.toText ((float) k / (float) (comp->param ("character").spec.steps - 1));
        const auto none = with (0.0f, 0.3), half = with (0.5f, 0.3), full = with (1.0f, 0.3);
        const auto loud = juce::Decibels::gainToDecibels (rms (run (*comp, tone (1000, 0.5), 1.0), second / 2, second) / (0.5 * std::sqrt (0.5)));
        std::cout << name << ": overtones " << 100 * none << " %, " << 100 * half << " %, " << 100 * full << " %, turns a loud tone down by " << -loud << " dB" << std::endl;
        check (loud < -5.0 && loud > -16.0, name + " turns loud sounds down: " + juce::String (loud));
        check (none < 0.002, name + " adds nothing without Color: " + juce::String (none, 5));
        if (k == 0) check (full < 0.002, "and clean never does");
        else        check (half > 0.0005 && half < 0.03 && full > 1.5 * half && full < 0.08, name + " colors a little: " + juce::String (half, 5) + " to " + juce::String (full, 5));
    }
    const auto turnedDown = [&] (float cut, double hz)
    {
        comp->apply ({ { "character", 1 }, { "color", 0 }, { "threshold", -30 }, { "ratio", 4 }, { "makeup", 0 }, { "lowcut", cut } });
        return juce::Decibels::gainToDecibels (rms (run (*comp, tone (hz, 0.4), 1.0), second / 2, second) / (0.4 * std::sqrt (0.5)));
    };
    check (turnedDown (300, 50) > turnedDown (20, 50) + 8.0, "ignoring the lows, a deep note isn't turned down");
    check (std::abs (turnedDown (300, 2000) - turnedDown (20, 2000)) < 0.5, "and a high one as before");
    {
        // After something long it lets go slowly, after something short quickly
        const auto after = [&] (int length)
        {
            comp->apply ({ { "character", 1 }, { "color", 0 }, { "threshold", -30 }, { "ratio", 4 }, { "makeup", 0 }, { "attack", 1 }, { "release", 100 } });
            const auto end = 2 * second;
            const auto x = run (*comp, [&] (int i) { return tone (500, i >= end - length && i < end ? 0.5 : 0.005) (i); }, 3.0);
            return rms (x, end + 19200, end + 24000) / (0.005 * std::sqrt (0.5));
        };
        const auto briefly = after (2400), lengthily = after (second * 3 / 2);
        check (briefly > 0.85 && lengthily < 0.8 * briefly, "glue lets go by itself: " + juce::String (briefly) + " after a short peak, " + juce::String (lengthily) + " after a long one");
    }

    // The color by itself
    auto color = createAnalogColor();
    enum { tube, transformer, console, exciter };
    const auto kind = [&] (int k, float amount) -> Module& { color->apply ({ { "kind", (float) k }, { "amount", amount } }); return *color; };
    check (isSame (run (kind (tube, 0.0f), tone (300, 0.5), 0.5), tone (300, 0.5)), "with no amount, nothing changes");
    color->apply ({ { "amount", 1 }, { "body", 6 }, { "mix", 0 } });
    check (isSame (run (*color, tone (300, 0.5), 0.5), tone (300, 0.5)), "nor with no mix");
    for (int k = 0; k < 4; ++k)
    {
        const auto hz = k == transformer ? 80.0 : k == exciter ? 5000.0 : 1000.0, size = k == exciter ? 0.05 : 0.3;
        const auto some = all (overtones (kind (k, 0.4f), hz, size)), most = all (overtones (kind (k, 1.0f), hz, size));
        std::cout << color->param ("kind").text() << ": overtones " << 100 * some << " %, all the way up " << 100 * most << " %" << std::endl;
        check (some > 0.01 && some < 0.3, color->param ("kind").text() + " is a touch: " + juce::String (some, 5));
        check (most > 1.6 * some && most < 1.2, "and more of it is more: " + juce::String (most, 5));
        const auto change = juce::Decibels::gainToDecibels (rms (run (kind (k, 0.4f), tone (hz, size), 1.0), second / 2, second) / (size * std::sqrt (0.5)));
        check (std::abs (change) < 0.5, "it is as loud as before: " + juce::String (change) + " dB");
    }
    const auto ofTube = overtones (kind (tube, 0.5f), 1000, 0.3), ofConsole = overtones (kind (console, 0.5f), 1000, 0.3);
    check (ofTube.first > 2.0 * ofTube.second && ofConsole.second > 10.0 * ofConsole.first, "a tube adds the octaves, a console the odd overtones");
    check (all (overtones (kind (transformer, 0.5f), 60, 0.3)) > 3.0 * all (overtones (kind (transformer, 0.5f), 2000, 0.3)), "a transformer is about the lows");
    check (all (overtones (kind (exciter, 0.5f), 5000, 0.05)) > 10.0 * all (overtones (kind (exciter, 0.5f), 200, 0.05)), "and an exciter about the highs");

    // All the way up it can't be missed on a real sound, and it does as much for a soft one: what is left when the sound itself is taken out
    const auto heardOn = [&] (int k, float amount, double size)
    {
        const auto wave = [size] (int i)
        {
            const auto t = (double) (i % 24000) / 48000.0;
            double x = 0;
            for (double hz : { 130.8, 261.6, 329.6, 392.0 }) for (int h = 1; h < 9; ++h) x += std::sin (juce::MathConstants<double>::twoPi * hz * h * t) / (h * h);
            return (float) (size * x * std::exp (-3.0 * t) * juce::jmin (1.0, t * 500.0));
        };
        const auto y = run (kind (k, amount), wave, 3.0);
        double xy = 0, xx = 0, yy = 0;
        for (int i = second; i < 3 * second; ++i) { const double x = wave (i), z = y[(size_t) i]; xy += x * z; xx += x * x; yy += z * z; }
        return 10.0 * std::log10 (juce::jmax (1.0e-12, (yy - xy * xy / xx) / yy));
    };
    for (int k = 0; k < 4; ++k)
    {
        const auto full = heardOn (k, 1.0f, 0.2), soft = heardOn (k, 1.0f, 0.04), usual = heardOn (k, 0.4f, 0.2);
        std::cout << color->param ("kind").text() << " on a chord: " << full << " dB, softly " << soft << " dB, by itself " << usual << " dB" << std::endl;
        check (full > -20.0, color->param ("kind").text() + " is plain to hear all the way up: " + juce::String (full) + " dB");
        check (std::abs (full - soft) < 8.0, "and for a soft sound too: " + juce::String (soft) + " dB");
        check (usual < full - 4.0 && usual > -40.0, "but not until it is asked for: " + juce::String (usual) + " dB");
    }

    // Every preset is about as loud as the sound was: a chord that dies away, twice a second
    const auto chord = [] (int i)
    {
        const auto t = (double) (i % 24000) / 48000.0;
        double x = 0;
        for (double hz : { 110.0, 220.0, 277.2, 329.6 }) for (int h = 1; h < 8; ++h) x += std::sin (juce::MathConstants<double>::twoPi * hz * h * t) / h;
        return (float) (0.12 * x * std::exp (-5.0 * t) * juce::jmin (1.0, t * 500.0));
    };
    std::vector<float> plain;
    for (int i = 0; i < 3 * second; ++i) plain.push_back (chord (i));
    for (auto* m : { comp.get(), color.get() })
    {
        check (m->factoryPresets().size() >= 6, m->info.id + " has ready-made presets");
        for (const auto& p : m->factoryPresets())
        {
            m->applyPreset (p);
            const auto x = run (*m, chord, 3.0);
            const auto change = juce::Decibels::gainToDecibels (rms (x, second, 3 * second) / rms (plain, second, 3 * second));
            float peak = 0; for (auto v : x) peak = juce::jmax (peak, std::abs (v));
            std::cout << p.name << ": " << change << " dB, peak " << peak << std::endl;
            check (std::isfinite (change) && std::abs (change) < 1.5 && peak < 1.5f, p.name + " is about as loud as the sound was: " + juce::String (change) + " dB");
        }

        // Every control may be moved while playing, the kinds too
        const auto steps = [&] (bool turning)
        {
            for (auto* p : m->params()) p->reset();
            m->prepare (48000, 64);
            juce::Random rnd (4);
            juce::AudioBuffer<float> b (2, 64); juce::MidiBuffer none;
            float before = 0, step = 0;
            for (int k = 0; k < 3000; ++k)
            {
                for (int i = 0; i < 64; ++i) { const auto x = tone (150, 0.3) (k * 64 + i); b.setSample (0, i, x); b.setSample (1, i, x); }
                if (turning && k % 60 == 0 && k > 0) for (auto* p : m->params()) if (p->spec.id != "makeup" && p->spec.id != "level" && p->spec.id != "body") p->set (rnd.nextFloat());
                m->process (b, none);
                for (int i = 0; i < 64; ++i) { if (k > 100) step = juce::jmax (step, std::abs (b.getSample (0, i) - before)); before = b.getSample (0, i); }
            }
            return step;
        };
        const auto calm = steps (false), busy = steps (true);
        std::cout << m->info.id << ": largest sample step steady " << calm << ", while turning everything " << busy << std::endl;
        check (busy < 0.06f, m->info.id + " is click-free");
    }
}

EK_TEST ("distortion models")
{
    const auto run = [] (Module& m, double hz, double size, double seconds = 0.6)
    {
        m.enabled = true;
        m.prepare (48000, 64);
        std::vector<float> left, right;
        juce::AudioBuffer<float> b (2, 64); juce::MidiBuffer none;
        for (int k = 0; k < juce::roundToInt (seconds * 750); ++k)
        {
            for (int i = 0; i < 64; ++i)
            {
                const auto x = (float) (size * std::sin (juce::MathConstants<double>::twoPi * hz * (k * 64 + i) / 48000.0));
                b.setSample (0, i, x); b.setSample (1, i, x);
            }
            m.process (b, none);
            left.insert (left.end(), b.getReadPointer (0), b.getReadPointer (0) + 64);
            right.insert (right.end(), b.getReadPointer (1), b.getReadPointer (1) + 64);
        }
        return std::pair (left, right);
    };
    const auto rms = [] (const std::vector<float>& x, double from, double to)
    {
        double s = 0; const auto a = (size_t) (from * 48000), b = juce::jmin (x.size(), (size_t) (to * 48000));
        for (auto i = a; i < b; ++i) s += x[i] * x[i];
        return std::sqrt (s / (double) (b - a));
    };

    auto d = createDrive();
    check (d->info.id == "drive" && d->info.name == "Distortion", "is called Distortion, and saved as it always was");
    check (d->param ("model").choiceIndex() == 0 && d->param ("model").text() == "Tube", "tube by default, as before");
    {
        // A save from before the models has none, and must stay a tube
        auto older = d->saveState();
        older->removeAttribute ("model");
        for (auto* c : older->getChildIterator()) if (c->getStringAttribute ("id") == "model") { older->removeChildElement (c, true); break; }
        d->param ("model").set (1.0f);
        d->loadState (*older);
        check (d->param ("model").choiceIndex() == 0, "an older save stays a tube");
    }
    std::vector<std::vector<float>> outputs;
    const auto models = d->param ("model").spec.steps;
    for (int k = 0; k < models; ++k)
    {
        d->apply ({ { "model", (float) k }, { "amount", 20 } });
        const auto [l, r] = run (*d, 220, 0.5);
        const auto level = rms (l, 0.3, 0.6);
        const auto peak = *std::max_element (l.begin(), l.end(), [] (float a, float b) { return std::abs (a) < std::abs (b); });
        check (std::isfinite (level) && level > 0.05 && level < 1.5 && std::abs (peak) < 3.0f && l == r,
               d->param ("model").text() + " plays at a sensible level: " + juce::String (level));
        outputs.push_back (l);
    }
    for (int a = 0; a < models; ++a)
        for (int b = a + 1; b < models; ++b)
        {
            float most = 0;
            for (size_t i = 24000; i < outputs[(size_t) a].size(); ++i) most = juce::jmax (most, std::abs (outputs[(size_t) a][i] - outputs[(size_t) b][i]));
            check (most > 0.02f, "model " + juce::String (a) + " and " + juce::String (b) + " sound different");
        }
    // Each model goes through zero when nothing is played, whatever the asymmetry
    for (int k = 0; k < models; ++k)
        for (float bias : { 0.0f, 0.5f, 1.0f })
            check (std::abs (distortionShape (k, 0.0f, 4.0f, bias)) < 1.0e-5f, "model " + juce::String (k) + " is silent in silence");

    // Changing the model while playing is crossfaded
    d->apply ({ { "amount", 24 } });
    d->prepare (48000, 64);
    juce::AudioBuffer<float> b (2, 64); juce::MidiBuffer none;
    float before = 0, step = 0;
    for (int k = 0; k < 1500; ++k)
    {
        for (int i = 0; i < 64; ++i) { const auto x = 0.3f * std::sin (juce::MathConstants<float>::twoPi * 110.0f * (float) (k * 64 + i) / 48000.0f); b.setSample (0, i, x); b.setSample (1, i, x); }
        if (k % 100 == 50) d->param ("model").set ((float) ((k / 100) % models) / (float) (models - 1));
        d->process (b, none);
        for (int i = 0; i < 64; ++i) { if (k > 20) step = juce::jmax (step, std::abs (b.getSample (0, i) - before)); before = b.getSample (0, i); }
    }
    check (step < 0.25f, "changing the model doesn't click: " + juce::String (step));
    check (d->factoryPresets().size() >= 6, "has ready-made presets");
    for (const auto& p : d->factoryPresets()) { d->apply (p.settings); check (std::isfinite (rms (run (*d, 330, 0.3).first, 0.3, 0.6)), p.name + " plays"); }
}

EK_TEST ("reverb controls")
{
    const auto impulse = [] (Module& m, double seconds, int clickAt = 0)
    {
        m.enabled = true;
        m.prepare (48000, 64);
        std::vector<float> left, right;
        juce::AudioBuffer<float> b (2, 64); juce::MidiBuffer none;
        for (int k = 0; k < juce::roundToInt (seconds * 750); ++k)
        {
            b.clear();
            if (k == clickAt) { b.setSample (0, 0, 1.0f); b.setSample (1, 0, 1.0f); }
            m.process (b, none);
            left.insert (left.end(), b.getReadPointer (0), b.getReadPointer (0) + 64);
            right.insert (right.end(), b.getReadPointer (1), b.getReadPointer (1) + 64);
        }
        return std::pair (left, right);
    };
    const auto energy = [] (const std::vector<float>& x, double from, double to)
    {
        double s = 0; const auto a = (size_t) (from * 48000), b = juce::jmin (x.size(), (size_t) (to * 48000));
        for (auto i = a; i < b; ++i) s += x[i] * x[i];
        return s;
    };
    const auto firstSound = [] (const std::vector<float>& x, size_t after)
    {
        for (size_t i = after; i < x.size(); ++i) if (std::abs (x[i]) > 1.0e-4f) return (double) i / 48000.0;
        return 99.0;
    };
    /** How much of the sound is above 4 kHz, by a crude difference filter. */
    const auto brightness = [] (const std::vector<float>& x)
    {
        double all = 0, high = 0;
        for (size_t i = 1; i < x.size(); ++i) { all += x[i] * x[i]; const auto dx = x[i] - x[i - 1]; high += dx * dx; }
        return high / juce::jmax (1.0e-12, all);
    };

    auto rv = createReverb();
    rv->apply ({ { "mix", 1.0f }, { "predelay", 0 } });
    const auto plain = impulse (*rv, 1.5).first;
    for (auto* id : { "type", "highcut", "color", "bellGain", "width", "modulation", "early", "ducking", "follow" })
        check (rv->param (id).get() == rv->param (id).getDefaultValue(), juce::String ("starts where it changes nothing: ") + id);
    check (rv->param ("type").text() == "Hall", "a hall by default, as before");

    // The types differ
    std::vector<std::vector<float>> byType;
    for (int t = 0; t < 4; ++t) { rv->apply ({ { "mix", 1.0f }, { "predelay", 0 }, { "type", (float) t } }); byType.push_back (impulse (*rv, 1.5).first); }
    for (int a = 0; a < 4; ++a)
        for (int b = a + 1; b < 4; ++b)
        {
            double diff = 0; for (size_t i = 0; i < byType[0].size(); ++i) diff += std::abs (byType[(size_t) a][i] - byType[(size_t) b][i]);
            check (diff > 1.0, "types " + juce::String (a) + " and " + juce::String (b) + " sound different");
        }
    {
        // Two that start alike: a reverb's slow wobble carries on from one use to the next
        auto a = createReverb(), b = createReverb();
        a->apply ({ { "mix", 1.0f }, { "predelay", 0 } });
        b->apply ({ { "mix", 1.0f }, { "predelay", 0 }, { "type", 0 }, { "color", 0 }, { "width", 100 }, { "early", 0 }, { "ducking", 0 } });
        check (impulse (*a, 1.5).first == impulse (*b, 1.5).first, "the hall is the reverb it always was");
    }

    // Low-pass and color darken it; a raised bell adds
    rv->apply ({ { "mix", 1.0f }, { "predelay", 0 }, { "highcut", 1500 } });
    check (brightness (impulse (*rv, 1.5).first) < 0.5 * brightness (plain), "the low-pass darkens it");
    rv->apply ({ { "mix", 1.0f }, { "predelay", 0 }, { "color", -100 } });
    const auto dark = brightness (impulse (*rv, 1.5).first);
    rv->apply ({ { "mix", 1.0f }, { "predelay", 0 }, { "color", 100 } });
    const auto bright = brightness (impulse (*rv, 1.5).first);
    check (dark < brightness (plain) && bright > brightness (plain), "color goes from dark to bright: " + juce::String (dark) + " " + juce::String (bright));
    rv->apply ({ { "mix", 1.0f }, { "predelay", 0 }, { "bellGain", 12 } });
    check (energy (impulse (*rv, 1.5).first, 0, 1.5) > 1.3 * energy (plain, 0, 1.5), "a raised bell makes it louder");

    // Width
    rv->apply ({ { "mix", 1.0f }, { "predelay", 0 }, { "width", 0 } });
    const auto [ml, mr] = impulse (*rv, 1.0);
    float apart = 0; for (size_t i = 0; i < ml.size(); ++i) apart = juce::jmax (apart, std::abs (ml[i] - mr[i]));
    check (apart < 1.0e-5f, "no width is mono");

    // Early reflections come before the tail
    rv->apply ({ { "mix", 1.0f }, { "predelay", 0 }, { "early", 1.0f }, { "size", 0.5f } });
    const auto early = impulse (*rv, 1.0).first;
    check (energy (early, 0, 0.03) > 2.0 * energy (plain, 0, 0.03), "early reflections arrive early");

    // Pre-delay at the song's tempo: a sixteenth at 120 bpm is 125 ms
    const auto soonest = firstSound (plain, 0);
    rv->apply ({ { "mix", 1.0f }, { "follow", 3 } });
    rv->clock.tempo = 120.0;
    const auto late = firstSound (impulse (*rv, 1.0).first, 0) - soonest;
    check (late > 0.12 && late < 0.13, "pre-delay follows the tempo: " + juce::String (late));

    // Ducking: quieter while playing, back once it stops
    const auto withNotes = [&] (float duck)
    {
        rv->apply ({ { "mix", 1.0f }, { "predelay", 0 }, { "ducking", duck } });
        rv->enabled = true;
        rv->prepare (48000, 64);
        std::vector<float> out;
        juce::AudioBuffer<float> b (2, 64); juce::MidiBuffer none;
        for (int k = 0; k < 1500; ++k) // a note for a second, then silence
        {
            for (int i = 0; i < 64; ++i) { const auto x = k < 750 ? 0.3f * std::sin (juce::MathConstants<float>::twoPi * 440.0f * (float) (k * 64 + i) / 48000.0f) : 0.0f; b.setSample (0, i, x); b.setSample (1, i, x); }
            rv->process (b, none);
            out.insert (out.end(), b.getReadPointer (0), b.getReadPointer (0) + 64);
        }
        return out;
    };
    const auto open = withNotes (0.0f), ducked = withNotes (1.0f);
    check (energy (ducked, 0.5, 1.0) < 0.1 * energy (open, 0.5, 1.0), "ducks while playing");
    check (energy (ducked, 1.6, 2.0) > 0.5 * energy (open, 1.6, 2.0), "and swells back after");

    // Moving every control while it plays stays stable
    for (const auto& p : rv->factoryPresets())
    {
        rv->apply (p.settings);
        const auto r = impulse (*rv, 1.0).first;
        check (std::all_of (r.begin(), r.end(), [] (float x) { return std::isfinite (x) && std::abs (x) < 4.0f; }), p.name + " plays");
    }
}

EK_TEST ("the dry sound gets through the effects")
{
    // With the last effect's mix at 0%, or that effect off, a sound is as loud as with no effects at all
    const auto place = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("easykeys-dry-sounds" + juce::Uuid().toString());
    place.deleteRecursively();
    PatchLibrary lib (place);
    int tried = 0;
    for (int i = 0; i < (int) lib.entries().size() && tried < 12; i += 37)
    {
        Chain c;
        if (lib.entries()[(size_t) i].instrument == PatchLibrary::vocoderName || lib.groupOf (lib.entries()[(size_t) i].instrument) == "Samplers") continue; // silent until someone speaks, and without its recordings
        if (! lib.load (i, c) || c.numEffects() == 0) continue;
        ++tried;
        const auto name = lib.entries()[(size_t) i].name;
        auto& last = c.effectAt (c.numEffects() - 1);
        // Several times over, as oscillators that start anywhere can make one time twice as loud as the next
        const auto level = [&] { auto sum = 0.0f; for (int k = 0; k < 8; ++k) sum += render (c, 0.5, 0.6).rms; return sum / 8.0f; };
        std::vector<bool> was;
        for (int k = 0; k < c.numEffects(); ++k) was.push_back (c.effectAt (k).enabled.load());
        effectsOff (c);
        const auto none = level();
        for (int k = 0; k < c.numEffects(); ++k) c.effectAt (k).enabled = was[(size_t) k];
        for (int k = 0; k + 1 < c.numEffects(); ++k) c.effectAt (k).enabled = false;
        last.enabled = false;
        const auto off = level();
        check (off > 0.5f * none, name + ": the last effect (" + last.info.id + ") switched off: " + juce::String (off) + " against " + juce::String (none));
        if (auto* mix = last.findParam ("mix"))
        {
            last.enabled = true;
            mix->set (0.0f);
            const auto dry = level();
            check (dry > 0.5f * none, name + ": the last effect (" + last.info.id + ") at mix 0%: " + juce::String (dry) + " against " + juce::String (none));
        }
    }
    check (tried > 3, "sounds with effects were tried: " + juce::String (tried));

    // And through a whole song, as it is played, with the last effect switched and turned as the screen does
    int songs = 0;
    for (int i = 0; i < (int) lib.entries().size(); i += 97)
    {
        Song song;
        song.prepare (48000, 256);
        auto& part = *song.current().keysplit.parts()[0];
        if (lib.entries()[(size_t) i].instrument == PatchLibrary::vocoderName || lib.groupOf (lib.entries()[(size_t) i].instrument) == "Samplers") continue; // silent until someone speaks, and without its recordings
        if (! lib.load (i, part.chain) || part.chain.numEffects() == 0) continue;
        const auto name = lib.entries()[(size_t) i].name;
        juce::AudioBuffer<float> out (2, 256);
        const auto level = [&]
        {
            juce::MidiBuffer m;
            for (int n : { 48, 60, 64, 67 }) m.addEvent (juce::MidiMessage::noteOn (1, n, 0.8f), 0);
            double sum = 0;
            for (int b = 0; b < 120; ++b)
            {
                song.render (out, m); m.clear();
                if (b > 4) sum += out.getRMSLevel (0, 0, 256); // from the start, or a short pluck would be only its reverb
            }
            for (int n : { 48, 60, 64, 67 }) m.addEvent (juce::MidiMessage::noteOff (1, n), 0);
            for (int b = 0; b < 400; ++b) { song.render (out, m); m.clear(); }
            song.sync();
            return (float) (sum / 115.0);
        };
        auto& last = part.chain.effectAt (part.chain.numEffects() - 1);
        last.enabled = true;
        { juce::MidiBuffer none; for (int b = 0; b < 100; ++b) song.render (out, none); song.sync(); } // done switching to the sound
        const auto on = level();
        last.enabled = false;
        const auto off = level();
        ++songs;
        check (off > 0.1f * on, name + " in a song: the last effect (" + last.info.id + ") off: " + juce::String (off) + " against " + juce::String (on));
        if (auto* mix = last.findParam ("mix"))
        {
            last.enabled = true;
            mix->set (0.0f);
            const auto dry = level();
            check (dry > 0.1f * on, name + " in a song: the last effect (" + last.info.id + ") at mix 0%: " + juce::String (dry) + " against " + juce::String (on));
        }
    }
    check (songs > 3, "songs with effects were tried: " + juce::String (songs));
    place.deleteRecursively();
}

EK_TEST ("convolution reverb")
{
    using CR = ConvolutionReverb;
    const auto& types = Chain::effectTypes();
    check (std::any_of (types.begin(), types.end(), [] (const ModuleInfo& t) { return t.id == "convolution" && t.name == "Reverb (Convolution)"; }), "it is among the effects");

    // Its own spaces
    const auto lengthOf = [] (int space, float length = 1.0f) { return CR::makeSpace (space, 48000.0, length).getNumSamples(); };
    check (lengthOf (0) < lengthOf (1) && lengthOf (1) < lengthOf (3) && lengthOf (3) < lengthOf (4), "rooms are shorter than halls, and a cathedral longest");
    check (lengthOf (4) <= 8 * 48000, "and none is very long");
    check (lengthOf (3, 0.5f) < lengthOf (3) * 0.6, "Length shortens it");
    for (int space = 0; space < CR::ownSpace(); ++space)
    {
        const auto a = CR::makeSpace (space, 48000.0), b = CR::makeSpace (space, 48000.0);
        bool same = true, finite = true; double left = 0, apart = 0, early = 0, late = 0;
        const auto n = a.getNumSamples();
        for (int i = 0; i < n; ++i)
        {
            const auto l = a.getSample (0, i), r = a.getSample (1, i);
            same = same && l == b.getSample (0, i);
            finite = finite && std::isfinite (l) && std::isfinite (r);
            left += l * l; apart += (l - r) * (l - r);
            (i < n / 4 ? early : late) += l * l;
        }
        const auto name = CR::spaces()[space];
        check (same && finite && left > 0.0, name + " is made the same every time");
        check (apart > 0.2 * left, name + " differs from side to side");
        check (late < early, name + " dies away");
        check (a.getMagnitude (0, n - 32, 32) < 0.01f * a.getMagnitude (0, 0, n), name + " ends quietly, not with a click");
    }

    // The recordings that come with it
    check (CR::spaces().size() > CR::ownSpace() + 1 && ! CR::isRecorded (CR::ownSpace()) && ! CR::isRecorded (0), "it comes with recorded spaces, after your own file");
    for (int space = CR::ownSpace() + 1; space < CR::spaces().size(); ++space)
    {
        const auto name = CR::spaces()[space];
        double rate = 0.0;
        const auto a = CR::recordedSpace (space, rate);
        const auto n = a.getNumSamples();
        check (a.getNumChannels() == 2 && n > (int) rate && rate >= 44100.0 && n < 11 * (int) rate, name + " is read, in stereo, a few seconds long");
        if (n == 0) continue;
        bool finite = true; double left = 0, apart = 0, early = 0, late = 0;
        for (int i = 0; i < n; ++i)
        {
            const auto l = a.getSample (0, i), r = a.getSample (1, i);
            finite = finite && std::isfinite (l) && std::isfinite (r);
            left += l * l; apart += (l - r) * (l - r);
            (i < n / 4 ? early : late) += l * l;
        }
        check (finite && left > 0.0 && apart > 0.05 * left, name + " is heard, and differs from side to side");
        check (late < early, name + " dies away");
        check (a.getMagnitude (0, n - 32, 32) < 0.01f * a.getMagnitude (0, 0, n), name + " ends quietly, not with a click");
        double again = 0.0;
        check (CR::recordedSpace (space, again, 0.5f).getNumSamples() < n * 0.6 && again == rate, name + " is shortened by Length");
    }
    {
        double rate = 0.0;
        check (CR::recordedSpace (0, rate).getNumSamples() == 0 && CR::recordedSpace (CR::ownSpace(), rate).getNumSamples() == 0, "no other space is a recording");
    }

    // Played
    const auto play = [] (Module& m, double seconds, bool click = true)
    {
        std::vector<float> left, right;
        juce::AudioBuffer<float> b (2, 64); juce::MidiBuffer none;
        for (int k = 0; k < juce::roundToInt (seconds * 750); ++k)
        {
            b.clear();
            if (k == 0 && click) { b.setSample (0, 0, 1.0f); b.setSample (1, 0, 1.0f); }
            m.process (b, none);
            left.insert (left.end(), b.getReadPointer (0), b.getReadPointer (0) + 64);
            right.insert (right.end(), b.getReadPointer (1), b.getReadPointer (1) + 64);
        }
        return std::pair (left, right);
    };
    // A space is made ready on another thread; until it is heard there is only the dry sound
    const auto ready = [&] (CR& m, int length)
    {
        return waitFor ([&] { play (m, 0.01, false); return m.heardLength() == length; }, 10000);
    };
    const auto energy = [] (const std::vector<float>& x, double from, double to)
    {
        double s = 0; const auto a = (size_t) (from * 48000), b = juce::jmin (x.size(), (size_t) (to * 48000));
        for (auto i = a; i < b; ++i) s += x[i] * x[i];
        return s;
    };
    const auto firstSound = [] (const std::vector<float>& x)
    {
        for (size_t i = 0; i < x.size(); ++i) if (std::abs (x[i]) > 1.0e-4f) return (double) i / 48000.0;
        return 99.0;
    };

    auto made = createConvolution();
    auto& cr = dynamic_cast<CR&> (*made);
    cr.enabled = true;
    cr.prepare (48000, 64);
    check (cr.param ("space").text() == "Concert Hall" && cr.status().isEmpty() && cr.remedy() == Module::Remedy::none, "a concert hall to begin with");
    check (ready (cr, lengthOf (3)), "which is soon heard: " + juce::String (cr.heardLength()));
    cr.apply ({ { "mix", 1.0f } });
    cr.reset();
    auto [hl, hr] = play (cr, 3.0);
    check (energy (hl, 0.0, 0.5) > 1.0e-3 && energy (hl, 2.0, 3.0) < 0.1 * energy (hl, 0.0, 0.5), "it rings and dies away: " + juce::String (energy (hl, 0.0, 0.5)));
    check (energy (hl, 0.0, 3.0) != energy (hr, 0.0, 3.0), "differently on each side");
    cr.apply ({ { "mix", 0.0f } });
    play (cr, 0.1, false); // as it fades
    cr.reset();
    {
        const auto dry = play (cr, 0.1).first;
        check (dry[0] == 1.0f && energy (dry, 0.0, 0.1) == 1.0, "none of it with the mix down");
    }

    cr.apply ({ { "space", 0 }, { "mix", 1.0f } });
    check (waitFor ([&] { play (cr, 0.01, false); return cr.heardLength() == lengthOf (0); }, 10000), "another space is made when it is chosen");
    cr.reset();
    const auto room = play (cr, 1.0).first;
    check (energy (room, 0.5, 1.0) < 0.01 * energy (room, 0.0, 0.5), "a small room is short");

    cr.apply ({ { "space", 3 }, { "mix", 1.0f }, { "predelay", 100.0f } });
    ready (cr, lengthOf (3));
    cr.reset();
    check (std::abs (firstSound (play (cr, 0.5).first) - 0.1) < 0.02, "pre-delay holds it back");
    cr.apply ({ { "space", 3 }, { "mix", 1.0f }, { "width", 0.0f } });
    cr.reset();
    {
        auto [l, r] = play (cr, 1.0);
        check (l == r, "no width is the middle only");
    }
    cr.apply ({ { "space", 3 }, { "mix", 1.0f }, { "highcut", 1500.0f } });
    cr.reset();
    {
        const auto dark = play (cr, 1.0).first;
        cr.apply ({ { "space", 3 }, { "mix", 1.0f } });
        cr.reset();
        const auto bright = play (cr, 1.0).first;
        double d = 0, b = 0;
        for (size_t i = 1; i < dark.size(); ++i) { d += std::pow (dark[i] - dark[i - 1], 2); b += std::pow (bright[i] - bright[i - 1], 2); }
        check (d / energy (dark, 0, 1) < 0.5 * b / energy (bright, 0, 1), "the low-pass darkens it");
    }

    // One's own
    const auto place = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("easykeys-test-spaces" + juce::Uuid().toString());
    place.deleteRecursively();
    SampleStore::onlyIn = place;
    cr.apply ({ { "space", (float) CR::ownSpace() }, { "mix", 1.0f } });
    check (cr.remedy() == Module::Remedy::chooseImpulse && cr.status().contains ("Choose"), "one's own asks for a file");
    check (waitFor ([&] { cr.reset(); return energy (play (cr, 0.1).first, 0.05, 0.1) < 1.0e-12; }), "and is silent until then");
    {
        // A short echo, as a mono file: a click, then another 50 ms later
        const auto wav = place.getChildFile ("Echo.wav");
        place.createDirectory();
        juce::AudioBuffer<float> b (1, 24000);
        b.clear();
        b.setSample (0, 0, 0.9f); b.setSample (0, 2400, 0.5f);
        {
            std::unique_ptr<juce::OutputStream> out = wav.createOutputStream();
            auto w = juce::WavAudioFormat().createWriterFor (out, juce::AudioFormatWriterOptions{}.withSampleRate (48000).withNumChannels (1).withBitsPerSample (24));
            check (w != nullptr && w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples()), "a file of a space");
        }
        juce::String name;
        check (SampleStore::import (wav, name, [] { return false; }).wasOk() && name.startsWith ("Echo-"), "is copied among one's recordings: " + name);
        cr.setOwn (name);
        check (cr.own() == name && cr.status().contains ("Echo") && cr.remedy() == Module::Remedy::chooseImpulse, "which says what it plays, and offers another");
        check (ready (cr, 24000), "and plays it: " + juce::String (cr.heardLength()));
        cr.reset();
        const auto [l, r] = play (cr, 0.2);
        const auto at = [&] (size_t i) { return std::abs (l[i]); };
        check (at (0) > 0.1f && at (2400) > 0.05f && at (1200) < 0.01f && l == r, "as it is: " + juce::String (at (0)) + ", " + juce::String (at (2400)));

        const auto saved = cr.saveState();
        auto again = createConvolution();
        again->prepare (48000, 64);
        again->loadState (*saved);
        check (dynamic_cast<CR&> (*again).own() == name && again->param ("space").choiceIndex() == CR::ownSpace(), "it is kept with the sound");
        juce::XmlElement song ("Song");
        song.addChildElement (new juce::XmlElement (*saved));
        SongPack::Uses uses;
        uses.add (song);
        check (uses.recordings.contains (name), "and goes with a song to another computer");

        again->loadState (*createConvolution()->saveState());
        check (dynamic_cast<CR&> (*again).own().isEmpty(), "a sound without one has none");
        cr.setOwn ("Gone-123456789abc.flac");
        check (cr.status().contains ("missing"), "a file that has gone is said to be missing: " + cr.status());
        cr.setOwn ("../../elsewhere.flac");
        check (cr.status().contains ("missing"), "and a song can't point just anywhere");
    }
    SampleStore::onlyIn = juce::File();
    place.deleteRecursively();

    for (const auto& preset : cr.factoryPresets())
    {
        auto m = createConvolution();
        auto& c = dynamic_cast<CR&> (*m);
        c.prepare (48000, 256);
        m->apply (preset.settings);
        c.prepare (48000, 256);
        ready (c, lengthOf (m->param ("space").choiceIndex(), m->param ("length").natural()));
        juce::AudioBuffer<float> b (2, 256); juce::MidiBuffer none;
        float peak = 0; bool finite = true;
        for (int k = 0; k < 200; ++k)
        {
            for (int i = 0; i < 256; ++i) { const auto x = k < 40 ? 0.3f * std::sin (0.05f * (float) (k * 256 + i)) : 0.0f; b.setSample (0, i, x); b.setSample (1, i, x); }
            m->process (b, none);
            peak = juce::jmax (peak, b.getMagnitude (0, 256)); finite = finite && std::isfinite (b.getSample (0, 100));
        }
        check (finite && peak > 0.05f && peak < 1.5f, "the preset " + preset.name + " plays: " + juce::String (peak));
    }
}

EK_TEST ("no clicks from switching, moving or sweeping while playing")
{
    Chain c; effectsOff (c);
    c.synth().param ("FilterCutoff").set (0.35f); // dark, so that any click stands out
    const auto calm = render (c, 2.0, 2.0).maxStep;
    const auto toggled = render (c, 2.0, 2.0, 48000, 256, { 48, 60, 64, 67 }, [&] (int b)
    {
        if (b % 20 == 0) effect (c, "chorus").enabled = (b / 20) % 2 == 0;
        if (b % 33 == 0) effect (c, "reverb").enabled = (b / 33) % 2 == 0;
        if (b % 50 == 49) c.moveEffect (2, 4);
    }).maxStep;
    std::cout << "largest sample step: steady " << calm << ", while switching " << toggled << std::endl;
    check (toggled < calm * 2.0f, "switching effects is click-free");
}

EK_TEST ("effects that follow the tempo")
{
    constexpr int block = 256;
    const auto echoAt = [&] (Module& d, double tempo)
    {
        d.prepare (48000, block);
        d.clock.tempo = tempo;
        d.clock.beat = 0.0;
        d.prepare (48000, block); // the time starts where it is going, not gliding there
        juce::AudioBuffer<float> b (2, block);
        juce::MidiBuffer m;
        int loudestAt = -1; float loudest = 0.0f;
        for (int n = 0; n < 400; ++n)
        {
            b.clear();
            if (n == 0) { b.setSample (0, 0, 1.0f); b.setSample (1, 0, 1.0f); }
            d.process (b, m);
            for (int i = 0; i < block; ++i)
                if (const auto v = std::abs (b.getSample (0, i)) + std::abs (b.getSample (1, i)); n * block + i > 100 && v > loudest) { loudest = v; loudestAt = n * block + i; }
        }
        return loudestAt;
    };
    auto delay = createDelay();
    delay->apply ({ { "wobble", 0.0f }, { "pingpong", 0.0f } });
    check (std::abs (echoAt (*delay, 120.0) - 18000) < 30, "the delay keeps its own time while not following: " + juce::String (echoAt (*delay, 120.0)));
    delay->param ("follow").set (3.0f / 6.0f);
    check (delay->param ("follow").text() == "1/8" && std::abs (echoAt (*delay, 120.0) - 12000) < 30, "an eighth at 120 is 250 ms: " + juce::String (echoAt (*delay, 120.0)));
    check (std::abs (echoAt (*delay, 100.0) - 14400) < 30, "and follows the tempo: " + juce::String (echoAt (*delay, 100.0)));
    delay->param ("follow").set (2.0f / 6.0f);
    check (std::abs (echoAt (*delay, 40.0) - 72000) < 30, "but no longer than the delay can be: " + juce::String (echoAt (*delay, 40.0)));

    auto trem = createTremolo();
    trem->apply ({ { "depth", 1.0f } });
    trem->param ("follow").set (2.0f / 7.0f);
    check (trem->param ("follow").text() == "1/4", "the tremolo follows quarters");
    trem->prepare (48000, block);
    juce::AudioBuffer<float> b (2, block);
    juce::MidiBuffer m;
    std::vector<float> level;
    double beat = 0.0;
    float jump = 0.0f, last = -1.0f;
    for (int n = 0; n < 1500; ++n)
    {
        if (n == 900) beat = 0.37; // the backing track starting again, off the beat
        trem->clock.tempo = 120.0;
        trem->clock.beat = beat;
        for (int c = 0; c < 2; ++c) juce::FloatVectorOperations::fill (b.getWritePointer (c), 0.5f, block);
        trem->process (b, m);
        for (int i = 0; i < block; ++i)
        {
            const auto v = b.getSample (0, i);
            if (last >= 0.0f) jump = juce::jmax (jump, std::abs (v - last));
            last = v;
            if (i == 0) level.push_back (v);
        }
        beat += block * 2.0 / 48000.0;
    }
    // Each block starts 1/93.75 of a beat later. Look for the loudest points between blocks 300 and 700.
    std::vector<double> peaks;
    for (size_t i = 301; i + 1 < 700; ++i)
        if (level[i] > level[i - 1] && level[i] >= level[i + 1] && level[i] > 0.4f) peaks.push_back (std::fmod (i * block * 2.0 / 48000.0, 1.0));
    bool onTheBeat = peaks.size() >= 4;
    for (auto p : peaks) onTheBeat = onTheBeat && std::abs (p - 0.25) < 0.03; // its loudest is a quarter of the way through each beat
    check (onTheBeat, "the tremolo pulses with the beat: " + juce::String (peaks.size()) + (peaks.empty() ? juce::String() : " at " + juce::String (peaks[0], 3)));
    check (jump < 0.01f, "and moves to a new beat without a jump: " + juce::String (jump));
    peaks.clear();
    for (size_t i = 1201; i + 1 < level.size(); ++i)
        if (level[i] > level[i - 1] && level[i] >= level[i + 1] && level[i] > 0.4f) peaks.push_back (std::fmod ((double) (i - 900) * block * 2.0 / 48000.0 + 0.37, 1.0));
    onTheBeat = peaks.size() >= 3;
    for (auto p : peaks) onTheBeat = onTheBeat && std::abs (p - 0.25) < 0.03;
    check (onTheBeat, "but soon is on it: " + juce::String (peaks.size()) + (peaks.empty() ? juce::String() : " at " + juce::String (peaks[0], 3)));

    // A song tells them
    Song s;
    s.prepare (48000, block);
    s.tempo.set ((90.0f - 40.0f) / 200.0f);
    auto& chain = s.current().keysplit.parts()[0]->chain;
    auto* added = chain.addEffect ("delay", 0);
    juce::AudioBuffer<float> out (2, block);
    juce::MidiBuffer note;
    note.addEvent (juce::MidiMessage::noteOn (1, 60, 0.8f), 0);
    s.render (out, note);
    for (int n = 0; n < 50; ++n) s.render (out, {}); // the new order fades in first
    check (added != nullptr && added->clock.tempo == 90.0 && added->clock.beat > 0.0, "a song gives its tempo to the effects: "
           + juce::String (added == nullptr ? -1.0 : added->clock.tempo.load()) + " " + juce::String (added == nullptr ? -1.0 : added->clock.beat.load()) + " " + juce::String (chain.numEffects()));
}

/** Runs an effect by itself over a signal, and gives back both sides. */
static std::array<std::vector<float>, 2> passThrough (Module& e, const std::vector<float>& in, double sr = 48000.0, std::function<void (int)> perBlock = {}, bool again = false)
{
    e.enabled = true;
    if (! again) { e.prepare (sr, 256); e.reset(); }
    std::array<std::vector<float>, 2> out;
    juce::AudioBuffer<float> b (2, 256);
    juce::MidiBuffer none;
    for (size_t at = 0; at + 256 <= in.size(); at += 256)
    {
        if (perBlock) perBlock ((int) (at / 256));
        for (int ch = 0; ch < 2; ++ch) std::copy (in.begin() + (long) at, in.begin() + (long) at + 256, b.getWritePointer (ch));
        e.processBlock (b, none);
        for (int ch = 0; ch < 2; ++ch) out[(size_t) ch].insert (out[(size_t) ch].end(), b.getReadPointer (ch), b.getReadPointer (ch) + 256);
    }
    return out;
}
static std::vector<float> sine (double hz, float level, double seconds, double sr = 48000.0)
{
    std::vector<float> v ((size_t) (seconds * sr));
    for (size_t i = 0; i < v.size(); ++i) v[i] = level * (float) std::sin (juce::MathConstants<double>::twoPi * hz * (double) i / sr);
    return v;
}
static double loudAt (const std::vector<float>& x, double hz, double from = 0.5, double sr = 48000.0, int n = 16384)
{
    std::complex<double> sum;
    for (int i = 0; i < n; ++i) sum += (0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * i / n)) * x[(size_t) (from * sr) + (size_t) i] * std::polar (1.0, -juce::MathConstants<double>::twoPi * hz * i / sr);
    return 4.0 * std::abs (sum) / n;
}
static float peakOf (const std::vector<float>& x, double from, double to, double sr = 48000.0)
{
    float p = 0; for (auto i = (size_t) (from * sr); i < juce::jmin (x.size(), (size_t) (to * sr)); ++i) p = juce::jmax (p, std::abs (x[i])); return p;
}

EK_TEST ("flanger, bit crusher and frequency shifter")
{
    {
        // Still, a flanger is a comb: with 1 ms of delay 500 Hz is gone and 1000 Hz is not
        const auto f = createFlanger();
        f->apply ({ { "depth", 0 }, { "delay", 1 }, { "feedback", 0 } });
        const auto gone = loudAt (passThrough (*f, sine (500, 0.3f, 1.2))[0], 500), kept = loudAt (passThrough (*f, sine (1000, 0.3f, 1.2))[0], 1000);
        check (gone < 0.03 * kept && kept > 0.2, "a flanger that stands still is a comb: " + juce::String (gone, 4) + ", " + juce::String (kept, 3));
        f->apply ({ { "depth", 1 }, { "rate", 1 }, { "feedback", 0 } });
        const auto x = passThrough (*f, sine (700, 0.3f, 2.2))[0];
        float least = 1, most = 0;
        for (double t = 0.2; t < 2.0; t += 0.02) { const auto p = peakOf (x, t, t + 0.02); least = juce::jmin (least, p); most = juce::jmax (most, p); }
        check (least < 0.4f * most, "and sweeps when it moves");
        f->apply ({ { "zero", 1 }, { "depth", 0 }, { "feedback", 0 }, { "delay", 3 } });
        const auto same = passThrough (*f, sine (700, 0.3f, 1.2))[0];
        check (std::abs (loudAt (same, 700) - 0.3 * 1.35) < 0.03, "through zero, both are together in the middle: " + juce::String (loudAt (same, 700), 3));
    }
    {
        const auto c = createCrusher();
        c->apply ({ { "bits", 3 }, { "speed", 48000 } });
        std::set<int> steps;
        const auto crushed = passThrough (*c, sine (110, 0.99f, 0.5));
        for (auto v : crushed[0]) steps.insert ((int) std::lround (v * 1000));
        check (steps.size() >= 7 && steps.size() <= 9, "three bits are at most nine steps: " + juce::String ((int) steps.size()));
        c->apply ({ { "bits", 16 }, { "speed", 4000 } });
        const auto x = passThrough (*c, sine (300, 0.5f, 1.2))[0];
        int changes = 0; for (size_t i = 24001; i < 48000; ++i) changes += std::abs (x[i] - x[i - 1]) > 1.0e-5f; // not what rounding does
        check (std::abs (changes - 2000) < 30, "4 kHz is four thousand samples a second: " + juce::String (2 * changes));
        check (loudAt (x, 3700) > 0.02, "and folds back what is above its half");
        c->apply ({ { "bits", 16 }, { "speed", 48000 }, { "mix", 1 } });
        const auto plain = sine (440, 0.5f, 0.5); const auto y = passThrough (*c, plain)[0];
        float off = 0; for (size_t i = 100; i < y.size(); ++i) off = juce::jmax (off, std::abs (y[i] - plain[i]));
        check (off < 1.0e-4f, "wide open it leaves the sound alone: " + juce::String (off, 6));
        c->apply ({ { "bits", 1 } });
        check (peakOf (passThrough (*c, std::vector<float> (24000, 0.0f))[0], 0, 0.5) == 0.0f, "silence stays silent, even with one bit");
    }
    {
        const auto s = createShifter();
        s->apply ({ { "hz", 100 }, { "mix", 1 } });
        auto x = passThrough (*s, sine (1000, 0.3f, 1.2))[0];
        check (loudAt (x, 1100) > 0.27 && loudAt (x, 1000) < 0.004 && loudAt (x, 900) < 0.004, "shifts up by as many Hz, and only that: " + juce::String (loudAt (x, 1100), 3) + ", " + juce::String (loudAt (x, 900), 4));
        s->apply ({ { "hz", 100 }, { "mix", 1 }, { "mode", 1 } });
        x = passThrough (*s, sine (1000, 0.3f, 1.2))[0];
        check (loudAt (x, 900) > 0.27 && loudAt (x, 1100) < 0.004, "or down");
        s->apply ({ { "hz", 100 }, { "mix", 1 }, { "mode", 3 } });
        x = passThrough (*s, sine (1000, 0.3f, 1.2))[0];
        check (std::abs (loudAt (x, 900) - loudAt (x, 1100)) < 0.01 && loudAt (x, 900) > 0.15 && loudAt (x, 1000) < 0.004, "a ring modulator gives both, and not the note");
        s->apply ({ { "hz", 50 }, { "mix", 1 }, { "feedback", 1 }, { "delay", 5 } });
        check (peakOf (passThrough (*s, sine (200, 0.8f, 4.0))[0], 0, 4) < 4.0f, "its feedback can't run away");
    }
}

EK_TEST ("harmonizer, shimmer and granular delay")
{
    {
        const auto h = createHarmonizer();
        for (const auto semis : { 12, 7, -5, -12, 24 })
        {
            h->apply ({ { "semi1", (float) semis }, { "cents1", 0 }, { "level1", 1 }, { "dry", 0 }, { "spread", 0 } });
            const auto x = passThrough (*h, sine (330, 0.3f, 2.0))[0];
            const auto want = 330.0 * std::exp2 (semis / 12.0), hz = finePitchOf (x, want, 48000, 0.5, 1.0);
            check (std::abs (1200.0 * std::log2 (hz / want)) < 6.0, juce::String (semis) + " semitones: " + juce::String (hz, 1) + " Hz for " + juce::String (want, 1));
            float least = 1, most = 0;
            for (double t = 0.5; t < 1.9; t += 0.02) { const auto p = peakOf (x, t, t + 0.02); least = juce::jmin (least, p); most = juce::jmax (most, p); }
            check (least > 0.85f * most && most < 0.36f, juce::String (semis) + " semitones: as loud all the time, joined where the wave is the same: " + juce::String (least, 3) + " to " + juce::String (most, 3));
        }
        h->apply ({ { "feedback", 1 }, { "level1", 1 }, { "level2", 1 } });
        check (peakOf (passThrough (*h, sine (200, 0.8f, 4.0))[0], 0, 4) < 5.0f, "its feedback can't run away");
    }
    {
        auto burst = sine (440, 0.4f, 0.3); burst.resize (48000 * 6, 0.0f);
        const auto s = createShimmer();
        s->apply ({ { "amount", 0 }, { "mix", 1 }, { "decay", 4 }, { "sway", 0 } });
        auto x = passThrough (*s, burst)[0];
        const auto around = [] (const std::vector<float>& y, double hz) { double sum = 0; for (double f = hz * 0.96; f < hz * 1.04; f += 3) sum += std::pow (loudAt (y, f, 1.5), 2); return std::sqrt (sum); };
        const auto plain = around (x, 880) / around (x, 440);
        s->apply ({ { "amount", 0.8f }, { "mix", 1 }, { "decay", 4 }, { "sway", 0 } });
        x = passThrough (*s, burst)[0];
        const auto lit = around (x, 880) / around (x, 440);
        check (lit > 10.0 * plain && lit > 0.1, "its echoes climb by an octave: " + juce::String (lit, 3) + ", without " + juce::String (plain, 5));
        s->apply ({ { "amount", 0 }, { "mix", 1 }, { "decay", 1 } });
        x = passThrough (*s, burst)[0];
        check (peakOf (x, 5, 6) < 1.0e-3f && peakOf (x, 0.3, 0.5) > 0.02f, "and it dies away");
        s->apply ({ { "amount", 1 }, { "mix", 1 }, { "decay", 30 }, { "size", 0 }, { "tone", 16000 }, { "lowCut", 20 } });
        std::vector<float> on (48000 * 12); juce::Random r (4); for (auto& v : on) v = 0.5f * (r.nextFloat() - 0.5f);
        check (peakOf (passThrough (*s, on)[0], 0, 12) < 6.0f, "as far as it goes, it doesn't run away");
        // Frozen, it stays as loud as it was
        s->apply ({ { "mix", 1 }, { "decay", 2 } });
        x = passThrough (*s, burst, 48000, [&] (int b) { if (b == 60) s->param ("freeze").set (1.0f); })[0];
        const auto early = peakOf (x, 0.8, 1.8), late = peakOf (x, 5, 6);
        check (late > 0.6f * early && late < 1.6f * early && s->isBusy(), "frozen, it stays: " + juce::String (early, 3) + ", " + juce::String (late, 3));
    }
    {
        const auto g = createGrainDelay();
        auto click = std::vector<float> (48000 * 3, 0.0f);
        for (int i = 0; i < 4800; ++i) click[(size_t) i] = 0.4f * (float) std::sin (0.0576 * i);
        g->apply ({ { "time", 500 }, { "scatter", 0 }, { "feedback", 0 }, { "mix", 1 }, { "length", 60 }, { "density", 40 }, { "spread", 0 } });
        auto x = passThrough (*g, click)[0];
        check (peakOf (x, 0.5, 0.62) > 0.1f && peakOf (x, 0.0, 0.42) < 0.02f && peakOf (x, 0.75, 2.9) < 0.02f, "an echo in its place: " + juce::String (peakOf (x, 0.5, 0.62), 3) + " " + juce::String (peakOf (x, 0.0, 0.42), 3));
        g->apply ({ { "pitch", 12 }, { "scatter", 0.3f }, { "feedback", 0 }, { "mix", 1 }, { "length", 200 } });
        x = passThrough (*g, sine (440, 0.3f, 2.5))[0];
        check (loudAt (x, 880, 1.5) > 5.0 * loudAt (x, 440, 1.5), "its grains can be an octave up");
        for (const auto& p : g->factoryPresets())
        {
            g->apply (p.settings);
            const auto q = passThrough (*g, sine (300, 0.4f, 3.0));
            check (peakOf (q[0], 1, 3) > 0.02f && peakOf (q[0], 0, 3) < 2.0f && peakOf (q[1], 0, 3) < 2.0f, p.name + ": heard and not too loud: " + juce::String (peakOf (q[0], 1, 3), 3));
        }
    }
}

EK_TEST ("looper")
{
    const auto l = createLooper();
    const auto press = [&] { auto& p = l->param ("press"); p.set (p.isOn() ? 0.0f : 1.0f); };
    const auto stop = [&] { auto& p = l->param ("stop"); p.set (p.isOn() ? 0.0f : 1.0f); };
    const std::vector<float> silence (48000, 0.0f);
    l->apply ({ { "level", 1 } });
    passThrough (*l, silence);
    check (! l->isBusy(), "empty, it needs nothing");
    // A second of a tone, then it goes round without one
    const auto tone = sine (440, 0.3f, 0.8); // whole turns and whole blocks
    press();
    passThrough (*l, tone, 48000, {}, true);
    press();
    check (l->isBusy(), "recording and playing keep the sound awake");
    auto x = passThrough (*l, std::vector<float> (48000 * 3, 0.0f), 48000, {}, true)[0];
    check (loudAt (x, 440, 0.3) > 0.27 && loudAt (x, 440, 2.3) > 0.27, "it goes round");
    float step = 0; for (size_t i = 1; i < x.size(); ++i) step = juce::jmax (step, std::abs (x[i] - x[i - 1]));
    check (step < 0.05f, "without a click at the seam: " + juce::String (step, 4));
    press();
    passThrough (*l, sine (660, 0.3f, 1.0), 48000, {}, true);
    press();
    x = passThrough (*l, std::vector<float> (96000, 0.0f), 48000, {}, true)[0];
    check (loudAt (x, 440, 1.0) > 0.25 && loudAt (x, 660, 1.0) > 0.25, "adds another on top: " + juce::String (loudAt (x, 660, 1.0), 3));
    stop();
    x = passThrough (*l, silence, 48000, {}, true)[0];
    check (peakOf (x, 0.2, 1.0) == 0.0f && ! l->isBusy(), "stops");
    press();
    x = passThrough (*l, silence, 48000, {}, true)[0];
    check (loudAt (x, 440, 0.3) > 0.25, "and plays again from its start");
    stop(); passThrough (*l, silence, 48000, {}, true); stop(); passThrough (*l, silence, 48000, {}, true);
    press(); passThrough (*l, silence, 48000, {}, true); press();
    x = passThrough (*l, silence, 48000, {}, true)[0];
    check (peakOf (x, 0.0, 1.0) < 1.0e-6f, "stopped twice, it has forgotten");
    // By bars: at 120, a loop of 1.9 or 2.1 seconds is one of 2
    for (const auto seconds : { 1.9, 2.1 })
    {
        l->apply ({ { "level", 1 }, { "length", 2 } });
        l->clock.tempo = 120.0;
        passThrough (*l, silence);
        press();
        auto once = std::vector<float> ((size_t) (seconds * 48000 / 256) * 256, 0.0f);
        for (int i = 0; i < 200; ++i) once[(size_t) (4800 + i)] = 0.5f;
        passThrough (*l, once, 48000, {}, true);
        press();
        x = passThrough (*l, std::vector<float> (48000 * 5, 0.0f), 48000, {}, true)[0];
        std::vector<size_t> at;
        for (size_t i = 0; i < x.size(); ++i) if (x[i] > 0.4f && (at.empty() || i > at.back() + 1000)) at.push_back (i);
        check (at.size() >= 2 && std::abs ((int) (at[1] - at[0]) - 96000) < 3, juce::String (seconds) + " s becomes one bar: " + juce::String (at.size() >= 2 ? (int) (at[1] - at[0]) : 0));
    }
    // It waits for the first note, if asked to
    l->apply ({ { "start", 1 }, { "level", 1 } });
    passThrough (*l, silence);
    press();
    auto later = std::vector<float> (24000, 0.0f); const auto more = sine (440, 0.3f, 0.5); later.insert (later.end(), more.begin(), more.end());
    passThrough (*l, later, 48000, {}, true);
    press();
    x = passThrough (*l, silence, 48000, {}, true)[0];
    check (loudAt (x, 440, 0.02, 48000, 8192) > 0.25 && loudAt (x, 440, 0.6, 48000, 8192) > 0.25, "it waits until you play, and has no silence at its start");
    const auto held = l->param ("press").get();
    l->apply ({ { "press", 1.0f - held } });
    x = passThrough (*l, silence, 48000, {}, true)[0];
    check (l->isBusy(), "choosing a preset is no press");
}
