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

#include <yup_gui/yup_gui.h>

#include <gtest/gtest.h>

using namespace yup;

class TextSizeCacheTests : public ::testing::Test
{
protected:
    void SetUp() override
    {
        const auto loaded = Font::loadFontFromFile (File (__FILE__).getParentDirectory().getParentDirectory().getChildFile ("data/fonts/Linefont-VariableFont_wdth,wght.ttf"));
        ASSERT_TRUE (loaded.wasOk()) << loaded.getErrorMessage();

        font = loaded.getValue().withHeight (14.0f);
    }

    Font font;
    TextSizeCache cache;
};

TEST_F (TextSizeCacheTests, MeasuresALineOfTextInAFont)
{
    const auto shortText = cache.getSize ("Gain", font);
    const auto longText = cache.getSize ("Gain of the output", font);

    EXPECT_GT (shortText.getWidth(), 0.0f);
    EXPECT_GT (shortText.getHeight(), 0.0f);
    EXPECT_GT (longText.getWidth(), shortText.getWidth());
    EXPECT_FLOAT_EQ (longText.getHeight(), shortText.getHeight());

    const auto larger = cache.getSize ("Gain", font.withHeight (28.0f));
    EXPECT_GT (larger.getWidth(), shortText.getWidth());
    EXPECT_GT (larger.getHeight(), shortText.getHeight());

    // No text takes no width, and the height of a line
    const auto empty = cache.getSize ({}, font);
    EXPECT_FLOAT_EQ (empty.getWidth(), 0.0f);
    EXPECT_FLOAT_EQ (empty.getHeight(), shortText.getHeight());
}

TEST_F (TextSizeCacheTests, TellsWhenTheSizeToldIsNoLongerTheOneOfTheText)
{
    // Nothing was told yet
    EXPECT_FALSE (cache.hasSizeChanged ("Gain", font));

    const auto told = cache.getSize ("Gain", font);
    EXPECT_FALSE (cache.hasSizeChanged ("Gain", font));

    EXPECT_TRUE (cache.hasSizeChanged ("Gain of the output", font));
    EXPECT_FALSE (cache.hasSizeChanged ("Gain of the output", font));

    EXPECT_TRUE (cache.hasSizeChanged ("Gain", font.withHeight (28.0f)));
    EXPECT_TRUE (cache.hasSizeChanged ("Gain", font));
    EXPECT_EQ (cache.getSize ("Gain", font), told);
}
