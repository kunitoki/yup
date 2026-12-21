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

using namespace yup;

#if YUP_IMAGE_FORMAT_PNG || YUP_IMAGE_FORMAT_WEBP
TEST (ImageFormatReaderTests, StillFramesSupportBothFrameZeroOverloads)
{
    const auto source = generateTestImage (8, 6, PixelFormat::RGB);
    const auto check = [&] (ImageFormat& format)
    {
        MemoryBlock encoded;
        {
            auto writer = format.createWriterFor (new MemoryOutputStream (encoded, false), PixelFormat::RGB, {}, 0);
            ASSERT_NE (writer, nullptr);
            ASSERT_TRUE (writer->writeImage (source));
        }

        auto reader = format.createReaderFor (new MemoryInputStream (encoded, false));
        ASSERT_NE (reader, nullptr);
        ASSERT_FALSE (reader->isAnimated());
        const auto missing = reader->readFrame (1);
        EXPECT_FALSE (missing.isValid());
        EXPECT_EQ (missing.pixels, nullptr);
        EXPECT_EQ (missing.metadata, nullptr);
        EXPECT_TRUE (imagesAreEqual (source, reader->readFrame (0).pixels));

        reader = format.createReaderFor (new MemoryInputStream (encoded, false));
        ASSERT_NE (reader, nullptr);
        ImageFormatReader::ReadResult dest { new ImagePixelData(), ImageMetadata::create() };
        EXPECT_FALSE (dest.isValid());
        EXPECT_FALSE (reader->readFrame (1, dest));
        EXPECT_NE (dest.metadata, nullptr);
        ASSERT_TRUE (reader->readFrame (0, dest));
        ASSERT_TRUE (dest.isValid());
        EXPECT_EQ (dest.metadata, nullptr);
        EXPECT_TRUE (imagesAreEqual (source, dest.pixels));
    };

#if YUP_IMAGE_FORMAT_PNG
    PngImageFormat png;
    check (png);
#endif
#if YUP_IMAGE_FORMAT_WEBP
    WebPImageFormat webp;
    check (webp);
#endif
}
#endif

// ======================================================================
// Reader format name tests
// ======================================================================

#if YUP_IMAGE_FORMAT_PPM
TEST (ImageFormatReaderTests, PpmReaderHasCorrectFormatName)
{
    const char data[] = "P6\n1 1\n255\n\xFF\x00\x00";
    auto* stream = new MemoryInputStream (data, sizeof (data) - 1, false);

    PpmImageFormatReader reader (stream);

    EXPECT_EQ (reader.getFormatName(), String ("PPM/PGM/PBM Image"));
}
#endif

#if YUP_IMAGE_FORMAT_BMP
TEST (ImageFormatReaderTests, BmpReaderHasCorrectFormatName)
{
    ImagePixelData source (1, 1, PixelFormat::RGB);
    source.fill (0xFFFF0000u);

    auto* rawStream = new MemoryOutputStream();
    BmpImageFormatWriter writer (rawStream, PixelFormat::RGB);
    ASSERT_TRUE (writer.writeImage (source));

    auto* inStream = new MemoryInputStream (rawStream->getData(), rawStream->getDataSize(), true);
    BmpImageFormatReader reader (inStream);

    EXPECT_EQ (reader.getFormatName(), String ("BMP Image"));
}
#endif

#if YUP_IMAGE_FORMAT_PNG
TEST (ImageFormatReaderTests, PngReaderHasCorrectFormatName)
{
    auto* rawStream = new MemoryOutputStream();
    PngImageFormatWriter writer (rawStream, PixelFormat::RGB);
    ASSERT_TRUE (writer.writeImage (generateSolidImage (1, 1, PixelFormat::RGB)));

    auto* inStream = new MemoryInputStream (rawStream->getData(), rawStream->getDataSize(), true);
    PngImageFormatReader reader (inStream);

    EXPECT_EQ (reader.getFormatName(), String ("PNG Image"));
}
#endif

#if YUP_IMAGE_FORMAT_JPEG
TEST (ImageFormatReaderTests, JpegReaderHasCorrectFormatName)
{
    auto* rawStream = new MemoryOutputStream();
    JpegImageFormatWriter writer (rawStream, PixelFormat::RGB, 0);
    ASSERT_TRUE (writer.writeImage (generateSolidImage (1, 1, PixelFormat::RGB)));

    auto* inStream = new MemoryInputStream (rawStream->getData(), rawStream->getDataSize(), true);
    JpegImageFormatReader reader (inStream);

    EXPECT_EQ (reader.getFormatName(), String ("JPEG Image"));
}
#endif

#if YUP_IMAGE_FORMAT_WEBP
TEST (ImageFormatReaderTests, WebPReaderHasCorrectFormatName)
{
    auto* rawStream = new MemoryOutputStream();
    WebPImageFormatWriter writer (rawStream, PixelFormat::RGB, 0);
    ASSERT_TRUE (writer.writeImage (generateSolidImage (1, 1, PixelFormat::RGB)));

    auto* inStream = new MemoryInputStream (rawStream->getData(), rawStream->getDataSize(), true);
    WebPImageFormatReader reader (inStream);

    EXPECT_EQ (reader.getFormatName(), String ("WebP Image"));
}
#endif

#if YUP_IMAGE_FORMAT_GIF
TEST (ImageFormatReaderTests, GifReaderHasCorrectFormatName)
{
    auto* rawStream = new MemoryOutputStream();
    GifImageFormatWriter writer (rawStream, PixelFormat::RGBA);
    ASSERT_TRUE (writer.writeImage (generateSolidImage (1, 1, PixelFormat::RGBA)));

    auto* inStream = new MemoryInputStream (rawStream->getData(), rawStream->getDataSize(), true);
    GifImageFormatReader reader (inStream);

    EXPECT_EQ (reader.getFormatName(), String ("GIF Image"));
}
#endif

// ======================================================================
// Reader dimension and header parsing tests
// ======================================================================

#if YUP_IMAGE_FORMAT_PPM
TEST (ImageFormatReaderTests, PpmReaderSetsWidthAndHeightFromHeader)
{
    const char data[] = "P6\n4 8\n255\n";
    auto* stream = new MemoryInputStream (data, sizeof (data) - 1, false);

    PpmImageFormatReader reader (stream);

    EXPECT_EQ (reader.width, 4);
    EXPECT_EQ (reader.height, 8);
    EXPECT_EQ (reader.pixelFormat, PixelFormat::RGB);
}

TEST (ImageFormatReaderTests, ReaderHasZeroWidthHeightForInvalidStream)
{
    const char data[] = "XX\n4 8\n255\n";
    auto* stream = new MemoryInputStream (data, sizeof (data) - 1, false);

    PpmImageFormatReader reader (stream);

    EXPECT_EQ (reader.width, 0);
    EXPECT_EQ (reader.height, 0);
}

TEST (ImageFormatReaderTests, PpmReaderParsesP5GrayscaleHeader)
{
    const char data[] = "P5\n8 4\n255\n";
    auto* stream = new MemoryInputStream (data, sizeof (data) - 1, false);

    PpmImageFormatReader reader (stream);

    EXPECT_EQ (reader.width, 8);
    EXPECT_EQ (reader.height, 4);
    EXPECT_EQ (reader.pixelFormat, PixelFormat::Grayscale);
}

TEST (ImageFormatReaderTests, PpmReaderParsesP3AsciiRgbHeader)
{
    const char data[] = "P3\n3 2\n255\n";
    auto* stream = new MemoryInputStream (data, sizeof (data) - 1, false);

    PpmImageFormatReader reader (stream);

    EXPECT_EQ (reader.width, 3);
    EXPECT_EQ (reader.height, 2);
    EXPECT_EQ (reader.pixelFormat, PixelFormat::RGB);
}
#endif

#if YUP_IMAGE_FORMAT_BMP
TEST (ImageFormatReaderTests, BmpReaderSetsCorrectPixelFormatRgb)
{
    auto* rawStream = new MemoryOutputStream();
    BmpImageFormatWriter writer (rawStream, PixelFormat::RGB);
    ASSERT_TRUE (writer.writeImage (generateSolidImage (4, 4, PixelFormat::RGB)));

    auto* inStream = new MemoryInputStream (rawStream->getData(), rawStream->getDataSize(), true);
    BmpImageFormatReader reader (inStream);

    EXPECT_EQ (reader.pixelFormat, PixelFormat::RGB);
}

TEST (ImageFormatReaderTests, BmpReaderSetsCorrectPixelFormatRgba)
{
    auto* rawStream = new MemoryOutputStream();
    BmpImageFormatWriter writer (rawStream, PixelFormat::RGBA);
    ASSERT_TRUE (writer.writeImage (generateSolidImage (4, 4, PixelFormat::RGBA)));

    auto* inStream = new MemoryInputStream (rawStream->getData(), rawStream->getDataSize(), true);
    BmpImageFormatReader reader (inStream);

    EXPECT_EQ (reader.pixelFormat, PixelFormat::RGBA);
}
#endif

// ======================================================================
// readImage round-trip tests
// ======================================================================

#if YUP_IMAGE_FORMAT_PPM
TEST (ImageFormatReaderTests, PpmReaderReadImageReturnsValidImage)
{
    ImagePixelData source (4, 4, PixelFormat::RGB);
    source.fill (0xFFFF0000u);

    auto* rawStream = new MemoryOutputStream();
    PpmImageFormatWriter writer (rawStream, PixelFormat::RGB);
    ASSERT_TRUE (writer.writeImage (source));

    auto* inStream = new MemoryInputStream (rawStream->getData(), rawStream->getDataSize(), true);
    PpmImageFormatReader reader (inStream);

    const auto result = reader.readImage().pixels;
    ASSERT_NE (result, nullptr);
    EXPECT_EQ (result->getWidth(), 4);
    EXPECT_EQ (result->getHeight(), 4);
}
#endif

#if YUP_IMAGE_FORMAT_BMP
TEST (ImageFormatReaderTests, BmpReaderReadImageReturnsCorrectSize)
{
    auto* rawStream = new MemoryOutputStream();
    BmpImageFormatWriter writer (rawStream, PixelFormat::RGB);
    ASSERT_TRUE (writer.writeImage (generateSolidImage (8, 6, PixelFormat::RGB)));

    auto* inStream = new MemoryInputStream (rawStream->getData(), rawStream->getDataSize(), true);
    BmpImageFormatReader reader (inStream);

    const auto result = reader.readImage().pixels;
    ASSERT_NE (result, nullptr);
    EXPECT_EQ (result->getWidth(), 8);
    EXPECT_EQ (result->getHeight(), 6);
}
#endif

// ======================================================================
// isAnimated / frame count / loop count / frame delay
// ======================================================================

#if YUP_IMAGE_FORMAT_BMP
TEST (ImageFormatReaderTests, BmpReaderIsNotAnimated)
{
    auto* rawStream = new MemoryOutputStream();
    BmpImageFormatWriter writer (rawStream, PixelFormat::RGB);
    ASSERT_TRUE (writer.writeImage (generateSolidImage (1, 1, PixelFormat::RGB)));

    auto* inStream = new MemoryInputStream (rawStream->getData(), rawStream->getDataSize(), true);
    BmpImageFormatReader reader (inStream);

    EXPECT_FALSE (reader.isAnimated());
    EXPECT_EQ (reader.getFrameCount(), 1);
    EXPECT_EQ (reader.getLoopCount(), 1);
    EXPECT_EQ (reader.getFrameDelayMs (0), 0);
}
#endif

#if YUP_IMAGE_FORMAT_PPM
TEST (ImageFormatReaderTests, PpmReaderIsNotAnimated)
{
    const char data[] = "P6\n2 2\n255\n\xFF\x00\x00\xFF\x00\x00\xFF\x00\x00\xFF\x00\x00";
    auto* stream = new MemoryInputStream (data, sizeof (data) - 1, false);
    PpmImageFormatReader reader (stream);

    EXPECT_FALSE (reader.isAnimated());
    EXPECT_EQ (reader.getFrameCount(), 1);
    EXPECT_EQ (reader.getLoopCount(), 1);
    EXPECT_EQ (reader.getFrameDelayMs (0), 0);
}
#endif

// ======================================================================
// readFrame
// ======================================================================

#if YUP_IMAGE_FORMAT_BMP
TEST (ImageFormatReaderTests, BmpReaderReadFrameZeroMatchesReadImage)
{
    auto* rawStream = new MemoryOutputStream();
    BmpImageFormatWriter writer (rawStream, PixelFormat::RGB);
    ASSERT_TRUE (writer.writeImage (generateSolidImage (4, 4, PixelFormat::RGB)));

    const auto encoded = rawStream->getMemoryBlock();

    auto* inStream1 = new MemoryInputStream (encoded.getData(), encoded.getSize(), false);
    BmpImageFormatReader reader1 (inStream1);
    const auto fromReadImage = reader1.readImage().pixels;

    auto* inStream2 = new MemoryInputStream (encoded.getData(), encoded.getSize(), false);
    BmpImageFormatReader reader2 (inStream2);
    const auto fromReadFrame = reader2.readFrame (0).pixels;

    ASSERT_NE (fromReadImage, nullptr);
    ASSERT_NE (fromReadFrame, nullptr);
    EXPECT_EQ (fromReadImage->getWidth(), fromReadFrame->getWidth());
    EXPECT_EQ (fromReadImage->getHeight(), fromReadFrame->getHeight());
}
#endif

// ======================================================================
// readFrame with non-zero index on non-animated format
// ======================================================================

#if YUP_IMAGE_FORMAT_BMP
TEST (ImageFormatReaderTests, ReadFrameNonZeroOnStaticImageReturnsEmpty)
{
    auto* rawStream = new MemoryOutputStream();
    BmpImageFormatWriter writer (rawStream, PixelFormat::RGB);
    ASSERT_TRUE (writer.writeImage (generateSolidImage (4, 4, PixelFormat::RGB)));

    auto* inStream = new MemoryInputStream (rawStream->getData(), rawStream->getDataSize(), true);
    BmpImageFormatReader reader (inStream);

    auto frame = reader.readFrame (5).pixels;
    EXPECT_EQ (frame, nullptr);
}

TEST (ImageFormatReaderTests, ReadFrameNonZeroWithDestReturnsFalse)
{
    auto* rawStream = new MemoryOutputStream();
    BmpImageFormatWriter writer (rawStream, PixelFormat::RGB);
    ASSERT_TRUE (writer.writeImage (generateSolidImage (4, 4, PixelFormat::RGB)));

    auto* inStream = new MemoryInputStream (rawStream->getData(), rawStream->getDataSize(), true);
    BmpImageFormatReader reader (inStream);

    ImageFormatReader::ReadResult dest;
    EXPECT_FALSE (reader.readFrame (5, dest));
}
#endif
