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
#include <bit>
#include <array>
#include <cstdint>

using namespace yup;

namespace
{
class WriterTestAudioFormatReader : public AudioFormatReader
{
public:
    WriterTestAudioFormatReader (int numChannelsToUse, int numSamples)
        : AudioFormatReader (nullptr, "MockAudioFormatReader")
        , buffer (numChannelsToUse, numSamples)
    {
        sampleRate = 44100.0;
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
        if (startSampleInFile < 0 || startSampleInFile + numSamples > lengthInSamples)
            return false;

        const auto channelsToCopy = jmin (numDestChannels, numChannels);

        for (int ch = 0; ch < channelsToCopy; ++ch)
        {
            if (destChannels[ch] == nullptr)
                continue;

            const auto* source = buffer.getReadPointer (ch) + startSampleInFile;
            auto* destination = destChannels[ch] + startOffsetInDestBuffer;
            std::copy (source, source + numSamples, destination);
        }

        return true;
    }

    AudioBuffer<float> buffer;
};

class MockAudioFormatWriter : public AudioFormatWriter
{
public:
    MockAudioFormatWriter (int numChannelsToUse, int bitsPerSampleToUse, double sampleRateToUse = 44100.0)
        : AudioFormatWriter (nullptr, "MockAudioFormatWriter", sampleRateToUse, numChannelsToUse, bitsPerSampleToUse)
    {
    }

    bool write (const float* const* samplesToWrite, int numSamples) override
    {
        if (writtenSamples.size() != static_cast<size_t> (getNumChannels()))
            writtenSamples.resize (static_cast<size_t> (getNumChannels()));

        for (int channel = 0; channel < getNumChannels(); ++channel)
            writtenSamples[static_cast<size_t> (channel)].insert (writtenSamples[static_cast<size_t> (channel)].end(),
                                                                  samplesToWrite[channel],
                                                                  samplesToWrite[channel] + numSamples);

        ++writeCalls;
        lastNumSamples = numSamples;
        return true;
    }

    void reset()
    {
        writeCalls = 0;
        lastNumSamples = 0;
        writtenSamples.clear();
    }

    int writeCalls = 0;
    int lastNumSamples = 0;
    std::vector<std::vector<float>> writtenSamples;
};

class CountingAudioFormatWriter : public AudioFormatWriter
{
public:
    explicit CountingAudioFormatWriter (std::atomic<int>& samplesWrittenToUse)
        : AudioFormatWriter (nullptr, "CountingAudioFormatWriter", 44100.0, 2, 32)
        , samplesWritten (samplesWrittenToUse)
    {
    }

    bool write (const float* const*, int numSamples) override
    {
        samplesWritten += numSamples;
        return true;
    }

    std::atomic<int>& samplesWritten;
};

static void fillWriterChannel (AudioBuffer<float>& buffer, int channel, std::initializer_list<float> values)
{
    auto* data = buffer.getWritePointer (channel);

    int index = 0;
    for (float value : values)
        data[index++] = value;
}

static void expectFloatArrayEquals (const std::vector<float>& actual, std::initializer_list<float> expected)
{
    ASSERT_EQ (expected.size(), actual.size());

    size_t index = 0;
    for (float value : expected)
    {
        EXPECT_FLOAT_EQ (value, actual[index]);
        ++index;
    }
}
} // namespace

TEST (AudioFormatWriterTests, ConstructorAttributesAreAccessible)
{
    MockAudioFormatWriter mono (1, 16, 44100.0);
    EXPECT_EQ (1, mono.getNumChannels());
    EXPECT_EQ (16u, mono.getBitsPerSample());
    EXPECT_DOUBLE_EQ (44100.0, mono.getSampleRate());

    MockAudioFormatWriter stereo (2, 24, 48000.0);
    EXPECT_EQ (2, stereo.getNumChannels());
    EXPECT_EQ (24u, stereo.getBitsPerSample());
    EXPECT_DOUBLE_EQ (48000.0, stereo.getSampleRate());
}

TEST (AudioFormatWriterTests, WriteFromAudioSampleBufferZeroSamplesDoesNothing)
{
    MockAudioFormatWriter writer (2, 16);
    AudioBuffer<float> source (2, 4);
    fillWriterChannel (source, 0, { 0.1f, 0.2f, 0.3f, 0.4f });
    fillWriterChannel (source, 1, { -0.1f, -0.2f, -0.3f, -0.4f });

    EXPECT_TRUE (writer.writeFromAudioSampleBuffer (source, 0, 0));
    EXPECT_EQ (0, writer.writeCalls);
}

TEST (AudioFormatWriterTests, WriteFromAudioSampleBufferCopiesAvailableChannels)
{
    MockAudioFormatWriter writer (3, 16);

    AudioBuffer<float> source (2, 4);
    fillWriterChannel (source, 0, { 0.1f, -0.2f, 0.3f, -0.4f });
    fillWriterChannel (source, 1, { 0.5f, 0.6f, -0.7f, 0.8f });

    EXPECT_TRUE (writer.writeFromAudioSampleBuffer (source, 1, 10));

    EXPECT_EQ (1, writer.writeCalls);
    EXPECT_EQ (3, writer.lastNumSamples);
    ASSERT_EQ (3u, writer.writtenSamples.size());

    expectFloatArrayEquals (writer.writtenSamples[0], { -0.2f, 0.3f, -0.4f });
    expectFloatArrayEquals (writer.writtenSamples[1], { 0.6f, -0.7f, 0.8f });
    expectFloatArrayEquals (writer.writtenSamples[2], { 0.0f, 0.0f, 0.0f });
}

TEST (AudioFormatWriterTests, InvalidWriteRangesLeaveOutputUntouched)
{
    MockAudioFormatWriter writer (1, 16);
    AudioBuffer<float> buffer (1, 4);
    buffer.fill (0.5f);
    MemoryAudioSource source (buffer, false);
    WriterTestAudioFormatReader reader (1, 16384);
    reader.buffer.clear();

    EXPECT_FALSE (writer.writeFromAudioSource (source, 4, 0));
    EXPECT_FALSE (writer.writeFromAudioSource (source, 4, -1));
    EXPECT_FALSE (writer.writeFromAudioSampleBuffer (buffer, -1, 2));
    EXPECT_FALSE (writer.writeFromFloatArrays (buffer.getArrayOfReadPointers(), -1, 2));
    EXPECT_FALSE (writer.writeFromFloatArrays (nullptr, 1, 2));
    EXPECT_FALSE (writer.writeFromAudioReader (reader, 0, 16385));
    EXPECT_EQ (0, writer.writeCalls);

    ASSERT_TRUE (writer.writeFromAudioSource (source, 4, 3));
    EXPECT_EQ (2, writer.writeCalls);
    expectFloatArrayEquals (writer.writtenSamples[0], { 0.5f, 0.5f, 0.5f, 0.5f });
}

TEST (AudioFormatWriterTests, WriteFromAudioReaderUsesReaderSamples)
{
    WriterTestAudioFormatReader reader (2, 5);
    fillWriterChannel (reader.buffer, 0, { 0.1f, -0.2f, 0.3f, -0.4f, 0.5f });
    fillWriterChannel (reader.buffer, 1, { -0.5f, 0.4f, -0.3f, 0.2f, -0.1f });

    MockAudioFormatWriter writer (2, 16);

    EXPECT_TRUE (writer.writeFromAudioReader (reader, 1, 3));

    EXPECT_EQ (1, writer.writeCalls);
    EXPECT_EQ (3, writer.lastNumSamples);
    ASSERT_EQ (2u, writer.writtenSamples.size());
    EXPECT_EQ (3u, writer.writtenSamples[0].size());
    EXPECT_EQ (3u, writer.writtenSamples[1].size());
}

TEST (AudioFormatWriterTests, WriteFromAudioReaderWithFewerReaderChannelsClearsTheRest)
{
    WriterTestAudioFormatReader reader (1, 3);
    fillWriterChannel (reader.buffer, 0, { 0.1f, -0.2f, 0.3f });

    MockAudioFormatWriter writer (3, 16);

    EXPECT_TRUE (writer.writeFromAudioReader (reader, 0, 3));

    ASSERT_EQ (3u, writer.writtenSamples.size());
    expectFloatArrayEquals (writer.writtenSamples[0], { 0.1f, -0.2f, 0.3f });
    expectFloatArrayEquals (writer.writtenSamples[1], { 0.0f, 0.0f, 0.0f });
    expectFloatArrayEquals (writer.writtenSamples[2], { 0.0f, 0.0f, 0.0f });
}

TEST (AudioFormatWriterTests, WriteHelperEncodesIntegerAndFloatFormats)
{
    const std::array<float, 4> sourceValues { -1.0f, -0.5f, 0.0f, 1.0f };

    {
        std::array<uint8, sourceValues.size()> destination {};
        AudioFormatWriter::WriteHelper::writeInt8 (destination.data(), sourceValues.data(), static_cast<int> (sourceValues.size()));

        EXPECT_EQ (1, destination[0]);
        EXPECT_EQ (65, destination[1]);
        EXPECT_EQ (128, destination[2]);
        EXPECT_EQ (255, destination[3]);
    }

    {
        std::array<uint16, 2> destination {};
        const std::array<float, 2> values { 0.25f, 1.0f };

        AudioFormatWriter::WriteHelper::writeInt16 (destination.data(), values.data(), static_cast<int> (values.size()), true);

        EXPECT_EQ (ByteOrder::swapIfBigEndian (static_cast<uint16> (static_cast<int> (values[0] * 32767.0f))), destination[0]);
        EXPECT_EQ (ByteOrder::swapIfBigEndian (static_cast<uint16> (static_cast<int> (values[1] * 32767.0f))), destination[1]);
    }

    {
        std::array<uint8, 6> destination {};
        const std::array<float, 2> values { 0.25f, 1.0f };

        AudioFormatWriter::WriteHelper::writeInt24 (destination.data(), values.data(), static_cast<int> (values.size()), true);

        EXPECT_EQ (0xFF, destination[0]);
        EXPECT_EQ (0xFF, destination[1]);
        EXPECT_EQ (0x1F, destination[2]);
        EXPECT_EQ (0xFF, destination[3]);
        EXPECT_EQ (0xFF, destination[4]);
        EXPECT_EQ (0x7F, destination[5]);
    }

    {
        std::array<uint32, 5> destination {};
        const std::array<float, 5> values { -1.0f, -0.5f, 0.25f, 1.0f, 1.5f };
        const std::array<uint32, 5> expected { 0x80000001u, 0xc0000000u, 0x20000000u, 0x7fffffffu, 0x7fffffffu };

        for (const bool littleEndian : { true, false })
        {
            AudioFormatWriter::WriteHelper::writeInt32 (destination.data(), values.data(), static_cast<int> (values.size()), littleEndian);

            for (size_t i = 0; i < expected.size(); ++i)
                EXPECT_EQ (littleEndian ? ByteOrder::swapIfBigEndian (expected[i]) : ByteOrder::swapIfLittleEndian (expected[i]), destination[i]);
        }
    }

    {
        std::array<float, 2> destination {};
        const std::array<float, 2> values { 0.125f, -0.75f };

        AudioFormatWriter::WriteHelper::writeFloat32 (destination.data(), values.data(), static_cast<int> (values.size()), true);

        EXPECT_EQ (std::bit_cast<uint32> (ByteOrder::swapIfBigEndian (values[0])), std::bit_cast<uint32> (destination[0]));
        EXPECT_EQ (std::bit_cast<uint32> (ByteOrder::swapIfBigEndian (values[1])), std::bit_cast<uint32> (destination[1]));
    }

    {
        std::array<double, 2> destination {};
        const std::array<double, 2> values { 0.125, -0.75 };

        AudioFormatWriter::WriteHelper::writeFloat64 (destination.data(), values.data(), static_cast<int> (values.size()), true);

        EXPECT_EQ (std::bit_cast<uint64> (ByteOrder::swapIfBigEndian (values[0])), std::bit_cast<uint64> (destination[0]));
        EXPECT_EQ (std::bit_cast<uint64> (ByteOrder::swapIfBigEndian (values[1])), std::bit_cast<uint64> (destination[1]));
    }
}

TEST (AudioFormatWriterTests, RejectedBlockDoesNotConsumeFifoSpaceOrWriteStaleSamples)
{
    std::atomic<int> samplesWritten { 0 };
    TimeSliceThread thread ("ThreadedWriterTest");
    AudioBuffer<float> buffer (2, 8);
    buffer.fill (0.5f);
    {
        AudioFormatWriter::ThreadedWriter writer (std::make_unique<CountingAudioFormatWriter> (samplesWritten), thread, 8);
        ASSERT_TRUE (writer.write (buffer.getArrayOfReadPointers(), 4));
        const float* missingChannel[] = { buffer.getReadPointer (0), nullptr };
        EXPECT_FALSE (writer.write (missingChannel, 2));
        EXPECT_FALSE (writer.write (buffer.getArrayOfReadPointers(), 5));
        EXPECT_TRUE (writer.write (buffer.getArrayOfReadPointers(), 2));
    }

    EXPECT_EQ (6, samplesWritten.load());
}

TEST (AudioFormatWriterTests, ThreadedWriterWritesThroughRunningThread)
{
    std::atomic<int> samplesWritten { 0 };
    TimeSliceThread thread ("ThreadedWriterTest");
    thread.startThread();

    {
        AudioFormatWriter::ThreadedWriter writer (std::make_unique<CountingAudioFormatWriter> (samplesWritten), thread, 1024);

        AudioBuffer<float> buffer (2, 256);
        buffer.clear();

        for (int block = 0; block < 3; ++block)
            EXPECT_TRUE (writer.write (buffer.getArrayOfReadPointers(), 256));

        writer.waitForThreadToFinish();

        EXPECT_FALSE (writer.isThreadRunning());
        EXPECT_EQ (768, samplesWritten.load());
        EXPECT_FALSE (writer.write (buffer.getArrayOfReadPointers(), 256));
    }

    Thread::sleep (20);
    thread.stopThread (1000);
}

TEST (AudioFormatWriterTests, ThreadedWriterFlushesQueuedDataWhenThreadIsNotRunning)
{
    std::atomic<int> samplesWritten { 0 };
    TimeSliceThread thread ("ThreadedWriterTest");

    {
        AudioFormatWriter::ThreadedWriter writer (std::make_unique<CountingAudioFormatWriter> (samplesWritten), thread, 1024);

        AudioBuffer<float> buffer (2, 100);
        buffer.clear();
        EXPECT_TRUE (writer.write (buffer.getArrayOfReadPointers(), 100));
    }

    EXPECT_EQ (100, samplesWritten.load());
    EXPECT_EQ (0, thread.getNumClients());
}
