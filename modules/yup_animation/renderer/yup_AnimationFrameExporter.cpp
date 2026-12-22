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

//==============================================================================
// AnimationFrameExporter

AnimationFrameExporter::AnimationFrameExporter (GraphicsContext& ctx)
    : context (ctx)
{
}

AnimationFrameExporter::~AnimationFrameExporter() = default;

//==============================================================================
Size<int> AnimationFrameExporter::resolveTargetSize (const Animation& anim, Size<int> requested)
{
    if (requested.getWidth() > 0 && requested.getHeight() > 0)
        return requested;

    const Size<float> native = anim.size();
    return { (int) native.getWidth(), (int) native.getHeight() };
}

//==============================================================================
Image AnimationFrameExporter::renderFrame (const Animation& anim,
                                           float frameNo,
                                           Size<int> targetSize)
{
    if (! anim.isValid())
        return {};

    const Size<int> sz = resolveTargetSize (anim, targetSize);
    if (sz.getWidth() <= 0 || sz.getHeight() <= 0)
        return {};

    Image img (sz.getWidth(), sz.getHeight(), PixelFormat::RGBA);

    {
        Graphics g (context, img, 0x00000000u);
        anim.renderFrame (g, frameNo, { 0.0f, 0.0f, (float) sz.getWidth(), (float) sz.getHeight() }, Fitting::scaleToFit, Justification::center, &renderResources);
        if (! g.readPixelsToImage() && context.isGpuAvailable())
            return {};
    }

    return img;
}

//==============================================================================
ResultValue<std::vector<Image>> AnimationFrameExporter::renderAllFrames (const Animation& anim, Size<int> targetSize)
{
    if (! anim.isValid())
        return makeResultValueFail ("Animation is not valid");

    const float totalFrames = anim.totalFrames();
    if (! std::isfinite (totalFrames) || totalFrames <= 0.0f)
        return makeResultValueFail ("Animation has no frames");
    if (totalFrames >= static_cast<float> (std::numeric_limits<int>::max()))
        return makeResultValueFail ("Animation has too many frames");

    const Size<int> sz = resolveTargetSize (anim, targetSize);
    if (sz.getWidth() <= 0 || sz.getHeight() <= 0)
        return makeResultValueFail ("Invalid target size");

    const auto firstFrame = anim.getComposition()->startFrame;
    const auto frameCount = static_cast<int> (std::ceil (totalFrames));
    std::vector<Image> frames;
    frames.reserve (static_cast<size_t> (frameCount));

    for (int i = 0; i < frameCount; ++i)
    {
        frames.push_back (renderFrame (anim, firstFrame + static_cast<float> (i), sz));
        if (! frames.back().isValid())
            return makeResultValueFail ("Failed to render animation frame");
    }

    return makeResultValueOk (std::move (frames));
}

//==============================================================================
#if YUP_IMAGE_FORMAT_GIF
Result AnimationFrameExporter::exportToGif (const Animation& anim,
                                            const File& destination,
                                            Size<int> targetSize,
                                            int qualityLevel)
{
    if (! anim.isValid())
        return Result::fail ("Animation is not valid");

    const float fps = anim.frameRate();
    if (! std::isfinite (fps) || fps <= 0.0f)
        return Result::fail ("Animation has invalid frame rate");

    const auto frames = renderAllFrames (anim, targetSize);
    if (frames.failed())
        return Result::fail (frames.getErrorMessage());

    return exportToGif (frames.getReference(), fps, destination, qualityLevel);
}

Result AnimationFrameExporter::exportToGif (const std::vector<Image>& frames,
                                            float frameRate,
                                            const File& destination,
                                            int qualityLevel)
{
    if (frames.empty())
        return Result::fail ("No frames to export");

    if (! std::isfinite (frameRate) || frameRate <= 0.0f)
        return Result::fail ("Invalid frame rate");

    for (const auto& frame : frames)
        if (! frame.isValid())
            return Result::fail ("Invalid GIF frame");

    if (const auto result = destination.getParentDirectory().createDirectory(); result.failed())
        return result;

    TemporaryFile replacement (destination);
    auto output = replacement.getFile().createOutputStream();
    if (output == nullptr)
        return Result::fail ("Cannot open output file: " + destination.getFullPathName());

    auto* stream = output.get();
    GifImageFormat gifFormat;
    auto writer = gifFormat.createWriterFor (output.release(),
                                             PixelFormat::RGBA,
                                             StringPairArray {},
                                             qualityLevel);
    if (writer == nullptr)
        return Result::fail ("Failed to create GIF writer");

    if (! writer->beginAnimation (0)) // 0 = loop infinitely
        return Result::fail ("Failed to begin GIF animation");

    // GIF stores whole centiseconds. Carry the rounding error into the next frame.
    const double delay = jlimit (1.0, 65535.0, 100.0 / frameRate);
    double remainder = 0.0;
    for (const auto& frame : frames)
    {
        const auto ticks = static_cast<int> (std::round (delay + remainder));
        remainder += delay - ticks;
        if (! writer->writeFrame (frame.getPixelData(), ticks * 10))
            return Result::fail ("Failed to write GIF frame");
    }

    if (! writer->endAnimation())
        return Result::fail ("Failed to finalise GIF animation");

    stream->flush();
    if (stream->getStatus().failed())
        return stream->getStatus();

    writer.reset();
    return replacement.overwriteTargetFileWithTemporary() ? Result::ok()
                                                         : Result::fail ("Cannot replace GIF: " + destination.getFullPathName());
}
#endif

} // namespace yup
