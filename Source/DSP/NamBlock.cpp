#include "NamBlock.h"
#include "RateConverter.h"
#ifdef _MSC_VER
 #pragma warning(push)
 #pragma warning(disable: 4100 4244 4305)
#endif
#include <NAM/get_dsp.h>
#include <NAM/container.h>
#include <NAM/wavenet/a2_fast.h>
#ifdef _MSC_VER
 #pragma warning(pop)
#endif

struct NamBlock::Model
{
    explicit Model(const std::filesystem::path& path)
    {
        if (path.extension() != ".nam" && path.extension() != ".NAM")
            throw std::runtime_error("Choose a .nam file.");
        auto probe = nam::get_dsp(path, data, { false });
        if (!probe || probe->NumInputChannels() != 1 || probe->NumOutputChannels() != 1)
            throw std::runtime_error("A mono input/output NAM model is required.");
        if (probe->HasInputLevel() && std::isfinite(probe->GetInputLevel()))
            levels.input = static_cast<float>(probe->GetInputLevel());
        if (probe->HasOutputLevel() && std::isfinite(probe->GetOutputLevel()))
            levels.output = static_cast<float>(probe->GetOutputLevel());
        if (probe->HasLoudness() && std::isfinite(probe->GetLoudness()))
            levels.loudness = static_cast<float>(probe->GetLoudness());
        if (data.architecture == "SlimmableContainer")
        {
            const auto& models = data.config.at("submodels");
            const auto matches = [&](size_t index, int expected)
            {
                const auto& child = models.at(index).at("model");
                int channels = 0;
                return child.at("architecture") == "WaveNet"
                    && nam::wavenet::a2_fast::is_a2_shape(child.at("config"), &channels)
                    && channels == expected;
            };
            a2 = models.size() == 2 && matches(0, 3) && matches(1, 8);
        }
        rate = probe->SupportsArbitrarySampleRate() ? 0.0 : probe->GetExpectedSampleRate();
        if (rate < 0)
            rate = 48000.0;
    }

    NamLevels levels;
    bool a2 = false;
    nam::dspData data;
    double rate = 0;
};

struct NamBlock::Render
{
    NamEQ tone;
    bool suspended = false;
    std::vector<std::unique_ptr<nam::DSP>> channels;
    std::unique_ptr<RateConverter> converter;
    juce::AudioBuffer<float> output, wet, delayLine;
    juce::AudioBuffer<float> calibrated;
    juce::SmoothedValue<float> mix, inputGain, outputGain;

    void updateGains(const NamCalibration& refs, const NamLevels& levels) noexcept
    {
        const bool on = refs.enabled && refs.input && refs.enabled->load();
        const float dbu = refs.input ? refs.input->load() : 0.0f;
        const auto in = on ? levels.inputTrim(dbu) : 0.0f;
        const auto mode = refs.mode ? refs.mode->load() : NamOutput::raw;
        const auto out = levels.outputTrim(dbu, mode);
        inputGain.setTargetValue(juce::Decibels::decibelsToGain(in));
        outputGain.setTargetValue(juce::Decibels::decibelsToGain(out));
    }
    int position = 0;
};

NamBlock::NamBlock(const std::filesystem::path& path, bool useLite, NamCalibration refs,
                   std::shared_ptr<NamEQControls> controls)
    : NamBlock(std::make_shared<Model>(path), juce::String(path.filename().wstring().c_str()).toStdString(), useLite, refs, std::move(controls))
{
}

NamBlock::NamBlock(std::shared_ptr<const Model> source, std::string label, bool useLite, NamCalibration refs,
                   std::shared_ptr<NamEQControls> controls)
    : eq(std::move(controls)), model(std::move(source)), name(std::move(label)), lite(useLite && model->a2), calibration(refs)
{
}

NamBlock::~NamBlock() = default;

NamLevels NamBlock::levels() const noexcept { return model->levels; }

bool NamBlock::supportsA2() const noexcept { return model->a2; }

double NamBlock::expectedRate() const noexcept { return model->rate; }

std::unique_ptr<ProcessingBlock> NamBlock::duplicate() const
{
    auto copy = calibration;
    if (copy.enabled)
        copy.enabled = std::make_shared<std::atomic<bool>>(copy.enabled->load());
    if (copy.mode)
        copy.mode = std::make_shared<NamOutputControl>(copy.mode->load());
    auto result = std::unique_ptr<NamBlock>(new NamBlock(model, name, lite, copy, std::make_shared<NamEQControls>()));
    result->eq->enabled = eq->enabled.load();
    for (size_t i = 0; i < eq->knobs.size(); ++i)
        result->eq->knobs[i] = eq->knobs[i].load();
    return result;
}

void NamBlock::prepare(const Spec& spec)
{
    render.reset();
    try
    {
        auto prepared = std::make_unique<Render>();
        const auto rate = model->rate > 0 ? model->rate : spec.sampleRate;
        const int channels = static_cast<int>(spec.numChannels);
        int size = static_cast<int>(spec.maximumBlockSize);
        prepared->calibrated.setSize(channels, size);
        prepared->tone.prepare(spec.sampleRate, *eq);
        prepared->updateGains(calibration, model->levels);
        prepared->inputGain.reset(spec.sampleRate, 0.020);
        prepared->outputGain.reset(spec.sampleRate, 0.020);
        prepared->mix.reset(spec.sampleRate, 0.010);
        prepared->mix.setCurrentAndTargetValue(isBypassed() ? 0.0f : 1.0f);
        if (rate != spec.sampleRate)
        {
            prepared->converter = std::make_unique<RateConverter>(spec, rate);
            prepared->wet.setSize(channels, size);
            prepared->delayLine.setSize(channels, prepared->converter->latency());
            prepared->delayLine.clear();
            size = prepared->converter->nativeCapacity();
        }
        prepared->output.setSize(channels, size);
        for (unsigned i = 0; i < spec.numChannels; ++i)
        {
            auto config = model->data;
            auto dsp = nam::get_dsp(config, { false });
            if (!dsp)
                throw std::runtime_error("Cannot instantiate NAM model");
            dsp->Reset(rate, size);
            if (lite)
                dynamic_cast<nam::container::ContainerModel&>(*dsp).SetSlimmableSize(0.0);
            prepared->channels.push_back(std::move(dsp));
        }
        render = std::move(prepared);
        indicator->store(render->converter ? Status::converting : Status::ready);
    }
    catch (const std::exception&)
    {
        indicator->store(Status::failed);
    }
}

int NamBlock::latencySamples() const noexcept
{
    return render && render->converter ? render->converter->latency() : 0;
}

void NamBlock::reset() noexcept
{
    // Core Reset may allocate. Only clear the streaming adapter here.
    if (!render)
        return;
    if (render->converter)
        render->converter->reset();
    render->tone.reset(*eq);
    render->delayLine.clear();
    render->position = 0;
    render->mix.setCurrentAndTargetValue(isBypassed() ? 0.0f : 1.0f);
}

void NamBlock::process(Audio audio) noexcept
{
    if (!render || audio.getNumChannels() != render->channels.size() || audio.getNumSamples() == 0)
        return;
    auto& r = *render;
    const auto count = audio.getNumSamples();
    bool valid = indicator->load(std::memory_order_relaxed) != Status::failed;
    if (count > static_cast<size_t>((r.converter ? r.wet : r.output).getNumSamples()))
        return;
    auto wet = Audio(r.converter ? r.wet : r.output).getSubBlock(0, count);
    r.mix.setTargetValue(isBypassed() ? 0.0f : 1.0f);
    const int delay = latencySamples();
    if (!r.mix.isSmoothing() && r.mix.getCurrentValue() == 0.f)
    {
        // Keep only the latency-compensated dry path running during bypass.
        r.suspended = true;
        if (delay > 0)
        {
            for (size_t i = 0; i < count; ++i)
            {
                for (size_t ch = 0; ch < audio.getNumChannels(); ++ch)
                    std::swap(audio.getChannelPointer(ch)[i], r.delayLine.getWritePointer(static_cast<int>(ch))[r.position]);
                if (++r.position >= delay)
                    r.position = 0;
            }
        }
        return;
    }
    if (valid)
    {
        if (r.suspended)
        {
            // Core Reset may allocate. Resume its state under the wet fade.
            if (r.converter)
                r.converter->reset();
            r.tone.reset(*eq);
            r.suspended = false;
        }
        r.updateGains(calibration, model->levels);
        auto source = audio;
        if (r.inputGain.isSmoothing() || r.inputGain.getCurrentValue() != 1.0f)
        {
            // Keep the dry path untouched for bypass and model failures.
            source = Audio(r.calibrated).getSubBlock(0, count);
            source.replaceWithProductOf(audio, r.inputGain);
        }
        const auto input = r.converter ? r.converter->toNative(source) : source;
        const int frames = static_cast<int>(input.getNumSamples());
        try
        {
            for (size_t ch = 0; frames > 0 && ch < audio.getNumChannels(); ++ch)
            {
                auto* in = input.getChannelPointer(ch);
                auto* out = r.output.getWritePointer(static_cast<int>(ch));
                r.channels[ch]->process(&in, &out, frames);
                if (!std::all_of(out, out + frames, [](float x) { return std::isfinite(x); }))
                {
                    valid = false;
                    break;
                }
            }
        }
        catch (...)
        {
            valid = false;
        }
        if (!valid)
            indicator->store(Status::failed);
        else if (r.converter)
            r.converter->toHost(Audio(r.output).getSubBlock(0, input.getNumSamples()), wet);
    }

    if (valid)
        r.tone.process(wet, *eq);
    if (valid && (r.outputGain.isSmoothing() || r.outputGain.getCurrentValue() != 1.0f))
        wet.multiplyBy(r.outputGain);

    if (delay == 0 && !r.mix.isSmoothing())
    {
        if (valid && r.mix.getCurrentValue() > 0)
            audio.copyFrom(wet);
        return;
    }
    for (size_t i = 0; i < count; ++i)
    {
        const float amount = r.mix.getNextValue();
        for (size_t ch = 0; ch < audio.getNumChannels(); ++ch)
        {
            auto& sample = audio.getChannelPointer(ch)[i];
            float dry = sample;
            if (delay > 0)
                std::swap(dry, r.delayLine.getWritePointer(static_cast<int>(ch))[r.position]);
            sample = valid ? (1.0f - amount) * dry + amount * wet.getChannelPointer(ch)[i] : dry;
        }
        if (++r.position >= delay)
            r.position = 0;
    }
}
