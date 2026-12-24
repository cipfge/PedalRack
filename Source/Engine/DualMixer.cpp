#include "DualMixer.h"

void DualMixer::Lane::targets() noexcept
{
    const auto gain = controls.mute->load() > 0.5f ? 0.0f : juce::Decibels::decibelsToGain(controls.gain->load());
    const float pan = controls.pan->load() * 0.01f;
    left.setTargetValue(gain * std::sqrt(0.5f * (1.0f - pan)));
    right.setTargetValue(gain * std::sqrt(0.5f * (1.0f + pan)));
    wet.setTargetValue(controls.bypass->load() > 0.5f ? 0.0f : 1.0f);
}

void DualMixer::prepare(ProcessingBlock::Spec spec)
{
    second.setSize(2, static_cast<int>(spec.maximumBlockSize));
    dry.setSize(2, static_cast<int>(spec.maximumBlockSize));
    history.setSize(4, capacity);
    for (auto& lane : lanes)
    {
        lane.targets();
        lane.ready.reset(spec.sampleRate, 0.020);
        lane.ready.setCurrentAndTargetValue(1.0f);
        for (auto* value : { &lane.left, &lane.right, &lane.wet })
            value->reset(spec.sampleRate, 0.010);
    }
    reset();
}

void DualMixer::reset() noexcept
{
    position = filled = 0;
}

void DualMixer::syncRouting() noexcept
{
    reset();
    for (auto& lane : lanes)
    {
        lane.targets();
        for (auto* value : { &lane.left, &lane.right, &lane.wet })
            value->setCurrentAndTargetValue(value->getTargetValue());
        lane.ready.setCurrentAndTargetValue(1);
    }
}

void DualMixer::process(ProcessingBlock::Audio audio, SignalChain& a, SignalChain& b,
                        std::array<bool, 2> hold) noexcept
{
    using Audio = ProcessingBlock::Audio;
    const auto count = audio.getNumSamples();
    auto other = Audio(second).getSubBlock(0, count);
    auto source = Audio(dry).getSubBlock(0, count);
    source.copyFrom(audio);
    // Duplicate each source before processing so linked detectors cannot see the opposite lane.
    for (size_t ch = 0; ch < 2; ++ch)
        other.getSingleChannelBlock(ch).copyFrom(source.getSingleChannelBlock(1));
    audio.getSingleChannelBlock(1).copyFrom(source.getSingleChannelBlock(0));
    // Continue consuming publications during recall, without leaking a partial chain.
    if (hold[0]) audio.clear();
    if (hold[1]) other.clear();
    a.process(audio);
    b.process(other);

    const int latency = std::max(a.activeLatency(), b.activeLatency());
    const int delays[] { latency - a.activeLatency(), latency - b.activeLatency() };
    jassert(latency < capacity);
    for (size_t i = 0; i < lanes.size(); ++i)
    {
        auto& lane = lanes[i];
        lane.targets();
        if (hold[i])
            lane.ready.setCurrentAndTargetValue(0);
        else
            lane.ready.setTargetValue(1);
    }
    for (size_t n = 0; n < count; ++n)
    {
        const float processed[] { audio.getChannelPointer(0)[n], other.getChannelPointer(1)[n] };
        float left = 0, right = 0;
        for (size_t i = 0; i < lanes.size(); ++i)
        {
            auto& lane = lanes[i];
            const auto aligned = [&](int channel, float sample, int delay)
            {
                auto* ring = history.getWritePointer(channel);
                ring[position] = sample;
                return delay <= filled ? ring[(position + capacity - delay) % capacity] : 0.0f;
            };
            const int channel = static_cast<int>(i);
            const float direct = aligned(channel, source.getChannelPointer(i)[n], latency);
            const float wet = aligned(channel + 2, processed[i], delays[i]);
            const float value = std::lerp(direct, wet * lane.ready.getNextValue(), lane.wet.getNextValue());
            left += value * lane.left.getNextValue();
            right += value * lane.right.getNextValue();
        }
        audio.getChannelPointer(0)[n] = left;
        audio.getChannelPointer(1)[n] = right;
        position = (position + 1) % capacity;
        filled = std::min(capacity - 1, filled + 1);
    }
}
