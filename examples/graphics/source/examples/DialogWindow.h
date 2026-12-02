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

//==============================================================================
/**
    Demonstrates DialogWindow and NativeMessageBox.

    - Alert, Question, Text Input: what DialogWindow::showAlert(), showQuestion() and showTextInput()
      show, built from the options here so that the two toggles apply. The text input asks for a name.
    - Custom Buttons: a dialog with buttons of its own, each reporting its id.
    - Custom Components: a dialog holding a slider and a toggle, read when it is answered.
    - Native Box: the message box of the operating system.

    The dialogs open over the window of the demo, dimming it, as its popups do. With "As windows"
    on they open as windows of their own, which have no title bar with "Undecorated" on.
*/
class DialogWindowDemo : public yup::Component
{
public:
    DialogWindowDemo()
        : yup::Component ("DialogWindowDemo")
    {
        setOpaque (false);

        statusLabel.setText ("Open a dialog.");
        addAndMakeVisible (statusLabel);

        asWindows.setButtonText ("As windows");
        addAndMakeVisible (asWindows);

        undecorated.setButtonText ("Undecorated");
        addAndMakeVisible (undecorated);

        addAction ("Alert", [this]
        {
            show (makeOptions()
                      .withIcon (yup::DialogWindow::IconType::success)
                      .withTitle ("Export finished")
                      .withMessage ("The file was written to the documents folder."),
                  [this] (int buttonId, const yup::StringArray&)
            {
                report ("Alert", buttonId);
            });
        });

        addAction ("Question", [this]
        {
            show (makeOptions()
                      .withIcon (yup::DialogWindow::IconType::question)
                      .withTitle ("Close project")
                      .withMessage ("Save the changes before closing?")
                      .withButtons (yup::DialogWindow::ButtonSet::yesNoCancel),
                  [this] (int buttonId, const yup::StringArray&)
            {
                report ("Question", buttonId);
            });
        });

        addAction ("Text Input", [this]
        {
            show (makeOptions()
                      .withIcon (yup::DialogWindow::IconType::question)
                      .withTitle ("New preset")
                      .withMessage ("Choose a name for the preset.")
                      .withTextInput ("Name", "Untitled")
                      .withButtons (yup::DialogWindow::ButtonSet::okCancel),
                  [this] (int buttonId, const yup::StringArray& values)
            {
                report ("Text input", buttonId, buttonId == yup::DialogWindow::okButtonId ? "name \"" + values[0] + "\"" : yup::String());
            });
        });

        addAction ("Custom Buttons", [this]
        {
            show (makeOptions()
                      .withIcon (yup::DialogWindow::IconType::warning)
                      .withTitle ("File exists")
                      .withMessage ("A file with this name is already in the folder. Replacing it cannot be undone.")
                      .withButton ("Replace", 1)
                      .withButton ("Keep Both", 2)
                      .withButton ("Cancel", yup::DialogWindow::cancelButtonId),
                  [this] (int buttonId, const yup::StringArray&)
            {
                report ("Custom buttons", buttonId);
            });
        });

        addAction ("Custom Components", [this]
        {
            auto dialog = yup::DialogWindow::create (makeOptions()
                                                         .withTitle ("Export")
                                                         .withMessage ("Choose the quality of the exported file.")
                                                         .withButtons (yup::DialogWindow::ButtonSet::okCancel));

            auto quality = std::make_unique<yup::Slider> (yup::Slider::LinearHorizontal);
            quality->setRange (0.0, 100.0, 1.0);
            quality->setValue (80.0);
            quality->setSize (360.0f, 28.0f);

            auto normalize = std::make_unique<yup::ToggleButton>();
            normalize->setButtonText ("Normalize");
            normalize->setSize (360.0f, 28.0f);

            // The dialog owns the components and is alive while it is answered
            dialog->addCustomComponent (std::move (quality));
            dialog->addCustomComponent (std::move (normalize));

            keep (dialog);
            dialog->show ([this, dialog = dialog.get()] (int buttonId, const yup::StringArray&)
            {
                const auto* quality = static_cast<const yup::Slider*> (dialog->getCustomComponent (0));
                const auto* normalize = static_cast<const yup::ToggleButton*> (dialog->getCustomComponent (1));

                report ("Custom components", buttonId, "quality " + yup::String (static_cast<int> (quality->getValue())) + (normalize->getToggleState() ? ", normalized" : ""));
            });
        });

        addAction ("Native Box", [this]
        {
            yup::NativeMessageBox::create (yup::NativeMessageBox::Options()
                                               .withTitle ("Close project")
                                               .withMessage ("Save the changes before closing?")
                                               .withIcon (yup::DialogWindow::IconType::question)
                                               .withButtons (yup::DialogWindow::ButtonSet::yesNoCancel))
                ->show ([this, weakThis = yup::WeakReference<yup::Component> (this)] (int buttonId)
            {
                // The box of the system is not closed with the demo
                if (weakThis.get() != nullptr)
                    report ("Native box", buttonId);
            });
        });
    }

    ~DialogWindowDemo() override
    {
        keep (nullptr);
    }

    void resized() override
    {
        constexpr float margin = 8.0f;
        constexpr float rowHeight = 30.0f;
        constexpr float buttonWidth = 150.0f;

        auto area = getLocalBounds().reduced (20.0f);

        statusLabel.setBounds (area.removeFromTop (rowHeight));
        area.removeFromTop (margin);

        auto toggles = area.removeFromTop (rowHeight);
        asWindows.setBounds (toggles.removeFromLeft (buttonWidth));
        toggles.removeFromLeft (margin);
        undecorated.setBounds (toggles.removeFromLeft (buttonWidth));
        area.removeFromTop (margin);

        for (auto& action : actions)
        {
            action->setBounds (area.removeFromTop (rowHeight).removeFromLeft (buttonWidth));
            area.removeFromTop (margin);
        }
    }

private:
    void addAction (const yup::String& name, std::function<void()> action)
    {
        auto& button = actions.emplace_back (std::make_unique<yup::TextButton> (name));
        button->onClick = std::move (action);
        addAndMakeVisible (*button);
    }

    void show (const yup::DialogWindow::Options& options, yup::DialogWindow::Callback callback)
    {
        auto dialog = yup::DialogWindow::create (options);

        keep (dialog);
        dialog->show (std::move (callback));
    }

    // One dialog at a time: one shown as a window is not closed with the demo, which its callback refers to
    void keep (yup::DialogWindow::Ptr newDialog)
    {
        if (shownDialog != nullptr && shownDialog != newDialog)
            shownDialog->dismiss();

        shownDialog = std::move (newDialog);
    }

    yup::Component* getDialogParent()
    {
        return asWindows.getToggleState() ? nullptr : this;
    }

    yup::DialogWindow::Options makeOptions()
    {
        return yup::DialogWindow::Options()
            .withParentComponent (getDialogParent())
            .withDecoration (! undecorated.getToggleState());
    }

    void report (const yup::String& dialogName, int buttonId, const yup::String& details = {})
    {
        auto text = dialogName + ": ";

        if (buttonId == yup::DialogWindow::cancelButtonId)
            text << "canceled";
        else
            text << "button " << buttonId;

        if (details.isNotEmpty())
            text << ", " << details;

        statusLabel.setText (text);
    }

    yup::DialogWindow::Ptr shownDialog;
    yup::Label statusLabel;
    yup::ToggleButton asWindows;
    yup::ToggleButton undecorated;
    std::vector<std::unique_ptr<yup::TextButton>> actions;
};
