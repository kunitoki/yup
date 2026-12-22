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

#include <yup_audio_plugin_host/yup_audio_plugin_host.h>

#if YUP_AUDIO_PLUGIN_HOST_ENABLE_LV2

using namespace yup;

class LV2FormatTests : public ::testing::Test
{
protected:
    void SetUp() override
    {
        format = std::make_unique<LV2Format>();
    }

    void TearDown() override
    {
        format.reset();
    }

    std::unique_ptr<LV2Format> format;
};

TEST_F (LV2FormatTests, ReturnsCorrectFormatType)
{
    EXPECT_EQ (AudioPluginFormatType::lv2, format->getFormatType());
}

TEST_F (LV2FormatTests, ReturnsCorrectFormatName)
{
    EXPECT_EQ ("LV2", format->getFormatName());
}

TEST_F (LV2FormatTests, ReturnsLV2BundleExtension)
{
    const auto extensions = format->getFileExtensions();
    EXPECT_FALSE (extensions.isEmpty());
    EXPECT_TRUE (extensions.contains (".lv2"));
}

TEST_F (LV2FormatTests, ReturnsNonEmptyDefaultSearchPaths)
{
    const auto paths = format->getDefaultSearchPaths();
    EXPECT_GT (paths.getNumPaths(), 0);
}

TEST_F (LV2FormatTests, FailsOnInvalidPath)
{
    auto result = format->scanFile (File { "/invalid/nonexistent/path" });

    EXPECT_FALSE (result.wasOk());
}

TEST_F (LV2FormatTests, FailsOnNonDirectory)
{
    auto tempDir = File::getSpecialLocation (File::SpecialLocationType::tempDirectory);
    auto tempFile = tempDir.getChildFile ("lv2_test_file.txt");
    tempFile.create();

    auto result = format->scanFile (tempFile);
    EXPECT_FALSE (result.wasOk());

    tempFile.deleteFile();
}

TEST_F (LV2FormatTests, FailsLoadUnknownPlugin)
{
    AudioPluginDescription desc;
    desc.formatType = AudioPluginFormatType::lv2;
    desc.identifier = "http://example.com/nonexistent";
    desc.fileOrBundlePath = "/nonexistent/test.lv2";

    AudioPluginHostContext ctx;
    ctx.sampleRate = 44100.0;
    ctx.maxBlockSize = 512;

    auto result = format->loadPlugin (desc, ctx);
    EXPECT_FALSE (result.wasOk());
}

#ifdef YUP_LV2_TEST_BUNDLE
TEST_F (LV2FormatTests, LoadsByBundleRendersAndRestoresStateAfterReprepare)
{
    const auto scan = format->scanFile (File { YUP_LV2_TEST_BUNDLE });
    ASSERT_TRUE (scan.wasOk());
    const auto descriptions = scan.getValue();
    ASSERT_EQ (1u, descriptions.size());
    EXPECT_EQ (1, descriptions.front().numInputChannels);
    EXPECT_EQ (1, descriptions.front().numOutputChannels);

    auto loaded = LV2Format().loadPlugin (descriptions.front(), {});
    ASSERT_TRUE (loaded.wasOk());
    auto instance = std::move (loaded).getValue();
    instance->prepareToPlay (AudioSpec (44100.0f, 512));
    AudioBuffer<float> audio (1, 64);
    MidiBuffer midi;
    ParameterChangeBuffer changes;
    AudioProcessContext<float> context { audio, midi, changes };
    audio.clear();
    audio.setSample (0, 0, 0.25f);
    instance->processBlock (context);
    EXPECT_FLOAT_EQ (0.5f, audio.getSample (0, 0));

    MemoryBlock state;
    ASSERT_TRUE (instance->saveStateIntoMemory (state).wasOk());
    instance->prepareToPlay (AudioSpec (48000.0f, 1024));
    EXPECT_EQ (1024, instance->getSamplesPerBlock());
    ASSERT_EQ (1u, instance->getParameters().size());
    instance->getParameters()[0]->setValue (3.0f);
    instance->processBlock (context);
    EXPECT_FLOAT_EQ (2.5f, audio.getSample (0, 0));
    ASSERT_TRUE (instance->loadStateFromMemory (state).wasOk());
    EXPECT_FLOAT_EQ (2.0f, instance->getParameters()[0]->getValue());
    instance->suspendProcessing (true);
    instance->processBlock (context);
    EXPECT_FLOAT_EQ (0.0f, audio.getSample (0, 0));
    instance->suspendProcessing (false);
    instance->processBlock (context);
    EXPECT_FLOAT_EQ (1.0f, audio.getSample (0, 0));

    instance->releaseResources();
    instance->processBlock (context);
    EXPECT_FLOAT_EQ (0.0f, audio.getSample (0, 0));
}
#endif

#endif // YUP_AUDIO_PLUGIN_HOST_ENABLE_LV2
