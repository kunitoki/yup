/*
  ==============================================================================

   This file is part of the YUP library.
   Copyright (c) 2025 - kunitoki@gmail.com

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

#include <yup_gui_widgets/yup_gui_widgets.h>

#include <gtest/gtest.h>

using namespace yup;

namespace
{
const String kTestText = "Hello, World!";
const String kEmptyText = "";
const String kLongText = "This is a very long label text that might span multiple lines";
constexpr float kTestStrokeWidth = 1.5f;
constexpr float kZeroStroke = 0.0f;
} // namespace

class LabelTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        label = std::make_unique<Label> ("testLabel");
        label->setBounds (0, 0, 200, 50);
    }

    std::unique_ptr<Label> label;
};

TEST_F (LabelTest, ConstructorInitializesCorrectly)
{
    EXPECT_TRUE (label->getText().isEmpty());
    EXPECT_EQ (String ("testLabel"), label->getComponentID());
    EXPECT_EQ (kZeroStroke, label->getStrokeWidth());
    EXPECT_FALSE (label->getFont().has_value());
}

TEST_F (LabelTest, TextGetterAndSetter)
{
    EXPECT_TRUE (label->getText().isEmpty());

    label->setText (kTestText, dontSendNotification);
    EXPECT_EQ (kTestText, label->getText());

    label->setText (kEmptyText, dontSendNotification);
    EXPECT_TRUE (label->getText().isEmpty());
}

TEST_F (LabelTest, TextWithSpecialCharacters)
{
    const String specialText = "Special\nText\t&<>";
    label->setText (specialText, dontSendNotification);
    EXPECT_EQ (specialText, label->getText());
}

TEST_F (LabelTest, TextWithUnicode)
{
    const String unicodeText = L"Üñíçødé Téxt 🚀";
    label->setText (unicodeText, dontSendNotification);
    EXPECT_EQ (unicodeText, label->getText());
}

TEST_F (LabelTest, LongText)
{
    label->setText (kLongText, dontSendNotification);
    EXPECT_EQ (kLongText, label->getText());
}

TEST_F (LabelTest, VeryLongText)
{
    String veryLongText;
    for (int i = 0; i < 1000; ++i)
        veryLongText += "A";

    label->setText (veryLongText, dontSendNotification);
    EXPECT_EQ (veryLongText, label->getText());
}

TEST_F (LabelTest, EmptyStringHandling)
{
    label->setText (kTestText, dontSendNotification);
    EXPECT_EQ (kTestText, label->getText());

    label->setText (String(), dontSendNotification);
    EXPECT_TRUE (label->getText().isEmpty());

    label->setText ("", dontSendNotification);
    EXPECT_TRUE (label->getText().isEmpty());
}

TEST_F (LabelTest, MultipleTextChanges)
{
    const StringArray testTexts = { "First", "Second", "Third", "Fourth" };

    for (const auto& text : testTexts)
    {
        label->setText (text, dontSendNotification);
        EXPECT_EQ (text, label->getText());
    }
}

TEST_F (LabelTest, TextWithWhitespace)
{
    const String whitespaceText = "  Text with spaces  ";
    label->setText (whitespaceText, dontSendNotification);
    EXPECT_EQ (whitespaceText, label->getText());

    const String tabText = "\tTabbed\tText\t";
    label->setText (tabText, dontSendNotification);
    EXPECT_EQ (tabText, label->getText());

    const String newlineText = "Multi\nLine\nText";
    label->setText (newlineText, dontSendNotification);
    EXPECT_EQ (newlineText, label->getText());
}

TEST_F (LabelTest, FontGetterAndSetter)
{
    EXPECT_FALSE (label->getFont().has_value());

    // Create a test font
    Font testFont;
    label->setFont (testFont);

    auto retrievedFont = label->getFont();
    EXPECT_TRUE (retrievedFont.has_value());
}

TEST_F (LabelTest, FontReset)
{
    // Set a custom font
    Font testFont;
    label->setFont (testFont);
    EXPECT_TRUE (label->getFont().has_value());

    // Reset to theme font
    label->resetFont();
    EXPECT_FALSE (label->getFont().has_value());
}

TEST_F (LabelTest, FontDifferingOnlyInHeightReplacesTheFont)
{
    // Font equality ignores the height, which must not stop a label from resizing its text
    label->setFont (Font().withHeight (10.0f));
    label->setFont (Font().withHeight (20.0f));

    ASSERT_TRUE (label->getFont().has_value());
    EXPECT_EQ (20.0f, label->getFont()->getHeight());
}

TEST_F (LabelTest, StrokeWidthGetterAndSetter)
{
    EXPECT_EQ (kZeroStroke, label->getStrokeWidth());

    label->setStrokeWidth (kTestStrokeWidth);
    EXPECT_EQ (kTestStrokeWidth, label->getStrokeWidth());

    label->setStrokeWidth (kZeroStroke);
    EXPECT_EQ (kZeroStroke, label->getStrokeWidth());
}

TEST_F (LabelTest, NegativeStrokeWidth)
{
    label->setStrokeWidth (-1.0f);
    EXPECT_EQ (-1.0f, label->getStrokeWidth());
}

TEST_F (LabelTest, LargeStrokeWidth)
{
    const float largeStroke = 100.0f;
    label->setStrokeWidth (largeStroke);
    EXPECT_EQ (largeStroke, label->getStrokeWidth());
}

TEST_F (LabelTest, VerySmallStrokeWidth)
{
    const float smallStroke = 0.001f;
    label->setStrokeWidth (smallStroke);
    EXPECT_EQ (smallStroke, label->getStrokeWidth());
}

TEST_F (LabelTest, TextIndependentOfStroke)
{
    label->setText (kTestText, dontSendNotification);
    label->setStrokeWidth (kTestStrokeWidth);

    EXPECT_EQ (kTestText, label->getText());
    EXPECT_EQ (kTestStrokeWidth, label->getStrokeWidth());

    label->setText ("New Text", dontSendNotification);
    EXPECT_EQ (kTestStrokeWidth, label->getStrokeWidth());

    label->setStrokeWidth (2.0f);
    EXPECT_EQ (String ("New Text"), label->getText());
}

TEST_F (LabelTest, FontIndependentOfText)
{
    Font testFont;
    label->setFont (testFont);
    label->setText (kTestText, dontSendNotification);

    EXPECT_TRUE (label->getFont().has_value());
    EXPECT_EQ (kTestText, label->getText());

    label->setText ("New Text", dontSendNotification);
    EXPECT_TRUE (label->getFont().has_value());

    label->resetFont();
    EXPECT_EQ (String ("New Text"), label->getText());
}

TEST_F (LabelTest, StrokeIndependentOfFont)
{
    Font testFont;
    label->setFont (testFont);
    label->setStrokeWidth (kTestStrokeWidth);

    EXPECT_TRUE (label->getFont().has_value());
    EXPECT_EQ (kTestStrokeWidth, label->getStrokeWidth());

    label->resetFont();
    EXPECT_EQ (kTestStrokeWidth, label->getStrokeWidth());

    label->setFont (testFont);
    EXPECT_EQ (kTestStrokeWidth, label->getStrokeWidth());
}

TEST_F (LabelTest, ComponentIdIsSet)
{
    auto newLabel = std::make_unique<Label> ("uniqueLabelId");
    EXPECT_EQ (String ("uniqueLabelId"), newLabel->getComponentID());
}

TEST_F (LabelTest, BoundsAndSizeWork)
{
    Rectangle<int> bounds (10, 20, 150, 30);
    label->setBounds (bounds);

    EXPECT_EQ (bounds.to<float>(), label->getBounds());
    EXPECT_EQ (150, label->getWidth());
    EXPECT_EQ (30, label->getHeight());
}

TEST_F (LabelTest, TextChangeWithNotification)
{
    // Test that setText with sendNotification doesn't crash
    label->setText (kTestText, sendNotification);
    EXPECT_EQ (kTestText, label->getText());

    label->setText ("New Text", sendNotification);
    EXPECT_EQ (String ("New Text"), label->getText());
}

TEST_F (LabelTest, TextPersistenceAfterBoundsChange)
{
    label->setText (kTestText, dontSendNotification);
    EXPECT_EQ (kTestText, label->getText());

    label->setBounds (50, 50, 300, 100);
    EXPECT_EQ (kTestText, label->getText());
}

TEST_F (LabelTest, StrokePersistenceAfterBoundsChange)
{
    label->setStrokeWidth (kTestStrokeWidth);
    EXPECT_EQ (kTestStrokeWidth, label->getStrokeWidth());

    label->setBounds (50, 50, 300, 100);
    EXPECT_EQ (kTestStrokeWidth, label->getStrokeWidth());
}

TEST_F (LabelTest, FontPersistenceAfterBoundsChange)
{
    Font testFont;
    label->setFont (testFont);
    EXPECT_TRUE (label->getFont().has_value());

    label->setBounds (50, 50, 300, 100);
    EXPECT_TRUE (label->getFont().has_value());
}

TEST_F (LabelTest, LabelWithZeroSize)
{
    label->setBounds (0, 0, 0, 0);
    label->setText (kTestText, dontSendNotification);

    EXPECT_EQ (kTestText, label->getText());
    EXPECT_EQ (0, label->getWidth());
    EXPECT_EQ (0, label->getHeight());
}

TEST_F (LabelTest, LabelWithVerySmallSize)
{
    label->setBounds (0, 0, 1, 1);
    label->setText (kTestText, dontSendNotification);

    EXPECT_EQ (kTestText, label->getText());
    EXPECT_EQ (1, label->getWidth());
    EXPECT_EQ (1, label->getHeight());
}

TEST_F (LabelTest, MultiplePropertyChanges)
{
    Font testFont;

    for (int i = 0; i < 5; ++i)
    {
        String text = "Text " + String (i);
        float stroke = static_cast<float> (i) * 0.5f;

        label->setText (text, dontSendNotification);
        label->setStrokeWidth (stroke);

        if (i % 2 == 0)
            label->setFont (testFont);
        else
            label->resetFont();

        EXPECT_EQ (text, label->getText());
        EXPECT_EQ (stroke, label->getStrokeWidth());
        EXPECT_EQ (i % 2 == 0, label->getFont().has_value());
    }
}

TEST_F (LabelTest, TextWithNumbers)
{
    const String numericText = "Label 123";
    label->setText (numericText, dontSendNotification);
    EXPECT_EQ (numericText, label->getText());

    const String numbersOnly = "12345";
    label->setText (numbersOnly, dontSendNotification);
    EXPECT_EQ (numbersOnly, label->getText());
}

TEST_F (LabelTest, JustificationCanBeSetAndGet)
{
    label->setJustification (Justification::center);
    EXPECT_EQ (Justification::center, label->getJustification());

    label->setJustification (Justification::topLeft);
    EXPECT_EQ (Justification::topLeft, label->getJustification());

    label->setJustification (Justification::bottomRight);
    EXPECT_EQ (Justification::bottomRight, label->getJustification());
}

TEST_F (LabelTest, SetJustificationDoesNotAffectOtherProperties)
{
    const String text = "Test Text";
    label->setText (text);
    const float stroke = 1.5f;
    label->setStrokeWidth (stroke);

    label->setJustification (Justification::topLeft);

    EXPECT_EQ (text, label->getText());
    EXPECT_EQ (stroke, label->getStrokeWidth());
}

TEST_F (LabelTest, NotifiesPropertyListenersWhenTheTextChanges)
{
    struct TextListener : ComponentListener
    {
        void componentPropertyChanged (Component&, const Identifier& name) override
        {
            if (name == Identifier ("text"))
                ++changes;
        }

        int changes = 0;
    };

    TextListener listener;
    label->addComponentListener (&listener);

    label->setText (kTestText, sendNotification);
    label->setText (kTestText, sendNotification);
    label->setText (kLongText, dontSendNotification);
    EXPECT_EQ (listener.changes, 2);

    label->removeComponentListener (&listener);
}

TEST_F (LabelTest, SetsTheJustificationByName)
{
    EXPECT_EQ (label->getProperty (Identifier ("justification")).toString(), "left");

    label->setProperty (Identifier ("justification"), "centerRight");
    EXPECT_EQ (label->getJustification(), Justification::centerRight);
    EXPECT_EQ (label->getProperty (Identifier ("justification")).toString(), "centerRight");

    label->setProperty (Identifier ("justification"), "sideways");
    EXPECT_EQ (label->getJustification(), Justification::centerRight);
}

TEST_F (LabelTest, PaintSkipsReshapingOnColorChangeAndInvalidatesOnFontOrJustificationChange)
{
    auto context = GraphicsContext::createContext (GpuPlatform::Headless, {});
    auto renderer = context->makeRenderer (200, 50);
    Graphics g (*context, *renderer);

    auto fontResult = Font::loadFontFromFile (
#if YUP_EMSCRIPTEN
        File ("/")
#else
        File (__FILE__).getParentDirectory().getParentDirectory()
#endif
            .getChildFile ("data")
            .getChildFile ("fonts")
            .getChildFile ("Linefont-VariableFont_wdth,wght.ttf"));
    ASSERT_TRUE (fontResult.wasOk());

    const auto baseFont = fontResult.getValue().withHeight (14.0f);
    label->setFont (baseFont);
    label->setText ("SynthKnob", dontSendNotification);
    label->paint (g);

    const auto initialBounds = label->getStyledText().getComputedTextBounds();
    EXPECT_GT (initialBounds.getWidth(), 0.0f);
    EXPECT_EQ (label->getStyledText().getHorizontalAlign(), StyledText::left);
    EXPECT_EQ (label->getStyledText().getWrap(), StyledText::noWrap);

    // Mark wrap on StyledText so we can detect whether prepareText() reshapes it.
    label->getStyledText().startUpdate().setWrap (StyledText::wrap);
    EXPECT_EQ (label->getStyledText().getWrap(), StyledText::wrap);

    // Color-only style changes skip prepareText() reshaping on paint.
    label->setColor (Label::Style::textFillColorId, Colors::cyan);
    label->paint (g);
    EXPECT_EQ (label->getStyledText().getWrap(), StyledText::wrap);

    // Justification changes invalidate and reshape StyledText on paint.
    label->setJustification (Justification::center);
    label->paint (g);
    EXPECT_EQ (label->getStyledText().getHorizontalAlign(), StyledText::center);
    EXPECT_EQ (label->getStyledText().getWrap(), StyledText::noWrap);

    // Changing font height and resetting font both update StyledText on paint.
    label->setFont (baseFont.withHeight (28.0f));
    label->paint (g);
    const auto largerBounds = label->getStyledText().getComputedTextBounds();
    EXPECT_GT (largerBounds.getHeight(), initialBounds.getHeight());

    label->resetFont();
    label->paint (g);
    EXPECT_FALSE (label->getFont().has_value());
}

TEST_F (LabelTest, TellsTheSizeOfItsTextAsTheSizeOfItsContent)
{
    const auto loaded = Font::loadFontFromFile (File (__FILE__).getParentDirectory().getParentDirectory().getChildFile ("data/fonts/Linefont-VariableFont_wdth,wght.ttf"));
    ASSERT_TRUE (loaded.wasOk()) << loaded.getErrorMessage();

    struct Parent : Component
    {
        void childLayoutChanged (Component&) override { ++numChanges; }

        int numChanges = 0;
    };

    Parent parent;
    parent.addAndMakeVisible (*label);
    parent.numChanges = 0;

    label->setFont (loaded.getValue().withHeight (14.0f));
    label->setText ("Gain");

    // Nothing is told the parent before a layout asks the size
    EXPECT_EQ (parent.numChanges, 0);

    const auto size = label->getContentSize();
    ASSERT_TRUE (size.has_value());
    EXPECT_GT (size->getWidth(), 0.0f);
    EXPECT_GT (size->getHeight(), 0.0f);

    // It does not depend on the bounds of the label
    label->setBounds (0, 0, 10, 4);
    EXPECT_EQ (label->getContentSize(), size);
    EXPECT_EQ (parent.numChanges, 0);

    // Once asked, a text or a font of another size is told the parent, which lays out again
    label->setText ("Gain of the output");
    EXPECT_EQ (parent.numChanges, 1);
    EXPECT_GT (label->getContentSize()->getWidth(), size->getWidth());
    EXPECT_FLOAT_EQ (label->getContentSize()->getHeight(), size->getHeight());

    label->setFont (loaded.getValue().withHeight (28.0f));
    EXPECT_EQ (parent.numChanges, 2);
    EXPECT_GT (label->getContentSize()->getHeight(), size->getHeight());

    // No text keeps the height of a line
    label->setText ({});
    EXPECT_EQ (parent.numChanges, 3);
    EXPECT_FLOAT_EQ (label->getContentSize()->getWidth(), 0.0f);
    EXPECT_GT (label->getContentSize()->getHeight(), size->getHeight());
}
