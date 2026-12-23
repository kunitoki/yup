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

namespace
{

std::unordered_map<String, int> nodeArraySizes (const YdspGraphDecl& decl)
{
    std::unordered_map<String, int> sizes;
    for (const auto& node : decl.nodes)
        if (node.arraySize > 0)
            sizes.emplace (node.instanceName, node.arraySize);
    return sizes;
}

const YdspEndpointDecl* findEndpoint (const YdspAnalyzedNode& node, const String& name)
{
    for (const auto& endpoint : node.endpoints())
        if (endpoint.name == name)
            return &endpoint;

    return nullptr;
}

} // namespace

void YdspSemanticAnalyzer::analyzeConnectionsForm (const YdspGraphDecl& decl, YdspAnalyzedGraph& graph, const std::unordered_map<String, int>& nodeIndexByName)
{
    const auto arraySizes = nodeArraySizes (decl);

    std::vector<YdspConnection> expanded;
    for (const auto& connection : decl.connections)
    {
        const auto width = [&] (const String& path, int index, int channel, bool& expandBus)
        {
            const auto dot = path.indexOfChar ('.');
            const auto* owner = &decl;
            int nodes = 0;
            if (dot >= 0)
            {
                const auto name = path.substring (0, dot);
                const auto it = arraySizes.find (name);
                const int size = it == arraySizes.end() ? 0 : it->second;
                if (index >= size)
                    error (connection.location, size == 0 ? "Node '" + name + "' is not an array"
                                                         : "Node array index out of range for '" + name + "'");
                if (index < 0)
                    nodes = size;

                const auto node = nodeIndexByName.find (name);
                owner = node == nodeIndexByName.end() ? nullptr : graph.nodes[static_cast<size_t> (node->second)].subgraph;
            }

            int channels = 0;
            if (owner != nullptr)
            {
                const auto bus = owner->streamWidths.find (path.substring (dot + 1));
                if (bus != owner->streamWidths.end())
                    channels = bus->second;
            }
            if (channel >= channels)
                error (connection.location, "Stream channel index out of range for '" + path + "'");

            expandBus = channel < 0 && channels > 0;
            if (expandBus && nodes > 0)
                error (connection.location, "Select a node or channel when connecting an array of stream buses");

            return expandBus ? channels : nodes;
        };

        bool sourceBus = false, destBus = false;
        const int sources = width (connection.sourcePath, connection.sourceIndex, connection.sourceChannel, sourceBus);
        const int destinations = width (connection.destPath, connection.destIndex, connection.destChannel, destBus);
        if (sources && destinations && sources != destinations)
            error (connection.location, "Connected node arrays and stream buses must have the same size");

        const int count = std::max ({ 1, sources, destinations });
        if (expanded.size() + static_cast<size_t> (count) > YdspInputLimits::maxGraphConnections)
            error (connection.location, "Graph exceeds the expanded connection limit");

        if (diagnostics.hasErrors())
            return;

        for (int i = 0; i < count; ++i)
        {
            auto& edge = expanded.emplace_back (connection);
            if (sources && ! sourceBus)
                edge.sourceIndex = i;
            if (destinations && ! destBus)
                edge.destIndex = i;
            if (sourceBus || connection.sourceChannel >= 0)
                edge.sourcePath += "[" + String (sourceBus ? i : connection.sourceChannel) + "]";
            if (destBus || connection.destChannel >= 0)
                edge.destPath += "[" + String (destBus ? i : connection.destChannel) + "]";
        }
    }

    for (const auto& connection : expanded)
    {
        const auto& sourcePath = connection.sourcePath;
        const auto& destPath = connection.destPath;

        // ---- Resolve source ----
        const YdspEndpointDecl* sourceEndpoint = nullptr;
        int sourceNode = -1;

        if (const auto dot = sourcePath.indexOfChar ('.'); dot >= 0)
        {
            const auto nodeName = sourcePath.substring (0, dot);
            const auto endpointName = sourcePath.substring (dot + 1);

            const auto it = nodeIndexByName.find (nodeName);

            if (it == nodeIndexByName.end())
            {
                error (connection.location, "Unknown node '" + nodeName + "'");
                continue;
            }

            sourceNode = it->second + std::max (0, connection.sourceIndex);
            sourceEndpoint = findEndpoint (graph.nodes[static_cast<size_t> (sourceNode)], endpointName);

            if (sourceEndpoint == nullptr)
            {
                error (connection.location, "Node '" + nodeName + "' has no endpoint '" + endpointName + "'");
                continue;
            }
        }
        else
        {
            for (const auto* endpoint : graph.inputStreams)
            {
                if (endpoint->name == sourcePath)
                {
                    sourceEndpoint = endpoint;
                    break;
                }
            }

            if (sourceEndpoint == nullptr)
            {
                for (const auto* endpoint : graph.inputValues)
                {
                    if (endpoint->name == sourcePath)
                    {
                        sourceEndpoint = endpoint;
                        break;
                    }
                }
            }

            if (sourceEndpoint == nullptr)
            {
                for (const auto* endpoint : graph.inputEvents)
                {
                    if (endpoint->name == sourcePath)
                    {
                        sourceEndpoint = endpoint;
                        break;
                    }
                }
            }

            if (sourceEndpoint == nullptr)
            {
                error (connection.location, "Unknown connection source '" + sourcePath + "'");
                continue;
            }
        }

        // ---- Resolve destination ----
        const YdspEndpointDecl* destEndpoint = nullptr;
        int destNode = -1;

        if (const auto dot = destPath.indexOfChar ('.'); dot >= 0)
        {
            const auto nodeName = destPath.substring (0, dot);
            const auto endpointName = destPath.substring (dot + 1);

            const auto it = nodeIndexByName.find (nodeName);

            if (it == nodeIndexByName.end())
            {
                error (connection.location, "Unknown node '" + nodeName + "'");
                continue;
            }

            destNode = it->second + std::max (0, connection.destIndex);
            destEndpoint = findEndpoint (graph.nodes[static_cast<size_t> (destNode)], endpointName);

            if (destEndpoint == nullptr)
            {
                error (connection.location, "Node '" + nodeName + "' has no endpoint '" + endpointName + "'");
                continue;
            }
        }
        else
        {
            for (const auto* endpoint : graph.outputStreams)
            {
                if (endpoint->name == destPath)
                {
                    destEndpoint = endpoint;
                    break;
                }
            }

            if (destEndpoint == nullptr)
            {
                for (const auto* endpoint : graph.outputValues)
                {
                    if (endpoint->name == destPath)
                    {
                        destEndpoint = endpoint;
                        break;
                    }
                }
            }

            if (destEndpoint == nullptr)
            {
                for (const auto* endpoint : graph.outputEvents)
                {
                    if (endpoint->name == destPath)
                    {
                        destEndpoint = endpoint;
                        break;
                    }
                }
            }

            if (destEndpoint == nullptr)
            {
                error (connection.location, "Unknown connection destination '" + destPath + "'");
                continue;
            }
        }

        // ---- Classify and append ----
        const auto sourceKind = sourceEndpoint->kind;
        const auto destKind = destEndpoint->kind;

        auto indexOf = [] (const std::vector<const YdspEndpointDecl*>& list, const YdspEndpointDecl* endpoint)
        {
            for (size_t i = 0; i < list.size(); ++i)
                if (list[i] == endpoint)
                    return static_cast<int> (i);

            return -1;
        };

        const bool sourceIsEvent = (sourceKind == YdspEndpointKind::outputEvent || sourceKind == YdspEndpointKind::inputEvent);
        const bool destIsEvent = (destKind == YdspEndpointKind::outputEvent || destKind == YdspEndpointKind::inputEvent);

        if (sourceIsEvent || destIsEvent)
        {
            const bool sourceIsNodeOutputEvent = (sourceNode >= 0 && sourceKind == YdspEndpointKind::outputEvent);
            const bool sourceIsGraphInputEvent = (sourceNode < 0 && sourceKind == YdspEndpointKind::inputEvent);

            if (! destIsEvent || (! sourceIsNodeOutputEvent && ! sourceIsGraphInputEvent))
            {
                error (connection.location, "Incompatible connection kinds: '" + sourcePath + "' -> '" + destPath + "'");
                continue;
            }

            if (sourceIsGraphInputEvent && destKind == YdspEndpointKind::outputEvent && destNode < 0)
            {
                error (connection.location, "A graph input event cannot be wired directly to a graph output event");
                continue;
            }

            if (connection.delaySamples > 0)
            {
                error (connection.location, "An inline delay is not supported on an event connection");
                continue;
            }

            int srcEndpoint = 0;

            if (sourceIsNodeOutputEvent)
            {
                for (const auto& endpoint : graph.nodes[static_cast<size_t> (sourceNode)].endpoints())
                {
                    if (endpoint.kind == YdspEndpointKind::outputEvent)
                    {
                        if (&endpoint == sourceEndpoint)
                            break;
                        ++srcEndpoint;
                    }
                }
            }
            else
            {
                srcEndpoint = indexOf (graph.inputEvents, sourceEndpoint);
            }

            if (destKind == YdspEndpointKind::inputEvent && destNode >= 0)
            {
                YdspAnalyzedEventEdge edge;
                edge.srcNode = sourceNode;
                edge.srcEndpoint = srcEndpoint;
                edge.dstNode = destNode;

                int count = 0;
                for (const auto& endpoint : graph.nodes[static_cast<size_t> (destNode)].endpoints())
                {
                    if (endpoint.kind == YdspEndpointKind::inputEvent)
                    {
                        if (&endpoint == destEndpoint)
                        {
                            edge.dstEndpoint = count;
                            break;
                        }
                        ++count;
                    }
                }

                graph.eventEdges.push_back (edge);
                continue;
            }

            if (destKind == YdspEndpointKind::outputEvent && destNode < 0)
            {
                YdspAnalyzedEventEdge edge;
                edge.srcNode = sourceNode;
                edge.srcEndpoint = srcEndpoint;
                edge.dstNode = -1;
                edge.dstEndpoint = indexOf (graph.outputEvents, destEndpoint);

                graph.eventEdges.push_back (edge);
                continue;
            }

            error (connection.location, "Incompatible connection kinds: '" + sourcePath + "' -> '" + destPath + "'");
            continue;
        }

        if (sourceEndpoint->type != destEndpoint->type)
        {
            error (connection.location,
                   "Cannot connect '" + sourcePath + "' (" + yup::toString (sourceEndpoint->type) + ") to '"
                       + destPath + "' (" + yup::toString (destEndpoint->type) + "): types must match (use an explicit conversion in the process body)");
            continue;
        }

        if (connection.delaySamples > 0 && sourceEndpoint->type != YdspPrimitiveType::float32Type)
        {
            error (connection.location,
                   "An inline delay is only supported on a float32 stream connection, but '" + sourcePath + "' is "
                       + yup::toString (sourceEndpoint->type));
            continue;
        }

        if (sourceKind == YdspEndpointKind::inputStream && sourceNode >= 0)
        {
            error (connection.location, "A node input stream cannot be used as a connection source");
            continue;
        }

        if (sourceKind == YdspEndpointKind::inputParameter && sourceNode >= 0)
        {
            error (connection.location, "A node parameter cannot be used as a connection source (only graph parameters can)");
            continue;
        }

        if (sourceKind == YdspEndpointKind::outputParameter && sourceNode < 0)
        {
            error (connection.location, "Only a node meter can be used as a meter connection source");
            continue;
        }

        if (destKind == YdspEndpointKind::outputStream && destNode >= 0)
        {
            error (connection.location, "A node output stream cannot be used as a connection destination");
            continue;
        }

        if (destKind == YdspEndpointKind::outputParameter && destNode >= 0)
        {
            error (connection.location, "Only a graph meter can be a meter connection destination");
            continue;
        }

        if (destKind == YdspEndpointKind::inputParameter && destNode < 0)
        {
            error (connection.location, "A node parameter must be the destination of a parameter connection");
            continue;
        }

        if (sourceKind == YdspEndpointKind::inputStream && destKind == YdspEndpointKind::inputStream)
        {
            YdspAnalyzedEdge edge;
            edge.srcNode = -1;
            edge.srcStream = indexOf (graph.inputStreams, sourceEndpoint);
            edge.dstNode = destNode;

            int count = 0;
            for (const auto& endpoint : graph.nodes[static_cast<size_t> (destNode)].endpoints())
            {
                if (endpoint.kind == YdspEndpointKind::inputStream)
                {
                    if (&endpoint == destEndpoint)
                    {
                        edge.dstStream = count;
                        break;
                    }
                    ++count;
                }
            }

            edge.delaySamples = connection.delaySamples;
            graph.edges.push_back (edge);
            continue;
        }

        if (sourceKind == YdspEndpointKind::outputStream && destKind == YdspEndpointKind::outputStream)
        {
            YdspAnalyzedEdge edge;
            edge.srcNode = sourceNode;
            edge.dstNode = -1;
            edge.dstStream = indexOf (graph.outputStreams, destEndpoint);

            int count = 0;
            for (const auto& endpoint : graph.nodes[static_cast<size_t> (sourceNode)].endpoints())
            {
                if (endpoint.kind == YdspEndpointKind::outputStream)
                {
                    if (&endpoint == sourceEndpoint)
                    {
                        edge.srcStream = count;
                        break;
                    }
                    ++count;
                }
            }

            edge.delaySamples = connection.delaySamples;
            graph.edges.push_back (edge);
            continue;
        }

        if (sourceKind == YdspEndpointKind::outputStream && destKind == YdspEndpointKind::inputStream)
        {
            YdspAnalyzedEdge edge;
            edge.srcNode = sourceNode;
            edge.dstNode = destNode;

            int count = 0;
            for (const auto& endpoint : graph.nodes[static_cast<size_t> (sourceNode)].endpoints())
            {
                if (endpoint.kind == YdspEndpointKind::outputStream)
                {
                    if (&endpoint == sourceEndpoint)
                    {
                        edge.srcStream = count;
                        break;
                    }
                    ++count;
                }
            }

            count = 0;
            for (const auto& endpoint : graph.nodes[static_cast<size_t> (destNode)].endpoints())
            {
                if (endpoint.kind == YdspEndpointKind::inputStream)
                {
                    if (&endpoint == destEndpoint)
                    {
                        edge.dstStream = count;
                        break;
                    }
                    ++count;
                }
            }

            edge.delaySamples = connection.delaySamples;
            graph.edges.push_back (edge);
            continue;
        }

        if (sourceKind == YdspEndpointKind::inputStream && destKind == YdspEndpointKind::outputStream)
        {
            YdspAnalyzedEdge edge;
            edge.srcNode = -1;
            edge.srcStream = indexOf (graph.inputStreams, sourceEndpoint);
            edge.dstNode = -1;
            edge.dstStream = indexOf (graph.outputStreams, destEndpoint);
            edge.delaySamples = connection.delaySamples;
            graph.edges.push_back (edge);
            continue;
        }

        // Every stream connection is handled above.
        if (connection.delaySamples > 0 && sourceKind == destKind)
        {
            error (connection.location, "An inline delay is not supported on a parameter connection");
            continue;
        }

        if (sourceKind == YdspEndpointKind::inputParameter && destKind == YdspEndpointKind::inputParameter)
        {
            YdspAnalyzedValueEdge edge;
            edge.srcParam = indexOf (graph.inputValues, sourceEndpoint);
            edge.dstNode = destNode;

            int count = 0;
            for (const auto& endpoint : graph.nodes[static_cast<size_t> (destNode)].endpoints())
            {
                if (endpoint.kind == YdspEndpointKind::inputParameter)
                {
                    if (&endpoint == destEndpoint)
                    {
                        edge.dstParam = count;
                        break;
                    }
                    ++count;
                }
            }

            graph.valueEdges.push_back (edge);
            continue;
        }

        if (sourceKind == YdspEndpointKind::outputParameter && destKind == YdspEndpointKind::outputParameter)
        {
            YdspAnalyzedMeterEdge edge;
            edge.srcNode = sourceNode;
            edge.dstMeter = indexOf (graph.outputValues, destEndpoint);

            int count = 0;
            for (const auto& endpoint : graph.nodes[static_cast<size_t> (sourceNode)].endpoints())
            {
                if (endpoint.kind == YdspEndpointKind::outputParameter)
                {
                    if (&endpoint == sourceEndpoint)
                    {
                        edge.srcMeter = count;
                        break;
                    }
                    ++count;
                }
            }

            graph.meterEdges.push_back (edge);
            continue;
        }

        error (connection.location, "Incompatible connection kinds: '" + sourcePath + "' -> '" + destPath + "'");
    }

    // ---- Exactly-once validation ----
    validateConnectivity (decl, graph);
}

//==============================================================================

namespace
{

struct AlgebraTerminal
{
    enum class Kind
    {
        graphInput,
        graphOutput,
        nodeInput,
        nodeOutput,
        passThrough
    };

    Kind kind = Kind::graphInput;
    int nodeIndex = -1;
    int streamIndex = -1;
};

struct AlgebraWire
{
    AlgebraTerminal source;
    AlgebraTerminal dest;
    int delaySamples = 0;
};

using AlgebraBundle = std::vector<AlgebraTerminal>;
using AlgebraRoutes = std::vector<std::pair<int, int>>;

struct AlgebraValue
{
    bool isIdentity = false;
    int inArity = -1;
    int outArity = -1;

    YdspLocation location;

    std::vector<AlgebraBundle> inPorts;
    std::vector<AlgebraBundle> outPorts;
    std::vector<AlgebraWire> wires;

    // Ordered (input, output) pairs, including repeated paths. A bare '_' is unbound.
    AlgebraRoutes identityRoutes;

    void defaultIdentityToMono()
    {
        if (isIdentity && inArity == -1)
        {
            inArity = outArity = 1;
            identityRoutes.emplace_back (0, 0);
        }
    }
};

AlgebraTerminal makeGraphInputTerminal (int index) { return { AlgebraTerminal::Kind::graphInput, -1, index }; }

AlgebraTerminal makeGraphOutputTerminal (int index) { return { AlgebraTerminal::Kind::graphOutput, -1, index }; }

AlgebraTerminal makeNodeInputTerminal (int n, int s) { return { AlgebraTerminal::Kind::nodeInput, n, s }; }

AlgebraTerminal makeNodeOutputTerminal (int n, int s) { return { AlgebraTerminal::Kind::nodeOutput, n, s }; }

} // namespace

void YdspSemanticAnalyzer::analyzeAlgebraForm (const YdspGraphDecl& decl,
                                               YdspAnalyzedGraph& graph,
                                               const std::unordered_map<String, int>& nodeIndexByName,
                                               const YdspAnalyzedProgram& program)
{
    if (decl.algebraRoot == nullptr)
    {
        error (decl.location, "The graph has no 'process =' expression");
        return;
    }

    std::unordered_map<String, int> graphInputByName;
    std::unordered_map<String, int> graphOutputByName;
    const auto arraySizes = nodeArraySizes (decl);

    for (size_t i = 0; i < graph.inputStreams.size(); ++i)
        graphInputByName[graph.inputStreams[i]->name] = static_cast<int> (i);

    for (size_t i = 0; i < graph.outputStreams.size(); ++i)
        graphOutputByName[graph.outputStreams[i]->name] = static_cast<int> (i);

    // ---- Resolve one leaf ----
    auto resolveLeaf = [&] (const YdspExpr& expr) -> AlgebraValue
    {
        AlgebraValue value;
        value.location = expr.location;

        if (expr.text == "_")
        {
            value.isIdentity = true;
            return value;
        }

        const auto appendNode = [&] (int index)
        {
            int inCount = 0;
            int outCount = 0;
            for (const auto& endpoint : graph.nodes[static_cast<size_t> (index)].endpoints())
            {
                if (endpoint.kind == YdspEndpointKind::inputStream)
                    value.inPorts.push_back ({ makeNodeInputTerminal (index, inCount++) });

                if (endpoint.kind == YdspEndpointKind::outputStream)
                    value.outPorts.push_back ({ makeNodeOutputTerminal (index, outCount++) });
            }
            value.inArity = static_cast<int> (value.inPorts.size());
            value.outArity = static_cast<int> (value.outPorts.size());
        };

        // 1. declared node instance or parallel array
        if (const auto it = nodeIndexByName.find (expr.text); it != nodeIndexByName.end())
        {
            if (! expr.overrides.empty())
                error (expr.location, "Node '" + expr.text + "' is already declared: set its parameters in its declaration");

            const auto array = arraySizes.find (expr.text);
            const int count = array == arraySizes.end() ? 1 : array->second;
            for (int i = 0; i < count; ++i)
                appendNode (it->second + i);
            return value;
        }

        // 2. inline processor instance (each occurrence creates a new node)
        for (const auto& processor : program.processors)
        {
            if (processor.decl->name != expr.text)
                continue;

            for (const auto& [paramName, valueExpr] : expr.overrides)
            {
                bool found = false;

                for (const auto& endpoint : processor.decl->endpoints)
                {
                    if (endpoint.name != paramName)
                        continue;

                    found = true;

                    if (endpoint.kind != YdspEndpointKind::inputParameter)
                        error (valueExpr->location, "'" + paramName + "' is not a parameter of processor '" + expr.text + "'");
                }

                if (! found)
                    error (expr.location, "Processor '" + expr.text + "' has no parameter '" + paramName + "'");
            }

            YdspAnalyzedNode node;
            node.instanceName = expr.text.upToFirstOccurrenceOf ("$", false, false) + "#" + String (static_cast<int> (graph.nodes.size()));
            node.processor = processor.decl;
            node.rateMultiplier = 1;
            node.rateDivider = 1;
            node.latencySamples = static_cast<int> (graphRateLatency (processor, node));

            for (const auto* paramEndpoint : processor.inputValues)
            {
                const YdspExpr* defaultExpr = nullptr;

                for (const auto& [paramName, valueExpr] : expr.overrides)
                {
                    if (paramName == paramEndpoint->name)
                    {
                        defaultExpr = valueExpr.get();
                        break;
                    }
                }

                if (defaultExpr == nullptr)
                    defaultExpr = paramEndpoint->defaultValue.get();

                node.paramDefaults.push_back (constEvalDefault (defaultExpr, paramEndpoint->type));
            }

            if (graph.nodes.size() >= YdspInputLimits::maxGraphNodes)
            {
                error (expr.location, "Graph exceeds the expanded node limit");
                return value;
            }

            const int nodeIndex = static_cast<int> (graph.nodes.size());
            graph.nodes.push_back (std::move (node));
            appendNode (nodeIndex);
            return value;
        }

        const auto bus = decl.streamWidths.find (expr.text);
        const int channels = bus == decl.streamWidths.end() ? 1 : bus->second;
        const auto first = channels == 1 ? expr.text : expr.text + "[0]";

        if (! expr.overrides.empty() && (graphInputByName.contains (first) || graphOutputByName.contains (first)))
            error (expr.location, "Stream '" + expr.text + "' has no parameters to set");

        // 3. graph input stream
        if (const auto it = graphInputByName.find (first); it != graphInputByName.end())
        {
            for (int i = 0; i < channels; ++i)
                value.outPorts.push_back ({ makeGraphInputTerminal (it->second + i) });
            value.inArity = value.outArity = channels;
            return value;
        }

        // 4. graph output stream
        if (const auto it = graphOutputByName.find (first); it != graphOutputByName.end())
        {
            for (int i = 0; i < channels; ++i)
                value.inPorts.push_back ({ makeGraphOutputTerminal (it->second + i) });
            value.inArity = value.outArity = channels;
            return value;
        }

        const auto name = expr.text.upToFirstOccurrenceOf ("[", false, false);
        if (arraySizes.contains (name))
            error (expr.location, "Node array index out of range for '" + name + "'");
        else if (decl.streamWidths.contains (name))
            error (expr.location, "Stream channel index out of range for '" + name + "'");
        else
            error (expr.location, "Unknown identifier in graph expression: '" + expr.text + "'");
        return value;
    };

    const auto operatorName = [] (YdspOperator op)
    {
        if (op == YdspOperator::split)
            return "<:";

        if (op == YdspOperator::merge)
            return ":>";

        return ":";
    };

    const auto canExpand = [&] (size_t current, uint64 count)
    {
        if (count > YdspInputLimits::maxGraphConnections - current)
        {
            error (decl.location, "Graph exceeds the expanded connection limit");
            return false;
        }

        return true;
    };

    size_t wireCount = 0;
    std::vector<std::vector<AlgebraWire>> passInputs;
    const auto connect = [&] (AlgebraValue& value, const AlgebraBundle& sources, const AlgebraBundle& destinations, int delay)
    {
        const auto count = static_cast<uint64> (sources.size()) * destinations.size();
        if (! canExpand (wireCount, count))
            return false;

        wireCount += static_cast<size_t> (count);
        for (const auto& source : sources)
            for (const auto& dest : destinations)
                value.wires.push_back ({ source, dest, delay });
        return true;
    };

    const auto composeRoutes = [&] (const AlgebraRoutes& left, const AlgebraRoutes& right, int width) -> AlgebraRoutes
    {
        std::vector<std::vector<int>> producers (static_cast<size_t> (width));
        for (const auto& [input, channel] : left)
            producers[static_cast<size_t> (channel)].push_back (input);

        AlgebraRoutes routes;
        for (const auto& [channel, output] : right)
        {
            const auto& inputs = producers[static_cast<size_t> (channel)];
            if (! canExpand (routes.size(), inputs.size()))
                return {};

            for (const int input : inputs)
                routes.emplace_back (input, output);
        }
        return routes;
    };

    auto composeFanned = [&] (AlgebraValue& a, AlgebraValue& b, YdspOperator op) -> AlgebraValue
    {
        const auto name = String (operatorName (op));

        if (a.outArity == -1)
        {
            if (op == YdspOperator::split)
                a.inArity = a.outArity = 1;
            else
                a.inArity = a.outArity = (b.inArity != -1 ? b.inArity : 1);
        }

        if (b.inArity == -1)
        {
            if (op == YdspOperator::merge)
                b.inArity = b.outArity = 1;
            else
                b.inArity = b.outArity = (a.outArity != -1 ? a.outArity : 1);
        }

        if (op == YdspOperator::split)
        {
            const bool ok = a.outArity == 0 ? b.inArity == 0 : (b.inArity % a.outArity) == 0;

            if (! ok)
            {
                error (a.location,
                       "Arity mismatch in '<:' : the left side has " + String (a.outArity)
                           + " outputs, which does not divide the right side's " + String (b.inArity) + " inputs");
                return a;
            }
        }
        else if (op == YdspOperator::merge)
        {
            const bool ok = b.inArity == 0 ? a.outArity == 0 : (a.outArity % b.inArity) == 0;

            if (! ok)
            {
                error (a.location,
                       "Arity mismatch in ':>' : the right side has " + String (b.inArity)
                           + " inputs, which does not divide the left side's " + String (a.outArity) + " outputs");
                return a;
            }
        }
        else if (a.outArity != b.inArity)
        {
            error (a.location, "Arity mismatch in ':' : the left side has " + String (a.outArity) + " outputs but the right side has " + String (b.inArity) + " inputs");
            return a;
        }

        AlgebraRoutes pairs;

        if (op == YdspOperator::merge)
        {
            for (int i = 0; i < a.outArity; ++i)
                pairs.emplace_back (i, i % b.inArity);
        }
        else
        {
            for (int j = 0; j < b.inArity; ++j)
                pairs.emplace_back (j % a.outArity, j);
        }

        if (! a.identityRoutes.empty())
            pairs = composeRoutes (a.identityRoutes, pairs, a.outArity);
        if (! b.identityRoutes.empty())
            pairs = composeRoutes (pairs, b.identityRoutes, b.inArity);
        if (diagnostics.hasErrors())
            return {};

        if (a.isIdentity && b.isIdentity)
        {
            AlgebraValue result;
            result.isIdentity = true;
            result.inArity = a.inArity;
            result.outArity = b.outArity;
            result.identityRoutes = std::move (pairs);
            return result;
        }

        const auto requireOutPorts = [&]
        {
            if (static_cast<int> (a.outPorts.size()) >= a.outArity)
                return true;

            error (a.location, "The left side of '" + name + "' has no output to connect from: a graph output stream cannot feed another operand");
            return false;
        };

        const auto requireInPorts = [&]
        {
            if (static_cast<int> (b.inPorts.size()) >= b.inArity)
                return true;

            error (b.location, "The right side of '" + name + "' has no input to connect to: a graph input stream cannot be fed by another operand");
            return false;
        };

        AlgebraValue result;
        result.inArity = a.inArity;
        result.outArity = b.outArity;
        result.wires = std::move (a.wires);

        for (auto& wire : b.wires)
            result.wires.push_back (std::move (wire));

        size_t terminalCount = 0;
        const auto append = [&] (AlgebraBundle& target, const AlgebraBundle& terminals)
        {
            if (! canExpand (terminalCount, terminals.size()))
                return false;

            terminalCount += terminals.size();
            target.insert (target.end(), terminals.begin(), terminals.end());
            return true;
        };

        if (a.isIdentity)
        {
            if (! requireInPorts())
                return b;

            result.inPorts.assign (static_cast<size_t> (a.inArity), AlgebraBundle {});
            result.outPorts = std::move (b.outPorts);

            for (const auto& [input, inIdx] : pairs)
                if (! append (result.inPorts[static_cast<size_t> (input)], b.inPorts[static_cast<size_t> (inIdx)]))
                    return {};

            return result;
        }

        if (b.isIdentity)
        {
            if (! requireOutPorts())
                return a;

            result.inPorts = std::move (a.inPorts);
            result.outPorts.assign (static_cast<size_t> (b.outArity), AlgebraBundle {});

            for (const auto& [outIdx, output] : pairs)
                if (! append (result.outPorts[static_cast<size_t> (output)], a.outPorts[static_cast<size_t> (outIdx)]))
                    return {};

            return result;
        }

        if (! requireOutPorts())
            return a;

        if (! requireInPorts())
            return b;

        for (const auto& [outIdx, inIdx] : pairs)
            if (! connect (result, a.outPorts[static_cast<size_t> (outIdx)], b.inPorts[static_cast<size_t> (inIdx)], 0))
                return {};

        result.inPorts = std::move (a.inPorts);
        result.outPorts = std::move (b.outPorts);
        return result;
    };

    // ---- Recursive descent over the algebra tree ----
    std::function<AlgebraValue (const YdspExpr&)> resolve;

    resolve = [&] (const YdspExpr& expr) -> AlgebraValue
    {
        if (expr.kind == YdspExprKind::graphLeaf)
            return resolveLeaf (expr);

        if (expr.kind != YdspExprKind::graphOp || expr.children.size() != 2)
        {
            error (expr.location, "Invalid graph expression");
            return {};
        }

        auto a = resolve (*expr.children[0]);
        auto b = resolve (*expr.children[1]);
        if (diagnostics.hasErrors())
            return {};

        a.location = expr.children[0]->location;
        b.location = expr.children[1]->location;

        switch (expr.op)
        {
            case YdspOperator::par:
            {
                a.defaultIdentityToMono();
                b.defaultIdentityToMono();

                AlgebraValue result;
                result.isIdentity = a.isIdentity && b.isIdentity;
                result.inArity = a.inArity + b.inArity;
                result.outArity = a.outArity + b.outArity;

                if (result.isIdentity)
                {
                    if (! canExpand (a.identityRoutes.size(), b.identityRoutes.size()))
                        return {};

                    result.identityRoutes = std::move (a.identityRoutes);
                    for (const auto& [input, output] : b.identityRoutes)
                        result.identityRoutes.emplace_back (a.inArity + input, a.outArity + output);
                    return result;
                }

                if (a.isIdentity || b.isIdentity)
                {
                    // Keep the identity's position until both sides of the parallel path are wired.
                    auto& pass = a.isIdentity ? a : b;
                    if (! canExpand (passInputs.size(), pass.identityRoutes.size()))
                        return {};

                    pass.inPorts.resize (static_cast<size_t> (pass.inArity));
                    pass.outPorts.resize (static_cast<size_t> (pass.outArity));
                    for (const auto& [input, output] : pass.identityRoutes)
                    {
                        const AlgebraTerminal terminal { AlgebraTerminal::Kind::passThrough, -1, static_cast<int> (passInputs.size()) };
                        passInputs.emplace_back();
                        pass.inPorts[static_cast<size_t> (input)].push_back (terminal);
                        pass.outPorts[static_cast<size_t> (output)].push_back (terminal);
                    }
                }

                for (auto& port : a.inPorts)
                    result.inPorts.push_back (std::move (port));
                for (auto& port : b.inPorts)
                    result.inPorts.push_back (std::move (port));
                for (auto& port : a.outPorts)
                    result.outPorts.push_back (std::move (port));
                for (auto& port : b.outPorts)
                    result.outPorts.push_back (std::move (port));

                for (auto& wire : a.wires)
                    result.wires.push_back (std::move (wire));
                for (auto& wire : b.wires)
                    result.wires.push_back (std::move (wire));

                return result;
            }

            case YdspOperator::seq:
            case YdspOperator::split:
            case YdspOperator::merge:
                return composeFanned (a, b, expr.op);

            case YdspOperator::recurse:
            {
                b.defaultIdentityToMono();
                if (a.inPorts.empty() || a.outPorts.empty()
                    || (b.isIdentity ? (b.inArity != 1 || b.outArity != 1) : (b.inPorts.size() != 1 || b.outPorts.size() != 1)))
                {
                    error (expr.location, "Arity mismatch in '~': the left side needs an input and an output, and the right side must be a one-input, one-output feedback path");
                    return a;
                }

                for (auto& wire : b.wires)
                    a.wires.push_back (std::move (wire));

                if (! b.isIdentity && ! connect (a, a.outPorts.front(), b.inPorts.front(), 0))
                    return {};

                const auto& feedback = b.isIdentity ? a.outPorts.front() : b.outPorts.front();
                const auto paths = b.isIdentity ? b.identityRoutes.size() : 1;
                for (size_t i = 0; i < paths; ++i)
                    if (! connect (a, feedback, a.inPorts.back(), 1))
                        return {};

                a.inPorts.pop_back();
                --a.inArity;
                return a;
            }

            default:
                error (expr.location, "Invalid graph operator");
                return {};
        }
    };

    auto root = resolve (*decl.algebraRoot);
    if (diagnostics.hasErrors())
        return;

    if (! passInputs.empty())
    {
        std::vector<bool> consumed (passInputs.size());
        for (const auto& wire : root.wires)
            if (wire.dest.kind == AlgebraTerminal::Kind::passThrough)
                passInputs[static_cast<size_t> (wire.dest.streamIndex)].push_back (wire);

        // Trace each real destination back to its producers in authored summation order.
        std::vector<AlgebraWire> resolved, pending;
        size_t expanded = 0;
        for (const auto& wire : root.wires)
        {
            if (wire.dest.kind == AlgebraTerminal::Kind::passThrough)
                continue;

            pending.push_back (wire);
            while (! pending.empty())
            {
                const auto next = pending.back();
                pending.pop_back();
                if (next.source.kind != AlgebraTerminal::Kind::passThrough)
                {
                    resolved.push_back (next);
                    continue;
                }

                const auto index = static_cast<size_t> (next.source.streamIndex);
                consumed[index] = true;
                const auto& inputs = passInputs[index];
                expanded += inputs.size();
                if (expanded > YdspInputLimits::maxGraphConnections)
                    return error (decl.location, "Identity routing is cyclic or exceeds the expanded connection limit");

                for (auto it = inputs.rbegin(); it != inputs.rend(); ++it)
                    pending.push_back ({ it->source, next.dest, next.delaySamples + it->delaySamples });
            }
        }
        for (size_t i = 0; i < passInputs.size(); ++i)
            if (passInputs[i].empty() || ! consumed[i])
                return error (decl.location, "Unconnected identity in parallel graph expression");

        if (resolved.size() > YdspInputLimits::maxGraphConnections)
            return error (decl.location, "Graph exceeds the expanded connection limit");

        root.wires = std::move (resolved);
    }

    if (root.isIdentity)
    {
        root.defaultIdentityToMono();

        const int numInputs = static_cast<int> (graph.inputStreams.size());
        const int numOutputs = static_cast<int> (graph.outputStreams.size());

        if (root.inArity != numInputs || root.outArity != numOutputs)
        {
            error (decl.location, "The graph expression arity (" + String (root.inArity) + " in, " + String (root.outArity) + " out) does not match the graph inputs/outputs (" + String (numInputs) + " in, " + String (numOutputs) + " out)");
            return;
        }

        for (const auto& [input, output] : root.identityRoutes)
            root.wires.push_back ({ makeGraphInputTerminal (input), makeGraphOutputTerminal (output), 0 });
    }

    for (const auto& wire : root.wires)
    {
        YdspAnalyzedEdge edge;
        edge.delaySamples = wire.delaySamples;

        if (wire.source.kind == AlgebraTerminal::Kind::graphInput)
        {
            edge.srcNode = -1;
            edge.srcStream = wire.source.streamIndex;
        }
        else if (wire.source.kind == AlgebraTerminal::Kind::nodeOutput)
        {
            edge.srcNode = wire.source.nodeIndex;
            edge.srcStream = wire.source.streamIndex;
        }
        else
        {
            error (decl.location, "Unresolved wire source in the graph expression");
            continue;
        }

        if (wire.dest.kind == AlgebraTerminal::Kind::nodeInput)
        {
            edge.dstNode = wire.dest.nodeIndex;
            edge.dstStream = wire.dest.streamIndex;
        }
        else if (wire.dest.kind == AlgebraTerminal::Kind::graphOutput)
        {
            edge.dstNode = -1;
            edge.dstStream = wire.dest.streamIndex;
        }
        else
        {
            error (decl.location, "Unresolved wire destination in the graph expression");
            continue;
        }

        const auto* srcEndpoint = graphStreamEndpoint (graph, edge.srcNode, edge.srcStream, true);
        const auto* dstEndpoint = graphStreamEndpoint (graph, edge.dstNode, edge.dstStream, false);

        if (edge.delaySamples > 0 && (srcEndpoint == nullptr || srcEndpoint->type != YdspPrimitiveType::float32Type))
        {
            error (decl.location, "The '~' feedback delay requires a float32 stream");
            continue;
        }

        if (srcEndpoint != nullptr && dstEndpoint != nullptr && srcEndpoint->type != dstEndpoint->type)
        {
            error (decl.location,
                   "Cannot connect a '" + yup::toString (srcEndpoint->type) + "' stream to a '"
                       + yup::toString (dstEndpoint->type) + "' stream: types must match");
            continue;
        }

        graph.edges.push_back (edge);
    }

    validateConnectivity (decl, graph);
}

} // namespace yup
