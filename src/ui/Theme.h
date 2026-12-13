#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

namespace ek
{

/** Colours, type and shared drawing. Dim petrol surfaces that don't glare on a dark stage,
    ivory lettering, and one accent colour for each module. */
namespace theme
{
    inline const juce::Colour background { 0xff0d171c }, panel { 0xff15242b }, raised { 0xff1d323b },
                              line { 0xff2b4550 }, text { 0xfff1ecdf }, dim { 0xff93a9b2 },
                              amber { 0xffffb547 }, danger { 0xffff6b4a };
    constexpr float corner = 6.0f;

    /** Colour of the nth part of a keysplit. */
    inline juce::Colour part (int i)
    {
        static constexpr juce::uint32 colours[] { 0xffffb547, 0xff5fc9e8, 0xfff08fb0, 0xff8fd98a,
                                                  0xffb79cff, 0xffff8159, 0xffe6dd6a, 0xff6fa0ff };
        return juce::Colour (colours[i % 8]);
    }

    juce::Font body (float height, bool strong = false);
    juce::Font label (float height, bool strong = false); // condensed, for panel lettering
}

class LookAndFeel final : public juce::LookAndFeel_V4
{
public:
    LookAndFeel();

    juce::Typeface::Ptr getTypefaceForFont (const juce::Font&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    juce::Font getTextButtonFont (juce::TextButton&, int) override { return theme::label (16.0f, true); }
    juce::Font getComboBoxFont (juce::ComboBox&) override          { return theme::label (15.0f); }
    juce::Font getPopupMenuFont() override                         { return theme::body (16.0f); }
    juce::Font getLabelFont (juce::Label&) override                { return theme::body (15.0f); }
    juce::Font getAlertWindowTitleFont() override                  { return theme::body (20.0f, true); }
    juce::Font getAlertWindowMessageFont() override                { return theme::body (15.0f); }
    void drawComboBox (juce::Graphics&, int w, int h, bool, int, int, int, int, juce::ComboBox&) override;
    void drawScrollbar (juce::Graphics&, juce::ScrollBar&, int x, int y, int w, int h, bool vertical,
                        int thumbStart, int thumbSize, bool over, bool down) override;
};

} // namespace ek
