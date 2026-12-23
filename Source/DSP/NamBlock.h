#pragma once

#include "../Engine/ProcessingBlock.h"
#include <filesystem>

class NamBlock final : public ProcessingBlock
{
public:
    enum class Status { waiting, ready, converting, failed };
    using Indicator = std::atomic<Status>;
    static_assert(Indicator::is_always_lock_free);

    explicit NamBlock(const std::filesystem::path&, bool lite = false);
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
    NamBlock(std::shared_ptr<const Model>, std::string, bool);
    struct Render;
    const std::shared_ptr<const Model> model;
    const std::string name;
    const bool lite;
    std::unique_ptr<Render> render;
    std::shared_ptr<Indicator> indicator = std::make_shared<Indicator>(Status::waiting);
};
