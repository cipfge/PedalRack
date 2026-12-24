#pragma once

#include "ProcessingBlock.h"
#include <mutex>

class SignalChain
{
public:
    using Id = ProcessingBlock::Id;
    static constexpr size_t capacity = 16;
    enum class Result { ok, busy, full, invalid };

    // Control operations. A failed add leaves ownership with the caller.
    // Each entry either reuses a live ID or contributes an already prepared instance.
    struct Entry
    {
        Id id = 0;
        std::unique_ptr<ProcessingBlock> incoming;
    };
    bool publishRack(const std::vector<std::reference_wrapper<Entry>>&, uint64_t revision = 0);
    Result add(std::unique_ptr<ProcessingBlock>&&, Id& added);
    Result replace(Id, std::unique_ptr<ProcessingBlock>, Id& added);
    Result duplicate(Id source, Id& added);
    Result remove(Id);
    Result move(Id, size_t position);
    bool setBypassed(Id, bool);
    bool collectRetired();
    std::vector<Id> orderIds();
    int latencySamples();
    int activeLatency() const noexcept { return latency.load(); }
    double tailSeconds() const noexcept { return tail.load(); }

    // Lifecycle operations require suspended audio.
    void prepare(const ProcessingBlock::Spec&);
    void stop();

    // Single audio consumer.
    void beginBuffer(bool inactive = false) noexcept;
    uint64_t activeRevision() const noexcept { return orders[active].revision; }
    void process(ProcessingBlock::Audio) noexcept;
    void reset() noexcept;

private:
    struct Order
    {
        std::array<size_t, capacity> slots {};
        uint64_t revision = 0;
        size_t count = 0;
        // Outgoing slot plus one, only for this publication's NAM replacements.
        std::array<size_t, capacity> outgoing {};
    };

    size_t find(Id) const;
    Result append(std::unique_ptr<ProcessingBlock>&, Id&, size_t position = capacity);
    void publish(Order, bool replacements = false);
    bool reclaim();

    std::mutex control;
    std::array<std::unique_ptr<ProcessingBlock>, 2 * capacity> storage;
    std::array<Order, 2> orders {};
    bool latest = false;
    bool running = false;
    ProcessingBlock::Spec spec {};
    std::atomic<bool> published { false }, acknowledged { false };
    bool active = false;
    int fadeLeft = 0, fadeLength = 1;
    juce::AudioBuffer<float> scratch;
    std::atomic<int> latency { 0 };
    std::atomic<double> tail { 0 };
};
