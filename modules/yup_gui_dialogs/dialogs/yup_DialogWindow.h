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
    A dialog drawn by YUP: an alert, a question, a text input, or any mix of an icon, a title,
    a message, components of your own, text fields and buttons.

    A dialog is shown in one of two ways, depending on its Options:

    - Given the component it is opened from, it is added where the popups of that component go
      (see Component::getPopupParentComponent): the top level component, or the closest popup
      container. It covers it entirely: what is behind is blurred and dimmed, clicks on it are
      swallowed, and the panel sits in the middle. It is always on top there (see
      Component::setAlwaysOnTop): what the interface adds or brings to the front meanwhile stays
      behind it.
    - Given no component, it is a window of its own on the desktop, owned by the window of the
      application that has the keyboard focus: it stays in front of it while the application is
      active, and goes behind the other applications with it. With no such window, or where a
      window can't be owned, it is in front of every window. Without the
      frame of the system (see Options::withDecoration) the window is transparent around the
      panel, which has its round corners and casts its shadow.

    A dialog never blocks: show() returns at once, and the callback is called on the message
    thread with the id of the button that was chosen and the text of the text fields. Closing
    the window, pressing Escape or calling dismiss() report cancelButtonId.

    The callback is not called for a dialog that goes away with the component it was opened
    from, or with the application: what the callback refers to is likely to be gone as well.

    A shown dialog is kept alive until it is answered, so the pointer returned by create() or
    by the show functions can be dropped.

    @code
    DialogWindow::showQuestion ("Delete preset", "This cannot be undone.", DialogWindow::ButtonSet::yesNo, this,
                                [this] (int buttonId, const StringArray&)
    {
        if (buttonId == DialogWindow::okButtonId)
            deletePreset();
    });

    // Asking for a name
    DialogWindow::showTextInput ("New preset", "Choose a name for the preset.", "Name", "Untitled", this,
                                 [this] (int buttonId, const StringArray& values)
    {
        if (buttonId == DialogWindow::okButtonId)
            savePreset (values[0]);
    });

    // A dialog with components of its own and custom buttons
    auto dialog = DialogWindow::create (DialogWindow::Options()
                                            .withParentComponent (this)
                                            .withTitle ("Export")
                                            .withButton ("Export", 1)
                                            .withButton ("Cancel", DialogWindow::cancelButtonId));

    dialog->addCustomComponent (std::make_unique<FormatSelector>());
    dialog->show ([] (int buttonId, const StringArray&) {});
    @endcode

    @see NativeMessageBox, PopupMenu

    @tags{GUI}
*/
class YUP_API DialogWindow
    : public Component
    , public ReferenceCountedObject
    , private ComponentListener
{
public:
    //==============================================================================
    /** Convenience typedef for a reference-counted pointer to a DialogWindow. */
    using Ptr = ReferenceCountedObjectPtr<DialogWindow>;

    /** Called when the dialog is answered.

        @param buttonId     The id of the button that was chosen, or cancelButtonId.
        @param inputValues  The text of each text field, in the order the fields were added.
    */
    using Callback = std::function<void (int buttonId, const StringArray& inputValues)>;

    //==============================================================================
    /** The icon shown beside the title and the message. */
    enum class IconType
    {
        noIcon,   ///< No icon.
        info,     ///< An information mark.
        warning,  ///< A warning triangle.
        error,    ///< An error mark.
        question, ///< A question mark.
        success   ///< A check mark.
    };

    /** The standard sets of buttons. */
    enum class ButtonSet
    {
        ok,         ///< OK.
        okCancel,   ///< OK and Cancel.
        yesNo,      ///< Yes and No.
        yesNoCancel ///< Yes, No and Cancel.
    };

    /** The id reported by Cancel, by closing the window, by Escape and by dismiss(). */
    static constexpr int cancelButtonId = 0;

    /** The id reported by OK and by Yes. */
    static constexpr int okButtonId = 1;

    /** The id reported by No. */
    static constexpr int noButtonId = 2;

    /** A button of a dialog: its text and the id it reports. */
    struct ButtonInfo
    {
        String text;
        int buttonId = cancelButtonId;
    };

    /** A text field of a dialog: its caption and the text it starts with. */
    struct TextInputInfo
    {
        String label;
        String initialText;
    };

    /** Returns the buttons of a standard set, from left to right.

        @param buttonSet The set.

        @return The text and the id of each button.
    */
    [[nodiscard]] static std::vector<ButtonInfo> getStandardButtons (ButtonSet buttonSet);

    //==============================================================================
    /** What a dialog shows and where. */
    struct Options
    {
        /** Sets the component the dialog is opened from.

            The dialog is added to the component the popups of this one go to, which it covers:
            the top level component, or the closest ancestor that is a popup container, is
            transformed or is manually composited (see Component::getPopupParentComponent). A
            component that is a popup container itself holds the dialog. Mark a component with
            Component::setPopupContainer() to keep the dialogs opened inside it within its bounds.

            Without a component the dialog is a window on the desktop. A dialog is closed without
            calling its callback when the component it was opened from, or the one holding it, is
            deleted.
        */
        Options& withParentComponent (Component* parent);

        /** Sets the text of the title bar of the window, for a decorated dialog on the desktop.
            Unset, the title is used. */
        Options& withWindowTitle (const String& text);

        /** Sets the heading shown inside the dialog. */
        Options& withTitle (const String& text);

        /** Sets the message shown under the heading. It wraps at the width of the dialog. */
        Options& withMessage (const String& text);

        /** Sets the icon, drawn from the icon font of the theme. */
        Options& withIcon (IconType type);

        /** Sets an image shown in place of the icon. */
        Options& withCustomIcon (Image image);

        /** Sets a drawable shown in place of the icon. */
        Options& withCustomIcon (std::shared_ptr<Drawable> drawable);

        /** Sets a standard set of buttons. The default is ButtonSet::ok. */
        Options& withButtons (ButtonSet set);

        /** Adds a button of your own. Buttons added this way replace the standard set, and are
            shown from left to right in the order they are added.

            @param text     The text of the button.
            @param buttonId The id the button reports, cancelButtonId for the one that cancels.
        */
        Options& withButton (const String& text, int buttonId);

        /** Adds a text field. The text of every field is passed to the callback.

            @param label        The caption shown above the field, or an empty string for none.
            @param initialText  The text the field starts with.
        */
        Options& withTextInput (const String& label, const String& initialText = {});

        /** Sets where the top left corner of the dialog goes instead of centering it: in the
            coordinates of the component holding the dialog, or of the screen for a window. */
        Options& withPosition (Point<int> topLeft);

        /** Sets the minimum width of the dialog. */
        Options& withMinimumWidth (int width);

        /** Sets the maximum width of the dialog, at which the message wraps. */
        Options& withMaximumWidth (int width);

        /** Sets whether a dialog on the desktop has the title bar and the frame of the system.
            It has by default. Without them the window is transparent around the panel, which has
            round corners and a shadow as inside a parent. A dialog inside a parent never has. */
        Options& withDecoration (bool shouldHaveDecoration);

        /** Returns the buttons the dialog shows: the ones added with withButton(), or else the
            ones of the standard set. */
        [[nodiscard]] std::vector<ButtonInfo> getButtons() const;

        Component* parentComponent = nullptr;
        String windowTitle;
        String title;
        String message;
        IconType iconType = IconType::noIcon;
        Image customIconImage;
        std::shared_ptr<Drawable> customIconDrawable;
        ButtonSet buttonSet = ButtonSet::ok;
        std::vector<ButtonInfo> customButtons;
        std::vector<TextInputInfo> textInputs;
        std::optional<Point<int>> position;
        std::optional<int> minWidth;
        std::optional<int> maxWidth;
        bool decorated = true;
    };

    //==============================================================================
    /** Destructor. */
    ~DialogWindow() override;

    //==============================================================================
    /** Creates a dialog, which is shown with show().

        @param options What the dialog shows and where.

        @return A pointer to the dialog.
    */
    [[nodiscard]] static Ptr create (const Options& options);

    /** Shows an alert: a title, a message, an icon and an OK button.

        @param title    The heading.
        @param message  The message.
        @param icon     The icon.
        @param parent   The component the dialog is opened from, or nullptr for a window.
        @param callback Called when the dialog is answered.

        @return The dialog, which can be dropped.
    */
    static Ptr showAlert (const String& title,
                          const String& message,
                          IconType icon = IconType::info,
                          Component* parent = nullptr,
                          Callback callback = nullptr);

    /** Shows a question: a title, a message, a question mark and a standard set of buttons.

        @param title    The heading.
        @param message  The message.
        @param buttons  The buttons.
        @param parent   The component the dialog is opened from, or nullptr for a window.
        @param callback Called when the dialog is answered.

        @return The dialog, which can be dropped.
    */
    static Ptr showQuestion (const String& title,
                             const String& message,
                             ButtonSet buttons = ButtonSet::yesNo,
                             Component* parent = nullptr,
                             Callback callback = nullptr);

    /** Shows a text input: a title, a message, one text field, OK and Cancel.

        The field has the keyboard focus with its text selected. Return answers OK and Escape
        cancels. The text is the first of the values given to the callback, whatever it is: an
        empty one is for the callback to refuse.

        @param title        The heading.
        @param message      The message.
        @param label        The caption of the field, or an empty string for none.
        @param initialText  The text the field starts with.
        @param parent       The component the dialog is opened from, or nullptr for a window.
        @param callback     Called when the dialog is answered.

        @return The dialog, which can be dropped.
    */
    static Ptr showTextInput (const String& title,
                              const String& message,
                              const String& label = {},
                              const String& initialText = {},
                              Component* parent = nullptr,
                              Callback callback = nullptr);

    //==============================================================================
    /** Returns the options the dialog was created with. */
    [[nodiscard]] const Options& getOptions() const noexcept { return options; }

    /** Adds a component of your own to the dialog, which owns it.

        The components are stacked between the message and the text fields in the order they are
        added. Each keeps the height it has when it is added and is given the width of the
        dialog, which grows up to its maximum width to fit the widest of them.

        The components live as long as the dialog, so a pointer to one can be read in the callback.

        @param component The component to add, with the size it asks for.
    */
    void addCustomComponent (std::unique_ptr<Component> component);

    /** Returns the number of components added with addCustomComponent(). */
    [[nodiscard]] int getNumCustomComponents() const noexcept;

    /** Returns one of the components added with addCustomComponent(), or nullptr. */
    [[nodiscard]] Component* getCustomComponent (int index) const;

    //==============================================================================
    /** Shows the dialog and returns at once.

        A dialog that is already shown is dismissed first.

        @param callback Called once, on the message thread, when the dialog is answered. It is
                        not called if the component the dialog was opened from is deleted or
                        the application quits before that.
    */
    void show (Callback callback = nullptr);

    /** Hides the dialog if it is shown, reporting cancelButtonId. */
    void dismiss();

    /** Returns true while the dialog is shown and not yet answered. */
    [[nodiscard]] bool isBeingShown() const noexcept { return shown; }

    /** Returns the text of a text field.

        @param index The index of the field, in the order the fields were added.

        @return The text, or an empty string if there is no such field.
    */
    [[nodiscard]] String getInputText (int index = 0) const;

    //==============================================================================
    /** Color and geometry identifiers for theming. */
    struct Style
    {
        static const Identifier backgroundColorId;  /**< The background of the panel. */
        static const Identifier borderColorId;      /**< The border of the panel. */
        static const Identifier titleTextColorId;   /**< The heading. */
        static const Identifier messageTextColorId; /**< The message. */
        static const Identifier iconColorId;        /**< The icon. */
        static const Identifier scrimColorId;       /**< What dims the parent behind the panel. */

        static const Identifier defaultButtonColorId;     /**< The first button, the one Return chooses. */
        static const Identifier defaultButtonTextColorId; /**< The text of the first button. */

        static const Identifier cornerRadiusId; /**< Corner radius of a panel with no frame of the system, 12 by default. */
        static const Identifier outlineWidthId; /**< Border width of the panel, 1 by default. */
        static const Identifier backdropBlurId; /**< Blur radius of the parent behind the panel, 8 by default, 0 for none. */
    };

    /** Returns the static type description for DialogWindow. */
    static const ComponentTypeInfo& getClassTypeInfo();

    /** @internal */
    const ComponentTypeInfo& getDefaultTypeInfo() const override { return getClassTypeInfo(); }

    //==============================================================================
    /** Returns the area of the panel: all of a dialog with the frame of the system, the middle of
        one inside a parent, and of a window without that frame, which has room for the shadow around. */
    [[nodiscard]] Rectangle<float> getPanelBounds() const noexcept { return panelBounds; }

    /** Returns the area of the icon, empty without one. */
    [[nodiscard]] Rectangle<float> getIconBounds() const noexcept { return iconBounds; }

    /** Returns the area of the heading. */
    [[nodiscard]] Rectangle<float> getTitleBounds() const noexcept { return titleBounds; }

    /** Returns the area of the message. */
    [[nodiscard]] Rectangle<float> getMessageBounds() const noexcept { return messageBounds; }

    /** Returns true if an image or a drawable is shown in place of the icon. */
    [[nodiscard]] bool hasCustomIcon() const noexcept { return customIcon != nullptr; }

    /** @internal The heading as the dialog laid it out, for whoever paints it. */
    const StyledText& getTitleStyledText() const noexcept { return titleText; }

    /** @internal The message as the dialog laid it out, for whoever paints it. */
    const StyledText& getMessageStyledText() const noexcept { return messageText; }

    //==============================================================================
    /** @internal */
    void paint (Graphics& g) override;
    /** @internal */
    void resized() override;
    /** @internal */
    void parentSizeChanged() override;
    /** @internal */
    bool keyDown (const KeyPress& key, const Point<float>& position) override;
    /** @internal */
    void userTriedToCloseWindow() override;

private:
    DialogWindow (const Options& options);

    void componentBeingDeleted (Component& component) override;

    void finish (int buttonId);
    void close();
    void updateLayout();
    Size<float> layoutPanel (float minimumWidth, float maximumWidth);
    void captureBackdrop (Component& parent);

    Options options;
    Callback resultCallback;
    Component* attachedParent = nullptr;
    Component* attachedOwner = nullptr;
    WeakReference<Component> focusToRestore;
    bool shown = false;

    StyledText titleText;
    StyledText messageText;
    Rectangle<float> panelBounds;
    Rectangle<float> iconBounds;
    Rectangle<float> titleBounds;
    Rectangle<float> messageBounds;

    GpuTexture::Ptr backdrop;
    BlurEffect backdropBlur { 0.0f };

    std::unique_ptr<ImageComponent> customIcon;
    std::vector<std::unique_ptr<Component>> customComponents;
    std::vector<Size<float>> customComponentSizes;
    std::vector<std::unique_ptr<Label>> inputLabels;
    std::vector<std::unique_ptr<TextEditor>> inputEditors;
    std::vector<std::unique_ptr<TextButton>> buttons;

    YUP_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DialogWindow)
};

} // namespace yup
