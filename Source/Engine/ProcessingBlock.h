#pragma once

#include <juce_dsp/juce_dsp.h>

static_assert(std::atomic<bool>::is_always_lock_free);
static_assert(std::atomic<float>::is_always_lock_free);

class ProcessingBlock
{
public:
    using Id = std::uint64_t;
    using Audio = juce::dsp::AudioBlock<float>;
    using Spec = juce::dsp::ProcessSpec;

    ProcessingBlock() = default;
    ProcessingBlock(const ProcessingBlock&) = delete;
    ProcessingBlock& operator=(const ProcessingBlock&) = delete;
    virtual ~ProcessingBlock() = default;

    Id getInstanceId() const noexcept { return id; }
    virtual std::string_view getTypeId() const noexcept = 0;
    virtual std::string_view getDisplayName() const noexcept = 0;
    virtual void prepare(const Spec&) = 0;
    virtual void process(Audio) noexcept = 0;
    virtual void reset() noexcept = 0;

    // Control thread only. Copy configuration, never live audio histories.
    virtual std::unique_ptr<ProcessingBlock> duplicate() const { return {}; }
    virtual bool handlesBypass() const noexcept { return false; }
    virtual int latencySamples() const noexcept { return 0; }
    virtual double tailSeconds() const noexcept { return 0; }
    bool isBypassed() const noexcept { return bypassed.load(std::memory_order_relaxed); }
    void setBypassed(bool value) noexcept { bypassed.store(value, std::memory_order_relaxed); }

private:
    inline static std::atomic<Id> nextId { 1 };
    const Id id = nextId.fetch_add(1, std::memory_order_relaxed);
    std::atomic<bool> bypassed { false };
};
