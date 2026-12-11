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

#pragma once

namespace yup
{

//==============================================================================

namespace detail
{

YdspElementType toElementType (YdspValueType type) noexcept
{
    switch (type)
    {
        case YdspValueType::float32Type:
            return YdspElementType::float32;
        case YdspValueType::float64Type:
            return YdspElementType::float64;
        case YdspValueType::int32Type:
            return YdspElementType::int32;
        case YdspValueType::int64Type:
            return YdspElementType::int64;
        case YdspValueType::boolType:
            return YdspElementType::boolean;
    }

    return YdspElementType::float32;
}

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
    return isFloatValueType (value.type) ? value.asDouble : static_cast<double> (value.asInt);
}

//==============================================================================
/** Zeroed byte storage whose first byte sits on a
    ydspStateAlignmentBytes boundary, which the state layout and
    the widened stream loops assume of the memory the graph hands a kernel. */
class YdspAlignedBytes
{
public:
    YdspAlignedBytes() = default;

    YdspAlignedBytes (YdspAlignedBytes&& other) noexcept
        : storage (std::move (other.storage))
        , alignedData (other.alignedData)
        , numAlignedBytes (other.numAlignedBytes)
    {
        other.alignedData = nullptr;
        other.numAlignedBytes = 0;
    }

    YdspAlignedBytes& operator= (YdspAlignedBytes&& other) noexcept
    {
        if (this != &other)
        {
            storage = std::move (other.storage);
            alignedData = other.alignedData;
            numAlignedBytes = other.numAlignedBytes;
            other.alignedData = nullptr;
            other.numAlignedBytes = 0;
        }

        return *this;
    }

    void resize (size_t numBytes)
    {
        storage.assign (numBytes + static_cast<size_t> (ydspStateAlignmentBytes - 1), 0);
        alignedData = snapPointerToAlignment (storage.data(), static_cast<size_t> (ydspStateAlignmentBytes));
        numAlignedBytes = numBytes;
    }

    void fillWithZeros() noexcept { std::fill (storage.begin(), storage.end(), uint8_t (0)); }

    uint8_t* data() noexcept { return alignedData; }
    const uint8_t* data() const noexcept { return alignedData; }
    size_t size() const noexcept { return numAlignedBytes; }

private:
    std::vector<uint8_t> storage;
    uint8_t* alignedData = nullptr;
    size_t numAlignedBytes = 0;

    YUP_DECLARE_NON_COPYABLE (YdspAlignedBytes)
};

//==============================================================================
/** Owns the code the kernels of a graph point to: the JIT runtime, or the
    WebAssembly modules. A graph keeps it alive, and knows nothing more of it. */
struct YdspKernelOwner
{
    virtual ~YdspKernelOwner() = default;

    /** Registers the kernels in the calling JS realm. A no-op for native code. */
    virtual void prewarm() {}
};

//==============================================================================
struct YdspBufferView
{
    const void* data = nullptr;
    YdspElementType type = YdspElementType::float32;
    size_t numElements = 0;
};

template <size_t Index, typename BufferVariant>
using YdspBufferElement = std::remove_cv_t<std::remove_pointer_t<decltype (std::declval<std::variant_alternative_t<Index, BufferVariant>>().data())>>;

// Reads the active alternative without std::visit, whose dispatch through a
// function table costs a call on a path process() takes several times a block.
template <typename BufferVariant>
YdspBufferView getStreamBufferView (const BufferVariant& buffer) noexcept
{
    static_assert (std::variant_size_v<BufferVariant> == 4);
    static_assert (std::is_same_v<YdspBufferElement<0, BufferVariant>, float>);
    static_assert (std::is_same_v<YdspBufferElement<1, BufferVariant>, double>);
    static_assert (std::is_same_v<YdspBufferElement<2, BufferVariant>, int32_t>);
    static_assert (std::is_same_v<YdspBufferElement<3, BufferVariant>, int64_t>);

    YdspBufferView view;

    if (const auto* span = std::get_if<0> (&buffer))
    {
        view.data = span->data();
        view.numElements = span->size();
        view.type = YdspElementType::float32;
    }
    else if (const auto* span = std::get_if<1> (&buffer))
    {
        view.data = span->data();
        view.numElements = span->size();
        view.type = YdspElementType::float64;
    }
    else if (const auto* span = std::get_if<2> (&buffer))
    {
        view.data = span->data();
        view.numElements = span->size();
        view.type = YdspElementType::int32;
    }
    else if (const auto* span = std::get_if<3> (&buffer))
    {
        view.data = span->data();
        view.numElements = span->size();
        view.type = YdspElementType::int64;
    }

    return view;
}

} // namespace detail

//==============================================================================
struct YdspEventPayload
{
    float pitch = 0.0f;
    float velocity = 0.0f;
    float pressure = 0.0f;
    float slide = 0.0f;
    float bend = 0.0f;
    float value = 0.0f;
    int32_t index = 0;
    int32_t flags = 0;
    int32_t channel = 0;
};

//==============================================================================

struct YdspAudioGraph::Pimpl
{
    YdspTraceQueue traceQueue;

    Pimpl();
    ~Pimpl();

    /** Builds the nodes, the wiring, the parameters and the meters. `kernels`
        is the table the `function` indices of the description address. */
    Result build (const YdspGraphDescription& description, const std::vector<YdspCompiledKernel>& kernels);

    using StreamConnection = detail::YdspStreamConnection;

    //==========================================================================
    // A compiled node (one kernel plus its wiring).

    struct Node
    {
        String instanceName;
        String processorName;

        YdspCompiledKernel kernel;
        YdspCompiledKernel initKernel;
        YdspCompiledKernel batchKernel;

        int voiceCount = 1;    // voices this member runs (always the owning group's count)
        int groupIndex = -1;   // index into Pimpl::voiceGroups
        bool isEventDriven = false;

        bool isMidiOnly = false;
        int batchVoiceWidth = 0;
        int batchFloat32Scalars = 0;
        int batchInt32Scalars = 0;
        int batchInt32ArrayOffset = 0;
        bool hasIntraGroupInputs = false;
        bool hasIntraGroupOutputs = false;
        bool handledAsBatchThisBlock = false;

        struct EventInputBinding
        {
            // Position of this node's own declared `input event` endpoint,
            // in declaration order - local to the node, not an index into
            // Pimpl::eventInputNames. It is the same number whether the event
            // arrived through an explicit graph-input connection (via
            // Pimpl::graphInputRouting) or from another node's `emit`.
            int eventInputSlot = -1;
            std::array<YdspCompiledKernel, numProcessorEventShapes> handlers;
        };

        std::vector<EventInputBinding> eventInputs;

        struct PendingHandlerCall
        {
            int sampleOffset = 0;
            int eventInputIndex = 0;
            YdspEventShape shape = YdspEventShape::noteOn;
            YdspEventPayload payload;
        };

        std::vector<std::vector<PendingHandlerCall>> voicePendingCalls;

        YdspOutputEventQueue outputEventQueue; // per node, not per voice (Phase 2 concern)

        struct RoutedEventEdge
        {
            int dstNode = -1;            // -1 = graph boundary (deliver to host midiOut)
            int dstEventInputIndex = -1; // valid only when dstNode >= 0 (see below)
            int compensationSamples = 0;
        };

        std::vector<std::vector<RoutedEventEdge>> outputRouting; // outer index = this node's own srcEndpoint (matches Entry::endpointIndex)

        struct CarriedEventEntry
        {
            int sampleOffset = 0;        // remaining compensated offset relative to the next block's start
            int dstNode = -1;            // -1 = graph boundary (deliver to host midiOut)
            int dstEventInputIndex = -1; // valid only when dstNode >= 0 (see RoutedEventEdge above)
            int64_t shapeTag = 0;
            YdspEventContext fields {}; // snapshot of the emitted record's fields, same as YdspOutputEventQueue::Entry::fields
        };

        std::vector<CarriedEventEntry> carryQueue;

        std::vector<int> pendingAllSoundOffOffsets;

        struct PendingAutomation
        {
            int sampleOffset = 0;
            int localParamIndex = 0;  // index into this node's own param block
            int globalParamSlot = -1; // the host-facing slot (for persistence)
            float value = 0.0f;
        };

        std::vector<PendingAutomation> pendingAutomation;

        std::vector<std::pair<int, float>> automationParamSnapshot;
        std::vector<float> voiceScratch;
        std::vector<float*> voiceScratchPtrs;
        detail::YdspAlignedBytes batchState;
        std::vector<float> batchScratch;
        std::vector<void*> batchOutputPtrs;
        std::vector<int> activeBatchableVoices;
        std::vector<size_t> automationOrder;
        std::vector<size_t> pendingCallOrder;
        std::vector<void*> subBlockInputs;
        std::vector<void*> subBlockOutputs;

        int numInputs = 0;
        int numOutputs = 0;

        int paramOffset = 0; // into the parameter block
        int numParams = 0;
        int paramOutOffset = 0; // into the meter block
        int numParamOuts = 0;

        int stateOffset = 0;        // byte offset into state
        size_t stateSize = 0;       // bytes
        size_t stateScalarSize = 0; // bytes; stateArrays = state + this

        int activityByteOffset = -1;

        bool accumulatesToRuntimeOutputs = true;
        bool overwritesOutputs = false;
        bool hasAccumulatedThisBlock = false;

        std::vector<int> paramByteOffsets;
        std::vector<int> paramGlobalSlots;

        std::vector<StreamConnection> inputConnections;
        std::vector<int> inputConnectionStart;
        std::vector<void*> inputMixPtrs;

        std::vector<int> outputSlotBuffer;   // -2 internal, -1 graph output
        std::vector<int> outputSlotScratch;  // scratch byte offset for internal outputs
        std::vector<int> outputSlotGraphOut; // graph output index when outputSlotBuffer == -1

        std::vector<int> inputElemSizes;
        std::vector<int> outputElemSizes;
        std::vector<YdspValueType> inputElemTypes;
        std::vector<YdspValueType> outputElemTypes;

        std::vector<void*> runtimeInputs;
        std::vector<void*> runtimeOutputs;

        std::vector<std::pair<int, int>> paramCopies;

        int rateMultiplier = 1;
        int rateDivider = 1;
        std::unique_ptr<detail::YdspRateConverter> rateConverter; // null for a node at the rate of the graph
    };

    //==========================================================================
    // A replicated unit of execution: the voices of a bank and the nodes running them.

    using VoiceGroup = detail::YdspVoiceGroup;

    //==========================================================================
    // MIDI and MPE ingestion.

    struct EventIngest : public MPEInstrument::Listener
    {
        EventIngest (Pimpl& owner, int eventInputIndex) noexcept
            : owner (owner)
            , eventInputIndex (eventInputIndex)
        {
        }

        void noteAdded (MPENote note) override;
        void noteReleased (MPENote note) override;
        void notePitchbendChanged (MPENote note) override;
        void notePressureChanged (MPENote note) override;
        void noteTimbreChanged (MPENote note) override;

        Pimpl& owner;
        int eventInputIndex = 0; // the graph event input this instrument feeds
    };

    void ensureEventInputs();

    void setExpressionTrackingMode (MPEInstrument::TrackingMode mode);

    /** The number of simultaneously playing notes tracked without allocating. */
    static constexpr int maxTrackedNotes = 128;

    std::vector<String> eventInputNames;
    std::vector<EventIngest> eventIngests;
    std::vector<std::unique_ptr<MPEInstrument>> mpeInstruments;

    // Outer index = graph input event port (matches eventInputNames). Built
    // from explicit `graphInput -> node.inputEvent;` connections only - a
    // graph input event has no implicit broadcast to same-named node inputs.
    std::vector<std::vector<Node::RoutedEventEdge>> graphInputRouting;
    MPEInstrument::TrackingMode expressionTrackingMode = MPEInstrument::allNotesOnChannel;

    struct GroupEventTarget
    {
        int nodeIndex = -1;
        int localSlot = -1; // the member's own input-event endpoint slot
    };

    struct GroupEventBucket
    {
        int groupIndex = -1;
        std::vector<GroupEventTarget> targets;
    };

    std::vector<std::vector<GroupEventBucket>> groupEventBuckets;   // per port
    std::vector<std::vector<Node::RoutedEventEdge>> singleEventRoutes; // per port

    void buildEventRouteBuckets();

    int currentSampleOffset = 0;

    //==========================================================================

    bool valid = false;
    double sampleRate = 44100.0;
    int maxBlockSize = 0;
    int latencySamples = 0;

    // What the kernels of the nodes live in. Null for a generated program.
    std::unique_ptr<detail::YdspKernelOwner> kernelOwner;

    YdspExecutionReport report;
    YdspDiagnostics diagnostics;

    std::vector<Node> nodes;
    std::vector<VoiceGroup> voiceGroups;
    std::vector<int> topoOrder;

    detail::YdspParameterBank parameterBank;

    std::vector<YdspValueType> inputStreamTypes;
    std::vector<YdspValueType> outputStreamTypes;

    std::vector<std::vector<std::pair<int, int>>> paramSlotToNode;

    std::vector<StreamConnection> graphOutputSources;
    std::vector<int> graphOutputSourceStart;
    std::vector<bool> graphOutputDirect;
    bool hasMixedGraphOutputs = false; // some output is not written straight by one node

    detail::YdspAlignedBytes state;
    detail::YdspAlignedBytes scratch;

    // Stand-ins for the host output buffers, used for a block whose outputs
    // overlap its inputs. Empty when the graph is one kernel, which keeps the
    // scalar read/write order on its own.
    detail::YdspAlignedBytes isolatedOutputData;
    std::vector<YdspOutputBuffer> isolatedOutputs;

    std::atomic<uint64_t> droppedEventCount { 0 };

    /** Queues the value of a parameter, counting it as dropped when the queue is full. */
    template <typename Value>
    void queueParameter (int slot, YdspValueType type, Value value) noexcept
    {
        if (! parameterBank.writeParameter (slot, type, value))
            droppedEventCount.fetch_add (1, std::memory_order_relaxed);
    }

    /** Copies the graph parameters driving a node into its own block. */
    void copyGraphParameters (const Node& node) noexcept;

    void runInitKernels();

    //==========================================================================
    // Event ingestion and routing.

    void ingestChannelMessage (const MidiMessage& message, int eventInputIndex);
    void scheduleAllSoundOff (int eventInputIndex);
    void cancelPendingCalls (Node& node);
    void routeEvent (YdspEventShape shape, uint16_t noteId, const YdspEventPayload& payload, int sampleOffset, int eventInputIndex);
    void dispatchEventToNode (Node& node, YdspEventShape shape, uint16_t noteId, const YdspEventPayload& payload, int sampleOffset, int eventInputIndex);
    void dispatchEventToGroup (const GroupEventBucket& bucket, VoiceGroup& group, YdspEventShape shape, uint16_t noteId, const YdspEventPayload& payload, int sampleOffset, int origin);

    //==========================================================================
    // Mid-loop drain: routes a node's committed output events to their fan-out
    // destinations (another node, the graph boundary, or next block's carry
    // queue), once per node per block.

    void drainOutputEvents (Node& node, int srcNodeIndex, int blockSize, MidiBuffer* midiOut)
    {
        if (! node.carryQueue.empty() || ! node.outputEventQueue.entries.empty())
            routeOutputEvents (node, srcNodeIndex, blockSize, midiOut);
    }

    void routeOutputEvents (Node& node, int srcNodeIndex, int blockSize, MidiBuffer* midiOut);
    void deliverResolvedEvent (int dstNode, int dstEventInputIndex, int srcNodeIndex, int64_t shapeTag, const YdspEventContext& fields, int sampleOffset, int blockSize, MidiBuffer* midiOut);

    //==========================================================================
    // Voice allocation (resolve note events into per-voice pending calls).

    static bool handlesShape (const Node& node, int eventInputIndex, YdspEventShape shape) noexcept
    {
        const auto index = eventShapeIndex (shape);

        if (index < 0)
            return false;

        for (const auto& binding : node.eventInputs)
            if (binding.eventInputSlot == eventInputIndex)
                return binding.handlers[static_cast<size_t> (index)].isValid();

        return false;
    }

    static bool subscribesTo (const Node& node, int eventInputIndex) noexcept
    {
        for (const auto& binding : node.eventInputs)
            if (binding.eventInputSlot == eventInputIndex)
                return true;

        return false;
    }

    void pushPendingCall (Node& node, int voice, int sampleOffset, YdspEventShape shape, const YdspEventPayload& payload, int eventInputIndex);
    void resolveNoteOn (Node& node, VoiceGroup& group, uint16_t noteId, const YdspEventPayload& payload, int sampleOffset, int eventInputIndex);
    void resolveNoteOff (Node& node, VoiceGroup& group, uint16_t noteId, const YdspEventPayload& payload, int sampleOffset, int eventInputIndex);
    void resolveMonoNoteOn (Node& node, VoiceGroup& group, uint16_t noteId, const YdspEventPayload& payload, int sampleOffset, int eventInputIndex);
    void resolveMonoNoteOff (Node& node, VoiceGroup& group, uint16_t noteId, const YdspEventPayload& payload, int sampleOffset, int eventInputIndex);
    void soundMonoNote (Node& node, VoiceGroup& group, int heldIndex, int sampleOffset, bool isLegato);

    //==========================================================================
    // Stream wiring resolution (per block, before/after the kernel calls).

    const void* connectionSourceData (const StreamConnection& connection, Span<const YdspInputBuffer> inputs) const noexcept
    {
        if (connection.srcNode < 0)
            return detail::getStreamBufferView (inputs[static_cast<size_t> (connection.srcIndex)]).data;

        return nodes[static_cast<size_t> (connection.srcNode)].runtimeOutputs[static_cast<size_t> (connection.srcIndex)];
    }

    const void* connectionSourceAtVoice (const StreamConnection& connection, Span<const YdspInputBuffer> inputs, int voice) const noexcept
    {
        if (connection.srcNode < 0)
            return detail::getStreamBufferView (inputs[static_cast<size_t> (connection.srcIndex)]).data;

        if (connection.readsVoiceScratch)
            return nodes[static_cast<size_t> (connection.srcNode)].voiceScratchPtrs[static_cast<size_t> (connection.srcIndex)];

        return nodes[static_cast<size_t> (connection.srcNode)].runtimeOutputs[static_cast<size_t> (connection.srcIndex)];
    }

    void resolveNodeInputs (Node& node, Span<const YdspInputBuffer> inputs, int blockSize)
    {
        for (int s = 0; s < node.numInputs; ++s)
        {
            const auto first = node.inputConnectionStart[static_cast<size_t> (s)];
            const auto last = node.inputConnectionStart[static_cast<size_t> (s) + 1];
            jassert (last > first);

            if (last - first != 1)
            {
                mixNodeInput (node, s, inputs, blockSize);
                continue;
            }

            auto& connection = node.inputConnections[static_cast<size_t> (first)];
            const auto* data = connection.applyDelay (connectionSourceData (connection, inputs), blockSize);
            node.runtimeInputs[static_cast<size_t> (s)] = const_cast<void*> (data);
        }
    }

    void mixNodeInput (Node& node, int s, Span<const YdspInputBuffer> inputs, int blockSize);
    void resolveGroupMemberInputs (Node& node, Span<const YdspInputBuffer> inputs, int blockSize, int voice);

    void mixGraphOutputs (Span<const YdspInputBuffer> inputs, Span<YdspOutputBuffer> outputs, int blockSize);

    void prepareOutputIsolation (int maxBlockSize);
    void prepareBatchKernels (int maxBlockSize);
    bool outputsOverlapInputs (Span<const YdspInputBuffer> inputs, Span<YdspOutputBuffer> outputs, int blockSize) const noexcept;
    void copyOutputs (Span<YdspOutputBuffer> destination, Span<YdspOutputBuffer> source, int blockSize) const noexcept;

    void processPolyphonicGroup (VoiceGroup& group,
                                 int topoStart,
                                 YdspKernelContext& ctx,
                                 Span<const YdspInputBuffer> inputs,
                                 Span<YdspOutputBuffer> outputs,
                                 int blockSize,
                                 MidiBuffer* midiOut);

    //==========================================================================
    // Sample-accurate sub-block execution.

    void runKernelSubBlock (Node& node, YdspKernelContext& ctx, int offset, int length, bool polyphonic);

    bool voiceIsIdle (const Node& node, int voice) const noexcept
    {
        if (node.activityByteOffset < 0)
            return false;

        const auto& group = voiceGroups[static_cast<size_t> (node.groupIndex)];

        if (group.isVoiceHeld (voice))
            return false;

        const auto offset = static_cast<size_t> (node.stateOffset)
                          + static_cast<size_t> (voice) * node.stateSize
                          + static_cast<size_t> (node.activityByteOffset);

        if (offset + sizeof (int32_t) > state.size())
            return false;

        int32_t flag = 0;
        std::memcpy (&flag, state.data() + offset, sizeof (flag));

        return flag == 0;
    }

    void clearVoiceSpan (Node& node, int offset, int length, bool polyphonic)
    {
        for (int ch = 0; ch < node.numOutputs; ++ch)
        {
            auto* dst = polyphonic
                          ? node.voiceScratchPtrs[static_cast<size_t> (ch)]
                          : static_cast<float*> (node.runtimeOutputs[static_cast<size_t> (ch)]);

            std::fill (dst + offset, dst + offset + length, 0.0f);
        }
    }

    void silenceVoice (Node& node, YdspKernelContext& ctx);

    void applyAutomation (Node& node, const Node::PendingAutomation& autoEvent, const YdspKernelContext& ctx);
    void snapshotAutomationParams (Node& node, const YdspKernelContext& ctx);
    void restoreAutomationParams (Node& node, const YdspKernelContext& ctx);

    void processNodeWithSplits (Node& node, YdspKernelContext& ctx, int blockSize);
    void runVoiceBatchChunk (Node& node, YdspKernelContext& ctx, const int* voices, size_t count, int blockSize);
    void runNodeVoice (Node& node, YdspKernelContext& ctx, int voice, int blockSize, bool clearIdlePolyScratch = false);
    void invokeEventHandler (Node& node, const Node::PendingHandlerCall& call, const YdspKernelContext& ctx);
};

} // namespace yup
