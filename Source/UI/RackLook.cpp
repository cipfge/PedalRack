#include "RackLook.h"

using namespace juce;

RackLook::RackLook()
{
    setColour(TextButton::textColourOffId, Colours::white);
    setColour(Slider::textBoxTextColourId, Colours::white);
    setColour(Slider::textBoxBackgroundColourId, Colour(0xff111417));
    setColour(Slider::textBoxOutlineColourId, line);
    setColour(PopupMenu::backgroundColourId, Colour(0xff171b20));
    setColour(PopupMenu::highlightedBackgroundColourId, Colour(0xff145259));
}

Font RackLook::getTextButtonFont(TextButton&, int)
{
    return Font(FontOptions(16.0f, Font::bold));
}

void RackLook::drawButtonBackground(Graphics& g, Button& button, const Colour&, bool over, bool down)
{
    const auto box = button.getLocalBounds().toFloat().reduced(1);
    if (minimal)
    {
        g.setColour(down ? Colour(0xff365447) : over ? Colour(0xff333333) : Colour(0xff222222));
        g.fillRoundedRectangle(box, 4);
        g.setColour(over ? accent() : Colour(0xff555555));
        g.drawRoundedRectangle(box, 4, 1);
        return;
    }
    g.setColour(down ? Colour(0xff115660) : over ? Colour(0xff30383e) : Colour(0xff1a1f24));
    g.fillRoundedRectangle(box, 6);
    g.setColour(over ? accent() : line);
    g.drawRoundedRectangle(box, 6, 1.2f);
}

void RackLook::power(Graphics& g, Point<float> p, bool enabled)
{
    g.setColour(enabled ? accent() : muted);
    Path arc;
    arc.addCentredArc(p.x, p.y, 8, 8, 0, 0.65f, MathConstants<float>::twoPi - 0.65f, true);
    g.strokePath(arc, PathStrokeType(2, PathStrokeType::curved, PathStrokeType::rounded));
    g.drawLine(p.x, p.y - 10, p.x, p.y, 2);
}

void RackLook::drawToggleButton(Graphics& g, ToggleButton& button, bool over, bool)
{
    const bool on = button.getToggleState();
    const float y = button.getHeight() * 0.5f;
    const auto box = Rectangle<float>(1, y - 11, 46, 22);
    if (minimal)
    {
        g.setColour(on ? accent() : over ? Colours::white : muted);
        g.fillRoundedRectangle(box, 11);
        g.setColour(Colour(0xff141414));
        g.fillEllipse(on ? 28.0f : 4.0f, y - 8, 16, 16);
    }
    else
    {
        g.setColour(Colours::black);
        g.fillRoundedRectangle(box, 11);
        g.setColour(on || over ? accent() : muted);
        g.drawRoundedRectangle(box, 11, 1.5f);
        g.setColour(on ? accent() : muted);
        g.fillEllipse(on ? 28.0f : 4.0f, y - 8, 16, 16);
    }
    g.setColour(Colours::white);
    g.setFont(FontOptions(16, Font::bold));
    g.drawText(button.getButtonText(), button.getLocalBounds().withTrimmedLeft(58), Justification::centredLeft);
}

void RackLook::drawRotarySlider(Graphics& g, int x, int y, int w, int h, float value,
                                float start, float end, Slider& slider)
{
    const float cx = x + w * 0.5f, cy = y + h * 0.5f;
    const float radius = std::min(w, h) * 0.46f;
    const float angle = start + value * (end - start);
    auto circle = [=](float r) { return Rectangle<float>(cx - r, cy - r, 2*r, 2*r); };
    auto arc = [&](float finish, Colour colour)
    {
        Path p;
        p.addCentredArc(cx, cy, radius, radius, 0, start, finish, true);
        g.setColour(colour);
        g.strokePath(p, PathStrokeType(5, PathStrokeType::curved, PathStrokeType::rounded));
    };
    if (minimal)
    {
        arc(end, Colour(0xff606060));
        arc(angle, accent());
        g.drawLine(Line<float>::fromStartAndAngle({ cx, cy }, radius, angle).withShortenedStart(radius - 15), 3);
        return;
    }
    g.setColour(Colours::black.withAlpha(0.55f));
    g.fillEllipse(circle(radius * 0.89f).translated(0, 5));
    arc(end, Colour(0xff40474d));
    arc(angle, slider.isMouseOverOrDragging() ? Colours::white : accent());
    const float r = radius * 0.85f;
    g.setGradientFill(ColourGradient(Colour(0xff727980), cx, cy-r, Colour(0xff090b0d), cx, cy+r, false));
    g.fillEllipse(circle(r));
    g.setGradientFill(ColourGradient(Colour(0xff363b40), cx-r, cy-r, Colour(0xff0a0c0e), cx+r, cy+r, false));
    g.fillEllipse(circle(r-2));
    g.setColour(Colours::black.withAlpha(0.22f));
    for (float ring = 3; ring < r-2; ring += 2)
        g.drawEllipse(circle(ring), 0.6f);
    g.setColour(Colours::white);
    g.drawLine(Line<float>::fromStartAndAngle({ cx, cy }, r-4, angle).withShortenedStart(r*0.52f), 3.5f);
}


Slider::SliderLayout RackLook::getSliderLayout(Slider& slider)
{
    auto layout = LookAndFeel_V4::getSliderLayout(slider);
    if (minimal && slider.isRotary())
        layout.textBoxBounds = layout.sliderBounds.withSizeKeepingCentre(100, 28);
    return layout;
}

void RackLook::drawModule(Graphics& g, Rectangle<int> area, bool cabinet, Colour colour)
{
    Graphics::ScopedSaveState save(g);
    const float w = cabinet ? 110.0f : 180.0f;
    const float h = cabinet ? 110.0f : 90.0f;
    const auto scale = std::min(area.getWidth() / w, area.getHeight() / h);
    g.addTransform(AffineTransform::translation(-w/2, -h/2).scaled(scale)
                       .translated(static_cast<float>(area.getCentreX()), static_cast<float>(area.getCentreY())));
    g.setColour(colour);
    if (cabinet)
    {
        g.drawRoundedRectangle(3, 3, 104, 104, 5, 2);
        g.drawRoundedRectangle(8, 8, 94, 94, 3, 1);
        for (float x : { 33.0f, 77.0f })
            for (float y : { 33.0f, 77.0f })
            {
                g.drawEllipse(x-18, y-18, 36, 36, 2);
                g.drawEllipse(x-5, y-5, 10, 10, 1.5f);
            }
    }
    else
    {
        Path handle;
        handle.startNewSubPath(58, 12);
        handle.cubicTo(62, 0, 118, 0, 122, 12);
        g.strokePath(handle, PathStrokeType(2));
        g.drawRoundedRectangle(3, 12, 174, 73, 6, 2);
        g.drawRoundedRectangle(9, 18, 162, 61, 3, 1.5f);
        g.setFont(FontOptions(20, Font::bold | Font::italic));
        g.drawText("NAM", 9, 18, 162, 31, Justification::centred);
        g.drawLine(9, 49, 171, 49, 1.5f);
        g.fillEllipse(20, 62, 4, 4);
        for (float x = 44; x <= 152; x += 27)
        {
            g.drawEllipse(x-7, 57, 14, 14, 1.5f);
            g.drawLine(x, 56, x, 62, 2);
        }
    }
}


void RackLook::drawPedal(Graphics& g, Rectangle<int> area, PedalArt art, Colour ink, bool bypass)
{
    Graphics::ScopedSaveState save(g);
    const auto scale = std::min(area.getWidth()/104.0f, area.getHeight()/150.0f);
    g.addTransform(AffineTransform::translation(-52, -75).scaled(scale)
                       .translated(static_cast<float>(area.getCentreX()), static_cast<float>(area.getCentreY())));
    const auto body = art.body;
    if (!minimal)
    {
        g.setColour(Colours::black);
        g.fillRoundedRectangle(4, 6, 96, 143, 8);
        g.setGradientFill(ColourGradient(body.brighter(0.35f), 5, 3, body.darker(0.5f), 85, 145, false));
        g.fillRoundedRectangle(4, 2, 96, 142, 8);
        ink = Colours::white;
    }
    g.setColour(minimal ? ink : body.brighter());
    g.drawRoundedRectangle(4, 2, 96, 142, 8, 2);
    if (art.knobs == 0)
    {
        constexpr std::array positions { 21, 25, 30, 34, 30, 25, 21, 27 };
        for (size_t i = 0; i < positions.size(); ++i)
        {
            const int x = 15 + static_cast<int>(i) * 10 + (i == 7 ? 4 : 0);
            g.setColour(Colours::black);
            g.fillRect(x - 2, 14, 4, 27);
            g.setColour(ink);
            g.fillRect(x - 4, positions[i], 8, 4);
        }
    }
    for (int i = 0; i < art.knobs; ++i)
    {
        const float spacing = art.knobs == 2 ? 44.0f : art.knobs == 4 ? 22.0f : 30.0f;
        const float x = 52.0f + (i - 0.5f * (art.knobs - 1)) * spacing;
        const float radius = art.knobs == 4 ? 9.0f : 11.0f;
        const Rectangle<float> knob(x - radius, 27 - radius, 2 * radius, 2 * radius);
        g.setColour(Colour(0xff191919));
        g.fillEllipse(knob);
        g.setColour(ink);
        g.drawEllipse(knob, 1.5f);
        g.drawLine(x, 27 - radius, x, 24, 2);
    }
    g.setFont(FontOptions(20, Font::bold | Font::italic));
    g.drawText(art.label, 5, 45, 94, 26, Justification::centred);
    g.setColour(bypass ? line : minimal ? ink : Colour(0xffffedaa));
    g.fillEllipse(48, 77, 8, 8);
    if (!minimal)
    {
        g.setColour(Colour(0xff202020));
        g.fillRoundedRectangle(13, 93, 78, 42, 4);
        g.setColour(Colour(0xff414141));
        for (int y = 99; y < 134; y += 5)
            g.fillRect(18, y, 68, 2);
    }
    else
    {
        g.drawEllipse(39, 101, 26, 26, 2);
        g.drawEllipse(44, 106, 16, 16, 1);
    }
}
