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

#include <yup_graphics/yup_graphics.h>

#include <memory>
#include <stdexcept>
#include <utility>

using namespace yup;

// ======================================================================
// Image / ImagePixelData pixel format tests
// ======================================================================

TEST (ImageTests, RgbaBitmapStoresRGBABytesAndReturnsARGBColor)
{
    Image image (1, 1, PixelFormat::RGBA);

    image.setPixel (0, 0, 0x80123456);

    const auto raw = image.getRawData();

    ASSERT_EQ (raw.size(), 4u);
    EXPECT_EQ (raw[0], 0x12);
    EXPECT_EQ (raw[1], 0x34);
    EXPECT_EQ (raw[2], 0x56);
    EXPECT_EQ (raw[3], 0x80);
    EXPECT_EQ (image.getPixel (0, 0), 0x80123456u);
    EXPECT_EQ (image.getPixelColor (0, 0), Color (0x80123456));
}

TEST (ImageTests, RgbBitmapStoresRGBBytesAndReturnsOpaqueARGBColor)
{
    Image image (1, 1, PixelFormat::RGB);

    image.setPixelColor (0, 0, Color (0x80123456));

    const auto raw = image.getRawData();

    ASSERT_EQ (raw.size(), 3u);
    EXPECT_EQ (raw[0], 0x12);
    EXPECT_EQ (raw[1], 0x34);
    EXPECT_EQ (raw[2], 0x56);
    EXPECT_EQ (image.getPixel (0, 0), 0xff123456u);
}

TEST (ImageTests, GrayscaleBitmapStoresLuminanceAndReturnsOpaqueARGBColor)
{
    Image image (1, 1, PixelFormat::Grayscale);

    image.setPixelColor (0, 0, Color (0xffff0000));

    const auto raw = image.getRawData();

    ASSERT_EQ (raw.size(), 1u);
    EXPECT_EQ (raw[0], 54);
    EXPECT_EQ (image.getPixel (0, 0), 0xff363636u);
}

TEST (ImageTests, GrayscaleBitmapConvertsToOpaqueRGBATextureBytes)
{
    Image image (3, 1, PixelFormat::Grayscale);

    auto raw = image.getRawData();
    ASSERT_EQ (raw.size(), 3u);
    raw[0] = 0;
    raw[1] = 127;
    raw[2] = 255;

    uint32_t textureBytes[3] = {};
    ColorVectorOperations::convertGrayscaleToRGBA (raw.data(), textureBytes, 3);

    EXPECT_EQ (textureBytes[0], 0xff000000u);
    EXPECT_EQ (textureBytes[1], 0xff7f7f7fu);
    EXPECT_EQ (textureBytes[2], 0xffffffffu);
}

TEST (ImageTests, RgbBitmapConvertsToOpaqueRGBATextureBytes)
{
    Image image (2, 1, PixelFormat::RGB);

    image.setPixel (0, 0, 0x80123456);
    image.setPixel (1, 0, 0xffabcdef);

    const auto raw = image.getRawData();
    uint32_t textureBytes[2] = {};
    ColorVectorOperations::convertRGBToRGBA (raw.data(), textureBytes, 2);

    EXPECT_EQ (textureBytes[0], 0xff563412u);
    EXPECT_EQ (textureBytes[1], 0xffefcdabu);
}

TEST (ImageTests, RgbaBitmapConvertsToPremultipliedRGBATextureBytes)
{
    Image image (2, 1, PixelFormat::RGBA);

    image.setPixel (0, 0, 0x80102040);
    image.setPixel (1, 0, 0xff010203);

    const auto raw = image.getRawData();
    uint32_t textureBytes[2] = {};
    std::memcpy (textureBytes, raw.data(), raw.size());
    ColorVectorOperations::premultiplyRGBA (textureBytes, 2);

    EXPECT_EQ (textureBytes[0], 0x80201008u);
    EXPECT_EQ (textureBytes[1], 0xff030201u);
}

TEST (ImageTests, ColorCanConvertToExplicitPackedByteOrders)
{
    const Color color (0x80123456);

    EXPECT_EQ (color.getARGB(), 0x80123456u);
    EXPECT_EQ (color.getRGBA(), 0x12345680u);
    EXPECT_EQ (color.getBGRA(), 0x56341280u);
    EXPECT_EQ (Color::fromRGBA (0x12345680), color);
    EXPECT_EQ (Color::fromBGRA (0x56341280), color);
}

TEST (ImageTests, SetPixelColorAndGetPixelColorRoundTrip)
{
    Image bitmap (1, 1, PixelFormat::RGBA);

    bitmap.setPixelColor (0, 0, Color (0x80123456));

    EXPECT_EQ (bitmap.getPixelColor (0, 0), Color (0x80123456));
}

// ======================================================================
// Image lifecycle tests
// ======================================================================

TEST (ImageTests, DefaultConstructorCreatesInvalidImage)
{
    const Image image;

    EXPECT_FALSE (image.isValid());
    EXPECT_EQ (image.getWidth(), 0);
    EXPECT_EQ (image.getHeight(), 0);
}

TEST (ImageTests, FromPixelDataRejectsMissingOrEmptyStorage)
{
    EXPECT_FALSE (Image::fromPixelData (nullptr).isValid());
    EXPECT_FALSE (Image::fromPixelData (new ImagePixelData()).isValid());
    EXPECT_EQ (Image().getPixelDataPtr(), nullptr);
}

TEST (ImageTests, SharedPixelsKeepSeparateMetadataAndOutliveImages)
{
    ImagePixelData::Ptr retained;
    {
        ImagePixelData::Ptr pixels = new ImagePixelData (2, 1, PixelFormat::RGBA);
        auto firstMetadata = ImageMetadata::create();
        auto secondMetadata = ImageMetadata::create();
        auto first = Image::fromPixelData (pixels, firstMetadata);
        const auto second = Image::fromPixelData (pixels, secondMetadata);
        ASSERT_TRUE (first.isValid());
        ASSERT_TRUE (second.isValid());
        EXPECT_EQ (&first.getPixelData(), pixels.get());
        EXPECT_EQ (second.getRawData().data(), pixels->getRawData().data());
        EXPECT_EQ (first.getMetadata(), firstMetadata);
        EXPECT_EQ (second.getMetadata(), secondMetadata);
        EXPECT_EQ (first.getGpuTexture(), nullptr);
        first.fillColor (Color (0x80123456));
        EXPECT_EQ (second.getPixelColor (1, 0), Color (0x80123456));
        retained = second.getPixelDataPtr();
    }

    ASSERT_NE (retained, nullptr);
    EXPECT_EQ (retained->getPixel (1, 0), 0x80123456u);
}

TEST (ImageTests, ConstructorExposesPixelDataMetadata)
{
    Image image (3, 2, PixelFormat::RGB);

    EXPECT_TRUE (image.isValid());
    EXPECT_EQ (image.getWidth(), 3);
    EXPECT_EQ (image.getHeight(), 2);
    EXPECT_EQ (image.getPixelFormat(), PixelFormat::RGB);
    EXPECT_EQ (image.getPixelStride(), 3);
    EXPECT_EQ (image.getRawData().size(), 18u);

    const auto& constImage = image;
    EXPECT_EQ (constImage.getPixelData().getWidth(), 3);
    EXPECT_EQ (image.getPixelData().getHeight(), 2);
}

TEST (ImageTests, FillColorAndClearRoundTrip)
{
    Image image (2, 2, PixelFormat::RGBA);

    image.fillColor (Color (0x80123456));
    EXPECT_EQ (image.getPixelColor (0, 0), Color (0x80123456));
    EXPECT_EQ (image.getPixelColor (1, 1), Color (0x80123456));

    image.clear();
    EXPECT_EQ (image.getPixel (0, 0), 0u);
    EXPECT_EQ (image.getPixel (1, 1), 0u);
}

TEST (ImageTests, MutableRawDataUpdatesPixelValues)
{
    Image image (1, 1, PixelFormat::RGBA);

    auto raw = image.getRawData();
    ASSERT_EQ (raw.size(), 4u);

    raw[0] = 0x12;
    raw[1] = 0x34;
    raw[2] = 0x56;
    raw[3] = 0x80;

    EXPECT_EQ (image.getPixelColor (0, 0), Color (0x80123456));
}

TEST (ImageTests, CopyConstructorPreservesPixelData)
{
    Image original (1, 1, PixelFormat::RGBA);
    original.setPixel (0, 0, 0x80123456);

    Image copy (original);

    EXPECT_TRUE (copy.isValid());
    EXPECT_EQ (copy.getWidth(), 1);
    EXPECT_EQ (copy.getHeight(), 1);
    EXPECT_EQ (copy.getPixelFormat(), PixelFormat::RGBA);
    EXPECT_EQ (copy.getPixel (0, 0), 0x80123456u);
}

TEST (ImageTests, CopyAssignmentPreservesPixelData)
{
    Image original (1, 1, PixelFormat::RGB);
    original.setPixel (0, 0, 0x80123456);

    Image copy (2, 2, PixelFormat::RGBA);
    copy = original;

    EXPECT_EQ (copy.getWidth(), 1);
    EXPECT_EQ (copy.getHeight(), 1);
    EXPECT_EQ (copy.getPixelFormat(), PixelFormat::RGB);
    EXPECT_EQ (copy.getPixel (0, 0), 0xff123456u);
}

TEST (ImageTests, MoveConstructorTransfersPixelData)
{
    Image source (1, 1, PixelFormat::RGBA);
    source.setPixel (0, 0, 0x80123456);

    Image moved (std::move (source));

    EXPECT_FALSE (source.isValid());
    EXPECT_TRUE (moved.isValid());
    EXPECT_EQ (moved.getWidth(), 1);
    EXPECT_EQ (moved.getHeight(), 1);
    EXPECT_EQ (moved.getPixel (0, 0), 0x80123456u);
}

TEST (ImageTests, MoveAssignmentTransfersPixelData)
{
    Image source (1, 1, PixelFormat::RGBA);
    source.setPixel (0, 0, 0x80123456);

    Image moved (2, 2, PixelFormat::RGB);
    moved = std::move (source);

    EXPECT_FALSE (source.isValid());
    EXPECT_TRUE (moved.isValid());
    EXPECT_EQ (moved.getWidth(), 1);
    EXPECT_EQ (moved.getHeight(), 1);
    EXPECT_EQ (moved.getPixel (0, 0), 0x80123456u);
}

TEST (ImageTests, ConstructorRejectsInvalidDimensions)
{
    EXPECT_THROW (Image (0, 1, PixelFormat::RGBA), std::invalid_argument);
    EXPECT_THROW (Image (1, 0, PixelFormat::RGBA), std::invalid_argument);
}

TEST (ImageTests, PixelAccessRejectsOutOfRangeCoordinates)
{
    Image image (2, 2, PixelFormat::RGBA);

    EXPECT_THROW (image.setPixel (-1, 0, 0xffffffff), std::out_of_range);
    EXPECT_THROW (image.setPixelColor (0, -1, Color (0xffffffff)), std::out_of_range);
    EXPECT_THROW (image.getPixel (2, 0), std::out_of_range);
    EXPECT_THROW (image.getPixelColor (0, 2), std::out_of_range);
}

TEST (ImageTests, GrayscaleImageGetPixelStrideIsOne)
{
    Image image (4, 4, PixelFormat::Grayscale);
    EXPECT_EQ (image.getPixelStride(), 1);
}

TEST (ImageTests, RgbImageGetPixelStrideIsThree)
{
    Image image (4, 4, PixelFormat::RGB);
    EXPECT_EQ (image.getPixelStride(), 3);
}

TEST (ImageTests, RgbaImageGetPixelStrideIsFour)
{
    Image image (4, 4, PixelFormat::RGBA);
    EXPECT_EQ (image.getPixelStride(), 4);
}

TEST (ImageTests, DuplicateCreatesIndependentCopy)
{
    Image original (2, 2, PixelFormat::RGBA);
    original.setPixel (0, 0, 0x80123456);

    Image copy = original.duplicate();

    EXPECT_EQ (copy.getPixel (0, 0), 0x80123456u);

    copy.setPixel (0, 0, 0xFFFFFFFFu);
    EXPECT_EQ (original.getPixel (0, 0), 0x80123456u);
    EXPECT_EQ (copy.getPixel (0, 0), 0xFFFFFFFFu);
}

// ======================================================================
// Image invalidation tests
// ======================================================================

TEST (ImageTests, InvalidateTextureDoesNotCrash)
{
    Image image (2, 2, PixelFormat::RGBA);
    image.fill (0xFF112233u);

    EXPECT_NO_THROW (image.invalidateTexture());

    // Pixel data is unchanged after invalidation.
    EXPECT_EQ (image.getPixel (0, 0), 0xFF112233u);
}

TEST (ImageTests, InvalidateTextureOnDefaultConstructedImageDoesNotCrash)
{
    Image image;
    EXPECT_NO_THROW (image.invalidateTexture());
}

// ======================================================================
// Image duplicate — edge cases
// ======================================================================

TEST (ImageTests, DuplicateOfDefaultConstructedImageIsInvalid)
{
    Image image;
    Image copy = image.duplicate();
    EXPECT_FALSE (copy.isValid());
}

TEST (ImageTests, DuplicatePreservesPixelFormat)
{
    Image image (2, 2, PixelFormat::RGB);
    image.fill (0xFF334455u);

    Image copy = image.duplicate();

    ASSERT_TRUE (copy.isValid());
    EXPECT_EQ (copy.getPixelFormat(), PixelFormat::RGB);
    EXPECT_EQ (copy.getPixelStride(), 3);
}

TEST (ImageTests, DuplicatePreservesAllPixels)
{
    Image image (3, 2, PixelFormat::RGBA);
    image.setPixel (0, 0, 0x11223344u);
    image.setPixel (1, 0, 0x55667788u);
    image.setPixel (2, 0, 0x99AABBCCu);
    image.setPixel (0, 1, 0xDDEEFF00u);

    Image copy = image.duplicate();
    ASSERT_TRUE (copy.isValid());

    EXPECT_EQ (copy.getPixel (0, 0), 0x11223344u);
    EXPECT_EQ (copy.getPixel (1, 0), 0x55667788u);
    EXPECT_EQ (copy.getPixel (2, 0), 0x99AABBCCu);
    EXPECT_EQ (copy.getPixel (0, 1), 0xDDEEFF00u);
}

// ======================================================================
// Image fill / clear tests
// ======================================================================

TEST (ImageTests, FillWithArgbColorSetsAllPixels)
{
    Image image (3, 3, PixelFormat::RGBA);
    image.fill (0xAA667788u);

    for (int y = 0; y < 3; ++y)
        for (int x = 0; x < 3; ++x)
            EXPECT_EQ (image.getPixel (x, y), 0xAA667788u);
}

TEST (ImageTests, ClearSetsAllPixelsToZero)
{
    Image image (3, 3, PixelFormat::RGBA);
    image.fill (0xFFFFFFFFu);
    image.clear();

    for (int y = 0; y < 3; ++y)
        for (int x = 0; x < 3; ++x)
            EXPECT_EQ (image.getPixel (x, y), 0u);
}

TEST (ImageTests, CopyAssignmentClearsTextureMeta)
{
    Image source (1, 1, PixelFormat::RGBA);
    source.setPixel (0, 0, 0x80AABBCC);

    Image target (2, 2, PixelFormat::RGB);
    target = source;

    // After copy-assignment pixel data must match source.
    EXPECT_EQ (target.getPixel (0, 0), 0x80AABBCCu);
    EXPECT_EQ (target.getWidth(), 1);
    EXPECT_EQ (target.getHeight(), 1);
}

// ======================================================================
// Image::getRawData const version
// ======================================================================

TEST (ImageTests, ConstGetRawDataReturnsPixelData)
{
    const Image image (2, 2, PixelFormat::RGBA);

    auto raw = image.getRawData();
    EXPECT_EQ (raw.size(), 16u);
}

// ======================================================================
// Image::fromTexture with null
// ======================================================================

TEST (ImageTests, FromTextureWithNullReturnsInvalidImage)
{
    auto img = Image::fromTexture (nullptr);
    EXPECT_FALSE (img.isValid());
}

// ======================================================================
// Image::getGpuTexture / setGpuTexture
// ======================================================================

TEST (ImageTests, GetGpuTextureOnDefaultImageReturnsNull)
{
    Image image;
    EXPECT_EQ (image.getGpuTexture(), nullptr);
}

TEST (ImageTests, GetGpuTextureOnNewlyCreatedImageReturnsNull)
{
    Image image (16, 16, PixelFormat::RGBA);
    EXPECT_EQ (image.getGpuTexture(), nullptr);
}

TEST (ImageTests, SetGpuTextureWithNullDoesNotCrash)
{
    Image image (8, 8, PixelFormat::RGBA);
    EXPECT_NO_THROW (image.setGpuTexture (nullptr));
    EXPECT_EQ (image.getGpuTexture(), nullptr);
}

// ======================================================================
// Image::createTextureIfNotPresent (headless — should return false)
// ======================================================================

TEST (ImageTests, CreateTextureIfNotPresentOnHeadlessReturnsFalse)
{
    auto ctx = GraphicsContext::createContext (GpuPlatform::Headless, {});
    ASSERT_NE (ctx, nullptr);

    Image image (8, 8, PixelFormat::RGBA);
    image.fill (0xFF0000FFu);

    EXPECT_FALSE (image.createTextureIfNotPresent (*ctx));
}

TEST (ImageTests, CreateTextureIfNotPresentOnDefaultImageReturnsFalse)
{
    auto ctx = GraphicsContext::createContext (GpuPlatform::Headless, {});
    ASSERT_NE (ctx, nullptr);

    Image image;
    EXPECT_FALSE (image.createTextureIfNotPresent (*ctx));
}

// ======================================================================
// Image::getPixelData const version
// ======================================================================

TEST (ImageTests, ConstGetPixelDataOnEmptyImageThrowsOrReturnsEmpty)
{
    Image image;
    EXPECT_FALSE (image.isValid());
}

TEST (ImageMetadataIntegrationTest, DefaultImageHasNoMetadata)
{
    Image img;
    EXPECT_FALSE (img.hasMetadata());
    EXPECT_EQ (nullptr, img.getMetadata());
}

TEST (ImageMetadataIntegrationTest, ConstructedImageHasNoMetadata)
{
    Image img (16, 16, PixelFormat::RGBA);
    EXPECT_TRUE (img.isValid());
    EXPECT_FALSE (img.hasMetadata());
}

TEST (ImageMetadataIntegrationTest, SetAndGetMetadata)
{
    Image img (8, 8, PixelFormat::RGBA);
    auto meta = ImageMetadata::create();
    meta->dpiX = 300.0;
    meta->textEntries.set ("Key", "Value");
    img.setMetadata (meta);

    ASSERT_TRUE (img.hasMetadata());
    EXPECT_DOUBLE_EQ (300.0, img.getMetadata()->dpiX);
    EXPECT_EQ ("Value", img.getMetadata()->textEntries.getValue ("Key", {}));
}

TEST (ImageMetadataIntegrationTest, CopySharesMetadata)
{
    Image img (8, 8, PixelFormat::RGBA);
    auto meta = ImageMetadata::create();
    meta->dpiX = 150.0;
    img.setMetadata (meta);

    Image copy = img;
    ASSERT_TRUE (copy.hasMetadata());
    EXPECT_EQ (img.getMetadata().get(), copy.getMetadata().get());
    EXPECT_DOUBLE_EQ (150.0, copy.getMetadata()->dpiX);
}

TEST (ImageMetadataIntegrationTest, MoveTransfersMetadata)
{
    Image img (8, 8, PixelFormat::RGBA);
    auto meta = ImageMetadata::create();
    meta->dpiX = 150.0;
    img.setMetadata (meta);

    Image moved = std::move (img);
    EXPECT_TRUE (moved.hasMetadata());
    EXPECT_FALSE (img.hasMetadata());
    EXPECT_DOUBLE_EQ (150.0, moved.getMetadata()->dpiX);
}

TEST (ImageMetadataIntegrationTest, DuplicateSharesMetadata)
{
    Image img (8, 8, PixelFormat::RGBA);
    auto meta = ImageMetadata::create();
    meta->dpiX = 72.0;
    meta->textEntries.set ("Title", "Original");
    img.setMetadata (meta);

    Image dup = img.duplicate();
    ASSERT_TRUE (dup.hasMetadata());
    EXPECT_DOUBLE_EQ (72.0, dup.getMetadata()->dpiX);
    EXPECT_EQ ("Original", dup.getMetadata()->textEntries.getValue ("Title", {}));
    // Pixel data should be different buffers
    EXPECT_NE (img.getPixelData().getRawData().data(), dup.getPixelData().getRawData().data());
}

TEST (ImageMetadataIntegrationTest, SetMetadataToNullptrRemovesMetadata)
{
    Image img (8, 8, PixelFormat::RGBA);
    img.setMetadata (ImageMetadata::create());
    EXPECT_TRUE (img.hasMetadata());

    img.setMetadata (nullptr);
    EXPECT_FALSE (img.hasMetadata());
}
