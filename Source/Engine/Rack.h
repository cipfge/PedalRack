#pragma once

#include <juce_data_structures/juce_data_structures.h>

#include "AudioEngine.h"
#include "../DSP/CompressorBlock.h"
#include "../DSP/GraphicEQBlock.h"
#include "../DSP/AnalogDelayBlock.h"
#include "../DSP/FlangerBlock.h"
#include "../DSP/PhaserBlock.h"
#include "../DSP/ChorusBlock.h"
#include "../DSP/FuzzBlock.h"
#include "../DSP/ReverbBlock.h"
#include "../DSP/DriveBlock.h"
#include "../DSP/NamBlock.h"
#include "../DSP/IRBlock.h"

// Control-side configuration. The audio callback only sees SignalChain's published order.
class Rack
{
public:
    enum class NamStyle { amp, pedal };
    enum class Type { nam, ir, overdrive, distortion, compressor, eq, reverb, fuzz, chorus, phaser, flanger, delay,
                      transparentOverdrive, highGainDistortion, metalDistortion, bluesOverdrive };
    static constexpr bool isPedalType(Type type) { return type != Type::nam && type != Type::ir; }
    using Key = juce::String;
    struct Item
    {
        Key key;
        Type type = Type::nam;
        NamStyle namStyle = NamStyle::amp;
        juce::File file;
        bool bypass = false, lite = false, a2 = false, loading = false;
        juce::String status;
        NamLevels levels;
        std::shared_ptr<std::atomic<bool>> inputCalibration;
        std::shared_ptr<NamOutputControl> outputMode;
        std::shared_ptr<NamEQControls> namEQ;
        std::shared_ptr<IRControls> ir;
        std::shared_ptr<DriveControls> pedal;
        std::shared_ptr<CompressorControls> compressor;
        std::shared_ptr<EQControls> eq;
        std::shared_ptr<DelayControls> delay;
        std::shared_ptr<ReverbControls> reverb;
        std::shared_ptr<ChorusControls> chorus;
        std::shared_ptr<PhaserControls> phaser;
        std::shared_ptr<FlangerControls> flanger;
        bool isPedal() const { return isPedalType(type); }
    };

    explicit Rack(AudioEngine&, const std::atomic<float>* interfaceInput = nullptr, bool secondLane = false);
    void prepare(ProcessingBlock::Spec);
    void stop();
    std::vector<Item> items() const;
    Key add(Type, bool front = false, NamStyle = NamStyle::amp);
    Key duplicate(const Key&);
    bool remove(const Key&);
    bool move(const Key&, int direction);
    bool moveTo(const Key&, int position);
    bool bypass(const Key&, bool);
    bool load(const Key&, const juce::File&);
    bool selectLite(const Key&, bool);
    juce::ValueTree pedalPreset(const Key&);
    bool applyPedalPreset(const Key&, const juce::ValueTree&);
    juce::ValueTree save() const;
    static void migrateNamCalibration(juce::ValueTree, bool enabled);
    static bool validState(const juce::ValueTree&);
    bool restore(const juce::ValueTree&);

private:
    struct Slot
    {
        Item item;
        SignalChain::Entry entry;
        bool prepared = false;
        uint64_t request = 0;
        juce::File activeFile;
        bool activeLite = false;
        double rate = 0;
        std::shared_ptr<const NamBlock::Indicator> indicator;
    };

public:
    class Staged
    {
        friend class Rack;
        std::vector<Slot> blocks;
        uint64_t epoch = 0;
    };
    juce::Result stage(const juce::ValueTree&, Staged&) const;
    static bool installPair(Rack&, Staged&, Rack&, Staged&);

private:
    static void attachModel(Slot&, std::unique_ptr<NamBlock>);
    void install(Staged&, uint64_t);
    uint64_t presetRevision = 0;
    Slot* find(const Key&);
    static juce::ValueTree encode(const Slot&);
    Slot decode(const juce::ValueTree&) const;
    void enqueue(Slot&);
    void publish();
    void work(std::stop_token);
    void loadNext(std::unique_lock<std::mutex>&, Slot&);

    AudioEngine& engine;
    const bool second;
    const std::atomic<float>* interfaceInput;
    mutable std::mutex mutex;
    std::vector<Slot> slots;
    ProcessingBlock::Spec spec {};
    bool running = false, dirty = false;
    uint64_t generation = 0, lifecycle = 0;
    std::jthread worker;
};
