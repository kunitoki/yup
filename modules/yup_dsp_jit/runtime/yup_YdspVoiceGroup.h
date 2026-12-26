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
/** The voices of a bank, and which note each of them plays.

    A plain `Voice[8]` bank is a group of one node running eight voices. An inlined
    banked subgraph is a group of several nodes sharing the voices: the group knows
    who is sounding, and its members own their kernels, pending calls and wiring.

    Every method runs on the audio thread, without allocating.
*/
class YdspVoiceGroup
{
public:
    //==============================================================================
    /** IDs are local to a graph input or emitting node. Anonymous emits
        retain pitch matching without sharing the explicit ID namespace. */
    struct NoteKey
    {
        enum class Origin
        {
            midi,
            host,
            emitted,
            anonymous
        };

        Origin origin = Origin::midi;
        int source = 0;
        int32 id = 0;

        bool operator== (const NoteKey&) const = default;
        bool isExplicit() const noexcept { return origin == Origin::host || origin == Origin::emitted; }
        int32 publicId() const noexcept { return origin == Origin::anonymous ? 0 : id; }
    };

    /** A voice, and the note it plays. */
    struct Voice
    {
        NoteKey noteId;
        float currentPitch = -1.0f; // for the note-off dispatched on a steal
        int channel = 0;
        int eventInputIndex = -1; // the origin event input that triggered the note
        bool held = false;        // the note is sounding (key down or sustained)
        uint64 triggerOrder = 0;  // monotonically increasing trigger stamp
        uint64 releaseOrder = 0;  // monotonically increasing release stamp
    };

    /** A key held down in mono mode, which sounds again when a later one is released. */
    struct HeldNote
    {
        NoteKey noteId;
        float pitch = 0.0f;
        float velocity = 0.0f;
        float bend = 0.0f;
        int eventInputIndex = -1;
        int channel = 0;
    };

    //==============================================================================
    /** Creates a group of voiceCountToUse voices, none of them playing. */
    YdspVoiceGroup (const String& nameToUse, int voiceCountToUse, YdspVoiceMode voiceModeToUse, YdspVoiceStealing stealingToUse, YdspMonoPriority monoPriorityToUse);

    //==============================================================================
    /** A repeated explicit ID retriggers its slot. Otherwise take the free one released the longest ago, or
        with every voice playing the one the stealing policy gives up. Returns -1
        when the note is to be ignored. */
    int chooseVoice (NoteKey noteId, int eventInputIndex) const noexcept;

    /** Returns the voice playing a note of an event input, or -1. */
    int findVoice (NoteKey noteId, int eventInputIndex) const noexcept;

    /** Makes a voice play a note. */
    void holdVoice (int voice, NoteKey noteId, float pitch, int eventInputIndex, int channel) noexcept;

    /** Releases the note of a voice. */
    void releaseVoice (int voice) noexcept;

    /** Returns a voice, which must exist. */
    const Voice& getVoice (int voice) const noexcept { return voices[static_cast<size_t> (voice)]; }

    /** Returns true while a voice plays a note that is not released. */
    bool isVoiceHeld (int voice) const noexcept { return getVoice (voice).held; }

    /** Returns the number of voices playing a note that is not released. */
    int getNumHeldVoices() const noexcept;

    //==============================================================================
    /** Remembers a key held down in mono mode. Returns false when too many are. */
    bool addHeldNote (const HeldNote& note) noexcept;

    /** Forgets a key of mono mode. Returns false when it was not held down. */
    bool removeHeldNote (NoteKey noteId, int eventInputIndex) noexcept;

    /** Updates the bend for a later mono fallback. Returns false for an unknown key. */
    bool updateHeldBend (NoteKey noteId, int eventInputIndex, float bend) noexcept;

    /** Returns the index of the held key that sounds in mono mode, or -1 without one. */
    int chooseHeldNote() const noexcept;

    /** Returns a key held down in mono mode, which must exist. */
    const HeldNote& getHeldNote (int index) const noexcept { return heldNotes[static_cast<size_t> (index)]; }

    //==============================================================================
    /** Forgets every note, as an "all sound off" does. */
    void releaseAllNotes() noexcept;

    /** Forgets every note and the order they came in. */
    void reset() noexcept;

    //==============================================================================
    String name;         // the original instance name (`v`), or the node's own
    int voiceCount = 1;  // the bank size; every member runs this many voices
    YdspVoiceMode voiceMode = YdspVoiceMode::poly;
    YdspVoiceStealing stealing = YdspVoiceStealing::oldest;
    YdspMonoPriority monoPriority = YdspMonoPriority::last;
    std::vector<int> members; // runtime node indices sharing these voices

private:
    int findHeldNote (NoteKey noteId, int eventInputIndex) const noexcept;

    static constexpr int maxHeldNotes = 16;

    std::vector<Voice> voices;
    uint64 triggerCounter = 0;
    uint64 releaseCounter = 0;

    std::array<HeldNote, maxHeldNotes> heldNotes {};
    int numHeldNotes = 0;
};

} // namespace detail

} // namespace yup
