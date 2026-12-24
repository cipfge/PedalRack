#include "GraphicEQBlock.h"

void GraphicEQBlock::prepare(const Spec& spec)
{
    constexpr double ramp = 0.015;
    level.reset(spec.sampleRate, ramp);
    for (size_t i = 0; i < filters.size(); ++i)
    {
        auto& f = filters[i];
        const double hz = std::min<double>(EQControls::frequencies[i], spec.sampleRate * 0.49);
        f.g = std::tan(juce::MathConstants<double>::pi * hz / spec.sampleRate);
        f.damping.reset(spec.sampleRate, ramp);
        f.amount.reset(spec.sampleRate, ramp);
    }
    reset();
}

void GraphicEQBlock::updateTargets() noexcept
{
    const bool bypass = isBypassed();
    level.setTargetValue(bypass ? 1.0f : juce::Decibels::decibelsToGain(controls->db.back().load()));
    std::array<float, EQControls::frequencies.size()> gains {};
    if (!bypass)
        for (size_t i = 0; i < gains.size(); ++i)
            gains[i] = controls->db[i].load();
    for (size_t i = 0; i < filters.size(); ++i)
    {
        // Narrow overlapping boosts above +6 dB. Preserve isolated bells,
        // cuts and the centre gain of each individual filter.
        const float neighbour = std::max(i > 0 ? gains[i - 1] : 0.f,
                                         i + 1 < gains.size() ? gains[i + 1] : 0.f);
        const double overlap = std::max(0.f, std::min(gains[i], neighbour) - 6.f) / 9.0;
        const double q = std::sqrt(2.0) + 1.6 * overlap;
        const double a = juce::Decibels::decibelsToGain(gains[i] * 0.5);
        filters[i].damping.setTargetValue(1.0 / (q * a));
        filters[i].amount.setTargetValue(a * a - 1.0);
    }
}

void GraphicEQBlock::reset() noexcept
{
    updateTargets();
    level.setCurrentAndTargetValue(level.getTargetValue());
    for (auto& f : filters)
    {
        f.states = {};
        for (auto* value : { &f.damping, &f.amount })
            value->setCurrentAndTargetValue(value->getTargetValue());
    }
}

void GraphicEQBlock::process(Audio audio) noexcept
{
    updateTargets();
    // Trapezoidal state-variable bells. The dry path stays at unity, including
    // during bypass, which ramps the band-pass contributions down to zero.
    for (auto& f : filters)
        for (size_t n = 0; n < audio.getNumSamples(); ++n)
        {
            const double g = f.g;
            const double k = f.damping.getNextValue();
            const double mix = k * f.amount.getNextValue();
            const double a = 1.0 / (1.0 + g * (g + k));
            for (size_t ch = 0; ch < audio.getNumChannels(); ++ch)
            {
                auto& s = f.states[ch];
                auto& sample = audio.getChannelPointer(ch)[n];
                const double band = a * (s.band + g * (sample - s.low));
                s.low += 2.0 * g * band;
                s.band = 2.0 * band - s.band;
                sample += static_cast<float>(mix * band);
            }
        }
    for (size_t n = 0; n < audio.getNumSamples(); ++n)
    {
        const auto gain = level.getNextValue();
        for (size_t ch = 0; ch < audio.getNumChannels(); ++ch)
            audio.getChannelPointer(ch)[n] *= gain;
    }
}

std::unique_ptr<ProcessingBlock> GraphicEQBlock::duplicate() const
{
    auto copy = std::make_unique<GraphicEQBlock>();
    for (size_t i = 0; i < controls->db.size(); ++i)
        copy->controls->db[i] = controls->db[i].load();
    copy->setBypassed(isBypassed());
    return copy;
}
