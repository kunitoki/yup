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
    UIViewController* presenter = findKeyWindowRootViewController();

    // Whatever is presented last is the only one that can present
    while (presenter.presentedViewController != nil)
        presenter = presenter.presentedViewController;

    if (presenter == nil)
    {
        callback (DialogWindow::cancelButtonId);
        return;
    }

    UIAlertController* alert = [UIAlertController alertControllerWithTitle:[NSString stringWithUTF8String:options.title.toUTF8()]
                                                                   message:[NSString stringWithUTF8String:options.message.toUTF8()]
                                                            preferredStyle:UIAlertControllerStyleAlert];

    for (const auto& button : DialogWindow::getStandardButtons (options.buttonSet))
    {
        const int buttonId = button.buttonId;

        [alert addAction:[UIAlertAction actionWithTitle:[NSString stringWithUTF8String:button.text.toUTF8()]
                                                  style:(buttonId == DialogWindow::cancelButtonId ? UIAlertActionStyleCancel : UIAlertActionStyleDefault)
                                                handler:^(UIAlertAction*) {
                                                  callback (buttonId);
                                                }]];
    }

    [presenter presentViewController:alert animated:YES completion:nil];
}

} // namespace yup
