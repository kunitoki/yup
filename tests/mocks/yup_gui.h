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

#include <gmock/gmock.h>

#include <yup_gui/yup_gui.h>

// ==============================================================================
// Mock yup::MouseListener
// ==============================================================================

class MockMouseListener : public yup::MouseListener
{
public:
    MOCK_METHOD (void, mouseEnter, (const yup::MouseEvent&), (override));
    MOCK_METHOD (void, mouseExit, (const yup::MouseEvent&), (override));
    MOCK_METHOD (void, mouseDown, (const yup::MouseEvent&), (override));
    MOCK_METHOD (void, mouseUp, (const yup::MouseEvent&), (override));
    MOCK_METHOD (void, mouseMove, (const yup::MouseEvent&), (override));
    MOCK_METHOD (void, mouseDrag, (const yup::MouseEvent&), (override));
    MOCK_METHOD (void, mouseDoubleClick, (const yup::MouseEvent&), (override));
    MOCK_METHOD (bool, mouseWheel, (const yup::MouseEvent&, const yup::MouseWheelData&), (override));
};

// ==============================================================================
// Mock yup::ComponentListener
// ==============================================================================

class MockComponentListener : public yup::ComponentListener
{
public:
    MOCK_METHOD (void, componentMoved, (yup::Component&), (override));
    MOCK_METHOD (void, componentResized, (yup::Component&), (override));
    MOCK_METHOD (void, componentBeingDeleted, (yup::Component&), (override));
};

// ==============================================================================
// Mock yup::Component
//
// Provides MOCK_METHOD overrides for all Component virtual callbacks so tests
// can use EXPECT_CALL / ON_CALL instead of hand-rolled boolean tracking.
// ==============================================================================

class MockComponent : public yup::Component
{
public:
    using yup::Component::Component;

    ~MockComponent() override = default;

    // Lifecycle / hierarchy
    MOCK_METHOD (void, enablementChanged, (), (override));
    MOCK_METHOD (void, visibilityChanged, (), (override));
    MOCK_METHOD (void, moved, (), (override));
    MOCK_METHOD (void, resized, (), (override));
    MOCK_METHOD (void, displayChanged, (), (override));
    MOCK_METHOD (void, attachedToNative, (), (override));
    MOCK_METHOD (void, detachedFromNative, (), (override));
    MOCK_METHOD (void, userTriedToCloseWindow, (), (override));
    MOCK_METHOD (void, focusGained, (), (override));
    MOCK_METHOD (void, focusLost, (), (override));
    MOCK_METHOD (void, focusOfChildComponentChanged, (yup::Component*, yup::FocusChangeType), (override));
    MOCK_METHOD (void, parentHierarchyChanged, (), (override));
    MOCK_METHOD (void, childrenChanged, (), (override));
    MOCK_METHOD (void, childBoundsChanged, (yup::Component*), (override));
    MOCK_METHOD (void, parentSizeChanged, (), (override));
    MOCK_METHOD (void, indexInParentChildrenChanged, (int, int), (override));

    // Rendering
    MOCK_METHOD (void, paint, (yup::Graphics&), (override));
    MOCK_METHOD (void, paintOverChildren, (yup::Graphics&), (override));
    MOCK_METHOD (void, styleChanged, (), (override));

    // Input
    MOCK_METHOD (void, mouseEnter, (const yup::MouseEvent&), (override));
    MOCK_METHOD (void, mouseExit, (const yup::MouseEvent&), (override));
    MOCK_METHOD (void, mouseDown, (const yup::MouseEvent&), (override));
    MOCK_METHOD (void, mouseMove, (const yup::MouseEvent&), (override));
    MOCK_METHOD (void, mouseDrag, (const yup::MouseEvent&), (override));
    MOCK_METHOD (void, mouseUp, (const yup::MouseEvent&), (override));
    MOCK_METHOD (void, mouseDoubleClick, (const yup::MouseEvent&), (override));
    MOCK_METHOD (bool, mouseWheel, (const yup::MouseEvent&, const yup::MouseWheelData&), (override));
    MOCK_METHOD (bool, keyDown, (const yup::KeyPress&, const yup::Point<float>&), (override));
    MOCK_METHOD (bool, keyUp, (const yup::KeyPress&, const yup::Point<float>&), (override));
    MOCK_METHOD (void, textInput, (const yup::String&), (override));
    MOCK_METHOD (bool, keyStateChanged, (const yup::KeyPress&, bool), (override));
    MOCK_METHOD (void, modifierKeysChanged, (const yup::KeyModifiers&), (override));

    // Display / transform
    MOCK_METHOD (void, contentScaleChanged, (float), (override));
    MOCK_METHOD (void, safeAreaChanged, (), (override));
    MOCK_METHOD (void, transformChanged, (), (override));
};

// ==============================================================================
// Mock yup::ComponentStyle
// ==============================================================================

class MockComponentStyle : public yup::ComponentStyle
{
public:
    MOCK_METHOD (void, paint, (yup::Graphics&, const yup::ApplicationTheme&, const yup::Component&), (override));
};

// ==============================================================================
// Stub yup::ComponentNative recording the areas it is asked to repaint
// ==============================================================================

class StubComponentNative final : public yup::ComponentNative
{
public:
    StubComponentNative (yup::Component& comp, const Flags& f)
        : yup::ComponentNative (comp, f)
    {
    }

    void setTitle (const yup::String&) override {}

    yup::String getTitle() const override { return {}; }

    void setVisible (bool) override {}

    bool isVisible() const override { return false; }

    bool isResizable() const override { return false; }

    void setResizable (bool) override {}

    void toFront() override {}

    void setSize (const yup::Size<int>&) override {}

    yup::Size<int> getSize() const override { return {}; }

    yup::Size<int> getContentSize() const override { return {}; }

    yup::Point<int> getPosition() const override { return {}; }

    void setPosition (const yup::Point<int>&) override {}

    yup::Rectangle<int> getBounds() const override { return {}; }

    void setBounds (const yup::Rectangle<int>&) override {}

    yup::Rectangle<int> getSafeAreaBounds() const override { return {}; }

    void setFullScreen (bool) override {}

    bool isFullScreen() const override { return false; }

    bool isDecorated() const override { return false; }

    void setOpacity (float) override {}

    float getOpacity() const override { return 1.0f; }

    void setFocusedComponent (yup::Component*, yup::FocusChangeType) override {}

    yup::Component* getFocusedComponent() const override { return nullptr; }

    yup::Component* getPointerTarget() const override { return nullptr; }

    bool isContinuousRepaintingEnabled() const override { return false; }

    void enableContinuousRepainting (bool) override {}

    bool isAtomicModeEnabled() const override { return false; }

    void enableAtomicMode (bool) override {}

    bool isWireframeEnabled() const override { return false; }

    void enableWireframe (bool) override {}

    void setAspectRatio (std::optional<float>) override {}

    std::optional<float> getAspectRatio() const override { return std::nullopt; }

    yup::GpuTriangulationThresholds getTriangulationThresholds() const override { return thresholds; }

    void setTriangulationThresholds (const yup::GpuTriangulationThresholds& newThresholds) override { thresholds = newThresholds; }

    yup::GpuTriangulationThresholds thresholds;

    void repaint() override
    {
        repaintAreas.clearQuick();
        repaintAreas.add (component.getBounds());
    }

    void repaint (const yup::Rectangle<float>& rect) override
    {
        repaintAreas.add (rect);
    }

    const yup::RectangleList<float>& getRepaintAreas() const override
    {
        return repaintAreas;
    }

    void startTextInput (yup::Component&) override {}

    void stopTextInput (yup::Component&) override {}

    void updateTextInputRect (yup::Component&) override {}

    float getScaleDpi() const override { return 1.0f; }

    float getCurrentFrameRate() const override { return 60.0f; }

    float getDesiredFrameRate() const override
    {
        return requestedFrameRate.value_or (vsyncEnabled ? displayRefreshRate : 60.0f);
    }

    void setDesiredFrameRate (std::optional<float> newFrameRate) override { requestedFrameRate = newFrameRate; }

    bool isVsyncEnabled() const override { return vsyncEnabled; }

    void setVsyncEnabled (bool shouldEnable) override { vsyncEnabled = shouldEnable; }

    void* getNativeHandle() const override { return nullptr; }

    rive::Factory* getFactory() override { return nullptr; }

    yup::GraphicsContext* getGraphicsContext() override { return nullptr; }

    void setGlobalMouseCaptureActive (bool) override {}

    void cancelCurrentMouseGesture() override {}

    yup::Component& getComponent() const { return component; }

    Flags getFlags() const { return flags; }

    using yup::ComponentNative::callFrameListeners;
    using yup::ComponentNative::hasFrameListeners;
    using yup::ComponentNative::hasThemeChanged;

    yup::RectangleList<float> repaintAreas;
    std::optional<float> requestedFrameRate;
    float displayRefreshRate = 120.0f;
    bool vsyncEnabled = false;

    YUP_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StubComponentNative)
};

// ==============================================================================
// Stub yup::ComponentNative recording focus, pointer target and unbounded mouse movement
// ==============================================================================

class TestComponentNative final : public yup::ComponentNative
{
public:
    TestComponentNative (yup::Component& component)
        : yup::ComponentNative (component, defaultFlags)
    {
    }

    void setTitle (const yup::String&) override {}

    yup::String getTitle() const override { return {}; }

    void setVisible (bool) override {}

    bool isVisible() const override { return false; }

    bool isResizable() const override { return false; }

    void setResizable (bool) override {}

    void toFront() override {}

    void setSize (const yup::Size<int>&) override {}

    yup::Size<int> getSize() const override { return {}; }

    yup::Size<int> getContentSize() const override { return {}; }

    yup::Point<int> getPosition() const override { return {}; }

    void setPosition (const yup::Point<int>&) override {}

    yup::Rectangle<int> getBounds() const override { return {}; }

    void setBounds (const yup::Rectangle<int>&) override {}

    yup::Rectangle<int> getSafeAreaBounds() const override { return {}; }

    void setFullScreen (bool) override {}

    bool isFullScreen() const override { return false; }

    bool isDecorated() const override { return false; }

    void setOpacity (float) override {}

    float getOpacity() const override { return 1.0f; }

    void setFocusedComponent (yup::Component* component, yup::FocusChangeType) override
    {
        focusedComponent = component;
    }

    yup::Component* getFocusedComponent() const override { return focusedComponent; }

    bool isEmbedded() const override { return embedded; }
    bool embedded = false;

    yup::Component* getPointerTarget() const override { return pointerTarget; }

    bool isContinuousRepaintingEnabled() const override { return false; }

    void enableContinuousRepainting (bool) override {}

    bool isAtomicModeEnabled() const override { return false; }

    void enableAtomicMode (bool) override {}

    bool isWireframeEnabled() const override { return false; }

    void enableWireframe (bool) override {}

    void setAspectRatio (std::optional<float> newAspectRatio) override { aspectRatio = newAspectRatio; }

    std::optional<float> getAspectRatio() const override { return aspectRatio; }

    yup::GpuTriangulationThresholds getTriangulationThresholds() const override { return thresholds; }

    void setTriangulationThresholds (const yup::GpuTriangulationThresholds& newThresholds) override { thresholds = newThresholds; }

    yup::GpuTriangulationThresholds thresholds;
    std::optional<float> aspectRatio;

    void repaint() override {}

    void repaint (const yup::Rectangle<float>&) override {}

    const yup::RectangleList<float>& getRepaintAreas() const override
    {
        static yup::RectangleList<float> r;
        return r;
    }

    void startTextInput (yup::Component&) override {}

    void stopTextInput (yup::Component&) override {}

    void updateTextInputRect (yup::Component&) override {}

    float getScaleDpi() const override { return 1.0f; }

    float getCurrentFrameRate() const override { return 60.0f; }

    float getDesiredFrameRate() const override { return 60.0f; }

    void setDesiredFrameRate (std::optional<float>) override {}

    bool isVsyncEnabled() const override { return false; }

    void setVsyncEnabled (bool) override {}

    void* getNativeHandle() const override { return nullptr; }

    rive::Factory* getFactory() override { return nullptr; }

    yup::GraphicsContext* getGraphicsContext() override { return nullptr; }

    void setGlobalMouseCaptureActive (bool) override {}

    void cancelCurrentMouseGesture() override {}

    void enableUnboundedMouseMovement (bool shouldBeEnabled, std::optional<yup::Point<float>> cursorPosition) override
    {
        unboundedMouseMovement = shouldBeEnabled;
        unboundedCursorPosition = cursorPosition;
        ++unboundedMouseRequests;
    }

    bool isUnboundedMouseMovementEnabled() const override { return unboundedMouseMovement; }

    yup::Component* pointerTarget = nullptr;
    bool unboundedMouseMovement = false;
    std::optional<yup::Point<float>> unboundedCursorPosition;
    int unboundedMouseRequests = 0;

private:
    yup::Component* focusedComponent = nullptr;
};

// ==============================================================================
// Access to the internals of yup::Component
// ==============================================================================

namespace yup
{

template <>
class ComponentTestHelper<Component>
{
public:
    static void attachMockNative (Component& component)
    {
        jassert (component.native == nullptr);
        component.native = new TestComponentNative (component);
    }

    /** Attaches a native the caller built, which the component then owns. */
    static void attachNative (Component& component, ComponentNative* newNative)
    {
        jassert (component.native == nullptr);
        component.native = newNative;
    }

    static void detachMockNative (Component& component)
    {
        component.native = nullptr;
    }

    static void triggerPaint (Component& comp,
                              Graphics& g,
                              const Rectangle<float>& repaintArea,
                              bool renderContinuous = false)
    {
        comp.internalPaint (g, RectangleList<float> { repaintArea }, renderContinuous);
    }

    static void triggerPaint (Component& comp,
                              Graphics& g,
                              const RectangleList<float>& repaintRegion,
                              bool renderContinuous = false)
    {
        comp.internalPaint (g, repaintRegion, renderContinuous);
    }

    static void triggerInternalResized (Component& comp, int width, int height)
    {
        comp.internalResized (width, height);
    }

    static void triggerInternalMoved (Component& comp, int xpos, int ypos)
    {
        comp.internalMoved (xpos, ypos);
    }

    static void triggerInternalContentScaleChanged (Component& comp, float dpiScale)
    {
        comp.internalContentScaleChanged (dpiScale);
    }

    static void triggerSafeAreaChanged (Component& comp)
    {
        comp.internalSafeAreaChanged();
    }

    static void setOnDesktop (Component& comp, bool value)
    {
        comp.flags.onDesktop = value;
    }

    static void triggerDisplayChanged (Component& comp)
    {
        comp.internalDisplayChanged();
    }

    static void triggerUserTriedToCloseWindow (Component& comp)
    {
        comp.internalUserTriedToCloseWindow();
    }

    static bool triggerKeyDown (Component& comp, const KeyPress& keys, const Point<float>& position)
    {
        return comp.internalKeyDown (keys, position);
    }

    static bool triggerKeyUp (Component& comp, const KeyPress& keys, const Point<float>& position)
    {
        return comp.internalKeyUp (keys, position);
    }

    static void triggerTextInput (Component& comp, const String& text)
    {
        comp.internalTextInput (text);
    }

    static void triggerKeyStateChanged (Component& comp, const KeyPress& keys, bool isDown)
    {
        comp.internalKeyStateChanged (keys, isDown);
    }

    static void triggerModifierKeysChanged (Component& comp, const KeyModifiers& modifiers)
    {
        comp.internalModifierKeysChanged (modifiers);
    }

    static void triggerFocusOfComponentChanged (Component& comp, FocusChangeType cause)
    {
        comp.internalFocusOfComponentChanged (cause);
    }

    static void triggerMouseEnter (Component& comp, const MouseEvent& event)
    {
        comp.internalMouseEnter (event);
    }

    static void triggerMouseExit (Component& comp, const MouseEvent& event)
    {
        comp.internalMouseExit (event);
    }

    static void triggerMouseDown (Component& comp, const MouseEvent& event)
    {
        comp.internalMouseDown (event);
    }

    static void triggerMouseMove (Component& comp, const MouseEvent& event)
    {
        comp.internalMouseMove (event);
    }

    static void triggerMouseDrag (Component& comp, const MouseEvent& event)
    {
        comp.internalMouseDrag (event);
    }

    static void triggerMouseUp (Component& comp, const MouseEvent& event)
    {
        comp.internalMouseUp (event);
    }

    static void triggerMouseDoubleClick (Component& comp, const MouseEvent& event)
    {
        comp.internalMouseDoubleClick (event);
    }

    static void triggerMouseWheel (Component& comp, const MouseEvent& event, const MouseWheelData& wheelData)
    {
        comp.internalMouseWheel (event, wheelData);
    }

    static void triggerGesture (Component& comp, const GestureEvent& event)
    {
        comp.internalGesture (event);
    }

    static void triggerInternalMouseDown (Component& comp, const MouseEvent& event)
    {
        comp.internalMouseDown (event);
    }

    static void triggerVisibilityChanged (Component& comp)
    {
        comp.internalVisibilityChanged();
    }

    static void triggerAttachedToNative (Component& comp)
    {
        comp.internalAttachedToNative();
    }

    static void triggerDetachedFromNative (Component& comp)
    {
        comp.internalDetachedFromNative();
    }

    static std::optional<RectangleList<float>> takeEffectDirtyRegion (Component& comp, bool renderContinuous)
    {
        return comp.takeEffectDirtyRegion (renderContinuous);
    }

    /** Returns whether a component keeps any of the canvases it paints itself into. */
    static bool keepsCanvases (const Component& comp)
    {
        return comp.cachedTextureCanvas != nullptr
            || comp.effectOffscreenCanvas != nullptr
            || comp.filterIntermediateCanvas != nullptr
            || comp.presentedCanvas != nullptr;
    }
};

} // namespace yup
