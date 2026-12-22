/*
  ==============================================================================

   This file is part of the YUP library.
   Copyright (c) 2025 - kunitoki@gmail.com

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

AudioFormatWriter::AudioFormatWriter (OutputStream* destStream,
                                      const String& formatName_,
                                      double rate,
                                      int numberOfChannels_,
                                      int bits)
    : output (destStream)
    , formatName (formatName_)
    , sampleRate (rate)
    , numChannels (numberOfChannels_)
    , bitsPerSample (bits)
    , isFloatingPointFormat (bits == 32)
{
}

AudioFormatWriter::~AudioFormatWriter()
{
}

bool AudioFormatWriter::flush()
{
    return true;
}

bool AudioFormatWriter::writeFromAudioReader (AudioFormatReader& reader,
                                              int64 startSample,
                                              int64 numSamplesToRead)
{
    if (numChannels <= 0 || numSamplesToRead < 0 || numSamplesToRead > readableSamplesFrom (reader, startSample))
        return false;

    // The writer consumes numChannels pointers, so channels missing from the reader are cleared
    constexpr int preferredBufferSize = 16384;
    constexpr int maxBufferedSamples = 1 << 20;
    const auto bufferSize = jlimit (1, preferredBufferSize, maxBufferedSamples / numChannels);

    HeapBlock<float> tempBuffer ((size_t) bufferSize * (size_t) numChannels, true);
    HeapBlock<float*> channels (numChannels, false);

    for (int i = 0; i < numChannels; ++i)
        channels[i] = tempBuffer.getData() + (size_t) i * (size_t) bufferSize;

    while (numSamplesToRead > 0)
    {
        const auto numThisTime = jmin (numSamplesToRead, (int64) bufferSize);

        if (! reader.read (channels.getData(), numChannels, startSample, (int) numThisTime))
            return false;

        if (! write (channels.getData(), (int) numThisTime))
            return false;

        startSample += numThisTime;
        numSamplesToRead -= numThisTime;
    }

    return true;
}

bool AudioFormatWriter::writeFromAudioSource (AudioSource& source,
                                              int numSamplesToRead,
                                              int samplesPerBlock)
{
    if (numSamplesToRead == 0)
        return true;

    if (numChannels <= 0 || numSamplesToRead < 0 || samplesPerBlock <= 0)
        return false;

    AudioBuffer<float> tempBuffer (numChannels, jmin (samplesPerBlock, numSamplesToRead));

    while (numSamplesToRead > 0)
    {
        const auto numThisTime = jmin (numSamplesToRead, samplesPerBlock);

        AudioSourceChannelInfo info;
        info.buffer = &tempBuffer;
        info.startSample = 0;
        info.numSamples = numThisTime;

        source.getNextAudioBlock (info);

        if (! writeFromFloatArrays (tempBuffer.getArrayOfReadPointers(), numChannels, numThisTime))
            return false;

        numSamplesToRead -= numThisTime;
    }

    return true;
}

bool AudioFormatWriter::writeFromAudioSampleBuffer (const AudioBuffer<float>& source,
                                                    int startSample,
                                                    int numSamples)
{
    if (numChannels <= 0 || startSample < 0 || numSamples < 0)
        return false;

    const auto numSourceChannels = source.getNumChannels();
    const auto numSamplesClamped = jmin (numSamples, source.getNumSamples() - startSample);

    if (numSamplesClamped <= 0)
        return true;

    HeapBlock<const float*> channels (numChannels);

    // Map source channels to writer channels
    for (int i = 0; i < (int) numChannels; ++i)
    {
        if (i < numSourceChannels)
            channels[i] = source.getReadPointer (i, startSample);
        else
            channels[i] = nullptr; // Will be filled with zeros
    }

    return writeFromFloatArrays (channels, numChannels, numSamplesClamped);
}

bool AudioFormatWriter::writeFromFloatArrays (const float* const* channels,
                                              int numChannelsToWrite,
                                              int numSamples)
{
    if (numSamples == 0)
        return true;

    if (numSamples < 0 || numChannels <= 0 || numChannelsToWrite < 0 || (channels == nullptr && numChannelsToWrite > 0))
        return false;

    numChannelsToWrite = jmin (numChannelsToWrite, (int) numChannels);

    // Create temp buffer with proper channel layout for write method
    HeapBlock<float> tempBuffer ((size_t) numSamples * (size_t) numChannels, true);
    HeapBlock<float*> floatChannels (numChannels, false);

    for (int i = 0; i < (int) numChannels; ++i)
        floatChannels[i] = tempBuffer.getData() + (size_t) i * (size_t) numSamples;

    // Copy float data to temporary channels
    for (int i = 0; i < numChannelsToWrite; ++i)
    {
        if (channels[i] != nullptr)
        {
            FloatVectorOperations::copy (floatChannels[i], channels[i], numSamples);
        }
        else
        {
            FloatVectorOperations::clear (floatChannels[i], numSamples);
        }
    }

    // Clear any remaining channels
    for (int i = numChannelsToWrite; i < (int) numChannels; ++i)
        FloatVectorOperations::clear (floatChannels[i], numSamples);

    return write (floatChannels.getData(), numSamples);
}

//==============================================================================
// ThreadedWriter implementation
class AudioFormatWriter::ThreadedWriter::ThreadedWriterHelper : public TimeSliceClient
{
public:
    ThreadedWriterHelper (std::unique_ptr<AudioFormatWriter> writer_, int numSamplesToBuffer)
        : writer (std::move (writer_))
        , fifo (numSamplesToBuffer)
        , tempBuffer (writer->getNumChannels(), numSamplesToBuffer)
        , fifoBuffer (numSamplesToBuffer * writer->getNumChannels())
    {
    }

    ~ThreadedWriterHelper() override
    {
        while (fifo.getNumReady() > 0 && ! failed)
            writeNextChunk();
    }

    bool write (const float* const* data, int numSamples)
    {
        const ScopedLock sl (lock);

        if (hasFinished || failed || ! writer || numSamples < 0 || numSamples > fifo.getFreeSpace())
            return false;

        const int numChannels = tempBuffer.getNumChannels();
        if (numSamples == 0)
            return true;

        if (numChannels <= 0 || data == nullptr || std::find (data, data + numChannels, nullptr) != data + numChannels)
            return false;

        // A scoped write commits its entire reservation, even on early return.
        const auto scope = fifo.write (numSamples);
        const int bufferSize = tempBuffer.getNumSamples();
        int offset = 0;

        if (scope.blockSize1 > 0)
        {
            for (int ch = 0; ch < numChannels; ++ch)
            {
                FloatVectorOperations::copy (fifoBuffer.data() + (scope.startIndex1 + ch * bufferSize),
                                             data[ch],
                                             scope.blockSize1);
            }
            offset = scope.blockSize1;
        }

        if (scope.blockSize2 > 0)
        {
            for (int ch = 0; ch < numChannels; ++ch)
            {
                FloatVectorOperations::copy (fifoBuffer.data() + (scope.startIndex2 + ch * bufferSize),
                                             data[ch] + offset,
                                             scope.blockSize2);
            }
        }

        return true;
    }

    void finish()
    {
        const ScopedLock sl (lock);
        hasFinished = true;
    }

    bool isRunning() const
    {
        if (failed)
            return false;

        return ! hasFinished || fifo.getNumReady() > 0 || writing;
    }

    int useTimeSlice() override
    {
        if (failed)
            return -1;

        const auto finished = hasFinished.load();
        if (fifo.getNumReady() == 0)
            return finished ? -1 : 10;

        writeNextChunk();
        return failed ? -1 : 0;
    }

private:
    void writeNextChunk()
    {
        writing = true;

        const auto numToWrite = jmin (fifo.getNumReady(), tempBuffer.getNumSamples());
        const auto scope = fifo.read (numToWrite);

        const int numChannels = tempBuffer.getNumChannels();
        const int bufferSize = tempBuffer.getNumSamples();

        int offset = 0;

        if (scope.blockSize1 > 0)
        {
            for (int ch = 0; ch < numChannels; ++ch)
            {
                FloatVectorOperations::copy (tempBuffer.getWritePointer (ch),
                                             fifoBuffer.data() + (scope.startIndex1 + ch * bufferSize),
                                             scope.blockSize1);
            }
            offset = scope.blockSize1;
        }

        if (scope.blockSize2 > 0)
        {
            for (int ch = 0; ch < numChannels; ++ch)
            {
                FloatVectorOperations::copy (tempBuffer.getWritePointer (ch) + offset,
                                             fifoBuffer.data() + (scope.startIndex2 + ch * bufferSize),
                                             scope.blockSize2);
            }
        }

        if (! writer->writeFromFloatArrays (tempBuffer.getArrayOfReadPointers(),
                                            tempBuffer.getNumChannels(),
                                            numToWrite))
        {
            failed = true;
        }

        writing = false;
    }

    std::unique_ptr<AudioFormatWriter> writer;
    AbstractFifo fifo;
    AudioBuffer<float> tempBuffer;
    std::vector<float> fifoBuffer;
    CriticalSection lock;
    std::atomic<bool> hasFinished { false };
    std::atomic<bool> failed { false };
    std::atomic<bool> writing { false };

    YUP_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ThreadedWriterHelper)
};

AudioFormatWriter::ThreadedWriter::ThreadedWriter (std::unique_ptr<AudioFormatWriter> writer,
                                                   TimeSliceThread& backgroundThread,
                                                   int numSamplesToBuffer)
    : timeSliceThread (backgroundThread)
    , helper (std::make_unique<ThreadedWriterHelper> (std::move (writer), numSamplesToBuffer))
{
    backgroundThread.addTimeSliceClient (helper.get());
}

AudioFormatWriter::ThreadedWriter::~ThreadedWriter()
{
    helper->finish();
    timeSliceThread.removeTimeSliceClient (helper.get());
}

bool AudioFormatWriter::ThreadedWriter::isThreadRunning() const
{
    return helper->isRunning();
}

bool AudioFormatWriter::ThreadedWriter::write (const float* const* data, int numSamples)
{
    return helper->write (data, numSamples);
}

void AudioFormatWriter::ThreadedWriter::waitForThreadToFinish()
{
    helper->finish();
    timeSliceThread.notify();

    while (helper->isRunning() && timeSliceThread.isThreadRunning())
        Thread::sleep (1);
}

//==============================================================================
void AudioFormatWriter::WriteHelper::write (void* destData, const void* sourceData, int numSamples, int destBytesPerSample, bool isFloatingPoint, bool isLittleEndian) noexcept
{
    if (isFloatingPoint)
    {
        if (destBytesPerSample == 4)
        {
            WriteHelper::writeFloat32 (destData, sourceData, numSamples, isLittleEndian);
        }
        else if (destBytesPerSample == 8)
        {
            WriteHelper::writeFloat64 (destData, sourceData, numSamples, isLittleEndian);
        }
        else
        {
            jassertfalse; // Unsupported floating-point size
        }
    }
    else
    {
        if (destBytesPerSample == 1)
        {
            WriteHelper::writeInt8 (destData, sourceData, numSamples);
        }
        else if (destBytesPerSample == 2)
        {
            WriteHelper::writeInt16 (destData, sourceData, numSamples, isLittleEndian);
        }
        else if (destBytesPerSample == 3)
        {
            WriteHelper::writeInt24 (destData, sourceData, numSamples, isLittleEndian);
        }
        else if (destBytesPerSample == 4)
        {
            WriteHelper::writeInt32 (destData, sourceData, numSamples, isLittleEndian);
        }
        else
        {
            jassertfalse; // Unsupported bit depth
        }
    }
}

void AudioFormatWriter::WriteHelper::writeInt8 (void* dest, const void* src, int numSamples) noexcept
{
    const auto* source = static_cast<const float*> (src);
    auto* destination = static_cast<char*> (dest);

    for (int i = 0; i < numSamples; ++i)
    {
        const auto clampedValue = jlimit (-1.0f, 1.0f, source[i]);
        const auto value = static_cast<int> (clampedValue * 127.0f) + 128;
        destination[i] = (char) jlimit (0, 255, value);
    }
}

void AudioFormatWriter::WriteHelper::writeInt16 (void* dest, const void* src, int numSamples, bool littleEndian) noexcept
{
    const auto* source = static_cast<const float*> (src);
    auto* destination = static_cast<uint16*> (dest);

    if (littleEndian)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            const auto clampedValue = jlimit (-1.0f, 1.0f, source[i]);
            const auto intValue = static_cast<int> (clampedValue * 32767.0f);
            destination[i] = ByteOrder::swapIfBigEndian ((uint16) intValue);
        }
    }
    else
    {
        for (int i = 0; i < numSamples; ++i)
        {
            const auto clampedValue = jlimit (-1.0f, 1.0f, source[i]);
            const auto intValue = static_cast<int> (clampedValue * 32767.0f);
            destination[i] = ByteOrder::swapIfLittleEndian ((uint16) intValue);
        }
    }
}

void AudioFormatWriter::WriteHelper::writeInt24 (void* dest, const void* src, int numSamples, bool littleEndian) noexcept
{
    const auto* source = static_cast<const float*> (src);
    auto* destination = static_cast<uint8*> (dest);

    if (littleEndian)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            const auto clampedValue = jlimit (-1.0f, 1.0f, source[i]);
            const auto sample = static_cast<int> (clampedValue * 8388607.0f);
            destination[i * 3] = (uint8) sample;
            destination[i * 3 + 1] = (uint8) (sample >> 8);
            destination[i * 3 + 2] = (uint8) (sample >> 16);
        }
    }
    else
    {
        for (int i = 0; i < numSamples; ++i)
        {
            const auto clampedValue = jlimit (-1.0f, 1.0f, source[i]);
            const auto sample = static_cast<int> (clampedValue * 8388607.0f);
            destination[i * 3] = (uint8) (sample >> 16);
            destination[i * 3 + 1] = (uint8) (sample >> 8);
            destination[i * 3 + 2] = (uint8) sample;
        }
    }
}

void AudioFormatWriter::WriteHelper::writeInt32 (void* dest, const void* src, int numSamples, bool littleEndian) noexcept
{
    using Source = AudioData::Pointer<AudioData::Float32, AudioData::NativeEndian, AudioData::NonInterleaved, AudioData::Const>;
    using Little = AudioData::Pointer<AudioData::Int32, AudioData::LittleEndian, AudioData::NonInterleaved, AudioData::NonConst>;
    using Big = AudioData::Pointer<AudioData::Int32, AudioData::BigEndian, AudioData::NonInterleaved, AudioData::NonConst>;

    if (littleEndian)
        Little (dest).convertSamples (Source (src), numSamples);
    else
        Big (dest).convertSamples (Source (src), numSamples);
}

void AudioFormatWriter::WriteHelper::writeFloat32 (void* dest, const void* src, int numSamples, bool littleEndian) noexcept
{
    const auto* source = static_cast<const float*> (src);
    auto* destination = static_cast<float*> (dest);

    if (littleEndian)
    {
        for (int i = 0; i < numSamples; ++i)
            destination[i] = ByteOrder::swapIfBigEndian (source[i]);
    }
    else
    {
        for (int i = 0; i < numSamples; ++i)
            destination[i] = ByteOrder::swapIfLittleEndian (source[i]);
    }
}

void AudioFormatWriter::WriteHelper::writeFloat64 (void* dest, const void* src, int numSamples, bool littleEndian) noexcept
{
    const auto* source = static_cast<const double*> (src);
    auto* destination = static_cast<double*> (dest);

    if (littleEndian)
    {
        for (int i = 0; i < numSamples; ++i)
            destination[i] = ByteOrder::swapIfBigEndian (source[i]);
    }
    else
    {
        for (int i = 0; i < numSamples; ++i)
            destination[i] = ByteOrder::swapIfLittleEndian (source[i]);
    }
}

} // namespace yup
