#include "PluginProcessor.h"
#include "Presets.h"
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
        presetRecall(mono.getFile(), invalid.getFile());
        accuracy(stereo.getFile(), delay.getFile());
        changes(mono.getFile(), invalid.getFile());
        replacement(mono.getFile());
        filters(mono.getFile());
        cabinetOptions();
        dualChain(mono.getFile());
        beginTest("New cabinet defaults and recall of disabled filters");
        {
            PluginProcessor processor;
            auto& rack = processor.rack;
            rack.add(Rack::Type::ir);
            auto ir = rack.items().front().ir;
            expect(ir->lowCut == 60 && ir->highCut == 12000);
            ir->lowCut = 0;
            ir->highCut = 0;
            expect(rack.restore(rack.save()));
            ir = rack.items().front().ir;
            expect(ir->lowCut == 0 && ir->highCut == 0);
        }
        chain(mono.getFile());
        persistence(mono.getFile());
    }

private:
    void presetRecall(const juce::File& wav, const juce::File& invalid)
    {
        beginTest("Corrupt preset assets leave both live lanes and routing untouched");
        PluginProcessor processor;
        processor.prepareToPlay(48000, 64);
        const auto original = Presets::capture(processor);
        auto preset = original.createCopy();
        preset.setProperty("monoInput", 0, nullptr);
        auto a = preset.getChild(0);
        auto b = preset.getChild(1);
        a.appendChild(juce::ValueTree("IR", { { "id", "cab" }, { "path", wav.getFullPathName() } }), nullptr);
        juce::TemporaryFile broken(".nam");
        expect(broken.getFile().replaceWithText("invalid"));
        b.appendChild(juce::ValueTree("NAM", { { "id", "amp" },
            { "path", broken.getFile().getFullPathName() } }), nullptr);
        expect(Presets::recall(processor, preset).failed());
        expect(original.isEquivalentTo(Presets::capture(processor)));
        const auto model = juce::File::getCurrentWorkingDirectory().getChildFile("lstm.nam");
        b.getChild(0).setProperty("path", model.getFullPathName(), nullptr);
        a.getChild(0).setProperty("path", invalid.getFullPathName(), nullptr);
        expect(Presets::recall(processor, preset).failed());
        expect(original.isEquivalentTo(Presets::capture(processor)));
        Buffer audio(2, 1024);
        juce::MidiBuffer midi;
        constant(audio, 0.25f);
        processor.processBlock(audio, midi);
        expect(!processor.engine.isRestoring() && audio.getSample(0, 1023) == 0.25f);

        beginTest("Staged recall rejects stale preparation and publishes ready IR and NAM together");
        a.getChild(0).setProperty("path", wav.getFullPathName(), nullptr);
        Presets::PreparedRack staged;
        expect(staged.prepare(processor, preset).wasOk());
        processor.prepareToPlay(48000, 128);
        expect(staged.commit(processor).failed());
        expect(original.isEquivalentTo(Presets::capture(processor)));
        auto result = Presets::recall(processor, preset);
        expect(result.wasOk(), result.getErrorMessage());
        if (result.failed())
            return;
        expect(!processor.engine.isRestoring());
        expect(!processor.rack.items().front().loading && !processor.rackB.items().front().loading);
        constant(audio, 0.25f);
        processor.processBlock(audio, midi);
        expectWithinAbsoluteError(audio.getSample(0, 1023), 0.125f, 0.0001f);
        expect(audio.getMagnitude(1, 512, 512) > 0);
    }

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

    void cabinetOptions()
    {
        beginTest("Cabinet browsing wraps, skips non-WAVs and continues after errors");
        juce::TemporaryFile directory;
        const auto folder = directory.getFile();
        expect(folder.createDirectory().wasOk());
        const auto first = folder.getChildFile("Cab 1.wav");
        const auto broken = folder.getChildFile("Cab 2.wav");
        const auto last = folder.getChildFile("Cab 10.wav");
        Buffer taps(1, 5000);
        taps.clear();
        taps.setSample(0, 0, 0.5f);
        taps.setSample(0, 1024, 0.25f);
        expect(writeWave(first, taps));
        expect(broken.replaceWithText("bad"));
        expect(folder.getChildFile("Cab 3.txt").replaceWithText("notes"));
        expect(first.copyFileTo(last));
        IRBlock block;
        block.prepare({ 48000, 64, 1 });
        load(block, first);
        auto& control = *block.controls;
        expect(control.adjacentFile(-1) == last && control.adjacentFile(1) == broken);
        control.load(broken);
        expect(waitForWorker(control));
        expect(control.snapshot().file == first && control.adjacentFile(1) == last);
        load(block, last);
        expect(control.adjacentFile(1) == first);

        beginTest("Cabinet polarity and length changes preserve the original source");
        control.inverted = true;
        for (int length : { 1024, 2048, 4096, 0 })
        {
            control.setLength(length);
            expect(waitForWorker(control));
            settle(block, 1);
            expectWithinAbsoluteError(block.tailSeconds(), ((length ? length : 5000) - 1) / 48000., 1.e-8);
            Buffer b(1, 64);
            for (int i = 0; i <= 16; ++i)
            {
                b.clear();
                if (i == 0) b.setSample(0, 0, 1.f);
                block.process(ProcessingBlock::Audio(b));
                if (i == 0) expectWithinAbsoluteError(b.getSample(0, 0), -0.5f, 0.0001f);
            }
            expectWithinAbsoluteError(b.getSample(0, 0), length == 1024 ? 0.f : -0.25f, 0.0001f);
        }
        expect(folder.deleteRecursively());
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
        for (int slope : { 6, 12, 18, 24 })
        {
            block.controls->highSlope = slope;
            block.controls->lowSlope = slope;
            block.controls->lowCut = 0;
            block.controls->highCut = 500;
            const float expected = 0.5f / std::sqrt(1.f + std::pow(2.f, slope / 3.f));
            expectWithinAbsoluteError(amplitude(1000), expected, 0.003f);
            block.controls->highCut = 0;
            block.controls->lowCut = 500;
            expectWithinAbsoluteError(amplitude(250), expected, 0.003f);
        }
    }

    bool ready(PluginProcessor& processor, size_t count, bool missing = false)
    {
        juce::MidiBuffer midi;
        Buffer b(2, 64);
        for (int i = 0; i < 5000; ++i)
        {
            b.clear();
            processor.processBlock(b, midi);
            const auto items = processor.rack.items();
            if ((missing || !processor.engine.isRestoring()) && processor.engine.chain().orderIds().size() == count
                && std::none_of(items.begin(), items.end(), [](const auto& item) { return item.loading; }))
                return true;
            juce::Thread::sleep(2);
        }
        return false;
    }

    void persistence(const juce::File& wav)
    {
        beginTest("Save, destroy and restore two NAM instances and an IR");
        const auto directory = juce::File::getCurrentWorkingDirectory();
        juce::MemoryBlock data;
        juce::String first, second, cabinet;
        const auto render = [](PluginProcessor& p)
        {
            p.prepareToPlay(48000, 64);
            Buffer b(2, 256);
            constant(b, 0.125f);
            juce::MidiBuffer midi;
            p.processBlock(b, midi);
            return b.getSample(0, 255);
        };
        float expected = 0;
        {
            PluginProcessor source;
            source.parameters.getParameter("monoInput")->setValueNotifyingHost(0);
            source.prepareToPlay(48000, 64);
            auto& rack = source.rack;
            first = rack.add(Rack::Type::nam);
            rack.load(first, directory.getChildFile("lstm.nam"));
            cabinet = rack.add(Rack::Type::ir);
            rack.load(cabinet, wav);
            auto controls = rack.items().back().ir;
            controls->gainDb = -3;
            controls->lowCut = 75;
            controls->highCut = 7500;
            controls->lowSlope = 18;
            controls->highSlope = 24;
            controls->inverted = true;
            controls->setLength(2048);
            controls->normalise(true);
            second = rack.duplicate(first);
            expect(second.isNotEmpty() && first != second);
            expect(rack.move(second, 1) && rack.move(second, -1));
            expect(ready(source, 3));
            expected = render(source);
            expect(std::isfinite(expected) && expected != 0.125f);
            source.getStateInformation(data);
        }
        PluginProcessor restored;
        restored.setStateInformation(data.getData(), static_cast<int>(data.getSize()));
        restored.prepareToPlay(48000, 64);
        expect(ready(restored, 3));
        auto& rack = restored.rack;
        const auto rows = rack.items();
        expect(rows.size() == 3);
        if (rows.size() != 3 || !rows[2].ir)
        {
            expect(false);
            return;
        }
        expect(rows[0].key == first && rows[1].key == second && rows[2].key == cabinet);
        expect(rows[0].file == rows[1].file && rows[2].file == wav);
        expect(rows[2].ir->gainDb == -3 && rows[2].ir->lowCut == 75 && rows[2].ir->highCut == 7500);
        expect(rows[2].ir->snapshot().normalise);
        expectWithinAbsoluteError(render(restored), expected, 0.00001f);
        const auto other = rack.duplicate(cabinet);
        expect(ready(restored, 4));
        auto clone = rack.items().back().ir;
        for (const auto& ir : { rows[2].ir, clone })
        {
            expect(ir->lowSlope == 18 && ir->highSlope == 24);
            expect(ir->inverted && ir->snapshot().length == 2048);
        }
        clone->gainDb = 5;
        expect(rows[2].ir->gainDb == -3 && other != cabinet);
        expect(rack.bypass(first, true) && rack.bypass(other, true));
        restored.getStateInformation(data);
        restored.setStateInformation(data.getData(), static_cast<int>(data.getSize()));
        expect(ready(restored, 4));
        expect(rack.items()[0].bypass && !rack.items()[1].bypass && rack.items()[3].bypass);

        beginTest("Missing files, relinking, discarded jobs and A2 mode restoration");
        auto tree = rack.save();
        tree.getChild(0).setProperty("path", directory.getChildFile("missing.nam").getFullPathName(), nullptr);
        tree.getChild(2).setProperty("path", directory.getChildFile("missing.wav").getFullPathName(), nullptr);
        expect(rack.restore(tree) && ready(restored, 3, true));
        expect(restored.engine.isRestoring());
        Buffer muted(2, 128);
        constant(muted, 0.25f);
        juce::MidiBuffer midi;
        restored.processBlock(muted, midi);
        expect(muted.getMagnitude(0, 0, 128) == 0.0f);
        expect(muted.getSample(1, 127) == 0.25f);
        expect(rack.items()[0].status.isNotEmpty() && rack.items()[2].status.isNotEmpty());
        expect(rack.save().getChild(2)["path"].toString().endsWith("missing.wav"));
        rack.load(cabinet, wav);
        rack.load(first, directory.getChildFile("A2.nam"));
        expect(ready(restored, 4));
        expect(rack.items()[0].a2 && !rack.items()[0].lite);
        expect(rack.bypass(first, false));
        const auto fullOutput = render(restored);
        expect(rack.selectLite(first, true));
        expect(ready(restored, 4) && rack.items()[0].lite);
        const auto liteOutput = render(restored);
        expect(std::isfinite(liteOutput) && std::abs(liteOutput - fullOutput) > 1.0e-8f);
        restored.getStateInformation(data);
        restored.setStateInformation(data.getData(), static_cast<int>(data.getSize()));
        expect(ready(restored, 4) && rack.items()[0].lite && rack.items()[0].a2);
        expectWithinAbsoluteError(render(restored), liteOutput, 0.00001f);
        rack.load(second, directory.getChildFile("A2.nam"));
        expect(rack.remove(second));
        expect(ready(restored, 3));
        auto bad = rack.save();
        bad.appendChild(bad.getChild(0).createCopy(), nullptr);
        expect(!rack.restore(bad) && rack.items().size() == 3);
        std::unique_ptr<juce::AudioProcessorEditor> editor(restored.createEditor());
        expect(editor != nullptr);
    }

    void dualChain(const juce::File& mono)
    {
        beginTest("Dual independent NAM and cabinet chains with rate conversion");
        PluginProcessor processor;
        processor.parameters.getParameter("monoInput")->setValueNotifyingHost(0);
        processor.prepareToPlay(44100, 64);
        const auto model = juce::File::getCurrentWorkingDirectory().getChildFile("lstm.nam");
        expect(processor.rack.load(processor.rack.add(Rack::Type::nam), model));
        expect(processor.rack.load(processor.rack.add(Rack::Type::ir), mono));
        expect(ready(processor, 2));
        expect(processor.copyLaneAToB());
        expect(ready(processor, 2));
        expect(processor.engine.chain(true).orderIds().size() == 2);
        expect(processor.engine.activeLatency() > 0);
        expect(processor.engine.activeLatency() == processor.engine.chain(true).activeLatency());
        juce::MidiBuffer midi;
        Buffer audio(2, 2048);
        processor.prepareToPlay(44100, 64);
        for (int i = 0; i < 6; ++i)
        {
            constant(audio, 0.125f);
            processor.processBlock(audio, midi);
        }
        expect(audio.getMagnitude(0, 0, 2048) > 0);
        expectWithinAbsoluteError(audio.getSample(1, 2047), audio.getSample(0, 2047), 0.0001f);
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
            expect(processor.rack.add(Rack::Type::ir).isNotEmpty());
            auto controls = processor.rack.items().back().ir;
            // This test checks raw convolution gain using a DC signal.
            controls->lowCut = 0;
            controls->highCut = 0;
            controls->load(mono);
            expect(waitForWorker(*controls));
            run();
        }
        expectWithinAbsoluteError(run(), 0.025f, 0.00001f);
        expect(processor.getLatencySamples() == 0);
        expectWithinAbsoluteError(processor.getTailLengthSeconds(), 1022.0 / 48000, 0.000001);
        expect(processor.rack.remove(processor.rack.items()[1].key));
        run();
        const auto file = juce::File::getCurrentWorkingDirectory().getChildFile("lstm.nam");
        const auto nam = processor.rack.add(Rack::Type::nam);
        expect(processor.rack.load(nam, file));
        for (int i = 0; i < 5000 && processor.rack.items().back().loading; ++i)
            juce::Thread::sleep(2);
        expect(!processor.rack.items().back().loading);
        const auto before = run();
        expect(processor.rack.move(processor.rack.items()[0].key, 1));
        const auto after = run();
        expect(std::isfinite(before) && std::isfinite(after) && std::abs(before - after) > 0.000001f);
        expect(processor.rack.remove(nam));
        run();
        for (int i = 0; i < 10; ++i)
        {
            std::weak_ptr<IRControls> weak = processor.rack.items()[0].ir;
            processor.rack.items()[0].ir->load(mono);
            expect(processor.rack.remove(processor.rack.items()[0].key));
            run();
            expect(processor.engine.chain().collectRetired() && weak.expired());
            expect(processor.rack.add(Rack::Type::ir).isNotEmpty());
            run();
        }
        processor.releaseResources();
    }
};

IRTests tests;
}
