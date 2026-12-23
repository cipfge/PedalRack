#include "AudioEngine.h"

void AudioEngine::prepare(ProcessingBlock::Spec spec)
{
    spec.maximumBlockSize = std::max(1u, spec.maximumBlockSize);
    maxSize = spec.maximumBlockSize;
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
            output.process(chunk);
        }
    }
    input.level.publish();
    output.level.publish();
}
