#include "CompressorBlock.h"

void CompressorBlock::prepare(const Spec& spec)
{
    sampleRate = static_cast<float>(spec.sampleRate);
    releaseRate = 1.0f - std::exp(-1.0f / (0.120f * sampleRate));
    peakDecay = std::exp(-1.0f / (0.030f * sampleRate));
    for (auto* smoother : { &sustain, &attackRate, &level, &mix })
        smoother->reset(spec.sampleRate, 0.010);
    reset();
}

void CompressorBlock::updateTargets() noexcept
{
    sustain.setTargetValue(controls->sustain.load());
    // Logarithmic attack from 1 to 50 ms. Slower settings preserve pick transients.
    const float seconds = 0.001f * std::pow(50.0f, controls->attack.load() * 0.1f);
    attackRate.setTargetValue(1.0f - std::exp(-1.0f / (seconds * sampleRate)));
    level.setTargetValue(juce::Decibels::decibelsToGain(controls->levelDb.load()));
    mix.setTargetValue(isBypassed() ? 0.0f : 1.0f);
}

void CompressorBlock::reset() noexcept
{
    envelope = reduction = 0;
    controls->reductionDb.store(0);
    updateTargets();
    for (auto* smoother : { &sustain, &attackRate, &level, &mix })
        smoother->setCurrentAndTargetValue(smoother->getTargetValue());
}

void CompressorBlock::process(Audio audio) noexcept
{
    updateTargets();
    for (size_t n = 0; n < audio.getNumSamples(); ++n)
    {
        // One detector and gain for both channels preserves the stereo image.
        envelope *= peakDecay;
        for (size_t ch = 0; ch < audio.getNumChannels(); ++ch)
            envelope = std::max(envelope, std::abs(audio.getChannelPointer(ch)[n]));

        const float amount = sustain.getNextValue();
        const float threshold = 4.0f - 4.0f * amount;
        const float over = juce::Decibels::gainToDecibels(envelope) - threshold;
        // 4:1 compression with a 6 dB soft knee and unity at zero sustain.
        const float knee = std::max(0.0f, over + 3.0f);
        const float target = 0.75f * std::min(amount, 1.0f) * (over < 3 ? knee * knee / 12.0f : over);
        const float attack = attackRate.getNextValue();
        reduction += (target - reduction) * (target > reduction ? attack : releaseRate);
        const float gain = level.getNextValue() * juce::Decibels::decibelsToGain(-reduction);
        const float multiplier = std::lerp(1.0f, gain, mix.getNextValue());
        for (size_t ch = 0; ch < audio.getNumChannels(); ++ch)
            audio.getChannelPointer(ch)[n] *= multiplier;
    }
    controls->reductionDb.store(reduction * mix.getCurrentValue(), std::memory_order_relaxed);
}

std::unique_ptr<ProcessingBlock> CompressorBlock::duplicate() const
{
    auto copy = std::make_unique<CompressorBlock>();
    copy->controls->sustain = controls->sustain.load();
    copy->controls->attack = controls->attack.load();
    copy->controls->levelDb = controls->levelDb.load();
    copy->setBypassed(isBypassed());
    return copy;
}
