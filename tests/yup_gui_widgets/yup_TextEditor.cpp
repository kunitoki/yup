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

#include <gtest/gtest.h>

#include <yup_gui_widgets/yup_gui_widgets.h>

#include "../mocks/yup_gui.h"

using namespace yup;

namespace
{
constexpr auto kSingleText = "Hello World";
constexpr auto kMultilineText = "Line 1\nLine 2\nLine 3";

File getTextEditorTestFontFile()
{
    return File (__FILE__)
        .getParentDirectory()
        .getParentDirectory()
        .getChildFile ("data")
        .getChildFile ("fonts")
        .getChildFile ("Linefont-VariableFont_wdth,wght.ttf");
}
} // namespace

class TextEditorTests : public ::testing::Test
{
protected:
    void SetUp() override
    {
        oldTheme = ApplicationTheme::getGlobalTheme();

        theme = new ApplicationTheme();

        auto result = Font::loadFontFromFile (getTextEditorTestFontFile());
        ASSERT_TRUE (result.wasOk());

        theme->setDefaultFont (result.getValue());
        ApplicationTheme::setGlobalTheme (theme);

        editor = std::make_unique<TextEditor> ("testEditor");
    }

    void TearDown() override
    {
        editor.reset();
        ApplicationTheme::setGlobalTheme (oldTheme.get());
        theme = nullptr;
        oldTheme = nullptr;
    }

    ApplicationTheme::Ptr theme;
    ApplicationTheme::Ptr oldTheme;
    std::unique_ptr<TextEditor> editor;
};

TEST_F (TextEditorTests, ConstructorInitializesCorrectly)
{
    EXPECT_TRUE (editor->getText().isEmpty());
    EXPECT_EQ (0, editor->getCaretPosition());
    EXPECT_FALSE (editor->hasSelection());
    EXPECT_FALSE (editor->isMultiLine());
    EXPECT_FALSE (editor->isReadOnly());
}

TEST_F (TextEditorTests, LetsWhatIsBehindItsRoundedBoxShow)
{
    EXPECT_FALSE (editor->isOpaque());
}

TEST_F (TextEditorTests, SetTextUpdatesContent)
{
    editor->setText (kSingleText);
    EXPECT_EQ (String (kSingleText), editor->getText());
    EXPECT_EQ (0, editor->getCaretPosition());
}

TEST_F (TextEditorTests, SetTextStripsCarriageReturns)
{
    editor->setText ("Hello\r\nWorld\r");

    EXPECT_EQ (String ("Hello\nWorld"), editor->getText());
}

TEST_F (TextEditorTests, CaretPositionHandling)
{
    editor->setText (kSingleText);

    editor->setCaretPosition (5);
    EXPECT_EQ (5, editor->getCaretPosition());

    // Test bounds checking
    editor->setCaretPosition (-1);
    EXPECT_EQ (0, editor->getCaretPosition());

    editor->setCaretPosition (1000);
    EXPECT_EQ (editor->getText().length(), editor->getCaretPosition());
}

TEST_F (TextEditorTests, SelectionHandling)
{
    editor->setText (kSingleText);

    // Test setting selection
    editor->setSelection (Range<int> (2, 7));
    EXPECT_TRUE (editor->hasSelection());
    EXPECT_EQ (String ("llo W"), editor->getSelectedText());

    // Test select all
    editor->selectAll();
    EXPECT_EQ (String (kSingleText), editor->getSelectedText());

    // Test clearing selection
    editor->setCaretPosition (3);
    EXPECT_FALSE (editor->hasSelection());
}

TEST_F (TextEditorTests, DeclaresItsTextItsSelectionAndItsCaretAsPartsPaintedWhereItLaidThemOut)
{
    editor->setBounds (0.0f, 0.0f, 200.0f, 30.0f);
    editor->setText (kSingleText);

    const auto& info = editor->getTypeInfo();

    for (const auto* name : { "selection", "text", "caret" })
    {
        const auto* part = info.findPart (Identifier (name));

        ASSERT_NE (part, nullptr) << name;
        EXPECT_FALSE (part->isPlaceable) << name;
    }

    // The parts are where the editor puts them, which it tells as properties too
    EXPECT_EQ (info.findPart (Identifier ("text"))->getArea (*editor), editor->getTextBounds());
    EXPECT_EQ (info.findPart (Identifier ("selection"))->getArea (*editor), editor->getTextBounds());
    EXPECT_EQ (info.findPart (Identifier ("caret"))->getArea (*editor), editor->getCaretBounds());

    EXPECT_EQ (VariantConverter<Rectangle<float>>::fromVar (editor->getProperty (Identifier ("textBounds"))), editor->getTextBounds());
    EXPECT_EQ (VariantConverter<Rectangle<float>>::fromVar (editor->getProperty (Identifier ("caretBounds"))), editor->getCaretBounds());

    EXPECT_FALSE (static_cast<bool> (editor->getProperty (Identifier ("hasSelection"))));
    editor->selectAll();
    EXPECT_TRUE (static_cast<bool> (editor->getProperty (Identifier ("hasSelection"))));

    // The caret only shows in an editor that has the keyboard focus
    EXPECT_FALSE (static_cast<bool> (editor->getProperty (Identifier ("caretVisible"))));

    auto context = GraphicsContext::createContext (GpuPlatform::Headless, {});
    auto renderer = context->makeRenderer (200, 30);
    Graphics g (*context, *renderer);

    // The theme paints them, where the editor laid them out wherever they are asked to go
    std::map<String, Rectangle<float>> painted;

    for (const auto* name : { "selection", "text", "caret" })
    {
        theme->setComponentPart<TextEditor> (Identifier (name), [&painted, name] (Graphics&, const ApplicationTheme&, const TextEditor&, const Rectangle<float>& area)
        {
            painted[name] = area;
        });

        EXPECT_TRUE (editor->paintPart (g, Identifier (name), { 1.0f, 2.0f, 3.0f, 4.0f })) << name;
    }

    EXPECT_EQ (painted["selection"], editor->getTextBounds());
    EXPECT_EQ (painted["text"], editor->getTextBounds());
    EXPECT_EQ (painted["caret"], editor->getCaretBounds());
    EXPECT_FALSE (editor->paintPart (g, Identifier ("icon")));
}

TEST_F (TextEditorTests, TextInsertion)
{
    editor->setText ("Hello");
    editor->setCaretPosition (5);
    editor->insertText (" World");

    EXPECT_EQ (String ("Hello World"), editor->getText());
    EXPECT_EQ (11, editor->getCaretPosition());
}

TEST_F (TextEditorTests, InsertTextNormalizesNewlinesInSingleLineMode)
{
    editor->setText ("Hello");
    editor->setCaretPosition (5);

    editor->insertText ("\r\nWorld");

    EXPECT_EQ (String ("Hello World"), editor->getText());
    EXPECT_EQ (11, editor->getCaretPosition());
}

TEST_F (TextEditorTests, InsertTextReplacesSelectionWithSingleNotification)
{
    editor->setText ("Hello brave world", dontSendNotification);
    editor->setSelection (Range<int> (6, 11));

    int callCount = 0;
    editor->onTextChange = [&callCount]
    {
        ++callCount;
    };

    editor->insertText ("small", sendNotification);

    EXPECT_EQ (String ("Hello small world"), editor->getText());
    EXPECT_EQ (11, editor->getCaretPosition());
    EXPECT_FALSE (editor->hasSelection());
    EXPECT_EQ (1, callCount);
}

TEST_F (TextEditorTests, InsertTextReplacingSelectionHonorsDontSendNotification)
{
    editor->setText ("abcdef", dontSendNotification);
    editor->setSelection (Range<int> (1, 5));

    int callCount = 0;
    editor->onTextChange = [&callCount]
    {
        ++callCount;
    };

    editor->insertText ("X", dontSendNotification);

    EXPECT_EQ (String ("aXf"), editor->getText());
    EXPECT_EQ (2, editor->getCaretPosition());
    EXPECT_FALSE (editor->hasSelection());
    EXPECT_EQ (0, callCount);
}

TEST_F (TextEditorTests, TextDeletion)
{
    editor->setText (kSingleText);
    editor->setSelection (Range<int> (6, 11)); // Select "World"
    editor->deleteSelectedText();

    EXPECT_EQ (String ("Hello "), editor->getText());
    EXPECT_EQ (6, editor->getCaretPosition());
    EXPECT_FALSE (editor->hasSelection());
}

TEST_F (TextEditorTests, MultiLineMode)
{
    editor->setMultiLine (true);
    EXPECT_TRUE (editor->isMultiLine());

    editor->setText (kMultilineText);
    EXPECT_EQ (String (kMultilineText), editor->getText());
}

TEST_F (TextEditorTests, StyledTextWrapModeFollowsMultiLineMode)
{
    editor->setBounds (0.0f, 0.0f, 200.0f, 100.0f);
    editor->setText ("A long enough line to exercise styled text setup");

    editor->getCaretBounds();
    EXPECT_EQ (StyledText::noWrap, editor->getStyledText().getWrap());

    editor->setMultiLine (true);
    editor->moveCaretDown();
    EXPECT_EQ (StyledText::wrap, editor->getStyledText().getWrap());
}

TEST_F (TextEditorTests, JustificationPlacesTextThatFits)
{
    editor->setBounds (0.0f, 0.0f, 200.0f, 30.0f);
    editor->setText ("Hi");
    editor->setCaretPosition (0);

    EXPECT_TRUE (editor->getJustification() == Justification::left);
    EXPECT_FLOAT_EQ (0.0f, editor->getScrollOffset().getX());
    const auto leftX = editor->getCaretBounds().getX();

    editor->setJustification (Justification::horizontalCenter);
    const auto centeredX = editor->getCaretBounds().getX();
    EXPECT_GT (centeredX, leftX);

    editor->setJustification (Justification::right);
    EXPECT_GT (editor->getCaretBounds().getX(), centeredX);

    editor->setJustification (Justification::horizontalCenter);
    editor->setText ({});
    EXPECT_NEAR (editor->getTextBounds().getCenterX(), editor->getCaretBounds().getX(), 1.0f);
}

TEST_F (TextEditorTests, JustificationIgnoredForTextWiderThanEditor)
{
    editor->setBounds (0.0f, 0.0f, 40.0f, 30.0f);
    editor->setJustification (Justification::horizontalCenter);
    editor->setText ("A line much wider than the editor can show");
    editor->setCaretPosition (0);

    EXPECT_FLOAT_EQ (0.0f, editor->getScrollOffset().getX());
}

TEST_F (TextEditorTests, ReadOnlyMode)
{
    editor->setText (kSingleText);
    editor->setReadOnly (true);
    EXPECT_TRUE (editor->isReadOnly());

    // Text insertion should be ignored
    editor->insertText (" Extra");
    EXPECT_EQ (String (kSingleText), editor->getText());

    // Selection deletion should be ignored
    editor->selectAll();
    editor->deleteSelectedText();
    EXPECT_EQ (String (kSingleText), editor->getText());
}

TEST_F (TextEditorTests, ReplacingASelectionReportsOnlyTheFinalText)
{
    struct Listener : ComponentListener
    {
        void componentPropertyChanged (Component& component, const Identifier& property) override
        {
            if (property == Identifier ("text"))
                changes.add (static_cast<TextEditor&> (component).getText());
        }

        StringArray changes;
    } listener;
    editor->setText ("old");
    editor->selectAll();
    editor->addComponentListener (&listener);
    editor->textInput ("new");
    editor->removeComponentListener (&listener);
    EXPECT_EQ (listener.changes, (StringArray { "new" }));
}

TEST_F (TextEditorTests, TextChangeCanDeleteTheEditor)
{
    editor->setText ("x");
    editor->selectAll();
    editor->onTextChange = [this] { editor.reset(); };
    EXPECT_TRUE (editor->keyDown (KeyPress (KeyPress::backspaceKey), {}));
    EXPECT_EQ (editor, nullptr);
}

TEST_F (TextEditorTests, TextInputIgnoredWhenReadOnly)
{
    editor->setText ("Hello");
    editor->setCaretPosition (5);
    editor->setReadOnly (true);

    editor->textInput (" World");

    EXPECT_EQ (String ("Hello"), editor->getText());
}

TEST_F (TextEditorTests, TextInputIgnoredWhenDisabled)
{
    editor->setText ("Hello");
    editor->setCaretPosition (5);
    editor->setEnabled (false);

    editor->textInput (" World");

    EXPECT_EQ (String ("Hello"), editor->getText());
}

TEST_F (TextEditorTests, KeyDownIgnoredWhenDisabled)
{
    editor->setText ("Hello");
    editor->setCaretPosition (5);
    editor->setEnabled (false);

    editor->keyDown (KeyPress (KeyPress::backspaceKey), {});

    EXPECT_EQ (String ("Hello"), editor->getText());
    EXPECT_EQ (5, editor->getCaretPosition());
}

TEST_F (TextEditorTests, FontHandling)
{
    // Test default font
    EXPECT_FALSE (editor->getFont().has_value());

    // Test setting custom font
    Font customFont;
    editor->setFont (customFont);
    EXPECT_TRUE (editor->getFont().has_value());

    // Test resetting font
    editor->resetFont();
    EXPECT_FALSE (editor->getFont().has_value());
}

TEST (TextEditorStaticTests, ColorIdentifiersExist)
{
    // Verify that color identifiers are properly defined
    EXPECT_FALSE (TextEditor::Style::backgroundColorId.toString().isEmpty());
    EXPECT_FALSE (TextEditor::Style::textColorId.toString().isEmpty());
    EXPECT_FALSE (TextEditor::Style::caretColorId.toString().isEmpty());
    EXPECT_FALSE (TextEditor::Style::selectionColorId.toString().isEmpty());
    EXPECT_FALSE (TextEditor::Style::outlineColorId.toString().isEmpty());
    EXPECT_FALSE (TextEditor::Style::focusedOutlineColorId.toString().isEmpty());
}

TEST_F (TextEditorTests, SetTextResetsCaret)
{
    editor->setText ("Hello");
    editor->setCaretPosition (5);
    editor->setText ("New text");
    EXPECT_EQ (0, editor->getCaretPosition());
    EXPECT_FALSE (editor->hasSelection());
}

TEST_F (TextEditorTests, GetSelectionRoundTripsWithSetSelection)
{
    editor->setText (kSingleText);
    editor->setSelection (Range<int> (2, 7));
    EXPECT_EQ (String ("llo W"), editor->getSelectedText());

    auto saved = editor->getSelection();
    editor->setCaretPosition (0);
    editor->setSelection (saved);

    EXPECT_EQ (String ("llo W"), editor->getSelectedText());
    EXPECT_EQ (2, editor->getSelection().getStart());
    EXPECT_EQ (7, editor->getSelection().getEnd());
}

TEST_F (TextEditorTests, InsertTextNotificationCallback)
{
    editor->setText ("Hello");
    editor->setCaretPosition (5);

    int callCount = 0;
    editor->onTextChange = [&callCount]
    {
        ++callCount;
    };

    editor->insertText (" World", sendNotification);
    EXPECT_EQ (1, callCount);

    editor->insertText ("!", dontSendNotification);
    EXPECT_EQ (1, callCount);
}

TEST_F (TextEditorTests, DeleteSelectedTextNotificationCallback)
{
    editor->setText (kSingleText, dontSendNotification);
    editor->selectAll();

    int callCount = 0;
    editor->onTextChange = [&callCount]
    {
        ++callCount;
    };

    editor->deleteSelectedText (sendNotification);
    EXPECT_EQ (1, callCount);

    editor->setText (kSingleText, dontSendNotification);
    editor->selectAll();

    editor->deleteSelectedText (dontSendNotification);
    EXPECT_EQ (1, callCount);
}

TEST_F (TextEditorTests, MoveCaretLeftRight)
{
    editor->setText (kSingleText);
    editor->setCaretPosition (5);

    editor->moveCaretLeft();
    EXPECT_EQ (4, editor->getCaretPosition());
    EXPECT_FALSE (editor->hasSelection());

    editor->moveCaretRight();
    EXPECT_EQ (5, editor->getCaretPosition());

    editor->moveCaretLeft (true);
    EXPECT_EQ (4, editor->getCaretPosition());
    EXPECT_TRUE (editor->hasSelection());
    EXPECT_EQ (String ("o"), editor->getSelectedText());
}

TEST_F (TextEditorTests, MoveCaretToLineBoundariesInMultilineText)
{
    editor->setMultiLine (true);
    editor->setText ("abc\ndefg\nhi");
    editor->setCaretPosition (6);

    editor->moveCaretToStartOfLine();
    EXPECT_EQ (4, editor->getCaretPosition());
    EXPECT_FALSE (editor->hasSelection());

    editor->setCaretPosition (6);
    editor->moveCaretToEndOfLine (true);
    EXPECT_EQ (8, editor->getCaretPosition());
    EXPECT_TRUE (editor->hasSelection());
    EXPECT_EQ (String ("fg"), editor->getSelectedText());
}

TEST_F (TextEditorTests, ControlArrowKeysMoveAcrossWords)
{
    editor->setText ("Hello, brave world");
    editor->setCaretPosition (7);

    editor->keyDown (KeyPress (KeyPress::rightKey, KeyModifiers (KeyModifiers::controlMask)), {});
    EXPECT_EQ (12, editor->getCaretPosition());
    EXPECT_FALSE (editor->hasSelection());

    editor->keyDown (KeyPress (KeyPress::leftKey, KeyModifiers (KeyModifiers::controlMask | KeyModifiers::shiftMask)), {});
    EXPECT_EQ (7, editor->getCaretPosition());
    EXPECT_TRUE (editor->hasSelection());
    EXPECT_EQ (String ("brave"), editor->getSelectedText());
}

/* TODO: moveCaretToWordEnd/moveCaretToWordStart is private
TEST_F (TextEditorTests, WordNavigation)
{
    editor->setText ("Hello World");
    editor->setCaretPosition (6);

    editor->moveCaretToWordEnd();
    EXPECT_EQ (11, editor->getCaretPosition());

    editor->moveCaretToWordStart();
    EXPECT_EQ (6, editor->getCaretPosition());

    editor->moveCaretToWordStart (true);
    EXPECT_TRUE (editor->hasSelection());
}
*/

TEST_F (TextEditorTests, BackspaceDeleteBehavior)
{
    editor->setText ("Hello");
    editor->setCaretPosition (5);

    editor->keyDown (KeyPress (KeyPress::backspaceKey), {});
    EXPECT_EQ (String ("Hell"), editor->getText());
    EXPECT_EQ (4, editor->getCaretPosition());

    editor->setCaretPosition (0);
    editor->keyDown (KeyPress (KeyPress::deleteKey), {});
    EXPECT_EQ (String ("ell"), editor->getText());
    EXPECT_EQ (0, editor->getCaretPosition());
}

TEST_F (TextEditorTests, WordDeletionBackwardForward)
{
    editor->setText ("Hello World");
    editor->setCaretPosition (11);

    editor->keyDown (KeyPress (KeyPress::backspaceKey, KeyModifiers (KeyModifiers::controlMask)), {});
    EXPECT_EQ (String ("Hello "), editor->getText());

    editor->setCaretPosition (0);
    editor->keyDown (KeyPress (KeyPress::deleteKey, KeyModifiers (KeyModifiers::controlMask)), {});
    EXPECT_EQ (String (""), editor->getText());
}

TEST_F (TextEditorTests, TabAndShiftTabLeaveFocusTraversalToTheWindow)
{
    editor->setText ("Hello");

    for (const bool multiLine : { false, true })
    {
        editor->setMultiLine (multiLine);
        editor->selectAll();
        EXPECT_FALSE (editor->keyDown (KeyPress (KeyPress::tabKey), {}));
        EXPECT_FALSE (editor->keyDown (KeyPress (KeyPress::tabKey, KeyModifiers::shiftMask), {}));
        EXPECT_EQ ("Hello", editor->getText());
        EXPECT_TRUE (editor->hasSelection());
    }
}

TEST_F (TextEditorTests, TabKeySpacesReplacesTheSelectionOnlyForPlainTabInEditableMultilineText)
{
    editor->setProperty (Identifier ("tabKeySpaces"), 4);
    editor->setText ("Hello");
    const KeyPress tab (KeyPress::tabKey);
    EXPECT_FALSE (editor->keyDown (tab, {}));

    editor->setMultiLine (true);
    editor->setReadOnly (true);
    EXPECT_FALSE (editor->keyDown (tab, {}));

    editor->setReadOnly (false);
    editor->selectAll();
    EXPECT_FALSE (editor->keyDown (KeyPress (KeyPress::tabKey, KeyModifiers::shiftMask), {}));
    EXPECT_FALSE (editor->keyDown (KeyPress (KeyPress::tabKey, KeyModifiers::controlMask), {}));
    EXPECT_EQ ("Hello", editor->getText());
    EXPECT_TRUE (editor->keyDown (tab, {}));
    EXPECT_EQ ("    ", editor->getText());
    EXPECT_EQ (4, editor->getCaretPosition());

    editor->setTabKeySpaces (0);
    EXPECT_FALSE (editor->keyDown (tab, {}));
}

TEST_F (TextEditorTests, KeyDownClaimsTypingButLeavesOtherKeysToTheComponentsAround)
{
    editor->setText ("Hello");

    EXPECT_TRUE (editor->keyDown (KeyPress ('a'), {}));
    EXPECT_TRUE (editor->keyDown (KeyPress (KeyPress::leftKey), {}));
    EXPECT_TRUE (editor->keyDown (KeyPress (KeyPress::textAKey, KeyModifiers::commandMask), {}));

    EXPECT_FALSE (editor->keyDown (KeyPress (KeyPress::escapeKey), {}));
    EXPECT_FALSE (editor->keyDown (KeyPress (KeyPress::enterKey), {}));
    EXPECT_FALSE (editor->keyDown (KeyPress (KeyPress::tabKey), {}));
    EXPECT_FALSE (editor->keyDown (KeyPress (KeyPress::textZKey, KeyModifiers::commandMask), {}));
}

TEST_F (TextEditorTests, ReturnAndEscapeAreKeptOnlyWhileTheyAreAskedFor)
{
    editor->setText ("Hello");

    int returns = 0;
    int escapes = 0;
    editor->onReturnKey = [&returns] { ++returns; };
    editor->onEscapeKey = [&escapes] { ++escapes; };

    EXPECT_TRUE (editor->keyDown (KeyPress (KeyPress::enterKey), {}));
    EXPECT_TRUE (editor->keyDown (KeyPress (KeyPress::escapeKey), {}));
    EXPECT_FALSE (editor->keyDown (KeyPress (KeyPress::tabKey), {}));
    EXPECT_EQ (returns, 1);
    EXPECT_EQ (escapes, 1);
    EXPECT_EQ (editor->getText(), "Hello");

    // Return breaks the line of a multi line editor, which Escape still leaves
    editor->setMultiLine (true);
    editor->moveCaretToEnd();
    EXPECT_TRUE (editor->keyDown (KeyPress (KeyPress::enterKey), {}));
    EXPECT_TRUE (editor->keyDown (KeyPress (KeyPress::escapeKey), {}));
    EXPECT_EQ (returns, 1);
    EXPECT_EQ (escapes, 2);
    EXPECT_EQ (editor->getText(), "Hello\n");

    // With no one asking, both go to the components around
    editor->setMultiLine (false);
    editor->onReturnKey = nullptr;
    editor->onEscapeKey = nullptr;
    EXPECT_FALSE (editor->keyDown (KeyPress (KeyPress::enterKey), {}));
    EXPECT_FALSE (editor->keyDown (KeyPress (KeyPress::escapeKey), {}));
}

TEST_F (TextEditorTests, TellsWhenItLosesTheKeyboardFocus)
{
    int losses = 0;
    editor->onFocusLost = [&losses] { ++losses; };

    editor->focusGained();
    EXPECT_EQ (losses, 0);

    editor->focusLost();
    EXPECT_EQ (losses, 1);
}

TEST_F (TextEditorTests, TabsLayOutAsSpacesWithoutChangingTheText)
{
    editor->setBounds (0.0f, 0.0f, 200.0f, 30.0f);
    editor->setText ("a b");
    editor->setCaretPosition (2);
    const auto afterSpace = editor->getCaretBounds();
    ASSERT_FALSE (afterSpace.isEmpty());

    editor->setText ("a\tb");
    editor->setCaretPosition (2);
    EXPECT_EQ (afterSpace, editor->getCaretBounds());
    EXPECT_EQ ("a\tb", editor->getText());
}

TEST_F (TextEditorTests, MoveCaretUpDownMultiLine)
{
    editor->setMultiLine (true);
    editor->setText (kMultilineText);
    editor->setCaretPosition (0);

    editor->moveCaretToEnd();
    EXPECT_EQ (editor->getText().length(), editor->getCaretPosition());

    editor->moveCaretToStart();
    EXPECT_EQ (0, editor->getCaretPosition());
}

TEST_F (TextEditorTests, MoveCaretDownUsesWrappedVisualLines)
{
    editor->setBounds (0.0f, 0.0f, 20.0f, 200.0f);
    editor->setMultiLine (true);
    editor->setText ("abcdefghijklmnopqrstuvwxyz");
    editor->setCaretPosition (0);

    const auto firstLineCaretBounds = editor->getCaretBounds();
    ASSERT_FALSE (firstLineCaretBounds.isEmpty());

    editor->moveCaretDown();

    const auto secondLineCaretBounds = editor->getCaretBounds();
    ASSERT_FALSE (secondLineCaretBounds.isEmpty());

    EXPECT_GT (secondLineCaretBounds.getY(), firstLineCaretBounds.getY());
    EXPECT_GT (editor->getCaretPosition(), 0);
    EXPECT_LT (editor->getCaretPosition(), editor->getText().length());
}

TEST_F (TextEditorTests, MoveCaretUpInMultiLine)
{
    editor->setMultiLine (true);
    editor->setText ("First\nSecond");

    editor->setCaretPosition (7);
    int before = editor->getCaretPosition();
    editor->moveCaretUp();
    int after = editor->getCaretPosition();

    EXPECT_LE (after, before);
}

TEST_F (TextEditorTests, MoveCaretUpExtendingSelectionFromBelow)
{
    editor->setMultiLine (true);
    editor->setText ("First\nSecond");

    editor->setCaretPosition (7);
    editor->moveCaretUp (true);

    EXPECT_GT (editor->getCaretPosition(), 0);
}

TEST_F (TextEditorTests, FontSizeDefaultsToEmpty)
{
    EXPECT_FALSE (editor->getFontSize().has_value());
}

TEST_F (TextEditorTests, SetFontSizeUpdate)
{
    editor->setFontSize (16.0f);
    ASSERT_TRUE (editor->getFontSize().has_value());
    EXPECT_FLOAT_EQ (16.0f, editor->getFontSize().value());
}

TEST_F (TextEditorTests, ResetFontSizeClearsValue)
{
    editor->setFontSize (16.0f);
    ASSERT_TRUE (editor->getFontSize().has_value());

    editor->resetFontSize();
    EXPECT_FALSE (editor->getFontSize().has_value());
}

TEST_F (TextEditorTests, GetTextBoundsReturnsNonEmpty)
{
    editor->setText ("Hello World");
    editor->setBounds (0, 0, 200, 50);

    const auto bounds = editor->getTextBounds();
    EXPECT_FALSE (bounds.isEmpty());
}

TEST_F (TextEditorTests, GetScrollOffsetDefaultIsZero)
{
    const auto scroll = editor->getScrollOffset();
    EXPECT_FLOAT_EQ (0.0f, scroll.getX());
    EXPECT_FLOAT_EQ (0.0f, scroll.getY());
}

TEST_F (TextEditorTests, GetSelectedTextAreasOnEmptySelection)
{
    editor->setText ("Hello World");
    editor->setCaretPosition (5);

    const auto areas = editor->getSelectedTextAreas();
    EXPECT_TRUE (areas.empty());
}

TEST_F (TextEditorTests, GetSelectedTextAreasWithSelection)
{
    editor->setText ("Hello World");
    editor->setSelection (Range<int> (0, 5));

    const auto areas = editor->getSelectedTextAreas();
    EXPECT_FALSE (areas.empty());
}

TEST_F (TextEditorTests, CopyWithoutSelectionDoesNotCrash)
{
    editor->setText ("Hello World");
    editor->setCaretPosition (5);

    EXPECT_NO_THROW (editor->copy());
}

TEST_F (TextEditorTests, CopyWithSelectionDoesNotCrash)
{
    editor->setText ("Hello World");
    editor->setSelection (Range<int> (0, 5));

    EXPECT_NO_THROW (editor->copy());
}

TEST_F (TextEditorTests, CutWithoutSelectionDoesNotCrash)
{
    editor->setText ("Hello World");
    editor->setCaretPosition (5);

    EXPECT_NO_THROW (editor->cut());
}

TEST_F (TextEditorTests, CutWithSelectionRemovesText)
{
    editor->setText ("Hello World");
    editor->setSelection (Range<int> (0, 6));

    editor->cut();

    EXPECT_EQ (String ("World"), editor->getText());
}

TEST_F (TextEditorTests, PasteDoesNotCrash)
{
    editor->setText ("Hello");
    editor->setCaretPosition (5);

    EXPECT_NO_THROW (editor->paste());
}

TEST_F (TextEditorTests, PasteReplacesSelection)
{
    editor->setText ("Hello World");
    editor->setSelection (Range<int> (6, 11));

    SystemClipboard::copyTextToClipboard ("Everyone");
    editor->paste();

    EXPECT_EQ (String ("Hello Everyone"), editor->getText());
}

TEST_F (TextEditorTests, PasteWithNoSelectionInsertsAtCaret)
{
    editor->setText ("Hello World");
    editor->setCaretPosition (6);

    SystemClipboard::copyTextToClipboard ("Beautiful ");
    editor->paste();

    EXPECT_EQ (String ("Hello Beautiful World"), editor->getText());
}

TEST_F (TextEditorTests, MoveCaretUpInSingleLineDoesNotThrow)
{
    editor->setText ("Hello World");
    editor->setCaretPosition (5);

    EXPECT_NO_THROW (editor->moveCaretUp());
}

TEST_F (TextEditorTests, CaretHasLineBoundsWhenEmpty)
{
    editor->setBounds (0.0f, 0.0f, 200.0f, 30.0f);
    editor->setText ("a");
    editor->setCaretPosition (0);
    const auto lineCaret = editor->getCaretBounds();

    editor->setText ("");
    const auto emptyCaret = editor->getCaretBounds();

    ASSERT_FALSE (lineCaret.isEmpty());
    EXPECT_FALSE (emptyCaret.isEmpty());
    EXPECT_NEAR (lineCaret.getX(), emptyCaret.getX(), 1.0f);
    EXPECT_NEAR (lineCaret.getY(), emptyCaret.getY(), 1.0f);
    EXPECT_NEAR (lineCaret.getHeight(), emptyCaret.getHeight(), 1.0f);
}

TEST_F (TextEditorTests, SingleLineTextSitsInTheVerticalMiddle)
{
    editor->setBounds (0.0f, 0.0f, 200.0f, 80.0f);
    editor->setText ("Hi");
    const auto lineCaret = editor->getCaretBounds();
    EXPECT_NEAR (40.0f, lineCaret.getCenterY(), 1.0f);

    editor->setText ("");
    EXPECT_NEAR (40.0f, editor->getCaretBounds().getCenterY(), 1.0f);

    editor->setMultiLine (true);
    EXPECT_LT (editor->getCaretBounds().getY(), lineCaret.getY());
}

TEST_F (TextEditorTests, SingleLineTextStaysCenteredInEditorShorterThanALine)
{
    editor->setBounds (0.0f, 0.0f, 200.0f, 10.0f);
    editor->setText ("Hi");

    EXPECT_NEAR (5.0f, editor->getCaretBounds().getCenterY(), 1.0f);
}

#if YUP_MODAL_LOOPS_PERMITTED
TEST_F (TextEditorTests, ABlinkOfTheCaretRepaintsTheCaretAndNotTheEditor)
{
    Component window ("window");
    auto* native = new StubComponentNative (window, ComponentNative::defaultFlags);
    yup::ComponentTestHelper<Component>::attachNative (window, native);
    window.setBounds (0.0f, 0.0f, 300.0f, 100.0f);
    window.setVisible (true);

    editor->setBounds (0.0f, 0.0f, 200.0f, 30.0f);
    editor->setText ("Hello World", dontSendNotification);
    editor->setCaretPosition (5);
    window.addAndMakeVisible (*editor);

    // The caret blinks in an editor that has the keyboard focus
    editor->focusGained();
    const auto shown = editor->isCaretVisible();
    native->repaintAreas.clearQuick();

    for (int i = 0; i < 200 && editor->isCaretVisible() == shown; ++i)
        MessageManager::getInstance()->runDispatchLoopUntil (10);

    ASSERT_NE (editor->isCaretVisible(), shown);

    const auto caret = editor->getCaretBounds();
    ASSERT_FALSE (caret.isEmpty());
    ASSERT_EQ (native->getRepaintAreas().getNumRectangles(), 1);

    const auto repainted = native->getRepaintAreas().getRectangles()[0];
    EXPECT_NEAR (repainted.getX(), caret.getX(), 0.01f);
    EXPECT_NEAR (repainted.getY(), caret.getY(), 0.01f);
    EXPECT_NEAR (repainted.getWidth(), caret.getWidth(), 0.01f);
    EXPECT_NEAR (repainted.getHeight(), caret.getHeight(), 0.01f);

    editor->focusLost();
    window.removeChildComponent (*editor);
}
#endif

/* TODO: moveCaretToWordEnd/moveCaretToWordStart is private
TEST_F (TextEditorTests, DoubleClickSelectsWord)
{
    editor->setText ("Hello World");
    editor->setCaretPosition (6);

    editor->moveCaretToWordEnd();
    int wordEnd = editor->getCaretPosition();

    editor->setCaretPosition (6);
    editor->moveCaretToWordStart();
    int wordStart = editor->getCaretPosition();

    editor->setSelection (Range<int> (wordStart, wordEnd));
    EXPECT_EQ (String ("World"), editor->getSelectedText());
}
*/
