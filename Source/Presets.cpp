#include "Presets.h"
#include "PluginProcessor.h"
#include <charconv>

namespace Presets
{
using namespace juce;

namespace
{
// Older rack presets contain routing only. Interface dBu and tuner pitch remain global.
struct RackParameter
{
    const char* id;
    bool optional = false;
};

constexpr RackParameter rackParameters[] {
    { "monoInput" }, { "gainA" }, { "panA" }, { "muteA" }, { "bypassA" },
    { "gainB" }, { "panB" }, { "muteB" }, { "bypassB" },
    { "inputGain", true }, { "gateEnabled", true }, { "gateThreshold", true },
    { "gateAttack", true }, { "gateRelease", true }, { "gateHysteresis", true }, { "outputGain", true }
};

bool validNumbers(const ValueTree& data)
{
    for (int i = 0; i < data.getNumProperties(); ++i)
    {
        const auto key = data.getPropertyName(i);
        if (key == Identifier("id") || key == Identifier("path"))
            continue;
        const auto value = data[key].toString();
        const auto* start = value.toRawUTF8();
        const auto* end = start + value.getNumBytesAsUTF8();
        float number = 0;
        const auto parsed = std::from_chars(start, end, number);
        if (parsed.ec != std::errc() || parsed.ptr != end || !std::isfinite(number))
            return false;
    }
    return true;
}
}

ValueTree capture(PluginProcessor& processor)
{
    ValueTree result("RackPreset");
    result.appendChild(processor.rack.save(), nullptr);
    result.appendChild(processor.rackB.save(), nullptr);
    for (auto param : rackParameters)
        result.setProperty(param.id, processor.parameters.getRawParameterValue(param.id)->load(), nullptr);
    return result;
}

Result PreparedRack::prepare(PluginProcessor& processor, const ValueTree& preset)
{
    settings = {};
    const auto invalid = Result::fail("Invalid rack preset.");
    if (!preset.hasType("RackPreset") || preset.getNumChildren() != 2 || !validNumbers(preset))
        return invalid;
    for (auto chain : preset)
    {
        if (!Rack::validState(chain))
            return invalid;
        for (auto node : chain)
        {
            if (node.getNumChildren() != 0 || !validNumbers(node))
                return invalid;
            const auto path = node["path"].toString();
            if (path.isNotEmpty() && !File(path).existsAsFile())
                return Result::fail("Missing file\n" + path);
        }
    }
    for (auto [id, optional] : rackParameters)
    {
        if (optional && !preset.hasProperty(id))
            continue;
        const auto value = static_cast<float>(preset[id]);
        const auto& range = processor.parameters.getParameter(id)->getNormalisableRange();
        if (!preset.hasProperty(id) || !std::isfinite(value) || value < range.start || value > range.end)
            return invalid;
    }
    auto snapshot = preset.createCopy();
    if (snapshot.hasProperty("namCalibration"))
    {
        const auto enabled = static_cast<float>(snapshot["namCalibration"]);
        if (enabled != 0 && enabled != 1)
            return invalid;
        for (auto chain : snapshot)
            Rack::migrateNamCalibration(chain, enabled == 1);
    }
    if (auto result = processor.rack.stage(snapshot.getChild(0), a); result.failed())
        return result;
    if (auto result = processor.rackB.stage(snapshot.getChild(1), b); result.failed())
        return result;
    settings = snapshot;
    return Result::ok();
}

Result PreparedRack::commit(PluginProcessor& processor)
{
    if (!settings.isValid() || !Rack::installPair(processor.rack, a, processor.rackB, b))
        return Result::fail("Audio configuration changed during loading. Please reload the preset.");
    for (auto param : rackParameters)
    {
        const auto id = param.id;
        if (!settings.hasProperty(id))
            continue;
        auto* parameter = processor.parameters.getParameter(id);
        const auto target = parameter->convertTo0to1(static_cast<float>(settings[id]));
        if (parameter->getValue() != target)
            parameter->setValueNotifyingHost(target);
    }
    processor.engine.endPreset();
    settings = {};
    return Result::ok();
}

Result recall(PluginProcessor& processor, const ValueTree& preset)
{
    PreparedRack next;
    if (auto result = next.prepare(processor, preset); result.failed())
        return result;
    return next.commit(processor);
}

Result write(const File& file, const ValueTree& data)
{
    ValueTree root("PedalRackPreset", { { "version", 1 } });
    root.appendChild(data.createCopy(), nullptr);
    if (auto xml = root.createXml(); xml && xml->writeTo(file))
        return Result::ok();
    return Result::fail("Could not save " + file.getFullPathName());
}

ValueTree read(const File& file)
{
    if (file.getSize() > 1024 * 1024)
        return {};
    if (auto xml = XmlDocument::parse(file); xml && xml->hasTagName("PedalRackPreset")
        && xml->getIntAttribute("version") == 1 && xml->getNumChildElements() == 1)
    {
        auto data = ValueTree::fromXml(*xml->getFirstChildElement());
        if (data.hasType("RackPreset") || (data.getNumChildren() == 0 && data.getNumProperties() > 0
            && !data.hasProperty("path") && !data.hasProperty("id") && validNumbers(data)))
            return data;
    }
    return {};
}
}
