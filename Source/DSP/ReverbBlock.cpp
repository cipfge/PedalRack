#include "ReverbBlock.h"

namespace
{

using Mode = ReverbControls;
constexpr std::array maxDecay { 2.0, 7.5, 5.0, 3.8, 8.0, 6.0, 10.0, 5.0 };
double seconds(int mode, float time) noexcept
{
    return 0.25 + maxDecay[static_cast<size_t>(mode)] * time * time * 0.01;
}

double feedbackSeconds(int mode, float time) noexcept
{
    // Compensate for the additional broadband decay from the damping filters.
    const double scale = mode == Mode::room || mode == Mode::hall || mode == Mode::plate ? 1.18 : 1.0;
    return scale * seconds(mode, time);
}

} // namespace

void ReverbBlock::prepare(const Spec& spec)
{
    rate = spec.sampleRate;
    echo = juce::roundToInt(rate * 0.32);
    window = 2 * juce::roundToInt(rate * 0.025);
    memory.setSize(9, echo + 2);
    release = static_cast<float>(std::exp(-1 / (0.18 * rate)));
    for (auto& line : lines)
        line.decay.reset(rate, 0.04);
    mix.reset(rate, 0.02);
    damping.reset(rate, 0.03);
    fade.reset(rate, 0.012);
    reset();
}

void ReverbBlock::targets(bool force) noexcept
{
    mix.setTargetValue(controls->level.load() * 0.1f);
    const auto tone = controls->tone.load();
    if (force || tone != lastTone)
    {
        lastTone = tone;
        const double cutoff = (mode == Mode::plate ? 2000 : 950) * std::pow(10.0, tone * 0.1);
        damping.setTargetValue(static_cast<float>(1 - std::exp(-juce::MathConstants<double>::twoPi * cutoff / rate)));
    }
    const auto time = controls->time.load();
    if (force || time != lastTime)
    {
        lastTime = time;
        const double rt60 = feedbackSeconds(mode, time);
        for (auto& line : lines)
            line.decay.setTargetValue(static_cast<float>(std::pow(0.001, line.length / (rate * rt60))));
    }
}

void ReverbBlock::startMode(int next) noexcept
{
    mode = next;
    cursor = valid = 0;
    envelope = 0;
    phase = 0;
    dispersion = {};
    constexpr std::array lengths { 23.3, 26.9, 29.7, 32.9, 36.7, 39.1, 42.7, 47.3 };
    constexpr std::array scale { 0.55, 1.25, 0.78, 0.83, 1.1, 1.0, 1.2, 0.95 };
    for (size_t i = 0; i < lines.size(); ++i)
    {
        auto& line = lines[i];
        line.low = 0;
        line.length = juce::roundToInt(lengths[i] * scale[static_cast<size_t>(mode)] * rate * 0.001);
    }
    targets(true); // Mode and sample rate affect both coefficients.
    for (auto& line : lines)
        line.decay.setCurrentAndTargetValue(line.decay.getTargetValue());
    damping.setCurrentAndTargetValue(damping.getTargetValue());
}

void ReverbBlock::reset() noexcept
{
    startMode(controls->mode.load());
    mix.setCurrentAndTargetValue(mix.getTargetValue());
    fade.setCurrentAndTargetValue(isBypassed() ? 0.0f : 1.0f);
}

float ReverbBlock::read(int channel, int distance) const noexcept
{
    if (distance > valid)
        return 0;
    const int pos = cursor - distance;
    return memory.getSample(channel, pos < 0 ? pos + memory.getNumSamples() : pos);
}

void ReverbBlock::process(Audio audio) noexcept
{
    const int requested = controls->mode.load();
    const bool bypass = isBypassed();
    fade.setTargetValue(bypass || requested != mode ? 0.0f : 1.0f);
    targets();
    const bool stereo = audio.getNumChannels() == 2;
    auto* left = audio.getChannelPointer(0);
    auto* right = stereo ? audio.getChannelPointer(1) : left;
    for (size_t n = 0; n < audio.getNumSamples(); ++n)
    {
        const float amount = fade.getNextValue();
        if (amount == 0)
        {
            if (valid || requested != mode)
                startMode(requested);
            if (bypass)
                return;
            fade.setTargetValue(1);
        }
        float l = left[n], r = right[n];
        float extra = 0;
        if (mode == Mode::delay)
        {
            extra = read(8, echo);
            memory.setSample(8, cursor, 0.5f * (l + r) + 0.38f * extra);
            l += extra;
            r += extra;
        }
        if (mode == Mode::spring)
        {
            // Cascaded all-pass sections disperse the attack of the spring.
            float x = 0.5f * (l + r);
            for (auto& z : dispersion)
            {
                const float y = z - 0.78f * x;
                z = x + 0.78f * y;
                x = y;
            }
            l = r = x;
        }
        if (mode == Mode::shimmer)
        {
            // Two overlapping double-speed read heads transpose the send up an octave.
            const int a = static_cast<int>(phase);
            const int b = (a + window / 2) % window;
            const float weight = 1 - std::abs(2.0f * a / window - 1);
            const float pitch = std::lerp(read(8, window - b), read(8, window - a), weight);
            memory.setSample(8, cursor, 0.5f * (l + r));
            l += pitch;
            r += pitch;
            if (++phase >= window)
                phase = 0;
        }
        float wobble = 0;
        if (mode == Mode::modulate)
        {
            wobble = static_cast<float>(rate * 0.0014 * std::sin(phase));
            phase = std::fmod(phase + 2.8 / rate, juce::MathConstants<double>::twoPi);
        }

        // Orthogonal Householder mixing keeps feedback energy bounded.
        float sum = 0, wetL = 0, wetR = 0;
        const float alpha = damping.getNextValue();
        for (int i = 0; i < 8; ++i)
        {
            auto& line = lines[static_cast<size_t>(i)];
            const float distance = static_cast<float>(line.length) + (i % 2 ? wobble : -wobble);
            const int d = static_cast<int>(distance);
            const float tap = std::lerp(read(i, d), read(i, d + 1), distance - d);
            line.low += alpha * (tap - line.low);
            sum += line.low;
            wetL += (i & 2) ? line.low : -line.low;
            wetR += (i & 4) ? line.low : -line.low;
        }
        for (int i = 0; i < 8; ++i)
        {
            auto& line = lines[static_cast<size_t>(i)];
            const float input = (i & 1) ? l : r;
            memory.setSample(i, cursor, input + line.decay.getNextValue() * (line.low - 0.25f * sum));
        }
        valid = std::min(valid + 1, memory.getNumSamples());
        if (++cursor == memory.getNumSamples())
            cursor = 0;
        float gain = amount * mix.getNextValue();
        if (mode == Mode::dynamic)
        {
            envelope = std::max({ std::abs(l), std::abs(r), release * envelope });
            gain /= 1 + 10 * envelope;
        }
        left[n] += gain * (0.18f * wetL + extra);
        if (stereo)
            right[n] += gain * (0.18f * wetR + extra);
    }
}

double ReverbBlock::tailSeconds() const noexcept
{
    const int type = controls->mode.load();
    return isBypassed() ? 0 : feedbackSeconds(type, controls->time.load()) + (type == Mode::delay ? 2.6 : 0.15);
}

std::unique_ptr<ProcessingBlock> ReverbBlock::duplicate() const
{
    auto copy = std::make_unique<ReverbBlock>();
    copy->controls->mode = controls->mode.load();
    copy->controls->level = controls->level.load();
    copy->controls->tone = controls->tone.load();
    copy->controls->time = controls->time.load();
    copy->setBypassed(isBypassed());
    return copy;
}
