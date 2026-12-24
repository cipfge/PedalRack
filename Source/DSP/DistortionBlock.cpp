#include "DistortionBlock.h"

void DistortionBlock::prepareCircuit(double rate)
{
    // Backward Euler for the 1 nF shunt capacitor. The 10k series and
    // output resistors contribute equal conductances. Solve off-thread.
    capacitor = static_cast<float>(10000.0 * 1.0e-9 * rate);
    coupling = 1.0f - std::exp(-radians * 8.0f);
    // Feedback pole from 1 Mohm and 10 pF.
    bandwidth = 1.0f - std::exp(-100000.0f / static_cast<float>(rate));
    diodeCurve.resize(4097);
    for (size_t i = 0; i < diodeCurve.size(); ++i)
    {
        const double drive = static_cast<double>(i) / 256.0;
        double v = i == 0 ? 0.0 : diodeCurve[i - 1];
        // Approximate matched germanium diodes with Is = 100 nA and nVt = 40 mV.
        for (int step = 0; step < 5; ++step)
        {
            const double current = (2.0 + capacitor) * v + 0.002 * std::sinh(v / 0.04);
            v -= (current - drive) / (2.0 + capacitor + 0.05 * std::cosh(v / 0.04));
        }
        diodeCurve[i] = static_cast<float>(v);
    }
}

float DistortionBlock::clip(float voltage, Channel& state) const noexcept
{
    state.dc += coupling * (voltage - state.dc);
    const float drive = voltage - state.dc + capacitor * state.treble;
    const float pos = std::min(4095.0f, std::abs(drive) * 256.0f);
    const auto index = static_cast<size_t>(pos);
    const auto value = std::lerp(diodeCurve[index], diodeCurve[index + 1], pos - static_cast<float>(index));
    state.treble = std::copysign(value, drive);
    return state.treble;
}

void DistortionBlock::updateTargets() noexcept
{
    const auto db = controls->levelDb.load();
    // Reverse-log 1M distortion pot in series with 4.7k and 47 nF.
    const auto rotation = controls->drive.load() * 0.01f;
    const auto resistance = 4700.0f + 1.0e6f * (std::pow(100.0f, 1.0f - rotation) - 1.0f) / 99.0f;
    gain.setTargetValue(1.0e6f / resistance);
    filterCoeff.setTargetValue(1.0f - std::exp(-radians / (juce::MathConstants<float>::twoPi * resistance * 47e-9f)));
    // Match the overdrive's RMS level near a -12 dBFS input at mid drive.
    level.setTargetValue(db <= -60 ? 0.0f : juce::Decibels::decibelsToGain(db - 6.0f));
}

void DistortionBlock::processWet(Audio high) noexcept
{
    for (size_t n = 0; n < high.getNumSamples(); ++n)
    {
        const auto boost = gain.getNextValue();
        const auto alpha = filterCoeff.getNextValue();
        const auto output = level.getNextValue();
        for (size_t c = 0; c < high.getNumChannels(); ++c)
        {
            auto& state = channels[c];
            auto& sample = high.getChannelPointer(c)[n];
            state.bass += alpha * (sample - state.bass);
            state.feedback += bandwidth * (boost * (sample - state.bass) - state.feedback);
            const float voltage = std::clamp(sample + state.feedback, -3.0f, 3.0f);
            sample = output * clip(voltage, state);
        }
    }
}

std::unique_ptr<ProcessingBlock> DistortionBlock::duplicate() const
{
    auto copy = std::make_unique<DistortionBlock>();
    copySettingsTo(*copy);
    return copy;
}
