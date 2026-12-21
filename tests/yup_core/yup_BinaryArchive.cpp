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

class BinaryArchiveTests : public ::testing::Test
{
protected:
    struct UnknownLengthStream : MemoryInputStream
    {
        using MemoryInputStream::MemoryInputStream;
        int64 getTotalLength() override { return -1; }
        int read (void* data, int size) override { return MemoryInputStream::read (data, jmin (size, 1)); }
    };

    template <typename T>
    void checkPrimitive (T initial)
    {
        MemoryOutputStream out;
        BinaryOutputArchive writer (out);
        ASSERT_TRUE (writer (T {}));

        UnknownLengthStream truncated (out.getData(), out.getDataSize() - 1, false);
        BinaryInputArchive reader (truncated);
        auto value = initial;
        EXPECT_FALSE (reader (value));
        EXPECT_EQ (value, initial);

        UnknownLengthStream complete (out.getData(), out.getDataSize(), false);
        BinaryInputArchive valid (complete);
        EXPECT_TRUE (valid (value));
        EXPECT_EQ (value, T {});
    }
};

TEST_F (BinaryArchiveTests, TruncatedPrimitivesAreNotEncodedZeros)
{
    enum class Code : uint16 { nonzero = 1 };
    checkPrimitive (true);
    checkPrimitive (uint8 (1));
    checkPrimitive (uint16 (1));
    checkPrimitive (1);
    checkPrimitive (int64 (1));
    checkPrimitive (1.0f);
    checkPrimitive (1.0);
    checkPrimitive (Code::nonzero);
    checkPrimitive (String ("keep"));
}

TEST_F (BinaryArchiveTests, TruncatedCountOrLastElementFailsTheWholeLoad)
{
    MemoryOutputStream out;
    BinaryOutputArchive writer (out);
    ASSERT_TRUE (writer (std::vector<int> { 1, 2 }));

    for (auto length : { sizeof (int64) - 1, out.getDataSize() - 1 })
    {
        UnknownLengthStream input (out.getData(), length, false);
        BinaryInputArchive reader (input);
        std::vector<int> values;
        EXPECT_FALSE (reader (values));
        input.setPosition (0);
        int next = 42;
        EXPECT_FALSE (reader (next));
        EXPECT_EQ (next, 42);
    }
}

TEST_F (BinaryArchiveTests, TruncatedSetElementIsNotInserted)
{
    MemoryOutputStream out;
    out.writeInt64 (2);
    out.writeInt (7);
    out.writeShort (3);

    MemoryInputStream input (out.getData(), out.getDataSize(), false);
    BinaryInputArchive reader (input);
    std::set<int> values;
    EXPECT_FALSE (reader (values));
    EXPECT_EQ (values, std::set<int> { 7 });
}

TEST_F (BinaryArchiveTests, NestedWriteFailureStopsTheArchive)
{
    char buffer[sizeof (int64) + 1];
    MemoryOutputStream out (buffer, sizeof (buffer));
    BinaryOutputArchive writer (out);
    EXPECT_FALSE (writer (std::vector<int> { 1, 2 }));
    EXPECT_FALSE (writer (true));
    EXPECT_EQ (out.getDataSize(), sizeof (int64));
}

TEST_F (BinaryArchiveTests, LoadReplacesExistingOptionalMapAndSet)
{
    const std::map<int, int> originalMap { { 1, 2 } };
    const std::set<int> originalSet { 3 };
    MemoryOutputStream out;
    BinaryOutputArchive writer (out);
    ASSERT_TRUE (writer (std::optional<int> {}, originalMap, originalSet));

    MemoryInputStream input (out.getData(), out.getDataSize(), false);
    BinaryInputArchive reader (input);
    std::optional<int> value = 7;
    std::map<int, int> map { { 1, 8 }, { 2, 9 } };
    std::set<int> set { 4 };
    ASSERT_TRUE (reader (value, map, set));
    EXPECT_FALSE (value.has_value());
    EXPECT_EQ (map, originalMap);
    EXPECT_EQ (set, originalSet);
}

TEST_F (BinaryArchiveTests, TruncatedMapValueIsNotInserted)
{
    MemoryOutputStream out;
    out.writeInt64 (1);
    out.writeInt (7);

    MemoryInputStream input (out.getData(), out.getDataSize(), false);
    BinaryInputArchive reader (input);
    std::map<int, int> values;
    EXPECT_FALSE (reader (values));
    EXPECT_TRUE (values.empty());
}

TEST_F (BinaryArchiveTests, CharacterArraysRestoreTextAndRejectOversizedValues)
{
    MemoryOutputStream out;
    BinaryOutputArchive writer (out);
    ASSERT_TRUE (writer ("cat", "longer"));
    MemoryInputStream input (out.getData(), out.getDataSize(), false);
    BinaryInputArchive reader (input);
    char text[4] = "old";
    ASSERT_TRUE (reader (text));
    EXPECT_STREQ (text, "cat");
    EXPECT_FALSE (reader (text));
    EXPECT_STREQ (text, "cat");
}

TEST_F (BinaryArchiveTests, FixedArrayRejectsMismatchedCountBeforeReadingNextField)
{
    MemoryOutputStream out;
    BinaryOutputArchive writer (out);
    ASSERT_TRUE (writer (std::array<int, 1> { 7 }, 42));

    MemoryInputStream input (out.getData(), out.getDataSize(), false);
    BinaryInputArchive reader (input);
    std::array<int, 2> values {};
    EXPECT_FALSE (reader (values));
    EXPECT_EQ (input.getPosition(), (int64) sizeof (int64));

    input.setPosition (0);
    BinaryInputArchive valid (input);
    int single[1] {};
    int next = 0;
    ASSERT_TRUE (valid (single, next));
    EXPECT_EQ (single[0], 7);
    EXPECT_EQ (next, 42);
}

TEST_F (BinaryArchiveTests, VectorRoundTrips)
{
    const std::vector<int> original { 1, 2, 3 };
    MemoryOutputStream out;
    BinaryOutputArchive writer (out);
    EXPECT_TRUE (writer (original));

    MemoryInputStream in (out.getData(), out.getDataSize(), false);
    BinaryInputArchive reader (in);
    std::vector<int> restored;
    EXPECT_TRUE (reader (restored));
    EXPECT_EQ (restored, original);
}

TEST_F (BinaryArchiveTests, StringRoundTrips)
{
    MemoryOutputStream out;
    BinaryOutputArchive writer (out);
    EXPECT_TRUE (writer (String ("yup")));

    MemoryInputStream in (out.getData(), out.getDataSize(), false);
    BinaryInputArchive reader (in);
    String restored;
    EXPECT_TRUE (reader (restored));
    EXPECT_EQ (restored, String ("yup"));
}

TEST_F (BinaryArchiveTests, StringLengthBeyondInputIsRejected)
{
    MemoryOutputStream out;
    out.writeInt (1 << 30);

    MemoryInputStream in (out.getData(), out.getDataSize(), false);
    BinaryInputArchive reader (in);
    String restored;
    EXPECT_FALSE (reader (restored));
}

TEST_F (BinaryArchiveTests, NegativeStringLengthIsRejected)
{
    MemoryOutputStream out;
    out.writeInt (-1);

    MemoryInputStream in (out.getData(), out.getDataSize(), false);
    BinaryInputArchive reader (in);
    String restored;
    EXPECT_FALSE (reader (restored));
}

TEST_F (BinaryArchiveTests, ContainerCountBeyondInputIsRejected)
{
    MemoryOutputStream out;
    out.writeInt64 ((int64) 1 << 40);
    out.writeInt (7);

    MemoryInputStream in (out.getData(), out.getDataSize(), false);
    BinaryInputArchive reader (in);
    std::vector<int> restored;
    EXPECT_FALSE (reader (restored));
    EXPECT_TRUE (restored.empty());
}

TEST_F (BinaryArchiveTests, NegativeContainerCountIsRejected)
{
    MemoryOutputStream out;
    out.writeInt64 (-5);

    MemoryInputStream in (out.getData(), out.getDataSize(), false);
    BinaryInputArchive reader (in);
    std::vector<int> restored;
    EXPECT_FALSE (reader (restored));
    EXPECT_TRUE (restored.empty());
}
