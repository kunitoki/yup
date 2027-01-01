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
/** A combo box for selecting items from a dropdown list.

    The ComboBox presents a list of text strings from which the user can pick one.
    It provides methods for adding, removing, and managing the list items, as well
    as responding to selection changes.

    @see Component, PopupMenu
*/
class YUP_API ComboBox : public Component
{
public:
    //==============================================================================
    /** Creates a ComboBox.
    */
    ComboBox();

    /** Creates a ComboBox.

        @param componentID    The component identifier for this combo box
    */
    explicit ComboBox (StringRef componentID);

    //==============================================================================
    /** Destructor. */
    ~ComboBox() override;

    //==============================================================================
    /** Adds an item to the drop-down list.

        @param newItemText     The text to show for this item
        @param newItemId       An ID number that can be used to identify this item
    */
    void addItem (String newItemText, int newItemId);

    /** Adds an array of items to the drop-down list.

        @param itemsToAdd      The list of strings to add
        @param firstItemId     The ID to use for the first item
    */
    void addItemList (const StringArray& itemsToAdd, int firstItemId);

    /** Adds a separator line to the drop-down list. */
    void addSeparator();

    /** Replaces every item with the given texts, numbered from 1 in the order they are given.

        A selection whose ID is still in range is kept, otherwise the selection is cleared and
        reported.

        @param newItems      The texts of the items
        @param notification  Whether to report a cleared selection
    */
    void setItems (const StringArray& newItems, NotificationType notification = sendNotification);

    /** Returns the texts of the items, separators excluded. */
    StringArray getItems() const;

    /** Removes all items from the list. */
    void clear();

    //==============================================================================
    /** Returns the number of items in the list. */
    int getNumItems() const noexcept;

    /** Returns the text of one of the items.

        @param index    The index of the item (starting from 0)
        @returns        The item's text, or an empty string if the index is out of range
    */
    String getItemText (int index) const;

    /** Returns the ID of one of the items.

        @param index    The index of the item (starting from 0)
        @returns        The item's ID, or 0 if the index is out of range
    */
    int getItemId (int index) const;

    /** Changes the text for an existing item.

        @param index       The index of the item to change
        @param newText     The new text for this item
    */
    void changeItemText (int index, String newText);

    //==============================================================================
    /** Returns the index of the currently selected item.

        @returns    The index of the selected item, or -1 if nothing is selected
    */
    int getSelectedItemIndex() const noexcept;

    /** Returns the ID of the currently selected item.

        @returns    The ID of the selected item, or 0 if nothing is selected
    */
    int getSelectedId() const noexcept;

    /** Returns the selected item text, committed free text or the placeholder. */
    String getText() const noexcept;

    /** Selects one of the items.

        @param newItemIndex      The index of the item to select
        @param notification      Whether to send a change notification
    */
    void setSelectedItemIndex (int newItemIndex, NotificationType notification = sendNotification);

    /** Selects an item with the given ID.

        @param newItemId         The ID of the item to select
        @param notification      Whether to send a change notification
    */
    void setSelectedId (int newItemId, NotificationType notification = sendNotification);

    /** Sets the text to show when no item is selected.

        @param newPlaceholderText    The placeholder text to display
    */
    void setTextWhenNothingSelected (String newPlaceholderText);

    /** Returns the current placeholder text. */
    String getTextWhenNothingSelected() const noexcept { return textWhenNothingSelected; }

    //==============================================================================
    /** Sets whether the text can be edited.

        Return or focus loss commits the edit. An exact match selects the first
        matching item. Other text has no selection and survives disabling editing.
        Escape discards the edit. The arrow still opens the list.

        @param isEditable    True to allow text editing
    */
    void setEditableText (bool isEditable);

    /** Returns true if the text can be edited. */
    bool isTextEditable() const noexcept { return textEditor != nullptr; }

    //==============================================================================
    /** Called when the selected item changes.

        Override this to respond to selection changes.
    */
    virtual void selectedItemChanged() {}

    std::function<void()> onSelectedItemChanged;

    //==============================================================================
    /** Returns true if the popup menu is currently shown. */
    bool isPopupShown() const;

    //==============================================================================
    /** Returns the area the text of the selected item is laid out in, in the coordinates of the box.

        It is where the theme paints the text, and where a drawing placing the `text` part
        without an area of its own paints it.
    */
    Rectangle<float> getTextBounds() const;

    /** Returns the area of the arrow at the end of the box, in its coordinates. */
    Rectangle<float> getArrowBounds() const;

    //==============================================================================
    /** Style identifiers for customizing the appearance of the ComboBox. */
    struct Style
    {
        static const Identifier backgroundColorId;     /**< Background color */
        static const Identifier textColorId;           /**< Text color */
        static const Identifier borderColorId;         /**< Border color */
        static const Identifier arrowColorId;          /**< Arrow color */
        static const Identifier focusedOutlineColorId;  /**< Border color when focused */

        static const Identifier cornerRadiusId;        /**< Corner radius, 4 by default */
        static const Identifier outlineWidthId;        /**< Border width, 1 by default */
        static const Identifier focusedOutlineWidthId; /**< Border width with focus or the popup open, 2 by default */

        static const Identifier textPartId;            /**< Name of the part that is the text of the selected item: `part text { }` in a drawing */
    };

    //==============================================================================
    /** Returns the static type info describing the ComboBox type. */
    static const ComponentTypeInfo& getClassTypeInfo();

    /** @internal */
    const ComponentTypeInfo& getDefaultTypeInfo() const override { return getClassTypeInfo(); }

    //==============================================================================
    /** @internal */
    void resized() override;
    /** @internal */
    void mouseDown (const MouseEvent& event) override;
    /** Up and Down select adjacent items. Space or Return opens the popup. */
    bool keyDown (const KeyPress& key, const Point<float>& position) override;
    /** @internal */
    void focusGained() override;
    /** @internal */
    void focusLost() override;

    /** @internal */
    StyledText& getStyledText() const noexcept { return const_cast<StyledText&> (styledText); }

private:
    struct ComboBoxItem
    {
        String text;
        int itemId;
        bool isSeparator;
    };

    void showPopup();
    void hidePopup();
    bool updateDisplayText();
    void updateStyledText();
    void commitText();
    void sendSelectionChanged (NotificationType notification);

    Array<ComboBoxItem> items;
    int selectedItemId = 0;
    String textWhenNothingSelected;
    String freeText;
    StyledText styledText;
    PopupMenu::Ptr popupMenu;
    std::unique_ptr<TextEditor> textEditor;
    bool ignoreMouseDownAfterPopupDismissal = false;
    bool dismissingPopupFromMouseDown = false;

    static constexpr float arrowWidth = 20.0f;

    YUP_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ComboBox)
};

} // namespace yup
