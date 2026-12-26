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

#include "../mocks/yup_gui.h"

using namespace yup;

class FocusTraversalTests : public ::testing::Test
{
protected:
    void SetUp() override
    {
        root.setBounds (0, 0, 400, 300);
        root.setVisible (true);
        root.setWantsKeyboardFocus (true);
    }

    static void add (Component& parent, Component& child, float x, float y, float height = 20.0f)
    {
        child.setBounds (x, y, 20, height);
        child.setWantsKeyboardFocus (true);
        parent.addAndMakeVisible (child);
    }

    void expectOrder (const std::vector<Component*>& order)
    {
        for (const bool backwards : { false, true })
        {
            const auto move = backwards ? FocusMove::previous : FocusMove::next;
            auto* first = root.findKeyboardFocusTarget (backwards ? FocusMove::last : FocusMove::first);
            auto* current = first;
            for (size_t i = 0; i < order.size(); ++i)
            {
                ASSERT_EQ (order[backwards ? order.size() - 1 - i : i], current);
                if (i + 1 == order.size())
                    EXPECT_EQ (order.size() > 1 ? first : nullptr, current->findKeyboardFocusTarget (move, true));

                current = current->findKeyboardFocusTarget (move, false);
            }

            EXPECT_EQ (nullptr, current);
        }
    }

    Component root;
};

TEST_F (FocusTraversalTests, OrdersPriorityBucketsBySeedRowsWithoutChaining)
{
    Component seed, staggered, tall, low, high, tie;
    add (root, seed, 90, 0, 40);
    add (root, staggered, 50, 25);
    add (root, tall, 0, 10, 70);
    add (root, low, 90, 100);
    add (root, high, 100, 200);
    add (root, tie, 90, 100);
    low.setFocusOrder (2);
    tie.setFocusOrder (2);
    high.setFocusOrder (1);

    expectOrder ({ &high, &low, &tie, &staggered, &seed, &tall });
    tall.setBounds (0, 10, 20, 20);
    expectOrder ({ &high, &low, &tie, &tall, &staggered, &seed });
}

TEST_F (FocusTraversalTests, ExpandsSubtreesInPlaceAndInheritsReadingDirection)
{
    Component panel, left, right, outside;
    add (root, outside, 0, 0);
    add (root, panel, 80, 0);
    add (panel, left, 0, 0);
    add (panel, right, 50, 0);
    root.setFocusDirection (FocusDirection::rtl);
    expectOrder ({ &panel, &right, &left, &outside });

    panel.setFocusDirection (FocusDirection::ltr);
    panel.setTabStop (false);
    expectOrder ({ &left, &right, &outside });
    EXPECT_EQ (&left, panel.findKeyboardFocusTarget (FocusMove::next, false));
    EXPECT_EQ (&outside, panel.findKeyboardFocusTarget (FocusMove::previous, true));
}

TEST_F (FocusTraversalTests, SkipsUnavailableBranchesButNotOffscreenContent)
{
    Component panel, child, empty, outside;
    add (root, panel, 0, 0);
    add (panel, child, 0, 0);
    add (root, empty, 50, 0, 0);
    add (root, outside, 0, 800);
    panel.setEnabled (false);
    expectOrder ({ &outside });
    panel.setEnabled (true);
    panel.setVisible (false);
    expectOrder ({ &outside });
    panel.setVisible (true);
    panel.setWantsKeyboardFocus (false);
    expectOrder ({ &child, &outside });
    root.removeChildComponent (panel);
    outside.setTabStop (false);
    expectOrder ({});
}

TEST_F (FocusTraversalTests, NestedGroupsOfferOneStopAndEnterByDirection)
{
    Component before, group, nested, first, last, after;
    add (root, before, 0, 0);
    add (root, group, 40, 0);
    add (root, after, 80, 0);
    add (group, nested, 0, 0);
    add (nested, first, 0, 0);
    add (nested, last, 30, 0);
    group.setFocusGroup (true);
    nested.setFocusGroup (true);

    EXPECT_EQ (&first, before.findKeyboardFocusTarget (FocusMove::next, false));
    EXPECT_EQ (&last, after.findKeyboardFocusTarget (FocusMove::previous, false));
    EXPECT_EQ (&after, first.findKeyboardFocusTarget (FocusMove::next, false));
    EXPECT_EQ (&before, last.findKeyboardFocusTarget (FocusMove::previous, false));
    nested.removeChildComponent (first);
    expectOrder ({ &before, &last, &after });
    last.setEnabled (false);
    expectOrder ({ &before, &after });
}

TEST_F (FocusTraversalTests, ReplacementPrefersNextThenPreviousWithoutLeavingModal)
{
    Component modal, before, panel, field, after, outside;
    add (root, modal, 0, 0);
    add (root, outside, 100, 0);
    add (modal, before, 0, 0);
    add (modal, panel, 30, 0);
    add (panel, field, 0, 0);
    add (modal, after, 60, 0);
    ComponentTestHelper<Component>::attachMockNative (root);
    root.getNativeComponent()->setFocusBoundary (modal, true);
    EXPECT_EQ (&before, root.findKeyboardFocusTarget (FocusMove::first));
    EXPECT_EQ (&after, root.findKeyboardFocusTarget (FocusMove::last));
    EXPECT_EQ (nullptr, outside.findKeyboardFocusTarget (FocusMove::next));
    EXPECT_EQ (&before, after.findKeyboardFocusTarget (FocusMove::next, true));

    panel.takeKeyboardFocus();
    panel.setWantsKeyboardFocus (false);
    EXPECT_TRUE (field.hasKeyboardFocus());
    panel.setVisible (false);
    EXPECT_TRUE (after.hasKeyboardFocus());
    modal.removeChildComponent (after);
    EXPECT_TRUE (before.hasKeyboardFocus());
    before.setEnabled (false);
    EXPECT_EQ (nullptr, root.getNativeComponent()->getFocusedComponent());
    ComponentTestHelper<Component>::detachMockNative (root);
}

TEST_F (FocusTraversalTests, ModalKeysBubbleToTheDialogButNotToTheWindowBehindIt)
{
    struct Receiver final : Component
    {
        int presses = 0, releases = 0, changes = 0;
        bool keyDown (const KeyPress&, const Point<float>&) override { ++presses; return false; }
        bool keyUp (const KeyPress&, const Point<float>&) override { ++releases; return false; }
        bool keyStateChanged (const KeyPress&, bool) override { ++changes; return false; }
    };

    Receiver window, dialog;
    Component field;
    add (root, window, 0, 0);
    add (window, dialog, 0, 0);
    add (dialog, field, 0, 0);
    using Input = ComponentTestHelper<Component>;
    Input::attachMockNative (root);
    const auto sendKey = [&]
    {
        const KeyPress tab (KeyPress::tabKey);
        Input::triggerKeyStateChanged (field, tab, true);
        EXPECT_FALSE (Input::triggerKeyDown (field, tab, {}));
        Input::triggerKeyStateChanged (field, tab, false);
        EXPECT_FALSE (Input::triggerKeyUp (field, tab, {}));
    };

    root.getNativeComponent()->setFocusBoundary (dialog, true);
    sendKey();
    EXPECT_EQ (1, dialog.presses);
    EXPECT_EQ (1, dialog.releases);
    EXPECT_EQ (2, dialog.changes);
    EXPECT_EQ (0, window.presses);
    EXPECT_EQ (0, window.releases);
    EXPECT_EQ (0, window.changes);

    root.getNativeComponent()->setFocusBoundary (dialog, false);
    sendKey();
    EXPECT_EQ (1, window.presses);
    EXPECT_EQ (1, window.releases);
    EXPECT_EQ (2, window.changes);
    Input::detachMockNative (root);
}

TEST_F (FocusTraversalTests, EmbeddedBoundariesOfferBothDirectionsWithoutWrapping)
{
    Component first, last;
    add (root, first, 0, 0);
    add (root, last, 50, 0);
    auto* peer = new TestComponentNative (root);
    peer->embedded = true;
    ComponentTestHelper<Component>::attachNative (root, peer);
    std::vector<bool> exits;
    root.onFocusTraversalExit = [&] (bool backwards)
    {
        exits.push_back (backwards);
        return backwards;
    };

    root.takeKeyboardFocus();
    EXPECT_TRUE (root.hasKeyboardFocus());
    EXPECT_TRUE (root.moveKeyboardFocus (FocusMove::first));
    EXPECT_TRUE (first.hasKeyboardFocus());
    EXPECT_TRUE (root.moveKeyboardFocus (FocusMove::last));
    EXPECT_FALSE (root.moveKeyboardFocus (FocusMove::next));
    EXPECT_TRUE (last.hasKeyboardFocus());
    EXPECT_TRUE (root.moveKeyboardFocus (FocusMove::first));
    EXPECT_TRUE (first.hasKeyboardFocus());
    EXPECT_TRUE (root.moveKeyboardFocus (FocusMove::previous));
    EXPECT_EQ ((std::vector<bool> { false, true }), exits);
    ComponentTestHelper<Component>::detachMockNative (root);
}

TEST_F (FocusTraversalTests, SpatialMovementRanksOverlapThenGapThenDistanceThenReadingOrder)
{
    Component start, diagonal, above, below, far;
    add (root, start, 0, 40);
    add (root, diagonal, 25, 70);
    add (root, above, 60, 30);
    add (root, below, 60, 50);
    add (root, far, 90, 40);
    EXPECT_EQ (nullptr, start.findKeyboardFocusTarget (FocusMove::right, true));
    root.setSpatialNavigationEnabled (true);
    root.setFocusDirection (FocusDirection::rtl);
    EXPECT_EQ (&above, start.findKeyboardFocusTarget (FocusMove::right, true));
    below.setBounds (60, 44, 20, 20);
    EXPECT_EQ (&below, start.findKeyboardFocusTarget (FocusMove::right, true));
    EXPECT_EQ (nullptr, far.findKeyboardFocusTarget (FocusMove::right, true));
}

TEST_F (FocusTraversalTests, SpatialMovementLeavesGroupOnlyAtItsEdge)
{
    Component group, top, bottom, outside;
    add (root, group, 50, 20, 80);
    add (group, top, 0, 0);
    add (group, bottom, 0, 60);
    add (root, outside, 50, 120);
    group.setFocusGroup (true);
    EXPECT_EQ (&bottom, top.findKeyboardFocusTarget (FocusMove::down, false));
    EXPECT_EQ (nullptr, bottom.findKeyboardFocusTarget (FocusMove::down, false));
    root.setSpatialNavigationEnabled (true);
    EXPECT_EQ (&outside, bottom.findKeyboardFocusTarget (FocusMove::down, false));
    EXPECT_EQ (&bottom, outside.findKeyboardFocusTarget (FocusMove::up, false));
}
