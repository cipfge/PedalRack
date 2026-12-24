#include "IRBlock.h"

// Bound the FFT work per short callback even when the host advertises a large maximum.
static constexpr unsigned partitionLimit = 64;

std::unique_ptr<ProcessingBlock> IRBlock::duplicate() const
{
    auto copy = std::make_unique<IRBlock>();
    copy->controls->gainDb.store(controls->gainDb.load());
    copy->controls->lowCut.store(controls->lowCut.load());
    copy->controls->highCut.store(controls->highCut.load());
    copy->controls->lowSlope = controls->lowSlope.load();
    copy->controls->highSlope = controls->highSlope.load();
    copy->controls->inverted = controls->inverted.load();
    copy->loader = loader->duplicate(copy->controls);
    return copy;
}

void IRBlock::Cut::prepare(const Spec& spec, bool highPass, float hz, int slope)
{
    maximum = static_cast<float>(spec.sampleRate * 0.49);
    order = slope / 6;
    fading = false;
    first.setType(highPass ? juce::dsp::FirstOrderTPTFilterType::highpass
                           : juce::dsp::FirstOrderTPTFilterType::lowpass);
    first.prepare(spec);
    // Butterworth pole pairs for orders 2, 3 and 4 (two sections).
    constexpr std::array q { 0.70710678f, 1.f, 0.5411961f, 1.306563f };
    for (size_t i = 0; i < sections.size(); ++i)
    {
        sections[i].setType(highPass ? juce::dsp::StateVariableTPTFilterType::highpass
                                     : juce::dsp::StateVariableTPTFilterType::lowpass);
        sections[i].prepare(spec);
        sections[i].setResonance(q[i]);
        weights[i].reset(spec.sampleRate, 0.020);
        weights[i].setCurrentAndTargetValue(slope == 6 * static_cast<int>(i + 1) ? 1.f : 0.f);
    }
    frequency.reset(spec.sampleRate, 0.020);
    mix.reset(spec.sampleRate, 0.020);
    frequency.setCurrentAndTargetValue(std::min(maximum, hz > 0 ? hz : (highPass ? 20.0f : 20000.0f)));
    cutoff(frequency.getCurrentValue());
    mix.setCurrentAndTargetValue(hz > 0 ? 1.0f : 0.0f);
}

void IRBlock::Cut::reset() noexcept
{
    first.reset();
    for (auto& section : sections)
        section.reset();
}

void IRBlock::Cut::cutoff(float hz)
{
    first.setCutoffFrequency(hz);
    for (auto& section : sections)
        section.setCutoffFrequency(hz);
}

void IRBlock::Cut::target(float hz, int slope)
{
    if (order != slope / 6)
    {
        // Clear only dormant histories. Preserve the outgoing response during the fade.
        if (!fading)
        {
            if (order != 1 && order != 3) first.reset();
            if (order != 2) sections[0].reset();
            if (order != 3) sections[1].reset();
            if (order != 4)
            {
                sections[2].reset();
                sections[3].reset();
            }
        }
        order = slope / 6;
        fading = true;
        for (size_t i = 0; i < weights.size(); ++i)
            weights[i].setTargetValue(order == static_cast<int>(i + 1) ? 1.f : 0.f);
    }
    if (hz > 0)
    {
        if (mix.getCurrentValue() == 0.f)
            reset();
        frequency.setTargetValue(std::min(maximum, hz));
    }
    mix.setTargetValue(hz > 0 ? 1.0f : 0.0f);
}

void IRBlock::Cut::advance()
{
    if (frequency.isSmoothing())
        cutoff(frequency.getNextValue());
    if (fading)
    {
        fading = false;
        for (auto& weight : weights)
        {
            weight.getNextValue();
            fading |= weight.isSmoothing();
        }
    }
    amount = mix.getNextValue();
}

float IRBlock::Cut::apply(int channel, float sample) noexcept
{
    if (amount == 0.f)
        return sample;
    if (!fading)
    {
        if (order == 2) return sample + amount * (sections[0].processSample(channel, sample) - sample);
        if (order == 1) return sample + amount * (first.processSample(channel, sample) - sample);
        const float result = order == 3 ? sections[1].processSample(channel, first.processSample(channel, sample))
                                       : sections[3].processSample(channel, sections[2].processSample(channel, sample));
        return sample + amount * (result - sample);
    }
    const float one = first.processSample(channel, sample);
    const float two = sections[0].processSample(channel, sample);
    const float three = sections[1].processSample(channel, one);
    const float four = sections[3].processSample(channel, sections[2].processSample(channel, sample));
    const float filtered = weights[0].getCurrentValue() * one + weights[1].getCurrentValue() * two
                         + weights[2].getCurrentValue() * three + weights[3].getCurrentValue() * four;
    return sample + amount * (filtered - sample);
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
    low.prepare(spec, true, controls->lowCut.load(), controls->lowSlope.load());
    high.prepare(spec, false, controls->highCut.load(), controls->highSlope.load());
    gain.reset(spec.sampleRate, 0.020);
    gain.setCurrentAndTargetValue((controls->inverted.load() ? -1.f : 1.f) * juce::Decibels::decibelsToGain(controls->gainDb.load()));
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
    low.reset();
    high.reset();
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

    gain.setTargetValue((controls->inverted.load() ? -1.f : 1.f) * juce::Decibels::decibelsToGain(controls->gainDb.load()));
    wet.setTargetValue(isBypassed() ? 0.0f : 1.0f);
    low.target(controls->lowCut.load(), controls->lowSlope.load());
    high.target(controls->highCut.load(), controls->highSlope.load());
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
