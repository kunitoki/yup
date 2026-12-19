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

#include <gtest/gtest.h>

#include <yup_core/yup_core.h>

using namespace yup;

TEST (SubregionInputStreamTests, Read)
{
    const MemoryBlock data ("abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyz", 52);
    MemoryInputStream mi (data, true);

    const int offset = Random::getSystemRandom().nextInt ((int) data.getSize());
    const size_t subregionSize = data.getSize() - (size_t) offset;

    SubregionStream stream (&mi, offset, (int) subregionSize, false);

    EXPECT_EQ (stream.getPosition(), (int64) 0);
    EXPECT_EQ (stream.getTotalLength(), (int64) subregionSize);
    EXPECT_EQ (stream.getNumBytesRemaining(), stream.getTotalLength());
    EXPECT_FALSE (stream.isExhausted());

    size_t numBytesRead = 0;
    MemoryBlock readBuffer (subregionSize);

    while (numBytesRead < subregionSize)
    {
        numBytesRead += (size_t) stream.read (&readBuffer[numBytesRead], 3);

        EXPECT_EQ (stream.getPosition(), (int64) numBytesRead);
        EXPECT_EQ (stream.getNumBytesRemaining(), (int64) (subregionSize - numBytesRead));
        EXPECT_EQ (stream.isExhausted(), (numBytesRead == subregionSize));
    }

    EXPECT_EQ (stream.getPosition(), (int64) subregionSize);
    EXPECT_EQ (stream.getNumBytesRemaining(), (int64) 0);
    EXPECT_TRUE (stream.isExhausted());

    const MemoryBlock memoryBlockToCheck (data.begin() + (size_t) offset, data.getSize() - (size_t) offset);
    EXPECT_TRUE (readBuffer == memoryBlockToCheck);
}

TEST (SubregionInputStreamTests, SliceBeyondEndIsEmpty)
{
    MemoryInputStream input ("abc", 3, false);
    SubregionStream stream (&input, 6, 2, false);
    EXPECT_EQ (stream.getPosition(), 0);
    EXPECT_EQ (stream.getTotalLength(), 0);
    EXPECT_EQ (stream.getNumBytesRemaining(), 0);
    EXPECT_TRUE (stream.isExhausted());
}

TEST (SubregionInputStreamTests, FailedInitialSeekCannotExposeEarlierBytes)
{
    struct NonSeekableStream : MemoryInputStream
    {
        using MemoryInputStream::MemoryInputStream;
        bool setPosition (int64) override { return false; }
    };

    NonSeekableStream input ("abcdef", 6, false);
    SubregionStream stream (&input, 4, 2, false);
    char bytes[2];
    EXPECT_EQ (stream.read (bytes, 2), 0);
    EXPECT_TRUE (stream.isExhausted());
}

TEST (SubregionInputStreamTests, SeekBeyondSliceHasNoRemainingBytes)
{
    MemoryInputStream input ("abcdef", 6, false);
    SubregionStream stream (&input, 1, 2, false);
    ASSERT_TRUE (stream.setPosition (4));
    EXPECT_EQ (stream.getNumBytesRemaining(), 0);
    EXPECT_TRUE (stream.isExhausted());
}

TEST (SubregionInputStreamTests, NegativeSeekCannotExposeEarlierBytes)
{
    MemoryInputStream input ("01234567", 8, false);
    SubregionStream stream (&input, 4, 2, false);
    EXPECT_FALSE (stream.setPosition (-1));
    EXPECT_EQ (stream.getPosition(), 0);
    char bytes[3] {};
    ASSERT_EQ (stream.read (bytes, 3), 2);
    EXPECT_STREQ (bytes, "45");
}

TEST (SubregionInputStreamTests, SkipStopsWhenReadMakesNoProgress)
{
    struct StalledStream : MemoryInputStream
    {
        using MemoryInputStream::MemoryInputStream;
        int read (void* data, int size) override
        {
            return ++calls == 1 ? 0 : MemoryInputStream::read (data, size);
        }

        int calls = 0;
    };

    StalledStream input ("abcd", 4, false);
    SubregionStream stream (&input, 0, 4, false);
    stream.skipNextBytes (2);
    EXPECT_EQ (input.calls, 1);
    EXPECT_EQ (stream.getPosition(), 0);
}

TEST (SubregionInputStreamTests, Skip)
{
    const MemoryBlock data ("abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyz", 52);
    MemoryInputStream mi (data, true);

    const int offset = Random::getSystemRandom().nextInt ((int) data.getSize());
    const size_t subregionSize = data.getSize() - (size_t) offset;

    SubregionStream stream (&mi, offset, (int) subregionSize, false);

    stream.setPosition (0);
    EXPECT_EQ (stream.getPosition(), (int64) 0);
    EXPECT_EQ (stream.getTotalLength(), (int64) subregionSize);
    EXPECT_EQ (stream.getNumBytesRemaining(), stream.getTotalLength());
    EXPECT_FALSE (stream.isExhausted());

    size_t numBytesRead = 0;
    const int64 numBytesToSkip = 5;

    while (numBytesRead < subregionSize)
    {
        stream.skipNextBytes (numBytesToSkip);
        numBytesRead += numBytesToSkip;
        numBytesRead = std::min (numBytesRead, subregionSize);

        EXPECT_EQ (stream.getPosition(), (int64) numBytesRead);
        EXPECT_EQ (stream.getNumBytesRemaining(), (int64) (subregionSize - numBytesRead));
        EXPECT_EQ (stream.isExhausted(), (numBytesRead == subregionSize));
    }

    EXPECT_EQ (stream.getPosition(), (int64) subregionSize);
    EXPECT_EQ (stream.getNumBytesRemaining(), (int64) 0);
    EXPECT_TRUE (stream.isExhausted());
}

TEST (SubregionInputStreamTests, FixedOffsetReadsCorrectBytes)
{
    const MemoryBlock data ("abcdefghijklmnopqrstuvwxyz", 26);
    MemoryInputStream mi (data, true);

    // offset=10 means we start at 'k', subregion covers "klmnopqrstuvwxyz" (16 bytes)
    SubregionStream stream (&mi, 10, 16, false);

    EXPECT_EQ (stream.getTotalLength(), (int64) 16);
    EXPECT_EQ (stream.getPosition(), (int64) 0);
    EXPECT_FALSE (stream.isExhausted());

    char buf[16];
    stream.read (buf, 16);

    EXPECT_EQ (0, memcmp (buf, "klmnopqrstuvwxyz", 16));
    EXPECT_TRUE (stream.isExhausted());
}

TEST (SubregionInputStreamTests, ZeroOffsetCoversFullData)
{
    const MemoryBlock data ("abcde", 5);
    MemoryInputStream mi (data, true);

    SubregionStream stream (&mi, 0, 5, false);

    EXPECT_EQ (stream.getTotalLength(), (int64) 5);
    EXPECT_EQ (stream.getNumBytesRemaining(), (int64) 5);

    char buf[5];
    stream.read (buf, 5);

    EXPECT_EQ (0, memcmp (buf, "abcde", 5));
    EXPECT_TRUE (stream.isExhausted());
    EXPECT_EQ (stream.getNumBytesRemaining(), (int64) 0);
}

TEST (SubregionInputStreamTests, ZeroLengthSubregionIsImmediatelyExhausted)
{
    const MemoryBlock data ("abcdefghij", 10);
    MemoryInputStream mi (data, true);

    SubregionStream stream (&mi, 5, 0, false);

    EXPECT_EQ (stream.getTotalLength(), (int64) 0);
    EXPECT_EQ (stream.getNumBytesRemaining(), (int64) 0);
    EXPECT_TRUE (stream.isExhausted());
}
