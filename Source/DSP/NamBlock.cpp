#include "NamBlock.h"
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

    bool a2 = false;
    nam::dspData data;
    double rate = 0;
};

struct NamBlock::Render
{
    std::vector<std::unique_ptr<nam::DSP>> channels;
    juce::AudioBuffer<float> output;
};

NamBlock::NamBlock(const std::filesystem::path& path, bool useLite)
    : NamBlock(std::make_shared<Model>(path), juce::String(path.filename().wstring().c_str()).toStdString(), useLite)
{
}

NamBlock::NamBlock(std::shared_ptr<const Model> source, std::string label, bool useLite)
    : model(std::move(source)), name(std::move(label)), lite(useLite && model->a2)
{
}

NamBlock::~NamBlock() = default;

bool NamBlock::supportsA2() const noexcept { return model->a2; }

double NamBlock::expectedRate() const noexcept { return model->rate; }

std::unique_ptr<ProcessingBlock> NamBlock::duplicate() const
{
    return std::unique_ptr<ProcessingBlock>(new NamBlock(model, name, lite));
}

void NamBlock::prepare(const Spec& spec)
{
    render.reset();
    if (model->rate > 0 && model->rate != spec.sampleRate)
    {
        indicator->store(Status::rateMismatch);
        return;
    }

    try
    {
        auto prepared = std::make_unique<Render>();
        const int size = static_cast<int>(spec.maximumBlockSize);
        prepared->output.setSize(static_cast<int>(spec.numChannels), size);
        for (unsigned i = 0; i < spec.numChannels; ++i)
        {
            auto config = model->data;
            auto dsp = nam::get_dsp(config, { false });
            if (!dsp)
                throw std::runtime_error("Cannot instantiate NAM model");
            dsp->Reset(spec.sampleRate, size);
            if (lite)
                dynamic_cast<nam::container::ContainerModel&>(*dsp).SetSlimmableSize(0.0);
            prepared->channels.push_back(std::move(dsp));
        }
        render = std::move(prepared);
        indicator->store(Status::ready);
    }
    catch (const std::exception&)
    {
        indicator->store(Status::failed);
    }
}

void NamBlock::process(Audio audio) noexcept
{
    if (!render || indicator->load(std::memory_order_relaxed) != Status::ready
        || audio.getNumChannels() != render->channels.size() || audio.getNumSamples() == 0
        || audio.getNumSamples() > static_cast<size_t>(render->output.getNumSamples()))
        return;

    try
    {
        for (size_t ch = 0; ch < audio.getNumChannels(); ++ch)
        {
            auto* in = audio.getChannelPointer(ch);
            auto* out = render->output.getWritePointer(static_cast<int>(ch));
            render->channels[ch]->process(&in, &out, static_cast<int>(audio.getNumSamples()));
            for (size_t i = 0; i < audio.getNumSamples(); ++i)
                if (!std::isfinite(out[i]))
                {
                    indicator->store(Status::failed);
                    return;
                }
        }
        for (size_t ch = 0; ch < audio.getNumChannels(); ++ch)
            std::copy_n(render->output.getReadPointer(static_cast<int>(ch)), audio.getNumSamples(),
                        audio.getChannelPointer(ch));
    }
    catch (...)
    {
        indicator->store(Status::failed);
    }
}
