#include "Presets.h"
#include "PluginProcessor.h"
#include <charconv>

namespace Presets
{
using namespace juce;

namespace
{
// Only chain routing belongs to a rack preset. Leave interface and tuner settings alone.
constexpr std::array routing { "monoInput", "gainA", "panA", "muteA", "bypassA",
                               "gainB", "panB", "muteB", "bypassB" };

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
    for (auto id : routing)
        result.setProperty(id, processor.parameters.getRawParameterValue(id)->load(), nullptr);
    return result;
}

Result recall(PluginProcessor& processor, const ValueTree& preset)
{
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
    for (auto id : routing)
    {
        const auto value = static_cast<float>(preset[id]);
        const auto& range = processor.parameters.getParameter(id)->getNormalisableRange();
        if (!preset.hasProperty(id) || !std::isfinite(value) || value < range.start || value > range.end)
            return invalid;
    }
    processor.rackB.restore(preset.getChild(1));
    processor.rack.restore(preset.getChild(0));
    for (auto id : routing)
    {
        auto* parameter = processor.parameters.getParameter(id);
        parameter->setValueNotifyingHost(parameter->convertTo0to1(static_cast<float>(preset[id])));
    }
    return Result::ok();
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
