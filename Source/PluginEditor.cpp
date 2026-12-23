#include "PluginEditor.h"
#include "PluginProcessor.h"

PluginEditor::PluginEditor(PluginProcessor& owner)
    : AudioProcessorEditor(owner), rack(owner), gateAttachment(owner.parameters, "gateEnabled", gate)
{
    addAndMakeVisible(load);
    addAndMakeVisible(remove);
    addAndMakeVisible(bypass);
    addAndMakeVisible(status);
    load.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser>("Choose a NAM model", juce::File(), "*.nam");
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [safe = juce::Component::SafePointer<PluginEditor>(this)](const juce::FileChooser& dialog)
            {
                if (safe && dialog.getResult() != juce::File())
                {
                    safe->error = safe->rack.loadModel(dialog.getResult());
                    safe->timerCallback();
                }
            });
    };
    remove.onClick = [this]
    {
        error = rack.removeModel() ? "" : "Chain busy. Retry after playback resumes.";
        timerCallback();
    };
    bypass.onClick = [this] { rack.bypassModel(bypass.getToggleState()); };
    timerCallback();
    startTimerHz(4);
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
    setResizeLimits(420, 410, 1600, 1000);
    setSize(600, 470);
}

void PluginEditor::timerCallback()
{
    const bool settled = rack.engine.chain().collectRetired();
    load.setEnabled(settled);
    remove.setEnabled(settled && rack.hasModel());
    bypass.setEnabled(rack.hasModel());
    bypass.setToggleState(rack.modelBypassed(), juce::dontSendNotification);
    const auto text = error.isEmpty() ? rack.modelStatus() : error;
    status.setText(text, juce::dontSendNotification);
    status.setTooltip(text);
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
    auto controls = area.removeFromTop(32);
    load.setBounds(controls.removeFromLeft(115).reduced(3));
    remove.setBounds(controls.removeFromRight(100).reduced(3));
    bypass.setBounds(controls);
    status.setBounds(area.removeFromTop(32));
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
