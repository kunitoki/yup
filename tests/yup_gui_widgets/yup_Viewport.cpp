/*
  ==============================================================================

   This file is part of the YUP library.
   Copyright (c) 2026 - kunitoki@gmail.com

   YUP is an open source library subject to open-source licensing.

   The code included in this file is provided under the terms of the ISC license
   http://www.isc.org/downloads/software-support-policy/isc-license. Permission
   to use, copy, modify, distribute, and/or sell copies of this software for any
   purpose with or without fee is hereby granted provided that the above
   copyright notice and this permission notice appear in all copies.

   YUP IS PROVIDED "AS IS" WITHOUT ANY WARRANTY, AND ALL WARRANTIES, WHETHER
   EXPRESSED OR IMPLIED, INCLUDING MERCHANTABILITY AND FITNESS, ARE DISCLAIMED.

  ==============================================================================
*/

#include <yup_gui_widgets/yup_gui_widgets.h>

#include "../mocks/yup_gui.h"

#include <gtest/gtest.h>

using namespace yup;

namespace yup
{

template <>
class ComponentTestHelper<Viewport>
{
public:
    static void triggerMouseWheel (Component& component, const MouseEvent& event, const MouseWheelData& wheelData)
    {
        component.internalMouseWheel (event, wheelData);
    }
};

} // namespace yup

//==============================================================================
TEST (ViewportTests, ShowsScrollBarsWhenContentExceedsVisibleArea)
{
    Viewport viewport;
    viewport.setBounds (0.0f, 0.0f, 100.0f, 100.0f);

    auto content = std::make_unique<Component>();
    content->setSize (300.0f, 400.0f);
    viewport.setViewedComponent (content.release(), true);

    EXPECT_TRUE (viewport.getVerticalScrollBar().isVisible());
    EXPECT_TRUE (viewport.getHorizontalScrollBar().isVisible());
    EXPECT_EQ (0.0f, viewport.getViewPosition().getX());
    EXPECT_EQ (0.0f, viewport.getViewPosition().getY());
    EXPECT_LT (viewport.getVisibleArea().getWidth(), 100.0f);
    EXPECT_LT (viewport.getVisibleArea().getHeight(), 100.0f);
}

TEST (ViewportTests, CanHideEitherOrBothScrollBarsWithoutReservingSpace)
{
    for (const auto showVertical : { false, true })
    {
        for (const auto showHorizontal : { false, true })
        {
            Viewport viewport;
            viewport.setBounds (0.0f, 0.0f, 100.0f, 100.0f);
            viewport.setScrollBarsShown (showVertical, showHorizontal);

            auto content = std::make_unique<Component>();
            content->setSize (300.0f, 400.0f);
            viewport.setViewedComponent (content.release(), true);
            viewport.setBounds (0.0f, 0.0f, 120.0f, 110.0f);
            viewport.setViewPosition ({ 50.0f, 60.0f });

            EXPECT_EQ (showVertical, viewport.getVerticalScrollBar().isVisible());
            EXPECT_EQ (showHorizontal, viewport.getHorizontalScrollBar().isVisible());
            EXPECT_FLOAT_EQ (120.0f - (showVertical ? viewport.getVerticalScrollBar().getScrollBarWidth() : 0.0f),
                             viewport.getVisibleArea().getWidth());
            EXPECT_FLOAT_EQ (110.0f - (showHorizontal ? viewport.getHorizontalScrollBar().getScrollBarWidth() : 0.0f),
                             viewport.getVisibleArea().getHeight());
        }
    }
}

TEST (ViewportTests, HiddenScrollBarsAllowScrollingAndCanBeShownAgain)
{
    Viewport viewport;
    viewport.setBounds (0.0f, 0.0f, 100.0f, 100.0f);
    auto content = std::make_unique<Component>();
    content->setSize (300.0f, 400.0f);
    viewport.setViewedComponent (content.release(), true);
    viewport.setScrollBarsShown (false, false);

    const MouseEvent event (MouseEvent::noButtons, KeyModifiers(), Point<float>());
    EXPECT_TRUE (viewport.mouseWheel (event, MouseWheelData (0.0f, -1.0f)));
    EXPECT_FLOAT_EQ (40.0f, viewport.getViewPosition().getY());

    viewport.scrollToShow ({ 250.0f, 350.0f, 20.0f, 20.0f });
    EXPECT_EQ (Point<float> (170.0f, 270.0f), viewport.getViewPosition());
    EXPECT_FALSE (viewport.getVerticalScrollBar().isVisible());
    EXPECT_FALSE (viewport.getHorizontalScrollBar().isVisible());

    viewport.setScrollBarsShown (true, true);
    EXPECT_TRUE (viewport.getVerticalScrollBar().isVisible());
    EXPECT_TRUE (viewport.getHorizontalScrollBar().isVisible());
}

TEST (ViewportTests, HiddenVerticalScrollBarDoesNotForceHorizontalOverflow)
{
    Viewport viewport;
    viewport.setBounds (0.0f, 0.0f, 100.0f, 100.0f);
    auto content = std::make_unique<Component>();
    content->setSize (100.0f - viewport.getVerticalScrollBar().getScrollBarWidth() * 0.5f, 200.0f);
    viewport.setViewedComponent (content.release(), true);
    EXPECT_TRUE (viewport.getHorizontalScrollBar().isVisible());

    viewport.setScrollBarsShown (false, true);
    EXPECT_FALSE (viewport.getVerticalScrollBar().isVisible());
    EXPECT_FALSE (viewport.getHorizontalScrollBar().isVisible());
    EXPECT_FLOAT_EQ (100.0f, viewport.getVisibleArea().getWidth());
    EXPECT_FLOAT_EQ (100.0f, viewport.getVisibleArea().getHeight());
}

TEST (ViewportTests, ClampsViewPositionToContentBounds)
{
    Viewport viewport;
    viewport.setBounds (0.0f, 0.0f, 100.0f, 100.0f);

    auto content = std::make_unique<Component>();
    content->setSize (300.0f, 400.0f);
    viewport.setViewedComponent (content.release(), true);
    viewport.setViewPosition ({ 1000.0f, 1000.0f });

    EXPECT_FLOAT_EQ (300.0f - viewport.getVisibleArea().getWidth(), viewport.getViewPosition().getX());
    EXPECT_FLOAT_EQ (400.0f - viewport.getVisibleArea().getHeight(), viewport.getViewPosition().getY());
}

TEST (ViewportTests, ScrollsTheSmallestAmountToShowAnArea)
{
    Viewport viewport;
    viewport.setBounds (0.0f, 0.0f, 100.0f, 100.0f);

    auto content = std::make_unique<Component>();
    content->setSize (300.0f, 400.0f);
    viewport.setViewedComponent (content.release(), true);
    viewport.scrollToShow ({ 250.0f, 350.0f, 20.0f, 20.0f });

    EXPECT_FLOAT_EQ (250.0f + 20.0f - viewport.getVisibleArea().getWidth(), viewport.getViewPosition().getX());
    EXPECT_FLOAT_EQ (350.0f + 20.0f - viewport.getVisibleArea().getHeight(), viewport.getViewPosition().getY());
}

TEST (ViewportTests, RevealsOnlyTheGainingFocusTarget)
{
    Viewport viewport;
    viewport.setBounds (0, 0, 100, 100);
    viewport.setVisible (true);
    Component content, field;
    content.setSize (300, 400);
    viewport.setViewedComponent (&content, false);
    content.addAndMakeVisible (field);
    field.setBounds (250, 350, 20, 20);
    field.setWantsKeyboardFocus (true);
    ComponentTestHelper<Component>::attachMockNative (viewport);
    field.takeKeyboardFocus();
    ComponentTestHelper<Component>::triggerFocusOfComponentChanged (field, FocusChangeType::focusChangedByTraversal);
    EXPECT_FLOAT_EQ (270.0f - viewport.getVisibleArea().getWidth(), viewport.getViewPosition().getX());
    EXPECT_FLOAT_EQ (370.0f - viewport.getVisibleArea().getHeight(), viewport.getViewPosition().getY());
    field.leaveKeyboardFocus();
    viewport.setViewPosition ({ 0, 0 });
    ComponentTestHelper<Component>::triggerFocusOfComponentChanged (field, FocusChangeType::focusChangedByTraversal);
    EXPECT_EQ (Point<float>(), viewport.getViewPosition());
    ComponentTestHelper<Component>::detachMockNative (viewport);
}

TEST (ViewportTests, MouseWheelScrollsTheVisibleContent)
{
    Viewport viewport;
    viewport.setBounds (0.0f, 0.0f, 100.0f, 100.0f);

    auto content = std::make_unique<Component>();
    content->setSize (300.0f, 400.0f);
    viewport.setViewedComponent (content.release(), true);

    const MouseEvent event (MouseEvent::noButtons, KeyModifiers(), Point<float>());
    EXPECT_TRUE (viewport.mouseWheel (event, MouseWheelData (0.0f, -1.0f)));

    EXPECT_FLOAT_EQ (40.0f, viewport.getViewPosition().getY());
}

TEST (ViewportTests, PanGestureMovesTheVisibleContent)
{
    Viewport viewport;
    viewport.setBounds (0.0f, 0.0f, 100.0f, 100.0f);

    auto content = std::make_unique<Component>();
    content->setSize (300.0f, 400.0f);
    viewport.setViewedComponent (content.release(), true);

    viewport.gesturePan (GestureEvent (GestureType::pan, GestureEvent::Phase::began)
                             .withPosition ({ 50.0f, 50.0f }));
    viewport.gesturePan (GestureEvent (GestureType::pan, GestureEvent::Phase::changed)
                             .withPosition ({ 50.0f, 30.0f })
                             .withTranslation ({ 0.0f, -20.0f }, { 0.0f, -20.0f }));

    EXPECT_FLOAT_EQ (20.0f, viewport.getViewPosition().getY());
}

TEST (ViewportTests, ResizingContentClampsTheCurrentPosition)
{
    Viewport viewport;
    viewport.setBounds (0.0f, 0.0f, 100.0f, 100.0f);

    auto content = std::make_unique<Component>();
    content->setSize (300.0f, 400.0f);
    auto* contentPointer = content.get();
    viewport.setViewedComponent (content.release(), true);
    viewport.setViewPosition ({ 200.0f, 300.0f });

    contentPointer->setSize (80.0f, 70.0f);

    EXPECT_EQ (Point<float>(), viewport.getViewPosition());
    EXPECT_FALSE (viewport.getVerticalScrollBar().isVisible());
    EXPECT_FALSE (viewport.getHorizontalScrollBar().isVisible());
}

TEST (ViewportTests, WheelOverTheContentScrollsTheViewport)
{
    Viewport viewport;
    viewport.setVisible (true);
    viewport.setBounds (0.0f, 0.0f, 100.0f, 100.0f);

    auto content = std::make_unique<Component>();
    content->setSize (300.0f, 400.0f);
    auto* contentPointer = content.get();
    viewport.setViewedComponent (content.release(), true);

    const MouseEvent event (MouseEvent::noButtons, KeyModifiers(), Point<float> (10.0f, 10.0f));
    ComponentTestHelper<Viewport>::triggerMouseWheel (*contentPointer, event.withSourceComponent (contentPointer), MouseWheelData (0.0f, -1.0f));

    EXPECT_FLOAT_EQ (40.0f, viewport.getViewPosition().getY());
}

TEST (ViewportTests, WheelWithNothingToScrollPassesToTheParent)
{
    struct WheelRecorder : Component
    {
        bool mouseWheel (const MouseEvent&, const MouseWheelData&) override { ++wheelCount; return true; }

        int wheelCount = 0;
    };

    WheelRecorder parent;
    Viewport viewport;
    parent.setVisible (true);
    parent.addAndMakeVisible (viewport);
    viewport.setBounds (0.0f, 0.0f, 100.0f, 100.0f);

    auto content = std::make_unique<Component>();
    content->setSize (50.0f, 50.0f);
    auto* contentPointer = content.get();
    viewport.setViewedComponent (content.release(), true);

    const MouseEvent event (MouseEvent::noButtons, KeyModifiers(), Point<float> (10.0f, 10.0f));
    ComponentTestHelper<Viewport>::triggerMouseWheel (*contentPointer, event.withSourceComponent (contentPointer), MouseWheelData (0.0f, -1.0f));

    EXPECT_EQ (1, parent.wheelCount);
    EXPECT_EQ (Point<float>(), viewport.getViewPosition());
}

TEST (ViewportTests, WheelAtTheInnerViewportLimitScrollsTheOuterViewport)
{
    Viewport outerViewport;
    Viewport innerViewport;
    outerViewport.setVisible (true);
    innerViewport.setVisible (true);
    outerViewport.setBounds (0.0f, 0.0f, 100.0f, 100.0f);
    innerViewport.setBounds (0.0f, 0.0f, 100.0f, 100.0f);

    auto outerContent = std::make_unique<Component>();
    outerContent->setSize (100.0f, 300.0f);
    outerContent->addAndMakeVisible (innerViewport);
    outerViewport.setViewedComponent (outerContent.release(), true);

    auto innerContent = std::make_unique<Component>();
    innerContent->setSize (100.0f, 200.0f);
    auto* innerContentPointer = innerContent.get();
    innerViewport.setViewedComponent (innerContent.release(), true);

    // The scrollbars take their share of the viewport, so the limit is read from the visible area
    const auto innerLimit = 200.0f - innerViewport.getVisibleArea().getHeight();
    innerViewport.setViewPosition ({ 0.0f, innerLimit });

    const MouseEvent event (MouseEvent::noButtons, KeyModifiers(), Point<float> (10.0f, 10.0f));
    ComponentTestHelper<Viewport>::triggerMouseWheel (*innerContentPointer, event.withSourceComponent (innerContentPointer), MouseWheelData (0.0f, -1.0f));

    EXPECT_FLOAT_EQ (innerLimit, innerViewport.getViewPosition().getY());
    EXPECT_FLOAT_EQ (40.0f, outerViewport.getViewPosition().getY());
}

TEST (ViewportTests, AsksForFramesOnlyWhileAPanMovesTheContent)
{
    Component window ("window");
    auto* native = new StubComponentNative (window, ComponentNative::defaultFlags);
    yup::ComponentTestHelper<Component>::attachNative (window, native);
    window.setBounds (0.0f, 0.0f, 100.0f, 100.0f);
    window.setVisible (true);

    Viewport viewport;
    viewport.setBounds (0.0f, 0.0f, 100.0f, 100.0f);
    window.addAndMakeVisible (viewport);

    auto content = std::make_unique<Component>();
    content->setSize (300.0f, 4000.0f);
    viewport.setViewedComponent (content.release(), true);

    EXPECT_FALSE (native->hasFrameListeners());

    // A jump moves nothing over time
    viewport.setViewPosition ({ 0.0f, 100.0f });
    EXPECT_FALSE (native->hasFrameListeners());

    // The fingers are timed by the frames, which give the content its speed when they let go
    viewport.gesturePan (GestureEvent (GestureType::pan, GestureEvent::Phase::began)
                             .withPosition ({ 50.0f, 90.0f }));
    EXPECT_TRUE (native->hasFrameListeners());

    for (int step = 1; step <= 5; ++step)
    {
        native->callFrameListeners (1.0 / 60.0);
        viewport.gesturePan (GestureEvent (GestureType::pan, GestureEvent::Phase::changed)
                                 .withPosition ({ 50.0f, 90.0f - 10.0f * static_cast<float> (step) }));
    }

    viewport.gesturePan (GestureEvent (GestureType::pan, GestureEvent::Phase::ended)
                             .withPosition ({ 50.0f, 40.0f }));

    const auto released = viewport.getViewPosition().getY();
    EXPECT_FLOAT_EQ (150.0f, released);
    EXPECT_TRUE (native->hasFrameListeners());

    for (int frame = 0; frame < 600 && native->hasFrameListeners(); ++frame)
        native->callFrameListeners (1.0 / 60.0);

    EXPECT_FALSE (native->hasFrameListeners());
    EXPECT_GT (viewport.getViewPosition().getY(), released);
}

TEST (ViewportTests, AHiddenViewportAsksForNoFrameAndScrollsOnWhenItShowsAgain)
{
    Component window ("window");
    auto* native = new StubComponentNative (window, ComponentNative::defaultFlags);
    yup::ComponentTestHelper<Component>::attachNative (window, native);
    window.setBounds (0.0f, 0.0f, 100.0f, 100.0f);
    window.setVisible (true);

    Viewport viewport;
    viewport.setBounds (0.0f, 0.0f, 100.0f, 100.0f);
    window.addAndMakeVisible (viewport);

    auto content = std::make_unique<Component>();
    content->setSize (300.0f, 4000.0f);
    viewport.setViewedComponent (content.release(), true);

    viewport.gesturePan (GestureEvent (GestureType::pan, GestureEvent::Phase::began)
                             .withPosition ({ 50.0f, 90.0f }));

    for (int step = 1; step <= 5; ++step)
    {
        native->callFrameListeners (1.0 / 60.0);
        viewport.gesturePan (GestureEvent (GestureType::pan, GestureEvent::Phase::changed)
                                 .withPosition ({ 50.0f, 90.0f - 10.0f * static_cast<float> (step) }));
    }

    viewport.gesturePan (GestureEvent (GestureType::pan, GestureEvent::Phase::ended)
                             .withPosition ({ 50.0f, 40.0f }));
    ASSERT_TRUE (native->hasFrameListeners());

    // Hiding a parent hides the viewport
    window.setVisible (false);
    EXPECT_FALSE (native->hasFrameListeners());

    const auto hidden = viewport.getViewPosition().getY();

    window.setVisible (true);
    EXPECT_TRUE (native->hasFrameListeners());

    for (int frame = 0; frame < 600 && native->hasFrameListeners(); ++frame)
        native->callFrameListeners (1.0 / 60.0);

    EXPECT_FALSE (native->hasFrameListeners());
    EXPECT_GT (viewport.getViewPosition().getY(), hidden);
}
