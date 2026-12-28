/*
  ==============================================================================

   This file is part of the YUP library.
   Copyright (c) 2026 - kunitoki@gmail.com

   YUP is an open source library subject to open-source licensing.

   The code included in this file is provided under the terms of the ISC license
   http://www.isc.org/downloads/software-support-policy/isc-license. Permission
   to use, copy, modify, and/or distribute this software for any purpose with or
   without fee is hereby granted provided that the above copyright notice and
   this permission notice appear in all copies.

   YUP IS PROVIDED "AS IS" WITHOUT ANY WARRANTY, AND ALL WARRANTIES, WHETHER
   EXPRESSED OR IMPLIED, INCLUDING MERCHANTABILITY AND FITNESS FOR PURPOSE, ARE
   DISCLAIMED.

  ==============================================================================
*/

namespace yup
{

size_t YdspAudioGraph::getScratchMemorySizeBytes() const noexcept
{
    return scratch.size();
}

YdspElementType YdspAudioGraph::getInputStreamType (int index) const noexcept
{
    if (index < 0 || static_cast<size_t> (index) >= inputStreamTypes.size())
        return YdspElementType::float32;

    return detail::toElementType (inputStreamTypes[static_cast<size_t> (index)]);
}

YdspElementType YdspAudioGraph::getOutputStreamType (int index) const noexcept
{
    if (index < 0 || static_cast<size_t> (index) >= outputStreamTypes.size())
        return YdspElementType::float32;

    return detail::toElementType (outputStreamTypes[static_cast<size_t> (index)]);
}

int YdspAudioGraph::getInputStreamCount() const noexcept
{
    return static_cast<int> (inputStreamTypes.size());
}

int YdspAudioGraph::getOutputStreamCount() const noexcept
{
    return static_cast<int> (outputStreamTypes.size());
}

int YdspAudioGraph::getEventInputCount() const noexcept
{
    return static_cast<int> (eventRouter.getEventInputNames().size());
}

String YdspAudioGraph::getEventInputName (int index) const noexcept
{
    if (index < 0 || static_cast<size_t> (index) >= eventRouter.getEventInputNames().size())
        return {};

    return eventRouter.getEventInputNames()[static_cast<size_t> (index)];
}

int YdspAudioGraph::getLatencySamples() const noexcept
{
    return latencySamples;
}

int YdspAudioGraph::getParameterCount() const noexcept
{
    return static_cast<int> (parameterBank.getParameterInfos().size());
}

const YdspParameterInfo& YdspAudioGraph::getParameterInfo (int slot) const noexcept
{
    static const YdspParameterInfo empty;

    const auto& infos = parameterBank.getParameterInfos();
    return slot >= 0 && static_cast<size_t> (slot) < infos.size() ? infos[static_cast<size_t> (slot)] : empty;
}

YdspElementType YdspAudioGraph::getParameterType (StringRef qualifiedName) const noexcept
{
    const auto slot = getParameterSlot (qualifiedName);

    return slot >= 0 ? detail::toElementType (parameterBank.getParameterType (slot)) : YdspElementType::float32;
}

bool YdspAudioGraph::hasParameter (StringRef qualifiedName) const noexcept
{
    return getParameterSlot (qualifiedName) >= 0;
}

float YdspAudioGraph::getParameter (StringRef qualifiedName) const noexcept
{
    return getParameterBySlot (getParameterSlot (qualifiedName));
}

float YdspAudioGraph::getParameterBySlot (int slot) const noexcept
{
    return parameterBank.readParameter<float> (slot, YdspValueType::float32Type);
}

void YdspAudioGraph::setParameter (StringRef qualifiedName, float value)
{
    setParameterBySlot (getParameterSlot (qualifiedName), value);
}

void YdspAudioGraph::setParameterBySlot (int slot, float value)
{
    queueParameter (slot, YdspValueType::float32Type, value);
}

double YdspAudioGraph::getDoubleParameter (StringRef qualifiedName) const noexcept
{
    return getDoubleParameterBySlot (getParameterSlot (qualifiedName));
}

double YdspAudioGraph::getDoubleParameterBySlot (int slot) const noexcept
{
    return parameterBank.readParameter<double> (slot, YdspValueType::float64Type);
}

void YdspAudioGraph::setDoubleParameter (StringRef qualifiedName, double value)
{
    setDoubleParameterBySlot (getParameterSlot (qualifiedName), value);
}

void YdspAudioGraph::setDoubleParameterBySlot (int slot, double value)
{
    queueParameter (slot, YdspValueType::float64Type, value);
}

int64_t YdspAudioGraph::getIntParameter (StringRef qualifiedName) const noexcept
{
    return getIntParameterBySlot (getParameterSlot (qualifiedName));
}

int64_t YdspAudioGraph::getIntParameterBySlot (int slot) const noexcept
{
    if (parameterBank.isParameter (slot, YdspValueType::int32Type))
        return parameterBank.readParameter<int32> (slot, YdspValueType::int32Type);
    if (parameterBank.isParameter (slot, YdspValueType::boolType))
        return parameterBank.readParameter<int32> (slot, YdspValueType::boolType) != 0;
    return parameterBank.readParameter<int64_t> (slot, YdspValueType::int64Type);
}

void YdspAudioGraph::setIntParameter (StringRef qualifiedName, int64_t value)
{
    setIntParameterBySlot (getParameterSlot (qualifiedName), value);
}

void YdspAudioGraph::setIntParameterBySlot (int slot, int64_t value)
{
    if (parameterBank.isParameter (slot, YdspValueType::int32Type))
        queueParameter (slot, YdspValueType::int32Type, static_cast<int32> (jlimit<int64> (std::numeric_limits<int32>::min(), std::numeric_limits<int32>::max(), value)));
    else if (parameterBank.isParameter (slot, YdspValueType::boolType))
        queueParameter (slot, YdspValueType::boolType, static_cast<int32> (value != 0));
    else
        queueParameter (slot, YdspValueType::int64Type, value);
}

int YdspAudioGraph::getParameterSlot (StringRef qualifiedName) const noexcept
{
    return parameterBank.findParameter (qualifiedName);
}

bool YdspAudioGraph::supportsSampleAccurateAutomation (int slot) const noexcept
{
    if (! parameterBank.isParameter (slot, YdspValueType::float32Type))
        return false;

    for (const auto& [nodeIndex, localIndex] : paramSlotToNode[static_cast<size_t> (slot)])
    {
        if (nodeIndex < 0 || localIndex < 0)
            continue;

        const auto& node = nodes[static_cast<size_t> (nodeIndex)];
        if (node.rateDivider != 1)
            return false;
    }

    return true;
}

uint64_t YdspAudioGraph::getDroppedEventCount() const noexcept
{
    return droppedEventCount.load (std::memory_order_relaxed);
}

size_t YdspAudioGraph::getMidiOutputBufferSizeBytes() const noexcept
{
    return report.prepared ? static_cast<size_t> (report.prepared->midiOutputBytes) : 0;
}

std::optional<int> YdspAudioGraph::midiOutputBytes (int requestedSlots) const noexcept
{
    // MidiBuffer grows its int-sized array by half plus alignment padding.
    constexpr size_t maxBytes = (std::numeric_limits<int>::max() - 8) / 3 * 2;
    constexpr size_t bytesPerEvent = 24; // six-byte header, F0, up to 16 data bytes, F7
    size_t bytes = 0;
    for (const auto& node : nodes)
    {
        size_t routes = 0;
        for (const auto& destinations : node.outputRouting)
        {
            const auto hostRoutes = std::count_if (destinations.begin(), destinations.end(), [] (const auto& route) { return route.dstNode < 0; });
            routes = std::max (routes, static_cast<size_t> (hostRoutes));
        }

        // Voices share both queues, drained once per node after all voices.
        const auto slots = requestedSlots > 0 ? static_cast<size_t> (requestedSlots) * 2
                                              : node.carryQueue.capacity() + node.outputEventQueue.entries.capacity();
        if (routes != 0 && slots > (maxBytes - bytes) / bytesPerEvent / routes)
            return std::nullopt;
        bytes += slots * routes * bytesPerEvent;
    }
    return static_cast<int> (bytes);
}

uint64_t YdspAudioGraph::getDroppedOutputEventCount() const noexcept
{
    uint64_t total = 0;

    for (const auto& node : nodes)
        total += node.outputEventQueue.droppedCount.load (std::memory_order_relaxed);

    return total;
}

int YdspAudioGraph::getOutputValueCount() const noexcept
{
    return static_cast<int> (parameterBank.getMeterNames().size());
}

int YdspAudioGraph::getOutputValueSlot (StringRef qualifiedName) const noexcept
{
    return parameterBank.findMeter (qualifiedName);
}

String YdspAudioGraph::getOutputValueName (int slot) const noexcept
{
    const auto& names = parameterBank.getMeterNames();
    return slot >= 0 && static_cast<size_t> (slot) < names.size() ? names[static_cast<size_t> (slot)] : String();
}

float YdspAudioGraph::getOutputValue (StringRef qualifiedName) const noexcept
{
    return getOutputValueBySlot (getOutputValueSlot (qualifiedName));
}

float YdspAudioGraph::getOutputValueBySlot (int slot) const noexcept
{
    return parameterBank.readMeter<float> (slot, YdspValueType::float32Type);
}

double YdspAudioGraph::getDoubleOutputValue (StringRef qualifiedName) const noexcept
{
    return getDoubleOutputValueBySlot (getOutputValueSlot (qualifiedName));
}

double YdspAudioGraph::getDoubleOutputValueBySlot (int slot) const noexcept
{
    return parameterBank.readMeter<double> (slot, YdspValueType::float64Type);
}

int64_t YdspAudioGraph::getIntOutputValue (StringRef qualifiedName) const noexcept
{
    return getIntOutputValueBySlot (getOutputValueSlot (qualifiedName));
}

int64_t YdspAudioGraph::getIntOutputValueBySlot (int slot) const noexcept
{
    // A meter is of one type, and reads as zero as any other
    if (const auto value = parameterBank.readMeter<int32> (slot, YdspValueType::int32Type); value != 0)
        return value;
    if (parameterBank.readMeter<int32> (slot, YdspValueType::boolType) != 0)
        return 1;
    return parameterBank.readMeter<int64_t> (slot, YdspValueType::int64Type);
}

int YdspAudioGraph::getActiveVoiceCount (StringRef nodeName) const noexcept
{
    const String name (nodeName);

    for (const auto& node : nodes)
    {
        if (node.instanceName != name)
            continue;

        const auto& group = voiceGroups[static_cast<size_t> (node.groupIndex)];

        int count = 0;

        for (int v = 0; v < group.voiceCount; ++v)
            if (! voiceIsIdle (node, v))
                ++count;

        return count;
    }

    for (const auto& group : voiceGroups)
    {
        if (group.name != name)
            continue;

        int activityMember = -1;

        for (const int member : group.members)
        {
            const auto& memberNode = nodes[static_cast<size_t> (member)];
            if (! memberNode.rateConverters.empty())
                return group.voiceCount;

            if (activityMember < 0 && memberNode.activityByteOffset >= 0)
                activityMember = member;
        }

        if (activityMember < 0)
            return group.getNumHeldVoices();

        const auto& node = nodes[static_cast<size_t> (activityMember)];

        int count = 0;

        for (int v = 0; v < group.voiceCount; ++v)
            if (! voiceIsIdle (node, v))
                ++count;

        return count;
    }

    return 0;
}

const YdspExecutionReport& YdspAudioGraph::getExecutionReport() const noexcept
{
    static YdspExecutionReport empty;

    return report;
}

const YdspDiagnostics& YdspAudioGraph::getDiagnostics() const noexcept
{
    static YdspDiagnostics empty;

    return diagnostics;
}

} // namespace yup
