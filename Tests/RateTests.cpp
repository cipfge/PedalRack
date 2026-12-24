#include "PluginProcessor.h"
#include "DSP/RateConverter.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <iostream>
#if defined(_MSC_VER) && defined(_DEBUG)
 #include <crtdbg.h>
#endif

namespace
{
constexpr int rates[] { 44100, 48000, 88200, 96000, 176400, 192000 };
constexpr int sizes[] { 16, 32, 64, 128, 256, 512, 1024 };
using Buffer = juce::AudioBuffer<float>;
using Audio = ProcessingBlock::Audio;

struct ModelCase
{
    const char* file;
    const char* label;
    bool lite;
};

constexpr ModelCase models[] {
    { "lstm.nam", "LSTM", false }, { "wavenet.nam", "WaveNet", false },
    { "A2.nam", "A2-Full", false }, { "A2.nam", "A2-Lite", true }
};

}

bool makeCab(const juce::File& file)
{
    Buffer taps(1, 2048);
    taps.clear();
    taps.setSample(0, 0, 0.75f);
    taps.setSample(0, 211, -0.15f);
    taps.setSample(0, 2047, 0.05f);
    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
    if (!stream)
        return false;
    auto writer = juce::WavAudioFormat().createWriterFor(stream,
        juce::AudioFormatWriterOptions().withNumChannels(1).withSampleRate(48000).withBitsPerSample(24));
    return writer && writer->writeFromAudioSampleBuffer(taps, 0, taps.getNumSamples());
}

namespace
{
struct Rig
{
    std::atomic<float> zero { 0 }, attack { 2 }, release { 50 };
    AudioEngine engine { { zero, zero, zero, attack, release, zero }, zero };
    ProcessingBlock::Id id = 0;
    bool addNam(const ModelCase& model)
    {
        auto block = std::make_unique<NamBlock>(model.file, model.lite);
        const auto indicator = block->status();
        return engine.chain().add(std::move(block), id) == SignalChain::Result::ok
            && indicator->load() != NamBlock::Status::failed;
    }
    bool addIR(const juce::File& file)
    {
        auto block = std::make_unique<IRBlock>();
        auto controls = block->controls;
        controls->load(file);
        if (engine.chain().add(std::move(block), id) != SignalChain::Result::ok)
            return false;
        for (int i = 0; i < 2000 && controls->snapshot().loading; ++i)
            juce::Thread::sleep(1);
        return !controls->snapshot().loading && controls->snapshot().error.isEmpty();
    }
};

#if defined(_MSC_VER) && defined(_DEBUG)
thread_local bool checking = false;
thread_local int heapEvents = 0;
int __cdecl observeHeap(int, void*, size_t, int, long, const unsigned char*, int)
{
    if (checking)
        ++heapEvents;
    return 1;
}
#endif

class RateTests final : public juce::UnitTest
{
public:
    RateTests() : UnitTest("Rate conversion", "PedalRack") {}

    void runTest() override
    {
        beginTest("Round-trip impulse latency, irregular chunks, reset and anti-aliasing");
        for (int rate : rates)
        {
            if (rate == 48000)
                continue;
            const auto render = [rate](bool split, int frequency)
            {
                RateConverter pair({ static_cast<double>(rate), 1024, 1 }, 48000);
                Buffer data(1, 8192);
                for (int i = 0; i < data.getNumSamples(); ++i)
                    data.setSample(0, i, frequency == 0 ? (i == 0 ? 1.0f : 0.0f)
                        : static_cast<float>(std::sin(juce::MathConstants<double>::twoPi * frequency * i / rate)));
                const auto run = [&](Buffer& buffer)
                {
                    constexpr int chunks[] { 1, 1, 1, 7, 16, 32, 64, 127, 256, 511, 1024 };
                    int index = 0;
                    for (int offset = 0; offset < buffer.getNumSamples();)
                    {
                        const int count = std::min(buffer.getNumSamples() - offset,
                            split ? chunks[index++ % std::size(chunks)] : 1024);
                        auto sub = Audio(buffer).getSubBlock(static_cast<size_t>(offset), static_cast<size_t>(count));
                        const auto native = pair.toNative(sub);
                        pair.toHost(native, sub);
                        offset += count;
                    }
                };
                Buffer warmup(1, 17);
                warmup.clear();
                run(warmup);
                pair.reset();
                run(data);
                return std::pair { std::move(data), pair.latency() };
            };
            const auto [impulse, delay] = render(true, 0);
            const auto* samples = impulse.getReadPointer(0);
            expect(std::max_element(samples, samples + 8192) - samples == delay, juce::String(rate));
            const auto whole = render(false, 997);
            const auto segmented = render(true, 997);
            expect(std::equal(whole.first.getReadPointer(0), whole.first.getReadPointer(0) + 8192,
                              segmented.first.getReadPointer(0)), "Buffer partitioning changed audio");
            double error = 0;
            for (int i = 2048; i < 8192; ++i)
                error = std::max(error, std::abs(whole.first.getSample(0, i)
                    - std::sin(juce::MathConstants<double>::twoPi * 997 * (i - delay) / rate)));
            expect(error < 0.0001, "Tone error " + juce::String(error, 8));
            if (rate > 48000)
                expect(render(true, 30000).first.getMagnitude(2048, 6144) < 0.0001f, "Alias leakage");
        }

        beginTest("Serial latency and aligned bypass at all host rates");
        for (int rate : rates)
        {
            Rig rig;
            rig.engine.prepare({ static_cast<double>(rate), 1024, 2 });
            for (int i = 0; i < 2; ++i)
            {
                auto block = std::make_unique<NamBlock>("lstm.nam");
                block->setBypassed(true);
                expect(rig.engine.chain().add(std::move(block), rig.id) == SignalChain::Result::ok);
                Buffer silence(2, 1);
                silence.clear();
                rig.engine.process(silence);
            }
            const auto delay = rig.engine.latencySamples();
            expect((rate == 48000) == (delay == 0));
            Buffer b(2, 2048);
            b.clear();
            b.setSample(0, 0, 1);
            rig.engine.process(b);
            expect(b.getSample(0, delay) == 1 && b.getMagnitude(1, 0, 2048) == 0);
            expect(rig.engine.activeLatency() == delay);
        }

        beginTest("NAM replacement ramp and outgoing model lifetime");
        {
            struct Constant final : ProcessingBlock
            {
                explicit Constant(float v) : value(v) {}
                std::string_view getTypeId() const noexcept override { return "nam"; }
                std::string_view getDisplayName() const noexcept override { return "Constant"; }
                void prepare(const Spec&) override {}
                void reset() noexcept override {}
                void process(Audio block) noexcept override { block.fill(value); }
                float value;
            };
            Rig rig;
            rig.engine.prepare({ 48000, 64, 2 });
            Buffer b(2, 64);
            b.clear();
            expect(rig.engine.chain().add(std::make_unique<Constant>(1.0f), rig.id) == SignalChain::Result::ok);
            rig.engine.process(b);
            SignalChain::Entry entry { rig.id, std::make_unique<Constant>(-1.0f) };
            expect(rig.engine.chain().publishRack({ std::ref(entry) }));
            float last = 1, jump = 0;
            for (int j = 0; j < 12; ++j)
            {
                rig.engine.process(b);
                for (int i = 0; i < 64; ++i)
                {
                    jump = std::max(jump, std::abs(last - b.getSample(0, i)));
                    last = b.getSample(0, i);
                }
                expect(rig.engine.chain().collectRetired() == (j == 11));
            }
            expect(jump < 0.003f && last == -1.0f);
        }

        beginTest("Asynchronous NAM reload, active host latency without an editor and concurrent playback");
        {
            PluginProcessor processor;
            processor.prepareToPlay(96000, 32);
            auto& rack = processor.rack;
            const auto key = rack.add(Rack::Type::nam);
            std::atomic<bool> badSample { false };
            std::jthread playback([&](std::stop_token stop)
            {
                Buffer b(2, 32);
                juce::MidiBuffer midi;
                while (!stop.stop_requested())
                {
                    for (int ch = 0; ch < 2; ++ch)
                        std::fill_n(b.getWritePointer(ch), 32, 0.1f);
                    processor.processBlock(b, midi);
                    if (!std::isfinite(b.getSample(0, 31)))
                        badSample = true;
                    std::this_thread::yield();
                }
            });
            const auto directory = juce::File::getCurrentWorkingDirectory();
            const auto wait = [&](int expected)
            {
                for (int i = 0; i < 2000; ++i)
                {
                    juce::Timer::callPendingTimersSynchronously();
                    const auto items = rack.items();
                    if ((items.empty() || !items[0].loading) && processor.getLatencySamples() == expected
                        && processor.engine.chain().collectRetired())
                        return true;
                    juce::Thread::sleep(2);
                }
                return false;
            };
            for (const auto* file : { "lstm.nam", "wavenet.nam", "lstm.nam" })
            {
                expect(rack.load(key, directory.getChildFile(file)));
                expect(wait(224));
                expect(rack.items()[0].file.getFileName() == file);
            }
            expect(rack.remove(key) && wait(0));
            playback.request_stop();
            playback.join();
            expect(!badSample.load() && processor.lastBufferSize() == 32 && processor.processingLoad() > 0);
        }

       #if defined(_MSC_VER) && defined(_DEBUG)
        beginTest("Debug CRT allocation and free checks on the callback thread");
        juce::TemporaryFile cab(".wav");
        expect(makeCab(cab.getFile()));
        for (const auto& model : models)
        {
            Rig rig;
            rig.engine.prepare({ 96000, 1024, 2 });
            expect(rig.addNam(model));
            Buffer b(2, 64);
            b.clear();
            rig.engine.process(b);
            expect(rig.addIR(cab.getFile()));
            heapEvents = 0;
            const auto prior = _CrtSetAllocHook(observeHeap);
            checking = true;
            auto* probe = _malloc_dbg(16, _NORMAL_BLOCK, __FILE__, __LINE__);
            _free_dbg(probe, _NORMAL_BLOCK);
            checking = false;
            const bool hookActive = heapEvents >= 2;
            heapEvents = 0;
            for (int size : sizes)
            {
                b.setSize(2, size);
                b.clear();
                checking = true;
                rig.engine.process(b);
                checking = false;
            }
            _CrtSetAllocHook(prior);
            expect(hookActive);
            expect(heapEvents == 0, juce::String(model.label) + ": " + juce::String(heapEvents) + " heap events");
        }
       #endif
    }
};

RateTests rateTests;
}

int benchmarkRates()
{
    juce::TemporaryFile cab(".wav");
    if (!makeCab(cab.getFile()))
        return 1;
    std::cout << "rate,frames,model,chain,latency,mean_percent,peak_percent\n";
    for (int rate : rates)
        for (const auto& model : models)
        {
            Rig rig;
            rig.engine.prepare({ static_cast<double>(rate), 1024, 2 });
            Buffer b(2, 1024);
            for (int stage = 0; stage < 4; ++stage)
            {
                if (stage == 0 && !rig.addNam(model))
                    return 2;
                if (stage == 1 && !rig.addIR(cab.getFile()))
                    return 3;
                if (stage == 2)
                {
                    if (!rig.addNam(model))
                        return 2;
                    b.clear();
                    rig.engine.process(b);
                    if (rig.engine.chain().move(rig.id, 1) != SignalChain::Result::ok)
                        return 4;
                }
                if (stage == 3)
                {
                    if (&model != &models[0])
                        break;
                    const auto ids = rig.engine.chain().orderIds();
                    for (int j : { 0, 1 })
                    {
                        if (rig.engine.chain().remove(ids[static_cast<size_t>(j)]) != SignalChain::Result::ok)
                            return 5;
                        b.clear();
                        rig.engine.process(b);
                    }
                }
                constexpr const char* chains[] { "NAM", "NAM+IR", "NAM+NAM+IR", "IR" };
                b.setSize(2, 1024);
                b.clear();
                for (int i = 0; i < 6; ++i)
                    rig.engine.process(b);
                for (int size : sizes)
                {
                    b.setSize(2, size);
                    const int runs = std::max(8, 4096 / size);
                    double sum = 0, peak = 0;
                    for (int i = 0; i < runs; ++i)
                    {
                        for (int ch = 0; ch < 2; ++ch)
                            std::fill_n(b.getWritePointer(ch), size, (i % 2 == 0 ? 0.1f : -0.1f));
                        const auto start = std::chrono::steady_clock::now();
                        rig.engine.process(b);
                        const auto elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - start);
                        const double percent = elapsed.count() * 100 * rate / size;
                        sum += percent;
                        peak = std::max(peak, percent);
                        if (!std::isfinite(b.getSample(0, size - 1)))
                            return 6;
                    }
                    std::cout << rate << ',' << size << ',' << (stage == 3 ? "-" : model.label) << ','
                              << chains[stage] << ',' << rig.engine.activeLatency() << ',' << sum / runs << ',' << peak << '\n';
                }
            }
        }
    return 0;
}
