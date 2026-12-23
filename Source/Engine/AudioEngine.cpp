#include "AudioEngine.h"

void AudioEngine::prepare(ProcessingBlock::Spec spec)
{
    spec.maximumBlockSize = std::max(1u, spec.maximumBlockSize);
    maxSize = spec.maximumBlockSize;
    resume.reset(spec.sampleRate, 0.010);
    resume.setCurrentAndTargetValue(isRestoring() ? 0.0f : 1.0f);
    warmupLength = juce::roundToInt(spec.sampleRate * 0.020);
    warmup = isRestoring() ? warmupLength : 0;
    input.prepare(spec);
    output.prepare(spec);
    blocks.prepare(spec);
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
    output.reset();
}

void AudioEngine::process(juce::AudioBuffer<float>& buffer) noexcept
{
    juce::ScopedNoDenormals noDenormals;
    blocks.beginBuffer();
    const bool hold = isRestoring();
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
            input.process(chunk);
            blocks.process(chunk);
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
