#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

class RackLook final : public juce::LookAndFeel_V4
{
public:
    inline static const juce::Colour cyan { 0xff28eeef }, muted { 0xffa4adb6 }, line { 0xff424951 };
    RackLook();
    bool minimal = false;
    juce::Colour accent() const { return minimal ? juce::Colour(0xff99f5cc) : cyan; }
    juce::Slider::SliderLayout getSliderLayout(juce::Slider&) override;
    struct PedalArt { const char* label; juce::Colour body; int knobs = 3; };
    void drawPedal(juce::Graphics&, juce::Rectangle<int>, PedalArt, juce::Colour, bool bypass);
    static void drawModule(juce::Graphics&, juce::Rectangle<int>, bool cabinet, juce::Colour);
    void drawRotarySlider(juce::Graphics&, int, int, int, int, float, float, float, juce::Slider&) override;
    void drawToggleButton(juce::Graphics&, juce::ToggleButton&, bool, bool) override;
    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour&, bool, bool) override;
    juce::Font getTextButtonFont(juce::TextButton&, int) override;
    void power(juce::Graphics&, juce::Point<float>, bool);
};
