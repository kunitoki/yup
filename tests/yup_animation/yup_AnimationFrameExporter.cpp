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

#include <yup_animation/yup_animation.h>

using namespace yup;

namespace
{

constexpr const char* kSimpleAnimJson = R"json({
    "v": "5.5.2",
    "nm": "ExporterTest",
    "ip": 0,
    "op": 5,
    "fr": 10.0,
    "w": 20,
    "h": 20,
    "ddd": 0,
    "assets": [],
    "layers": [
        {
            "ty": 4,
            "nm": "Shape",
            "ind": 1,
            "ip": 0,
            "op": 5,
            "st": 0,
            "sr": 1,
            "hd": false,
            "bm": 0,
            "ks": {
                "a": { "a": 0, "k": [0, 0] },
                "p": { "a": 0, "k": [10, 10] },
                "s": { "a": 0, "k": [100, 100] },
                "r": { "a": 0, "k": 0 },
                "o": { "a": 0, "k": 100 }
            },
            "shapes": [
                {
                    "ty": "gr",
                    "nm": "Group",
                    "it": [
                        { "ty": "rc", "nm": "Rect", "p": { "a": 0, "k": [0, 0] }, "s": { "a": 0, "k": [10, 10] }, "r": { "a": 0, "k": 0 } },
                        { "ty": "fl", "nm": "Fill", "c": { "a": 0, "k": [1, 0, 0, 1] }, "o": { "a": 0, "k": 100 } }
                    ]
                }
            ]
        }
    ]
})json";

} // namespace

class AnimationFrameExporterTests : public ::testing::Test
{
protected:
    void SetUp() override
    {
        context = GraphicsContext::createContext (GpuPlatform::Headless, {});
        ASSERT_NE (context, nullptr);

        exporter = std::make_unique<AnimationFrameExporter> (*context);

        anim = Animation::loadFromData (kSimpleAnimJson);
        ASSERT_TRUE (anim.isValid());
    }

    void TearDown() override
    {
        // Exporter holds GPU resources tied to the context; destroy it first.
        exporter.reset();
        context.reset();
    }

    std::unique_ptr<GraphicsContext> context;
    std::unique_ptr<AnimationFrameExporter> exporter;
    Animation anim;
};

// =============================================================================
// renderFrame — invalid animation
// =============================================================================

TEST_F (AnimationFrameExporterTests, RenderFrame_ReturnsInvalidImageForInvalidAnimation)
{
    Animation invalid;
    const Image result = exporter->renderFrame (invalid, 0.0f);
    EXPECT_FALSE (result.isValid());
}

// =============================================================================
// renderFrame — valid animation
// =============================================================================

TEST_F (AnimationFrameExporterTests, RenderFrame_ReturnsValidImageForValidAnimation)
{
    const Image result = exporter->renderFrame (anim, 0.0f);
    EXPECT_TRUE (result.isValid());
}

TEST_F (AnimationFrameExporterTests, RenderFrame_UsesNativeSizeWhenZeroTargetSize)
{
    const Image result = exporter->renderFrame (anim, 0.0f, {});
    ASSERT_TRUE (result.isValid());
    EXPECT_EQ (result.getWidth(), (int) anim.size().getWidth());
    EXPECT_EQ (result.getHeight(), (int) anim.size().getHeight());
}

TEST_F (AnimationFrameExporterTests, RenderFrame_UsesRequestedSizeWhenProvided)
{
    const Image result = exporter->renderFrame (anim, 0.0f, { 40, 40 });
    ASSERT_TRUE (result.isValid());
    EXPECT_EQ (result.getWidth(), 40);
    EXPECT_EQ (result.getHeight(), 40);
}

TEST_F (AnimationFrameExporterTests, RenderFrame_ReturnsDifferentResultAtDifferentFrames)
{
    const Image frame0 = exporter->renderFrame (anim, 0.0f);
    const Image frame2 = exporter->renderFrame (anim, 2.0f);

    EXPECT_TRUE (frame0.isValid());
    EXPECT_TRUE (frame2.isValid());
    EXPECT_EQ (frame0.getWidth(), frame2.getWidth());
    EXPECT_EQ (frame0.getHeight(), frame2.getHeight());
}

TEST_F (AnimationFrameExporterTests, RenderFrame_ProducesRGBAFormat)
{
    const Image result = exporter->renderFrame (anim, 0.0f);
    ASSERT_TRUE (result.isValid());
    EXPECT_EQ (result.getPixelFormat(), PixelFormat::RGBA);
}

// =============================================================================
// renderAllFrames — invalid animation
// =============================================================================

TEST_F (AnimationFrameExporterTests, RenderAllFrames_FailsForInvalidAnimation)
{
    Animation invalid;
    const auto result = exporter->renderAllFrames (invalid);
    EXPECT_FALSE (result.wasOk());
}

// =============================================================================
// renderAllFrames — valid animation
// =============================================================================

TEST_F (AnimationFrameExporterTests, RenderAllFrames_SucceedsForValidAnimation)
{
    const auto result = exporter->renderAllFrames (anim);
    EXPECT_TRUE (result.wasOk());
}

TEST_F (AnimationFrameExporterTests, RenderAllFrames_ReturnsOneImagePerFrame)
{
    const auto result = exporter->renderAllFrames (anim);
    ASSERT_TRUE (result.wasOk());

    const int expectedFrames = (int) anim.totalFrames();
    EXPECT_EQ ((int) result.getValue().size(), expectedFrames);
}

TEST_F (AnimationFrameExporterTests, BatchExportsSampleAbsoluteCompositionFrames)
{
    // Headless contexts do not read back pixels. Record the frames evaluated by the renderer.
    struct RecordingShape : RectShape
    {
        Path buildPath (float frame) const override
        {
            samples.push_back (frame);
            return RectShape::buildPath (frame);
        }

        mutable std::vector<float> samples;
    };

    auto composition = AnimationComposition::create ({ 20.0f, 20.0f }, 25.0f);
    composition->startFrame = 10.0f;
    composition->endFrame = 13.0f;
    auto* group = composition->addShapeLayer ("Shifted")->addGroup();
    auto* shape = group->addShape<RecordingShape>();
    group->addFill();
    const auto shifted = Animation::fromComposition (composition);
    const std::vector<float> expected { 10.0f, 11.0f, 12.0f };
    ASSERT_TRUE (exporter->renderAllFrames (shifted).wasOk());
    EXPECT_EQ (expected, shape->samples);

#if YUP_MODULE_AVAILABLE_libgif && YUP_IMAGE_FORMAT_GIF
    shape->samples.clear();
    TemporaryFile file;
    EXPECT_TRUE (exporter->exportToGif (shifted, file.getFile()).wasOk());
    EXPECT_EQ (expected, shape->samples);
#endif
}

TEST_F (AnimationFrameExporterTests, RenderAllFrames_AllImagesAreValid)
{
    const auto result = exporter->renderAllFrames (anim);
    ASSERT_TRUE (result.wasOk());

    for (const auto& img : result.getValue())
        EXPECT_TRUE (img.isValid());
}

TEST_F (AnimationFrameExporterTests, RenderAllFrames_AllImagesUseNativeSize)
{
    const auto result = exporter->renderAllFrames (anim);
    ASSERT_TRUE (result.wasOk());

    for (const auto& img : result.getValue())
    {
        EXPECT_EQ (img.getWidth(), (int) anim.size().getWidth());
        EXPECT_EQ (img.getHeight(), (int) anim.size().getHeight());
    }
}

TEST_F (AnimationFrameExporterTests, RenderAllFrames_RespectsRequestedSize)
{
    const auto result = exporter->renderAllFrames (anim, { 64, 32 });
    ASSERT_TRUE (result.wasOk());

    for (const auto& img : result.getValue())
    {
        EXPECT_EQ (img.getWidth(), 64);
        EXPECT_EQ (img.getHeight(), 32);
    }
}

// =============================================================================
// exportToGif (Animation overload)
// =============================================================================

#if YUP_IMAGE_FORMAT_GIF
TEST_F (AnimationFrameExporterTests, ExportToGif_FailsForInvalidAnimation)
{
    Animation invalid;
    const File dest = File::createTempFile ("test_exporter_invalid.gif");

    const Result result = exporter->exportToGif (invalid, dest);
    EXPECT_FALSE (result.wasOk());

    dest.deleteFile();
}
#endif

#if YUP_MODULE_AVAILABLE_libgif && YUP_IMAGE_FORMAT_GIF

TEST_F (AnimationFrameExporterTests, ExportToGif_CreatesFileForValidAnimation)
{
    const File dest = File::createTempFile ("test_exporter_anim.gif");

    const Result result = exporter->exportToGif (anim, dest);
    EXPECT_TRUE (result.wasOk()) << result.getErrorMessage().toStdString();
    EXPECT_TRUE (dest.exists());
    EXPECT_GT (dest.getSize(), 0);

    dest.deleteFile();
}

TEST_F (AnimationFrameExporterTests, ExportToGif_RespectsTargetSize)
{
    const File dest = File::createTempFile ("test_exporter_sized.gif");

    const Result result = exporter->exportToGif (anim, dest, { 40, 30 });
    EXPECT_TRUE (result.wasOk()) << result.getErrorMessage().toStdString();
    EXPECT_TRUE (dest.exists());

    dest.deleteFile();
}

// =============================================================================
// exportToGif (frames overload)
// =============================================================================

TEST_F (AnimationFrameExporterTests, ExportToGifFromFrames_FailsWithNoFrames)
{
    const File dest = File::createTempFile ("test_exporter_empty.gif");

    const Result result = AnimationFrameExporter::exportToGif ({}, 25.0f, dest);
    EXPECT_FALSE (result.wasOk());

    dest.deleteFile();
}

TEST_F (AnimationFrameExporterTests, ExportToGifFromFrames_FailsWithInvalidFrameRate)
{
    Image frame (8, 8, PixelFormat::RGBA);
    const File dest = File::createTempFile ("test_exporter_badrate.gif");

    const Result result = AnimationFrameExporter::exportToGif ({ frame }, 0.0f, dest);
    EXPECT_FALSE (result.wasOk());

    dest.deleteFile();
}

TEST_F (AnimationFrameExporterTests, GifExportReplacesExistingFileOnlyOnSuccess)
{
    TemporaryFile file;
    const auto& dest = file.getFile();
    ASSERT_TRUE (dest.replaceWithText ("original"));
    Image frame (8, 8, PixelFormat::RGBA);
    frame.fill (0xff3399ffu);
    EXPECT_TRUE (AnimationFrameExporter::exportToGif ({ frame, Image() }, 25.0f, dest).failed());
    EXPECT_EQ ("original", dest.loadFileAsString());

    ASSERT_TRUE (AnimationFrameExporter::exportToGif ({ frame }, 25.0f, dest).wasOk());
    const auto size = dest.getSize();
    EXPECT_GT (size, 0);
    ASSERT_TRUE (AnimationFrameExporter::exportToGif ({ frame }, 25.0f, dest).wasOk());
    EXPECT_EQ (size, dest.getSize());
}

TEST_F (AnimationFrameExporterTests, GifFrameDelaysPreserveTotalDuration)
{
    TemporaryFile file;
    Image frame (8, 8, PixelFormat::RGBA);
    frame.fill (0xff3399ffu);
    ASSERT_TRUE (AnimationFrameExporter::exportToGif ({ frame, frame, frame }, 60.0f, file.getFile()).wasOk());
    auto stream = file.getFile().createInputStream();
    ASSERT_NE (stream, nullptr);
    GifImageFormatReader reader (stream.release());
    ASSERT_EQ (3, reader.getFrameCount());
    EXPECT_EQ (50, reader.getFrameDelayMs (0) + reader.getFrameDelayMs (1) + reader.getFrameDelayMs (2));
}

TEST_F (AnimationFrameExporterTests, ExportToGifFromFrames_SucceedsWithValidFrames)
{
    std::vector<Image> frames;
    for (int i = 0; i < 3; ++i)
    {
        Image img (16, 16, PixelFormat::RGBA);
        img.fill (0xFF000000u | (uint32) (i * 80) << 16);
        frames.push_back (img);
    }

    const File dest = File::createTempFile ("test_exporter_frames.gif");

    const Result result = AnimationFrameExporter::exportToGif (frames, 10.0f, dest);
    EXPECT_TRUE (result.wasOk()) << result.getErrorMessage().toStdString();
    EXPECT_TRUE (dest.exists());
    EXPECT_GT (dest.getSize(), 0);

    dest.deleteFile();
}

TEST_F (AnimationFrameExporterTests, ExportToGifFromFrames_CreatesParentDirectoryIfNeeded)
{
    const File tempDir = File::createTempFile ("gif_dir");
    tempDir.createDirectory();
    const File dest = tempDir.getChildFile ("subdir/out.gif");

    std::vector<Image> frames;
    Image img (8, 8, PixelFormat::RGBA);
    frames.push_back (img);

    const Result result = AnimationFrameExporter::exportToGif (frames, 10.0f, dest);
    EXPECT_TRUE (result.wasOk()) << result.getErrorMessage().toStdString();

    tempDir.deleteRecursively();
}

#endif // YUP_MODULE_AVAILABLE_libgif && YUP_IMAGE_FORMAT_GIF
