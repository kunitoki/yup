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

namespace yup
{

ImageFormatReader::ImageFormatReader (InputStream* sourceStream, const String& formatName_, bool deleteSourceWhenDestroyed_)
    : input (sourceStream)
    , deleteSourceWhenDestroyed (deleteSourceWhenDestroyed_)
    , formatName (formatName_)
{
    if (! deleteSourceWhenDestroyed)
        input.release();
}

ImageFormatReader::ImageFormatReader (InputStream* sourceStream, const String& formatName_, const ImageFormat::Options& opts, bool deleteSourceWhenDestroyed_)
    : input (sourceStream)
    , deleteSourceWhenDestroyed (deleteSourceWhenDestroyed_)
    , formatName (formatName_)
    , options (opts)
{
    if (! deleteSourceWhenDestroyed)
        input.release();
}

ImageMetadata::Ptr ImageFormatReader::createMetadata() const
{
    if (options.parseMetadata || options.parseRawChunks)
        return ImageMetadata::create();

    return {};
}

ImageFormatReader::ReadResult ImageFormatReader::readFrame (int frameIndex)
{
    if (frameIndex == 0)
        return readImage();
    return {};
}

bool ImageFormatReader::readFrame (int frameIndex, ReadResult& dest)
{
    auto frame = readFrame (frameIndex);
    if (! frame.isValid())
        return false;

    dest = std::move (frame);
    return true;
}

void ImageFormatReader::copyFrame (const ImagePixelData& source, ImagePixelData::Ptr& dest)
{
    if (dest == nullptr || ! dest->isValid()
        || dest->getWidth() != source.getWidth()
        || dest->getHeight() != source.getHeight()
        || dest->getPixelFormat() != source.getPixelFormat())
    {
        dest = source.duplicate();
        return;
    }

    const auto bytes = source.getRawData();
    std::memcpy (dest->getRawData().data(), bytes.data(), bytes.size());
}

} // namespace yup
