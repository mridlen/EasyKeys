#include "CreditsView.h"
#include "../core/Version.h"
#include "Resources.h"

namespace ek
{

CreditsView::CreditsView()
{
    text.setMultiLine (true);
    text.setReadOnly (true);
    text.setCaretVisible (false);
    text.setTitle ("Credits");
    text.setColour (juce::TextEditor::backgroundColourId, theme::panel);
    text.setColour (juce::TextEditor::outlineColourId, theme::panel);
    text.setColour (juce::TextEditor::focusedOutlineColourId, theme::panel);

    const auto write = [this] (const juce::String& s, juce::Font font, juce::Colour colour)
    {
        text.setFont (font);
        text.setColour (juce::TextEditor::textColourId, colour);
        text.insertTextAtCaret (s);
    };

    write ("EasyKeys " + juce::String (version()) + "\n", theme::body (15.5f, true), theme::text);
    write ("Free software, under the GNU Affero General Public License 3.0. The source is at https://github.com/mridlen/EasyKeys\n\n", theme::body (15.5f), theme::text.withAlpha (0.8f));

    // Only the little Markdown that CREDITS.md uses: headings, **bold**, and paragraphs, whose lines are broken here to fit the window
    juce::String paragraph;
    const auto finish = [&]
    {
        if (paragraph.isEmpty()) return;
        bool bold = false;
        for (auto rest = paragraph; rest.isNotEmpty(); bold = ! bold)
        {
            write (rest.upToFirstOccurrenceOf ("**", false, false), theme::body (15.5f, bold), bold ? theme::text : theme::text.withAlpha (0.8f));
            rest = rest.fromFirstOccurrenceOf ("**", false, false);
        }
        write ("\n\n", theme::body (15.5f), theme::text);
        paragraph = {};
    };
    for (const auto& line : juce::StringArray::fromLines (juce::String::fromUTF8 (Resources::CREDITS_md, Resources::CREDITS_mdSize)))
    {
        if (line.startsWith ("#"))
        {
            finish();
            write (line.trimCharactersAtStart ("# ") + "\n\n", theme::body (line.startsWith ("##") ? 19.0f : 24.0f, true), theme::amber);
        }
        else if (line.trim().isEmpty()) finish();
        else paragraph << (paragraph.isEmpty() ? "" : " ") << line.trim();
    }
    finish();
    text.moveCaretToTop (false);
    addAndMakeVisible (text);
    setSize (720, 560);
}

} // namespace ek
