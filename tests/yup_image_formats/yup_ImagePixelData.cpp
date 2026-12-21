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

#include "yup_ImageFormatTools.h"

#include <memory>
#include <stdexcept>
#include <utility>

using namespace yup;
// ======================================================================
// ImagePixelData tests
// ======================================================================

TEST (ImagePixelDataTests, RgbaSetPixelWritesAtCorrectRowOffset)
{
    ImagePixelData bitmap (2, 2, PixelFormat::RGBA);
    bitmap.clear();

    bitmap.setPixel (1, 1, 0x80123456);

    const auto raw = bitmap.getRawData();

    ASSERT_EQ (raw.size(), 16u);
    EXPECT_EQ (raw[12], 0x12);
    EXPECT_EQ (raw[13], 0x34);
    EXPECT_EQ (raw[14], 0x56);
    EXPECT_EQ (raw[15], 0x80);
    EXPECT_EQ (bitmap.getPixel (1, 1), 0x80123456u);
}

TEST (ImagePixelDataTests, DefaultConstructorCreatesEmptyBitmap)
{
    ImagePixelData bitmap;
    EXPECT_FALSE (bitmap.isValid());
    EXPECT_EQ (bitmap.duplicate(), nullptr);

    EXPECT_EQ (bitmap.getWidth(), 0);
    EXPECT_EQ (bitmap.getHeight(), 0);
    EXPECT_EQ (bitmap.getPixelFormat(), PixelFormat::RGBA);
    EXPECT_EQ (bitmap.getPixelStride(), 4);
    EXPECT_TRUE (bitmap.getRawData().empty());

    EXPECT_NO_THROW (bitmap.clear());
    EXPECT_NO_THROW (bitmap.fill (0xffffffff));
    EXPECT_THROW (bitmap.getPixel (0, 0), std::out_of_range);
}

TEST (ImagePixelDataTests, ConstructorAdoptsProvidedPixelData)
{
    auto pixels = std::unique_ptr<uint8[]> (new uint8[4] { 0x12, 0x34, 0x56, 0x80 });

    ImagePixelData bitmap (1, 1, PixelFormat::RGBA, std::unique_ptr<const uint8[]> (pixels.release()));

    EXPECT_EQ (bitmap.getRawData().size(), 4u);
    EXPECT_EQ (bitmap.getPixel (0, 0), 0x80123456u);

    bitmap.setPixel (0, 0, 0xffabcdef);
    EXPECT_EQ (bitmap.getPixel (0, 0), 0xffabcdefu);
}

TEST (ImagePixelDataTests, FillWritesExpectedBytesForRGBA)
{
    ImagePixelData bitmap (2, 2, PixelFormat::RGBA);

    bitmap.fill (0x80123456);

    const auto raw = bitmap.getRawData();

    ASSERT_EQ (raw.size(), 16u);
    for (size_t i = 0; i < raw.size(); i += 4)
    {
        EXPECT_EQ (raw[i], 0x12);
        EXPECT_EQ (raw[i + 1], 0x34);
        EXPECT_EQ (raw[i + 2], 0x56);
        EXPECT_EQ (raw[i + 3], 0x80);
    }
}

TEST (ImagePixelDataTests, FillWritesExpectedBytesForRGB)
{
    ImagePixelData bitmap (2, 1, PixelFormat::RGB);

    bitmap.fill (0x80123456);

    const auto raw = bitmap.getRawData();

    ASSERT_EQ (raw.size(), 6u);
    EXPECT_EQ (raw[0], 0x12);
    EXPECT_EQ (raw[1], 0x34);
    EXPECT_EQ (raw[2], 0x56);
    EXPECT_EQ (raw[3], 0x12);
    EXPECT_EQ (raw[4], 0x34);
    EXPECT_EQ (raw[5], 0x56);
}

TEST (ImagePixelDataTests, FillWritesExpectedBytesForGrayscale)
{
    ImagePixelData bitmap (3, 1, PixelFormat::Grayscale);

    bitmap.fill (0xff00ff00u);

    const auto raw = bitmap.getRawData();

    ASSERT_EQ (raw.size(), 3u);
    EXPECT_EQ (raw[0], 182);
    EXPECT_EQ (raw[1], 182);
    EXPECT_EQ (raw[2], 182);
    EXPECT_EQ (bitmap.getPixel (2, 0), 0xffb6b6b6u);
}

TEST (ImagePixelDataTests, MutableRawDataUpdatesPixelValues)
{
    ImagePixelData bitmap (1, 1, PixelFormat::RGB);

    auto raw = bitmap.getRawData();
    ASSERT_EQ (raw.size(), 3u);

    raw[0] = 0x12;
    raw[1] = 0x34;
    raw[2] = 0x56;

    EXPECT_EQ (bitmap.getPixel (0, 0), 0xff123456u);
}

TEST (ImagePixelDataTests, ClearZerosRawData)
{
    ImagePixelData bitmap (2, 2, PixelFormat::RGBA);

    bitmap.fill (0xffffffff);
    bitmap.clear();

    const auto raw = bitmap.getRawData();

    ASSERT_EQ (raw.size(), 16u);
    for (const auto byte : raw)
        EXPECT_EQ (byte, 0);
}

TEST (ImagePixelDataTests, MoveConstructorPreservesPixelDataAndStrides)
{
    ImagePixelData original (2, 2, PixelFormat::RGBA);
    original.setPixel (1, 1, 0x80123456);

    ImagePixelData moved (std::move (original));

    EXPECT_EQ (moved.getWidth(), 2);
    EXPECT_EQ (moved.getHeight(), 2);
    EXPECT_EQ (moved.getPixelStride(), 4);
    EXPECT_EQ (moved.getRawData().size(), 16u);
    EXPECT_EQ (moved.getPixel (1, 1), 0x80123456u);

    EXPECT_EQ (original.getWidth(), 0);
    EXPECT_EQ (original.getHeight(), 0);
    EXPECT_EQ (original.getRawData().size(), 0u);
}

TEST (ImagePixelDataTests, MoveAssignmentPreservesPixelDataAndStrides)
{
    ImagePixelData source (2, 1, PixelFormat::RGB);
    source.setPixel (1, 0, 0x80123456);

    ImagePixelData target (1, 1, PixelFormat::Grayscale);
    target = std::move (source);

    EXPECT_EQ (target.getWidth(), 2);
    EXPECT_EQ (target.getHeight(), 1);
    EXPECT_EQ (target.getPixelFormat(), PixelFormat::RGB);
    EXPECT_EQ (target.getPixelStride(), 3);
    EXPECT_EQ (target.getRawData().size(), 6u);
    EXPECT_EQ (target.getPixel (1, 0), 0xff123456u);
}

TEST (ImagePixelDataTests, ConstructorRejectsInvalidDimensions)
{
    EXPECT_THROW (ImagePixelData (0, 1, PixelFormat::RGBA), std::invalid_argument);
    EXPECT_THROW (ImagePixelData (1, 0, PixelFormat::RGBA), std::invalid_argument);
    EXPECT_THROW (ImagePixelData (-1, 1, PixelFormat::RGBA), std::invalid_argument);
    EXPECT_THROW (ImagePixelData (1, -1, PixelFormat::RGBA), std::invalid_argument);
    EXPECT_THROW (ImagePixelData (1, 1, static_cast<PixelFormat> (255)), std::runtime_error);
}

TEST (ImagePixelDataTests, ConstructorRejectsMissingOrTruncatedStorage)
{
    const uint8 bytes[] = { 1, 2, 3 };
    EXPECT_THROW (ImagePixelData (1, 1, PixelFormat::RGBA, Span<const uint8> (bytes, sizeof (bytes))), std::invalid_argument);
    EXPECT_THROW (ImagePixelData (1, 1, PixelFormat::RGBA, std::unique_ptr<const uint8[]>()), std::invalid_argument);
}

TEST (ImagePixelDataTests, DuplicateOwnsIndependentStorage)
{
    for (auto format : { PixelFormat::Grayscale, PixelFormat::RGB, PixelFormat::RGBA })
    {
        auto bitmap = generateTestImage (8, 6, format);
        ASSERT_TRUE (bitmap.isValid());
        auto copy = bitmap.duplicate();
        ASSERT_NE (copy, nullptr);
        EXPECT_TRUE (imagesAreEqualRGBA (bitmap, *copy));
        copy->clear();
        EXPECT_NE (bitmap.getPixel (0, 0), copy->getPixel (0, 0));
    }
}

TEST (ImagePixelDataTests, PixelAccessRejectsOutOfRangeCoordinates)
{
    ImagePixelData bitmap (2, 2, PixelFormat::RGBA);

    EXPECT_THROW (bitmap.setPixel (-1, 0, 0xffffffff), std::out_of_range);
    EXPECT_THROW (bitmap.setPixel (0, -1, 0xffffffff), std::out_of_range);
    EXPECT_THROW (bitmap.setPixel (2, 0, 0xffffffff), std::out_of_range);
    EXPECT_THROW (bitmap.setPixel (0, 2, 0xffffffff), std::out_of_range);
    EXPECT_THROW (bitmap.getPixel (2, 0), std::out_of_range);
    EXPECT_THROW (bitmap.getPixel (0, 2), std::out_of_range);
}

// ======================================================================
// Generated test image helpers
// ======================================================================

TEST (ImagePixelDataTests, GenerateTestImageCreatesValidCheckerboard)
{
    auto img = generateTestImage (8, 8, PixelFormat::RGB);

    EXPECT_TRUE (img.isValid());
    EXPECT_EQ (img.getWidth(), 8);
    EXPECT_EQ (img.getHeight(), 8);
    EXPECT_EQ (img.getPixelFormat(), PixelFormat::RGB);

    EXPECT_EQ (img.getPixel (0, 0), 0xFFFF0000u);
    EXPECT_EQ (img.getPixel (4, 0), 0xFF0000FFu);
}

TEST (ImagePixelDataTests, GenerateTestImageRgbaHasAlphaValues)
{
    auto img = generateTestImage (8, 8, PixelFormat::RGBA);

    EXPECT_EQ (img.getPixel (0, 0), 0x80FF0000u);
    EXPECT_EQ (img.getPixel (4, 0), 0x800000FFu);
}

TEST (ImagePixelDataTests, GenerateSolidImageCreatesUniformImage)
{
    auto img = generateSolidImage (4, 4, PixelFormat::RGBA, 0xCC998877u);

    EXPECT_TRUE (img.isValid());
    for (int y = 0; y < 4; ++y)
    {
        for (int x = 0; x < 4; ++x)
            EXPECT_EQ (img.getPixel (x, y), 0xCC998877u);
    }
}

TEST (ImagePixelDataTests, ImagesAreEqualDetectsDifferences)
{
    auto a = generateSolidImage (4, 4, PixelFormat::RGB, 0xFFFF0000u);
    auto b = generateSolidImage (4, 4, PixelFormat::RGB, 0xFFFF0000u);

    EXPECT_TRUE (imagesAreEqual (a, b, 0));

    b.setPixel (0, 0, 0xFF0000FFu);
    EXPECT_FALSE (imagesAreEqual (a, b, 0));
}

TEST (ImagePixelDataTests, ImagesAreEqualRejectsDifferentSizes)
{
    auto a = generateSolidImage (4, 4, PixelFormat::RGB);
    auto b = generateSolidImage (8, 8, PixelFormat::RGB);

    EXPECT_FALSE (imagesAreEqual (a, b));
}

TEST (ImagePixelDataTests, ImagesAreEqualRejectsDifferentFormats)
{
    auto a = generateSolidImage (4, 4, PixelFormat::RGB);
    auto b = generateSolidImage (4, 4, PixelFormat::RGBA);

    EXPECT_FALSE (imagesAreEqual (a, b));
}

TEST (ImagePixelDataTests, ImagesAreEqualWithTolerance)
{
    auto a = generateSolidImage (4, 4, PixelFormat::RGB, 0xFF102030u);
    auto b = generateSolidImage (4, 4, PixelFormat::RGB, 0xFF132433u);

    EXPECT_FALSE (imagesAreEqual (a, b, 0));
    EXPECT_TRUE (imagesAreEqual (a, b, 5));
}

// ======================================================================
// ImagePixelData::toRGBA tests
// ======================================================================

TEST (ImagePixelDataTests, ToRGBAOnGrayscaleImageReturnsFourBytesPerPixel)
{
    ImagePixelData bitmap (4, 1, PixelFormat::Grayscale);
    auto raw = bitmap.getRawData();
    raw[0] = 0;
    raw[1] = 128;
    raw[2] = 255;
    raw[3] = 64;

    auto result = bitmap.toRGBA (false);

    ASSERT_EQ (result.size(), 16u);
    EXPECT_EQ (result[0], 0);
    EXPECT_EQ (result[1], 0);
    EXPECT_EQ (result[2], 0);
    EXPECT_EQ (result[3], 255);
}

TEST (ImagePixelDataTests, ToRGBAOnRGBImageReturnsFourBytesPerPixel)
{
    ImagePixelData bitmap (2, 1, PixelFormat::RGB);
    auto raw = bitmap.getRawData();
    raw[0] = 10;
    raw[1] = 20;
    raw[2] = 30;
    raw[3] = 40;
    raw[4] = 50;
    raw[5] = 60;

    auto result = bitmap.toRGBA (false);

    ASSERT_EQ (result.size(), 8u);
    EXPECT_EQ (result[0], 10);
    EXPECT_EQ (result[1], 20);
    EXPECT_EQ (result[2], 30);
    EXPECT_EQ (result[3], 255);
    EXPECT_EQ (result[4], 40);
    EXPECT_EQ (result[5], 50);
    EXPECT_EQ (result[6], 60);
    EXPECT_EQ (result[7], 255);
}

TEST (ImagePixelDataTests, ToRGBAOnRGBAImagePreservesChannels)
{
    ImagePixelData bitmap (1, 1, PixelFormat::RGBA);
    auto raw = bitmap.getRawData();
    raw[0] = 0x12;
    raw[1] = 0x34;
    raw[2] = 0x56;
    raw[3] = 0x80;

    auto result = bitmap.toRGBA (false);

    ASSERT_EQ (result.size(), 4u);
    EXPECT_EQ (result[0], 0x12);
    EXPECT_EQ (result[1], 0x34);
    EXPECT_EQ (result[2], 0x56);
    EXPECT_EQ (result[3], 0x80);
}

TEST (ImagePixelDataTests, ToRGBAOnRGBAWithPremultiplyAlpha)
{
    ImagePixelData bitmap (1, 1, PixelFormat::RGBA);
    auto raw = bitmap.getRawData();
    raw[0] = 128; // R
    raw[1] = 64;  // G
    raw[2] = 192; // B
    raw[3] = 128; // A (50%)

    auto result = bitmap.toRGBA (true);

    ASSERT_EQ (result.size(), 4u);
    EXPECT_EQ (result[0], 64);
    EXPECT_EQ (result[1], 32);
    EXPECT_EQ (result[2], 96);
    EXPECT_EQ (result[3], 128);
}

// ======================================================================
// ImagePixelData move assignment from empty
// ======================================================================

TEST (ImagePixelDataTests, MoveAssignmentFromEmpty)
{
    ImagePixelData source; // Default-constructed, empty.
    ImagePixelData target (2, 2, PixelFormat::RGBA);
    target.fill (0xFF0000AAu);

    target = std::move (source);

    EXPECT_EQ (target.getWidth(), 0);
    EXPECT_EQ (target.getHeight(), 0);
}
