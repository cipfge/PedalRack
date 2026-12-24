#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Presets.h"
#include "UI/TunerPanel.h"
#include "DSP/OverdriveBlock.h"
#include "DSP/BluesOverdriveBlock.h"
#include "DSP/TransparentOverdriveBlock.h"
#include "DSP/HighGainDistortionBlock.h"
#include "DSP/MetalDistortionBlock.h"
#include "DSP/DistortionBlock.h"
#include <thread>
#include <iostream>

namespace
{
using Id = ProcessingBlock::Id;
using Result = SignalChain::Result;
using Buffer = juce::AudioBuffer<float>;

void fill(Buffer& buffer, float value)
{
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        std::fill_n(buffer.getWritePointer(ch), buffer.getNumSamples(), value);
}

struct Fixture
{
    std::atomic<float> input { 0 }, enabled { 0 }, threshold { -20 }, attack { 2 },
                       release { 5 }, hysteresis { 6 }, output { 0 };
    AudioEngine engine { { input, enabled, threshold, attack, release, hysteresis }, output };
};

struct Audit
{
    const std::thread::id owner = std::this_thread::get_id();
    std::atomic<int> destroyed { 0 }, wrongThread { 0 };
};

class TestBlock final : public ProcessingBlock
{
public:
    TestBlock(float factor, float bias, bool counting = false, Audit* audit = nullptr)
        : scale(factor), offset(bias), countCalls(counting), tracker(audit) {}

    ~TestBlock() override
    {
        if (tracker)
        {
            if (tracker->owner != std::this_thread::get_id())
                ++tracker->wrongThread;
            ++tracker->destroyed;
        }
    }

    std::string_view getTypeId() const noexcept override { return "test"; }
    std::string_view getDisplayName() const noexcept override { return "Test"; }
    void prepare(const Spec& spec) override { limit = spec.maximumBlockSize; reset(); }
    void reset() noexcept override { history = 0; }

    std::unique_ptr<ProcessingBlock> duplicate() const override
    {
        return std::make_unique<TestBlock>(scale, offset, countCalls, tracker);
    }

    void process(Audio audio) noexcept override
    {
        if (countCalls)
            history += 1;
        audio.multiplyBy(audio.getNumSamples() <= limit ? scale : 0.0f);
        audio.add(offset + history);
    }

private:
    const float scale, offset;
    const bool countCalls;
    Audit* const tracker;
    float history = 0;
    size_t limit = 0;
};

class EngineTests final : public juce::UnitTest
{
public:
    EngineTests() : UnitTest("PedalRack", "PedalRack") {}

    void runTest() override
    {
        transparency();
        dynamics();
        dualRouting();
        routeChanges();
        emptyMonoRack();
        rackScrolling();
        dragPlacement();
        stereoScrolling();
        gateControls();
        pedals();
        compression();
        graphicEQ();
        namEQ();
        reverb();
        fuzz();
        chorus();
        sweepPedals();
        tuning();
        presets();
        analogDelay();
        editing();
        concurrentEdits();
        state();
        calibration();
        models();
    }

private:
    void reverb()
    {
        beginTest("All reverb modes produce finite tails, reset and bypass");
        for (int mode = 0; mode < 8; ++mode)
        {
            ReverbBlock block;
            block.controls->mode = mode;
            block.prepare({ 48000, 48000, 2 });
            Buffer audio(2, 48000);
            audio.clear();
            audio.setSample(0, 0, 1);
            block.process(ProcessingBlock::Audio(audio));
            expect(audio.getSample(0, 0) == 1 && block.tailSeconds() > 0);
            for (int ch = 0; ch < 2; ++ch)
            {
                const auto rms = audio.getRMSLevel(ch, 1, 47999);
                expect(rms > 0.00001f && rms < 0.5f);
            }
            block.reset();
            audio.clear();
            block.process(ProcessingBlock::Audio(audio));
            expect(audio.getMagnitude(0, 48000) == 0);
            block.setBypassed(true);
            fill(audio, 0.25f);
            block.process(ProcessingBlock::Audio(audio));
            expect(audio.getSample(0, 47999) == 0.25f && block.tailSeconds() == 0);
        }

        beginTest("Reverb automation settles to the same response as a fresh prepare");
        ReverbBlock updated;
        updated.prepare({ 48000, 128, 2 });
        updated.controls->mode = ReverbControls::plate;
        updated.prepare({ 96000, 128, 2 });
        for (int step = 0; step < 3; ++step)
        {
            if (step == 1) updated.controls->tone = 9;
            if (step == 2) updated.controls->time = 1;
            Buffer silence(2, 128);
            for (int i = 0; i < 40; ++i)
            {
                silence.clear();
                updated.process(ProcessingBlock::Audio(silence));
            }
            ReverbBlock reference;
            reference.controls->mode = ReverbControls::plate;
            reference.controls->tone = updated.controls->tone.load();
            reference.controls->time = updated.controls->time.load();
            reference.prepare({ 96000, 128, 2 });
            Buffer actual(2, 128), expected(2, 128);
            float error = 0;
            for (int i = 0; i < 96; ++i)
            {
                actual.clear();
                if (i == 0) actual.setSample(0, 0, 1);
                expected.makeCopyOf(actual);
                updated.process(ProcessingBlock::Audio(actual));
                reference.process(ProcessingBlock::Audio(expected));
                for (int ch = 0; ch < 2; ++ch)
                    actual.addFrom(ch, 0, expected, ch, 0, 128, -1.0f);
                error = std::max(error, actual.getMagnitude(0, 128));
            }
            expect(error < 1.0e-6f);
            updated.reset();
        }

        PluginProcessor processor;
        auto& rack = processor.rack;
        const auto key = rack.add(Rack::Type::reverb);
        auto settings = rack.items().front().reverb;
        settings->mode = ReverbControls::shimmer;
        settings->time = 8;
        rack.duplicate(key);
        settings->time = 2;
        expect(rack.restore(rack.save()));
        const auto rows = rack.items();
        expect(rows.size() == 2 && rows.front().reverb->time == 2 && rows.back().reverb->time == 8
               && rows.back().reverb->mode == ReverbControls::shimmer);
    }

    void fuzz()
    {
        beginTest("Fuzz sweep changes harmonic content at different input levels");
        for (const float peak : { 0.01f, 0.05f, 0.25f })
        {
            FuzzBlock fuzzPedal;
            fuzzPedal.prepare({ 48000, 4800, 1 });
            Buffer tone(1, 4800);
            const auto measure = [&](float drive)
            {
                fuzzPedal.controls->drive = drive;
                for (int n = 0; n < 4800; ++n)
                    tone.setSample(0, n, peak * static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * n / 240)));
                fuzzPedal.process(ProcessingBlock::Audio(tone));
                // Remove the 200 Hz fundamental over ten complete periods.
                double power = 0, real = 0, imag = 0;
                for (int n = 2400; n < 4800; ++n)
                {
                    const double x = tone.getSample(0, n);
                    const double angle = juce::MathConstants<double>::twoPi * n / 240;
                    power += x * x;
                    real += x * std::cos(angle);
                    imag += x * std::sin(angle);
                }
                const auto fundamental = (real * real + imag * imag) / 1200;
                const auto distortion = std::sqrt(std::max(0.0, power / fundamental - 1));
                logMessage("Fuzz peak " + juce::String(peak) + " drive " + juce::String(drive)
                           + " THD% " + juce::String(100 * distortion, 2));
                return distortion;
            };
            const auto minimum = measure(0);
            const auto middle = measure(50);
            const auto maximum = measure(100);
            expect(maximum > 0.20 && maximum > minimum + 0.15 && middle > minimum && maximum > middle);
        }

        beginTest("Fuzz input loading, drive, channel isolation and latency");
        const auto render = [this](float drive, bool buffered)
        {
            FuzzBlock block;
            block.controls->drive = drive;
            block.controls->buffered = buffered;
            block.prepare({ 48000, 4096, 2 });
            Buffer audio(2, 4096);
            audio.clear();
            for (int n = 0; n < 4096; ++n)
                audio.setSample(0, n, 0.02f * std::sin(0.7f * static_cast<float>(n)));
            block.process(ProcessingBlock::Audio(audio));
            expect(block.latencySamples() > 0 && audio.getMagnitude(1, 0, 4096) == 0);
            return audio.getRMSLevel(0, 2048, 2048);
        };
        const auto low = render(10, false);
        expect(low > 0 && render(10, true) > low && render(90, false) > low);
        PluginProcessor processor;
        auto& rack = processor.rack;
        const auto key = rack.add(Rack::Type::fuzz);
        auto settings = rack.items().front().pedal;
        beginTest("Fuzz editor maps both knobs across their full range");
        {
            PluginEditor editor(processor, PluginEditor::Theme::classic);
            auto* view = editor.getChildComponent(0);
            auto* volume = dynamic_cast<juce::Slider*>(view->getComponentAt(530, 500));
            auto* drive = dynamic_cast<juce::Slider*>(view->getComponentAt(880, 500));
            expect(volume && drive);
            if (volume && drive)
            {
                volume->setValue(0, juce::sendNotificationSync);
                drive->setValue(0, juce::sendNotificationSync);
                expect(settings->levelDb == -60 && settings->drive == 0);
                volume->setValue(10, juce::sendNotificationSync);
                drive->setValue(10, juce::sendNotificationSync);
                expect(settings->levelDb == 12 && settings->drive == 100);
            }
        }
        settings->buffered = true;
        settings->drive = 83;
        rack.duplicate(key);
        settings->buffered = false;
        expect(rack.restore(rack.save()));
        const auto rows = rack.items();
        expect(rows.size() == 2 && !rows.front().pedal->buffered && rows.back().pedal->buffered
               && rows.back().pedal->drive == 83 && rows.back().type == Rack::Type::fuzz);
    }

    void chorus()
    {
        beginTest("Chorus modulation, isolation and bypass across sample rates");
        for (const int rate : { 44100, 48000, 88200, 96000 })
        {
            ChorusBlock block;
            block.prepare({ static_cast<double>(rate), 257, 2 });
            Buffer audio(2, 257);
            float difference = 0;
            for (int i = 0; i < 128; ++i)
            {
                audio.clear();
                for (int n = 0; n < 257; ++n)
                    audio.setSample(0, n, 0.1f * static_cast<float>(std::sin(
                        juce::MathConstants<double>::twoPi * 440 * (257 * i + n) / rate)));
                block.process(ProcessingBlock::Audio(audio));
                expect(audio.getMagnitude(1, 0, 257) == 0);
                if (i > 8)
                    difference = std::max(difference, std::abs(audio.getRMSLevel(0, 0, 257) - 0.07f));
            }
            expect(difference > 0.015f && block.latencySamples() == 0);
            block.setBypassed(true);
            for (int i = 0; i < 10; ++i)
            {
                fill(audio, 0.25f);
                block.process(ProcessingBlock::Audio(audio));
            }
            expect(audio.getSample(0, 256) == 0.25f);
        }
        PluginProcessor processor;
        auto& rack = processor.rack;
        const auto key = rack.add(Rack::Type::chorus);
        auto settings = rack.items().front().chorus;
        settings->rate = 9;
        settings->depth = 8;
        rack.duplicate(key);
        settings->rate = 1;
        expect(rack.restore(rack.save()));
        const auto rows = rack.items();
        expect(rows.size() == 2 && rows.front().chorus->rate == 1 && rows.back().chorus->rate == 9
               && rows.back().chorus->depth == 8);
    }

    void sweepPedals()
    {
        beginTest("Phaser and flanger sweep, channel isolation, reset and bypass");
        for (const int rate : { 44100, 48000, 88200, 96000 })
        {
            PhaserBlock phaser;
            FlangerBlock flanger;
            flanger.controls->regen = 10;
            for (ProcessingBlock* block : std::array<ProcessingBlock*, 2> { &phaser, &flanger })
            {
                block->prepare({ static_cast<double>(rate), 257, 2 });
                Buffer audio(2, 257);
                float quiet = 1, loud = 0;
                for (int i = 0; i < rate / 257; ++i)
                {
                    audio.clear();
                    for (int n = 0; n < 257; ++n)
                        audio.setSample(0, n, 0.1f * static_cast<float>(std::sin(
                            juce::MathConstants<double>::twoPi * 440 * (257 * i + n) / rate)));
                    block->process(ProcessingBlock::Audio(audio));
                    expect(audio.getMagnitude(1, 0, 257) == 0);
                    const float rms = audio.getRMSLevel(0, 0, 257);
                    expect(std::isfinite(rms) && rms < 1);
                    if (i > 20)
                    {
                        quiet = std::min(quiet, rms);
                        loud = std::max(loud, rms);
                    }
                }
                expect(loud - quiet > 0.02f && block->latencySamples() == 0);
                block->reset();
                audio.clear();
                block->process(ProcessingBlock::Audio(audio));
                expect(audio.getMagnitude(0, 257) == 0);
                block->setBypassed(true);
                for (int i = 0; i < 10; ++i)
                {
                    fill(audio, 0.25f);
                    block->process(ProcessingBlock::Audio(audio));
                }
                expect(audio.getSample(0, 256) == 0.25f);
            }
        }

        beginTest("Zero width fixes flanger delay at the manual setting");
        for (float speed : { 0.0f, 10.0f })
        {
            FlangerBlock block;
            block.controls->manual = 0;
            block.controls->width = 0;
            block.controls->speed = speed;
            block.prepare({ 48000, 1024, 1 });
            Buffer impulse(1, 1024);
            impulse.clear();
            impulse.setSample(0, 0, 1);
            block.process(ProcessingBlock::Audio(impulse));
            // The four-point interpolation kernel for 614.4 samples starts at 613.
            expect(impulse.getMagnitude(0, 1, 612) == 0 && impulse.getSample(0, 614) > 0.1f);
            expectWithinAbsoluteError(impulse.getSample(0, 613),
                -0.064f * 0.5f * std::tanh(1.f) * (1.f - std::exp(-0.3f * juce::MathConstants<float>::pi)), 0.00001f);
        }

        beginTest("Independent modulation settings survive duplication and recall");
        PluginProcessor processor;
        auto& rack = processor.rack;
        const auto key = rack.add(Rack::Type::phaser);
        auto p = rack.items().front().phaser;
        p->speed = 9;
        rack.duplicate(key);
        p->speed = 1;
        const auto second = rack.add(Rack::Type::flanger);
        auto f = rack.items().back().flanger;
        f->width = 0;
        f->manual = 3;
        f->speed = 7;
        f->regen = 8;
        rack.duplicate(second);
        f->width = 6;
        expect(rack.restore(rack.save()));
        const auto rows = rack.items();
        expect(rows.size() == 4 && rows[0].phaser->speed == 1 && rows[1].phaser->speed == 9
               && rows[2].flanger->width == 6 && rows[3].flanger->width == 0
               && rows[3].flanger->manual == 3 && rows[3].flanger->speed == 7 && rows[3].flanger->regen == 8);
    }

    void presets()
    {
        beginTest("Pedal presets preserve identity, position and bypass");
        PluginProcessor processor;
        auto& rack = processor.rack;
        using Type = Rack::Type;
        const auto nam = rack.add(Type::nam);
        const auto ir = rack.add(Type::ir);
        expect(!rack.pedalPreset(nam).isValid() && !rack.pedalPreset(ir).isValid());
        juce::TemporaryFile file(".prpreset");
        for (auto type : { Type::compressor, Type::overdrive, Type::distortion, Type::fuzz,
                           Type::bluesOverdrive, Type::transparentOverdrive, Type::highGainDistortion, Type::metalDistortion,
                           Type::eq, Type::chorus, Type::phaser, Type::flanger, Type::delay, Type::reverb })
        {
            const auto key = rack.add(type);
            rack.bypass(key, true);
            const auto initial = rack.pedalPreset(key);
            expect(!initial.hasProperty("id") && !initial.hasProperty("bypass"));
            auto custom = initial.createCopy();
            for (int i = 0; i < custom.getNumProperties(); ++i)
            {
                const auto property = custom.getPropertyName(i);
                custom.setProperty(property, property == juce::Identifier("timeMs") ? 215 : 1, nullptr);
            }
            expect(rack.applyPedalPreset(key, custom));
            const auto savedPedal = rack.pedalPreset(key);
            expect(!savedPedal.isEquivalentTo(initial));
            expect(Presets::write(file.getFile(), savedPedal).wasOk());
            expect(rack.applyPedalPreset(key, initial));
            const auto loaded = Presets::read(file.getFile());
            expect(!rack.applyPedalPreset(nam, loaded));
            expect(!rack.applyPedalPreset(ir, loaded));
            expect(rack.applyPedalPreset(key, loaded));
            expect(rack.pedalPreset(key).isEquivalentTo(savedPedal));
            const auto row = rack.items().back();
            expect(row.key == key && row.bypass && row.type == type);
        }

        beginTest("Rack registration preserves persisted names and rejects unknown blocks");
        const auto chain = rack.save();
        constexpr std::array names { "NAM", "IR", "Compressor", "Overdrive", "Distortion", "Fuzz",
                                     "BluesOverdrive", "TransparentOverdrive", "HighGainDistortion", "MetalDistortion",
                                     "GraphicEQ", "Chorus", "Phaser", "Flanger", "AnalogDelay", "Reverb" };
        expectEquals(chain.getNumChildren(), static_cast<int>(names.size()));
        for (size_t i = 0; i < names.size(); ++i)
            expect(chain.getChild(static_cast<int>(i)).hasType(names[i]));
        expect(Rack::validState(chain));
        auto invalidChain = chain.createCopy();
        juce::ValueTree unknown("UnknownEffect");
        unknown.setProperty("id", "unknown", nullptr);
        invalidChain.removeChild(0, nullptr);
        invalidChain.addChild(unknown, 0, nullptr);
        expect(!rack.restore(invalidChain));
        expect(rack.save().isEquivalentTo(chain));
        invalidChain = chain.createCopy();
        invalidChain.getChild(2).setProperty("path", file.getFile().getFullPathName(), nullptr);
        expect(!Rack::validState(invalidChain));

        beginTest("Rack preset files restore both lanes and routing without changing A4");
        const auto second = processor.rackB.add(Type::delay);
        processor.rackB.items().front().delay->timeMs = 415;
        processor.parameters.getParameter("monoInput")->setValueNotifyingHost(0);
        const auto saved = Presets::capture(processor);
        expect(Presets::write(file.getFile(), saved).wasOk());
        expect(rack.remove(nam));
        expect(processor.rackB.remove(second));
        processor.parameters.getParameter("monoInput")->setValueNotifyingHost(1);
        processor.parameters.getParameter("tunerReference")->setValueNotifyingHost(0.25f);
        expect(Presets::recall(processor, Presets::read(file.getFile())).wasOk());
        expect(processor.parameters.getParameter("monoInput")->getValue() == 0);
        expect(processor.parameters.getParameter("tunerReference")->getValue() == 0.25f);
        expect(rack.items().size() == names.size() && rack.items().front().key == nam);
        const auto b = processor.rackB.items();
        expect(b.size() == 1 && b.front().key == second && b.front().delay->timeMs == 415);
        auto invalid = saved.createCopy();
        invalid.getChild(0).getChild(0).setProperty("path", file.getFile().withFileExtension("missing.nam").getFullPathName(), nullptr);
        expect(Presets::recall(processor, invalid).failed());
        expect(Presets::recall(processor, juce::ValueTree("RackPreset")).failed());
        expect(Presets::capture(processor).isEquivalentTo(saved));
        expect(!rack.applyPedalPreset(rack.items().back().key, juce::ValueTree("Fuzz")));
        auto badNumber = saved.createCopy();
        badNumber.getChild(1).getChild(0).setProperty("mix", "invalid", nullptr);
        expect(Presets::recall(processor, badNumber).failed());
        expect(Presets::capture(processor).isEquivalentTo(saved));
        expect(file.getFile().replaceWithText("<PedalRackPreset version=\"2\"><Fuzz drive=\"1\"/></PedalRackPreset>"));
        expect(!Presets::read(file.getFile()).isValid());

        beginTest("Rack preset files restore input, gate and master output while older files leave them alone");
        constexpr std::array ids { "inputGain", "gateEnabled", "gateThreshold", "gateAttack",
                                   "gateRelease", "gateHysteresis", "outputGain" };
        constexpr std::array values { 4.5f, 0.f, -48.f, 3.25f, 230.f, 9.f, -7.5f };
        const auto before = Presets::capture(processor);
        auto legacy = before.createCopy();
        for (size_t i = 0; i < ids.size(); ++i)
        {
            auto* p = processor.parameters.getParameter(ids[i]);
            p->setValueNotifyingHost(p->convertTo0to1(values[i]));
            legacy.removeProperty(ids[i], nullptr);
        }
        expect(Presets::write(file.getFile(), Presets::capture(processor)).wasOk());
        expect(Presets::recall(processor, before).wasOk());
        for (auto id : ids)
            expectWithinAbsoluteError(processor.parameters.getRawParameterValue(id)->load(),
                                      static_cast<float>(before[id]), 0.01f);
        expect(Presets::recall(processor, Presets::read(file.getFile())).wasOk());
        for (size_t i = 0; i < ids.size(); ++i)
            expectWithinAbsoluteError(processor.parameters.getRawParameterValue(ids[i])->load(), values[i], 0.01f);
        const auto restored = Presets::capture(processor);
        expect(Presets::recall(processor, legacy).wasOk());
        expect(Presets::capture(processor).isEquivalentTo(restored));
        legacy.setProperty("outputGain", 99, nullptr);
        expect(Presets::recall(processor, legacy).failed());
        expect(Presets::capture(processor).isEquivalentTo(restored));
    }

    void tuning()
    {
        beginTest("Chromatic tuner accuracy on dry guitar input");
        Tuner tuner;
        for (const int rate : { 44100, 48000, 88200, 96000 })
        {
            tuner.prepare(rate);
            for (const double hz : { 41.203, 61.735, 82.407, 110.0, 146.83, 196.0, 246.94, 329.63, 440.0, 445.0, 659.25 })
            {
                tuner.enable(true);
                Buffer audio(2, 257);
                double result = 0;
                for (int n = 0; n < rate / 4; n += 257)
                {
                    for (int i = 0; i < 257; ++i)
                    {
                        const double phase = juce::MathConstants<double>::twoPi * hz * (n + i) / rate;
                        audio.setSample(0, i, static_cast<float>(0.1 * std::sin(phase) + 0.06 * std::sin(2 * phase)));
                        audio.setSample(1, i, 0.25f);
                    }
                    tuner.capture(audio);
                    if ((n / 257) % 6 == 5)
                        result = tuner.measure(rate);
                }
                expect(result > 0 && std::abs(1200 * std::log2(result / hz)) < 3,
                       juce::String(hz) + " Hz measured as " + juce::String(result));
            }
        }
        beginTest("Silence, tuner output mute and automatic unmute");
        PluginProcessor processor;
        processor.prepareToPlay(48000, 128);
        processor.tuner.enable(true);
        Buffer audio(2, 128);
        juce::MidiBuffer midi;
        for (int i = 0; i < 40; ++i)
        {
            audio.clear();
            processor.processBlock(audio, midi);
        }
        expect(processor.tuner.measure(48000) == 0);
        processor.tuner.mute(true);
        for (int i = 0; i < 40; ++i)
        {
            for (int n = 0; n < 128; ++n)
                audio.setSample(0, n, 0.1f * std::sin(juce::MathConstants<float>::twoPi * 110 * static_cast<float>(128 * i + n) / 48000));
            processor.processBlock(audio, midi);
        }
        expect(audio.getMagnitude(0, 128) == 0);
        expect(processor.engine.inputPeak(0) > 0);
        expect(processor.engine.outputPeak(0) == 0 && processor.engine.outputPeak(1) == 0);
        expectWithinAbsoluteError(processor.tuner.measure(48000), 110.0, 0.1);
        processor.tuner.enable(false);
        for (int i = 0; i < 5; ++i)
        {
            fill(audio, 0.125f);
            processor.processBlock(audio, midi);
        }
        expect(audio.getSample(0, 127) == 0.125f && audio.getSample(1, 127) == 0.125f);
    }

    void analogDelay()
    {
        beginTest("Analog delay timing, decaying echoes and channel isolation");
        for (const int rate : { 44100, 48000, 88200, 96000 })
            for (const int ms : { 20, 600 })
            {
                AnalogDelayBlock block;
                block.controls->timeMs = static_cast<float>(ms);
                block.controls->mix = 10;
                block.controls->regen = 6;
                block.prepare({ static_cast<double>(rate), 257, 2 });
                const int gap = rate * ms / 1000;
                Buffer audio(2, 3 * gap);
                audio.clear();
                audio.setSample(0, 0, 0.5f);
                for (int n = 0; n < 3 * gap; n += 257)
                    block.process(ProcessingBlock::Audio(audio).getSubBlock(
                        static_cast<size_t>(n), static_cast<size_t>(std::min(257, 3 * gap - n))));
                expect(audio.getMagnitude(0, 0, gap) < 1.0e-6f);
                const auto first = audio.getMagnitude(0, gap, 64);
                const auto second = audio.getMagnitude(0, 2 * gap, 64);
                expect(first > second && second > 0.001f);
                expect(audio.getMagnitude(1, 0, 3 * gap) == 0);
                expect(block.latencySamples() == 0 && block.tailSeconds() > 0.002 * ms);
            }

        beginTest("Analog delay modulation, dry mix, bypass and reset");
        AnalogDelayBlock block;
        block.controls->timeMs = 300;
        block.controls->mix = 10;
        block.controls->mod = true;
        block.prepare({ 48000, 15000, 1 });
        Buffer mono(1, 15000);
        mono.clear();
        mono.setSample(0, 0, 1);
        block.process(ProcessingBlock::Audio(mono));
        expect(mono.getMagnitude(0, 0, 14460) == 0 && mono.getMagnitude(0, 14460, 100) > 0.01f);
        block.setBypassed(true);
        fill(mono, 0.25f);
        block.process(ProcessingBlock::Audio(mono));
        expect(mono.getSample(0, 14999) == 0.25f);
        block.setBypassed(false);
        mono.clear();
        block.process(ProcessingBlock::Audio(mono));
        expect(mono.getMagnitude(0, 15000) == 0);
        block.controls->mix = 0;
        block.reset();
        fill(mono, 0.25f);
        block.process(ProcessingBlock::Audio(mono));
        expect(mono.getMagnitude(0, 15000) == 0.25f);

        beginTest("Delay rack copy and recall");
        PluginProcessor processor;
        auto& rack = processor.rack;
        const auto key = rack.add(Rack::Type::delay);
        auto controls = rack.items().front().delay;
        controls->mod = true;
        controls->timeMs = 234;
        controls->regen = 7;
        controls->mix = 5;
        rack.duplicate(key);
        controls->mix = 0;
        expect(rack.restore(rack.save()));
        const auto rows = rack.items();
        expect(rows.size() == 2 && rows.front().delay->mix == 0 && rows.back().delay->mix == 5
               && rows.back().delay->mod && rows.back().delay->regen == 7 && rows.back().delay->timeMs == 234);
    }

    void namEQ()
    {
        beginTest("NAM tone stack is flat at noon and each band shapes the wet signal");
        for (double rate : { 44100., 48000., 88200., 96000. })
        {
            NamEQ tone;
            NamEQControls controls;
            controls.enabled = true;
            constexpr int length = 8192;
            Buffer audio(2, length);
            const auto response = [&](double hz)
            {
                audio.clear();
                for (int n = 0; n < length; ++n)
                    audio.setSample(0, n, static_cast<float>(0.01 * std::sin(juce::MathConstants<double>::twoPi * hz * n / rate)));
                const auto rms = audio.getRMSLevel(0, length / 2, length / 2);
                tone.prepare(rate, controls);
                tone.process(ProcessingBlock::Audio(audio), controls);
                expect(audio.getMagnitude(1, 0, length) == 0);
                return juce::Decibels::gainToDecibels(audio.getRMSLevel(0, length / 2, length / 2) / rms);
            };
            expect(response(425) == 0);
            constexpr std::array frequencies { 30., 425., 12000. };
            constexpr std::array ranges { 20.f, 15.f, 10.f };
            for (size_t i = 0; i < ranges.size(); ++i)
            {
                for (float sign : { -1.f, 1.f })
                {
                    controls.knobs[i] = 5 + sign * 5;
                    expectWithinAbsoluteError(response(frequencies[i]), sign * ranges[i], 0.6f);
                }
                controls.knobs[i] = 5;
            }
        }

        beginTest("NAM EQ follows the model and returns to dry model output when disabled");
        NamBlock plain("lstm.nam"), shaped("lstm.nam");
        shaped.eq->knobs[1] = 9;
        shaped.eq->enabled = true;
        plain.prepare({ 48000, 128, 2 });
        shaped.prepare({ 48000, 128, 2 });
        NamEQ reference;
        reference.prepare(48000, *shaped.eq);
        Buffer a(2, 128), b(2, 128);
        for (int i = 0; i < 32; ++i)
        {
            if (i == 16) shaped.eq->enabled = false;
            for (int n = 0; n < 128; ++n)
                a.setSample(0, n, 0.1f * std::sin(0.0556f * (128 * i + n)));
            a.clear(1, 0, 128);
            b.makeCopyOf(a);
            plain.process(ProcessingBlock::Audio(a));
            shaped.process(ProcessingBlock::Audio(b));
            if (i < 30)
                reference.process(ProcessingBlock::Audio(a), *shaped.eq);
            for (int ch = 0; ch < 2; ++ch)
                b.addFrom(ch, 0, a, ch, 0, 128, -1.f);
            expect(b.getMagnitude(0, 128) < 0.00001f);
        }
    }

    void graphicEQ()
    {
        beginTest("Graphic EQ flat response, band centres, level, stereo isolation and bypass");
        for (const int rate : { 44100, 48000, 88200, 96000 })
        {
            const int count = rate / 5;
            Buffer buffer(2, count);
            GraphicEQBlock block;
            block.prepare({ static_cast<double>(rate), static_cast<juce::uint32>(count), 2 });
            fill(buffer, 0.25f);
            block.process(ProcessingBlock::Audio(buffer));
            expect(buffer.getMagnitude(0, count) == 0.25f && block.latencySamples() == 0);
            block.reset(); // Clear both channels before the left-only isolation test.
            auto& gains = block.controls->db;
            gains.back() = -3;
            for (size_t i = 0; i < EQControls::frequencies.size(); ++i)
            {
                for (const float gain : { -15.0f, 15.0f })
                {
                    gains[i] = gain;
                    buffer.clear();
                    for (int n = 0; n < count; ++n)
                        buffer.setSample(0, n, 0.1f * static_cast<float>(std::sin(
                            juce::MathConstants<double>::twoPi * EQControls::frequencies[i] * n / rate)));
                    const float rms = buffer.getRMSLevel(0, count / 2, count / 2);
                    block.process(ProcessingBlock::Audio(buffer));
                    const float ratio = buffer.getRMSLevel(0, count / 2, count / 2) / rms;
                    expectWithinAbsoluteError(juce::Decibels::gainToDecibels(ratio), gain - 3, 0.01f);
                    expect(buffer.getMagnitude(1, 0, count) == 0);
                }
                gains[i] = 0;
            }
            block.setBypassed(true);
            fill(buffer, 0.25f);
            block.process(ProcessingBlock::Audio(buffer));
            expect(buffer.getSample(0, count - 1) == 0.25f);
        }

        beginTest("Graphic EQ independent copies and state recall");
        PluginProcessor processor;
        auto& rack = processor.rack;
        const auto key = rack.add(Rack::Type::eq);
        auto controls = rack.items().front().eq;
        controls->db[3] = 8;
        controls->db.back() = -5;
        rack.duplicate(key);
        controls->db[3] = -2;
        expect(rack.restore(rack.save()));
        const auto rows = rack.items();
        expect(rows.size() == 2 && rows.front().eq->db[3] == -2
               && rows.back().eq->db[3] == 8 && rows.back().eq->db.back() == -5);
    }

    void transparency()
    {
        beginTest("Unity, channel counts, variable buffers, repeated prepare and reset");
        Fixture f;
        for (auto rate : { 44100.0, 48000.0, 88200.0, 96000.0 })
            for (auto channels : { 2, 1 })
            {
                f.engine.prepare({ rate, 128, static_cast<juce::uint32>(channels) });
                f.engine.reset();
                f.engine.reset();
                for (int size : { 0, 1, 16, 32, 63, 64, 127, 128, 256, 511, 512, 1024, 2048 })
                {
                    Buffer b(channels, size);
                    for (int c = 0; c < channels; ++c)
                        for (int i = 0; i < size; ++i)
                            b.setSample(c, i, static_cast<float>((i % 31) - 15) / (16.0f + c));
                    const Buffer original(b);
                    f.engine.process(b);
                    for (int c = 0; c < channels && size > 0; ++c)
                        expect(std::equal(b.getReadPointer(c), b.getReadPointer(c) + size,
                                          original.getReadPointer(c)));
                    if (channels == 1)
                        expect(f.engine.outputPeak(1) == 0);
                }
            }
    }

    void compression()
    {
        beginTest("Compressor sensitivity, stereo linking, attack, release and bypass");
        for (double rate : { 44100.0, 48000.0, 88200.0, 96000.0 })
        {
            CompressorBlock block;
            block.prepare({ rate, 257, 2 });
            expect(block.latencySamples() == 0);
            Buffer buffer(2, 257);
            const auto run = [&](float peak, size_t frames)
            {
                fill(buffer, peak);
                buffer.applyGain(0, 0, 257, -0.25f);
                block.process(ProcessingBlock::Audio(buffer).getSubBlock(0, frames));
                const auto n = static_cast<int>(frames - 1);
                expectWithinAbsoluteError(buffer.getSample(0, n), -0.25f * buffer.getSample(1, n), 0.000001f);
                return buffer.getSample(1, n);
            };
            const auto advance = [&](float peak, double seconds)
            {
                int remaining = juce::roundToInt(rate * seconds);
                while (remaining > 0)
                {
                    const int count = std::min(remaining, 257);
                    run(peak, static_cast<size_t>(count));
                    remaining -= count;
                }
            };
            advance(1, 0.05);
            const auto medium = block.controls->reductionDb.load();
            block.controls->sensitivity = 10;
            block.reset();
            advance(1, 0.005);
            expectWithinAbsoluteError(block.controls->reductionDb.load(), 36.0f * (1.0f - std::exp(-1.0f)), 0.06f);
            advance(1, 0.06);
            const float full = block.controls->reductionDb.load();
            expect(medium > 0 && medium < full);
            expectWithinAbsoluteError(full, 36.0f, 0.01f);
            advance(0, 1.0);
            expectWithinAbsoluteError(block.controls->reductionDb.load(), full * std::exp(-1.0f), 0.02f);

            block.controls->levelDb = -60;
            block.reset();
            expect(run(1, 257) == 0);
            advance(1, 0.06);
            expectWithinAbsoluteError(block.controls->reductionDb.load(), full, 0.01f);
            block.controls->levelDb = -6;
            block.controls->sensitivity = 0;
            block.reset();
            expectWithinAbsoluteError(run(1, 257), juce::Decibels::decibelsToGain(-6.0f), 0.00001f);
            block.setBypassed(true);
            expect(run(1, 1) < 0.6f);
            for (int i = 0; i < 4; ++i)
                run(1, 257);
            expect(run(1, 1) == 1);
            block.setBypassed(false);
            block.controls->levelDb = 0;
            block.prepare({ rate, 257, 1 });
            Buffer mono(1, 257);
            fill(mono, 0.5f);
            block.process(ProcessingBlock::Audio(mono));
            expect(mono.getSample(0, 256) == 0.5f);
        }
        beginTest("Compressor state, duplication and ordering");
        PluginProcessor processor;
        auto& rack = processor.rack;
        rack.add(Rack::Type::nam);
        const auto key = rack.add(Rack::Type::compressor, true);
        auto legacy = rack.save();
        auto node = legacy.getChild(0);
        node.removeProperty("sensitivity", nullptr);
        node.setProperty("sustain", 8, nullptr);
        node.setProperty("attack", 3, nullptr);
        expect(rack.restore(legacy));
        auto controls = rack.items().front().compressor;
        expect(controls->sensitivity == 8);
        expect(!rack.save().getChild(0).hasProperty("attack"));
        controls->levelDb = 6;
        const auto copy = rack.duplicate(key);
        controls->sensitivity = 2;
        expect(rack.bypass(copy, true) && rack.move(copy, 1));
        expect(rack.restore(rack.save()));
        const auto rows = rack.items();
        expect(rows.size() == 3 && rows[0].compressor->sensitivity == 2 && rows[2].bypass
               && rows[2].compressor->sensitivity == 8
               && rows[2].compressor->levelDb == 6);
        expect(rack.remove(copy));
        processor.prepareToPlay(48000, 64);
        Buffer audio(2, 1024);
        fill(audio, 1);
        juce::MidiBuffer midi;
        processor.processBlock(audio, midi);
        const float reduction = rows[0].compressor->reductionDb.load();
        expect(reduction > 0);
        expectWithinAbsoluteError(audio.getSample(0, 1023), juce::Decibels::decibelsToGain(3.6f + 6.0f - reduction), 0.001f);
    }

    void gateControls()
    {
        beginTest("Gate controls follow the gate parameter without disabling input gain");
        PluginProcessor processor;
        PluginEditor editor(processor, PluginEditor::Theme::classic);
        auto* view = editor.getChildComponent(0);
        const auto check = [&](bool on)
        {
            for (auto id : { "inputGain", "gateThreshold", "gateAttack", "gateRelease", "gateHysteresis" })
            {
                auto* control = view->findChildWithID(id);
                expect(control && control->isEnabled() == (on || juce::String(id) == "inputGain"), id);
            }
        };
        auto* gate = processor.parameters.getParameter("gateEnabled");
        expect(gate->getValue() == 1.0f);
        check(true);
        gate->setValueNotifyingHost(0.0f);
        check(false);
        gate->setValueNotifyingHost(1.0f);
        check(true);
    }

    void dragPlacement()
    {
        beginTest("Insertion marker matches the released order in either theme and lane");
        for (auto style : { PluginEditor::Theme::classic, PluginEditor::Theme::minimalistic })
            for (int lane : { 0, 1, 2 })
            {
                PluginProcessor processor;
                processor.parameters.getParameter("monoInput")->setValueNotifyingHost(lane == 0 ? 1.f : 0.f);
                processor.prepareToPlay(48000, 64);
                auto& rack = lane == 2 ? processor.rackB : processor.rack;
                const auto a = rack.add(Rack::Type::eq);
                const auto b = rack.add(Rack::Type::fuzz);
                const auto c = rack.add(Rack::Type::chorus);
                PluginEditor editor(processor, style);
                auto* view = editor.getChildComponent(0);
                const float y = lane == 0 ? 170.f : lane == 1 ? 125.f : 255.f;
                const auto event = [&](float from, float x, float height)
                {
                    return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),
                        { x, height }, juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0,
                        view, view, {}, { from, y }, {}, 1, x != from);
                };
                const float start = lane == 0 ? 320.f : 260.f;
                const int gap = lane == 0 ? 680 : 455;
                const auto drag = event(start, static_cast<float>(gap), y);
                view->mouseDown(event(start, start, y));
                view->mouseDrag(drag);
                const auto image = view->createComponentSnapshot(view->getLocalBounds());
                expect(image.getPixelAt(gap, static_cast<int>(y)) ==
                       (style == PluginEditor::Theme::classic ? RackLook::cyan : juce::Colour(0xff99f5cc)));
                expect(rack.items().front().key == a);
                view->mouseUp(drag);
                auto rows = rack.items();
                expect(rows[0].key == b && rows[1].key == a && rows[2].key == c);

                view->mouseDown(event(start, start, y));
                view->mouseDrag(drag);
                view->mouseUp(event(start, 600, lane == 1 ? 255.f : 80.f + (lane == 0 ? 300.f : 0.f)));
                expect(rack.items().front().key == b);

                const float last = lane == 0 ? 800.f : 520.f;
                view->mouseDown(event(last, last, y));
                view->mouseDrag(event(last, 205, y));
                view->mouseUp(event(last, 205, y));
                rows = rack.items();
                expect(rows[0].key == c && rows[1].key == b && rows[2].key == a);
            }
    }

    void rackScrolling()
    {
        beginTest("Overflow shows both arrows and allows scrolling back to the last block");
        for (auto style : { PluginEditor::Theme::classic, PluginEditor::Theme::minimalistic })
        {
            PluginProcessor processor;
            processor.prepareToPlay(48000, 64);
            for (int i = 0; i < 11; ++i)
                processor.rack.add(Rack::Type::eq);
            PluginEditor editor(processor, style);
            auto* view = editor.getChildComponent(0);
            const auto findButton = [view](const juce::String& label) -> juce::TextButton*
            {
                for (auto* child : view->getChildren())
                    if (auto* button = dynamic_cast<juce::TextButton*>(child);
                        button && button->isVisible() && button->getButtonText() == label)
                        return button;
                return nullptr;
            };
            auto* left = findButton("<");
            auto* right = findButton(">");
            auto* remove = findButton("Remove");
            expect(left && right && remove);
            if (!left || !right || !remove)
                continue;
            expect(left->isVisible() && right->isVisible() && left->isEnabled() && !right->isEnabled());
            left->onClick();
            expect(left->isVisible() && right->isVisible() && !left->isEnabled() && right->isEnabled());
            expect(view->getComponentAt(right->getBounds().getCentre()) == right);
            right->onClick();
            expect(left->isEnabled() && !right->isEnabled());
            remove->onClick();
            expect(!left->isVisible() && !right->isVisible());
        }
    }

    void stereoScrolling()
    {
        beginTest("Stereo lanes scroll independently after ten blocks");
        PluginProcessor processor;
        processor.parameters.getParameter("monoInput")->setValueNotifyingHost(0);
        processor.prepareToPlay(48000, 64);
        for (int i = 0; i < 11; ++i)
        {
            processor.rack.add(Rack::Type::eq);
            processor.rackB.add(Rack::Type::eq);
        }
        PluginEditor editor(processor, PluginEditor::Theme::classic);
        auto* view = editor.getChildComponent(0);
        const auto find = [view](const char* buttonName) -> juce::TextButton*
        {
            for (auto* child : view->getChildren())
                if (child->getName() == buttonName && child->isVisible())
                    return dynamic_cast<juce::TextButton*>(child);
            return nullptr;
        };
        auto* a = find("Scroll A left");
        auto* b = find("Scroll B left");
        auto* rightA = find("Scroll A right");
        auto* rightB = find("Scroll B right");
        expect(a && b && rightA && rightB);
        if (!a || !b || !rightA || !rightB)
            return;
        for (auto* button : { a, b, rightA, rightB })
            expect(view->getComponentAt(button->getBounds().getCentre()) == button);
        if (a->isEnabled()) a->onClick();
        if (b->isEnabled()) b->onClick();
        expect(rightA->isEnabled() && rightB->isEnabled());
        rightB->onClick();
        expect(!a->isEnabled() && b->isEnabled() && rightA->isEnabled() && !rightB->isEnabled());
        rightA->onClick();
        expect(a->isEnabled() && b->isEnabled());
    }

    void emptyMonoRack()
    {
        beginTest("Removing the last mono block leaves no clickable NAM or IR placeholders");
        for (auto style : { PluginEditor::Theme::classic, PluginEditor::Theme::minimalistic })
        {
            PluginProcessor processor;
            expect(processor.parameters.getParameter("monoInput")->getValue() == 1.0f);
            processor.prepareToPlay(48000, 64);
            for (auto type : { Rack::Type::overdrive, Rack::Type::nam, Rack::Type::ir })
                processor.rack.add(type);
            PluginEditor editor(processor, style);
            auto* view = editor.getChildComponent(0);
            for (auto* child : view->getChildren())
                if (auto* button = dynamic_cast<juce::TextButton*>(child);
                    button && button->getButtonText() == "Remove")
                    for (int i = 0; i < 3; ++i)
                        button->onClick();
            expect(processor.rack.items().empty());
            for (float x : { 405.0f, 715.0f })
            {
                const juce::Point<float> pos { x, 174.0f };
                const juce::MouseEvent click(juce::Desktop::getInstance().getMainMouseSource(),
                    pos, juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, view, view, {}, pos, {}, 1, false);
                view->mouseDown(click);
                view->mouseUp(click);
                expect(processor.rack.items().empty());
            }
        }
    }

    void routeChanges()
    {
        beginTest("Lane B does not replay frozen echoes after switching to mono and back");
        for (auto type : { Rack::Type::delay, Rack::Type::reverb })
        {
            PluginProcessor processor;
            auto* mode = processor.parameters.getParameter("monoInput");
            mode->setValueNotifyingHost(0);
            processor.rackB.add(type);
            processor.prepareToPlay(48000, 256);
            Buffer audio(2, 256);
            juce::MidiBuffer midi;
            audio.clear();
            audio.setSample(1, 0, 1);
            processor.processBlock(audio, midi);
            mode->setValueNotifyingHost(1);
            for (int i = 0; i < 80; ++i)
            {
                audio.clear();
                processor.processBlock(audio, midi);
            }
            mode->setValueNotifyingHost(0);
            float peak = 0;
            for (int i = 0; i < 80; ++i)
            {
                audio.clear();
                processor.processBlock(audio, midi);
                peak = std::max(peak, audio.getMagnitude(1, 0, 256));
            }
            expect(peak == 0);
        }

        beginTest("Pending rack edits cannot expose a partial stereo preset");
        PluginProcessor processor;
        processor.prepareToPlay(48000, 64);
        auto preset = Presets::capture(processor);
        preset.setProperty("monoInput", 0, nullptr);
        preset.setProperty("muteA", 1, nullptr);
        processor.rack.add(Rack::Type::eq); // Unacknowledged on lane A.
        expect(Presets::recall(processor, preset).wasOk());
        Buffer audio(2, 64);
        juce::MidiBuffer midi;
        bool ready = false;
        for (int i = 0; i < 250 && !ready; ++i)
        {
            fill(audio, 0.25f);
            audio.applyGain(1, 0, 64, -0.5f);
            processor.processBlock(audio, midi);
            expect(audio.getMagnitude(0, 0, 64) == 0 && audio.getSample(1, 63) <= 0);
            ready = audio.getSample(1, 63) == -0.125f;
            juce::Thread::sleep(1);
        }
        expect(ready);
    }

    void dualRouting()
    {
        beginTest("Dual routing, mono feed, isolation, pan and inactive lane");
        PluginProcessor processor;
        const auto set = [&](const char* id, float value)
        {
            auto* p = processor.parameters.getParameter(id);
            p->setValueNotifyingHost(p->convertTo0to1(value));
        };
        set("gateEnabled", 0);
        set("monoInput", 0);
        Buffer audio(2, 513);
        juce::MidiBuffer midi;
        const auto run = [&]
        {
            fill(audio, 0.25f);
            audio.applyGain(1, 0, 513, -0.5f);
            processor.processBlock(audio, midi);
        };
        processor.prepareToPlay(48000, 64);
        run();
        expect(audio.getSample(0, 0) == 0.25f && audio.getSample(1, 512) == -0.125f);
        set("gainB", -6);
        run();
        expectWithinAbsoluteError(audio.getSample(1, 512), -0.125f * juce::Decibels::decibelsToGain(-6.0f), 0.00001f);
        set("muteB", 1);
        set("panA", 100);
        run();
        expect(audio.getSample(0, 512) == 0 && audio.getSample(1, 512) == 0.25f);
        set("muteB", 0);
        set("panA", -100);
        set("gainB", 0);
        processor.rackB.add(Rack::Type::overdrive);
        set("bypassB", 1);
        run();
        const int delay = processor.engine.activeLatency();
        expect(delay > 0 && delay < 513);
        expect(audio.getSample(0, 512) == 0.25f && audio.getSample(1, 512) == -0.125f);
        processor.reset();
        audio.clear();
        audio.setSample(0, 0, 1);
        audio.setSample(1, 0, 1);
        processor.processBlock(audio, midi);
        for (int n = 0; n < 513; ++n)
            for (int ch = 0; ch < 2; ++ch)
                expectWithinAbsoluteError(audio.getSample(ch, n), n == delay ? 1.0f : 0.0f, 0.00001f);

        beginTest("Dual state, summed lane delays and switching back to single");
        processor.rack.add(Rack::Type::compressor);
        processor.rackB.add(Rack::Type::distortion);
        juce::MemoryBlock saved;
        processor.getStateInformation(saved);
        PluginProcessor restored;
        restored.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        restored.prepareToPlay(48000, 37);
        expect(restored.rack.items().size() == 1 && restored.rackB.items().size() == 2);
        expect(restored.getLatencySamples() == 2 * delay);
        expect(restored.parameters.getRawParameterValue("bypassB")->load() == 1);
        set("monoInput", 1);
        run();
        run();
        expect(processor.engine.activeLatency() == 0);
        expect(audio.getSample(0, 512) == audio.getSample(1, 512));
        expect(processor.rackB.items().size() == 2);

        beginTest("Copy A to B with independent controls and unique block IDs");
        expect(processor.copyLaneAToB());
        const auto upper = processor.rack.items().front();
        const auto lower = processor.rackB.items().front();
        expect(lower.key != upper.key && lower.compressor != upper.compressor);
        lower.compressor->sensitivity = 8;
        expect(upper.compressor->sensitivity == 5);

        beginTest("Missing capture in B leaves A audible, including after recall");
        PluginProcessor missing;
        missing.parameters.getParameter("monoInput")->setValueNotifyingHost(0);
        const auto file = juce::File::getCurrentWorkingDirectory().getChildFile("missing-dual.nam");
        const auto id = missing.rackB.add(Rack::Type::nam);
        missing.rackB.load(id, file);
        missing.getStateInformation(saved);
        missing.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        missing.prepareToPlay(48000, 64);
        fill(audio, 0.125f);
        missing.processBlock(audio, midi);
        expect(missing.engine.laneRestoring(true));
        expect(audio.getSample(0, 512) == 0.125f && audio.getSample(1, 512) == 0);
        missing.parameters.getParameter("bypassB")->setValueNotifyingHost(1);
        fill(audio, 0.125f);
        missing.processBlock(audio, midi);
        expect(audio.getSample(1, 512) == 0.125f);

        beginTest("Legacy mono and stereo routing migration");
        auto legacy = processor.parameters.copyState();
        legacy.setProperty("version", 2, nullptr);
        legacy.appendChild(processor.rack.save(), nullptr);
        for (auto* param : { "gainA", "gainB", "panA", "panB", "bypassA", "bypassB", "muteA", "muteB" })
            legacy.removeChild(legacy.getChildWithProperty("id", param), nullptr);
        juce::AudioProcessor::copyXmlToBinary(*legacy.createXml(), saved);
        restored.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        expect(restored.parameters.getRawParameterValue("monoInput")->load() == 1);
        expect(restored.rackB.items().empty() && restored.rack.items().size() == 1);
        legacy.getChildWithProperty("id", "monoInput").setProperty("value", 0.0f, nullptr);
        juce::AudioProcessor::copyXmlToBinary(*legacy.createXml(), saved);
        restored.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        expect(restored.rackB.items().size() == 1 && restored.rackB.items()[0].key != restored.rack.items()[0].key);
    }

    void pedals()
    {
        beginTest("Drive pedals, independent channels and latency-aligned bypass");
        OverdriveBlock overdrive;
        DistortionBlock distortion;
        BluesOverdriveBlock blues;
        TransparentOverdriveBlock transparent;
        HighGainDistortionBlock highGain;
        MetalDistortionBlock metal;
        const std::array<std::reference_wrapper<DriveBlock>, 6> driveBlocks {
            overdrive, distortion, blues, transparent, highGain, metal
        };
        for (DriveBlock& block : driveBlocks)
        {
            for (const auto rate : { 44100.0, 48000.0, 88200.0, 96000.0 })
            {
                for (const unsigned channels : { 1u, 2u })
                {
                    block.setBypassed(false);
                    block.prepare({ rate, 257, channels });
                    const auto delay = block.latencySamples();
                    expect(delay > 0 && delay < 128);
                    for (int frames : { 1, 17, 64, 257 })
                    {
                        Buffer data(static_cast<int>(channels), frames);
                        data.clear();
                        for (int n = 0; n < frames; ++n)
                            data.setSample(0, n, 0.4f * std::sin(0.13f * n));
                        block.process(ProcessingBlock::Audio(data));
                        if (channels == 2)
                            expect(data.getMagnitude(1, 0, frames) == 0);
                        if (frames == 257)
                            expect(data.getMagnitude(0, 0, frames) > 0.05f);
                        for (int n = 0; n < frames; ++n)
                            expect(std::isfinite(data.getSample(0, n)));
                    }
                    block.setBypassed(true);
                    Buffer impulse(static_cast<int>(channels), 257);
                    for (int i = 0; i < 24; ++i)
                    {
                        impulse.clear();
                        block.process(ProcessingBlock::Audio(impulse));
                    }
                    impulse.clear();
                    impulse.setSample(0, 0, 1);
                    block.process(ProcessingBlock::Audio(impulse));
                    for (int n = 0; n < 257; ++n)
                        expectWithinAbsoluteError(impulse.getSample(0, n), n == delay ? 1.0f : 0.0f, 0.00001f);
                    block.setBypassed(false);
                    for (int i = 0; i < 24; ++i)
                    {
                        fill(impulse, 0.125f);
                        block.process(ProcessingBlock::Audio(impulse));
                    }
                    expect(std::isfinite(impulse.getSample(0, 256)) && impulse.getSample(0, 256) != 0.125f);
                }
            }
        }
        beginTest("Drive, tone and level response");
        for (DriveBlock& block : driveBlocks)
        {
            block.setBypassed(false);
            block.prepare({ 48000, 512, 1 });
            const auto response = [&](float drive, float tone, float db)
            {
                block.controls->drive = drive;
                block.controls->tone = tone;
                block.controls->levelDb = db;
                block.reset();
                Buffer audio(1, 512);
                for (int n = 0; n < 512; ++n)
                    audio.setSample(0, n, 0.1f * std::sin(juce::MathConstants<float>::halfPi * n));
                block.process(ProcessingBlock::Audio(audio));
                return audio.getRMSLevel(0, 256, 256);
            };
            const float loud = response(100, 100, 0);
            auto copy = block.duplicate();
            expect(copy->getTypeId() == block.getTypeId());
            expect(copy->getInstanceId() != block.getInstanceId());
            expect(loud > response(0, 100, 0), juce::String(block.getDisplayName().data()));
            if (&block == &overdrive)
                expectWithinAbsoluteError(response(100, 100, -60), loud * 0.001f, 0.000001f);
            else
                expect(response(100, 50, -60) == 0.0f);
            if (&block == &distortion)
                expectWithinAbsoluteError(response(100, 0, 0), loud, 0.000001f);
            else if (&block == &highGain)
            {
                const auto bright = response(100, 0, 0);
                expect(bright > 2 * loud, "Filter open " + juce::String(bright) + " closed " + juce::String(loud));
            }
            else if (&block != &metal)
                expect(loud > 2 * response(100, 0, 0));
            expectWithinAbsoluteError(response(100, 100, -6), loud * juce::Decibels::decibelsToGain(-6.0f), 0.0001f);
        }
        beginTest("Metal EQ sweeps the centre frequency and provides independent boost and cut");
        metal.prepare({ 48000, 4096, 1 });
        const auto measure = [&](float hz)
        {
            metal.reset();
            Buffer signal(1, 4096);
            for (int n = 0; n < 4096; ++n)
                signal.setSample(0, n, 0.001f * std::sin(juce::MathConstants<float>::twoPi * hz * n / 48000));
            metal.process(ProcessingBlock::Audio(signal));
            return signal.getRMSLevel(0, 2048, 2048);
        };
        auto& m = *metal.controls;
        m.drive = 0;
        m.levelDb = 0;
        m.tone = 50;
        const auto flat = measure(1000);
        m.middle = 100;
        expectWithinAbsoluteError(juce::Decibels::gainToDecibels(measure(1000) / flat), 15.f, 0.2f);
        m.midFrequency = 0;
        expect(measure(1000) < flat * 2);
        m.midFrequency = 50;
        m.middle = 0;
        expectWithinAbsoluteError(juce::Decibels::gainToDecibels(measure(1000) / flat), -15.f, 0.2f);
        m.middle = 50;
        const auto bass = measure(60), top = measure(10000);
        m.tone = 100;
        expect(measure(60) > bass * 3);
        m.tone = 50;
        m.high = 100;
        expect(measure(10000) > top * 3);

        beginTest("Pedal rack ordering, independent controls, persistence and latency");
        PluginProcessor processor;
        auto& rack = processor.rack;
        rack.add(Rack::Type::distortion);
        auto legacyDistortion = rack.save();
        legacyDistortion.getChild(0).setProperty("drive", 68, nullptr);
        legacyDistortion.getChild(0).setProperty("tone", 21, nullptr);
        legacyDistortion.getChild(0).setProperty("level", -4, nullptr);
        expect(rack.restore(legacyDistortion));
        const auto migrated = rack.save().getChild(0);
        expect(!migrated.hasProperty("tone") && static_cast<float>(migrated["drive"]) == 68
               && static_cast<float>(migrated["level"]) == -4);
        const auto key = rack.add(Rack::Type::overdrive, true);
        auto od = rack.items().front().pedal;
        od->drive = 78;
        od->tone = 25;
        od->levelDb = -6;
        const auto copy = rack.duplicate(key);
        od->drive = 12;
        expect(rack.bypass(copy, true));
        expect(rack.move(copy, 1));
        expect(rack.restore(rack.save()));
        const auto rows = rack.items();
        expect(rows.size() == 3 && rows[0].pedal->drive == 12 && rows[1].type == Rack::Type::distortion
               && rows[2].bypass && rows[2].pedal->drive == 78 && rows[2].pedal->tone == 25
               && rows[2].pedal->levelDb == -6);
        expect(!rack.load(key, juce::File::getCurrentWorkingDirectory().getChildFile("lstm.nam")));
        processor.prepareToPlay(48000, 64);
        OverdriveBlock reference;
        reference.prepare({ 48000, 64, 2 });
        expect(processor.getLatencySamples() == 3 * reference.latencySamples());
        Buffer data(2, 513);
        fill(data, 0.1f);
        juce::MidiBuffer midi;
        processor.processBlock(data, midi);
        expect(data.getMagnitude(0, 0, 513) > 0);
        expect(rack.remove(copy));
    }

    void dynamics()
    {
        beginTest("Output clip holds a single full-scale hit across quiet buffers in both themes");
        {
            PluginProcessor processor;
            processor.parameters.getParameter("monoInput")->setValueNotifyingHost(0);
            processor.parameters.getParameter("gateEnabled")->setValueNotifyingHost(0);
            processor.prepareToPlay(48000, 64);
            Buffer audio(2, 128);
            audio.clear();
            audio.setSample(0, 0, 0.999f);
            audio.setSample(1, 0, -1.25f);
            processor.engine.process(audio);
            expect(audio.getSample(1, 0) == -1.25f);
            for (int i = 0; i < 30; ++i)
            {
                audio.clear();
                processor.engine.process(audio);
            }
            expect(!processor.engine.outputClipped(0) && processor.engine.outputClipped(1));
            expect(processor.engine.outputPeak(1) == 0);
            for (auto style : { PluginEditor::Theme::classic, PluginEditor::Theme::minimalistic })
            {
                PluginEditor editor(processor, style);
                auto* view = editor.getChildComponent(0);
                const auto image = view->createComponentSnapshot(view->getLocalBounds());
                expect(image.getPixelAt(1022, 90) == juce::Colour(0xffd43339));
            }
            audio.setSample(0, 127, 1.f);
            processor.engine.process(audio);
            expect(processor.engine.outputClipped(0) && processor.engine.outputClipped(1));
            processor.engine.reset();
            expect(!processor.engine.outputClipped(0) && !processor.engine.outputClipped(1));
        }

        beginTest("Gain accuracy, no limiter, peak measurements and ramps");
        Fixture f;
        Buffer b(2, 1200);
        for (float db : { -24.0f, 6.0f, 24.0f })
        {
            f.input = db;
            f.output = 0;
            f.engine.prepare({ 48000, 64, 2 });
            fill(b, 1);
            b.setSample(1, 0, -2);
            f.engine.process(b);
            const float gain = std::pow(10.0f, db / 20);
            expectWithinAbsoluteError(f.engine.inputPeak(0), gain, 0.00001f);
            expectWithinAbsoluteError(f.engine.outputPeak(1), 2 * gain, 0.00001f);
        }
        f.input = 0;
        f.engine.reset();
        for (float db : { -60.0f, -3.0f, 12.0f })
        {
            f.output = db;
            fill(b, 1);
            f.engine.process(b);
            expectWithinAbsoluteError(b.getSample(0, 1199), std::pow(10.0f, db / 20), 0.00001f);
            expect(b.getSample(0, 0) != b.getSample(0, 500));
            expect(b.getSample(0, 960) == b.getSample(0, 1199));
        }
        f.output = 0;
        f.engine.reset();
        f.input = -12;
        fill(b, 1);
        f.engine.process(b);
        expect(b.getSample(0, 0) > 0.99f && b.getSample(0, 500) < 0.7f);

        beginTest("Gate attack, linked detection, hysteresis, release and disable");
        f.input = 0;
        f.enabled = 1;
        f.engine.reset();
        fill(b, 0.075f);
        f.engine.process(b);
        expect(b.getMagnitude(0, 1200) == 0);
        fill(b, 0.01f);
        std::fill_n(b.getWritePointer(1), 1200, 0.2f);
        f.engine.process(b);
        expect(b.getSample(0, 0) > 0 && b.getSample(0, 0) < 0.001f);
        expectWithinAbsoluteError(b.getSample(1, 48), b.getSample(0, 48) * 20, 0.00001f);
        expect(b.getSample(0, 100) == 0.01f);
        fill(b, 0.075f);
        f.engine.process(b);
        expect(b.getSample(0, 1199) == 0.075f);
        fill(b, 0.01f);
        f.engine.process(b);
        expect(b.getSample(0, 300) > 0 && b.getSample(0, 300) < 0.01f);
        expect(b.getSample(0, 1199) == 0);
        f.enabled = 0;
        fill(b, 0.01f);
        f.engine.process(b);
        expect(b.getSample(0, 0) < 0.001f && b.getSample(0, 1199) == 0.01f);
    }

    void editing()
    {
        beginTest("Publication, order, bypass, removal, independent duplicate histories");
        Fixture f;
        auto& chain = f.engine.chain();
        Id a {}, b {}, c {};
        expect(chain.add(std::make_unique<TestBlock>(2.0f, 0.0f), a) == Result::ok);
        f.engine.prepare({ 48000, 32, 1 });
        Buffer audio(1, 32);
        const auto run = [&]
        {
            fill(audio, 1);
            f.engine.process(audio);
            return audio.getSample(0, 0);
        };
        expect(chain.add(std::make_unique<TestBlock>(1.0f, 1.0f), b) == Result::ok);
        expect(chain.move(b, 0) == Result::busy);
        expect(run() == 3);
        expect(chain.move(b, 0) == Result::ok);
        expect(run() == 4);
        expect(chain.setBypassed(a, true) && run() == 2);
        expect(chain.remove(a) == Result::ok && run() == 2);
        expect(chain.remove(b) == Result::ok && run() == 1);
        expect(chain.add(std::make_unique<TestBlock>(1.0f, 2.0f, true), a) == Result::ok);
        expect(run() == 4);
        expect(chain.duplicate(a, b) == Result::ok && a != b);
        expect(run() == 8);
        expect(chain.setBypassed(a, true) && run() == 5);
        expect(chain.move(b, 0) == Result::ok && run() == 6);
        expect(chain.remove(a) == Result::ok);
        f.engine.stop();
        for (size_t i = 1; i < SignalChain::capacity; ++i)
            expect(chain.duplicate(b, c) == Result::ok);
        expect(chain.duplicate(b, c) == Result::full);
        f.engine.prepare({ 96000, 32, 1 });
        expect(run() == 49);
        f.engine.reset();
        expect(run() == 49);
    }

    void concurrentEdits()
    {
        beginTest("Concurrent edits, bounded chunks and control-thread retirement");
        Audit audit;
        Fixture f;
        auto& chain = f.engine.chain();
        f.engine.prepare({ 44100, 16, 1 });
        Buffer audio(1, 65);
        std::atomic<bool> failed { false };
        std::jthread consumer([&](std::stop_token token)
        {
            while (!token.stop_requested())
            {
                fill(audio, 1);
                f.engine.process(audio);
                const float first = audio.getSample(0, 0);
                if ((first != 1 && first != 2) || audio.getSample(0, 64) != first)
                    failed = true;
            }
        });
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        const auto wait = [&]
        {
            while (!chain.collectRetired())
            {
                if (std::chrono::steady_clock::now() > deadline)
                    return false;
                std::this_thread::yield();
            }
            return true;
        };
        for (int i = 0; i < 1000; ++i)
        {
            Id id {};
            if (chain.add(std::make_unique<TestBlock>(2.0f, 0.0f, false, &audit), id) != Result::ok
                || !wait() || chain.remove(id) != Result::ok || !wait())
            {
                failed = true;
                break;
            }
        }
        consumer.request_stop();
        consumer.join();
        expect(!failed && audit.destroyed == 1000 && audit.wrongThread == 0);
    }

    void calibration()
    {
        beginTest("NAM capture references, correction direction, bypass and resampling");
        auto enabled = std::make_shared<std::atomic<bool>>(true);
        std::atomic<float> input { 14.3f };
        auto mode = std::make_shared<NamOutputControl>(NamOutput::calibrated);
        NamBlock calibrated("lstm.nam", false, { enabled, &input, mode });
        NamBlock raw("lstm.nam");
        const auto refs = calibrated.levels();
        expectWithinAbsoluteError(refs.input.value_or(0), 18.3f, 0.001f);
        expectWithinAbsoluteError(refs.output.value_or(0), 12.3f, 0.001f);
        expect(NamLevels{}.inputTrim(12) == 0 && NamLevels{}.outputTrim(12) == 0);
        const auto fixture = juce::File::getCurrentWorkingDirectory().getChildFile("lstm.nam").loadFileAsString();
        for (int mask = 0; mask < 3; ++mask)
        {
            auto json = juce::JSON::parse(fixture);
            auto* metadata = json["metadata"].getDynamicObject();
            if (!metadata)
            {
                expect(false, "Missing test fixture metadata");
                return;
            }
            if (!(mask & 1)) metadata->removeProperty("input_level_dbu");
            if (!(mask & 2)) metadata->removeProperty("output_level_dbu");
            juce::TemporaryFile temp(".nam");
            expect(temp.getFile().replaceWithText(juce::JSON::toString(json)));
            NamBlock partial(std::filesystem::path(temp.getFile().getFullPathName().toWideCharPointer()));
            const auto levels = partial.levels();
            expectWithinAbsoluteError(levels.inputTrim(14.3f), mask & 1 ? -4.0f : 0.0f, 0.001f);
            expectWithinAbsoluteError(levels.outputTrim(14.3f), mask & 2 ? -2.0f : 0.0f, 0.001f);
        }
        expect(refs.inputTrim(-30) == -24 && refs.outputTrim(-30) == 24);
        expectWithinAbsoluteError(refs.loudness.value_or(0), -37.84069f, 0.001f);
        expect(NamLevels{}.outputTrim(12, NamOutput::normalized) == 0);
        expectWithinAbsoluteError(refs.outputTrim(12, NamOutput::normalized), 19.84069f, 0.001f);
        expect(refs.outputTrim(12, NamOutput::raw) == 0);
        for (double rate : { 48000.0, 44100.0 })
        {
            calibrated.prepare({ rate, 128, 2 });
            raw.prepare({ rate, 128, 2 });
            Buffer a(2, 128), b(2, 128);
            for (int k = 0; k < 10; ++k)
            {
                fill(a, 0.125f);
                fill(b, 0.125f * juce::Decibels::decibelsToGain(-4.0f));
                calibrated.process(ProcessingBlock::Audio(a));
                raw.process(ProcessingBlock::Audio(b));
                for (int ch = 0; ch < 2; ++ch)
                    for (int n = 0; n < 128; ++n)
                        expectWithinAbsoluteError(a.getSample(ch, n),
                            b.getSample(ch, n) * juce::Decibels::decibelsToGain(-2.0f), 0.00001f);
            }
            calibrated.setBypassed(true);
            for (int i = 0; i < 10; ++i)
            {
                fill(a, 0.125f);
                calibrated.process(ProcessingBlock::Audio(a));
            }
            expect(a.getSample(0, 127) == 0.125f);
            const int latency = calibrated.latencySamples();
            for (int i = 0; i < 4; ++i)
            {
                a.clear();
                calibrated.process(ProcessingBlock::Audio(a));
            }
            a.clear();
            a.setSample(0, 0, 1.f);
            for (int offset = 0; offset <= latency + 128; offset += 128)
            {
                calibrated.process(ProcessingBlock::Audio(a));
                for (int n = 0; n < 128; ++n)
                {
                    expect(a.getSample(0, n) == (offset + n == latency ? 1.f : 0.f));
                    expect(a.getSample(1, n) == 0.f);
                }
                a.clear();
            }
            calibrated.setBypassed(false);
            for (int i = 0; i < 12; ++i)
            {
                fill(a, 0.125f);
                calibrated.process(ProcessingBlock::Audio(a));
            }
            expect(std::isfinite(a.getSample(0, 127)) && a.getSample(0, 127) != 0.125f);
        }

        beginTest("NAM output modes change independently of input calibration");
        enabled->store(false);
        calibrated.prepare({ 48000, 128, 2 });
        raw.prepare({ 48000, 128, 2 });
        for (auto selection : { NamOutput::calibrated, NamOutput::normalized, NamOutput::raw })
        {
            mode->store(selection);
            Buffer a(2, 128), b(2, 128);
            for (int i = 0; i < 10; ++i)
            {
                fill(a, 0.125f);
                fill(b, 0.125f);
                calibrated.process(ProcessingBlock::Audio(a));
                raw.process(ProcessingBlock::Audio(b));
            }
            const auto trim = selection == NamOutput::raw ? 0.f : selection == NamOutput::calibrated ? -2.f : 19.84069f;
            expectWithinAbsoluteError(a.getRMSLevel(0, 0, 128) / b.getRMSLevel(0, 0, 128),
                                      juce::Decibels::decibelsToGain(trim), 0.001f);
        }

        beginTest("NAM output modes are independent per block and survive rack recall");
        PluginProcessor processor;
        auto& rack = processor.rack;
        const auto key = rack.add(Rack::Type::nam, false, Rack::NamStyle::pedal);
        processor.rackB.add(Rack::Type::nam);
        expect(processor.rackB.items().front().namStyle == Rack::NamStyle::amp);
        auto tone = rack.items().front().namEQ;
        expect(tone->enabled && tone->knobs[1] == 5);
        expect(processor.rackB.items().front().namEQ->enabled.load());
        processor.rackB.items().front().namEQ->enabled = false;
        tone->knobs[1] = 7.5f;
        auto control = rack.items().front().outputMode;
        expect(control->load() == NamOutput::raw);
        control->store(NamOutput::normalized);
        auto inputCalibration = rack.items().front().inputCalibration;
        expect(!inputCalibration->load());
        inputCalibration->store(true);
        rack.duplicate(key);
        expect(rack.items().back().inputCalibration->load());
        expect(rack.items().back().namStyle == Rack::NamStyle::pedal);
        tone->knobs[1] = 3.f;
        expect(rack.items().back().namEQ->knobs[1] == 7.5f);
        rack.items().back().inputCalibration->store(false);
        expect(inputCalibration->load());
        expect(rack.items().back().outputMode->load() == NamOutput::normalized);
        control->store(NamOutput::calibrated);
        expect(!Presets::capture(processor).hasProperty("namCalibration"));
        juce::TemporaryFile presetFile(".prpreset");
        expect(Presets::write(presetFile.getFile(), Presets::capture(processor)).wasOk());
        const auto preset = Presets::read(presetFile.getFile());
        control->store(NamOutput::raw);
        inputCalibration->store(false);
        auto* reference = processor.parameters.getParameter("interfaceInput");
        reference->setValueNotifyingHost(reference->convertTo0to1(16));
        expect(Presets::recall(processor, preset).wasOk());
        expect(rack.items().front().inputCalibration->load());
        expect(rack.items().front().namStyle == Rack::NamStyle::pedal);
        expect(rack.items().front().namEQ->enabled && rack.items().front().namEQ->knobs[1] == 3.f);
        expect(rack.items().back().namEQ->knobs[1] == 7.5f);
        expect(processor.rackB.items().front().namStyle == Rack::NamStyle::amp);
        expect(!rack.items().back().inputCalibration->load());
        expect(!processor.rackB.items().front().namEQ->enabled);
        juce::MemoryBlock session;
        processor.getStateInformation(session);
        PluginProcessor restored;
        restored.setStateInformation(session.getData(), static_cast<int>(session.getSize()));
        expect(restored.rack.items().front().inputCalibration->load());
        expect(!restored.rack.items().back().inputCalibration->load());
        expect(restored.rack.items().back().namStyle == Rack::NamStyle::pedal);
        expect(restored.rack.items().front().namEQ->enabled && restored.rack.items().front().namEQ->knobs[1] == 3.f);
        expect(restored.rackB.items().front().namStyle == Rack::NamStyle::amp);
        expect(!restored.rackB.items().front().namEQ->enabled);
        expectWithinAbsoluteError(processor.parameters.getRawParameterValue("interfaceInput")->load(), 16.f, 0.001f);
        expect(rack.items().front().outputMode->load() == NamOutput::calibrated);
        expect(rack.items().back().outputMode->load() == NamOutput::normalized);
        beginTest("Old host sessions migrate input calibration without overriding output modes");
        auto oldState = processor.parameters.copyState();
        oldState.setProperty("version", 3, nullptr);
        oldState.appendChild(juce::ValueTree("PARAM", { { "id", "namCalibration" }, { "value", 1.f } }), nullptr);
        auto chain = rack.save();
        for (auto node : chain)
            node.removeProperty("inputCalibration", nullptr);
        oldState.appendChild(chain, nullptr);
        oldState.getOrCreateChildWithName("LaneB", nullptr).appendChild(processor.rackB.save(), nullptr);
        juce::AudioProcessor::copyXmlToBinary(*oldState.createXml(), session);
        restored.setStateInformation(session.getData(), static_cast<int>(session.getSize()));
        expect(restored.rack.items().back().inputCalibration->load());
        expect(restored.rack.items().back().outputMode->load() == NamOutput::normalized);

        auto legacy = preset.createCopy();
        legacy.setProperty("namCalibration", 1, nullptr);
        for (auto node : legacy.getChild(0))
        {
            node.removeProperty("eqEnabled", nullptr);
            for (auto keyName : NamEQControls::keys)
                node.removeProperty(keyName, nullptr);
            node.removeProperty("inputCalibration", nullptr);
            node.removeProperty("outputMode", nullptr);
        }
        expect(Presets::recall(processor, legacy).wasOk());
        expect(rack.items().front().inputCalibration->load() && rack.items().back().inputCalibration->load());
        expect(!rack.items().front().namEQ->enabled && rack.items().front().namEQ->knobs[1] == 5.f);
        expect(rack.items().back().outputMode->load() == NamOutput::calibrated);
        auto invalid = preset.createCopy();
        invalid.getChild(0).getChild(0).setProperty("outputMode", 9, nullptr);
        expect(Presets::recall(processor, invalid).failed());
    }

    void models()
    {
        beginTest("Native NAM stereo, bypass, replacement, rate changes and removal");
        const auto directory = juce::File::getCurrentWorkingDirectory();
        PluginProcessor processor;
        processor.parameters.getParameter("monoInput")->setValueNotifyingHost(0);
        processor.prepareToPlay(48000, 64);
        Buffer audio(2, 129);
        juce::MidiBuffer midi;
        const auto run = [&]
        {
            fill(audio, 0.125f);
            audio.clear(1, 0, 129);
            processor.processBlock(audio, midi);
        };
        auto& rack = processor.rack;
        const auto key = rack.add(Rack::Type::nam);
        const auto load = [&](const char* filename)
        {
            expect(rack.load(key, directory.getChildFile(filename)));
            for (int i = 0; i < 5000 && rack.items()[0].loading; ++i)
                juce::Thread::sleep(2);
            const auto item = rack.items()[0];
            expect(!item.loading);
            return item;
        };
        const auto right = processor.rackB.add(Rack::Type::nam);
        expect(processor.rackB.load(right, directory.getChildFile("lstm.nam")));
        for (int i = 0; i < 5000 && processor.rackB.items()[0].loading; ++i)
            juce::Thread::sleep(2);
        expect(load("lstm.nam").status.isEmpty());
        run();
        expect(audio.getSample(0, 128) != 0.125f);
        expect(audio.getSample(0, 128) != audio.getSample(1, 128));
        NamBlock mono("lstm.nam");
        mono.prepare({ 48000, 129, 1 });
        Buffer reference(1, 129);
        reference.clear();
        mono.process(ProcessingBlock::Audio(reference));
        for (int i = 0; i < 129; ++i)
            expectWithinAbsoluteError(audio.getSample(1, i), reference.getSample(0, i), 0.00001f);
        rack.bypass(key, true);
        run();
        expect(audio.getSample(0, 0) != audio.getSample(0, 128));
        for (int i = 0; i < 4; ++i)
            run();
        expect(audio.getSample(0, 128) == 0.125f);
        rack.bypass(key, false);
        expect(load("missing.nam").status.isNotEmpty());
        expect(rack.items()[0].file.getFileName() == "lstm.nam");
        expect(load("lstm.nam").status.isEmpty());
        processor.prepareToPlay(44100, 64);
        run();
        expect(rack.items()[0].status.contains("48000") && processor.getLatencySamples() > 0 && audio.getSample(0, 128) != 0.125f);
        processor.prepareToPlay(48000, 64);
        const auto wave = load("wavenet.nam");
        expect(wave.status.isEmpty() && wave.file.getFileName() == "wavenet.nam", wave.status);
        for (int i = 0; i < 7; ++i)
            run();
        expect(std::isfinite(audio.getSample(0, 128)) && audio.getSample(0, 128) != 0.125f);
        expect(rack.remove(key));
        run();
        expect(audio.getSample(0, 128) == 0.125f && rack.items().empty());
        processor.releaseResources();
    }

    void state()
    {
        beginTest("Host state round trip");
        PluginProcessor source, restored;
        expect(source.getParameters().size() == 18);
        expect(source.parameters.getRawParameterValue("tunerReference")->load() == 440.0f);
        source.prepareToPlay(48000, 64);
        Buffer audio(2, 128);
        juce::MidiBuffer midi;
        fill(audio, 0.125f);
        source.processBlock(audio, midi);
        expect(audio.getSample(0, 0) < 0.125f && audio.getSample(1, 127) == 0.125f);
        beginTest("Stereo and left mono input with a smoothed transition");
        const auto run = [&]
        {
            fill(audio, 0.125f);
            audio.clear(1, 0, 128);
            source.processBlock(audio, midi);
            return audio.getSample(1, 127);
        };
        auto* mono = source.parameters.getParameter("monoInput");
        expect(mono->getDefaultValue() == 1.0f && run() == 0.125f);
        mono->setValueNotifyingHost(0.0f);
        run();
        run();
        expect(run() == 0.0f);
        mono->setValueNotifyingHost(1.0f);
        run();
        run();
        const auto halfway = run();
        expect(halfway > 0 && halfway < 0.125f);
        expect(run() == 0.125f);
        mono->setValueNotifyingHost(0.0f);
        run();
        run();
        expect(run() == 0.0f);
        beginTest("Parameter restore");
        for (auto* p : source.getParameters())
            p->setValueNotifyingHost(p->isBoolean() ? 1.0f : 0.75f);
        juce::MemoryBlock data;
        source.getStateInformation(data);
        restored.setStateInformation(data.getData(), static_cast<int>(data.getSize()));
        for (int i = 0; i < source.getParameters().size(); ++i)
            expectWithinAbsoluteError(source.getParameters()[i]->getValue(),
                                      restored.getParameters()[i]->getValue(), 0.0001f);
        auto* gate = source.parameters.getParameter("gateEnabled");
        gate->setValueNotifyingHost(0.0f);
        source.getStateInformation(data);
        restored.setStateInformation(data.getData(), static_cast<int>(data.getSize()));
        expect(restored.parameters.getParameter("gateEnabled")->getValue() == 0.0f);
        beginTest("Legacy parameter-only state and unsupported versions");
        auto legacy = source.parameters.copyState();
        legacy.removeChild(legacy.getChildWithProperty("id", "monoInput"), nullptr);
        legacy.removeChild(legacy.getChildWithProperty("id", "tunerReference"), nullptr);
        legacy.setProperty("version", 1, nullptr);
        restored.rack.add(Rack::Type::nam);
        juce::AudioProcessor::copyXmlToBinary(*legacy.createXml(), data);
        restored.setStateInformation(data.getData(), static_cast<int>(data.getSize()));
        expect(restored.rack.items().empty());
        expect(restored.parameters.getParameter("namCalibration") == nullptr);
        expect(restored.parameters.getParameter("monoInput")->getValue() == 0.0f);
        expect(restored.parameters.getRawParameterValue("tunerReference")->load() == 440.0f);
        expectWithinAbsoluteError(restored.parameters.getParameter("inputGain")->getValue(),
                                  source.parameters.getParameter("inputGain")->getValue(), 0.0001f);
        const auto key = restored.rack.add(Rack::Type::ir);
        legacy.setProperty("version", 999, nullptr);
        juce::AudioProcessor::copyXmlToBinary(*legacy.createXml(), data);
        restored.setStateInformation(data.getData(), static_cast<int>(data.getSize()));
        expect(restored.rack.items().size() == 1 && restored.rack.items()[0].key == key);
        source.releaseResources();
    }
};
}

int benchmarkRates();
int profilePerformance();
int measureQuality();

int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI juce;
    if (argc == 2 && std::string_view(argv[1]) == "--quality")
        return measureQuality();
    if (argc == 2 && std::string_view(argv[1]) == "--profile")
        return profilePerformance();
    if (argc == 2 && std::string_view(argv[1]) == "--benchmark")
        return benchmarkRates();
    if (argc == 3 && std::string_view(argv[1]) == "--preview")
    {
        PluginProcessor processor;
        processor.prepareToPlay(48000, 64);
        const auto output = juce::File::getCurrentWorkingDirectory().getChildFile(argv[2]);
        if (output.createDirectory().failed())
            return 1;
        processor.parameters.getParameter("monoInput")->setValueNotifyingHost(1);
        for (const auto* panel : { "empty-dual", "input", "tuner", "nam", "nam-pedal", "ir", "od", "dist", "blues", "transparent", "high-gain", "metal", "comp", "eq", "reverb", "fuzz", "chorus", "phaser", "flanger", "delay", "dual" })
        {
            if (std::string_view(panel) == "empty-dual")
                processor.parameters.getParameter("monoInput")->setValueNotifyingHost(0);
            if (std::string_view(panel) == "input")
                processor.parameters.getParameter("monoInput")->setValueNotifyingHost(1);
            if (std::string_view(panel) == "nam")
                processor.rack.add(Rack::Type::nam);
            if (std::string_view(panel) == "nam-pedal")
                processor.rack.add(Rack::Type::nam, false, Rack::NamStyle::pedal);
            if (std::string_view(panel) == "ir")
                processor.rack.add(Rack::Type::ir);
            if (std::string_view(panel) == "od")
                processor.rack.add(Rack::Type::overdrive);
            if (std::string_view(panel) == "dist")
                processor.rack.add(Rack::Type::distortion);
            if (std::string_view(panel) == "blues")
                processor.rack.add(Rack::Type::bluesOverdrive);
            if (std::string_view(panel) == "transparent")
            {
                processor.rack.remove(processor.rack.items().back().key);
                processor.rack.add(Rack::Type::transparentOverdrive);
            }
            if (std::string_view(panel) == "high-gain")
                processor.rack.add(Rack::Type::highGainDistortion);
            if (std::string_view(panel) == "metal")
                processor.rack.add(Rack::Type::metalDistortion);
            if (std::string_view(panel) == "comp")
                processor.rack.add(Rack::Type::compressor);
            if (std::string_view(panel) == "eq")
            {
                processor.rack.add(Rack::Type::eq);
                const auto controls = processor.rack.items().back().eq;
                constexpr std::array values { 4, 2, -3, -6, -2, 4, 6, -2 };
                for (size_t i = 0; i < values.size(); ++i)
                    controls->db[i] = static_cast<float>(values[i]);
            }
            if (std::string_view(panel) == "reverb")
                processor.rack.add(Rack::Type::reverb);
            if (std::string_view(panel) == "fuzz")
                processor.rack.add(Rack::Type::fuzz);
            if (std::string_view(panel) == "chorus")
                processor.rack.add(Rack::Type::chorus);
            if (std::string_view(panel) == "phaser")
                processor.rack.add(Rack::Type::phaser);
            if (std::string_view(panel) == "flanger")
                processor.rack.add(Rack::Type::flanger);
            if (std::string_view(panel) == "delay")
                processor.rack.add(Rack::Type::delay);
            if (std::string_view(panel) == "dual")
            {
                processor.parameters.getParameter("monoInput")->setValueNotifyingHost(0);
                processor.rackB.add(Rack::Type::overdrive);
                processor.rackB.add(Rack::Type::nam);
                processor.rackB.add(Rack::Type::ir);
            }
            juce::AudioBuffer<float> buffer(2, 64);
            juce::MidiBuffer midi;
            fill(buffer, 0.25f);
            processor.processBlock(buffer, midi);
            for (auto style : { PluginEditor::Theme::classic, PluginEditor::Theme::minimalistic })
            {
                PluginEditor editor(processor, style);
                if (std::string_view(panel) == "tuner")
                {
                    for (auto* child : editor.getChildComponent(0)->getChildren())
                        if (auto* button = dynamic_cast<juce::TextButton*>(child);
                            button && button->getButtonText() == "Tuner")
                            button->onClick();
                    for (int i = 0; i < 80; ++i)
                    {
                        for (int n = 0; n < 64; ++n)
                            buffer.setSample(0, n, static_cast<float>(0.1 * std::sin(
                                juce::MathConstants<double>::twoPi * 109 * (64 * i + n) / 48000)));
                        processor.processBlock(buffer, midi);
                    }
                    for (auto* child : editor.getChildComponent(0)->getChildren())
                        if (auto* tuner = dynamic_cast<TunerPanel*>(child))
                        {
                            if (style == PluginEditor::Theme::minimalistic)
                                tuner->reference.setValue(436, juce::sendNotificationSync);
                            tuner->update(48000);
                        }
                }
                const auto suffix = style == PluginEditor::Theme::classic ? ".png" : "-minimal.png";
                auto image = editor.createComponentSnapshot(editor.getLocalBounds());
                auto stream = output.getChildFile(juce::String(panel) + suffix).createOutputStream();
                if (!stream || !stream->setPosition(0) || stream->truncate().failed()
                    || !juce::PNGImageFormat().writeImageToStream(image, *stream))
                    return 2;
            }
        }
        return 0;
    }
    EngineTests tests;
    struct Runner final : juce::UnitTestRunner
    {
        void logMessage(const juce::String& message) override { std::cout << message << std::endl; }
    } runner;
    runner.setAssertOnFailure(false);
    runner.runTestsInCategory("PedalRack");
    int failures = 0;
    for (int i = 0; i < runner.getNumResults(); ++i)
        failures += runner.getResult(i)->failures;
    return failures == 0 && runner.getNumResults() > 0 ? 0 : 1;
}
