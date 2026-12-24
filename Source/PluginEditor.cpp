#include "PluginEditor.h"
#include "Presets.h"
#include "UI/TunerPanel.h"
#include "PluginProcessor.h"
#include <RackArt.h>

using namespace juce;

namespace
{
constexpr int designWidth = 1120, designHeight = 700;
constexpr int visibleBlocks = 10;
constexpr int calibrationX = 585;
constexpr auto inputKey = "input";
constexpr auto outputKey = "output";

void text(Graphics& g, const String& s, Rectangle<int> area, float size,
          Colour colour = Colours::white, int alignment = Justification::centred, int style = Font::bold)
{
    g.setColour(colour);
    g.setFont(FontOptions(size, style));
    g.drawText(s, area, alignment, true);
}

File themeFile()
{
    return File::getSpecialLocation(File::userApplicationDataDirectory).getChildFile("PedalRack/theme.txt");
}

String pedalName(Rack::Type type)
{
    if (type == Rack::Type::bluesOverdrive) return "Blues Overdrive";
    if (type == Rack::Type::transparentOverdrive) return "Transparent Overdrive";
    if (type == Rack::Type::highGainDistortion) return "High-Gain Distortion";
    if (type == Rack::Type::metalDistortion) return "Metal Distortion";
    if (type == Rack::Type::reverb) return "Reverb";
    if (type == Rack::Type::fuzz) return "Fuzz";
    if (type == Rack::Type::chorus) return "Chorus";
    if (type == Rack::Type::phaser) return "Phaser";
    if (type == Rack::Type::flanger) return "Flanger";
    if (type == Rack::Type::delay) return "Analog Delay";
    if (type == Rack::Type::eq) return "Graphic EQ";
    if (type == Rack::Type::compressor) return "Compressor";
    return type == Rack::Type::distortion ? "Distortion" : "Overdrive";
}

RackLook::PedalArt pedalArt(Rack::Type type)
{
    if (type == Rack::Type::bluesOverdrive) return { "BLUES", Colour(0xff2255aa), 3 };
    if (type == Rack::Type::transparentOverdrive) return { "GOLD", Colour(0xffbf892f), 3 };
    if (type == Rack::Type::highGainDistortion) return { "HI-GAIN", Colour(0xff28272b), 3 };
    if (type == Rack::Type::metalDistortion) return { "METAL", Colour(0xff303238), 4 };
    if (type == Rack::Type::nam) return { "NAM", Colour(0xff7546bc), 3 };
    if (type == Rack::Type::reverb) return { "VERB", Colour(0xff454d64), 3 };
    if (type == Rack::Type::fuzz) return { "FUZZ", Colour(0xff188e97), 2 };
    if (type == Rack::Type::chorus) return { "CHORUS", Colour(0xff387db3), 2 };
    if (type == Rack::Type::phaser) return { "PHASE", Colour(0xffe96a1d), 1 };
    if (type == Rack::Type::flanger) return { "FLANGE", Colour(0xff58616a), 4 };
    if (type == Rack::Type::delay) return { "DELAY", Colour(0xff19744b), 3 };
    if (type == Rack::Type::eq) return { "EQ", Colour(0xff63748c), 0 };
    if (type == Rack::Type::compressor) return { "COMP", Colour(0xffcf3039), 2 };
    if (type == Rack::Type::distortion) return { "DIST", Colour(0xffe4ae24), 2 };
    return { "OD", Colour(0xff199865) };
}

String blockLabel(const Rack::Item& item, bool compact)
{
    if (item.type == Rack::Type::nam)
    {
        if (item.namStyle == Rack::NamStyle::pedal)
            return compact ? "Pedal" : "NAM Pedal";
        return compact ? "Amp" : "NAM Amp";
    }
    if (item.ir)
        return "IR";
    return compact ? String(pedalArt(item.type).label) : pedalName(item.type);
}

void knob(Slider& s)
{
    s.setSliderStyle(Slider::RotaryHorizontalVerticalDrag);
    s.setRotaryParameters(3.93f, 8.64f, true);
    s.setTextBoxStyle(Slider::TextBoxBelow, false, 112, 28);
    s.setMouseDragSensitivity(190);
}
}

class PluginEditor::View final : public Component, private Timer, public FileDragAndDropTarget
{
public:
    View(PluginProcessor&, Theme);
    ~View() override { stopTimer(); setLookAndFeel(nullptr); }
    void paint(Graphics&) override;
    void mouseMove(const MouseEvent& e) override
    {
        const auto i = slotAt(e.getPosition());
        const bool meter = e.x < 115 || e.x >= 1005;
        const bool slot = two || i >= 0 || addBox(true).contains(e.getPosition())
                                 || addBox(false).contains(e.getPosition());
        setMouseCursor(e.y >= 60 && e.y <= 325 && (meter || slot) ? MouseCursor::PointingHandCursor
                                                                : MouseCursor::NormalCursor);
    }
    void mouseDown(const MouseEvent&) override;
    void mouseDrag(const MouseEvent&) override;
    void mouseUp(const MouseEvent&) override;
    void mouseDoubleClick(const MouseEvent&) override;
    bool isInterestedInFileDrag(const StringArray&) override;
    void filesDropped(const StringArray&, int, int) override;

private:
    void timerCallback() override;
    void refresh();
    void applyTheme(Theme);
    void changed();
    void select(const Rack::Key&);
    void add(Rack::Type, bool front = false, Rack::NamStyle = Rack::NamStyle::amp);
    void showMenu(bool adding, bool front = false);
    Rectangle<int> addBox(bool front) const
    {
        if (rows.size() >= SignalChain::capacity)
            return {};
        if (two)
            return { front ? 158 : 713, lower ? 232 : 102, 43, 43 };
        return { front ? 130 : 926, 142, 64, 64 };
    }
    int tileCount() const { return std::min(visibleBlocks, static_cast<int>(rows.size())); }
    void drawMeters(Graphics&, int, bool);
    void drawChain(Graphics&);
    void drawPanel(Graphics&);
    int slotAt(Point<int>) const;
    Rectangle<int> dragTile(int i) const;
    int dropIndex(Point<int>) const;
    void drawDrop(Graphics&);
    Point<int> dragPosition;
    int index() const;
    Rectangle<int> tile(int) const;
    Rectangle<int> powerBox(int) const;

    RackLook look;
    PluginProcessor& owner;
    TextButton rackPresets { "Rack presets" }, effectPresets { "Effect presets" };
    ValueTree previousRack;
    std::jthread presetWorker;
    void presetMenu(bool global);
    void choosePresetFile(bool save, const File&, const ValueTree&, const Rack::Key&, bool bottom);
    void applyPreset(const ValueTree&, const Rack::Key&, bool bottom);
    TextButton tunerButton { "Tuner" };
    TunerPanel tunerPanel { owner.tuner, look };
    AudioProcessorValueTreeState::SliderAttachment tunerReference { owner.parameters, "tunerReference", tunerPanel.reference };
    TextButton copyLane { "Copy A to B" };
    bool two = false, lower = false;
    int otherFirst = 0;
    std::vector<Rack::Item> otherRows;
    Rack& rack() const { return lower ? owner.rackB : owner.rack; }
    void chooseLane(bool);
    void drawDual(Graphics&);
    Rectangle<int> laneTile(int column, bool bottom, int count) const
    {
        const int step = 512 / std::clamp(count, 4, visibleBlocks);
        return { 203 + column * step, bottom ? 202 : 72, step - (step < 100 ? 5 : 8), 103 };
    }
    void copyUpper();
    struct Strip
    {
        TextButton back { "<" }, forward { ">" };
        Slider gain, pan;
        ToggleButton mute { "Mute" }, bypass { "Bypass" };
        std::unique_ptr<AudioProcessorValueTreeState::SliderAttachment> gainLink, panLink;
        std::unique_ptr<AudioProcessorValueTreeState::ButtonAttachment> muteLink, bypassLink;
    };
    std::array<Strip, 2> strips;
    Rack::Key selected, dragging;
    std::shared_ptr<IRControls> ir;
    std::shared_ptr<DriveControls> pedal;
    std::shared_ptr<CompressorControls> compressor;
    std::array<Slider, 4> sweepSliders;
    std::atomic<float>* sweepParameter(size_t i) const
    {
        const int selectedIndex = index();
        if (selectedIndex < 0)
            return nullptr;
        const auto& item = rows[static_cast<size_t>(selectedIndex)];
        if (item.phaser && i == 2)
            return &item.phaser->speed;
        if (auto& f = item.flanger)
            return std::array { &f->manual, &f->width, &f->speed, &f->regen }[i];
        return nullptr;
    }
    std::shared_ptr<ChorusControls> chorus;
    std::shared_ptr<ReverbControls> reverb;
    ComboBox reverbMode;
    std::shared_ptr<DelayControls> delay;
    std::array<Slider, 3> delaySliders;
    ToggleButton fuzzBuffer { "Buffer" };
    ToggleButton modulation { "MOD" };
    std::shared_ptr<EQControls> eq;
    std::array<Slider, EQControls::keys.size()> eqSliders;
    std::array<Slider, 6> pedalSliders;
    std::atomic<float>& driveParameter(size_t i) const
    {
        return *std::array { &pedal->drive, &pedal->tone, &pedal->levelDb,
                             &pedal->middle, &pedal->midFrequency, &pedal->high }[i];
    }
    ToggleButton calibrate { "Input calibration" };
    ComboBox outputMode;
    ComboBox irLength, lowSlope, highSlope;
    ToggleButton invertIR { "Invert polarity" };
    TextButton previousIR { "<" }, nextIR { ">" };
    ToggleButton namEQSwitch { "EQ" };
    std::array<Slider, 3> namEQKnobs;
    std::shared_ptr<NamEQControls> namEQ;
    Slider interfaceInput;
    std::vector<Rack::Item> rows;
    Image amp, cabinet;
    int first = 0, drop = -1, tick = 0;
    std::array<float, 4> levels {};
    std::array<bool, 2> clipped {};
    ComboBox theme;
    TextButton remove { "Remove" }, copy { "Duplicate" },
               up { "Move left" }, down { "Move right" }, load, prev { "<" }, next { ">" };
    ToggleButton mono { "Mono (L)" }, enabled, normalise { "Normalize" }, lite { "Use A2 Lite" }, gate { "Noise gate" };
    std::unique_ptr<FileChooser> chooser;
    Label info, diagnostics;
    std::array<Slider, 3> irSliders;
    std::array<Slider, 6> sliders;
    using State = AudioProcessorValueTreeState;
    std::array<std::unique_ptr<State::SliderAttachment>, 6> attachments;
    State::SliderAttachment inputReferenceAttachment;
    State::ButtonAttachment gateAttachment, monoAttachment;
};

PluginEditor::PluginEditor(PluginProcessor& p, Theme style)
    : AudioProcessorEditor(p), view(std::make_unique<View>(p, style))
{
    addAndMakeVisible(*view);
    setResizable(true, true);
    setResizeLimits(800, 500, 2016, 1260);
    getConstrainer()->setFixedAspectRatio(1.6);
    setSize(designWidth, designHeight);
}

PluginEditor::~PluginEditor() = default;

void PluginEditor::resized()
{
    view->setTransform(AffineTransform::scale(getWidth() / static_cast<float>(designWidth),
                                              getHeight() / static_cast<float>(designHeight)));
}

PluginEditor::View::View(PluginProcessor& p, Theme style)
    : owner(p), amp(ImageCache::getFromMemory(RackArt::NAM_png, RackArt::NAM_pngSize)),
      cabinet(ImageCache::getFromMemory(RackArt::IR_png, RackArt::IR_pngSize)),
      inputReferenceAttachment(owner.parameters, "interfaceInput", interfaceInput),
      gateAttachment(owner.parameters, "gateEnabled", gate),
      monoAttachment(owner.parameters, "monoInput", mono)
{
    setSize(designWidth, designHeight);
    setOpaque(true);
    setLookAndFeel(&look);
    for (auto* b : { &remove, &copy, &up, &down, &load, &prev, &next })
        addAndMakeVisible(b);
    for (auto* b : { &enabled, &normalise, &lite, &gate })
        addAndMakeVisible(b);
    addAndMakeVisible(info);
    addAndMakeVisible(diagnostics);
    info.setColour(Label::textColourId, RackLook::muted);
    info.setFont(FontOptions(15));
    diagnostics.setFont(FontOptions(16));
    diagnostics.setBounds(20, 659, 910, 37);
    prev.setBounds(116, 281, 35, 33);
    next.setBounds(969, 281, 35, 33);
    enabled.setBounds(30, 341, 50, 42);
    mono.onClick = [this] { refresh(); };
    addChildComponent(copyLane);
    copyLane.setBounds(485, 11, 125, 34);
    addAndMakeVisible(rackPresets);
    rackPresets.setBounds(323, 11, 150, 34);
    rackPresets.onClick = [this] { presetMenu(true); };
    addChildComponent(effectPresets);
    effectPresets.setBounds(430, 345, 178, 34);
    effectPresets.onClick = [this] { presetMenu(false); };
    copyLane.onClick = [this] { copyUpper(); };
    for (size_t i = 0; i < strips.size(); ++i)
    {
        auto& strip = strips[i];
        const int y = i == 0 ? 72 : 202;
        const String suffix = i == 0 ? "A" : "B";
        for (auto* button : { &strip.back, &strip.forward })
        {
            const bool forward = button == &strip.forward;
            addChildComponent(*button);
            button->setBounds(forward ? 717 : 162, y + 74, 35, 30);
            button->setName("Scroll " + suffix + (forward ? " right" : " left"));
            button->onClick = [this, bottom = i == 1, forward]
            {
                auto& offset = bottom == lower ? first : otherFirst;
                offset += forward ? 1 : -1;
                refresh();
            };
        }
        for (auto* control : { &strip.gain, &strip.pan })
        {
            addChildComponent(control);
            control->setSliderStyle(Slider::LinearHorizontal);
            control->setTextBoxStyle(Slider::TextBoxRight, false, 65, 26);
            control->setBounds(812, y + (control == &strip.gain ? 0 : 35), 182, 29);
        }
        strip.gainLink = std::make_unique<State::SliderAttachment>(owner.parameters, "gain" + suffix, strip.gain);
        strip.panLink = std::make_unique<State::SliderAttachment>(owner.parameters, "pan" + suffix, strip.pan);
        strip.gain.setNumDecimalPlacesToDisplay(1);
        strip.gain.setTextValueSuffix(" dB");
        strip.pan.textFromValueFunction = [](double value)
        {
            const int v = roundToInt(value);
            return v == 0 ? String("C") : String(v < 0 ? "L " : "R ") + String(std::abs(v));
        };
        strip.pan.valueFromTextFunction = [](const String& value)
        {
            return (value.containsIgnoreCase("L") ? -1.0 : 1.0) * value.retainCharacters("-0123456789.").getDoubleValue();
        };
        strip.pan.updateText();
        addChildComponent(strip.mute);
        addChildComponent(strip.bypass);
        strip.mute.setBounds(762, y + 67, 110, 36);
        strip.bypass.setBounds(875, y + 67, 123, 36);
        strip.muteLink = std::make_unique<State::ButtonAttachment>(owner.parameters, "mute" + suffix, strip.mute);
        strip.bypassLink = std::make_unique<State::ButtonAttachment>(owner.parameters, "bypass" + suffix, strip.bypass);
    }
    mono.setBounds(966, 8, 145, 40);
    addChildComponent(mono);
    gate.setBounds(878, 342, 190, 40);
    int left = 639;
    for (auto* b : { &up, &down, &copy, &remove })
    {
        b->setBounds(left, 345, 108, 34);
        left += 115;
    }
    prev.onClick = [this] { first = std::max(0, first - 1); refresh(); };
    next.onClick = [this] { ++first; refresh(); };
    remove.onClick = [this] { rack().remove(selected); selected.clear(); changed(); };
    copy.onClick = [this] { select(rack().duplicate(selected)); changed(); };
    up.onClick = [this] { rack().move(selected, -1); select(selected); changed(); };
    down.onClick = [this] { rack().move(selected, 1); select(selected); changed(); };
    enabled.onClick = [this] { rack().bypass(selected, !enabled.getToggleState()); changed(); };
    lite.onClick = [this] { rack().selectLite(selected, lite.getToggleState()); changed(); };
    for (auto* button : { &previousIR, &nextIR })
    {
        addChildComponent(button);
        const int direction = button == &previousIR ? -1 : 1;
        button->setBounds(direction < 0 ? 270 : 506, 453, 34, 44);
        button->setTooltip(direction < 0 ? "Previous WAV" : "Next WAV");
        button->onClick = [this, direction]
        {
            if (!ir)
                return;
            if (rack().load(selected, ir->adjacentFile(direction)))
                changed();
        };
    }
    addChildComponent(invertIR);
    invertIR.setBounds(274, 593, 230, 34);
    invertIR.onClick = [this] { if (ir) ir->inverted = invertIR.getToggleState(); };
    for (auto* box : { &lowSlope, &highSlope, &irLength })
    {
        addChildComponent(box);
        box->setBounds(box == &lowSlope ? 583 : box == &highSlope ? 753 : 923, 598, 148, 32);
        box->setColour(ComboBox::backgroundColourId, Colour(0xff202224));
        box->setColour(ComboBox::outlineColourId, RackLook::line);
        if (box == &irLength)
        {
            box->setName("IR length in source samples");
            box->addItem("Full length", 1);
            for (int length : { 1024, 2048, 4096 })
                box->addItem(String(length) + " samples", length);
            box->onChange = [this] { if (ir) ir->setLength(irLength.getSelectedId()); };
        }
        else
        {
            box->setName(box == &lowSlope ? "Low cut slope" : "High cut slope");
            for (int slope : { 6, 12, 18, 24 })
                box->addItem(String(slope) + " dB/oct", slope);
            box->onChange = [this, box]
            {
                if (ir)
                    (box == &lowSlope ? ir->lowSlope : ir->highSlope) = box->getSelectedId();
            };
        }
    }
    normalise.onClick = [this]
    {
        if (ir)
            ir->normalise(normalise.getToggleState());
        changed();
    };
    load.onClick = [this]
    {
        if (!load.isVisible())
            return;
        chooser = std::make_unique<FileChooser>(ir ? "Choose an impulse response" : "Choose a NAM model",
                                                File(), ir ? "*.wav" : "*.nam");
        chooser->launchAsync(FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
            [safe = SafePointer<View>(this), key = selected, bottom = lower](const FileChooser& dialog)
            {
                if (safe && (bottom ? safe->owner.rackB : safe->owner.rack).load(key, dialog.getResult()))
                    safe->changed();
            });
    };
    constexpr std::array ids { "inputGain", "gateThreshold", "gateAttack",
                               "gateRelease", "gateHysteresis", "outputGain" };
    for (size_t i = 0; i < ids.size(); ++i)
    {
        auto& slider = sliders[i];
        slider.setComponentID(ids[i]);
        addAndMakeVisible(slider);
        knob(slider);
        const auto* param = owner.parameters.getParameter(ids[i]);
        slider.setTextValueSuffix(" " + param->getLabel());
        slider.setBounds(i == 5 ? 480 : 48 + static_cast<int>(i) * 216, 444, 160, 181);
        attachments[i] = std::make_unique<State::SliderAttachment>(owner.parameters, ids[i], slider);
    }
    gate.onStateChange = [this]
    {
        const bool on = gate.getToggleState();
        for (size_t i = 1; i <= 4; ++i)
        {
            sliders[i].setEnabled(on);
            sliders[i].setAlpha(on ? 1.0f : 0.4f);
        }
        repaint(238, 405, 865, 36);
    };
    gate.onStateChange();
    for (size_t i = 0; i < irSliders.size(); ++i)
    {
        auto& slider = irSliders[i];
        addAndMakeVisible(slider);
        knob(slider);
        slider.setBounds(i == 0 ? 923 : i == 1 ? 583 : 753, 439, 148, 151);
        constexpr std::array defaults { 0.0f, IRControls::defaultLowCut, IRControls::defaultHighCut };
        slider.setDoubleClickReturnValue(true, defaults[i]);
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
        slider.updateText();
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
    addChildComponent(reverbMode);
    reverbMode.setName("Reverb mode");
    reverbMode.setBounds(68, 586, 208, 38);
    for (auto name : ReverbControls::names)
        reverbMode.addItem(name, reverbMode.getNumItems() + 1);
    reverbMode.onChange = [this]
    {
        if (reverb && reverbMode.getSelectedItemIndex() >= 0)
        {
            reverb->mode = reverbMode.getSelectedItemIndex();
            changed();
        }
    };
    addChildComponent(fuzzBuffer);
    fuzzBuffer.setBounds(112, 586, 144, 40);
    fuzzBuffer.onClick = [this]
    {
        if (pedal && fuzzBuffer.isVisible())
        {
            pedal->buffered = fuzzBuffer.getToggleState();
            changed();
        }
    };
    for (size_t i = 0; i < sweepSliders.size(); ++i)
    {
        auto& slider = sweepSliders[i];
        addChildComponent(slider);
        knob(slider);
        slider.setRange(0, 10, 0.1);
        slider.setDoubleClickReturnValue(true, 5);
        slider.onValueChange = [this, i]
        {
            if (auto* value = sweepParameter(i))
            {
                *value = static_cast<float>(sweepSliders[i].getValue());
                changed();
            }
        };
    }
    addChildComponent(modulation);
    modulation.setBounds(112, 586, 128, 40);
    modulation.onClick = [this]
    {
        if (delay)
            delay->mod = modulation.getToggleState();
        changed();
    };
    for (size_t i = 0; i < delaySliders.size(); ++i)
    {
        auto& slider = delaySliders[i];
        addChildComponent(slider);
        knob(slider);
        slider.setBounds(400 + static_cast<int>(i) * 233, 444, 170, 181);
        if (i == 2)
        {
            slider.setRange(20, 600, 1);
            slider.setTextValueSuffix(" ms");
        }
        else
            slider.setRange(0, 10, 0.1);
        slider.setDoubleClickReturnValue(true, i == 2 ? 300 : i == 0 ? 4 : 3);
        slider.onValueChange = [this, i]
        {
            if (!delay)
                return;
            auto& target = i == 0 ? delay->regen : i == 1 ? delay->mix : delay->timeMs;
            target = static_cast<float>(delaySliders[i].getValue());
            changed();
        };
    }
    for (size_t i = 0; i < eqSliders.size(); ++i)
    {
        auto& slider = eqSliders[i];
        addChildComponent(slider);
        slider.setSliderStyle(Slider::LinearVertical);
        slider.setRange(-15, 15, 0.1);
        slider.setDoubleClickReturnValue(true, 0);
        slider.setTextBoxStyle(Slider::TextBoxBelow, false, 84, 26);
        slider.setTextValueSuffix(" dB");
        slider.setBounds(198 + 108 * static_cast<int>(i) + (i == 7 ? 30 : 0), 435, 92, 192);
        slider.onValueChange = [this, i]
        {
            if (eq)
            {
                eq->db[i] = static_cast<float>(eqSliders[i].getValue());
                changed();
            }
        };
    }
    for (size_t i = 0; i < pedalSliders.size(); ++i)
    {
        auto& slider = pedalSliders[i];
        addAndMakeVisible(slider);
        knob(slider);
        slider.setRange(0, 10, 0.1);
        slider.setNumDecimalPlacesToDisplay(1);
        slider.setDoubleClickReturnValue(true, 5.0);
        if (i == 4)
        {
            slider.textFromValueFunction = [](double v)
            {
                return String(roundToInt(200 * std::pow(25., v / 10))) + " Hz";
            };
            slider.valueFromTextFunction = [](const String& s)
            {
                return 10 * std::log(std::clamp(s.getDoubleValue(), 200., 5000.) / 200.) / std::log(25.);
            };
        }
        slider.onValueChange = [this, i]
        {
            if (!pedal && !compressor && !reverb && !chorus)
                return;
            const auto v = static_cast<float>(pedalSliders[i].getValue());
            if (chorus)
                (i == 2 ? chorus->rate : chorus->depth) = v;
            else if (reverb)
                (i == 0 ? reverb->level : i == 1 ? reverb->tone : reverb->time) = v;
            else if (i == 2)
            {
                auto& db = compressor ? compressor->levelDb : pedal->levelDb;
                db = (v - 5.0f) * (v < 5.0f ? 12.0f : 2.4f);
            }
            else if (compressor)
                compressor->sensitivity = v;
            else
                driveParameter(i) = v * 10.0f;
            changed();
        };
    }
    addChildComponent(namEQSwitch);
    namEQSwitch.setBounds(280, 474, 104, 32);
    namEQSwitch.onClick = [this]
    {
        if (namEQ)
        {
            namEQ->enabled = namEQSwitch.getToggleState();
            changed();
        }
    };
    for (size_t i = 0; i < namEQKnobs.size(); ++i)
    {
        auto& slider = namEQKnobs[i];
        addChildComponent(slider);
        knob(slider);
        slider.setName(NamEQControls::keys[i]);
        slider.setRange(0, 10, 0.1);
        slider.setNumDecimalPlacesToDisplay(1);
        slider.setDoubleClickReturnValue(true, 5);
        slider.setTextBoxStyle(Slider::TextBoxBelow, false, 60, 22);
        slider.setBounds(278 + static_cast<int>(i) * 98, 531, 90, 106);
        slider.onValueChange = [this, i]
        {
            if (namEQ)
            {
                namEQ->knobs[i] = static_cast<float>(namEQKnobs[i].getValue());
                changed();
            }
        };
    }
    addChildComponent(calibrate);
    calibrate.onClick = [this]
    {
        const int i = index();
        if (i < 0)
            return;
        const auto& item = rows[static_cast<size_t>(i)];
        if (item.inputCalibration && item.levels.input)
        {
            item.inputCalibration->store(calibrate.getToggleState());
            changed();
        }
    };
    calibrate.setBounds(calibrationX + 32, 406, 230, 36);
    addChildComponent(interfaceInput);
    interfaceInput.setName("Interface input at 0 dBFS");
    interfaceInput.setSliderStyle(Slider::LinearBar);
    interfaceInput.setTextBoxStyle(Slider::TextBoxLeft, false, 128, 34);
    interfaceInput.setTextValueSuffix(" dBu");
    interfaceInput.setBounds(calibrationX + 362, 450, 128, 34);
    addChildComponent(outputMode);
    outputMode.setName("NAM output mode");
    outputMode.addItemList({ "Raw", "Calibrated", "Normalized" }, 1);
    outputMode.setBounds(calibrationX + 285, 542, 205, 34);
    outputMode.setColour(ComboBox::backgroundColourId, Colour(0xff202224));
    outputMode.setColour(ComboBox::outlineColourId, RackLook::line);
    outputMode.onChange = [this]
    {
        const int i = index();
        const int mode = outputMode.getSelectedItemIndex();
        if (i >= 0 && mode >= 0)
            if (auto control = rows[static_cast<size_t>(i)].outputMode)
            {
                control->store(static_cast<NamOutput>(mode));
                changed();
            }
    };
    theme.setName("Theme");
    theme.addItem("Classic", 1);
    theme.addItem("Minimalistic", 2);
    theme.setBounds(701, 11, 150, 34);
    theme.setColour(ComboBox::backgroundColourId, Colour(0xff202224));
    theme.setColour(ComboBox::outlineColourId, RackLook::line);
    addAndMakeVisible(theme);
    if (style == Theme::saved)
        style = themeFile().loadFileAsString().trim() == "Minimalistic" ? Theme::minimalistic : Theme::classic;
    applyTheme(style);
    theme.onChange = [this]
    {
        applyTheme(theme.getSelectedId() == 2 ? Theme::minimalistic : Theme::classic);
        const auto file = themeFile();
        if (file.getParentDirectory().createDirectory().wasOk())
            file.replaceWithText(theme.getText());
    };
    addAndMakeVisible(tunerButton);
    tunerButton.setBounds(210, 11, 105, 34);
    addChildComponent(tunerPanel);
    tunerPanel.setBounds(8, 330, 1104, 321);
    tunerButton.onClick = [this]
    {
        tunerPanel.open(!tunerPanel.isVisible());
        tunerButton.setButtonText(tunerPanel.isVisible() ? "Close tuner" : "Tuner");
    };
    enabled.setTitle("Block enabled");
    enabled.setTooltip("Enable or bypass the selected block");
    refresh();
    timerCallback();
    startTimerHz(30);
}

void PluginEditor::View::applyTheme(Theme style)
{
    look.minimal = style == Theme::minimalistic;
    theme.setSelectedId(look.minimal ? 2 : 1, dontSendNotification);
    look.setColour(Slider::textBoxBackgroundColourId, look.minimal ? Colours::transparentBlack : Colour(0xff111417));
    look.setColour(Slider::textBoxOutlineColourId, look.minimal ? Colours::transparentBlack : RackLook::line);
    sendLookAndFeelChange();
    repaint();
}

int PluginEditor::View::index() const
{
    const auto it = std::find_if(rows.begin(), rows.end(), [&](const auto& r) { return r.key == selected; });
    return it == rows.end() ? -1 : static_cast<int>(it - rows.begin());
}

Rectangle<int> PluginEditor::View::tile(int i) const
{
    const int count = tileCount();
    const int step = std::min(310, 720 / count);
    const int gap = count > 4 ? 8 : 20;
    return { 560 - step * count / 2 + step * (i - first) + gap / 2, 78, step - gap, 183 };
}

Rectangle<int> PluginEditor::View::powerBox(int i) const
{
    if (two)
        return laneTile(i - first, lower, tileCount()).removeFromRight(28).removeFromTop(28);
    const auto area = tile(i);
    const auto right = !look.minimal && rows[static_cast<size_t>(i)].ir
        ? area.getCentreX() + std::min(92, area.getWidth()/2) : area.getRight();
    return { right - 34, 84, 30, 30 };
}

int PluginEditor::View::slotAt(Point<int> pos) const
{
    if (two)
    {
        for (int c = 0; c < visibleBlocks && first + c < static_cast<int>(rows.size()); ++c)
            if (laneTile(c, lower, tileCount()).contains(pos))
                return first + c;
        return -1;
    }
    for (int i = first; i < first + tileCount(); ++i)
        if (tile(i).withHeight(237).contains(pos))
            return i;
    return -1;
}

void PluginEditor::View::select(const Rack::Key& key)
{
    selected = key;
    rows = rack().items();
    const int i = index();
    if (i >= 0)
        first = std::clamp(first, std::max(0, i + 1 - visibleBlocks), i);
    refresh();
}

void PluginEditor::View::add(Rack::Type type, bool front, Rack::NamStyle style)
{
    if (const auto key = rack().add(type, front, style); key.isNotEmpty())
    {
        select(key);
        changed();
    }
}

void PluginEditor::View::changed()
{
    owner.updateHostDisplay(AudioProcessorListener::ChangeDetails().withNonParameterStateChanged(true));
    refresh();
}

void PluginEditor::View::timerCallback()
{
    if (tunerPanel.isVisible())
        tunerPanel.update(owner.hostRate());
    for (size_t i = 0; i < levels.size(); ++i)
    {
        const auto peak = i < 2 ? owner.engine.inputPeak(i) : owner.engine.outputPeak(i - 2);
        levels[i] = std::max(peak, levels[i] * 0.88f);
    }
    for (size_t ch = 0; ch < clipped.size(); ++ch)
        clipped[ch] = owner.engine.outputClipped(ch);
    repaint(0, 60, 115, 265);
    repaint(1005, 60, 115, 265);
    if (compressor)
        repaint(12, 585, 322, 60);
    if (selected == outputKey)
        repaint(258, 462, 604, 110);
    if (++tick == 6)
    {
        tick = 0;
        refresh();
    }
}

void PluginEditor::View::refresh()
{
    mono.setVisible(owner.getTotalNumInputChannels() == 2);
    two = mono.isVisible() && !mono.getToggleState();
    if (!two && lower)
    {
        lower = false;
        selected.clear();
        dragging.clear();
        std::swap(first, otherFirst);
    }
    rows = rack().items();
    if (two)
    {
        otherRows = (lower ? owner.rack : owner.rackB).items();
        otherFirst = std::clamp(otherFirst, 0, std::max(0, static_cast<int>(otherRows.size()) - visibleBlocks));
    }
    else
        otherRows.clear();
    copyLane.setVisible(two);
    copyLane.setEnabled(!(lower ? otherRows : rows).empty());
    for (auto& strip : strips)
    {
        strip.gain.setVisible(two);
        strip.pan.setVisible(two);
        strip.mute.setVisible(two);
        strip.bypass.setVisible(two);
    }
    const int count = static_cast<int>(rows.size());
    first = std::clamp(first, 0, std::max(0, count - visibleBlocks));
    if (selected != inputKey && selected != outputKey && index() < 0)
    {
        selected = rows.empty() ? Rack::Key(inputKey) : rows.back().key;
        first = std::max(0, count - visibleBlocks);
    }
    for (size_t lane = 0; lane < strips.size(); ++lane)
    {
        auto& strip = strips[lane];
        const bool current = (lane == 1) == lower;
        const int offset = current ? first : otherFirst;
        const int size = current ? count : static_cast<int>(otherRows.size());
        strip.back.setVisible(two && size > visibleBlocks);
        strip.forward.setVisible(two && size > visibleBlocks);
        strip.back.setEnabled(offset > 0);
        strip.forward.setEnabled(offset + visibleBlocks < size);
    }
    const auto i = index();
    const auto* row = i >= 0 ? &rows[static_cast<size_t>(i)] : nullptr;
    effectPresets.setVisible(row && row->isPedal());
    ir = row ? row->ir : nullptr;
    pedal = row ? row->pedal : nullptr;
    compressor = row ? row->compressor : nullptr;
    for (size_t n = 0; n < sweepSliders.size(); ++n)
    {
        auto& slider = sweepSliders[n];
        auto* value = sweepParameter(n);
        slider.setVisible(value != nullptr);
        if (!value)
            continue;
        const int x = row && row->phaser ? 633 : 353 + static_cast<int>(n) * 187;
        slider.setBounds(x, 444, 170, 181);
        if (!slider.isMouseButtonDown())
            slider.setValue(value->load(), dontSendNotification);
    }
    chorus = row ? row->chorus : nullptr;
    reverb = row ? row->reverb : nullptr;
    reverbMode.setVisible(reverb != nullptr);
    if (reverb)
        reverbMode.setSelectedItemIndex(reverb->mode.load(), dontSendNotification);
    delay = row ? row->delay : nullptr;
    modulation.setVisible(delay != nullptr);
    modulation.setToggleState(delay && delay->mod.load(), dontSendNotification);
    for (size_t n = 0; n < delaySliders.size(); ++n)
    {
        auto& slider = delaySliders[n];
        slider.setVisible(delay != nullptr);
        if (delay && !slider.isMouseButtonDown())
            slider.setValue((n == 0 ? delay->regen : n == 1 ? delay->mix : delay->timeMs).load(),
                            dontSendNotification);
    }
    eq = row ? row->eq : nullptr;
    for (size_t n = 0; n < eqSliders.size(); ++n)
    {
        auto& slider = eqSliders[n];
        slider.setVisible(eq != nullptr);
        if (eq && !slider.isMouseButtonDown())
        {
            slider.setColour(Slider::thumbColourId, look.accent());
            slider.setColour(Slider::trackColourId, look.accent().withAlpha(0.55f));
            slider.setValue(eq->db[n].load(), dontSendNotification);
        }
    }
    pedalSliders[0].setDoubleClickReturnValue(true, reverb ? 3.0 : (compressor || chorus) ? 5.0 : 3.5);
    pedalSliders[2].setDoubleClickReturnValue(true, chorus ? 4.0 : 5.0);
    const bool nam = row && row->type == Rack::Type::nam;
    namEQ = nam ? row->namEQ : nullptr;
    namEQSwitch.setVisible(nam);
    const bool eqOn = namEQ && namEQ->enabled.load();
    namEQSwitch.setToggleState(eqOn, dontSendNotification);
    for (size_t band = 0; band < namEQKnobs.size(); ++band)
    {
        auto& slider = namEQKnobs[band];
        slider.setVisible(nam);
        slider.setEnabled(eqOn);
        slider.setAlpha(eqOn ? 1.f : 0.65f);
        if (namEQ && !slider.isMouseButtonDown())
            slider.setValue(namEQ->knobs[band].load(), dontSendNotification);
    }
    calibrate.setVisible(nam);
    const bool hasCalibration = nam && row->levels.input.has_value();
    calibrate.setEnabled(hasCalibration);
    calibrate.setToggleState(hasCalibration && row->inputCalibration->load(), dontSendNotification);
    calibrate.setAlpha(hasCalibration ? 1.0f : 0.4f);
    interfaceInput.setVisible(nam);
    outputMode.setVisible(nam);
    if (nam)
    {
        outputMode.setItemEnabled(2, row->levels.output.has_value());
        outputMode.setItemEnabled(3, row->levels.loudness.has_value());
        outputMode.setSelectedItemIndex(static_cast<int>(row->outputMode->load()), dontSendNotification);
    }
    const bool fuzz = row && row->type == Rack::Type::fuzz;
    fuzzBuffer.setVisible(fuzz);
    fuzzBuffer.setToggleState(fuzz && pedal->buffered.load(), dontSendNotification);
    const bool metal = row && row->type == Rack::Type::metalDistortion;
    const bool twoKnobs = chorus || fuzz || compressor || (row && row->type == Rack::Type::distortion);
    for (size_t n = 0; n < pedalSliders.size(); ++n)
    {
        auto& slider = pedalSliders[n];
        slider.setVisible(metal || (n < 3 && (pedal || compressor || chorus || reverb) && !(twoKnobs && n == 1)));
        if (!slider.isVisible())
            continue;
        if (metal)
        {
            // Level, Low, High, Middle, Mid Freq, Distortion.
            constexpr std::array columns { 5, 1, 0, 3, 4, 2 };
            slider.setBounds(350 + columns[n] * 126, 452, 120, 162);
        }
        else
        {
            const int column = row && row->type == Rack::Type::bluesOverdrive ? 2 - static_cast<int>(n) : static_cast<int>(n);
            const int x = twoKnobs ? (n == 2 ? 447 : 797) : 400 + column * 233;
            slider.setBounds(x, 444, 170, 181);
        }
        if (slider.isMouseButtonDown())
            continue;
        if (chorus)
            slider.setValue((n == 2 ? chorus->rate : chorus->depth).load(), dontSendNotification);
        else if (reverb)
            slider.setValue((n == 0 ? reverb->level : n == 1 ? reverb->tone : reverb->time).load(), dontSendNotification);
        else if (n == 2)
        {
            const auto db = (compressor ? compressor->levelDb : pedal->levelDb).load();
            slider.setValue(5.0f + db / (db < 0 ? 12.0f : 2.4f), dontSendNotification);
        }
        else if (compressor)
            slider.setValue(compressor->sensitivity.load(), dontSendNotification);
        else
            slider.setValue(driveParameter(n).load() / 10.0f, dontSendNotification);
    }
    const bool space = rows.size() < SignalChain::capacity;
    const bool overflow = !two && count > tileCount();
    prev.setVisible(overflow);
    next.setVisible(overflow);
    prev.setEnabled(first > 0);
    next.setEnabled(first + tileCount() < count);
    for (auto* b : { &up, &down, &remove, &copy })
        b->setVisible(row != nullptr);
    up.setEnabled(i > 0);
    down.setEnabled(i + 1 < count);
    copy.setEnabled(space);
    enabled.setVisible(row != nullptr);
    enabled.setToggleState(row && !row->bypass, dontSendNotification);
    normalise.setVisible(ir != nullptr);
    normalise.setBounds(274, 560, 185, 36);
    invertIR.setVisible(ir != nullptr);
    previousIR.setVisible(ir != nullptr);
    nextIR.setVisible(ir != nullptr);
    for (auto* box : { &irLength, &lowSlope, &highSlope })
        box->setVisible(ir != nullptr);
    if (ir)
    {
        const auto state = ir->snapshot();
        previousIR.setEnabled(state.file != File());
        nextIR.setEnabled(state.file != File());
        normalise.setToggleState(state.normalise, dontSendNotification);
        invertIR.setToggleState(ir->inverted.load(), dontSendNotification);
        lowSlope.setSelectedId(ir->lowSlope.load(), dontSendNotification);
        highSlope.setSelectedId(ir->highSlope.load(), dontSendNotification);
        irLength.setSelectedId(state.length == 0 ? 1 : state.length, dontSendNotification);
    }
    lite.setVisible(row && row->a2);
    lite.setEnabled(row && !row->loading);
    lite.setToggleState(row && row->lite, dontSendNotification);
    lite.setBounds(395, 474, 175, 32);
    gate.setVisible(selected == inputKey);
    for (size_t n = 0; n < sliders.size(); ++n)
        sliders[n].setVisible(n == 5 ? selected == outputKey : selected == inputKey);
    for (size_t n = 0; n < irSliders.size(); ++n)
    {
        auto& slider = irSliders[n];
        slider.setVisible(ir != nullptr);
        if (ir && !slider.isMouseButtonDown())
            slider.setValue(n == 0 ? ir->gainDb.load() : n == 1 ? ir->lowCut.load() : ir->highCut.load(),
                            dontSendNotification);
    }
    load.setVisible(row && !row->isPedal());
    info.setVisible(row && !row->isPedal());
    if (row && !row->isPedal())
    {
        const auto filename = row->file.getFileName();
        load.setBounds(ir ? 309 : 280, ir ? 453 : 405, ir ? 192 : 285, ir ? 44 : 38);
        load.setButtonText(filename.isEmpty() ? (ir ? "Load WAV..." : "Load NAM...") : filename);
        load.setTooltip(row->file.getFullPathName());
        info.setBounds(ir ? 270 : 280, ir ? 501 : 443, ir ? 276 : 285, ir ? 53 : 30);
        auto detail = row->status;
        if (ir && filename.isNotEmpty() && detail.startsWith(filename + " | "))
            detail = detail.substring(filename.length() + 3);
        if (detail.isEmpty())
            detail = filename.isEmpty() ? (ir ? "Drop a WAV file here" : "Drop a .nam file here") : "Model ready";
        if (row->loading)
            detail = "Loading...";
        info.setText(detail, dontSendNotification);
        info.setTooltip(detail);
    }
    const auto hz = owner.hostRate();
    const auto latency = owner.engine.activeLatency();
    auto stats = String(hz / 1000, 1) + " kHz     |     " + String(owner.lastBufferSize())
        + " samples     |     " + String(1000.0 * latency / std::max(1.0, hz), 2)
        + " ms  (" + String(latency) + " samples)";
    if (owner.engine.isRestoring())
    {
        const auto lane = owner.engine.laneRestoring(false) ? (owner.engine.laneRestoring(true) ? "A+B" : "A") : "B";
        stats = (two ? "Lane " + String(lane) : String("Chain")) + " loading - wait, relink or bypass missing files";
    }
    diagnostics.setText(stats, dontSendNotification);
    repaint();
}

void PluginEditor::View::drawMeters(Graphics& g, int x, bool input)
{
    const bool monoInput = input && !two;
    const int channels = monoInput ? 1 : 2;
    const bool active = selected == (input ? inputKey : outputKey);
    const auto heading = [&]
    {
        if (!input && (clipped[0] || clipped[1]))
        {
            const auto label = clipped[0] && clipped[1] ? "CLIP L+R" : clipped[0] ? "CLIP L" : "CLIP R";
            g.setColour(Colour(0xffd43339));
            g.fillRoundedRectangle(x + 10.f, 79.f, 84.f, 24.f, 5.f);
            text(g, label, { x, 79, 104, 24 }, 16);
        }
        else
            text(g, input ? "INPUT" : "OUTPUT", { x, 80, 104, 24 }, 17, active ? look.accent() : Colours::white);
    };
    if (look.minimal)
    {
        heading();
        for (int c = 0; c < channels; ++c)
        {
            const auto db = Decibels::gainToDecibels(levels[static_cast<size_t>(c + (input ? 0 : 2))]);
            const float height = std::clamp(db + 60.0f, 0.0f, 60.0f) * 2.6f;
            const float px = monoInput ? x + 45.5f : static_cast<float>(x + 36 + c * 19);
            g.setColour(Colour(0xff333333));
            g.fillRoundedRectangle(px, 120, 13, 156, 4);
            g.setColour(db >= 0 ? Colour(0xffff5654) : look.accent());
            if (height > 0)
                g.fillRoundedRectangle(px, 276-height, 13, height, 4);
        }
        return;
    }
    g.setColour(Colour(0xff101418));
    g.fillRoundedRectangle(x + 4.0f, 72, 96, 238, 9);
    g.setColour(active ? look.accent() : RackLook::line);
    g.drawRoundedRectangle(x + 4.0f, 72, 96, 238, 9, 1.3f);
    heading();
    for (int db : { 0, -6, -12, -18, -24, -36, -48, -60 })
        text(g, String(db), { x + 7, 103 - db * 168 / 60, 30, 14 }, 12, RackLook::muted, Justification::centredRight);
    for (int c = 0; c < channels; ++c)
    {
        const int px = x + (monoInput ? 55 : 45 + c * 20);
        const auto level = Decibels::gainToDecibels(levels[static_cast<size_t>(c + (input ? 0 : 2))]);
        for (int j = 0; j < 30; ++j)
        {
            const auto colour = j == 29 ? Colour(0xffff5654) : j >= 26 ? Colour(0xffffc542) : Colour(0xff66ee50);
            g.setColour(level >= -58 + j*2 ? colour : Colour(0xff24302e));
            g.fillRoundedRectangle(static_cast<float>(px), 273 - j * 5.6f, 15, 4.2f, 1);
        }
        text(g, c ? "R" : "L", { px - 3, 282, 20, 19 }, 13, RackLook::muted);
    }
}

void PluginEditor::View::chooseLane(bool bottom)
{
    if (bottom == lower)
        return;
    lower = bottom;
    std::swap(first, otherFirst);
    selected = otherRows.empty() ? Rack::Key(inputKey) : otherRows[static_cast<size_t>(first)].key;
    dragging.clear();
    drop = -1;
    refresh();
}

void PluginEditor::View::copyUpper()
{
    const auto apply = [safe = SafePointer<View>(this)](int id)
    {
        if (!safe || id != 1 || !safe->two)
            return;
        if (safe->owner.copyLaneAToB())
        {
            safe->chooseLane(true);
            safe->selected.clear();
            safe->changed();
        }
    };
    if (owner.rackB.items().empty())
        return apply(1);
    PopupMenu menu;
    menu.addItem(1, "Replace all blocks in B with copies of A");
    menu.addItem(2, "Cancel");
    menu.showMenuAsync(PopupMenu::Options().withTargetComponent(&copyLane), apply);
}

void PluginEditor::View::drawDual(Graphics& g)
{
    drawMeters(g, 9, true);
    drawMeters(g, 1007, false);
    for (bool bottom : { false, true })
    {
        const bool current = bottom == lower;
        const auto& items = current ? rows : otherRows;
        const int offset = current ? first : otherFirst;
        const int count = static_cast<int>(items.size());
        const int y = bottom ? 202 : 72;
        const int cy = y + 51;
        const auto accent = look.accent();
        text(g, bottom ? "B" : "A", { 118, y + 28, 38, 46 }, 24, current ? accent : RackLook::muted);
        g.setColour(RackLook::line);
        g.drawHorizontalLine(cy, 157, 753);
        if (items.size() < SignalChain::capacity)
            for (const int x : { 158, 713 })
            {
                Rectangle<int> plus(x + 4, cy - 17, 35, 35);
                g.setColour(Colour(0xff171b1e));
                g.fillEllipse(plus.toFloat());
                g.setColour(RackLook::muted);
                g.drawEllipse(plus.toFloat(), 1.5f);
                text(g, "+", plus, 25);
            }
        for (int c = 0; c < visibleBlocks && offset + c < count; ++c)
        {
            const auto& item = items[static_cast<size_t>(offset + c)];
            const auto box = laneTile(c, bottom, count);
            const bool active = current && selected == item.key;
            const auto ink = active ? accent : RackLook::muted;
            g.setColour(look.minimal ? Colour(0xff202020) : Colour(0xff171d22));
            g.fillRoundedRectangle(box.toFloat(), 7);
            g.setColour(active ? accent : RackLook::line);
            g.drawRoundedRectangle(box.toFloat(), 7, active ? 2.0f : 1.0f);
            const bool compact = box.getWidth() < 100;
            const auto icon = compact ? box.reduced(5, 0).withY(y + 26).withHeight(41)
                                      : box.withSizeKeepingCentre(83, 54).translated(-7, -18);
            const bool stomp = item.isPedal() || item.namStyle == Rack::NamStyle::pedal;
            const auto colour = item.bypass ? RackLook::line : ink;
            if (stomp)
                look.drawPedal(g, icon, pedalArt(item.type), colour, item.bypass);
            else if (look.minimal)
                RackLook::drawModule(g, icon, item.ir != nullptr, colour);
            else
            {
                g.setOpacity(item.bypass ? 0.3f : 1.0f);
                g.drawImageWithin(item.ir ? cabinet : amp, icon.getX(), icon.getY(),
                                  icon.getWidth(), icon.getHeight(), RectanglePlacement::centred);
                g.setOpacity(1);
            }
            look.power(g, { static_cast<float>(box.getRight() - 14), static_cast<float>(y + 14) }, !item.bypass);
            const auto name = blockLabel(item, compact);
            text(g, name, box.withY(y + (compact ? 66 : 60)).withHeight(compact ? 18 : 23), box.getWidth() < 55 ? 10.5f : compact ? 12.0f : 16.0f, item.bypass ? RackLook::muted : Colours::white);
            const auto detail = item.bypass ? String(compact ? "Off" : "Bypassed") : item.loading ? String(compact ? "..." : "Loading...")
                                                                                : item.file.getFileNameWithoutExtension();
            text(g, detail, box.reduced(5, 0).withY(y + 81).withHeight(18), 13, ink);
        }
        text(g, "Level", { 756, y, 56, 29 }, 15);
        text(g, "Pan", { 756, y + 35, 56, 29 }, 15);
    }
    g.setColour(RackLook::line);
    g.drawHorizontalLine(188, 120, 995);
}

void PluginEditor::View::drawChain(Graphics& g)
{
    if (!look.minimal)
    {
        g.setColour(Colour(0xff353b40));
        for (int x = 120; x < 1000; x += 16)
            for (int y = 70; y < 320; y += 16)
                g.fillRect(x, y, 1, 1);
    }
    g.setColour(Colour(0xff89949b));
    g.drawHorizontalLine(174, 100, 1020);
    drawMeters(g, 9, true);
    drawMeters(g, 1007, false);
    for (bool front : { true, false })
    {
        const auto plus = addBox(front);
        if (plus.isEmpty())
            continue;
        if (look.minimal)
        {
            const auto circle = plus.reduced(13).toFloat();
            g.setColour(Colour(0xff121212));
            g.fillEllipse(circle);
            g.setColour(RackLook::muted);
            g.drawEllipse(circle, 2);
            text(g, "+", plus, 28);
            continue;
        }
        g.setColour(Colour(0xff121619));
        g.fillRoundedRectangle(plus.toFloat(), 10);
        g.setColour(RackLook::muted);
        Path outline, dashed;
        outline.addRoundedRectangle(plus.toFloat(), 10);
        const float dashes[] { 7, 6 };
        PathStrokeType(1.6f).createDashedStroke(dashed, outline, dashes, 2);
        g.fillPath(dashed);
        text(g, "+", plus, 48, RackLook::muted);
    }
    for (int i = first; i < first + tileCount(); ++i)
    {
        const auto box = tile(i);
        const auto cx = box.getCentreX();
        const auto& item = rows[static_cast<size_t>(i)];
        const bool cab = item.ir != nullptr;
        const bool active = item.key == selected;
        const bool isPedal = item.isPedal() || item.namStyle == Rack::NamStyle::pedal;
        const bool compact = box.getWidth() < 125;
        const float labelSize = box.getWidth() < 75 ? 14.0f : 16.0f;
        const auto label = blockLabel(item, compact);
        if (look.minimal)
        {
            const auto colour = active ? look.accent() : RackLook::muted;
            g.setColour(Colour(0xff1d1d1d));
            g.fillRoundedRectangle(box.toFloat(), 7);
            g.setColour(colour);
            g.drawRoundedRectangle(box.toFloat(), 7, active ? 2.0f : 1.0f);
            const auto icon = box.reduced(compact ? 6 : 16, 0).withTrimmedTop(compact ? 39 : 32).withTrimmedBottom(39);
            const auto ink = item.bypass ? RackLook::line : colour;
            if (isPedal)
                look.drawPedal(g, icon, pedalArt(item.type), ink, item.bypass);
            else
                RackLook::drawModule(g, icon, cab, ink);
            text(g, label, box.withTrimmedTop(144), compact ? labelSize : 20.0f);
            look.power(g, powerBox(i).getCentre().toFloat(), !item.bypass);
        }
        else
        {
            const auto art = cab ? box.withSizeKeepingCentre(std::min(184, box.getWidth()), 183) : box;
            if (active)
            {
                g.setColour(look.accent().withAlpha(0.06f));
                g.fillRoundedRectangle(art.toFloat(), 10);
                g.setColour(look.accent());
                g.drawRoundedRectangle(art.toFloat(), 10, 2.5f);
            }
            g.setOpacity(item.bypass ? 0.32f : 1.0f);
            if (isPedal)
                look.drawPedal(g, compact ? art.reduced(4).withTrimmedTop(34) : art.reduced(8), pedalArt(item.type), Colours::white, item.bypass);
            else
                g.drawImageWithin(cab ? cabinet : amp, cx - art.getWidth()/2 + 5, 84, art.getWidth()-10, 171,
                              RectanglePlacement::centred);
            g.setOpacity(1);
            const auto power = powerBox(i);
            g.setColour(Colour(0xff101417));
            g.fillRoundedRectangle(power.toFloat(), 6);
            g.setColour(item.bypass ? RackLook::line : look.accent());
            g.drawRoundedRectangle(power.toFloat(), 6, 1.4f);
            look.power(g, power.getCentre().toFloat(), !item.bypass);
            text(g, label, box.withY(265).withHeight(25), compact ? labelSize : 18.0f, active ? look.accent() : Colours::white);
        }
        auto sub = item.file.getFileNameWithoutExtension();
        if (item.a2)
            sub = (item.lite ? "Lite / " : "Full / ") + sub;
        text(g, item.loading ? "Loading..." : sub, box.withY(look.minimal ? 271 : 291).withHeight(19), 14, RackLook::muted);
    }
}

void PluginEditor::View::drawPanel(Graphics& g)
{
    if (look.minimal)
    {
        g.setColour(Colour(0xff202020));
        g.fillRect(0, 330, designWidth, 321);
        g.setColour(RackLook::line);
    }
    else
    {
        g.setGradientFill(ColourGradient(Colour(0xff22272c), 0, 330, Colour(0xff101316), 0, 650, false));
        g.fillRoundedRectangle(8, 330, 1104, 321, 10);
        g.setColour(RackLook::line);
        g.drawRoundedRectangle(8, 330, 1104, 321, 10, 1.5f);
    }
    g.drawHorizontalLine(393, 24, 1096);
    const bool input = selected == inputKey, output = selected == outputKey;
    if (input || output)
    {
        text(g, input ? "INPUT" : "OUTPUT", { 32, 336, 300, 50 }, 24, Colours::white, Justification::centredLeft);
        constexpr std::array names { "Input Gain", "Threshold", "Attack", "Release", "Hysteresis", "Output Gain" };
        for (size_t i = 0; i < sliders.size(); ++i)
            if (sliders[i].isVisible())
                text(g, names[i], sliders[i].getBounds().withY(405).withHeight(36), 19,
                     Colours::white.withAlpha(sliders[i].getAlpha()));
        if (input)
        {
            g.setColour(RackLook::line);
            g.drawVerticalLine(237, 412, 625);
        }
        else
        {
            for (int c = 0; c < 2; ++c)
            {
                const int x = c == 0 ? 264 : 706;
                const auto db = Decibels::gainToDecibels(levels[static_cast<size_t>(c + 2)]);
                const bool clip = clipped[static_cast<size_t>(c)];
                const auto label = clip ? (c ? "RIGHT CLIP" : "LEFT CLIP") : (c ? "RIGHT PEAK" : "LEFT PEAK");
                text(g, label, { x, 466, 150, 25 }, 15, clip ? Colour(0xffff5654) : RackLook::muted);
                text(g, Decibels::toString(db, 1, -60.0f), { x, 497, 150, 47 }, 30,
                     db >= 0 ? Colour(0xffff5654) : look.accent());
            }
        }
        return;
    }
    if (eq)
    {
        text(g, "GRAPHIC EQ", { 102, 335, 388, 52 }, 24, Colours::white, Justification::centredLeft);
        look.drawPedal(g, { 36, 419, 112, 184 }, pedalArt(Rack::Type::eq), look.accent(),
                       rows[static_cast<size_t>(index())].bypass);
        constexpr std::array labels { "100 Hz", "200 Hz", "400 Hz", "800 Hz", "1.6 kHz", "3.2 kHz", "6.4 kHz", "LEVEL" };
        for (size_t i = 0; i < labels.size(); ++i)
            text(g, labels[i], { eqSliders[i].getX(), 405, 92, 28 }, 16, i == 7 ? look.accent() : Colours::white);
        for (int step = -3; step <= 3; ++step)
        {
            const int y = 518 - step * 25;
            g.setColour(step == 0 ? RackLook::muted : RackLook::line);
            g.drawHorizontalLine(y, 208, 1060);
            text(g, (step > 0 ? "+" : String()) + String(step * 5), { 157, y - 10, 48, 20 }, 14, RackLook::muted);
        }
        g.setColour(RackLook::line);
        g.drawVerticalLine(961, 405, 628);
        return;
    }
    if (pedal || compressor || chorus || reverb || delay || sweepSliders[2].isVisible())
    {
        const auto& row = rows[static_cast<size_t>(index())];
        text(g, pedalName(row.type).toUpperCase(), { 102, 335, 388, 52 }, 24, Colours::white, Justification::centredLeft);
        look.drawPedal(g, { 76, 412, 192, (fuzzBuffer.isVisible() || compressor || reverb || delay) ? 168 : 220 }, pedalArt(row.type), look.accent(), row.bypass);
        if (compressor)
        {
            const float db = compressor->reductionDb.load();
            text(g, "Gain reduction", { 38, 585, 172, 26 }, 15, RackLook::muted, Justification::centredLeft);
            text(g, String(db, 1) + " dB", { 207, 585, 99, 26 }, 15, look.accent(), Justification::centredRight);
            g.setColour(RackLook::line);
            g.fillRoundedRectangle(38, 616, 268, 7, 3);
            g.setColour(look.accent());
            if (db > 0.05f)
                g.fillRoundedRectangle(38, 616, 268 * std::min(db / 36.0f, 1.0f), 7, 3);
        }
        g.setColour(RackLook::line);
        g.drawVerticalLine(338, 415, 627);
        if (row.phaser || row.flanger)
        {
            constexpr std::array labels { "Manual", "Width", "Speed", "Regen" };
            for (size_t i = 0; i < labels.size(); ++i)
                if (sweepSliders[i].isVisible())
                    text(g, labels[i], sweepSliders[i].getBounds().withY(405).withHeight(36), 20);
            return;
        }
        if (delay)
        {
            constexpr std::array labels { "Regen", "Mix", "Delay" };
            for (size_t i = 0; i < labels.size(); ++i)
                text(g, labels[i], delaySliders[i].getBounds().withY(405).withHeight(36), 20);
            return;
        }
        std::array<const char*, 6> names { "Drive", "Tone", "Level" };
        switch (row.type)
        {
            case Rack::Type::chorus:     names = { "Depth", "", "Rate" }; break;
            case Rack::Type::fuzz:       names = { "Fuzz", "", "Volume" }; break;
            case Rack::Type::reverb:     names = { "E.Level", "Tone", "Time" }; break;
            case Rack::Type::compressor: names = { "Sensitivity", "", "Output" }; break;
            case Rack::Type::bluesOverdrive: names = { "Gain", "Tone", "Level" }; break;
            case Rack::Type::transparentOverdrive: names = { "Gain", "Treble", "Output" }; break;
            case Rack::Type::highGainDistortion: names = { "Distortion", "Filter", "Volume" }; break;
            case Rack::Type::metalDistortion: names = { "Distortion", "Low", "Level", "Middle", "Mid Freq", "High" }; break;
            case Rack::Type::distortion: names = { "Distortion", "", "Output" }; break;
            default: break;
        }
        for (size_t i = 0; i < pedalSliders.size(); ++i)
            if (pedalSliders[i].isVisible())
                text(g, names[i], pedalSliders[i].getBounds().withY(405).withHeight(36), 20);
        return;
    }
    const auto& capture = rows[static_cast<size_t>(index())];
    const bool pedalCapture = capture.namStyle == Rack::NamStyle::pedal;
    text(g, ir ? "CABINET IR" : pedalCapture ? "NAM PEDAL CAPTURE" : "NAM AMP CAPTURE", { 102, 335, 388, 52 }, 24, Colours::white, Justification::centredLeft);
    g.setColour(RackLook::line);
    g.drawVerticalLine(89, 346, 376);
    g.drawVerticalLine(ir ? 249 : 260, 415, 627);
    if (ir)
    {
        if (look.minimal)
            RackLook::drawModule(g, { 48, 445, 160, 160 }, true, RackLook::muted);
        else
            g.drawImageWithin(cabinet, 18, 409, 224, 225, RectanglePlacement::centred);
        text(g, "IMPULSE RESPONSE", { 276, 415, 260, 30 }, 15, RackLook::muted, Justification::centredLeft);
        g.setColour(RackLook::line);
        g.drawVerticalLine(561, 415, 627);
        constexpr std::array names { "Level", "Low Cut", "High Cut" };
        for (size_t i = 0; i < irSliders.size(); ++i)
            text(g, names[i], irSliders[i].getBounds().withY(405).withHeight(36), 20);
    }
    else
    {
        if (pedalCapture)
            look.drawPedal(g, { 34, 412, 202, 215 }, pedalArt(capture.type), look.accent(), capture.bypass);
        else if (look.minimal)
            RackLook::drawModule(g, { 34, 458, 202, 124 }, false, RackLook::muted);
        else
            g.drawImageWithin(amp, 16, 412, 239, 215, RectanglePlacement::centred);
        constexpr std::array labels { "Bass", "Middle", "Treble" };
        for (size_t i = 0; i < labels.size(); ++i)
            text(g, labels[i], namEQKnobs[i].getBounds().withY(508).withHeight(24), 15,
                 namEQSwitch.getToggleState() ? Colours::white : RackLook::muted);
        g.setColour(RackLook::line);
        g.drawVerticalLine(calibrationX, 415, 627);

        Graphics::ScopedSaveState save(g);
        g.setOrigin(calibrationX, 0);
        const auto& refs = capture.levels;
        const auto dbu = static_cast<float>(interfaceInput.getValue());
        const bool on = calibrate.getToggleState() && refs.input.has_value();
        text(g, refs.input ? "This capture" : "No input metadata",
             { 268, 406, 220, 36 }, 15, RackLook::muted, Justification::centredRight);
        text(g, "Interface input level at 0 dBFS", { 32, 450, 310, 34 }, 16,
             Colours::white, Justification::centredLeft);
        text(g, refs.input ? "Capture input  " + String(*refs.input, 1) + " dBu" : "Capture input unavailable",
             { 32, 488, 260, 30 }, 15, RackLook::muted, Justification::centredLeft);
        text(g, on ? "Trim  " + Decibels::toString(refs.inputTrim(dbu), 1) : "Trim off",
             { 300, 488, 190, 30 }, 15, on ? look.accent() : RackLook::muted, Justification::centredRight);
        g.setColour(RackLook::line);
        g.drawHorizontalLine(529, 32, 490);
        text(g, "Output mode", { 32, 542, 225, 34 }, 17, Colours::white, Justification::centredLeft);
        const auto mode = capture.outputMode->load();
        const bool normalized = mode == NamOutput::normalized;
        const auto value = normalized ? refs.loudness : refs.output;
        const auto label = normalized ? "Loudness  " : "Capture output  ";
        text(g, String(label) + (value ? String(*value, 1) + (normalized ? " dB" : " dBu") : "N/A"),
             { 32, 584, 245, 32 }, 15, RackLook::muted, Justification::centredLeft);
        const bool adjusted = mode != NamOutput::raw && value.has_value();
        text(g, adjusted ? "Trim  " + Decibels::toString(refs.outputTrim(dbu, mode), 1) : "Raw output",
             { 280, 584, 210, 32 }, 15, adjusted ? look.accent() : RackLook::muted, Justification::centredRight);
    }
}

void PluginEditor::View::paint(Graphics& g)
{
    g.setImageResamplingQuality(Graphics::highResamplingQuality);
    g.fillAll(Colour(look.minimal ? 0xff121212 : 0xff0c0f12));
    g.setColour(Colour(look.minimal ? 0xff121212 : 0xff161a1e));
    g.fillRect(0, 0, designWidth, 56);
    g.setColour(RackLook::line);
    g.drawHorizontalLine(56, 0, designWidth);
    text(g, "PEDALRACK", { 24, 2, 230, 50 }, 32, Colours::white, Justification::centredLeft, Font::bold | Font::italic);
    text(g, "Theme", { 616, 8, 74, 40 }, 16, Colours::white, Justification::centredRight);
    text(g, mono.isVisible() ? "Stereo" : "Mono input", { 849, 8, mono.isVisible() ? 105 : 246, 40 },
         16, Colours::white, Justification::centredRight);
    if (two) drawDual(g);
    else drawChain(g);
    if (drop >= 0)
        drawDrop(g);
    drawPanel(g);
    text(g, "DSP   " + String(owner.processingLoad(), 1) + "%", { 914, 659, 180, 37 }, 17,
         look.accent(), Justification::centredRight);
}

namespace
{
void presetError(const String& message)
{
    AlertWindow::showMessageBoxAsync(MessageBoxIconType::WarningIcon, "PedalRack presets", message);
}
}

void PluginEditor::View::applyPreset(const ValueTree& data, const Rack::Key& key, bool bottom)
{
    if (key.isEmpty())
    {
        if (!rackPresets.isEnabled())
            return;
        const auto current = Presets::capture(owner);
        rackPresets.setEnabled(false);
        rackPresets.setButtonText("Loading...");
        presetWorker = std::jthread([safe = SafePointer<View>(this), &processor = owner,
                                      preset = data.createCopy(), current]
        {
            auto staged = std::make_shared<Presets::PreparedRack>();
            const auto result = staged->prepare(processor, preset);
            MessageManager::callAsync([safe, staged, result, current]
            {
                if (!safe)
                    return;
                safe->rackPresets.setEnabled(true);
                safe->rackPresets.setButtonText("Rack presets");
                if (result.failed())
                    return presetError(result.getErrorMessage());
                if (!current.isEquivalentTo(Presets::capture(safe->owner)))
                    return presetError("The rack changed during loading. Your edits have been kept.");
                if (auto applied = staged->commit(safe->owner); applied.failed())
                    return presetError(applied.getErrorMessage());
                safe->previousRack = current;
                safe->lower = false;
                safe->selected = inputKey;
                safe->first = safe->otherFirst = 0;
                safe->dragging.clear();
                safe->drop = -1;
                safe->changed();
            });
        });
        return;
    }
    if (!(bottom ? owner.rackB : owner.rack).applyPedalPreset(key, data))
        return presetError("Choose a preset for the selected effect.");
    changed();
}

void PluginEditor::View::choosePresetFile(bool save, const File& folder, const ValueTree& snapshot,
                                         const Rack::Key& key, bool bottom)
{
    if (save && folder.createDirectory().failed())
        return presetError("Could not create the preset folder.");
    chooser = std::make_unique<FileChooser>(save ? "Save preset" : "Load preset", folder, "*.prpreset");
    const int dialogFlags = save ? FileBrowserComponent::saveMode | FileBrowserComponent::warnAboutOverwriting
                           : FileBrowserComponent::openMode;
    chooser->launchAsync(dialogFlags | FileBrowserComponent::canSelectFiles,
        [safe = SafePointer<View>(this), save, snapshot, key, bottom](const FileChooser& dialog)
        {
            const File file = dialog.getResult();
            if (!safe || file == File())
                return;
            if (save)
            {
                const auto target = file.hasFileExtension("prpreset") ? file : file.getSiblingFile(file.getFileName() + ".prpreset");
                if (target != file && target.exists())
                    return presetError("That name is already in use. Select the existing file to replace it.");
                if (auto result = Presets::write(target, snapshot); result.failed())
                    presetError(result.getErrorMessage());
            }
            else
                safe->applyPreset(Presets::read(file), key, bottom);
        });
}

void PluginEditor::View::presetMenu(bool global)
{
    const Rack::Key key = global ? Rack::Key() : selected;
    if (!global && key.isEmpty())
        return;
    const auto snapshot = global ? Presets::capture(owner) : rack().pedalPreset(key);
    if (!snapshot.isValid())
        return;
    const auto folder = themeFile().getParentDirectory().getChildFile("Presets")
                                   .getChildFile(global ? "Racks" : snapshot.getType().toString());
    auto files = folder.findChildFiles(File::findFiles, false, "*.prpreset");
    files.sort();
    PopupMenu menu;
    menu.addItem(1, "Save as...");
    menu.addItem(2, "Load file...");
    if (global && previousRack.isValid())
        menu.addItem(3, "Restore previous rack");
    if (!files.isEmpty())
        menu.addSeparator();
    int id = 4;
    for (const auto& file : files)
        menu.addItem(id++, file.getFileNameWithoutExtension());
    menu.showMenuAsync(PopupMenu::Options().withTargetComponent(global ? &rackPresets : &effectPresets),
        [safe = SafePointer<View>(this), key, bottom = lower, snapshot, folder, files](int choice)
        {
            if (!safe || choice == 0)
                return;
            if (choice <= 2)
                return safe->choosePresetFile(choice == 1, folder, snapshot, key, bottom);
            if (choice == 3)
                return safe->applyPreset(safe->previousRack, key, bottom);
            safe->applyPreset(Presets::read(files[choice - 4]), key, bottom);
        });
}

void PluginEditor::View::showMenu(bool adding, bool front)
{
    PopupMenu menu;
    if (adding)
    {
        menu.addItem(10, "Compressor");
        menu.addItem(8, "Overdrive");
        menu.addItem(22, "Blues Overdrive");
        menu.addItem(19, "Transparent Overdrive");
        menu.addItem(9, "Distortion");
        menu.addItem(20, "High-Gain Distortion");
        menu.addItem(21, "Metal Distortion");
        menu.addItem(14, "Fuzz");
        menu.addSeparator();
        menu.addItem(18, "NAM Pedal Capture");
        menu.addItem(1, "NAM Amp Capture");
        menu.addItem(2, "Cabinet IR");
        menu.addSeparator();
        menu.addItem(11, "Graphic EQ");
        menu.addItem(15, "Chorus");
        menu.addItem(16, "Phaser");
        menu.addItem(17, "Flanger");
        menu.addItem(12, "Analog Delay");
        menu.addItem(13, "Reverb");
    }
    else
    {
        if (load.isVisible())
            menu.addItem(3, "Load file...");
        menu.addItem(4, "Duplicate", copy.isEnabled());
        menu.addItem(5, "Move left", up.isEnabled());
        menu.addItem(6, "Move right", down.isEnabled());
        menu.addSeparator();
        menu.addItem(7, "Remove");
    }
    menu.showMenuAsync(PopupMenu::Options().withTargetComponent(this).withMousePosition(),
        [safe = SafePointer<View>(this), key = selected, front, bottom = lower](int id)
        {
            if (!safe || bottom != safe->lower || key != safe->selected)
                return;
            switch (id)
            {
                case 1: safe->add(Rack::Type::nam, front); break;
                case 18: safe->add(Rack::Type::nam, front, Rack::NamStyle::pedal); break;
                case 2: safe->add(Rack::Type::ir, front); break;
                case 13: safe->add(Rack::Type::reverb, front); break;
                case 14: safe->add(Rack::Type::fuzz, front); break;
                case 15: safe->add(Rack::Type::chorus, front); break;
                case 16: safe->add(Rack::Type::phaser, front); break;
                case 17: safe->add(Rack::Type::flanger, front); break;
                case 12: safe->add(Rack::Type::delay, front); break;
                case 11: safe->add(Rack::Type::eq, front); break;
                case 10: safe->add(Rack::Type::compressor, front); break;
                case 8: safe->add(Rack::Type::overdrive, front); break;
                case 9: safe->add(Rack::Type::distortion, front); break;
                case 22: safe->add(Rack::Type::bluesOverdrive, front); break;
                case 19: safe->add(Rack::Type::transparentOverdrive, front); break;
                case 20: safe->add(Rack::Type::highGainDistortion, front); break;
                case 21: safe->add(Rack::Type::metalDistortion, front); break;
                case 3: safe->load.triggerClick(); break;
                case 4: safe->copy.triggerClick(); break;
                case 5: safe->up.triggerClick(); break;
                case 6: safe->down.triggerClick(); break;
                case 7: safe->remove.triggerClick(); break;
                default: break;
            }
        });
}

void PluginEditor::View::mouseDown(const MouseEvent& e)
{
    dragging.clear();
    drop = -1;
    if (e.y < 60 || e.y > 325)
        return;
    if (e.x < 115 || e.x >= 1005)
        return select(e.x < 115 ? inputKey : outputKey);
    if (two)
        chooseLane(e.y >= 190);
    for (bool front : { true, false })
        if (addBox(front).contains(e.getPosition()))
            return showMenu(true, front);
    const auto i = slotAt(e.getPosition());
    if (i < 0)
        return;
    const auto item = rows[static_cast<size_t>(i)];
    const bool power = powerBox(i).contains(e.getPosition());
    select(item.key);
    if (e.mods.isPopupMenu())
        return showMenu(false);
    if (power)
    {
        rack().bypass(item.key, !item.bypass);
        changed();
    }
    else
        dragging = item.key;
}

void PluginEditor::View::mouseDoubleClick(const MouseEvent&)
{
    if (load.isVisible() && dragging.isNotEmpty())
        load.triggerClick();
}

Rectangle<int> PluginEditor::View::dragTile(int i) const
{
    return two ? laneTile(i - first, lower, tileCount()) : tile(i).withHeight(237);
}

int PluginEditor::View::dropIndex(Point<int> pos) const
{
    const int source = index();
    const int end = first + tileCount();
    if (dragging.isEmpty() || dragging != selected || source < first || source >= end)
        return -1;
    const auto lane = dragTile(first).withX(two ? 158 : 125).withWidth(two ? 598 : 870);
    if (!lane.expanded(0, 6).contains(pos))
        return -1;

    // Choose a gap by tile centres, then account for removing the source.
    int gap = first;
    while (gap < end && pos.x >= dragTile(gap).getCentreX())
        ++gap;
    const int target = gap > source ? gap - 1 : gap;
    return target == source ? -1 : target;
}

void PluginEditor::View::drawDrop(Graphics& g)
{
    const int source = index();
    if (source < 0 || drop != dropIndex(dragPosition))
        return;
    const auto box = dragTile(drop);
    const int gap = drop + (drop > source ? 1 : 0);
    const int x = gap == first ? box.getX() - 3
                : gap == first + tileCount() ? box.getRight() + 3
                : (dragTile(gap - 1).getRight() + dragTile(gap).getX()) / 2;
    const auto accent = look.accent();
    g.setColour(Colours::black.withAlpha(0.62f));
    g.fillRoundedRectangle(dragTile(source).toFloat(), 7);
    const auto line = Rectangle<int>(x - 2, box.getY() - 3, 4, box.getHeight() + 6);
    g.setColour(Colours::black.withAlpha(0.85f));
    g.fillRoundedRectangle(line.expanded(2).toFloat(), 4);
    g.setColour(accent);
    g.fillRoundedRectangle(line.toFloat(), 2);
    for (int y : { line.getY(), line.getBottom() })
        g.fillEllipse(static_cast<float>(x - 5), static_cast<float>(y - 5), 10, 10);

    const auto& item = rows[static_cast<size_t>(source)];
    const auto name = blockLabel(item, false);
    const int left = x < (two ? 455 : 560) ? x + 12 : x - 162;
    const Rectangle<int> badge(left, std::clamp(dragPosition.y - 42, box.getY(), box.getBottom() - 30), 150, 30);
    g.setColour(Colour(0xff121619));
    g.fillRoundedRectangle(badge.toFloat(), 7);
    g.setColour(accent);
    g.drawRoundedRectangle(badge.toFloat(), 7, 1.5f);
    text(g, name + "  #" + String(drop + 1), badge.reduced(5, 0), 15);
}

void PluginEditor::View::mouseDrag(const MouseEvent& e)
{
    if (dragging.isEmpty())
        return;
    dragPosition = e.getPosition();
    drop = e.getDistanceFromDragStart() < 5 ? -1 : dropIndex(dragPosition);
    repaint(115, 60, 890, 265);
}

void PluginEditor::View::mouseUp(const MouseEvent& e)
{
    if (drop >= 0 && drop == dropIndex(e.getPosition()) && rack().moveTo(dragging, drop))
        changed();
    dragging.clear();
    drop = -1;
    repaint();
}

bool PluginEditor::View::isInterestedInFileDrag(const StringArray& files)
{
    return files.size() == 1 && File(files[0]).hasFileExtension("nam;wav");
}

void PluginEditor::View::filesDropped(const StringArray& files, int x, int y)
{
    if (!isInterestedInFileDrag(files))
        return;
    const File file(files[0]);
    const bool cab = file.hasFileExtension("wav");
    if (two && y >= 60 && y < 325)
        chooseLane(y >= 190);
    const auto i = y >= 330 ? index() : slotAt({ x, y });
    Rack::Key key;
    if (i >= 0 && i < static_cast<int>(rows.size())
        && rows[static_cast<size_t>(i)].type == (cab ? Rack::Type::ir : Rack::Type::nam))
        key = rows[static_cast<size_t>(i)].key;
    else
        key = rack().add(cab ? Rack::Type::ir : Rack::Type::nam, addBox(true).contains(x, y));
    if (key.isNotEmpty() && rack().load(key, file))
    {
        select(key);
        changed();
    }
}
