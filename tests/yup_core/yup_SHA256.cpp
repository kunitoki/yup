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

#include <gtest/gtest.h>

#include <yup_core/yup_core.h>

using namespace yup;

class SHA256Tests : public ::testing::Test
{
protected:
    /** Gives a few bytes at a time, as a socket or a pipe does. */
    class TrickleInputStream : public InputStream
    {
    public:
        TrickleInputStream (const void* data, size_t numBytes)
            : source (data, numBytes, false)
        {
        }

        int64 getTotalLength() override { return source.getTotalLength(); }

        bool isExhausted() override { return source.isExhausted(); }

        int read (void* destination, int maxBytesToRead) override { return source.read (destination, jmin (maxBytesToRead, 7)); }

        int64 getPosition() override { return source.getPosition(); }

        bool setPosition (int64 newPosition) override { return source.setPosition (newPosition); }

    private:
        MemoryInputStream source;
    };

    static String hashOf (const std::string& text)
    {
        return SHA256 (text.data(), text.size()).toHexString();
    }

    static constexpr const char* emptyHash = "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855";
    static constexpr const char* abcHash = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
};

TEST_F (SHA256Tests, HashesKnownVectors)
{
    EXPECT_EQ (hashOf (""), String (emptyHash));
    EXPECT_EQ (hashOf ("abc"), String (abcHash));

    EXPECT_EQ (hashOf ("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"),
               String ("248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"));

    EXPECT_EQ (hashOf ("The quick brown fox jumps over the lazy dog"),
               String ("d7a8fbb307d7809469ca9abcb0082e4f8d5651e46d3cdb762d02d0bf37c9e592"));
}

TEST_F (SHA256Tests, HashesLengthsAroundTheBlockPadding)
{
    EXPECT_EQ (hashOf (std::string (55, 'a')), String ("9f4390f8d30c2dd92ec9f095b65e2b9ae9b0a925a5258e241c9f1e910f734318"));
    EXPECT_EQ (hashOf (std::string (56, 'a')), String ("b35439a4ac6f0948b6d6f9e3c6af0f5f590ce20f1bde7090ef7970686ec6738a"));
    EXPECT_EQ (hashOf (std::string (63, 'a')), String ("7d3e74a05d7db15bce4ad9ec0658ea98e3f06eeecf16b4c6fff2da457ddc2f34"));
    EXPECT_EQ (hashOf (std::string (64, 'a')), String ("ffe054fe7ae0cb6dc65c3af9b61d5209f439851db43d0ba5997337df154668eb"));
    EXPECT_EQ (hashOf (std::string (65, 'a')), String ("635361c48bb9eab14198e76ea8ab7f1a41685d6ad62aa9146d301d4f17eb0ae0"));
    EXPECT_EQ (hashOf (std::string (119, 'a')), String ("31eba51c313a5c08226adf18d4a359cfdfd8d2e816b13f4af952f7ea6584dcfb"));
    EXPECT_EQ (hashOf (std::string (120, 'a')), String ("2f3d335432c70b580af0e8e1b3674a7c020d683aa5f73aaaedfdc55af904c21c"));
}

TEST_F (SHA256Tests, HashesTheSameFromEverySource)
{
    const String text ("abc");

    EXPECT_EQ (SHA256 (text.toUTF8()).toHexString(), String (abcHash));
    EXPECT_EQ (SHA256 (MemoryBlock ("abc", 3)).toHexString(), String (abcHash));

    MemoryInputStream stream ("abc", 3, false);
    EXPECT_EQ (SHA256 (stream).toHexString(), String (abcHash));
}

TEST_F (SHA256Tests, HashesAStreamGivingShortReads)
{
    uint8 data[1000];
    for (int i = 0; i < 1000; ++i)
        data[i] = (uint8) (i % 251);

    TrickleInputStream stream (data, sizeof (data));

    EXPECT_EQ (SHA256 (stream).toHexString(), String ("4e4c294b331f7a2099a379bec34b9f9fc03dc46ab465d998f4d683da53487e6d"));
}

TEST_F (SHA256Tests, StopsAtTheMaximumBytesToRead)
{
    MemoryInputStream stream ("abcdef", 6, false);

    EXPECT_EQ (SHA256 (stream, 3).toHexString(), String (abcHash));
    EXPECT_EQ (stream.getPosition(), 3);
}

TEST_F (SHA256Tests, HashesTheContentsOfAFile)
{
    const TemporaryFile temporary (".txt");
    ASSERT_TRUE (temporary.getFile().replaceWithData ("abc", 3));

    EXPECT_EQ (SHA256 (temporary.getFile()).toHexString(), String (abcHash));
}

TEST_F (SHA256Tests, LeavesZerosForAFileThatCantBeOpened)
{
    const auto missing = File::getSpecialLocation (File::tempDirectory).getChildFile ("yup_sha256_" + Uuid().toString());

    EXPECT_EQ (SHA256 (missing), SHA256());
    EXPECT_NE (SHA256 (missing).toHexString(), String (emptyHash));
}

TEST_F (SHA256Tests, GivesTheRawBytesOfTheHexString)
{
    const SHA256 hash ("abc", 3);
    const auto raw = hash.getRawData();

    ASSERT_EQ (raw.size(), (size_t) 32);
    EXPECT_EQ (raw[0], 0xba);
    EXPECT_EQ (raw[31], 0xad);
    EXPECT_EQ (String::toHexString (raw.data(), (int) raw.size(), 0), hash.toHexString());
}

TEST_F (SHA256Tests, ComparesByHash)
{
    EXPECT_TRUE (SHA256 ("hello", 5) == SHA256 ("hello", 5));
    EXPECT_TRUE (SHA256 ("hello", 5) != SHA256 ("world", 5));
    EXPECT_FALSE (SHA256 ("hello", 5) != SHA256 ("hello", 5));
}
