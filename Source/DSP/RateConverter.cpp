#include "RateConverter.h"
#include <numeric>
#if JUCE_INTEL
 #include <immintrin.h>
#endif

namespace
{
float dot(const float* x, const float* h, int length) noexcept
{
   #if JUCE_INTEL
    auto a = _mm_setzero_ps(), b = _mm_setzero_ps();
    for (int i = 0; i < length; i += 8)
    {
        a = _mm_add_ps(a, _mm_mul_ps(_mm_loadu_ps(x + i), _mm_loadu_ps(h + i)));
        b = _mm_add_ps(b, _mm_mul_ps(_mm_loadu_ps(x + i + 4), _mm_loadu_ps(h + i + 4)));
    }
    const auto sum = _mm_add_ps(a, b);
    const auto pair = _mm_add_ps(sum, _mm_movehl_ps(sum, sum));
    return _mm_cvtss_f32(_mm_add_ss(pair, _mm_shuffle_ps(pair, pair, 1)));
   #else
    return std::inner_product(x, x + length, h, 0.0f);
   #endif
}

int checkedRate(double rate)
{
    if (!(rate >= 8000 && rate <= 384000) || rate != std::round(rate))
        throw std::invalid_argument("Unsupported conversion rate");
    return static_cast<int>(rate);
}
}

RateConverter::RateConverter(const ProcessingBlock::Spec& spec, double modelRate)
{
    const int host = checkedRate(spec.sampleRate);
    const int model = checkedRate(modelRate);
    const int channels = static_cast<int>(spec.numChannels);
    const int maximum = static_cast<int>(spec.maximumBlockSize);
    const double ratio = static_cast<double>(host) / model;
    const double back = std::ceil(56 * std::max(1.0, 1.0 / ratio));
    // Include the fractional remainder in the first kernel, so the pair's
    // group delay is an exact integer number of host samples.
    delay = static_cast<int>(std::ceil(56 * std::max(1.0, ratio) + back * ratio));
    input.prepare(host, model, delay - back * ratio, channels, maximum);
    native.setSize(channels, input.available(maximum));
    output.prepare(model, host, back, channels, nativeCapacity());
}

void RateConverter::Filter::prepare(int in, int out, double centre, int channels, int maximum)
{
    const int divisor = std::gcd(in, out);
    step = in / divisor;
    denominator = out / divisor;
    phases = std::min(denominator, 2048);
    taps = (static_cast<int>(std::ceil(2 * centre)) + 8) & ~7;
    history.setSize(channels, maximum + taps);
    reset();
    coefficients.resize(static_cast<size_t>(phases * taps));
    const double cutoff = 0.94 * std::min(1.0, static_cast<double>(out) / in);
    constexpr double pi = juce::MathConstants<double>::pi;
    for (int p = 0; p < phases; ++p)
    {
        auto* h = coefficients.data() + p * taps;
        double sum = 0;
        for (int j = 0; j < taps; ++j)
        {
            const double x = taps - 1 - j + static_cast<double>(p) / phases - centre;
            const double angle = pi * x / centre;
            const double window = std::abs(x) > centre ? 0.0
                : 0.42 + 0.5 * std::cos(angle) + 0.08 * std::cos(2 * angle);
            h[j] = static_cast<float>(window * (std::abs(x) < 1.0e-10
                ? cutoff : std::sin(pi * cutoff * x) / (pi * x)));
            sum += h[j];
        }
        for (int j = 0; j < taps; ++j)
            h[j] /= static_cast<float>(sum);
    }
}

void RateConverter::Filter::reset() noexcept
{
    ticks = 0;
    history.clear();
}

int RateConverter::Filter::available(int frames) const noexcept
{
    return static_cast<int>((static_cast<int64_t>(frames) * denominator - ticks + step - 1) / step);
}

void RateConverter::Filter::run(Audio source, Audio dest) noexcept
{
    const auto frames = source.getNumSamples();
    for (size_t ch = 0; ch < source.getNumChannels(); ++ch)
    {
        auto* data = history.getWritePointer(static_cast<int>(ch));
        if (frames > 0)
            std::copy_n(source.getChannelPointer(ch), frames, data + taps);
        auto* y = dest.getNumSamples() ? dest.getChannelPointer(ch) : nullptr;
        // The return stage can lead the host by less than one native frame.
        auto time = ticks + denominator;
        for (size_t i = 0; i < dest.getNumSamples(); ++i, time += step)
        {
            const auto start = time / denominator;
            const auto phase = (time % denominator) * phases / denominator;
            jassert(start >= 0 && start <= static_cast<int64_t>(frames));
            y[i] = dot(data + start, coefficients.data() + phase * taps, taps);
        }
        std::memmove(data, data + frames, sizeof(float) * static_cast<size_t>(taps));
    }
    ticks += static_cast<int64_t>(dest.getNumSamples()) * step - static_cast<int64_t>(frames) * denominator;
}

RateConverter::Audio RateConverter::toNative(Audio host) noexcept
{
    const auto size = static_cast<size_t>(input.available(static_cast<int>(host.getNumSamples())));
    auto block = Audio(native).getSubBlock(0, size);
    input.run(host, block);
    return block;
}

void RateConverter::toHost(Audio processed, Audio host) noexcept
{
    output.run(processed, host);
}

void RateConverter::reset() noexcept
{
    input.reset();
    output.reset();
}
