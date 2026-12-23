#pragma once

#include "Level.h"

class OutputBlock final : public ProcessingBlock
{
public:
    explicit OutputBlock(const std::atomic<float>& gain) : level(gain) {}
    std::string_view getTypeId() const noexcept override { return "output"; }
    std::string_view getDisplayName() const noexcept override { return "Output"; }
    void prepare(const Spec&) override;
    void reset() noexcept override;
    void process(Audio) noexcept override;

    Level level;
};
