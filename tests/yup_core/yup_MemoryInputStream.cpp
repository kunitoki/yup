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

namespace
{
String createRandomWideCharString (Random& r)
{
    yup_wchar buffer[50] = { 0 };

    for (int i = 0; i < numElementsInArray (buffer) - 1; ++i)
    {
        if (r.nextBool())
        {
            do
            {
                buffer[i] = (yup_wchar) (1 + r.nextInt (0x10ffff - 1));
            } while (! CharPointer_UTF16::canRepresent (buffer[i]));
        }
        else
            buffer[i] = (yup_wchar) (1 + r.nextInt (0xff));
    }

    return CharPointer_UTF32 (buffer);
}
} // namespace

TEST (MemoryInputStreamTests, StringContainsAllUtf8BytesWithoutTerminator)
{
    const auto text = String::fromUTF8 ("A\xc3\xa9\xf0\x9f\x98\x80");
    MemoryInputStream input (text);
    ASSERT_EQ (input.getTotalLength(), (int64) text.getNumBytesAsUTF8());
    EXPECT_EQ (std::memcmp (input.getData(), text.toRawUTF8(), input.getDataSize()), 0);
}

TEST (MemoryInputStreamTests, Basics)
{
    Random r = Random::getSystemRandom();

    int randomInt = r.nextInt();
    int64 randomInt64 = r.nextInt64();
    double randomDouble = r.nextDouble();
    String randomString (createRandomWideCharString (r));

    MemoryOutputStream mo;
    mo.writeInt (randomInt);
    mo.writeIntBigEndian (randomInt);
    mo.writeCompressedInt (randomInt);
    mo.writeString (randomString);
    mo.writeInt64 (randomInt64);
    mo.writeInt64BigEndian (randomInt64);
    mo.writeDouble (randomDouble);
    mo.writeDoubleBigEndian (randomDouble);

    MemoryInputStream mi (mo.getData(), mo.getDataSize(), false);
    EXPECT_EQ (mi.readInt(), randomInt);
    EXPECT_EQ (mi.readIntBigEndian(), randomInt);
    EXPECT_EQ (mi.readCompressedInt(), randomInt);
    EXPECT_EQ (mi.readString(), randomString);
    EXPECT_EQ (mi.readInt64(), randomInt64);
    EXPECT_EQ (mi.readInt64BigEndian(), randomInt64);
    EXPECT_EQ (mi.readDouble(), randomDouble);
    EXPECT_EQ (mi.readDoubleBigEndian(), randomDouble);
}

TEST (MemoryInputStreamTests, CompressedIntRoundTripsExtremeValues)
{
    const int values[] = { 0, 1, -1, std::numeric_limits<int>::max(), std::numeric_limits<int>::min() };

    MemoryOutputStream mo;

    for (auto value : values)
        mo.writeCompressedInt (value);

    MemoryInputStream mi (mo.getData(), mo.getDataSize(), false);

    for (auto value : values)
        EXPECT_EQ (mi.readCompressedInt(), value);
}

TEST (MemoryInputStreamTests, Read)
{
    const MemoryBlock data ("abcdefghijklmnopqrstuvwxyz", 26);
    MemoryInputStream stream (data, true);

    EXPECT_EQ (stream.getPosition(), (int64) 0);
    EXPECT_EQ (stream.getTotalLength(), (int64) data.getSize());
    EXPECT_EQ (stream.getNumBytesRemaining(), stream.getTotalLength());
    EXPECT_FALSE (stream.isExhausted());

    size_t numBytesRead = 0;
    MemoryBlock readBuffer (data.getSize());

    while (numBytesRead < data.getSize())
    {
        numBytesRead += (size_t) stream.read (&readBuffer[numBytesRead], 3);

        EXPECT_EQ (stream.getPosition(), (int64) numBytesRead);
        EXPECT_EQ (stream.getNumBytesRemaining(), (int64) (data.getSize() - numBytesRead));
        EXPECT_EQ (stream.isExhausted(), (numBytesRead == data.getSize()));
    }

    EXPECT_EQ (stream.getPosition(), (int64) data.getSize());
    EXPECT_EQ (stream.getNumBytesRemaining(), (int64) 0);
    EXPECT_TRUE (stream.isExhausted());

    EXPECT_TRUE (readBuffer == data);
}

TEST (MemoryInputStreamTests, TypedReadsAccumulatePartialChunks)
{
    struct ChunkedStream : MemoryInputStream
    {
        using MemoryInputStream::MemoryInputStream;
        int read (void* dest, int size) override { return MemoryInputStream::read (dest, jmin (1, size)); }
    };

    MemoryOutputStream out;
    out.writeShort (1234);
    out.writeIntBigEndian (123456);
    out.writeInt64 (-123456);
    out.writeCompressedInt (-123456);
    out.writeByte (1);
    ChunkedStream input (out.getData(), out.getDataSize(), false);
    EXPECT_EQ (input.readShort(), 1234);
    EXPECT_EQ (input.readIntBigEndian(), 123456);
    EXPECT_EQ (input.readInt64(), -123456);
    EXPECT_EQ (input.readCompressedInt(), -123456);
    EXPECT_EQ (input.readShort(), 0);
}

TEST (MemoryInputStreamTests, OutOfRangeSeekPreservesPosition)
{
    MemoryInputStream input ("abcd", 4, false);
    ASSERT_TRUE (input.setPosition (2));
    EXPECT_FALSE (input.setPosition (-1));
    EXPECT_FALSE (input.setPosition (5));
    EXPECT_EQ (input.getPosition(), 2);
}

TEST (MemoryInputStreamTests, MaximumSkipFromNonzeroPositionStopsAtEnd)
{
    MemoryInputStream input ("abcd", 4, false);
    input.setPosition (1);
    input.skipNextBytes (std::numeric_limits<int64>::max());
    EXPECT_EQ (input.getPosition(), 4);
}

TEST (MemoryInputStreamTests, Skip)
{
    const MemoryBlock data ("abcdefghijklmnopqrstuvwxyz", 26);
    MemoryInputStream stream (data, true);

    stream.setPosition (0);
    EXPECT_EQ (stream.getPosition(), (int64) 0);
    EXPECT_EQ (stream.getTotalLength(), (int64) data.getSize());
    EXPECT_EQ (stream.getNumBytesRemaining(), stream.getTotalLength());
    EXPECT_FALSE (stream.isExhausted());

    size_t numBytesRead = 0;
    const int numBytesToSkip = 5;

    while (numBytesRead < data.getSize())
    {
        stream.skipNextBytes (numBytesToSkip);
        numBytesRead += numBytesToSkip;
        numBytesRead = std::min (numBytesRead, data.getSize());

        EXPECT_EQ (stream.getPosition(), (int64) numBytesRead);
        EXPECT_EQ (stream.getNumBytesRemaining(), (int64) (data.getSize() - numBytesRead));
        EXPECT_EQ (stream.isExhausted(), (numBytesRead == data.getSize()));
    }

    EXPECT_EQ (stream.getPosition(), (int64) data.getSize());
    EXPECT_EQ (stream.getNumBytesRemaining(), (int64) 0);
    EXPECT_TRUE (stream.isExhausted());
}

TEST (MemoryInputStreamTests, SetPositionAndReread)
{
    const MemoryBlock data ("hello", 5);
    MemoryInputStream stream (data, true);

    char buf[3];
    stream.read (buf, 3);
    EXPECT_EQ (stream.getPosition(), (int64) 3);

    stream.setPosition (0);
    EXPECT_EQ (stream.getPosition(), (int64) 0);
    EXPECT_FALSE (stream.isExhausted());

    char buf2[5];
    stream.read (buf2, 5);
    EXPECT_EQ (0, memcmp (buf2, "hello", 5));
}

TEST (MemoryInputStreamTests, ReadSingleBytes)
{
    const MemoryBlock data ("XYZ", 3);
    MemoryInputStream stream (data, true);

    EXPECT_EQ ((char) stream.readByte(), 'X');
    EXPECT_EQ ((char) stream.readByte(), 'Y');
    EXPECT_EQ ((char) stream.readByte(), 'Z');
    EXPECT_TRUE (stream.isExhausted());
}

TEST (MemoryInputStreamTests, ConstructFromRawPointerKeepsAccess)
{
    const char rawData[] = { 1, 2, 3, 4 };
    MemoryInputStream stream (rawData, sizeof (rawData), false);

    EXPECT_EQ (stream.getTotalLength(), (int64) 4);

    char buf[4];
    stream.read (buf, 4);
    EXPECT_EQ (0, memcmp (buf, rawData, 4));
    EXPECT_TRUE (stream.isExhausted());
}
