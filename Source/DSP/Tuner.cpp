#include "Tuner.h"

void Tuner::prepare(double rate) noexcept
{
    volume.reset(rate, 0.01);
    volume.setCurrentAndTargetValue(muted.load() ? 0.0f : 1.0f);
}

void Tuner::capture(const juce::AudioBuffer<float>& audio) noexcept
{
    if (!enabled.load() || audio.getNumSamples() == 0 || audio.getNumChannels() == 0)
        return;
    const auto write = fifo.write(audio.getNumSamples());
    const auto* src = audio.getReadPointer(0);
    std::copy_n(src, write.blockSize1, samples.data() + write.startIndex1);
    std::copy_n(src + write.blockSize1, write.blockSize2, samples.data() + write.startIndex2);
}

void Tuner::applyMute(juce::AudioBuffer<float>& audio) noexcept
{
    volume.setTargetValue(muted.load() ? 0.0f : 1.0f);
    if (volume.isSmoothing() || volume.getCurrentValue() != 1.0f)
        volume.applyGain(audio, audio.getNumSamples());
}

void Tuner::enable(bool on)
{
    muted.store(false);
    enabled.store(false);
    fifo.finishedRead(fifo.getNumReady());
    filled = pending = 0;
    pitch = sum = 0;
    enabled.store(on);
}

double Tuner::measure(double rate)
{
    if (rate <= 0 || !enabled.load())
        return 0;
    if (rate != lastRate)
    {
        filled = pending = 0;
        pitch = sum = 0;
        lastRate = rate;
    }
    // Average adjacent samples to keep the analysis rate near 12 kHz.
    const int stride = std::max(1, juce::roundToInt(rate / 12000));
    const int length = juce::roundToInt(0.1 * rate / stride);
    const int ready = fifo.getNumReady();
    if (ready == 0 || length < 128 || length > static_cast<int>(history.size()))
        return 0;
    const int keep = std::min(filled, std::max(0, length - (ready + pending) / stride));
    if (keep > 0 && filled != keep)
        std::memmove(history.data(), history.data() + filled - keep, sizeof(float) * static_cast<size_t>(keep));
    filled = keep;
    {
        const auto read = fifo.read(ready);
        const int skip = std::max(0, ready - length * stride);
        if (skip > 0)
        {
            pending = 0;
            sum = 0;
        }
        for (int i = skip; i < ready; ++i)
        {
            const int index = i < read.blockSize1 ? read.startIndex1 + i : read.startIndex2 + i - read.blockSize1;
            sum += samples[static_cast<size_t>(index)];
            if (++pending == stride)
            {
                history[static_cast<size_t>(filled++)] = sum / static_cast<float>(stride);
                pending = 0;
                sum = 0;
            }
        }
    }
    if (filled < length)
        return 0;
    const auto hz = detect(rate / stride);
    pitch = pitch > 0 && std::abs(hz - pitch) < pitch * 0.02 ? std::lerp(pitch, hz, 0.45) : hz;
    return pitch;
}

double Tuner::detect(double rate) const
{
    // YIN cumulative mean normalized difference. Pick the first strong
    // periodic minimum, then interpolate its position for sub-cent resolution.
    const int limit = static_cast<int>(rate / 32);
    const int count = filled - limit;
    const auto* x = history.data();
    const float energy = juce::FloatVectorOperations::findMaximum(x, filled)
                       - juce::FloatVectorOperations::findMinimum(x, filled);
    if (energy < 0.001f)
        return 0;

    double total = 0, previous = 1, before = 1;
    for (int lag = 1; lag <= limit; ++lag)
    {
        float difference = 0;
        for (int i = 0; i < count; ++i)
        {
            const float delta = x[i] - x[i + lag];
            difference += delta * delta;
        }
        total += difference;
        const double current = total > 0 ? static_cast<double>(difference) * lag / total : 1;
        if (lag - 1 >= static_cast<int>(rate / 1500) && previous < 0.15
            && previous < before && previous <= current)
        {
            const double correction = 0.5 * (before - current) / (before + current - 2 * previous);
            return rate / (lag - 1 + correction);
        }
        before = previous;
        previous = current;
    }
    return 0;
}
