#pragma once

#include "ProcessingBlock.h"
#include <condition_variable>
#include <mutex>
#include <thread>

struct IRControls
{
    static constexpr float defaultLowCut = 60.0f, defaultHighCut = 12000.0f;
    std::atomic<float> gainDb { 0 }, lowCut { 0 }, highCut { 0 };

    std::atomic<int> lowSlope { 12 }, highSlope { 12 };
    std::atomic<bool> inverted { false };
    static int validSlope(int db) noexcept { return db == 6 || db == 18 || db == 24 ? db : 12; }

    struct State
    {
        juce::File file, browseFile;
        juce::String metadata, error;
        bool normalise = false, loading = false, readFile = false;
        int length = 0; // Source samples, zero keeps the full file.
        uint64_t generation = 0;
    };

    void load(const juce::File&);
    juce::File adjacentFile(int direction) const;
    void normalise(bool);
    void setLength(int);
    State snapshot() const;

private:
    void requestRebuild();
    friend class IRLoader;
    mutable std::mutex mutex;
    State state;
    std::condition_variable_any requested;
};

// All convolution objects stay in fixed slots. The audio thread only leases indices.
class IRLoader
{
public:
    using Convolution = juce::dsp::Convolution;
    explicit IRLoader(std::shared_ptr<IRControls>);
    ~IRLoader();
    void prime();
    void prepare(const ProcessingBlock::Spec&);
    int take() noexcept { return pending.exchange(-1); }
    void retire(int index) noexcept { slots[index].free.store(true, std::memory_order_release); }
    Convolution& get(int index) noexcept { return *slots[index].dsp; }
    double tail() const noexcept { return seconds.load(); }
    std::unique_ptr<IRLoader> duplicate(std::shared_ptr<IRControls>) const;

private:
    struct Source
    {
        juce::File file;
        juce::AudioBuffer<float> samples;
        int size(int limit) const noexcept
        {
            return limit > 0 ? std::min(limit, samples.getNumSamples()) : samples.getNumSamples();
        }
        double rate = 0;
        juce::String metadata;
    };
    struct Slot
    {
        std::atomic<bool> free { true };
        std::unique_ptr<Convolution> dsp;
    };
    static_assert(std::atomic<int>::is_always_lock_free && std::atomic<double>::is_always_lock_free);
    static std::shared_ptr<const Source> decode(const juce::File&);
    std::unique_ptr<Convolution> build(const Source&, bool, int) const;
    void run(std::stop_token);
    void update();
    std::shared_ptr<IRControls> controls;
    std::array<Slot, 3> slots;
    std::atomic<int> pending { -1 };
    std::atomic<double> seconds { 0 };
    mutable std::mutex lifecycle;
    ProcessingBlock::Spec spec {};
    std::shared_ptr<const Source> cached;
    bool normalised = false;
    int lengthLimit = 0;
    uint64_t completed = 0;
    std::jthread worker;
};
