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
namespace detail
{
/** Which kind of signal a graph connection carries.

    Deliberately not in the anonymous namespace: the compiled structs below are subobjects of an
    externally linked class, and an internal-linkage type in one of those is an ODR hazard.
*/
enum class GraphSignalType
{
    audio,
    midi
};
} // namespace detail

using GraphSignalType = detail::GraphSignalType;

//==============================================================================
namespace
{
int getTotalAudioChannels (Span<const AudioBus> buses)
{
    int result = 0;

    for (const auto& bus : buses)
        if (bus.getType() == AudioBus::Type::Audio)
            result += bus.getNumChannels();

    return result;
}

std::vector<int> getAudioBusOffsets (Span<const AudioBus> buses)
{
    std::vector<int> offsets (static_cast<size_t> (buses.size()), 0);
    int offset = 0;

    for (int i = 0; i < static_cast<int> (buses.size()); ++i)
    {
        offsets[static_cast<size_t> (i)] = offset;

        if (buses[static_cast<size_t> (i)].getType() == AudioBus::Type::Audio)
            offset += buses[static_cast<size_t> (i)].getNumChannels();
    }

    return offsets;
}

GraphSignalType toSignalType (AudioBus::Type busType)
{
    return busType == AudioBus::Type::Audio ? GraphSignalType::audio : GraphSignalType::midi;
}

bool isValidBusIndex (Span<const AudioBus> buses, int busIndex)
{
    return busIndex >= 0 && busIndex < static_cast<int> (buses.size());
}

constexpr int audioGraphStateVersion = 1;
constexpr const char* audioGraphStateTag = "YUPAudioGraphState";
} // namespace

//==============================================================================
class AudioGraphProcessor::Pimpl final : private AudioProcessor::Listener
{
public:
    Pimpl (AudioGraphProcessor& ownerIn, std::shared_ptr<AudioGraphModel> modelIn)
        : owner (ownerIn)
        , model (std::move (modelIn))
    {
        jassert (model != nullptr);
    }

    ~Pimpl()
    {
        removeNodeListeners();
        resizeWorkers (0);
        delete pendingPlan.exchange (nullptr);
        delete currentPlan;
        deleteRetiredPlans();
    }

    struct ModelNode
    {
        AudioGraphNodeID id;
        std::shared_ptr<AudioProcessor> processor;
        AudioGraphNodeProperties properties;
    };

    struct PreparedNodeState
    {
        std::weak_ptr<AudioProcessor> processor;
        float sampleRate = 0.0f;
        int blockSize = 0;
        bool prepared = false;
    };

    struct ScopedCommitFlag
    {
        explicit ScopedCommitFlag (std::atomic<bool>& flagIn)
            : flag (flagIn)
        {
            flag.store (true);
        }

        ~ScopedCommitFlag()
        {
            flag.store (false);
        }

        std::atomic<bool>& flag;
    };

    struct ScopedWorkerDrain
    {
        ScopedWorkerDrain (std::atomic<int>& counterIn, bool enabledIn) noexcept
            : counter (counterIn)
            , enabled (enabledIn)
        {
            if (enabled)
                counter.fetch_add (1, std::memory_order_acq_rel);
        }

        ~ScopedWorkerDrain()
        {
            if (enabled)
                counter.fetch_sub (1, std::memory_order_acq_rel);
        }

        std::atomic<int>& counter;
        bool enabled;
    };

    struct ScopedProcessBlock
    {
        explicit ScopedProcessBlock (std::atomic<int>& counterIn) noexcept
            : counter (counterIn)
        {
            counter.fetch_add (1, std::memory_order_acq_rel);
        }

        ~ScopedProcessBlock()
        {
            counter.fetch_sub (1, std::memory_order_acq_rel);
        }

        std::atomic<int>& counter;
    };

    struct DelayLine
    {
        void initialise (GraphSignalType signalTypeIn, int numChannels, int delaySamplesIn, int maxBlockSize, size_t midiReserveBytes = 4096)
        {
            signalType = signalTypeIn;
            delaySamples = delaySamplesIn;
            channels = numChannels;
            writePosition = 0;

            if (signalType == GraphSignalType::audio && delaySamples > 0)
            {
                audio.setSize (channels, delaySamples + maxBlockSize + 1, false, true, false);
                audio.clear();
            }

            pendingMidi.ensureSize (midiReserveBytes);
            nextPendingMidi.ensureSize (midiReserveBytes);
        }

        void reset()
        {
            writePosition = 0;
            audio.clear();
            pendingMidi.clear();
            nextPendingMidi.clear();
        }

        GraphSignalType signalType = GraphSignalType::audio;
        int delaySamples = 0;
        int channels = 0;
        int writePosition = 0;
        AudioBuffer<float> audio;
        MidiBuffer pendingMidi;
        MidiBuffer nextPendingMidi;
    };

    struct CompiledConnection
    {
        AudioGraphConnection connection;
        GraphSignalType type = GraphSignalType::audio;
        int sourceNodeIndex = -1;
        int destinationNodeIndex = -1;
        int sourceOffset = 0;
        int destinationOffset = 0;
        int channels = 0;
        int delayLineIndex = -1;
        int delaySamples = 0;
    };

    struct NodeRuntime
    {
        AudioGraphNodeID id;
        std::shared_ptr<AudioProcessor> processor;
        int inputChannels = 0;
        int outputChannels = 0;
        int workChannels = 0;
        int inputLatencySamples = 0;
        int outputLatencySamples = 0;
        std::vector<int> incomingConnections;
        AudioBuffer<float> audioBuffer;
        std::vector<AudioBusBufferView<const float>> inputs;
        std::vector<AudioBusBufferView<float>> outputs;
        MidiBuffer midiBuffer;
    };

    struct TailNode
    {
        std::shared_ptr<AudioProcessor> processor;
        std::vector<int> sources;
        int outputTailSamples = 0;
    };

    // Control-side copy of what the tail depends on: a published plan belongs to the audio thread.
    struct TailTopology
    {
        std::vector<TailNode> nodes; // in topological order, sources index into it
        std::vector<int> outputSources;
    };

    struct CompiledGraph
    {
        CompiledGraph* nextRetired = nullptr;

        int maxBlockSize = 0;
        int graphLatencySamples = 0;
        int graphInputChannels = 0;
        int graphOutputChannels = 0;
        std::vector<int> inputBusChannels;
        std::vector<NodeRuntime> nodes;
        std::vector<int> topologicalOrder;
        std::vector<std::vector<int>> executionLevels;
        std::vector<CompiledConnection> connections;
        std::vector<int> graphOutputConnections;
        std::vector<DelayLine> delayLines;
        AudioBuffer<float> graphInputAudio;
        MidiBuffer graphInputMidi;
        MidiBuffer graphOutputMidi;
        AudioGraphAllocationStats stats;
    };

    struct ResolvedEndpoint
    {
        GraphSignalType type = GraphSignalType::audio;
        int channels = 0;
        int offset = 0;
        int nodeIndex = -1;
    };

    class WorkerThread final : public Thread
    {
    public:
        WorkerThread (Pimpl& ownerIn, int index);
        ~WorkerThread() override;

        void run() override;

    private:
        Pimpl& owner;
    };

    Result commitChanges (bool refreshLatency = false)
    {
        const AudioLockType::ScopedLockType sl (commitLock);
        const ScopedCommitFlag scopedCommitFlag (commitInProgress);

        if (refreshLatency && ! hasCompiledPlan())
            return Result::ok();

        auto edits = refreshLatency ? AudioGraphModel::Snapshot() : model->createSnapshot();
        const auto& snapshot = refreshLatency ? committedSnapshot : edits;
        const auto snapshotTopologyRevision = snapshot.topologyRevision;
        const auto snapshotLatencyChangeCounter = latencyChangeCounter.load();

        if (snapshotTopologyRevision == lastCommittedTopologyRevision.load()
            && hasCompiledPlan()
            && lastCompiledSampleRate == sampleRate
            && lastCompiledMaxBlockSize == maxBlockSize
            && snapshotLatencyChangeCounter == lastCommittedLatencyChangeCounter.load())
        {
            return Result::ok();
        }

        std::vector<ModelNode> nodesSnapshot;
        nodesSnapshot.reserve (snapshot.nodes.size());
        for (const auto& node : snapshot.nodes)
            if (node.kind == AudioGraphModel::NodeKind::processor)
                nodesSnapshot.push_back ({ node.id, node.processor, node.properties });

        std::vector<std::shared_ptr<AudioProcessor>> newlyPreparedNodes;

        for (auto& node : nodesSnapshot)
        {
            if (node.processor == nullptr)
                return Result::fail ("Audio graph contains an empty node");

            const auto stateIterator = preparedNodes.find (node.id.getRawID());
            const bool isPrepared = stateIterator != preparedNodes.end()
                                 && stateIterator->second.prepared
                                 && stateIterator->second.sampleRate == sampleRate
                                 && stateIterator->second.blockSize == maxBlockSize
                                 && stateIterator->second.processor.lock() == node.processor;

            if (! isPrepared)
            {
                node.processor->setPlaybackConfiguration (sampleRate, maxBlockSize);
                newlyPreparedNodes.push_back (node.processor);
            }
        }

        auto compiled = std::make_unique<CompiledGraph>();
        const auto result = compileGraph (*compiled, nodesSnapshot, snapshot.connections);

        if (! result)
        {
            for (auto& processor : newlyPreparedNodes)
                if (processor != nullptr)
                    processor->releaseResources();

            return result;
        }

        for (const auto& node : nodesSnapshot)
            preparedNodes[node.id.getRawID()] = { node.processor, sampleRate, maxBlockSize, true };

        storeStats (compiled->stats);
        auto newTailTopology = createTailTopology (*compiled);
        const auto newLatencySamples = compiled->graphLatencySamples;
        const auto oldLatencySamples = latestLatencySamples.exchange (newLatencySamples);
        lastCommittedTopologyRevision.store (snapshotTopologyRevision);
        lastCommittedLatencyChangeCounter.store (snapshotLatencyChangeCounter);
        lastCompiledSampleRate = sampleRate;
        lastCompiledMaxBlockSize = maxBlockSize;
        synchronizeNodeListeners (nodesSnapshot);
        if (! refreshLatency)
            committedSnapshot = std::move (edits);

        delete pendingPlan.exchange (compiled.release());
        hasPublishedPlan.store (true);
        deleteRetiredPlansIfUnused();

        const bool latencyChanged = oldLatencySamples != newLatencySamples;
        const bool tailChanged = updateTailSamples (&newTailTopology);

        if (latencyChanged || tailChanged)
            owner.updateHostDisplay (AudioProcessor::ChangeDetails().withLatencyChanged (latencyChanged).withTailChanged (tailChanged));

        return Result::ok();
    }

    Result validateConnection (const AudioGraphConnection& connection) const
    {
        const auto snapshot = model->createSnapshot();

        if (std::find (snapshot.connections.begin(), snapshot.connections.end(), connection) != snapshot.connections.end())
            return Result::fail ("Audio graph connection already exists");

        std::vector<ModelNode> nodesSnapshot;
        nodesSnapshot.reserve (snapshot.nodes.size());

        std::unordered_map<uint64_t, int> nodeIndexByID;

        for (int i = 0; i < static_cast<int> (snapshot.nodes.size()); ++i)
        {
            const auto& node = snapshot.nodes[static_cast<size_t> (i)];
            if (node.kind != AudioGraphModel::NodeKind::processor)
                continue;

            const auto nodeIndex = static_cast<int> (nodesSnapshot.size());
            nodesSnapshot.push_back ({ node.id, node.processor, node.properties });

            if (node.processor == nullptr)
                return Result::fail ("Audio graph contains an empty node");

            if (! nodeIndexByID.emplace (node.id.getRawID(), nodeIndex).second)
                return Result::fail ("Audio graph contains duplicate node IDs");
        }

        auto source = resolveEndpoint (connection.source, true, nodesSnapshot, nodeIndexByID);
        if (! source)
            return Result::fail (source.getErrorMessage());

        auto destination = resolveEndpoint (connection.destination, false, nodesSnapshot, nodeIndexByID);
        if (! destination)
            return Result::fail (destination.getErrorMessage());

        const auto sourceEndpoint = std::move (source).getValue();
        const auto destinationEndpoint = std::move (destination).getValue();

        if (sourceEndpoint.type != destinationEndpoint.type)
            return Result::fail ("Audio graph connection mixes audio and MIDI endpoints");

        if (sourceEndpoint.type == GraphSignalType::audio && sourceEndpoint.channels != destinationEndpoint.channels)
            return Result::fail ("Audio graph connection has incompatible channel counts");

        return Result::ok();
    }

    void prepareToPlay (const AudioSpec& spec)
    {
        if (hasCompiledPlan() && (sampleRate != spec.sampleRate || maxBlockSize != jmax (1, spec.maxBlockSize)))
            releaseResources();

        sampleRate = spec.sampleRate;
        maxBlockSize = jmax (1, spec.maxBlockSize);

        if (const auto result = commitChanges(); result.failed())
            Logger::writeToLog ("Audio graph preparation failed: " + result.getErrorMessage());
    }

    void releaseResources()
    {
        const AudioLockType::ScopedLockType sl (commitLock);
        hasPublishedPlan.store (false);
        removeNodeListeners();

        for (const auto& [id, state] : preparedNodes)
            if (auto processor = state.processor.lock())
                processor->releaseResources();

        preparedNodes.clear();
        delete pendingPlan.exchange (nullptr);
        delete std::exchange (currentPlan, nullptr);
        deleteRetiredPlans();
        committedSnapshot = {};
        lastCompiledSampleRate = 0.0f;
        lastCompiledMaxBlockSize = 0;
    }

    void audioProcessorChanged (AudioProcessorBase*, const AudioProcessor::ChangeDetails& details) override
    {
        if (details.latencyChanged)
        {
            latencyChangeCounter.fetch_add (1);

            if (! commitInProgress.load())
            {
                if (const auto result = commitChanges (true); result.failed())
                    Logger::writeToLog ("Audio graph latency update failed: " + result.getErrorMessage());
            }
        }

        if (details.tailChanged && updateTailSamples())
            owner.updateHostDisplay (AudioProcessor::ChangeDetails().withTailChanged (true));
    }

    void processBlock (AudioProcessContext<float>& context)
    {
        auto& audioBuffer = context.audio;
        auto& midiBuffer = context.midi;

        ScopedNoDenormals noDenormals;
        const ScopedProcessBlock scopedProcessBlock (activeProcessBlocks);
        swapPendingPlan();

        auto* graph = currentPlan;
        if (graph == nullptr || owner.isSuspended())
        {
            audioBuffer.clear();
            midiBuffer.clear();
            return;
        }

        const int totalSamples = audioBuffer.getNumSamples();
        if (totalSamples <= 0)
        {
            audioBuffer.clear();
            midiBuffer.clear();
            return;
        }

        graph->graphOutputMidi.clear();

        for (int startSample = 0; startSample < totalSamples; startSample += graph->maxBlockSize)
        {
            const int numSamples = jmin (graph->maxBlockSize, totalSamples - startSample);

            captureGraphInput (*graph, context, startSample, numSamples);
            audioBuffer.clear (startSample, numSamples);

            if (desiredWorkerThreads.load() > 0)
            {
                processLevels (*graph, numSamples, context.playHead);
            }
            else
            {
                for (const auto nodeIndex : graph->topologicalOrder)
                    processNode (*graph, nodeIndex, numSamples, context.playHead);
            }

            for (const auto connectionIndex : graph->graphOutputConnections)
            {
                routeConnection (*graph,
                                 graph->connections[static_cast<size_t> (connectionIndex)],
                                 audioBuffer,
                                 graph->graphOutputMidi,
                                 numSamples,
                                 startSample,
                                 startSample);
            }
        }

        midiBuffer.clear();
        midiBuffer.swapWith (graph->graphOutputMidi);
    }

    void flush()
    {
        swapPendingPlan();
        if (auto* graph = currentPlan)
        {
            for (auto& node : graph->nodes)
            {
                node.processor->flush();
                node.midiBuffer.clear();
                node.audioBuffer.clear();
            }

            for (auto& delayLine : graph->delayLines)
                delayLine.reset();
        }
    }

    void setNumWorkerThreads (int numThreads)
    {
        const int newNumThreads = jmax (0, numThreads);
        desiredWorkerThreads.store (newNumThreads);
        resizeWorkers (newNumThreads);
    }

    void setAudioWorkgroup (AudioWorkgroup newWorkgroup)
    {
        const AudioLockType::ScopedLockType sl (workgroupLock);
        workgroup = std::move (newWorkgroup);
    }

    void joinWorkgroup (WorkgroupToken& token)
    {
        AudioWorkgroup currentWorkgroup;

        {
            const AudioLockType::ScopedLockType sl (workgroupLock);
            currentWorkgroup = workgroup;
        }

        if (currentWorkgroup)
            currentWorkgroup.join (token);
        else
            token.reset();
    }

    AudioGraphAllocationStats getAllocationStats() const noexcept
    {
        AudioGraphAllocationStats stats;
        stats.scratchAudioBuffers = latestScratchAudioBuffers.load();
        stats.midiBuffers = latestMidiBuffers.load();
        stats.delayLines = latestDelayLines.load();
        stats.totalCompensationSamples = latestTotalCompensationSamples.load();
        stats.maxPreallocatedChannels = latestMaxPreallocatedChannels.load();
        stats.maxPreallocatedBlockSize = latestMaxPreallocatedBlockSize.load();
        return stats;
    }

    Result restoreFromXml (const XmlElement& xml)
    {
        const auto previousSnapshot = model->createSnapshot();
        const auto restoreResult = model->restoreFromXml (xml);

        if (restoreResult.failed())
            return restoreResult;

        const auto commitResult = commitChanges();

        if (commitResult.failed())
            model->restoreSnapshot (previousSnapshot);

        return commitResult;
    }

    Result saveStateIntoMemory (MemoryBlock& memoryBlock)
    {
        auto xml = model->createXml();

        if (! xml)
            return Result::fail (xml.getErrorMessage());

        auto root = std::move (xml).getValue();
        MemoryOutputStream stream (memoryBlock, false);
        root->writeTo (stream);
        stream.flush();
        return Result::ok();
    }

    Result loadStateFromMemory (const MemoryBlock& memoryBlock)
    {
        MemoryInputStream stream (memoryBlock, false);
        const auto xmlText = stream.readEntireStreamAsString();
        auto root = parseXML (xmlText);

        if (root == nullptr || ! root->hasTagName (audioGraphStateTag))
            return Result::fail ("Audio graph state has an invalid header");

        return restoreFromXml (*root);
    }

    Result compileGraph (CompiledGraph& graph,
                         const std::vector<ModelNode>& nodesSnapshot,
                         const std::vector<AudioGraphConnection>& connectionsSnapshot)
    {
        graph.maxBlockSize = maxBlockSize;
        graph.graphInputChannels = getTotalAudioChannels (owner.getBusLayout().getInputBuses());
        graph.graphOutputChannels = getTotalAudioChannels (owner.getBusLayout().getOutputBuses());
        for (const auto& bus : owner.getBusLayout().getInputBuses())
            if (bus.getType() == AudioBus::Type::Audio)
                graph.inputBusChannels.push_back (bus.getNumChannels());
        graph.graphInputAudio.setSize (graph.graphInputChannels, maxBlockSize, false, true, false);
        graph.graphInputAudio.clear();

        std::unordered_map<uint64_t, int> nodeIndexByID;

        for (int i = 0; i < static_cast<int> (nodesSnapshot.size()); ++i)
        {
            const auto& modelNode = nodesSnapshot[static_cast<size_t> (i)];

            if (modelNode.processor == nullptr)
                return Result::fail ("Audio graph contains an empty node");

            if (! nodeIndexByID.emplace (modelNode.id.getRawID(), i).second)
                return Result::fail ("Audio graph contains duplicate node IDs");

            NodeRuntime runtime;
            runtime.id = modelNode.id;
            runtime.processor = modelNode.processor;
            runtime.inputChannels = getTotalAudioChannels (modelNode.processor->getBusLayout().getInputBuses());
            runtime.outputChannels = getTotalAudioChannels (modelNode.processor->getBusLayout().getOutputBuses());
            runtime.workChannels = jmax (runtime.inputChannels, runtime.outputChannels);
            runtime.audioBuffer.setSize (runtime.workChannels, maxBlockSize, false, true, false);
            runtime.audioBuffer.clear();
            graph.nodes.push_back (std::move (runtime));
        }

        std::vector<std::vector<int>> adjacency (nodesSnapshot.size());
        std::vector<int> indegrees (nodesSnapshot.size(), 0);

        for (const auto& modelConnection : connectionsSnapshot)
        {
            if (std::count (connectionsSnapshot.begin(), connectionsSnapshot.end(), modelConnection) > 1)
                return Result::fail ("Audio graph contains duplicate connections");

            CompiledConnection connection;
            connection.connection = modelConnection;

            auto source = resolveEndpoint (modelConnection.source, true, nodesSnapshot, nodeIndexByID);
            if (! source)
                return Result::fail (source.getErrorMessage());

            auto destination = resolveEndpoint (modelConnection.destination, false, nodesSnapshot, nodeIndexByID);
            if (! destination)
                return Result::fail (destination.getErrorMessage());

            const auto sourceEndpoint = std::move (source).getValue();
            const auto destinationEndpoint = std::move (destination).getValue();

            if (sourceEndpoint.type != destinationEndpoint.type)
                return Result::fail ("Audio graph connection mixes audio and MIDI endpoints");

            if (sourceEndpoint.type == GraphSignalType::audio && sourceEndpoint.channels != destinationEndpoint.channels)
                return Result::fail ("Audio graph connection has incompatible channel counts");

            connection.type = sourceEndpoint.type;
            connection.sourceNodeIndex = sourceEndpoint.nodeIndex;
            connection.destinationNodeIndex = destinationEndpoint.nodeIndex;
            connection.sourceOffset = sourceEndpoint.offset;
            connection.destinationOffset = destinationEndpoint.offset;
            connection.channels = sourceEndpoint.channels;

            const int connectionIndex = static_cast<int> (graph.connections.size());
            graph.connections.push_back (connection);

            if (connection.destinationNodeIndex >= 0)
            {
                graph.nodes[static_cast<size_t> (connection.destinationNodeIndex)].incomingConnections.push_back (connectionIndex);

                if (connection.sourceNodeIndex >= 0)
                {
                    adjacency[static_cast<size_t> (connection.sourceNodeIndex)].push_back (connection.destinationNodeIndex);
                    ++indegrees[static_cast<size_t> (connection.destinationNodeIndex)];
                }
            }
            else
            {
                graph.graphOutputConnections.push_back (connectionIndex);
            }
        }

        int numMidiConnections = 0;
        for (const auto& conn : graph.connections)
            if (conn.type == GraphSignalType::midi)
                ++numMidiConnections;

        const size_t midiReserveBytes = static_cast<size_t> (jmax (1, numMidiConnections + 1)) * 4096;

        graph.graphInputMidi.ensureSize (midiReserveBytes);
        graph.graphOutputMidi.ensureSize (midiReserveBytes);

        for (auto& node : graph.nodes)
        {
            node.midiBuffer.ensureSize (midiReserveBytes);
            const auto addViews = [] (auto& views, Span<const AudioBus> buses, auto channels)
            {
                for (const auto& bus : buses)
                {
                    if (bus.getType() != AudioBus::Type::Audio)
                        continue;

                    views.emplace_back (channels, bus.getNumChannels(), bus.getRole());
                    channels += bus.getNumChannels();
                }
            };
            const auto& layout = node.processor->getBusLayout();
            addViews (node.inputs, layout.getInputBuses(), node.audioBuffer.getArrayOfReadPointers());
            addViews (node.outputs, layout.getOutputBuses(), node.audioBuffer.getArrayOfWritePointers());
        }

        auto topologicalResult = buildTopologicalOrder (graph, adjacency, indegrees);
        if (! topologicalResult)
            return topologicalResult;

        buildExecutionLevels (graph);
        if (const auto result = computeLatenciesAndDelays (graph, midiReserveBytes); result.failed())
            return result;

        fillStats (graph);

        return Result::ok();
    }

    ResultValue<ResolvedEndpoint> resolveEndpoint (const AudioGraphEndpoint& endpoint,
                                                   bool source,
                                                   const std::vector<ModelNode>& nodesSnapshot,
                                                   const std::unordered_map<uint64_t, int>& nodeIndexByID) const
    {
        ResolvedEndpoint result;

        if (source && ! endpoint.isSource())
            return makeResultValueFail ("Audio graph endpoint is not a source");

        if (! source && ! endpoint.isDestination())
            return makeResultValueFail ("Audio graph endpoint is not a destination");

        Span<const AudioBus> buses;
        std::vector<int> offsets;

        switch (endpoint.getKind())
        {
            case AudioGraphEndpoint::Kind::graphInput:
                buses = owner.getBusLayout().getInputBuses();
                offsets = getAudioBusOffsets (buses);
                break;

            case AudioGraphEndpoint::Kind::graphOutput:
                buses = owner.getBusLayout().getOutputBuses();
                offsets = getAudioBusOffsets (buses);
                break;

            case AudioGraphEndpoint::Kind::nodeInput:
            case AudioGraphEndpoint::Kind::nodeOutput:
            {
                const auto iterator = nodeIndexByID.find (endpoint.getNodeID().getRawID());
                if (iterator == nodeIndexByID.end())
                    return makeResultValueFail ("Audio graph connection references a missing node");

                result.nodeIndex = iterator->second;
                const auto& processor = *nodesSnapshot[static_cast<size_t> (result.nodeIndex)].processor;

                buses = endpoint.getKind() == AudioGraphEndpoint::Kind::nodeInput
                          ? processor.getBusLayout().getInputBuses()
                          : processor.getBusLayout().getOutputBuses();
                offsets = getAudioBusOffsets (buses);
                break;
            }
        }

        if (! isValidBusIndex (buses, endpoint.getBusIndex()))
            return makeResultValueFail ("Audio graph connection references an invalid bus index");

        const auto& bus = buses[static_cast<size_t> (endpoint.getBusIndex())];
        result.type = toSignalType (bus.getType());
        result.channels = bus.getType() == AudioBus::Type::Audio ? bus.getNumChannels() : 0;
        result.offset = bus.getType() == AudioBus::Type::Audio ? offsets[static_cast<size_t> (endpoint.getBusIndex())] : 0;
        return makeResultValueOk (result);
    }

    Result buildTopologicalOrder (CompiledGraph& graph,
                                  const std::vector<std::vector<int>>& adjacency,
                                  std::vector<int> indegrees)
    {
        std::vector<int> ready;

        for (int i = 0; i < static_cast<int> (indegrees.size()); ++i)
            if (indegrees[static_cast<size_t> (i)] == 0)
                ready.push_back (i);

        while (! ready.empty())
        {
            const int nodeIndex = ready.front();
            ready.erase (ready.begin());
            graph.topologicalOrder.push_back (nodeIndex);

            for (const auto destination : adjacency[static_cast<size_t> (nodeIndex)])
            {
                auto& indegree = indegrees[static_cast<size_t> (destination)];
                --indegree;

                if (indegree == 0)
                    ready.push_back (destination);
            }
        }

        if (graph.topologicalOrder.size() != graph.nodes.size())
            return Result::fail ("Audio graph contains a cycle");

        return Result::ok();
    }

    void buildExecutionLevels (CompiledGraph& graph)
    {
        std::vector<int> nodeLevels (graph.nodes.size(), 0);

        for (const auto nodeIndex : graph.topologicalOrder)
        {
            int level = 0;
            const auto& node = graph.nodes[static_cast<size_t> (nodeIndex)];

            for (const auto connectionIndex : node.incomingConnections)
            {
                const auto& connection = graph.connections[static_cast<size_t> (connectionIndex)];
                if (connection.sourceNodeIndex >= 0)
                    level = jmax (level, nodeLevels[static_cast<size_t> (connection.sourceNodeIndex)] + 1);
            }

            nodeLevels[static_cast<size_t> (nodeIndex)] = level;

            if (level >= static_cast<int> (graph.executionLevels.size()))
                graph.executionLevels.resize (static_cast<size_t> (level + 1));

            graph.executionLevels[static_cast<size_t> (level)].push_back (nodeIndex);
        }
    }

    int getSourceLatency (const CompiledGraph& graph, const CompiledConnection& connection) const
    {
        if (connection.sourceNodeIndex < 0)
            return 0;

        return graph.nodes[static_cast<size_t> (connection.sourceNodeIndex)].outputLatencySamples;
    }

    Result computeLatenciesAndDelays (CompiledGraph& graph, size_t midiReserveBytes)
    {
        for (const auto nodeIndex : graph.topologicalOrder)
        {
            auto& node = graph.nodes[static_cast<size_t> (nodeIndex)];

            for (const auto connectionIndex : node.incomingConnections)
                node.inputLatencySamples = jmax (node.inputLatencySamples,
                                                 getSourceLatency (graph, graph.connections[static_cast<size_t> (connectionIndex)]));

            const auto nodeLatencySamples = jmax (0, node.processor->getLatencySamples());
            if (nodeLatencySamples > std::numeric_limits<int>::max() - node.inputLatencySamples)
                return Result::fail ("Audio graph path latency exceeds the sample range");

            node.outputLatencySamples = node.inputLatencySamples + nodeLatencySamples;
        }

        for (const auto connectionIndex : graph.graphOutputConnections)
            graph.graphLatencySamples = jmax (graph.graphLatencySamples,
                                              getSourceLatency (graph, graph.connections[static_cast<size_t> (connectionIndex)]));

        for (auto& connection : graph.connections)
        {
            const int destinationLatency = connection.destinationNodeIndex >= 0
                                             ? graph.nodes[static_cast<size_t> (connection.destinationNodeIndex)].inputLatencySamples
                                             : graph.graphLatencySamples;

            connection.delaySamples = jmax (0, destinationLatency - getSourceLatency (graph, connection));

            if (connection.delaySamples > 0)
            {
                if (connection.delaySamples >= std::numeric_limits<int>::max() - graph.maxBlockSize)
                    return Result::fail ("Audio graph compensation delay exceeds the sample range");

                DelayLine delayLine;
                delayLine.initialise (connection.type, connection.channels, connection.delaySamples, graph.maxBlockSize, midiReserveBytes);
                connection.delayLineIndex = static_cast<int> (graph.delayLines.size());
                graph.delayLines.push_back (std::move (delayLine));
            }
        }

        return Result::ok();
    }

    static TailTopology createTailTopology (const CompiledGraph& graph)
    {
        TailTopology topology;
        std::vector<int> positions (graph.nodes.size(), -1);

        const auto addSource = [&] (std::vector<int>& sources, int connectionIndex)
        {
            const auto sourceNodeIndex = graph.connections[static_cast<size_t> (connectionIndex)].sourceNodeIndex;

            if (sourceNodeIndex >= 0)
                sources.push_back (positions[static_cast<size_t> (sourceNodeIndex)]);
        };

        topology.nodes.reserve (graph.nodes.size());

        for (const auto nodeIndex : graph.topologicalOrder)
        {
            const auto& node = graph.nodes[static_cast<size_t> (nodeIndex)];
            TailNode tailNode { node.processor, {}, 0 };

            for (const auto connectionIndex : node.incomingConnections)
                addSource (tailNode.sources, connectionIndex);

            positions[static_cast<size_t> (nodeIndex)] = static_cast<int> (topology.nodes.size());
            topology.nodes.push_back (std::move (tailNode));
        }

        for (const auto connectionIndex : graph.graphOutputConnections)
            addSource (topology.outputSources, connectionIndex);

        return topology;
    }

    // Recomputes the graph tail, from a newly committed topology when one is given.
    // Returns true when the tail changed. Called by commits and by node notifications, on any thread.
    bool updateTailSamples (TailTopology* newTopology = nullptr)
    {
        const AudioLockType::ScopedLockType sl (tailLock);

        if (newTopology != nullptr)
            std::swap (tailTopology, *newTopology);

        const auto longestTail = [this] (const std::vector<int>& sources)
        {
            int tailSamples = 0;

            for (const auto source : sources)
                tailSamples = jmax (tailSamples, tailTopology.nodes[static_cast<size_t> (source)].outputTailSamples);

            return tailSamples;
        };

        for (auto& node : tailTopology.nodes)
        {
            const auto inputTailSamples = longestTail (node.sources);
            const auto nodeTailSamples = jmax (0, node.processor->getTailSamples());

            node.outputTailSamples = nodeTailSamples >= AudioProcessor::infiniteTailSamples - inputTailSamples
                                       ? AudioProcessor::infiniteTailSamples
                                       : inputTailSamples + nodeTailSamples;
        }

        const auto newTailSamples = longestTail (tailTopology.outputSources);
        return latestTailSamples.exchange (newTailSamples) != newTailSamples;
    }

    void fillStats (CompiledGraph& graph)
    {
        graph.stats.scratchAudioBuffers = static_cast<int> (graph.nodes.size());
        graph.stats.midiBuffers = static_cast<int> (graph.nodes.size());
        graph.stats.delayLines = static_cast<int> (graph.delayLines.size());
        graph.stats.totalCompensationSamples = graph.graphLatencySamples;
        graph.stats.maxPreallocatedBlockSize = graph.maxBlockSize;
        graph.stats.maxPreallocatedChannels = jmax (graph.graphInputChannels, graph.graphOutputChannels);

        for (const auto& node : graph.nodes)
            graph.stats.maxPreallocatedChannels = jmax (graph.stats.maxPreallocatedChannels, node.workChannels);
    }

    void storeStats (const AudioGraphAllocationStats& stats) noexcept
    {
        latestScratchAudioBuffers.store (stats.scratchAudioBuffers);
        latestMidiBuffers.store (stats.midiBuffers);
        latestDelayLines.store (stats.delayLines);
        latestTotalCompensationSamples.store (stats.totalCompensationSamples);
        latestMaxPreallocatedChannels.store (stats.maxPreallocatedChannels);
        latestMaxPreallocatedBlockSize.store (stats.maxPreallocatedBlockSize);
    }

    void captureGraphInput (CompiledGraph& graph,
                            const AudioProcessContext<float>& context,
                            int startSample,
                            int numSamples)
    {
        graph.graphInputAudio.clear (0, numSamples);

        int offset = 0;
        for (size_t bus = 0; bus < graph.inputBusChannels.size(); ++bus)
        {
            for (int channel = 0; channel < graph.inputBusChannels[bus]; ++channel, ++offset)
            {
                if (bus < context.inputs.size())
                {
                    if (const auto* source = context.inputs[bus].getReadPointer (channel))
                        graph.graphInputAudio.copyFrom (offset, 0, source + startSample, numSamples);
                }
                else if (offset < context.audio.getNumChannels())
                    graph.graphInputAudio.copyFrom (offset, 0, context.audio, offset, startSample, numSamples);
            }
        }

        graph.graphInputMidi.clear();
        graph.graphInputMidi.addEvents (context.midi, startSample, numSamples, -startSample);
    }

    void processNode (CompiledGraph& graph,
                      int nodeIndex,
                      int numSamples,
                      AudioPlayHead* playHead)
    {
        auto& node = graph.nodes[static_cast<size_t> (nodeIndex)];

        node.audioBuffer.setSize (node.workChannels, numSamples, false, false, true);
        node.audioBuffer.clear (0, numSamples);
        node.midiBuffer.clear();

        for (const auto connectionIndex : node.incomingConnections)
            routeConnection (graph, graph.connections[static_cast<size_t> (connectionIndex)], node.audioBuffer, node.midiBuffer, numSamples);

        const CriticalSection::ScopedTryLockType lock (node.processor->getProcessLock());
        if (! lock.isLocked() || node.processor->isSuspended())
        {
            node.audioBuffer.clear();
            node.midiBuffer.clear();
            return;
        }

        ParameterChangeBuffer emptyParams;
        AudioProcessContext<float> nodeCtx { node.audioBuffer, node.midiBuffer, emptyParams, playHead, node.inputs, node.outputs };
        node.processor->processBlock (nodeCtx);

        // A processor may clear the buffer and then write through the output views.
        node.audioBuffer.setNotClear();
    }

    void processLevels (CompiledGraph& graph, int numSamples, AudioPlayHead* playHead)
    {
        for (auto& level : graph.executionLevels)
        {
            if (level.empty())
                continue;

            const auto generation = workGeneration.load (std::memory_order_relaxed) + 1;

            activeGraph.store (&graph, std::memory_order_relaxed);
            activeLevel.store (&level, std::memory_order_relaxed);
            activeNumSamples.store (numSamples, std::memory_order_relaxed);
            activePlayHead.store (playHead, std::memory_order_relaxed);
            nextJobIndex.store (0, std::memory_order_relaxed);
            remainingJobs.store (static_cast<int> (level.size()), std::memory_order_release);
            activeGeneration.store (generation, std::memory_order_release);
            workGeneration.store (generation, std::memory_order_release);
            workerReadyEvent.reset();
            workerReadyEvent.signal();

            drainActiveJobs (generation, false);

            while (remainingJobs.load (std::memory_order_acquire) > 0)
                ;

            activeGeneration.store (0, std::memory_order_release);

            while (activeWorkerDrains.load (std::memory_order_acquire) > 0)
                ;

            workerReadyEvent.reset();
        }

        activeGraph.store (nullptr, std::memory_order_relaxed);
        activeLevel.store (nullptr, std::memory_order_relaxed);
        activeNumSamples.store (0, std::memory_order_relaxed);
        activePlayHead.store (nullptr, std::memory_order_relaxed);
        activeGeneration.store (0, std::memory_order_release);
    }

    void drainActiveJobs (int generation, bool workerThread)
    {
        const ScopedWorkerDrain scopedWorkerDrain (activeWorkerDrains, workerThread);

        if (activeGeneration.load (std::memory_order_acquire) != generation)
            return;

        auto* graph = activeGraph.load (std::memory_order_relaxed);
        auto* level = activeLevel.load (std::memory_order_relaxed);

        if (graph == nullptr || level == nullptr)
            return;

        const int numSamples = activeNumSamples.load (std::memory_order_relaxed);
        auto* const playHead = activePlayHead.load (std::memory_order_relaxed);

        for (;;)
        {
            if (activeGeneration.load (std::memory_order_acquire) != generation)
                break;

            const int jobIndex = nextJobIndex.fetch_add (1);

            if (jobIndex >= static_cast<int> (level->size()))
                break;

            processNode (*graph, (*level)[static_cast<size_t> (jobIndex)], numSamples, playHead);

            remainingJobs.fetch_sub (1, std::memory_order_acq_rel);
        }
    }

    void routeConnection (CompiledGraph& graph,
                          CompiledConnection& connection,
                          AudioBuffer<float>& destinationAudio,
                          MidiBuffer& destinationMidi,
                          int numSamples,
                          int destinationStartSample = 0,
                          int midiSampleOffset = 0)
    {
        if (connection.type == GraphSignalType::audio)
        {
            const auto& sourceAudio = getSourceAudioBuffer (graph, connection);

            if (connection.delayLineIndex >= 0)
                routeDelayedAudio (graph.delayLines[static_cast<size_t> (connection.delayLineIndex)], sourceAudio, connection, destinationAudio, numSamples, destinationStartSample);
            else
                routeAudio (sourceAudio, connection, destinationAudio, numSamples, destinationStartSample);

            return;
        }

        const auto& sourceMidi = getSourceMidiBuffer (graph, connection);

        if (connection.delayLineIndex >= 0)
            routeDelayedMidi (graph.delayLines[static_cast<size_t> (connection.delayLineIndex)], sourceMidi, destinationMidi, numSamples, midiSampleOffset);
        else
            destinationMidi.addEvents (sourceMidi, 0, numSamples, midiSampleOffset);
    }

    const AudioBuffer<float>& getSourceAudioBuffer (CompiledGraph& graph, const CompiledConnection& connection) const
    {
        if (connection.sourceNodeIndex < 0)
            return graph.graphInputAudio;

        return graph.nodes[static_cast<size_t> (connection.sourceNodeIndex)].audioBuffer;
    }

    const MidiBuffer& getSourceMidiBuffer (CompiledGraph& graph, const CompiledConnection& connection) const
    {
        if (connection.sourceNodeIndex < 0)
            return graph.graphInputMidi;

        return graph.nodes[static_cast<size_t> (connection.sourceNodeIndex)].midiBuffer;
    }

    void routeAudio (const AudioBuffer<float>& sourceAudio,
                     const CompiledConnection& connection,
                     AudioBuffer<float>& destinationAudio,
                     int numSamples,
                     int destinationStartSample)
    {
        const int channels = jmin (connection.channels,
                                   jmax (0, sourceAudio.getNumChannels() - connection.sourceOffset),
                                   jmax (0, destinationAudio.getNumChannels() - connection.destinationOffset));

        for (int channel = 0; channel < channels; ++channel)
            destinationAudio.addFrom (connection.destinationOffset + channel,
                                      destinationStartSample,
                                      sourceAudio,
                                      connection.sourceOffset + channel,
                                      0,
                                      numSamples);
    }

    void routeDelayedAudio (DelayLine& delayLine,
                            const AudioBuffer<float>& sourceAudio,
                            const CompiledConnection& connection,
                            AudioBuffer<float>& destinationAudio,
                            int numSamples,
                            int destinationStartSample)
    {
        if (delayLine.delaySamples <= 0)
        {
            routeAudio (sourceAudio, connection, destinationAudio, numSamples, destinationStartSample);
            return;
        }

        const int inputChannels = sourceAudio.getNumChannels() - connection.sourceOffset;
        const int outputChannels = destinationAudio.getNumChannels() - connection.destinationOffset;
        const int ringSize = delayLine.audio.getNumSamples();

        for (int sample = 0; sample < numSamples; ++sample)
        {
            const int position = delayLine.writePosition - delayLine.delaySamples;
            const int readPosition = position < 0 ? position + ringSize : position;

            for (int channel = 0; channel < connection.channels; ++channel)
            {
                if (channel < outputChannels)
                {
                    const float delayedSample = delayLine.audio.getReadPointer (channel)[readPosition];
                    destinationAudio.addFrom (connection.destinationOffset + channel, destinationStartSample + sample, &delayedSample, 1);
                }

                delayLine.audio.getWritePointer (channel)[delayLine.writePosition] =
                    channel < inputChannels ? sourceAudio.getReadPointer (connection.sourceOffset + channel)[sample] : 0.0f;
            }

            delayLine.writePosition = (delayLine.writePosition + 1) % ringSize;
        }
    }

    void routeDelayedMidi (DelayLine& delayLine,
                           const MidiBuffer& sourceMidi,
                           MidiBuffer& destinationMidi,
                           int numSamples,
                           int midiSampleOffset)
    {
        delayLine.nextPendingMidi.clear();

        for (const auto metadata : delayLine.pendingMidi)
        {
            if (metadata.samplePosition < numSamples)
                destinationMidi.addEvent (metadata.data, metadata.numBytes, midiSampleOffset + metadata.samplePosition);
            else
                delayLine.nextPendingMidi.addEvent (metadata.data, metadata.numBytes, metadata.samplePosition - numSamples);
        }

        for (const auto metadata : sourceMidi)
        {
            if (metadata.samplePosition < 0 || metadata.samplePosition >= numSamples)
                continue;

            const int delayedPosition = metadata.samplePosition + delayLine.delaySamples;

            if (delayedPosition < numSamples)
                destinationMidi.addEvent (metadata.data, metadata.numBytes, midiSampleOffset + delayedPosition);
            else
                delayLine.nextPendingMidi.addEvent (metadata.data, metadata.numBytes, delayedPosition - numSamples);
        }

        delayLine.pendingMidi.swapWith (delayLine.nextPendingMidi);
    }

    void swapPendingPlan()
    {
        if (auto* nextPlan = pendingPlan.exchange (nullptr))
        {
            retirePlan (currentPlan);
            currentPlan = nextPlan;
        }
    }

    void retirePlan (CompiledGraph* plan) noexcept
    {
        if (plan == nullptr)
            return;

        auto* head = retiredPlans.load();

        do
        {
            plan->nextRetired = head;
        } while (! retiredPlans.compare_exchange_weak (head, plan));
    }

    void deleteRetiredPlans()
    {
        auto* plan = retiredPlans.exchange (nullptr);

        while (plan != nullptr)
        {
            auto* next = plan->nextRetired;
            delete plan;
            plan = next;
        }
    }

    void deleteRetiredPlansIfUnused()
    {
        if (activeProcessBlocks.load (std::memory_order_acquire) == 0)
            deleteRetiredPlans();
    }

    void resizeWorkers (int newNumThreads)
    {
        while (static_cast<int> (workers.size()) > newNumThreads)
        {
            workers.back()->signalThreadShouldExit();
            workerReadyEvent.signal();
            workers.pop_back();
        }

        if (! workers.empty())
            workerReadyEvent.reset();

        while (static_cast<int> (workers.size()) < newNumThreads)
        {
            auto worker = std::make_unique<WorkerThread> (*this, static_cast<int> (workers.size()));
            worker->startThread (Thread::Priority::highest);
            workers.push_back (std::move (worker));
        }
    }

    bool hasCompiledPlan() const noexcept
    {
        return hasPublishedPlan.load();
    }

    void synchronizeNodeListeners (const std::vector<ModelNode>& nodesSnapshot)
    {
        for (auto iterator = listenedProcessors.begin(); iterator != listenedProcessors.end();)
        {
            const auto nodeIterator = std::find_if (nodesSnapshot.begin(), nodesSnapshot.end(), [id = iterator->first] (const ModelNode& node)
            {
                return node.id.getRawID() == id;
            });

            auto processor = iterator->second.lock();
            const bool shouldKeep = nodeIterator != nodesSnapshot.end()
                                 && processor != nullptr
                                 && nodeIterator->processor == processor;

            if (shouldKeep)
            {
                ++iterator;
                continue;
            }

            if (processor != nullptr)
                processor->removeListener (this);

            iterator = listenedProcessors.erase (iterator);
        }

        for (const auto& node : nodesSnapshot)
        {
            if (node.processor == nullptr || listenedProcessors.find (node.id.getRawID()) != listenedProcessors.end())
                continue;

            node.processor->addListener (this);
            listenedProcessors[node.id.getRawID()] = node.processor;
        }
    }

    void removeNodeListeners()
    {
        for (auto& [_, processorReference] : listenedProcessors)
            if (auto processor = processorReference.lock())
                processor->removeListener (this);

        listenedProcessors.clear();
    }

    AudioGraphProcessor& owner;
    std::shared_ptr<AudioGraphModel> model;
    AudioGraphModel::Snapshot committedSnapshot;
    AudioLockType commitLock;
    AudioLockType workgroupLock;
    AudioLockType tailLock;
    TailTopology tailTopology;
    std::atomic<uint64_t> lastCommittedTopologyRevision { 0 };
    std::atomic<uint64_t> latencyChangeCounter { 0 };
    std::atomic<uint64_t> lastCommittedLatencyChangeCounter { 0 };
    std::atomic<bool> commitInProgress { false };
    std::atomic<int> desiredWorkerThreads { 0 };
    std::atomic<int> latestLatencySamples { 0 };
    std::atomic<int> latestTailSamples { 0 };
    std::atomic<int> latestScratchAudioBuffers { 0 };
    std::atomic<int> latestMidiBuffers { 0 };
    std::atomic<int> latestDelayLines { 0 };
    std::atomic<int> latestTotalCompensationSamples { 0 };
    std::atomic<int> latestMaxPreallocatedChannels { 0 };
    std::atomic<int> latestMaxPreallocatedBlockSize { 0 };
    std::unordered_map<uint64_t, PreparedNodeState> preparedNodes;
    std::unordered_map<uint64_t, std::weak_ptr<AudioProcessor>> listenedProcessors;
    AudioWorkgroup workgroup;
    float sampleRate = 44100.0f;
    int maxBlockSize = 1024;
    float lastCompiledSampleRate = 0.0f;
    int lastCompiledMaxBlockSize = 0;
    std::atomic<bool> hasPublishedPlan { false };
    std::atomic<int> activeProcessBlocks { 0 };
    std::atomic<CompiledGraph*> pendingPlan { nullptr };
    std::atomic<CompiledGraph*> retiredPlans { nullptr };
    CompiledGraph* currentPlan = nullptr;
    std::vector<std::unique_ptr<WorkerThread>> workers;
    WaitableEvent workerReadyEvent { true };
    std::atomic<int> workGeneration { 0 };
    std::atomic<int> nextJobIndex { 0 };
    std::atomic<int> remainingJobs { 0 };
    std::atomic<CompiledGraph*> activeGraph { nullptr };
    std::atomic<std::vector<int>*> activeLevel { nullptr };
    std::atomic<int> activeNumSamples { 0 };
    std::atomic<AudioPlayHead*> activePlayHead { nullptr };
    std::atomic<int> activeGeneration { 0 };
    std::atomic<int> activeWorkerDrains { 0 };
};

//==============================================================================
AudioGraphProcessor::Pimpl::WorkerThread::WorkerThread (Pimpl& ownerIn, int index)
    : Thread ("Audio Graph Worker " + String (index + 1))
    , owner (ownerIn)
{
}

AudioGraphProcessor::Pimpl::WorkerThread::~WorkerThread()
{
    stopThread (2000);
}

void AudioGraphProcessor::Pimpl::WorkerThread::run()
{
    int lastGeneration = 0;
    WorkgroupToken workgroupToken;

    while (! threadShouldExit())
    {
        owner.workerReadyEvent.wait (-1.0);

        if (threadShouldExit())
            break;

        const int generation = owner.workGeneration.load (std::memory_order_acquire);
        if (generation == lastGeneration)
            continue;

        lastGeneration = generation;

        ScopedNoDenormals noDenormals;
        owner.joinWorkgroup (workgroupToken);
        owner.drainActiveJobs (generation, true);
    }
}

//==============================================================================
AudioBusLayout AudioGraphProcessor::createDefaultBusLayout()
{
    return AudioBusLayout ({ AudioBus ("Input", AudioBus::Type::Audio, AudioBus::Direction::Input, 2),
                             AudioBus ("MIDI Input", AudioBus::Type::Midi, AudioBus::Direction::Input, 1) },
                           { AudioBus ("Output", AudioBus::Type::Audio, AudioBus::Direction::Output, 2),
                             AudioBus ("MIDI Output", AudioBus::Type::Midi, AudioBus::Direction::Output, 1) });
}

AudioGraphProcessor::AudioGraphProcessor (std::shared_ptr<AudioGraphModel> model,
                                          AudioBusLayout busLayout)
    : AudioProcessor ("Audio Graph", std::move (busLayout))
    , pimpl (std::make_unique<Pimpl> (*this, std::move (model)))
{
}

AudioGraphProcessor::~AudioGraphProcessor() = default;

std::shared_ptr<AudioGraphModel> AudioGraphProcessor::getModel() const noexcept
{
    return pimpl->model;
}

Result AudioGraphProcessor::commitChanges()
{
    return pimpl->commitChanges();
}

Result AudioGraphProcessor::validateConnection (const AudioGraphConnection& connection) const
{
    return pimpl->validateConnection (connection);
}

void AudioGraphProcessor::setNumWorkerThreads (int numThreads)
{
    pimpl->setNumWorkerThreads (numThreads);
}

int AudioGraphProcessor::getNumWorkerThreads() const noexcept
{
    return pimpl->desiredWorkerThreads.load();
}

void AudioGraphProcessor::setAudioWorkgroup (AudioWorkgroup workgroup)
{
    pimpl->setAudioWorkgroup (std::move (workgroup));
}

AudioGraphAllocationStats AudioGraphProcessor::getAllocationStats() const noexcept
{
    return pimpl->getAllocationStats();
}

bool AudioGraphProcessor::hasUncommittedChanges() const noexcept
{
    return pimpl->model->getTopologyRevision() != pimpl->lastCommittedTopologyRevision.load()
        || pimpl->latencyChangeCounter.load() != pimpl->lastCommittedLatencyChangeCounter.load();
}

std::unique_ptr<XmlElement> AudioGraphProcessor::createXml() const
{
    auto result = pimpl->model->createXml();

    if (! result)
        return nullptr;

    return std::move (result).getValue();
}

Result AudioGraphProcessor::restoreFromXml (const XmlElement& xml)
{
    return pimpl->restoreFromXml (xml);
}

void AudioGraphProcessor::prepareToPlay (const AudioSpec& spec)
{
    pimpl->prepareToPlay (spec);
}

void AudioGraphProcessor::releaseResources()
{
    pimpl->releaseResources();
}

void AudioGraphProcessor::processBlock (AudioProcessContext<float>& context)
{
    pimpl->processBlock (context);
}

void AudioGraphProcessor::flush()
{
    pimpl->flush();
}

int AudioGraphProcessor::getLatencySamples()
{
    return pimpl->latestLatencySamples.load();
}

int AudioGraphProcessor::getTailSamples()
{
    return pimpl->latestTailSamples.load();
}

Result AudioGraphProcessor::loadStateFromMemory (const MemoryBlock& memoryBlock)
{
    return pimpl->loadStateFromMemory (memoryBlock);
}

Result AudioGraphProcessor::saveStateIntoMemory (MemoryBlock& memoryBlock)
{
    return pimpl->saveStateIntoMemory (memoryBlock);
}

} // namespace yup
