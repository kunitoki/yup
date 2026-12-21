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

#pragma once

#include <yup_image_formats/yup_image_formats.h>

using namespace yup;

/** Generates a checkerboard test image.
    Even squares are red (ARGB: 0xFFFF0000), odd squares are blue (ARGB: 0xFF0000FF).
    Square size is 4 pixels. Works for any PixelFormat.
*/
inline ImagePixelData generateTestImage (int w, int h, PixelFormat fmt)
{
    ImagePixelData img (w, h, fmt);

    const bool useAlpha = (fmt == PixelFormat::RGBA);
    const uint32 even = useAlpha ? 0x80FF0000u : 0xFFFF0000u;
    const uint32 odd = useAlpha ? 0x800000FFu : 0xFF0000FFu;

    for (int y = 0; y < h; ++y)
    {
        for (int x = 0; x < w; ++x)
        {
            bool isEven = ((x / 4) + (y / 4)) % 2 == 0;
            img.setPixel (x, y, isEven ? even : odd);
        }
    }

    return img;
}

/** Generates a solid-colour test image filled with the given ARGB value. */
inline ImagePixelData generateSolidImage (int w, int h, PixelFormat fmt, uint32 argb = 0xFFFF0000u)
{
    ImagePixelData img (w, h, fmt);
    img.fill (argb);
    return img;
}

/** Compares two images pixel-by-pixel (RGB channels only) within the given per-channel tolerance. */
inline bool imagesAreEqual (const ImagePixelData& a, const ImagePixelData& b, int tolerance = 0)
{
    if (a.getWidth() != b.getWidth() || a.getHeight() != b.getHeight())
        return false;

    if (a.getPixelFormat() != b.getPixelFormat())
        return false;

    for (int y = 0; y < a.getHeight(); ++y)
    {
        for (int x = 0; x < a.getWidth(); ++x)
        {
            uint32 pa = a.getPixel (x, y);
            uint32 pb = b.getPixel (x, y);

            if (std::abs (int ((pa >> 16) & 0xFF) - int ((pb >> 16) & 0xFF)) > tolerance)
                return false;
            if (std::abs (int ((pa >> 8) & 0xFF) - int ((pb >> 8) & 0xFF)) > tolerance)
                return false;
            if (std::abs (int ((pa >> 0) & 0xFF) - int ((pb >> 0) & 0xFF)) > tolerance)
                return false;
        }
    }

    return true;
}

/** Compares two RGBA images pixel-by-pixel (all 4 channels) within the given per-channel tolerance. */
inline bool imagesAreEqualRGBA (const ImagePixelData& a, const ImagePixelData& b, int tolerance = 0)
{
    if (a.getWidth() != b.getWidth() || a.getHeight() != b.getHeight())
        return false;

    if (a.getPixelFormat() != b.getPixelFormat())
        return false;

    for (int y = 0; y < a.getHeight(); ++y)
    {
        for (int x = 0; x < a.getWidth(); ++x)
        {
            uint32 pa = a.getPixel (x, y);
            uint32 pb = b.getPixel (x, y);

            if (std::abs (int ((pa >> 24) & 0xFF) - int ((pb >> 24) & 0xFF)) > tolerance)
                return false;
            if (std::abs (int ((pa >> 16) & 0xFF) - int ((pb >> 16) & 0xFF)) > tolerance)
                return false;
            if (std::abs (int ((pa >> 8) & 0xFF) - int ((pb >> 8) & 0xFF)) > tolerance)
                return false;
            if (std::abs (int ((pa >> 0) & 0xFF) - int ((pb >> 0) & 0xFF)) > tolerance)
                return false;
        }
    }

    return true;
}

/** Returns the tests/data/images/ directory. */
inline File getTestDataImagesDirectory()
{
    // Try source-relative path first (works on desktop builds)
    auto dir = File (__FILE__)
                   .getParentDirectory()
                   .getParentDirectory()
                   .getChildFile ("data")
                   .getChildFile ("images");

    if (dir.exists())
        return dir;

    dir = File::getCurrentWorkingDirectory()
              .getParentDirectory()
              .getParentDirectory()
              .getParentDirectory()
              .getChildFile ("tests")
              .getChildFile ("data")
              .getChildFile ("images");

    if (dir.exists())
        return dir;

    return File ("/data/images");
}

/** Writes pixels using the format determined by the file extension. */
inline bool writeImageToFile (const ImagePixelData& image, const File& file, int qualityIndex = 0)
{
    ImageFormatManager manager;
    manager.registerDefaultFormats();
    auto writer = manager.createWriterFor (file, image.getPixelFormat(), {}, qualityIndex);
    return writer != nullptr && writer->writeImage (image);
}

/** Generates a fresh fixture in tests/data/images/. */
inline File ensureTestImage (const String& filename, int w, int h, PixelFormat fmt, uint32 argb)
{
    auto dir = getTestDataImagesDirectory();
    dir.createDirectory();

    auto file = dir.getChildFile (filename);

    // Always overwrite to avoid stale/corrupt files from previous runs.
    file.deleteFile();

    writeImageToFile (generateSolidImage (w, h, fmt, argb), file);
    return file;
}

/** Reads pixels from a file, auto-detecting the format. */
inline ImagePixelData::Ptr readImageFromFile (const File& file)
{
    auto* fis = file.createInputStream().release();
    if (fis == nullptr)
        return {};

    ImageFormatManager manager;
    manager.registerDefaultFormats();

    auto reader = manager.createReaderFor (fis);
    if (reader == nullptr)
        return {};

    return reader->readImage().pixels;
}

//==============================================================================
/** Writes an image via a format writer to a memory block.
    Correctly handles the ownership transfer of the output stream.
*/
template <typename Writer, typename... Args>
inline MemoryBlock writeImageToBlock (const ImagePixelData& img, ImageMetadata::Ptr metadata, Args&&... writerArgs)
{
    auto mos = std::make_unique<MemoryOutputStream>();
    auto* rawMos = mos.get();
    {
        Writer writer (mos.release(), img.getPixelFormat(), std::forward<Args> (writerArgs)...);
        if (! writer.writeImage (img, metadata))
            return {};

        return rawMos->getMemoryBlock();
    }
}

inline ImageFormatReader::ReadResult loadFromBlock (const MemoryBlock& block, const ImageFormat::Options& options = {})
{
    ImageFormatManager manager;
    manager.registerDefaultFormats();
    auto reader = manager.createReaderFor (new MemoryInputStream (block, false), options);
    if (reader == nullptr)
        return {};

    return reader->readImage();
}

inline bool imagesAreEqual (const ImagePixelData& expected, const ImagePixelData::Ptr& actual, int tolerance = 0)
{
    return actual != nullptr && imagesAreEqual (expected, *actual, tolerance);
}

inline bool imagesAreEqualRGBA (const ImagePixelData& expected, const ImagePixelData::Ptr& actual, int tolerance = 0)
{
    return actual != nullptr && imagesAreEqualRGBA (expected, *actual, tolerance);
}
