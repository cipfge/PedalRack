#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

class RackLook final : public juce::LookAndFeel_V4
{
public:
    inline static const juce::Colour cyan { 0xff28eeef }, muted { 0xffa4adb6 }, line { 0xff424951 };
    RackLook();
    void drawRotarySlider(juce::Graphics&, int, int, int, int, float, float, float, juce::Slider&) override;
    void drawToggleButton(juce::Graphics&, juce::ToggleButton&, bool, bool) override;
    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour&, bool, bool) override;
    juce::Font getTextButtonFont(juce::TextButton&, int) override;
    static void power(juce::Graphics&, juce::Point<float>, bool);
};
