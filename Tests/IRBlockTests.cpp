#include "PluginProcessor.h"
#include <juce_audio_formats/juce_audio_formats.h>

namespace
{
using Buffer = juce::AudioBuffer<float>;

bool writeWave(const juce::File& file, const Buffer& samples, double rate = 48000)
{
    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
    if (!stream)
        return false;
    auto options = juce::AudioFormatWriterOptions().withNumChannels(samples.getNumChannels())
                                                  .withBitsPerSample(24).withSampleRate(rate);
    auto writer = juce::WavAudioFormat().createWriterFor(stream, options);
    return writer && writer->writeFromAudioSampleBuffer(samples, 0, samples.getNumSamples());
}

bool waitForWorker(const IRControls& controls)
{
    for (int i = 0; i < 2500; ++i)
    {
        if (!controls.snapshot().loading)
            return true;
        juce::Thread::sleep(2);
    }
    return false;
}

void constant(Buffer& b, float value)
{
    for (int ch = 0; ch < b.getNumChannels(); ++ch)
        std::fill_n(b.getWritePointer(ch), b.getNumSamples(), value);
}

void settle(IRBlock& block, int channels = 2)
{
    Buffer b(channels, 64);
    for (int i = 0; i < 70; ++i)
    {
        b.clear();
        block.process(ProcessingBlock::Audio(b));
    }
}

class IRTests final : public juce::UnitTest
{
public:
    IRTests() : UnitTest("IR convolution", "PedalRack") {}

    void runTest() override
    {
        beginTest("Generate mono, stereo and invalid WAV fixtures");
        juce::TemporaryFile mono(".wav"), stereo(".wav"), delay(".wav"), invalid(".wav");
        Buffer taps(1, 512);
        taps.clear();
        taps.setSample(0, 0, 0.5f);
        expect(writeWave(mono.getFile(), taps));
        taps.clear();
        taps.setSample(0, 120, 0.5f);
        expect(writeWave(delay.getFile(), taps));
        taps.setSize(2, 512);
        taps.clear();
        taps.setSample(0, 0, 0.5f);
        taps.setSample(0, 71, -0.25f);
        taps.setSample(1, 3, 0.25f);
        expect(writeWave(stereo.getFile(), taps));
        expect(invalid.getFile().replaceWithText("invalid"));
        accuracy(stereo.getFile(), delay.getFile());
        changes(mono.getFile(), invalid.getFile());
        replacement(mono.getFile());
        filters(mono.getFile());
        chain(mono.getFile());
    }

private:
    void load(IRBlock& block, const juce::File& file)
    {
        block.controls->load(file);
        expect(waitForWorker(*block.controls));
        const auto state = block.controls->snapshot();
        expect(state.metadata.contains(file.getFileName()) && state.error.isEmpty(), state.error);
    }

    void accuracy(const juce::File& stereo, const juce::File& delay)
    {
        beginTest("Empty block, multi-tap stereo, mono fold-down, reset and variable buffers");
        IRBlock block;
        block.prepare({ 48000, 64, 2 });
        Buffer b(2, 64);
        constant(b, 0.75f);
        block.process(ProcessingBlock::Audio(b));
        expect(b.getSample(0, 63) == 0.75f && b.getSample(1, 0) == 0.75f);
        load(block, stereo);
        settle(block);
        expect(block.latencySamples() == 0);
        for (int channels : { 2, 1 })
        {
            block.prepare({ 48000, 64, static_cast<unsigned>(channels) });
            int offset = 0;
            for (int size : { 1, 7, 31, 64, 3, 63 })
            {
                Buffer chunk(channels, size);
                chunk.clear();
                if (offset == 0)
                    for (int c = 0; c < channels; ++c)
                        chunk.setSample(c, 0, 1.0f);
                block.process(ProcessingBlock::Audio(chunk));
                float error = 0;
                for (int i = 0; i < size; ++i)
                {
                    const int n = i + offset;
                    const float left = n == 0 ? 0.5f : n == 71 ? -0.25f : 0.0f;
                    const float right = n == 3 ? 0.25f : 0.0f;
                    const float first = channels == 1 ? (left + right) * 0.5f : left;
                    error = std::max(error, std::abs(chunk.getSample(0, i) - first));
                    if (channels == 2)
                        error = std::max(error, std::abs(chunk.getSample(1, i) - right));
                }
                expect(error < 0.00001f, juce::String(error));
                offset += size;
            }
            block.reset();
        }

        beginTest("Resampled impulse timing at four host rates");
        load(block, delay);
        for (const double rate : { 44100.0, 48000.0, 88200.0, 96000.0 })
        {
            block.prepare({ rate, 512, 1 });
            Buffer impulse(1, 512);
            impulse.clear();
            impulse.setSample(0, 0, 1);
            block.process(ProcessingBlock::Audio(impulse));
            auto* start = impulse.getReadPointer(0);
            const int peak = static_cast<int>(std::max_element(start, start + 512) - start);
            expect(std::abs(peak - 120 * rate / 48000) < 4 && start[peak] > 0.05f,
                   "Peak at " + juce::String(peak));
        }
    }

    void changes(const juce::File& mono, const juce::File& invalid)
    {
        beginTest("Mono to stereo, failed replacement, normalization, bypass and gain ramps");
        IRBlock block;
        block.prepare({ 48000, 64, 2 });
        load(block, mono);
        settle(block);
        Buffer b(2, 64);
        const auto run = [&]
        {
            constant(b, 1);
            block.process(ProcessingBlock::Audio(b));
            return b.getSample(1, 63);
        };
        expectWithinAbsoluteError(run(), 0.5f, 0.00001f);
        block.controls->load(invalid);
        expect(waitForWorker(*block.controls) && block.controls->snapshot().error.isNotEmpty());
        expectWithinAbsoluteError(run(), 0.5f, 0.00001f);
        block.controls->normalise(true);
        expect(waitForWorker(*block.controls));
        const auto ramp = [&](float from, float to)
        {
            float last = from, largest = 0;
            for (int i = 0; i < 30; ++i)
            {
                run();
                for (int j = 0; j < 64; ++j)
                {
                    const auto value = b.getSample(0, j);
                    largest = std::max(largest, std::abs(value - last));
                    last = value;
                }
            }
            expect(largest < 0.003f);
            expectWithinAbsoluteError(last, to, 0.00001f);
        };
        ramp(0.5f, 0.125f);
        block.setBypassed(true);
        ramp(0.125f, 1);
        block.setBypassed(false);
        ramp(1, 0.125f);
        block.controls->gainDb = juce::Decibels::gainToDecibels(2.0f);
        ramp(0.125f, 0.25f);
        auto copy = block.duplicate();
        copy->prepare({ 48000, 64, 2 });
        expect(copy->getInstanceId() != block.getInstanceId());
        constant(b, 1);
        copy->process(ProcessingBlock::Audio(b));
        expectWithinAbsoluteError(b.getSample(0, 0), 0.25f, 0.00001f);
    }

    void replacement(const juce::File& mono)
    {
        beginTest("Continuous playback during file replacement and failed same-path reload");
        juce::TemporaryFile second(".wav");
        Buffer taps(1, 128);
        taps.clear();
        taps.setSample(0, 0, 0.25f);
        expect(writeWave(second.getFile(), taps));
        IRBlock block;
        block.prepare({ 48000, 64, 2 });
        load(block, mono);
        settle(block);

        std::atomic<float> level { 0.5f };
        std::atomic<bool> jump { false };
        std::jthread playback([&](std::stop_token stop)
        {
            Buffer b(2, 64);
            float last = 0.5f;
            while (!stop.stop_requested())
            {
                constant(b, 1.0f);
                block.process(ProcessingBlock::Audio(b));
                for (int i = 0; i < 64; ++i)
                {
                    const float value = b.getSample(0, i);
                    if (!std::isfinite(value) || std::abs(value - last) > 0.001f)
                        jump = true;
                    last = value;
                }
                level.store(last);
            }
        });
        for (int i = 0; i < 9; ++i)
        {
            const bool first = (i % 2) != 0;
            load(block, first ? mono : second.getFile());
            const float target = first ? 0.5f : 0.25f;
            for (int retry = 0; retry < 1000 && std::abs(level.load() - target) > 0.00001f; ++retry)
                juce::Thread::sleep(1);
            expectWithinAbsoluteError(level.load(), target, 0.00001f);
        }
        expect(second.getFile().replaceWithText("bad replacement"));
        block.controls->load(second.getFile());
        expect(waitForWorker(*block.controls) && block.controls->snapshot().error.isNotEmpty());
        playback.request_stop();
        playback.join();
        expect(!jump.load());
        expectWithinAbsoluteError(level.load(), 0.25f, 0.00001f);
    }

    void filters(const juce::File& mono)
    {
        beginTest("Low and high cut Butterworth responses at cutoff and in stop bands");
        IRBlock block;
        block.prepare({ 48000, 64, 1 });
        load(block, mono);
        const auto amplitude = [&](float frequency)
        {
            Buffer b(1, 64);
            float peak = 0;
            for (int j = 0; j < 150; ++j)
            {
                for (int i = 0; i < 64; ++i)
                    b.setSample(0, i, std::sin(juce::MathConstants<float>::twoPi * frequency
                                              * static_cast<float>(64 * j + i) / 48000));
                block.process(ProcessingBlock::Audio(b));
                if (j >= 100)
                    peak = std::max(peak, b.getMagnitude(0, 64));
            }
            return peak;
        };
        block.controls->lowCut = 500;
        expectWithinAbsoluteError(amplitude(500), 0.35355f, 0.005f);
        expect(amplitude(50) < 0.01f);
        block.controls->lowCut = 0;
        block.controls->highCut = 2000;
        expectWithinAbsoluteError(amplitude(2000), 0.35355f, 0.005f);
        expect(amplitude(16000) < 0.01f);
    }

    void chain(const juce::File& mono)
    {
        beginTest("Multiple instances, NAM ordering, tail reporting and removal while loading");
        PluginProcessor processor;
        processor.prepareToPlay(48000, 64);
        Buffer b(2, 2048);
        juce::MidiBuffer midi;
        const auto run = [&]
        {
            constant(b, 0.1f);
            processor.processBlock(b, midi);
            return b.getSample(0, 2047);
        };
        for (int i = 0; i < 2; ++i)
        {
            expect(processor.addIR());
            auto controls = processor.irSlots.back().controls;
            controls->load(mono);
            expect(waitForWorker(*controls));
            run();
        }
        expectWithinAbsoluteError(run(), 0.025f, 0.00001f);
        expect(processor.getLatencySamples() == 0);
        expectWithinAbsoluteError(processor.getTailLengthSeconds(), 1022.0 / 48000, 0.000001);
        expect(processor.removeIR(1));
        run();
        const auto file = juce::File::getCurrentWorkingDirectory().getChildFile("lstm.nam");
        expect(processor.loadModel(file).isEmpty());
        const auto before = run();
        expect(processor.moveIR(0, 1));
        const auto after = run();
        expect(std::isfinite(before) && std::isfinite(after) && std::abs(before - after) > 0.000001f);
        expect(processor.removeModel());
        run();
        for (int i = 0; i < 10; ++i)
        {
            std::weak_ptr<IRControls> weak = processor.irSlots[0].controls;
            processor.irSlots[0].controls->load(mono);
            expect(processor.removeIR(0));
            run();
            expect(processor.engine.chain().collectRetired() && weak.expired());
            expect(processor.addIR());
            run();
        }
        processor.releaseResources();
    }
};

IRTests tests;
}
