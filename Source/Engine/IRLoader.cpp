#include "IRLoader.h"
#include <juce_audio_formats/juce_audio_formats.h>

void IRControls::load(const juce::File& file)
{
    std::scoped_lock lock(mutex);
    state.file = state.browseFile = file;
    state.readFile = true;
    state.error.clear();
    state.loading = true;
    ++state.generation;
    requested.notify_one();
}

juce::File IRControls::adjacentFile(int direction) const
{
    // Keep browsing past a failed WAV even when the previous IR remains audible.
    const auto file = snapshot().browseFile;
    if (file == juce::File())
        return {};
    auto files = file.getParentDirectory().findChildFiles(juce::File::findFiles, false, "*.wav");
    if (files.isEmpty())
        return {};
    std::sort(files.begin(), files.end(), [](const juce::File& a, const juce::File& b)
    {
        return a.getFileName().compareNatural(b.getFileName()) < 0;
    });
    const int pos = files.indexOf(file);
    const int count = files.size();
    const int target = pos < 0 ? (direction > 0 ? 0 : count - 1) : (pos + direction + count) % count;
    return files[target] == file ? juce::File() : files[target];
}

void IRControls::normalise(bool enabled)
{
    std::scoped_lock lock(mutex);
    state.normalise = enabled;
    requestRebuild();
}

void IRControls::setLength(int samples)
{
    std::scoped_lock lock(mutex);
    state.length = samples == 1024 || samples == 2048 || samples == 4096 ? samples : 0;
    requestRebuild();
}

void IRControls::requestRebuild()
{
    if (state.file != juce::File())
    {
        state.loading = true;
        state.error.clear();
        ++state.generation;
        requested.notify_one();
    }
}

IRControls::State IRControls::snapshot() const
{
    std::scoped_lock lock(mutex);
    return state;
}

IRLoader::IRLoader(std::shared_ptr<IRControls> c) : controls(std::move(c)) {}
IRLoader::~IRLoader() = default; // Last member joins before slots are destroyed.

std::shared_ptr<const IRLoader::Source> IRLoader::decode(const juce::File& file)
{
    auto stream = file.createInputStream();
    if (!stream || !file.hasFileExtension("wav"))
        throw std::runtime_error("Select a readable WAV file.");
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(stream.release(), true));
    if (!reader || reader->numChannels < 1 || reader->numChannels > 2
        || !(reader->sampleRate >= 8000 && reader->sampleRate <= 384000)
        || reader->lengthInSamples <= 0 || reader->lengthInSamples > reader->sampleRate * 10)
        throw std::runtime_error("Expected mono/stereo WAV, 8-384 kHz, up to 10 seconds.");

    auto source = std::make_shared<Source>();
    source->file = file;
    source->rate = reader->sampleRate;
    const auto length = static_cast<int>(reader->lengthInSamples);
    source->samples.setSize(static_cast<int>(reader->numChannels), length);
    if (!reader->read(&source->samples, 0, length, 0, true, true))
        throw std::runtime_error("WAV decoding failed.");
    for (int ch = 0; ch < source->samples.getNumChannels(); ++ch)
        for (int i = 0; i < length; ++i)
            if (!std::isfinite(source->samples.getSample(ch, i)))
                throw std::runtime_error("Non-finite WAV samples.");

    source->metadata = file.getFileName() + (reader->numChannels == 1 ? " | Mono" : " | Stereo")
        + " | " + juce::String(source->rate, 0) + " Hz | " + juce::String(reader->bitsPerSample)
        + " bit | " + juce::String(length) + " samples | " + juce::String(length * 1000.0 / source->rate, 2) + " ms";
    return source;
}

std::unique_ptr<IRLoader::Convolution> IRLoader::build(const Source& source, bool normalise, int limit) const
{
    auto dsp = std::make_unique<Convolution>();
    juce::AudioBuffer<float> samples(source.samples.getNumChannels(), source.size(limit));
    for (int ch = 0; ch < samples.getNumChannels(); ++ch)
        samples.copyFrom(ch, 0, source.samples, ch, 0, samples.getNumSamples());
    if (spec.numChannels == 1 && samples.getNumChannels() == 2)
    {
        samples.addFrom(0, 0, samples, 1, 0, samples.getNumSamples());
        samples.applyGain(0, 0, samples.getNumSamples(), 0.5f);
        samples.setSize(1, samples.getNumSamples(), true);
    }
    dsp->loadImpulseResponse(std::move(samples), source.rate, Convolution::Stereo::yes,
                             Convolution::Trim::no, normalise ? Convolution::Normalise::yes
                                                              : Convolution::Normalise::no);
    dsp->prepare(spec);
    if (dsp->getLatency() != 0)
        throw std::runtime_error("Expected zero-latency convolution.");
    return dsp;
}

// Only for an unpublished block on the preset loader, before its worker starts.
void IRLoader::prime()
{
    jassert(!worker.joinable());
    const auto request = controls->snapshot();
    cached = decode(request.file);
    normalised = request.normalise;
    lengthLimit = request.length;
    completed = request.generation;
    seconds.store((cached->size(lengthLimit) - 1) / cached->rate);
    controls->state.metadata = cached->metadata;
    controls->state.loading = controls->state.readFile = false;
}

void IRLoader::prepare(const ProcessingBlock::Spec& next)
{
    std::scoped_lock lock(lifecycle);
    spec = next;
    pending.store(-1);
    for (auto& slot : slots)
    {
        slot.dsp.reset();
        slot.free.store(true);
    }
    if (cached)
    {
        slots[0].dsp = build(*cached, normalised, lengthLimit);
        slots[0].free.store(false);
        pending.store(0);
    }
    if (!worker.joinable())
        worker = std::jthread([this](std::stop_token stop) { run(stop); });
}

std::unique_ptr<IRLoader> IRLoader::duplicate(std::shared_ptr<IRControls> copy) const
{
    std::scoped_lock lock(lifecycle);
    copy->state = controls->snapshot();
    auto result = std::make_unique<IRLoader>(copy);
    result->cached = cached;
    result->normalised = normalised;
    result->lengthLimit = lengthLimit;
    result->completed = completed;
    result->seconds.store(seconds.load());
    return result;
}

void IRLoader::run(std::stop_token stop)
{
    while (!stop.stop_requested())
    {
        bool retiring = false;
        {
            std::scoped_lock lock(lifecycle);
            update();
            retiring = std::count_if(slots.begin(), slots.end(),
                                     [](const Slot& slot) { return slot.dsp != nullptr; }) > 1;
        }
        // Audio only marks slots free. Poll during replacement, sleep between requests.
        std::unique_lock lock(controls->mutex);
        const auto generation = controls->state.generation;
        if (generation != completed || retiring)
            controls->requested.wait_for(lock, stop, std::chrono::milliseconds(10),
                                         [&] { return controls->state.generation != generation; });
        else
            controls->requested.wait(lock, stop, [&] { return controls->state.generation != completed; });
    }
}

void IRLoader::update()
{
    int available = -1;
    for (int i = 0; i < static_cast<int>(slots.size()); ++i)
        if (slots[i].free.load(std::memory_order_acquire))
        {
            slots[i].dsp.reset();
            available = i;
        }
    if (available < 0)
        return;

    const auto request = controls->snapshot();
    if (request.generation == completed)
        return;
    try
    {
        auto source = request.readFile || !cached ? decode(request.file) : cached;
        auto dsp = build(*source, request.normalise, request.length);
        std::scoped_lock lock(controls->mutex);
        auto& state = controls->state;
        if (state.generation != request.generation)
            return;
        cached = source;
        normalised = request.normalise;
        lengthLimit = request.length;
        slots[available].dsp = std::move(dsp);
        slots[available].free.store(false);
        seconds.store((source->size(lengthLimit) - 1) / source->rate);
        const int superseded = pending.exchange(available);
        if (superseded >= 0)
            retire(superseded);
        state.metadata = source->metadata;
        state.readFile = false;
        state.loading = false;
        completed = request.generation;
    }
    catch (const std::exception& e)
    {
        std::scoped_lock lock(controls->mutex);
        auto& state = controls->state;
        if (state.generation != request.generation)
            return;
        state.error = juce::String::fromUTF8(e.what());
        state.readFile = false;
        state.loading = false;
        if (cached)
        {
            state.file = cached->file;
            state.normalise = normalised;
            state.length = lengthLimit;
        }
        completed = request.generation;
    }
}
