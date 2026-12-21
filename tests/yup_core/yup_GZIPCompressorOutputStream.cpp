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

TEST (GZIPCompressorOutputStreamTests, EmptyInputProducesDecompressableOutput)
{
    MemoryOutputStream compressed;
    {
        GZIPCompressorOutputStream zipper (compressed, 6);
        // Write nothing
    }

    MemoryInputStream compressedInput (compressed.getData(), compressed.getDataSize(), false);
    GZIPDecompressorInputStream unzipper (compressedInput);

    MemoryOutputStream uncompressed;
    uncompressed << unzipper;

    EXPECT_EQ ((size_t) 0, uncompressed.getDataSize());
}

TEST (GZIPCompressorOutputStreamTests, FailedInitialisationStopsFinalisation)
{
    MemoryOutputStream output;
    GZIPCompressorOutputStream compressor (output, 6, 100);
    EXPECT_FALSE (compressor.writeByte ('x'));
    EXPECT_FALSE (compressor.finish());
    EXPECT_EQ (output.getDataSize(), 0u);
}

TEST (GZIPCompressorOutputStreamTests, RejectedTrailerRemainsAFailure)
{
    char bytes[2];
    MemoryOutputStream output (bytes, sizeof (bytes));
    GZIPCompressorOutputStream compressor (output);
    EXPECT_FALSE (compressor.finish());
    EXPECT_FALSE (compressor.finish());
}

TEST (GZIPCompressorOutputStreamTests, KnownDataRoundTrip)
{
    const char* originalText = "Hello, GZIP compression test!";
    const size_t len = std::strlen (originalText);

    MemoryOutputStream compressed;
    {
        GZIPCompressorOutputStream zipper (compressed, 6);
        zipper.write (originalText, len);
    }

    MemoryInputStream compressedInput (compressed.getData(), compressed.getDataSize(), false);
    GZIPDecompressorInputStream unzipper (compressedInput);

    MemoryOutputStream uncompressed;
    uncompressed << unzipper;

    EXPECT_EQ (len, uncompressed.getDataSize());
    EXPECT_EQ (0, memcmp (uncompressed.getData(), originalText, len));
}

TEST (GZIPCompressorOutputStreamTests, AllByteValuesRoundTrip)
{
    // Ensure all 256 possible byte values survive compression/decompression
    unsigned char allBytes[256];
    for (int i = 0; i < 256; ++i)
        allBytes[i] = static_cast<unsigned char> (i);

    MemoryOutputStream compressed;
    {
        GZIPCompressorOutputStream zipper (compressed, 6);
        zipper.write (allBytes, sizeof (allBytes));
    }

    MemoryInputStream compressedInput (compressed.getData(), compressed.getDataSize(), false);
    GZIPDecompressorInputStream unzipper (compressedInput);

    MemoryOutputStream uncompressed;
    uncompressed << unzipper;

    EXPECT_EQ (uncompressed.getDataSize(), sizeof (allBytes));
    EXPECT_EQ (memcmp (uncompressed.getData(), allBytes, sizeof (allBytes)), 0);
}

TEST (GZIPCompressorOutputStreamTests, SingleByteRoundTrip)
{
    const unsigned char singleByte = 0x42;

    MemoryOutputStream compressed;
    {
        GZIPCompressorOutputStream zipper (compressed, 6);
        zipper.write (&singleByte, 1);
    }

    MemoryInputStream compressedInput (compressed.getData(), compressed.getDataSize(), false);
    GZIPDecompressorInputStream unzipper (compressedInput);

    MemoryOutputStream uncompressed;
    uncompressed << unzipper;

    ASSERT_EQ (uncompressed.getDataSize(), (size_t) 1);
    EXPECT_EQ (static_cast<const unsigned char*> (uncompressed.getData())[0], singleByte);
}

TEST (GZIPCompressorOutputStreamTests, Zipping)
{
    Random& rng = Random::getSystemRandom();

    for (int i = 100; --i >= 0;)
    {
        MemoryOutputStream original, compressed, uncompressed;

        {
            GZIPCompressorOutputStream zipper (compressed, rng.nextInt (10));

            for (int j = rng.nextInt (100); --j >= 0;)
            {
                MemoryBlock data ((unsigned int) (rng.nextInt (2000) + 1));

                for (int k = (int) data.getSize(); --k >= 0;)
                    data[k] = (char) rng.nextInt (255);

                original << data;
                zipper << data;
            }
        }

        {
            MemoryInputStream compressedInput (compressed.getData(), compressed.getDataSize(), false);
            GZIPDecompressorInputStream unzipper (compressedInput);

            uncompressed << unzipper;
        }

        EXPECT_EQ ((int) uncompressed.getDataSize(), (int) original.getDataSize());

        if (original.getDataSize() == uncompressed.getDataSize())
            EXPECT_TRUE (memcmp (uncompressed.getData(), original.getData(), original.getDataSize()) == 0);
    }
}
