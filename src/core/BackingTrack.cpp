#include "BackingTrack.h"

namespace ek
{

static constexpr int chunk = 4096;
std::atomic<bool> BackingTrack::patient { false };

BackingTrack::BackingTrack() : Thread ("Backing track")
{
    formats.registerBasicFormats();
    ring.clear();
    waiting.setSize (2, chunk * 5); // enough for a file at four times the sound card's rate
    converted.setSize (2, chunk);
}

BackingTrack::~BackingTrack()
{
    signalThreadShouldExit();
    bell.release();
    stopThread (4000);
}

juce::Result BackingTrack::open (const juce::File& f)
{
    close();
    source = f;
    std::unique_ptr<juce::AudioFormatReader> r (f.existsAsFile() ? formats.createReaderFor (f) : nullptr);
    if (r == nullptr || r->lengthInSamples < 1 || r->sampleRate < 1000.0 || r->numChannels < 1)
    {
        trouble = f.existsAsFile() ? "This file can't be played" : "The file isn't where it was";
        return juce::Result::fail (trouble);
    }
    seconds = (double) r->lengthInSamples / r->sampleRate;
    {
        const juce::ScopedLock lock (openLock);
        opened = std::move (r);
        isNew = true;
    }
    seek (0.0);
    usable = true;
    if (! isThreadRunning()) startThread (Priority::high);
    return juce::Result::ok();
}

void BackingTrack::close()
{
    playing = false;
    usable = false;
    source = juce::File();
    trouble = {};
    seconds = 0.0;
    firstBeat = -1.0;
    {
        const juce::ScopedLock lock (openLock);
        opened = nullptr;
        isNew = true;
    }
    seek (0.0);
}

void BackingTrack::seek (double to)
{
    to = juce::jlimit (0.0, seconds.load(), to);
    target = to;
    shown = to;
    ++wanted;
}

void BackingTrack::save (juce::XmlElement& parent) const
{
    if (! exists()) return;
    auto* e = parent.createNewChildElement ("Track");
    e->setAttribute ("file", source.getFullPathName());
    e->setAttribute ("loop", loop.load());
    e->setAttribute ("level", level.get());
    if (firstBeat >= 0.0) e->setAttribute ("firstBeat", firstBeat.load());
    level.saveLearned (*e, "levelCc");
}

void BackingTrack::load (const juce::XmlElement& parent)
{
    const auto* e = parent.getChildByName ("Track");
    const auto path = e != nullptr ? e->getStringAttribute ("file") : juce::String();
    if (juce::File::isAbsolutePath (path)) open (juce::File (path));
    else                                   close();
    const auto first = e != nullptr ? e->getDoubleAttribute ("firstBeat", -1.0) : -1.0;
    firstBeat = std::isfinite (first) && first >= 0.0 ? first : -1.0;
    loop = e != nullptr && e->getBoolAttribute ("loop");
    const auto v = e != nullptr ? (float) e->getDoubleAttribute ("level", level.spec.defaultValue) : level.spec.defaultValue;
    level.set (std::isfinite (v) ? v : level.spec.defaultValue);
    if (e != nullptr) level.loadLearned (*e, "levelCc"); else level.forget();
}

//==============================================================================
void BackingTrack::run()
{
    while (! threadShouldExit())
    {
        auto busy = false;
        if (turn.load (std::memory_order_acquire) == theirs)
        {
            restart();
            turn.store (ours, std::memory_order_release);
        }
        else busy = readMore();
        if (! busy) bell.acquire(); // until the audio thread has played some, or wants to jump: at rest it sleeps
    }
}

void BackingTrack::restart()
{
    {
        const juce::ScopedLock lock (openLock);
        if (isNew) reader = std::move (opened);
        isNew = false;
    }
    written = 0;
    read = 0;
    numWaiting = 0;
    ended = false;
    frames = reader != nullptr ? reader->lengthInSamples : 0;
    if (reader == nullptr) return;

    fileRate = reader->sampleRate;
    ratio = fileRate / deviceRate;
    next = juce::jlimit<juce::int64> (0, frames - 1, (juce::int64) (target * fileRate));
    origin = (double) next;
    for (auto& c : converters) c.reset();
    toSkip = juce::approximatelyEqual (ratio, 1.0) ? 0 : juce::roundToInt (juce::WindowedSincInterpolator::getBaseLatency() / ratio);
    while (written < ringSize / 4 && readMore()) {}
}

bool BackingTrack::readMore()
{
    if (reader == nullptr) return false;
    const auto from = written.load (std::memory_order_relaxed);
    if (ringSize - (from - read.load (std::memory_order_acquire)) < chunk) return false;

    const auto straight = juce::approximatelyEqual (ratio, 1.0);
    const auto enough = juce::jmin (waiting.getNumSamples(), (int) std::ceil (chunk * ratio) + 8);
    while (numWaiting < enough)
    {
        if (next >= frames)
        {
            if (! loop)
            {
                if (ended || straight) break;
                ended = true; // a little silence, to push out what the converter still holds
                const auto silence = juce::jmin ((int) juce::WindowedSincInterpolator::getBaseLatency() + 16, waiting.getNumSamples() - numWaiting);
                waiting.clear (numWaiting, silence);
                numWaiting += silence;
                break;
            }
            next = 0;
            ended = false;
        }
        const auto n = (int) juce::jmin<juce::int64> (enough - numWaiting, frames - next);
        waiting.clear (numWaiting, n);
        reader->read (&waiting, numWaiting, n, next, true, true); // on failure it plays as silence
        numWaiting += n;
        next += n;
    }

    const auto n = straight ? juce::jmin (chunk, numWaiting) : juce::jmin (chunk, (int) ((numWaiting - 4) / ratio));
    if (n <= 0) return false;
    auto used = n;
    for (int ch = 0; ch < 2; ++ch)
        if (straight) converted.copyFrom (ch, 0, waiting, ch, 0, n);
        else          used = converters[(size_t) ch].process (ratio, waiting.getReadPointer (ch), converted.getWritePointer (ch), n);
    numWaiting -= used;
    for (int ch = 0; ch < 2; ++ch)
        std::memmove (waiting.getWritePointer (ch), waiting.getReadPointer (ch, used), sizeof (float) * (size_t) numWaiting);

    const auto skipped = juce::jmin (toSkip, n);
    toSkip -= skipped;
    for (int ch = 0; ch < 2; ++ch)
        for (int i = skipped; i < n; ++i)
            ring.setSample (ch, (int) ((from + i - skipped) & (ringSize - 1)), converted.getSample (ch, i));
    written.store (from + n - skipped, std::memory_order_release);
    return true;
}

//==============================================================================
void BackingTrack::prepare (double sampleRate, int)
{
    if (wanted == served) target = shown.load();
    deviceRate = sampleRate;
    ++wanted; // what is in the ring may be for another rate
    gate.reset (sampleRate, 0.01);
    gate.setCurrentAndTargetValue (0.0f);
    gain.reset (sampleRate, 0.02);
    gain.setCurrentAndTargetValue (level.natural());
}

void BackingTrack::finish()
{
    playing = false;
    gate.setCurrentAndTargetValue (0.0f);
    seek (0.0);
}

void BackingTrack::renderAdding (juce::AudioBuffer<float>& out)
{
    const auto n = out.getNumSamples();
    const auto mine = [this] { return turn.load (std::memory_order_acquire) == ours; };
    const auto jump = wanted.load();
    if (jump != served && mine() && gate.getCurrentValue() == 0.0f)
    {
        served = jump;
        played = lap = 0;
        gate.setCurrentAndTargetValue (0.0f);
        turn.store (theirs, std::memory_order_release);
        bell.release();
    }
    if (patient && isThreadRunning()) while (! mine()) juce::Thread::sleep (1);
    if (! mine() || frames == 0) return;

    const auto wantGate = jump == served && playing ? 1.0f : 0.0f;
    if (gate.getTargetValue() != wantGate) gate.setTargetValue (wantGate);
    gain.setTargetValue (level.natural());
    if (wantGate == 0.0f && ! gate.isSmoothing()) return;

    const auto place = [this] { return origin + (double) played * ratio - (double) lap * (double) frames; }; // in the file
    auto m = (int) juce::jmin<juce::int64> (n, written.load (std::memory_order_acquire) - played);
    const auto nearEnd = [&] { return ! loop && (double) frames - place() < (double) n * ratio + 0.02 * fileRate; };
    if (patient)
        for (int tries = 0; m < n && ! nearEnd() && tries < 2000; ++tries)
        {
            juce::Thread::sleep (1);
            m = (int) juce::jmin<juce::int64> (n, written.load (std::memory_order_acquire) - played);
        }
    const auto loops = loop.load();
    if (! loops) m = juce::jmin (m, juce::jmax (0, (int) std::ceil (((double) frames - place()) / ratio))); // the ring may go on with the start

    float loudest = 0.0f;
    float* const to[] { out.getWritePointer (0), out.getWritePointer (1) };
    const float* const from[] { ring.getReadPointer (0), ring.getReadPointer (1) };
    for (int i = 0; i < m; ++i)
    {
        const auto g = gate.getNextValue() * gain.getNextValue();
        const auto at = (size_t) ((played + i) & (ringSize - 1));
        for (int ch = 0; ch < 2; ++ch)
        {
            const auto x = g * (std::isfinite (from[ch][at]) ? from[ch][at] : 0.0f);
            to[ch][i] += x;
            loudest = juce::jmax (loudest, std::abs (x));
        }
    }
    gate.skip (n - m); // if the disk can't keep up there is a gap, but nothing gets stuck
    const auto before = played;
    played += m;
    read.store (played, std::memory_order_release);
    if (before / chunk != played / chunk || m < n) bell.release(); // there is room for more, or there wasn't enough
    if (loudest > peak.load (std::memory_order_relaxed)) peak = loudest;

    while (loops && place() >= (double) frames) ++lap;
    if (! loops && m < n && (double) frames - place() < 0.02 * fileRate) return finish();
    if (jump == wanted) shown = place() / fileRate;
}

} // namespace ek
