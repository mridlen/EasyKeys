#include "Theme.h"
#include "Resources.h"

namespace ek
{
namespace
{
juce::Typeface::Ptr face (bool condensed, bool strong)
{
    // Function-local, so they are created after JUCE has started
    using R = juce::Typeface;
    static const juce::Typeface::Ptr faces[]
    {
        R::createSystemTypefaceFor (Resources::BarlowMedium_ttf, Resources::BarlowMedium_ttfSize),
        R::createSystemTypefaceFor (Resources::BarlowSemiBold_ttf, Resources::BarlowSemiBold_ttfSize),
        R::createSystemTypefaceFor (Resources::BarlowCondensedMedium_ttf, Resources::BarlowCondensedMedium_ttfSize),
        R::createSystemTypefaceFor (Resources::BarlowCondensedSemiBold_ttf, Resources::BarlowCondensedSemiBold_ttfSize)
    };
    return faces[(condensed ? 2 : 0) + (strong ? 1 : 0)];
}
}

juce::Font theme::body (float h, bool strong)  { return juce::Font (juce::FontOptions (face (false, strong)).withHeight (h)); }
juce::Font theme::label (float h, bool strong) { return juce::Font (juce::FontOptions (face (true, strong)).withHeight (h)); }

LookAndFeel::LookAndFeel()
    : LookAndFeel_V4 ({ theme::background, theme::panel, theme::raised, theme::line, theme::text,
                        theme::raised, theme::background, theme::amber, theme::text })
{
    setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::TextEditor::backgroundColourId, theme::background);
    setColour (juce::TextEditor::outlineColourId, theme::line);
    setColour (juce::TextEditor::focusedOutlineColourId, theme::amber);
    setColour (juce::TextEditor::highlightColourId, theme::amber.withAlpha (0.35f));
    setColour (juce::ComboBox::backgroundColourId, theme::raised);
    setColour (juce::PopupMenu::backgroundColourId, theme::raised);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, theme::amber);
    setColour (juce::PopupMenu::highlightedTextColourId, theme::background);
    setColour (juce::AlertWindow::backgroundColourId, theme::panel);
    setColour (juce::AlertWindow::outlineColourId, theme::line);
}

juce::Typeface::Ptr LookAndFeel::getTypefaceForFont (const juce::Font& f)
{
    if (f.getTypefaceName() == juce::Font::getDefaultSansSerifFontName())
        return face (false, f.isBold());
    return LookAndFeel_V4::getTypefaceForFont (f);
}

void LookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down)
{
    const auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    const auto usual = b.getToggleState() ? b.findColour (juce::TextButton::buttonOnColourId) : theme::raised;
    g.setColour (down ? theme::line : over ? usual.brighter (0.12f) : usual);
    g.fillRoundedRectangle (r, theme::corner);
}

void LookAndFeel::drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox&)
{
    g.setColour (theme::raised);
    g.fillRoundedRectangle (0, 0, (float) w, (float) h, theme::corner);
    juce::Path p;
    const auto x = (float) w - 14.0f, y = (float) h * 0.5f;
    p.startNewSubPath (x - 4, y - 2); p.lineTo (x, y + 2); p.lineTo (x + 4, y - 2);
    g.setColour (theme::dim);
    g.strokePath (p, juce::PathStrokeType (1.6f));
}

void LookAndFeel::drawScrollbar (juce::Graphics& g, juce::ScrollBar&, int x, int y, int w, int h, bool vertical,
                                 int start, int size, bool over, bool down)
{
    auto r = vertical ? juce::Rectangle<int> (x, start, w, size) : juce::Rectangle<int> (start, y, size, h);
    g.setColour (over || down ? theme::dim : theme::line);
    g.fillRoundedRectangle (r.toFloat().reduced (2.0f), 3.0f);
}

} // namespace ek
