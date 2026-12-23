#pragma once

#include "../Engine/ProcessingBlock.h"

struct CompressorControls
{
    std::atomic<float> sensitivity { 5 }, levelDb { 0 };
    std::atomic<float> reductionDb { 0 };
};

class CompressorBlock final : public ProcessingBlock
{
public:
    std::string_view getTypeId() const noexcept override { return "compressor"; }
    std::string_view getDisplayName() const noexcept override { return "Compressor"; }
    void prepare(const Spec&) override;
    void reset() noexcept override;
    void process(Audio) noexcept override;
    bool handlesBypass() const noexcept override { return true; }
    std::unique_ptr<ProcessingBlock> duplicate() const override;

    const std::shared_ptr<CompressorControls> controls = std::make_shared<CompressorControls>();

private:
    void updateTargets() noexcept;
    juce::SmoothedValue<float> sensitivity, level, mix;
    float attackRate = 0, releaseRate = 0;
    float reduction = 0;
};
