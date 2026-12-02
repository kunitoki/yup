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

namespace yup
{

//==============================================================================
/**
    The message box of the operating system: a title, a message, an icon and a standard set of
    buttons.

    The box is asynchronous: show() returns at once and the callback is called on the message
    thread with the id of the button that was chosen, using the ids of DialogWindow. The box
    itself is modal the way the system makes it, to its window or to the application.

    What the systems can't show is left out or replaced:

    - Buttons of your own, text fields and components are not available: use DialogWindow.
    - IconType::success is shown as IconType::info. iOS, Android and the web show no icon.
    - On the web a box has two buttons at most: ButtonSet::yesNoCancel is shown as OK and Cancel.

    A shown box is kept alive until it is answered, so the pointer returned by create() can be
    dropped.

    @code
    NativeMessageBox::create (NativeMessageBox::Options()
                                  .withTitle ("Quit")
                                  .withMessage ("Save the changes before quitting?")
                                  .withIcon (DialogWindow::IconType::question)
                                  .withButtons (DialogWindow::ButtonSet::yesNoCancel))
        ->show ([] (int buttonId)
    {
        if (buttonId == DialogWindow::okButtonId)
            saveAndQuit();
        else if (buttonId == DialogWindow::noButtonId)
            quit();
    });
    @endcode

    @see DialogWindow

    @tags{GUI}
*/
class YUP_API NativeMessageBox : public ReferenceCountedObject
{
public:
    //==============================================================================
    /** Convenience typedef for a reference-counted pointer to a NativeMessageBox. */
    using Ptr = ReferenceCountedObjectPtr<NativeMessageBox>;

    /** Called when the box is answered.

        @param buttonId DialogWindow::okButtonId for OK and Yes, DialogWindow::noButtonId for No,
                        DialogWindow::cancelButtonId for Cancel and for a box that was closed or
                        could not be shown.
    */
    using Callback = std::function<void (int buttonId)>;

    //==============================================================================
    /** What a box shows. */
    struct Options
    {
        /** Sets the title of the box. */
        Options& withTitle (const String& text);

        /** Sets the message of the box. */
        Options& withMessage (const String& text);

        /** Sets the icon of the box, where the system has one. */
        Options& withIcon (DialogWindow::IconType type);

        /** Sets the buttons of the box. The default is DialogWindow::ButtonSet::ok. */
        Options& withButtons (DialogWindow::ButtonSet set);

        String title;
        String message;
        DialogWindow::IconType iconType = DialogWindow::IconType::info;
        DialogWindow::ButtonSet buttonSet = DialogWindow::ButtonSet::ok;
    };

    //==============================================================================
    /** Destructor. */
    ~NativeMessageBox();

    //==============================================================================
    /** Creates a message box, which is shown with show().

        @param options What the box shows.

        @return A pointer to the box.
    */
    [[nodiscard]] static Ptr create (const Options& options);

    /** Returns the options the box was created with. */
    [[nodiscard]] const Options& getOptions() const noexcept { return options; }

    /** Shows the box and returns at once.

        It can be called from any thread: the box is shown from the message thread.

        @param callback Called once, on the message thread, when the box is answered.
    */
    void show (Callback callback = nullptr);

private:
    NativeMessageBox (const Options& options);

    // Shows the box of the platform, which calls the callback once it is answered, from any thread
    void showPlatformDialog (Callback callback);

    Options options;

    YUP_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (NativeMessageBox)
};

} // namespace yup
