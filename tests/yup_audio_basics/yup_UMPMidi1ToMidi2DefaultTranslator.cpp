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

#include <yup_audio_basics/yup_audio_basics.h>

#include <gtest/gtest.h>

using namespace yup;
using namespace yup::ump;

class UMPMidi1ToMidi2DefaultTranslatorTests : public ::testing::Test
{
protected:
    using Words = std::vector<uint32>;

    /** Feeds single word MIDI 1 packets to the translator, returning the words it emitted. */
    Words translate (std::initializer_list<uint32> midi1Words)
    {
        Words result;

        for (const auto word : midi1Words)
        {
            const PacketX1 packet { word };

            translator.dispatch (View (packet.data()), [&result] (const View& view)
            {
                result.insert (result.end(), view.begin(), view.end());
            });
        }

        return result;
    }

    static Words toMidi1 (const Words& midi2Words)
    {
        Words result;

        Conversion::midi2ToMidi1DefaultTranslation (View (midi2Words.data()), [&result] (const View& view)
        {
            result.insert (result.end(), view.begin(), view.end());
        });

        return result;
    }

    Midi1ToMidi2DefaultTranslator translator;
};

TEST_F (UMPMidi1ToMidi2DefaultTranslatorTests, NoteOnWidensVelocityTo16Bits)
{
    EXPECT_EQ ((Words { 0x45924000, 0xc9240000 }), translate ({ 0x25924064 }));
    EXPECT_EQ ((Words { 0x40904000, 0x80000000 }), translate ({ 0x20904040 }));
}

TEST_F (UMPMidi1ToMidi2DefaultTranslatorTests, NoteOnWithZeroVelocityBecomesNoteOff)
{
    EXPECT_EQ ((Words { 0x43835100, 0x00000000 }), translate ({ 0x23935100 }));
}

TEST_F (UMPMidi1ToMidi2DefaultTranslatorTests, NoteOffKeepsItsVelocity)
{
    EXPECT_EQ ((Words { 0x41831000, 0x40000000 }), translate ({ 0x21831020 }));
}

TEST_F (UMPMidi1ToMidi2DefaultTranslatorTests, PolyPressureWidensTo32Bits)
{
    EXPECT_EQ ((Words { 0x40af7300, 0x60000000 }), translate ({ 0x20af7330 }));
}

TEST_F (UMPMidi1ToMidi2DefaultTranslatorTests, ControlChangeWidensTo32Bits)
{
    EXPECT_EQ ((Words { 0x49b10700, 0xffffffff }), translate ({ 0x29b1077f }));
}

TEST_F (UMPMidi1ToMidi2DefaultTranslatorTests, ChannelPressureWidensTo32Bits)
{
    EXPECT_EQ ((Words { 0x40df0000, 0x60000000 }), translate ({ 0x20df3000 }));
}

TEST_F (UMPMidi1ToMidi2DefaultTranslatorTests, PitchBendCombinesBothBytes)
{
    EXPECT_EQ ((Words { 0x40e80000, 0x80000000 }), translate ({ 0x20e80040 }));
    EXPECT_EQ ((Words { 0x40e80000, 0xffffffff }), translate ({ 0x20e87f7f }));
    EXPECT_EQ ((Words { 0x40e80000, 0x00000000 }), translate ({ 0x20e80000 }));
}

TEST_F (UMPMidi1ToMidi2DefaultTranslatorTests, ProgramChangeWithoutBankHasNoBankFlag)
{
    EXPECT_EQ ((Words { 0x41c30000, 0x56000000 }), translate ({ 0x21c35600 }));
}

TEST_F (UMPMidi1ToMidi2DefaultTranslatorTests, BankSelectIsHeldUntilTheProgramChange)
{
    EXPECT_TRUE (translate ({ 0x21b30012, 0x21b32034 }).empty());
    EXPECT_EQ ((Words { 0x41c30001, 0x56001234 }), translate ({ 0x21c35600 }));
}

TEST_F (UMPMidi1ToMidi2DefaultTranslatorTests, BankSelectAppliesOnlyToItsGroupAndChannel)
{
    EXPECT_TRUE (translate ({ 0x21b30012, 0x21b32034 }).empty());

    EXPECT_EQ ((Words { 0x41c40000, 0x56000000 }), translate ({ 0x21c45600 }));
    EXPECT_EQ ((Words { 0x42c30000, 0x56000000 }), translate ({ 0x22c35600 }));
}

TEST_F (UMPMidi1ToMidi2DefaultTranslatorTests, RegisteredParameterIsEmittedOnceComplete)
{
    EXPECT_TRUE (translate ({ 0x22b16501, 0x22b16406, 0x22b10640 }).empty());
    EXPECT_EQ ((Words { 0x42210106, 0x80000000 }), translate ({ 0x22b12600 }));
}

TEST_F (UMPMidi1ToMidi2DefaultTranslatorTests, AssignableParameterIsEmittedOnceComplete)
{
    EXPECT_EQ ((Words { 0x40327f01, 0xffffffff }), translate ({ 0x20b2637f, 0x20b26201, 0x20b2067f, 0x20b2267f }));
}

TEST_F (UMPMidi1ToMidi2DefaultTranslatorTests, ParameterControllersOutOfOrderEmitNothing)
{
    EXPECT_TRUE (translate ({ 0x20b06501, 0x20b00640, 0x20b06406, 0x20b02600 }).empty());
}

TEST_F (UMPMidi1ToMidi2DefaultTranslatorTests, ParameterMessagesOfDifferentChannelsDoNotMix)
{
    EXPECT_EQ ((Words { 0x40210106, 0x80000000 }),
               translate ({ 0x20b16501, 0x20b2637f, 0x20b16406, 0x20b26201, 0x20b10640, 0x20b12600 }));
}

TEST_F (UMPMidi1ToMidi2DefaultTranslatorTests, OtherMessageTypesPassThrough)
{
    EXPECT_EQ ((Words { 0x10f80000 }), translate ({ 0x10f80000 }));
}

TEST_F (UMPMidi1ToMidi2DefaultTranslatorTests, ResetForgetsBanksAndPartialParameters)
{
    EXPECT_TRUE (translate ({ 0x21b30012, 0x22b16501, 0x22b16406 }).empty());

    translator.reset();

    EXPECT_TRUE (translate ({ 0x22b10640, 0x22b12600 }).empty());
    EXPECT_EQ ((Words { 0x41c30000, 0x56000000 }), translate ({ 0x21c35600 }));
}

TEST_F (UMPMidi1ToMidi2DefaultTranslatorTests, ChannelVoiceMessagesSurviveTheRoundTripToMidi1)
{
    for (const uint32 status : { 0x8, 0x9, 0xa, 0xb, 0xc, 0xd, 0xe })
    {
        const auto hasTwoDataBytes = status != 0xc && status != 0xd;

        for (const uint32 data1 : { 0x01, 0x07, 0x40, 0x7f })
        {
            for (const uint32 data2 : { 0x01, 0x40, 0x7f })
            {
                const auto midi1 = 0x27000000u | (status << 20) | (data1 << 8) | (hasTwoDataBytes ? data2 : 0u);

                const auto midi2 = translate ({ midi1 });
                ASSERT_EQ (2u, midi2.size());

                EXPECT_EQ ((Words { midi1 }), toMidi1 (midi2));
            }
        }
    }
}
