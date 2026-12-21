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

#include <yup_audio_devices/yup_audio_devices.h>
#include <gtest/gtest.h>

using namespace yup;

class AudioTransportSourceTests : public ::testing::Test
{
protected:
    struct Source : MemoryAudioSource
    {
        explicit Source (AudioBuffer<float>& data)
            : MemoryAudioSource (data, false)
        {
        }

        void prepareToPlay (int size, double rate) override
        {
            MemoryAudioSource::prepareToPlay (size, rate);
            blockSize = size;
            sampleRate = rate;
        }

        int blockSize = 0;
        double sampleRate = 0;
    };

    AudioBuffer<float> data { 1, 67 }, output { 1, 64 };
    Source source { data };
    AudioTransportSource transport;
};

TEST_F (AudioTransportSourceTests, ReplacementWaitsForRestart)
{
    AudioBuffer<float> otherData (1, 128);
    otherData.fill (0.5f);
    MemoryAudioSource other (otherData, false);
    data.fill (0.75f);
    transport.prepareToPlay (64, 48000);
    transport.setSource (&other);
    transport.start();
    transport.getNextAudioBlock (AudioSourceChannelInfo (output));
    transport.setSource (&source);
    transport.getNextAudioBlock (AudioSourceChannelInfo (output));
    EXPECT_EQ (output.getMagnitude (0, 64), 0.0f);
    EXPECT_EQ (source.getNextReadPosition(), 0);
    transport.start();
    transport.getNextAudioBlock (AudioSourceChannelInfo (output));
    EXPECT_FLOAT_EQ (output.getSample (0, 0), 0.75f);
}

TEST_F (AudioTransportSourceTests, LookaheadDoesNotConsumeTheTail)
{
    data.clear();
    data.setSample (0, 66, 1.0f);
    transport.setSource (&source, 0, nullptr, 48000, 1);
    transport.prepareToPlay (64, 48000);
    transport.start();
    transport.getNextAudioBlock (AudioSourceChannelInfo (output));
    EXPECT_FALSE (transport.hasStreamFinished());
    EXPECT_TRUE (transport.isPlaying());
    EXPECT_EQ (transport.getNextReadPosition(), 64);
    transport.getNextAudioBlock (AudioSourceChannelInfo (output));
    EXPECT_FLOAT_EQ (output.getSample (0, 2), 1.0f);
    EXPECT_EQ (transport.getNextReadPosition(), 67);
    EXPECT_TRUE (transport.hasStreamFinished());
    EXPECT_FALSE (transport.isPlaying());
}

TEST_F (AudioTransportSourceTests, FractionalLengthIncludesFinalOutputFrame)
{
    data.fill (0.5f);
    transport.setSource (&source, 0, nullptr, 48000, 1);
    transport.prepareToPlay (64, 24000);
    EXPECT_EQ (transport.getTotalLength(), 34);
    transport.start();
    transport.getNextAudioBlock ({ &output, 0, 33 });
    EXPECT_FALSE (transport.hasStreamFinished());
    transport.getNextAudioBlock ({ &output, 0, 1 });
    EXPECT_GT (output.getSample (0, 0), 0.0f);
    EXPECT_TRUE (transport.hasStreamFinished());
    EXPECT_EQ (transport.getNextReadPosition(), 34);
}

TEST_F (AudioTransportSourceTests, PreparesAtSourceRateInEitherOrderAndOnRateChange)
{
    transport.setSource (&source, 0, nullptr, 24000, 1);
    transport.prepareToPlay (256, 48000);
    EXPECT_EQ (source.blockSize, 128);
    EXPECT_EQ (source.sampleRate, 24000);
    transport.prepareToPlay (256, 96000);
    EXPECT_EQ (source.blockSize, 64);
    EXPECT_EQ (source.sampleRate, 24000);
    transport.setSource (&source, 0, nullptr, 48000, 1);
    EXPECT_EQ (source.blockSize, 128);
    EXPECT_EQ (source.sampleRate, 48000);
}

TEST_F (AudioTransportSourceTests, SeekFlushesLookaheadAndLoopPositionTracksOutput)
{
    data.clear();
    source.setLooping (true);
    transport.setSource (&source, 0, nullptr, 24000, 1);
    transport.prepareToPlay (64, 48000);
    transport.start();
    transport.getNextAudioBlock (AudioSourceChannelInfo (output));
    transport.setNextReadPosition (130);
    transport.getNextAudioBlock (AudioSourceChannelInfo (output));
    EXPECT_EQ (transport.getNextReadPosition(), 60);
    EXPECT_FALSE (transport.hasStreamFinished());
    transport.prepareToPlay (64, 24000);
    EXPECT_EQ (source.getNextReadPosition(), 30);
    EXPECT_EQ (transport.getNextReadPosition(), 30);
}
