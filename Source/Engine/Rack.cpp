#include "Rack.h"
#include <stdexcept>
#include <type_traits>
#include "../DSP/DistortionBlock.h"
#include "../DSP/OverdriveBlock.h"
#include "../DSP/BluesOverdriveBlock.h"
#include "../DSP/TransparentOverdriveBlock.h"
#include "../DSP/HighGainDistortionBlock.h"
#include "../DSP/MetalDistortionBlock.h"

namespace
{
using Type = Rack::Type;
using Item = Rack::Item;

template <typename Block, auto member>
SignalChain::Entry createBlock(Item& item)
{
    auto block = std::make_unique<Block>();
    item.*member = block->controls;
    return { block->getInstanceId(), std::move(block) };
}

struct Registration
{
    Type type;
    const char* name;
    SignalChain::Entry (*create)(Item&);
};

// Names are persisted in host sessions and user presets. NAM needs a file before construction.
constexpr Registration blocks[] {
    { Type::nam, "NAM", nullptr },
    { Type::ir, "IR", createBlock<IRBlock, &Item::ir> },
    { Type::overdrive, "Overdrive", createBlock<OverdriveBlock, &Item::pedal> },
    { Type::distortion, "Distortion", createBlock<DistortionBlock, &Item::pedal> },
    { Type::bluesOverdrive, "BluesOverdrive", createBlock<BluesOverdriveBlock, &Item::pedal> },
    { Type::transparentOverdrive, "TransparentOverdrive", createBlock<TransparentOverdriveBlock, &Item::pedal> },
    { Type::highGainDistortion, "HighGainDistortion", createBlock<HighGainDistortionBlock, &Item::pedal> },
    { Type::metalDistortion, "MetalDistortion", createBlock<MetalDistortionBlock, &Item::pedal> },
    { Type::compressor, "Compressor", createBlock<CompressorBlock, &Item::compressor> },
    { Type::eq, "GraphicEQ", createBlock<GraphicEQBlock, &Item::eq> },
    { Type::reverb, "Reverb", createBlock<ReverbBlock, &Item::reverb> },
    { Type::fuzz, "Fuzz", createBlock<FuzzBlock, &Item::pedal> },
    { Type::chorus, "Chorus", createBlock<ChorusBlock, &Item::chorus> },
    { Type::phaser, "Phaser", createBlock<PhaserBlock, &Item::phaser> },
    { Type::flanger, "Flanger", createBlock<FlangerBlock, &Item::flanger> },
    { Type::delay, "AnalogDelay", createBlock<AnalogDelayBlock, &Item::delay> }
};

const Registration* lookup(const juce::ValueTree& node)
{
    for (const auto& block : blocks)
        if (node.hasType(block.name))
            return &block;
    return nullptr;
}

const char* nodeName(Type type)
{
    for (const auto& block : blocks)
        if (block.type == type)
            return block.name;
    throw std::invalid_argument("Unknown rack block type");
}
}

Rack::Rack(AudioEngine& audio, const std::atomic<float>* reference, bool secondLane)
    : engine(audio), second(secondLane), interfaceInput(reference), worker([this](std::stop_token stop) { work(stop); }) {}

Rack::Slot* Rack::find(const Key& key)
{
    for (auto& slot : slots)
        if (slot.item.key == key)
            return &slot;
    return nullptr;
}

void Rack::prepare(ProcessingBlock::Spec next)
{
    std::scoped_lock lock(mutex);
    ++lifecycle;
    if (running)
    {
        if (second) engine.chain(true).stop();
        else engine.stop();
    }
    running = false;
    publish();
    spec = next;
    if (second) engine.chain(true).prepare(spec);
    else engine.prepare(spec);
    running = true;
}

void Rack::stop()
{
    std::scoped_lock lock(mutex);
    ++lifecycle;
    if (second) engine.chain(true).stop();
    else engine.stop();
    running = false;
    publish();
}

void Rack::publish()
{
    auto& chain = engine.chain(second);
    if (!dirty || !chain.collectRetired())
        return;

    std::vector<std::reference_wrapper<SignalChain::Entry>> entries;
    entries.reserve(slots.size());
    for (auto& slot : slots)
    {
        auto& entry = slot.entry;
        if (!entry.incoming && entry.id == 0)
            continue; // Empty or missing NAM contributes no DSP.
        if (entry.incoming)
        {
            entry.incoming->setBypassed(slot.item.bypass);
            if (running && !slot.prepared && slot.item.type != Type::nam)
                entry.incoming->prepare(spec);
        }
        entries.emplace_back(entry);
    }

    // Rack is the sole structural producer. The consumer cannot make a settled chain busy.
    const bool success = chain.publishRack(entries, presetRevision);
    jassert(success);
    dirty = !success;
}

void Rack::enqueue(Slot& slot)
{
    slot.request = ++generation;
    slot.item.loading = slot.item.file != juce::File();
    slot.item.status.clear();
}

Rack::Key Rack::add(Type type, bool front, NamStyle style)
{
    std::scoped_lock lock(mutex);
    if (slots.size() >= SignalChain::capacity)
        return {};
    juce::ValueTree node(nodeName(type));
    node.setProperty("id", juce::Uuid().toString(), nullptr);
    if (type == Type::nam)
    {
        node.setProperty("eqEnabled", true, nullptr);
        if (style == NamStyle::pedal)
            node.setProperty("pedalCapture", true, nullptr);
    }
    if (type == Type::ir)
    {
        node.setProperty("low", IRControls::defaultLowCut, nullptr);
        node.setProperty("high", IRControls::defaultHighCut, nullptr);
    }
    const auto inserted = slots.insert(front ? slots.begin() : slots.end(), decode(node));
    dirty = dirty || type != Type::nam;
    publish();
    return inserted->item.key;
}

Rack::Key Rack::duplicate(const Key& key)
{
    std::scoped_lock lock(mutex);
    auto* original = find(key);
    if (!original || slots.size() >= SignalChain::capacity)
        return {};
    auto node = encode(*original);
    node.setProperty("id", juce::Uuid().toString(), nullptr);
    auto copy = decode(node);
    if (copy.item.type == Type::nam)
        enqueue(copy);
    const auto id = copy.item.key;
    slots.insert(slots.begin() + (original - slots.data()) + 1, std::move(copy));
    dirty = true;
    publish();
    return id;
}

bool Rack::remove(const Key& key)
{
    std::scoped_lock lock(mutex);
    if (!std::erase_if(slots, [&](const Slot& s) { return s.item.key == key; }))
        return false;
    dirty = true;
    publish();
    return true;
}

bool Rack::move(const Key& key, int direction)
{
    std::scoped_lock lock(mutex);
    auto* slot = find(key);
    if (!slot || (direction != 1 && direction != -1))
        return false;
    const auto target = static_cast<size_t>(slot - slots.data() + direction);
    if (target >= slots.size())
        return false;
    std::swap(*slot, slots[target]);
    dirty = true;
    publish();
    return true;
}

bool Rack::moveTo(const Key& key, int position)
{
    std::scoped_lock lock(mutex);
    auto* source = find(key);
    if (!source || position < 0 || position >= static_cast<int>(slots.size()))
        return false;
    auto* target = &slots[static_cast<size_t>(position)];
    if (source == target)
        return false;
    if (source < target)
        std::rotate(source, source + 1, target + 1);
    else
        std::rotate(target, source, source + 1);
    dirty = true;
    publish();
    return true;
}

bool Rack::bypass(const Key& key, bool value)
{
    std::scoped_lock lock(mutex);
    if (auto* slot = find(key))
    {
        slot->item.bypass = value;
        if (slot->entry.id && !slot->entry.incoming)
            engine.chain(second).setBypassed(slot->entry.id, value);
        return true;
    }
    return false;
}

bool Rack::load(const Key& key, const juce::File& file)
{
    std::scoped_lock lock(mutex);
    auto* slot = find(key);
    if (!slot || slot->item.isPedal() || file == juce::File())
        return false;
    if (slot->item.ir)
        slot->item.ir->load(file);
    else
    {
        slot->item.file = file;
        enqueue(*slot);
    }
    return true;
}

bool Rack::selectLite(const Key& key, bool lite)
{
    std::scoped_lock lock(mutex);
    auto* slot = find(key);
    if (!slot || !slot->item.a2 || slot->item.loading)
        return false;
    slot->item.lite = lite;
    enqueue(*slot);
    return true;
}

std::vector<Rack::Item> Rack::items() const
{
    std::scoped_lock lock(mutex);
    std::vector<Item> result;
    for (const auto& slot : slots)
    {
        auto item = slot.item;
        if (item.ir)
        {
            const auto state = item.ir->snapshot();
            item.file = state.file;
            item.loading = state.loading;
            item.status = state.error.isEmpty() ? state.metadata : state.error + " " + state.metadata;
        }
        else if (item.status.isEmpty() && slot.indicator)
        {
            if (slot.indicator->load() == NamBlock::Status::converting)
                item.status = "Resampling to " + juce::String(slot.rate, 0) + " Hz";
            if (slot.indicator->load() == NamBlock::Status::failed)
                item.status = "Dry - processing failed";
        }
        if (item.status.isEmpty() && slot.entry.incoming && running)
            item.status = "Waiting for audio: " + item.file.getFileName();
        result.push_back(std::move(item));
    }
    return result;
}

void Rack::work(std::stop_token stop)
{
    while (!stop.stop_requested())
    {
        {
            std::unique_lock lock(mutex);
            if (dirty)
                publish();
            else if (engine.chain(second).collectRetired() && running && engine.laneRestoring(second))
            {
                const auto ready = [](const Slot& slot)
                {
                    if (slot.item.bypass)
                        return true;
                    if (slot.item.ir)
                    {
                        const auto state = slot.item.ir->snapshot();
                        return !state.loading && state.error.isEmpty();
                    }
                    return !slot.item.loading && slot.item.status.isEmpty()
                        && (!slot.indicator || slot.indicator->load() != NamBlock::Status::failed);
                };
                if (std::all_of(slots.begin(), slots.end(), ready))
                    engine.holdRestore(false, second);
            }
            if (running)
                for (auto& slot : slots)
                    if (slot.item.type == Type::nam && slot.item.loading)
                    {
                        loadNext(lock, slot);
                        break;
                    }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}

void Rack::loadNext(std::unique_lock<std::mutex>& lock, Slot& source)
{
    const auto request = source.request;
    const auto item = source.item;
    const auto epoch = lifecycle;
    const auto config = spec;
    lock.unlock();
    std::unique_ptr<NamBlock> model;
    juce::String error;
    try
    {
        model = std::make_unique<NamBlock>(
            std::filesystem::path(item.file.getFullPathName().toWideCharPointer()), item.lite,
            NamCalibration { item.inputCalibration, interfaceInput, item.outputMode }, item.namEQ);
        model->setBypassed(item.bypass);
        model->prepare(config);
        if (model->status()->load() == NamBlock::Status::failed)
            error = "Cannot prepare model";
    }
    catch (const std::exception& e)
    {
        error = "Cannot load " + item.file.getFileName() + ": " + juce::String::fromUTF8(e.what());
    }
    lock.lock();
    auto* slot = find(item.key);
    if (!slot || slot->request != request || epoch != lifecycle)
        return;
    if (error.isNotEmpty())
    {
        slot->item.status = error;
        slot->item.loading = false;
        if (slot->indicator)
        {
            slot->item.file = slot->activeFile;
            slot->item.lite = slot->activeLite;
        }
        return;
    }
    attachModel(*slot, std::move(model));
    dirty = true;
    publish();
}

void Rack::attachModel(Slot& slot, std::unique_ptr<NamBlock> model)
{
    slot.item.loading = false;
    slot.item.levels = model->levels();
    slot.item.a2 = model->supportsA2();
    slot.item.lite = slot.item.lite && slot.item.a2;
    slot.activeLite = slot.item.lite;
    slot.activeFile = slot.item.file;
    slot.indicator = model->status();
    slot.rate = model->expectedRate();
    // Keep the published ID until the chain can crossfade its replacement.
    slot.entry.incoming = std::move(model);
}


namespace
{
enum class Missing { keep, zero };

template <typename Field>
void pedalFields(const Item& item, Field field)
{
    if (item.phaser)
        field("speed", item.phaser->speed);
    else if (item.flanger)
    {
        field("manual", item.flanger->manual);
        field("width", item.flanger->width);
        field("speed", item.flanger->speed);
        field("regen", item.flanger->regen);
    }
    else if (item.chorus)
    {
        field("rate", item.chorus->rate);
        field("depth", item.chorus->depth);
    }
    else if (item.reverb)
    {
        field("mode", item.reverb->mode, 0, 7);
        field("level", item.reverb->level);
        field("tone", item.reverb->tone);
        field("time", item.reverb->time);
    }
    else if (item.delay)
    {
        field("regen", item.delay->regen);
        field("mix", item.delay->mix);
        field("timeMs", item.delay->timeMs, 20, 600);
        field("mod", item.delay->mod);
    }
    else if (item.eq)
    {
        for (size_t i = 0; i < EQControls::keys.size(); ++i)
            field(EQControls::keys[i], item.eq->db[i], -15, 15, Missing::zero);
    }
    else if (item.compressor)
    {
        field("sensitivity", item.compressor->sensitivity, 0, 10, Missing::keep, "sustain");
        field("level", item.compressor->levelDb, -60, 12, Missing::zero);
    }
    else if (item.pedal)
    {
        if (item.type == Type::fuzz)
            field("buffered", item.pedal->buffered);
        field("drive", item.pedal->drive, 0, 100);
        if (item.type == Type::overdrive || item.type == Type::transparentOverdrive || item.type == Type::bluesOverdrive)
            field("tone", item.pedal->tone, 0, 100);
        else if (item.type == Type::highGainDistortion)
            field("filter", item.pedal->tone, 0, 100);
        else if (item.type == Type::metalDistortion)
        {
            field("low", item.pedal->tone, 0, 100);
            field("middle", item.pedal->middle, 0, 100);
            field("midFrequency", item.pedal->midFrequency, 0, 100);
            field("high", item.pedal->high, 0, 100);
        }
        field("level", item.pedal->levelDb, -60, 12, Missing::zero);
    }
}

float bounded(const juce::ValueTree& node, const char* key, float low, float high)
{
    const float value = static_cast<float>(node[key]);
    return std::clamp(std::isfinite(value) ? value : 0.0f, low, high);
}

void applySettings(Item& item, const juce::ValueTree& node)
{
    if (item.isPedal())
    {
        pedalFields(item, [&]<typename T>(const char* key, std::atomic<T>& control,
                                          float low = 0, float high = 10,
                                          Missing missing = Missing::keep, const char* legacy = nullptr)
        {
            if constexpr (std::is_same_v<T, bool>)
                control = static_cast<bool>(node[key]);
            else
            {
                if (legacy && !node.hasProperty(key))
                    key = legacy;
                if (missing == Missing::zero || node.hasProperty(key))
                    control = static_cast<T>(bounded(node, key, low, high));
            }
        });
    }
    else if (item.ir)
    {
        item.ir->gainDb = bounded(node, "gain", -60, 24);
        const auto low = bounded(node, "low", 0, 1000);
        const auto high = bounded(node, "high", 0, 20000);
        item.ir->lowCut = low >= 20 ? low : 0;
        item.ir->highCut = high >= 1000 ? high : 0;
        item.ir->lowSlope = IRControls::validSlope(static_cast<int>(node["lowSlope"]));
        item.ir->highSlope = IRControls::validSlope(static_cast<int>(node["highSlope"]));
        item.ir->inverted = static_cast<bool>(node["inverted"]);
        item.ir->setLength(static_cast<int>(node["irLength"]));
        item.ir->normalise(static_cast<bool>(node["normalize"]));
    }
    else
        item.lite = static_cast<bool>(node["lite"]);
}
} // namespace

juce::ValueTree Rack::encode(const Slot& slot)
{
    const auto& item = slot.item;
    juce::ValueTree node(nodeName(item.type));
    node.setProperty("id", item.key, nullptr);
    node.setProperty("bypass", item.bypass, nullptr);
    if (item.isPedal())
        pedalFields(item, [&](const char* key, const auto& control, auto...)
        {
            node.setProperty(key, control.load(), nullptr);
        });
    else if (item.ir)
    {
        const auto state = item.ir->snapshot();
        node.setProperty("path", state.file.getFullPathName(), nullptr);
        node.setProperty("lowSlope", item.ir->lowSlope.load(), nullptr);
        node.setProperty("highSlope", item.ir->highSlope.load(), nullptr);
        node.setProperty("inverted", item.ir->inverted.load(), nullptr);
        node.setProperty("irLength", state.length, nullptr);
        node.setProperty("normalize", state.normalise, nullptr);
        node.setProperty("gain", item.ir->gainDb.load(), nullptr);
        node.setProperty("low", item.ir->lowCut.load(), nullptr);
        node.setProperty("high", item.ir->highCut.load(), nullptr);
    }
    else
    {
        node.setProperty("path", item.file.getFullPathName(), nullptr);
        node.setProperty("lite", item.lite, nullptr);
        if (item.namStyle == NamStyle::pedal)
            node.setProperty("pedalCapture", true, nullptr);
        node.setProperty("inputCalibration", item.inputCalibration->load(), nullptr);
        node.setProperty("outputMode", static_cast<int>(item.outputMode->load()), nullptr);
        node.setProperty("eqEnabled", item.namEQ->enabled.load(), nullptr);
        for (size_t i = 0; i < NamEQControls::keys.size(); ++i)
            node.setProperty(NamEQControls::keys[i], item.namEQ->knobs[i].load(), nullptr);
    }
    return node;
}

juce::ValueTree Rack::pedalPreset(const Key& key)
{
    std::scoped_lock lock(mutex);
    auto* slot = find(key);
    if (!slot || !slot->item.isPedal())
        return {};
    auto node = encode(*slot);
    node.removeProperty("id", nullptr);
    node.removeProperty("bypass", nullptr);
    return node;
}

bool Rack::applyPedalPreset(const Key& key, const juce::ValueTree& node)
{
    std::scoped_lock lock(mutex);
    auto* slot = find(key);
    if (!slot || !slot->item.isPedal() || !node.hasType(nodeName(slot->item.type)))
        return false;
    // Keep live filter histories and let the existing parameter smoothers ramp.
    applySettings(slot->item, node);
    return true;
}

Rack::Slot Rack::decode(const juce::ValueTree& node) const
{
    Slot slot;
    auto& item = slot.item;
    item.key = node["id"].toString();
    item.bypass = static_cast<bool>(node["bypass"]);
    const auto path = node["path"].toString();
    if (path.isNotEmpty())
        item.file = juce::File(path);
    const auto* registration = lookup(node);
    if (!registration)
        throw std::invalid_argument("Unknown rack block name");
    item.type = registration->type;
    if (item.type == Type::nam)
    {
        item.namStyle = static_cast<bool>(node["pedalCapture"]) ? NamStyle::pedal : NamStyle::amp;
        item.inputCalibration = std::make_shared<std::atomic<bool>>(static_cast<bool>(node["inputCalibration"]));
        const int mode = node.getProperty("outputMode", 0);
        item.outputMode = std::make_shared<NamOutputControl>(static_cast<NamOutput>(mode));
        item.namEQ = std::make_shared<NamEQControls>();
        item.namEQ->enabled = static_cast<bool>(node["eqEnabled"]);
        for (size_t i = 0; i < NamEQControls::keys.size(); ++i)
            if (node.hasProperty(NamEQControls::keys[i]))
                item.namEQ->knobs[i] = bounded(node, NamEQControls::keys[i], 0, 10);
    }
    if (registration->create)
        slot.entry = registration->create(item);
    applySettings(item, node);
    if (item.ir && item.file != juce::File())
        item.ir->load(item.file);
    return slot;
}

juce::ValueTree Rack::save() const
{
    std::scoped_lock lock(mutex);
    juce::ValueTree tree("Chain");
    for (const auto& slot : slots)
        tree.appendChild(encode(slot), nullptr);
    return tree;
}

void Rack::migrateNamCalibration(juce::ValueTree chain, bool enabled)
{
    for (auto node : chain)
        if (node.hasType("NAM") && !node.hasProperty("inputCalibration"))
        {
            node.setProperty("inputCalibration", enabled, nullptr);
            if (!node.hasProperty("outputMode"))
                node.setProperty("outputMode", enabled ? 1 : 0, nullptr);
        }
}

bool Rack::validState(const juce::ValueTree& tree)
{
    if (!tree.hasType("Chain") || tree.getNumChildren() > static_cast<int>(SignalChain::capacity))
        return false;
    juce::StringArray keys;
    for (const auto node : tree)
    {
        const auto key = node["id"].toString();
        const auto path = node["path"].toString();
        const auto* registration = lookup(node);
        if (node.hasType("NAM") && node.hasProperty("inputCalibration"))
        {
            const auto enabled = node["inputCalibration"].toString();
            if (enabled != "0" && enabled != "1")
                return false;
        }
        if (node.hasType("NAM") && node.hasProperty("outputMode"))
        {
            const auto mode = node["outputMode"].toString();
            if (mode != "0" && mode != "1" && mode != "2")
                return false;
        }
        if (!registration || key.isEmpty()
            || (isPedalType(registration->type) && path.isNotEmpty())
            || (path.isNotEmpty() && !juce::File::isAbsolutePath(path))
            || keys.contains(key))
            return false;
        keys.add(key);
    }
    return true;
}

bool Rack::restore(const juce::ValueTree& tree)
{
    if (!validState(tree))
        return false;
    std::vector<Slot> next;
    for (const auto node : tree)
        next.push_back(decode(node));
    std::scoped_lock lock(mutex);
    ++lifecycle;
    engine.holdRestore(std::any_of(next.begin(), next.end(), [](const Slot& slot)
    {
        return !slot.item.bypass && slot.item.file != juce::File();
    }), second);
    slots = std::move(next);
    for (auto& slot : slots)
        if (slot.item.type == Type::nam)
            enqueue(slot);
    dirty = true;
    publish();
    return true;
}


juce::Result Rack::stage(const juce::ValueTree& tree, Staged& next) const
{
    ProcessingBlock::Spec config;
    {
        std::scoped_lock lock(mutex);
        next.epoch = lifecycle;
        config = running ? spec : ProcessingBlock::Spec { 48000, 512, 2 };
    }
    next.blocks.clear();
    for (const auto node : tree)
    {
        try
        {
            auto slot = decode(node);
            auto& item = slot.item;
            if (item.file != juce::File())
            {
                if (item.ir)
                    static_cast<IRBlock&>(*slot.entry.incoming).prime();
                else
                    attachModel(slot, std::make_unique<NamBlock>(
                        std::filesystem::path(item.file.getFullPathName().toWideCharPointer()), item.lite,
                        NamCalibration { item.inputCalibration, interfaceInput, item.outputMode }, item.namEQ));
            }
            if (auto* block = slot.entry.incoming.get())
            {
                block->setBypassed(item.bypass);
                block->prepare(config);
                if (slot.indicator && slot.indicator->load() == NamBlock::Status::failed)
                    return juce::Result::fail("Cannot prepare " + item.file.getFileName());
                slot.prepared = true;
            }
            next.blocks.push_back(std::move(slot));
        }
        catch (const std::exception& error)
        {
            return juce::Result::fail("Cannot prepare " + node["path"].toString() + "\n"
                                      + juce::String::fromUTF8(error.what()));
        }
    }
    return juce::Result::ok();
}

bool Rack::installPair(Rack& a, Staged& left, Rack& b, Staged& right)
{
    std::scoped_lock lock(a.mutex, b.mutex);
    if (left.epoch != a.lifecycle || right.epoch != b.lifecycle)
        return false;
    const auto revision = a.engine.beginPreset();
    a.install(left, revision);
    b.install(right, revision);
    return true;
}

void Rack::install(Staged& next, uint64_t revision)
{
    ++lifecycle;
    presetRevision = revision;
    slots.swap(next.blocks);
    engine.holdRestore(false, second);
    dirty = true;
    publish();
}
