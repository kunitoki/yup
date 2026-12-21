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

namespace
{

//==============================================================================
bool isMessageBoxToolAvailable (const String& tool)
{
    ChildProcess process;

    return process.start (StringArray { tool, "--version" }, ChildProcess::wantStdOut | ChildProcess::wantStdErr)
        && process.waitForProcessToFinish (5000)
        && process.getExitCode() == 0;
}

// Runs a tool until it is answered, and returns its exit code with what it wrote
int runMessageBoxTool (const StringArray& arguments, String& output)
{
    ChildProcess process;

    if (! process.start (arguments, ChildProcess::wantStdOut))
        return -1;

    output = process.readAllProcessOutput().trim();
    process.waitForProcessToFinish (-1);

    return static_cast<int> (process.getExitCode());
}

int showZenityMessageBox (const NativeMessageBox::Options& options)
{
    StringArray arguments { "zenity", "--no-markup", "--title=" + options.title, "--text=" + options.message };
    String output;

    const auto buttons = DialogWindow::getStandardButtons (options.buttonSet);

    if (buttons.size() == 1)
    {
        if (options.iconType == DialogWindow::IconType::error)
            arguments.add ("--error");
        else if (options.iconType == DialogWindow::IconType::warning)
            arguments.add ("--warning");
        else
            arguments.add ("--info");

        return runMessageBoxTool (arguments, output) == 0 ? buttons.front().buttonId : DialogWindow::cancelButtonId;
    }

    // The last button is the one closing the window answers as, and a button between the two is an extra one,
    // which answers by writing its text
    arguments.add ("--question");
    arguments.add ("--ok-label=" + buttons.front().text);
    arguments.add ("--cancel-label=" + buttons.back().text);

    if (buttons.size() > 2)
        arguments.add ("--extra-button=" + buttons[1].text);

    if (runMessageBoxTool (arguments, output) == 0)
        return buttons.front().buttonId;

    return buttons.size() > 2 && output == buttons[1].text ? buttons[1].buttonId : buttons.back().buttonId;
}

int showKDialogMessageBox (const NativeMessageBox::Options& options)
{
    StringArray arguments { "kdialog", "--title", options.title };
    String output;

    const auto buttons = DialogWindow::getStandardButtons (options.buttonSet);

    if (buttons.size() == 1)
    {
        if (options.iconType == DialogWindow::IconType::error)
            arguments.add ("--error");
        else if (options.iconType == DialogWindow::IconType::warning)
            arguments.add ("--sorry");
        else
            arguments.add ("--msgbox");

        arguments.add (options.message);

        return runMessageBoxTool (arguments, output) == 0 ? buttons.front().buttonId : DialogWindow::cancelButtonId;
    }

    arguments.add (buttons.size() > 2 ? "--yesnocancel" : "--yesno");
    arguments.add (options.message);
    arguments.add ("--yes-label");
    arguments.add (buttons[0].text);
    arguments.add ("--no-label");
    arguments.add (buttons[1].text);

    if (buttons.size() > 2)
    {
        arguments.add ("--cancel-label");
        arguments.add (buttons[2].text);
    }

    // The exit code is the index of the button, and closing the window answers as the last one does
    const auto exitCode = runMessageBoxTool (arguments, output);

    return isPositiveAndBelow (exitCode, static_cast<int> (buttons.size())) ? buttons[static_cast<size_t> (exitCode)].buttonId
                                                                            : buttons.back().buttonId;
}

} // namespace

//==============================================================================
void NativeMessageBox::showPlatformDialog (Callback callback)
{
    // The tools block until they are answered, so they are given a thread
    const bool launched = Thread::launch ([options = options, callback]
    {
        if (isMessageBoxToolAvailable ("zenity"))
            callback (showZenityMessageBox (options));
        else if (isMessageBoxToolAvailable ("kdialog"))
            callback (showKDialogMessageBox (options));
        else
            callback (DialogWindow::cancelButtonId);
    });

    if (! launched)
        callback (DialogWindow::cancelButtonId);
}

} // namespace yup
