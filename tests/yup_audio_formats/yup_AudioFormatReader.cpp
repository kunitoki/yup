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

#include <yup_audio_formats/yup_audio_formats.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <thread>

using namespace yup;

namespace
{
class MockAudioFormatReader : public AudioFormatReader
{
public:
    MockAudioFormatReader (int numChannelsToUse, int numSamples)
        : AudioFormatReader (nullptr, "MockAudioFormatReader")
        , buffer (numChannelsToUse, numSamples)
    {
        sampleRate = 48000.0;
        bitsPerSample = 32;
        lengthInSamples = numSamples;
        numChannels = numChannelsToUse;
        usesFloatingPointData = true;
    }

    bool readSamples (float* const* destChannels,
                      int numDestChannels,
                      int startOffsetInDestBuffer,
                      int64 startSampleInFile,
                      int numSamples) override
    {
        if (beforeRead && ! beforeRead (startSampleInFile))
            return false;

        if (startSampleInFile < 0 || startSampleInFile + numSamples > lengthInSamples)
            return false;

        const auto channelsToCopy = jmin (numDestChannels, numChannels);

        for (int ch = 0; ch < channelsToCopy; ++ch)
        {
            if (destChannels[ch] == nullptr)
                return false;

            const auto* source = buffer.getReadPointer (ch) + startSampleInFile;
            auto* destination = destChannels[ch] + startOffsetInDestBuffer;
            std::copy (source, source + numSamples, destination);
        }

        return true;
    }

    AudioBuffer<float> buffer;
    std::function<bool (int64)> beforeRead;
};

static void fillChannel (AudioBuffer<float>& buffer, int channel, std::initializer_list<float> values)
{
    auto* data = buffer.getWritePointer (channel);

    int index = 0;
    for (float value : values)
        data[index++] = value;
}
} // namespace

TEST (AudioFormatReaderTests, CopiesDecodedChannelEvenWhenFirstOutputIsSkipped)
{
    MockAudioFormatReader reader (1, 1);
    reader.buffer.setSample (0, 0, 0.75f);
    float sample = 0.0f;
    float* channels[] = { nullptr, &sample };
    ASSERT_TRUE (reader.read (channels, 2, 0, 1, true));
    EXPECT_FLOAT_EQ (sample, 0.75f);
}

TEST (AudioFormatReaderTests, ReadCopiesMonoSourceToAllDestinationChannels)
{
    MockAudioFormatReader reader (1, 4);
    fillChannel (reader.buffer, 0, { 0.1f, -0.25f, 0.75f, 0.0f });

    AudioBuffer<float> destination (3, 4);
    destination.clear();

    EXPECT_TRUE (reader.read (&destination, 0, 4, 0, true, false));

    for (int channel = 0; channel < destination.getNumChannels(); ++channel)
    {
        for (int sample = 0; sample < destination.getNumSamples(); ++sample)
            EXPECT_FLOAT_EQ (reader.buffer.getSample (0, sample), destination.getSample (channel, sample));
    }
}

TEST (AudioFormatReaderTests, ReadIntoBufferCopiesAllMultichannelSourceChannels)
{
    MockAudioFormatReader reader (4, 2);
    for (int channel = 0; channel < 4; ++channel)
        fillChannel (reader.buffer, channel, { static_cast<float> (channel + 1), -static_cast<float> (channel + 1) });

    AudioBuffer<float> destination (4, 3);
    destination.clear();

    EXPECT_TRUE (reader.read (&destination, 1, 2, 0, true, true));

    for (int channel = 0; channel < 4; ++channel)
    {
        EXPECT_FLOAT_EQ (0.0f, destination.getSample (channel, 0));
        EXPECT_FLOAT_EQ (static_cast<float> (channel + 1), destination.getSample (channel, 1));
        EXPECT_FLOAT_EQ (-static_cast<float> (channel + 1), destination.getSample (channel, 2));
    }
}

TEST (AudioFormatReaderTests, ReadIntoChannelPointersCopiesSourceData)
{
    MockAudioFormatReader reader (2, 4);
    fillChannel (reader.buffer, 0, { 0.1f, -0.25f, 0.75f, 0.0f });
    fillChannel (reader.buffer, 1, { -0.5f, 0.2f, 0.3f, -0.9f });

    AudioBuffer<float> destination (2, 3);
    destination.clear();

    EXPECT_TRUE (reader.read (destination.getArrayOfWritePointers(), 2, 1, 3));

    for (int channel = 0; channel < 2; ++channel)
    {
        for (int sample = 0; sample < 3; ++sample)
            EXPECT_FLOAT_EQ (reader.buffer.getSample (channel, sample + 1), destination.getSample (channel, sample));
    }
}

TEST (AudioFormatReaderTests, ReadIntoChannelPointersFillsLeftoverChannels)
{
    MockAudioFormatReader reader (1, 4);
    fillChannel (reader.buffer, 0, { 0.1f, -0.25f, 0.75f, 0.5f });

    AudioBuffer<float> copied (3, 4);
    copied.clear();
    EXPECT_TRUE (reader.read (copied.getArrayOfWritePointers(), 3, 0, 4, true));

    AudioBuffer<float> cleared (2, 4);
    for (int channel = 0; channel < 2; ++channel)
        std::fill_n (cleared.getWritePointer (channel), 4, 1.0f);
    EXPECT_TRUE (reader.read (cleared.getArrayOfWritePointers(), 2, 0, 4, false));

    for (int sample = 0; sample < 4; ++sample)
    {
        for (int channel = 0; channel < 3; ++channel)
            EXPECT_FLOAT_EQ (reader.buffer.getSample (0, sample), copied.getSample (channel, sample));

        EXPECT_FLOAT_EQ (reader.buffer.getSample (0, sample), cleared.getSample (0, sample));
        EXPECT_FLOAT_EQ (0.0f, cleared.getSample (1, sample));
    }
}

TEST (AudioFormatReaderTests, ReadClearsDestinationWhenNoChannelsAreRequested)
{
    MockAudioFormatReader reader (2, 4);
    fillChannel (reader.buffer, 0, { 0.1f, -0.25f, 0.75f, 0.0f });
    fillChannel (reader.buffer, 1, { -0.8f, 0.5f, 0.2f, -0.1f });

    AudioBuffer<float> destination (2, 4);
    destination.fill (1.0f);

    EXPECT_TRUE (reader.read (&destination, 0, 4, 0, false, false));

    for (int channel = 0; channel < destination.getNumChannels(); ++channel)
    {
        for (int sample = 0; sample < destination.getNumSamples(); ++sample)
            EXPECT_FLOAT_EQ (0.0f, destination.getSample (channel, sample));
    }
}

TEST (AudioFormatReaderTests, ReadMaxLevelsReturnsChannelExtremes)
{
    MockAudioFormatReader reader (2, 4);
    fillChannel (reader.buffer, 0, { 0.1f, -0.4f, 0.25f, 0.05f });
    fillChannel (reader.buffer, 1, { -0.9f, 0.2f, 0.6f, -0.1f });

    Range<float> levels[2];
    reader.readMaxLevels (0, 4, levels, 2);

    EXPECT_NEAR (-0.4f, levels[0].getStart(), 1.0e-6f);
    EXPECT_NEAR (0.25f, levels[0].getEnd(), 1.0e-6f);
    EXPECT_NEAR (-0.9f, levels[1].getStart(), 1.0e-6f);
    EXPECT_NEAR (0.6f, levels[1].getEnd(), 1.0e-6f);
}

TEST (AudioFormatReaderTests, LevelsDoNotIncludeSilenceUnlessPresent)
{
    MockAudioFormatReader reader (2, 4097);
    reader.buffer.fill (0.25f);
    std::fill_n (reader.buffer.getWritePointer (1), 4097, -0.75f);
    reader.buffer.setSample (0, 4096, 0.75f);

    Range<float> levels[2];
    reader.readMaxLevels (0, 4097, levels, 2);
    EXPECT_EQ (levels[0], Range<float> (0.25f, 0.75f));
    EXPECT_EQ (levels[1], Range<float> (-0.75f, -0.75f));

    float leftMin, leftMax, rightMin, rightMax;
    reader.readMaxLevels (0, 4097, leftMin, leftMax, rightMin, rightMax);
    EXPECT_FLOAT_EQ (leftMin, 0.25f);
    EXPECT_FLOAT_EQ (leftMax, 0.75f);
    EXPECT_FLOAT_EQ (rightMin, -0.75f);
    EXPECT_FLOAT_EQ (rightMax, -0.75f);
}

TEST (AudioFormatReaderTests, LevelScansStopAtTheLastAvailableFrame)
{
    MockAudioFormatReader reader (1, 4097);
    reader.buffer.fill (0.25f);
    reader.buffer.setSample (0, 4096, -0.75f);

    Range<float> levels[] { { 1.0f, 2.0f }, { 1.0f, 2.0f } };
    reader.readMaxLevels (0, 5000, levels, 2);
    EXPECT_EQ (levels[0], Range<float> (-0.75f, 0.25f));
    EXPECT_EQ (levels[1], Range<float>());
    EXPECT_EQ (4096, reader.searchForLevel (0, 5000, 0.7, 0.8, 1));
    EXPECT_EQ (-1, reader.searchForLevel (4096, 32, 0.0, 0.0, 1));
    EXPECT_EQ (-1, reader.searchForLevel (0, 1, 0.0, 1.0, 0));
}

TEST (AudioFormatReaderTests, LevelSearchCountsSingleHitsAndRunsAcrossChunks)
{
    MockAudioFormatReader reader (1, 4100);
    reader.buffer.clear();
    reader.buffer.setSample (0, 4095, 0.6f);
    reader.buffer.setSample (0, 4096, -0.6f);
    reader.buffer.setSample (0, 4099, 0.8f);
    EXPECT_EQ (4095, reader.searchForLevel (0, 4100, 0.5, 0.7, 2));
    EXPECT_EQ (4099, reader.searchForLevel (0, 4100, 0.75, 1.0, 1));
}

TEST (AudioFormatReaderTests, SearchForLevelFindsFirstMatchingRun)
{
    MockAudioFormatReader reader (2, 5);
    fillChannel (reader.buffer, 0, { 0.1f, 0.55f, -0.6f, 0.2f, 0.1f });
    fillChannel (reader.buffer, 1, { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f });

    EXPECT_EQ (1, reader.searchForLevel (0, 5, 0.5, 0.7, 2));
    EXPECT_EQ (-1, reader.searchForLevel (0, 5, 0.8, 0.9, 1));
}

TEST (AudioFormatReaderTests, SearchForLevelChecksAllChannels)
{
    MockAudioFormatReader reader (3, 4);
    reader.buffer.clear();
    fillChannel (reader.buffer, 2, { 0.0f, 0.6f, 0.6f, 0.0f });

    EXPECT_EQ (1, reader.searchForLevel (0, 4, 0.5, 0.7, 2));
}

TEST (AudioFormatReaderTests, GetChannelLayoutMatchesChannelCount)
{
    MockAudioFormatReader monoReader (1, 1);
    MockAudioFormatReader stereoReader (2, 1);
    MockAudioFormatReader surroundReader (4, 1);

    EXPECT_EQ (AudioChannelSet::mono(), monoReader.getChannelLayout());
    EXPECT_EQ (AudioChannelSet::stereo(), stereoReader.getChannelLayout());
    EXPECT_EQ (AudioChannelSet::discreteChannels (4), surroundReader.getChannelLayout());
}

TEST (AudioFormatReaderTests, MetadataAttributesAreAccessible)
{
    MockAudioFormatReader reader (2, 100);

    EXPECT_DOUBLE_EQ (48000.0, reader.sampleRate);
    EXPECT_EQ (32u, reader.bitsPerSample);
    EXPECT_EQ (100, (int) reader.lengthInSamples);
    EXPECT_EQ (2u, reader.numChannels);
    EXPECT_TRUE (reader.usesFloatingPointData);
}

TEST (AudioFormatReaderTests, ReadWithStartOffsetInDestinationBuffer)
{
    MockAudioFormatReader reader (1, 3);
    fillChannel (reader.buffer, 0, { 0.1f, 0.2f, 0.3f });

    AudioBuffer<float> destination (1, 6);
    destination.clear();

    // Read 3 samples starting at dest offset 2
    EXPECT_TRUE (reader.read (&destination, 2, 3, 0, true, false));

    EXPECT_FLOAT_EQ (destination.getSample (0, 0), 0.0f); // before offset untouched
    EXPECT_FLOAT_EQ (destination.getSample (0, 1), 0.0f);
    EXPECT_FLOAT_EQ (destination.getSample (0, 2), 0.1f);
    EXPECT_FLOAT_EQ (destination.getSample (0, 3), 0.2f);
    EXPECT_FLOAT_EQ (destination.getSample (0, 4), 0.3f);
    EXPECT_FLOAT_EQ (destination.getSample (0, 5), 0.0f);
}

TEST (AudioFormatReaderTests, SelectsRightChannelWithoutPassingNullStorageToDecoder)
{
    MockAudioFormatReader reader (2, 2);
    fillChannel (reader.buffer, 0, { 0.1f, 0.2f });
    fillChannel (reader.buffer, 1, { -0.5f, -0.75f });
    AudioBuffer<float> destination (2, 4);
    destination.fill (1.0f);
    ASSERT_TRUE (reader.read (&destination, 1, 2, 0, false, true));
    for (int ch = 0; ch < 2; ++ch)
    {
        EXPECT_FLOAT_EQ (1.0f, destination.getSample (ch, 0));
        EXPECT_FLOAT_EQ (-0.5f, destination.getSample (ch, 1));
        EXPECT_FLOAT_EQ (-0.75f, destination.getSample (ch, 2));
        EXPECT_FLOAT_EQ (1.0f, destination.getSample (ch, 3));
    }

    AudioBuffer<float> mono (1, 2);
    ASSERT_TRUE (reader.read (&mono, 0, 2, 0, true, true));
    EXPECT_FLOAT_EQ (-0.2f, mono.getSample (0, 0));
    EXPECT_FLOAT_EQ (-0.275f, mono.getSample (0, 1));
}

TEST (AudioFormatReaderTests, ReadOutOfRangeReturnsFalse)
{
    MockAudioFormatReader reader (1, 4);
    fillChannel (reader.buffer, 0, { 0.1f, 0.2f, 0.3f, 0.4f });

    AudioBuffer<float> destination (1, 4);
    destination.clear();

    // Request samples beyond length
    EXPECT_FALSE (reader.read (&destination, 0, 4, 2, true, false));
}

TEST (AudioFormatReaderSourceTests, SeekDuringDecodeAppliesToTheNextBlock)
{
    for (const bool looping : { false, true })
    {
        MockAudioFormatReader reader (1, 8);
        fillChannel (reader.buffer, 0, { 0, 1, 2, 3, 4, 5, 6, 7 });
        AudioFormatReaderSource source (&reader, false);
        source.setLooping (looping);
        AudioBuffer<float> output (1, 2);
        WaitableEvent entered, resume;
        reader.beforeRead = [&] (int64)
        {
            entered.signal();
            return resume.wait (2000);
        };

        std::thread render ([&] { source.getNextAudioBlock (AudioSourceChannelInfo (output)); });
        EXPECT_TRUE (entered.wait (2000));
        source.setNextReadPosition (5);
        resume.signal();
        render.join();
        EXPECT_FLOAT_EQ (output.getSample (0, 1), 1.0f);
        EXPECT_EQ (source.getNextReadPosition(), 5);

        reader.beforeRead = nullptr;
        source.getNextAudioBlock (AudioSourceChannelInfo (output));
        EXPECT_FLOAT_EQ (output.getSample (0, 0), 5.0f);
    }
}

TEST (AudioFormatReaderSourceTests, FailedSpanIsSilentWithoutClearingItsNeighbours)
{
    MockAudioFormatReader reader (1, 4);
    reader.buffer.fill (0.5f);
    AudioFormatReaderSource source (&reader, false);
    AudioBuffer<float> output (2, 10);
    for (const bool looping : { false, true })
    {
        output.fill (1.0f);
        source.setNextReadPosition (2);
        source.setLooping (looping);
        reader.beforeRead = [looping] (int64 start) { return looping && start != 0; };
        source.getNextAudioBlock ({ &output, 1, 6 });
        for (int ch = 0; ch < 2; ++ch)
        {
            EXPECT_FLOAT_EQ (output.getSample (ch, 0), 1.0f);
            EXPECT_FLOAT_EQ (output.getSample (ch, 1), looping ? 0.5f : 0.0f);
            EXPECT_FLOAT_EQ (output.getSample (ch, 2), looping ? 0.5f : 0.0f);
            for (int i = 3; i < 7; ++i)
                EXPECT_FLOAT_EQ (output.getSample (ch, i), 0.0f);
            EXPECT_FLOAT_EQ (output.getSample (ch, 7), 1.0f);
        }
        EXPECT_EQ (source.getNextReadPosition(), looping ? 0 : 4);
    }
}

TEST (AudioFormatReaderSourceTests, LoopingSourceShorterThanBlockWrapsWithinBuffer)
{
    MockAudioFormatReader reader (1, 10);
    for (int sample = 0; sample < 10; ++sample)
        reader.buffer.setSample (0, sample, (float) (sample + 1));

    AudioFormatReaderSource source (&reader, false);
    source.setLooping (true);

    AudioBuffer<float> destination (1, 512);

    for (int block = 0; block < 4; ++block)
    {
        destination.clear();
        source.getNextAudioBlock (AudioSourceChannelInfo (destination));

        const auto blockStart = (int64) block * 512;
        for (int sample = 0; sample < 512; ++sample)
            EXPECT_FLOAT_EQ ((float) ((blockStart + sample) % 10 + 1), destination.getSample (0, sample));

        EXPECT_EQ ((blockStart + 512) % 10, source.getNextReadPosition());
    }
}

TEST (AudioFormatReaderSourceTests, LoopingSourceWrapsPositionBeyondLength)
{
    MockAudioFormatReader reader (1, 4);
    fillChannel (reader.buffer, 0, { 0.1f, 0.2f, 0.3f, 0.4f });

    AudioFormatReaderSource source (&reader, false);
    source.setLooping (true);
    source.setNextReadPosition (10);
    EXPECT_EQ (2, source.getNextReadPosition());

    AudioBuffer<float> destination (1, 3);
    source.getNextAudioBlock (AudioSourceChannelInfo (destination));

    EXPECT_FLOAT_EQ (0.3f, destination.getSample (0, 0));
    EXPECT_FLOAT_EQ (0.4f, destination.getSample (0, 1));
    EXPECT_FLOAT_EQ (0.1f, destination.getSample (0, 2));
    EXPECT_EQ (1, source.getNextReadPosition());
}

TEST (AudioFormatReaderSourceTests, NonLoopingSourcePastEndProducesSilence)
{
    MockAudioFormatReader reader (1, 4);
    fillChannel (reader.buffer, 0, { 0.1f, 0.2f, 0.3f, 0.4f });

    AudioFormatReaderSource source (&reader, false);
    source.setNextReadPosition (100);

    AudioBuffer<float> destination (1, 8);
    destination.fill (1.0f);
    source.getNextAudioBlock (AudioSourceChannelInfo (destination));

    for (int sample = 0; sample < 8; ++sample)
        EXPECT_FLOAT_EQ (0.0f, destination.getSample (0, sample));
}

TEST (AudioFormatReaderSourceTests, NonLoopingSourceClearsAfterEnd)
{
    MockAudioFormatReader reader (1, 4);
    fillChannel (reader.buffer, 0, { 0.1f, 0.2f, 0.3f, 0.4f });

    AudioFormatReaderSource source (&reader, false);
    source.setNextReadPosition (2);

    AudioBuffer<float> destination (1, 6);
    destination.fill (1.0f);
    source.getNextAudioBlock (AudioSourceChannelInfo (destination));

    EXPECT_FLOAT_EQ (0.3f, destination.getSample (0, 0));
    EXPECT_FLOAT_EQ (0.4f, destination.getSample (0, 1));
    for (int sample = 2; sample < 6; ++sample)
        EXPECT_FLOAT_EQ (0.0f, destination.getSample (0, sample));

    EXPECT_EQ (4, source.getNextReadPosition());
}
