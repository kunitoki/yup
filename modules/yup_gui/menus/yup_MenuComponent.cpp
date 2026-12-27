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

struct MenuIds
{
    static inline const Identifier text { "text" };
    static inline const Identifier ticked { "ticked" };
    static inline const Identifier shortcut { "shortcut" };
    static inline const Identifier open { "open" };
    static inline const Identifier placement { "placement" };
};

// What describes a menu is no part of the interface: it paints nothing, takes no room and no pointer
void makeMenuDescription (Component& component)
{
    component.setOpaque (false);
    component.setExcludedFromParentLayout (true);
    component.setWantsMouseEvents (false, false);
}

} // namespace

//==============================================================================

MenuItemComponent::MenuItemComponent()
{
    makeMenuDescription (*this);
}

void MenuItemComponent::setText (const String& newText)
{
    if (text == newText)
        return;

    text = newText;
    notifyPropertyChanged (MenuIds::text);
}

void MenuItemComponent::setTicked (bool shouldBeTicked)
{
    if (ticked == shouldBeTicked)
        return;

    ticked = shouldBeTicked;
    notifyPropertyChanged (MenuIds::ticked);
}

void MenuItemComponent::setShortcut (const String& newShortcut)
{
    if (shortcut == newShortcut)
        return;

    shortcut = newShortcut;
    notifyPropertyChanged (MenuIds::shortcut);
}

const ComponentTypeInfo& MenuItemComponent::getClassTypeInfo()
{
    static const auto info = ComponentTypeBuilder<MenuItemComponent> (Identifier ("MenuItem"))
                                 .description ("One choice of a Menu. It is left out while it is not visible, and can't be chosen while it is disabled.")
                                 .property (MenuIds::text, &MenuItemComponent::getText, &MenuItemComponent::setText, String(), "The text of the item.")
                                 .property (MenuIds::ticked, &MenuItemComponent::isTicked, &MenuItemComponent::setTicked, false, "Whether the item shows a tick.")
                                 .property (MenuIds::shortcut, &MenuItemComponent::getShortcut, &MenuItemComponent::setShortcut, String(), "The text of the shortcut shown beside the item. It is only shown: no key is bound.")
                                 .signal ("onClick", &MenuItemComponent::onClick, "Emitted when the item is chosen.")
                                 .build();

    return info;
}

//==============================================================================

MenuSeparatorComponent::MenuSeparatorComponent()
{
    makeMenuDescription (*this);
}

const ComponentTypeInfo& MenuSeparatorComponent::getClassTypeInfo()
{
    static const auto info = ComponentTypeBuilder<MenuSeparatorComponent> (Identifier ("MenuSeparator"))
                                 .description ("A line between the items of a Menu.")
                                 .build();

    return info;
}

//==============================================================================

MenuComponent::MenuComponent()
{
    makeMenuDescription (*this);
}

MenuComponent::~MenuComponent()
{
    // The popup of a menu that is going away closes for no one
    if (std::exchange (open, false))
        popupMenu->dismiss();
}

void MenuComponent::setText (const String& newText)
{
    if (text == newText)
        return;

    text = newText;
    notifyPropertyChanged (MenuIds::text);
}

void MenuComponent::setPlacement (Placement newPlacement)
{
    if (placement == newPlacement)
        return;

    placement = newPlacement;
    notifyPropertyChanged (MenuIds::placement);
}

void MenuComponent::fill (PopupMenu& menu, Items& items) const
{
    for (int index = 0; index < getNumChildComponents(); ++index)
    {
        auto* child = getChildComponent (index);

        if (child == nullptr || ! child->isVisible())
            continue;

        if (auto* item = dynamic_cast<MenuItemComponent*> (child))
        {
            // The id of an item is its place among those of the menu and its submenus, from 1
            items.emplace_back (item);
            menu.addItem (item->getText(), static_cast<int> (items.size()), item->isEnabled(), item->isTicked(), item->getShortcut());
        }
        else if (auto* subMenu = dynamic_cast<MenuComponent*> (child))
        {
            auto popup = PopupMenu::create();
            subMenu->fill (*popup, items);
            menu.addSubMenu (subMenu->getText(), popup, subMenu->isEnabled());
        }
        else if (dynamic_cast<MenuSeparatorComponent*> (child) != nullptr)
        {
            menu.addSeparator();
        }
    }
}

void MenuComponent::setOpen (bool shouldBeOpen)
{
    if (open == shouldBeOpen)
        return;

    // Dismissed, the popup tells it is closed
    if (! shouldBeOpen)
        return popupMenu->dismiss();

    auto* host = getParentComponent();

    if (host == nullptr || dynamic_cast<MenuComponent*> (host) != nullptr)
        return;

    auto* popupParent = host->getPopupParentComponent();

    PopupMenu::Options options;
    options.withParentComponent (popupParent);

    if (placement == Placement::pointer)
    {
        options.withPosition (popupParent->screenToLocal (Desktop::getInstance()->getCurrentMouseLocation()));

        // Shown at the pointer, the menu is still the one of the component holding it: styled as that one is
        options.targetComponent = host;
    }
    else
        options.withRelativePosition (host, placement == Placement::below ? PopupMenu::Placement::below()
                                                : placement == Placement::above ? PopupMenu::Placement::above()
                                                : placement == Placement::toRight ? PopupMenu::Placement::toRight()
                                                : PopupMenu::Placement::toLeft());

    const auto items = std::make_shared<Items>();
    const WeakReference<Component> self (this);

    popupMenu = PopupMenu::create (options);
    fill (*popupMenu, *items);

    open = true;
    notifyPropertyChanged (MenuIds::open);

    if (self == nullptr || ! open)
        return;

    popupMenu->show ([this, self, items] (int itemID)
    {
        if (self != nullptr && open)
            popupClosed (itemID, *items);
    });
}

void MenuComponent::popupClosed (int itemID, const Items& items)
{
    const WeakReference<Component> self (this);

    open = false;
    notifyPropertyChanged (MenuIds::open);

    if (self == nullptr || ! isPositiveAndBelow (itemID - 1, static_cast<int> (items.size())))
        return;

    // Held, as what the item does may have the interface built again, which destroys the item
    if (auto* chosen = dynamic_cast<MenuItemComponent*> (items[static_cast<std::size_t> (itemID - 1)].get()))
        if (const auto clicked = chosen->onClick)
            clicked();
}

const ComponentTypeInfo& MenuComponent::getClassTypeInfo()
{
    static const auto info = ComponentTypeBuilder<MenuComponent> (Identifier ("Menu"))
                                 .description ("A popup menu made of the MenuItem, MenuSeparator and Menu elements it holds, shown while it is open.")
                                 .property (MenuIds::open, &MenuComponent::isOpen, &MenuComponent::setOpen, false, "Whether the popup is open. Set it to open the menu: it is false again once an item is chosen or the popup is dismissed.")
                                 .property (MenuIds::text, &MenuComponent::getText, &MenuComponent::setText, String(), "The text naming the menu where it is a submenu.")
                                 .enumeration<Placement> (
                                     MenuIds::placement,
                                     { { "pointer", Placement::pointer },
                                       { "below", Placement::below },
                                       { "above", Placement::above },
                                       { "toRight", Placement::toRight },
                                       { "toLeft", Placement::toLeft } },
                                     &MenuComponent::getPlacement,
                                     &MenuComponent::setPlacement,
                                     "Where the popup opens: at the pointer, or beside the component holding the menu.", "MenuPlacement")
                                 .build();

    return info;
}

} // namespace yup
