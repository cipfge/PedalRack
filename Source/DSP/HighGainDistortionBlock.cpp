#include "HighGainDistortionBlock.h"

void HighGainDistortionBlock::prepareCircuit(double rate)
{
    bass = 1 - std::exp(-radians * 60);
    presence = 1 - std::exp(-radians * 1540);
    slew = static_cast<float>(65000.0 / rate);
}

void HighGainDistortionBlock::updateTargets() noexcept
{
    gain.setTargetValue(std::pow(320.f, controls->drive.load() * 0.01f));
    // Clockwise closes the post-clipping low pass.
    const float hz = 11500.f * std::pow(475.f / 11500.f, controls->tone.load() * 0.01f);
    filterCoeff.setTargetValue(1 - std::exp(-radians * hz));
    const auto db = controls->levelDb.load();
    level.setTargetValue(db <= -60 ? 0.f : juce::Decibels::decibelsToGain(db - 7));
}

void HighGainDistortionBlock::processWet(Audio high) noexcept
{
    for (size_t n = 0; n < high.getNumSamples(); ++n)
    {
        const float drive = gain.getNextValue();
        const float filter = filterCoeff.getNextValue();
        const float output = level.getNextValue();
        for (size_t ch = 0; ch < high.getNumChannels(); ++ch)
        {
            auto& s = channels[ch];
            auto& x = high.getChannelPointer(ch)[n];
            s.low += bass * (x - s.low);
            s.mid += presence * (x - s.mid);
            const float boosted = x + (drive - 1) * (0.32f * (x - s.low) + 1.65f * (x - s.mid));
            // Slew-limited amplifier feeding a symmetric hard clipper.
            // Keep a finite slope even near the slew limit so a symmetric
            // high-frequency input cannot leave the amplifier stuck off-centre.
            const float delta = std::clamp(boosted, -3.f, 3.f) - s.opAmp;
            s.opAmp += delta * slew / (slew + std::abs(delta));
            const float clipped = std::clamp(s.opAmp, -0.62f, 0.62f);
            s.filtered += filter * (clipped - s.filtered);
            x = output * s.filtered;
        }
    }
}

std::unique_ptr<ProcessingBlock> HighGainDistortionBlock::duplicate() const
{
    auto copy = std::make_unique<HighGainDistortionBlock>();
    copySettingsTo(*copy);
    return copy;
}
