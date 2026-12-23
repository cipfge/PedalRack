#include "PluginEditor.h"
#include "PluginProcessor.h"

PluginEditor::PluginEditor(PluginProcessor& processorRef)
    : AudioProcessorEditor(processorRef), owner(processorRef), rack(owner.rack),
      gateAttachment(owner.parameters, "gateEnabled", gate)
{
    setupChain();
    refresh();
    startTimerHz(8);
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
    setResizeLimits(570, 600, 1600, 1000);
    setSize(710, 640);
}

void PluginEditor::timerCallback()
{
    refresh();
}

void PluginEditor::changed()
{
    owner.updateHostDisplay(juce::AudioProcessorListener::ChangeDetails().withNonParameterStateChanged(true));
    refresh();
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
    diagnostics.setBounds(area.removeFromBottom(24));
    orderLabel.setBounds(area.removeFromTop(25));
    auto rowIR = area.removeFromTop(34);
    addNam.setBounds(rowIR.removeFromLeft(80).reduced(2));
    addIR.setBounds(rowIR.removeFromLeft(60).reduced(2));
    instances.setBounds(rowIR.reduced(2));
    rowIR = area.removeFromTop(34);
    for (auto* button : { &load, &up, &down, &copy, &remove })
        button->setBounds(rowIR.removeFromLeft(100).reduced(2));
    rowIR = area.removeFromTop(30);
    bypass.setBounds(rowIR.removeFromLeft(120));
    normalise.setBounds(rowIR.removeFromLeft(135));
    lite.setBounds(rowIR);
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

void PluginEditor::setupChain()
{
    addAndMakeVisible(instances);
    addAndMakeVisible(orderLabel);
    addAndMakeVisible(info);
    addAndMakeVisible(diagnostics);
    for (auto* button : { &addNam, &addIR, &remove, &copy, &up, &down, &load })
        addAndMakeVisible(button);
    for (auto* button : { &bypass, &normalise, &lite })
        addAndMakeVisible(button);
    instances.onChange = [this]
    {
        const auto i = static_cast<size_t>(instances.getSelectedItemIndex());
        if (i < rows.size())
            selected = rows[i].key;
        refresh();
    };
    addNam.onClick = [this] { selected = rack.add(Rack::Type::nam); changed(); };
    addIR.onClick = [this] { selected = rack.add(Rack::Type::ir); changed(); };
    remove.onClick = [this] { rack.remove(selected); changed(); };
    copy.onClick = [this] { selected = rack.duplicate(selected); changed(); };
    up.onClick = [this] { rack.move(selected, -1); changed(); };
    down.onClick = [this] { rack.move(selected, 1); changed(); };
    bypass.onClick = [this] { rack.bypass(selected, bypass.getToggleState()); changed(); };
    lite.onClick = [this] { rack.selectLite(selected, lite.getToggleState()); changed(); };
    normalise.onClick = [this]
    {
        if (ir)
            ir->normalise(normalise.getToggleState());
        changed();
    };
    load.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser>(ir ? "Choose an impulse response" : "Choose a NAM model",
                                                       juce::File(), ir ? "*.wav" : "*.nam");
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [safe = juce::Component::SafePointer<PluginEditor>(this), key = selected](const juce::FileChooser& dialog)
            {
                if (safe && safe->rack.load(key, dialog.getResult()))
                    safe->changed();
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
        slider.onValueChange = [this, i]
        {
            if (!ir)
                return;
            auto& params = *ir;
            const auto v = static_cast<float>(irSliders[i].getValue());
            if (i == 0) params.gainDb = v;
            if (i == 1) params.lowCut = v < 20 ? 0.0f : v;
            if (i == 2) params.highCut = v < 1000 ? 0.0f : v;
            changed();
        };
    }
}

void PluginEditor::refresh()
{
    rows = rack.items();
    const auto hz = owner.hostRate();
    const auto latency = owner.getLatencySamples();
    juce::String stats = juce::String(hz, 0) + " Hz   |   " + juce::String(owner.lastBufferSize())
        + " frames   |   DSP " + juce::String(owner.processingLoad(), 1) + "%   |   "
        + juce::String(latency) + " samples (" + juce::String(1000.0 * latency / std::max(1.0, hz), 2) + " ms)";
    if (owner.engine.isRestoring())
        stats = "Muted during recall - wait, relink or bypass missing files";
    diagnostics.setText(stats, juce::dontSendNotification);
    const auto count = static_cast<int>(rows.size());
    const bool space = rows.size() < SignalChain::capacity;
    juce::String path = "Input";
    int index = 0;
    juce::StringArray names;
    for (int i = 0; i < count; ++i)
    {
        const auto& row = rows[static_cast<size_t>(i)];
        if (row.key == selected)
            index = i;
        const juce::String kind = row.ir ? "IR" : "NAM";
        path += " > " + kind + (row.a2 ? (row.lite ? " Lite" : " Full") : "") + (row.bypass ? " (off)" : "");
        names.add(juce::String(i + 1) + ". " + kind + "   " + row.file.getFileName());
    }
    if (names != displayed)
    {
        displayed = names;
        instances.clear(juce::dontSendNotification);
        instances.addItemList(names, 1);
    }
    instances.setSelectedItemIndex(count ? index : -1, juce::dontSendNotification);
    orderLabel.setText(path + " > Output", juce::dontSendNotification);
    orderLabel.setTooltip(orderLabel.getText());
    const auto* row = count ? &rows[static_cast<size_t>(index)] : nullptr;
    selected = row ? row->key : Rack::Key {};
    ir = row ? row->ir : nullptr;
    addIR.setEnabled(space);
    addNam.setEnabled(space);
    remove.setEnabled(row != nullptr);
    copy.setEnabled(row && space);
    up.setEnabled(index > 0);
    down.setEnabled(index + 1 < count);
    load.setEnabled(row != nullptr);
    load.setButtonText(ir ? "Load WAV" : "Load NAM");
    bypass.setEnabled(row != nullptr);
    bypass.setToggleState(row && row->bypass, juce::dontSendNotification);
    normalise.setVisible(ir != nullptr);
    normalise.setToggleState(ir && ir->snapshot().normalise, juce::dontSendNotification);
    lite.setVisible(row && row->a2);
    lite.setEnabled(row && !row->loading);
    lite.setToggleState(row && row->lite, juce::dontSendNotification);
    lite.setButtonText(row && row->lite ? "A2 Lite" : "A2 Full (check for Lite)");
    juce::String text = "Add a NAM or IR block";
    if (row)
    {
        text = row->file == juce::File() ? "No file loaded" : row->file.getFileName();
        if (row->status.isNotEmpty())
            text = row->status;
        if (row->loading)
            text = "Loading " + row->file.getFileName();
    }
    info.setText(text, juce::dontSendNotification);
    info.setTooltip(text + (row ? "\n" + row->file.getFullPathName() : ""));
    for (size_t i = 0; i < irSliders.size(); ++i)
    {
        irSliders[i].setEnabled(ir != nullptr);
        irLabels[i].setEnabled(ir != nullptr);
        if (!irSliders[i].isMouseButtonDown())
        {
            const float value = !ir ? 0 : i == 0 ? ir->gainDb.load() : i == 1 ? ir->lowCut.load() : ir->highCut.load();
            irSliders[i].setValue(value, juce::dontSendNotification);
        }
    }
}
