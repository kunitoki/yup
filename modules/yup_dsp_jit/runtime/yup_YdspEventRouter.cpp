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

YdspEventPayload payloadFromNote (const yup::MPENote& note)
{
    YdspEventPayload payload;
    payload.pitch = static_cast<float> (note.initialNote);
    payload.velocity = note.noteOnVelocity.asUnsignedFloat();
    payload.pressure = note.pressure.asUnsignedFloat();
    payload.slide = note.timbre.asUnsignedFloat();
    payload.bend = static_cast<float> (note.totalPitchbendInSemitones);
    payload.channel = note.midiChannel - 1;
    payload.index = note.noteID;

    return payload;
}

static YdspEventPayload stolenNoteOff (const YdspVoiceGroup::Voice& voice) noexcept
{
    YdspEventPayload payload;
    payload.pitch = voice.currentPitch;
    payload.index = voice.noteId.publicId();
    payload.channel = voice.channel;
    return payload;
}

//==============================================================================

YdspEventRouter::YdspEventRouter (std::vector<Node>& nodesToUse, std::vector<VoiceGroup>& voiceGroupsToUse, std::atomic<uint64_t>& droppedEventCountToUse) noexcept
    : nodes (nodesToUse)
    , voiceGroups (voiceGroupsToUse)
    , droppedEventCount (droppedEventCountToUse)
{
}

YdspEventRouter::~YdspEventRouter()
{
    for (size_t i = 0; i < mpeInstruments.size(); ++i)
        mpeInstruments[i]->removeListener (&eventIngests[i]);
}

//==============================================================================

void YdspEventRouter::setEventInputs (const std::vector<String>& names)
{
    eventInputNames = names;
    graphInputRouting.assign (names.size(), {});
}

void YdspEventRouter::addGraphInputRoute (int eventInput, const Node::RoutedEventEdge& route)
{
    graphInputRouting[static_cast<size_t> (eventInput)].push_back (route);
}

void YdspEventRouter::setZoneLayout (const MPEZoneLayout& layout)
{
    ensureEventInputs();

    for (auto& instrument : mpeInstruments)
        instrument->setZoneLayout (layout);

    setExpressionTrackingMode (MPEInstrument::lastNotePlayedOnChannel);
}

void YdspEventRouter::setLegacyMode (int pitchbendRangeSemitones)
{
    ensureEventInputs();

    for (auto& instrument : mpeInstruments)
    {
        instrument->enableLegacyMode (pitchbendRangeSemitones);
        instrument->setLegacyModePitchbendRange (pitchbendRangeSemitones);
    }

    setExpressionTrackingMode (MPEInstrument::allNotesOnChannel);
}

void YdspEventRouter::releaseAllNotes()
{
    for (auto& instrument : mpeInstruments)
        instrument->releaseAllNotes();
}

void YdspEventRouter::ingestNote (const YdspNoteEvent& event, int sampleOffset)
{
    YdspEventPayload payload;
    payload.pitch = event.pitch;
    payload.velocity = event.velocity;
    payload.bend = event.bendSemitones;
    payload.pressure = event.pressure;
    payload.slide = event.slide;
    payload.channel = event.channel;
    payload.index = event.noteId;
    routeEvent (event.shape, { NoteKey::Origin::host, event.eventInputIndex, event.noteId }, payload, sampleOffset, event.eventInputIndex);
}

// The four consecutive slots are addressed as int32 by packet handlers.
static YdspEventPayload packetPayload (const std::array<uint32_t, 4>& words, int size = 0) noexcept
{
    YdspEventPayload payload;
    payload.pitch = std::bit_cast<float> (words[0]);
    payload.velocity = std::bit_cast<float> (words[1]);
    payload.pressure = std::bit_cast<float> (words[2]);
    payload.slide = std::bit_cast<float> (words[3]);
    payload.index = size;
    return payload;
}

void YdspEventRouter::ingestSysEx (const uint8* bytes, int size, int eventInputIndex, int sampleOffset)
{
    if (size < 2 || size > 18 || bytes[size - 1] != 0xf7
        || std::any_of (bytes + 1, bytes + size - 1, [] (uint8 byte) { return byte >= 0x80; }))
    {
        droppedEventCount.fetch_add (1, std::memory_order_relaxed);
        return;
    }

    std::array<uint32_t, 4> words {};
    for (int i = 0; i < size - 2; ++i)
        words[static_cast<size_t> (i / 4)] |= static_cast<uint32_t> (bytes[i + 1]) << (24 - 8 * (i % 4));

    routeEvent (YdspEventShape::sysEx, {}, packetPayload (words, size - 2), sampleOffset, eventInputIndex);
}

static void clearUnusedWords (YdspUmpEvent& event) noexcept
{
    std::fill (event.words.data() + event.numWords(), event.words.data() + event.words.size(), 0u);
}

void YdspEventRouter::ingestUmp (YdspUmpEvent event)
{
    clearUnusedWords (event);
    routeEvent (YdspEventShape::ump, {}, packetPayload (event.words), event.sampleOffset, event.eventIndex);
}

void YdspEventRouter::ingest (const MidiMessage& message, int eventInputIndex, int sampleOffset)
{
    currentSampleOffset = sampleOffset;
    mpeInstruments[static_cast<size_t> (eventInputIndex)]->processNextMidiEvent (message);
    ingestChannelMessage (message, eventInputIndex);
}

//==============================================================================

inline bool YdspEventRouter::handlesShape (const Node& node, int eventInputIndex, YdspEventShape shape) noexcept
{
    const auto index = eventShapeIndex (shape);

    if (index < 0)
        return false;

    for (const auto& binding : node.eventInputs)
        if (binding.eventInputSlot == eventInputIndex)
            return binding.handlers[static_cast<size_t> (index)].isValid();

    return false;
}

inline bool YdspEventRouter::subscribesTo (const Node& node, int eventInputIndex) noexcept
{
    for (const auto& binding : node.eventInputs)
        if (binding.eventInputSlot == eventInputIndex)
            return true;

    return false;
}

void YdspEventRouter::setExpressionTrackingMode (yup::MPEInstrument::TrackingMode mode)
{
    expressionTrackingMode = mode;

    for (auto& instrument : mpeInstruments)
    {
        instrument->setPitchbendTrackingMode (mode);
        instrument->setPressureTrackingMode (mode);
        instrument->setTimbreTrackingMode (mode);
    }
}

void YdspEventRouter::ensureEventInputs()
{
    const auto count = eventInputNames.size();

    if (mpeInstruments.size() == count)
        return;

    mpeInstruments.clear();
    eventIngests.clear();

    mpeInstruments.reserve (count);
    eventIngests.reserve (count);

    for (size_t i = 0; i < count; ++i)
    {
        eventIngests.emplace_back (*this, static_cast<int> (i));
        mpeInstruments.emplace_back (std::make_unique<yup::MPEInstrument>());
        auto& instrument = *mpeInstruments.back();

        instrument.addListener (&eventIngests.back());
        instrument.reserveNotes (maxTrackedNotes);

        instrument.enableLegacyMode();
        instrument.setPitchbendTrackingMode (expressionTrackingMode);
        instrument.setPressureTrackingMode (expressionTrackingMode);
        instrument.setTimbreTrackingMode (expressionTrackingMode);
    }
}

void YdspEventRouter::EventIngest::noteAdded (yup::MPENote note)
{
    owner.routeEvent (YdspEventShape::noteOn, { NoteKey::Origin::midi, eventInputIndex, note.noteID }, payloadFromNote (note), owner.currentSampleOffset, eventInputIndex);
}

void YdspEventRouter::EventIngest::noteReleased (yup::MPENote note)
{
    auto payload = payloadFromNote (note);
    payload.velocity = note.noteOffVelocity.asUnsignedFloat();

    owner.routeEvent (YdspEventShape::noteOff, { NoteKey::Origin::midi, eventInputIndex, note.noteID }, payload, owner.currentSampleOffset, eventInputIndex);
}

void YdspEventRouter::EventIngest::notePitchbendChanged (yup::MPENote note)
{
    owner.routeEvent (YdspEventShape::pitchBend, { NoteKey::Origin::midi, eventInputIndex, note.noteID }, payloadFromNote (note), owner.currentSampleOffset, eventInputIndex);
}

void YdspEventRouter::EventIngest::notePressureChanged (yup::MPENote note)
{
    owner.routeEvent (YdspEventShape::pressure, { NoteKey::Origin::midi, eventInputIndex, note.noteID }, payloadFromNote (note), owner.currentSampleOffset, eventInputIndex);
}

void YdspEventRouter::EventIngest::noteTimbreChanged (yup::MPENote note)
{
    owner.routeEvent (YdspEventShape::slide, { NoteKey::Origin::midi, eventInputIndex, note.noteID }, payloadFromNote (note), owner.currentSampleOffset, eventInputIndex);
}

void YdspEventRouter::ingestChannelMessage (const yup::MidiMessage& message, int eventInputIndex)
{
    if (message.isProgramChange())
    {
        YdspEventPayload payload;
        payload.index = message.getProgramChangeNumber();
        payload.channel = message.getChannel() - 1;

        routeEvent (YdspEventShape::programChange, {}, payload, currentSampleOffset, eventInputIndex);
        return;
    }

    if (message.isAftertouch())
    {
        auto& instrument = *mpeInstruments[static_cast<size_t> (eventInputIndex)];

        if (instrument.isLegacyModeEnabled())
            instrument.polyAftertouch (message.getChannel(), message.getNoteNumber(), yup::MPEValue::from7BitInt (message.getAfterTouchValue()));

        return;
    }

    if (! message.isController())
        return;

    if (message.getControllerNumber() == 120)
        scheduleAllSoundOff (eventInputIndex);

    YdspEventPayload payload;
    payload.index = message.getControllerNumber();
    payload.value = static_cast<float> (message.getControllerValue()) / 127.0f;
    payload.channel = message.getChannel() - 1;

    routeEvent (YdspEventShape::controlChange, {}, payload, currentSampleOffset, eventInputIndex);
}

void YdspEventRouter::scheduleAllSoundOff (int eventInputIndex)
{
    for (const auto& route : singleEventRoutes[static_cast<size_t> (eventInputIndex)])
    {
        if (route.dstNode < 0)
            continue;

        auto& node = nodes[static_cast<size_t> (route.dstNode)];

        if (! node.isEventDriven || ! subscribesTo (node, route.dstEventInputIndex))
            continue;

        auto& group = voiceGroups[static_cast<size_t> (node.groupIndex)];

        if (node.pendingAllSoundOffOffsets.size() < node.pendingAllSoundOffOffsets.capacity())
        {
            node.pendingAllSoundOffOffsets.push_back (currentSampleOffset);
            group.releaseAllNotes();
        }
        else
        {
            droppedEventCount.fetch_add (1, std::memory_order_relaxed);
        }

        cancelPendingCalls (node);
    }

    for (const auto& bucket : groupEventBuckets[static_cast<size_t> (eventInputIndex)])
    {
        auto& group = voiceGroups[static_cast<size_t> (bucket.groupIndex)];
        bool accepted = true;

        for (const int member : group.members)
        {
            auto& node = nodes[static_cast<size_t> (member)];

            if (node.pendingAllSoundOffOffsets.size() >= node.pendingAllSoundOffOffsets.capacity())
            {
                accepted = false;
                break;
            }
        }

        if (! accepted)
        {
            droppedEventCount.fetch_add (1, std::memory_order_relaxed);
            continue;
        }

        group.releaseAllNotes();

        for (const int member : group.members)
        {
            auto& node = nodes[static_cast<size_t> (member)];
            node.pendingAllSoundOffOffsets.push_back (currentSampleOffset);

            cancelPendingCalls (node);
        }
    }

    mpeInstruments[static_cast<size_t> (eventInputIndex)]->releaseAllNotes();
}

void YdspEventRouter::cancelPendingCalls (Node& node)
{
    for (auto& calls : node.voicePendingCalls)
    {
        calls.erase (std::remove_if (calls.begin(),
                                     calls.end(),
                                     [this] (const Node::PendingHandlerCall& call)
        {
            return call.sampleOffset >= currentSampleOffset;
        }),
                     calls.end());
    }
}

void YdspEventRouter::routeEvent (YdspEventShape shape, NoteKey noteId, const YdspEventPayload& payload, int sampleOffset, int eventInputIndex)
{
    for (const auto& route : singleEventRoutes[static_cast<size_t> (eventInputIndex)])
    {
        if (route.dstNode < 0)
            continue;

        auto& node = nodes[static_cast<size_t> (route.dstNode)];

        if (! node.isEventDriven)
            continue;

        dispatchEventToNode (node, shape, noteId, payload, sampleOffset, route.dstEventInputIndex);
    }

    for (const auto& bucket : groupEventBuckets[static_cast<size_t> (eventInputIndex)])
    {
        if (bucket.targets.empty())
            continue;

        dispatchEventToGroup (bucket, voiceGroups[static_cast<size_t> (bucket.groupIndex)], shape, noteId, payload, sampleOffset, eventInputIndex);
    }
}

void YdspEventRouter::buildEventRouteBuckets()
{
    groupEventBuckets.assign (eventInputNames.size(), {});
    singleEventRoutes.assign (eventInputNames.size(), {});

    for (size_t i = 0; i < eventInputNames.size(); ++i)
    {
        auto& groups = groupEventBuckets[i];
        auto& singles = singleEventRoutes[i];

        for (const auto& route : graphInputRouting[i])
        {
            if (route.dstNode < 0)
                continue;

            const auto& node = nodes[static_cast<size_t> (route.dstNode)];
            const auto& group = voiceGroups[static_cast<size_t> (node.groupIndex)];

            if (group.members.size() <= 1 || group.voiceCount <= 1)
            {
                singles.push_back (route);
                continue;
            }

            int bucketIndex = -1;

            for (size_t b = 0; b < groups.size(); ++b)
            {
                if (groups[b].groupIndex == node.groupIndex)
                {
                    bucketIndex = static_cast<int> (b);
                    break;
                }
            }

            if (bucketIndex < 0)
            {
                groups.emplace_back();
                groups.back().groupIndex = node.groupIndex;
                bucketIndex = static_cast<int> (groups.size()) - 1;
            }

            groups[static_cast<size_t> (bucketIndex)].targets.push_back ({ route.dstNode, route.dstEventInputIndex });
        }
    }
}

void YdspEventRouter::dispatchEventToGroup (const GroupEventBucket& bucket, VoiceGroup& group, YdspEventShape shape, NoteKey noteId, const YdspEventPayload& payload, int sampleOffset, int origin)
{
    const auto pushToTargets = [&] (const GroupEventBucket& destination, int voice, YdspEventShape shape, const YdspEventPayload& p)
    {
        for (const auto& target : destination.targets)
        {
            auto& node = nodes[static_cast<size_t> (target.nodeIndex)];
            pushPendingCall (node, voice, sampleOffset, shape, p, target.localSlot);
        }
    };

    switch (shape)
    {
        case YdspEventShape::noteOn:
        {
            const auto voice = group.chooseVoice (noteId, origin);

            if (voice < 0)
                break;

            if (group.isVoiceHeld (voice))
            {
                const auto& previous = group.getVoice (voice);
                const auto* destination = &bucket;
                if (previous.eventInputIndex != origin && static_cast<size_t> (previous.eventInputIndex) < groupEventBuckets.size())
                    for (const auto& candidate : groupEventBuckets[static_cast<size_t> (previous.eventInputIndex)])
                        if (candidate.groupIndex == bucket.groupIndex)
                            destination = &candidate;

                pushToTargets (*destination, voice, YdspEventShape::noteOff, stolenNoteOff (previous));
            }

            group.holdVoice (voice, noteId, payload.pitch, origin, payload.channel);
            pushToTargets (bucket, voice, YdspEventShape::noteOn, payload);
            break;
        }

        case YdspEventShape::noteOff:
        {
            const auto voice = group.findVoice (noteId, origin);

            if (voice < 0)
                break;

            group.releaseVoice (voice);
            pushToTargets (bucket, voice, YdspEventShape::noteOff, payload);
            break;
        }

        case YdspEventShape::pitchBend:
        case YdspEventShape::pressure:
        case YdspEventShape::slide:
        {
            const auto voice = group.findVoice (noteId, origin);

            if (voice < 0)
            {
                droppedEventCount.fetch_add (1, std::memory_order_relaxed);
                break;
            }

            pushToTargets (bucket, voice, shape, payload);
            break;
        }

        case YdspEventShape::controlChange:
        case YdspEventShape::programChange:
        case YdspEventShape::sysEx:
        case YdspEventShape::ump:
            for (int v = 0; v < group.voiceCount; ++v)
                pushToTargets (bucket, v, shape, payload);
            break;

        case YdspEventShape::midi:
            break;
    }
}

void YdspEventRouter::dispatchEventToNode (Node& node, YdspEventShape shape, NoteKey noteId, const YdspEventPayload& payload, int sampleOffset, int eventInputIndex)
{
    jassert (node.groupIndex >= 0);
    auto& group = voiceGroups[static_cast<size_t> (node.groupIndex)];
    jassert (group.voiceCount == node.voiceCount);

    if (node.isMidiOnly)
    {
        pushPendingCall (node, 0, sampleOffset, shape, payload, eventInputIndex);
        return;
    }

    switch (shape)
    {
        case YdspEventShape::noteOn:
            if (group.voiceMode == YdspVoiceMode::mono)
                resolveMonoNoteOn (node, group, noteId, payload, sampleOffset, eventInputIndex);
            else
                resolveNoteOn (node, group, noteId, payload, sampleOffset, eventInputIndex);
            break;

        case YdspEventShape::noteOff:
            if (group.voiceMode == YdspVoiceMode::mono)
                resolveMonoNoteOff (node, group, noteId, payload, sampleOffset, eventInputIndex);
            else
                resolveNoteOff (node, group, noteId, payload, sampleOffset, eventInputIndex);
            break;

        case YdspEventShape::pitchBend:
        case YdspEventShape::pressure:
        case YdspEventShape::slide:
        {
            if (! handlesShape (node, eventInputIndex, shape))
                break;

            const auto voice = group.findVoice (noteId, eventInputIndex);

            if (voice < 0)
            {
                droppedEventCount.fetch_add (1, std::memory_order_relaxed);
                break;
            }

            pushPendingCall (node, voice, sampleOffset, shape, payload, eventInputIndex);
            break;
        }

        case YdspEventShape::controlChange:
        case YdspEventShape::programChange:
        case YdspEventShape::sysEx:
        case YdspEventShape::ump:
            for (int v = 0; v < node.voiceCount; ++v)
                pushPendingCall (node, v, sampleOffset, shape, payload, eventInputIndex);
            break;

        case YdspEventShape::midi:
            break;
    }
}

template <typename Event>
void orderBySampleOffset (const std::vector<Event>& events, std::vector<size_t>& order)
{
    order.resize (events.size());
    bool ordered = true;
    for (size_t i = 0; i < events.size(); ++i)
    {
        order[i] = i;
        if (i != 0 && events[i].sampleOffset < events[i - 1].sampleOffset)
            ordered = false;
    }

    if (! ordered)
        std::sort (order.begin(), order.end(), [&events] (size_t a, size_t b)
        {
            const auto left = events[a].sampleOffset;
            const auto right = events[b].sampleOffset;
            return left != right ? left < right : a < b;
        });
}

void YdspEventRouter::routeOutputEvents (Node& node, int srcNodeIndex, int blockSize, yup::MidiBuffer* midiOut)
{
    auto& pending = node.carryQueue;
    auto& queue = node.outputEventQueue;

    // Already routed latency tails precede any sends originating in this block.
    std::erase_if (pending, [&] (const auto& event)
    {
        if (event.endpointIndex >= 0 || event.sampleOffset >= blockSize)
            return false;
        deliverResolvedEvent (event.dstNode, event.dstEventInputIndex, srcNodeIndex, event.shapeTag, event.fields, static_cast<int> (event.sampleOffset), blockSize, midiOut);
        return true;
    });

    // Resolved tails come first, then scheduled emits in reverse due order.
    // Inserting before equal times makes pop_back() FIFO for ties.
    const auto enqueue = [&] (Node::CarriedEventEntry event)
    {
        if (pending.size() == pending.capacity())
        {
            queue.droppedCount.fetch_add (1, std::memory_order_relaxed);
            return;
        }

        const auto pos = std::partition_point (pending.begin(), pending.end(), [&] (const auto& other)
        {
            return other.endpointIndex < 0 || (event.endpointIndex >= 0 && other.sampleOffset > event.sampleOffset);
        });
        pending.insert (pos, event);
    };

    const auto route = [&] (int64_t sample, int endpoint, int64_t shape, const YdspEventContext& fields)
    {
        for (const auto& dest : node.outputRouting[static_cast<size_t> (endpoint)])
        {
            const auto offset = sample + dest.compensationSamples;
            if (offset >= blockSize)
                enqueue ({ offset, -1, dest.dstNode, dest.dstEventInputIndex, shape, fields });
            else
                deliverResolvedEvent (dest.dstNode, dest.dstEventInputIndex, srcNodeIndex, shape, fields, static_cast<int> (offset), blockSize, midiOut);
        }
    };

    const auto deliverThrough = [&] (int sample)
    {
        while (! pending.empty() && pending.back().endpointIndex >= 0 && pending.back().sampleOffset <= sample)
        {
            const auto event = pending.back();
            pending.pop_back();
            route (event.sampleOffset, event.endpointIndex, event.shapeTag, event.fields);
        }
    };

    // Voices render separately. Replay their commands on a single host timeline.
    orderBySampleOffset (queue.entries, node.pendingCallOrder);
    for (const auto index : node.pendingCallOrder)
    {
        const auto& entry = queue.entries[index];
        if (static_cast<size_t> (entry.endpointIndex) >= node.outputRouting.size())
            continue;

        deliverThrough (entry.sampleOffset);
        if (entry.shapeTag == 0)
        {
            std::erase_if (pending, [&] (const auto& event) { return event.endpointIndex == entry.endpointIndex; });
        }
        else if (const auto delay = entry.fields.sampleOffset; delay > 0)
            enqueue ({ static_cast<int64_t> (entry.sampleOffset) + delay, entry.endpointIndex, -1, -1, entry.shapeTag, entry.fields });
        else
            route (entry.sampleOffset, entry.endpointIndex, entry.shapeTag, entry.fields);
    }

    deliverThrough (blockSize - 1);
    for (auto& event : pending)
        event.sampleOffset -= blockSize;
}

static bool deliverSysEx (const std::array<uint32_t, 4>& words, int size, int offset, MidiBuffer* output)
{
    if (size < 0 || size > 16)
        return false;

    std::array<uint8, 18> bytes { 0xf0 };
    for (int i = 0; i < size; ++i)
    {
        const auto byte = static_cast<uint8> (words[static_cast<size_t> (i / 4)] >> (24 - 8 * (i % 4)));
        if (byte >= 0x80)
            return false;

        bytes[static_cast<size_t> (i + 1)] = byte;
    }

    bytes[static_cast<size_t> (size + 1)] = 0xf7;
    return output == nullptr || output->addEvent (bytes.data(), size + 2, offset);
}

static bool insertUmp (YdspUmpOutput& output, const YdspUmpEvent& packet) noexcept
{
    if (output.count == output.storage.size())
        return false;

    auto index = output.count++;
    while (index > 0 && output.storage[index - 1].sampleOffset > packet.sampleOffset)
    {
        output.storage[index] = output.storage[index - 1];
        --index;
    }

    output.storage[index] = packet;
    return true;
}

void YdspEventRouter::deliverResolvedEvent (int dstNode, int dstEventInputIndex, int srcNodeIndex, int64_t shapeTag, const YdspEventContext& fields, int sampleOffset, int blockSize, yup::MidiBuffer* midiOut)
{
    const auto shape = static_cast<YdspEventShape> (shapeTag);
    const auto offset = std::clamp (sampleOffset, 0, blockSize)
                      + (dstNode < 0 && shape != YdspEventShape::ump ? midiOutputOrigin : 0);

    YdspEventPayload payload;
    payload.pitch = fields.pitch;
    payload.velocity = fields.velocity;
    payload.pressure = fields.pressure;
    payload.slide = fields.slide;
    payload.bend = fields.bend;
    payload.value = fields.value;
    payload.index = fields.index;
    payload.flags = fields.flags;
    payload.channel = fields.channel;

    if (shape == YdspEventShape::sysEx || shape == YdspEventShape::ump)
    {
        const std::array words { std::bit_cast<uint32_t> (fields.pitch),
                                 std::bit_cast<uint32_t> (fields.velocity),
                                 std::bit_cast<uint32_t> (fields.pressure),
                                 std::bit_cast<uint32_t> (fields.slide) };
        bool delivered = true;
        if (shape == YdspEventShape::sysEx)
        {
            delivered = deliverSysEx (words, fields.index, offset, dstNode < 0 ? midiOut : nullptr);
        }
        else
        {
            YdspUmpEvent packet { dstEventInputIndex, offset, words };
            clearUnusedWords (packet);
            payload = packetPayload (packet.words);
            delivered = dstNode >= 0 || umpOut == nullptr || insertUmp (*umpOut, packet);
        }

        if (! delivered)
            nodes[static_cast<size_t> (srcNodeIndex)].outputEventQueue.droppedCount.fetch_add (1, std::memory_order_relaxed);
        else if (dstNode >= 0)
            dispatchEventToNode (nodes[static_cast<size_t> (dstNode)], shape, {}, payload, offset, dstEventInputIndex);
        return;
    }

    // Custom shapes broadcast like controller changes but never cross the MIDI boundary.
    if (static_cast<int> (shape) > numBuiltinEventShapes)
    {
        if (dstNode >= 0)
        {
            auto& node = nodes[static_cast<size_t> (dstNode)];
            for (int v = 0; v < node.voiceCount; ++v)
                pushPendingCall (node, v, offset, shape, payload, dstEventInputIndex);
        }

        return;
    }

    if (dstNode >= 0)
    {
        auto& node = nodes[static_cast<size_t> (dstNode)];

        if (! node.isEventDriven)
            return;

        switch (shape)
        {
            case YdspEventShape::noteOn:
            case YdspEventShape::noteOff:
            {
                NoteKey key { NoteKey::Origin::emitted, srcNodeIndex, payload.index };
                if (payload.index == 0)
                {
                    const auto pitch = std::isfinite (payload.pitch) ? std::clamp (payload.pitch, 0.0f, 127.0f) : 0.0f;
                    key = { NoteKey::Origin::anonymous, srcNodeIndex, static_cast<int> (std::round (pitch)) };
                }

                dispatchEventToNode (node, shape, key, payload, offset, dstEventInputIndex);
                break;
            }

            case YdspEventShape::controlChange:
            case YdspEventShape::programChange:
                dispatchEventToNode (node, shape, {}, payload, offset, dstEventInputIndex);
                break;

            case YdspEventShape::pitchBend:
            case YdspEventShape::pressure:
            case YdspEventShape::slide:
                if (payload.index != 0)
                    dispatchEventToNode (node, shape, { NoteKey::Origin::emitted, srcNodeIndex, payload.index }, payload, offset, dstEventInputIndex);
                else
                    for (int v = 0; v < node.voiceCount; ++v)
                        pushPendingCall (node, v, offset, shape, payload, dstEventInputIndex);
                break;

            case YdspEventShape::sysEx:
            case YdspEventShape::ump:
            case YdspEventShape::midi:
                break;
        }

        return;
    }

    if (midiOut == nullptr)
        return;

    const auto channel = std::clamp (payload.channel, 0, 15) + 1;
    // Other shapes may leave an unrelated custom float in the pitch slot.
    const auto noteNumber = shape == YdspEventShape::noteOn || shape == YdspEventShape::noteOff
                                ? std::clamp (static_cast<int> (std::round (payload.pitch)), 0, 127)
                                : 0;
    const auto velocity = std::clamp (payload.velocity, 0.0f, 1.0f);

    switch (shape)
    {
        case YdspEventShape::noteOn:
            midiOut->addEvent (yup::MidiMessage::noteOn (channel, noteNumber, velocity), offset);
            break;

        case YdspEventShape::noteOff:
            midiOut->addEvent (yup::MidiMessage::noteOff (channel, noteNumber, velocity), offset);
            break;

        case YdspEventShape::pitchBend:
        {
            constexpr float pitchBendRangeSemitones = 2.0f;
            const auto normalized = std::clamp (payload.bend / pitchBendRangeSemitones, -1.0f, 1.0f);
            const auto position = std::clamp (static_cast<int> (std::round ((normalized + 1.0f) * 0.5f * 16383.0f)), 0, 16383);
            midiOut->addEvent (yup::MidiMessage::pitchWheel (channel, position), offset);
            break;
        }

        case YdspEventShape::pressure:
            midiOut->addEvent (yup::MidiMessage::channelPressureChange (channel, std::clamp (static_cast<int> (std::round (payload.pressure * 127.0f)), 0, 127)), offset);
            break;

        case YdspEventShape::slide:
            midiOut->addEvent (yup::MidiMessage::controllerEvent (channel, 74, std::clamp (static_cast<int> (std::round (payload.slide * 127.0f)), 0, 127)), offset);
            break;

        case YdspEventShape::controlChange:
            midiOut->addEvent (yup::MidiMessage::controllerEvent (channel, std::clamp (payload.index, 0, 127), std::clamp (static_cast<int> (std::round (payload.value * 127.0f)), 0, 127)), offset);
            break;

        case YdspEventShape::programChange:
            midiOut->addEvent (yup::MidiMessage::programChange (channel, std::clamp (payload.index, 0, 127)), offset);
            break;

        case YdspEventShape::sysEx:
        case YdspEventShape::ump:
        case YdspEventShape::midi:
            break;
    }
}

void YdspEventRouter::pushPendingCall (Node& node, int voice, int sampleOffset, YdspEventShape shape, const YdspEventPayload& payload, int eventInputIndex)
{
    if (! handlesShape (node, eventInputIndex, shape))
        return;

    auto& calls = node.voicePendingCalls[static_cast<size_t> (voice)];

    if (calls.size() >= calls.capacity())
    {
        droppedEventCount.fetch_add (1, std::memory_order_relaxed);
        return;
    }

    calls.push_back ({ sampleOffset, eventInputIndex, shape, payload });
    node.hasQueuedVoiceCalls = true;
}

void YdspEventRouter::resolveNoteOn (Node& node, VoiceGroup& group, NoteKey noteId, const YdspEventPayload& payload, int sampleOffset, int eventInputIndex)
{
    jassert (group.voiceCount == node.voiceCount);

    const auto voice = group.chooseVoice (noteId, eventInputIndex);

    if (voice < 0)
        return;

    if (group.isVoiceHeld (voice))
    {
        const auto& previous = group.getVoice (voice);
        pushPendingCall (node, voice, sampleOffset, YdspEventShape::noteOff, stolenNoteOff (previous), previous.eventInputIndex);
    }

    group.holdVoice (voice, noteId, payload.pitch, eventInputIndex, payload.channel);
    pushPendingCall (node, voice, sampleOffset, YdspEventShape::noteOn, payload, eventInputIndex);
}

void YdspEventRouter::resolveNoteOff (Node& node, VoiceGroup& group, NoteKey noteId, const YdspEventPayload& payload, int sampleOffset, int eventInputIndex)
{
    const auto voice = group.findVoice (noteId, eventInputIndex);

    if (voice < 0)
        return;

    group.releaseVoice (voice);
    pushPendingCall (node, voice, sampleOffset, YdspEventShape::noteOff, payload, eventInputIndex);
}

void YdspEventRouter::soundMonoNote (Node& node, VoiceGroup& group, int heldIndex, int sampleOffset, bool isLegato)
{
    const auto& held = group.getHeldNote (heldIndex);

    group.holdVoice (0, held.noteId, held.pitch, held.eventInputIndex, held.channel);

    YdspEventPayload payload;
    payload.pitch = held.pitch;
    payload.index = held.noteId.publicId();
    payload.channel = held.channel;
    payload.velocity = held.velocity;
    payload.bend = held.bend;
    payload.flags = isLegato ? ydspEventFlagLegato : 0;

    pushPendingCall (node, 0, sampleOffset, YdspEventShape::noteOn, payload, held.eventInputIndex);
}

void YdspEventRouter::resolveMonoNoteOn (Node& node, VoiceGroup& group, NoteKey noteId, const YdspEventPayload& payload, int sampleOffset, int eventInputIndex)
{
    jassert (node.voiceCount == 1);

    if (! group.addHeldNote ({ noteId, payload.pitch, payload.velocity, payload.bend, eventInputIndex, payload.channel }))
    {
        droppedEventCount.fetch_add (1, std::memory_order_relaxed);
        return;
    }

    const bool wasSounding = group.isVoiceHeld (0);
    const auto chosen = group.chooseHeldNote();

    if (chosen < 0)
        return;

    const auto& held = group.getHeldNote (chosen);
    if (wasSounding && group.findVoice (held.noteId, held.eventInputIndex) == 0
        && ! (noteId.isExplicit() && held.noteId == noteId && held.eventInputIndex == eventInputIndex))
        return;

    soundMonoNote (node, group, chosen, sampleOffset, wasSounding);
}

void YdspEventRouter::resolveMonoNoteOff (Node& node, VoiceGroup& group, NoteKey noteId, const YdspEventPayload& payload, int sampleOffset, int eventInputIndex)
{
    jassert (node.voiceCount == 1);

    if (! group.removeHeldNote (noteId, eventInputIndex))
        return;

    if (group.findVoice (noteId, eventInputIndex) < 0)
        return;

    const auto next = group.chooseHeldNote();

    if (next < 0)
    {
        group.releaseVoice (0);
        pushPendingCall (node, 0, sampleOffset, YdspEventShape::noteOff, payload, eventInputIndex);
        return;
    }

    soundMonoNote (node, group, next, sampleOffset, true);
}

} // namespace detail

} // namespace yup
