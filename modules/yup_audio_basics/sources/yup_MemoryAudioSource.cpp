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

namespace yup
{

MemoryAudioSource::MemoryAudioSource (AudioBuffer<float>& bufferToUse, bool copyMemory, bool shouldLoop)
    : isCurrentlyLooping (shouldLoop)
{
    if (copyMemory)
        buffer.makeCopyOf (bufferToUse);
    else
        buffer.setDataToReferTo (bufferToUse.getArrayOfWritePointers(),
                                 bufferToUse.getNumChannels(),
                                 bufferToUse.getNumSamples());
}

//==============================================================================
void MemoryAudioSource::prepareToPlay (int /*samplesPerBlockExpected*/, double /*sampleRate*/)
{
    position = 0;
}

void MemoryAudioSource::releaseResources() {}

void MemoryAudioSource::getNextAudioBlock (const AudioSourceChannelInfo& bufferToFill)
{
    const auto length = buffer.getNumSamples();
    const auto requested = bufferToFill.numSamples;

    if (requested <= 0)
        return;

    if (length == 0)
    {
        bufferToFill.clearActiveBufferRegion();
        return;
    }

    const auto looping = isLooping();
    auto start = position.load();
    int64 next;

    // Reserve the block before copying so even a seek back to its start takes effect.
    do
    {
        if (! looping && start >= length)
        {
            bufferToFill.clearActiveBufferRegion();
            return;
        }

        next = looping ? (start % length + requested) % length
                       : jmin<int64> (length, start + requested);
    }
    while (! position.compare_exchange_weak (start, next));

    auto& dst = *bufferToFill.buffer;
    const auto channels = jmin (dst.getNumChannels(), buffer.getNumChannels());
    auto offset = static_cast<int> (start % length);
    int copied = 0;

    do
    {
        const auto count = jmin (requested - copied, length - offset);

        for (int ch = 0; ch < channels; ++ch)
            dst.copyFrom (ch, bufferToFill.startSample + copied, buffer, ch, offset, count);

        copied += count;
        offset = 0;
    }
    while (looping && copied < requested);

    for (int ch = channels; ch < dst.getNumChannels(); ++ch)
        dst.clear (ch, bufferToFill.startSample, copied);

    if (copied < requested)
        dst.clear (bufferToFill.startSample + copied, requested - copied);
}

//==============================================================================
void MemoryAudioSource::setNextReadPosition (int64 newPosition)
{
    position = jmax<int64> (0, newPosition);
}

int64 MemoryAudioSource::getNextReadPosition() const
{
    const auto start = position.load();
    const auto length = buffer.getNumSamples();
    return isLooping() && length > 0 ? start % length : start;
}

int64 MemoryAudioSource::getTotalLength() const
{
    return buffer.getNumSamples();
}

//==============================================================================
bool MemoryAudioSource::isLooping() const
{
    return isCurrentlyLooping;
}

void MemoryAudioSource::setLooping (bool shouldLoop)
{
    isCurrentlyLooping = shouldLoop;
}

//==============================================================================


} // namespace yup
