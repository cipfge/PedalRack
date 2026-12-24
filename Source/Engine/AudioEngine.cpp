#include "AudioEngine.h"

void AudioEngine::prepare(ProcessingBlock::Spec spec)
{
    spec.maximumBlockSize = std::max(1u, spec.maximumBlockSize);
    maxSize = spec.maximumBlockSize;
    stereo.store(spec.numChannels == 2);
    dual = wantsDual();
    routeGain.reset(spec.sampleRate, 0.005);
    routeGain.setCurrentAndTargetValue(1);
    if (monoInput && spec.numChannels == 2)
        mixer.prepare(spec);
    resume.reset(spec.sampleRate, 0.010);
    resume.setCurrentAndTargetValue(!dual && laneRestoring(false) ? 0.0f : 1.0f);
    warmupLength = juce::roundToInt(spec.sampleRate * 0.020);
    warmup = !dual && laneRestoring(false) ? warmupLength : 0;
    input.prepare(spec);
    output.prepare(spec);
    for (auto& stamp : lastClip)
        stamp.store(0, std::memory_order_relaxed);
    blocks.prepare(spec);
    reportedLatency.store(latencySamples());
}

void AudioEngine::stop()
{
    reset();
    blocks.stop();
}

void AudioEngine::reset() noexcept
{
    input.reset();
    blocks.reset();
    lower.reset();
    mixer.reset();
    output.reset();
    for (auto& stamp : lastClip)
        stamp.store(0, std::memory_order_relaxed);
}

bool AudioEngine::outputClipped(size_t channel) const noexcept
{
    if (channel >= lastClip.size())
        return false;
    const auto stamp = lastClip[channel].load(std::memory_order_relaxed);
    return stamp != 0 && juce::Time::getHighResolutionTicks() - stamp < 2 * juce::Time::getHighResolutionTicksPerSecond();
}

void AudioEngine::process(juce::AudioBuffer<float>& buffer, juce::SmoothedValue<float>* outputTrim) noexcept
{
    juce::ScopedNoDenormals noDenormals;
    const auto revision = presetRevision.load();
    const bool switching = revision != renderedRevision;
    // A previous edit may still need acknowledgement before its replacement
    // can publish. Consume both orders even when we must silence this buffer.
    blocks.beginBuffer(switching);
    lower.beginBuffer(switching || !dual);
    if ((revision & 1) || blocks.activeRevision() != revision || lower.activeRevision() != revision)
    {
        buffer.clear();
        input.level.begin();
        input.level.publish();
        output.level.begin();
        output.level.publish();
        return;
    }
    const bool requested = wantsDual();
    if (switching)
    {
        renderedRevision = revision;
        dual = requested;
        if (monoInput && stereo.load())
            mixer.syncRouting();
        warmup = 0;
        resume.setCurrentAndTargetValue(1);
        routeGain.setCurrentAndTargetValue(0);
    }
    if (dual != requested && routeGain.getCurrentValue() == 0.0f)
    {
        dual = requested;
        if (!dual)
            lower.reset();
        mixer.reset();
    }
    routeGain.setTargetValue(dual == requested ? 1.0f : 0.0f);
    reportedLatency.store(dual ? std::max(blocks.activeLatency(), lower.activeLatency()) : blocks.activeLatency());
    const std::array loading { laneRestoring(false), laneRestoring(true) };
    const bool hold = !dual && loading[0];
    if (hold)
    {
        buffer.clear();
        resume.setCurrentAndTargetValue(0);
        warmup = warmupLength;
    }
    else
        resume.setTargetValue(1);
    input.level.begin();
    output.level.begin();
    ProcessingBlock::Audio audio(buffer);
    if (audio.getNumChannels() == 1 || audio.getNumChannels() == 2)
    {
        for (size_t offset = 0; offset < audio.getNumSamples(); offset += maxSize)
        {
            auto chunk = audio.getSubBlock(offset, std::min(maxSize, audio.getNumSamples() - offset));
            if (monoInput && !dual && chunk.getNumChannels() == 2)
                chunk.getSingleChannelBlock(1).copyFrom(chunk.getSingleChannelBlock(0));
            input.process(chunk);
            if (dual && chunk.getNumChannels() == 2)
                mixer.process(chunk, blocks, lower, loading);
            else
                blocks.process(chunk);
            if (routeGain.isSmoothing() || routeGain.getCurrentValue() != 1.0f)
                chunk.multiplyBy(routeGain);
            if (hold)
                chunk.clear();
            else if (warmup > 0 || resume.isSmoothing())
                for (size_t i = 0; i < chunk.getNumSamples(); ++i)
                {
                    const auto amount = warmup > 0 ? 0.0f : resume.getNextValue();
                    if (warmup > 0)
                        --warmup;
                    for (size_t ch = 0; ch < chunk.getNumChannels(); ++ch)
                        chunk.getChannelPointer(ch)[i] *= amount;
                }
            if (outputTrim != nullptr)
                chunk.multiplyBy(*outputTrim);
            output.process(chunk);
        }
    }
    if (presetRevision.load() != revision)
    {
        buffer.clear();
        output.level.begin();
    }
    input.level.publish();
    output.level.publish();
    // Keep brief full-scale hits visible between editor polls, even if playback stops.
    for (size_t ch = 0; ch < lastClip.size(); ++ch)
        if (outputPeak(ch) >= 1.0f)
            lastClip[ch].store(juce::Time::getHighResolutionTicks(), std::memory_order_relaxed);
}
