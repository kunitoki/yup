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
    One choice of a MenuComponent, `MenuItem` in `.yui`.

    It paints nothing and takes no room: it describes an item of the popup menu its MenuComponent
    opens. The item is left out while the component is not visible, and can't be chosen while it
    is disabled.

    @see MenuComponent

    @tags{UI}
*/
class YUP_API MenuItemComponent : public Component
{
public:
    //==============================================================================
    /** Creates an item with no text. */
    MenuItemComponent();

    //==============================================================================
    /** Sets the text of the item. */
    void setText (const String& newText);

    /** Returns the text of the item. */
    const String& getText() const noexcept { return text; }

    /** Sets whether the item shows a tick. */
    void setTicked (bool shouldBeTicked);

    /** Returns true if the item shows a tick. */
    bool isTicked() const noexcept { return ticked; }

    /** Sets the text of the shortcut shown beside the item, as "Ctrl+S". It is only shown: no key is bound. */
    void setShortcut (const String& newShortcut);

    /** Returns the text of the shortcut shown beside the item. */
    const String& getShortcut() const noexcept { return shortcut; }

    //==============================================================================
    /** Called when the item is chosen. */
    std::function<void()> onClick;

    //==============================================================================
    /** Returns the type info describing the properties and the signal of an item. */
    static const ComponentTypeInfo& getClassTypeInfo();

    /** @internal */
    const ComponentTypeInfo& getDefaultTypeInfo() const override { return getClassTypeInfo(); }

private:
    String text;
    String shortcut;
    bool ticked = false;

    YUP_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MenuItemComponent)
};

//==============================================================================
/**
    A line between the items of a MenuComponent, `MenuSeparator` in `.yui`.

    @see MenuComponent

    @tags{UI}
*/
class YUP_API MenuSeparatorComponent : public Component
{
public:
    //==============================================================================
    /** Creates a separator. */
    MenuSeparatorComponent();

    //==============================================================================
    /** Returns the type info of a separator. */
    static const ComponentTypeInfo& getClassTypeInfo();

    /** @internal */
    const ComponentTypeInfo& getDefaultTypeInfo() const override { return getClassTypeInfo(); }

private:
    YUP_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MenuSeparatorComponent)
};

//==============================================================================
/**
    A popup menu described by components, `Menu` in `.yui`.

    It paints nothing and takes no room in the component holding it. Its children are the items
    of the menu, in order: a MenuItemComponent is a choice, a MenuSeparatorComponent a line, and
    another MenuComponent a submenu named by its text. Setting it open shows a PopupMenu made of
    them, at the pointer or beside the component holding it, and the item chosen calls its
    `onClick`. The menu is closed again once an item is chosen or the popup is dismissed.

    @code
    Slider {
        Menu {
            id: menu;
            MenuItem { text: "Reset"; onClick: set (parent.parent.value, 0.5); }
            MenuSeparator { }
            MenuItem { text: "Learn"; ticked: params.learning; onClick: action ("learn"); }
        }

        onPress: (e) => if (e.right) { take (); set (menu.open, true); }
    }
    @endcode

    The popup is a PopupMenu like any other, so the `PopupMenu` rules of a stylesheet style it.

    @see MenuItemComponent, MenuSeparatorComponent, PopupMenu

    @tags{UI}
*/
class YUP_API MenuComponent : public Component
{
public:
    //==============================================================================
    /** Where the popup opens. */
    enum class Placement
    {
        pointer, /**< Where the pointer is, as a context menu. */
        below,   /**< Below the component holding the menu. */
        above,   /**< Above the component holding the menu. */
        toRight, /**< To the right of the component holding the menu. */
        toLeft   /**< To the left of the component holding the menu. */
    };

    //==============================================================================
    /** Creates a menu with no items. */
    MenuComponent();

    /** Destructor. Closes the popup when it is open. */
    ~MenuComponent() override;

    //==============================================================================
    /** Opens the popup made of the items, or closes it.

        A menu that is in no component, or that is a submenu, opens nothing.
    */
    void setOpen (bool shouldBeOpen);

    /** Returns true while the popup is open. */
    bool isOpen() const noexcept { return open; }

    /** Sets where the popup opens. */
    void setPlacement (Placement newPlacement);

    /** Returns where the popup opens. */
    Placement getPlacement() const noexcept { return placement; }

    /** Sets the text naming the menu where it is a submenu. */
    void setText (const String& newText);

    /** Returns the text naming the menu where it is a submenu. */
    const String& getText() const noexcept { return text; }

    //==============================================================================
    /** Returns the popup that is open, or nullptr. */
    PopupMenu::Ptr getPopupMenu() const { return open ? popupMenu : nullptr; }

    //==============================================================================
    /** Returns the type info describing the properties of a menu. */
    static const ComponentTypeInfo& getClassTypeInfo();

    /** @internal */
    const ComponentTypeInfo& getDefaultTypeInfo() const override { return getClassTypeInfo(); }

private:
    using Items = std::vector<WeakReference<Component>>;

    void fill (PopupMenu& menu, Items& items) const;
    void popupClosed (int itemID, const Items& items);

    PopupMenu::Ptr popupMenu;
    String text;
    Placement placement = Placement::pointer;
    bool open = false;

    YUP_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MenuComponent)
};

} // namespace yup
