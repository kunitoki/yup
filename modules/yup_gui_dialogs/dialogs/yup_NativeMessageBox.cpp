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

NativeMessageBox::Options& NativeMessageBox::Options::withTitle (const String& text)
{
    title = text;
    return *this;
}

NativeMessageBox::Options& NativeMessageBox::Options::withMessage (const String& text)
{
    message = text;
    return *this;
}

NativeMessageBox::Options& NativeMessageBox::Options::withIcon (DialogWindow::IconType type)
{
    iconType = type;
    return *this;
}

NativeMessageBox::Options& NativeMessageBox::Options::withButtons (DialogWindow::ButtonSet set)
{
    buttonSet = set;
    return *this;
}

//==============================================================================

NativeMessageBox::NativeMessageBox (const Options& options)
    : options (options)
{
}

NativeMessageBox::~NativeMessageBox() = default;

NativeMessageBox::Ptr NativeMessageBox::create (const Options& options)
{
    return new NativeMessageBox (options);
}

//==============================================================================

void NativeMessageBox::show (Callback callback)
{
    // The box lives until it is answered, and the answer comes back through the message thread
    Callback completion = [box = Ptr (this), callback = std::move (callback)] (int buttonId)
    {
        if (callback != nullptr)
            MessageManager::callAsync ([callback, buttonId]
            {
                callback (buttonId);
            });
    };

    if (MessageManager::existsAndIsCurrentThread())
    {
        showPlatformDialog (std::move (completion));
        return;
    }

    MessageManager::callAsync ([box = Ptr (this), completion = std::move (completion)]() mutable
    {
        box->showPlatformDialog (std::move (completion));
    });
}

} // namespace yup
