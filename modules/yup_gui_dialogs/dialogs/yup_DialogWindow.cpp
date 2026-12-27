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

std::vector<DialogWindow::Ptr> activeDialogWindows;

constexpr int dialogDefaultMinWidth = 320;
constexpr int dialogDefaultMaxWidth = 520;
constexpr float dialogParentMargin = 16.0f;
constexpr float dialogWindowShadowMargin = 32.0f;
constexpr float dialogPadding = 24.0f;
constexpr float dialogSpacing = 16.0f;
constexpr float dialogTextGap = 6.0f;
constexpr float dialogIconSize = 40.0f;
constexpr float dialogTitleFontScale = 1.3f;
constexpr float dialogTitleFontWeight = 600.0f;
constexpr float dialogInputLabelHeight = 18.0f;
constexpr float dialogInputLabelGap = 4.0f;
constexpr float dialogInputHeight = 30.0f;
constexpr float dialogButtonHeight = 32.0f;
constexpr float dialogButtonMinWidth = 88.0f;
constexpr float dialogButtonTextPadding = 32.0f;
constexpr float dialogButtonGap = 8.0f;

// Lays a text out at the given width, any negative one for a single line, and returns the size it takes
Size<float> layoutDialogText (StyledText& styledText, const String& text, const Font& font, float maxWidth)
{
    {
        auto modifier = styledText.startUpdate();
        modifier.setMaxSize ({ maxWidth, -1.0f });
        modifier.setHorizontalAlign (StyledText::left);
        modifier.setVerticalAlign (StyledText::top);
        modifier.setOverflow (StyledText::visible);
        modifier.setWrap (StyledText::wrap);
        modifier.clear();

        if (text.isNotEmpty())
            modifier.appendText (text, font);
    }

    return text.isNotEmpty() ? styledText.getComputedTextBounds().getSize() : Size<float>();
}

// The window of the application with the keyboard focus: the one a dialog shown now is opened from
const ComponentNative* findFocusedWindow (const Component& dialog)
{
    for (auto* root : Desktop::getInstance()->getTopLevelComponents())
    {
        if (root == &dialog)
            continue;

        if (const auto* nativeComponent = root->getNativeComponent(); nativeComponent != nullptr && nativeComponent->getFocusedComponent() != nullptr)
            return nativeComponent;
    }

    return nullptr;
}

} // namespace

//==============================================================================

const Identifier DialogWindow::Style::backgroundColorId = "dialogWindowBackground";
const Identifier DialogWindow::Style::borderColorId = "dialogWindowBorder";
const Identifier DialogWindow::Style::titleTextColorId = "dialogWindowTitleText";
const Identifier DialogWindow::Style::messageTextColorId = "dialogWindowMessageText";
const Identifier DialogWindow::Style::iconColorId = "dialogWindowIcon";
const Identifier DialogWindow::Style::scrimColorId = "dialogWindowScrim";
const Identifier DialogWindow::Style::defaultButtonColorId = "dialogWindowDefaultButton";
const Identifier DialogWindow::Style::defaultButtonTextColorId = "dialogWindowDefaultButtonText";
const Identifier DialogWindow::Style::cornerRadiusId = "dialogWindowCornerRadius";
const Identifier DialogWindow::Style::outlineWidthId = "dialogWindowOutlineWidth";
const Identifier DialogWindow::Style::backdropBlurId = "dialogWindowBackdropBlur";

//==============================================================================

const ComponentTypeInfo& DialogWindow::getClassTypeInfo()
{
    static const auto info = ComponentTypeBuilder<DialogWindow> (Identifier ("DialogWindow"))
                                 .factory (nullptr)
                                 .color ("backgroundColor", Style::backgroundColorId, "The background color of the panel.")
                                 .color ("borderColor", Style::borderColorId, "The border color of the panel.")
                                 .color ("titleTextColor", Style::titleTextColorId, "The color of the heading.")
                                 .color ("messageTextColor", Style::messageTextColorId, "The color of the message.")
                                 .color ("iconColor", Style::iconColorId, "The color of the icon.")
                                 .color ("scrimColor", Style::scrimColorId, "The color dimming the parent behind the panel.")
                                 .color ("defaultButtonColor", Style::defaultButtonColorId, "The color of the first button, the one Return chooses.")
                                 .color ("defaultButtonTextColor", Style::defaultButtonTextColorId, "The text color of the first button.")
                                 .number ("cornerRadius", Style::cornerRadiusId, 12.0, "The corner radius of a panel with no frame of the system.")
                                 .number ("outlineWidth", Style::outlineWidthId, 1.0, "The border stroke width of the panel.")
                                 .number ("backdropBlur", Style::backdropBlurId, 8.0, "The blur radius of the parent behind the panel, 0 for none.")
                                 .build();

    return info;
}

//==============================================================================

std::vector<DialogWindow::ButtonInfo> DialogWindow::getStandardButtons (ButtonSet buttonSet)
{
    switch (buttonSet)
    {
        case ButtonSet::okCancel:
            return { { "OK", okButtonId }, { "Cancel", cancelButtonId } };

        case ButtonSet::yesNo:
            return { { "Yes", okButtonId }, { "No", noButtonId } };

        case ButtonSet::yesNoCancel:
            return { { "Yes", okButtonId }, { "No", noButtonId }, { "Cancel", cancelButtonId } };

        case ButtonSet::ok:
            break;
    }

    return { ButtonInfo { "OK", okButtonId } };
}

//==============================================================================

DialogWindow::Options& DialogWindow::Options::withParentComponent (Component* parent)
{
    parentComponent = parent;
    return *this;
}

DialogWindow::Options& DialogWindow::Options::withWindowTitle (const String& text)
{
    windowTitle = text;
    return *this;
}

DialogWindow::Options& DialogWindow::Options::withTitle (const String& text)
{
    title = text;
    return *this;
}

DialogWindow::Options& DialogWindow::Options::withMessage (const String& text)
{
    message = text;
    return *this;
}

DialogWindow::Options& DialogWindow::Options::withIcon (IconType type)
{
    iconType = type;
    return *this;
}

DialogWindow::Options& DialogWindow::Options::withCustomIcon (Image image)
{
    customIconImage = std::move (image);
    customIconDrawable = nullptr;
    return *this;
}

DialogWindow::Options& DialogWindow::Options::withCustomIcon (std::shared_ptr<Drawable> drawable)
{
    customIconDrawable = std::move (drawable);
    customIconImage = {};
    return *this;
}

DialogWindow::Options& DialogWindow::Options::withButtons (ButtonSet set)
{
    buttonSet = set;
    return *this;
}

DialogWindow::Options& DialogWindow::Options::withButton (const String& text, int buttonId)
{
    customButtons.push_back ({ text, buttonId });
    return *this;
}

DialogWindow::Options& DialogWindow::Options::withTextInput (const String& label, const String& initialText)
{
    textInputs.push_back ({ label, initialText });
    return *this;
}

DialogWindow::Options& DialogWindow::Options::withPosition (Point<int> topLeft)
{
    position = topLeft;
    return *this;
}

DialogWindow::Options& DialogWindow::Options::withMinimumWidth (int width)
{
    minWidth = width;
    return *this;
}

DialogWindow::Options& DialogWindow::Options::withMaximumWidth (int width)
{
    maxWidth = width;
    return *this;
}

DialogWindow::Options& DialogWindow::Options::withDecoration (bool shouldHaveDecoration)
{
    decorated = shouldHaveDecoration;
    return *this;
}

std::vector<DialogWindow::ButtonInfo> DialogWindow::Options::getButtons() const
{
    return customButtons.empty() ? getStandardButtons (buttonSet) : customButtons;
}

//==============================================================================

DialogWindow::DialogWindow (const Options& options)
    : options (options)
{
    setOpaque (false);
    setAlwaysOnTop (true);
    setWantsKeyboardFocus (true);
    setExcludedFromParentLayout (true);

    if (options.customIconDrawable != nullptr || options.customIconImage.isValid())
    {
        customIcon = std::make_unique<ImageComponent>();

        if (options.customIconDrawable != nullptr)
            customIcon->setDrawable (options.customIconDrawable);
        else
            customIcon->setImage (options.customIconImage);

        addAndMakeVisible (*customIcon);
    }

    for (const auto& input : options.textInputs)
    {
        auto& label = inputLabels.emplace_back();

        if (input.label.isNotEmpty())
        {
            label = std::make_unique<Label>();
            label->setText (input.label, dontSendNotification);
            addAndMakeVisible (*label);
        }

        auto& editor = inputEditors.emplace_back (std::make_unique<TextEditor>());
        editor->setText (input.initialText, dontSendNotification);
        addAndMakeVisible (*editor);
    }

    for (const auto& info : options.getButtons())
    {
        auto& button = buttons.emplace_back (std::make_unique<TextButton> (info.text));
        button->onClick = [this, buttonId = info.buttonId]
        {
            finish (buttonId);
        };

        addAndMakeVisible (*button);
    }
}

DialogWindow::~DialogWindow() = default;

//==============================================================================

DialogWindow::Ptr DialogWindow::create (const Options& options)
{
    return new DialogWindow (options);
}

DialogWindow::Ptr DialogWindow::showAlert (const String& title, const String& message, IconType icon, Component* parent, Callback callback)
{
    auto dialog = create (Options()
                              .withParentComponent (parent)
                              .withTitle (title)
                              .withMessage (message)
                              .withIcon (icon));

    dialog->show (std::move (callback));
    return dialog;
}

DialogWindow::Ptr DialogWindow::showQuestion (const String& title, const String& message, ButtonSet buttons, Component* parent, Callback callback)
{
    auto dialog = create (Options()
                              .withParentComponent (parent)
                              .withTitle (title)
                              .withMessage (message)
                              .withIcon (IconType::question)
                              .withButtons (buttons));

    dialog->show (std::move (callback));
    return dialog;
}

DialogWindow::Ptr DialogWindow::showTextInput (const String& title, const String& message, const String& label, const String& initialText, Component* parent, Callback callback)
{
    auto dialog = create (Options()
                              .withParentComponent (parent)
                              .withTitle (title)
                              .withMessage (message)
                              .withIcon (IconType::question)
                              .withTextInput (label, initialText)
                              .withButtons (ButtonSet::okCancel));

    dialog->show (std::move (callback));
    return dialog;
}

//==============================================================================

void DialogWindow::addCustomComponent (std::unique_ptr<Component> component)
{
    jassert (component != nullptr);
    jassert (! shown); // The dialog is sized when it is shown: add the components before

    if (component == nullptr)
        return;

    customComponentSizes.push_back (component->getSize());
    addAndMakeVisible (*component);
    customComponents.push_back (std::move (component));
}

int DialogWindow::getNumCustomComponents() const noexcept
{
    return static_cast<int> (customComponents.size());
}

Component* DialogWindow::getCustomComponent (int index) const
{
    return isPositiveAndBelow (index, getNumCustomComponents()) ? customComponents[static_cast<size_t> (index)].get() : nullptr;
}

String DialogWindow::getInputText (int index) const
{
    return isPositiveAndBelow (index, static_cast<int> (inputEditors.size())) ? inputEditors[static_cast<size_t> (index)]->getText() : String();
}

//==============================================================================

void DialogWindow::show (Callback callback)
{
    dismiss();

    // What the callbacks refer to may be gone when the application quits, so the dialogs still shown are closed unanswered
    static const bool shutdownCallbackInstalled = []
    {
        MessageManager::getInstance()->registerShutdownCallback ([]
        {
            for (const auto& dialog : std::exchange (activeDialogWindows, {}))
                dialog->close();
        });

        return true;
    }();

    ignoreUnused (shutdownCallbackInstalled);

    resultCallback = std::move (callback);
    shown = true;

    activeDialogWindows.push_back (this);

    if (auto* owner = options.parentComponent)
    {
        removeFromDesktop();

        // The dialog goes where the popups of the component it is opened from go
        auto* parent = owner->isPopupContainer() ? owner : owner->getPopupParentComponent();

        if (auto* nativeComponent = parent->getNativeComponent())
            focusToRestore = nativeComponent->getFocusedComponent();

        attachedOwner = owner;
        owner->addComponentListener (this);

        attachedParent = parent;
        parent->addComponentListener (this);
        parent->addChildComponent (this);

        setBounds (parent->getLocalBounds());
        captureBackdrop (*parent);
    }
    else
    {
        // Without the frame of the system the window is transparent around the panel, with room for its shadow
        const auto margin = options.decorated ? 0.0f : dialogWindowShadowMargin;
        const auto panelSize = layoutPanel (static_cast<float> (options.minWidth.value_or (dialogDefaultMinWidth)),
                                            static_cast<float> (options.maxWidth.value_or (dialogDefaultMaxWidth)));
        const Size<float> size (panelSize.getWidth() + margin * 2.0f, panelSize.getHeight() + margin * 2.0f);

        setSize (size);

        // The window the dialog is opened from owns it, where a window can be owned: the dialog stays in front of
        // it, and goes behind the other applications with it. Otherwise the dialog is in front of everything
        const auto* ownerWindow = findFocusedWindow (*this);
        const bool isOwned = ownerWindow != nullptr && ownerWindow->getSystemWindowId() != 0;

        auto nativeOptions = ComponentNative::Options {}
                                 .withDecoration (options.decorated)
                                 .withResizableWindow (false)
                                 .withAlwaysOnTop (! isOwned);

        if (! options.decorated)
            nativeOptions.withTransparent (true).withClearColor (Colors::transparentBlack);

        addToDesktop (nativeOptions);

        if (auto* nativeComponent = isOwned ? getNativeComponent() : nullptr)
            nativeComponent->setOwner (ownerWindow);

        setTitle (options.windowTitle.isNotEmpty() ? options.windowTitle : options.title);

        if (options.position)
            setTopLeft (options.position->to<float>() - Point<float> (margin, margin));
        else if (auto screen = Desktop::getInstance()->getScreenContainingMouseCursor())
            setBounds (screen->workArea.to<float>().centeredRectangleWithSize (size));
    }

    // The button Return chooses stands out, in the colors found from where the dialog now is
    if (const auto fill = ApplicationTheme::findComponentColor (*this, Style::defaultButtonColorId))
    {
        auto& defaultButton = *buttons.front();
        defaultButton.setColor (TextButton::Style::backgroundColorId, *fill);
        defaultButton.setColor (TextButton::Style::backgroundPressedColorId, fill->darker (0.2f));
        defaultButton.setColor (TextButton::Style::outlineColorId, *fill);
        defaultButton.setColor (TextButton::Style::textColorId, ApplicationTheme::findComponentColor (*this, Style::defaultButtonTextColorId));
    }

    updateLayout();

    setVisible (true);
    if (auto* peer = getNativeComponent())
        peer->setFocusBoundary (*this, true);
    toFront (false);

    if (inputEditors.empty())
    {
        takeKeyboardFocus();
        return;
    }

    inputEditors.front()->takeKeyboardFocus();
    inputEditors.front()->selectAll();
}

void DialogWindow::dismiss()
{
    finish (cancelButtonId);
}

void DialogWindow::finish (int buttonId)
{
    if (! shown)
        return;

    StringArray inputValues;
    for (const auto& editor : inputEditors)
        inputValues.add (editor->getText());

    // The callback may show the dialog again or let go of it, and reads what the dialog holds
    const Ptr keepAlive (this);
    const auto callback = std::exchange (resultCallback, nullptr);

    close();

    if (callback != nullptr)
        callback (buttonId, inputValues);
}

void DialogWindow::close()
{
    if (! shown)
        return;

    shown = false;
    resultCallback = nullptr;

    // What closes the dialog may be one of its buttons still handling its click, in a window still delivering it:
    // the window and the last reference are let go once that event has unwound
    const Ptr keepAlive (this);

    MessageManager::callAsync ([keepAlive]
    {
        if (! keepAlive->isBeingShown())
            keepAlive->removeFromDesktop();
    });

    setVisible (false);
    if (auto* peer = getNativeComponent())
        peer->setFocusBoundary (*this, false);

    backdrop = nullptr;
    backdropBlur.releaseResources();

    if (auto* owner = std::exchange (attachedOwner, nullptr))
        owner->removeComponentListener (this);

    const WeakReference<Component> restoreParent (attachedParent);
    if (auto* parent = std::exchange (attachedParent, nullptr))
    {
        parent->removeComponentListener (this);
        parent->removeChildComponent (this);
    }

    if (auto* focus = std::exchange (focusToRestore, {}).get(); focus != nullptr && focus->isShowing() && focus->isEnabled() && focus->getWantsKeyboardFocus())
        focus->takeKeyboardFocus (FocusChangeType::focusRestored);
    else if (restoreParent != nullptr)
        restoreParent->moveKeyboardFocus (FocusMove::first);

    std::erase_if (activeDialogWindows, [this] (const Ptr& dialog)
    {
        return dialog.get() == this;
    });
}

//==============================================================================

void DialogWindow::updateLayout()
{
    const auto bounds = getLocalBounds();
    const bool insideParent = getParentComponent() != nullptr;

    // With the frame of the system around it, the dialog is the panel
    if (! insideParent && options.decorated)
    {
        if (! bounds.isEmpty())
            layoutPanel (bounds.getWidth(), bounds.getWidth());

        panelBounds = bounds;
        return;
    }

    // Otherwise the panel sits in what holds it: a parent, or a window with room for its shadow around
    const auto margin = insideParent ? dialogParentMargin : dialogWindowShadowMargin;
    const auto availableWidth = jmax (0.0f, bounds.getWidth() - margin * 2.0f);
    const auto size = layoutPanel (jmin (availableWidth, static_cast<float> (options.minWidth.value_or (dialogDefaultMinWidth))),
                                   jmin (availableWidth, static_cast<float> (options.maxWidth.value_or (dialogDefaultMaxWidth))));

    const auto wanted = insideParent && options.position ? options.position->to<float>() : bounds.centeredRectangleWithSize (size).getTopLeft();
    const Point<float> origin (jlimit (0.0f, jmax (0.0f, bounds.getWidth() - size.getWidth()), wanted.getX()),
                               jlimit (0.0f, jmax (0.0f, bounds.getHeight() - size.getHeight()), wanted.getY()));

    panelBounds = { origin, size };
    iconBounds = iconBounds.translated (origin);
    titleBounds = titleBounds.translated (origin);
    messageBounds = messageBounds.translated (origin);

    // The panel holds everything the dialog holds
    for (int index = 0; index < getNumChildComponents(); ++index)
    {
        auto* child = getChildComponent (index);
        child->setBounds (child->getBounds().translated (origin));
    }

    repaint();
}

Size<float> DialogWindow::layoutPanel (float minimumWidth, float maximumWidth)
{
    const auto font = ApplicationTheme::getGlobalTheme()->getDefaultFont();
    auto titleFont = font.withHeight (font.getHeight() * dialogTitleFontScale);

    if (const auto weight = titleFont.getAxisDescription ("wght"))
        titleFont = titleFont.withAxisValue ("wght", jlimit (weight->minimumValue, weight->maximumValue, dialogTitleFontWeight));

    const bool hasIcon = customIcon != nullptr || options.iconType != IconType::noIcon;
    const auto textLeft = hasIcon ? dialogIconSize + dialogSpacing : 0.0f;

    std::vector<float> buttonWidths;
    auto buttonRowWidth = dialogButtonGap * static_cast<float> (buttons.size() - 1);

    for (const auto& button : buttons)
    {
        StyledText buttonText;
        const auto textWidth = layoutDialogText (buttonText, button->getButtonText(), font, -1.0f).getWidth();

        buttonWidths.push_back (jmax (dialogButtonMinWidth, std::ceil (textWidth) + dialogButtonTextPadding));
        buttonRowWidth += buttonWidths.back();
    }

    // The widest thing the dialog holds decides its width, between the limits
    auto contentWidth = jmax (buttonRowWidth,
                              textLeft + layoutDialogText (titleText, options.title, titleFont, -1.0f).getWidth(),
                              textLeft + layoutDialogText (messageText, options.message, font, -1.0f).getWidth());

    for (const auto& size : customComponentSizes)
        contentWidth = jmax (contentWidth, size.getWidth());

    const auto panelWidth = jlimit (minimumWidth, jmax (minimumWidth, maximumWidth), std::ceil (contentWidth) + dialogPadding * 2.0f);
    contentWidth = panelWidth - dialogPadding * 2.0f;

    const auto textWidth = jmax (0.0f, contentWidth - textLeft);
    const auto titleHeight = layoutDialogText (titleText, options.title, titleFont, textWidth).getHeight();
    const auto messageHeight = layoutDialogText (messageText, options.message, font, textWidth).getHeight();

    const auto left = dialogPadding;
    auto y = dialogPadding;

    // A text shorter than the icon sits beside its middle
    const auto textGap = titleHeight > 0.0f && messageHeight > 0.0f ? dialogTextGap : 0.0f;
    const auto textTop = y + (hasIcon ? jmax (0.0f, (dialogIconSize - titleHeight - textGap - messageHeight) * 0.5f) : 0.0f);

    iconBounds = hasIcon ? Rectangle<float> (left, y, dialogIconSize, dialogIconSize) : Rectangle<float>();
    titleBounds = { left + textLeft, textTop, textWidth, titleHeight };
    messageBounds = { left + textLeft, titleBounds.getBottom() + textGap, textWidth, messageHeight };

    if (customIcon != nullptr)
        customIcon->setBounds (iconBounds);

    if (const auto headerBottom = jmax (iconBounds.getBottom(), messageBounds.getBottom()); headerBottom > y)
        y = headerBottom + dialogSpacing;

    for (size_t index = 0; index < customComponents.size(); ++index)
    {
        const auto height = customComponentSizes[index].getHeight();

        customComponents[index]->setBounds (left, y, contentWidth, height);
        y += height + dialogSpacing;
    }

    for (size_t index = 0; index < inputEditors.size(); ++index)
    {
        if (auto& label = inputLabels[index])
        {
            label->setBounds (left, y, contentWidth, dialogInputLabelHeight);
            y += dialogInputLabelHeight + dialogInputLabelGap;
        }

        inputEditors[index]->setBounds (left, y, contentWidth, dialogInputHeight);
        y += dialogInputHeight + dialogSpacing;
    }

    auto x = left + contentWidth - buttonRowWidth;

    for (size_t index = 0; index < buttons.size(); ++index)
    {
        buttons[index]->setBounds (x, y, buttonWidths[index], dialogButtonHeight);
        x += buttonWidths[index] + dialogButtonGap;
    }

    return { panelWidth, std::ceil (y + dialogButtonHeight + dialogPadding) };
}

//==============================================================================

void DialogWindow::captureBackdrop (Component& parent)
{
    backdropBlur.setRadius (findPropertyAs<float> ("backdropBlur"));

    if (backdropBlur.getRadius() <= 0.0f)
        return;

    // The dialog is not visible yet, so the parent is taken as it is behind it
    if (auto* nativeComponent = parent.getNativeComponent())
        if (auto* graphicsContext = nativeComponent->getGraphicsContext())
            backdrop = parent.snapshotToTexture (*graphicsContext);
}

void DialogWindow::paint (Graphics& g)
{
    if (backdrop != nullptr)
        backdropBlur.apply (g, backdrop, getLocalBounds());

    if (auto style = ApplicationTheme::findComponentStyle (*this))
        style->paint (g, *ApplicationTheme::getGlobalTheme(), *this);
}

void DialogWindow::resized()
{
    updateLayout();
}

void DialogWindow::parentSizeChanged()
{
    if (const auto* parent = getParentComponent())
        setBounds (parent->getLocalBounds());
}

bool DialogWindow::keyDown (const KeyPress& key, const Point<float>&)
{
    if (key.getKey() == KeyPress::escapeKey)
    {
        finish (cancelButtonId);
        return true;
    }

    if (key.getKey() == KeyPress::enterKey)
    {
        finish (options.getButtons().front().buttonId);
        return true;
    }

    return false;
}

void DialogWindow::userTriedToCloseWindow()
{
    dismiss();
}

void DialogWindow::componentBeingDeleted (Component& component)
{
    // The callback is likely to refer to the component being deleted, which is already half gone: it is not called
    if (&component == attachedParent || &component == attachedOwner)
        close();
}

} // namespace yup
