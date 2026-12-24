#include "Engine/Rack.h"
#include "DSP/OverdriveBlock.h"
#include "DSP/BluesOverdriveBlock.h"
#include "DSP/TransparentOverdriveBlock.h"
#include "DSP/HighGainDistortionBlock.h"
#include "DSP/MetalDistortionBlock.h"
#include "DSP/DistortionBlock.h"
#include <iostream>
#include <stdexcept>

namespace
{
using Buffer = juce::AudioBuffer<float>;
constexpr int rate = 48000;
constexpr double tau = juce::MathConstants<double>::twoPi;

void check(bool condition, const char* message)
{
    if (!condition)
        throw std::runtime_error(message);
}

double db(double amplitude)
{
    return 20 * std::log10(std::max(amplitude, 1e-10));
}

void render(ProcessingBlock& block, Buffer& audio)
{
    block.prepare({ rate, 128, 2 });
    ProcessingBlock::Audio data(audio);
    for (size_t n = 0; n < data.getNumSamples(); n += 128)
        block.process(data.getSubBlock(n, std::min<size_t>(128, data.getNumSamples() - n)));
    for (int ch = 0; ch < 2; ++ch)
        for (int n = 0; n < audio.getNumSamples(); ++n)
            if (!std::isfinite(audio.getSample(ch, n)))
                throw std::runtime_error("Non-finite DSP output");
}

Buffer tone(ProcessingBlock& block, int hz, double peak, int samples = rate)
{
    Buffer audio(2, samples);
    for (int n = 0; n < samples; ++n)
        for (int ch = 0; ch < 2; ++ch)
            audio.setSample(ch, n, static_cast<float>(peak * std::sin(tau * hz * n / rate)));
    render(block, audio);
    return audio;
}

void drives()
{
    OverdriveBlock od;
    DistortionBlock distortion;
    FuzzBlock fuzz;
    BluesOverdriveBlock blues;
    TransparentOverdriveBlock transparent;
    HighGainDistortionBlock highGain;
    MetalDistortionBlock metal;
    std::cout << "pedal,drive,hz,inputPeakDb,gainRmsDb,outputPeakDb,residualPercent\n";
    for (DriveBlock* block : std::array<DriveBlock*, 7> { &od, &distortion, &fuzz, &blues, &transparent, &highGain, &metal })
        for (float drive : { 0.f, 50.f, 100.f })
        {
            block->controls->drive = drive;
            for (int hz : { 100, 440, 1000, 4000, 8000 })
                for (int level : { -60, -48, -36, -24, -12, -6 })
                {
                    if (level != -60 && hz != 440)
                        continue;
                    const double peak = std::pow(10., level / 20.);
                    const auto audio = tone(*block, hz, peak, rate / 2);
                    // Coherent quarter-second window. Remove DC and the fitted fundamental.
                    constexpr int length = rate / 4;
                    double sine = 0, cosine = 0, dc = 0, power = 0;
                    for (int n = 0; n < length; ++n)
                    {
                        const double x = audio.getSample(0, length + n);
                        sine += x * std::sin(tau * hz * n / rate);
                        cosine += x * std::cos(tau * hz * n / rate);
                        dc += x;
                        power += x * x;
                    }
                    const double fundamental = 2 * (sine * sine + cosine * cosine) / length;
                    const double residual = std::max(0., power - dc * dc / length - fundamental);
                    if (fundamental <= 0)
                        throw std::runtime_error("Missing fundamental");
                    const double gain = db(std::sqrt(2 * power / length) / peak);
                    if (block == &blues && drive == 50 && hz == 440)
                    {
                        const double ratio = std::sqrt(residual / fundamental);
                        if (level == -36) check(ratio < 0.02, "Blues cleanup at low input");
                        if (level == -12) check(ratio > 0.08, "Blues breakup at high input");
                    }
                    if (block == &distortion && drive == 50 && hz == 440 && level == -12)
                        check(gain > -3 && gain < 0, "Distortion output compensation");
                    std::cout << block->getTypeId() << ',' << drive << ',' << hz << ',' << level << ','
                              << gain << ','
                              << db(audio.getMagnitude(0, length, length)) << ','
                              << 100 * std::sqrt(residual / fundamental) << '\n';
                }
        }
}

void dynamics()
{
    CompressorBlock comp;
    Buffer step(2, rate * 3);
    step.clear();
    std::fill_n(step.getWritePointer(0), rate, 0.25f);
    // A sub-threshold pilot on the linked channel exposes the instantaneous gain.
    std::fill_n(step.getWritePointer(1), rate * 3, 0.0001f);
    render(comp, step);
    const auto gain = [&](int n) { return db(step.getSample(1, n) * 10000.); };
    const double open = gain(0), reduction = open - gain(rate - 1);
    int attack = 0, release = 0;
    while (attack < rate && gain(attack) > open - 0.63212 * reduction) ++attack;
    while (release < 2 * rate && gain(rate + release) < open - 0.36788 * reduction) ++release;
    std::cout << "Comp open dB, reduction dB, attack ms, release ms: " << open << ',' << reduction
              << ',' << attack / 48. << ',' << release / 48. << '\n';
    for (int level : { -48, -36, -24, -12, -6 })
    {
        const double peak = std::pow(10., level / 20.);
        const auto audio = tone(comp, 440, peak);
        if (level == -6)
            check(audio.getMagnitude(0, 0, rate / 10) <= 1, "Compressor attack overshoot");
        std::cout << "Comp input peak dB, RMS gain dB, onset peak dB: " << level << ','
                  << db(audio.getRMSLevel(0, rate / 2, rate / 2) * std::sqrt(2.) / peak)
                  << ',' << db(audio.getMagnitude(0, 0, rate / 10)) << '\n';
    }
    for (int bands : { 1, 3, 7 })
    {
        GraphicEQBlock eq;
        for (int i = 0; i < bands; ++i)
            eq.controls->db[static_cast<size_t>(3 - bands / 2 + i)] = 15;
        std::cout << "EQ +15 bands " << bands << " gains dB";
        for (int hz : EQControls::frequencies)
        {
            const double bandGain = db(tone(eq, hz, 0.01).getRMSLevel(0, rate / 2, rate / 2) * std::sqrt(2.) * 100);
            check(bandGain < 18 && (hz != 800 || bandGain >= 14.99), "EQ stacked boost");
            std::cout << ',' << bandGain;
        }
        std::cout << '\n';
    }
}

void modulation()
{
    PhaserBlock phaser;
    ChorusBlock chorus;
    FlangerBlock flanger;
    flanger.controls->regen = 10;
    flanger.controls->width = 10;
    flanger.controls->speed = 10;
    for (ProcessingBlock* block : std::array<ProcessingBlock*, 3> { &phaser, &chorus, &flanger })
        for (int hz : { 100, 500, 1000, 4000, 8000 })
        {
            const auto audio = tone(*block, hz, 0.1, rate * 4);
            double low = 100, high = -200, change = 0, previous = 0;
            for (int n = rate / 10; n < audio.getNumSamples(); n += 480)
            {
                const double level = db(audio.getRMSLevel(0, n, 480) * std::sqrt(2.) * 10);
                low = std::min(low, level);
                high = std::max(high, level);
                if (n > rate / 10)
                    change = std::max(change, std::abs(previous - level));
                previous = level;
            }
            std::cout << block->getTypeId() << " Hz,min/max gain dB,max 10ms change dB: "
                      << hz << ',' << low << ',' << high << ',' << change << '\n';
        }
    // At 1 kHz, a sudden wet-path discontinuity would appear as a large
    // sample step relative to the dry sine's maximum step.
    for (float depth : { 5.f, 10.f })
    {
        chorus.controls->depth = depth;
        if (depth == 10) chorus.controls->rate = 10;
        const auto output = tone(chorus, 1000, 0.1, rate * 4);
        double largest = 0;
        for (int n = rate / 10; n < output.getNumSamples(); ++n)
        {
            const double dryStep = 0.075 * (std::sin(tau * 1000 * n / rate) - std::sin(tau * 1000 * (n - 1) / rate));
            const double step = output.getSample(0, n) - output.getSample(0, n - 1) - dryStep;
            largest = std::max(largest, std::abs(step));
        }
        std::cout << "Chorus depth, max wet step / max input step: " << depth << ','
                  << largest / (0.2 * std::sin(tau * 500 / rate)) << '\n';
    }

    Buffer impulse(2, rate * 2);
    impulse.clear();
    impulse.setSample(0, 0, 1);
    render(phaser, impulse);
    std::cout << "Phaser peak after 100ms dB: " << db(impulse.getMagnitude(0, 4800, rate)) << '\n';
    impulse.clear();
    impulse.setSample(0, 0, 1);
    render(flanger, impulse);
    std::cout << "Flanger final 100ms peak dB: " << db(impulse.getMagnitude(0, rate * 2 - 4800, 4800)) << '\n';
    flanger.controls->width = 0;
    flanger.controls->regen = 0;
    flanger.controls->manual = 5;
    impulse.clear();
    impulse.setSample(0, 0, 1);
    render(flanger, impulse);
    double sum = 0, moment = 0;
    for (int n = 1; n < rate; ++n)
    {
        sum += impulse.getSample(0, n);
        moment += n * impulse.getSample(0, n);
    }
    // Remove the one-pole filter's DC group delay from the impulse centroid.
    const double delay = moment / sum - 1 / std::expm1(tau * 7200 / rate);
    std::cout << "Flanger fractional delay error (samples): " << delay - 0.0128 * rate * std::exp2(-2.5) << '\n';
    // Compare the wet response at integer and half-sample delays with identical filtering.
    for (int hz : { 1000, 8000, 16000 })
    {
        const auto wetAmplitude = [&](double samples)
        {
            flanger.controls->manual = static_cast<float>(2 * std::log2(0.0128 * rate / samples));
            const auto output = tone(flanger, hz, 0.01);
            double power = 0;
            for (int n = rate / 2; n < rate; ++n)
            {
                const double wet = output.getSample(0, n) - 0.0065 * std::sin(tau * hz * n / rate);
                power += wet * wet;
            }
            return std::sqrt(power);
        };
        const double integer = wetAmplitude(108);
        const double loss = db(wetAmplitude(108.5) / integer);
        if (hz == 8000)
            check(std::abs(loss) < 0.5, "Flanger interpolation loss");
        std::cout << "Flanger half-sample loss Hz,dB: " << hz << ',' << loss << '\n';
    }
}

void echoes()
{
    AnalogDelayBlock delay;
    delay.controls->mix = 10;
    delay.controls->regen = 8;
    delay.controls->mod = false;
    for (int ms : { 100, 500 })
        for (int hz : { 500, 8000 })
        {
            delay.controls->timeMs = static_cast<float>(ms);
            const int period = ms * 48;
            Buffer burst(2, period * 5);
            burst.clear();
            for (int n = 0; n < 2400; ++n)
                burst.setSample(0, n, static_cast<float>(0.01 * std::sin(tau * hz * n / rate)));
            render(delay, burst);
            std::cout << "Delay ms,Hz,first four echo gains dB: " << ms << ',' << hz;
            for (int i = 1; i <= 4; ++i)
                std::cout << ',' << db(burst.getRMSLevel(0, i * period + 480, 1440) * std::sqrt(2.) * 100);
            std::cout << '\n';
        }

    for (int mode : { ReverbControls::room, ReverbControls::hall, ReverbControls::plate })
    {
        ReverbBlock reverb;
        reverb.controls->mode = mode;
        Buffer ir(2, rate * 5);
        ir.clear();
        for (int ch = 0; ch < 2; ++ch)
            ir.setSample(ch, 0, 1);
        render(reverb, ir);
        double l = 0, r = 0, cross = 0;
        std::vector<double> energy(static_cast<size_t>(ir.getNumSamples()));
        for (int n = ir.getNumSamples() - 1; n > 0; --n)
        {
            const double a = ir.getSample(0, n), b = ir.getSample(1, n);
            l += a * a;
            r += b * b;
            cross += a * b;
            energy[static_cast<size_t>(n)] = l + r;
        }
        // Least-squares slope of the stereo Schroeder decay from -5 to -25 dB.
        double x = 0, y = 0, xx = 0, xy = 0, count = 0;
        for (size_t n = 1; n < energy.size(); ++n)
        {
            const double level = 0.5 * db(energy[n] / energy[1]);
            if (level < -25) break;
            if (level > -5) continue;
            const double t = static_cast<double>(n) / rate;
            x += t;
            y += level;
            xx += t * t;
            xy += t * level;
            ++count;
        }
        constexpr int size = 16384;
        std::vector<float> spectrum(2 * size);
        std::copy_n(ir.getReadPointer(0, rate / 10), size, spectrum.begin());
        juce::dsp::WindowingFunction<float>(size, juce::dsp::WindowingFunction<float>::hann)
            .multiplyWithWindowingTable(spectrum.data(), size);
        juce::dsp::FFT(14).performFrequencyOnlyForwardTransform(spectrum.data());
        double prominence = 0;
        int bin = 0;
        for (int i = 50; i < 2000; ++i)
        {
            double power = 0;
            for (int j = -20; j <= 20; ++j)
                if (std::abs(j) > 2)
                {
                    const double value = spectrum[static_cast<size_t>(i + j)];
                    power += value * value;
                }
            const double peak = db(spectrum[static_cast<size_t>(i)] / std::sqrt(power / 36));
            if (peak > prominence)
            {
                prominence = peak;
                bin = i;
            }
        }
        if (count < 2 || l * r <= 0)
            throw std::runtime_error("Insufficient reverb tail");
        const double decay = -60 * (count * xx - x * x) / (count * xy - x * y);
        constexpr std::array nominal { 0.75, 2.125, 1.5 };
        check(std::abs(decay / nominal[static_cast<size_t>(mode)] - 1) < 0.05, "Reverb decay");
        check(std::abs(cross / std::sqrt(l * r)) < 0.1 && std::abs(db(l / r)) < 0.5, "Reverb stereo balance");
        std::cout << ReverbControls::names[static_cast<size_t>(mode)]
                  << " extrapolated RT60 s,correlation,L/R dB,local peak dB,Hz: "
                  << decay << ','
                  << cross / std::sqrt(l * r) << ',' << 0.5 * db(l / r) << ','
                  << prominence << ',' << bin * rate / static_cast<double>(size) << '\n';
    }
}
}

int measureQuality()
{
    juce::ScopedNoDenormals noDenormals;
    try
    {
        drives();
        dynamics();
        modulation();
        echoes();
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
