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

#include "../yup_image_formats/yup_ImageFormatTools.h"

using namespace yup;

// ======================================================================
// Image::loadFromData tests
// ======================================================================

TEST (ImageTests, LoadFromDataFailsForEmptyInput)
{
    const auto result = Image::loadFromData ({});
    EXPECT_FALSE (result.wasOk());
}

TEST (ImageTests, LoadFromDataFailsForGarbageInput)
{
    const uint8 garbage[] = { 0xDE, 0xAD, 0xBE, 0xEF, 0x00, 0x01, 0x02, 0x03, 0x04, 0x05 };
    const auto result = Image::loadFromData (Span<const uint8> (garbage, std::size (garbage)));
    EXPECT_FALSE (result.wasOk());
}

#if YUP_IMAGE_FORMAT_BMP
TEST (ImageTests, LoadFromDataRoundTripBmp)
{
    const ImagePixelData source = generateTestImage (8, 6, PixelFormat::RGB);

    auto* rawStream = new MemoryOutputStream();
    BmpImageFormatWriter writer (rawStream, PixelFormat::RGB);
    ASSERT_TRUE (writer.writeImage (source));

    const auto* bytes = static_cast<const uint8*> (rawStream->getData());
    const auto size = rawStream->getDataSize();

    const auto result = Image::loadFromData (Span<const uint8> (bytes, size));
    ASSERT_TRUE (result.wasOk());

    const Image& decoded = result.getValue();
    ASSERT_TRUE (decoded.isValid());
    EXPECT_EQ (decoded.getWidth(), source.getWidth());
    EXPECT_EQ (decoded.getHeight(), source.getHeight());
    EXPECT_TRUE (imagesAreEqual (source, decoded.getPixelData()));
}
#endif

#if YUP_IMAGE_FORMAT_PPM
TEST (ImageTests, LoadFromDataRoundTripPpm)
{
    const ImagePixelData source = generateTestImage (8, 6, PixelFormat::RGB);

    auto* rawStream = new MemoryOutputStream();
    PpmImageFormatWriter writer (rawStream, PixelFormat::RGB);
    ASSERT_TRUE (writer.writeImage (source));

    const auto* bytes = static_cast<const uint8*> (rawStream->getData());
    const auto size = rawStream->getDataSize();

    const auto result = Image::loadFromData (Span<const uint8> (bytes, size));
    ASSERT_TRUE (result.wasOk());

    const Image& decoded = result.getValue();
    ASSERT_TRUE (decoded.isValid());
    EXPECT_EQ (decoded.getWidth(), source.getWidth());
    EXPECT_EQ (decoded.getHeight(), source.getHeight());
    EXPECT_TRUE (imagesAreEqual (source, decoded.getPixelData()));
}
#endif

#if YUP_IMAGE_FORMAT_PNG
TEST (ImageTests, LoadFromDataAttachesRequestedReaderMetadata)
{
    auto metadata = ImageMetadata::create();
    metadata->textEntries.set ("Title", "Shared pixels");
    const auto bytes = writeImageToBlock<PngImageFormatWriter> (generateTestImage (8, 6, PixelFormat::RGBA), metadata);
    auto result = Image::loadFromData (bytes.asBytes(), ImageFormat::Options().withMetadata (true));
    ASSERT_TRUE (result.wasOk());
    ASSERT_TRUE (result.getValue().hasMetadata());
    EXPECT_EQ (result.getValue().getMetadata()->textEntries.getValue ("Title", {}), "Shared pixels");

    auto withoutMetadata = Image::loadFromData (bytes.asBytes());
    ASSERT_TRUE (withoutMetadata.wasOk());
    EXPECT_FALSE (withoutMetadata.getValue().hasMetadata());
}

TEST (ImageTests, LoadFromDataRoundTripPng)
{
    const ImagePixelData source = generateTestImage (8, 6, PixelFormat::RGB);

    auto* rawStream = new MemoryOutputStream();
    PngImageFormatWriter writer (rawStream, PixelFormat::RGB);
    ASSERT_TRUE (writer.writeImage (source));

    const auto* bytes = static_cast<const uint8*> (rawStream->getData());
    const auto size = rawStream->getDataSize();

    const auto result = Image::loadFromData (Span<const uint8> (bytes, size));
    ASSERT_TRUE (result.wasOk());

    const Image& decoded = result.getValue();
    ASSERT_TRUE (decoded.isValid());
    EXPECT_EQ (decoded.getWidth(), source.getWidth());
    EXPECT_EQ (decoded.getHeight(), source.getHeight());
    EXPECT_TRUE (imagesAreEqual (source, decoded.getPixelData()));
}
#endif

#if YUP_IMAGE_FORMAT_WEBP
TEST (ImageTests, LoadFromDataRoundTripWebP)
{
    const ImagePixelData source = generateTestImage (8, 6, PixelFormat::RGB);

    auto* rawStream = new MemoryOutputStream();
    WebPImageFormatWriter writer (rawStream, PixelFormat::RGB, 0);
    ASSERT_TRUE (writer.writeImage (source));

    const auto* bytes = static_cast<const uint8*> (rawStream->getData());
    const auto size = rawStream->getDataSize();

    const auto result = Image::loadFromData (Span<const uint8> (bytes, size));
    ASSERT_TRUE (result.wasOk());

    const Image& decoded = result.getValue();
    ASSERT_TRUE (decoded.isValid());
    EXPECT_EQ (decoded.getWidth(), source.getWidth());
    EXPECT_EQ (decoded.getHeight(), source.getHeight());
    EXPECT_TRUE (imagesAreEqual (source, decoded.getPixelData()));
}
#endif

#if YUP_IMAGE_FORMAT_JPEG
TEST (ImageTests, LoadFromDataRoundTripJpeg)
{
    ImagePixelData source (8, 6, PixelFormat::RGB);
    source.fill (0xFF445566u);

    auto* rawStream = new MemoryOutputStream();
    JpegImageFormatWriter writer (rawStream, PixelFormat::RGB, 0);
    ASSERT_TRUE (writer.writeImage (source));

    const auto* bytes = static_cast<const uint8*> (rawStream->getData());
    const auto size = rawStream->getDataSize();

    const auto result = Image::loadFromData (Span<const uint8> (bytes, size));
    ASSERT_TRUE (result.wasOk());

    const Image& decoded = result.getValue();
    ASSERT_TRUE (decoded.isValid());
    EXPECT_EQ (decoded.getWidth(), source.getWidth());
    EXPECT_EQ (decoded.getHeight(), source.getHeight());
    EXPECT_TRUE (imagesAreEqual (source, decoded.getPixelData(), 3));
}
#endif

#if YUP_IMAGE_FORMAT_GIF
TEST (ImageTests, LoadFromDataRoundTripGif)
{
    ImagePixelData source (8, 6, PixelFormat::RGBA);
    source.fill (0xFFAA7744u);

    auto* rawStream = new MemoryOutputStream();
    GifImageFormatWriter writer (rawStream, PixelFormat::RGBA);
    ASSERT_TRUE (writer.writeImage (source));

    const auto* bytes = static_cast<const uint8*> (rawStream->getData());
    const auto size = rawStream->getDataSize();

    const auto result = Image::loadFromData (Span<const uint8> (bytes, size));
    ASSERT_TRUE (result.wasOk());

    const Image& decoded = result.getValue();
    ASSERT_TRUE (decoded.isValid());
    EXPECT_EQ (decoded.getWidth(), source.getWidth());
    EXPECT_EQ (decoded.getHeight(), source.getHeight());
    EXPECT_TRUE (imagesAreEqual (source, decoded.getPixelData(), 8));
}
#endif

#if YUP_IMAGE_FORMAT_JPEG
TEST (JpegMetadataExtendedTest, LoadInvalidDataReturnsEmptyImage)
{
    // Completely random bytes should fail to decode.
    const uint8 garbage[] = { 0xFF, 0xD8, 0xFF, 0xE0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };
    auto result = Image::loadFromData (Span<const uint8> (garbage, sizeof (garbage)));

    // Should gracefully return a failure, not crash.
    EXPECT_FALSE (result.wasOk());
}
#endif

#if YUP_IMAGE_FORMAT_PNG
TEST (PngMetadataExtendedTest, LoadInvalidDataReturnsEmptyImage)
{
    const uint8 garbage[] = { 0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };
    auto result = Image::loadFromData (Span<const uint8> (garbage, sizeof (garbage)));
    EXPECT_FALSE (result.wasOk());
}
#endif

#if YUP_IMAGE_FORMAT_BMP
TEST (BmpImageFormatTests, LoadFromDataRoundtripRgb)
{
    auto original = generateTestImage (12, 12, PixelFormat::RGB);

    auto* rawStream = new MemoryOutputStream();
    BmpImageFormatWriter writer (rawStream, PixelFormat::RGB);
    ASSERT_TRUE (writer.writeImage (original));

    const auto* bytes = static_cast<const uint8*> (rawStream->getData());
    const auto size = rawStream->getDataSize();

    auto result = Image::loadFromData (Span<const uint8> (bytes, size));
    ASSERT_TRUE (result.wasOk());

    const Image& decoded = result.getValue();
    ASSERT_TRUE (decoded.isValid());
    EXPECT_EQ (decoded.getWidth(), original.getWidth());
    EXPECT_EQ (decoded.getHeight(), original.getHeight());
    EXPECT_TRUE (imagesAreEqual (original, decoded.getPixelData()));
}

TEST (BmpImageFormatTests, LoadFromDataRoundtripRgba)
{
    auto original = generateTestImage (8, 8, PixelFormat::RGBA);

    auto* rawStream = new MemoryOutputStream();
    BmpImageFormatWriter writer (rawStream, PixelFormat::RGBA);
    ASSERT_TRUE (writer.writeImage (original));

    const auto* bytes = static_cast<const uint8*> (rawStream->getData());
    const auto size = rawStream->getDataSize();

    auto result = Image::loadFromData (Span<const uint8> (bytes, size));
    ASSERT_TRUE (result.wasOk());

    const Image& decoded = result.getValue();
    ASSERT_TRUE (decoded.isValid());
    EXPECT_EQ (decoded.getWidth(), original.getWidth());
    EXPECT_EQ (decoded.getHeight(), original.getHeight());
    EXPECT_TRUE (imagesAreEqual (original, decoded.getPixelData()));
}
#endif

#if YUP_IMAGE_FORMAT_PPM
TEST (PpmImageFormatTests, LoadFromDataRoundtripRgb)
{
    auto original = generateTestImage (10, 10, PixelFormat::RGB);

    auto* rawStream = new MemoryOutputStream();
    PpmImageFormatWriter writer (rawStream, PixelFormat::RGB);
    ASSERT_TRUE (writer.writeImage (original));

    const auto* bytes = static_cast<const uint8*> (rawStream->getData());
    const auto size = rawStream->getDataSize();

    auto result = Image::loadFromData (Span<const uint8> (bytes, size));
    ASSERT_TRUE (result.wasOk());

    const Image& decoded = result.getValue();
    ASSERT_TRUE (decoded.isValid());
    EXPECT_EQ (decoded.getWidth(), original.getWidth());
    EXPECT_EQ (decoded.getHeight(), original.getHeight());
    EXPECT_TRUE (imagesAreEqual (original, decoded.getPixelData()));
}

TEST (PpmImageFormatTests, LoadFromDataRoundtripGrayscale)
{
    ImagePixelData original (6, 6, PixelFormat::Grayscale);
    original.fill (0xFF999999u);

    auto* rawStream = new MemoryOutputStream();
    PpmImageFormatWriter writer (rawStream, PixelFormat::Grayscale);
    ASSERT_TRUE (writer.writeImage (original));

    const auto* bytes = static_cast<const uint8*> (rawStream->getData());
    const auto size = rawStream->getDataSize();

    auto result = Image::loadFromData (Span<const uint8> (bytes, size));
    ASSERT_TRUE (result.wasOk());

    const Image& decoded = result.getValue();
    ASSERT_TRUE (decoded.isValid());
    EXPECT_EQ (decoded.getWidth(), original.getWidth());
    EXPECT_EQ (decoded.getHeight(), original.getHeight());
    EXPECT_TRUE (imagesAreEqual (original, decoded.getPixelData()));
}
#endif

#if YUP_IMAGE_FORMAT_TGA
TEST (TgaImageFormatTests, LoadFromDataRoundtripRgb)
{
    auto original = generateTestImage (12, 12, PixelFormat::RGB);

    auto* rawStream = new MemoryOutputStream();
    TgaImageFormatWriter writer (rawStream, PixelFormat::RGB, false);
    ASSERT_TRUE (writer.writeImage (original));

    const auto* bytes = static_cast<const uint8*> (rawStream->getData());
    const auto size = rawStream->getDataSize();

    auto result = Image::loadFromData (Span<const uint8> (bytes, size));
    ASSERT_TRUE (result.wasOk());

    const Image& decoded = result.getValue();
    ASSERT_TRUE (decoded.isValid());
    EXPECT_EQ (decoded.getWidth(), original.getWidth());
    EXPECT_EQ (decoded.getHeight(), original.getHeight());
    EXPECT_TRUE (imagesAreEqual (original, decoded.getPixelData()));
}

TEST (TgaImageFormatTests, LoadFromDataRoundtripRgba)
{
    auto original = generateTestImage (8, 8, PixelFormat::RGBA);

    auto* rawStream = new MemoryOutputStream();
    TgaImageFormatWriter writer (rawStream, PixelFormat::RGBA, false);
    ASSERT_TRUE (writer.writeImage (original));

    const auto* bytes = static_cast<const uint8*> (rawStream->getData());
    const auto size = rawStream->getDataSize();

    auto result = Image::loadFromData (Span<const uint8> (bytes, size));
    ASSERT_TRUE (result.wasOk());

    const Image& decoded = result.getValue();
    ASSERT_TRUE (decoded.isValid());
    EXPECT_EQ (decoded.getWidth(), original.getWidth());
    EXPECT_EQ (decoded.getHeight(), original.getHeight());
    EXPECT_TRUE (imagesAreEqual (original, decoded.getPixelData()));
}

TEST (TgaImageFormatTests, LoadFromDataRoundtripRle)
{
    auto original = generateTestImage (12, 12, PixelFormat::RGB);

    auto* rawStream = new MemoryOutputStream();
    TgaImageFormatWriter writer (rawStream, PixelFormat::RGB, true);
    ASSERT_TRUE (writer.writeImage (original));

    const auto* bytes = static_cast<const uint8*> (rawStream->getData());
    const auto size = rawStream->getDataSize();

    auto result = Image::loadFromData (Span<const uint8> (bytes, size));
    ASSERT_TRUE (result.wasOk());

    const Image& decoded = result.getValue();
    ASSERT_TRUE (decoded.isValid());
    EXPECT_TRUE (imagesAreEqual (original, decoded.getPixelData()));
}

TEST (TgaImageFormatTests, FootballSealLoadFromData)
{
    auto original = readImageFromFile (getTestDataImagesDirectory().getChildFile ("football_seal.tga"));
    ASSERT_NE (original, nullptr);

    // Re-encode to get clean bytes
    auto* rawStream = new MemoryOutputStream();
    TgaImageFormatWriter writer (rawStream, PixelFormat::RGB, false);
    ASSERT_TRUE (writer.writeImage (*original));

    const auto* bytes = static_cast<const uint8*> (rawStream->getData());
    const auto size = rawStream->getDataSize();

    auto result = Image::loadFromData (Span<const uint8> (bytes, size));
    ASSERT_TRUE (result.wasOk());

    const Image& decoded = result.getValue();
    ASSERT_TRUE (decoded.isValid());
    EXPECT_EQ (decoded.getWidth(), 350);
    EXPECT_EQ (decoded.getHeight(), 350);
    EXPECT_TRUE (imagesAreEqual (*original, decoded.getPixelData(), 0));
}

TEST (TgaImageFormatTests, ShuttleLoadFromData)
{
    auto original = readImageFromFile (getTestDataImagesDirectory().getChildFile ("shuttle.tga"));
    ASSERT_NE (original, nullptr);

    auto* rawStream = new MemoryOutputStream();
    TgaImageFormatWriter writer (rawStream, PixelFormat::RGB, false);
    ASSERT_TRUE (writer.writeImage (*original));

    const auto* bytes = static_cast<const uint8*> (rawStream->getData());
    const auto size = rawStream->getDataSize();

    auto result = Image::loadFromData (Span<const uint8> (bytes, size));
    ASSERT_TRUE (result.wasOk());

    const Image& decoded = result.getValue();
    ASSERT_TRUE (decoded.isValid());
    EXPECT_EQ (decoded.getWidth(), 640);
    EXPECT_EQ (decoded.getHeight(), 480);
    EXPECT_TRUE (imagesAreEqual (*original, decoded.getPixelData(), 0));
}
#endif

#if YUP_IMAGE_FORMAT_PNG
TEST (PngImageFormatTests, LoadFromDataRoundtripRgb)
{
    auto original = generateTestImage (12, 12, PixelFormat::RGB);

    auto* rawStream = new MemoryOutputStream();
    PngImageFormatWriter writer (rawStream, PixelFormat::RGB);
    ASSERT_TRUE (writer.writeImage (original));

    const auto* bytes = static_cast<const uint8*> (rawStream->getData());
    const auto size = rawStream->getDataSize();

    auto result = Image::loadFromData (Span<const uint8> (bytes, size));
    ASSERT_TRUE (result.wasOk());

    const Image& decoded = result.getValue();
    ASSERT_TRUE (decoded.isValid());
    EXPECT_EQ (decoded.getWidth(), original.getWidth());
    EXPECT_EQ (decoded.getHeight(), original.getHeight());
    EXPECT_TRUE (imagesAreEqual (original, decoded.getPixelData()));
}

TEST (PngImageFormatTests, LoadFromDataRoundtripRgba)
{
    auto original = generateTestImage (8, 8, PixelFormat::RGBA);

    auto* rawStream = new MemoryOutputStream();
    PngImageFormatWriter writer (rawStream, PixelFormat::RGBA);
    ASSERT_TRUE (writer.writeImage (original));

    const auto* bytes = static_cast<const uint8*> (rawStream->getData());
    const auto size = rawStream->getDataSize();

    auto result = Image::loadFromData (Span<const uint8> (bytes, size));
    ASSERT_TRUE (result.wasOk());

    const Image& decoded = result.getValue();
    ASSERT_TRUE (decoded.isValid());
    EXPECT_EQ (decoded.getWidth(), original.getWidth());
    EXPECT_EQ (decoded.getHeight(), original.getHeight());
    EXPECT_TRUE (imagesAreEqual (original, decoded.getPixelData()));
}

TEST (PngImageFormatTests, LoadFromDataRoundtripGrayscale)
{
    ImagePixelData original (6, 6, PixelFormat::Grayscale);
    original.fill (0xFF777777u);

    auto* rawStream = new MemoryOutputStream();
    PngImageFormatWriter writer (rawStream, PixelFormat::Grayscale);
    ASSERT_TRUE (writer.writeImage (original));

    const auto* bytes = static_cast<const uint8*> (rawStream->getData());
    const auto size = rawStream->getDataSize();

    auto result = Image::loadFromData (Span<const uint8> (bytes, size));
    ASSERT_TRUE (result.wasOk());

    const Image& decoded = result.getValue();
    ASSERT_TRUE (decoded.isValid());
    EXPECT_EQ (decoded.getWidth(), original.getWidth());
    EXPECT_EQ (decoded.getHeight(), original.getHeight());
    EXPECT_TRUE (imagesAreEqual (original, decoded.getPixelData()));
}
#endif

#if YUP_IMAGE_FORMAT_JPEG
TEST (JpegImageFormatTests, LoadFromDataRoundtripRgb)
{
    ImagePixelData original (10, 10, PixelFormat::RGB);
    original.fill (0xFFBB6644u);

    auto* rawStream = new MemoryOutputStream();
    JpegImageFormatWriter writer (rawStream, PixelFormat::RGB, 0);
    ASSERT_TRUE (writer.writeImage (original));

    const auto* bytes = static_cast<const uint8*> (rawStream->getData());
    const auto size = rawStream->getDataSize();

    auto result = Image::loadFromData (Span<const uint8> (bytes, size));
    ASSERT_TRUE (result.wasOk());

    const Image& decoded = result.getValue();
    ASSERT_TRUE (decoded.isValid());
    EXPECT_EQ (decoded.getWidth(), original.getWidth());
    EXPECT_EQ (decoded.getHeight(), original.getHeight());
    EXPECT_TRUE (imagesAreEqual (original, decoded.getPixelData(), 3));
}

TEST (JpegImageFormatTests, LoadFromDataRoundtripGrayscale)
{
    ImagePixelData original (8, 8, PixelFormat::Grayscale);
    original.fill (0xFF999999u);

    auto* rawStream = new MemoryOutputStream();
    JpegImageFormatWriter writer (rawStream, PixelFormat::Grayscale, 0);
    ASSERT_TRUE (writer.writeImage (original));

    const auto* bytes = static_cast<const uint8*> (rawStream->getData());
    const auto size = rawStream->getDataSize();

    auto result = Image::loadFromData (Span<const uint8> (bytes, size));
    ASSERT_TRUE (result.wasOk());

    const Image& decoded = result.getValue();
    ASSERT_TRUE (decoded.isValid());
    EXPECT_EQ (decoded.getWidth(), original.getWidth());
    EXPECT_EQ (decoded.getHeight(), original.getHeight());
    EXPECT_TRUE (imagesAreEqual (original, decoded.getPixelData(), 3));
}
#endif

#if YUP_IMAGE_FORMAT_WEBP
TEST (WebPImageFormatTests, LoadFromDataRoundtripRgbLossless)
{
    auto original = generateTestImage (12, 12, PixelFormat::RGB);

    auto* rawStream = new MemoryOutputStream();
    WebPImageFormatWriter writer (rawStream, PixelFormat::RGB, 0);
    ASSERT_TRUE (writer.writeImage (original));

    const auto* bytes = static_cast<const uint8*> (rawStream->getData());
    const auto size = rawStream->getDataSize();

    auto result = Image::loadFromData (Span<const uint8> (bytes, size));
    ASSERT_TRUE (result.wasOk());

    const Image& decoded = result.getValue();
    ASSERT_TRUE (decoded.isValid());
    EXPECT_EQ (decoded.getWidth(), original.getWidth());
    EXPECT_EQ (decoded.getHeight(), original.getHeight());
    EXPECT_TRUE (imagesAreEqual (original, decoded.getPixelData(), 0));
}

TEST (WebPImageFormatTests, LoadFromDataRoundtripRgbaLossless)
{
    auto original = generateTestImage (8, 8, PixelFormat::RGBA);

    auto* rawStream = new MemoryOutputStream();
    WebPImageFormatWriter writer (rawStream, PixelFormat::RGBA, 0);
    ASSERT_TRUE (writer.writeImage (original));

    const auto* bytes = static_cast<const uint8*> (rawStream->getData());
    const auto size = rawStream->getDataSize();

    auto result = Image::loadFromData (Span<const uint8> (bytes, size));
    ASSERT_TRUE (result.wasOk());

    const Image& decoded = result.getValue();
    ASSERT_TRUE (decoded.isValid());
    EXPECT_EQ (decoded.getWidth(), original.getWidth());
    EXPECT_EQ (decoded.getHeight(), original.getHeight());
    EXPECT_TRUE (imagesAreEqual (original, decoded.getPixelData(), 0));
}

TEST (WebPImageFormatTests, LoadFromDataRoundtripRgbLossy)
{
    ImagePixelData original (12, 12, PixelFormat::RGB);
    original.fill (0xFFCC8844u);

    auto* rawStream = new MemoryOutputStream();
    WebPImageFormatWriter writer (rawStream, PixelFormat::RGB, 1);
    ASSERT_TRUE (writer.writeImage (original));

    const auto* bytes = static_cast<const uint8*> (rawStream->getData());
    const auto size = rawStream->getDataSize();

    auto result = Image::loadFromData (Span<const uint8> (bytes, size));
    ASSERT_TRUE (result.wasOk());

    const Image& decoded = result.getValue();
    ASSERT_TRUE (decoded.isValid());
    EXPECT_EQ (decoded.getWidth(), original.getWidth());
    EXPECT_EQ (decoded.getHeight(), original.getHeight());
    EXPECT_TRUE (imagesAreEqual (original, decoded.getPixelData(), 5));
}
#endif

#if YUP_IMAGE_FORMAT_GIF
TEST (GifImageFormatTests, LoadFromDataRoundtripSingleFrame)
{
    ImagePixelData original (12, 12, PixelFormat::RGBA);
    original.fill (0xFFBB6644u);

    auto bytes = writeImageToBlock<GifImageFormatWriter> (original, {});
    ASSERT_GT (bytes.getSize(), 0u);

    auto result = Image::loadFromData (bytes.asBytes());
    ASSERT_TRUE (result.wasOk());

    const Image& decoded = result.getValue();
    ASSERT_TRUE (decoded.isValid());
    EXPECT_EQ (decoded.getWidth(), original.getWidth());
    EXPECT_EQ (decoded.getHeight(), original.getHeight());
    EXPECT_TRUE (imagesAreEqual (original, decoded.getPixelData(), 8));
}

TEST (GifImageFormatTests, LoadFromDataFailsForInvalidGif)
{
    const uint8 bad[] = { 0x47, 0x49, 0x46, 0x38 }; // GIF8 truncated
    auto result = Image::loadFromData (Span<const uint8> (bad, sizeof (bad)));
    EXPECT_FALSE (result.wasOk());
}

TEST (GifImageFormatTests, LoadFromDataRoundtrip)
{
    ImagePixelData original (8, 8, PixelFormat::RGBA);
    original.fill (0xFFCC8844u);

    auto bytes = writeImageToBlock<GifImageFormatWriter> (original, {});
    ASSERT_GT (bytes.getSize(), 0u);

    auto result = Image::loadFromData (bytes.asBytes());
    ASSERT_TRUE (result.wasOk());

    const Image& decoded = result.getValue();
    ASSERT_TRUE (decoded.isValid());
    EXPECT_EQ (decoded.getWidth(), original.getWidth());
    EXPECT_EQ (decoded.getHeight(), original.getHeight());
    EXPECT_TRUE (imagesAreEqual (original, decoded.getPixelData(), 8));
}
#endif

#if YUP_IMAGE_FORMAT_TIFF
TEST (TiffImageFormatTests, LoadFromDataRoundtripRgb)
{
    auto original = generateTestImage (12, 12, PixelFormat::RGB);

    auto* rawStream = new MemoryOutputStream();
    TiffImageFormatWriter writer (rawStream, PixelFormat::RGB);
    ASSERT_TRUE (writer.writeImage (original));

    const auto* bytes = static_cast<const uint8*> (rawStream->getData());
    const auto size = rawStream->getDataSize();

    auto result = Image::loadFromData (Span<const uint8> (bytes, size));
    ASSERT_TRUE (result.wasOk());

    const Image& decoded = result.getValue();
    ASSERT_TRUE (decoded.isValid());
    EXPECT_EQ (decoded.getWidth(), original.getWidth());
    EXPECT_EQ (decoded.getHeight(), original.getHeight());
    EXPECT_TRUE (imagesAreEqual (original, decoded.getPixelData(), 0));
}

TEST (TiffImageFormatTests, LoadFromDataRoundtripRgba)
{
    auto original = generateTestImage (8, 8, PixelFormat::RGBA);

    auto* rawStream = new MemoryOutputStream();
    TiffImageFormatWriter writer (rawStream, PixelFormat::RGBA);
    ASSERT_TRUE (writer.writeImage (original));

    const auto* bytes = static_cast<const uint8*> (rawStream->getData());
    const auto size = rawStream->getDataSize();

    auto result = Image::loadFromData (Span<const uint8> (bytes, size));
    ASSERT_TRUE (result.wasOk());

    const Image& decoded = result.getValue();
    ASSERT_TRUE (decoded.isValid());
    EXPECT_EQ (decoded.getWidth(), original.getWidth());
    EXPECT_EQ (decoded.getHeight(), original.getHeight());
    EXPECT_TRUE (imagesAreEqualRGBA (original, decoded.getPixelData(), 0));
}

TEST (TiffImageFormatTests, LoadFromDataRoundtripGrayscale)
{
    ImagePixelData original (6, 6, PixelFormat::Grayscale);
    original.fill (0xFF777777u);

    auto* rawStream = new MemoryOutputStream();
    TiffImageFormatWriter writer (rawStream, PixelFormat::Grayscale);
    ASSERT_TRUE (writer.writeImage (original));

    const auto* bytes = static_cast<const uint8*> (rawStream->getData());
    const auto size = rawStream->getDataSize();

    auto result = Image::loadFromData (Span<const uint8> (bytes, size));
    ASSERT_TRUE (result.wasOk());

    const Image& decoded = result.getValue();
    ASSERT_TRUE (decoded.isValid());
    EXPECT_EQ (decoded.getWidth(), original.getWidth());
    EXPECT_EQ (decoded.getHeight(), original.getHeight());
    EXPECT_TRUE (imagesAreEqual (original, decoded.getPixelData(), 0));
}
#endif
