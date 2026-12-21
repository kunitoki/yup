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

namespace yup
{

//==============================================================================
/**
    Abstract base class for reading image data from formatted image streams.

    Each concrete implementation handles decoding for a specific format (BMP, PPM, PNG, WebP)
    while presenting a unified API. Call readImage() to decode the full image.

    Dimensions and pixel format describe the source. Each successful read
    returns its own pixels and any requested metadata together.

    @see ImageFormat, ImageFormatWriter, ImageFormatManager
*/
class YUP_API ImageFormatReader
{
public:
    /** Decoded pixels and optional file metadata. An empty result indicates failure. */
    struct ReadResult
    {
        ImagePixelData::Ptr pixels;  /**< Owned pixel storage, null on failure. */
        ImageMetadata::Ptr metadata; /**< Optional metadata for this read, independent of the pixels. */

        /** Returns true when the decode produced a non-empty pixel buffer. */
        bool isValid() const noexcept { return pixels != nullptr && pixels->isValid(); }
    };

    /** Destructor. */
    virtual ~ImageFormatReader() = default;

    /** Returns the descriptive name of the format this reader handles. */
    const String& getFormatName() const noexcept { return formatName; }

    /** Returns the options this reader was constructed with. */
    const ImageFormat::Options& getOptions() const noexcept { return options; }

    /** Decodes the complete image and requested metadata.
        @returns An empty result on failure.
    */
    virtual ReadResult readImage() = 0;

    //==============================================================================
    /** Decodes and returns a single animation frame by index.

        The default implementation calls readImage() for frame 0 and returns
        an empty result for any other index. Override in animated-format readers.

        @param frameIndex  Zero-based frame index.
        @returns Decoded frame pixels and metadata, or an empty result on failure.
    */
    virtual ReadResult readFrame (int frameIndex);

    /** Decodes a frame into dest. GIF, APNG and animated WebP reuse a matching
        RGBA buffer or replace it if null or incompatible. The result is independent
        of the compositing canvas. The default implementation replaces dest with
        the result of readFrame(frameIndex) on success.

        @param frameIndex  Zero-based frame index.
        @param dest        Result to update on success. Its pixel buffer may be reused.
        @returns true if the frame was decoded successfully.
    */
    virtual bool readFrame (int frameIndex, ReadResult& dest);

    //==============================================================================
    /** Returns true if this image contains more than one animation frame.

        The default implementation returns false. Override in animated-format readers.
    */
    virtual bool isAnimated() const { return false; }

    /** Returns the total number of frames.

        The default implementation returns 1. Override in animated-format readers.
    */
    virtual int getFrameCount() const { return 1; }

    /** Returns the loop count for the animation.

        0 means loop infinitely; 1 means play once; N means play N times.
        The default implementation returns 1. Override in animated-format readers.
    */
    virtual int getLoopCount() const { return 1; }

    /** Returns the display duration of a frame in milliseconds.

        The default implementation returns 0. Override in animated-format readers.

        @param frameIndex  Zero-based frame index.
    */
    virtual int getFrameDelayMs (int frameIndex) const { return 0; }

    //==============================================================================
    /** The image width in pixels (populated after construction). */
    int width = 0;

    /** The image height in pixels (populated after construction). */
    int height = 0;

    /** The pixel format of the decoded image. */
    PixelFormat pixelFormat = PixelFormat::RGBA;

    /** The input stream, for use by subclasses.

        Null when this reader was created with deleteSourceWhenDestroyed set to false,
        because it then keeps no stream of its own.
    */
    std::unique_ptr<InputStream> input;

    /** Whether this reader owns the source stream and deletes it when destroyed. */
    bool deleteSourceWhenDestroyed = true;

protected:
    /** Creates metadata for a single read, or nullptr when extraction is disabled. */
    ImageMetadata::Ptr createMetadata() const;

    /** Copies a composited frame into independent storage, reusing a compatible buffer. */
    static void copyFrame (const ImagePixelData& source, ImagePixelData::Ptr& dest);

    /** Creates an ImageFormatReader.

        @param sourceStream                 The stream to read from
        @param formatName                   The name reported by getFormatName()
        @param deleteSourceWhenDestroyed    Whether to delete @p sourceStream when this
                                            reader is destroyed. Pass true to take ownership,
                                            which is what every built-in format and every
                                            reader created through ImageFormatManager wants.
                                            Pass false when the caller keeps ownership; the
                                            reader then holds no stream at all and must not
                                            need one after construction.
    */
    ImageFormatReader (InputStream* sourceStream,
                       const String& formatName,
                       bool deleteSourceWhenDestroyed = true);

    /** Creates an ImageFormatReader with options. */
    ImageFormatReader (InputStream* sourceStream,
                       const String& formatName,
                       const ImageFormat::Options& opts,
                       bool deleteSourceWhenDestroyed = true);

private:
    String formatName;

    ImageFormat::Options options;

    YUP_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ImageFormatReader)
};

} // namespace yup
