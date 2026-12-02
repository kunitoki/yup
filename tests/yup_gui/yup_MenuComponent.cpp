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


#include <yup_gui/yup_gui.h>

#include <gtest/gtest.h>

using namespace yup;

class MenuComponentTests : public ::testing::Test
{
protected:
    void SetUp() override
    {
        oldTheme = ApplicationTheme::getGlobalTheme();
        theme = new ApplicationTheme();
        ApplicationTheme::setGlobalTheme (theme);

        root.setBounds (0.0f, 0.0f, 400.0f, 300.0f);
        root.setVisible (true);
        host.setBounds (20.0f, 20.0f, 100.0f, 30.0f);
        root.addAndMakeVisible (host);
        host.addAndMakeVisible (menu);

        reset.setText ("Reset");
        learn.setText ("Learn");
        learn.setTicked (true);
        learn.setShortcut ("Ctrl+L");
        hidden.setText ("Hidden");
        more.setText ("More");
        inner.setText ("Inner");

        menu.addAndMakeVisible (reset);
        menu.addAndMakeVisible (separator);
        menu.addAndMakeVisible (learn);
        menu.addChildComponent (hidden);
        menu.addAndMakeVisible (more);
        more.addAndMakeVisible (inner);
    }

    void TearDown() override
    {
        PopupMenu::dismissAllPopups();

        ApplicationTheme::setGlobalTheme (oldTheme.get());
        theme = nullptr;
        oldTheme = nullptr;
    }

    /** Clicks the item of a popup at an index, as the pointer does. */
    static void choose (PopupMenu& popup, int index)
    {
        const auto center = (*(popup.begin() + index))->area.getCenter();
        const auto click = MouseEvent (MouseEvent::leftButton, KeyModifiers(), center).withLastMouseDownPosition (center);

        popup.mouseDown (click);
        popup.mouseUp (click);
    }

    ApplicationTheme::Ptr theme;
    ApplicationTheme::Ptr oldTheme;
    Component root;
    Component host;
    MenuComponent menu;
    MenuItemComponent reset;
    MenuSeparatorComponent separator;
    MenuItemComponent learn;
    MenuItemComponent hidden;
    MenuComponent more;
    MenuItemComponent inner;
};

TEST_F (MenuComponentTests, OpeningShowsAPopupMadeOfTheItemsThatAreVisible)
{
    EXPECT_FALSE (menu.isOpen());
    EXPECT_EQ (menu.getPopupMenu().get(), nullptr);

    learn.setEnabled (false);
    menu.setOpen (true);

    ASSERT_TRUE (menu.isOpen());

    const auto popup = menu.getPopupMenu();
    ASSERT_NE (popup.get(), nullptr);
    EXPECT_TRUE (popup->isBeingShown());
    ASSERT_EQ (popup->getNumItems(), 4);

    const auto item = [&popup] (int index) -> const PopupMenu::Item&
    {
        return **(popup->begin() + index);
    };

    EXPECT_EQ (item (0).text, String ("Reset"));
    EXPECT_TRUE (item (0).isEnabled);
    EXPECT_FALSE (item (0).isTicked);
    EXPECT_TRUE (item (1).isSeparator());
    EXPECT_EQ (item (2).text, String ("Learn"));
    EXPECT_FALSE (item (2).isEnabled);
    EXPECT_TRUE (item (2).isTicked);
    EXPECT_EQ (item (2).shortcutKeyText, String ("Ctrl+L"));

    // A menu inside the menu is a submenu named by its text, holding its own items
    ASSERT_TRUE (item (3).isSubMenu());
    EXPECT_EQ (item (3).text, String ("More"));
    EXPECT_EQ (item (3).subMenu->getNumItems(), 1);

    // Dismissed, the menu is closed again
    popup->dismiss();
    EXPECT_FALSE (menu.isOpen());
    EXPECT_EQ (menu.getPopupMenu().get(), nullptr);
}

TEST_F (MenuComponentTests, TheItemChosenIsClickedAndTheMenuCloses)
{
    int resets = 0, learns = 0;
    bool wasOpenWhenClicked = true;

    reset.onClick = [&]
    {
        ++resets;
        wasOpenWhenClicked = menu.isOpen();
    };

    learn.onClick = [&]
    {
        ++learns;
    };

    menu.setOpen (true);
    ASSERT_NE (menu.getPopupMenu().get(), nullptr);

    choose (*menu.getPopupMenu(), 0);

    EXPECT_EQ (resets, 1);
    EXPECT_EQ (learns, 0);
    EXPECT_FALSE (wasOpenWhenClicked);
    EXPECT_FALSE (menu.isOpen());

    // Opened again, the items are those of the menu as it is now
    reset.setVisible (false);
    menu.setOpen (true);
    ASSERT_NE (menu.getPopupMenu().get(), nullptr);
    EXPECT_EQ (menu.getPopupMenu()->getNumItems(), 3);

    choose (*menu.getPopupMenu(), 1);

    EXPECT_EQ (resets, 1);
    EXPECT_EQ (learns, 1);
}

TEST_F (MenuComponentTests, OpenIsAPropertyThatTellsItsChanges)
{
    struct Listener : ComponentListener
    {
        void componentPropertyChanged (Component&, const Identifier& name) override
        {
            if (name == Identifier ("open"))
                ++changes;
        }

        int changes = 0;
    };

    Listener listener;
    menu.addComponentListener (&listener);

    menu.setProperty ("open", true);
    EXPECT_TRUE (menu.isOpen());
    EXPECT_EQ (listener.changes, 1);

    menu.setProperty ("open", false);
    EXPECT_FALSE (menu.isOpen());
    EXPECT_EQ (listener.changes, 2);

    menu.removeComponentListener (&listener);
}

TEST_F (MenuComponentTests, AMenuInNoComponentAndASubmenuOpenNothing)
{
    MenuComponent loose;
    loose.setOpen (true);
    EXPECT_FALSE (loose.isOpen());

    more.setOpen (true);
    EXPECT_FALSE (more.isOpen());
}

TEST_F (MenuComponentTests, TheElementsOfAMenuTakeNoRoomAndNoPointer)
{
    EXPECT_TRUE (menu.isExcludedFromParentLayout());
    EXPECT_TRUE (reset.isExcludedFromParentLayout());
    EXPECT_TRUE (separator.isExcludedFromParentLayout());

    PointerSimulator pointer (root);
    EXPECT_EQ (pointer.moveTo ({ 30.0f, 30.0f }), &host);

    // They are the `Menu`, `MenuItem` and `MenuSeparator` of documents
    registerBuiltInComponentTypes();

    const auto& registry = ComponentTypeRegistry::getInstance();
    EXPECT_EQ (registry.findType (Identifier ("Menu")), &MenuComponent::getClassTypeInfo());
    EXPECT_EQ (registry.findType (Identifier ("MenuItem")), &MenuItemComponent::getClassTypeInfo());
    EXPECT_EQ (registry.findType (Identifier ("MenuSeparator")), &MenuSeparatorComponent::getClassTypeInfo());
}
