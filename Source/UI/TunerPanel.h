#pragma once

#include "RackLook.h"
#include "../DSP/Tuner.h"

class TunerPanel final : public juce::Component
{
public:
    TunerPanel(Tuner&, RackLook&);
    ~TunerPanel() override;
    juce::Slider reference;
    void open(bool);
    void update(double rate);
    void paint(juce::Graphics&) override;

private:
    Tuner& tuner;
    RackLook& look;
    juce::ToggleButton mute { "Mute output" };
    double midiNote() const;
    double frequency = 0;
    double lastUpdate = 0;
    float angle = 0;
    int missing = 0;
};
