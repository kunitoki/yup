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

namespace detail
{

//==============================================================================
/** Owns the code the kernels of a graph point to: the JIT runtime, or the
    WebAssembly modules. A graph keeps it alive, and knows nothing more of it. */
struct YdspKernelOwner
{
    virtual ~YdspKernelOwner() = default;

    /** Registers the kernels in the calling JS realm. A no-op for native code. */
    virtual Result prewarm() const { return Result::ok(); }

#if YUP_WASM
    virtual void releaseInCurrentRealm() const noexcept = 0;

    /** Checks realm-local registrations before any graph state is changed. */
    virtual bool beginBlock() const noexcept { return true; }
#endif
};

//==============================================================================
/** What an event carries to the handler of a node. */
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
/** A node of a graph: one kernel with its voices, its events and its wiring. */
struct YdspGraphNode
{
    String instanceName;
    String processorName;

    YdspCompiledKernel kernel;
    YdspCompiledKernel initKernel;
    YdspCompiledKernel batchKernel;

    int voiceCount = 1;    // voices this member runs (always the owning group's count)
    int groupIndex = -1;   // index into the voice groups of the graph
    bool isEventDriven = false;

    bool isMidiOnly = false;
    int batchVoiceWidth = 0;
    bool batchAutomation = false;
    int batchFloat32Scalars = 0;
    int batchInt32Scalars = 0;
    int batchInt32ArrayOffset = 0;
    bool hasIntraGroupInputs = false;
    bool hasIntraGroupOutputs = false;
    bool handledAsBatchThisBlock = false;
    bool hasQueuedVoiceCalls = false;

    struct FeedbackVoice
    {
        std::vector<size_t> callOrder;
        std::vector<uint64> meterBits;
        size_t nextCall = 0;
        bool awake = false;
    };

    int feedbackRegion = -1;
    std::vector<FeedbackVoice> feedbackVoices;
    size_t nextAutomation = 0;

    struct EventInputBinding
    {
        // Position of this node's own declared `input event` endpoint,
        // in declaration order - local to the node, not an index into
        // the event inputs of the graph. It is the same number whether the event
        // arrived through an explicit graph-input connection (via
        // the routes of the graph) or from another node's `emit`.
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
    void clearVoiceCalls() noexcept
    {
        if (! hasQueuedVoiceCalls)
            return;

        for (auto& calls : voicePendingCalls)
            calls.clear();
        hasQueuedVoiceCalls = false;
    }

    YdspOutputEventQueue outputEventQueue; // per node, not per voice (Phase 2 concern)

    struct RoutedEventEdge
    {
        int dstNode = -1;            // -1 = graph boundary (deliver to host midiOut)
        int dstEventInputIndex = -1; // local input or graph output slot
        int compensationSamples = 0;
        int groupBucket = -1;        // shared bank destination, if any
    };

    std::vector<std::vector<RoutedEventEdge>> outputRouting; // outer index = this node's own srcEndpoint (matches Entry::endpointIndex)

    struct CarriedEventEntry
    {
        int64_t sampleOffset = 0;
        int endpointIndex = -1; // non-negative until a delayed emit is routed
        const RoutedEventEdge* destination = nullptr; // resolved route in the immutable outputRouting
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
    YdspAlignedBytes batchState;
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

    struct VoiceMeter
    {
        int offset;
        YdspValueType type;
        bool peak;
        double result = 0.0;
    };

    std::vector<VoiceMeter> voiceMeters;

    int stateOffset = 0;        // byte offset into state
    size_t stateSize = 0;       // bytes
    size_t stateScalarSize = 0; // bytes; stateArrays = state + this

    struct Transform
    {
        std::shared_ptr<FFTProcessor<float>> engine;
        int inputOffset;
        int outputOffset;
        bool inverse;
    };
    std::vector<Transform> transforms;

    int activityByteOffset = -1;

    bool accumulatesToRuntimeOutputs = true;
    bool overwritesOutputs = false;
    bool readsOverwrittenInputs = false;
    bool hasAccumulatedThisBlock = false;

    std::vector<int> paramByteOffsets;
    std::vector<int> paramGlobalSlots;

    std::vector<YdspStreamConnection> inputConnections;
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
    std::vector<YdspRateConverter> rateConverters; // one per voice, empty at the graph rate
};

} // namespace detail

} // namespace yup
