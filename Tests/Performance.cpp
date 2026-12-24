#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "DSP/OverdriveBlock.h"
#include "DSP/DistortionBlock.h"
#include <iostream>
#include <stdexcept>
#if JUCE_WINDOWS
 #include <windows.h>
#endif

bool makeCab(const juce::File&);

namespace
{
using Buffer = juce::AudioBuffer<float>;
using Clock = std::chrono::steady_clock;
constexpr int rate = 48000;

void measure(const std::string& label, int frames, auto process)
{
    Buffer input(2, frames), audio(2, frames);
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < frames; ++i)
            input.setSample(ch, i, 0.1f * std::sin(juce::MathConstants<float>::twoPi * (ch + 1) * i / frames));

    std::array<double, 512> times {};
    for (int i = -128; i < static_cast<int>(times.size()); ++i)
    {
        audio.makeCopyOf(input, true);
        const auto start = Clock::now();
        process(audio);
        const auto elapsed = std::chrono::duration<double>(Clock::now() - start).count();
        if (i >= 0)
            times[static_cast<size_t>(i)] = elapsed * rate * 100 / frames;
        if (!std::isfinite(audio.getSample(0, frames - 1)))
            throw std::runtime_error(label);
    }
    std::sort(times.begin(), times.end());
    std::cout << label << ',' << frames << ',' << times[times.size() / 2] << ','
              << times[times.size() * 99 / 100] << ',' << times.back() << std::endl;
}

void profileChain(const std::string& label, int frames, int lanes, auto populate, bool bypass = false)
{
    std::atomic<float> zero { 0 }, attack { 2 }, release { 50 }, mono { lanes == 1 ? 1.f : 0.f };
    std::atomic<float> left { -100 }, right { 100 };
    AudioEngine engine({ zero, zero, zero, attack, release, zero }, zero);
    engine.connectDual(mono, { &zero, &left, &zero, &zero }, { &zero, &right, &zero, &zero });
    const ProcessingBlock::Spec spec { rate, static_cast<unsigned>(frames), 2 };
    engine.chain(true).prepare(spec);
    engine.prepare(spec);
    for (int lane = 0; lane < lanes; ++lane)
    {
        auto& chain = engine.chain(lane == 1);
        populate([&](std::unique_ptr<ProcessingBlock> block)
        {
            auto* nam = dynamic_cast<NamBlock*>(block.get());
            SignalChain::Id id {};
            if (chain.add(std::move(block), id) != SignalChain::Result::ok
                || (nam && nam->status()->load() == NamBlock::Status::failed))
                throw std::runtime_error(label);
            chain.beginBuffer();
        });
    }
    auto render = [&](Buffer& audio) { engine.process(audio); };
    measure(label, frames, render);
    if (bypass)
    {
        for (int lane = 0; lane < lanes; ++lane)
        {
            auto& chain = engine.chain(lane == 1);
            for (auto id : chain.orderIds())
                chain.setBypassed(id, true);
        }
        measure(label + " bypass", frames, render);
    }
}

void profileEditor()
{
    PluginProcessor processor;
    processor.prepareToPlay(rate, 64);
    for (int i = 0; i < 10; ++i)
        processor.rack.add(Rack::Type::phaser);
    for (auto theme : { PluginEditor::Theme::classic, PluginEditor::Theme::minimalistic })
    {
        PluginEditor editor(processor, theme);
        juce::Image image(juce::Image::ARGB, editor.getWidth(), editor.getHeight(), true);
        for (bool meters : { true, false })
        {
            const auto paint = [&]
            {
                juce::Graphics g(image);
                if (meters)
                {
                    juce::RectangleList<int> clips;
                    clips.add({ 0, 60, 115, 265 });
                    clips.add({ 1005, 60, 115, 265 });
                    g.reduceClipRegion(clips);
                }
                editor.paintEntireComponent(g, true);
            };
            paint();
            const auto start = Clock::now();
            for (int i = 0; i < 30; ++i)
                paint();
            std::cout << (theme == PluginEditor::Theme::classic ? "classic" : "minimal")
                      << (meters ? " meters" : " full") << " ms/paint "
                      << std::chrono::duration<double, std::milli>(Clock::now() - start).count() / 30 << '\n';
        }
    }
}

std::unique_ptr<IRBlock> cabinet(const juce::File& file)
{
    auto block = std::make_unique<IRBlock>();
    block->controls->load(file);
    block->prime();
    return block;
}

#if JUCE_WINDOWS
void profileIdleWorkers(int count, const juce::File& file)
{
    std::vector<std::unique_ptr<IRBlock>> blocks;
    for (int i = 0; i < count; ++i)
        blocks.emplace_back(cabinet(file))->prepare({ rate, 64, 2 });
    juce::Thread::sleep(100);
    const auto cycles = []
    {
        ULONG64 value {};
        if (!QueryProcessCycleTime(GetCurrentProcess(), &value))
            throw std::runtime_error("Process cycle counter unavailable");
        return value;
    };
    const auto start = cycles();
    juce::Thread::sleep(2000);
    std::cout << count << " idle IR blocks, process cycles in 2 s " << cycles() - start << '\n';
}
#endif
}

int profilePerformance()
{
    juce::ScopedNoDenormals noDenormals;
    juce::TemporaryFile cab(".wav");
    if (!makeCab(cab.getFile()))
        return 1;
    std::cout << "case,frames,median_percent,p99_percent,max_percent\n";
    for (int frames : { 64, 256 })
    {
        profileChain("empty", frames, 1, [](auto) {});
        using OS = juce::dsp::Oversampling<float>;
        OS os(2, 2, OS::filterHalfBandFIREquiripple, true, true);
        os.initProcessing(static_cast<size_t>(frames));
        measure("4x FIR only", frames, [&](Buffer& buffer)
        {
            ProcessingBlock::Audio audio(buffer);
            os.processSamplesUp(audio);
            os.processSamplesDown(audio);
        });
        profileChain("OD", frames, 1, [](auto add) { add(std::make_unique<OverdriveBlock>()); }, true);
        profileChain("Dist", frames, 1, [](auto add) { add(std::make_unique<DistortionBlock>()); }, true);
        profileChain("Fuzz", frames, 1, [](auto add) { add(std::make_unique<FuzzBlock>()); }, true);
        profileChain("Phaser", frames, 1, [](auto add) { add(std::make_unique<PhaserBlock>()); }, true);
        profileChain("Hall", frames, 1, [](auto add) { add(std::make_unique<ReverbBlock>()); }, true);
        profileChain("IR 2048", frames, 1, [&](auto add) { add(cabinet(cab.getFile())); }, true);
        profileChain("A2 Lite", frames, 1, [](auto add) { add(std::make_unique<NamBlock>("A2.nam", true)); });
        for (auto file : { "lstm.nam", "wavenet.nam", "A2.nam" })
            for (int count : { 1, 2 })
                profileChain(std::string(file) + " x" + std::to_string(count), frames, 1, [&](auto add)
                {
                    for (int i = 0; i < count; ++i)
                        add(std::make_unique<NamBlock>(file));
                }, count == 1);

        for (int lanes : { 1, 2 })
            profileChain(lanes == 1 ? "10 blocks" : "10+10 blocks", frames, lanes, [](auto add)
            {
                add(std::make_unique<CompressorBlock>());
                add(std::make_unique<OverdriveBlock>());
                add(std::make_unique<DistortionBlock>());
                add(std::make_unique<NamBlock>("lstm.nam"));
                add(std::make_unique<GraphicEQBlock>());
                add(std::make_unique<PhaserBlock>());
                add(std::make_unique<ChorusBlock>());
                add(std::make_unique<FlangerBlock>());
                add(std::make_unique<AnalogDelayBlock>());
                add(std::make_unique<ReverbBlock>());
            }, true);
    }
   #if JUCE_WINDOWS
    for (int count : { 0, 1, 16 })
        profileIdleWorkers(count, cab.getFile());
   #endif
    profileEditor();
    return 0;
}
