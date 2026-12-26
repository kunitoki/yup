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

//==============================================================================

const YdspGraphDescription::Kernel* YdspGraphDescription::findProcessKernel (const String& processorName) const noexcept
{
    for (const auto& kernel : kernels)
        if (! kernel.isInit && kernel.processorName == processorName)
            return &kernel;

    return nullptr;
}

//==============================================================================

Result YdspGraphDescription::validate (std::vector<YdspPersistentState>* persistentSlots) const
{
    const auto fail = [] (const String& what)
    {
        return Result::fail ("Invalid graph description: " + what);
    };

    const auto isIndex = [] (int index, size_t count)
    {
        return index >= 0 && static_cast<size_t> (index) < count;
    };

    const auto typesOf = [] (const Processor& processor, YdspEndpointKind kind)
    {
        std::vector<YdspValueType> types;

        for (const auto& endpoint : processor.endpoints)
            if (endpoint.kind == kind)
                types.push_back (endpoint.type);

        return types;
    };

    for (const auto& kernel : kernels)
    {
        if (kernel.numInputs < 0 || kernel.numOutputs < 0 || kernel.stateScalarSize > kernel.stateSize)
            return fail ("the kernel of '" + kernel.processorName + "' has an invalid layout");

        for (const auto& transform : kernel.transforms)
        {
            if (kernel.isInit || kernel.batchFunction >= 0 || ! YdspTransform::supportsSize (transform.size))
                return fail ("invalid FFT plan in '" + kernel.processorName + "'");

            const auto real = static_cast<size_t> (transform.inverse ? transform.outputOffset : transform.inputOffset);
            const auto spectrum = static_cast<size_t> (transform.inverse ? transform.inputOffset : transform.outputOffset);
            const auto bytes = static_cast<size_t> (transform.size) * sizeof (float);
            const auto available = kernel.stateSize - kernel.stateScalarSize;

            if (transform.inputOffset < 0 || transform.outputOffset < 0 || real % alignof (float) != 0 || spectrum % alignof (float) != 0
                || kernel.stateScalarSize % alignof (float) != 0 || kernel.stateSize % alignof (float) != 0
                || real + bytes > available || spectrum + 2 * bytes > available
                || (real < spectrum + 2 * bytes && spectrum < real + bytes))
                return fail ("invalid FFT array layout in '" + kernel.processorName + "'");
        }

        if (kernel.batchFunction < 0)
            continue;

        if (kernel.batchVoiceWidth < 0 || kernel.batchVoiceWidth > 8 || kernel.batchFloat32Scalars < 0 || kernel.batchInt32Scalars < 0
            || (static_cast<size_t> (kernel.batchFloat32Scalars) + static_cast<size_t> (kernel.batchInt32Scalars)) * sizeof (float) > kernel.stateSize)
            return fail ("the cross-voice kernel of '" + kernel.processorName + "' has an invalid layout");
    }

    // The streams and parameters of each node, as its kernel sees them
    struct NodeLayout
    {
        const Kernel* kernel = nullptr;
        std::vector<YdspValueType> inputs, outputs, params;
        size_t numEndpoints = 0;
    };

    const auto numNodes = static_cast<int> (nodes.size());
    std::vector<NodeLayout> layouts (nodes.size());
    std::unordered_map<int, int> voiceCountOfGroup;
    uint64 stateBytes = 0;
    std::vector<YdspPersistentState> slots;
    size_t remaining = 65536;

    for (size_t n = 0; n < nodes.size(); ++n)
    {
        const auto& node = nodes[n];

        if (! isIndex (node.processor, processors.size()))
            return Result::fail ("Node '" + node.instanceName + "' has no processor");

        const auto& processor = processors[static_cast<size_t> (node.processor)];
        auto& layout = layouts[n];
        layout.kernel = findProcessKernel (processor.name);

        if (layout.kernel == nullptr)
            return Result::fail ("Unknown processor '" + processor.name + "' referenced in graph");

        layout.inputs = typesOf (processor, YdspEndpointKind::inputStream);
        layout.outputs = typesOf (processor, YdspEndpointKind::outputStream);
        layout.params = typesOf (processor, YdspEndpointKind::inputParameter);
        layout.numEndpoints = processor.endpoints.size();

        if (layout.inputs.size() < static_cast<size_t> (layout.kernel->numInputs)
            || layout.outputs.size() < static_cast<size_t> (layout.kernel->numOutputs))
            return fail ("processor '" + processor.name + "' declares fewer streams than its kernel uses");

        if (node.paramDefaults.size() != layout.params.size())
            return fail ("node '" + node.instanceName + "' has a default for " + String (static_cast<int> (node.paramDefaults.size()))
                         + " of its " + String (static_cast<int> (layout.params.size())) + " parameters");

        for (size_t index = 0; index < layout.params.size(); ++index)
            if (elementSizeBytes (node.paramDefaults[index].type) > elementSizeBytes (layout.params[index]))
                return fail ("a default of node '" + node.instanceName + "' is wider than its parameter");

        if (node.voiceCount < 1 || node.rateMultiplier < 1 || node.rateDivider < 1)
            return fail ("node '" + node.instanceName + "' has an invalid voice count or rate");

        if (node.rateMultiplier != 1 || node.rateDivider != 1)
        {
            const auto isFloat = [] (YdspValueType type) { return type == YdspValueType::float32Type; };
            if (! detail::YdspRateConverter::canConvert (node.rateMultiplier, node.rateDivider)
                || ! std::all_of (layout.inputs.begin(), layout.inputs.end(), isFloat)
                || ! std::all_of (layout.outputs.begin(), layout.outputs.end(), isFloat))
                return fail ("node '" + node.instanceName + "' has an unsupported rate conversion");
        }

        if (node.voiceGroupIndex >= 0
            && voiceCountOfGroup.try_emplace (node.voiceGroupIndex, node.voiceCount).first->second != node.voiceCount)
            return fail ("the nodes of a voice group differ in voice count");

        if (layout.kernel->stateSize > static_cast<size_t> (std::numeric_limits<int>::max()))
            return fail ("the state of the graph is too large");

        for (auto field : layout.kernel->persistentState)
        {
            if (node.voiceCount != 1 || node.rateMultiplier != 1 || node.rateDivider != 1)
                return fail ("Persistent state requires a single base-rate instance: " + node.instanceName);

            if (field.name.isEmpty() || field.arraySize < 0 || field.type < YdspValueType::float32Type || field.type > YdspValueType::boolType)
                return fail ("Invalid persistent state in " + node.instanceName);

            field.name = node.instanceName + "." + field.name;
            const auto width = static_cast<size_t> (elementSizeBytes (field.type));
            const auto count = static_cast<size_t> (jmax (1, field.arraySize));
            if (slots.size() >= 256 || field.name.getNumBytesAsUTF8() > 256 || count > remaining / width)
                return fail ("Persistent state exceeds 256 slots, 256 bytes per name or 64 KiB of data");

            const auto bytes = count * width;
            if (field.byteOffset > layout.kernel->stateSize || bytes > layout.kernel->stateSize - field.byteOffset)
                return fail ("Invalid persistent state layout: " + field.name);

            remaining -= bytes;
            field.byteOffset += static_cast<size_t> (stateBytes);
            slots.push_back (std::move (field));
        }

        stateBytes = ydspAlignStateBytes (stateBytes + static_cast<uint64> (layout.kernel->stateSize) * static_cast<uint64> (node.voiceCount));

        if (stateBytes > static_cast<uint64> (std::numeric_limits<int>::max()))
            return fail ("the state of the graph is too large");
    }

    std::sort (slots.begin(), slots.end(), [] (const auto& a, const auto& b) { return a.byteOffset < b.byteOffset; });
    for (size_t i = 1; i < slots.size(); ++i)
    {
        const auto& previous = slots[i - 1];
        const auto bytes = static_cast<size_t> (jmax (1, previous.arraySize) * elementSizeBytes (previous.type));
        if (slots[i].byteOffset - previous.byteOffset < bytes)
            return fail ("Overlapping persistent state: " + previous.name + " and " + slots[i].name);
    }

    std::sort (slots.begin(), slots.end(), [] (const auto& a, const auto& b) { return a.name < b.name; });
    for (size_t i = 1; i < slots.size(); ++i)
        if (slots[i - 1].name == slots[i].name)
            return fail ("Duplicate persistent state: " + slots[i].name);

    // A feedback region runs one frame at a time, retaining each bank's voice lanes.
    std::vector<int> positions (nodes.size(), -1);
    std::vector<int> lastInRegion (nodes.size(), -1);

    if (topoOrder.size() != nodes.size())
        return fail ("the processing order does not list every node once");

    for (size_t position = 0; position < topoOrder.size(); ++position)
    {
        const auto node = topoOrder[position];

        if (! isIndex (node, nodes.size()) || positions[static_cast<size_t> (node)] >= 0)
            return fail ("the processing order does not list every node once");

        positions[static_cast<size_t> (node)] = static_cast<int> (position);
        const int region = nodes[static_cast<size_t> (node)].feedbackRegion;
        if (region >= 0)
        {
            if (! isIndex (region, nodes.size()))
                return fail ("invalid feedback region");

            auto& last = lastInRegion[static_cast<size_t> (region)];
            if (last >= 0 && last + 1 != static_cast<int> (position))
                return fail ("a feedback region must run contiguously");
            last = static_cast<int> (position);
        }
    }

    for (const auto& [group, voiceCount] : voiceCountOfGroup)
    {
        if (voiceCount <= 1)
            continue;

        int first = numNodes, last = -1, members = 0;
        int region = -1;

        for (size_t n = 0; n < nodes.size(); ++n)
        {
            if (nodes[n].voiceGroupIndex != group)
                continue;

            if (members != 0 && region != nodes[n].feedbackRegion)
                return fail ("a voice bank cannot be split across feedback regions");
            region = nodes[n].feedbackRegion;
            first = std::min (first, positions[n]);
            last = std::max (last, positions[n]);
            ++members;
        }

        if (region < 0 && last - first + 1 != members)
            return fail ("the nodes of a voice group are not processed one after the other");
    }

    // Streams: a negative node is the boundary of the graph
    std::vector<std::vector<int>> numSources (nodes.size());
    std::vector<int> numOutputSources (outputStreamTypes.size(), 0);

    for (size_t n = 0; n < nodes.size(); ++n)
        numSources[n].assign (static_cast<size_t> (layouts[n].kernel->numInputs), 0);

    for (const auto& edge : edges)
    {
        if (edge.srcNode >= numNodes || edge.dstNode >= numNodes)
            return fail ("a stream connection names a node that does not exist");

        const auto* source = edge.srcNode < 0 ? &inputStreamTypes : &layouts[static_cast<size_t> (edge.srcNode)].outputs;
        const auto* destination = edge.dstNode < 0 ? &outputStreamTypes : &layouts[static_cast<size_t> (edge.dstNode)].inputs;
        const auto numSourceStreams = edge.srcNode < 0 ? source->size() : static_cast<size_t> (layouts[static_cast<size_t> (edge.srcNode)].kernel->numOutputs);
        const auto numDestinationStreams = edge.dstNode < 0 ? destination->size() : static_cast<size_t> (layouts[static_cast<size_t> (edge.dstNode)].kernel->numInputs);

        if (! isIndex (edge.srcStream, numSourceStreams) || ! isIndex (edge.dstStream, numDestinationStreams))
            return fail ("a stream connection names a stream that does not exist");

        if (elementSizeBytes ((*source)[static_cast<size_t> (edge.srcStream)]) != elementSizeBytes ((*destination)[static_cast<size_t> (edge.dstStream)]))
            return fail ("a stream connection joins streams of different types");

        if (edge.delaySamples < 0 || (edge.delaySamples > 0 && (*source)[static_cast<size_t> (edge.srcStream)] != YdspValueType::float32Type))
            return fail ("delayed connections require a positive float32 stream delay");

        if (edge.srcNode >= 0 && edge.dstNode >= 0)
        {
            const auto src = static_cast<size_t> (edge.srcNode);
            const auto dst = static_cast<size_t> (edge.dstNode);
            if (positions[src] >= positions[dst] && (edge.delaySamples == 0 || nodes[src].feedbackRegion < 0
                                                    || nodes[src].feedbackRegion != nodes[dst].feedbackRegion))
                return fail ("a backward stream connection requires a delayed feedback region");
        }

        if (edge.dstNode < 0)
            ++numOutputSources[static_cast<size_t> (edge.dstStream)];
        else
            ++numSources[static_cast<size_t> (edge.dstNode)][static_cast<size_t> (edge.dstStream)];
    }

    const auto hasNoSource = [] (int count)
    {
        return count == 0;
    };

    if (std::any_of (numOutputSources.begin(), numOutputSources.end(), hasNoSource))
        return fail ("an output stream of the graph is not connected");

    for (size_t n = 0; n < nodes.size(); ++n)
        if (std::any_of (numSources[n].begin(), numSources[n].end(), hasNoSource))
            return fail ("an input stream of node '" + nodes[n].instanceName + "' is not connected");

    // Parameters, meters and events
    if (inputValueDefaults.size() < inputValues.size())
        return fail ("a parameter of the graph has no default");

    for (size_t index = 0; index < inputValues.size(); ++index)
        if (elementSizeBytes (inputValueDefaults[index].type) > elementSizeBytes (inputValues[index].type))
            return fail ("a default of the graph is wider than its parameter");

    for (const auto& edge : valueEdges)
    {
        if (! isIndex (edge.srcParam, inputValues.size()) || ! isIndex (edge.dstNode, nodes.size())
            || ! isIndex (edge.dstParam, layouts[static_cast<size_t> (edge.dstNode)].params.size()))
            return fail ("a parameter connection is out of range");

        if (elementSizeBytes (inputValues[static_cast<size_t> (edge.srcParam)].type)
            != elementSizeBytes (layouts[static_cast<size_t> (edge.dstNode)].params[static_cast<size_t> (edge.dstParam)]))
            return fail ("a parameter connection joins parameters of different types");
    }

    for (const auto& edge : meterEdges)
        if (! isIndex (edge.srcNode, nodes.size()) || edge.srcMeter < 0 || ! isIndex (edge.dstMeter, outputValueNames.size()))
            return fail ("a meter connection is out of range");

    for (const auto& edge : eventEdges)
    {
        if (edge.srcNode >= numNodes || edge.dstNode >= numNodes)
            return fail ("an event connection names a node that does not exist");

        if (edge.srcNode >= 0 && edge.dstNode >= 0)
        {
            const auto src = static_cast<size_t> (edge.srcNode);
            const auto dst = static_cast<size_t> (edge.dstNode);
            if (positions[src] >= positions[dst] || (nodes[src].feedbackRegion >= 0 && nodes[src].feedbackRegion == nodes[dst].feedbackRegion))
                return fail ("event connections cannot feed back within a processing region");
        }

        const auto numSourceEndpoints = edge.srcNode < 0 ? eventInputNames.size() : layouts[static_cast<size_t> (edge.srcNode)].numEndpoints;

        if (! isIndex (edge.srcEndpoint, numSourceEndpoints))
            return fail ("an event connection names an endpoint that does not exist");
    }

    for (const auto& site : traceSites)
        if (site.types.size() > YdspTraceQueue::maxValues || site.parts.size() <= site.types.size())
            return fail ("a trace message does not match its values");

    if (persistentSlots != nullptr)
        *persistentSlots = std::move (slots);

    return Result::ok();
}

} // namespace yup
