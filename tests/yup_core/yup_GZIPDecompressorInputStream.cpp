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

TEST (GZIPDecompressorInputStreamTests, Read)
{
    const MemoryBlock data ("abcdefghijklmnopqrstuvwxyz", 26);

    MemoryOutputStream mo;
    GZIPCompressorOutputStream gzipOutputStream (mo);
    gzipOutputStream.write (data.getData(), data.getSize());
    gzipOutputStream.flush();

    MemoryInputStream mi (mo.getData(), mo.getDataSize(), false);
    GZIPDecompressorInputStream stream (&mi, false, GZIPDecompressorInputStream::zlibFormat, (int64) data.getSize());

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

TEST (GZIPDecompressorInputStreamTests, FailedSeekDoesNotResetTheDecoder)
{
    struct SequentialStream : MemoryInputStream
    {
        using MemoryInputStream::MemoryInputStream;
        bool setPosition (int64) override { return false; }
    };

    MemoryOutputStream compressed;
    GZIPCompressorOutputStream output (compressed);
    ASSERT_TRUE (output.write ("abcd", 4));
    output.flush();

    SequentialStream input (compressed.getData(), compressed.getDataSize(), false);
    GZIPDecompressorInputStream stream (input);
    ASSERT_EQ (stream.readByte(), 'a');
    EXPECT_FALSE (stream.setPosition (-1));
    EXPECT_FALSE (stream.setPosition (0));
    EXPECT_EQ (stream.readByte(), 'b');
    EXPECT_FALSE (stream.setPosition (10));
    EXPECT_EQ (stream.getPosition(), 4);
}

TEST (GZIPDecompressorInputStreamTests, Skip)
{
    const MemoryBlock data ("abcdefghijklmnopqrstuvwxyz", 26);

    MemoryOutputStream mo;
    GZIPCompressorOutputStream gzipOutputStream (mo);
    gzipOutputStream.write (data.getData(), data.getSize());
    gzipOutputStream.flush();

    MemoryInputStream mi (mo.getData(), mo.getDataSize(), false);
    GZIPDecompressorInputStream stream (&mi, false, GZIPDecompressorInputStream::zlibFormat, (int64) data.getSize());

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

TEST (GZIPDecompressorInputStreamTests, TotalLengthMatchesKnownLength)
{
    const MemoryBlock data ("hello world", 11);

    MemoryOutputStream mo;
    GZIPCompressorOutputStream gzipOutputStream (mo);
    gzipOutputStream.write (data.getData(), data.getSize());
    gzipOutputStream.flush();

    MemoryInputStream mi (mo.getData(), mo.getDataSize(), false);
    GZIPDecompressorInputStream stream (&mi, false, GZIPDecompressorInputStream::zlibFormat, (int64) data.getSize());

    EXPECT_EQ (stream.getTotalLength(), (int64) data.getSize());
    EXPECT_EQ (stream.getNumBytesRemaining(), (int64) data.getSize());
    EXPECT_FALSE (stream.isExhausted());
}

TEST (GZIPDecompressorInputStreamTests, NumBytesRemainingDecreasesOnRead)
{
    const MemoryBlock data ("abcdefgh", 8);

    MemoryOutputStream mo;
    GZIPCompressorOutputStream gzipOutputStream (mo);
    gzipOutputStream.write (data.getData(), data.getSize());
    gzipOutputStream.flush();

    MemoryInputStream mi (mo.getData(), mo.getDataSize(), false);
    GZIPDecompressorInputStream stream (&mi, false, GZIPDecompressorInputStream::zlibFormat, (int64) data.getSize());

    EXPECT_EQ (stream.getNumBytesRemaining(), (int64) 8);

    char buf[3];
    stream.read (buf, 3);

    EXPECT_EQ (stream.getPosition(), (int64) 3);
    EXPECT_EQ (stream.getNumBytesRemaining(), (int64) 5);
    EXPECT_FALSE (stream.isExhausted());
}

TEST (GZIPDecompressorInputStreamTests, DecompressedContentMatchesOriginal)
{
    const char* originalText = "The quick brown fox jumps over the lazy dog";
    const size_t len = std::strlen (originalText);
    const MemoryBlock data (originalText, len);

    MemoryOutputStream mo;
    GZIPCompressorOutputStream gzipOutputStream (mo);
    gzipOutputStream.write (data.getData(), data.getSize());
    gzipOutputStream.flush();

    MemoryInputStream mi (mo.getData(), mo.getDataSize(), false);
    GZIPDecompressorInputStream stream (&mi, false, GZIPDecompressorInputStream::zlibFormat, (int64) data.getSize());

    MemoryBlock result (len);
    stream.read (result.getData(), (int) len);

    EXPECT_EQ (0, memcmp (result.getData(), originalText, len));
}

TEST (GZIPDecompressorInputStreamTests, OutputIsBoundedByDeclaredLength)
{
    const MemoryBlock data ("abcdefghijklmnopqrstuvwxyz", 26);

    MemoryOutputStream mo;
    GZIPCompressorOutputStream gzipOutputStream (mo);
    gzipOutputStream.write (data.getData(), data.getSize());
    gzipOutputStream.flush();

    MemoryInputStream mi (mo.getData(), mo.getDataSize(), false);
    GZIPDecompressorInputStream stream (&mi, false, GZIPDecompressorInputStream::zlibFormat, 5);

    MemoryBlock result (data.getSize());
    EXPECT_EQ (stream.read (result.getData(), (int) data.getSize()), 5);
    EXPECT_EQ (stream.getPosition(), (int64) 5);
    EXPECT_TRUE (stream.isExhausted());
    EXPECT_EQ (stream.read (result.getData(), (int) data.getSize()), 0);
    EXPECT_EQ (0, memcmp (result.getData(), "abcde", 5));
}
