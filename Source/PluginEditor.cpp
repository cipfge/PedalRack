#include "PluginEditor.h"
#include "PluginProcessor.h"

PluginEditor::PluginEditor(PluginProcessor& owner)
    : AudioProcessorEditor(owner), gateAttachment(owner.parameters, "gateEnabled", gate)
{
    addAndMakeVisible(gate);
    constexpr std::array ids { "inputGain", "gateThreshold", "gateAttack",
                               "gateRelease", "gateHysteresis", "outputGain" };
    for (size_t i = 0; i < ids.size(); ++i)
    {
        auto* parameter = owner.parameters.getParameter(ids[i]);
        labels[i].setText(parameter->getName(64), juce::dontSendNotification);
        addAndMakeVisible(labels[i]);
        auto& slider = sliders[i];
        slider.setSliderStyle(juce::Slider::LinearHorizontal);
        slider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 100, 24);
        slider.setTextValueSuffix(" " + parameter->getLabel());
        addAndMakeVisible(slider);
        attachments[i] = std::make_unique<State::SliderAttachment>(owner.parameters, ids[i], slider);
    }
    setResizable(true, true);
    setResizeLimits(400, 340, 1600, 1000);
    setSize(600, 400);
}

void PluginEditor::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xff191c21));
    g.setColour(juce::Colours::white);
    g.setFont(26.0f);
    g.drawText(JucePlugin_Name, getLocalBounds().removeFromTop(52), juce::Justification::centred);
}

void PluginEditor::resized()
{
    auto area = getLocalBounds().reduced(18, 12);
    area.removeFromTop(42);
    const int height = area.getHeight() / 7;
    for (size_t i = 0; i < sliders.size(); ++i)
    {
        if (i == 1)
            gate.setBounds(area.removeFromTop(height));
        auto row = area.removeFromTop(height);
        labels[i].setBounds(row.removeFromLeft(135));
        sliders[i].setBounds(row);
    }
}
