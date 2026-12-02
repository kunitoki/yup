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
void NativeMessageBox::showPlatformDialog (Callback callback)
{
    UINT flags = MB_SETFOREGROUND;

    switch (options.buttonSet)
    {
        case DialogWindow::ButtonSet::ok:
            flags |= MB_OK;
            break;

        case DialogWindow::ButtonSet::okCancel:
            flags |= MB_OKCANCEL;
            break;

        case DialogWindow::ButtonSet::yesNo:
            flags |= MB_YESNO;
            break;

        case DialogWindow::ButtonSet::yesNoCancel:
            flags |= MB_YESNOCANCEL;
            break;
    }

    switch (options.iconType)
    {
        case DialogWindow::IconType::info:
        case DialogWindow::IconType::success:
            flags |= MB_ICONINFORMATION;
            break;

        case DialogWindow::IconType::warning:
            flags |= MB_ICONWARNING;
            break;

        case DialogWindow::IconType::error:
            flags |= MB_ICONERROR;
            break;

        case DialogWindow::IconType::question:
            flags |= MB_ICONQUESTION;
            break;

        case DialogWindow::IconType::noIcon:
            break;
    }

    // The box blocks the thread showing it, so it is given one: the window that was active owns it, and waits for it
    const bool launched = Thread::launch ([owner = GetActiveWindow(), flags, title = options.title, message = options.message, callback]
    {
        const int result = MessageBoxW (owner, message.toWideCharPointer(), title.toWideCharPointer(), flags);

        if (result == IDOK || result == IDYES)
            callback (DialogWindow::okButtonId);
        else if (result == IDNO)
            callback (DialogWindow::noButtonId);
        else
            callback (DialogWindow::cancelButtonId);
    });

    if (! launched)
        callback (DialogWindow::cancelButtonId);
}

} // namespace yup
