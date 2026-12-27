/*
  ==============================================================================

   This file is part of the YUP library.
   Copyright (c) 2025 - kunitoki@gmail.com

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
/** A component that allows editing text with cursor movement and selection.

    The TextEditor component provides a complete text editing interface including:
    - Single line and multiline text editing
    - Cursor movement using arrow keys and mouse clicks
    - Text selection using mouse drag or shift+arrow keys
    - Copy, cut, and paste operations
    - Customizable styling through ApplicationTheme

    Example usage:
    @code
    auto editor = std::make_unique<TextEditor>("myEditor");
    editor->setText("Hello World");
    editor->setMultiLine(true);
    editor->setBounds(10, 10, 200, 100);
    addAndMakeVisible(*editor);
    @endcode

    @see Component, StyledText, TextInputTarget
*/
class YUP_API TextEditor : public Component
    , public TextInputTarget
{
public:
    //==============================================================================
    /** Creates a text editor with an optional component ID. */
    TextEditor();

    /** Creates a text editor with an optional component ID. */
    explicit TextEditor (StringRef componentID);

    //==============================================================================
    /** Returns the editor's current text.

        @returns The text currently displayed in the editor
    */
    String getText() const;

    /** Changes the editor's text.

        @param newText          The new text to display
        @param notification     Whether to trigger a change notification
    */
    void setText (String newText, NotificationType notification = sendNotification);

    //==============================================================================
    /** Inserts text at the current caret position.

        @param textToInsert     The text to insert
        @param notification     Whether to trigger a change notification
    */
    void insertText (const String& textToInsert, NotificationType notification = sendNotification);

    //==============================================================================
    /** Returns whether this editor supports multiple lines.

        @returns True if multiline editing is enabled
    */
    bool isMultiLine() const noexcept { return multiLine; }

    /** Sets whether this editor should support multiple lines.

        A single line sits in the vertical middle of the editor, multiple lines start from its top.

        @param shouldBeMultiLine    True to enable multiline editing
    */
    void setMultiLine (bool shouldBeMultiLine);

    /** Returns the number of spaces inserted by Tab, or zero for focus navigation. */
    int getTabKeySpaces() const noexcept { return tabKeySpaces; }

    /** Sets how many spaces a plain Tab inserts in an editable multiline editor.

        Zero (the default) leaves Tab for focus navigation. Shift+Tab always navigates
        backwards. This setting does not change tab characters already in the text.

        @param numSpaces    Number of spaces to insert, clamped to 0 through 32.
    */
    void setTabKeySpaces (int numSpaces);

    //==============================================================================
    /** Returns the horizontal justification of text that fits the editor. */
    Justification getJustification() const noexcept { return justification; }

    /** Sets how text narrower than the editor sits horizontally: left (the default),
        horizontalCenter or right.

        Text wider than the editor always scrolls from its left edge. Multi-line text is
        positioned as one block, its lines still left aligned within it.

        @param newJustification     The justification, only its horizontal flags are used
    */
    void setJustification (Justification newJustification);

    //==============================================================================
    /** Returns whether the editor is read-only.

        @returns True if the editor is read-only
    */
    bool isReadOnly() const noexcept { return readOnly; }

    /** Sets whether the editor should be read-only.

        @param shouldBeReadOnly     True to make the editor read-only
    */
    void setReadOnly (bool shouldBeReadOnly);

    //==============================================================================
    /** Returns the current caret position in the text.

        @returns The character index of the caret position
    */
    int getCaretPosition() const noexcept { return caretPosition; }

    /** Sets the caret position.

        @param newPosition  The new character index for the caret
    */
    void setCaretPosition (int newPosition);

    /** Returns whether the caret is visible. */
    bool isCaretVisible() const noexcept { return caretVisible; }

    /** Moves the caret up.

        @param extendSelection  Whether to extend the selection to the caret position
    */
    void moveCaretUp (bool extendSelection = false);

    /** Moves the caret down.

        @param extendSelection  Whether to extend the selection to the caret position
    */
    void moveCaretDown (bool extendSelection = false);

    /** Moves the caret left.

        @param extendSelection  Whether to extend the selection to the caret position
    */
    void moveCaretLeft (bool extendSelection = false);

    /** Moves the caret right.

        @param extendSelection  Whether to extend the selection to the caret position
    */
    void moveCaretRight (bool extendSelection = false);

    /** Moves the caret to the start of the line.

        @param extendSelection  Whether to extend the selection to the caret position
    */
    void moveCaretToStartOfLine (bool extendSelection = false);

    /** Moves the caret to the end of the line.

        @param extendSelection  Whether to extend the selection to the caret position
    */
    void moveCaretToEndOfLine (bool extendSelection = false);

    /** Moves the caret to the start of the text.

        @param extendSelection  Whether to extend the selection to the caret position
    */
    void moveCaretToStart (bool extendSelection = false);

    /** Moves the caret to the end of the text.

        @param extendSelection  Whether to extend the selection to the caret position
    */
    void moveCaretToEnd (bool extendSelection = false);

    //==============================================================================
    /** Gets the current selection range.

        @returns A Range indicating the selected text (start, length)
    */
    Range<int> getSelection() const;

    /** Sets the selection range.

        @param newSelection     The new selection range
    */
    void setSelection (const Range<int>& newSelection);

    /** Selects all text in the editor. */
    void selectAll();

    /** Returns whether a click that gives the editor the keyboard focus selects all its text. */
    bool isSelectAllWhenFocused() const noexcept { return selectAllWhenFocused; }

    /** Sets whether a click that gives the editor the keyboard focus selects all its text,
        instead of placing the caret. Clicks while it already has the focus are unaffected.

        @param shouldSelectAll      True to select all on a focusing click
    */
    void setSelectAllWhenFocused (bool shouldSelectAll) noexcept { selectAllWhenFocused = shouldSelectAll; }

    /** Returns whether losing the keyboard focus clears the selection. */
    bool isDeselectWhenUnfocused() const noexcept { return deselectWhenUnfocused; }

    /** Sets whether losing the keyboard focus clears the selection, leaving the caret where it was.

        @param shouldDeselect       True to clear the selection when the focus moves away
    */
    void setDeselectWhenUnfocused (bool shouldDeselect) noexcept { deselectWhenUnfocused = shouldDeselect; }

    /** Returns true if any text is currently selected. */
    bool hasSelection() const;

    /** Returns the selection rectangles, usable for knowing where the selection is. */
    std::vector<Rectangle<float>> getSelectedTextAreas() const;

    //==============================================================================
    /** Returns the currently selected text.

        @returns The selected text as a String
    */
    String getSelectedText() const;

    /** Deletes the currently selected text.

        @param notification     Whether to trigger a change notification
    */
    void deleteSelectedText (NotificationType notification = sendNotification);

    //==============================================================================
    /** Copies the selected text to the clipboard. */
    void copy();

    /** Cuts the selected text to the clipboard. */
    void cut();

    /** Pastes text from the clipboard at the current caret position. */
    void paste();

    //==============================================================================
    /** Sets a callback function to be called when the text changes.

        @param callback     The function to call when text changes
    */
    std::function<void()> onTextChange;

    /** Called when Return is pressed in a single line editor, which then keeps the key.

        While it is null the key goes to the components around, as it has no use for a single line.
        A multi line editor breaks the line and does not call it. The callback may hide or remove
        the editor.
    */
    std::function<void()> onReturnKey;

    /** Called when Escape is pressed, which the editor then keeps.

        While it is null the key goes to the components around. The callback may hide or remove
        the editor.
    */
    std::function<void()> onEscapeKey;

    /** Called when the editor loses the keyboard focus. */
    std::function<void()> onFocusLost;

    //==============================================================================
    /** Returns the current font.

        @returns The font used to display the text
    */
    std::optional<Font> getFont() const;

    /** Sets the font to use.

        @param newFont    The new font to use
    */
    void setFont (Font newFont);

    /** Reset the font to the theme one. */
    void resetFont();

    //==============================================================================
    /** Returns the current font size. */
    std::optional<float> getFontSize() const;

    /** Sets the font size.

        @param newFontSize    The new font size to use
    */
    void setFontSize (float newFontSize);

    /** Reset the font size to the theme one. */
    void resetFontSize();

    //==============================================================================
    /** Returns the area the text is laid out in: the editor inside its padding when multi-line,
        a strip one line high in its vertical middle when single line.
    */
    Rectangle<float> getTextBounds() const;

    /** Returns the bounds of the caret. */
    Rectangle<float> getCaretBounds() const;

    /** Get the scroll offset. */
    Point<float> getScrollOffset() const noexcept { return scrollOffset; }

    //==============================================================================
    /** Color identifiers used by the text editor. */
    struct Style
    {
        static const Identifier backgroundColorId;     /**< The background color of the text editor. */
        static const Identifier textColorId;           /**< The color of the text. */
        static const Identifier caretColorId;          /**< The color of the caret. */
        static const Identifier selectionColorId;      /**< The color of the text selection. */
        static const Identifier outlineColorId;        /**< The color of the outline. */
        static const Identifier focusedOutlineColorId; /**< The color of the outline when focused. */

        static const Identifier cornerRadiusId;        /**< Corner radius, 4 by default */
        static const Identifier outlineWidthId;        /**< Outline width, 1 by default */
        static const Identifier focusedOutlineWidthId; /**< Outline width with keyboard focus, 2 by default */

        static const Identifier selectionPartId;       /**< Name of the part that is the background of the selected text: `part selection { }` in a drawing */
        static const Identifier textPartId;            /**< Name of the part that is the text: `part text { }` in a drawing */
        static const Identifier caretPartId;           /**< Name of the part that is the caret: `part caret { }` in a drawing */
    };

    //==============================================================================
    /** Returns the static type info describing the TextEditor type. */
    static const ComponentTypeInfo& getClassTypeInfo();

    /** @internal */
    const ComponentTypeInfo& getDefaultTypeInfo() const override { return getClassTypeInfo(); }

    //==============================================================================
    /** @internal */
    StyledText& getStyledText() const noexcept { return const_cast<StyledText&> (styledText); }
    /** @internal */
    Rectangle<float> getTextInputRect() const override;

    /** @internal */
    void paint (Graphics& g) override;
    /** @internal */
    void resized() override;
    /** @internal */
    void focusGained() override;
    /** @internal */
    void focusLost() override;
    /** @internal */
    void enablementChanged() override;
    /** @internal */
    void mouseDown (const MouseEvent& event) override;
    /** @internal */
    void mouseDrag (const MouseEvent& event) override;
    /** @internal */
    void mouseUp (const MouseEvent& event) override;
    /** @internal */
    void mouseDoubleClick (const MouseEvent& event) override;
    /** @internal */
    bool mouseWheel (const MouseEvent& event, const MouseWheelData& wheelData) override;
    /** @internal */
    bool keyDown (const KeyPress& key, const Point<float>& position) override;
    /** @internal */
    void textInput (const String& text) override;

private:
    //==============================================================================
    void updateStyledTextIfNeeded();
    Font getEffectiveFont() const;
    float getLineHeight() const;
    void updateCaretPosition();
    void sendTextChanged (NotificationType notification);
    void ensureCaretVisible();
    void blinkCaret();
    int getGlyphIndexAtPosition (const Point<float>& position) const;
    void handleBackspace();
    void handleDelete();
    void clampScrollOffset();
    void startCaretBlinking();
    void stopCaretBlinking();
    bool canUseTextInput() const noexcept;
    void updateTextInputRectIfActive();
    int findLineStart (int position) const;
    int findLineEnd (int position) const;
    int findPreviousLinePosition (int position) const;
    int findNextLinePosition (int position) const;
    int findVisualLinePosition (int position, bool moveDown) const;

    // Word navigation methods
    int findWordStart (int position) const;
    int findWordEnd (int position) const;
    bool isWordSeparator (yup_wchar character) const;
    void moveCaretToWordStart (bool extendSelection = false);
    void moveCaretToWordEnd (bool extendSelection = false);
    void deleteWordBackward();
    void deleteWordForward();

    //==============================================================================
    String text;
    StyledText styledText;
    std::optional<Font> font;
    std::optional<float> fontSize;

    int caretPosition = 0;
    int selectionStart = 0;
    int selectionEnd = 0;

    bool multiLine = false;
    int tabKeySpaces = 0;
    Justification justification = Justification::left;
    bool selectAllWhenFocused = false;
    bool deselectWhenUnfocused = false;
    bool readOnly = false;
    bool isDragging = false;
    bool caretVisible = true;
    bool caretBlinking = false;
    bool needsUpdate = true;

    Point<float> scrollOffset;

    TimedCallback caretTimer;

    YUP_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TextEditor)
};

} // namespace yup
