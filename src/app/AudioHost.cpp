#include "AudioHost.h"

namespace ek
{

AudioHost::AudioHost (Keysplit& k) : keysplit (k)
{
    collector.reset (44100.0); // valid before the first device starts
    devices.addMidiInputDeviceCallback ({}, this);
    hotplug = juce::MidiDeviceListConnection::make ([this] { openAllKeyboards(); });
}

AudioHost::~AudioHost()
{
    devices.removeAudioCallback (this);
    devices.removeMidiInputDeviceCallback ({}, this);
    devices.closeAudioDevice();
}

juce::String AudioHost::start (const juce::XmlElement* saved)
{
    auto error = devices.initialise (0, 2, saved, true);

    if (saved == nullptr && devices.getCurrentAudioDevice() != nullptr)
    {
        auto setup = devices.getAudioDeviceSetup();
        setup.bufferSize = 128; // some drivers queue three of these, so 256 would be felt
        devices.setAudioDeviceSetup (setup, false);
    }

    openAllKeyboards();
    devices.addAudioCallback (this);
    return devices.getCurrentAudioDevice() != nullptr ? juce::String()
                                                      : error.isNotEmpty() ? error : "No sound output was found.";
}

void AudioHost::openAllKeyboards()
{
    for (const auto& d : juce::MidiInput::getAvailableDevices())
        if (! d.name.containsIgnoreCase ("Midi Through") && ! devices.isMidiInputDeviceEnabled (d.identifier))
            devices.setMidiInputDeviceEnabled (d.identifier, true);
}

juce::StringArray AudioHost::connectedKeyboards() const
{
    juce::StringArray names;
    for (const auto& d : juce::MidiInput::getAvailableDevices())
        if (devices.isMidiInputDeviceEnabled (d.identifier)) names.add (d.name);
    return names;
}

double AudioHost::latencyMs() const
{
    if (auto* d = devices.getCurrentAudioDevice())
        return 1000.0 * juce::jmax (d->getOutputLatencyInSamples(), d->getCurrentBufferSizeSamples())
               / d->getCurrentSampleRate();
    return 0.0;
}

//==============================================================================
void AudioHost::handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& m)
{
    if (m.isActiveSense() || m.isMidiClock()) return;
    ++midiCount;
    collector.addMessageToQueue (m);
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

void AudioHost::panic() { panicRequested = true; }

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
    const auto block = juce::jmax (d->getCurrentBufferSizeSamples(), 32);
    collector.reset (sr);
    midi.ensureSize (4096);
    buffer.setSize (2, block);
    keysplit.prepare (sr, block);
    gain.reset (sr, 0.05);
    gain.setCurrentAndTargetValue (masterGain);
    limiterGain = 1.0f;
    limiterRelease = 1.0f - std::exp (-1.0f / (0.15f * (float) sr));
}

void AudioHost::audioDeviceStopped()
{
    keyboard.reset();
    keysplit.stopped();
}

void AudioHost::audioDeviceIOCallbackWithContext (const float* const*, int, float* const* out, int numOut, int numSamples,
                                                  const juce::AudioIODeviceCallbackContext&)
{
    const juce::ScopedNoDenormals noDenormals;

    midi.clear();
    collector.removeNextBlockOfMessages (midi, numSamples);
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

    gain.setTargetValue (masterGain.load (std::memory_order_relaxed));

    // A device may deliver more than it announced, so work in pieces that fit.
    for (int done = 0; done < numSamples;)
    {
        const auto n = juce::jmin (numSamples - done, buffer.getNumSamples());
        juce::AudioBuffer<float> part (buffer.getArrayOfWritePointers(), 2, n);

        if (n == numSamples)
        {
            keysplit.render (part, midi);
        }
        else
        {
            juce::MidiBuffer slice;
            slice.addEvents (midi, done, n, -done);
            keysplit.render (part, slice);
        }

        auto* l = part.getWritePointer (0);
        auto* r = part.getWritePointer (1);
        float peakL = 0.0f, peakR = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            const auto g = gain.getNextValue();
            l[i] *= g;
            r[i] *= g;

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
    }
}

} // namespace ek
