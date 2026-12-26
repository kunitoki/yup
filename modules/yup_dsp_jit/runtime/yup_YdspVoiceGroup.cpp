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

//==============================================================================

YdspVoiceGroup::YdspVoiceGroup (const String& nameToUse, int voiceCountToUse, YdspVoiceMode voiceModeToUse, YdspVoiceStealing stealingToUse, YdspMonoPriority monoPriorityToUse)
    : name (nameToUse)
    , voiceCount (voiceCountToUse)
    , voiceMode (voiceModeToUse)
    , stealing (stealingToUse)
    , monoPriority (monoPriorityToUse)
    , voices (static_cast<size_t> (voiceCountToUse))
{
}

//==============================================================================

int YdspVoiceGroup::chooseVoice (NoteKey noteId, int eventInputIndex) const noexcept
{
    int chosen = -1;
    auto oldestRelease = std::numeric_limits<uint64>::max();

    for (int index = 0; index < voiceCount; ++index)
    {
        const auto& voice = getVoice (index);

        if (noteId.isExplicit() && voice.held && voice.noteId == noteId && voice.eventInputIndex == eventInputIndex)
            return index;

        if (! voice.held && voice.releaseOrder < oldestRelease)
        {
            oldestRelease = voice.releaseOrder;
            chosen = index;
        }
    }

    if (chosen >= 0 || stealing == YdspVoiceStealing::none)
        return chosen;

    const bool stealOldest = stealing == YdspVoiceStealing::oldest;
    auto bestTrigger = stealOldest ? std::numeric_limits<uint64>::max() : uint64 (0);

    for (int index = 0; index < voiceCount; ++index)
    {
        const auto& voice = getVoice (index);

        if (! voice.held)
            continue;

        if (stealOldest ? voice.triggerOrder < bestTrigger : voice.triggerOrder >= bestTrigger)
        {
            bestTrigger = voice.triggerOrder;
            chosen = index;
        }
    }

    return chosen;
}

int YdspVoiceGroup::findVoice (NoteKey noteId, int eventInputIndex) const noexcept
{
    for (int index = 0; index < voiceCount; ++index)
    {
        const auto& voice = getVoice (index);

        if (voice.held && voice.noteId == noteId && voice.eventInputIndex == eventInputIndex)
            return index;
    }

    return -1;
}

void YdspVoiceGroup::holdVoice (int index, NoteKey noteId, float pitch, int eventInputIndex, int channel) noexcept
{
    auto& voice = voices[static_cast<size_t> (index)];
    voice.noteId = noteId;
    voice.currentPitch = pitch;
    voice.channel = channel;
    voice.eventInputIndex = eventInputIndex;
    voice.held = true;
    voice.triggerOrder = triggerCounter++;
}

void YdspVoiceGroup::releaseVoice (int index) noexcept
{
    auto& voice = voices[static_cast<size_t> (index)];
    voice.held = false;
    voice.releaseOrder = releaseCounter++;
}

int YdspVoiceGroup::getNumHeldVoices() const noexcept
{
    return static_cast<int> (std::count_if (voices.begin(), voices.end(), [] (const Voice& voice)
    {
        return voice.held;
    }));
}

//==============================================================================

bool YdspVoiceGroup::addHeldNote (const HeldNote& note) noexcept
{
    if (note.noteId.isExplicit())
        removeHeldNote (note.noteId, note.eventInputIndex);

    if (numHeldNotes >= maxHeldNotes)
        return false;

    heldNotes[static_cast<size_t> (numHeldNotes++)] = note;
    return true;
}

int YdspVoiceGroup::findHeldNote (NoteKey noteId, int eventInputIndex) const noexcept
{
    for (int index = 0; index < numHeldNotes; ++index)
    {
        const auto& note = getHeldNote (index);

        if (note.noteId == noteId && note.eventInputIndex == eventInputIndex)
            return index;
    }

    return -1;
}

bool YdspVoiceGroup::removeHeldNote (NoteKey noteId, int eventInputIndex) noexcept
{
    const auto found = findHeldNote (noteId, eventInputIndex);
    if (found < 0)
        return false;

    for (int index = found; index + 1 < numHeldNotes; ++index)
        heldNotes[static_cast<size_t> (index)] = heldNotes[static_cast<size_t> (index + 1)];

    --numHeldNotes;
    return true;
}

bool YdspVoiceGroup::updateHeldBend (NoteKey noteId, int eventInputIndex, float bend) noexcept
{
    const auto found = findHeldNote (noteId, eventInputIndex);
    if (found < 0)
        return false;

    heldNotes[static_cast<size_t> (found)].bend = bend;
    return true;
}

int YdspVoiceGroup::chooseHeldNote() const noexcept
{
    if (numHeldNotes == 0)
        return -1;

    if (monoPriority == YdspMonoPriority::last)
        return numHeldNotes - 1;

    const bool wantLowest = monoPriority == YdspMonoPriority::low;
    int chosen = 0;

    for (int index = 1; index < numHeldNotes; ++index)
    {
        const auto pitch = getHeldNote (index).pitch;
        const auto bestPitch = getHeldNote (chosen).pitch;

        if (wantLowest ? pitch < bestPitch : pitch > bestPitch)
            chosen = index;
    }

    return chosen;
}

//==============================================================================

void YdspVoiceGroup::releaseAllNotes() noexcept
{
    std::fill (voices.begin(), voices.end(), Voice {});
    numHeldNotes = 0;
}

void YdspVoiceGroup::reset() noexcept
{
    releaseAllNotes();
    triggerCounter = 0;
    releaseCounter = 0;
}

} // namespace detail

} // namespace yup
