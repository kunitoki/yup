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
/** Takes the MIDI of the event inputs of a graph to the voices of its nodes, and
    what the nodes emit to the nodes it is connected to, or out of the graph.

    Notes are tracked by one MPE instrument for each event input, in legacy mode or
    with a zone layout. A note takes a voice of the bank of each node it reaches, and
    the events of a block wait in the pending calls of that voice, for the graph to
    run them at their sample.

    It works on the nodes and the voice groups of the graph that owns it, which
    outlive it and never move.
*/
class YdspEventRouter
{
public:
    using Node = YdspGraphNode;
    using VoiceGroup = YdspVoiceGroup;
    using NoteKey = VoiceGroup::NoteKey;

    //==============================================================================
    YdspEventRouter (std::vector<Node>& nodesToUse, std::vector<VoiceGroup>& voiceGroupsToUse, std::atomic<uint64_t>& droppedEventCountToUse) noexcept;
    ~YdspEventRouter();

    //==============================================================================
    /** Sets the event inputs of the graph, in the order they are declared. */
    void setEventInputs (const std::vector<String>& names);

    /** Connects an event input of the graph to an event input of a node. */
    void addGraphInputRoute (int eventInput, const Node::RoutedEventEdge& route);

    /** Sorts the routes by voice bank, once the nodes, the groups and the routes are set. */
    void buildEventRouteBuckets();

    /** Returns the names of the event inputs of the graph. */
    const std::vector<String>& getEventInputNames() const noexcept { return eventInputNames; }

    //==============================================================================
    /** Creates the instrument of each event input, on the control thread. */
    void ensureEventInputs();

    /** Tracks notes as MPE, with a zone layout. Every playing note is discarded. */
    void setZoneLayout (const MPEZoneLayout& layout);

    /** Tracks notes as plain MIDI. Every playing note is discarded. */
    void setLegacyMode (int pitchbendRangeSemitones);

    /** Discards every playing note. */
    void releaseAllNotes();

    /** Routes a validated identified event at the requested host frame. */
    void ingestNote (const YdspNoteEvent& event, int sampleOffset);

    /** Consumes framed SysEx directly from MidiBuffer without allocating a MidiMessage. */
    void ingestSysEx (const uint8* bytes, int size, int eventInputIndex, int sampleOffset);

    /** Routes a raw packet without passing through the MIDI note tracker. */
    void ingestUmp (YdspUmpEvent event);

    YdspUmpOutput* umpOut = nullptr; /**< Borrowed only while processing a block. */
    int midiOutputOrigin = 0; /**< Host frame of this chunk; internal events stay chunk-relative. */

    //==============================================================================
    /** Routes a single MIDI message in chronological input order. */
    void ingest (const MidiMessage& message, int eventInputIndex, int sampleOffset);

    /** Routes what a node emitted in this block, and what it emitted earlier that is due. */
    void drainOutputEvents (Node& node, int srcNodeIndex, int blockSize, MidiBuffer* midiOut)
    {
        if (! node.carryQueue.empty() || ! node.outputEventQueue.entries.empty())
            routeOutputEvents (node, srcNodeIndex, blockSize, midiOut);
    }

private:
    //==============================================================================
    struct EventIngest : public MPEInstrument::Listener
    {
        EventIngest (YdspEventRouter& owner, int eventInputIndex) noexcept
            : owner (owner)
            , eventInputIndex (eventInputIndex)
        {
        }

        void noteAdded (MPENote note) override;
        void noteReleased (MPENote note) override;
        void notePitchbendChanged (MPENote note) override;
        void notePressureChanged (MPENote note) override;
        void noteTimbreChanged (MPENote note) override;

        YdspEventRouter& owner;
        int eventInputIndex = 0; // the graph event input this instrument feeds
    };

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

    //==============================================================================
    void setExpressionTrackingMode (MPEInstrument::TrackingMode mode);
    void ingestChannelMessage (const MidiMessage& message, int eventInputIndex);
    void scheduleAllSoundOff (int eventInputIndex);
    void cancelPendingCalls (Node& node);
    void routeEvent (YdspEventShape shape, NoteKey noteId, const YdspEventPayload& payload, int sampleOffset, int eventInputIndex);
    void dispatchEventToNode (Node& node, YdspEventShape shape, NoteKey noteId, const YdspEventPayload& payload, int sampleOffset, int eventInputIndex);
    void dispatchEventToGroup (const GroupEventBucket& bucket, VoiceGroup& group, YdspEventShape shape, NoteKey noteId, const YdspEventPayload& payload, int sampleOffset, int origin);
    void routeOutputEvents (Node& node, int srcNodeIndex, int blockSize, MidiBuffer* midiOut);
    void deliverResolvedEvent (int dstNode, int dstEventInputIndex, int srcNodeIndex, int64_t shapeTag, const YdspEventContext& fields, int sampleOffset, int blockSize, MidiBuffer* midiOut);

    static bool handlesShape (const Node& node, int eventInputIndex, YdspEventShape shape) noexcept;
    static bool subscribesTo (const Node& node, int eventInputIndex) noexcept;

    void pushPendingCall (Node& node, int voice, int sampleOffset, YdspEventShape shape, const YdspEventPayload& payload, int eventInputIndex);
    void resolveNoteOn (Node& node, VoiceGroup& group, NoteKey noteId, const YdspEventPayload& payload, int sampleOffset, int eventInputIndex);
    void resolveNoteOff (Node& node, VoiceGroup& group, NoteKey noteId, const YdspEventPayload& payload, int sampleOffset, int eventInputIndex);
    void resolveMonoNoteOn (Node& node, VoiceGroup& group, NoteKey noteId, const YdspEventPayload& payload, int sampleOffset, int eventInputIndex);
    void resolveMonoNoteOff (Node& node, VoiceGroup& group, NoteKey noteId, const YdspEventPayload& payload, int sampleOffset, int eventInputIndex);
    void soundMonoNote (Node& node, VoiceGroup& group, int heldIndex, int sampleOffset, bool isLegato);

    //==============================================================================
    /** The instrument tracks one note per channel/pitch, even after voice stealing. */
    static constexpr int maxTrackedNotes = 16 * 128;

    std::vector<Node>& nodes;
    std::vector<VoiceGroup>& voiceGroups;
    std::atomic<uint64_t>& droppedEventCount;

    std::vector<String> eventInputNames;
    std::vector<EventIngest> eventIngests;
    std::vector<std::unique_ptr<MPEInstrument>> mpeInstruments;
    MPEInstrument::TrackingMode expressionTrackingMode = MPEInstrument::allNotesOnChannel;

    // Outer index = graph input event port (matches eventInputNames). Built
    // from explicit `graphInput -> node.inputEvent;` connections only - a
    // graph input event has no implicit broadcast to same-named node inputs.
    std::vector<std::vector<Node::RoutedEventEdge>> graphInputRouting;
    std::vector<std::vector<GroupEventBucket>> groupEventBuckets;      // per port
    std::vector<std::vector<Node::RoutedEventEdge>> singleEventRoutes; // per port

    int currentSampleOffset = 0;

    YUP_DECLARE_NON_COPYABLE (YdspEventRouter)
};

} // namespace detail

} // namespace yup
