#include "DriveBlock.h"

void DriveBlock::prepare(const Spec& spec)
{
    // Fourfold oversampling with linear-phase filters keeps the bypass path aligned.
    oversampler = std::make_unique<Oversampler>(spec.numChannels, 2, Oversampler::filterHalfBandFIREquiripple, true, true);
    oversampler->initProcessing(spec.maximumBlockSize);
    delay = juce::roundToInt(oversampler->getLatencyInSamples());
    mixer.prepare(spec);
    mixer.setWetLatency(static_cast<float>(delay));
    const auto rate = spec.sampleRate * 4.0;
    radians = juce::MathConstants<float>::twoPi / static_cast<float>(rate);
    bassCoeff = 1.0f - std::exp(-radians * (distortion ? 160.0f : 600.0f));
    for (auto* smoother : { &gain, &toneCoeff, &level })
        smoother->reset(rate, 0.015);
    reset();
}

void DriveBlock::updateTargets() noexcept
{
    const float driveDb = (distortion ? 12.0f : 0.0f) + controls->drive.load() * (distortion ? 0.42f : 0.32f);
    gain.setTargetValue(juce::Decibels::decibelsToGain(driveDb));
    const auto cutoff = 900.0f * std::pow(12.0f, controls->tone.load() * 0.01f);
    toneCoeff.setTargetValue(1.0f - std::exp(-radians * cutoff));
    level.setTargetValue(0.25f * juce::Decibels::decibelsToGain(controls->levelDb.load()));
    mixer.setWetMixProportion(isBypassed() ? 0.0f : 1.0f);
}

void DriveBlock::reset() noexcept
{
    if (!oversampler)
        return;
    channels = {};
    oversampler->reset();
    updateTargets();
    mixer.reset();
    for (auto* smoother : { &gain, &toneCoeff, &level })
        smoother->setCurrentAndTargetValue(smoother->getTargetValue());
}

void DriveBlock::process(Audio audio) noexcept
{
    updateTargets();
    mixer.pushDrySamples(audio);
    auto high = oversampler->processSamplesUp(audio);
    for (size_t n = 0; n < high.getNumSamples(); ++n)
    {
        const auto boost = gain.getNextValue();
        const auto alpha = toneCoeff.getNextValue();
        const auto output = level.getNextValue();
        for (size_t c = 0; c < high.getNumChannels(); ++c)
        {
            auto& state = channels[c];
            auto& sample = high.getChannelPointer(c)[n];
            state.bass += bassCoeff * (sample - state.bass);
            // OD retains clean lows. Distortion tightens the bass before hard clipping.
            const float clipped = distortion
                ? std::clamp(boost * (sample - 0.9f * state.bass), -1.0f, 1.0f)
                : std::tanh(boost * (sample - 0.75f * state.bass)) + 0.75f * state.bass;
            state.treble += alpha * (clipped - state.treble);
            sample = output * state.treble;
        }
    }
    oversampler->processSamplesDown(audio);
    mixer.mixWetSamples(audio);
}

std::unique_ptr<ProcessingBlock> DriveBlock::duplicate() const
{
    auto copy = std::make_unique<DriveBlock>(distortion);
    copy->controls->drive = controls->drive.load();
    copy->controls->tone = controls->tone.load();
    copy->controls->levelDb = controls->levelDb.load();
    copy->setBypassed(isBypassed());
    return copy;
}
