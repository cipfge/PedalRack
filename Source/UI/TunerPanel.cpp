#include "TunerPanel.h"

using namespace juce;

TunerPanel::TunerPanel(Tuner& source, RackLook& style) : tuner(source), look(style)
{
    setOpaque(true);
    addAndMakeVisible(reference);
    reference.setName("A4 reference");
    reference.setBounds(477, 12, 340, 38);
    reference.setSliderStyle(Slider::LinearHorizontal);
    reference.setTextBoxStyle(Slider::TextBoxRight, false, 90, 30);
    reference.setTextValueSuffix(" Hz");
    reference.onValueChange = [this] { repaint(); };
    addAndMakeVisible(mute);
    mute.setBounds(905, 11, 175, 40);
    mute.onClick = [this] { tuner.mute(mute.getToggleState()); };
}

TunerPanel::~TunerPanel()
{
    tuner.enable(false);
}

void TunerPanel::open(bool on)
{
    tuner.enable(on);
    mute.setToggleState(false, dontSendNotification);
    frequency = 0;
    missing = 0;
    angle = 0;
    lastUpdate = Time::getMillisecondCounterHiRes();
    setVisible(on);
}

double TunerPanel::midiNote() const
{
    return frequency > 0 ? 69 + 12 * std::log2(frequency / reference.getValue()) : 0;
}

void TunerPanel::update(double rate)
{
    const double hz = tuner.measure(rate);
    if (hz > 0)
    {
        frequency = hz;
        missing = 0;
    }
    else if (++missing >= 5)
        frequency = 0;
    const double now = Time::getMillisecondCounterHiRes();
    const double elapsed = std::min(0.1, (now - lastUpdate) * 0.001);
    lastUpdate = now;
    const auto midi = midiNote();
    const int cents = roundToInt(100 * (midi - roundToInt(midi)));
    const double speed = frequency == 0 ? 0.65 : std::abs(cents) <= 2 ? 0.0 : cents * 0.10;
    angle = std::fmod(angle + static_cast<float>(elapsed * speed), MathConstants<float>::twoPi);
    repaint();
}

void TunerPanel::paint(Graphics& g)
{
    g.fillAll(Colour(look.minimal ? 0xff202020 : 0xff171c21));
    const auto label = [&](const String& value, int x, int y, int w, int h, float size, Colour colour)
    {
        g.setColour(colour);
        g.setFont(FontOptions(size, Font::bold));
        g.drawText(value, x, y, w, h, Justification::centred);
    };
    label("TUNER", 20, 10, 112, 42, 24, Colours::white);
    label("Left input", 135, 10, 100, 42, 16, RackLook::muted);
    label("A4 reference", 352, 10, 125, 42, 16, Colours::white);
    g.setColour(RackLook::line);
    g.drawHorizontalLine(62, 16, 1088);

    const bool valid = frequency > 0;
    const double midi = midiNote();
    const int note = roundToInt(midi);
    const int cents = roundToInt(100 * (midi - note));
    const bool tuned = valid && std::abs(cents) <= 2;
    const auto ink = tuned ? Colour(0xff70eda8) : look.accent();
    constexpr std::array names { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const String name = valid ? String(names[static_cast<size_t>(note % 12)]) + String(note / 12 - 1) : "--";
    // A rotating trail follows the pitch error and locks into a solid ring in tune.
    constexpr int segments = 60;
    for (int i = 0; i < segments; ++i)
    {
        const float a = MathConstants<float>::twoPi * static_cast<float>(i) / segments;
        const float direction = valid && cents < 0 ? -1.0f : 1.0f;
        const float distance = std::fmod(direction * (angle - a) + 2 * MathConstants<float>::twoPi,
                                         MathConstants<float>::twoPi);
        const float intensity = tuned ? 1.0f : std::max(0.0f, 1.0f - distance / 2.4f);
        g.setColour(RackLook::line.interpolatedWith(ink, valid ? intensity : intensity * 0.55f));
        const auto centre = Point<float>(143, 190);
        g.drawLine({ centre.getPointOnCircumference(94, a), centre.getPointOnCircumference(104, a) }, 3);
    }
    label(name, 60, 127, 166, 90, 72, valid ? ink : RackLook::muted);
    if (valid)
    {
        label(String(frequency, 1) + " Hz", 60, 211, 166, 36, 21, RackLook::muted);
        const String offset = (cents > 0 ? "+" : String()) + String(cents) + " cents";
        label(tuned ? "In tune" : offset, 280, 85, 780, 52, 30, ink);
    }

    for (int tick = -50; tick <= 50; tick += 2)
    {
        const int x = 670 + tick * 7;
        const int height = tick == 0 ? 80 : tick % 10 == 0 ? 56 : 26;
        g.setColour(tick == 0 ? ink : tick % 10 == 0 ? RackLook::muted : RackLook::line);
        g.fillRect(x - 1, 190 - height / 2, 3, height);
        if (tick % 10 == 0)
            label((tick > 0 ? "+" : String()) + String(tick), x - 28, 232, 56, 23, 15, RackLook::muted);
    }
    if (valid)
    {
        g.setColour(ink);
        g.fillRoundedRectangle(static_cast<float>(667 + cents * 7), 145, 7, 90, 3);
    }
    label("FLAT", 280, 263, 80, 24, 15, RackLook::muted);
    label("SHARP", 980, 263, 80, 24, 15, RackLook::muted);
}
