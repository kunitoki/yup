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

namespace detail
{

double annotationValue (const YdspGraphDescription::Endpoint& endpoint, StringRef key, double fallback)
{
    for (const auto& [k, v] : endpoint.annotations)
        if (k == key)
            return v.getDoubleValue();

    return fallback;
}

String annotationString (const YdspGraphDescription::Endpoint& endpoint, StringRef key, String fallback)
{
    for (const auto& [k, v] : endpoint.annotations)
        if (k == key)
            return v;

    return fallback;
}

StringArray annotationValues (const YdspGraphDescription::Endpoint& endpoint, StringRef key)
{
    for (const auto& [k, v] : endpoint.annotations)
    {
        if (k != key)
            continue;

        StringArray values;

        for (const auto& token : StringArray::fromTokens (v, ",", ""))
        {
            const auto trimmed = token.trim();

            if (trimmed.isNotEmpty())
                values.add (trimmed);
        }

        return values;
    }

    return {};
}

std::optional<double> annotationOptionalValue (const YdspGraphDescription::Endpoint& endpoint, StringRef key)
{
    for (const auto& [k, v] : endpoint.annotations)
        if (k == key)
            return v.getDoubleValue();

    return std::nullopt;
}

bool annotationBool (const YdspGraphDescription::Endpoint& endpoint, StringRef key, bool fallback)
{
    for (const auto& [k, v] : endpoint.annotations)
        if (k == key)
            return v.trim().equalsIgnoreCase ("true") || v.getIntValue() != 0;

    return fallback;
}

double constDefaultAsDouble (const YdspConstValue& value)
{
    if (value.type == YdspValueType::boolType)
        return value.asBool ? 1.0 : 0.0;

    return isFloatValueType (value.type) ? value.asDouble : static_cast<double> (value.asInt);
}

YdspParameterInfo makeParameterInfo (const YdspGraphDescription::Endpoint& endpoint, const String& name, const YdspConstValue& defaultValue)
{
    YdspParameterInfo info;
    info.name = name;
    info.displayName = annotationString (endpoint, "name", endpoint.name);
    info.type = toElementType (endpoint.type);
    info.defaultValue = constDefaultAsDouble (defaultValue);
    info.minValue = annotationValue (endpoint, "min", 0.0);
    info.maxValue = annotationValue (endpoint, "max", 1.0);
    info.discreteValues = annotationValues (endpoint, "values");
    info.unit = annotationString (endpoint, "unit", {});
    info.stepSize = annotationValue (endpoint, "step", 0.0);
    info.style = annotationString (endpoint, "style", {});
    info.midValue = annotationOptionalValue (endpoint, "mid");
    info.bipolar = annotationBool (endpoint, "bipolar", false);

    return info;
}

/** Fails when a kernel or an event handler the description names is not in the table. */
Result checkKernels (const YdspGraphDescription& description, const std::vector<YdspCompiledKernel>& kernels)
{
    for (const auto& kernel : description.kernels)
    {
        const auto isMissing = [&] (int function)
        {
            return function < 0 || static_cast<size_t> (function) >= kernels.size() || ! kernels[static_cast<size_t> (function)].isValid();
        };

        if (isMissing (kernel.function) || (kernel.batchFunction >= 0 && isMissing (kernel.batchFunction)))
            return Result::fail ("Processor '" + kernel.processorName + "' has no kernel");

        for (const auto& table : kernel.eventHandlerTables)
            for (const auto handler : table.handlers)
                if (handler >= 0 && isMissing (handler))
                    return Result::fail ("Processor '" + kernel.processorName + "' has no handler for '" + table.inputName + "'");
    }

    return Result::ok();
}

/** Returns the name a host sees for a parameter or a meter of a node. A fused node stands
    for several nodes, and carries the names they had. */
String publicEndpointName (const std::vector<String>& publicNames, int index, const YdspGraphNode& node, const YdspGraphDescription::Endpoint& endpoint)
{
    if (static_cast<size_t> (index) < publicNames.size())
        return publicNames[static_cast<size_t> (index)];

    return node.instanceName + "." + endpoint.name;
}

/** Creates the node of a described node: its kernels, event handlers and stream layout. */
YdspGraphNode makeGraphNode (const YdspGraphDescription& description, const YdspGraphDescription::Node& node, const std::vector<YdspCompiledKernel>& kernels)
{
    const auto& processor = description.processors[static_cast<size_t> (node.processor)];

    YdspGraphNode runtimeNode;
    runtimeNode.instanceName = node.instanceName;
    runtimeNode.processorName = processor.name;
    runtimeNode.feedbackRegion = node.feedbackRegion;

    const auto* kernelInfo = description.findProcessKernel (processor.name);

    runtimeNode.kernel = kernels[static_cast<size_t> (kernelInfo->function)];
    runtimeNode.overwritesOutputs = kernelInfo->overwritesOutputs;
    runtimeNode.readsOverwrittenInputs = kernelInfo->readsOverwrittenInputs;
    runtimeNode.numInputs = kernelInfo->numInputs;
    runtimeNode.numOutputs = kernelInfo->numOutputs;
    runtimeNode.numParams = kernelInfo->numParams;
    runtimeNode.numParamOuts = kernelInfo->numParamOuts;
    runtimeNode.stateSize = kernelInfo->stateSize;
    runtimeNode.stateScalarSize = kernelInfo->stateScalarSize;
    runtimeNode.activityByteOffset = kernelInfo->activityByteOffset;
    runtimeNode.rateMultiplier = node.rateMultiplier;
    runtimeNode.rateDivider = node.rateDivider;

    if (! kernelInfo->transforms.empty())
    {
        std::unordered_map<int, std::shared_ptr<FFTProcessor<float>>> engines;
        for (const auto& transform : kernelInfo->transforms)
        {
            auto& engine = engines[transform.size];
            if (! engine)
                engine = std::make_shared<FFTProcessor<float>> (transform.size);

            runtimeNode.transforms.push_back ({ engine, transform.inputOffset, transform.outputOffset, transform.inverse });
        }
    }

    if (YdspRateConverter::canConvert (node.rateMultiplier, node.rateDivider))
    {
        runtimeNode.rateConverters.reserve (static_cast<size_t> (node.voiceCount));
        for (int v = 0; v < node.voiceCount; ++v)
            runtimeNode.rateConverters.emplace_back (node.rateMultiplier, node.rateDivider, kernelInfo->numInputs, kernelInfo->numOutputs, kernelInfo->overwritesOutputs);
    }

    runtimeNode.voiceCount = node.voiceCount;
    runtimeNode.isEventDriven = node.isEventDriven;
    runtimeNode.isMidiOnly = node.isMidiOnly;

    if (runtimeNode.feedbackRegion < 0 && runtimeNode.voiceCount >= 4 && runtimeNode.rateMultiplier == 1 && runtimeNode.rateDivider == 1
        && kernelInfo->batchFunction >= 0)
    {
        runtimeNode.batchKernel = kernels[static_cast<size_t> (kernelInfo->batchFunction)];
        runtimeNode.batchVoiceWidth = kernelInfo->batchVoiceWidth;
        runtimeNode.batchAutomation = kernelInfo->batchAutomation;
        runtimeNode.batchFloat32Scalars = kernelInfo->batchFloat32Scalars;
        runtimeNode.batchInt32Scalars = kernelInfo->batchInt32Scalars;
    }
    // One event binding per input event endpoint this processor declares,
    // keyed by its local position (not by any graph port) - the handler
    // table for that input is the processor's, shared by every node
    // instantiating it. Which graph input or node feeds this slot, if
    // any, is a separate question resolved entirely through explicit
    // connections (see the event-edge routing table below).
    int localEventInputSlot = 0;

    for (const auto& eventInput : processor.endpoints)
    {
        if (eventInput.kind != YdspEndpointKind::inputEvent)
            continue;

        const auto table = std::find_if (kernelInfo->eventHandlerTables.begin(),
                                         kernelInfo->eventHandlerTables.end(),
                                         [&] (const YdspGraphDescription::EventHandlerTable& candidate)
                                         {
            return candidate.inputName == eventInput.name;
        });

        if (table != kernelInfo->eventHandlerTables.end())
        {
            YdspGraphNode::EventInputBinding binding;
            binding.eventInputSlot = localEventInputSlot;

            for (size_t shape = 0; shape < binding.handlers.size(); ++shape)
                if (table->handlers[shape] >= 0)
                    binding.handlers[shape] = kernels[static_cast<size_t> (table->handlers[shape])];

            runtimeNode.eventInputs.push_back (std::move (binding));
        }

        ++localEventInputSlot;
    }

    runtimeNode.voicePendingCalls.assign (static_cast<size_t> (runtimeNode.voiceCount), {});

    // Element sizes and types per stream, from the processor's endpoint
    // types. The sizes drive buffer arithmetic; the types drive the mix
    // path, which cannot tell int32 from float32 by width alone.
    for (const auto& endpoint : processor.endpoints)
    {
        const auto type = endpoint.type;

        if (endpoint.kind == YdspEndpointKind::inputStream)
        {
            runtimeNode.inputElemSizes.push_back (elementSizeBytes (type));
            runtimeNode.inputElemTypes.push_back (type);
        }
        else if (endpoint.kind == YdspEndpointKind::outputStream)
        {
            runtimeNode.outputElemSizes.push_back (elementSizeBytes (type));
            runtimeNode.outputElemTypes.push_back (type);
        }
    }

    runtimeNode.inputConnectionStart.assign (static_cast<size_t> (runtimeNode.numInputs) + 1, 0);
    runtimeNode.inputMixPtrs.assign (static_cast<size_t> (runtimeNode.numInputs), nullptr);
    runtimeNode.outputSlotBuffer.assign (static_cast<size_t> (runtimeNode.numOutputs), -2);
    runtimeNode.outputSlotScratch.assign (static_cast<size_t> (runtimeNode.numOutputs), -1);
    runtimeNode.outputSlotGraphOut.assign (static_cast<size_t> (runtimeNode.numOutputs), 0);

    return runtimeNode;
}

} // namespace detail

//==============================================================================

ResultValue<std::unique_ptr<YdspAudioGraph>> YdspAudioGraph::create (const YdspGraphDescription& description,
                                                                     const std::vector<YdspCompiledKernel>& kernels,
                                                                     std::unique_ptr<detail::YdspKernelOwner> kernelOwner)
{
    std::unique_ptr<YdspAudioGraph> graph (new YdspAudioGraph());

    if (const auto built = graph->build (description, kernels); built.failed())
        return makeResultValueFail (built.getErrorMessage());

    graph->kernelOwner = std::move (kernelOwner);
    if (graph->kernelOwner == nullptr)
        graph->report.unknownCosts.add ("optimizerIR");

    return makeResultValueOk (std::move (graph));
}

//==============================================================================

Result YdspAudioGraph::build (const YdspGraphDescription& description, const std::vector<YdspCompiledKernel>& kernels)
{
    if (const auto validated = description.validate (&persistentSlots); validated.failed())
        return validated;

    if (const auto checked = detail::checkKernels (description, kernels); checked.failed())
        return checked;

    traceQueue.sites = description.traceSites;
    inputStreamTypes = description.inputStreamTypes;
    outputStreamTypes = description.outputStreamTypes;
    latencySamples = description.latencySamples;
    topoOrder = description.topoOrder;

    eventRouter.setEventInputs (description.eventInputNames);

    buildNodes (description, kernels);
    buildVoiceGroups (description);
    buildEventRoutes (description);
    buildStreamConnections (description);
    buildParameters (description);
    buildMeters (description);

    parameterBank.finishBuilding();
    eventRouter.buildEventRouteBuckets();
    report.describeGraph (description);

    return Result::ok();
}

//==============================================================================

void YdspAudioGraph::buildNodes (const YdspGraphDescription& description, const std::vector<YdspCompiledKernel>& kernels)
{
    nodes.reserve (description.nodes.size());

    for (const auto& node : description.nodes)
        nodes.push_back (detail::makeGraphNode (description, node, kernels));

    // One-shot init kernels
    for (const auto& info : description.kernels)
    {
        if (! info.isInit)
            continue;

        for (auto& node : nodes)
            if (node.processorName == info.processorName)
                node.initKernel = kernels[static_cast<size_t> (info.function)];
    }
}

void YdspAudioGraph::buildVoiceGroups (const YdspGraphDescription& description)
{
    voiceGroups.clear();
    voiceGroups.reserve (nodes.size());

    std::unordered_map<int, int> groupIndexByStamp;

    for (size_t n = 0; n < nodes.size(); ++n)
    {
        auto& node = nodes[n];
        const auto& describedNode = description.nodes[n];
        const int stamp = describedNode.voiceGroupIndex;

        int groupIndex = -1;

        const auto addGroup = [&] (const String& name)
        {
            voiceGroups.emplace_back (name, describedNode.voiceCount, describedNode.voiceMode, describedNode.stealing, describedNode.monoPriority);
            voiceGroups.back().members.push_back (static_cast<int> (n));
        };

        if (stamp < 0)
        {
            groupIndex = static_cast<int> (voiceGroups.size());

            addGroup (describedNode.instanceName);
        }
        else
        {
            const auto found = groupIndexByStamp.find (stamp);

            if (found == groupIndexByStamp.end())
            {
                groupIndex = static_cast<int> (voiceGroups.size());
                groupIndexByStamp[stamp] = groupIndex;

                const auto dot = describedNode.instanceName.lastIndexOfChar ('.');
                addGroup (dot > 0 ? describedNode.instanceName.substring (0, dot) : describedNode.instanceName);
            }
            else
            {
                groupIndex = found->second;
                voiceGroups[static_cast<size_t> (groupIndex)].members.push_back (static_cast<int> (n));
            }
        }

        node.groupIndex = groupIndex;
    }

    // A polyphonic group member whose outputs never leave the group is never
    // read through runtimeOutputs (its consumers read voiceScratch inside the
    // group's voice loop), so the runtime can skip summing its voices into
    // runtimeOutputs. Any edge to the graph boundary or to a node outside the
    // group marks the member as a boundary member.
    for (size_t n = 0; n < nodes.size(); ++n)
    {
        const auto& describedNode = description.nodes[n];

        if (describedNode.voiceGroupIndex < 0)
            continue;

        bool boundary = false;

        for (const auto& edge : description.edges)
        {
            if (edge.srcNode != static_cast<int> (n))
                continue;

            const int dstGroup = edge.dstNode >= 0 ? description.nodes[static_cast<size_t> (edge.dstNode)].voiceGroupIndex : -1;

            if (edge.dstNode < 0 || edge.fromVoiceMix || dstGroup != describedNode.voiceGroupIndex)
            {
                boundary = true;
                break;
            }
        }

        nodes[n].accumulatesToRuntimeOutputs = boundary;
    }
}

void YdspAudioGraph::buildEventRoutes (const YdspGraphDescription& description)
{
    // edge.dstEndpoint is already the destination's own local input-event
    // slot (its position among that processor's declared input events), so
    // it is used directly - no more indirection through a per-node graph-port
    // mapping.
    for (const auto& edge : description.eventEdges)
    {
        Node::RoutedEventEdge routed;
        routed.compensationSamples = edge.compensationSamples;
        routed.dstEventInputIndex = edge.dstEndpoint;

        if (edge.dstNode >= 0)
        {
            routed.dstNode = edge.dstNode;
        }
        else
        {
            routesEventsToHost = true;
        }

        if (edge.srcNode >= 0)
        {
            auto& srcNode = nodes[static_cast<size_t> (edge.srcNode)];

            if (srcNode.outputRouting.size() <= static_cast<size_t> (edge.srcEndpoint))
                srcNode.outputRouting.resize (static_cast<size_t> (edge.srcEndpoint) + 1);

            srcNode.outputRouting[static_cast<size_t> (edge.srcEndpoint)].push_back (routed);
        }
        else
        {
            eventRouter.addGraphInputRoute (edge.srcEndpoint, routed);
        }
    }
}

void YdspAudioGraph::buildStreamConnections (const YdspGraphDescription& description)
{
    //
    // Any destination may be fed by several edges, so this is built by counting
    // then placing rather than by assignment: count per slot, prefix-sum into
    // the CSR start arrays, then walk the edges once more placing each at its
    // slot's running cursor. That last pass is a *counting sort*, deliberately
    // not std::sort, which is not stable - the summation order of a mix point is
    // observable (float addition does not associate), and it is defined as the
    // order the edges appear in description.edges.
    //
    // That order is deterministic per patch but is NOT "the order the patch
    // author wrote them": inlineSubgraphs appends spliced edges after the kept
    // ones, and fuseNodeChains rebuilds the list. Deterministic is the whole
    // guarantee.
    const auto numGraphOutputs = static_cast<int> (outputStreamTypes.size());

    graphOutputSourceStart.assign (static_cast<size_t> (numGraphOutputs) + 1, 0);
    graphOutputDirect.assign (static_cast<size_t> (numGraphOutputs), false);

    for (const auto& edge : description.edges)
    {
        if (edge.dstNode >= 0)
            ++nodes[static_cast<size_t> (edge.dstNode)].inputConnectionStart[static_cast<size_t> (edge.dstStream) + 1];
        else
            ++graphOutputSourceStart[static_cast<size_t> (edge.dstStream) + 1];
    }

    for (auto& node : nodes)
        for (size_t s = 1; s < node.inputConnectionStart.size(); ++s)
            node.inputConnectionStart[s] += node.inputConnectionStart[s - 1];

    for (size_t o = 1; o < graphOutputSourceStart.size(); ++o)
        graphOutputSourceStart[o] += graphOutputSourceStart[o - 1];

    for (auto& node : nodes)
        node.inputConnections.assign (static_cast<size_t> (node.inputConnectionStart.back()), {});

    graphOutputSources.assign (static_cast<size_t> (graphOutputSourceStart.back()), {});

    // Running write cursor per slot, seeded from the starts.
    std::vector<std::vector<int>> nodeCursors (nodes.size());

    for (size_t n = 0; n < nodes.size(); ++n)
        nodeCursors[n] = nodes[n].inputConnectionStart;

    auto graphOutputCursors = graphOutputSourceStart;

    for (const auto& edge : description.edges)
    {
        StreamConnection connection;
        connection.srcNode = edge.srcNode;
        connection.srcIndex = edge.srcStream;
        connection.delaySamples = edge.delaySamples;

        if (edge.srcNode >= 0 && edge.dstNode >= 0)
        {
            const auto& srcNode = description.nodes[static_cast<size_t> (edge.srcNode)];
            const auto& dstNode = description.nodes[static_cast<size_t> (edge.dstNode)];

            connection.readsVoiceScratch = (! edge.fromVoiceMix && srcNode.voiceGroupIndex >= 0
                                            && srcNode.voiceGroupIndex == dstNode.voiceGroupIndex
                                            && srcNode.voiceCount > 1);

            if (connection.readsVoiceScratch)
            {
                nodes[static_cast<size_t> (edge.srcNode)].hasIntraGroupOutputs = true;
                nodes[static_cast<size_t> (edge.dstNode)].hasIntraGroupInputs = true;
            }
        }

        if (edge.dstNode >= 0)
        {
            auto& dstNode = nodes[static_cast<size_t> (edge.dstNode)];
            auto& cursor = nodeCursors[static_cast<size_t> (edge.dstNode)][static_cast<size_t> (edge.dstStream)];
            dstNode.inputConnections[static_cast<size_t> (cursor++)] = std::move (connection);
        }
        else
        {
            auto& cursor = graphOutputCursors[static_cast<size_t> (edge.dstStream)];
            graphOutputSources[static_cast<size_t> (cursor++)] = std::move (connection);
        }
    }

    // ---- Direct-write fast path ----
    // Count each node output's destinations first: whether an output may be
    // written straight into a host buffer depends on how many places read it,
    // which is not knowable from any single edge.
    std::vector<std::vector<int>> outputDestCounts (nodes.size());

    for (size_t n = 0; n < nodes.size(); ++n)
        outputDestCounts[n].assign (static_cast<size_t> (nodes[n].numOutputs), 0);

    for (const auto& edge : description.edges)
        if (edge.srcNode >= 0)
            ++outputDestCounts[static_cast<size_t> (edge.srcNode)][static_cast<size_t> (edge.srcStream)];

    for (int o = 0; o < numGraphOutputs; ++o)
    {
        const auto first = graphOutputSourceStart[static_cast<size_t> (o)];
        const auto last = graphOutputSourceStart[static_cast<size_t> (o) + 1];

        if (last - first != 1)
            continue;

        const auto& source = graphOutputSources[static_cast<size_t> (first)];

        if (source.srcNode < 0 || source.delaySamples != 0)
            continue;

        if (outputDestCounts[static_cast<size_t> (source.srcNode)][static_cast<size_t> (source.srcIndex)] != 1)
            continue;

        graphOutputDirect[static_cast<size_t> (o)] = true;

        auto& srcNode = nodes[static_cast<size_t> (source.srcNode)];
        srcNode.outputSlotBuffer[static_cast<size_t> (source.srcIndex)] = -1;
        srcNode.outputSlotGraphOut[static_cast<size_t> (source.srcIndex)] = o;
    }
}

void YdspAudioGraph::buildParameters (const YdspGraphDescription& description)
{
    // Layout: graph input values first, then one contiguous byte block per
    // node. Slots can have heterogeneous element sizes (f32/f64/i32/i64).
    for (size_t i = 0; i < description.inputValues.size(); ++i)
    {
        const auto& endpoint = description.inputValues[i];
        const auto& defaultValue = description.inputValueDefaults[i];
        const auto slot = parameterBank.addParameter (endpoint.type);

        parameterBank.addParameterInfo (detail::makeParameterInfo (endpoint, endpoint.name, defaultValue));
        parameterBank.setParameterName (endpoint.name, slot);
        parameterBank.setParameterDefault (slot, defaultValue);
    }

    paramSlotToNode.assign (description.inputValues.size(), std::vector<std::pair<int, int>> {});

    for (size_t n = 0; n < nodes.size(); ++n)
    {
        auto& node = nodes[n];
        node.paramOffset = parameterBank.getParameterBlockSize();
        node.paramByteOffsets.clear();

        const auto* processor = &description.processors[static_cast<size_t> (description.nodes[n].processor)];

        // A fused node stands for several original nodes, so it carries the
        // host-visible name of each parameter rather than letting it be derived
        // from its own (synthesized) instance name.
        const auto& publicNames = description.nodes[n].paramPublicNames;

        int paramIndex = 0;

        for (const auto& endpoint : processor->endpoints)
        {
            if (endpoint.kind != YdspEndpointKind::inputParameter)
                continue;

            const auto& defaultValue = description.nodes[n].paramDefaults[static_cast<size_t> (paramIndex)];
            const auto name = detail::publicEndpointName (publicNames, paramIndex, node, endpoint);

            node.paramByteOffsets.push_back (parameterBank.getParameterBlockSize() - node.paramOffset);

            // Is this parameter connected from a graph parameter?
            bool connected = false;

            for (const auto& valueEdge : description.valueEdges)
            {
                if (valueEdge.dstNode == static_cast<int> (n) && valueEdge.dstParam == paramIndex)
                {
                    // The graph parameter's slot is authoritative; the driver
                    // copies it into the node's block before each process call.
                    parameterBank.setParameterName (name, valueEdge.srcParam);
                    node.paramCopies.emplace_back (valueEdge.srcParam, paramIndex);
                    connected = true;

                    // Route the graph param's slot to this node as well, so
                    // automation under the graph-param name lands here too. The
                    // graph param may drive several nodes, so this appends.
                    paramSlotToNode[static_cast<size_t> (valueEdge.srcParam)].push_back ({ static_cast<int> (n), paramIndex });

                    break;
                }
            }

            // A connected node parameter is *aliased* by its graph parameter:
            // it shares the graph slot, so only the graph parameter appears in
            // the host-UI enumeration (no separate phantom entry). A slot of its
            // own would shift the ones after it away from that enumeration.
            if (connected)
            {
                parameterBank.addDrivenParameter (endpoint.type, defaultValue);
            }
            else
            {
                const auto slot = parameterBank.addParameter (endpoint.type);

                parameterBank.addParameterInfo (detail::makeParameterInfo (endpoint, name, defaultValue));
                parameterBank.setParameterName (name, slot);
                parameterBank.setParameterDefault (slot, defaultValue);

                // The audio-thread automation path writes into the node block.
                paramSlotToNode.push_back ({ { static_cast<int> (n), paramIndex } });
            }

            ++paramIndex;
        }
    }
}

void YdspAudioGraph::buildMeters (const YdspGraphDescription& description)
{
    for (size_t n = 0; n < nodes.size(); ++n)
    {
        auto& node = nodes[n];
        node.paramOutOffset = parameterBank.getMeterBlockSize();

        const auto* processor = &description.processors[static_cast<size_t> (description.nodes[n].processor)];

        // As with the parameters above: a fused node carries the host-visible
        // name of each meter, because it stands for several original nodes.
        const auto& publicNames = description.nodes[n].meterPublicNames;

        int meterIndex = 0;

        for (const auto& endpoint : processor->endpoints)
        {
            if (endpoint.kind != YdspEndpointKind::outputParameter)
                continue;

            if (node.voiceCount > 1 && (endpoint.type == YdspValueType::float32Type || endpoint.type == YdspValueType::float64Type))
            {
                const auto policy = detail::annotationString (endpoint, "aggregate", {});
                if (policy == "peak" || policy == "sum")
                    node.voiceMeters.push_back ({ parameterBank.getMeterBlockSize() - node.paramOutOffset, endpoint.type, policy == "peak" });
            }

            const auto slot = parameterBank.addMeter (endpoint.type, detail::publicEndpointName (publicNames, meterIndex, node, endpoint));

            // A meter routed to graph-scope `output parameter`s is seen by a host
            // under those graph-level names, which replace the qualified one.
            bool renamed = false;

            for (const auto& meterEdge : description.meterEdges)
            {
                if (meterEdge.srcNode != static_cast<int> (n) || meterEdge.srcMeter != meterIndex)
                    continue;

                const auto& name = description.outputValueNames[static_cast<size_t> (meterEdge.dstMeter)];

                if (renamed)
                    parameterBank.addMeterAlias (name, slot);
                else
                    parameterBank.setMeterName (name, slot);

                renamed = true;
            }

            ++meterIndex;
        }

        node.numParamOuts = meterIndex;
    }
}

} // namespace yup
