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
}

void AudioEngine::process(juce::AudioBuffer<float>& buffer) noexcept
{
    juce::ScopedNoDenormals noDenormals;
    const bool requested = wantsDual();
    if (dual != requested && routeGain.getCurrentValue() == 0.0f)
    {
        dual = requested;
        mixer.reset();
    }
    routeGain.setTargetValue(dual == requested ? 1.0f : 0.0f);
    blocks.beginBuffer();
    lower.beginBuffer(!dual);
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
            output.process(chunk);
        }
    }
    input.level.publish();
    output.level.publish();
}
