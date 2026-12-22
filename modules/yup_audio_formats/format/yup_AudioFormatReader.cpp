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
namespace
{
int64 readableSamplesFrom (const AudioFormatReader& reader, int64 start)
{
    // Some stream decoders report zero when the length is unknown.
    const auto end = reader.lengthInSamples > 0 ? reader.lengthInSamples : (std::numeric_limits<int64>::max)();
    return start >= 0 && start < end ? end - start : 0;
}
} // namespace

AudioFormatReader::AudioFormatReader (InputStream* sourceStream, const String& formatName_)
    : formatName (formatName_)
    , input (sourceStream)
{
}

bool AudioFormatReader::read (float* const* destChannels, int numDestChannels, int64 startSampleInSource, int numSamplesToRead, bool fillLeftoverChannelsWithCopies)
{
    if (numSamplesToRead == 0 || numDestChannels == 0)
        return true;

    if (destChannels == nullptr || numDestChannels < 0 || numChannels <= 0
        || numSamplesToRead < 0 || numSamplesToRead > readableSamplesFrom (*this, startSampleInSource))
        return false;

    const auto numChannelsToRead = jmin (numDestChannels, numChannels);

    // Create temporary float buffers and read into them
    HeapBlock<float> tempBuffer ((size_t) numChannelsToRead * (size_t) numSamplesToRead, true);
    HeapBlock<float*> floatChans (numChannelsToRead, false);

    for (int i = 0; i < numChannelsToRead; ++i)
        floatChans[i] = tempBuffer.getData() + (size_t) i * (size_t) numSamplesToRead;

    if (! readSamples (floatChans.getData(), numChannelsToRead, 0, startSampleInSource, numSamplesToRead))
        return false;

    for (int i = 0; i < numDestChannels; ++i)
    {
        if (destChannels[i] == nullptr)
            continue;

        if (i < numChannelsToRead || fillLeftoverChannelsWithCopies)
            FloatVectorOperations::copy (destChannels[i], floatChans[i % numChannelsToRead], numSamplesToRead);
        else
            FloatVectorOperations::clear (destChannels[i], numSamplesToRead);
    }

    return true;
}

bool AudioFormatReader::read (AudioBuffer<float>* buffer,
                              int startSampleInDestBuffer,
                              int numSamples,
                              int64 readerStartSample,
                              bool useReaderLeftChan,
                              bool useReaderRightChan)
{
    if (buffer == nullptr || numSamples < 0)
        return false;

    const auto numCh = buffer->getNumChannels();

    if (numSamples == 0 || numCh == 0)
        return true;

    if (startSampleInDestBuffer < 0 || numSamples > buffer->getNumSamples() - startSampleInDestBuffer)
    {
        jassertfalse;
        return false;
    }

    if (numCh > 2 && numChannels > 2)
    {
        HeapBlock<float*> chans (numCh, false);

        for (int ch = 0; ch < numCh; ++ch)
            chans[ch] = buffer->getWritePointer (ch, startSampleInDestBuffer);

        return read (chans.getData(), numCh, readerStartSample, numSamples, true);
    }

    // Determine what we actually can and should read
    const bool canReadLeft = useReaderLeftChan;
    const bool canReadRight = useReaderRightChan && (numChannels >= 2);

    // Early exit if nothing to read
    if (! canReadLeft && ! canReadRight)
    {
        buffer->clear (startSampleInDestBuffer, numSamples);
        return true;
    }

    if (numChannels <= 0 || numSamples > readableSamplesFrom (*this, readerStartSample))
        return false;

    // Decoders need a valid destination for every channel up to the last selected one.
    const int numChannelsToRead = canReadRight ? 2 : 1;
    HeapBlock<float> tempBuffer ((size_t) numSamples * (size_t) numChannelsToRead, true);
    float* chans[] = { tempBuffer.getData(), tempBuffer.getData() + numSamples };
    if (! readSamples (chans, numChannelsToRead, 0, readerStartSample, numSamples))
        return false;

    if (canReadLeft && canReadRight && numCh == 1)
    {
        auto* dest = buffer->getWritePointer (0, startSampleInDestBuffer);
        FloatVectorOperations::copyWithMultiply (dest, chans[0], 0.5f, numSamples);
        FloatVectorOperations::addWithMultiply (dest, chans[1], 0.5f, numSamples);
        return true;
    }

    for (int ch = 0; ch < numCh; ++ch)
    {
        const auto source = canReadLeft ? ch % numChannelsToRead : 1;
        FloatVectorOperations::copy (buffer->getWritePointer (ch, startSampleInDestBuffer), chans[source], numSamples);
    }

    return true;
}

void AudioFormatReader::readMaxLevels (int64 startSample, int64 numSamples, Range<float>* results, int numChannelsToRead)
{
    if (results == nullptr || numChannelsToRead <= 0)
        return;

    std::fill_n (results, numChannelsToRead, Range<float>());
    numChannelsToRead = jmin (numChannelsToRead, (int) numChannels);
    numSamples = jmin (numSamples, readableSamplesFrom (*this, startSample));

    if (numChannelsToRead <= 0 || numSamples <= 0)
        return;

    HeapBlock<float> tempBuffer ((size_t) numChannelsToRead * 4096, true);
    HeapBlock<float*> chans (numChannelsToRead, false);

    for (int i = 0; i < numChannelsToRead; ++i)
        chans[i] = tempBuffer + (size_t) i * 4096;

    bool firstChunk = true;
    while (numSamples > 0)
    {
        const auto numThisTime = jmin (numSamples, (int64) 4096);

        if (! readSamples (chans, numChannelsToRead, 0, startSample, (int) numThisTime))
            break;

        for (int i = 0; i < numChannelsToRead; ++i)
        {
            const auto range = FloatVectorOperations::findMinAndMax (chans[i], (int) numThisTime);
            results[i] = firstChunk ? range : results[i].getUnionWith (range);
        }

        firstChunk = false;
        startSample += numThisTime;
        numSamples -= numThisTime;
    }
}

void AudioFormatReader::readMaxLevels (int64 startSample, int64 numSamples, float& lowestLeft, float& highestLeft, float& lowestRight, float& highestRight)
{
    Range<float> levels[2];
    readMaxLevels (startSample, numSamples, levels, 2);

    lowestLeft = levels[0].getStart();
    highestLeft = levels[0].getEnd();
    lowestRight = levels[1].getStart();
    highestRight = levels[1].getEnd();
}

int64 AudioFormatReader::searchForLevel (int64 startSample,
                                         int64 numSamplesToSearch,
                                         double magnitudeRangeMinimum,
                                         double magnitudeRangeMaximum,
                                         int minimumConsecutiveSamples)
{
    numSamplesToSearch = jmin (numSamplesToSearch, readableSamplesFrom (*this, startSample));
    if (numSamplesToSearch <= 0 || numChannels <= 0 || minimumConsecutiveSamples <= 0 || minimumConsecutiveSamples > numSamplesToSearch)
        return -1;

    const auto magnitudeRangeMin = (float) magnitudeRangeMinimum;
    const auto magnitudeRangeMax = (float) magnitudeRangeMaximum;
    const auto bufferSize = 4096;
    HeapBlock<float> tempBuffer ((size_t) bufferSize * (size_t) numChannels, true);
    HeapBlock<float*> chans (numChannels, false);

    for (int ch = 0; ch < numChannels; ++ch)
        chans[ch] = tempBuffer.getData() + (size_t) ch * (size_t) bufferSize;

    int consecutiveSamples = 0;

    while (numSamplesToSearch > 0)
    {
        const auto numThisTime = jmin (numSamplesToSearch, (int64) bufferSize);

        if (! readSamples (chans, numChannels, 0, startSample, (int) numThisTime))
            break;

        for (int i = 0; i < (int) numThisTime; ++i)
        {
            bool isInRange = false;

            for (int ch = 0; ch < (int) numChannels; ++ch)
            {
                const auto sample = std::abs (chans[ch][i]);
                if (sample >= magnitudeRangeMin && sample <= magnitudeRangeMax)
                {
                    isInRange = true;
                    break;
                }
            }

            if (! isInRange)
                consecutiveSamples = 0;
            else if (++consecutiveSamples >= minimumConsecutiveSamples)
                return startSample + i - (consecutiveSamples - 1);
        }

        startSample += numThisTime;
        numSamplesToSearch -= numThisTime;
    }

    return -1;
}

AudioChannelSet AudioFormatReader::getChannelLayout()
{
    if (numChannels == 1)
        return AudioChannelSet::mono();
    if (numChannels == 2)
        return AudioChannelSet::stereo();

    return AudioChannelSet::discreteChannels ((int) numChannels);
}

} // namespace yup
