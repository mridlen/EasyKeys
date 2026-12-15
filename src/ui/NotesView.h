#pragma once

#include "Controls.h"
#include "../core/Song.h"

namespace ek
{

/** The song's notes: lyrics, chords, cues. Large enough to read from the keyboard, and scrolled with a
    finger. Edit opens them for typing; they are saved with the song. */
class NotesView final : public juce::Component
{
public:
    explicit NotesView (Song&);
    ~NotesView() override;

    /** Shows the notes of the song now loaded: called when it changes. */
    void update();
    bool isEditing() const { return editor.isVisible(); }
    void setEditing (bool);
    float textSize() const { return size; }
    void setTextSize (float);

    std::function<void()> onEdited;     // after editing, if the notes changed
    std::function<void()> onSizeChanged;
    juce::TextEditor& textEditor() { return editor; }

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Page final : juce::Component
    {
        juce::String text;
        float size = 28.0f;
        void paint (juce::Graphics&) override;
        int heightFor (int width) const;
        juce::TextLayout layoutFor (int width) const;
    };

    Song& song;
    float size = 28.0f;
    juce::String shownFor; // the notes as they were when shown, to tell whether they changed
    Page page;
    juce::Viewport view;
    juce::TextEditor editor;
    juce::TextButton edit { "Edit" }, smaller { "A-" }, larger { "A+" };
};

} // namespace ek
