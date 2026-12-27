#pragma once

#include "Controls.h"
#include "../core/Song.h"

namespace ek
{

/** The mixer of the whole song: audio inputs, the keys, and how loud each layout is. */
class SongMixer final : public juce::Component, private juce::Timer
{
public:
    explicit SongMixer (Song&);
    ~SongMixer() override;

    std::function<void (AudioInput::Kind)> onAdd;
    std::function<void (AudioInput&)> onEdit, onRemove;
    std::function<void()> onAddTrack;
    std::function<void()> onEffects; // on the whole song
    juce::Button& effectsButton() { return effects; } // for tests

    void update(); // at once after inputs or layouts were added, removed or renamed
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    class InputStrip;
    class LevelStrip;
    void timerCallback() override;

    Song& song;
    std::vector<std::unique_ptr<InputStrip>> inputs;
    std::unique_ptr<LevelStrip> keys, track, whole;
    std::vector<std::unique_ptr<LevelStrip>> layouts;
    juce::TextButton add { "+ Add input" }, addTrack { "+ Add" }, effects { "Effects" };
    int numEffects = 0;
    int keysX = 0, trackX = 0, wholeX = 0, layoutsX = 0;
};

} // namespace ek
