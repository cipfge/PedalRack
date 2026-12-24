#include "Rack.h"
#include "../DSP/DistortionBlock.h"
#include "../DSP/OverdriveBlock.h"

namespace
{
const char* nodeName(Rack::Type type)
{
    switch (type)
    {
        case Rack::Type::nam: return "NAM";
        case Rack::Type::ir: return "IR";
        case Rack::Type::overdrive: return "Overdrive";
        case Rack::Type::reverb: return "Reverb";
        case Rack::Type::fuzz: return "Fuzz";
        case Rack::Type::chorus: return "Chorus";
        case Rack::Type::phaser: return "Phaser";
        case Rack::Type::flanger: return "Flanger";
        case Rack::Type::delay: return "AnalogDelay";
        case Rack::Type::eq: return "GraphicEQ";
        case Rack::Type::compressor: return "Compressor";
        case Rack::Type::distortion: return "Distortion";
    }
    jassertfalse;
    return "NAM";
}
}

Rack::Rack(AudioEngine& audio, NamCalibration refs, bool secondLane)
    : engine(audio), second(secondLane), calibration(refs), worker([this](std::stop_token stop) { work(stop); }) {}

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

Rack::Key Rack::add(Type type, bool front)
{
    std::scoped_lock lock(mutex);
    if (slots.size() >= SignalChain::capacity)
        return {};
    juce::ValueTree node(nodeName(type));
    node.setProperty("id", juce::Uuid().toString(), nullptr);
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
            std::filesystem::path(item.file.getFullPathName().toWideCharPointer()), item.lite, calibration);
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


juce::ValueTree Rack::encode(const Slot& slot)
{
    const auto& item = slot.item;
    juce::ValueTree node(nodeName(item.type));
    node.setProperty("id", item.key, nullptr);
    node.setProperty("bypass", item.bypass, nullptr);
    if (item.phaser)
        node.setProperty("speed", item.phaser->speed.load(), nullptr);
    else if (item.flanger)
    {
        node.setProperty("manual", item.flanger->manual.load(), nullptr);
        node.setProperty("width", item.flanger->width.load(), nullptr);
        node.setProperty("speed", item.flanger->speed.load(), nullptr);
        node.setProperty("regen", item.flanger->regen.load(), nullptr);
    }
    else if (item.chorus)
    {
        node.setProperty("rate", item.chorus->rate.load(), nullptr);
        node.setProperty("depth", item.chorus->depth.load(), nullptr);
    }
    else if (item.reverb)
    {
        node.setProperty("mode", item.reverb->mode.load(), nullptr);
        node.setProperty("level", item.reverb->level.load(), nullptr);
        node.setProperty("tone", item.reverb->tone.load(), nullptr);
        node.setProperty("time", item.reverb->time.load(), nullptr);
    }
    else if (item.delay)
    {
        node.setProperty("regen", item.delay->regen.load(), nullptr);
        node.setProperty("mix", item.delay->mix.load(), nullptr);
        node.setProperty("timeMs", item.delay->timeMs.load(), nullptr);
        node.setProperty("mod", item.delay->mod.load(), nullptr);
    }
    else if (item.eq)
    {
        for (size_t i = 0; i < EQControls::keys.size(); ++i)
            node.setProperty(EQControls::keys[i], item.eq->db[i].load(), nullptr);
    }
    else if (item.compressor)
    {
        node.setProperty("sensitivity", item.compressor->sensitivity.load(), nullptr);
        node.setProperty("level", item.compressor->levelDb.load(), nullptr);
    }
    else if (item.pedal)
    {
        if (item.type == Type::fuzz)
            node.setProperty("buffered", item.pedal->buffered.load(), nullptr);
        node.setProperty("drive", item.pedal->drive.load(), nullptr);
        if (item.type == Type::overdrive)
            node.setProperty("tone", item.pedal->tone.load(), nullptr);
        node.setProperty("level", item.pedal->levelDb.load(), nullptr);
    }
    else if (item.ir)
    {
        const auto state = item.ir->snapshot();
        node.setProperty("path", state.file.getFullPathName(), nullptr);
        node.setProperty("normalize", state.normalise, nullptr);
        node.setProperty("gain", item.ir->gainDb.load(), nullptr);
        node.setProperty("low", item.ir->lowCut.load(), nullptr);
        node.setProperty("high", item.ir->highCut.load(), nullptr);
    }
    else
    {
        node.setProperty("path", item.file.getFullPathName(), nullptr);
        node.setProperty("lite", item.lite, nullptr);
    }
    return node;
}

namespace
{
void applySettings(Rack::Item& item, const juce::ValueTree& node)
{
    const auto bounded = [&](const char* property, float low, float high)
    {
        const float value = static_cast<float>(node[property]);
        return std::isfinite(value) ? std::clamp(value, low, high) : 0.0f;
    };
    if (node.hasType("Phaser"))
    {
        if (node.hasProperty("speed")) item.phaser->speed = bounded("speed", 0, 10);
    }
    else if (node.hasType("Flanger"))
    {
        if (node.hasProperty("manual")) item.flanger->manual = bounded("manual", 0, 10);
        if (node.hasProperty("width")) item.flanger->width = bounded("width", 0, 10);
        if (node.hasProperty("speed")) item.flanger->speed = bounded("speed", 0, 10);
        if (node.hasProperty("regen")) item.flanger->regen = bounded("regen", 0, 10);
    }
    else if (node.hasType("Chorus"))
    {
        if (node.hasProperty("rate")) item.chorus->rate = bounded("rate", 0, 10);
        if (node.hasProperty("depth")) item.chorus->depth = bounded("depth", 0, 10);
    }
    else if (node.hasType("Reverb"))
    {
        if (node.hasProperty("mode")) item.reverb->mode = static_cast<int>(bounded("mode", 0, 7));
        if (node.hasProperty("level")) item.reverb->level = bounded("level", 0, 10);
        if (node.hasProperty("tone")) item.reverb->tone = bounded("tone", 0, 10);
        if (node.hasProperty("time")) item.reverb->time = bounded("time", 0, 10);
    }
    else if (node.hasType("AnalogDelay"))
    {
        if (node.hasProperty("regen")) item.delay->regen = bounded("regen", 0, 10);
        if (node.hasProperty("mix")) item.delay->mix = bounded("mix", 0, 10);
        if (node.hasProperty("timeMs")) item.delay->timeMs = std::max(20.0f, bounded("timeMs", 20, 600));
        item.delay->mod = static_cast<bool>(node["mod"]);
    }
    else if (node.hasType("GraphicEQ"))
    {
        for (size_t i = 0; i < EQControls::keys.size(); ++i)
            item.eq->db[i] = bounded(EQControls::keys[i], -15, 15);
    }
    else if (node.hasType("Compressor"))
    {
        const auto key = node.hasProperty("sensitivity") ? "sensitivity" : "sustain";
        if (node.hasProperty(key)) item.compressor->sensitivity = bounded(key, 0, 10);
        item.compressor->levelDb = bounded("level", -60, 12);
    }
    else if (node.hasType("Fuzz") || node.hasType("Overdrive") || node.hasType("Distortion"))
    {
        if (node.hasProperty("drive")) item.pedal->drive = bounded("drive", 0, 100);
        if (item.type == Rack::Type::fuzz)
            item.pedal->buffered = static_cast<bool>(node["buffered"]);
        if (item.type == Rack::Type::overdrive && node.hasProperty("tone"))
            item.pedal->tone = bounded("tone", 0, 100);
        item.pedal->levelDb = bounded("level", -60, 12);
    }
    else if (node.hasType("NAM"))
        item.lite = static_cast<bool>(node["lite"]);
    else if (item.ir)
    {
        item.ir->gainDb = bounded("gain", -60, 24);
        const auto low = bounded("low", 0, 1000);
        const auto high = bounded("high", 0, 20000);
        item.ir->lowCut = low >= 20 ? low : 0;
        item.ir->highCut = high >= 1000 ? high : 0;
        item.ir->normalise(static_cast<bool>(node["normalize"]));
    }
}
} // namespace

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

Rack::Slot Rack::decode(const juce::ValueTree& node)
{
    Slot slot;
    auto& item = slot.item;
    item.key = node["id"].toString();
    item.bypass = static_cast<bool>(node["bypass"]);
    const auto path = node["path"].toString();
    if (path.isNotEmpty())
        item.file = juce::File(path);
    if (node.hasType("Phaser"))
    {
        item.type = Type::phaser;
        auto block = std::make_unique<PhaserBlock>();
        item.phaser = block->controls;
        slot.entry = { block->getInstanceId(), std::move(block) };
    }
    else if (node.hasType("Flanger"))
    {
        item.type = Type::flanger;
        auto block = std::make_unique<FlangerBlock>();
        item.flanger = block->controls;
        slot.entry = { block->getInstanceId(), std::move(block) };
    }
    else if (node.hasType("Chorus"))
    {
        item.type = Type::chorus;
        auto block = std::make_unique<ChorusBlock>();
        item.chorus = block->controls;
        slot.entry = { block->getInstanceId(), std::move(block) };
    }
    else if (node.hasType("Reverb"))
    {
        item.type = Type::reverb;
        auto block = std::make_unique<ReverbBlock>();
        item.reverb = block->controls;
        slot.entry = { block->getInstanceId(), std::move(block) };
    }
    else if (node.hasType("AnalogDelay"))
    {
        item.type = Type::delay;
        auto block = std::make_unique<AnalogDelayBlock>();
        item.delay = block->controls;
        slot.entry = { block->getInstanceId(), std::move(block) };
    }
    else if (node.hasType("GraphicEQ"))
    {
        item.type = Type::eq;
        auto block = std::make_unique<GraphicEQBlock>();
        item.eq = block->controls;
        slot.entry = { block->getInstanceId(), std::move(block) };
    }
    else if (node.hasType("Compressor"))
    {
        item.type = Type::compressor;
        auto block = std::make_unique<CompressorBlock>();
        item.compressor = block->controls;
        slot.entry = { block->getInstanceId(), std::move(block) };
    }
    else if (node.hasType("Fuzz") || node.hasType("Overdrive") || node.hasType("Distortion"))
    {
        std::unique_ptr<DriveBlock> block;
        if (node.hasType("Fuzz"))
        {
            item.type = Type::fuzz;
            block = std::make_unique<FuzzBlock>();
        }
        else if (node.hasType("Distortion"))
        {
            item.type = Type::distortion;
            block = std::make_unique<DistortionBlock>();
        }
        else
        {
            item.type = Type::overdrive;
            block = std::make_unique<OverdriveBlock>();
        }
        item.pedal = block->controls;
        slot.entry = { block->getInstanceId(), std::move(block) };
    }
    else if (node.hasType("NAM"))
        item.type = Type::nam;
    else
    {
        item.type = Type::ir;
        auto block = std::make_unique<IRBlock>();
        item.ir = block->controls;
        slot.entry = { block->getInstanceId(), std::move(block) };
    }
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

bool Rack::validState(const juce::ValueTree& tree)
{
    if (!tree.hasType("Chain") || tree.getNumChildren() > static_cast<int>(SignalChain::capacity))
        return false;
    juce::StringArray keys;
    for (const auto node : tree)
    {
        const auto key = node["id"].toString();
        const auto path = node["path"].toString();
        const bool pedal = node.hasType("Flanger") || node.hasType("Phaser")
                        || node.hasType("Chorus") || node.hasType("Fuzz") || node.hasType("Reverb")
                        || node.hasType("AnalogDelay") || node.hasType("GraphicEQ")
                        || node.hasType("Compressor") || node.hasType("Overdrive") || node.hasType("Distortion");
        if ((!pedal && !node.hasType("NAM") && !node.hasType("IR")) || key.isEmpty()
            || (pedal && path.isNotEmpty())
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
                        std::filesystem::path(item.file.getFullPathName().toWideCharPointer()), item.lite, calibration));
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
