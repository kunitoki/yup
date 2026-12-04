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

#include <yup_gui_widgets/yup_gui_widgets.h>

#include <gtest/gtest.h>

using namespace yup;

//==============================================================================
class TreeItemComponentTests : public ::testing::Test
{
protected:
    struct Measured : Component
    {
        std::optional<Size<float>> getContentSize() const override { return Size<float> (80.0f, height); }

        void setHeight (float newHeight)
        {
            height = newHeight;
            contentSizeChanged();
        }

        float height = 30.0f;
    };

    void SetUp() override
    {
        tree = std::make_unique<TreeView>();
        tree->setBounds (0.0f, 0.0f, 300.0f, 240.0f);
        tree->setVisible (true);
        tree->setExpandAnimationTime (0.0);

        sources.setText ("Sources");
        mainFile.setText ("main.cpp");
        utilFile.setText ("util.cpp");
        docs.setText ("Docs");
    }

    /** Shows Sources > [main.cpp, util.cpp] and Docs. */
    void showItems()
    {
        const std::vector<TreeItemComponent*> files { &mainFile, &utilFile };
        sources.setSubItems (files);

        const std::vector<TreeItemComponent*> items { &sources, &docs };
        tree->setItemComponents (items);
    }

    String rowTexts() const
    {
        StringArray texts;

        for (int row = 0; row < tree->getNumRowsInTree(); ++row)
            texts.add (tree->getItemOnRow (row)->getItemText());

        return texts.joinIntoString (" ");
    }

    std::unique_ptr<TreeView> tree;
    TreeItemComponent sources, mainFile, utilFile, docs;
};

//==============================================================================
TEST_F (TreeItemComponentTests, ShowsTheItemsWithTheirSubItems)
{
    sources.setOpen (true);
    showItems();

    // The items are under a root that has no row, each with the sub-items it was given
    EXPECT_FALSE (tree->isRootItemVisible());
    EXPECT_EQ (rowTexts(), String ("Sources main.cpp util.cpp Docs"));
    EXPECT_EQ (sources.getNumSubItems(), 2);

    ASSERT_NE (mainFile.getTreeViewItem(), nullptr);
    EXPECT_EQ (mainFile.getTreeViewItem()->getParentItem(), sources.getTreeViewItem());
    EXPECT_TRUE (sources.getTreeViewItem()->mightContainSubItems());
    EXPECT_FALSE (docs.getTreeViewItem()->mightContainSubItems());

    // A text that changes is the one of the row
    docs.setText ("Documents");
    EXPECT_EQ (rowTexts(), String ("Sources main.cpp util.cpp Documents"));
}

TEST_F (TreeItemComponentTests, OpenFollowsTheComponentAndTheTree)
{
    showItems();
    EXPECT_EQ (rowTexts(), String ("Sources Docs"));

    sources.setOpen (true);
    EXPECT_TRUE (sources.getTreeViewItem()->isOpen());
    EXPECT_EQ (rowTexts(), String ("Sources main.cpp util.cpp Docs"));

    // Closed in the tree, as by its button, the component tells it is
    sources.getTreeViewItem()->setOpen (false);
    EXPECT_FALSE (sources.isOpen());
    EXPECT_EQ (rowTexts(), String ("Sources Docs"));
    EXPECT_FALSE (static_cast<bool> (sources.findProperty (Identifier ("open"))));
}

TEST_F (TreeItemComponentTests, SelectedFollowsTheSelection)
{
    showItems();

    docs.getTreeViewItem()->setSelected (true);
    EXPECT_TRUE (docs.isSelected());
    EXPECT_FALSE (sources.isSelected());

    sources.getTreeViewItem()->setSelected (true);
    EXPECT_FALSE (docs.isSelected());
    EXPECT_TRUE (sources.isSelected());
}

TEST_F (TreeItemComponentTests, KeepsTheRowsOfItemsGivenInAnotherOrder)
{
    sources.setOpen (true);
    showItems();

    auto* sourcesItem = sources.getTreeViewItem();
    auto* utilItem = utilFile.getTreeViewItem();
    utilItem->setSelected (true);

    const std::vector<TreeItemComponent*> turned { &docs, &sources };
    tree->setItemComponents (turned);

    const std::vector<TreeItemComponent*> files { &utilFile, &mainFile };
    sources.setSubItems (files);

    EXPECT_EQ (rowTexts(), String ("Docs Sources util.cpp main.cpp"));
    EXPECT_EQ (sources.getTreeViewItem(), sourcesItem);
    EXPECT_EQ (utilFile.getTreeViewItem(), utilItem);
    EXPECT_TRUE (sources.isOpen());
    EXPECT_TRUE (utilFile.isSelected());

    // An item given no longer is let go of, and one given to another item is shown there
    const std::vector<TreeItemComponent*> one { &mainFile };
    sources.setSubItems (one);
    EXPECT_EQ (rowTexts(), String ("Docs Sources main.cpp"));
    EXPECT_EQ (utilFile.getTreeViewItem(), nullptr);
    EXPECT_EQ (utilFile.getParentComponent(), nullptr);

    docs.setOpen (true);
    docs.setSubItems (one);
    EXPECT_EQ (rowTexts(), String ("Docs main.cpp Sources"));

    // The item it was taken from no longer has it, and leaves it where it is when it is given others
    EXPECT_EQ (sources.getNumSubItems(), 0);
    sources.setSubItems ({});
    EXPECT_EQ (rowTexts(), String ("Docs main.cpp Sources"));
    EXPECT_NE (mainFile.getParentComponent(), nullptr);
    EXPECT_NE (mainFile.getTreeViewItem(), nullptr);
}

TEST_F (TreeItemComponentTests, ShowsWhatAnItemHoldsInItsRow)
{
    Measured content;
    sources.addAndMakeVisible (content);
    showItems();

    // An item holding something is shown in its row, one holding nothing has the look of the tree
    auto* holder = sources.getParentComponent();
    ASSERT_NE (holder, nullptr);
    EXPECT_NE (dynamic_cast<TreeViewRow*> (holder->getParentComponent()), nullptr);
    EXPECT_TRUE (sources.isVisible());
    EXPECT_EQ (dynamic_cast<TreeViewRow*> (docs.getParentComponent()->getParentComponent()), nullptr);

    // A row is as tall as what its item holds needs, and no less than the others
    EXPECT_EQ (tree->getItemBounds (*sources.getTreeViewItem()).getHeight(), 30.0f);
    EXPECT_EQ (tree->getItemBounds (*docs.getTreeViewItem()).getHeight(), tree->getDefaultItemHeight());
    EXPECT_EQ (sources.getHeight(), 30.0f);

    // It follows what the item holds, with nothing to tell the tree
    content.setHeight (60.0f);
    EXPECT_EQ (tree->getItemBounds (*sources.getTreeViewItem()).getHeight(), 60.0f);

    content.setHeight (10.0f);
    EXPECT_EQ (tree->getItemBounds (*sources.getTreeViewItem()).getHeight(), tree->getDefaultItemHeight());

    // Or as tall as the item asks
    sources.setProperty (Identifier ("preferredHeight"), 16.0);
    EXPECT_EQ (tree->getItemBounds (*sources.getTreeViewItem()).getHeight(), 16.0f);
}

TEST_F (TreeItemComponentTests, AClickOnWhatAnItemHoldsSelectsTheItem)
{
    Label name;
    name.setText ("Sources");
    name.setProperty (Identifier ("flexGrow"), 1.0);
    sources.addAndMakeVisible (name);
    showItems();

    ASSERT_GT (name.getWidth(), 0.0f);

    PointerSimulator pointer (*tree);
    pointer.click (tree->getItemBounds (*sources.getTreeViewItem()).getCenter());

    EXPECT_TRUE (sources.isSelected());
}

TEST_F (TreeItemComponentTests, AnItemDeletedLosesItsRow)
{
    auto readme = std::make_unique<TreeItemComponent>();
    readme->setText ("readme");

    const std::vector<TreeItemComponent*> items { &sources, readme.get(), &docs };
    tree->setItemComponents (items);
    EXPECT_EQ (rowTexts(), String ("Sources readme Docs"));

    readme.reset();
    EXPECT_EQ (rowTexts(), String ("Sources Docs"));
}

TEST_F (TreeItemComponentTests, TheTreeGoesBackToOtherItems)
{
    showItems();

    tree->setItems ({ "a", "b", "c" });
    EXPECT_EQ (rowTexts(), String ("a b c"));
    EXPECT_EQ (sources.getTreeViewItem(), nullptr);

    // Given no component, the tree keeps the items it has
    tree->setItemComponents ({});
    EXPECT_EQ (rowTexts(), String ("a b c"));

    const std::vector<TreeItemComponent*> items { &docs };
    tree->setItemComponents (items);
    EXPECT_EQ (rowTexts(), String ("Docs"));
    EXPECT_TRUE (tree->getItems().isEmpty());
}

TEST_F (TreeItemComponentTests, TheItemsOutliveTheTree)
{
    sources.setOpen (true);
    showItems();

    tree.reset();

    EXPECT_EQ (sources.getTreeViewItem(), nullptr);
    EXPECT_EQ (mainFile.getTreeViewItem(), nullptr);
    EXPECT_TRUE (sources.isOpen());
}
