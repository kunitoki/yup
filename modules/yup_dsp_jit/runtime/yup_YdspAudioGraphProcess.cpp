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

inline const void* YdspAudioGraph::connectionSourceData (const StreamConnection& connection, Span<const YdspInputBuffer> inputs) const noexcept
{
    if (connection.srcNode < 0)
        return detail::getStreamBufferView (inputs[static_cast<size_t> (connection.srcIndex)]).data;

    return nodes[static_cast<size_t> (connection.srcNode)].runtimeOutputs[static_cast<size_t> (connection.srcIndex)];
}

inline const void* YdspAudioGraph::connectionSourceAtVoice (const StreamConnection& connection, Span<const YdspInputBuffer> inputs, int voice) const noexcept
{
    if (connection.srcNode < 0)
        return detail::getStreamBufferView (inputs[static_cast<size_t> (connection.srcIndex)]).data;

    if (connection.readsVoiceScratch)
        return nodes[static_cast<size_t> (connection.srcNode)].voiceScratchPtrs[static_cast<size_t> (connection.srcIndex)];

    return nodes[static_cast<size_t> (connection.srcNode)].runtimeOutputs[static_cast<size_t> (connection.srcIndex)];
}

inline void YdspAudioGraph::resolveNodeInputs (Node& node, Span<const YdspInputBuffer> inputs, int blockSize)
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

inline bool YdspAudioGraph::voiceIsIdle (const Node& node, int voice) const noexcept
{
    // Skipping a converter would freeze both its clock and its filter history.
    if (node.activityByteOffset < 0 || ! node.rateConverters.empty())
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

inline void YdspAudioGraph::clearVoiceSpan (Node& node, int offset, int length, bool polyphonic)
{
    for (int ch = 0; ch < node.numOutputs; ++ch)
    {
        auto* dst = polyphonic
                      ? node.voiceScratchPtrs[static_cast<size_t> (ch)]
                      : static_cast<float*> (node.runtimeOutputs[static_cast<size_t> (ch)]);

        std::fill (dst + offset, dst + offset + length, 0.0f);
    }
}

//==============================================================================

//==============================================================================

//==============================================================================

//==============================================================================

//==============================================================================

//==============================================================================

//==============================================================================

void YdspAudioGraph::mixNodeInput (Node& node, int s, Span<const YdspInputBuffer> inputs, int blockSize)
{
    const auto first = node.inputConnectionStart[static_cast<size_t> (s)];
    const auto last = node.inputConnectionStart[static_cast<size_t> (s) + 1];
    jassert (last - first >= 2);

    auto* mix = node.inputMixPtrs[static_cast<size_t> (s)];
    jassert (mix != nullptr);

    const auto type = node.inputElemTypes[static_cast<size_t> (s)];

    detail::mixStreams (mix, &node.inputConnections[static_cast<size_t> (first)], last - first, type, blockSize, [&] (StreamConnection& connection)
    {
        return connection.applyDelay (connectionSourceData (connection, inputs), blockSize);
    });

    node.runtimeInputs[static_cast<size_t> (s)] = mix;
}

//==============================================================================

void YdspAudioGraph::resolveGroupMemberInputs (Node& node, Span<const YdspInputBuffer> inputs, int blockSize, int voice)
{
    for (int s = 0; s < node.numInputs; ++s)
    {
        const auto first = node.inputConnectionStart[static_cast<size_t> (s)];
        const auto last = node.inputConnectionStart[static_cast<size_t> (s) + 1];
        jassert (last > first);

        bool hasIntra = false;

        for (int c = first; c < last; ++c)
        {
            if (node.inputConnections[static_cast<size_t> (c)].readsVoiceScratch)
            {
                hasIntra = true;
                break;
            }
        }

        const auto type = node.inputElemTypes[static_cast<size_t> (s)];

        if (voice < 0)
        {
            if (hasIntra)
            {
                for (int c = first; c < last; ++c)
                {
                    auto& connection = node.inputConnections[static_cast<size_t> (c)];

                    if (! connection.readsVoiceScratch)
                        connection.blockSource = connection.applyDelay (connectionSourceData (connection, inputs), blockSize);
                }

                continue;
            }

            if (last - first == 1)
            {
                auto& connection = node.inputConnections[static_cast<size_t> (first)];
                connection.blockSource = connection.applyDelay (connectionSourceData (connection, inputs), blockSize);
                node.runtimeInputs[static_cast<size_t> (s)] = const_cast<void*> (connection.blockSource);
                continue;
            }

            auto* mix = node.inputMixPtrs[static_cast<size_t> (s)];
            jassert (mix != nullptr);

            detail::mixStreams (mix, &node.inputConnections[static_cast<size_t> (first)], last - first, type, blockSize, [&] (StreamConnection& connection)
            {
                connection.blockSource = connection.applyDelay (connectionSourceData (connection, inputs), blockSize);
                return connection.blockSource;
            });

            node.runtimeInputs[static_cast<size_t> (s)] = mix;
            continue;
        }

        if (! hasIntra)
            continue; // resolved whole-block in the prologue

        if (last - first == 1)
        {
            auto& connection = node.inputConnections[static_cast<size_t> (first)];

            const auto* data = connection.readsVoiceScratch
                                 ? connection.applyDelay (connectionSourceAtVoice (connection, inputs, voice), blockSize, voice, node.pendingAllSoundOffOffsets)
                                 : connection.blockSource;

            node.runtimeInputs[static_cast<size_t> (s)] = const_cast<void*> (data);
            continue;
        }

        auto* mix = node.inputMixPtrs[static_cast<size_t> (s)];
        jassert (mix != nullptr);

        const auto resolveSource = [&] (StreamConnection& connection)
        {
            return connection.readsVoiceScratch
                     ? connection.applyDelay (connectionSourceAtVoice (connection, inputs, voice), blockSize, voice, node.pendingAllSoundOffOffsets)
                     : connection.blockSource;
        };

        detail::mixStreams (mix, &node.inputConnections[static_cast<size_t> (first)], last - first, type, blockSize, resolveSource);

        node.runtimeInputs[static_cast<size_t> (s)] = mix;
    }
}

//==============================================================================

namespace detail
{

void collectVoiceMeters (YdspGraphNode& node, const YdspKernelContext& ctx) noexcept
{
    for (auto& meter : node.voiceMeters)
    {
        const auto* slot = static_cast<const uint8*> (ctx.paramOut) + meter.offset;
        double value;
        if (meter.type == YdspValueType::float64Type)
            std::memcpy (&value, slot, sizeof (value));
        else
        {
            float sample;
            std::memcpy (&sample, slot, sizeof (sample));
            value = sample;
        }

        meter.result = meter.peak ? std::max (meter.result, std::abs (value)) : meter.result + value;
    }
}

void finishVoiceMeters (YdspGraphNode& node, uint8* meters) noexcept
{
    for (auto& meter : node.voiceMeters)
    {
        auto* slot = meters + node.paramOutOffset + meter.offset;
        if (meter.type == YdspValueType::float64Type)
            std::memcpy (slot, &meter.result, sizeof (double));
        else
        {
            const auto value = static_cast<float> (meter.result);
            std::memcpy (slot, &value, sizeof (value));
        }

        meter.result = 0.0;
    }
}

} // namespace detail

void YdspAudioGraph::processFeedbackRegion (Span<const int> region, YdspKernelContext& ctx, Span<const YdspInputBuffer> inputs, Span<YdspOutputBuffer> outputs, int blockSize, MidiBuffer* midiOut)
{
    for (const int index : region)
    {
        auto& node = nodes[static_cast<size_t> (index)];
        for (size_t ch = 0; ch < node.runtimeOutputs.size(); ++ch)
            if (node.outputSlotBuffer[ch] == -1)
                node.runtimeOutputs[ch] = const_cast<void*> (detail::getStreamBufferView (outputs[node.outputSlotGraphOut[ch]]).data);

        node.nextAutomation = 0;
        for (size_t v = 0; v < node.feedbackVoices.size(); ++v)
        {
            auto& voice = node.feedbackVoices[v];
            voice.nextCall = 0;
            voice.awake = ! node.isEventDriven || ! voiceIsIdle (node, static_cast<int> (v));
            std::fill (voice.meterBits.begin(), voice.meterBits.end(), 0);
            detail::orderBySampleOffset (node.voicePendingCalls[v], voice.callOrder);
        }
    }

    const ScopedValueSetter restore (ctx.transport, ctx.transport);
    size_t nextTransport = 0;
    for (int frame = 0; frame < blockSize; ++frame)
    {
        if (nextTransport < transportChanges.size() && transportChanges[nextTransport].sampleOffset == frame)
            ctx.transport = detail::captureTransport (transportChanges[nextTransport++].position, -frame, sampleRate);

        const auto source = [&] (const StreamConnection& wire, size_t voice, size_t bytes) -> const void*
        {
            if (wire.readsVoiceScratch)
                return nodes[static_cast<size_t> (wire.srcNode)].voiceScratchPtrs[static_cast<size_t> (wire.srcIndex)] + voice;

            return static_cast<const uint8*> (connectionSourceData (wire, inputs)) + static_cast<size_t> (frame) * bytes;
        };

        const auto history = [] (StreamConnection& wire, size_t lane) -> float&
        {
            return wire.delayData[lane * static_cast<size_t> (wire.delaySamples) + static_cast<size_t> (wire.delayWritePos[lane])];
        };

        for (const int index : region)
        {
            auto& node = nodes[static_cast<size_t> (index)];
            ctx.params = parameterBank.getParameterData() + node.paramOffset;
            ctx.paramOut = parameterBank.getMeterData() + node.paramOutOffset;
            ctx.outputEvents = &node.outputEventQueue;
            ctx.transforms = &node;
            while (node.nextAutomation < node.automationOrder.size()
                   && node.pendingAutomation[node.automationOrder[node.nextAutomation]].sampleOffset == frame)
                applyAutomation (node, node.pendingAutomation[node.automationOrder[node.nextAutomation++]], ctx);

            const bool polyphonic = node.voiceCount > 1;
            const bool silence = std::binary_search (node.pendingAllSoundOffOffsets.begin(), node.pendingAllSoundOffOffsets.end(), frame);
            const bool tick = node.rateConverters.empty() || node.rateConverters.front().ticksNextFrame();
            const bool lastTick = tick && blockSize - frame <= node.rateDivider;
            if (silence)
                for (auto& wire : node.inputConnections)
                    if (wire.srcNode >= 0 && nodes[static_cast<size_t> (wire.srcNode)].groupIndex == node.groupIndex)
                        wire.clearDelay();

            for (size_t v = 0; v < node.feedbackVoices.size(); ++v)
            {
                ctx.voiceIndex = static_cast<int> (v);
                ctx.state = state.data() + node.stateOffset + v * node.stateSize;
                ctx.stateArrays = static_cast<char*> (ctx.state) + node.stateScalarSize;
                if (silence)
                {
                    const ScopedValueSetter offset (ctx.transport.sampleOffset, ctx.transport.sampleOffset + frame);
                    silenceVoice (node, ctx);
                }

                auto& voice = node.feedbackVoices[v];
                const auto& calls = node.voicePendingCalls[v];
                const auto firstCall = voice.nextCall;
                while (voice.nextCall < voice.callOrder.size() && calls[voice.callOrder[voice.nextCall]].sampleOffset == frame)
                    invokeEventHandler (node, calls[voice.callOrder[voice.nextCall++]], ctx);

                if (! voice.awake && (silence || voice.nextCall != firstCall))
                    voice.awake = ! voiceIsIdle (node, ctx.voiceIndex);

                if (! voice.awake)
                {
                    clearVoiceSpan (node, polyphonic ? ctx.voiceIndex : frame, 1, polyphonic);
                    continue;
                }

                for (size_t ch = 0; ch < node.runtimeInputs.size(); ++ch)
                {
                    const auto first = node.inputConnectionStart[ch];
                    const auto count = node.inputConnectionStart[ch + 1] - first;
                    auto* wires = node.inputConnections.data() + first;
                    const auto resolve = [&] (StreamConnection& wire) -> const void*
                    {
                        if (wire.delaySamples > 0)
                            return &history (wire, wire.readsVoiceScratch ? v : 0);

                        return source (wire, v, static_cast<size_t> (node.inputElemSizes[ch]));
                    };

                    if (count == 1)
                        node.runtimeInputs[ch] = const_cast<void*> (resolve (*wires));
                    else
                    {
                        node.runtimeInputs[ch] = node.inputMixPtrs[ch];
                        detail::mixStreams (node.runtimeInputs[ch], wires, count, node.inputElemTypes[ch], 1, resolve);
                    }
                }

                // Only aggregate slots are private across ticks. Other meters stay shared.
                if (tick)
                    for (size_t m = 0; m < node.voiceMeters.size(); ++m)
                    {
                        const auto& meter = node.voiceMeters[m];
                        std::memcpy (static_cast<uint8*> (ctx.paramOut) + meter.offset, &voice.meterBits[m], static_cast<size_t> (elementSizeBytes (meter.type)));
                    }

                if (polyphonic && ! node.overwritesOutputs)
                    clearVoiceSpan (node, ctx.voiceIndex, 1, true);
                runKernelSubBlock (node, ctx, frame, 1, polyphonic);
                if (lastTick)
                    detail::collectVoiceMeters (node, ctx);
                else if (tick)
                    for (size_t m = 0; m < node.voiceMeters.size(); ++m)
                    {
                        const auto& meter = node.voiceMeters[m];
                        std::memcpy (&voice.meterBits[m], static_cast<const uint8*> (ctx.paramOut) + meter.offset, static_cast<size_t> (elementSizeBytes (meter.type)));
                    }
            }

            if (lastTick || silence)
                detail::finishVoiceMeters (node, parameterBank.getMeterData());
            if (polyphonic && node.accumulatesToRuntimeOutputs)
                for (size_t ch = 0; ch < node.runtimeOutputs.size(); ++ch)
                {
                    const auto* samples = node.voiceScratchPtrs[ch];
                    float sum = samples[0];
                    for (int v = 1; v < node.voiceCount; ++v)
                        sum += samples[v];
                    static_cast<float*> (node.runtimeOutputs[ch])[frame] = sum;
                }
        }

        // Publish after all reads, once per shared wire or once per private lane.
        for (const int index : region)
            for (auto& wire : nodes[static_cast<size_t> (index)].inputConnections)
                if (wire.delaySamples > 0)
                    for (size_t lane = 0; lane < wire.delayWritePos.size(); ++lane)
                    {
                        history (wire, lane) = *static_cast<const float*> (source (wire, lane, sizeof (float)));
                        if (++wire.delayWritePos[lane] == wire.delaySamples)
                            wire.delayWritePos[lane] = 0;
                    }
    }

    for (const int index : region)
        eventRouter.drainOutputEvents (nodes[static_cast<size_t> (index)], index, blockSize, midiOut);
    ctx.numSamples = blockSize;
}

void YdspAudioGraph::processPolyphonicGroup (VoiceGroup& group,
                                                    int topoStart,
                                                    YdspKernelContext& ctx,
                                                    Span<const YdspInputBuffer> inputs,
                                                    Span<YdspOutputBuffer> outputs,
                                                    int blockSize,
                                                    yup::MidiBuffer* midiOut)
{
    const int memberCount = static_cast<int> (group.members.size());

    jassert (memberCount > 1);
    jassert (group.voiceCount > 1);

    // ---- Per-member prologue, once per block ----
    for (int m = 0; m < memberCount; ++m)
    {
        auto& node = nodes[static_cast<size_t> (topoOrder[static_cast<size_t> (topoStart + m)])];

        for (int s = 0; s < node.numOutputs; ++s)
        {
            if (node.outputSlotBuffer[static_cast<size_t> (s)] == -1)
                node.runtimeOutputs[static_cast<size_t> (s)] = const_cast<void*> (detail::getStreamBufferView (outputs[node.outputSlotGraphOut[static_cast<size_t> (s)]]).data);
        }

        ctx.params = parameterBank.getParameterData() + node.paramOffset;
        ctx.paramOut = parameterBank.getMeterData() + node.paramOutOffset;
        ctx.outputEvents = &node.outputEventQueue;

        if (! node.pendingAutomation.empty())
            snapshotAutomationParams (node, ctx);

        resolveGroupMemberInputs (node, inputs, blockSize, -1);

        node.hasAccumulatedThisBlock = false;
        node.handledAsBatchThisBlock = false;

        if (! node.hasIntraGroupInputs
            && ! node.hasIntraGroupOutputs
            && node.accumulatesToRuntimeOutputs
            && node.batchKernel.isValid()
            && node.voiceMeters.empty()
            && node.batchVoiceWidth >= 4
            && node.pendingAllSoundOffOffsets.empty()
            && node.pendingAutomation.empty())
        {
            processNodeWithSplits (node, ctx, blockSize);
            node.handledAsBatchThisBlock = true;
        }
    }

    // ---- Voice-major schedule ----
    const bool hasAllSoundOff = [&]
    {
        for (int m = 0; m < memberCount; ++m)
        {
            const auto& node = nodes[static_cast<size_t> (topoOrder[static_cast<size_t> (topoStart + m)])];

            if (node.handledAsBatchThisBlock)
                continue;

            if (! node.pendingAllSoundOffOffsets.empty())
                return true;
        }

        return false;
    }();

    for (int v = 0; v < group.voiceCount; ++v)
    {
        bool voiceRuns = hasAllSoundOff;

        if (! voiceRuns)
        {
            for (int m = 0; m < memberCount && ! voiceRuns; ++m)
            {
                const auto& node = nodes[static_cast<size_t> (topoOrder[static_cast<size_t> (topoStart + m)])];

                if (node.handledAsBatchThisBlock)
                    continue;

                if (! voiceIsIdle (node, v) || (node.hasQueuedVoiceCalls && ! node.voicePendingCalls[static_cast<size_t> (v)].empty())
                    || (! node.pendingAutomation.empty() && (v == 0 || ! node.isEventDriven)))
                    voiceRuns = true;
            }
        }

        if (! voiceRuns)
            continue;

        for (int m = 0; m < memberCount; ++m)
        {
            auto& node = nodes[static_cast<size_t> (topoOrder[static_cast<size_t> (topoStart + m)])];

            if (node.handledAsBatchThisBlock)
                continue;

            ctx.params = parameterBank.getParameterData() + node.paramOffset;
            ctx.paramOut = parameterBank.getMeterData() + node.paramOutOffset;
            ctx.outputEvents = &node.outputEventQueue;

            if (v > 0 && ! node.pendingAutomation.empty())
                restoreAutomationParams (node, ctx);

            resolveGroupMemberInputs (node, inputs, blockSize, v);
            const bool awake = ! node.isEventDriven || ! voiceIsIdle (node, v);
            runNodeVoice (node, ctx, v, blockSize, awake, m + 1 < memberCount);
        }
    }

    // ---- Member teardown ----
    for (int m = 0; m < memberCount; ++m)
    {
        const auto nodeIndex = topoOrder[static_cast<size_t> (topoStart + m)];
        auto& node = nodes[static_cast<size_t> (nodeIndex)];

        detail::finishVoiceMeters (node, parameterBank.getMeterData());

        if (node.accumulatesToRuntimeOutputs && ! node.hasAccumulatedThisBlock)
        {
            for (int ch = 0; ch < node.numOutputs; ++ch)
            {
                auto* dst = static_cast<float*> (node.runtimeOutputs[static_cast<size_t> (ch)]);
                std::fill (dst, dst + blockSize, 0.0f);
            }
        }

        eventRouter.drainOutputEvents (node, nodeIndex, blockSize, midiOut);
    }

    ctx.numSamples = blockSize;
}

//==============================================================================

void YdspAudioGraph::mixGraphOutputs (Span<const YdspInputBuffer> inputs, Span<YdspOutputBuffer> outputs, int blockSize)
{
    const auto numOutputs = static_cast<int> (outputStreamTypes.size());

    for (int o = 0; o < numOutputs; ++o)
    {
        if (graphOutputDirect[static_cast<size_t> (o)])
            continue;

        const auto first = graphOutputSourceStart[static_cast<size_t> (o)];
        const auto last = graphOutputSourceStart[static_cast<size_t> (o) + 1];
        jassert (last > first);

        auto* destination = const_cast<void*> (detail::getStreamBufferView (outputs[static_cast<size_t> (o)]).data);
        const auto type = outputStreamTypes[static_cast<size_t> (o)];
        const auto elemSize = static_cast<size_t> (elementSizeBytes (type));

        if (last - first == 1)
        {
            auto& source = graphOutputSources[static_cast<size_t> (first)];
            const auto* data = source.applyDelay (connectionSourceData (source, inputs), blockSize);

            if (destination != data)
                std::memmove (destination, data, static_cast<size_t> (blockSize) * elemSize);

            continue;
        }

        detail::mixStreams (destination, &graphOutputSources[static_cast<size_t> (first)], last - first, type, blockSize, [&] (StreamConnection& source)
        {
            return source.applyDelay (connectionSourceData (source, inputs), blockSize);
        });
    }
}

//==============================================================================

void YdspAudioGraph::prepareBatchKernels (int maxBlockSize)
{
    for (auto& node : nodes)
    {
        node.batchState.resize (0);
        node.batchScratch.clear();
        node.batchOutputPtrs.clear();
        node.activeBatchableVoices.clear();

        if (! node.batchKernel.isValid() || node.batchVoiceWidth < 4)
            continue;

        const auto width = static_cast<size_t> (node.batchVoiceWidth);
        const auto float32Bytes = static_cast<size_t> (node.batchFloat32Scalars + 1) * width * sizeof (float);
        const auto int32Offset = ydspAlignStateBytes (float32Bytes);
        const auto int32Bytes = (static_cast<size_t> (node.batchInt32Scalars) + 1) * width * sizeof (int32);
        const auto totalBytes = ydspAlignStateBytes (int32Offset + int32Bytes);

        node.batchInt32ArrayOffset = static_cast<int> (int32Offset);
        node.batchState.resize (totalBytes);

        node.batchScratch.assign (static_cast<size_t> (node.numOutputs * maxBlockSize), 0.0f);
        node.batchOutputPtrs.resize (static_cast<size_t> (node.numOutputs), nullptr);

        for (int ch = 0; ch < node.numOutputs; ++ch)
            node.batchOutputPtrs[static_cast<size_t> (ch)] = node.batchScratch.data() + static_cast<size_t> (ch) * static_cast<size_t> (maxBlockSize);

        node.activeBatchableVoices.reserve (static_cast<size_t> (node.voiceCount));
    }
}

void YdspAudioGraph::prepareOutputIsolation (int maxBlockSize)
{
    prepareBatchKernels (maxBlockSize);

    isolatedOutputs.clear();
    isolatedOutputData.resize (0);
    hostInputs.assign (inputStreamTypes.size(), nullptr);
    hostOutputs.assign (outputStreamTypes.size(), nullptr);

    if (inputStreamTypes.empty() || outputStreamTypes.empty())
        return;

    const auto numElements = static_cast<size_t> (maxBlockSize);
    std::vector<size_t> offsets;
    size_t totalBytes = 0;

    for (const auto type : outputStreamTypes)
    {
        offsets.push_back (totalBytes);
        totalBytes += ydspAlignStateBytes (numElements * static_cast<size_t> (elementSizeBytes (type)));
    }

    isolatedOutputData.resize (totalBytes);
    isolatedOutputs.reserve (outputStreamTypes.size());

    for (size_t o = 0; o < outputStreamTypes.size(); ++o)
    {
        auto* data = isolatedOutputData.data() + offsets[o];

        switch (detail::toElementType (outputStreamTypes[o]))
        {
            case YdspElementType::float32:
                isolatedOutputs.emplace_back (Span<float> (reinterpret_cast<float*> (data), numElements));
                break;

            case YdspElementType::float64:
                isolatedOutputs.emplace_back (Span<double> (reinterpret_cast<double*> (data), numElements));
                break;

            case YdspElementType::int32:
            case YdspElementType::boolean:
                isolatedOutputs.emplace_back (Span<int32_t> (reinterpret_cast<int32_t*> (data), numElements));
                break;

            case YdspElementType::int64:
                isolatedOutputs.emplace_back (Span<int64_t> (reinterpret_cast<int64_t*> (data), numElements));
                break;
        }
    }
}

bool YdspAudioGraph::needsOutputIsolation (int blockSize) const noexcept
{
    const auto& inputs = directStreamOrder ? nodes.front().runtimeInputs : hostInputs;
    const auto& outputs = directStreamOrder ? nodes.front().runtimeOutputs : hostOutputs;

    const auto begin = [] (const void* buffer)
    {
        return reinterpret_cast<std::uintptr_t> (buffer);
    };

    const auto end = [blockSize] (const void* buffer, size_t elementSize)
    {
        return reinterpret_cast<std::uintptr_t> (buffer) + static_cast<size_t> (blockSize) * elementSize;
    };

    // Many hosts keep inputs and outputs in two separate groups
    const auto [firstInput, lastInput] = std::minmax_element (inputs.begin(), inputs.end(), std::less<>());
    const auto [firstOutput, lastOutput] = std::minmax_element (outputs.begin(), outputs.end(), std::less<>());

    if (end (*lastInput, sizeof (int64)) <= begin (*firstOutput) || end (*lastOutput, sizeof (int64)) <= begin (*firstInput))
        return false;

    for (size_t o = 0; o < outputs.size(); ++o)
    {
        if (isSingleKernel)
        {
            // One kernel goes through its samples in order, so buffers that
            // only overlap keep that meaning. Buffers that start together must
            // not hide an input the kernel has yet to read.
            const bool sharesOneChannel = directStreamOrder && o < inputs.size() && inputs[o] == outputs[o]
                                       && outputStreamTypes[o] == inputStreamTypes[o] && ! nodes.front().readsOverwrittenInputs;

            if (std::count (inputs.begin(), inputs.end(), outputs[o]) > (sharesOneChannel ? 1 : 0))
                return true;

            continue;
        }

        const auto outputBegin = begin (outputs[o]);
        const auto outputEnd = end (outputs[o], static_cast<size_t> (elementSizeBytes (outputStreamTypes[o])));

        for (size_t i = 0; i < inputs.size(); ++i)
            if (begin (inputs[i]) < outputEnd && outputBegin < end (inputs[i], static_cast<size_t> (elementSizeBytes (inputStreamTypes[i]))))
                return true;
    }

    return false;
}

void YdspAudioGraph::copyOutputs (Span<YdspOutputBuffer> destination, Span<YdspOutputBuffer> source, int blockSize) const noexcept
{
    for (size_t o = 0; o < destination.size(); ++o)
        std::memcpy (const_cast<void*> (detail::getStreamBufferView (destination[o]).data),
                     detail::getStreamBufferView (source[o]).data,
                     static_cast<size_t> (blockSize) * static_cast<size_t> (elementSizeBytes (outputStreamTypes[o])));
}

//==============================================================================

void YdspAudioGraph::copyGraphParameters (const Node& node) noexcept
{
    auto* nodeParameters = parameterBank.getParameterData() + node.paramOffset;

    for (const auto& [graphSlot, localIndex] : node.paramCopies)
        std::memcpy (nodeParameters + node.paramByteOffsets[static_cast<size_t> (localIndex)],
                     parameterBank.getParameterData (graphSlot),
                     parameterBank.getParameterSize (graphSlot));
}

//==============================================================================

void YdspAudioGraph::runInitKernels()
{
    YdspKernelContext ctx;
    setSampleBank (ctx);
    ctx.traceQueue = &traceQueue;
    ctx.numSamples = 0;
    ctx.inputs = nullptr;
    ctx.outputs = nullptr;

    for (const int nodeIndex : topoOrder)
    {
        auto& node = nodes[static_cast<size_t> (nodeIndex)];

        if (! node.initKernel.isValid())
            continue;

        ctx.sampleRate = static_cast<float> (sampleRate * node.rateMultiplier / node.rateDivider);
        ctx.params = parameterBank.getParameterData() + node.paramOffset;
        ctx.paramOut = parameterBank.getMeterData() + node.paramOutOffset;
        ctx.outputEvents = &node.outputEventQueue;

        for (int v = 0; v < node.voiceCount; ++v)
        {
            ctx.voiceIndex = v;
            ctx.state = state.data() + node.stateOffset + static_cast<size_t> (v) * node.stateSize;
            ctx.stateArrays = static_cast<char*> (ctx.state) + node.stateScalarSize;
            node.initKernel (&ctx);
        }
    }
}

//==============================================================================

//==============================================================================

//==============================================================================

//==============================================================================

void YdspAudioGraph::runKernelSubBlock (Node& node, YdspKernelContext& ctx, int offset, int length, bool polyphonic, void* const* batchOutputs)
{
    ctx.numSamples = length;
    const auto inputOffset = node.feedbackRegion >= 0 ? 0 : offset;
    const auto outputOffset = node.feedbackRegion >= 0 && polyphonic ? ctx.voiceIndex : offset;

    for (int ch = 0; ch < node.numInputs; ++ch)
    {
        auto* base = static_cast<uint8_t*> (node.runtimeInputs[static_cast<size_t> (ch)]);
        node.subBlockInputs[static_cast<size_t> (ch)] = base + static_cast<size_t> (inputOffset) * static_cast<size_t> (node.inputElemSizes[static_cast<size_t> (ch)]);
    }

    ctx.inputs = node.subBlockInputs.data();

    for (int ch = 0; ch < node.numOutputs; ++ch)
    {
        const auto index = static_cast<size_t> (ch);
        auto* base = static_cast<uint8_t*> (batchOutputs != nullptr ? batchOutputs[index]
                                                                   : polyphonic ? node.voiceScratchPtrs[index] : node.runtimeOutputs[index]);

        node.subBlockOutputs[static_cast<size_t> (ch)] = base + static_cast<size_t> (outputOffset) * static_cast<size_t> (node.outputElemSizes[static_cast<size_t> (ch)]);
    }

    ctx.outputs = node.subBlockOutputs.data();

    // Process kernels count from zero on every split. Handler emits already
    // carry their triggering event's block-relative offset.
    auto& entries = node.outputEventQueue.entries;
    const auto first = entries.size();
    const ScopedValueSetter splitOffset (ctx.transport.sampleOffset, ctx.transport.sampleOffset + offset);
    if (batchOutputs != nullptr)
        node.batchKernel (&ctx);
    else if (! node.rateConverters.empty())
        node.rateConverters[static_cast<size_t> (ctx.voiceIndex)].process (node.kernel, ctx, node.subBlockOutputs.data(), length);
    else
        node.kernel (&ctx);

    if (offset != 0)
        for (size_t i = first; i < entries.size(); ++i)
            entries[i].sampleOffset += offset;
}

//==============================================================================

void YdspAudioGraph::applyAutomation (Node& node, const Node::PendingAutomation& autoEvent, const YdspKernelContext& ctx)
{
    const auto byteOffset = node.paramByteOffsets[static_cast<size_t> (autoEvent.localParamIndex)];
    std::memcpy (static_cast<uint8_t*> (ctx.params) + byteOffset, &autoEvent.value, sizeof (autoEvent.value));

    if (parameterBank.isParameter (autoEvent.globalParamSlot))
        std::memcpy (parameterBank.getParameterData (autoEvent.globalParamSlot), &autoEvent.value, sizeof (autoEvent.value));
}

//==============================================================================

void YdspAudioGraph::snapshotAutomationParams (Node& node, const YdspKernelContext& ctx)
{
    node.automationParamSnapshot.clear();

    // Rewind a stepped control once per voice, not once per step.
    uint64 captured = 0;
    for (const auto& autoEvent : node.pendingAutomation)
    {
        if (static_cast<unsigned> (autoEvent.localParamIndex) < 64)
        {
            const auto bit = uint64 (1) << autoEvent.localParamIndex;
            if ((captured & bit) != 0)
                continue;
            captured |= bit;
        }

        const auto byteOffset = node.paramByteOffsets[static_cast<size_t> (autoEvent.localParamIndex)];
        float value = 0.0f;
        std::memcpy (&value, static_cast<const uint8_t*> (ctx.params) + byteOffset, sizeof (value));
        node.automationParamSnapshot.emplace_back (byteOffset, value);
    }
}

void YdspAudioGraph::restoreAutomationParams (Node& node, const YdspKernelContext& ctx)
{
    for (const auto& [byteOffset, value] : node.automationParamSnapshot)
        std::memcpy (static_cast<uint8_t*> (ctx.params) + byteOffset, &value, sizeof (value));
}

//==============================================================================

void YdspAudioGraph::invokeEventHandler (Node& node, const Node::PendingHandlerCall& call, const YdspKernelContext& ctx)
{
    const auto shapeIndex = eventShapeIndex (call.shape);

    const auto binding = std::find_if (node.eventInputs.begin(), node.eventInputs.end(), [&] (const Node::EventInputBinding& b)
    {
        return b.eventInputSlot == call.eventInputIndex;
    });

    // A call is only queued for a handler that exists
    if (shapeIndex < 0 || binding == node.eventInputs.end() || ! binding->handlers[static_cast<size_t> (shapeIndex)].isValid())
    {
        jassertfalse;
        return;
    }

    YdspEventContext eventCtx;
    eventCtx.state = static_cast<float*> (ctx.state);
    eventCtx.stateArrays = eventCtx.state + node.stateScalarSize / sizeof (float);
    eventCtx.params = static_cast<float*> (ctx.params);
    eventCtx.sampleRate = static_cast<float> (sampleRate * node.rateMultiplier / node.rateDivider);
    eventCtx.transport = ctx.transport;
    eventCtx.samples = ctx.samples;
    eventCtx.sampleCount = ctx.sampleCount;
    eventCtx.voiceIndex = ctx.voiceIndex;
    eventCtx.transport.sampleOffset += call.sampleOffset;
    eventCtx.pitch = call.payload.pitch;
    eventCtx.velocity = call.payload.velocity;
    eventCtx.pressure = call.payload.pressure;
    eventCtx.slide = call.payload.slide;
    eventCtx.bend = call.payload.bend;
    eventCtx.value = call.payload.value;
    eventCtx.index = call.payload.index;
    eventCtx.flags = call.payload.flags;
    eventCtx.channel = call.payload.channel;
    eventCtx.sampleOffset = call.sampleOffset;
    eventCtx.outputEvents = &node.outputEventQueue;
    eventCtx.traceQueue = ctx.traceQueue;

    binding->handlers[static_cast<size_t> (shapeIndex)](&eventCtx);
}

//==============================================================================

void YdspAudioGraph::silenceVoice (Node& node, YdspKernelContext& ctx)
{
    std::memset (ctx.state, 0, node.stateSize);

    if (! node.rateConverters.empty())
        node.rateConverters[static_cast<size_t> (ctx.voiceIndex)].clearHistory();

    if (node.initKernel.isValid())
    {
        const ScopedValueSetter rate (ctx.sampleRate, static_cast<float> (sampleRate * node.rateMultiplier / node.rateDivider));
        node.initKernel (&ctx);
    }
}

//==============================================================================

void YdspAudioGraph::runVoiceBatchChunk (Node& node, YdspKernelContext& ctx, const int* voices, size_t count, int blockSize)
{
    jassert (node.batchKernel.isValid());
    jassert (count > 0 && count <= static_cast<size_t> (node.batchVoiceWidth));
    jassert (node.batchVoiceWidth <= 8);

    const auto width = static_cast<size_t> (node.batchVoiceWidth);
    const auto floats = static_cast<size_t> (node.batchFloat32Scalars);
    const auto ints = static_cast<size_t> (node.batchInt32Scalars);
    uint8_t* voicePtrs[8];
    auto* dstF32 = reinterpret_cast<float*> (node.batchState.data());
    auto* mask = dstF32 + floats * width;
    auto* dstI32 = reinterpret_cast<int32*> (node.batchState.data() + node.batchInt32ArrayOffset);
    auto* voiceIndices = dstI32 + ints * width;

    for (size_t lane = 0; lane < count; ++lane)
    {
        voiceIndices[lane] = voices[lane];
        voicePtrs[lane] = state.data() + node.stateOffset + static_cast<size_t> (voices[lane]) * node.stateSize;
        mask[lane] = 1.0f;
    }

    for (size_t lane = count; lane < width; ++lane)
    {
        voiceIndices[lane] = voices[0];
        voicePtrs[lane] = voicePtrs[0];
        mask[lane] = 0.0f;
    }

    const auto i32ByteOffset = floats * sizeof (float);
    const auto gather = [&] (auto lanes)
    {
        for (size_t slot = 0; slot < floats; ++slot)
            for (size_t lane = 0; lane < lanes; ++lane)
                dstF32[slot * lanes + lane] = reinterpret_cast<const float*> (voicePtrs[lane])[slot];

        for (size_t slot = 0; slot < ints; ++slot)
            for (size_t lane = 0; lane < lanes; ++lane)
                dstI32[slot * lanes + lane] = reinterpret_cast<const int32_t*> (voicePtrs[lane] + i32ByteOffset)[slot];
    };

    if (width == 4)
        gather (std::integral_constant<size_t, 4> {});
    else if (width == 8)
        gather (std::integral_constant<size_t, 8> {});
    else
        gather (width);

    YdspKernelContext batchCtx = ctx;
    batchCtx.numSamples = blockSize;
    batchCtx.inputs = node.runtimeInputs.data();
    batchCtx.outputs = node.hasAccumulatedThisBlock ? node.batchOutputPtrs.data() : node.runtimeOutputs.data();
    batchCtx.state = node.batchState.data();
    batchCtx.stateArrays = node.batchState.data();

    if (node.automationOrder.empty())
        node.batchKernel (&batchCtx);
    else
        runAutomationSpans (node, batchCtx, blockSize, batchCtx.outputs);

    if (! node.hasAccumulatedThisBlock)
    {
        node.hasAccumulatedThisBlock = true;
    }
    else
    {
        for (int ch = 0; ch < node.numOutputs; ++ch)
            detail::accumulateStream (node.runtimeOutputs[static_cast<size_t> (ch)],
                              node.batchOutputPtrs[static_cast<size_t> (ch)],
                              YdspValueType::float32Type,
                              blockSize);
    }

    for (size_t lane = 0; lane < count; ++lane)
    {
        auto* vF32 = reinterpret_cast<float*> (voicePtrs[lane]);

        for (size_t slot = 0; slot < floats; ++slot)
            vF32[slot] = dstF32[slot * width + lane];

        auto* vI32 = reinterpret_cast<int32_t*> (voicePtrs[lane] + i32ByteOffset);

        for (size_t slot = 0; slot < ints; ++slot)
            vI32[slot] = dstI32[slot * width + lane];
    }
}

void YdspAudioGraph::runAutomationSpans (Node& node, YdspKernelContext& ctx, int blockSize, void* const* batchOutputs)
{
    int start = 0;
    for (const auto index : node.automationOrder)
    {
        const auto& step = node.pendingAutomation[index];
        if (step.sampleOffset > start)
            runKernelSubBlock (node, ctx, start, step.sampleOffset - start, node.voiceCount > 1, batchOutputs);
        applyAutomation (node, step, ctx);
        start = step.sampleOffset;
    }
    if (start < blockSize)
        runKernelSubBlock (node, ctx, start, blockSize - start, node.voiceCount > 1, batchOutputs);
}

void YdspAudioGraph::processNodeWithSplits (Node& node, YdspKernelContext& ctx, int blockSize)
{
    const bool polyphonic = node.voiceCount > 1;
    node.hasAccumulatedThisBlock = false;

    const bool rewindAutomation = polyphonic && ! node.pendingAutomation.empty();
    if (rewindAutomation)
        snapshotAutomationParams (node, ctx);

    if (polyphonic
        && transportChanges.empty()
        && node.batchKernel.isValid()
        && node.voiceMeters.empty()
        && node.batchVoiceWidth >= 4
        && node.accumulatesToRuntimeOutputs
        && node.pendingAllSoundOffOffsets.empty()
        && (! rewindAutomation || node.batchAutomation))
    {
        // A full list is already in slot order. Only activity or a handler can change it.
        if (node.activeBatchableVoices.size() != static_cast<size_t> (node.voiceCount)
            || (node.isEventDriven && (node.hasQueuedVoiceCalls || node.activityByteOffset >= 0)))
        {
            node.activeBatchableVoices.clear();
            for (int v = 0; v < node.voiceCount; ++v)
            {
                const bool awake = ! node.isEventDriven || ! voiceIsIdle (node, v);
                if (! node.isEventDriven || ! node.hasQueuedVoiceCalls || node.voicePendingCalls[static_cast<size_t> (v)].empty())
                {
                    if (awake)
                        node.activeBatchableVoices.push_back (v);
                }
                else
                {
                    if (rewindAutomation)
                        restoreAutomationParams (node, ctx);
                    runNodeVoice (node, ctx, v, blockSize, awake);
                }
            }
        }

        const size_t numBatchable = node.activeBatchableVoices.size();
        const size_t batchWidth = static_cast<size_t> (node.batchVoiceWidth);
        size_t cursor = 0;

        while (numBatchable - cursor >= 3)
        {
            if (rewindAutomation)
                restoreAutomationParams (node, ctx);
            const size_t chunkCount = std::min (batchWidth, numBatchable - cursor);
            runVoiceBatchChunk (node, ctx, node.activeBatchableVoices.data() + cursor, chunkCount, blockSize);
            cursor += chunkCount;
        }

        for (; cursor < numBatchable; ++cursor)
        {
            if (rewindAutomation)
                restoreAutomationParams (node, ctx);
            runNodeVoice (node, ctx, node.activeBatchableVoices[cursor], blockSize, true);
        }

        if (! node.hasAccumulatedThisBlock)
        {
            for (const auto index : node.automationOrder)
                applyAutomation (node, node.pendingAutomation[index], ctx);

            for (int ch = 0; ch < node.numOutputs; ++ch)
            {
                auto* dst = static_cast<float*> (node.runtimeOutputs[static_cast<size_t> (ch)]);
                std::fill (dst, dst + blockSize, 0.0f);
            }
        }

        return;
    }

    for (int v = 0; v < node.voiceCount; ++v)
    {
        const bool awake = ! node.isEventDriven || ! voiceIsIdle (node, v);
        // Voice zero publishes the timeline even when the whole bank sleeps.
        if (! awake && polyphonic && (! rewindAutomation || v > 0)
            && node.pendingAllSoundOffOffsets.empty()
            && (! node.hasQueuedVoiceCalls || node.voicePendingCalls[static_cast<size_t> (v)].empty()))
            continue;

        if (rewindAutomation && v > 0)
            restoreAutomationParams (node, ctx);

        runNodeVoice (node, ctx, v, blockSize, awake);
    }

    detail::finishVoiceMeters (node, parameterBank.getMeterData());

    if (polyphonic && node.accumulatesToRuntimeOutputs && ! node.hasAccumulatedThisBlock)
    {
        for (int ch = 0; ch < node.numOutputs; ++ch)
        {
            auto* dst = static_cast<float*> (node.runtimeOutputs[static_cast<size_t> (ch)]);
            std::fill (dst, dst + blockSize, 0.0f);
        }
    }
}

//==============================================================================

void YdspAudioGraph::runNodeVoice (Node& node, YdspKernelContext& ctx, int voice, int blockSize, bool awake, bool clearIdlePolyScratch)
{
    const bool polyphonic = node.voiceCount > 1;

    const auto& calls = node.voicePendingCalls[static_cast<size_t> (voice)];
    const bool hasCalls = node.hasQueuedVoiceCalls && ! calls.empty();

    if (! awake
        && ! hasCalls
        && node.pendingAllSoundOffOffsets.empty()
        && node.pendingAutomation.empty())
    {
        if (! polyphonic || clearIdlePolyScratch)
            clearVoiceSpan (node, 0, blockSize, polyphonic);

        return;
    }

    // Keep the packed kernel layout and leave unannotated slots shared as before.
    for (const auto& meter : node.voiceMeters)
        std::memset (static_cast<uint8*> (ctx.paramOut) + meter.offset, 0, static_cast<size_t> (elementSizeBytes (meter.type)));

    if (polyphonic && ! node.overwritesOutputs)
        clearVoiceSpan (node, 0, blockSize, true);

    ctx.voiceIndex = voice;
    ctx.state = state.data() + node.stateOffset + static_cast<size_t> (voice) * node.stateSize;
    ctx.stateArrays = static_cast<char*> (ctx.state) + node.stateScalarSize;
    ctx.transforms = &node;

    const bool simpleTimeline = transportChanges.empty() && node.pendingAllSoundOffOffsets.empty();
    const bool initialCall = hasCalls && calls.size() == 1 && calls.front().sampleOffset == 0 && node.automationOrder.empty();

    bool direct = false;
    if (awake && simpleTimeline && (! hasCalls || initialCall))
    {
        if (initialCall)
            invokeEventHandler (node, calls.front(), ctx);

        if (! node.automationOrder.empty())
        {
            runAutomationSpans (node, ctx, blockSize, nullptr);
        }
        else if (! node.rateConverters.empty())
        {
            runKernelSubBlock (node, ctx, 0, blockSize, polyphonic);
        }
        else
        {
            direct = ! polyphonic || (node.overwritesOutputs && ! node.hasIntraGroupOutputs
                                      && node.accumulatesToRuntimeOutputs && ! node.hasAccumulatedThisBlock);
            if (! direct)
                std::copy (node.voiceScratchPtrs.begin(), node.voiceScratchPtrs.end(), node.subBlockOutputs.begin());

            ctx.numSamples = blockSize;
            ctx.inputs = node.runtimeInputs.data();
            ctx.outputs = direct ? node.runtimeOutputs.data() : node.subBlockOutputs.data();
            node.kernel (&ctx);
        }
    }
    else if (! runVoiceWithEvents (node, ctx, blockSize, awake))
    {
        return;
    }

    detail::collectVoiceMeters (node, ctx);

    if (! polyphonic || ! node.accumulatesToRuntimeOutputs)
        return;

    if (! direct)
    {
        for (int ch = 0; ch < node.numOutputs; ++ch)
        {
            const auto index = static_cast<size_t> (ch);
            if (node.hasAccumulatedThisBlock)
                detail::accumulateStream (node.runtimeOutputs[index], node.voiceScratchPtrs[index], YdspValueType::float32Type, blockSize);
            else
                std::memcpy (node.runtimeOutputs[index], node.voiceScratchPtrs[index], static_cast<size_t> (blockSize) * sizeof (float));
        }
    }
    node.hasAccumulatedThisBlock = true;
}

bool YdspAudioGraph::runVoiceWithEvents (Node& node, YdspKernelContext& ctx, int blockSize, bool awake)
{
    const bool polyphonic = node.voiceCount > 1;
    const bool preClearedPolyScratch = polyphonic && ! node.overwritesOutputs;
    const auto& calls = node.voicePendingCalls[static_cast<size_t> (ctx.voiceIndex)];
    auto& callOrder = node.pendingCallOrder;
    detail::orderBySampleOffset (calls, callOrder);
    bool rendered = false;

    std::optional<ScopedValueSetter<YdspKernelTransport>> restoreTransport;
    if (! transportChanges.empty())
        restoreTransport.emplace (ctx.transport, ctx.transport);

    size_t transportCursor = 0;
    int prevOffset = 0;
    size_t automationCursor = 0;
    size_t allSoundOffCursor = 0;
    size_t callCursor = 0;
    while (transportCursor < transportChanges.size()
           || automationCursor < node.automationOrder.size()
           || allSoundOffCursor < node.pendingAllSoundOffOffsets.size()
           || callCursor < callOrder.size())
    {
        int p = blockSize;
        if (transportCursor < transportChanges.size())
            p = transportChanges[transportCursor].sampleOffset;
        if (automationCursor < node.automationOrder.size())
            p = std::min (p, node.pendingAutomation[node.automationOrder[automationCursor]].sampleOffset);
        if (allSoundOffCursor < node.pendingAllSoundOffOffsets.size())
            p = std::min (p, node.pendingAllSoundOffOffsets[allSoundOffCursor]);
        if (callCursor < callOrder.size())
            p = std::min (p, calls[callOrder[callCursor]].sampleOffset);

        if (p > prevOffset)
        {
            if (awake)
            {
                runKernelSubBlock (node, ctx, prevOffset, p - prevOffset, polyphonic);
                rendered = true;
            }
            else if (! preClearedPolyScratch)
            {
                clearVoiceSpan (node, prevOffset, p - prevOffset, polyphonic);
            }
        }

        // Split kernels and handlers add their block-relative offset to this origin.
        if (transportCursor < transportChanges.size() && transportChanges[transportCursor].sampleOffset == p)
            ctx.transport = detail::captureTransport (transportChanges[transportCursor++].position, -p, sampleRate);

        while (automationCursor < node.automationOrder.size()
               && node.pendingAutomation[node.automationOrder[automationCursor]].sampleOffset == p)
            applyAutomation (node, node.pendingAutomation[node.automationOrder[automationCursor++]], ctx);

        while (allSoundOffCursor < node.pendingAllSoundOffOffsets.size()
               && node.pendingAllSoundOffOffsets[allSoundOffCursor] == p)
        {
            const ScopedValueSetter splitOffset (ctx.transport.sampleOffset, ctx.transport.sampleOffset + p);
            silenceVoice (node, ctx);
            ++allSoundOffCursor;
        }

        while (callCursor < callOrder.size() && calls[callOrder[callCursor]].sampleOffset == p)
            invokeEventHandler (node, calls[callOrder[callCursor++]], ctx);

        if (! awake)
            awake = ! voiceIsIdle (node, ctx.voiceIndex);

        prevOffset = p;
    }

    if (prevOffset < blockSize)
    {
        if (awake)
        {
            runKernelSubBlock (node, ctx, prevOffset, blockSize - prevOffset, polyphonic);
            rendered = true;
        }
        else if (! preClearedPolyScratch)
        {
            clearVoiceSpan (node, prevOffset, blockSize - prevOffset, polyphonic);
        }
    }

    return rendered;
}

} // namespace yup
