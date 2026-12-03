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

#include "../mocks/yup_gui.h"

#include <gtest/gtest.h>

using namespace yup;

//==============================================================================
class TreeViewTests : public ::testing::Test
{
protected:
    class TestItem : public TreeViewItem
    {
    public:
        explicit TestItem (String name, bool isContainer = false)
            : name (std::move (name))
            , container (isContainer)
        {
            // An item may be made where a destroyed one was
            std::erase (destroyedItems, this);
        }

        ~TestItem() override
        {
            destroyedItems.push_back (this);
        }

        String getItemText() const override { return name; }

        bool hasItemIcon() const override { return paintsIcon; }

        bool mightContainSubItems() const override { return container || TreeViewItem::mightContainSubItems(); }

        void itemOpennessChanged (bool isNowOpen) override
        {
            if (std::find (destroyedItems.begin(), destroyedItems.end(), this) != destroyedItems.end())
            {
                ++numToldOnceDestroyed;
                return;
            }

            ++opennessChangeCount;

            if (! isNowOpen || lazyChildren <= 0 || getNumSubItems() > 0)
                return;

            for (int index = 0; index < lazyChildren; ++index)
            {
                auto child = std::make_unique<TestItem> (name + String (index), lazyChildren > 1);
                child->lazyChildren = lazyChildren - 1;
                addSubItem (std::move (child));
            }

            if (openFirstChild)
                getSubItem (0)->setOpen (true);
        }

        void itemClicked (const MouseEvent& event) override
        {
            ignoreUnused (event);
            ++clickCount;
        }

        void itemSelectionChanged (bool isNowSelected) override
        {
            selectionChanges.push_back (isNowSelected);

            if (onSelectionChange)
                onSelectionChange (isNowSelected);
        }

        void itemEntered() override { ++enteredCount; }

        void itemExited() override
        {
            ++exitedCount;

            if (onExited)
                onExited();
        }

        var getDragSourceDescription() const override
        {
            return draggable ? var (name) : var();
        }

        bool isInterestedInDragSource (const DragAndDropSourceDetails& details) const override
        {
            ignoreUnused (details);
            return acceptsDrops;
        }

        bool canContainDroppedItems() const override
        {
            return takesDropsInside || TreeViewItem::canContainDroppedItems();
        }

        void itemDropped (const DragAndDropSourceDetails& details, int insertIndex) override
        {
            ignoreUnused (details);
            droppedAt.push_back (insertIndex);
        }

        String name;
        bool paintsIcon = false;
        bool container = false;
        int lazyChildren = 0;
        bool openFirstChild = false;
        int opennessChangeCount = 0;
        int clickCount = 0;
        int enteredCount = 0;
        int exitedCount = 0;
        std::function<void()> onExited;
        std::function<void (bool)> onSelectionChange;
        std::vector<bool> selectionChanges;
        bool draggable = true;
        bool acceptsDrops = true;
        bool takesDropsInside = false;
        std::vector<int> droppedAt;
    };

    void SetUp() override
    {
        destroyedItems.clear();
        numToldOnceDestroyed = 0;

        tree = std::make_unique<TreeView>();
        tree->setBounds (0.0f, 0.0f, 300.0f, 240.0f);
        tree->setVisible (true);
        tree->setExpandAnimationTime (0.0);
    }

    static TestItem& add (TreeViewItem& parent, const String& name, bool isContainer = false)
    {
        return static_cast<TestItem&> (parent.addSubItem (std::make_unique<TestItem> (name, isContainer)));
    }

    /** Builds root > [a > [a0, a1], b, c > [c0]] and returns the root. */
    TestItem& buildTree()
    {
        auto root = std::make_unique<TestItem> ("root");
        auto& a = add (*root, "a");
        add (a, "a0");
        add (a, "a1");
        add (*root, "b");
        auto& c = add (*root, "c");
        add (c, "c0");

        auto& result = *root;
        tree->setRootItem (std::move (root));
        return result;
    }

    /** Builds a hidden root holding a number of leaves, named "0", "1"... */
    TestItem& buildFlatTree (int numItems)
    {
        auto root = std::make_unique<TestItem> ("root");

        for (int index = 0; index < numItems; ++index)
            add (*root, String (index));

        auto& result = *root;
        tree->setRootItemVisible (false);
        tree->setRootItem (std::move (root));
        return result;
    }

    TestItem& find (const String& name) const
    {
        std::function<TestItem* (TreeViewItem&)> search = [&] (TreeViewItem& item) -> TestItem*
        {
            if (item.getItemText() == name)
                return static_cast<TestItem*> (&item);

            for (int index = 0; index < item.getNumSubItems(); ++index)
            {
                if (auto* found = search (*item.getSubItem (index)))
                    return found;
            }

            return nullptr;
        };

        auto* found = search (*tree->getRootItem());
        jassert (found != nullptr);
        return *found;
    }

    String rowNames() const
    {
        StringArray names;

        for (int row = 0; row < tree->getNumRowsInTree(); ++row)
            names.add (tree->getItemOnRow (row)->getItemText());

        return names.joinIntoString (",");
    }

    std::vector<TreeViewItem*> itemsNamed (std::initializer_list<const char*> names) const
    {
        std::vector<TreeViewItem*> items;

        for (const auto* name : names)
            items.push_back (&find (name));

        return items;
    }

    ListBox& list() const
    {
        return *dynamic_cast<ListBox*> (tree->getChildComponent (0));
    }

    void runFrames (int count)
    {
        for (int index = 0; index < count; ++index)
            tree->refreshDisplay (1.0 / 60.0);
    }

    /** Moves the mouse (or a finger) to the middle of a row. */
    void hoverRow (int rowIndex, bool isTouch = false)
    {
        auto event = MouseEvent (MouseEvent::noButtons, KeyModifiers(), list().getRowBounds (rowIndex).getCenter());

        if (isTouch)
            event = event.withTouchIndex (0);

        list().mouseMove (event);
    }

    float heightOf (const String& name) const
    {
        return tree->getItemBounds (find (name)).getHeight();
    }

    MouseEvent eventAt (Point<float> position, KeyModifiers modifiers = {}) const
    {
        return MouseEvent (MouseEvent::leftButton, modifiers, position);
    }

    Point<float> centerOf (const String& name) const
    {
        return tree->getItemBounds (find (name)).getCenter();
    }

    void press (int keyCode, KeyModifiers modifiers = {})
    {
        tree->keyDown (KeyPress (keyCode, modifiers), Point<float>());
    }

    DragAndDropSourceDetails dragAt (float y, bool fromThisTree = false) const
    {
        DragAndDropSourceDetails details;
        details.localPosition = { 150.0f, y };

        if (fromThisTree)
            details.sourceComponent = &list();

        return details;
    }

    /** The y of a point at a fraction of a row's height. */
    float rowY (int row, float fraction) const
    {
        return (static_cast<float> (row) + fraction) * tree->getDefaultItemHeight();
    }

    /** Puts a component in a window of its own, and returns the native that sends its frames. */
    static StubComponentNative& makeWindow (Component& component)
    {
        auto* native = new StubComponentNative (component, ComponentNative::defaultFlags);
        yup::ComponentTestHelper<Component>::attachNative (component, native);
        return *native;
    }

    /** Sends frames to a window until nothing in it asks for one, giving up after a second of them. */
    static void runFramesUntilIdle (StubComponentNative& native)
    {
        for (int frame = 0; frame < 60 && native.hasFrameListeners(); ++frame)
            native.callFrameListeners (1.0 / 60.0);
    }

    std::unique_ptr<TreeView> tree;

    inline static std::vector<const TreeViewItem*> destroyedItems;
    inline static int numToldOnceDestroyed = 0;
};

//==============================================================================
TEST_F (TreeViewTests, IsNotOpaqueBecauseTheListPaints)
{
    EXPECT_FALSE (tree->isOpaque());
}

TEST_F (TreeViewTests, EmptyTreeHasNoRows)
{
    EXPECT_EQ (0, tree->getNumRowsInTree());
    EXPECT_EQ (nullptr, tree->getItemOnRow (0));
    EXPECT_EQ (nullptr, tree->getRootItem());
}

TEST_F (TreeViewTests, ClosedRootIsTheOnlyRow)
{
    auto& root = buildTree();

    EXPECT_EQ ("root", rowNames());
    EXPECT_EQ (tree.get(), root.getOwnerView());
    EXPECT_EQ (tree.get(), find ("c0").getOwnerView());
    EXPECT_EQ (0, tree->getRowOf (root));
    EXPECT_EQ (-1, tree->getRowOf (find ("a")));
}

TEST_F (TreeViewTests, OpeningShowsSubItemsDepthFirst)
{
    auto& root = buildTree();

    root.setOpen (true);
    EXPECT_EQ ("root,a,b,c", rowNames());

    find ("a").setOpen (true);
    EXPECT_EQ ("root,a,a0,a1,b,c", rowNames());
    EXPECT_EQ (4, tree->getRowOf (find ("b")));
    EXPECT_EQ (-1, tree->getRowOf (find ("c0")));
}

TEST_F (TreeViewTests, ClosingRemovesTheWholeRun)
{
    auto& root = buildTree();
    root.setOpen (true);
    find ("a").setOpen (true);

    root.setOpen (false);

    EXPECT_EQ ("root", rowNames());
    EXPECT_TRUE (find ("a").isOpen());

    root.setOpen (true);
    EXPECT_EQ ("root,a,a0,a1,b,c", rowNames());
}

TEST_F (TreeViewTests, HiddenRootShowsItsSubItemsAtTheTop)
{
    auto& root = buildTree();

    tree->setRootItemVisible (false);

    EXPECT_TRUE (root.isOpen());
    EXPECT_EQ ("a,b,c", rowNames());
    EXPECT_EQ (-1, tree->getRowOf (root));

    auto* row = dynamic_cast<TreeViewRow*> (list().getComponentForRow (0));
    ASSERT_NE (nullptr, row);
    EXPECT_EQ (0, row->getDepth());
    EXPECT_EQ ("a", row->getItemText());

    tree->setRootItemVisible (true);
    EXPECT_EQ ("root,a,b,c", rowNames());
}

TEST_F (TreeViewTests, FillsItselfFromThePathsOfItsItems)
{
    const StringArray paths { "Sources/main.cpp", "Sources/Editor.cpp", "Resources/ui.yui", "README.md" };

    tree->setItems (paths);

    // An item is made for each level no path named before, under a root that has no row, and those holding others are open
    EXPECT_FALSE (tree->isRootItemVisible());
    EXPECT_EQ ("Sources,main.cpp,Editor.cpp,Resources,ui.yui,README.md", rowNames());

    auto* root = tree->getRootItem();
    ASSERT_NE (nullptr, root);
    ASSERT_EQ (3, root->getNumSubItems());
    EXPECT_EQ (2, root->getSubItem (0)->getNumSubItems());
    EXPECT_TRUE (root->getSubItem (0)->isOpen());
    EXPECT_FALSE (root->getSubItem (2)->mightContainSubItems());

    // The paths are a property, which a document writes
    EXPECT_EQ (paths, tree->getItems());
    Array<var> others;
    others.add ("One");
    others.add ("Two/Three");
    tree->setProperty (Identifier ("items"), others);
    EXPECT_EQ ("One,Two,Three", rowNames());

    // A root set another way is not one of paths
    buildTree();
    EXPECT_TRUE (tree->getItems().isEmpty());
}

TEST_F (TreeViewTests, TellsItsItemsChangedWhenAnotherRootReplacesTheOneMadeFromPaths)
{
    struct ItemsListener : ComponentListener
    {
        void componentPropertyChanged (Component&, const Identifier& name) override
        {
            if (name == Identifier ("items"))
                ++numChanges;
        }

        int numChanges = 0;
    };

    ItemsListener listener;
    tree->addComponentListener (&listener);

    tree->setItems (StringArray { "Sources/main.cpp", "README.md" });
    EXPECT_EQ (listener.numChanges, 1);

    // The paths are no longer what the tree shows, which is told to what reads them
    tree->setRootItem (std::make_unique<TestItem> ("root", true));
    EXPECT_TRUE (tree->getItems().isEmpty());
    EXPECT_EQ (listener.numChanges, 2);

    // A root replacing one set that way leaves the items as they were: none
    tree->setRootItem (nullptr);
    EXPECT_EQ (listener.numChanges, 2);

    // Paths replacing others are told once
    tree->setItems (StringArray { "One" });
    tree->setItems (StringArray { "One", "Two" });
    EXPECT_EQ (listener.numChanges, 4);

    tree->removeComponentListener (&listener);
}

TEST_F (TreeViewTests, RowsMakeRoomForItemsThatPaintAnIcon)
{
    buildFlatTree (2);
    find ("0").paintsIcon = true;
    find ("0").itemChanged();

    auto* withIcon = dynamic_cast<TreeViewRow*> (list().getComponentForRow (0));
    auto* withoutIcon = dynamic_cast<TreeViewRow*> (list().getComponentForRow (1));
    ASSERT_NE (nullptr, withIcon);
    ASSERT_NE (nullptr, withoutIcon);

    EXPECT_TRUE (withIcon->hasItemIcon());
    EXPECT_FALSE (withIcon->getIconBounds().isEmpty());
    EXPECT_GE (withIcon->getTextBounds().getX(), withIcon->getIconBounds().getRight());

    EXPECT_FALSE (withoutIcon->hasItemIcon());
    EXPECT_TRUE (withoutIcon->getIconBounds().isEmpty());
    EXPECT_LT (withoutIcon->getTextBounds().getX(), withIcon->getTextBounds().getX());
}

TEST_F (TreeViewTests, AnItemThatStopsPaintingAnIconGivesTheSpaceBack)
{
    buildFlatTree (1);
    auto& item = find ("0");
    item.paintsIcon = true;
    item.itemChanged();

    item.paintsIcon = false;
    item.itemChanged();

    auto* row = dynamic_cast<TreeViewRow*> (list().getComponentForRow (0));
    ASSERT_NE (nullptr, row);
    EXPECT_TRUE (row->getIconBounds().isEmpty());
}

TEST_F (TreeViewTests, TheMouseEntersAndExitsItems)
{
    buildFlatTree (3);

    std::vector<String> events;
    tree->onItemEntered = [&] (TreeViewItem& item) { events.push_back ("enter " + item.getItemText()); };
    tree->onItemExited = [&] (TreeViewItem& item) { events.push_back ("exit " + item.getItemText()); };

    hoverRow (0);
    EXPECT_EQ (&find ("0"), tree->getHoveredItem());
    EXPECT_TRUE (find ("0").isHovered());
    EXPECT_EQ (1, find ("0").enteredCount);

    auto* row = dynamic_cast<TreeViewRow*> (list().getComponentForRow (0));
    ASSERT_NE (nullptr, row);
    EXPECT_TRUE (row->isItemHovered());

    // Moving within the same row reports nothing new.
    list().mouseMove (MouseEvent (MouseEvent::noButtons, KeyModifiers(), list().getRowBounds (0).getCenter().translated (10.0f, 0.0f)));
    EXPECT_EQ (1, find ("0").enteredCount);

    hoverRow (1);
    EXPECT_EQ (1, find ("0").exitedCount);
    EXPECT_FALSE (find ("0").isHovered());
    EXPECT_FALSE (row->isItemHovered());
    EXPECT_EQ (1, find ("1").enteredCount);

    list().mouseExit (MouseEvent (MouseEvent::noButtons, KeyModifiers(), Point<float> (-10.0f, -10.0f)));
    EXPECT_EQ (nullptr, tree->getHoveredItem());
    EXPECT_EQ (1, find ("1").exitedCount);

    EXPECT_EQ ((std::vector<String> { "enter 0", "exit 0", "enter 1", "exit 1" }), events);
}

TEST_F (TreeViewTests, MovingOntoARowsOwnChildKeepsTheItemHovered)
{
    buildFlatTree (3);
    hoverRow (1);

    // The list loses the mouse to a component inside the row, but the pointer is still over the item.
    list().mouseExit (MouseEvent (MouseEvent::noButtons, KeyModifiers(), list().getRowBounds (1).getCenter()));

    EXPECT_EQ (&find ("1"), tree->getHoveredItem());
    EXPECT_EQ (0, find ("1").exitedCount);
}

TEST_F (TreeViewTests, TouchDoesNotHoverItems)
{
    buildFlatTree (3);

    hoverRow (0, true);

    EXPECT_EQ (nullptr, tree->getHoveredItem());
    EXPECT_EQ (0, find ("0").enteredCount);
}

TEST_F (TreeViewTests, RemovingTheHoveredItemForgetsItWithoutNotifying)
{
    auto& root = buildFlatTree (3);
    hoverRow (1);

    root.removeSubItem (1);

    EXPECT_EQ (nullptr, tree->getHoveredItem());

    hoverRow (0);
    EXPECT_EQ (&find ("0"), tree->getHoveredItem());
}

TEST_F (TreeViewTests, AnItemMayRemoveItselfWhenTheMouseLeavesIt)
{
    auto& root = buildFlatTree (3);
    int exitCallbacks = 0;
    tree->onItemExited = [&] (TreeViewItem&) { ++exitCallbacks; };

    hoverRow (1);
    find ("1").onExited = [&root] { root.removeSubItem (1); };

    hoverRow (0);

    // The item is gone, so the view does not report it; the item now under the mouse is entered.
    EXPECT_EQ (0, exitCallbacks);
    EXPECT_EQ (2, root.getNumSubItems());
    EXPECT_EQ (&find ("0"), tree->getHoveredItem());
    EXPECT_EQ (1, find ("0").enteredCount);
}

TEST_F (TreeViewTests, WheelScrollingUpdatesTheHoveredItem)
{
    buildFlatTree (50);
    hoverRow (0);
    ASSERT_EQ (&find ("0"), tree->getHoveredItem());

    const auto position = list().getRowBounds (0).getCenter();
    const MouseEvent event (MouseEvent::noButtons, KeyModifiers(), position);

    list().mouseWheel (event, MouseWheelData (0.0f, -1.0f));

    if (tree->getScrollPosition() == 0.0f)
        list().mouseWheel (event, MouseWheelData (0.0f, 1.0f));

    ASSERT_GT (tree->getScrollPosition(), 0.0f);
    EXPECT_NE (&find ("0"), tree->getHoveredItem());
    EXPECT_EQ (tree->getItemAt (position), tree->getHoveredItem());
}

TEST_F (TreeViewTests, SettingANewRootForgetsTheHoveredItem)
{
    buildFlatTree (3);
    hoverRow (0);

    buildFlatTree (2);

    EXPECT_EQ (nullptr, tree->getHoveredItem());
}

TEST_F (TreeViewTests, HiddenRootIsOpenedWhenSet)
{
    tree->setRootItemVisible (false);

    auto root = std::make_unique<TestItem> ("r", true);
    root->lazyChildren = 2;
    tree->setRootItem (std::move (root));

    EXPECT_EQ ("r0,r1", rowNames());
}

TEST_F (TreeViewTests, AddingUnderAnOpenParentInsertsRows)
{
    auto& root = buildTree();
    root.setOpen (true);
    auto& a = find ("a");
    a.setOpen (true);

    add (a, "a2");
    EXPECT_EQ ("root,a,a0,a1,a2,b,c", rowNames());

    root.addSubItem (std::make_unique<TestItem> ("first"), 0);
    EXPECT_EQ ("root,first,a,a0,a1,a2,b,c", rowNames());

    auto branch = std::make_unique<TestItem> ("d");
    add (*branch, "d0");
    branch->setOpen (true);
    root.addSubItem (std::move (branch));
    EXPECT_EQ ("root,first,a,a0,a1,a2,b,c,d,d0", rowNames());
}

TEST_F (TreeViewTests, AddingUnderAClosedParentAddsNoRows)
{
    auto& root = buildTree();
    root.setOpen (true);

    add (find ("c"), "c1");

    EXPECT_EQ ("root,a,b,c", rowNames());
    EXPECT_EQ (2, find ("c").getNumSubItems());
}

TEST_F (TreeViewTests, RemovingRemovesTheItemAndItsRun)
{
    auto& root = buildTree();
    root.setOpen (true);
    find ("a").setOpen (true);

    auto removed = root.removeSubItem (0);

    EXPECT_EQ ("root,b,c", rowNames());
    EXPECT_EQ (nullptr, removed->getOwnerView());
    EXPECT_EQ (-1, tree->getRowOf (*removed));
}

TEST_F (TreeViewTests, ClearingSubItemsRemovesTheirRows)
{
    auto& root = buildTree();
    root.setOpen (true);
    find ("a").setOpen (true);

    root.clearSubItems();

    EXPECT_EQ ("root", rowNames());
}

TEST_F (TreeViewTests, MovingALeafKeepsItsSelection)
{
    auto& root = buildTree();
    root.setOpen (true);
    auto& b = find ("b");
    b.setSelected (true);

    root.moveSubItem (1, 0);

    EXPECT_EQ ("root,b,a,c", rowNames());
    EXPECT_TRUE (b.isSelected());
    EXPECT_EQ (1, tree->getNumSelectedItems());
}

TEST_F (TreeViewTests, MovingABranchMovesItsRunAndSelection)
{
    auto& root = buildTree();
    root.setOpen (true);
    find ("a").setOpen (true);
    auto& a0 = find ("a0");
    a0.setSelected (true);

    int selectionChanges = 0;
    tree->onSelectionChanged = [&] { ++selectionChanges; };

    root.moveSubItem (0, 2);

    EXPECT_EQ ("root,b,c,a,a0,a1", rowNames());
    EXPECT_TRUE (a0.isSelected());
    EXPECT_EQ (1, tree->getNumSelectedItems());
    EXPECT_EQ (0, selectionChanges);
}

TEST_F (TreeViewTests, LazySubItemsAreInsertedOnce)
{
    auto root = std::make_unique<TestItem> ("r", true);
    root->lazyChildren = 3;
    auto& rootRef = *root;
    tree->setRootItem (std::move (root));

    rootRef.setOpen (true);

    EXPECT_EQ ("r,r0,r1,r2", rowNames());
    EXPECT_EQ (1, rootRef.opennessChangeCount);

    find ("r1").setOpen (true);
    EXPECT_EQ ("r,r0,r1,r10,r11,r2", rowNames());
}

TEST_F (TreeViewTests, LazyItemsCanOpenTheirOwnSubItems)
{
    auto root = std::make_unique<TestItem> ("r", true);
    root->lazyChildren = 2;
    root->openFirstChild = true;
    auto& rootRef = *root;
    tree->setRootItem (std::move (root));

    rootRef.setOpen (true);

    EXPECT_EQ ("r,r0,r00,r1", rowNames());
}

TEST_F (TreeViewTests, ReplacingTheRootClearsTheSelection)
{
    auto& root = buildTree();
    root.setSelected (true);

    int selectionChanges = 0;
    tree->onSelectionChanged = [&] { ++selectionChanges; };

    tree->setRootItem (std::make_unique<TestItem> ("other"));

    EXPECT_EQ ("other", rowNames());
    EXPECT_EQ (0, tree->getNumSelectedItems());
    EXPECT_EQ (1, selectionChanges);
}

//==============================================================================
TEST_F (TreeViewTests, CollapsingMovesTheSelectionToTheItem)
{
    auto& root = buildTree();
    root.setOpen (true);
    auto& a = find ("a");
    a.setOpen (true);
    auto& a1 = find ("a1");
    a1.setSelected (true);

    int selectionChanges = 0;
    tree->onSelectionChanged = [&] { ++selectionChanges; };

    a.setOpen (false);

    EXPECT_EQ ("root,a,b,c", rowNames());
    EXPECT_TRUE (a.isSelected());
    EXPECT_FALSE (a1.isSelected());
    EXPECT_EQ (1, list().getCurrentRow());
    EXPECT_EQ (1, selectionChanges);
    EXPECT_EQ ((std::vector<bool> { true, false }), a1.selectionChanges);
    EXPECT_EQ ((std::vector<bool> { true }), a.selectionChanges);
}

TEST_F (TreeViewTests, MultipleSelectionSurvivesExpanding)
{
    tree->setSelectionMode (ListBox::SelectionMode::multiple);

    auto& root = buildTree();
    root.setOpen (true);
    find ("b").setSelected (true);
    find ("c").setSelected (true, false);

    find ("a").setOpen (true);

    EXPECT_EQ (itemsNamed ({ "b", "c" }), tree->getSelectedItems());
}

TEST_F (TreeViewTests, CollapsingKeepsSelectionOutsideTheRun)
{
    tree->setSelectionMode (ListBox::SelectionMode::multiple);

    auto& root = buildTree();
    root.setOpen (true);
    find ("a").setOpen (true);
    find ("a0").setSelected (true);
    find ("c").setSelected (true, false);

    find ("a").setOpen (false);

    EXPECT_EQ (itemsNamed ({ "a", "c" }), tree->getSelectedItems());
}

TEST_F (TreeViewTests, SelectionCallbacksReportTheItems)
{
    auto& root = buildTree();
    root.setOpen (true);
    auto& b = find ("b");
    auto& c = find ("c");

    int selectionChanges = 0;
    tree->onSelectionChanged = [&] { ++selectionChanges; };

    b.setSelected (true);
    c.setSelected (true);
    tree->clearSelectedItems();

    EXPECT_EQ ((std::vector<bool> { true, false }), b.selectionChanges);
    EXPECT_EQ ((std::vector<bool> { true, false }), c.selectionChanges);
    EXPECT_EQ (3, selectionChanges);
}

TEST_F (TreeViewTests, TurningSelectionOffReportsTheDeselection)
{
    auto& root = buildTree();
    root.setOpen (true);
    auto& b = find ("b");
    b.setSelected (true);

    int selectionChanges = 0;
    tree->onSelectionChanged = [&] { ++selectionChanges; };

    tree->setSelectionMode (ListBox::SelectionMode::none);

    EXPECT_EQ (0, tree->getNumSelectedItems());
    EXPECT_EQ ((std::vector<bool> { true, false }), b.selectionChanges);
    EXPECT_EQ (1, selectionChanges);
}

TEST_F (TreeViewTests, AnItemToldItIsNoLongerSelectedMayRemoveTheOneToBeToldItIs)
{
    auto& root = buildTree();
    root.setOpen (true);
    auto& b = find ("b");
    auto& c = find ("c");
    b.setSelected (true);

    std::unique_ptr<TreeViewItem> removed;

    b.onSelectionChange = [&] (bool isNowSelected)
    {
        if (! isNowSelected)
            removed = root.removeSubItem (2);
    };

    c.setSelected (true, true);

    // Removed before it was told it is selected, it is told nothing
    ASSERT_EQ (removed.get(), &c);
    EXPECT_TRUE (c.selectionChanges.empty());
    EXPECT_EQ (0, tree->getNumSelectedItems());
    EXPECT_EQ ("root,a,b", rowNames());
}

TEST_F (TreeViewTests, AnItemToldItIsNoLongerSelectedMayRemoveAnotherToBeToldTheSame)
{
    auto& root = buildTree();
    root.setOpen (true);
    tree->setSelectionMode (ListBox::SelectionMode::multiple);

    auto& b = find ("b");
    auto& c = find ("c");
    b.setSelected (true, false);
    c.setSelected (true, false);
    ASSERT_EQ (2, tree->getNumSelectedItems());

    std::unique_ptr<TreeViewItem> removed;

    b.onSelectionChange = [&] (bool isNowSelected)
    {
        if (! isNowSelected)
            removed = root.removeSubItem (2);
    };

    std::vector<bool> wasInTheTreeWhenTold;

    c.onSelectionChange = [&] (bool)
    {
        wasInTheTreeWhenTold.push_back (c.getOwnerView() != nullptr);
    };

    tree->clearSelectedItems();

    // It is told while it is still an item of the tree, and once
    ASSERT_EQ (removed.get(), &c);
    EXPECT_EQ ((std::vector<bool> { true, false }), c.selectionChanges);
    EXPECT_EQ ((std::vector<bool> { true }), wasInTheTreeWhenTold);
}

TEST_F (TreeViewTests, AnItemDeselectedBeforeItIsToldItIsSelectedIsToldNothing)
{
    auto& root = buildTree();
    root.setOpen (true);
    auto& b = find ("b");
    auto& c = find ("c");
    b.setSelected (true);

    int selectionChanges = 0;
    tree->onSelectionChanged = [&] { ++selectionChanges; };

    b.onSelectionChange = [&] (bool isNowSelected)
    {
        if (! isNowSelected)
            tree->clearSelectedItems();
    };

    c.setSelected (true, true);

    EXPECT_EQ (0, tree->getNumSelectedItems());
    EXPECT_EQ ((std::vector<bool> { true, false }), b.selectionChanges);
    EXPECT_TRUE (c.selectionChanges.empty());
    EXPECT_EQ (1, selectionChanges);
}

TEST_F (TreeViewTests, AnItemBeingRemovedMayRemoveAnotherWhenToldItIsNoLongerSelected)
{
    auto& root = buildTree();
    root.setOpen (true);
    auto& b = find ("b");
    b.setSelected (true);

    std::unique_ptr<TreeViewItem> first;

    b.onSelectionChange = [&] (bool isNowSelected)
    {
        if (! isNowSelected)
            first = root.removeSubItem (0);
    };

    const auto removed = root.removeSubItem (1);

    // The one asked for is the one removed, wherever the other left it
    EXPECT_EQ (removed.get(), &b);
    ASSERT_NE (first, nullptr);
    EXPECT_EQ (first->getItemText(), "a");
    EXPECT_EQ ("root,c", rowNames());
}

TEST_F (TreeViewTests, AnItemToldItIsNoLongerSelectedMayDeleteTheItemClosingOverIt)
{
    auto& root = buildTree();
    root.setOpen (true);
    auto& a = find ("a");
    a.setOpen (true);

    auto& a0 = find ("a0");
    a0.setSelected (true);

    // Closing its parent moves the selection there, which the item answers by deleting the parent with itself
    a0.onSelectionChange = [&] (bool isNowSelected)
    {
        if (! isNowSelected)
            root.removeSubItem (0);
    };

    a.setOpen (false);

    EXPECT_EQ (0, numToldOnceDestroyed);
    EXPECT_EQ ("root,b,c", rowNames());
    EXPECT_EQ (0, tree->getNumSelectedItems());
}

TEST_F (TreeViewTests, AnItemToldItIsNoLongerSelectedMayReplaceTheRoot)
{
    auto& root = buildTree();
    root.setOpen (true);
    tree->setSelectionMode (ListBox::SelectionMode::multiple);

    auto& b = find ("b");
    auto& c = find ("c");
    b.setSelected (true, false);
    c.setSelected (true, false);

    int selectionChanges = 0;
    tree->onSelectionChanged = [&] { ++selectionChanges; };

    b.onSelectionChange = [&] (bool isNowSelected)
    {
        if (! isNowSelected)
            tree->setRootItem (std::make_unique<TestItem> ("other"));
    };

    tree->clearSelectedItems();

    EXPECT_EQ ("other", rowNames());
    EXPECT_EQ (0, tree->getNumSelectedItems());
    EXPECT_EQ (1, selectionChanges);
}

TEST_F (TreeViewTests, HiddenItemsCannotBeSelected)
{
    buildTree();

    find ("a0").setSelected (true);

    EXPECT_EQ (0, tree->getNumSelectedItems());
}

//==============================================================================
TEST_F (TreeViewTests, RightOpensThenMovesToTheFirstSubItem)
{
    auto& root = buildTree();
    root.setOpen (true);
    auto& a = find ("a");
    a.setSelected (true);

    press (KeyPress::rightKey);
    EXPECT_TRUE (a.isOpen());
    EXPECT_TRUE (a.isSelected());

    press (KeyPress::rightKey);
    EXPECT_TRUE (find ("a0").isSelected());

    // A leaf ignores Right.
    press (KeyPress::rightKey);
    EXPECT_TRUE (find ("a0").isSelected());
}

TEST_F (TreeViewTests, LeftMovesToTheParentThenCloses)
{
    auto& root = buildTree();
    root.setOpen (true);
    auto& a = find ("a");
    a.setOpen (true);
    find ("a0").setSelected (true);

    press (KeyPress::leftKey);
    EXPECT_TRUE (a.isSelected());
    EXPECT_TRUE (a.isOpen());

    press (KeyPress::leftKey);
    EXPECT_FALSE (a.isOpen());
    EXPECT_TRUE (a.isSelected());

    press (KeyPress::leftKey);
    EXPECT_TRUE (root.isSelected());
}

TEST_F (TreeViewTests, AltRightOpensTheWholeBranch)
{
    auto& root = buildTree();
    root.setSelected (true);

    press (KeyPress::rightKey, KeyModifiers (KeyModifiers::altMask));

    EXPECT_EQ ("root,a,a0,a1,b,c,c0", rowNames());
    EXPECT_TRUE (root.isSelected());

    press (KeyPress::leftKey, KeyModifiers (KeyModifiers::altMask));

    EXPECT_EQ ("root", rowNames());
    EXPECT_FALSE (find ("a").isOpen());
}

TEST_F (TreeViewTests, OtherKeysReachTheList)
{
    auto& root = buildTree();
    root.setOpen (true);
    find ("a").setSelected (true);

    press (KeyPress::downKey);

    EXPECT_TRUE (find ("b").isSelected());
}

TEST_F (TreeViewTests, ReturnAndDeleteReportItems)
{
    tree->setSelectionMode (ListBox::SelectionMode::multiple);

    auto& root = buildTree();
    root.setOpen (true);
    find ("a").setSelected (true);
    find ("c").setSelected (true, false);

    TreeViewItem* returned = nullptr;
    std::vector<TreeViewItem*> deleted;
    tree->onReturnKeyPressed = [&] (TreeViewItem& item) { returned = &item; };
    tree->onDeleteKeyPressed = [&] (std::vector<TreeViewItem*> items) { deleted = items; };

    press (KeyPress::enterKey);
    press (KeyPress::deleteKey);

    EXPECT_EQ (&find ("c"), returned);
    EXPECT_EQ (itemsNamed ({ "a", "c" }), deleted);
}

//==============================================================================
TEST_F (TreeViewTests, ClickSelectsAndReportsTheItem)
{
    auto& root = buildTree();
    root.setOpen (true);
    auto& b = find ("b");

    TreeViewItem* clicked = nullptr;
    tree->onItemClicked = [&] (TreeViewItem& item) { clicked = &item; };

    list().mouseDown (eventAt (centerOf ("b")));

    EXPECT_EQ (1, b.clickCount);
    EXPECT_EQ (&b, clicked);
    EXPECT_TRUE (b.isSelected());
}

TEST_F (TreeViewTests, DoubleClickTogglesTheItem)
{
    auto& root = buildTree();
    root.setOpen (true);
    auto& a = find ("a");

    TreeViewItem* doubleClicked = nullptr;
    tree->onItemDoubleClicked = [&] (TreeViewItem& item) { doubleClicked = &item; };

    list().mouseDoubleClick (eventAt (centerOf ("a")));
    EXPECT_TRUE (a.isOpen());
    EXPECT_EQ (&a, doubleClicked);

    list().mouseDoubleClick (eventAt (centerOf ("a")));
    EXPECT_FALSE (a.isOpen());
}

TEST_F (TreeViewTests, DisclosureClickTogglesWithoutSelecting)
{
    auto& root = buildTree();
    root.setOpen (true);
    auto& a = find ("a");

    // Row "a" is at depth 1, so its disclosure button spans the second indent column.
    const Point<float> disclosure { tree->getIndentSize() * 1.5f, centerOf ("a").getY() };
    auto* hit = tree->findComponentAtForMouseEvent (disclosure);

    ASSERT_NE (nullptr, hit);
    EXPECT_NE (&list(), hit);

    hit->mouseDown (eventAt (disclosure));

    EXPECT_TRUE (a.isOpen());
    EXPECT_FALSE (a.isSelected());

    // A press on the text falls through to the list.
    EXPECT_EQ (&list(), tree->findComponentAtForMouseEvent (centerOf ("a")));
}

TEST_F (TreeViewTests, LeavesHaveNoDisclosureButton)
{
    auto& root = buildTree();
    root.setOpen (true);

    const Point<float> disclosure { tree->getIndentSize() * 1.5f, centerOf ("b").getY() };

    EXPECT_EQ (&list(), tree->findComponentAtForMouseEvent (disclosure));
}

TEST_F (TreeViewTests, ItemsCanBeFoundAndScrolledTo)
{
    auto& root = buildFlatTree (50);

    EXPECT_EQ (root.getSubItem (2), tree->getItemAt ({ 50.0f, rowY (2, 0.5f) }));

    tree->scrollToItem (*root.getSubItem (40));

    EXPECT_GT (tree->getScrollPosition(), 0.0f);
    EXPECT_TRUE (tree->getLocalBounds().contains (tree->getItemBounds (*root.getSubItem (40))));
}

//==============================================================================
TEST_F (TreeViewTests, ExpandingRowsGrowFromNothing)
{
    auto& root = buildTree();
    root.setOpen (true);
    tree->setExpandAnimationTime (0.2);

    find ("a").setOpen (true);

    EXPECT_EQ ("root,a,a0,a1,b,c", rowNames());
    EXPECT_LT (heightOf ("a0"), 1.0f);

    runFrames (3);
    EXPECT_GT (heightOf ("a0"), 1.0f);
    EXPECT_LT (heightOf ("a0"), 24.0f);

    runFrames (20);
    EXPECT_FLOAT_EQ (24.0f, heightOf ("a0"));
    EXPECT_FLOAT_EQ (24.0f, heightOf ("b"));
}

TEST_F (TreeViewTests, CollapsingRemovesTheRowsAtTheEnd)
{
    auto& root = buildTree();
    root.setOpen (true);
    find ("a").setOpen (true);
    tree->setExpandAnimationTime (0.2);

    find ("a").setOpen (false);

    EXPECT_EQ ("root,a,a0,a1,b,c", rowNames());

    runFrames (3);
    EXPECT_EQ ("root,a,a0,a1,b,c", rowNames());
    EXPECT_LT (heightOf ("a0"), 24.0f);

    runFrames (20);
    EXPECT_EQ ("root,a,b,c", rowNames());
}

TEST_F (TreeViewTests, ReversingMidAnimationFlipsDirection)
{
    auto& root = buildTree();
    root.setOpen (true);
    tree->setExpandAnimationTime (0.2);
    auto& a = find ("a");

    a.setOpen (true);
    runFrames (4);
    const auto grown = heightOf ("a0");

    a.setOpen (false);
    EXPECT_NEAR (grown, heightOf ("a0"), 0.01f);

    runFrames (1);
    EXPECT_LT (heightOf ("a0"), grown);
    EXPECT_EQ ("root,a,a0,a1,b,c", rowNames());

    runFrames (30);
    EXPECT_EQ ("root,a,b,c", rowNames());
}

TEST_F (TreeViewTests, PressDuringAnAnimationHitsTheRowUnderThePointer)
{
    auto& root = buildTree();
    root.setOpen (true);
    tree->setExpandAnimationTime (0.2);

    find ("a").setOpen (true);
    runFrames (2);

    list().mouseDown (eventAt (centerOf ("b")));

    EXPECT_TRUE (find ("b").isSelected());
    EXPECT_FLOAT_EQ (24.0f, heightOf ("a0"));
}

TEST_F (TreeViewTests, LargeRunsOpenInstantly)
{
    auto& root = buildTree();
    root.setOpen (true);
    auto& b = find ("b");

    for (int index = 0; index < 30; ++index)
        add (b, "b" + String (index));

    tree->setExpandAnimationTime (0.2);
    b.setOpen (true);

    EXPECT_FLOAT_EQ (24.0f, heightOf ("b0"));
}

TEST_F (TreeViewTests, StructuralChangesFinishTheAnimation)
{
    auto& root = buildTree();
    root.setOpen (true);
    tree->setExpandAnimationTime (0.2);

    find ("a").setOpen (true);
    add (root, "d");

    EXPECT_FLOAT_EQ (24.0f, heightOf ("a0"));
    EXPECT_EQ ("root,a,a0,a1,b,c,d", rowNames());
}

//==============================================================================
TEST_F (TreeViewTests, DropInTheTopQuarterInsertsBefore)
{
    auto& root = buildTree();
    root.setOpen (true);
    find ("a").setOpen (true);

    // Rows: root, a, a0, a1, b, c
    EXPECT_TRUE (tree->itemDropped (dragAt (rowY (4, 0.1f))));
    EXPECT_EQ ((std::vector<int> { 1 }), root.droppedAt);
}

TEST_F (TreeViewTests, DropInTheBottomQuarterInsertsAfter)
{
    auto& root = buildTree();
    root.setOpen (true);
    find ("a").setOpen (true);

    EXPECT_TRUE (tree->itemDropped (dragAt (rowY (4, 0.9f))));
    EXPECT_EQ ((std::vector<int> { 2 }), root.droppedAt);
}

TEST_F (TreeViewTests, DropInTheMiddleOfAContainerInsertsInto)
{
    auto& root = buildTree();
    root.setOpen (true);

    EXPECT_TRUE (tree->itemDropped (dragAt (rowY (3, 0.5f))));
    EXPECT_EQ ((std::vector<int> { 1 }), find ("c").droppedAt);
    EXPECT_TRUE (root.droppedAt.empty());
}

TEST_F (TreeViewTests, DropInTheMiddleOfALeafPicksTheNearestSide)
{
    auto& root = buildTree();
    root.setOpen (true);

    tree->itemDropped (dragAt (rowY (2, 0.4f)));
    tree->itemDropped (dragAt (rowY (2, 0.6f)));

    EXPECT_EQ ((std::vector<int> { 1, 2 }), root.droppedAt);
}

TEST_F (TreeViewTests, DropInTheMiddleOfALeafTakingDropsInsertsIntoIt)
{
    auto& root = buildTree();
    root.setOpen (true);

    find ("b").takesDropsInside = true;

    EXPECT_TRUE (tree->itemDropped (dragAt (rowY (2, 0.5f))));
    EXPECT_EQ ((std::vector<int> { 0 }), find ("b").droppedAt);
    EXPECT_TRUE (root.droppedAt.empty());
}

TEST_F (TreeViewTests, DropBelowAnOpenItemInsertsItsFirstSubItem)
{
    auto& root = buildTree();
    root.setOpen (true);
    find ("a").setOpen (true);

    tree->itemDropped (dragAt (rowY (1, 0.9f)));

    EXPECT_EQ ((std::vector<int> { 0 }), find ("a").droppedAt);
}

TEST_F (TreeViewTests, DropOnTheRootRowOrPastTheRowsAppendsToTheRoot)
{
    auto& root = buildTree();
    root.setOpen (true);

    tree->itemDropped (dragAt (rowY (0, 0.1f)));
    tree->itemDropped (dragAt (rowY (7, 0.5f)));

    EXPECT_EQ ((std::vector<int> { 3, 3 }), root.droppedAt);
}

TEST_F (TreeViewTests, DeclinedDropIsNotHandled)
{
    auto& root = buildTree();
    root.setOpen (true);
    root.acceptsDrops = false;

    EXPECT_FALSE (tree->itemDropped (dragAt (rowY (2, 0.1f))));
    EXPECT_TRUE (root.droppedAt.empty());
}

TEST_F (TreeViewTests, ContentCannotBeDroppedIntoItself)
{
    auto& root = buildTree();
    root.setOpen (true);
    find ("a").setOpen (true);
    find ("a").setSelected (true);

    // Into "a", and before "a1" which is inside "a".
    EXPECT_FALSE (tree->itemDropped (dragAt (rowY (1, 0.5f), true)));
    EXPECT_FALSE (tree->itemDropped (dragAt (rowY (3, 0.1f), true)));

    // Before "b" is fine.
    EXPECT_TRUE (tree->itemDropped (dragAt (rowY (4, 0.1f), true)));
}

TEST_F (TreeViewTests, HoveringAClosedContainerOpensIt)
{
    auto& root = buildTree();
    root.setOpen (true);
    auto& c = find ("c");

    tree->itemDragEnter (dragAt (rowY (3, 0.5f)));
    tree->itemDragMove (dragAt (rowY (3, 0.5f)));

    runFrames (20);
    EXPECT_FALSE (c.isOpen());

    runFrames (30);
    EXPECT_TRUE (c.isOpen());
    EXPECT_EQ ("root,a,b,c,c0", rowNames());
}

TEST_F (TreeViewTests, LeavingStopsTheHoverExpansion)
{
    auto& root = buildTree();
    root.setOpen (true);

    tree->itemDragMove (dragAt (rowY (3, 0.5f)));
    runFrames (20);
    tree->itemDragExit (dragAt (rowY (3, 0.5f)));
    runFrames (60);

    EXPECT_FALSE (find ("c").isOpen());
}

TEST_F (TreeViewTests, DraggingNearTheEdgeAutoScrolls)
{
    buildFlatTree (40);

    tree->itemDragMove (dragAt (tree->getHeight() - 2.0f));
    runFrames (10);

    const auto scrolled = tree->getScrollPosition();
    EXPECT_GT (scrolled, 0.0f);

    tree->itemDragExit (dragAt (tree->getHeight() - 2.0f));
    runFrames (10);

    EXPECT_FLOAT_EQ (scrolled, tree->getScrollPosition());
}

TEST_F (TreeViewTests, AsksForFramesOnlyWhileItemsOpenOrClose)
{
    Component window ("window");
    auto& native = makeWindow (window);
    window.setBounds (0.0f, 0.0f, 300.0f, 240.0f);
    window.setVisible (true);
    window.addAndMakeVisible (*tree);

    auto& root = buildTree();
    root.setOpen (true);
    tree->setExpandAnimationTime (0.2);
    EXPECT_FALSE (native.hasFrameListeners());

    find ("a").setOpen (true);
    EXPECT_TRUE (native.hasFrameListeners());
    EXPECT_LT (heightOf ("a0"), 1.0f);

    runFramesUntilIdle (native);

    EXPECT_FALSE (native.hasFrameListeners());
    EXPECT_FLOAT_EQ (24.0f, heightOf ("a0"));

    find ("a").setOpen (false);
    EXPECT_TRUE (native.hasFrameListeners());

    runFramesUntilIdle (native);

    EXPECT_FALSE (native.hasFrameListeners());
    EXPECT_EQ ("root,a,b,c", rowNames());

    window.removeChildComponent (*tree);
}

TEST_F (TreeViewTests, AsksForFramesWhileADragScrollsItOrWaitsOverAClosedItem)
{
    Component window ("window");
    auto& native = makeWindow (window);
    window.setBounds (0.0f, 0.0f, 300.0f, 240.0f);
    window.setVisible (true);
    window.addAndMakeVisible (*tree);

    buildFlatTree (40);
    EXPECT_FALSE (native.hasFrameListeners());

    // In the middle of the tree a drag over leaves waits for nothing
    tree->itemDragMove (dragAt (tree->getHeight() * 0.5f));
    EXPECT_FALSE (native.hasFrameListeners());

    tree->itemDragMove (dragAt (tree->getHeight() - 2.0f));
    EXPECT_TRUE (native.hasFrameListeners());

    for (int frame = 0; frame < 10; ++frame)
        native.callFrameListeners (1.0 / 60.0);

    EXPECT_GT (tree->getScrollPosition(), 0.0f);
    EXPECT_TRUE (native.hasFrameListeners());

    tree->itemDragExit (dragAt (tree->getHeight() - 2.0f));
    runFramesUntilIdle (native);

    EXPECT_FALSE (native.hasFrameListeners());

    window.removeChildComponent (*tree);
}

TEST_F (TreeViewTests, AHiddenTreeAsksForNoFrameAndGoesOnOpeningWhenItShowsAgain)
{
    Component window ("window");
    auto& native = makeWindow (window);
    window.setBounds (0.0f, 0.0f, 300.0f, 240.0f);
    window.setVisible (true);
    window.addAndMakeVisible (*tree);

    auto& root = buildTree();
    root.setOpen (true);
    tree->setExpandAnimationTime (0.2);

    find ("a").setOpen (true);

    for (int frame = 0; frame < 3; ++frame)
        native.callFrameListeners (1.0 / 60.0);

    ASSERT_TRUE (native.hasFrameListeners());

    const auto grown = heightOf ("a0");
    EXPECT_GT (grown, 1.0f);
    EXPECT_LT (grown, 24.0f);

    // Hiding a parent hides the tree
    window.setVisible (false);
    EXPECT_FALSE (native.hasFrameListeners());

    window.setVisible (true);
    EXPECT_TRUE (native.hasFrameListeners());
    EXPECT_FLOAT_EQ (grown, heightOf ("a0"));

    runFramesUntilIdle (native);

    EXPECT_FALSE (native.hasFrameListeners());
    EXPECT_FLOAT_EQ (24.0f, heightOf ("a0"));

    window.removeChildComponent (*tree);
}

TEST_F (TreeViewTests, DraggedItemsLeaveOutItemsInsideOtherDraggedItems)
{
    tree->setSelectionMode (ListBox::SelectionMode::multiple);

    auto& root = buildTree();
    root.setOpen (true);
    find ("a").setOpen (true);
    find ("a").setSelected (true);
    find ("a0").setSelected (true, false);
    find ("b").setSelected (true, false);

    EXPECT_EQ (itemsNamed ({ "a", "b" }), TreeView::getDraggedItems (dragAt (0.0f, true)));
    EXPECT_TRUE (TreeView::getDraggedItems (dragAt (0.0f, false)).empty());

    Component other;
    auto details = dragAt (0.0f);
    details.sourceComponent = &other;
    EXPECT_TRUE (TreeView::getDraggedItems (details).empty());
}

TEST_F (TreeViewTests, DragDescriptionCombinesTheItems)
{
    tree->setSelectionMode (ListBox::SelectionMode::multiple);

    auto& root = buildTree();
    root.setOpen (true);
    auto* model = list().getModel();

    EXPECT_EQ (var ("a"), model->getDragSourceDescription ({ 1 }));

    const auto both = model->getDragSourceDescription ({ 1, 2 });
    ASSERT_TRUE (both.isArray());
    EXPECT_EQ (2, both.size());

    find ("b").draggable = false;
    EXPECT_TRUE (model->getDragSourceDescription ({ 1, 2 }).isVoid());
}

//==============================================================================
TEST_F (TreeViewTests, OpennessStateRoundTrips)
{
    auto& root = buildTree();
    root.setOpen (true);
    find ("a").setOpen (true);
    find ("a1").setSelected (true);

    const auto state = tree->getOpennessState (false);

    root.setOpenRecursively (false);
    EXPECT_EQ ("root", rowNames());
    EXPECT_EQ (0, tree->getNumSelectedItems());

    tree->restoreOpennessState (state, true);

    EXPECT_EQ ("root,a,a0,a1,b,c", rowNames());
    EXPECT_TRUE (find ("a1").isSelected());
}

TEST_F (TreeViewTests, RestoringWithoutSelectionKeepsTheCurrentOne)
{
    auto& root = buildTree();
    root.setOpen (true);
    find ("c").setOpen (true);
    find ("b").setSelected (true);

    const auto state = tree->getOpennessState (false);

    find ("c0").setSelected (true);
    find ("c").setOpen (false);
    find ("c").setSelected (true);

    tree->restoreOpennessState (state, false);

    EXPECT_EQ ("root,a,b,c,c0", rowNames());
    EXPECT_TRUE (find ("c").isSelected());
    EXPECT_FALSE (find ("b").isSelected());
}

TEST_F (TreeViewTests, RestoringRecreatesLazyItems)
{
    const auto makeRoot = []
    {
        auto root = std::make_unique<TestItem> ("r", true);
        root->lazyChildren = 2;
        return root;
    };

    auto first = makeRoot();
    auto& firstRoot = *first;
    tree->setRootItem (std::move (first));
    firstRoot.setOpen (true);
    find ("r1").setOpen (true);

    const auto state = tree->getOpennessState (false);

    tree->setRootItem (makeRoot());
    EXPECT_EQ ("r", rowNames());

    tree->restoreOpennessState (state, false);

    EXPECT_EQ ("r,r0,r1,r10", rowNames());
}

TEST_F (TreeViewTests, RestoringAnotherRootDoesNothing)
{
    auto& root = buildTree();
    root.setOpen (true);
    const auto state = tree->getOpennessState (false);

    tree->setRootItem (std::make_unique<TestItem> ("other", true));
    tree->restoreOpennessState (state, false);

    EXPECT_FALSE (tree->getRootItem()->isOpen());
}

TEST_F (TreeViewTests, OpennessStateCanCarryTheScrollPosition)
{
    buildFlatTree (40);
    tree->setScrollPosition (100.0f);

    const auto state = tree->getOpennessState (true);

    tree->setScrollPosition (0.0f);
    tree->restoreOpennessState (state, false);

    EXPECT_FLOAT_EQ (100.0f, tree->getScrollPosition());
}

TEST_F (TreeViewTests, ThePainterOfARowLaysTheTextOfItsItemOutAgainOnlyForAnotherTextOrOtherBounds)
{
    auto context = GraphicsContext::createContext (GpuPlatform::Headless, {});
    auto renderer = context->makeRenderer (300, 240);
    Graphics g (*context, *renderer);

    buildFlatTree (2);
    auto& item = find ("0");

    auto* row = dynamic_cast<TreeViewRow*> (list().getComponentForRow (0));
    ASSERT_NE (nullptr, row);

    // The row lays nothing out: whoever paints it does
    auto& kept = row->getTextLayoutCache();
    EXPECT_TRUE (kept.styledText.isEmpty());

    row->paint (g);
    EXPECT_EQ (kept.text, "0");
    EXPECT_FALSE (kept.styledText.isEmpty());
    EXPECT_EQ (kept.styledText.getMaxSize(), row->getTextBounds().getSize());

    // What is kept is what is painted again: emptied here, it stays empty until the painter has to lay it out
    const auto isLaidOutAgain = [&] (const std::function<void()>& change)
    {
        kept.styledText.startUpdate().clear();
        change();
        row->paint (g);
        return ! kept.styledText.isEmpty();
    };

    // A row refreshed with nothing changed, then selected
    EXPECT_FALSE (isLaidOutAgain ([&item] { item.itemChanged(); }));
    EXPECT_FALSE (isLaidOutAgain ([&item] { item.setSelected (true); }));

    EXPECT_TRUE (isLaidOutAgain ([&item]
    {
        item.name = "Another name";
        item.itemChanged();
    }));
    EXPECT_EQ (kept.text, "Another name");

    // Other bounds of the text: an icon before it, another indent, another width of the tree
    EXPECT_TRUE (isLaidOutAgain ([&item]
    {
        item.paintsIcon = true;
        item.itemChanged();
    }));
    EXPECT_EQ (kept.styledText.getMaxSize(), row->getTextBounds().getSize());

    EXPECT_TRUE (isLaidOutAgain ([this] { tree->setIndentSize (32.0f); }));
    EXPECT_EQ (kept.styledText.getMaxSize(), row->getTextBounds().getSize());

    EXPECT_TRUE (isLaidOutAgain ([this] { tree->setBounds (0.0f, 0.0f, 200.0f, 240.0f); }));
    EXPECT_EQ (kept.styledText.getMaxSize(), row->getTextBounds().getSize());

    EXPECT_EQ (dynamic_cast<TreeViewRow*> (list().getComponentForRow (0)), row);
}
