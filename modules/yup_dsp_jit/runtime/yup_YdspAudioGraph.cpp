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

// YdspExecutionReport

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
    int total = 0;

    for (const auto& kernel : kernels)
        total += kernel.boundedIterationCount;

    return total;
}

bool YdspExecutionReport::isProvenRealtimeSafe() const noexcept
{
    for (const auto& kernel : kernels)
        if (! kernel.provenRealtimeSafe)
            return false;

    return true;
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

    if (queue->entries.size() < queue->entries.capacity())
    {
        queue->entries.push_back ({ sampleOffset, endpointIndex, shapeTag, queue->staging });
        return;
    }

    queue->droppedCount.fetch_add (1, std::memory_order_relaxed);
}

#if YUP_EMSCRIPTEN
extern "C" void EMSCRIPTEN_KEEPALIVE ydspCommitOutputEventWasm (YdspOutputEventQueue* queue, int32_t shapeTag, int32_t sampleOffset, int32_t endpointIndex)
{
    ydspCommitOutputEvent (queue, static_cast<int64_t> (shapeTag), sampleOffset, endpointIndex);
}
#endif

//==============================================================================

// YdspAudioGraph

YdspAudioGraph::YdspAudioGraph() = default;
YdspAudioGraph::~YdspAudioGraph() = default;

YdspAudioGraph::YdspAudioGraph (YdspAudioGraph&&) noexcept = default;
YdspAudioGraph& YdspAudioGraph::operator= (YdspAudioGraph&&) noexcept = default;

//==============================================================================

bool YdspAudioGraph::isValid() const noexcept
{
    return pimpl != nullptr && pimpl->valid;
}

//==============================================================================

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

extern "C"
#if YUP_EMSCRIPTEN
EMSCRIPTEN_KEEPALIVE
#endif
void ydspTraceFloat (YdspTraceQueue* queue, int32_t slot, double value)
{
    if (queue != nullptr && slot >= 0 && static_cast<size_t> (slot) < YdspTraceQueue::maxValues)
        queue->staging.values[static_cast<size_t> (slot)] = std::bit_cast<uint64_t> (value);
}

extern "C"
#if YUP_EMSCRIPTEN
EMSCRIPTEN_KEEPALIVE
#endif
void ydspTraceCommit (YdspTraceQueue* queue, int32_t site)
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

void YdspAudioGraph::setTracingEnabled (bool enabled) noexcept
{
    if (pimpl != nullptr)
        pimpl->traceQueue.enabled.store (enabled, std::memory_order_relaxed);
}

uint64_t YdspAudioGraph::getDroppedTraceCount() const noexcept
{
    return pimpl != nullptr ? pimpl->traceQueue.dropped.load (std::memory_order_relaxed) : 0;
}

StringArray YdspAudioGraph::drainTraceMessages()
{
    StringArray messages;
    if (pimpl == nullptr || pimpl->traceQueue.entries.empty())
        return messages;
    auto& queue = pimpl->traceQueue;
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

Result YdspAudioGraph::prepare (double sampleRate, int maxBlockSize, int maxEventsPerVoicePerBlock, int maxAutomationPerNodePerBlock, int maxOutputEventsPerBlock)
{
    if (pimpl == nullptr || ! pimpl->valid)
        return Result::fail ("Cannot prepare an invalid graph");

    if (! std::isfinite (sampleRate) || sampleRate <= 0.0
        || sampleRate > std::numeric_limits<float>::max() || static_cast<float> (sampleRate) <= 0.0f)
        return Result::fail ("Sample rate must be finite, positive and representable as float");

    if (maxBlockSize <= 0 || maxEventsPerVoicePerBlock <= 0
        || maxAutomationPerNodePerBlock <= 0 || maxOutputEventsPerBlock <= 0)
        return Result::fail ("Block size and event capacities must be positive");

    const auto maxInt = std::numeric_limits<int>::max();
    for (const auto& node : pimpl->nodes)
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
    for (const auto& connection : pimpl->graphOutputSources)
        if (connection.delaySamples > maxInt - maxBlockSize)
            return Result::fail ("Block size exceeds the delay buffer size limit");

    static constexpr int maxAllSoundOffsPerNodePerBlock = 16;

    if (! pimpl->traceQueue.sites.empty())
        pimpl->traceQueue.entries.resize (257);
    pimpl->traceQueue.read.store (0, std::memory_order_relaxed);
    pimpl->traceQueue.write.store (0, std::memory_order_relaxed);
    pimpl->traceQueue.dropped.store (0, std::memory_order_relaxed);

    pimpl->sampleRate = sampleRate;
    pimpl->maxBlockSize = maxBlockSize;
    pimpl->droppedEventCount.store (0, std::memory_order_relaxed);
    pimpl->ensureEventInputs();

    size_t stateBytes = 0;

    for (auto& node : pimpl->nodes)
    {
        stateBytes = ydspAlignStateBytes (stateBytes);
        node.stateOffset = static_cast<int> (stateBytes);
        stateBytes += node.stateSize * static_cast<size_t> (node.voiceCount);

        jassert (! (node.isEventDriven && (node.rateMultiplier > 1 || node.rateDivider > 1)));

        for (auto& calls : node.voicePendingCalls)
            calls.reserve (static_cast<size_t> (maxEventsPerVoicePerBlock));

        node.pendingAutomation.reserve (static_cast<size_t> (maxAutomationPerNodePerBlock));
        node.automationParamSnapshot.reserve (static_cast<size_t> (maxAutomationPerNodePerBlock));
        node.outputEventQueue.entries.reserve (static_cast<size_t> (maxOutputEventsPerBlock));
        node.outputEventQueue.droppedCount.store (0, std::memory_order_relaxed);
        node.carryQueue.reserve (static_cast<size_t> (maxOutputEventsPerBlock));
        node.pendingAllSoundOffOffsets.reserve (static_cast<size_t> (maxAllSoundOffsPerNodePerBlock));
        node.automationOrder.reserve (static_cast<size_t> (maxAutomationPerNodePerBlock));
        node.pendingCallOrder.reserve (static_cast<size_t> (maxEventsPerVoicePerBlock));
        node.subBlockInputs.resize (static_cast<size_t> (node.numInputs));
        node.subBlockOutputs.resize (static_cast<size_t> (node.numOutputs));

        if (node.voiceCount > 1)
        {
            node.voiceScratch.assign (static_cast<size_t> (node.numOutputs * maxBlockSize), 0.0f);
            node.voiceScratchPtrs.resize (static_cast<size_t> (node.numOutputs));

            for (int ch = 0; ch < node.numOutputs; ++ch)
                node.voiceScratchPtrs[static_cast<size_t> (ch)] = node.voiceScratch.data() + static_cast<size_t> (ch) * static_cast<size_t> (maxBlockSize);
        }

        // A node of other rates or stream counts runs at the rate of the graph
        jassert (node.rateConverter != nullptr || (node.rateMultiplier == 1 && node.rateDivider == 1));

        if (node.rateConverter != nullptr)
            node.rateConverter->prepare (sampleRate, maxBlockSize);

        for (auto& connection : node.inputConnections)
            connection.prepareDelay (maxBlockSize, node.voiceCount);
    }

    for (auto& source : pimpl->graphOutputSources)
        source.prepareDelay (maxBlockSize, 1);

    pimpl->state.resize (stateBytes);

    const auto slotIsMixed = [] (const Pimpl::Node& node, int slot)
    {
        return node.inputConnectionStart[static_cast<size_t> (slot) + 1]
                 - node.inputConnectionStart[static_cast<size_t> (slot)]
             > 1;
    };

    const auto nodeCount = pimpl->nodes.size();
    std::vector<int> starts (nodeCount), ends (nodeCount);
    std::vector<std::vector<int>> lastUses (nodeCount);

    for (size_t position = 0; position < pimpl->topoOrder.size(); ++position)
    {
        const auto n = static_cast<size_t> (pimpl->topoOrder[position]);
        starts[n] = ends[n] = static_cast<int> (position);
        lastUses[n].assign (static_cast<size_t> (pimpl->nodes[n].numOutputs), static_cast<int> (position));
    }

    for (const auto& group : pimpl->voiceGroups)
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
        for (const auto& connection : pimpl->nodes[n].inputConnections)
            if (connection.srcNode >= 0 && ! connection.readsVoiceScratch)
            {
                auto& last = lastUses[static_cast<size_t> (connection.srcNode)][static_cast<size_t> (connection.srcIndex)];
                last = std::max (last, ends[n]);
            }

    for (const auto& connection : pimpl->graphOutputSources)
        if (connection.srcNode >= 0)
            lastUses[static_cast<size_t> (connection.srcNode)][static_cast<size_t> (connection.srcIndex)] = static_cast<int> (nodeCount);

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

    const auto allocateRegion = [&] (int first, int last, int elementSize)
    {
        const auto bytes = ydspAlignStateBytes (static_cast<size_t> (maxBlockSize) * static_cast<size_t> (elementSize));

        for (auto& region : regions)
            if (region.lastUse < first && region.bytes == bytes && region.elementSize == elementSize)
            {
                region.lastUse = last;
                return region.offset;
            }

        const auto offset = scratchBytes;
        regions.push_back ({ offset, bytes, last, elementSize });
        scratchBytes += bytes;
        return offset;
    };

    for (const int index : pimpl->topoOrder)
    {
        const auto n = static_cast<size_t> (index);
        auto& node = pimpl->nodes[n];
        mixOffsets[n].resize (static_cast<size_t> (node.numInputs));
        node.runtimeInputs.assign (static_cast<size_t> (node.numInputs), nullptr);
        node.runtimeOutputs.assign (static_cast<size_t> (node.numOutputs), nullptr);
        node.inputMixPtrs.assign (static_cast<size_t> (node.numInputs), nullptr);

        for (int s = 0; s < node.numOutputs; ++s)
        {
            if (node.outputSlotBuffer[static_cast<size_t> (s)] != -2)
                continue;

            // Persistent or partial output contents cannot share storage between blocks.
            const bool reusable = node.overwritesOutputs && ! node.isEventDriven && node.voiceCount == 1
                               && node.rateMultiplier == 1 && node.rateDivider == 1;
            const auto first = reusable ? starts[n] : -1;
            const auto last = reusable ? std::max (ends[n], lastUses[n][static_cast<size_t> (s)]) : static_cast<int> (nodeCount);
            node.outputSlotScratch[static_cast<size_t> (s)] = static_cast<int> (allocateRegion (first, last, node.outputElemSizes[static_cast<size_t> (s)]));
        }

        for (int s = 0; s < node.numInputs; ++s)
            if (slotIsMixed (node, s))
                mixOffsets[n][static_cast<size_t> (s)] = allocateRegion (starts[n], ends[n], node.inputElemSizes[static_cast<size_t> (s)]);
    }

    pimpl->scratch.resize (scratchBytes);

    for (size_t n = 0; n < nodeCount; ++n)
    {
        auto& node = pimpl->nodes[n];

        for (int s = 0; s < node.numOutputs; ++s)
            if (node.outputSlotBuffer[static_cast<size_t> (s)] == -2)
                node.runtimeOutputs[static_cast<size_t> (s)] = pimpl->scratch.data() + node.outputSlotScratch[static_cast<size_t> (s)];

        for (int s = 0; s < node.numInputs; ++s)
            if (slotIsMixed (node, s))
                node.inputMixPtrs[static_cast<size_t> (s)] = pimpl->scratch.data() + mixOffsets[n][static_cast<size_t> (s)];
    }

    pimpl->prepareOutputIsolation (maxBlockSize);
    pimpl->hasMixedGraphOutputs = std::find (pimpl->graphOutputDirect.begin(), pimpl->graphOutputDirect.end(), false) != pimpl->graphOutputDirect.end();

    pimpl->runInitKernels();
    pimpl->parameterBank.publish();
    return Result::ok();
}

//==============================================================================

void YdspAudioGraph::reset()
{
    if (pimpl == nullptr || ! pimpl->valid)
        return;

    for (auto& instrument : pimpl->mpeInstruments)
        instrument->releaseAllNotes();

    pimpl->state.fillWithZeros();

    pimpl->droppedEventCount.store (0, std::memory_order_relaxed);

    for (auto& group : pimpl->voiceGroups)
        group.reset();

    for (auto& node : pimpl->nodes)
    {
        node.pendingAllSoundOffOffsets.clear();
        node.carryQueue.clear();
        node.outputEventQueue.droppedCount.store (0, std::memory_order_relaxed);

        for (auto& calls : node.voicePendingCalls)
            calls.clear();

        if (node.rateConverter != nullptr)
            node.rateConverter->reset();

        for (auto& connection : node.inputConnections)
            connection.clearDelay();
    }

    for (auto& source : pimpl->graphOutputSources)
        source.clearDelay();

    pimpl->runInitKernels();
    pimpl->parameterBank.publish();
}

//==============================================================================

void YdspAudioGraph::setMpeZoneLayout (const MPEZoneLayout& layout)
{
    if (pimpl == nullptr)
        return;

    pimpl->ensureEventInputs();

    for (auto& instrument : pimpl->mpeInstruments)
        instrument->setZoneLayout (layout);

    pimpl->setExpressionTrackingMode (MPEInstrument::lastNotePlayedOnChannel);
}

void YdspAudioGraph::setLegacyMidiMode (int pitchbendRangeSemitones)
{
    if (pimpl == nullptr)
        return;

    pimpl->ensureEventInputs();

    for (auto& instrument : pimpl->mpeInstruments)
    {
        instrument->enableLegacyMode (pitchbendRangeSemitones);
        instrument->setLegacyModePitchbendRange (pitchbendRangeSemitones);
    }

    pimpl->setExpressionTrackingMode (MPEInstrument::allNotesOnChannel);
}

//==============================================================================

void YdspAudioGraph::prewarmKernels()
{
    if (pimpl != nullptr && pimpl->kernelOwner != nullptr)
        pimpl->kernelOwner->prewarm();
}

//==============================================================================

YdspProcessResult YdspAudioGraph::process (const YdspProcessRequest& request)
{
    const auto& inputs = request.inputs;
    auto outputs = request.outputs;
    const auto& eventInputs = request.eventInputs;
    const auto& automation = request.automation;
    const auto numSamples = request.numSamples;
    auto* midiOut = request.midiOut;

    if (pimpl == nullptr || ! pimpl->valid)
        return YdspProcessResult::invalidGraph;

    if (pimpl->maxBlockSize == 0)
        return YdspProcessResult::notPrepared;

    if (numSamples < 0
        || (! inputs.empty() && inputs.data() == nullptr)
        || (! outputs.empty() && outputs.data() == nullptr)
        || (! eventInputs.empty() && eventInputs.data() == nullptr)
        || (! automation.empty() && automation.data() == nullptr))
        return YdspProcessResult::invalidArgument;

    // Never silently truncate: the caller asked for more samples than the
    // graph was prepared for, which every internal scratch buffer assumes is
    // the maximum. Report it; the host splits the block itself.
    if (numSamples > pimpl->maxBlockSize)
        return YdspProcessResult::blockTooLarge;

    const int blockSize = numSamples;

    if (inputs.size() != pimpl->inputStreamTypes.size()
        || outputs.size() != pimpl->outputStreamTypes.size()
        || eventInputs.size() > pimpl->eventInputNames.size())
    {
        return YdspProcessResult::invalidBufferCount;
    }

    for (size_t i = 0; i < inputs.size(); ++i)
    {
        const auto view = detail::getStreamBufferView (inputs[i]);

        if (view.type != detail::toElementType (pimpl->inputStreamTypes[i]))
            return YdspProcessResult::bufferTypeMismatch;

        if (view.numElements < static_cast<size_t> (blockSize))
            return YdspProcessResult::bufferTooShort;

        if (blockSize > 0 && view.data == nullptr)
            return YdspProcessResult::invalidArgument;
    }

    for (size_t i = 0; i < outputs.size(); ++i)
    {
        const auto view = detail::getStreamBufferView (outputs[i]);

        if (view.type != detail::toElementType (pimpl->outputStreamTypes[i]))
            return YdspProcessResult::bufferTypeMismatch;

        if (view.numElements < static_cast<size_t> (blockSize))
            return YdspProcessResult::bufferTooShort;

        if (blockSize > 0 && view.data == nullptr)
            return YdspProcessResult::invalidArgument;
    }

    for (const auto& event : automation)
    {
        if (! pimpl->parameterBank.isParameter (event.parameterSlot, YdspValueType::float32Type)
            || event.sampleOffset < 0 || event.sampleOffset >= blockSize)
            return YdspProcessResult::invalidAutomation;

        if (! supportsSampleAccurateAutomation (event.parameterSlot))
            return YdspProcessResult::unsupportedAutomation;
    }

    for (const auto* midiIn : eventInputs)
    {
        if (midiIn == nullptr)
            continue;
        if (midiIn == midiOut)
            return YdspProcessResult::invalidArgument;
        for (const auto metadata : *midiIn)
            if (metadata.samplePosition < 0 || metadata.samplePosition >= blockSize)
                return YdspProcessResult::invalidArgument;
    }

    if (blockSize == 0)
        return YdspProcessResult::ok;

    // Nodes write host outputs as they run, so an output that overlaps an
    // input would change what a later node reads. Such a block renders into
    // stand-in buffers, seeded with the host contents a node may leave as is.
    const bool isolateOutputs = ! pimpl->isolatedOutputs.empty() && pimpl->outputsOverlapInputs (inputs, outputs, blockSize);

    if (isolateOutputs)
    {
        pimpl->copyOutputs (pimpl->isolatedOutputs, outputs, blockSize);
        outputs = pimpl->isolatedOutputs;
    }

    pimpl->parameterBank.applyUpdates();

    for (auto& node : pimpl->nodes)
    {
        for (auto& calls : node.voicePendingCalls)
            calls.clear();

        node.pendingAutomation.clear();
        node.pendingAllSoundOffOffsets.clear();
        node.outputEventQueue.entries.clear();
    }

    for (const auto& event : automation)
    {
        const auto sampleOffset = event.sampleOffset;

        for (const auto& [nodeIndex, localParamIndex] : pimpl->paramSlotToNode[static_cast<size_t> (event.parameterSlot)])
        {
            if (nodeIndex < 0 || localParamIndex < 0)
                continue;

            auto& node = pimpl->nodes[static_cast<size_t> (nodeIndex)];

            if (node.pendingAutomation.size() >= node.pendingAutomation.capacity())
            {
                pimpl->droppedEventCount.fetch_add (1, std::memory_order_relaxed);
                continue;
            }

            node.pendingAutomation.push_back ({ sampleOffset, localParamIndex, event.parameterSlot, event.value });
        }
    }

    for (size_t s = 0; s < eventInputs.size(); ++s)
    {
        const auto* midiIn = eventInputs[s];

        if (midiIn == nullptr)
            continue;

        const auto eventInputIndex = static_cast<int> (s);
        auto& instrument = *pimpl->mpeInstruments[static_cast<size_t> (eventInputIndex)];

        for (const MidiMessageMetadata metadata : *midiIn)
        {
            const auto message = metadata.getMessage();

            pimpl->currentSampleOffset = metadata.samplePosition;

            instrument.processNextMidiEvent (message);
            pimpl->ingestChannelMessage (message, eventInputIndex);
        }
    }

    for (auto& node : pimpl->nodes)
    {
        if (node.automationOrder.size() != node.pendingAutomation.size())
            node.automationOrder.resize (node.pendingAutomation.size());

        for (size_t i = 0; i < node.automationOrder.size(); ++i)
            node.automationOrder[i] = i;

        if (node.automationOrder.size() > 1)
            std::sort (node.automationOrder.begin(), node.automationOrder.end(), [&node] (size_t a, size_t b)
            {
                const auto left = node.pendingAutomation[a].sampleOffset;
                const auto right = node.pendingAutomation[b].sampleOffset;
                return left != right ? left < right : a < b;
            });

        if (node.pendingAllSoundOffOffsets.size() > 1)
            std::sort (node.pendingAllSoundOffOffsets.begin(), node.pendingAllSoundOffOffsets.end());
    }

    YdspKernelContext ctx;
    ctx.traceQueue = &pimpl->traceQueue;
    ctx.sampleRate = static_cast<float> (pimpl->sampleRate);
    ctx.numSamples = blockSize;

    const auto& topoOrder = pimpl->topoOrder;
    size_t topoIndex = 0;

    while (topoIndex < topoOrder.size())
    {
        const int nodeIndex = topoOrder[topoIndex];
        auto& node = pimpl->nodes[static_cast<size_t> (nodeIndex)];

        if (node.groupIndex >= 0)
        {
            auto& group = pimpl->voiceGroups[static_cast<size_t> (node.groupIndex)];

            if (group.members.size() > 1 && group.voiceCount > 1)
            {
                pimpl->processPolyphonicGroup (group, static_cast<int> (topoIndex), ctx, inputs, outputs, blockSize, midiOut);
                topoIndex += group.members.size();
                continue;
            }
        }

        for (int s = 0; s < node.numOutputs; ++s)
        {
            if (node.outputSlotBuffer[static_cast<size_t> (s)] == -1)
                node.runtimeOutputs[static_cast<size_t> (s)] = const_cast<void*> (detail::getStreamBufferView (outputs[node.outputSlotGraphOut[static_cast<size_t> (s)]]).data);
        }

        pimpl->resolveNodeInputs (node, inputs, blockSize);

#if YUP_DEBUG
        for (int s = 0; s < node.numInputs; ++s)
            jassert (node.runtimeInputs[static_cast<size_t> (s)] != nullptr);

        for (int s = 0; s < node.numOutputs; ++s)
            jassert (node.runtimeOutputs[static_cast<size_t> (s)] != nullptr);
#endif

        ctx.inputs = node.runtimeInputs.data();
        ctx.outputs = node.runtimeOutputs.data();
        ctx.params = pimpl->parameterBank.getParameterData() + node.paramOffset;
        ctx.paramOut = pimpl->parameterBank.getMeterData() + node.paramOutOffset;
        ctx.state = pimpl->state.data() + node.stateOffset;
        ctx.stateArrays = static_cast<char*> (ctx.state) + node.stateScalarSize;
        ctx.outputEvents = &node.outputEventQueue;

        pimpl->copyGraphParameters (node);

        bool hasSplits = ! node.pendingAutomation.empty() || ! node.pendingAllSoundOffOffsets.empty();
        if (! hasSplits && node.isEventDriven)
        {
            for (const auto& calls : node.voicePendingCalls)
            {
                if (! calls.empty())
                {
                    hasSplits = true;
                    break;
                }
            }
        }

        if (! hasSplits && node.voiceCount == 1 && ! node.isEventDriven)
        {
            if (node.rateConverter != nullptr)
                node.rateConverter->process (node.kernel, ctx, node.runtimeOutputs.data(), blockSize);
            else
                node.kernel (&ctx);

            pimpl->drainOutputEvents (node, nodeIndex, blockSize, midiOut);

            ++topoIndex;
            continue;
        }

        pimpl->processNodeWithSplits (node, ctx, blockSize);
        pimpl->drainOutputEvents (node, nodeIndex, blockSize, midiOut);

        ctx.numSamples = blockSize;
        ++topoIndex;
    }

    if (pimpl->hasMixedGraphOutputs)
        pimpl->mixGraphOutputs (inputs, outputs, blockSize);

    if (isolateOutputs)
        pimpl->copyOutputs (request.outputs, outputs, blockSize);

    pimpl->parameterBank.publish();

    return YdspProcessResult::ok;
}

} // namespace yup
