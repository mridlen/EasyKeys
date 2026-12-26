#include "AudioHost.h"

namespace ek
{

static Param::Spec mainVolumeSpec()
{
    auto s = Param::percent ("main", "Main volume", AudioHost::positionOf (0.8f));
    s.toNatural = [] (float n) { return std::pow (n, 1.0f / 0.6f); };
    s.toText = [f = s.toNatural] (float n) { return n <= 0.0f ? juce::String ("Silent") : juce::String (juce::Decibels::gainToDecibels (f (n)), 1) + " dB"; };
    return s;
}

AudioHost::AudioHost (Song& s, Kind k) : mainVolume (mainVolumeSpec()), song (s), kind (k)
{
    collector.reset (44100.0); // valid before the first device starts
    if (isPlugin()) return;
    urgency.emplace();
    devices.addMidiInputDeviceCallback ({}, this);
    hotplug = juce::MidiDeviceListConnection::make ([this] { openAllKeyboards(); clock.reopen(); });
}

AudioHost::~AudioHost()
{
    if (isPlugin()) { release(); return; }
    devices.removeAudioCallback (this);
    devices.removeMidiInputDeviceCallback ({}, this);
    devices.closeAudioDevice();
}

juce::String AudioHost::start (const juce::XmlElement* saved)
{
    jassert (! isPlugin()); // the DAW has the sound card
    if (isPlugin()) return {};
    auto error = devices.initialise (0, 2, saved, true);

    if (saved == nullptr && devices.getCurrentAudioDevice() != nullptr)
    {
        auto setup = devices.getAudioDeviceSetup();
        setup.bufferSize = 128; // some drivers queue three of these, so 256 would be felt
        devices.setAudioDeviceSetup (setup, false);
    }

    openAllKeyboards();
    devices.addAudioCallback (this);
    if (devices.getCurrentAudioDevice() == nullptr) return error.isNotEmpty() ? error : "No sound output was found.";
    return song.inputs().empty() ? juce::String() : useInputs();
}

juce::String AudioHost::useInputs()
{
    const auto open = [this]
    {
        auto* d = devices.getCurrentAudioDevice();
        return d != nullptr && ! d->getActiveInputChannels().isZero();
    };
    if (isPlugin() || devices.getCurrentAudioDevice() == nullptr || open()) return {}; // without a device, start() will see to it; in a DAW it's the DAW's input

    const auto before = devices.getAudioDeviceSetup();
    auto setup = before;
    setup.inputDeviceName = {}; // the default, or another that can run along with the output
    setup.useDefaultInputChannels = true;
    auto error = devices.initialise (maxChannelsIn, 2, nullptr, false, {}, &setup);
    if (open()) return {};

    if (devices.getCurrentAudioDevice() == nullptr) devices.initialise (0, 2, nullptr, false, {}, &before); // keep playing without
    return error.isNotEmpty() ? "The audio input can't be opened: " + error : "No audio input was found";
}

void AudioHost::openAllKeyboards()
{
    const auto available = juce::MidiInput::getAvailableDevices();
    // Those that were unplugged are closed, or one that comes back at the same place would count as open and not be heard
    for (int i = opened.size(); --i >= 0;)
        if (! available.contains (opened[i]))
        {
            devices.setMidiInputDeviceEnabled (opened[i].identifier, false);
            letGo (opened[i].name);
            opened.remove (i);
        }
    for (const auto& d : available)
    {
        if (! d.name.containsIgnoreCase ("Midi Through")) devices.setMidiInputDeviceEnabled (d.identifier, true); // nothing if it is already
        if (devices.isMidiInputDeviceEnabled (d.identifier)) opened.addIfNotAlreadyThere (d); // also one that JUCE opened again by itself
    }
    numberNewKeyboards();
}

void AudioHost::numberNewKeyboards()
{
    for (const auto& name : connectedKeyboards())
    {
        if (numberOf (name) > 0) continue;
        const juce::SpinLock::ScopedLockType l (numbersLock);
        for (auto& n : numbers) if (n.isEmpty()) { n = name; break; }
    }
}

juce::StringArray AudioHost::keyboardNumbers() const
{
    const juce::SpinLock::ScopedLockType l (numbersLock);
    juce::StringArray a;
    for (auto& n : numbers) a.add (n);
    while (! a.isEmpty() && a[a.size() - 1].isEmpty()) a.remove (a.size() - 1);
    return a;
}

void AudioHost::setKeyboardNumbers (const juce::StringArray& a)
{
    {
        const juce::SpinLock::ScopedLockType l (numbersLock);
        for (size_t i = 0; i < numbers.size(); ++i)
        {
            const auto& name = a[(int) i];
            numbers[i] = a.indexOf (name) == (int) i ? name : juce::String(); // each once
        }
    }
    numberNewKeyboards();
}

void AudioHost::setKeyboardNumber (const juce::String& name, int number)
{
    if (name.isEmpty() || ! juce::isPositiveAndNotGreaterThan (number, keyboards::count)) return;
    const juce::SpinLock::ScopedLockType l (numbersLock);
    auto& wanted = numbers[(size_t) number - 1];
    for (auto& n : numbers) if (n == name) n = wanted; // and the other takes its old number
    wanted = name;
}

int AudioHost::numberOf (const juce::String& name) const
{
    if (name.isEmpty()) return 0;
    const juce::SpinLock::ScopedLockType l (numbersLock);
    for (size_t i = 0; i < numbers.size(); ++i) if (numbers[i] == name) return (int) i + 1;
    return 0;
}

juce::StringArray AudioHost::connectedKeyboards() const
{
    juce::StringArray names;
    for (const auto& d : juce::MidiInput::getAvailableDevices())
        if (devices.isMidiInputDeviceEnabled (d.identifier)) names.add (d.name);
    return names;
}

int AudioHost::dropouts() const
{
    auto* d = devices.getCurrentAudioDevice();
    return d != nullptr ? d->getXRunCount() : -1;
}

double AudioHost::latencyMs() const
{
    if (auto* d = devices.getCurrentAudioDevice())
        return 1000.0 * juce::jmax (d->getOutputLatencyInSamples(), d->getCurrentBufferSizeSamples())
               / d->getCurrentSampleRate();
    return 0.0;
}

double AudioHost::throughLatencyMs() const
{
    auto* d = devices.getCurrentAudioDevice();
    if (d == nullptr) return 0.0;
    const auto in = juce::jmax (d->getInputLatencyInSamples(), d->getCurrentBufferSizeSamples());
    return latencyMs() + 1000.0 * in / d->getCurrentSampleRate();
}

//==============================================================================
void AudioHost::handleIncomingMidiMessage (juce::MidiInput* source, const juce::MidiMessage& m)
{
    if (source != nullptr) heardFrom (source->getName(), m);
    else                   receive (m);
}

void AudioHost::heardFrom (const juce::String& name, const juce::MidiMessage& m)
{
    if (m.isNoteOn())
    {
        const juce::SpinLock::ScopedLockType l (numbersLock);
        playedOn = name;
        ++keysPlayed;
    }
    const auto number = numberOf (name);
    if (m.isNoteOnOrOff() || m.isPitchWheel() || m.isControllerOfType (1) || m.isControllerOfType (64))
    {
        const juce::ScopedLock l (heldLock);
        auto& h = held[name];
        const auto ch = (size_t) (m.getChannel() - 1);
        if (m.isNoteOn())            h.keys[ch][(size_t) m.getNoteNumber()] = (juce::int8) (number + 1); // as a key comes up with the number it went down with
        else if (m.isNoteOff())      h.keys[ch][(size_t) m.getNoteNumber()] = 0;
        else if (m.isPitchWheel())   h.bent[ch] = m.getPitchWheelValue() != 8192;
        else if (m.isControllerOfType (1)) h.wheel[ch] = m.getControllerValue() > 0;
        else                         h.pedal[ch] = m.getControllerValue() > 0;
    }
    receive (m, number);
}

void AudioHost::letGo (const juce::String& name)
{
    Held was;
    {
        const juce::ScopedLock l (heldLock);
        const auto it = held.find (name);
        if (it == held.end()) return;
        was = it->second;
        held.erase (it);
    }
    using M = juce::MidiMessage;
    const auto number = numberOf (name);
    const auto say = [this] (M m, int from) { m.setTimeStamp (juce::Time::getMillisecondCounterHiRes() * 0.001); receive (m, from); };
    for (int ch = 1; ch <= 16; ++ch)
    {
        const auto c = (size_t) (ch - 1);
        for (int key = 0; key < 128; ++key)
            if (const auto k = was.keys[c][(size_t) key]; k > 0) say (M::noteOff (ch, key), k - 1);
        if (was.pedal[c]) say (M::controllerEvent (ch, 64, 0), number);
        if (was.wheel[c]) say (M::controllerEvent (ch, 1, 0), number);
        if (was.bent[c])  say (M::pitchWheel (ch, 8192), number);
    }
}

std::pair<juce::String, int> AudioHost::lastPlayed() const
{
    const juce::SpinLock::ScopedLockType l (numbersLock);
    return { playedOn, keysPlayed };
}

bool AudioHost::hasQueued()
{
    juce::MidiBuffer b;
    collector.removeNextBlockOfMessages (b, 1 << 20);
    return ! b.isEmpty();
}

void AudioHost::receive (const juce::MidiMessage& m, int keyboard)
{
    if (m.isActiveSense()) return;
    if (clock.received (m, juce::Time::getMillisecondCounterHiRes()))
    {
        if (m.isMidiStart()) song.startBeat();
        if (m.isMidiStart() || m.isMidiContinue()) song.clockRuns = true;
        if (m.isMidiStop()) song.clockRuns = false;
        return;
    }
    if (m.isSysEx()) return; // nothing here uses them, and they may be long
    ++midiCount;
    noteMoved (m);
    if (m.isControllerOfType (64) && pedalIsSwitch.load (std::memory_order_relaxed)) return;
    collector.addMessageToQueue (keyboards::wrap (m, keyboard)); // one message, so that nothing comes between its parts
}

void AudioHost::playDemo (std::shared_ptr<const juce::AudioBuffer<float>> d)
{
    demoPlays = d != nullptr && isPrepared;
    demos.give (std::move (d));
}

void AudioHost::addDemo (juce::AudioBuffer<float>& to) noexcept
{
    const auto step = 1.0f / (0.008f * (float) rateHz);
    for (int i = 0; i < to.getNumSamples(); ++i)
    {
        if (demos.hasNew()) // what still plays fades out first
        {
            demoGain -= step;
            if (const auto* d = demos.current(); d == nullptr || demoAt >= d->getNumSamples() || demoGain <= 0.0f)
            {
                demos.take();
                demoAt = 0;
                demoGain = 1.0f;
                demoPlays.store (demos.current() != nullptr, std::memory_order_relaxed);
            }
        }
        const auto* d = demos.current();
        if (d == nullptr) return;
        if (demoAt >= d->getNumSamples()) { demoPlays.store (demos.hasNew(), std::memory_order_relaxed); return; }
        for (int ch = 0; ch < 2; ++ch) to.addSample (ch, i, demoGain * d->getSample (juce::jmin (ch, d->getNumChannels() - 1), demoAt));
        ++demoAt;
    }
}

void AudioHost::noteMoved (const juce::MidiMessage& m)
{
    auto value = 0.0f;
    auto code = Param::codeOf (m, value);
    if (code < 0) code = Param::pressOf (m, value);
    if (code < 0) return;
    const auto now = juce::Time::getMillisecondCounterHiRes();
    const juce::ScopedLock l (movedLock);
    if (moved.size() >= 4096) return; // only if nobody has looked for a long time
    moved.push_back ({ code, value, now });
    if (Param::isProgram (code)) moved.push_back ({ code, 0.0f, now }); // pressed and let go: the next one is another press
}

std::vector<AudioHost::Moved> AudioHost::takeMoved()
{
    std::vector<Moved> v;
    {
        const juce::ScopedLock l (movedLock);
        v.swap (moved);
    }
    const auto scope = movedFromDaw.read (movedFromDaw.getNumReady());
    for (int i = 0; i < scope.blockSize1; ++i) v.push_back (movedRing[(size_t) (scope.startIndex1 + i)]);
    for (int i = 0; i < scope.blockSize2; ++i) v.push_back (movedRing[(size_t) (scope.startIndex2 + i)]);
    return v;
}

void AudioHost::usePedalAsSwitch (bool isSwitch)
{
    if (pedalIsSwitch.exchange (isSwitch) == isSwitch || ! isSwitch) return;
    for (int ch = 1; ch <= 16; ++ch) send (juce::MidiMessage::controllerEvent (ch, 64, 0));
}

void AudioHost::send (juce::MidiMessage m)
{
    m.setTimeStamp (juce::Time::getMillisecondCounterHiRes() * 0.001);
    collector.addMessageToQueue (m);
}

void AudioHost::sendPitchBend (float v)
{
    send (juce::MidiMessage::pitchWheel (1, juce::jlimit (0, 16383, 8192 + juce::roundToInt (v * 8191.0f))));
}

void AudioHost::sendModWheel (float v)
{
    send (juce::MidiMessage::controllerEvent (1, 1, juce::jlimit (0, 127, juce::roundToInt (v * 127.0f))));
}

void AudioHost::panic()
{
    panicRequested = true;
    song.track.pause();
    song.stopClock();
    song.inputsLive = false; // a howling microphone is a reason to panic, too
}

void AudioHost::track (const juce::MidiMessage& m)
{
    if (m.isNoteOn())                    lastNote = m.getNoteNumber();
    else if (m.isPitchWheel())           pitchBend = (float) (m.getPitchWheelValue() - 8192) / 8192.0f;
    else if (m.isControllerOfType (1))   modWheel = (float) m.getControllerValue() / 127.0f;
    else if (m.isControllerOfType (64))  sustain = m.getControllerValue() >= 64;
}

//==============================================================================
void AudioHost::audioDeviceAboutToStart (juce::AudioIODevice* d)
{
    const auto sr = d->getCurrentSampleRate();
    prepare (sr, d->getCurrentBufferSizeSamples(),
             1000.0 * juce::jmax (d->getOutputLatencyInSamples(), d->getCurrentBufferSizeSamples()) / sr);
}

void AudioHost::audioDeviceStopped() { release(); }

void AudioHost::prepare (double sr, int maxBlock, double outputLatencyMs)
{
    if (isPrepared) release(); // a DAW may prepare again without releasing first
    const auto block = juce::jmax (maxBlock, 32);
    collector.reset (sr);
    midi.ensureSize (4096);
    spread.ensureSize (8192);
    buffer.setSize (2, block);
    clicks.setSize (2, block);
    recorded.setSize (2, block);
    recorder.prepare (sr);
    song.prepare (sr, block);
    rateHz = sr;
    rateForDemos = rateHz;
    outputMs = outputLatencyMs;
    halfBlockMs = 500.0 * maxBlock / sr;
    if (! isPlugin())
    {
        crew.start (Crew::sensibleSize(), sr, block);
        song.crew = &crew;
    }
    gain.reset (sr, 0.05);
    gain.setCurrentAndTargetValue (mainVolume.natural());
    limiterGain = recordLimiterGain = 1.0f;
    limiterRelease = 1.0f - std::exp (-1.0f / (0.15f * (float) sr));
    isPrepared = true;
}

void AudioHost::release()
{
    if (! isPrepared.exchange (false)) return;
    keyboard.reset();
    song.stopped();
    song.crew = nullptr;
    crew.stop();
    if (const auto id = audioThread.exchange (-1); id > 0) Urgency::leave (id);
}

/** As receive() does for a keyboard, but on the audio thread and in place. */
void AudioHost::receiveFromDaw (const juce::MidiBuffer& fromDaw, int numSamples)
{
    for (const auto e : fromDaw)
    {
        const auto m = e.getMessage();
        if (m.isSysEx() || m.isActiveSense() || m.isMidiClock() || m.isMidiStart() || m.isMidiStop() || m.isMidiContinue() || m.isSongPositionPointer())
            continue; // the DAW's tempo is for later
        midiCount.fetch_add (1, std::memory_order_relaxed);
        auto value = 0.0f;
        auto code = Param::codeOf (m, value);
        if (code < 0) code = Param::pressOf (m, value);
        const auto tell = [this, code] (float v)
        {
            const auto scope = movedFromDaw.write (1); // dropped if nobody has looked for a long time
            if (scope.blockSize1 > 0) movedRing[(size_t) scope.startIndex1] = { code, v, juce::Time::getMillisecondCounterHiRes() };
        };
        if (code >= 0) tell (value);
        if (code >= 0 && Param::isProgram (code)) tell (0.0f); // pressed and let go: the next one is another press
        if (m.isControllerOfType (64) && pedalIsSwitch.load (std::memory_order_relaxed)) continue;
        midi.addEvent (m, juce::jlimit (0, juce::jmax (0, numSamples - 1), e.samplePosition));
    }
}

void AudioHost::audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut, int numSamples,
                                                  const juce::AudioIODeviceCallbackContext&)
{
    process (in, numIn, out, numOut, numSamples);
}

void AudioHost::process (const float* const* in, int numIn, float* const* out, int numOut, int numSamples,
                         const juce::MidiBuffer* fromDaw)
{
    const juce::ScopedNoDenormals noDenormals;
    if (! isPrepared)
    {
        for (int ch = 0; ch < numOut; ++ch) if (out[ch] != nullptr) juce::FloatVectorOperations::clear (out[ch], numSamples);
        return;
    }
    if (! isPlugin() && audioThread.load (std::memory_order_relaxed) < 0)
    {
        Urgency::join();
        audioThread = Urgency::currentThread();
    }

    const auto startedAt = juce::Time::getMillisecondCounterHiRes();
    midi.clear();
    collector.removeNextBlockOfMessages (midi, numSamples);
    if (keyboards::hasWrapped (midi)) { keyboards::unwrap (midi, spread); midi.swapWith (spread); }
    if (fromDaw != nullptr) receiveFromDaw (*fromDaw, numSamples);
    if (isPlugin())
    {
        const auto follows = followsDaw.load (std::memory_order_relaxed) && daw.known && daw.bpm > 0.0;
        if (follows) song.followDaw (daw.bpm, daw.quarterNotes, daw.plays);
        else         song.stopFollowingDaw();
        dawTempo.store (follows ? daw.bpm : 0.0, std::memory_order_relaxed);
        dawBeatsInBar.store (follows ? daw.beatsInBar : 0, std::memory_order_relaxed);
    }
    keyboard.processNextMidiBuffer (midi, 0, numSamples, true);

    if (panicRequested.exchange (false))
    {
        midi.clear();
        for (int ch = 1; ch <= 16; ++ch)
        {
            midi.addEvent (juce::MidiMessage::pitchWheel (ch, 8192), 0);
            midi.addEvent (juce::MidiMessage::controllerEvent (ch, 1, 0), 0);
            midi.addEvent (juce::MidiMessage::controllerEvent (ch, 64, 0), 0);
            midi.addEvent (juce::MidiMessage::allSoundOff (ch), 0);
        }
        keyboard.reset();
    }

    for (const auto e : midi) track (e.getMessage());

    gain.setTargetValue (mainVolume.natural());

    // A device may deliver more than it announced, so work in pieces that fit.
    for (int done = 0; done < numSamples;)
    {
        const auto n = juce::jmin (numSamples - done, buffer.getNumSamples());
        juce::AudioBuffer<float> part (buffer.getArrayOfWritePointers(), 2, n);
        const float* heard[maxChannelsIn] {};
        const AudioFeed feed { heard, juce::jmin (numIn, maxChannelsIn) };
        for (int ch = 0; ch < feed.count; ++ch) heard[ch] = in[ch] != nullptr ? in[ch] + done : nullptr;

        juce::AudioBuffer<float> clicked (clicks.getArrayOfWritePointers(), 2, n);
        if (n == numSamples)
        {
            song.render (part, midi, feed, &clicked);
        }
        else
        {
            juce::MidiBuffer slice;
            slice.addEvents (midi, done, n, -done);
            song.render (part, slice, feed, &clicked);
        }

        addDemo (clicked);

        auto* l = part.getWritePointer (0);
        auto* r = part.getWritePointer (1);
        auto* recL = recorded.getWritePointer (0);
        auto* recR = recorded.getWritePointer (1);
        const auto* clickL = clicked.getReadPointer (0);
        const auto* clickR = clicked.getReadPointer (1);
        float peakL = 0.0f, peakR = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            const auto g = gain.getNextValue();
            l[i] *= g;
            r[i] *= g;

            // Recorded as heard, but without the click, so with a limiter of its own
            {
                const auto peak = juce::jmax (std::abs (l[i]), std::abs (r[i]));
                const auto allowed = peak > 0.97f ? 0.97f / peak : 1.0f;
                recordLimiterGain = juce::jmin (allowed, recordLimiterGain + (1.0f - recordLimiterGain) * limiterRelease);
                recL[i] = l[i] * recordLimiterGain;
                recR[i] = r[i] * recordLimiterGain;
            }
            l[i] += clickL[i] * g;
            r[i] += clickR[i] * g;

            // Safety limiter: no look-ahead and so no added latency
            const auto peak = juce::jmax (std::abs (l[i]), std::abs (r[i]));
            constexpr float ceiling = 0.97f;
            const auto allowed = peak > ceiling ? ceiling / peak : 1.0f;
            limiterGain = juce::jmin (allowed, limiterGain + (1.0f - limiterGain) * limiterRelease);
            l[i] *= limiterGain;
            r[i] *= limiterGain;
            peakL = juce::jmax (peakL, std::abs (l[i]));
            peakR = juce::jmax (peakR, std::abs (r[i]));
        }
        recorder.push (recL, recR, n);
        if (peakL > peaks[0]) peaks[0] = peakL;
        if (peakR > peaks[1]) peaks[1] = peakR;

        for (int ch = 0; ch < numOut; ++ch)
            if (out[ch] != nullptr)
            {
                if (numOut == 1)
                    for (int i = 0; i < n; ++i) out[0][done + i] = 0.5f * (l[i] + r[i]);
                else if (ch < 2)
                    juce::FloatVectorOperations::copy (out[ch] + done, part.getReadPointer (ch), n);
                else
                    juce::FloatVectorOperations::clear (out[ch] + done, n);
            }
        done += n;
        clock.heard (song.beatNow(), song.tempoNow(), song.transportRuns(),
                     startedAt + outputMs + 1000.0 * done / rateHz); // when the end of this piece is heard
    }
}

} // namespace ek
