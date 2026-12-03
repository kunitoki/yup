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

#include <yup_gui_dialogs/yup_gui_dialogs.h>
#include <yup_gui_theme/yup_gui_theme.h>

#include <gtest/gtest.h>

using namespace yup;

namespace yup
{
extern std::unique_ptr<yup::GraphicsContext> yup_constructHeadlessGraphicsContext (yup::GpuDevice::Options, yup::GpuDevice::Ptr);
} // namespace yup

class DialogWindowTests : public ::testing::Test
{
protected:
    struct Answer
    {
        int numCalls = 0;
        int buttonId = -1;
        StringArray values;
    };

    void SetUp() override
    {
        oldTheme = ApplicationTheme::getGlobalTheme();
        ApplicationTheme::setGlobalTheme (createThemeVersion1());

        parent = std::make_unique<Component> ("dialogParent");
        parent->setBounds (0.0f, 0.0f, 800.0f, 600.0f);
    }

    void TearDown() override
    {
        parent.reset();

        ApplicationTheme::setGlobalTheme (oldTheme);
        oldTheme = nullptr;
    }

    DialogWindow::Callback record()
    {
        return [this] (int buttonId, const StringArray& values)
        {
            ++answer.numCalls;
            answer.buttonId = buttonId;
            answer.values = values;
        };
    }

    template <class ComponentType>
    static std::vector<ComponentType*> childrenOfType (const DialogWindow& dialog)
    {
        std::vector<ComponentType*> result;

        for (int index = 0; index < dialog.getNumChildComponents(); ++index)
        {
            if (auto* child = dynamic_cast<ComponentType*> (dialog.getChildComponent (index)))
                result.push_back (child);
        }

        return result;
    }

    ApplicationTheme::Ptr oldTheme;
    std::unique_ptr<Component> parent;
    Answer answer;
};

//==============================================================================
// Options

TEST_F (DialogWindowTests, StandardSetsHaveTheirButtons)
{
    const auto ok = DialogWindow::getStandardButtons (DialogWindow::ButtonSet::ok);
    ASSERT_EQ (1u, ok.size());
    EXPECT_EQ (DialogWindow::okButtonId, ok[0].buttonId);

    const auto okCancel = DialogWindow::getStandardButtons (DialogWindow::ButtonSet::okCancel);
    ASSERT_EQ (2u, okCancel.size());
    EXPECT_EQ (DialogWindow::okButtonId, okCancel[0].buttonId);
    EXPECT_EQ (DialogWindow::cancelButtonId, okCancel[1].buttonId);

    const auto yesNo = DialogWindow::getStandardButtons (DialogWindow::ButtonSet::yesNo);
    ASSERT_EQ (2u, yesNo.size());
    EXPECT_EQ (DialogWindow::okButtonId, yesNo[0].buttonId);
    EXPECT_EQ (DialogWindow::noButtonId, yesNo[1].buttonId);

    const auto yesNoCancel = DialogWindow::getStandardButtons (DialogWindow::ButtonSet::yesNoCancel);
    ASSERT_EQ (3u, yesNoCancel.size());
    EXPECT_EQ (DialogWindow::okButtonId, yesNoCancel[0].buttonId);
    EXPECT_EQ (DialogWindow::noButtonId, yesNoCancel[1].buttonId);
    EXPECT_EQ (DialogWindow::cancelButtonId, yesNoCancel[2].buttonId);
}

TEST_F (DialogWindowTests, CustomButtonsReplaceTheStandardSet)
{
    DialogWindow::Options options;
    options.withButtons (DialogWindow::ButtonSet::yesNoCancel);
    EXPECT_EQ (3u, options.getButtons().size());

    options.withButton ("Replace", 7).withButton ("Keep both", 8);

    const auto buttons = options.getButtons();
    ASSERT_EQ (2u, buttons.size());
    EXPECT_EQ (String ("Replace"), buttons[0].text);
    EXPECT_EQ (7, buttons[0].buttonId);
    EXPECT_EQ (String ("Keep both"), buttons[1].text);
    EXPECT_EQ (8, buttons[1].buttonId);
}

//==============================================================================
// Showing

TEST_F (DialogWindowTests, ShowsInsideItsParentCoveringItWithThePanelInTheMiddle)
{
    auto dialog = DialogWindow::showAlert ("Saved", "The preset was saved.", DialogWindow::IconType::success, parent.get(), record());

    EXPECT_TRUE (dialog->isBeingShown());
    EXPECT_TRUE (dialog->isVisible());
    EXPECT_FALSE (dialog->isOnDesktop());
    EXPECT_EQ (parent.get(), dialog->getParentComponent());
    EXPECT_TRUE (dialog->getBounds() == parent->getLocalBounds());

    const auto panel = dialog->getPanelBounds();
    EXPECT_FALSE (panel.isEmpty());
    EXPECT_TRUE (dialog->getLocalBounds().contains (panel));
    EXPECT_NEAR (400.0f, panel.getCenterX(), 0.5f);
    EXPECT_NEAR (300.0f, panel.getCenterY(), 0.5f);

    EXPECT_TRUE (panel.contains (dialog->getIconBounds()));
    EXPECT_TRUE (panel.contains (dialog->getTitleBounds()));
    EXPECT_TRUE (panel.contains (dialog->getMessageBounds()));

    // The dialog follows its parent
    parent->setSize (600.0f, 400.0f);

    EXPECT_TRUE (dialog->getBounds() == parent->getLocalBounds());
    EXPECT_NEAR (300.0f, dialog->getPanelBounds().getCenterX(), 0.5f);
    EXPECT_NEAR (200.0f, dialog->getPanelBounds().getCenterY(), 0.5f);

    dialog->dismiss();
}

TEST_F (DialogWindowTests, ShowsWhereThePopupsOfTheComponentItOpensFromGo)
{
    Component panel ("panel");
    panel.setBounds (100.0f, 100.0f, 500.0f, 400.0f);
    parent->addAndMakeVisible (panel);

    Component opener ("opener");
    opener.setBounds (20.0f, 20.0f, 120.0f, 30.0f);
    panel.addAndMakeVisible (opener);

    // The top level component holds it, as it holds the menus
    auto dialog = DialogWindow::showAlert ("Title", "Message", DialogWindow::IconType::info, &opener);
    EXPECT_EQ (parent.get(), dialog->getParentComponent());
    EXPECT_TRUE (dialog->getBounds() == parent->getLocalBounds());
    dialog->dismiss();

    // A popup container keeps the dialogs opened inside it, and the ones opened from itself
    panel.setPopupContainer (true);

    dialog = DialogWindow::showAlert ("Title", "Message", DialogWindow::IconType::info, &opener);
    EXPECT_EQ (&panel, dialog->getParentComponent());
    EXPECT_TRUE (dialog->getBounds() == panel.getLocalBounds());
    dialog->dismiss();

    dialog = DialogWindow::showAlert ("Title", "Message", DialogWindow::IconType::info, &panel);
    EXPECT_EQ (&panel, dialog->getParentComponent());
    dialog->dismiss();
}

TEST_F (DialogWindowTests, DeletingTheComponentItOpensFromClosesTheDialogWithoutAnswering)
{
    auto opener = std::make_unique<Component> ("opener");
    parent->addAndMakeVisible (*opener);

    auto dialog = DialogWindow::showAlert ("Title", "Message", DialogWindow::IconType::info, opener.get(), record());
    EXPECT_EQ (parent.get(), dialog->getParentComponent());

    opener.reset();

    EXPECT_EQ (0, answer.numCalls);
    EXPECT_FALSE (dialog->isBeingShown());
    EXPECT_EQ (nullptr, dialog->getParentComponent());
    EXPECT_EQ (0, parent->getNumChildComponents());
}

TEST_F (DialogWindowTests, APositionOutsideTheParentIsBroughtBackInside)
{
    auto dialog = DialogWindow::create (DialogWindow::Options()
                                            .withParentComponent (parent.get())
                                            .withTitle ("Title")
                                            .withPosition ({ 5000, 5000 }));
    dialog->show();

    const auto panel = dialog->getPanelBounds();
    EXPECT_FALSE (panel.isEmpty());
    EXPECT_GE (panel.getX(), 0.0f);
    EXPECT_GE (panel.getY(), 0.0f);
    EXPECT_FLOAT_EQ (800.0f, panel.getRight());
    EXPECT_FLOAT_EQ (600.0f, panel.getBottom());

    dialog->dismiss();
}

TEST_F (DialogWindowTests, ShowsAsAWindowWithoutAParent)
{
    auto dialog = DialogWindow::create (DialogWindow::Options()
                                            .withTitle ("Title")
                                            .withMessage ("Message")
                                            .withDecoration (false));
    dialog->show (record());

    EXPECT_TRUE (dialog->isBeingShown());
    EXPECT_TRUE (dialog->isOnDesktop());
    EXPECT_EQ (nullptr, dialog->getParentComponent());
    EXPECT_FALSE (dialog->getPanelBounds().isEmpty());

    // Without the frame of the system the window has room for the shadow around the panel
    EXPECT_TRUE (dialog->getLocalBounds().contains (dialog->getPanelBounds()));
    EXPECT_GT (dialog->getPanelBounds().getX(), 0.0f);
    EXPECT_GT (dialog->getPanelBounds().getY(), 0.0f);
    EXPECT_FLOAT_EQ (dialog->getLocalBounds().getCenterX(), dialog->getPanelBounds().getCenterX());

    dialog->userTriedToCloseWindow();

    EXPECT_FALSE (dialog->isBeingShown());
    EXPECT_FALSE (dialog->isVisible());
    EXPECT_EQ (1, answer.numCalls);
    EXPECT_EQ (DialogWindow::cancelButtonId, answer.buttonId);

#if YUP_MODAL_LOOPS_PERMITTED
    // The window goes once the event that answered has unwound
    MessageManager::getInstance()->runDispatchLoopUntil (20);
    EXPECT_FALSE (dialog->isOnDesktop());
#endif
}

//==============================================================================
// Answering

TEST_F (DialogWindowTests, StaysInFrontOfWhatItsParentAddsWhileItIsShown)
{
    auto dialog = DialogWindow::showAlert ("Title", "Message", DialogWindow::IconType::info, parent.get(), record());

    Component late ("late");
    parent->addAndMakeVisible (late);
    late.toFront (false);

    EXPECT_GT (parent->getIndexOfChildComponent (dialog.get()), parent->getIndexOfChildComponent (&late));

    dialog->dismiss();
}

TEST_F (DialogWindowTests, EachStandardButtonReportsItsIdOnce)
{
    const auto expected = DialogWindow::getStandardButtons (DialogWindow::ButtonSet::yesNoCancel);

    for (size_t index = 0; index < expected.size(); ++index)
    {
        answer = {};

        auto dialog = DialogWindow::showQuestion ("Quit", "Save the changes?", DialogWindow::ButtonSet::yesNoCancel, parent.get(), record());

        const auto buttons = childrenOfType<TextButton> (*dialog);
        ASSERT_EQ (expected.size(), buttons.size());
        EXPECT_EQ (expected[index].text, buttons[index]->getButtonText());
        EXPECT_TRUE (dialog->getPanelBounds().contains (buttons[index]->getBounds()));

        buttons[index]->onClick();

        EXPECT_EQ (1, answer.numCalls);
        EXPECT_EQ (expected[index].buttonId, answer.buttonId);
        EXPECT_FALSE (dialog->isBeingShown());
        EXPECT_FALSE (dialog->isVisible());
        EXPECT_EQ (nullptr, dialog->getParentComponent());
        EXPECT_EQ (0, parent->getNumChildComponents());

        // An answered dialog has nothing left to report
        dialog->dismiss();
        EXPECT_EQ (1, answer.numCalls);
    }
}

TEST_F (DialogWindowTests, CustomButtonsReportTheirIds)
{
    auto dialog = DialogWindow::create (DialogWindow::Options()
                                            .withParentComponent (parent.get())
                                            .withTitle ("File exists")
                                            .withButton ("Replace", 7)
                                            .withButton ("Keep both", 8));
    dialog->show (record());

    const auto buttons = childrenOfType<TextButton> (*dialog);
    ASSERT_EQ (2u, buttons.size());

    buttons[1]->onClick();

    EXPECT_EQ (1, answer.numCalls);
    EXPECT_EQ (8, answer.buttonId);
}

TEST_F (DialogWindowTests, TheFirstButtonTakesTheDefaultButtonColors)
{
    auto dialog = DialogWindow::showQuestion ("Quit", "Save the changes?", DialogWindow::ButtonSet::okCancel, parent.get());

    const auto buttons = childrenOfType<TextButton> (*dialog);
    ASSERT_EQ (2u, buttons.size());

    const auto fill = ApplicationTheme::findComponentColor (*dialog, DialogWindow::Style::defaultButtonColorId);
    ASSERT_TRUE (fill.has_value());

    EXPECT_TRUE (buttons[0]->findColor (TextButton::Style::backgroundColorId) == fill);
    EXPECT_TRUE (buttons[0]->findColor (TextButton::Style::textColorId) == ApplicationTheme::findComponentColor (*dialog, DialogWindow::Style::defaultButtonTextColorId));
    EXPECT_FALSE (buttons[1]->findColor (TextButton::Style::backgroundColorId) == fill);

    // The panel is not of the color of the buttons and the tracks it holds
    EXPECT_FALSE (ApplicationTheme::findComponentColor (*dialog, DialogWindow::Style::backgroundColorId)
                  == ApplicationTheme::findComponentColor (*buttons[1], TextButton::Style::backgroundColorId));

    dialog->dismiss();
}

TEST_F (DialogWindowTests, DismissReportsCancelOnlyWhileShown)
{
    auto dialog = DialogWindow::create (DialogWindow::Options().withParentComponent (parent.get()).withTitle ("Title"));

    dialog->dismiss();
    EXPECT_EQ (0, answer.numCalls);

    dialog->show (record());
    dialog->dismiss();

    EXPECT_EQ (1, answer.numCalls);
    EXPECT_EQ (DialogWindow::cancelButtonId, answer.buttonId);
    EXPECT_FALSE (dialog->isBeingShown());
}

TEST_F (DialogWindowTests, ReturnChoosesTheFirstButtonAndEscapeCancels)
{
    auto dialog = DialogWindow::showQuestion ("Delete", "This cannot be undone.", DialogWindow::ButtonSet::yesNo, parent.get(), record());

    EXPECT_FALSE (dialog->keyDown (KeyPress (KeyPress::textAKey), {}));
    EXPECT_TRUE (dialog->isBeingShown());

    EXPECT_TRUE (dialog->keyDown (KeyPress (KeyPress::enterKey), {}));
    EXPECT_EQ (1, answer.numCalls);
    EXPECT_EQ (DialogWindow::okButtonId, answer.buttonId);

    answer = {};
    dialog->show (record());

    EXPECT_TRUE (dialog->keyDown (KeyPress (KeyPress::escapeKey), {}));
    EXPECT_EQ (1, answer.numCalls);
    EXPECT_EQ (DialogWindow::cancelButtonId, answer.buttonId);
}

TEST_F (DialogWindowTests, DeletingTheParentClosesTheDialogWithoutAnswering)
{
    auto dialog = DialogWindow::showAlert ("Title", "Message", DialogWindow::IconType::info, parent.get(), record());

    parent.reset();

    // What the callback refers to may be gone with the parent
    EXPECT_EQ (0, answer.numCalls);
    EXPECT_FALSE (dialog->isBeingShown());
    EXPECT_FALSE (dialog->isVisible());
    EXPECT_EQ (nullptr, dialog->getParentComponent());
}

//==============================================================================
// Text inputs

TEST_F (DialogWindowTests, TextInputAsksForAName)
{
    auto dialog = DialogWindow::showTextInput ("New preset", "Choose a name for the preset.", "Name", "Untitled", parent.get(), record());

    const auto labels = childrenOfType<Label> (*dialog);
    ASSERT_EQ (1u, labels.size());
    EXPECT_EQ (String ("Name"), labels[0]->getText());

    const auto editors = childrenOfType<TextEditor> (*dialog);
    ASSERT_EQ (1u, editors.size());
    EXPECT_EQ (String ("Untitled"), editors[0]->getText());
    EXPECT_EQ (String ("Untitled"), dialog->getInputText());
    EXPECT_TRUE (dialog->getPanelBounds().contains (editors[0]->getBounds()));
    EXPECT_LE (labels[0]->getBounds().getBottom(), editors[0]->getBounds().getY());

    editors[0]->setText ("Warm pad");

    const auto buttons = childrenOfType<TextButton> (*dialog);
    ASSERT_EQ (2u, buttons.size());
    buttons[0]->onClick();

    EXPECT_EQ (1, answer.numCalls);
    EXPECT_EQ (DialogWindow::okButtonId, answer.buttonId);
    ASSERT_EQ (1, answer.values.size());
    EXPECT_EQ (String ("Warm pad"), answer.values[0]);
}

TEST_F (DialogWindowTests, CancelingATextInputReportsCancel)
{
    auto dialog = DialogWindow::showTextInput ("New preset", "Choose a name for the preset.", "Name", "Untitled", parent.get(), record());

    const auto buttons = childrenOfType<TextButton> (*dialog);
    ASSERT_EQ (2u, buttons.size());
    buttons[1]->onClick();

    EXPECT_EQ (1, answer.numCalls);
    EXPECT_EQ (DialogWindow::cancelButtonId, answer.buttonId);
}

TEST_F (DialogWindowTests, SeveralTextInputsReportTheirTextInOrder)
{
    auto dialog = DialogWindow::create (DialogWindow::Options()
                                            .withParentComponent (parent.get())
                                            .withTitle ("Sign in")
                                            .withTextInput ("User", "ada")
                                            .withTextInput ({}, "lovelace")
                                            .withButtons (DialogWindow::ButtonSet::okCancel));
    dialog->show (record());

    // A field without a caption has no label
    EXPECT_EQ (1u, childrenOfType<Label> (*dialog).size());

    const auto editors = childrenOfType<TextEditor> (*dialog);
    ASSERT_EQ (2u, editors.size());
    EXPECT_LE (editors[0]->getBounds().getBottom(), editors[1]->getBounds().getY());

    EXPECT_EQ (String ("ada"), dialog->getInputText (0));
    EXPECT_EQ (String ("lovelace"), dialog->getInputText (1));
    EXPECT_TRUE (dialog->getInputText (2).isEmpty());

    dialog->keyDown (KeyPress (KeyPress::enterKey), {});

    ASSERT_EQ (2, answer.values.size());
    EXPECT_EQ (String ("ada"), answer.values[0]);
    EXPECT_EQ (String ("lovelace"), answer.values[1]);
}

//==============================================================================
// Custom components

TEST_F (DialogWindowTests, CustomComponentsAreStackedBetweenTheMessageAndTheButtons)
{
    auto dialog = DialogWindow::create (DialogWindow::Options()
                                            .withParentComponent (parent.get())
                                            .withTitle ("Export")
                                            .withMessage ("Choose the format.")
                                            .withButtons (DialogWindow::ButtonSet::okCancel));

    auto first = std::make_unique<Component> ("first");
    first->setSize (200.0f, 40.0f);
    auto* firstComponent = first.get();

    auto second = std::make_unique<Component> ("second");
    second->setSize (460.0f, 60.0f);
    auto* secondComponent = second.get();

    dialog->addCustomComponent (std::move (first));
    dialog->addCustomComponent (std::move (second));

    ASSERT_EQ (2, dialog->getNumCustomComponents());
    EXPECT_EQ (firstComponent, dialog->getCustomComponent (0));
    EXPECT_EQ (secondComponent, dialog->getCustomComponent (1));
    EXPECT_EQ (nullptr, dialog->getCustomComponent (2));

    dialog->show();

    const auto panel = dialog->getPanelBounds();
    const auto firstBounds = firstComponent->getBounds();
    const auto secondBounds = secondComponent->getBounds();
    const auto buttons = childrenOfType<TextButton> (*dialog);
    ASSERT_EQ (2u, buttons.size());

    EXPECT_EQ (dialog.get(), firstComponent->getParentComponent());
    EXPECT_TRUE (firstComponent->isVisible());
    EXPECT_TRUE (panel.contains (firstBounds));
    EXPECT_TRUE (panel.contains (secondBounds));

    // They keep their height, take the width of the dialog, and the widest one widens it
    EXPECT_FLOAT_EQ (40.0f, firstBounds.getHeight());
    EXPECT_FLOAT_EQ (60.0f, secondBounds.getHeight());
    EXPECT_FLOAT_EQ (460.0f, secondBounds.getWidth());
    EXPECT_FLOAT_EQ (secondBounds.getWidth(), firstBounds.getWidth());
    EXPECT_GT (panel.getWidth(), 460.0f);

    EXPECT_LE (dialog->getMessageBounds().getBottom(), firstBounds.getY());
    EXPECT_LE (firstBounds.getBottom(), secondBounds.getY());
    EXPECT_LE (secondBounds.getBottom(), buttons[0]->getBounds().getY());

    dialog->dismiss();
}

//==============================================================================
// Painting

TEST_F (DialogWindowTests, IsPaintedByTheTheme)
{
    auto context = yup_constructHeadlessGraphicsContext ({}, {});
    auto renderer = context->makeRenderer (800, 600);
    Graphics g (*context, *renderer);

    EXPECT_NE (nullptr, ApplicationTheme::findComponentStyle (*DialogWindow::create ({})).get());

    for (const auto icon : { DialogWindow::IconType::noIcon, DialogWindow::IconType::info, DialogWindow::IconType::warning, DialogWindow::IconType::error, DialogWindow::IconType::question, DialogWindow::IconType::success })
    {
        auto dialog = DialogWindow::showAlert ("Title", "A message long enough to wrap onto a second line of the dialog, and then some more of it.", icon, parent.get());

        EXPECT_EQ (icon == DialogWindow::IconType::noIcon, dialog->getIconBounds().isEmpty());
        EXPECT_GT (dialog->getPanelBounds().getHeight(), 0.0f);

        dialog->paint (g);
        dialog->dismiss();
    }
}
