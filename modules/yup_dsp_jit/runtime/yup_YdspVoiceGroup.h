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
    /** A voice, and the note it plays. */
    struct Voice
    {
        uint16 noteId = 0;        // MPENote::noteID of the owning note (0 = none)
        int currentPitch = -1;    // for the note-off dispatched on a steal
        int eventInputIndex = -1; // the origin event input that triggered the note
        bool held = false;        // the note is sounding (key down or sustained)
        uint64 triggerOrder = 0;  // monotonically increasing trigger stamp
        uint64 releaseOrder = 0;  // monotonically increasing release stamp
    };

    /** A key held down in mono mode, which sounds again when a later one is released. */
    struct HeldNote
    {
        uint16 noteId = 0;
        int pitch = 0;
        float velocity = 0.0f;
        float bend = 0.0f;
        int eventInputIndex = -1;
    };

    //==============================================================================
    /** Creates a group of voiceCountToUse voices, none of them playing. */
    YdspVoiceGroup (const String& nameToUse, int voiceCountToUse, YdspVoiceMode voiceModeToUse, YdspVoiceStealing stealingToUse, YdspMonoPriority monoPriorityToUse);

    //==============================================================================
    /** Returns the voice a new note takes: the free one released the longest ago, or
        with every voice playing the one the stealing policy gives up. Returns -1
        when the note is to be ignored. */
    int chooseVoice() const noexcept;

    /** Returns the voice playing a note of an event input, or -1. */
    int findVoice (uint16 noteId, int eventInputIndex) const noexcept;

    /** Makes a voice play a note. */
    void holdVoice (int voice, uint16 noteId, int pitch, int eventInputIndex) noexcept;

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
    bool removeHeldNote (uint16 noteId, int eventInputIndex) noexcept;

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
    static constexpr int maxHeldNotes = 16;

    std::vector<Voice> voices;
    uint64 triggerCounter = 0;
    uint64 releaseCounter = 0;

    std::array<HeldNote, maxHeldNotes> heldNotes {};
    int numHeldNotes = 0;
};

} // namespace detail

} // namespace yup
