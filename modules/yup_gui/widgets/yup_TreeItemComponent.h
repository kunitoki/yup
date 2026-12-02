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
    An item of a TreeView made of components, `TreeItem` in `.yui`.

    The TreeItemComponent objects it is given are its sub-items, and the other components it holds are what its row
    shows, laid out as a RowComponent lays them out. An item holding nothing to show has the built-in look of a
    TreeViewItem, with its text. A row is as tall as the `preferredHeight` of its item, else as what the item holds
    needs and no less than TreeView::getDefaultItemHeight().

    The items are shown by TreeView::setItemComponents(), or made from a document:

    @code
    TreeView {
        repeat track in session.tracks {
            TreeItem {
                open: true;

                Label { text: track.name; }
                Slider { value <=> track.volume; flexGrow: 1; }

                repeat clip in track.clips {
                    TreeItem { text: clip.name; }
                }
            }
        }
    }
    @endcode

    A component stays the one of whoever made it. While its row is out of view, or closed, it is kept inside the
    item holding it, where it shows nothing.

    @see TreeView, TreeViewItem

    @tags{UI}
*/
class YUP_API TreeItemComponent : public RowComponent
{
public:
    //==============================================================================
    /** Creates an item with no text and no sub-items. */
    TreeItemComponent();

    /** Destructor. The item is taken out of the tree showing it. */
    ~TreeItemComponent() override;

    //==============================================================================
    /** Sets the text of the item, shown when it holds nothing to show in its place. */
    void setText (const String& newText);

    /** Returns the text of the item. */
    const String& getText() const noexcept { return text; }

    //==============================================================================
    /** Shows or hides the sub-items. */
    void setOpen (bool shouldBeOpen);

    /** Returns true if the sub-items are shown, also when it was the user who opened the item. */
    bool isOpen() const noexcept { return open; }

    /** Returns true if the item is selected in the tree showing it. */
    bool isSelected() const noexcept { return selected; }

    //==============================================================================
    /** Sets the sub-items, in the order they are shown.

        The items given before that are still given keep their row, with what is open and selected. The ones not
        given anymore are let go of. An item that is in no component is kept by this one.

        @param newSubItems  The sub-items, which must outlive this item or be deleted before it is given others
    */
    void setSubItems (Span<TreeItemComponent* const> newSubItems);

    /** Returns the number of sub-items. */
    int getNumSubItems() const noexcept;

    //==============================================================================
    /** Returns the item showing this one in a TreeView, or nullptr while it is in none. */
    TreeViewItem* getTreeViewItem() const noexcept;

    //==============================================================================
    /** Returns the type info describing the properties of an item. */
    static const ComponentTypeInfo& getClassTypeInfo();

    /** @internal */
    const ComponentTypeInfo& getDefaultTypeInfo() const override { return getClassTypeInfo(); }

private:
    friend class TreeView;
    class Node;

    Component& getStore();
    void letGoOf (TreeItemComponent& subItem);
    void layoutChanged();
    std::unique_ptr<TreeViewItem> createNode();
    static std::vector<TreeItemComponent*> findItems (Span<Component* const> components);
    bool hasContent() const;
    void openChanged (bool isNowOpen);
    void selectionChanged (bool isNowSelected);

    String text;
    std::vector<WeakReference<Component>> subItems;
    std::unique_ptr<Component> store;
    WeakReference<Component> keeper;
    Node* node = nullptr;
    bool open = false;
    bool selected = false;

    YUP_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TreeItemComponent)
};

} // namespace yup
