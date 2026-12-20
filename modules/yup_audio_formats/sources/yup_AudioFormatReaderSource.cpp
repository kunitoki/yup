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

//==============================================================================
AudioFormatReaderSource::AudioFormatReaderSource (AudioFormatReader* sourceReader,
                                                  bool deleteReaderWhenThisIsDeleted)
    : reader (sourceReader)
    , deleteReader (deleteReaderWhenThisIsDeleted)
{
    // Allow null reader — source produces silence
}

AudioFormatReaderSource::AudioFormatReaderSource (std::unique_ptr<AudioFormatReader> sourceReader)
    : ownedReader (std::move (sourceReader))
    , reader (ownedReader.get())
    , deleteReader (false)
{
}

AudioFormatReaderSource::~AudioFormatReaderSource()
{
    if (reader != nullptr && deleteReader)
        delete reader;
}

//==============================================================================
int64 AudioFormatReaderSource::getTotalLength() const
{
    if (reader == nullptr)
        return 0;
    return reader->lengthInSamples;
}

void AudioFormatReaderSource::setNextReadPosition (int64 newPosition)
{
    if (newPosition < 0)
        newPosition = 0;

    nextReadPosition = newPosition;
}

int64 AudioFormatReaderSource::getNextReadPosition() const
{
    const auto totalLength = getTotalLength();

    if (looping && totalLength > 0)
        return nextReadPosition % totalLength;

    return nextReadPosition;
}

bool AudioFormatReaderSource::isLooping() const
{
    return looping;
}

void AudioFormatReaderSource::setLooping (bool shouldLoop)
{
    looping = shouldLoop;
}

//==============================================================================
void AudioFormatReaderSource::prepareToPlay (int /*samplesPerBlockExpected*/,
                                             double /*sampleRate*/)
{
}

void AudioFormatReaderSource::releaseResources()
{
}

void AudioFormatReaderSource::getNextAudioBlock (const AudioSourceChannelInfo& bufferToFill)
{
    const auto requested = bufferToFill.numSamples;
    if (requested <= 0)
        return;

    const auto totalLength = getTotalLength();

    if (totalLength <= 0)
    {
        bufferToFill.clearActiveBufferRegion();
        return;
    }

    const auto loop = isLooping();
    auto cursor = nextReadPosition.load();
    int64 position, next;

    // Reserve the block before decoding so a seek during any span wins.
    do
    {
        position = loop ? cursor % totalLength : jmin (cursor, totalLength);
        const auto remaining = totalLength - position;
        next = requested < remaining ? position + requested
                                     : (loop ? (requested - remaining) % totalLength : totalLength);
    }
    while (! nextReadPosition.compare_exchange_weak (cursor, next));

    int offset = 0;
    while (offset < requested && position < totalLength)
    {
        const auto count = static_cast<int> (jmin<int64> (requested - offset, totalLength - position));
        const auto start = bufferToFill.startSample + offset;
        if (! reader->read (bufferToFill.buffer, start, count, position, true, true))
            bufferToFill.buffer->clear (start, count);

        offset += count;
        if (! loop)
            break;
        position = 0;
    }

    if (offset < requested)
        bufferToFill.buffer->clear (bufferToFill.startSample + offset, requested - offset);
}

} // namespace yup
