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
    prepareCircuit(rate);
    for (auto* smoother : { &gain, &filterCoeff, &level })
        smoother->reset(rate, 0.015);
    reset();
}

void DriveBlock::reset() noexcept
{
    if (!oversampler)
        return;
    resetCircuit();
    oversampler->reset();
    updateTargets();
    mixer.setWetMixProportion(isBypassed() ? 0.0f : 1.0f);
    mixer.reset();
    for (auto* smoother : { &gain, &filterCoeff, &level })
        smoother->setCurrentAndTargetValue(smoother->getTargetValue());
}

void DriveBlock::process(Audio audio) noexcept
{
    updateTargets();
    mixer.setWetMixProportion(isBypassed() ? 0.0f : 1.0f);
    mixer.pushDrySamples(audio);
    auto high = oversampler->processSamplesUp(audio);
    processWet(high);
    oversampler->processSamplesDown(audio);
    mixer.mixWetSamples(audio);
}

void DriveBlock::copySettingsTo(DriveBlock& copy) const
{
    copy.controls->drive = controls->drive.load();
    copy.controls->tone = controls->tone.load();
    copy.controls->levelDb = controls->levelDb.load();
    copy.setBypassed(isBypassed());
}
