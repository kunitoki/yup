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

#include <gtest/gtest.h>

#include <yup_gui/yup_gui.h>

#include "../mocks/yup_gui.h"

#include <SDL3/SDL.h>

#include <thread>

using namespace yup;

// ==============================================================================
// ComponentNative::Options — builder pattern tests
// ==============================================================================

class ComponentNativeOptionsTests : public ::testing::Test
{
protected:
    ComponentNative::Options opts;
};

TEST_F (ComponentNativeOptionsTests, DefaultOptionsHaveDefaultFlags)
{
    EXPECT_EQ (opts.flags, ComponentNative::defaultFlags);
    EXPECT_EQ (opts.graphicsApi, std::nullopt);
    EXPECT_EQ (opts.framerateRedraw, std::nullopt);
    EXPECT_EQ (opts.clearColor, std::nullopt);
    EXPECT_EQ (opts.doubleClickTime, std::nullopt);
    EXPECT_FALSE (opts.updateOnlyWhenFocused);
}

TEST_F (ComponentNativeOptionsTests, WithFlagsOverridesAllFlags)
{
    auto& result = opts.withFlags (ComponentNative::noFlags);
    EXPECT_EQ (&result, &opts);
    EXPECT_EQ (opts.flags, ComponentNative::noFlags);
}

TEST_F (ComponentNativeOptionsTests, WithDecorationTrueEnablesFlag)
{
    opts.withDecoration (true);
    EXPECT_TRUE (opts.flags.test (ComponentNative::decoratedWindow));
}

TEST_F (ComponentNativeOptionsTests, WithDecorationFalseDisablesFlag)
{
    opts.withDecoration (true);
    opts.withDecoration (false);
    EXPECT_FALSE (opts.flags.test (ComponentNative::decoratedWindow));
}

TEST_F (ComponentNativeOptionsTests, WithResizableWindowTrueEnablesFlag)
{
    opts.withResizableWindow (true);
    EXPECT_TRUE (opts.flags.test (ComponentNative::resizableWindow));
}

TEST_F (ComponentNativeOptionsTests, WithResizableWindowFalseDisablesFlag)
{
    opts.withResizableWindow (true);
    opts.withResizableWindow (false);
    EXPECT_FALSE (opts.flags.test (ComponentNative::resizableWindow));
}

TEST_F (ComponentNativeOptionsTests, WithRenderContinuousTrueEnablesFlag)
{
    opts.withRenderContinuous (true);
    EXPECT_TRUE (opts.flags.test (ComponentNative::renderContinuous));
}

TEST_F (ComponentNativeOptionsTests, WithRenderContinuousFalseDisablesFlag)
{
    opts.withRenderContinuous (true);
    opts.withRenderContinuous (false);
    EXPECT_FALSE (opts.flags.test (ComponentNative::renderContinuous));
}

TEST_F (ComponentNativeOptionsTests, DefaultOptionsHaveVSyncDisabled)
{
    EXPECT_FALSE (opts.flags.test (ComponentNative::vsync));
}

TEST_F (ComponentNativeOptionsTests, WithVSyncTrueEnablesFlag)
{
    auto& result = opts.withVSync (true);
    EXPECT_EQ (&result, &opts);
    EXPECT_TRUE (opts.flags.test (ComponentNative::vsync));
}

TEST_F (ComponentNativeOptionsTests, WithVSyncFalseDisablesFlag)
{
    opts.withVSync (true);
    opts.withVSync (false);
    EXPECT_FALSE (opts.flags.test (ComponentNative::vsync));
}

TEST_F (ComponentNativeOptionsTests, WithAllowedHighDensityDisplayTrueEnablesFlag)
{
    opts.withAllowedHighDensityDisplay (true);
    EXPECT_TRUE (opts.flags.test (ComponentNative::allowHighDensityDisplay));
}

TEST_F (ComponentNativeOptionsTests, WithAllowedHighDensityDisplayFalseDisablesFlag)
{
    opts.withAllowedHighDensityDisplay (true);
    opts.withAllowedHighDensityDisplay (false);
    EXPECT_FALSE (opts.flags.test (ComponentNative::allowHighDensityDisplay));
}

TEST_F (ComponentNativeOptionsTests, WithMouseCaptureTrueEnablesFlag)
{
    opts.withMouseCapture (true);
    EXPECT_TRUE (opts.flags.test (ComponentNative::captureMouse));
}

TEST_F (ComponentNativeOptionsTests, WithMouseCaptureFalseDisablesFlag)
{
    opts.withMouseCapture (true);
    opts.withMouseCapture (false);
    EXPECT_FALSE (opts.flags.test (ComponentNative::captureMouse));
}

TEST_F (ComponentNativeOptionsTests, WithTemporaryWindowTrueEnablesFlag)
{
    opts.withTemporaryWindow (true);
    EXPECT_TRUE (opts.flags.test (ComponentNative::temporaryWindow));
}

TEST_F (ComponentNativeOptionsTests, WithTemporaryWindowFalseDisablesFlag)
{
    opts.withTemporaryWindow (true);
    opts.withTemporaryWindow (false);
    EXPECT_FALSE (opts.flags.test (ComponentNative::temporaryWindow));
}

TEST_F (ComponentNativeOptionsTests, WithGraphicsApiSetsValue)
{
    opts.withGraphicsApi (GpuPlatform::Metal);
    ASSERT_TRUE (opts.graphicsApi.has_value());
    EXPECT_EQ (*opts.graphicsApi, GpuPlatform::Metal);
}

TEST_F (ComponentNativeOptionsTests, WithGraphicsApiNulloptClearsValue)
{
    opts.withGraphicsApi (GpuPlatform::Metal);
    opts.withGraphicsApi (std::nullopt);
    EXPECT_FALSE (opts.graphicsApi.has_value());
}

TEST_F (ComponentNativeOptionsTests, WithFramerateRedrawSetsValue)
{
    opts.withFramerateRedraw (30.0f);
    ASSERT_TRUE (opts.framerateRedraw.has_value());
    EXPECT_FLOAT_EQ (*opts.framerateRedraw, 30.0f);
}

TEST_F (ComponentNativeOptionsTests, WithFramerateRedrawNulloptClearsValue)
{
    opts.withFramerateRedraw (30.0f);
    opts.withFramerateRedraw (std::nullopt);
    EXPECT_FALSE (opts.framerateRedraw.has_value());
}

TEST_F (ComponentNativeOptionsTests, WithUnfocusedFramerateRedrawSetsValue)
{
    opts.withUnfocusedFramerateRedraw (10.0f);
    ASSERT_TRUE (opts.unfocusedFramerateRedraw.has_value());
    EXPECT_FLOAT_EQ (*opts.unfocusedFramerateRedraw, 10.0f);
}

TEST_F (ComponentNativeOptionsTests, WithUnfocusedFramerateRedrawNulloptClearsValue)
{
    opts.withUnfocusedFramerateRedraw (10.0f);
    opts.withUnfocusedFramerateRedraw (std::nullopt);
    EXPECT_FALSE (opts.unfocusedFramerateRedraw.has_value());
}

TEST_F (ComponentNativeOptionsTests, UnfocusedFramerateRedrawDefaultsToUnset)
{
    EXPECT_FALSE (opts.unfocusedFramerateRedraw.has_value());
}

TEST_F (ComponentNativeOptionsTests, WithClearColorSetsValue)
{
    const Color col (0xff112233);
    opts.withClearColor (col);
    ASSERT_TRUE (opts.clearColor.has_value());
    EXPECT_EQ (*opts.clearColor, col);
}

TEST_F (ComponentNativeOptionsTests, WithClearColorNulloptClearsValue)
{
    opts.withClearColor (Color (0xff112233));
    opts.withClearColor (std::nullopt);
    EXPECT_FALSE (opts.clearColor.has_value());
}

TEST_F (ComponentNativeOptionsTests, WithDoubleClickTimeSetsValue)
{
    const auto t = RelativeTime::milliseconds (400);
    opts.withDoubleClickTime (t);
    ASSERT_TRUE (opts.doubleClickTime.has_value());
    EXPECT_EQ (*opts.doubleClickTime, t);
}

TEST_F (ComponentNativeOptionsTests, WithDoubleClickTimeNulloptClearsValue)
{
    opts.withDoubleClickTime (RelativeTime::milliseconds (400));
    opts.withDoubleClickTime (std::nullopt);
    EXPECT_FALSE (opts.doubleClickTime.has_value());
}

TEST_F (ComponentNativeOptionsTests, WithUpdateOnlyFocusedTrue)
{
    auto& result = opts.withUpdateOnlyFocused (true);
    EXPECT_EQ (&result, &opts);
    EXPECT_TRUE (opts.updateOnlyWhenFocused);
}

TEST_F (ComponentNativeOptionsTests, WithUpdateOnlyFocusedFalse)
{
    opts.withUpdateOnlyFocused (true);
    opts.withUpdateOnlyFocused (false);
    EXPECT_FALSE (opts.updateOnlyWhenFocused);
}

TEST_F (ComponentNativeOptionsTests, ChainedOptionsAllApply)
{
    opts.withFlags (ComponentNative::noFlags)
        .withDecoration (true)
        .withResizableWindow (false)
        .withRenderContinuous (true)
        .withAllowedHighDensityDisplay (true)
        .withMouseCapture (true)
        .withVSync (true)
        .withTemporaryWindow (true)
        .withGraphicsApi (GpuPlatform::Headless)
        .withFramerateRedraw (60.0f)
        .withUnfocusedFramerateRedraw (5.0f)
        .withClearColor (Color (0xff000000))
        .withDoubleClickTime (RelativeTime::milliseconds (500))
        .withUpdateOnlyFocused (true);

    EXPECT_TRUE (opts.flags.test (ComponentNative::decoratedWindow));
    EXPECT_FALSE (opts.flags.test (ComponentNative::resizableWindow));
    EXPECT_TRUE (opts.flags.test (ComponentNative::renderContinuous));
    EXPECT_TRUE (opts.flags.test (ComponentNative::allowHighDensityDisplay));
    EXPECT_TRUE (opts.flags.test (ComponentNative::captureMouse));
    EXPECT_TRUE (opts.flags.test (ComponentNative::vsync));
    EXPECT_TRUE (opts.flags.test (ComponentNative::temporaryWindow));
    ASSERT_TRUE (opts.graphicsApi.has_value());
    EXPECT_EQ (*opts.graphicsApi, GpuPlatform::Headless);
    ASSERT_TRUE (opts.framerateRedraw.has_value());
    EXPECT_FLOAT_EQ (*opts.framerateRedraw, 60.0f);
    ASSERT_TRUE (opts.unfocusedFramerateRedraw.has_value());
    EXPECT_FLOAT_EQ (*opts.unfocusedFramerateRedraw, 5.0f);
    ASSERT_TRUE (opts.clearColor.has_value());
    EXPECT_TRUE (opts.updateOnlyWhenFocused);
}

// ==============================================================================
// ComponentNative — construction / destruction
// ==============================================================================

class ComponentNativeConstructionTests : public ::testing::Test
{
protected:
    void SetUp() override
    {
        comp.setBounds (0, 0, 100, 100);
    }

    Component comp;
};

TEST_F (ComponentNativeConstructionTests, ConstructWithDefaultFlags)
{
    StubComponentNative native (comp, ComponentNative::defaultFlags);
    EXPECT_EQ (&native.getComponent(), &comp);
    EXPECT_EQ (native.getFlags(), ComponentNative::defaultFlags);
}

TEST_F (ComponentNativeConstructionTests, ConstructWithNoFlags)
{
    StubComponentNative native (comp, ComponentNative::noFlags);
    EXPECT_EQ (&native.getComponent(), &comp);
    EXPECT_EQ (native.getFlags(), ComponentNative::noFlags);
}

TEST_F (ComponentNativeConstructionTests, ConstructWithCustomFlags)
{
    auto flags = ComponentNative::decoratedWindow | ComponentNative::renderContinuous;
    StubComponentNative native (comp, flags);
    EXPECT_EQ (&native.getComponent(), &comp);
    EXPECT_EQ (native.getFlags(), flags);
}

TEST_F (ComponentNativeConstructionTests, DestructorDoesNotCrash)
{
    {
        StubComponentNative native (comp, ComponentNative::defaultFlags);
        EXPECT_NO_THROW ({ /* destructor called here */ });
    }
    SUCCEED();
}

// ==============================================================================
// ComponentNative — repaint-area contract
//
// The render thread consumes the repaint areas produced by repaint()/repaint(rect)
// on the message thread, so the accumulation/clear semantics must be predictable.
// ==============================================================================

class ComponentNativeRepaintTests : public ::testing::Test
{
protected:
    void SetUp() override
    {
        comp.setBounds (0, 0, 100, 100);
    }

    Component comp;
};

TEST_F (ComponentNativeRepaintTests, RectRepaintAccumulatesIntoRepaintAreas)
{
    StubComponentNative native (comp, ComponentNative::defaultFlags);

    const Rectangle<float> area (10.0f, 20.0f, 30.0f, 40.0f);
    native.repaint (area);

    EXPECT_EQ (1, native.getRepaintAreas().getNumRectangles());
    EXPECT_TRUE (native.getRepaintAreas().contains (area));
}

TEST_F (ComponentNativeRepaintTests, FullRepaintResetsPendingAreas)
{
    StubComponentNative native (comp, ComponentNative::defaultFlags);

    native.repaint (Rectangle<float> (1.0f, 2.0f, 3.0f, 4.0f));
    native.repaint (Rectangle<float> (5.0f, 6.0f, 7.0f, 8.0f));
    EXPECT_EQ (2, native.getRepaintAreas().getNumRectangles());

    // A full repaint replaces the accumulated region with the component bounds.
    native.repaint();

    EXPECT_EQ (1, native.getRepaintAreas().getNumRectangles());
    EXPECT_TRUE (native.getRepaintAreas().contains (comp.getBounds()));
}

TEST_F (ComponentNativeRepaintTests, MovingAComponentMarksTheOldAreaAndTheNewOne)
{
    auto* native = new StubComponentNative (comp, ComponentNative::defaultFlags);

    yup::ComponentTestHelper<Component>::attachNative (comp, native);

    comp.setVisible (true);

    const auto oldArea = comp.getBoundsRelativeToTopLevelComponent();

    comp.setBounds (160.0f, 120.0f, 30.0f, 40.0f);

    const auto newArea = comp.getBoundsRelativeToTopLevelComponent();

    auto areas = native->getRepaintAreas();
    EXPECT_TRUE (areas.contains (oldArea));
    EXPECT_TRUE (areas.contains (newArea));
}

// ==============================================================================
// ComponentNative — desired frame rate selection and its interplay with vsync.
// setDesiredFrameRate(std::nullopt) drops the fixed rate so pacing follows the
// display refresh while vsync is enabled, and 60 otherwise.
// ==============================================================================

class ComponentNativeFrameRateTests : public ::testing::Test
{
protected:
    void SetUp() override
    {
        comp.setBounds (0, 0, 100, 100);
    }

    Component comp;
};

TEST_F (ComponentNativeFrameRateTests, FixedRateIsReportedAsDesired)
{
    StubComponentNative native (comp, ComponentNative::defaultFlags);

    native.setDesiredFrameRate (30.0f);
    EXPECT_FLOAT_EQ (30.0f, native.getDesiredFrameRate());

    native.setDesiredFrameRate (60.0f);
    EXPECT_FLOAT_EQ (60.0f, native.getDesiredFrameRate());
}

TEST_F (ComponentNativeFrameRateTests, NulloptWithoutVsyncFallsBackToSixty)
{
    StubComponentNative native (comp, ComponentNative::defaultFlags);

    native.setDesiredFrameRate (30.0f);
    native.setDesiredFrameRate (std::nullopt);

    EXPECT_FALSE (native.isVsyncEnabled());
    EXPECT_FLOAT_EQ (60.0f, native.getDesiredFrameRate());
}

TEST_F (ComponentNativeFrameRateTests, NulloptWithVsyncFollowsDisplayRefresh)
{
    StubComponentNative native (comp, ComponentNative::defaultFlags);
    native.displayRefreshRate = 144.0f;

    // A fixed rate was picked first, as the 30/60 menu entries do.
    native.setDesiredFrameRate (60.0f);
    native.setVsyncEnabled (true);
    EXPECT_FLOAT_EQ (60.0f, native.getDesiredFrameRate());

    // Clearing the fixed rate lets vsync follow the display, instead of staying clamped.
    native.setDesiredFrameRate (std::nullopt);
    EXPECT_FLOAT_EQ (144.0f, native.getDesiredFrameRate());
}

// ==============================================================================
// ComponentNative::Options — flags that clear a bit rather than set it
// ==============================================================================

TEST_F (ComponentNativeOptionsTests, WithTransparentFalseClearsTheFlag)
{
    opts.withTransparent (true);
    opts.withTransparent (false);
    EXPECT_FALSE (opts.flags.test (ComponentNative::transparentWindow));
}

TEST_F (ComponentNativeOptionsTests, WithFocusableRestoresFocusability)
{
    opts.withFocusable (false);
    EXPECT_TRUE (opts.flags.test (ComponentNative::nonFocusableWindow));

    opts.withFocusable (true);
    EXPECT_FALSE (opts.flags.test (ComponentNative::nonFocusableWindow));
}

TEST_F (ComponentNativeOptionsTests, WithAlwaysOnTopFalseClearsTheFlag)
{
    opts.withAlwaysOnTop (true);
    opts.withAlwaysOnTop (false);
    EXPECT_FALSE (opts.flags.test (ComponentNative::alwaysOnTopWindow));
}

// ==============================================================================
// ComponentNative — base-class contract
// ==============================================================================

TEST_F (ComponentNativeConstructionTests, BaseAccessorsReturnTheOwnedComponent)
{
    auto* native = new StubComponentNative (comp, ComponentNative::defaultFlags);

    // The stub declares its own getComponent(), which hides these; it is the base overloads that a
    // generic caller - the desktop, the drag manager - actually reaches through a ComponentNative&.
    ComponentNative& base = *native;
    const ComponentNative& constBase = *native;

    EXPECT_EQ (&comp, &base.getComponent());
    EXPECT_EQ (&comp, &constBase.getComponent());

    delete native;
}

TEST_F (ComponentNativeConstructionTests, RunWithGraphicsContextRunsTheWorkInlineByDefault)
{
    StubComponentNative native (comp, ComponentNative::defaultFlags);

    bool ran = false;
    native.runWithGraphicsContext ([&] { ran = true; });

    EXPECT_TRUE (ran);
}

// ==============================================================================
// Native touch input - delivered on the message thread
// ==============================================================================

/** Android delivers touches from its UI thread, not the message thread: a background thread pushing
    the SDL event stands in for it, which works the same way on every platform. */
class ComponentNativeTouchThreadTests : public ::testing::Test
{
protected:
    class TouchRecorder final : public Component
    {
    public:
        void resized() override { layoutBounds = getLocalBounds(); }

        Rectangle<float> layoutBounds;

        void paint (Graphics& g) override
        {
            g.setFillColor (Colors::black);
            g.fillAll();
        }

        // The system pointer can rest over the window (xvfb puts it at the top-left), so only fingers count
        void mouseEnter (const MouseEvent& event) override
        {
            if (! event.isTouch())
                return;

            ++mouseEnterCount;
            mouseEnterOrder = ++eventSequence;
        }

        void mouseExit (const MouseEvent& event) override
        {
            if (! event.isTouch())
                return;

            ++mouseExitCount;
            mouseExitOrder = ++eventSequence;
        }

        void mouseDown (const MouseEvent& event) override
        {
            mouseDownOnMessageThread = MessageManager::getInstance()->isThisTheMessageThread();
            ++mouseDownCount;
            mouseDownOrder = ++eventSequence;
            mouseDownScreenPosition = event.getScreenPosition();
        }

        void mouseUp (const MouseEvent&) override
        {
            mouseUpOrder = ++eventSequence;

            if (removeFromDesktopOnMouseUp)
                removeFromDesktop();
        }

        bool removeFromDesktopOnMouseUp = false;
        std::atomic<int> mouseDownCount { 0 };
        std::atomic<bool> mouseDownOnMessageThread { false };
        std::atomic<int> mouseEnterCount { 0 };
        std::atomic<int> mouseExitCount { 0 };
        std::atomic<int> eventSequence { 0 };
        std::atomic<int> mouseEnterOrder { 0 };
        std::atomic<int> mouseExitOrder { 0 };
        std::atomic<int> mouseDownOrder { 0 };
        std::atomic<int> mouseUpOrder { 0 };
        Point<float> mouseDownScreenPosition;
    };

    bool focusable = false;

    void SetUp() override
    {
        const auto windowsBefore = getWindowIds();

        recorder.setBounds (0.0f, 0.0f, 200.0f, 200.0f);
        recorder.setVisible (true);
        recorder.addToDesktop (ComponentNative::Options{}
                                   .withDecoration (decorated)
                                   .withResizableWindow (false)
                                   .withFocusable (focusable)
                                   .withAllowedHighDensityDisplay (false)
                                   .withTemporaryWindow (! focusable));

        auto* native = recorder.getNativeComponent();

        if (native == nullptr || ! native->isVisible())
            GTEST_SKIP() << "no usable native window in this environment";

        for (const auto id : getWindowIds())
        {
            if (std::find (windowsBefore.begin(), windowsBefore.end(), id) == windowsBefore.end())
                windowId = id;
        }

        if (windowId == 0)
            GTEST_SKIP() << "the native window is not an SDL window";
    }

    void TearDown() override
    {
        recorder.removeFromDesktop();
    }

    static std::vector<SDL_WindowID> getWindowIds()
    {
        std::vector<SDL_WindowID> ids;

        int count = 0;
        if (auto* windows = SDL_GetWindows (&count))
        {
            for (int i = 0; i < count; ++i)
                ids.push_back (SDL_GetWindowID (windows[i]));

            SDL_free (windows);
        }

        return ids;
    }

    void pushFingerEvent (SDL_EventType type) const
    {
        SDL_Event event {};
        event.tfinger.type = type;
        event.tfinger.windowID = windowId;
        event.tfinger.fingerID = fingerId;
        event.tfinger.x = 0.5f;
        event.tfinger.y = 0.5f;
        event.tfinger.pressure = 1.0f;

        SDL_PushEvent (&event);
    }

    void runDispatchLoopUntil (int millisecondsToRunFor)
    {
#if YUP_MODAL_LOOPS_PERMITTED
        MessageManager::getInstance()->runDispatchLoopUntil (millisecondsToRunFor);
#endif
    }

    static constexpr SDL_FingerID fingerId = 4242;

    TouchRecorder recorder;
    bool decorated = false;
    SDL_WindowID windowId = 0;
};

#if YUP_DESKTOP
class ComponentNativeFrameBoundsTests : public ComponentNativeTouchThreadTests
{
protected:
    ComponentNativeFrameBoundsTests() { decorated = focusable = true; }
};

TEST_F (ComponentNativeFrameBoundsTests, WindowEventsKeepFrameBoundsAndClientLayout)
{
    auto* window = SDL_GetWindowFromID (windowId);
    ASSERT_NE (window, nullptr);
    EXPECT_EQ (recorder.getLocalBounds(), recorder.layoutBounds);
    recorder.setBounds (100, 100, 320, 240);
    SDL_SyncWindow (window);
    ASSERT_TRUE (recorder.getNativeComponent()->isDecorated());
    const auto margins = recorder.getNativeComponent()->getFrameMargins();
#if YUP_MAC
    ASSERT_GT (margins.getTop(), 0);
    EXPECT_EQ (0, margins.getLeft());
#else
    if (margins.isZero())
        GTEST_SKIP() << "window manager does not report decorations";
#endif

    const auto scale = String (SDL_GetCurrentVideoDriver()) == "wayland" ? 1.0f : SDL_GetDisplayContentScale (SDL_GetDisplayForWindow (window));
    ASSERT_GT (scale, 0.0f);

    SDL_Event event {};
    event.window.windowID = windowId;
    event.window.type = SDL_EVENT_WINDOW_MOVED;
    event.window.data1 = roundToInt (100 * scale);
    event.window.data2 = roundToInt (120 * scale);
    ASSERT_TRUE (SDL_PushEvent (&event));
    event.window.type = SDL_EVENT_WINDOW_RESIZED;
    event.window.data1 = roundToInt (400 * scale);
    event.window.data2 = roundToInt (300 * scale);
    ASSERT_TRUE (SDL_PushEvent (&event));

    const auto frame = Rectangle<int> (100, 120, 400, 300).enlarged (margins);
    EXPECT_EQ (frame, recorder.getNativeComponent()->getBounds());
    EXPECT_EQ (frame.to<float>(), recorder.getBounds());
    EXPECT_EQ (Rectangle<float> (0, 0, 400, 300), recorder.getLocalBounds());

    recorder.setBounds (frame.translated (10, 20).to<float>());
    EXPECT_EQ (Point<float> (110, 140), recorder.getPosition());
    EXPECT_EQ (Rectangle<float> (0, 0, 400, 300), recorder.getLocalBounds());
}

TEST_F (ComponentNativeFrameBoundsTests, LeavingFullscreenRestoresWindowedClientSize)
{
    auto* window = SDL_GetWindowFromID (windowId);
    ASSERT_NE (window, nullptr);
    ASSERT_TRUE (SDL_SyncWindow (window));
    auto* native = recorder.getNativeComponent();
    const auto size = native->getSize();

    recorder.setFullScreen (true);
    if (! SDL_SyncWindow (window) || ! native->isFullScreen())
        GTEST_SKIP() << "fullscreen unavailable";

    recorder.setFullScreen (false);
    ASSERT_TRUE (SDL_SyncWindow (window));
    EXPECT_FALSE (native->isFullScreen());
    EXPECT_EQ (size, native->getSize());
}

TEST_F (ComponentNativeTouchThreadTests, WindowWithoutMouseFocusDoesNotPollHover)
{
    struct MoveFilter final : DesktopInputFilter
    {
        bool mouseEventFiltered (InputEventType type, Component& root, const MouseEvent&) override
        {
            if (type == InputEventType::mouseMove && &root == target)
                ++moves;

            return false;
        }

        Component* target = nullptr;
        int moves = 0;
    } filter;

    recorder.getNativeComponent()->setVisible (false);
    ASSERT_NE (SDL_GetMouseFocus(), SDL_GetWindowFromID (windowId));
    filter.target = &recorder;
    Desktop::getInstance()->addInputFilter (&filter);
    recorder.setPosition ({ 300, 300 });
    runDispatchLoopUntil (50);
    Desktop::getInstance()->removeInputFilter (&filter);
    EXPECT_EQ (0, filter.moves);
}
#endif

TEST_F (ComponentNativeTouchThreadTests, TouchFromAnotherThreadIsHandledOnTheMessageThread)
{
    std::thread ([this] { pushFingerEvent (SDL_EVENT_FINGER_DOWN); }).join();

    // Nothing may reach the component from the pushing thread, it races the render thread there
    EXPECT_EQ (0, recorder.mouseDownCount.load());

    runDispatchLoopUntil (50);

    EXPECT_EQ (1, recorder.mouseDownCount.load());
    EXPECT_TRUE (recorder.mouseDownOnMessageThread.load());

    pushFingerEvent (SDL_EVENT_FINGER_UP);
    runDispatchLoopUntil (10);
}

TEST_F (ComponentNativeTouchThreadTests, TapEntersBeforeDownAndExitsAfterUp)
{
    pushFingerEvent (SDL_EVENT_FINGER_DOWN);
    runDispatchLoopUntil (50);

    EXPECT_EQ (1, recorder.mouseEnterCount.load());
    EXPECT_EQ (0, recorder.mouseExitCount.load());

    pushFingerEvent (SDL_EVENT_FINGER_UP);
    runDispatchLoopUntil (50);

    EXPECT_EQ (1, recorder.mouseEnterCount.load());
    EXPECT_EQ (1, recorder.mouseExitCount.load());
    EXPECT_LT (recorder.mouseEnterOrder.load(), recorder.mouseDownOrder.load());
    EXPECT_LT (recorder.mouseDownOrder.load(), recorder.mouseUpOrder.load());
    EXPECT_LT (recorder.mouseUpOrder.load(), recorder.mouseExitOrder.load());
}

TEST_F (ComponentNativeTouchThreadTests, TouchDownReachesGlobalMouseListenersBeforeTheComponent)
{
    struct GlobalRecorder final : MouseListener
    {
        explicit GlobalRecorder (TouchRecorder& touchRecorder)
            : recorder (touchRecorder)
        {
        }

        void mouseDown (const MouseEvent& event) override
        {
            if (! event.isTouch())
                return;

            ++mouseDownCount;
            mouseDownOrder = ++recorder.eventSequence;
            screenPosition = event.getScreenPosition();
        }

        TouchRecorder& recorder;
        int mouseDownCount = 0;
        int mouseDownOrder = 0;
        Point<float> screenPosition;
    };

    GlobalRecorder globalRecorder (recorder);
    Desktop::getInstance()->addGlobalMouseListener (&globalRecorder);

    pushFingerEvent (SDL_EVENT_FINGER_DOWN);
    runDispatchLoopUntil (50);

    Desktop::getInstance()->removeGlobalMouseListener (&globalRecorder);

    EXPECT_EQ (1, globalRecorder.mouseDownCount);
    EXPECT_LT (globalRecorder.mouseDownOrder, recorder.mouseDownOrder.load());

    // Listeners locate popups by screen position: it must match where the component was pressed.
    // Both are taken during the press, X11 may report another window origin after the dispatch loop.
    EXPECT_NEAR (recorder.mouseDownScreenPosition.getX(), globalRecorder.screenPosition.getX(), 1.0f);
    EXPECT_NEAR (recorder.mouseDownScreenPosition.getY(), globalRecorder.screenPosition.getY(), 1.0f);

    pushFingerEvent (SDL_EVENT_FINGER_UP);
    runDispatchLoopUntil (50);
}

TEST_F (ComponentNativeTouchThreadTests, CanceledTouchExitsTheComponent)
{
    pushFingerEvent (SDL_EVENT_FINGER_DOWN);
    runDispatchLoopUntil (50);

    pushFingerEvent (SDL_EVENT_FINGER_CANCELED);
    runDispatchLoopUntil (50);

    EXPECT_EQ (1, recorder.mouseEnterCount.load());
    EXPECT_EQ (1, recorder.mouseExitCount.load());
}

TEST_F (ComponentNativeTouchThreadTests, WindowRemovedByAnEventHandlerOutlivesTheDispatchOfTheEvent)
{
    pushFingerEvent (SDL_EVENT_FINGER_DOWN);
    runDispatchLoopUntil (50);

    recorder.removeFromDesktopOnMouseUp = true;

    // Pushed from the message thread, the event is handled before SDL_PushEvent returns
    pushFingerEvent (SDL_EVENT_FINGER_UP);

    EXPECT_FALSE (recorder.isOnDesktop());

    // SDL goes on using the window of the event it was dispatching
    auto* window = SDL_GetWindowFromID (windowId);
    ASSERT_NE (nullptr, window);
    EXPECT_EQ (0u, SDL_GetWindowFlags (window) & SDL_WINDOW_HIDDEN);

    runDispatchLoopUntil (50);

    EXPECT_EQ (nullptr, SDL_GetWindowFromID (windowId));
}

TEST_F (ComponentNativeTouchThreadTests, WindowRemovedByGlobalMouseMoveOutlivesEventDispatch)
{
    struct Listener final : MouseListener
    {
        explicit Listener (Component& target)
            : component (target)
        {
        }

        void mouseMove (const MouseEvent&) override
        {
            component.removeFromDesktop();
        }

        Component& component;
    };

    Listener listener (recorder);
    Desktop::getInstance()->addGlobalMouseListener (&listener);

    SDL_Event event {};
    event.motion.type = SDL_EVENT_MOUSE_MOTION;
    event.motion.windowID = windowId;
    SDL_PushEvent (&event);

    Desktop::getInstance()->removeGlobalMouseListener (&listener);
    EXPECT_FALSE (recorder.isOnDesktop());
    EXPECT_NE (nullptr, SDL_GetWindowFromID (windowId));

    runDispatchLoopUntil (50);
    EXPECT_EQ (nullptr, SDL_GetWindowFromID (windowId));
}

TEST_F (ComponentNativeTouchThreadTests, WheelEventsCarryTheScrollDirectionOfTheSystem)
{
    struct WheelRecorder final : MouseListener
        , DesktopInputFilter
    {
        bool mouseWheel (const MouseEvent&, const MouseWheelData& wheelData) override
        {
            fromListener = wheelData;
            return false;
        }

        bool mouseWheelFiltered (Component&, const MouseEvent&, const MouseWheelData& wheelData) override
        {
            fromFilter = wheelData;
            return true;
        }

        MouseWheelData fromListener, fromFilter;
    };

    WheelRecorder wheelRecorder;
    Desktop::getInstance()->addGlobalMouseListener (&wheelRecorder);
    Desktop::getInstance()->addInputFilter (&wheelRecorder);

    for (const auto direction : { SDL_MOUSEWHEEL_FLIPPED, SDL_MOUSEWHEEL_NORMAL })
    {
        SDL_Event event {};
        event.wheel.type = SDL_EVENT_MOUSE_WHEEL;
        event.wheel.windowID = windowId;
        event.wheel.x = 1.0f;
        event.wheel.y = -2.0f;
        event.wheel.direction = direction;

        SDL_PushEvent (&event);
        runDispatchLoopUntil (50);

        const MouseWheelData expected (1.0f, -2.0f, direction == SDL_MOUSEWHEEL_FLIPPED);
        EXPECT_EQ (expected, wheelRecorder.fromListener);
        EXPECT_EQ (expected, wheelRecorder.fromFilter);
    }

    Desktop::getInstance()->removeInputFilter (&wheelRecorder);
    Desktop::getInstance()->removeGlobalMouseListener (&wheelRecorder);
}

class ComponentNativeFocusTests : public ComponentNativeTouchThreadTests
{
protected:
    ComponentNativeFocusTests() { focusable = true; }
};

TEST_F (ComponentNativeFocusTests, OnlyUnhandledTabTraversesAndModalFocusIsContained)
{
    struct Field final : Component
    {
        bool consume = true;
        bool keyDown (const KeyPress& key, const Point<float>&) override { return consume && key.getKey() == KeyPress::tabKey; }
    };

    Field first, second;
    for (auto* field : { &first, &second })
    {
        field->setOpaque (false);
        recorder.addAndMakeVisible (*field);
        field->setWantsKeyboardFocus (true);
        field->setBounds (field == &first ? 0.0f : 40.0f, 0.0f, 30.0f, 20.0f);
    }

    first.takeKeyboardFocus();
    runDispatchLoopUntil (50);
    if (! first.hasKeyboardFocus())
        GTEST_SKIP() << "The window manager did not grant focus";

    const auto tab = [&] (SDL_Keymod modifiers)
    {
        SDL_Event event {};
        event.key.type = SDL_EVENT_KEY_DOWN;
        event.key.windowID = windowId;
        event.key.key = SDLK_TAB;
        event.key.scancode = SDL_SCANCODE_TAB;
        event.key.mod = modifiers;
        event.key.down = true;
        SDL_PushEvent (&event);
        event.key.type = SDL_EVENT_KEY_UP;
        event.key.down = false;
        SDL_PushEvent (&event);
        runDispatchLoopUntil (10);
    };

    tab (SDL_KMOD_NONE);
    EXPECT_TRUE (first.hasKeyboardFocus());
    first.consume = second.consume = false;
    tab (SDL_KMOD_LCTRL);
    EXPECT_TRUE (first.hasKeyboardFocus());
    tab (SDL_KMOD_NONE);
    EXPECT_TRUE (second.hasKeyboardFocus());
    tab (SDL_KMOD_LSHIFT);
    EXPECT_TRUE (first.hasKeyboardFocus());

    auto* peer = recorder.getNativeComponent();
    peer->setFocusBoundary (first, true);
    second.takeKeyboardFocus (FocusChangeType::focusChangedByAccessibility);
    EXPECT_TRUE (first.hasKeyboardFocus());
    peer->setFocusBoundary (first, false);
    first.setEnabled (false);
    EXPECT_TRUE (second.hasKeyboardFocus());
    recorder.removeChildComponent (second);
    EXPECT_EQ (nullptr, peer->getFocusedComponent());
}

TEST_F (ComponentNativeFocusTests, GroupRemembersTheLastMemberUntilItBecomesUnavailable)
{
    Component group, first, second, next;
    group.setOpaque (false);
    group.setFocusGroup (true);
    group.setBounds (0, 0, 90, 40);
    recorder.addAndMakeVisible (group);
    group.addAndMakeVisible (first);
    group.addAndMakeVisible (second);
    recorder.addAndMakeVisible (next);
    for (auto* field : { &first, &second, &next })
    {
        field->setOpaque (false);
        field->setWantsKeyboardFocus (true);
    }
    first.setBounds (0, 0, 30, 20);
    second.setBounds (40, 0, 30, 20);
    next.setBounds (100, 0, 30, 20);

    first.takeKeyboardFocus();
    runDispatchLoopUntil (50);
    if (! first.hasKeyboardFocus())
        GTEST_SKIP() << "The window manager did not grant focus";

    EXPECT_TRUE (recorder.moveKeyboardFocus (FocusMove::right));
    EXPECT_TRUE (second.hasKeyboardFocus());
    EXPECT_TRUE (recorder.moveKeyboardFocus (FocusMove::next));
    EXPECT_TRUE (next.hasKeyboardFocus());
    EXPECT_TRUE (recorder.moveKeyboardFocus (FocusMove::next));
    EXPECT_TRUE (second.hasKeyboardFocus());
    second.setVisible (false);
    EXPECT_EQ (&first, group.findKeyboardFocusTarget (FocusMove::first));
}

TEST_F (ComponentNativeFocusTests, ReentrantFocusRequestWinsAndNotifiesOnce)
{
    struct Redirect final : Component
    {
        Component* destination = nullptr;
        void focusLost() override
        {
            if (auto* target = std::exchange (destination, nullptr))
                target->takeKeyboardFocus (FocusChangeType::focusChangedByAccessibility);
        }
    };

    Redirect first, second, third;
    for (auto* field : { &first, &second, &third })
    {
        field->setOpaque (false);
        recorder.addAndMakeVisible (*field);
        field->setWantsKeyboardFocus (true);
    }
    first.takeKeyboardFocus();
    runDispatchLoopUntil (50);
    if (! first.hasKeyboardFocus())
        GTEST_SKIP() << "The window manager did not grant focus";

    int changes = 0;
    auto* peer = recorder.getNativeComponent();
    peer->onKeyboardFocusChanged = [&] (WeakReference<Component> oldTarget, WeakReference<Component> newTarget, FocusChangeType cause)
    {
        ++changes;
        EXPECT_EQ (&first, oldTarget.get());
        EXPECT_EQ (&third, newTarget.get());
        EXPECT_EQ (FocusChangeType::focusChangedByAccessibility, cause);
    };
    first.destination = &third;
    second.takeKeyboardFocus();
    third.takeKeyboardFocus();
    EXPECT_TRUE (third.hasKeyboardFocus());
    EXPECT_FALSE (second.isFocused());
    EXPECT_EQ (1, changes);
    peer->onKeyboardFocusChanged = nullptr;
}

TEST_F (ComponentNativeFocusTests, DeletingTheFocusedControlMovesToTheNextStop)
{
    auto first = std::make_unique<Component>();
    Component second;
    for (auto* field : { first.get(), &second })
    {
        field->setOpaque (false);
        field->setWantsKeyboardFocus (true);
        field->setBounds (field == first.get() ? 0 : 40, 0, 30, 20);
        recorder.addAndMakeVisible (*field);
    }

    first->takeKeyboardFocus();
    runDispatchLoopUntil (50);
    if (! first->hasKeyboardFocus())
        GTEST_SKIP() << "The window manager did not grant focus";

    first.reset();
    EXPECT_TRUE (second.hasKeyboardFocus());
}

TEST_F (ComponentNativeFocusTests, ActivationRestoresTextInputOnlyForAValidTarget)
{
    struct Editor final : Component, TextInputTarget
    {
        Rectangle<float> getTextInputRect() const override { return getLocalBounds(); }
        void focusGained() override { requestTextInput(); }
        void focusLost() override { relinquishTextInput(); }
    };

    Editor editor;
    editor.setOpaque (false);
    editor.setWantsKeyboardFocus (true);
    editor.setBounds (0, 0, 100, 30);
    recorder.addAndMakeVisible (editor);
    editor.takeKeyboardFocus();
    runDispatchLoopUntil (50);
    if (! editor.hasKeyboardFocus())
        GTEST_SKIP() << "The window manager did not grant focus";

    const auto activate = [&] (bool active)
    {
        SDL_Event event {};
        event.window.type = active ? SDL_EVENT_WINDOW_FOCUS_GAINED : SDL_EVENT_WINDOW_FOCUS_LOST;
        event.window.windowID = windowId;
        SDL_PushEvent (&event);
        runDispatchLoopUntil (10);
    };

    EXPECT_TRUE (editor.isTextInputActive());
    activate (false);
    EXPECT_FALSE (editor.isFocused());
    EXPECT_FALSE (editor.hasKeyboardFocus());
    EXPECT_FALSE (editor.isTextInputActive());
    activate (true);
    EXPECT_TRUE (editor.isFocused());
    EXPECT_TRUE (editor.isTextInputActive());
    activate (false);
    editor.setEnabled (false);
    activate (true);
    EXPECT_FALSE (editor.isTextInputActive());
    EXPECT_EQ (nullptr, recorder.getNativeComponent()->getFocusedComponent());
}

TEST_F (ComponentNativeTouchThreadTests, WheelGoesToTheComponentUnderThePointerNotTheFocusedOne)
{
    struct WheelCounter final : Component
    {
        WheelCounter() { setOpaque (false); }

        bool mouseWheel (const MouseEvent&, const MouseWheelData&) override
        {
            ++wheelCount;
            return true;
        }

        int wheelCount = 0;
    };

    struct PointerProbe final : DesktopInputFilter
    {
        bool mouseWheelFiltered (Component&, const MouseEvent& event, const MouseWheelData&) override
        {
            position = event.getPosition();
            return false;
        }

        Point<float> position;
    };

    WheelCounter underPointer, focused;
    recorder.addAndMakeVisible (underPointer);
    recorder.addAndMakeVisible (focused);
    underPointer.setBounds (recorder.getLocalBounds());

    // Out of the window, so the system pointer is never over it wherever it rests
    focused.setBounds (recorder.getWidth() + 10.0f, 0.0f, 10.0f, 10.0f);
    focused.setWantsKeyboardFocus (true);

    // Taking the focus raises a window that shows, over the desktop of whoever runs the tests
    recorder.getNativeComponent()->setVisible (false);
    focused.takeKeyboardFocus();

    PointerProbe pointerProbe;
    Desktop::getInstance()->addInputFilter (&pointerProbe);

    SDL_Event event {};
    event.wheel.type = SDL_EVENT_MOUSE_WHEEL;
    event.wheel.windowID = windowId;
    event.wheel.y = 1.0f;

    SDL_PushEvent (&event);
    runDispatchLoopUntil (50);

    Desktop::getInstance()->removeInputFilter (&pointerProbe);

    EXPECT_EQ (0, focused.wheelCount);
    EXPECT_EQ (recorder.getLocalBounds().contains (pointerProbe.position) ? 1 : 0, underPointer.wheelCount);
}
