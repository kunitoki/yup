/*
  ==============================================================================

   This file is part of the YUP library.
   Copyright (c) 2024 - kunitoki@gmail.com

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

   This file is part of the JUCE library.
   Copyright (c) 2022 - Raw Material Software Limited

   JUCE is an open source library subject to commercial or open-source
   licensing.

   The code included in this file is provided under the terms of the ISC license
   http://www.isc.org/downloads/software-support-policy/isc-license. Permission
   To use, copy, modify, and/or distribute this software for any purpose with or
   without fee is hereby granted provided that the above copyright notice and
   this permission notice appear in all copies.

   JUCE IS PROVIDED "AS IS" WITHOUT ANY WARRANTY, AND ALL WARRANTIES, WHETHER
   EXPRESSED OR IMPLIED, INCLUDING MERCHANTABILITY AND FITNESS FOR PURPOSE, ARE
   DISCLAIMED.

  ==============================================================================
*/

#include <yup_audio_mpe/yup_audio_mpe.h>

#include <gtest/gtest.h>

using namespace yup;

namespace
{

class InstrumentListener : public MPEInstrument::Listener
{
public:
    void noteAdded (MPENote newNote) override
    {
        lastNoteAdded = newNote;
        noteAddedCallCounter++;
    }

    void notePressureChanged (MPENote changedNote) override
    {
        lastNotePressureChanged = changedNote;
    }

    void notePitchbendChanged (MPENote changedNote) override
    {
        lastNotePitchbendChanged = changedNote;
    }

    void noteTimbreChanged (MPENote changedNote) override
    {
        lastNoteTimbreChanged = changedNote;
    }

    void noteKeyStateChanged (MPENote changedNote) override
    {
        lastNoteKeyStateChanged = changedNote;
    }

    void noteReleased (MPENote finishedNote) override
    {
        lastNoteReleased = finishedNote;
        noteReleasedCallCounter++;
    }

    void zoneLayoutChanged() override { ++layoutChanges; }

    MPENote lastNoteAdded, lastNotePressureChanged, lastNotePitchbendChanged,
        lastNoteTimbreChanged, lastNoteKeyStateChanged, lastNoteReleased;
    int noteAddedCallCounter = 0, noteReleasedCallCounter = 0;
    int layoutChanges = 0;
};

void expectNote (MPENote note, int initialNote, int totalPitchbendInSemitones, int pitchbendInMPEUnits, int timbre, MPENote::KeyState keyState)
{
    EXPECT_EQ (note.initialNote, initialNote);
    EXPECT_EQ (note.totalPitchbendInSemitones, totalPitchbendInSemitones);
    EXPECT_EQ (note.pitchbend.as14BitInt(), pitchbendInMPEUnits);
    EXPECT_EQ (note.timbre.as7BitInt(), timbre);
    EXPECT_EQ (note.keyState, keyState);
}

} // namespace

class MPEInstrumentTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        // using lower and upper MPE zones with the following layout for testing
        //
        // 1   2   3   4   5   6   7   8   9   10  11  12  13  14  15  16
        // * ...................|             |........................ *
        testLayout.setLowerZone (5);
        testLayout.setUpperZone (6);
    }

#if YUP_ENABLE_ALLOCATION_HOOKS
    struct AllocationCounter : private AllocationHooks::Listener
    {
        AllocationCounter() { AllocationHooks::getForCurrentThread().addListener (this); }

        ~AllocationCounter() override { AllocationHooks::getForCurrentThread().removeListener (this); }

        void newOrDeleteCalled() noexcept override { ++count; }

        size_t count = 0;
    };
#endif

    static void send (MPEInstrument& instrument, const MidiBuffer& buffer)
    {
        for (const auto metadata : buffer)
            instrument.processNextMidiEvent (metadata.getMessage());
    }

    MPEZoneLayout testLayout;
};

#if YUP_ENABLE_ALLOCATION_HOOKS
TEST_F (MPEInstrumentTest, ReleaseAllNotesKeepsReservedStorage)
{
    MPEInstrument test;
    test.setZoneLayout (testLayout);
    test.reserveNotes (16);

    test.noteOn (3, 60, MPEValue::from7BitInt (100));
    test.releaseAllNotes();
    EXPECT_EQ (test.getNumPlayingNotes(), 0);

    AllocationCounter allocations;
    test.noteOn (3, 60, MPEValue::from7BitInt (100));
    test.noteOn (4, 61, MPEValue::from7BitInt (100));

    EXPECT_EQ (0u, allocations.count);
    EXPECT_EQ (test.getNumPlayingNotes(), 2);
}
#endif

TEST_F (MPEInstrumentTest, InitialZoneLayout)
{
    MPEInstrument test;
    EXPECT_FALSE (test.getZoneLayout().getLowerZone().isActive());
    EXPECT_FALSE (test.getZoneLayout().getUpperZone().isActive());
}

TEST_F (MPEInstrumentTest, InactiveMastersOnlyPlayAsMembersOfFullWidthZones)
{
    MPEInstrument test;
    for (const auto channel : { 1, 16 })
    {
        test.noteOn (channel, 60, MPEValue::maxValue());
        EXPECT_FALSE (test.isUsingChannel (channel));
    }
    EXPECT_EQ (test.getNumPlayingNotes(), 0);

    testLayout.setLowerZone (15);
    test.setZoneLayout (testLayout);
    test.noteOn (16, 60, MPEValue::maxValue());
    EXPECT_TRUE (test.getNote (16, 60).isValid());
}

TEST_F (MPEInstrumentTest, MidiLayoutChangesReleaseOnlyNotesLeavingTheirZone)
{
    InstrumentListener listener;
    MPEInstrument test (testLayout);
    test.addListener (&listener);
    for (const auto channel : { 2, 6, 15 })
        test.noteOn (channel, 60, MPEValue::maxValue());

    test.sustainPedal (1, true);
    test.noteOff (6, 60, MPEValue::minValue());
    send (test, MPEMessages::setLowerZone (2));
    EXPECT_EQ (listener.lastNoteReleased.midiChannel, 6);
    EXPECT_EQ (listener.noteReleasedCallCounter, 1);
    EXPECT_EQ (test.getNumPlayingNotes(), 2);
    send (test, MPEMessages::clearLowerZone());
    test.noteOff (2, 60, MPEValue::minValue());
    EXPECT_EQ (listener.noteReleasedCallCounter, 2);
    EXPECT_EQ (listener.layoutChanges, 2);
    EXPECT_EQ (test.getNumPlayingNotes(), 1);
    EXPECT_TRUE (test.getNote (15, 60).isValid());

    send (test, MPEMessages::setLowerZone (15));
    EXPECT_EQ (listener.noteReleasedCallCounter, 3);
    test.noteOn (15, 60, MPEValue::maxValue());
    EXPECT_EQ (test.getNote (15, 60).keyState, MPENote::keyDown);
}

TEST_F (MPEInstrumentTest, MidiPitchRangeChangesRetunePlayingNotes)
{
    InstrumentListener listener;
    MPEInstrument test (testLayout);
    test.noteOn (2, 60, MPEValue::maxValue());
    test.pitchbend (2, MPEValue::maxValue());
    test.addListener (&listener);
    send (test, MPEMessages::setLowerZonePerNotePitchbendRange (12));
    EXPECT_EQ (listener.lastNotePitchbendChanged.totalPitchbendInSemitones, 12);
    EXPECT_EQ (test.getNote (2, 60).totalPitchbendInSemitones, 12);
}

TEST_F (MPEInstrumentTest, ResetControllersButNotAllNotesOffClearsPedalsLocally)
{
    for (const bool legacy : { false, true })
    {
        MPEInstrument test (testLayout);
        if (legacy)
            test.enableLegacyMode();

        const int channel = legacy ? 2 : 1;
        test.sustainPedal (channel, true);
        test.sustainPedal (legacy ? 15 : 16, true);
        test.processNextMidiEvent (MidiMessage::allNotesOff (channel));
        test.noteOn (2, 60, MPEValue::maxValue());
        EXPECT_EQ (test.getNote (2, 60).keyState, MPENote::keyDownAndSustained);
        test.sostenutoPedal (channel, true);
        test.pitchbend (channel, MPEValue::maxValue());
        test.processNextMidiEvent (MidiMessage::controllerEvent (2, 102, 17));
        test.processNextMidiEvent (MidiMessage::controllerEvent (channel, 121, 0));
        test.noteOn (2, 61, MPEValue::maxValue());
        EXPECT_EQ (test.getNote (2, 61).totalPitchbendInSemitones, 0);
        test.processNextMidiEvent (MidiMessage::controllerEvent (2, 70, 32));
        EXPECT_EQ (test.getNote (2, 61).pressure, MPEValue::from7BitInt (32));
        test.noteOff (2, 61, MPEValue::minValue());
        EXPECT_EQ (test.getNumPlayingNotes(), 0);
        test.noteOn (15, 60, MPEValue::maxValue());
        EXPECT_EQ (test.getNote (15, 60).keyState, MPENote::keyDownAndSustained);
    }
}

TEST_F (MPEInstrumentTest, LegacySostenutoPreservesReleaseVelocityAndDoesNotRecapture)
{
    InstrumentListener listener;
    MPEInstrument test;
    test.enableLegacyMode();
    test.addListener (&listener);
    test.sustainPedal (2, true);
    test.noteOn (2, 60, MPEValue::maxValue());
    test.noteOn (2, 61, MPEValue::maxValue());
    test.noteOff (2, 60, MPEValue::minValue());
    test.sostenutoPedal (2, true);
    test.sustainPedal (2, false);
    EXPECT_EQ (listener.lastNoteReleased.initialNote, 60);
    test.noteOff (2, 61, MPEValue::maxValue());
    test.noteOff (2, 61, MPEValue::minValue());
    EXPECT_EQ (listener.noteReleasedCallCounter, 1);
    test.processNextMidiEvent (MidiMessage::aftertouchChange (2, 61, 48));
    EXPECT_EQ (test.getNote (2, 61).pressure, MPEValue::from7BitInt (48));
    test.sostenutoPedal (2, false);
    EXPECT_EQ (listener.noteReleasedCallCounter, 2);
    EXPECT_EQ (listener.lastNoteReleased.noteOffVelocity, MPEValue::maxValue());
}

TEST_F (MPEInstrumentTest, OnlyTheFinalPedalReleasesCapturedKeys)
{
    for (const bool sustainFirst : { false, true })
    {
        InstrumentListener listener;
        MPEInstrument test (testLayout);
        test.addListener (&listener);
        test.noteOn (2, 60, MPEValue::maxValue());
        test.sostenutoPedal (1, true);
        test.sustainPedal (1, true);
        test.noteOn (2, 61, MPEValue::maxValue());
        test.sostenutoPedal (1, true);
        test.noteOff (2, 60, MPEValue::minValue());
        test.noteOff (2, 61, MPEValue::minValue());

        if (sustainFirst)
            test.sustainPedal (1, false);
        else
            test.sostenutoPedal (1, false);

        EXPECT_EQ (test.getNote (2, 60).keyState, MPENote::sustained);
        EXPECT_EQ (listener.noteReleasedCallCounter, sustainFirst ? 1 : 0);
        test.sustainPedal (1, false);
        test.sostenutoPedal (1, false);
        EXPECT_EQ (listener.noteReleasedCallCounter, 2);
        EXPECT_EQ (test.getNumPlayingNotes(), 0);
    }
}

TEST_F (MPEInstrumentTest, DefaultExpressionTracksSustainedNotesUntilRelease)
{
    InstrumentListener listener;
    MPEInstrument test (testLayout);
    test.addListener (&listener);
    test.sustainPedal (1, true);
    test.noteOn (2, 60, MPEValue::maxValue());
    test.noteOff (2, 60, MPEValue::minValue());
    EXPECT_FALSE (test.getMostRecentNote (2).isValid());

    const auto change = [&] (MPEValue value)
    {
        test.pressure (2, value);
        test.pitchbend (2, value);
        test.timbre (2, value);
    };
    change (MPEValue::maxValue());
    EXPECT_EQ (listener.lastNotePressureChanged.keyState, MPENote::sustained);
    EXPECT_EQ (listener.lastNotePitchbendChanged.keyState, MPENote::sustained);
    EXPECT_EQ (listener.lastNoteTimbreChanged.keyState, MPENote::sustained);

    test.sustainPedal (1, false);
    change (MPEValue::minValue());
    EXPECT_EQ (listener.lastNotePressureChanged.pressure, MPEValue::maxValue());
    EXPECT_EQ (listener.lastNotePitchbendChanged.pitchbend, MPEValue::maxValue());
    EXPECT_EQ (listener.lastNoteTimbreChanged.timbre, MPEValue::maxValue());
}

TEST_F (MPEInstrumentTest, GetSetZoneLayout)
{
    MPEInstrument test;
    test.setZoneLayout (testLayout);

    auto newLayout = test.getZoneLayout();

    EXPECT_TRUE (test.getZoneLayout().getLowerZone().isActive());
    EXPECT_TRUE (test.getZoneLayout().getUpperZone().isActive());
    EXPECT_EQ (newLayout.getLowerZone().getMasterChannel(), 1);
    EXPECT_EQ (newLayout.getLowerZone().numMemberChannels, 5);
    EXPECT_EQ (newLayout.getUpperZone().getMasterChannel(), 16);
    EXPECT_EQ (newLayout.getUpperZone().numMemberChannels, 6);
}

TEST_F (MPEInstrumentTest, NoteOnNoteOff)
{
    {
        MPEInstrument test;
        test.setZoneLayout (testLayout);
        EXPECT_EQ (test.getNumPlayingNotes(), 0);
    }

    {
        MPEInstrument test;
        test.setZoneLayout (testLayout);

        InstrumentListener listener;
        test.addListener (&listener);

        // note-on on unused channel - ignore
        test.noteOn (7, 60, MPEValue::from7BitInt (100));
        EXPECT_EQ (test.getNumPlayingNotes(), 0);
        EXPECT_EQ (listener.noteAddedCallCounter, 0);

        // note-on on member channel - create new note
        test.noteOn (3, 60, MPEValue::from7BitInt (100));
        EXPECT_EQ (test.getNumPlayingNotes(), 1);
        EXPECT_EQ (listener.noteAddedCallCounter, 1);

        auto note1 = test.getNote (3, 60);
        EXPECT_EQ (note1.initialNote, 60);
        EXPECT_EQ (note1.totalPitchbendInSemitones, 0);
        EXPECT_EQ (note1.pitchbend.as14BitInt(), 8192);
        EXPECT_EQ (note1.timbre.as7BitInt(), 64);
        EXPECT_EQ (note1.keyState, MPENote::keyDown);

        // note-off
        test.noteOff (3, 60, MPEValue::from7BitInt (33));
        EXPECT_EQ (test.getNumPlayingNotes(), 0);
        EXPECT_EQ (listener.noteReleasedCallCounter, 1);

        // note-on on master channel - create new note
        test.noteOn (1, 62, MPEValue::from7BitInt (100));
        EXPECT_EQ (test.getNumPlayingNotes(), 1);
        EXPECT_EQ (listener.noteAddedCallCounter, 2);

        /*
        auto note2 = test.getNote(1, 62);
        EXPECT_EQ(note1.initialNote, 62);
        EXPECT_EQ(note1.totalPitchbendInSemitones, 0);
        EXPECT_EQ(note1.pitchbend.as14BitInt(), 8192);
        EXPECT_EQ(note1.timbre.as7BitInt(), 64);
        EXPECT_EQ(note1.keyState, MPENote::keyDown);
        */

        // note-off
        test.noteOff (1, 62, MPEValue::from7BitInt (33));
        EXPECT_EQ (test.getNumPlayingNotes(), 0);
        EXPECT_EQ (listener.noteReleasedCallCounter, 2);
    }
}

TEST_F (MPEInstrumentTest, NoteOffIgnoresNonMatchingNotes)
{
    MPEInstrument test;
    test.setZoneLayout (testLayout);
    test.noteOn (3, 60, MPEValue::from7BitInt (100));

    InstrumentListener listener;
    test.addListener (&listener);

    // note off with non-matching note number shouldn't do anything
    test.noteOff (3, 61, MPEValue::from7BitInt (33));
    EXPECT_EQ (test.getNumPlayingNotes(), 1);
    //expectNote(test.getNote(3, 60), 100, 0, 8192, 64, MPENote::keyDown);
    EXPECT_EQ (listener.noteReleasedCallCounter, 0);

    // note off with non-matching midi channel shouldn't do anything
    test.noteOff (2, 60, MPEValue::from7BitInt (33));
    EXPECT_EQ (test.getNumPlayingNotes(), 1);
    //expectNote(test.getNote(3, 60), 100, 0, 8192, 64, MPENote::keyDown);
    EXPECT_EQ (listener.noteReleasedCallCounter, 0);
}

TEST_F (MPEInstrumentTest, PitchbendChangeModifiesCorrectNote)
{
    MPEInstrument test;
    test.setZoneLayout (testLayout);

    test.noteOn (3, 60, MPEValue::from7BitInt (100));
    test.noteOn (4, 61, MPEValue::from7BitInt (100));
    EXPECT_EQ (test.getNumPlayingNotes(), 2);

    test.pitchbend (4, MPEValue::from14BitInt (9000));
    EXPECT_EQ (test.getNote (3, 60).pitchbend.as14BitInt(), 8192);
    EXPECT_EQ (test.getNote (4, 61).pitchbend.as14BitInt(), 9000);
}

TEST_F (MPEInstrumentTest, PressureChangeModifiesCorrectNote)
{
    MPEInstrument test;
    test.setZoneLayout (testLayout);

    test.noteOn (3, 60, MPEValue::from7BitInt (100));
    test.noteOn (4, 61, MPEValue::from7BitInt (100));

    test.pressure (4, MPEValue::from7BitInt (100));
    EXPECT_EQ (test.getNote (3, 60).pressure.as7BitInt(), 0);
    EXPECT_EQ (test.getNote (4, 61).pressure.as7BitInt(), 100);
}

TEST_F (MPEInstrumentTest, TimbreChangeModifiesCorrectNote)
{
    MPEInstrument test;
    test.setZoneLayout (testLayout);

    test.noteOn (3, 60, MPEValue::from7BitInt (100));
    test.noteOn (4, 61, MPEValue::from7BitInt (100));

    test.timbre (4, MPEValue::from7BitInt (100));
    EXPECT_EQ (test.getNote (3, 60).timbre.as7BitInt(), 64);
    EXPECT_EQ (test.getNote (4, 61).timbre.as7BitInt(), 100);
}

TEST_F (MPEInstrumentTest, PressureTracksTheLowestNoteOfTheChannel)
{
    MPEInstrument test;
    test.setZoneLayout (testLayout);
    test.setPressureTrackingMode (MPEInstrument::lowestNoteOnChannel);

    test.noteOn (3, 60, MPEValue::from7BitInt (100));
    test.noteOn (3, 62, MPEValue::from7BitInt (100));
    test.noteOn (3, 61, MPEValue::from7BitInt (100));

    test.pressure (3, MPEValue::from7BitInt (99));

    EXPECT_EQ (test.getNote (3, 60).pressure.as7BitInt(), 99);
    EXPECT_EQ (test.getNote (3, 62).pressure.as7BitInt(), 0);
    EXPECT_EQ (test.getNote (3, 61).pressure.as7BitInt(), 0);
}

TEST_F (MPEInstrumentTest, TimbreTracksTheHighestNoteOfTheChannel)
{
    MPEInstrument test;
    test.setZoneLayout (testLayout);
    test.setTimbreTrackingMode (MPEInstrument::highestNoteOnChannel);

    test.noteOn (3, 60, MPEValue::from7BitInt (100));
    test.noteOn (3, 62, MPEValue::from7BitInt (100));
    test.noteOn (3, 61, MPEValue::from7BitInt (100));

    test.timbre (3, MPEValue::from7BitInt (99));

    EXPECT_EQ (test.getNote (3, 60).timbre.as7BitInt(), 64);
    EXPECT_EQ (test.getNote (3, 62).timbre.as7BitInt(), 99);
    EXPECT_EQ (test.getNote (3, 61).timbre.as7BitInt(), 64);
}

TEST_F (MPEInstrumentTest, PitchbendTracksAllNotesOfTheChannel)
{
    MPEInstrument test;
    test.setZoneLayout (testLayout);
    test.setPitchbendTrackingMode (MPEInstrument::allNotesOnChannel);

    test.noteOn (3, 60, MPEValue::from7BitInt (100));
    test.noteOn (3, 62, MPEValue::from7BitInt (100));
    test.noteOn (4, 61, MPEValue::from7BitInt (100));

    test.pitchbend (3, MPEValue::from14BitInt (9000));

    EXPECT_EQ (test.getNote (3, 60).pitchbend.as14BitInt(), 9000);
    EXPECT_EQ (test.getNote (3, 62).pitchbend.as14BitInt(), 9000);
    EXPECT_EQ (test.getNote (4, 61).pitchbend.as14BitInt(), 8192);
}

TEST_F (MPEInstrumentTest, MasterChannelPressureAppliesToTheNotesOfItsZoneOnly)
{
    MPEInstrument test;
    test.setZoneLayout (testLayout);

    test.noteOn (3, 60, MPEValue::from7BitInt (100));
    test.noteOn (4, 61, MPEValue::from7BitInt (100));
    test.noteOn (12, 62, MPEValue::from7BitInt (100));

    test.pressure (1, MPEValue::from7BitInt (33));

    EXPECT_EQ (test.getNote (3, 60).pressure.as7BitInt(), 33);
    EXPECT_EQ (test.getNote (4, 61).pressure.as7BitInt(), 33);
    EXPECT_EQ (test.getNote (12, 62).pressure.as7BitInt(), 0);
}

TEST_F (MPEInstrumentTest, MasterChannelPitchbendAddsToTheTotalWithoutChangingTheNoteOwnPitchbend)
{
    MPEInstrument test;
    test.setZoneLayout (testLayout);
    test.noteOn (3, 60, MPEValue::from7BitInt (100));

    InstrumentListener listener;
    test.addListener (&listener);

    // The master pitchbend range of a zone is 2 semitones by default
    test.pitchbend (1, MPEValue::from14BitInt (16383));

    const auto note = test.getNote (3, 60);
    EXPECT_EQ (note.pitchbend.as14BitInt(), 8192);
    EXPECT_NEAR (2.0, note.totalPitchbendInSemitones, 1.0e-6);
    EXPECT_EQ (listener.lastNotePitchbendChanged.initialNote, 60);
}

TEST_F (MPEInstrumentTest, PressureAndTimbreControllersCombineIntoFourteenBitValues)
{
    MPEInstrument test;
    test.setZoneLayout (testLayout);
    test.noteOn (3, 60, MPEValue::from7BitInt (100));

    // Without the least significant byte, the most significant one is a 7 bit value
    test.processNextMidiEvent (MidiMessage::controllerEvent (3, 70, 100));
    test.processNextMidiEvent (MidiMessage::controllerEvent (3, 74, 20));
    EXPECT_EQ (test.getNote (3, 60).pressure.as7BitInt(), 100);
    EXPECT_EQ (test.getNote (3, 60).timbre.as7BitInt(), 20);

    test.processNextMidiEvent (MidiMessage::controllerEvent (3, 102, 0x7f));
    test.processNextMidiEvent (MidiMessage::controllerEvent (3, 70, 0x40));
    EXPECT_EQ (test.getNote (3, 60).pressure.as14BitInt(), 0x7f + (0x40 << 7));

    test.processNextMidiEvent (MidiMessage::controllerEvent (3, 106, 0x01));
    test.processNextMidiEvent (MidiMessage::controllerEvent (3, 74, 0x20));
    EXPECT_EQ (test.getNote (3, 60).timbre.as14BitInt(), 0x01 + (0x20 << 7));
}

TEST_F (MPEInstrumentTest, AllNotesOffOnAMasterChannelReleasesTheNotesOfItsZone)
{
    MPEInstrument test;
    test.setZoneLayout (testLayout);

    test.noteOn (3, 60, MPEValue::from7BitInt (100));
    test.noteOn (4, 61, MPEValue::from7BitInt (100));
    test.noteOn (12, 62, MPEValue::from7BitInt (100));

    InstrumentListener listener;
    test.addListener (&listener);

    test.processNextMidiEvent (MidiMessage::allNotesOff (1));

    EXPECT_EQ (test.getNumPlayingNotes(), 1);
    EXPECT_EQ (listener.noteReleasedCallCounter, 2);
    EXPECT_EQ (listener.lastNoteReleased.keyState, MPENote::off);
    EXPECT_TRUE (test.getNote (12, 62).isValid());
}

TEST_F (MPEInstrumentTest, FindsNotesByIndexIDAndRecency)
{
    MPEInstrument test;
    test.setZoneLayout (testLayout);

    test.noteOn (3, 60, MPEValue::from7BitInt (100));
    test.noteOn (3, 64, MPEValue::from7BitInt (100));
    test.noteOn (4, 62, MPEValue::from7BitInt (100));

    const auto first = test.getNote (3, 60);
    const auto last = test.getNote (4, 62);

    EXPECT_EQ (test.getNote (0).initialNote, 60);
    EXPECT_EQ (test.getNote (2).initialNote, 62);

    EXPECT_EQ (test.getNoteWithID (first.noteID).initialNote, 60);
    EXPECT_FALSE (test.getNoteWithID (0).isValid());

    EXPECT_EQ (test.getMostRecentNote (3).initialNote, 64);
    EXPECT_FALSE (test.getMostRecentNote (5).isValid());

    EXPECT_EQ (test.getMostRecentNoteOtherThan (last).initialNote, 64);
    EXPECT_EQ (test.getMostRecentNoteOtherThan (first).initialNote, 62);
}

TEST_F (MPEInstrumentTest, LegacyModeUsesItsChannelAndPitchbendRanges)
{
    MPEInstrument test;
    EXPECT_FALSE (test.isLegacyModeEnabled());

    test.enableLegacyMode (12, Range<int> (1, 9));

    EXPECT_TRUE (test.isLegacyModeEnabled());
    EXPECT_EQ (test.getLegacyModeChannelRange(), Range<int> (1, 9));
    EXPECT_EQ (test.getLegacyModePitchbendRange(), 12);

    // Channels outside of the range play no notes
    test.noteOn (9, 60, MPEValue::from7BitInt (100));
    EXPECT_EQ (test.getNumPlayingNotes(), 0);

    test.noteOn (8, 60, MPEValue::from7BitInt (100));
    EXPECT_EQ (test.getNumPlayingNotes(), 1);

    // The whole pitchbend range is the one of the legacy mode
    test.pitchbend (8, MPEValue::from14BitInt (16383));
    EXPECT_NEAR (12.0, test.getNote (8, 60).totalPitchbendInSemitones, 1.0e-6);

    // Changing a range releases the notes
    test.setLegacyModeChannelRange (Range<int> (1, 17));
    EXPECT_EQ (test.getNumPlayingNotes(), 0);
    EXPECT_EQ (test.getLegacyModeChannelRange(), Range<int> (1, 17));

    test.noteOn (16, 60, MPEValue::from7BitInt (100));
    test.setLegacyModePitchbendRange (24);
    EXPECT_EQ (test.getNumPlayingNotes(), 0);
    EXPECT_EQ (test.getLegacyModePitchbendRange(), 24);
}
