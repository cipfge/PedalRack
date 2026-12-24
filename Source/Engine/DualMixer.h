#pragma once

#include "SignalChain.h"

// The two lanes share the input gate and master output. Each lane uses its
// corresponding side of a stereo IR, even when both are fed from Mono (L).
class DualMixer
{
public:
    struct Controls
    {
        const std::atomic<float> *gain, *pan, *mute, *bypass;
    };
    void connect(size_t lane, Controls controls) { lanes[lane].controls = controls; }
    void prepare(ProcessingBlock::Spec);
    void reset() noexcept;
    void syncRouting() noexcept;
    void process(ProcessingBlock::Audio, SignalChain&, SignalChain&, std::array<bool, 2> hold) noexcept;

private:
    struct Lane
    {
        Controls controls {};
        juce::SmoothedValue<float> left, right, wet, ready { 1.0f };
        void targets() noexcept;
    };
    std::array<Lane, 2> lanes;
    juce::AudioBuffer<float> second, dry, history;
    // 16 blocks at the maximum supported conversion ratio (384 kHz / 8 kHz).
    static constexpr int capacity = 131072;
    int position = 0, filled = 0;
};
