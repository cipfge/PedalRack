#pragma once

#include "NamEQ.h"
#include <filesystem>
#include <optional>

enum class NamOutput { raw, calibrated, normalized };
using NamOutputControl = std::atomic<NamOutput>;
static_assert(NamOutputControl::is_always_lock_free);

struct NamLevels
{
    std::optional<float> input, output, loudness;
    // dBu at digital full scale. Convert into the capture's reference and back.
    float inputTrim(float reference) const noexcept
    {
        return input ? std::clamp(reference - *input, -24.0f, 24.0f) : 0.0f;
    }
    float outputTrim(float reference, NamOutput mode = NamOutput::calibrated) const noexcept
    {
        if (mode == NamOutput::calibrated && output)
            return std::clamp(*output - reference, -24.0f, 24.0f);
        if (mode == NamOutput::normalized && loudness)
            return std::clamp(-18.0f - *loudness, -24.0f, 24.0f);
        return 0.0f;
    }
};

// Each block owns its controls. Only the interface reference is shared across the rack.
struct NamCalibration
{
    std::shared_ptr<std::atomic<bool>> enabled {};
    const std::atomic<float>* input = nullptr;
    std::shared_ptr<NamOutputControl> mode {};
};

class NamBlock final : public ProcessingBlock
{
public:
    enum class Status { waiting, ready, converting, failed };
    using Indicator = std::atomic<Status>;
    static_assert(Indicator::is_always_lock_free);

    explicit NamBlock(const std::filesystem::path&, bool lite = false, NamCalibration = {},
                      std::shared_ptr<NamEQControls> = std::make_shared<NamEQControls>());
    const std::shared_ptr<NamEQControls> eq;
    NamLevels levels() const noexcept;
    bool supportsA2() const noexcept;
    ~NamBlock() override;

    std::string_view getTypeId() const noexcept override { return "nam"; }
    std::string_view getDisplayName() const noexcept override { return name; }
    std::unique_ptr<ProcessingBlock> duplicate() const override;
    void prepare(const Spec&) override;
    void process(Audio) noexcept override;
    void reset() noexcept override;
    bool handlesBypass() const noexcept override { return true; }
    int latencySamples() const noexcept override;
    double expectedRate() const noexcept;
    std::shared_ptr<const Indicator> status() const { return indicator; }

private:
    struct Model;
    NamBlock(std::shared_ptr<const Model>, std::string, bool, NamCalibration, std::shared_ptr<NamEQControls>);
    struct Render;
    const std::shared_ptr<const Model> model;
    const std::string name;
    const bool lite;
    const NamCalibration calibration;
    std::unique_ptr<Render> render;
    std::shared_ptr<Indicator> indicator = std::make_shared<Indicator>(Status::waiting);
};
