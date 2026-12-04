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
// The browser has an alert with one button and a confirmation with two
// clang-format off

EM_JS (int, yupNativeMessageBoxShow, (const char* text, int canCancel), {
    var message = UTF8ToString (text);

    if (canCancel === 0)
    {
        alert (message);
        return 1;
    }

    return confirm (message) ? 1 : 0;
});

// clang-format on

//==============================================================================
void NativeMessageBox::showPlatformDialog (Callback callback)
{
    const auto buttons = DialogWindow::getStandardButtons (options.buttonSet);
    const auto text = options.title.isNotEmpty() && options.message.isNotEmpty() ? options.title + "\n\n" + options.message
                                                                                 : options.title + options.message;

    const bool confirmed = yupNativeMessageBoxShow (text.toRawUTF8(), buttons.size() > 1 ? 1 : 0) != 0;

    // Cancel answers as the last button does: No of a Yes and No, Cancel of the others
    callback (confirmed ? buttons.front().buttonId : buttons.back().buttonId);
}

} // namespace yup
