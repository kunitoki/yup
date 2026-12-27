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

#include <yup_gui_markup/yup_gui_markup.h>

#include <gtest/gtest.h>

#include "yup_YuiTestHelpers.h"

using namespace yup;

class YuiViewTests : public ::testing::Test
{
protected:
    void SetUp() override
    {
        oldTheme = ApplicationTheme::getGlobalTheme();
        theme = new ApplicationTheme();
        ApplicationTheme::setGlobalTheme (theme);
    }

    void TearDown() override
    {
        ApplicationTheme::setGlobalTheme (oldTheme.get());
        theme = nullptr;
        oldTheme = nullptr;
    }

    ApplicationTheme::Ptr theme;
    ApplicationTheme::Ptr oldTheme;
};

TEST_F (YuiViewTests, HostsTheRootFillingItsBounds)
{
    YuiView view;
    view.setSize (200, 100);

    EXPECT_TRUE (view.getLoader().reloadFromString ("Column {").failed());
    EXPECT_EQ (view.getNumChildComponents(), 0);

    const auto result = view.getLoader().reloadFromString ("Column { Slider { id: knob; } }");
    ASSERT_TRUE (result.wasOk()) << result.getErrorMessage();

    auto* root = view.getDocument().getRoot();
    ASSERT_NE (root, nullptr);
    EXPECT_EQ (root->getParentComponent(), &view);
    EXPECT_TRUE (root->isVisible());
    EXPECT_EQ (root->getBounds(), view.getLocalBounds());

    view.setSize (300, 120);
    EXPECT_EQ (root->getBounds(), view.getLocalBounds());
}

TEST_F (YuiViewTests, HostsTheRootReplacingThePreviousOne)
{
    YuiView view;
    view.setSize (200, 100);

    ASSERT_TRUE (view.getDocument().loadFromString ("Column { Slider { id: knob; } }").wasOk());
    auto* column = view.getDocument().getRoot();

    ASSERT_TRUE (view.getDocument().loadFromString ("Column { Slider { id: knob; } Label {} }").wasOk());
    EXPECT_EQ (view.getDocument().getRoot(), column);
    EXPECT_EQ (view.getNumChildComponents(), 1);

    ASSERT_TRUE (view.getDocument().loadFromString ("Row { Slider { id: knob; } }").wasOk());

    auto* root = view.getDocument().getRoot();
    ASSERT_NE (root, nullptr);
    EXPECT_EQ (view.getNumChildComponents(), 1);
    EXPECT_EQ (root->getParentComponent(), &view);
    EXPECT_EQ (root->getBounds(), view.getLocalBounds());
}

TEST_F (YuiViewTests, ReconnectsFocusActionsOnReloadWithoutChangingKeyConsumption)
{
    YuiView view;
    view.setSize (200, 100);
    view.setVisible (true);
    const String source = R"yui(
        Component {
            repeat i in 0 .. 2 {
                Component { id: field; wantsKeyboardFocus: true; onKeyPress: { field.focus (); take (); } }
            }
        })yui";
    ASSERT_TRUE (view.getLoader().reloadFromString (source).wasOk());
    ASSERT_TRUE (view.getDocument().getDiagnostics().empty()) << DataTreeDiagnostic::join (view.getDocument().getDiagnostics());
    auto* root = view.getDocument().getRoot();
    ASSERT_NE (root, nullptr);
    ASSERT_EQ (root->getNumChildComponents(), 2);
    using Input = ComponentTestHelper<YuiBuilder>;
    EXPECT_TRUE (Input::triggerKeyDown (*root->getChildComponent (1), KeyPress (KeyPress::upKey)));

    ASSERT_TRUE (view.getLoader().reloadFromString (source.replace ("field", "replacement").replace ("take ()", "pass ()")).wasOk());
    ASSERT_EQ (view.getDocument().getRoot(), root);
    ASSERT_TRUE (view.getDocument().getDiagnostics().empty()) << DataTreeDiagnostic::join (view.getDocument().getDiagnostics());
    ASSERT_EQ (root->getNumChildComponents(), 2);
    EXPECT_FALSE (Input::triggerKeyDown (*root->getChildComponent (1), KeyPress (KeyPress::upKey)));
}

TEST_F (YuiViewTests, TheInterfaceFollowsTheEnabledStateOfTheView)
{
    YuiView view;
    view.setEnabled (false);

    ASSERT_TRUE (view.getDocument().loadFromString ("Column { Slider { id: knob; } }").wasOk());

    auto* knob = view.getDocument().findById ("knob");
    ASSERT_NE (knob, nullptr);
    EXPECT_FALSE (knob->isEnabled());

    view.setEnabled (true);
    EXPECT_TRUE (knob->isEnabled());
}

TEST_F (YuiViewTests, ClearingTheDocumentUnmountsTheRootComponent)
{
    YuiView view;
    view.setSize (200, 100);

    ASSERT_TRUE (view.getDocument().loadFromString ("Column { Slider { id: knob; } }").wasOk());
    EXPECT_EQ (view.getNumChildComponents(), 1);

    view.getDocument().clear();

    EXPECT_EQ (view.getDocument().getRoot(), nullptr);
    EXPECT_EQ (view.getNumChildComponents(), 0);
}

TEST_F (YuiViewTests, LeavesTheChildrenTheApplicationAddsAlone)
{
    YuiView view;
    view.setSize (200, 100);

    Component overlay;
    view.addAndMakeVisible (overlay);

    ASSERT_TRUE (view.getDocument().loadFromString ("Column { Slider { id: knob; } }").wasOk());
    EXPECT_EQ (overlay.getParentComponent(), &view);
    EXPECT_EQ (view.getNumChildComponents(), 2);

    // Another root takes the place of the one before, the only child to go
    ASSERT_TRUE (view.getDocument().loadFromString ("Row { Slider { id: knob; } }").wasOk());
    EXPECT_EQ (overlay.getParentComponent(), &view);
    EXPECT_EQ (view.getNumChildComponents(), 2);
    EXPECT_EQ (view.getDocument().getRoot()->getParentComponent(), &view);

    view.getDocument().clear();
    EXPECT_EQ (overlay.getParentComponent(), &view);
    EXPECT_EQ (view.getNumChildComponents(), 1);
}

TEST_F (YuiViewTests, HostsTheRootALiveTreeEditReplaces)
{
    YuiView view;
    view.setSize (200, 100);

    ASSERT_TRUE (view.getDocument().loadFromString ("Column { Slider { id: knob; } }").wasOk());

    auto tree = view.getDocument().getTree();

    {
        auto transaction = tree.beginTransaction();
        transaction.removeChild (0);
        transaction.addChild (DataTree ("Row"));
    }

    // The change is applied from the message loop, which a test stands for
    view.getDocument().applyPendingChanges();

    auto* root = view.getDocument().getRoot();
    ASSERT_NE (root, nullptr);
    EXPECT_EQ (root->getTypeInfo().getTypeName().toString(), "Row");
    EXPECT_EQ (root->getParentComponent(), &view);
    EXPECT_EQ (view.getNumChildComponents(), 1);
}
