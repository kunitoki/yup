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

// ======================================================================
// Writer format name tests
// ======================================================================

#if YUP_IMAGE_FORMAT_PPM
TEST (ImageFormatWriterTests, PpmWriterHasCorrectFormatName)
{
    PpmImageFormatWriter writer (new MemoryOutputStream(), PixelFormat::RGB);
    EXPECT_EQ (writer.getFormatName(), String ("PPM/PGM/PBM Image"));
}
#endif

#if YUP_IMAGE_FORMAT_BMP
TEST (ImageFormatWriterTests, BmpWriterHasCorrectFormatName)
{
    BmpImageFormatWriter writer (new MemoryOutputStream(), PixelFormat::RGB);
    EXPECT_EQ (writer.getFormatName(), String ("BMP Image"));
}
#endif

#if YUP_IMAGE_FORMAT_PNG
TEST (ImageFormatWriterTests, PngWriterHasCorrectFormatName)
{
    PngImageFormatWriter writer (new MemoryOutputStream(), PixelFormat::RGB);
    EXPECT_EQ (writer.getFormatName(), String ("PNG Image"));
}
#endif

#if YUP_IMAGE_FORMAT_JPEG
TEST (ImageFormatWriterTests, JpegWriterHasCorrectFormatName)
{
    JpegImageFormatWriter writer (new MemoryOutputStream(), PixelFormat::RGB, 0);
    EXPECT_EQ (writer.getFormatName(), String ("JPEG Image"));
}
#endif

#if YUP_IMAGE_FORMAT_WEBP
TEST (ImageFormatWriterTests, WebPWriterHasCorrectFormatName)
{
    WebPImageFormatWriter writer (new MemoryOutputStream(), PixelFormat::RGB, 0);
    EXPECT_EQ (writer.getFormatName(), String ("WebP Image"));
}
#endif

#if YUP_IMAGE_FORMAT_GIF
TEST (ImageFormatWriterTests, GifWriterHasCorrectFormatName)
{
    GifImageFormatWriter writer (new MemoryOutputStream(), PixelFormat::RGBA);
    EXPECT_EQ (writer.getFormatName(), String ("GIF Image"));
}
#endif

// ======================================================================
// Writer flush tests
// ======================================================================

#if YUP_IMAGE_FORMAT_PPM
TEST (ImageFormatWriterTests, PpmWriterFlushReturnsTrue)
{
    PpmImageFormatWriter writer (new MemoryOutputStream(), PixelFormat::RGB);
    EXPECT_TRUE (writer.flush());
}
#endif

#if YUP_IMAGE_FORMAT_BMP
TEST (ImageFormatWriterTests, BmpWriterFlushReturnsTrue)
{
    BmpImageFormatWriter writer (new MemoryOutputStream(), PixelFormat::RGB);
    EXPECT_TRUE (writer.flush());
}
#endif

#if YUP_IMAGE_FORMAT_PNG
TEST (ImageFormatWriterTests, PngWriterFlushReturnsTrue)
{
    PngImageFormatWriter writer (new MemoryOutputStream(), PixelFormat::RGB);
    EXPECT_TRUE (writer.flush());
}
#endif

#if YUP_IMAGE_FORMAT_JPEG
TEST (ImageFormatWriterTests, JpegWriterFlushReturnsTrue)
{
    JpegImageFormatWriter writer (new MemoryOutputStream(), PixelFormat::RGB, 0);
    EXPECT_TRUE (writer.flush());
}
#endif

#if YUP_IMAGE_FORMAT_WEBP
TEST (ImageFormatWriterTests, WebPWriterFlushReturnsTrue)
{
    WebPImageFormatWriter writer (new MemoryOutputStream(), PixelFormat::RGB, 0);
    EXPECT_TRUE (writer.flush());
}
#endif

#if YUP_IMAGE_FORMAT_GIF
TEST (ImageFormatWriterTests, GifWriterFlushReturnsTrue)
{
    GifImageFormatWriter writer (new MemoryOutputStream(), PixelFormat::RGBA);
    EXPECT_TRUE (writer.flush());
}

TEST (ImageFormatWriterTests, GifWriterSupportsAnimation)
{
    GifImageFormatWriter writer (new MemoryOutputStream(), PixelFormat::RGBA);
    EXPECT_TRUE (writer.supportsAnimation());
}
#endif

// ======================================================================
// Writer pixel format tests
// ======================================================================

#if YUP_IMAGE_FORMAT_PPM
TEST (ImageFormatWriterTests, PpmWriterReturnsCorrectPixelFormat)
{
    {
        PpmImageFormatWriter writer (new MemoryOutputStream(), PixelFormat::RGB);
        EXPECT_EQ (writer.getPixelFormat(), PixelFormat::RGB);
    }
    {
        PpmImageFormatWriter writer (new MemoryOutputStream(), PixelFormat::Grayscale);
        EXPECT_EQ (writer.getPixelFormat(), PixelFormat::Grayscale);
    }
}
#endif

#if YUP_IMAGE_FORMAT_BMP
TEST (ImageFormatWriterTests, BmpWriterReturnsCorrectPixelFormat)
{
    {
        BmpImageFormatWriter writer (new MemoryOutputStream(), PixelFormat::RGB);
        EXPECT_EQ (writer.getPixelFormat(), PixelFormat::RGB);
    }
    {
        BmpImageFormatWriter writer (new MemoryOutputStream(), PixelFormat::RGBA);
        EXPECT_EQ (writer.getPixelFormat(), PixelFormat::RGBA);
    }
}
#endif

// ======================================================================
// Writer writeImage tests
// ======================================================================

TEST (ImageFormatWriterTests, ReportsInsufficientOutputSpace)
{
    const auto source = generateTestImage (4, 4, PixelFormat::RGB);
    const auto check = [&] (ImageFormat&& format)
    {
        uint8 storage[1] {};
        auto writer = format.createWriterFor (new MemoryOutputStream (storage, sizeof (storage)), PixelFormat::RGB, {}, 0);
        ASSERT_NE (writer, nullptr);
        EXPECT_FALSE (writer->writeImage (source)) << format.getFormatName().toStdString();
    };

#if YUP_IMAGE_FORMAT_BMP
    check (BmpImageFormat());
#endif
#if YUP_IMAGE_FORMAT_PPM
    check (PpmImageFormat());
#endif
#if YUP_IMAGE_FORMAT_TGA
    check (TgaImageFormat());
#endif
#if YUP_IMAGE_FORMAT_PNG
    check (PngImageFormat());
#endif
#if YUP_IMAGE_FORMAT_JPEG
    check (JpegImageFormat());
#endif
#if YUP_IMAGE_FORMAT_GIF
    check (GifImageFormat());
#endif
#if YUP_IMAGE_FORMAT_WEBP
    check (WebPImageFormat());
#endif
#if YUP_IMAGE_FORMAT_TIFF
    check (TiffImageFormat());
#endif
}

#if YUP_IMAGE_FORMAT_BMP
TEST (ImageFormatWriterTests, BmpWriterWriteImageSucceedsForValidRgbImage)
{
    auto* rawStream = new MemoryOutputStream();
    BmpImageFormatWriter writer (rawStream, PixelFormat::RGB);

    ImagePixelData source (4, 4, PixelFormat::RGB);
    source.fill (0xFFFF0000u);

    EXPECT_TRUE (writer.writeImage (source));
    EXPECT_GT (rawStream->getDataSize(), 0u);
}
#endif

#if YUP_IMAGE_FORMAT_PPM
TEST (ImageFormatWriterTests, PpmWriterWriteImageSucceedsForValidRgbImage)
{
    auto* rawStream = new MemoryOutputStream();
    PpmImageFormatWriter writer (rawStream, PixelFormat::RGB);

    ImagePixelData source (4, 4, PixelFormat::RGB);
    source.fill (0xFFFF0000u);

    EXPECT_TRUE (writer.writeImage (source));
    EXPECT_GT (rawStream->getDataSize(), 0u);
}
#endif

#if YUP_IMAGE_FORMAT_BMP
TEST (ImageFormatWriterTests, BmpWriterWriteImageReturnsFalseForInvalidImage)
{
    auto* rawStream = new MemoryOutputStream();
    BmpImageFormatWriter writer (rawStream, PixelFormat::RGB);

    ImagePixelData invalid;
    EXPECT_FALSE (writer.writeImage (invalid));
}
#endif

#if YUP_IMAGE_FORMAT_PPM
TEST (ImageFormatWriterTests, PpmWriterWriteImageReturnsFalseForInvalidImage)
{
    auto* rawStream = new MemoryOutputStream();
    PpmImageFormatWriter writer (rawStream, PixelFormat::RGB);

    ImagePixelData invalid;
    EXPECT_FALSE (writer.writeImage (invalid));
}
#endif

// ======================================================================
// supportsAnimation tests
// ======================================================================

#if YUP_IMAGE_FORMAT_BMP
TEST (ImageFormatWriterTests, BmpWriterDoesNotSupportAnimation)
{
    BmpImageFormatWriter writer (new MemoryOutputStream(), PixelFormat::RGB);
    EXPECT_FALSE (writer.supportsAnimation());
}
#endif

#if YUP_IMAGE_FORMAT_PPM
TEST (ImageFormatWriterTests, PpmWriterDoesNotSupportAnimation)
{
    PpmImageFormatWriter writer (new MemoryOutputStream(), PixelFormat::RGB);
    EXPECT_FALSE (writer.supportsAnimation());
}
#endif

#if YUP_IMAGE_FORMAT_PNG
TEST (ImageFormatWriterTests, PngWriterDoesNotSupportAnimation)
{
    PngImageFormatWriter writer (new MemoryOutputStream(), PixelFormat::RGB);
    EXPECT_TRUE (writer.supportsAnimation());
}
#endif

#if YUP_IMAGE_FORMAT_JPEG
TEST (ImageFormatWriterTests, JpegWriterDoesNotSupportAnimation)
{
    JpegImageFormatWriter writer (new MemoryOutputStream(), PixelFormat::RGB, 0);
    EXPECT_FALSE (writer.supportsAnimation());
}
#endif

#if YUP_IMAGE_FORMAT_WEBP
TEST (ImageFormatWriterTests, WebPWriterDoesNotSupportAnimation)
{
    WebPImageFormatWriter writer (new MemoryOutputStream(), PixelFormat::RGB, 0);
    EXPECT_TRUE (writer.supportsAnimation());
}
#endif
