#include "FuzzBlock.h"

void FuzzBlock::prepareCircuit(double)
{
    coupling = 1 - std::exp(-radians * 30);
    bypassCap = 1 - std::exp(-radians * 85);
    treble = 1 - std::exp(-radians * 6400);
    dcBlock = 1 - std::exp(-radians * 18);
}

void FuzzBlock::updateTargets() noexcept
{
    const float fuzz = 0.01f * controls->drive.load();
    gain.setTargetValue(1.5f * std::pow(64.0f, fuzz));
    // Approximate the pickup loading of the low-impedance input.
    filterCoeff.setTargetValue(1 - std::exp(-radians * (controls->buffered.load() ? 16000 : 3500)));
    const float db = controls->levelDb.load();
    level.setTargetValue(db <= -60 ? 0 : juce::Decibels::decibelsToGain(db - 16));
}

void FuzzBlock::processWet(Audio high) noexcept
{
    for (size_t n = 0; n < high.getNumSamples(); ++n)
    {
        const float drive = gain.getNextValue();
        // Reduce negative feedback as drive rises. Fixed feedback kept
        // quiet pickups in the linear region even at maximum fuzz.
        const float feedback = 0.035f / (1.0f + 0.5f * drive);
        const float loading = filterCoeff.getNextValue();
        const float volume = level.getNextValue();
        for (size_t c = 0; c < high.getNumChannels(); ++c)
        {
            auto& s = channels[c];
            auto& x = high.getChannelPointer(c)[n];
            s.input += coupling * (x - s.input);
            s.loaded += loading * (x - s.input - s.loaded);
            // Two biased inverting stages with resistive feedback and a
            // frequency-dependent emitter bypass on the second stage.
            const float base = -4 * (s.loaded - feedback * s.output);
            const float first = std::tanh(base + 0.18f) - std::tanh(0.18f);
            s.emitter += bypassCap * (first - s.emitter);
            const float second = std::tanh(-drive * (first - 0.7f * s.emitter) - 0.32f) + std::tanh(0.32f);
            s.output += treble * (second - s.output);
            s.dc += dcBlock * (s.output - s.dc);
            x = volume * (s.output - s.dc);
        }
    }
}

std::unique_ptr<ProcessingBlock> FuzzBlock::duplicate() const
{
    auto copy = std::make_unique<FuzzBlock>();
    copySettingsTo(*copy);
    copy->controls->buffered = controls->buffered.load();
    return copy;
}
