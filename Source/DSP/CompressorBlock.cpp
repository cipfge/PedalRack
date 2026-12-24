#include "CompressorBlock.h"

void CompressorBlock::prepare(const Spec& spec)
{
    // M102 nominal timings, interpreted as one-pole time constants.
    attackRate = static_cast<float>(-std::expm1(-1.0 / (0.005 * spec.sampleRate)));
    releaseRate = static_cast<float>(-std::expm1(-1.0 / spec.sampleRate));
    for (auto* smoother : { &sensitivity, &level, &mix })
        smoother->reset(spec.sampleRate, 0.010);
    reset();
}

void CompressorBlock::updateTargets() noexcept
{
    sensitivity.setTargetValue(controls->sensitivity.load() * 0.1f);
    const auto db = controls->levelDb.load();
    level.setTargetValue(db <= -60.0f ? 0.0f : juce::Decibels::decibelsToGain(db));
    mix.setTargetValue(isBypassed() ? 0.0f : 1.0f);
}

void CompressorBlock::reset() noexcept
{
    reduction = 0;
    controls->reductionDb.store(0);
    updateTargets();
    for (auto* smoother : { &sensitivity, &level, &mix })
        smoother->setCurrentAndTargetValue(smoother->getTargetValue());
}

void CompressorBlock::process(Audio audio) noexcept
{
    updateTargets();
    for (size_t n = 0; n < audio.getNumSamples(); ++n)
    {
        const float amount = sensitivity.getNextValue();
        // Approximate the OTA in dB. More sensitivity raises quiet notes and
        // increases the feedback depth. Output is downstream of the detector.
        const float openGain = 18.0f * amount;
        const float gain = juce::Decibels::decibelsToGain(openGain - reduction);
        float rectified = 0.0f;
        for (size_t ch = 0; ch < audio.getNumChannels(); ++ch)
            rectified = std::max(rectified, std::abs(audio.getChannelPointer(ch)[n]) * gain);

        // Full-wave feedback detector shared across channels. Scale the charging
        // current by the closed-loop gain to keep the attack stable at high sensitivity.
        const float depth = 9.0f * amount;
        const float excess = juce::Decibels::gainToDecibels(rectified) + 22.0f;
        const float error = depth * std::max(0.0f, excess) - reduction;
        const float rate = error > 0 ? attackRate / (1.0f + depth) : releaseRate;
        reduction = std::clamp(reduction + rate * error, 0.0f, 36.0f);

        // Round off attack overshoot before output trim. Share the correction
        // across channels and leave the detector and zero-sensitivity path alone.
        float wetGain = gain;
        if (rectified > 0.8f && gain > 1.0f)
        {
            const float excessPeak = rectified - 0.8f;
            const float limited = 0.8f + excessPeak / (1.0f + 5.0f * excessPeak);
            wetGain = std::max(1.0f, gain * limited / rectified);
        }
        const float multiplier = std::lerp(1.0f, wetGain * level.getNextValue(), mix.getNextValue());
        for (size_t ch = 0; ch < audio.getNumChannels(); ++ch)
            audio.getChannelPointer(ch)[n] *= multiplier;
    }
    controls->reductionDb.store(reduction * mix.getCurrentValue(), std::memory_order_relaxed);
}

std::unique_ptr<ProcessingBlock> CompressorBlock::duplicate() const
{
    auto copy = std::make_unique<CompressorBlock>();
    copy->controls->sensitivity = controls->sensitivity.load();
    copy->controls->levelDb = controls->levelDb.load();
    copy->setBypassed(isBypassed());
    return copy;
}
