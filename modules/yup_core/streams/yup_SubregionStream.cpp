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

SubregionStream::SubregionStream (InputStream* sourceStream,
                                  int64 start,
                                  int64 length,
                                  bool deleteSourceWhenDestroyed)
    : source (sourceStream, deleteSourceWhenDestroyed)
    , startPositionInSourceStream (jmax ((int64) 0, start))
    , lengthOfSourceStream (length)
{
    SubregionStream::setPosition (0);
}

SubregionStream::~SubregionStream()
{
}

int64 SubregionStream::getTotalLength()
{
    const auto total = source->getTotalLength();
    if (total < 0)
        return -1;

    const auto srcLen = jmax ((int64) 0, total - startPositionInSourceStream);

    return lengthOfSourceStream >= 0 ? jmin (lengthOfSourceStream, srcLen)
                                     : srcLen;
}

int64 SubregionStream::getPosition()
{
    return jmax ((int64) 0, source->getPosition() - startPositionInSourceStream);
}

bool SubregionStream::setPosition (int64 newPosition)
{
    if (newPosition < 0 || startPositionInSourceStream > std::numeric_limits<int64>::max() - newPosition)
        return false;

    return source->setPosition (newPosition + startPositionInSourceStream);
}

int SubregionStream::read (void* destBuffer, int maxBytesToRead)
{
    jassert (destBuffer != nullptr && maxBytesToRead >= 0);

    if (source->getPosition() < startPositionInSourceStream)
        return 0;

    if (lengthOfSourceStream < 0)
        return source->read (destBuffer, maxBytesToRead);

    const auto remaining = lengthOfSourceStream - getPosition();
    if (remaining <= 0)
        return 0;

    return source->read (destBuffer, (int) jmin ((int64) maxBytesToRead, remaining));
}

bool SubregionStream::isExhausted()
{
    if (source->getPosition() < startPositionInSourceStream
        || (lengthOfSourceStream >= 0 && getPosition() >= lengthOfSourceStream))
        return true;

    return source->isExhausted();
}

} // namespace yup
