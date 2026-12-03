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
    NSAlert* alert = [[NSAlert alloc] init];

    [alert setMessageText:[NSString stringWithUTF8String:options.title.toUTF8()]];
    [alert setInformativeText:[NSString stringWithUTF8String:options.message.toUTF8()]];

    if (options.iconType == DialogWindow::IconType::error)
        [alert setAlertStyle:NSAlertStyleCritical];
    else if (options.iconType == DialogWindow::IconType::warning)
        [alert setAlertStyle:NSAlertStyleWarning];
    else
        [alert setAlertStyle:NSAlertStyleInformational];

    const auto buttons = DialogWindow::getStandardButtons (options.buttonSet);

    for (const auto& button : buttons)
        [alert addButtonWithTitle:[NSString stringWithUTF8String:button.text.toUTF8()]];

    // The buttons answer in the order they were added, counting from NSAlertFirstButtonReturn
    void (^completion) (NSModalResponse) = ^(NSModalResponse response) {
      const auto index = static_cast<size_t> (response - NSAlertFirstButtonReturn);

      callback (index < buttons.size() ? buttons[index].buttonId : DialogWindow::cancelButtonId);
    };

    if (NSWindow* window = [NSApp keyWindow])
        [alert beginSheetModalForWindow:window completionHandler:completion];
    else
        completion ([alert runModal]);
}

} // namespace yup
