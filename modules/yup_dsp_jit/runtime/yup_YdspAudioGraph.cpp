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

static void runTransform (void* context, void* stateArrays, int32 planIndex, int32 inverse) noexcept
{
    auto& node = *static_cast<YdspGraphNode*> (context);
    if (static_cast<size_t> (planIndex) >= node.transforms.size())
        return;

    const auto& plan = node.transforms[static_cast<size_t> (planIndex)];
    if (inverse != static_cast<int32> (plan.inverse))
        return;

    const auto* input = reinterpret_cast<const float*> (static_cast<uint8*> (stateArrays) + plan.inputOffset);
    auto* output = reinterpret_cast<float*> (static_cast<uint8*> (stateArrays) + plan.outputOffset);
    const int n = plan.engine->getSize();

    // The packed API stores Nyquist in the DC imaginary slot on every backend.
    if (plan.inverse)
    {
        std::copy_n (input, n, output);
        output[1] = input[n];
        plan.engine->performRealFFTInversePacked (output, output);
        FloatVectorOperations::multiply (output, 1.0f / static_cast<float> (n), n);
        return;
    }

    plan.engine->performRealFFTForwardPacked (input, output);
    output[n] = output[1];
    output[1] = output[n + 1] = 0.0f;
    for (int k = 1; k < n / 2; ++k)
    {
        output[2 * (n - k)] = output[2 * k];
        output[2 * (n - k) + 1] = -output[2 * k + 1];
    }
}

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

//==============================================================================
struct YdspBufferView
{
    const void* data = nullptr;
    YdspElementType type = YdspElementType::float32;
    size_t numElements = 0;
};

template <size_t Index, typename BufferVariant>
using YdspBufferElement = std::remove_cv_t<std::remove_pointer_t<decltype (std::declval<std::variant_alternative_t<Index, BufferVariant>>().data())>>;

template <typename BufferVariant>
forcedinline YdspBufferView getStreamBufferView (const BufferVariant& buffer) noexcept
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

static std::optional<int> totalBoundedIterations (const std::vector<YdspKernelReport>& kernels) noexcept
{
    int total = 0;
    for (const auto& kernel : kernels)
    {
        const int count = kernel.boundedIterationCount;
        if (count < 0 || count > std::numeric_limits<int>::max() - total)
            return std::nullopt;

        total += count;
    }
    return total;
}

static bool validTransportChanges (Span<const YdspTransportChange> changes, int numSamples) noexcept
{
    if (! changes.empty() && (changes.data() == nullptr || changes.size() > static_cast<size_t> (numSamples)))
        return false;

    int previous = -1;
    for (const auto& change : changes)
    {
        if (change.position == nullptr || change.sampleOffset <= previous || change.sampleOffset >= numSamples)
            return false;

        previous = change.sampleOffset;
    }

    return true;
}

static YdspKernelTransport captureTransport (const AudioPlayHead::PositionInfo* position, int offset, double sampleRate) noexcept
{
    YdspKernelTransport t;
    if (position == nullptr)
        return t;

    t.hostHasPosition = 1;
    t.hostPlaying = position->getIsPlaying();
    t.hostRecording = position->getIsRecording();
    t.hostLooping = position->getIsLooping();
    t.sampleOffset = offset;
    if (const auto loop = position->getLoopPoints(); loop && std::isfinite (loop->ppqStart) && std::isfinite (loop->ppqEnd) && loop->ppqStart < loop->ppqEnd)
    {
        t.hostLoopStart = loop->ppqStart;
        t.hostLoopEnd = loop->ppqEnd;
        t.hostHasLoopPoints = 1;
    }
    const auto bpm = position->getBpm().value_or (0.0);
    if (bpm > 0.0 && bpm <= std::numeric_limits<float>::max() && static_cast<float> (bpm) > 0.0f)
    {
        t.hostTempo = static_cast<float> (bpm);
        t.hostHasTempo = 1;
    }
    if (const auto ppq = position->getPpqPosition(); ppq && std::isfinite (*ppq))
    {
        t.hostPpq = *ppq;
        t.hostHasPpq = 1;
        if (t.hostPlaying)
            t.ppqPerSample = (t.hostHasTempo ? bpm : t.hostTempo) / (60.0 * sampleRate);
    }
    if (const auto bar = position->getPpqPositionOfLastBarStart(); bar && std::isfinite (*bar))
    {
        t.hostBarStart = *bar;
        t.hostHasBarStart = 1;
        t.advanceBar = t.hostPlaying && t.hostHasPpq;
    }
    if (const auto count = position->getBarCount())
    {
        t.hostBarCount = *count;
        t.hostHasBarCount = 1;
    }
    if (const auto meter = position->getTimeSignature(); meter && meter->numerator > 0 && meter->denominator > 0)
    {
        t.hostNumerator = meter->numerator;
        t.hostDenominator = meter->denominator;
        t.barLength = 4.0 * meter->numerator / meter->denominator;
        t.hostHasTimeSignature = 1;
    }
    if (const auto samples = position->getTimeInSamples())
    {
        t.hostTimeInSamples = *samples;
        t.hostHasTimeInSamples = 1;
        t.advanceSamples = t.hostPlaying;
    }
    return t;
}

} // namespace detail

//==============================================================================

// YdspExecutionReport

std::optional<int64> YdspNodeReport::maxVoiceFrames (int hostFrames) const noexcept
{
    if (hostFrames < 0 || voiceCount <= 0 || rateMultiplier <= 0 || rateDivider <= 0)
        return std::nullopt;

    const auto frames = (static_cast<int64> (hostFrames) * rateMultiplier + rateDivider - 1) / rateDivider;
    if (frames > std::numeric_limits<int64>::max() / voiceCount)
        return std::nullopt;

    return frames * voiceCount;
}

void YdspExecutionReport::describeGraph (const YdspGraphDescription& description)
{
    nodes.clear();
    unknownCosts = StringArray { "callbackTime", "hostInputTraffic", "actualKernelCalls", "totalMemoryBytes" };
    for (const auto& node : description.nodes)
    {
        const auto& processor = description.processors[static_cast<size_t> (node.processor)];
        const auto& kernel = *description.findProcessKernel (processor.name);
        nodes.push_back ({ node.instanceName, processor.name, node.voiceCount, node.rateMultiplier, node.rateDivider,
                           node.feedbackRegion, node.isEventDriven, static_cast<int> (kernel.stateSize),
                           node.voiceCount > 1 ? kernel.numOutputs : 0 });

        if (node.rateMultiplier != 1 || node.rateDivider != 1)
            unknownCosts.addIfNotAlreadyThere ("resamplerInternals");
        if (! kernel.transforms.empty())
            unknownCosts.addIfNotAlreadyThere ("fftInternals");
    }
}

const std::vector<YdspKernelReport>& YdspExecutionReport::getKernels() const noexcept
{
    return kernels;
}

std::vector<YdspKernelReport>& YdspExecutionReport::getKernels() noexcept
{
    return kernels;
}

int YdspExecutionReport::getTotalBoundedIterations() const noexcept
{
    return detail::totalBoundedIterations (kernels).value_or (0);
}

bool YdspExecutionReport::isProvenRealtimeSafe() const noexcept
{
    const auto safe = [] (const auto& kernel) { return kernel.provenRealtimeSafe; };
    return (nodes.empty() || ! kernels.empty())
        && std::all_of (kernels.begin(), kernels.end(), safe)
        && std::all_of (handlers.begin(), handlers.end(), safe)
        && detail::totalBoundedIterations (kernels).has_value();
}

//==============================================================================

#if YUP_EMSCRIPTEN
extern "C" void EMSCRIPTEN_KEEPALIVE ydspCommitOutputEvent (YdspOutputEventQueue* queue, int64_t shapeTag, int32_t sampleOffset, int32_t endpointIndex)
#else
extern "C" void ydspCommitOutputEvent (YdspOutputEventQueue* queue, int64_t shapeTag, int32_t sampleOffset, int32_t endpointIndex)
#endif
{
    if (queue == nullptr)
        return;

    if (queue->staging.sampleOffset >= 0 && queue->entries.size() < queue->entries.capacity())
        queue->entries.push_back ({ sampleOffset, endpointIndex, shapeTag, queue->staging });
    else
        queue->droppedCount.fetch_add (1, std::memory_order_relaxed);

    queue->staging.sampleOffset = 0;
}

#if YUP_EMSCRIPTEN
extern "C" void EMSCRIPTEN_KEEPALIVE ydspCommitOutputEventWasm (YdspOutputEventQueue* queue, int32_t shapeTag, int32_t sampleOffset, int32_t endpointIndex)
{
    ydspCommitOutputEvent (queue, static_cast<int64_t> (shapeTag), sampleOffset, endpointIndex);
}
#endif

extern "C" void ydspTraceInt (YdspTraceQueue* queue, int32_t slot, int64_t value)
{
    if (queue != nullptr && slot >= 0 && static_cast<size_t> (slot) < YdspTraceQueue::maxValues)
        queue->staging.values[static_cast<size_t> (slot)] = std::bit_cast<uint64_t> (value);
}

#if YUP_EMSCRIPTEN
extern "C" void EMSCRIPTEN_KEEPALIVE ydspTraceIntWasm (YdspTraceQueue* queue, int32_t slot, int32_t low, int32_t high)
{
    const uint64_t bits = static_cast<uint32_t> (low) | (static_cast<uint64_t> (static_cast<uint32_t> (high)) << 32);
    ydspTraceInt (queue, slot, std::bit_cast<int64_t> (bits));
}
#endif

#if YUP_EMSCRIPTEN
extern "C" void EMSCRIPTEN_KEEPALIVE ydspTraceFloat (YdspTraceQueue* queue, int32_t slot, double value)
#else
extern "C" void ydspTraceFloat (YdspTraceQueue* queue, int32_t slot, double value)
#endif
{
    if (queue != nullptr && slot >= 0 && static_cast<size_t> (slot) < YdspTraceQueue::maxValues)
        queue->staging.values[static_cast<size_t> (slot)] = std::bit_cast<uint64_t> (value);
}

#if YUP_EMSCRIPTEN
extern "C" void EMSCRIPTEN_KEEPALIVE ydspTraceCommit (YdspTraceQueue* queue, int32_t site)
#else
extern "C" void ydspTraceCommit (YdspTraceQueue* queue, int32_t site)
#endif
{
    if (queue == nullptr || queue->entries.empty() || ! queue->enabled.load (std::memory_order_relaxed))
        return;
    const auto write = queue->write.load (std::memory_order_relaxed);
    const auto next = (write + 1) % static_cast<unsigned> (queue->entries.size());
    if (next == queue->read.load (std::memory_order_acquire))
    {
        queue->dropped.fetch_add (1, std::memory_order_relaxed);
        return;
    }
    queue->staging.site = site;
    queue->entries[write] = queue->staging;
    queue->write.store (next, std::memory_order_release);
}

//==============================================================================

// YdspAudioGraph

YdspAudioGraph::YdspAudioGraph() = default;

YdspAudioGraph::~YdspAudioGraph() = default;

//==============================================================================

void YdspAudioGraph::setTracingEnabled (bool enabled) noexcept
{
    traceQueue.enabled.store (enabled, std::memory_order_relaxed);
}

uint64_t YdspAudioGraph::getDroppedTraceCount() const noexcept
{
    return traceQueue.dropped.load (std::memory_order_relaxed);
}

StringArray YdspAudioGraph::drainTraceMessages()
{
    StringArray messages;
    if (traceQueue.entries.empty())
        return messages;
    auto& queue = traceQueue;
    auto read = queue.read.load (std::memory_order_relaxed);
    const auto end = queue.write.load (std::memory_order_acquire);
    while (read != end)
    {
        const auto entry = queue.entries[read];
        read = (read + 1) % static_cast<unsigned> (queue.entries.size());
        queue.read.store (read, std::memory_order_release);
        if (entry.site < 0 || static_cast<size_t> (entry.site) >= queue.sites.size())
            continue;
        const auto& site = queue.sites[static_cast<size_t> (entry.site)];
        String message = site.parts.front();
        for (size_t i = 0; i < site.types.size(); ++i)
        {
            const auto bits = entry.values[i];
            message += site.types[i] == 1 ? String (std::bit_cast<double> (bits))
                                          : String (std::bit_cast<int64_t> (bits));
            message += site.parts[i + 1];
        }
        messages.add (message);
    }
    return messages;
}

void YdspAudioGraph::printTraceMessages()
{
    for (const auto& message : drainTraceMessages())
    {
        std::fputs (message.toRawUTF8(), stdout);
        std::fputc ('\n', stdout);
    }
}

Result YdspAudioGraph::bindSample (int slot, const AudioBuffer<float>& source, double sourceRate)
{
    return bindSample (slot, { source.getArrayOfReadPointers(), static_cast<size_t> (source.getNumChannels()) },
                       source.getNumSamples(), sourceRate);
}

Result YdspAudioGraph::bindSample (int slot, std::span<const float* const> channels, int frames, double sourceRate)
{
    if (slot < 0 || static_cast<size_t> (slot) > sampleData.size() || slot == std::numeric_limits<int32>::max())
        return Result::fail ("Expected an existing sample slot or the next free slot");

    if (frames <= 0 || channels.empty() || channels.size() > static_cast<size_t> (std::numeric_limits<int32>::max() / frames)
        || channels.size() * frames > std::vector<float>().max_size())
        return Result::fail ("Invalid sample dimensions");

    if (std::find (channels.begin(), channels.end(), nullptr) != channels.end())
        return Result::fail ("Missing sample channel");

    if (! std::isfinite (sourceRate) || sourceRate <= 0.0
        || sourceRate > std::numeric_limits<float>::max() || static_cast<float> (sourceRate) <= 0.0f)
        return Result::fail ("Invalid sample source rate");

    // A kernel may have exposed channels from the slot being replaced.
    std::vector<float> data (channels.size() * frames);
    for (size_t ch = 0; ch < channels.size(); ++ch)
        std::copy_n (channels[ch], frames, data.data() + ch * frames);

    const auto index = static_cast<size_t> (slot);
    if (index == sampleData.size())
    {
        sampleDescriptors.resize (index + 2); // keep a trailing empty slot for invalid reads
        sampleData.emplace_back();
    }

    sampleData[index].swap (data);
    sampleDescriptors[index] = { frames, static_cast<int32> (channels.size()), static_cast<float> (sourceRate), sampleData[index].data() };
    return Result::ok();
}

void YdspAudioGraph::setSampleBank (YdspKernelContext& ctx) const noexcept
{
    static constexpr YdspKernelSample empty {};
    ctx.samples = sampleDescriptors.empty() ? &empty : sampleDescriptors.data();
    ctx.sampleCount = static_cast<int> (sampleData.size());
}

Result YdspAudioGraph::prepare (double sampleRate, int maxBlockSize, int maxEventsPerVoicePerBlock, int maxAutomationPerNodePerBlock, int maxOutputEventsPerBlock, int maxScheduledEvents)
{
    if (const auto checked = checkPrepareArguments (sampleRate, maxBlockSize, maxEventsPerVoicePerBlock, maxAutomationPerNodePerBlock, maxOutputEventsPerBlock, maxScheduledEvents); checked.failed())
        return checked;

    if (const auto warmed = prewarmKernels(); warmed.failed())
        return warmed;

    if (! traceQueue.sites.empty())
        traceQueue.entries.resize (257);
    traceQueue.read.store (0, std::memory_order_relaxed);
    traceQueue.write.store (0, std::memory_order_relaxed);
    traceQueue.dropped.store (0, std::memory_order_relaxed);

    this->sampleRate = sampleRate;
    this->maxBlockSize = maxBlockSize;

    eventRouter.releaseAllNotes();
    for (auto& group : voiceGroups)
        group.reset();

    droppedEventCount.store (0, std::memory_order_relaxed);
    eventRouter.ensureEventInputs();
    midiCursors.resize (eventRouter.getEventInputNames().size());
    clearScheduledEvents();
    scheduledCapacity = midiCursors.empty() ? 0 : static_cast<size_t> (maxScheduledEvents);
    scheduledEvents.reserve (scheduledCapacity);

    prepareNodes (maxEventsPerVoicePerBlock, maxAutomationPerNodePerBlock, maxOutputEventsPerBlock);
    const auto midiBytes = midiOutputBytes (0);
    if (! midiBytes)
    {
        this->maxBlockSize = 0;
        report.prepared.reset();
        return Result::fail ("Reserved output queues exceed the MidiBuffer size limit");
    }
    planScratch();
    prepareOutputIsolation (maxBlockSize);

    hasMixedGraphOutputs = std::find (graphOutputDirect.begin(), graphOutputDirect.end(), false) != graphOutputDirect.end();

    // One single-voice node that writes every output itself is one kernel
    // call. Any other shape reads an input after some output was written.
    isSingleKernel = nodes.size() == 1 && nodes.front().voiceCount == 1 && nodes.front().feedbackRegion < 0 && ! hasMixedGraphOutputs;

    directStreamOrder = isSingleKernel;
    if (directStreamOrder)
    {
        const auto& node = nodes.front();

        directStreamOrder = node.inputConnections.size() == inputStreamTypes.size()
                         && node.numInputs == static_cast<int> (inputStreamTypes.size())
                         && node.numOutputs == static_cast<int> (outputStreamTypes.size());

        for (int i = 0; directStreamOrder && i < node.numInputs; ++i)
        {
            const auto& source = node.inputConnections[i];
            directStreamOrder = node.inputConnectionStart[i] == i && source.srcNode < 0
                             && source.srcIndex == i && source.delaySamples == 0;
        }

        for (int i = 0; directStreamOrder && i < node.numOutputs; ++i)
            directStreamOrder = node.outputSlotBuffer[i] == -1 && node.outputSlotGraphOut[i] == i;
    }

    runInitKernels();

#if YUP_WASM
    if (kernelOwner != nullptr && YdspWasmRuntime::blockFailed())
    {
        this->maxBlockSize = 0;
        report.prepared.reset();
        return Result::fail ("Wasm kernel trapped during initialization");
    }
#endif

    parameterBank.publish();

    auto& costs = report.prepared.emplace();
    costs.sampleRate = sampleRate;
    costs.maxBlockSize = maxBlockSize;
    costs.maxEventsPerVoicePerBlock = maxEventsPerVoicePerBlock;
    costs.maxAutomationPerNodePerBlock = maxAutomationPerNodePerBlock;
    costs.maxOutputEventsPerBlock = maxOutputEventsPerBlock;
    costs.maxScheduledEvents = maxScheduledEvents;
    costs.midiOutputBytes = *midiBytes;
    describePreparation (costs);

    return Result::ok();
}

//==============================================================================

void YdspAudioGraph::describePreparation (YdspPreparedReport& costs) const noexcept
{
    const auto addFrames = [] (std::optional<int64>& sum, std::optional<int64> count)
    {
        if (! sum || ! count || *count > std::numeric_limits<int64>::max() - *sum)
            sum.reset();
        else
            *sum += *count;
    };

    costs.maxVoiceFrames = 0;
    costs.feedbackVoiceFrames = 0;
    for (const auto& node : report.getNodes())
    {
        addFrames (costs.maxVoiceFrames, node.maxVoiceFrames (maxBlockSize));
        if (node.feedbackRegion >= 0)
            addFrames (costs.feedbackVoiceFrames, static_cast<int64> (maxBlockSize) * node.voiceCount);
    }

    // These are disjoint live allocations, not products of requested limits.
    costs.scheduledSlots = static_cast<int64> (scheduledCapacity);
    costs.stateBytes = static_cast<int64> (state.size());
    costs.streamScratchBytes = static_cast<int64> (getScratchMemorySizeBytes());
    costs.isolationBytes = static_cast<int64> (isolatedOutputData.size());
    const auto addDelay = [&] (const StreamConnection& connection)
    {
        costs.delayBytes += static_cast<int64> ((connection.delayData.size() + connection.delayOutput.size()) * sizeof (float));
    };

    for (const auto& node : nodes)
    {
        for (const auto& calls : node.voicePendingCalls)
            costs.handlerSlots += static_cast<int64> (calls.capacity());
        costs.automationSlots += static_cast<int64> (node.pendingAutomation.capacity());
        costs.outputEventSlots += static_cast<int64> (node.outputEventQueue.entries.capacity());
        costs.carrySlots += static_cast<int64> (node.carryQueue.capacity());
        costs.voiceScratchBytes += static_cast<int64> (node.voiceScratch.size() * sizeof (float));
        costs.batchScratchBytes += static_cast<int64> (node.batchScratch.size() * sizeof (float) + node.batchState.size());
        for (const auto& converter : node.rateConverters)
            costs.rateBufferBytes += static_cast<int64> (converter.getBufferBytes());
        for (const auto& connection : node.inputConnections)
            addDelay (connection);
    }
    for (const auto& source : graphOutputSources)
        addDelay (source);
}

Result YdspAudioGraph::checkPrepareArguments (double sampleRate, int maxBlockSize, int maxEventsPerVoicePerBlock, int maxAutomationPerNodePerBlock, int maxOutputEventsPerBlock, int maxScheduledEvents) const
{
    if (! std::isfinite (sampleRate) || sampleRate <= 0.0
        || sampleRate > std::numeric_limits<float>::max() || static_cast<float> (sampleRate) <= 0.0f)
        return Result::fail ("Sample rate must be finite, positive and representable as float");

    if (maxBlockSize <= 0 || maxEventsPerVoicePerBlock <= 0
        || maxAutomationPerNodePerBlock <= 0 || maxOutputEventsPerBlock <= 0 || maxScheduledEvents <= 0
        || static_cast<size_t> (maxScheduledEvents) > scheduledEvents.max_size())
        return Result::fail ("Block size and event capacities must be positive");

    if (! midiOutputBytes (maxOutputEventsPerBlock))
        return Result::fail ("Output event capacity exceeds the MidiBuffer size limit");

    const auto maxInt = std::numeric_limits<int>::max();
    for (const auto& node : nodes)
    {
        const auto rate = sampleRate * node.rateMultiplier / node.rateDivider;
        if (rate > std::numeric_limits<float>::max() || static_cast<float> (rate) <= 0.0f)
            return Result::fail ("Node sample rate is not representable as a positive finite float");

        const auto channels = std::max (1, std::max (node.numInputs, node.numOutputs));
        if (static_cast<int64_t> (maxBlockSize) * node.rateMultiplier > maxInt / channels
            || maxBlockSize > maxInt - node.rateDivider)
            return Result::fail ("Block size exceeds the node buffer size limit");

        for (const auto& connection : node.inputConnections)
            if (connection.delaySamples > maxInt - maxBlockSize)
                return Result::fail ("Block size exceeds the delay buffer size limit");
    }

    for (const auto& connection : graphOutputSources)
        if (connection.delaySamples > maxInt - maxBlockSize)
            return Result::fail ("Block size exceeds the delay buffer size limit");

    return Result::ok();
}

void YdspAudioGraph::prepareNodes (int maxEventsPerVoicePerBlock, int maxAutomationPerNodePerBlock, int maxOutputEventsPerBlock)
{
    static constexpr int maxAllSoundOffsPerNodePerBlock = 16;

    size_t stateBytes = 0;

    for (auto& node : nodes)
    {
        stateBytes = ydspAlignStateBytes (stateBytes);
        node.stateOffset = static_cast<int> (stateBytes);
        stateBytes += node.stateSize * static_cast<size_t> (node.voiceCount);

        node.clearVoiceCalls();
        for (auto& calls : node.voicePendingCalls)
            calls.reserve (static_cast<size_t> (maxEventsPerVoicePerBlock));

        node.pendingAutomation.reserve (static_cast<size_t> (maxAutomationPerNodePerBlock));
        node.automationParamSnapshot.reserve (static_cast<size_t> (maxAutomationPerNodePerBlock));
        const auto outputCapacity = static_cast<size_t> (maxOutputEventsPerBlock);
        node.outputEventQueue.entries = std::vector<YdspOutputEventQueue::Entry>();
        node.outputEventQueue.entries.reserve (outputCapacity);
        node.outputEventQueue.staging.sampleOffset = 0;
        node.outputEventQueue.droppedCount.store (0, std::memory_order_relaxed);
        node.carryQueue = std::vector<Node::CarriedEventEntry>();
        node.carryQueue.reserve (outputCapacity);
        node.pendingAllSoundOffOffsets.reserve (static_cast<size_t> (maxAllSoundOffsPerNodePerBlock));
        node.automationOrder.reserve (static_cast<size_t> (maxAutomationPerNodePerBlock));
        node.pendingCallOrder.reserve (std::max (static_cast<size_t> (maxEventsPerVoicePerBlock), node.outputEventQueue.entries.capacity()));
        node.subBlockInputs.resize (static_cast<size_t> (node.numInputs));
        node.subBlockOutputs.resize (static_cast<size_t> (node.numOutputs));

        if (node.feedbackRegion >= 0)
        {
            node.feedbackVoices.resize (static_cast<size_t> (node.voiceCount));
            for (auto& voice : node.feedbackVoices)
            {
                voice.callOrder.reserve (static_cast<size_t> (maxEventsPerVoicePerBlock));
                voice.meterBits.resize (node.voiceMeters.size());
            }
        }

        if (node.voiceCount > 1)
        {
            const auto stride = static_cast<size_t> (node.feedbackRegion >= 0 ? node.voiceCount : maxBlockSize);
            node.voiceScratch.assign (static_cast<size_t> (node.numOutputs) * stride, 0.0f);
            node.voiceScratchPtrs.resize (static_cast<size_t> (node.numOutputs));

            for (int ch = 0; ch < node.numOutputs; ++ch)
                node.voiceScratchPtrs[static_cast<size_t> (ch)] = node.voiceScratch.data() + static_cast<size_t> (ch) * stride;
        }

        for (auto& converter : node.rateConverters)
            converter.prepare (sampleRate, maxBlockSize);

        for (auto& connection : node.inputConnections)
            connection.prepareDelay (node.feedbackRegion >= 0 ? 0 : maxBlockSize, node.voiceCount);
    }

    for (auto& source : graphOutputSources)
        source.prepareDelay (maxBlockSize, 1);

    state.resize (stateBytes);
}

void YdspAudioGraph::planScratch()
{
    const auto slotIsMixed = [] (const Node& node, int slot)
    {
        return node.inputConnectionStart[static_cast<size_t> (slot) + 1] - node.inputConnectionStart[static_cast<size_t> (slot)] > 1;
    };

    struct OutputLifetime
    {
        int lastUse;
        int consumers = 0;
    };

    const auto nodeCount = nodes.size();
    std::vector<int> starts (nodeCount), ends (nodeCount);
    std::vector<std::vector<OutputLifetime>> lifetimes (nodeCount);

    for (size_t position = 0; position < topoOrder.size(); ++position)
    {
        const auto n = static_cast<size_t> (topoOrder[position]);
        starts[n] = ends[n] = static_cast<int> (position);
        lifetimes[n].assign (static_cast<size_t> (nodes[n].numOutputs), { static_cast<int> (position) });
    }

    // Delayed sources remain live until every member has rendered the frame.
    int regionEnd = 0;
    for (size_t i = topoOrder.size(); i-- > 0;)
    {
        const auto n = static_cast<size_t> (topoOrder[i]);
        if (nodes[n].feedbackRegion < 0 || i + 1 == topoOrder.size()
            || nodes[n].feedbackRegion != nodes[static_cast<size_t> (topoOrder[i + 1])].feedbackRegion)
            regionEnd = static_cast<int> (i);
        ends[n] = regionEnd;
    }

    for (const auto& group : voiceGroups)
    {
        if (group.voiceCount <= 1 || group.members.size() <= 1)
            continue;

        int first = static_cast<int> (nodeCount), last = 0;
        for (const int member : group.members)
        {
            first = std::min (first, starts[static_cast<size_t> (member)]);
            last = std::max (last, ends[static_cast<size_t> (member)]);
        }

        for (const int member : group.members)
        {
            starts[static_cast<size_t> (member)] = first;
            ends[static_cast<size_t> (member)] = last;
        }
    }

    for (size_t n = 0; n < nodeCount; ++n)
        for (const auto& connection : nodes[n].inputConnections)
            if (connection.srcNode >= 0 && ! connection.readsVoiceScratch)
            {
                auto& source = lifetimes[static_cast<size_t> (connection.srcNode)][static_cast<size_t> (connection.srcIndex)];
                source.lastUse = std::max (source.lastUse, ends[n]);
                ++source.consumers;
            }

    for (const auto& connection : graphOutputSources)
        if (connection.srcNode >= 0)
            lifetimes[static_cast<size_t> (connection.srcNode)][static_cast<size_t> (connection.srcIndex)].lastUse = static_cast<int> (nodeCount);

    struct ScratchRegion
    {
        size_t offset;
        size_t bytes;
        int lastUse;
        int elementSize;
    };

    std::vector<ScratchRegion> regions;
    std::vector<std::vector<size_t>> mixOffsets (nodeCount);
    size_t scratchBytes = 0;

    const auto allocateRegion = [&] (int first, int last, int elementSize, int inputOffset = -1)
    {
        const auto bytes = ydspAlignStateBytes (static_cast<size_t> (maxBlockSize) * static_cast<size_t> (elementSize));

        for (auto& region : regions)
            if (region.bytes == bytes && region.elementSize == elementSize
                && (region.lastUse < first || (region.lastUse == first && inputOffset >= 0 && region.offset == static_cast<size_t> (inputOffset))))
            {
                region.lastUse = last;
                return region.offset;
            }

        const auto offset = scratchBytes;
        regions.push_back ({ offset, bytes, last, elementSize });
        scratchBytes += bytes;
        return offset;
    };

    // The kernel's read-before-write proof covers only matching input/output slots.
    const auto inputOffset = [&] (const Node& node, size_t slot)
    {
        if (node.readsOverwrittenInputs || slot >= node.inputElemTypes.size()
            || node.inputElemTypes[slot] != node.outputElemTypes[slot]
            || node.inputConnectionStart[slot + 1] - node.inputConnectionStart[slot] != 1)
            return -1;

        const auto& edge = node.inputConnections[static_cast<size_t> (node.inputConnectionStart[slot])];
        if (edge.srcNode < 0 || edge.delaySamples != 0 || edge.readsVoiceScratch)
            return -1;

        const auto src = static_cast<size_t> (edge.srcNode);
        const auto index = static_cast<size_t> (edge.srcIndex);
        return lifetimes[src][index].consumers == 1 ? nodes[src].outputSlotScratch[index] : -1;
    };

    for (const int index : topoOrder)
    {
        const auto n = static_cast<size_t> (index);
        auto& node = nodes[n];
        mixOffsets[n].resize (static_cast<size_t> (node.numInputs));
        node.runtimeInputs.assign (static_cast<size_t> (node.numInputs), nullptr);
        node.runtimeOutputs.assign (static_cast<size_t> (node.numOutputs), nullptr);
        node.inputMixPtrs.assign (static_cast<size_t> (node.numInputs), nullptr);

        for (int s = 0; s < node.numOutputs; ++s)
        {
            const auto slot = static_cast<size_t> (s);
            if (node.outputSlotBuffer[slot] != -2)
                continue;

            const bool reusable = node.feedbackRegion < 0 && node.overwritesOutputs && ! node.isEventDriven && node.voiceCount == 1
                               && node.rateMultiplier == 1 && node.rateDivider == 1;

            const auto first = reusable ? starts[n] : -1;
            const auto last = reusable ? std::max (ends[n], lifetimes[n][slot].lastUse) : static_cast<int> (nodeCount);

            node.outputSlotScratch[slot] = static_cast<int> (allocateRegion (first, last, node.outputElemSizes[slot], reusable ? inputOffset (node, slot) : -1));
        }

        for (int s = 0; s < node.numInputs; ++s)
            if (slotIsMixed (node, s))
                mixOffsets[n][static_cast<size_t> (s)] = allocateRegion (starts[n], ends[n], node.inputElemSizes[static_cast<size_t> (s)]);
    }

    scratch.resize (scratchBytes);

    for (size_t n = 0; n < nodeCount; ++n)
    {
        auto& node = nodes[n];

        for (int s = 0; s < node.numOutputs; ++s)
            if (node.outputSlotBuffer[static_cast<size_t> (s)] == -2)
                node.runtimeOutputs[static_cast<size_t> (s)] = scratch.data() + node.outputSlotScratch[static_cast<size_t> (s)];

        for (int s = 0; s < node.numInputs; ++s)
            if (slotIsMixed (node, s))
                node.inputMixPtrs[static_cast<size_t> (s)] = scratch.data() + mixOffsets[n][static_cast<size_t> (s)];
    }
}

//==============================================================================

bool YdspAudioGraph::transferPersistentStateFrom (const YdspAudioGraph& source) noexcept
{
    if (this == &source || maxBlockSize == 0 || source.maxBlockSize == 0
        || sampleRate != source.sampleRate || latencySamples != source.latencySamples
        || persistentSlots.empty() || persistentSlots.size() != source.persistentSlots.size())
        return false;

    for (size_t i = 0; i < persistentSlots.size(); ++i)
    {
        const auto& to = persistentSlots[i];
        const auto& from = source.persistentSlots[i];
        if (to.type != from.type || to.arraySize != from.arraySize || to.name != from.name)
            return false;
    }

    for (size_t i = 0; i < persistentSlots.size(); ++i)
    {
        const auto& to = persistentSlots[i];
        const auto& from = source.persistentSlots[i];
        const auto bytes = static_cast<size_t> (jmax (1, to.arraySize) * elementSizeBytes (to.type));
        std::memcpy (state.data() + to.byteOffset, source.state.data() + from.byteOffset, bytes);
    }
    return true;
}

void YdspAudioGraph::reset()
{
    if (maxBlockSize == 0)
        return;

#if YUP_WASM
    if (prewarmKernels().failed())
    {
        maxBlockSize = 0;
        report.prepared.reset();
        return;
    }
#endif

    eventRouter.releaseAllNotes();
    clearScheduledEvents();

    state.fillWithZeros();

    droppedEventCount.store (0, std::memory_order_relaxed);

    for (auto& group : voiceGroups)
        group.reset();

    for (auto& node : nodes)
    {
        node.pendingAllSoundOffOffsets.clear();
        node.carryQueue.clear();
        node.outputEventQueue.staging.sampleOffset = 0;
        node.outputEventQueue.droppedCount.store (0, std::memory_order_relaxed);

        node.clearVoiceCalls();

        for (auto& converter : node.rateConverters)
            converter.reset();

        for (auto& connection : node.inputConnections)
            connection.clearDelay();
    }

    for (auto& source : graphOutputSources)
        source.clearDelay();

    runInitKernels();

#if YUP_WASM
    if (kernelOwner != nullptr && YdspWasmRuntime::blockFailed())
    {
        maxBlockSize = 0;
        report.prepared.reset();
        return;
    }
#endif

    parameterBank.publish();
}

//==============================================================================

void YdspAudioGraph::setMpeZoneLayout (const MPEZoneLayout& layout)
{
    eventRouter.setZoneLayout (layout);
}

void YdspAudioGraph::setLegacyMidiMode (int pitchbendRangeSemitones)
{
    eventRouter.setLegacyMode (pitchbendRangeSemitones);
}

//==============================================================================

Result YdspAudioGraph::prewarmKernels() const
{
    return kernelOwner != nullptr ? kernelOwner->prewarm() : Result::ok();
}

void YdspAudioGraph::releaseKernelsInCurrentRealm() const noexcept
{
#if YUP_WASM
    if (kernelOwner != nullptr)
        kernelOwner->releaseInCurrentRealm();
#endif
}

//==============================================================================

YdspProcessResult YdspAudioGraph::process (const YdspProcessRequest& request)
{
    return processInternal (request, {});
}

YdspProcessResult YdspAudioGraph::processInternal (const YdspProcessRequest& request, const MidiWindow& window)
{
    if (const auto checked = checkRequest (request); checked != YdspProcessResult::ok)
        return checked;

    const auto& inputs = request.inputs;
    auto outputs = request.outputs;
    const int blockSize = request.numSamples;
    auto* midiOut = request.midiOut;

    if (blockSize == 0)
    {
        if (request.umpOut != nullptr)
            request.umpOut->count = 0;
        return YdspProcessResult::ok;
    }

#if YUP_WASM
    if (kernelOwner != nullptr && ! kernelOwner->beginBlock())
        return YdspProcessResult::notPrepared;
#endif

    const bool isolateOutputs = ! isolatedOutputs.empty() && needsOutputIsolation (blockSize);
    if (isolateOutputs)
    {
        copyOutputs (isolatedOutputs, outputs, blockSize);
        outputs = isolatedOutputs;

        if (directStreamOrder)
            for (size_t o = 0; o < outputs.size(); ++o)
                nodes.front().runtimeOutputs[o] = const_cast<void*> (detail::getStreamBufferView (outputs[o]).data);
    }

    const ScopedValueSetter packetOutput (eventRouter.umpOut, request.umpOut);
    const ScopedValueSetter midiOrigin (eventRouter.midiOutputOrigin, window.origin);
    if (request.umpOut != nullptr)
        request.umpOut->count = 0;

    parameterBank.applyUpdates();

    queueBlockEvents (request, window);

    YdspKernelContext ctx;
    ctx.transform = detail::runTransform;
    ctx.traceQueue = &traceQueue;
    ctx.sampleRate = static_cast<float> (sampleRate);
    ctx.numSamples = blockSize;
    const ScopedValueSetter changes (transportChanges, request.transportChanges);
    ctx.transport = detail::captureTransport (request.transport, request.transportSampleOffset, sampleRate);
    setSampleBank (ctx);

    size_t topoIndex = 0;

    while (topoIndex < topoOrder.size())
    {
        const int nodeIndex = topoOrder[topoIndex];
        auto& node = nodes[static_cast<size_t> (nodeIndex)];

        if (node.feedbackRegion >= 0)
        {
            const auto first = topoIndex++;
            while (topoIndex < topoOrder.size() && nodes[static_cast<size_t> (topoOrder[topoIndex])].feedbackRegion == node.feedbackRegion)
                ++topoIndex;

            processFeedbackRegion ({ topoOrder.data() + first, topoIndex - first }, ctx, inputs, outputs, blockSize, midiOut);
            continue;
        }

        if (node.groupIndex >= 0)
        {
            auto& group = voiceGroups[static_cast<size_t> (node.groupIndex)];

            if (group.members.size() > 1 && group.voiceCount > 1)
            {
                processPolyphonicGroup (group, static_cast<int> (topoIndex), ctx, inputs, outputs, blockSize, midiOut);
                topoIndex += group.members.size();
                continue;
            }
        }

        processNode (node, nodeIndex, ctx, inputs, outputs, blockSize, midiOut);
        ++topoIndex;
    }

#if YUP_WASM
    if (kernelOwner != nullptr && YdspWasmRuntime::blockFailed())
        return YdspProcessResult::kernelFailed;
#endif

    if (hasMixedGraphOutputs)
        mixGraphOutputs (inputs, outputs, blockSize);

    if (isolateOutputs)
        copyOutputs (request.outputs, outputs, blockSize);

    parameterBank.publish();

    return YdspProcessResult::ok;
}

//==============================================================================

YdspProcessResult YdspAudioGraph::checkRequest (const YdspProcessRequest& request)
{
    const auto& inputs = request.inputs;
    const auto& outputs = request.outputs;
    const auto& eventInputs = request.eventInputs;
    const auto& automation = request.automation;
    const auto numSamples = request.numSamples;
    const auto* midiOut = request.midiOut;

    if (maxBlockSize == 0)
        return YdspProcessResult::notPrepared;

    if (numSamples < 0 || request.transportSampleOffset < 0
        || (! inputs.empty() && inputs.data() == nullptr)
        || (! outputs.empty() && outputs.data() == nullptr)
        || (! eventInputs.empty() && eventInputs.data() == nullptr)
        || (! request.noteEvents.empty() && request.noteEvents.data() == nullptr)
        || (! request.umpEvents.empty() && request.umpEvents.data() == nullptr)
        || (request.umpOut != nullptr && ! request.umpOut->storage.empty() && request.umpOut->storage.data() == nullptr)
        || (! automation.empty() && automation.data() == nullptr))
        return YdspProcessResult::invalidArgument;

    // Never silently truncate: the caller asked for more samples than the
    // graph was prepared for, which every internal scratch buffer assumes is
    // the maximum. Report it; the host splits the block itself.
    if (numSamples > maxBlockSize)
        return YdspProcessResult::blockTooLarge;

    if (! detail::validTransportChanges (request.transportChanges, numSamples))
        return YdspProcessResult::invalidArgument;

    const int blockSize = numSamples;

    if (inputs.size() != inputStreamTypes.size()
        || outputs.size() != outputStreamTypes.size()
        || eventInputs.size() > eventRouter.getEventInputNames().size())
    {
        return YdspProcessResult::invalidBufferCount;
    }

    const auto checkStreams = [blockSize] (auto buffers, const std::vector<YdspValueType>& types, std::vector<void*>& addresses)
    {
        for (size_t i = 0; i < buffers.size(); ++i)
        {
            const auto view = detail::getStreamBufferView (buffers[i]);

            if (view.type != detail::toElementType (types[i]))
                return YdspProcessResult::bufferTypeMismatch;

            if (view.numElements < static_cast<size_t> (blockSize))
                return YdspProcessResult::bufferTooShort;

            if (blockSize > 0 && view.data == nullptr)
                return YdspProcessResult::invalidArgument;

            addresses[i] = const_cast<void*> (view.data);
        }

        return YdspProcessResult::ok;
    };

    if (const auto checked = checkStreams (inputs, inputStreamTypes, directStreamOrder ? nodes.front().runtimeInputs : hostInputs); checked != YdspProcessResult::ok)
        return checked;

    if (const auto checked = checkStreams (outputs, outputStreamTypes, directStreamOrder ? nodes.front().runtimeOutputs : hostOutputs); checked != YdspProcessResult::ok)
        return checked;

    for (const auto& event : automation)
    {
        if (! parameterBank.isParameter (event.parameterSlot, YdspValueType::float32Type)
            || event.sampleOffset < 0 || event.sampleOffset >= blockSize)
            return YdspProcessResult::invalidAutomation;

        if (! request.allowQuantizedAutomation && ! supportsSampleAccurateAutomation (event.parameterSlot))
            return YdspProcessResult::unsupportedAutomation;
    }

    int previousNoteOffset = 0;
    for (const auto& event : request.noteEvents)
    {
        if (event.sampleOffset < previousNoteOffset || event.sampleOffset >= blockSize
            || ! event.isValid (static_cast<int> (eventRouter.getEventInputNames().size())))
            return YdspProcessResult::invalidArgument;

        previousNoteOffset = event.sampleOffset;
    }

    int previousPacketOffset = 0;
    for (const auto& event : request.umpEvents)
    {
        if (event.sampleOffset < previousPacketOffset || event.sampleOffset >= blockSize
            || static_cast<size_t> (event.eventIndex) >= eventRouter.getEventInputNames().size())
            return YdspProcessResult::invalidArgument;

        previousPacketOffset = event.sampleOffset;
    }

    const MidiBuffer* previous = nullptr;
    for (const auto* midiIn : eventInputs)
    {
        if (midiIn == nullptr || midiIn == previous)
            continue;
        if (midiIn == midiOut)
            return YdspProcessResult::invalidArgument;
        previous = midiIn;
        for (const auto metadata : *midiIn)
            if (metadata.samplePosition < 0 || metadata.samplePosition >= blockSize)
                return YdspProcessResult::invalidArgument;
    }

    return YdspProcessResult::ok;
}

uint64 YdspAudioGraph::scheduleEvent (int eventInputIndex, const MidiMessage& message, int64 delaySamples) noexcept
{
    if (eventInputIndex < 0 || eventInputIndex >= getEventInputCount() || message.getRawDataSize() < 2)
        return 0;

    const auto* bytes = message.getRawData();
    if (bytes[0] < 0x80 || bytes[0] >= 0xf0 || MidiMessage::getMessageLengthFromFirstByte (bytes[0]) != message.getRawDataSize()
        || bytes[1] >= 0x80 || (message.getRawDataSize() == 3 && bytes[2] >= 0x80))
        return 0;

    return enqueueEvent ({ delaySamples, eventInputIndex, message });
}

uint64 YdspAudioGraph::scheduleEvent (const YdspNoteEvent& note, int64 delaySamples) noexcept
{
    if (! note.isValid (getEventInputCount()))
        return 0;

    return enqueueEvent ({ delaySamples, note.eventInputIndex, note });
}

uint64 YdspAudioGraph::enqueueEvent (ScheduledEvent event) noexcept
{
    if (maxBlockSize == 0 || event.delay < 0)
        return 0;

    if (scheduledEvents.size() >= scheduledCapacity)
    {
        droppedEventCount.fetch_add (1, std::memory_order_relaxed);
        return 0;
    }

    if (++lastScheduledId == 0)
        ++lastScheduledId;

    event.id = lastScheduledId;
    const auto position = std::upper_bound (scheduledEvents.begin(), scheduledEvents.end(), event.delay,
                                            [] (int64 delay, const ScheduledEvent& other) { return delay < other.delay; });
    scheduledEvents.insert (position, std::move (event));
    return lastScheduledId;
}

bool YdspAudioGraph::cancelScheduledEvent (uint64 id) noexcept
{
    const auto found = std::find_if (scheduledEvents.begin(), scheduledEvents.end(), [id] (const ScheduledEvent& event) { return event.id == id; });
    if (found == scheduledEvents.end())
        return false;

    scheduledEvents.erase (found);
    return true;
}

void YdspAudioGraph::ingestEvents (const YdspProcessRequest& request, const MidiWindow& window)
{
    auto inputs = request.eventInputs;
    const auto& notes = request.noteEvents;
    auto broadcast = window;
    size_t ports = midiCursors.size();
    if (! inputs.empty() && inputs[0] != nullptr && std::all_of (inputs.begin() + 1, inputs.end(), [&] (const auto* input) { return input == inputs[0]; }))
    {
        ports = inputs.size();
        broadcast = { inputs[0]->begin(), inputs[0]->end(), 0 };
        inputs = {};
    }

    const auto route = [&] (MidiMessageMetadata metadata, size_t port, int offset)
    {
        if (metadata.numBytes > 0 && metadata.data[0] == 0xf0)
            eventRouter.ingestSysEx (metadata.data, metadata.numBytes, static_cast<int> (port), offset);
        else if (metadata.numBytes <= 3)
        {
            metadata.samplePosition = offset;
            eventRouter.ingest (metadata.getMessage(), static_cast<int> (port), offset);
        }
    };

    if (ports == 1 && inputs.empty() && scheduledEvents.empty() && notes.empty() && request.umpEvents.empty())
    {
        for (auto it = broadcast.first; it != broadcast.last; ++it)
        {
            const auto event = *it;
            route (event, 0, event.samplePosition - broadcast.origin);
        }
        return;
    }

    for (size_t i = 0; i < inputs.size(); ++i)
        if (inputs[i] != nullptr)
            midiCursors[i] = inputs[i]->begin();

    // Merge before routing: sorting pending calls cannot undo a voice steal.
    auto scheduled = scheduledEvents.begin();
    size_t note = 0;
    size_t packet = 0;
    for (;;)
    {
        const auto broadcastOffset = broadcast.first == broadcast.last ? request.numSamples : (*broadcast.first).samplePosition - broadcast.origin;
        int offset = broadcastOffset;
        size_t port = inputs.size();
        for (size_t i = 0; i < inputs.size(); ++i)
        {
            if (inputs[i] == nullptr || midiCursors[i] == inputs[i]->end())
                continue;

            const auto position = (*midiCursors[i]).samplePosition;
            if (position < offset)
            {
                offset = position;
                port = i;
            }
        }

        if (note < notes.size())
            offset = std::min (offset, notes[note].sampleOffset);
        if (packet < request.umpEvents.size())
            offset = std::min (offset, request.umpEvents[packet].sampleOffset);

        if (scheduled != scheduledEvents.end() && scheduled->delay <= offset && scheduled->delay < request.numSamples)
        {
            const auto due = static_cast<int> (scheduled->delay);
            if (const auto* midi = std::get_if<MidiMessage> (&scheduled->message))
                eventRouter.ingest (*midi, scheduled->input, due);
            else
                eventRouter.ingestNote (std::get<YdspNoteEvent> (scheduled->message), due);
            ++scheduled;
        }
        else if (broadcastOffset == offset && broadcast.first != broadcast.last)
        {
            // For equal timestamps, finish each port before starting the next.
            const auto first = broadcast.first;
            for (size_t i = 0; i < ports; ++i)
            {
                broadcast.first = first;
                do
                {
                    route (*broadcast.first++, i, offset);
                }
                while (broadcast.first != broadcast.last && (*broadcast.first).samplePosition - broadcast.origin == offset);
            }
        }
        else if (port < inputs.size() && (*midiCursors[port]).samplePosition == offset)
        {
            route (*midiCursors[port]++, port, offset);
        }
        else if (note < notes.size() && notes[note].sampleOffset == offset)
        {
            eventRouter.ingestNote (notes[note++], offset);
        }
        else if (packet < request.umpEvents.size())
        {
            eventRouter.ingestUmp (request.umpEvents[packet++]);
        }
        else
        {
            break;
        }
    }

    scheduledEvents.erase (scheduledEvents.begin(), scheduled);
    for (auto& event : scheduledEvents)
        event.delay -= request.numSamples;
}

void YdspAudioGraph::queueBlockEvents (const YdspProcessRequest& request, const MidiWindow& window) noexcept
{
    const auto& automation = request.automation;

    for (auto& node : nodes)
    {
        // Start every consumer from the same value before any node advances the shared slot.
        copyGraphParameters (node);
        node.clearVoiceCalls();

        node.pendingAutomation.clear();
        node.automationOrder.clear();
        node.pendingAllSoundOffOffsets.clear();
        node.outputEventQueue.entries.clear();
    }

    if (automation.empty() && window.first == window.last && request.eventInputs.empty() && request.noteEvents.empty() && request.umpEvents.empty() && scheduledEvents.empty())
        return;

    for (const auto& event : automation)
    {
        const auto sampleOffset = event.sampleOffset;

        for (const auto& [nodeIndex, localParamIndex] : paramSlotToNode[static_cast<size_t> (event.parameterSlot)])
        {
            if (nodeIndex < 0 || localParamIndex < 0)
                continue;

            auto& node = nodes[static_cast<size_t> (nodeIndex)];

            if (node.pendingAutomation.size() >= node.pendingAutomation.capacity())
            {
                droppedEventCount.fetch_add (1, std::memory_order_relaxed);
                continue;
            }

            node.pendingAutomation.push_back ({ sampleOffset, localParamIndex, event.parameterSlot, event.value });
        }
    }

    ingestEvents (request, window);

    for (auto& node : nodes)
    {
        detail::orderBySampleOffset (node.pendingAutomation, node.automationOrder);

        if (node.pendingAllSoundOffOffsets.size() > 1)
            std::sort (node.pendingAllSoundOffOffsets.begin(), node.pendingAllSoundOffOffsets.end());
    }
}

void YdspAudioGraph::processNode (Node& node, int nodeIndex, YdspKernelContext& ctx, Span<const YdspInputBuffer> inputs, Span<YdspOutputBuffer> outputs, int blockSize, MidiBuffer* midiOut) noexcept
{
    if (! directStreamOrder)
    {
        for (int s = 0; s < node.numOutputs; ++s)
        {
            if (node.outputSlotBuffer[static_cast<size_t> (s)] == -1)
                node.runtimeOutputs[static_cast<size_t> (s)] = const_cast<void*> (detail::getStreamBufferView (outputs[node.outputSlotGraphOut[static_cast<size_t> (s)]]).data);
        }

        resolveNodeInputs (node, inputs, blockSize);
    }

#if YUP_DEBUG
    for (int s = 0; s < node.numInputs; ++s)
        jassert (node.runtimeInputs[static_cast<size_t> (s)] != nullptr);

    for (int s = 0; s < node.numOutputs; ++s)
        jassert (node.runtimeOutputs[static_cast<size_t> (s)] != nullptr);
#endif

    ctx.inputs = node.runtimeInputs.data();
    ctx.outputs = node.runtimeOutputs.data();
    ctx.params = parameterBank.getParameterData() + node.paramOffset;
    ctx.paramOut = parameterBank.getMeterData() + node.paramOutOffset;
    ctx.state = state.data() + node.stateOffset;
    ctx.stateArrays = static_cast<char*> (ctx.state) + node.stateScalarSize;
    ctx.transforms = &node;
    ctx.outputEvents = &node.outputEventQueue;

    if (node.voiceCount == 1 && ! node.isEventDriven
        && transportChanges.empty() && node.pendingAutomation.empty() && node.pendingAllSoundOffOffsets.empty())
    {
        ctx.voiceIndex = 0;
        if (! node.rateConverters.empty())
            node.rateConverters.front().process (node.kernel, ctx, node.runtimeOutputs.data(), blockSize);
        else
            node.kernel (&ctx);

        eventRouter.drainOutputEvents (node, nodeIndex, blockSize, midiOut);
        return;
    }

    processNodeWithSplits (node, ctx, blockSize);
    eventRouter.drainOutputEvents (node, nodeIndex, blockSize, midiOut);

    ctx.numSamples = blockSize;
}

} // namespace yup
