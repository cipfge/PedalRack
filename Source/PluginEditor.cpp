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
    setupIR();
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
    setResizeLimits(500, 610, 1600, 1000);
    setSize(680, 690);
}

void PluginEditor::timerCallback()
{
    const bool settled = rack.engine.chain().collectRetired();
    refreshIR(settled);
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
    orderLabel.setBounds(area.removeFromTop(25));
    auto rowIR = area.removeFromTop(32);
    addIR.setBounds(rowIR.removeFromLeft(60).reduced(2));
    deleteIR.setBounds(rowIR.removeFromRight(86).reduced(2));
    down.setBounds(rowIR.removeFromRight(62).reduced(2));
    up.setBounds(rowIR.removeFromRight(50).reduced(2));
    instances.setBounds(rowIR.reduced(2));
    rowIR = area.removeFromTop(32);
    wav.setBounds(rowIR.removeFromLeft(115).reduced(3));
    normalise.setBounds(rowIR.removeFromLeft(135));
    bypassIR.setBounds(rowIR);
    info.setBounds(area.removeFromTop(38));
    for (size_t i = 0; i < irSliders.size(); ++i)
    {
        auto row = area.removeFromTop(29);
        irLabels[i].setBounds(row.removeFromLeft(135));
        irSliders[i].setBounds(row);
    }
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


void PluginEditor::setupIR()
{
    addAndMakeVisible(instances);
    addAndMakeVisible(orderLabel);
    addAndMakeVisible(info);
    for (auto* button : { &addIR, &deleteIR, &up, &down, &wav })
        addAndMakeVisible(button);
    addAndMakeVisible(normalise);
    addAndMakeVisible(bypassIR);
    const auto selected = [this] { return static_cast<size_t>(instances.getSelectedItemIndex()); };
    instances.onChange = [this] { selectIR(instances.getSelectedItemIndex()); };
    addIR.onClick = [this]
    {
        if (rack.addIR())
            selectIR(static_cast<int>(rack.irSlots.size()) - 1);
    };
    deleteIR.onClick = [this, selected]
    {
        if (rack.removeIR(selected()))
            selectIR(0);
    };
    up.onClick = [this, selected] { rack.moveIR(selected(), -1); timerCallback(); };
    down.onClick = [this, selected] { rack.moveIR(selected(), 1); timerCallback(); };
    normalise.onClick = [this, selected]
    {
        rack.irSlots[selected()].controls->normalise(normalise.getToggleState());
        timerCallback();
    };
    bypassIR.onClick = [this, selected]
    {
        auto& slot = rack.irSlots[selected()];
        if (rack.engine.chain().setBypassed(slot.id, bypassIR.getToggleState()))
            slot.bypassed = bypassIR.getToggleState();
    };
    wav.onClick = [this, selected]
    {
        std::weak_ptr<IRControls> target = rack.irSlots[selected()].controls;
        chooser = std::make_unique<juce::FileChooser>("Choose an impulse response", juce::File(), "*.wav");
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [target](const juce::FileChooser& dialog)
            {
                if (auto controls = target.lock(); controls && dialog.getResult() != juce::File())
                    controls->load(dialog.getResult());
            });
    };
    constexpr std::array names { "IR gain", "Low-cut", "High-cut" };
    for (size_t i = 0; i < irSliders.size(); ++i)
    {
        auto& slider = irSliders[i];
        addAndMakeVisible(slider);
        addAndMakeVisible(irLabels[i]);
        irLabels[i].setText(names[i], juce::dontSendNotification);
        slider.setSliderStyle(juce::Slider::LinearHorizontal);
        slider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 100, 24);
        if (i == 0)
        {
            slider.setRange(-60, 24, 0.1);
            slider.setTextValueSuffix(" dB");
        }
        else
        {
            const int minimum = i == 1 ? 20 : 1000;
            slider.setRange(0, i == 1 ? 1000 : 20000, 1);
            slider.textFromValueFunction = [minimum](double v)
            {
                return v < minimum ? juce::String("Off") : juce::String(static_cast<int>(v)) + " Hz";
            };
        }
        slider.onValueChange = [this, selected, i]
        {
            if (selected() >= rack.irSlots.size())
                return;
            auto& params = *rack.irSlots[selected()].controls;
            const auto v = static_cast<float>(irSliders[i].getValue());
            if (i == 0) params.gainDb = v;
            if (i == 1) params.lowCut = v < 20 ? 0.0f : v;
            if (i == 2) params.highCut = v < 1000 ? 0.0f : v;
        };
    }
    selectIR(0);
}

void PluginEditor::selectIR(int index)
{
    instances.clear(juce::dontSendNotification);
    for (int i = 0; i < static_cast<int>(rack.irSlots.size()); ++i)
        instances.addItem("IR " + juce::String(i + 1), i + 1);
    instances.setSelectedItemIndex(rack.irSlots.empty() ? -1 : index, juce::dontSendNotification);
    const auto* params = rack.irSlots.empty() ? nullptr : rack.irSlots[static_cast<size_t>(index)].controls.get();
    irSliders[0].setValue(params ? params->gainDb.load() : 0, juce::dontSendNotification);
    irSliders[1].setValue(params ? params->lowCut.load() : 0, juce::dontSendNotification);
    irSliders[2].setValue(params ? params->highCut.load() : 0, juce::dontSendNotification);
    timerCallback();
}

void PluginEditor::refreshIR(bool settled)
{
    const auto order = rack.engine.chain().orderIds();
    juce::String path = "Input";
    for (const auto id : order)
    {
        const auto it = std::find_if(rack.irSlots.begin(), rack.irSlots.end(),
                                     [id](const auto& slot) { return slot.id == id; });
        path += it == rack.irSlots.end() ? " > NAM" : " > IR " + juce::String(1 + static_cast<int>(it - rack.irSlots.begin()));
    }
    orderLabel.setText(path + " > Output", juce::dontSendNotification);
    orderLabel.setTooltip(orderLabel.getText());
    const auto index = static_cast<size_t>(instances.getSelectedItemIndex());
    const auto* slot = index < rack.irSlots.size() ? &rack.irSlots[index] : nullptr;
    const auto pos = slot ? std::find(order.begin(), order.end(), slot->id) : order.end();
    addIR.setEnabled(settled && order.size() < SignalChain::capacity);
    deleteIR.setEnabled(settled && slot);
    up.setEnabled(settled && slot && pos != order.begin());
    down.setEnabled(settled && pos != order.end() && pos + 1 != order.end());
    for (auto& slider : irSliders)
        slider.setEnabled(slot != nullptr);
    instances.setEnabled(slot != nullptr);
    bypassIR.setEnabled(slot != nullptr);
    normalise.setEnabled(slot != nullptr);
    wav.setEnabled(slot != nullptr);
    const auto state = slot ? slot->controls->snapshot() : IRControls::State {};
    normalise.setToggleState(state.normalise, juce::dontSendNotification);
    bypassIR.setToggleState(slot && slot->bypassed, juce::dontSendNotification);
    juce::String text = slot ? "No impulse response loaded" : "Add an IR block to load a WAV";
    if (state.metadata.isNotEmpty())
        text = state.metadata;
    if (state.loading)
        text = "Loading " + state.file.getFileName() + "...";
    if (state.error.isNotEmpty())
        text = state.error + " " + state.metadata;
    info.setText(text, juce::dontSendNotification);
    info.setTooltip(text);
}
