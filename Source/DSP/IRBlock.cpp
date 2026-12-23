#include "IRBlock.h"

// Bound the FFT work per short callback even when the host advertises a large maximum.
static constexpr unsigned partitionLimit = 64;

std::unique_ptr<ProcessingBlock> IRBlock::duplicate() const
{
    auto copy = std::make_unique<IRBlock>();
    copy->controls->gainDb.store(controls->gainDb.load());
    copy->controls->lowCut.store(controls->lowCut.load());
    copy->controls->highCut.store(controls->highCut.load());
    copy->loader = loader->duplicate(copy->controls);
    return copy;
}

void IRBlock::Cut::prepare(const Spec& spec, bool highPass, float hz)
{
    maximum = static_cast<float>(spec.sampleRate * 0.49);
    filter.setType(highPass ? juce::dsp::StateVariableTPTFilterType::highpass
                            : juce::dsp::StateVariableTPTFilterType::lowpass);
    filter.prepare(spec);
    frequency.reset(spec.sampleRate, 0.020);
    mix.reset(spec.sampleRate, 0.020);
    frequency.setCurrentAndTargetValue(std::min(maximum, hz > 0 ? hz : (highPass ? 20.0f : 20000.0f)));
    filter.setCutoffFrequency(frequency.getCurrentValue());
    mix.setCurrentAndTargetValue(hz > 0 ? 1.0f : 0.0f);
}

void IRBlock::Cut::target(float hz)
{
    if (hz > 0)
        frequency.setTargetValue(std::min(maximum, hz));
    mix.setTargetValue(hz > 0 ? 1.0f : 0.0f);
}

void IRBlock::Cut::advance()
{
    if (frequency.isSmoothing())
        filter.setCutoffFrequency(frequency.getNextValue());
    amount = mix.getNextValue();
}

float IRBlock::Cut::apply(int channel, float sample) noexcept
{
    return sample + amount * (filter.processSample(channel, sample) - sample);
}

void IRBlock::prepare(const Spec& spec)
{
    auto convolutionSpec = spec;
    convolutionSpec.maximumBlockSize = std::min(spec.maximumBlockSize, partitionLimit);
    loader->prepare(convolutionSpec);
    current = loader->take();
    previous = -1;
    for (auto* buffer : { &currentBuffer, &previousBuffer })
        buffer->setSize(static_cast<int>(spec.numChannels), static_cast<int>(spec.maximumBlockSize));
    low.prepare(spec, true, controls->lowCut.load());
    high.prepare(spec, false, controls->highCut.load());
    gain.reset(spec.sampleRate, 0.020);
    gain.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(controls->gainDb.load()));
    wet.reset(spec.sampleRate, 0.020);
    wet.setCurrentAndTargetValue(current >= 0 && !isBypassed() ? 1.0f : 0.0f);
    transition.reset(spec.sampleRate, 0.030);
    transition.setCurrentAndTargetValue(1.0f);
}

void IRBlock::reset() noexcept
{
    if (current >= 0)
        loader->get(current).reset();
    if (previous >= 0)
        loader->get(previous).reset();
    low.filter.reset();
    high.filter.reset();
}

void IRBlock::process(Audio audio) noexcept
{
    if (previous < 0)
    {
        const auto next = loader->take();
        if (next >= 0)
        {
            previous = current;
            current = next;
            transition.setCurrentAndTargetValue(previous >= 0 ? 0.0f : 1.0f);
            transition.setTargetValue(1.0f);
        }
    }
    if (current < 0)
        return;

    const auto render = [&](int slot, juce::AudioBuffer<float>& scratch)
    {
        auto output = Audio(scratch).getSubBlock(0, audio.getNumSamples());
        auto& convolution = loader->get(slot);
        for (size_t offset = 0; offset < audio.getNumSamples(); offset += partitionLimit)
        {
            const auto length = std::min<size_t>(partitionLimit, audio.getNumSamples() - offset);
            const auto inputSlice = audio.getSubBlock(offset, length);
            auto outputSlice = output.getSubBlock(offset, length);
            convolution.process(juce::dsp::ProcessContextNonReplacing<float>(inputSlice, outputSlice));
        }
    };
    render(current, currentBuffer);
    if (previous >= 0)
        render(previous, previousBuffer);

    gain.setTargetValue(juce::Decibels::decibelsToGain(controls->gainDb.load()));
    wet.setTargetValue(isBypassed() ? 0.0f : 1.0f);
    low.target(controls->lowCut.load());
    high.target(controls->highCut.load());
    for (int i = 0; i < static_cast<int>(audio.getNumSamples()); ++i)
    {
        low.advance();
        high.advance();
        const float fade = transition.getNextValue();
        const float scale = gain.getNextValue();
        const float mix = wet.getNextValue();
        for (int ch = 0; ch < static_cast<int>(audio.getNumChannels()); ++ch)
        {
            float sample = currentBuffer.getSample(ch, i);
            if (previous >= 0)
                sample = fade * sample + (1.0f - fade) * previousBuffer.getSample(ch, i);
            sample = high.apply(ch, low.apply(ch, sample)) * scale;
            auto& dry = audio.getChannelPointer(static_cast<size_t>(ch))[i];
            dry = (1.0f - mix) * dry + mix * sample;
        }
    }
    if (previous >= 0 && !transition.isSmoothing())
    {
        loader->retire(previous);
        previous = -1;
    }
}
