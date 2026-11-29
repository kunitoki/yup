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

#include <gtest/gtest.h>

#include <yup_audio_basics/yup_audio_basics.h>

using namespace yup;

class IIRFilterAudioSourceTests : public ::testing::Test
{
protected:
    /** Fills its blocks with a constant level, and keeps what the filter forwards to it. */
    struct ConstantSource : AudioSource
    {
        void prepareToPlay (int samplesPerBlockExpected, double sampleRateToUse) override
        {
            preparedBlockSize = samplesPerBlockExpected;
            preparedSampleRate = sampleRateToUse;
        }

        void releaseResources() override { released = true; }

        void getNextAudioBlock (const AudioSourceChannelInfo& info) override
        {
            for (int channel = 0; channel < info.buffer->getNumChannels(); ++channel)
                FloatVectorOperations::fill (info.buffer->getWritePointer (channel, info.startSample), level, info.numSamples);
        }

        float level = 0.5f;
        int preparedBlockSize = 0;
        double preparedSampleRate = 0.0;
        bool released = false;
    };

    /** Pulls blocks of the constant input through the filter, returning the last one. */
    AudioBuffer<float> process (int numChannels = 2, int numBlocks = 8)
    {
        AudioBuffer<float> buffer (numChannels, blockSize);

        for (int i = 0; i < numBlocks; ++i)
        {
            buffer.clear();
            filterSource.getNextAudioBlock (AudioSourceChannelInfo (buffer));
        }

        return buffer;
    }

    static constexpr int blockSize = 512;
    static constexpr double sampleRate = 44100.0;

    ConstantSource input;
    IIRFilterAudioSource filterSource { &input, false };
};

TEST_F (IIRFilterAudioSourceTests, PassesTheInputThroughUntilCoefficientsAreSet)
{
    const auto output = process();

    EXPECT_FLOAT_EQ (0.5f, output.getSample (0, 0));
    EXPECT_FLOAT_EQ (0.5f, output.getSample (1, blockSize - 1));
}

TEST_F (IIRFilterAudioSourceTests, HighPassRemovesAConstantInput)
{
    filterSource.setCoefficients (IIRCoefficients::makeHighPass (sampleRate, 1000.0));

    const auto output = process();

    EXPECT_NEAR (0.0f, output.getSample (0, blockSize - 1), 1.0e-3f);
    EXPECT_NEAR (0.0f, output.getSample (1, blockSize - 1), 1.0e-3f);
}

TEST_F (IIRFilterAudioSourceTests, LowPassKeepsAConstantInput)
{
    filterSource.setCoefficients (IIRCoefficients::makeLowPass (sampleRate, 1000.0));

    const auto output = process();

    EXPECT_NEAR (0.5f, output.getSample (0, blockSize - 1), 1.0e-3f);
    EXPECT_NEAR (0.5f, output.getSample (1, blockSize - 1), 1.0e-3f);
}

TEST_F (IIRFilterAudioSourceTests, MakeInactivePassesTheInputThroughAgain)
{
    filterSource.setCoefficients (IIRCoefficients::makeHighPass (sampleRate, 1000.0));
    process();

    filterSource.makeInactive();

    EXPECT_FLOAT_EQ (0.5f, process().getSample (0, blockSize - 1));
}

TEST_F (IIRFilterAudioSourceTests, FiltersEveryChannelOfABufferWiderThanStereo)
{
    filterSource.setCoefficients (IIRCoefficients::makeHighPass (sampleRate, 1000.0));

    const auto output = process (4);

    for (int channel = 0; channel < 4; ++channel)
        EXPECT_NEAR (0.0f, output.getSample (channel, blockSize - 1), 1.0e-3f) << channel;
}

TEST_F (IIRFilterAudioSourceTests, ForwardsPrepareAndReleaseToTheInput)
{
    filterSource.prepareToPlay (256, 48000.0);

    EXPECT_EQ (256, input.preparedBlockSize);
    EXPECT_DOUBLE_EQ (48000.0, input.preparedSampleRate);
    EXPECT_FALSE (input.released);

    filterSource.releaseResources();

    EXPECT_TRUE (input.released);
}

TEST_F (IIRFilterAudioSourceTests, PrepareToPlayResetsTheFilterState)
{
    filterSource.setCoefficients (IIRCoefficients::makeHighPass (sampleRate, 1000.0));

    // Once settled on the constant input, the high pass keeps giving silence
    process();
    EXPECT_NEAR (0.0f, process (2, 1).getSample (0, 0), 1.0e-3f);

    // With its state cleared, the filter sees the constant input as a step again
    filterSource.prepareToPlay (blockSize, sampleRate);
    EXPECT_GT (process (2, 1).getSample (0, 0), 0.1f);
}
