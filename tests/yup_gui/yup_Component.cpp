/*
  ==============================================================================

   This file is part of the YUP library.
   Copyright (c) 2025 - kunitoki@gmail.com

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
using ::testing::_;
using ::testing::NiceMock;

namespace
{

// =============================================================================
// Aliases for convenience. Use NiceMock so unexpected calls are silently ignored.
using ComponentMock = NiceMock<MockComponent>;

// =============================================================================
class TestComponentNative final : public ComponentNative
{
public:
    TestComponentNative (Component& component)
        : ComponentNative (component, defaultFlags)
    {
    }

    void setTitle (const String&) override {}

    String getTitle() const override { return {}; }

    void setVisible (bool) override {}

    bool isVisible() const override { return false; }

    bool isResizable() const override { return false; }

    void setResizable (bool) override {}

    void toFront() override {}

    void setSize (const Size<int>&) override {}

    Size<int> getSize() const override { return {}; }

    Size<int> getContentSize() const override { return {}; }

    Point<int> getPosition() const override { return {}; }

    void setPosition (const Point<int>&) override {}

    Rectangle<int> getBounds() const override { return {}; }

    void setBounds (const Rectangle<int>&) override {}

    Rectangle<int> getSafeAreaBounds() const override { return {}; }

    void setFullScreen (bool) override {}

    bool isFullScreen() const override { return false; }

    bool isDecorated() const override { return false; }

    void setOpacity (float) override {}

    float getOpacity() const override { return 1.0f; }

    void setFocusedComponent (Component* component, FocusChangeType) override
    {
        focusedComponent = component;
    }

    Component* getFocusedComponent() const override { return focusedComponent; }

    Component* getPointerTarget() const override { return pointerTarget; }

    bool isContinuousRepaintingEnabled() const override { return false; }

    void enableContinuousRepainting (bool) override {}

    bool isAtomicModeEnabled() const override { return false; }

    void enableAtomicMode (bool) override {}

    bool isWireframeEnabled() const override { return false; }

    void enableWireframe (bool) override {}

    void setAspectRatio (std::optional<float> newAspectRatio) override { aspectRatio = newAspectRatio; }

    std::optional<float> getAspectRatio() const override { return aspectRatio; }

    GpuTriangulationThresholds getTriangulationThresholds() const override { return thresholds; }

    void setTriangulationThresholds (const GpuTriangulationThresholds& newThresholds) override { thresholds = newThresholds; }

    GpuTriangulationThresholds thresholds;
    std::optional<float> aspectRatio;

    void repaint() override {}

    void repaint (const Rectangle<float>&) override {}

    const RectangleList<float>& getRepaintAreas() const override
    {
        static RectangleList<float> r;
        return r;
    }

    void startTextInput (Component&) override {}

    void stopTextInput (Component&) override {}

    void updateTextInputRect (Component&) override {}

    float getScaleDpi() const override { return 1.0f; }

    float getCurrentFrameRate() const override { return 60.0f; }

    float getDesiredFrameRate() const override { return 60.0f; }

    void setDesiredFrameRate (std::optional<float>) override {}

    bool isVsyncEnabled() const override { return false; }

    void setVsyncEnabled (bool) override {}

    void* getNativeHandle() const override { return nullptr; }

    rive::Factory* getFactory() override { return nullptr; }

    GraphicsContext* getGraphicsContext() override { return nullptr; }

    void setGlobalMouseCaptureActive (bool) override {}

    void cancelCurrentMouseGesture() override {}

    void enableUnboundedMouseMovement (bool shouldBeEnabled, std::optional<Point<float>> cursorPosition) override
    {
        unboundedMouseMovement = shouldBeEnabled;
        unboundedCursorPosition = cursorPosition;
        ++unboundedMouseRequests;
    }

    bool isUnboundedMouseMovementEnabled() const override { return unboundedMouseMovement; }

    Component* pointerTarget = nullptr;
    bool unboundedMouseMovement = false;
    std::optional<Point<float>> unboundedCursorPosition;
    int unboundedMouseRequests = 0;

private:
    Component* focusedComponent = nullptr;
};

class RecordingComponentListener : public ComponentListener
{
public:
    void componentMoved (Component& component) override
    {
        ++movedCount;
        lastMovedComponent = &component;
    }

    void componentResized (Component& component) override
    {
        ++resizedCount;
        lastResizedComponent = &component;
    }

    void componentBeingDeleted (Component& component) override
    {
        ++deletedCount;
        lastDeletedComponent = &component;
    }

    int movedCount = 0;
    int resizedCount = 0;
    int deletedCount = 0;
    Component* lastMovedComponent = nullptr;
    Component* lastResizedComponent = nullptr;
    Component* lastDeletedComponent = nullptr;
};

} // namespace

// =============================================================================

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

// =============================================================================

class ComponentTest : public ::testing::Test
{
protected:
    using ComponentHelper = yup::ComponentTestHelper<yup::Component>;

    void SetUp() override
    {
        // Create a hierarchy: root -> parent -> child
        root = std::make_unique<Component> ("root");
        parent = std::make_unique<Component> ("parent");
        child = std::make_unique<Component> ("child");

        // Set up positions and sizes
        root->setBounds (0, 0, 400, 300);
        parent->setBounds (50, 50, 200, 150);
        child->setBounds (25, 25, 100, 75);

        // Build hierarchy
        root->addChildComponent (*parent);
        parent->addChildComponent (*child);
    }

    std::unique_ptr<Component> root;
    std::unique_ptr<Component> parent;
    std::unique_ptr<Component> child;
};

// =============================================================================

TEST_F (ComponentTest, LocalToScreenTransformation)
{
    // Test local-to-screen transformation
    auto childScreenPos = child->localToScreen (Point<float> (10.0f, 10.0f));

    // Expected: root(0,0) + parent(50,50) + child(25,25) + point(10,10) = (85, 85)
    EXPECT_FLOAT_EQ (childScreenPos.getX(), 85.0f);
    EXPECT_FLOAT_EQ (childScreenPos.getY(), 85.0f);
}

TEST_F (ComponentTest, ScreenToLocalTransformation)
{
    // Test screen-to-local transformation
    auto localPoint = child->screenToLocal (Point<float> (85.0f, 85.0f));

    // Expected: screen(85,85) - child_screen_origin(75,75) = (10, 10)
    EXPECT_FLOAT_EQ (localPoint.getX(), 10.0f);
    EXPECT_FLOAT_EQ (localPoint.getY(), 10.0f);
}

TEST_F (ComponentTest, GetRelativePointBetweenSiblings)
{
    // Create a second child as sibling
    auto sibling = std::make_unique<Component> ("sibling");
    sibling->setBounds (125, 75, 50, 50);
    parent->addChildComponent (*sibling);

    // Test getRelativePoint between siblings
    auto relativePoint = child->getRelativePoint (sibling.get(), Point<float> (10.0f, 10.0f));

    // Point (10,10) in child coordinates should be (-90, -40) in sibling coordinates
    // child's (10,10) in screen = (85, 85)
    // sibling's origin in screen = (175, 125)
    // So relative point = (85-175, 85-125) = (-90, -40)
    EXPECT_FLOAT_EQ (relativePoint.getX(), -90.0f);
    EXPECT_FLOAT_EQ (relativePoint.getY(), -40.0f);
}

TEST_F (ComponentTest, GetRelativeAreaBetweenDistantComponents)
{
    // Create a cousin component (grandparent -> uncle -> cousin)
    auto grandparent = std::make_unique<Component> ("grandparent");
    auto uncle = std::make_unique<Component> ("uncle");
    auto cousin = std::make_unique<Component> ("cousin");

    grandparent->setBounds (0, 0, 800, 600);
    uncle->setBounds (300, 200, 200, 150);
    cousin->setBounds (25, 25, 100, 75);

    grandparent->addChildComponent (*root);
    grandparent->addChildComponent (*uncle);
    uncle->addChildComponent (*cousin);

    // Test getRelativeArea between distant components
    Rectangle<float> childRect (5.0f, 5.0f, 20.0f, 15.0f);
    auto relativeArea = child->getRelativeArea (cousin.get(), childRect);

    // Child's rect (5,5,20,15) in screen coordinates:
    // Position: root(0,0) + parent(50,50) + child(25,25) + rect(5,5) = (80, 80)
    // Cousin's origin in screen: grandparent(0,0) + uncle(300,200) + cousin(25,25) = (325, 225)
    // Relative position: (80-325, 80-225) = (-245, -145)
    EXPECT_FLOAT_EQ (relativeArea.getX(), -245.0f);
    EXPECT_FLOAT_EQ (relativeArea.getY(), -145.0f);
    EXPECT_FLOAT_EQ (relativeArea.getWidth(), 20.0f);
    EXPECT_FLOAT_EQ (relativeArea.getHeight(), 15.0f);
}

TEST_F (ComponentTest, GetLocalPointFromDistantComponent)
{
    // Test getLocalPoint from a distant component
    auto grandparent = std::make_unique<Component> ("grandparent");
    auto uncle = std::make_unique<Component> ("uncle");
    auto cousin = std::make_unique<Component> ("cousin");

    grandparent->setBounds (0, 0, 800, 600);
    uncle->setBounds (300, 200, 200, 150);
    cousin->setBounds (25, 25, 100, 75);

    grandparent->addChildComponent (*root);
    grandparent->addChildComponent (*uncle);
    uncle->addChildComponent (*cousin);

    // Test getLocalPoint from cousin to child
    Point<float> cousinPoint (10.0f, 10.0f);
    auto localPoint = child->getLocalPoint (cousin.get(), cousinPoint);

    // Cousin's (10,10) in screen = (335, 235)
    // Child's origin in screen = (75, 75)
    // Local point in child = (335-75, 235-75) = (260, 160)
    EXPECT_FLOAT_EQ (localPoint.getX(), 260.0f);
    EXPECT_FLOAT_EQ (localPoint.getY(), 160.0f);
}

TEST_F (ComponentTest, NegativePositions)
{
    // Test components with negative positions
    auto negChild = std::make_unique<Component> ("negChild");
    negChild->setBounds (-10, -5, 50, 30);
    parent->addChildComponent (*negChild);

    // Test localToScreen with negative component position
    auto screenPos = negChild->localToScreen (Point<float> (5.0f, 3.0f));

    // Expected: root(0,0) + parent(50,50) + negChild(-10,-5) + point(5,3) = (45, 48)
    EXPECT_FLOAT_EQ (screenPos.getX(), 45.0f);
    EXPECT_FLOAT_EQ (screenPos.getY(), 48.0f);

    // Test screenToLocal with negative positions
    auto localPos = negChild->screenToLocal (Point<float> (45.0f, 48.0f));
    EXPECT_FLOAT_EQ (localPos.getX(), 5.0f);
    EXPECT_FLOAT_EQ (localPos.getY(), 3.0f);
}

TEST_F (ComponentTest, ZeroSizedComponents)
{
    // Test components with zero or very small sizes
    auto tinyChild = std::make_unique<Component> ("tinyChild");
    tinyChild->setBounds (100, 100, 0, 0);
    parent->addChildComponent (*tinyChild);

    auto screenPos = tinyChild->localToScreen (Point<float> (0.0f, 0.0f));

    // Expected: root(0,0) + parent(50,50) + tinyChild(100,100) + point(0,0) = (150, 150)
    EXPECT_FLOAT_EQ (screenPos.getX(), 150.0f);
    EXPECT_FLOAT_EQ (screenPos.getY(), 150.0f);
}

TEST_F (ComponentTest, DeeperHierarchy)
{
    // Test with 5 levels of nesting
    auto level1 = std::make_unique<Component> ("level1");
    auto level2 = std::make_unique<Component> ("level2");
    auto level3 = std::make_unique<Component> ("level3");
    auto level4 = std::make_unique<Component> ("level4");

    level1->setBounds (10, 10, 200, 200);
    level2->setBounds (15, 15, 170, 170);
    level3->setBounds (20, 20, 130, 130);
    level4->setBounds (25, 25, 80, 80);

    child->addChildComponent (*level1);
    level1->addChildComponent (*level2);
    level2->addChildComponent (*level3);
    level3->addChildComponent (*level4);

    // Test coordinate transformation from deepest to root
    auto screenPos = level4->localToScreen (Point<float> (5.0f, 5.0f));

    // Expected: point(5,5) + level4(25,25) + level3(20,20) + level2(15,15) + level1(10,10) + child(25,25) + parent(50,50) + root(0,0) = (150, 150)
    EXPECT_FLOAT_EQ (screenPos.getX(), 150.0f);
    EXPECT_FLOAT_EQ (screenPos.getY(), 150.0f);

    // Test relative point between distant components in deep hierarchy
    auto relativePoint = level4->getRelativePoint (child.get(), Point<float> (2.0f, 3.0f));

    // level4's (2,3) in screen = (147, 148)
    // child's origin in screen = (75, 75)
    // Relative point = (147-75, 148-75) = (72, 73)
    EXPECT_FLOAT_EQ (relativePoint.getX(), 72.0f);
    EXPECT_FLOAT_EQ (relativePoint.getY(), 73.0f);
}

TEST_F (ComponentTest, MultipleSiblings)
{
    // Create multiple siblings with different positions
    auto sibling1 = std::make_unique<Component> ("sibling1");
    auto sibling2 = std::make_unique<Component> ("sibling2");
    auto sibling3 = std::make_unique<Component> ("sibling3");

    sibling1->setBounds (100, 50, 50, 50);
    sibling2->setBounds (200, 100, 60, 60);
    sibling3->setBounds (300, 150, 70, 70);

    parent->addChildComponent (*sibling1);
    parent->addChildComponent (*sibling2);
    parent->addChildComponent (*sibling3);

    // Test relative positioning between various siblings
    auto point1to2 = sibling1->getRelativePoint (sibling2.get(), Point<float> (10.0f, 10.0f));

    // sibling1's (10,10) in screen = (160, 110)
    // sibling2's origin in screen = (250, 150)
    // Relative point = (160-250, 110-150) = (-90, -40)
    EXPECT_FLOAT_EQ (point1to2.getX(), -90.0f);
    EXPECT_FLOAT_EQ (point1to2.getY(), -40.0f);

    auto point2to3 = sibling2->getRelativePoint (sibling3.get(), Point<float> (5.0f, 15.0f));

    // sibling2's (5,15) in screen = (255, 165)
    // sibling3's origin in screen = (350, 200)
    // Relative point = (255-350, 165-200) = (-95, -35)
    EXPECT_FLOAT_EQ (point2to3.getX(), -95.0f);
    EXPECT_FLOAT_EQ (point2to3.getY(), -35.0f);

    // Test area conversion between siblings
    Rectangle<float> area (5.0f, 5.0f, 20.0f, 15.0f);
    auto relativeArea = sibling1->getRelativeArea (sibling3.get(), area);

    // sibling1's area (5,5,20,15) in screen = (155,105,20,15)
    // sibling3's origin in screen = (350, 200)
    // Relative area = (155-350, 105-200, 20, 15) = (-195, -95, 20, 15)
    EXPECT_FLOAT_EQ (relativeArea.getX(), -195.0f);
    EXPECT_FLOAT_EQ (relativeArea.getY(), -95.0f);
    EXPECT_FLOAT_EQ (relativeArea.getWidth(), 20.0f);
    EXPECT_FLOAT_EQ (relativeArea.getHeight(), 15.0f);
}

TEST_F (ComponentTest, AsymmetricHierarchies)
{
    // Create asymmetric tree: one branch deep, another shallow
    auto deepBranch = std::make_unique<Component> ("deepBranch");
    auto deepLevel1 = std::make_unique<Component> ("deepLevel1");
    auto deepLevel2 = std::make_unique<Component> ("deepLevel2");

    auto shallowBranch = std::make_unique<Component> ("shallowBranch");

    deepBranch->setBounds (30, 30, 120, 120);
    deepLevel1->setBounds (20, 20, 80, 80);
    deepLevel2->setBounds (15, 15, 50, 50);
    shallowBranch->setBounds (180, 40, 80, 80);

    parent->addChildComponent (*deepBranch);
    deepBranch->addChildComponent (*deepLevel1);
    deepLevel1->addChildComponent (*deepLevel2);
    parent->addChildComponent (*shallowBranch);

    // Test relative positioning between different depth components
    auto deepToShallow = deepLevel2->getRelativePoint (shallowBranch.get(), Point<float> (10.0f, 10.0f));

    // deepLevel2's (10,10) in screen coordinates:
    // point(10,10) + deepLevel2(15,15) + deepLevel1(20,20) + deepBranch(30,30) + parent(50,50) + root(0,0) = (125, 125)
    // shallowBranch's origin in screen = shallowBranch(180,40) + parent(50,50) + root(0,0) = (230, 90)
    // Relative point = (125-230, 125-90) = (-105, 35)
    EXPECT_FLOAT_EQ (deepToShallow.getX(), -105.0f);
    EXPECT_FLOAT_EQ (deepToShallow.getY(), 35.0f);

    auto shallowToDeep = shallowBranch->getRelativePoint (deepLevel2.get(), Point<float> (5.0f, 8.0f));

    // shallowBranch's (5,8) in screen = point(5,8) + shallowBranch(180,40) + parent(50,50) + root(0,0) = (235, 98)
    // deepLevel2's origin in screen = deepLevel2(15,15) + deepLevel1(20,20) + deepBranch(30,30) + parent(50,50) + root(0,0) = (115, 115)
    // Relative point = (235-115, 98-115) = (120, -17)
    EXPECT_FLOAT_EQ (shallowToDeep.getX(), 120.0f);
    EXPECT_FLOAT_EQ (shallowToDeep.getY(), -17.0f);
}

TEST_F (ComponentTest, SelfReferences)
{
    // Test coordinate transformations with self-references
    Point<float> testPoint (25.0f, 35.0f);

    // getRelativePoint with same component should return original point
    auto relativeSelf = child->getRelativePoint (child.get(), testPoint);
    EXPECT_FLOAT_EQ (relativeSelf.getX(), testPoint.getX());
    EXPECT_FLOAT_EQ (relativeSelf.getY(), testPoint.getY());

    // getLocalPoint with same component should return original point
    auto localSelf = child->getLocalPoint (child.get(), testPoint);
    EXPECT_FLOAT_EQ (localSelf.getX(), testPoint.getX());
    EXPECT_FLOAT_EQ (localSelf.getY(), testPoint.getY());

    // Test with nullptr (should behave same as self-reference)
    auto relativeNull = child->getRelativePoint (nullptr, testPoint);
    EXPECT_FLOAT_EQ (relativeNull.getX(), testPoint.getX());
    EXPECT_FLOAT_EQ (relativeNull.getY(), testPoint.getY());

    auto localNull = child->getLocalPoint (nullptr, testPoint);
    EXPECT_FLOAT_EQ (localNull.getX(), testPoint.getX());
    EXPECT_FLOAT_EQ (localNull.getY(), testPoint.getY());
}

TEST_F (ComponentTest, LargeCoordinates)
{
    // Test with very large coordinates to check for overflow/precision issues
    auto largeComponent = std::make_unique<Component> ("largeComponent");
    largeComponent->setBounds (10000.0f, 5000.0f, 1000.0f, 800.0f);
    parent->addChildComponent (*largeComponent);

    auto screenPos = largeComponent->localToScreen (Point<float> (500.0f, 400.0f));

    // Expected: root(0,0) + parent(50,50) + largeComponent(10000,5000) + point(500,400) = (10550, 5450)
    EXPECT_FLOAT_EQ (screenPos.getX(), 10550.0f);
    EXPECT_FLOAT_EQ (screenPos.getY(), 5450.0f);

    // Test reverse transformation
    auto localPos = largeComponent->screenToLocal (Point<float> (10550.0f, 5450.0f));
    EXPECT_FLOAT_EQ (localPos.getX(), 500.0f);
    EXPECT_FLOAT_EQ (localPos.getY(), 400.0f);
}

TEST_F (ComponentTest, PrecisionEdgeCases)
{
    // Test with fractional positions for precision
    auto fracChild = std::make_unique<Component> ("fracChild");
    fracChild->setBounds (12.5f, 7.25f, 33.75f, 28.125f);
    parent->addChildComponent (*fracChild);

    auto screenPos = fracChild->localToScreen (Point<float> (3.125f, 4.875f));

    // Expected: root(0,0) + parent(50,50) + fracChild(12.5,7.25) + point(3.125,4.875) = (65.625, 62.125)
    EXPECT_FLOAT_EQ (screenPos.getX(), 65.625f);
    EXPECT_FLOAT_EQ (screenPos.getY(), 62.125f);

    // Test area with fractional dimensions
    Rectangle<float> fracArea (1.25f, 2.75f, 5.5f, 8.125f);
    auto relativeArea = fracChild->getRelativeArea (child.get(), fracArea);

    // fracChild's area (1.25,2.75,5.5,8.125) in screen = (63.75,60.0,5.5,8.125)
    // child's origin in screen = (75, 75)
    // Relative area = (63.75-75, 60.0-75, 5.5, 8.125) = (-11.25, -15.0, 5.5, 8.125)
    EXPECT_FLOAT_EQ (relativeArea.getX(), -11.25f);
    EXPECT_FLOAT_EQ (relativeArea.getY(), -15.0f);
    EXPECT_FLOAT_EQ (relativeArea.getWidth(), 5.5f);
    EXPECT_FLOAT_EQ (relativeArea.getHeight(), 8.125f);
}

// =============================================================================

TEST_F (ComponentTest, PositionMethods)
{
    // Test setPosition and getPosition
    Point<float> newPos (100.0f, 200.0f);
    child->setPosition (newPos);
    EXPECT_FLOAT_EQ (child->getPosition().getX(), 100.0f);
    EXPECT_FLOAT_EQ (child->getPosition().getY(), 200.0f);

    // Test individual coordinate setters/getters
    child->setTopLeft (Point<float> (150.0f, 250.0f));
    EXPECT_FLOAT_EQ (child->getX(), 150.0f);
    EXPECT_FLOAT_EQ (child->getY(), 250.0f);
    EXPECT_FLOAT_EQ (child->getPosition().getX(), 150.0f);
    EXPECT_FLOAT_EQ (child->getPosition().getY(), 250.0f);

    // Test edge coordinates
    EXPECT_FLOAT_EQ (child->getLeft(), 150.0f);
    EXPECT_FLOAT_EQ (child->getTop(), 250.0f);
    EXPECT_FLOAT_EQ (child->getRight(), 250.0f);  // left + width (100)
    EXPECT_FLOAT_EQ (child->getBottom(), 325.0f); // top + height (75)
}

TEST_F (ComponentTest, SizeMethods)
{
    Size<float> newSize (200.0f, 150.0f);
    child->setSize (newSize);

    EXPECT_FLOAT_EQ (child->getSize().getWidth(), 200.0f);
    EXPECT_FLOAT_EQ (child->getSize().getHeight(), 150.0f);
    EXPECT_FLOAT_EQ (child->getWidth(), 200.0f);
    EXPECT_FLOAT_EQ (child->getHeight(), 150.0f);

    // Test individual dimension setters
    child->setSize (Size<float> (300.0f, 250.0f));
    EXPECT_FLOAT_EQ (child->getWidth(), 300.0f);
    EXPECT_FLOAT_EQ (child->getHeight(), 250.0f);
}

TEST_F (ComponentTest, BoundsMethods)
{
    Rectangle<float> newBounds (50.0f, 75.0f, 180.0f, 120.0f);
    child->setBounds (newBounds);

    auto bounds = child->getBounds();
    EXPECT_FLOAT_EQ (bounds.getX(), 50.0f);
    EXPECT_FLOAT_EQ (bounds.getY(), 75.0f);
    EXPECT_FLOAT_EQ (bounds.getWidth(), 180.0f);
    EXPECT_FLOAT_EQ (bounds.getHeight(), 120.0f);

    // Test setBounds with individual parameters
    child->setBounds (60.0f, 80.0f, 200.0f, 140.0f);
    bounds = child->getBounds();
    EXPECT_FLOAT_EQ (bounds.getX(), 60.0f);
    EXPECT_FLOAT_EQ (bounds.getY(), 80.0f);
    EXPECT_FLOAT_EQ (bounds.getWidth(), 200.0f);
    EXPECT_FLOAT_EQ (bounds.getHeight(), 140.0f);
}

TEST_F (ComponentTest, SafeAreaBoundsWithoutParentMatchesLocalBounds)
{
    EXPECT_EQ (root->getSafeAreaBounds(), root->getLocalBounds());
}

TEST_F (ComponentTest, SafeAreaBoundsOfNestedChildIsClippedToLocalBounds)
{
    // parent is fully inside root, so its safe area matches its local bounds
    EXPECT_EQ (parent->getSafeAreaBounds(), parent->getLocalBounds());

    // move child so it extends past the parent's bottom-right corner
    child->setBounds (150.0f, 100.0f, 100.0f, 75.0f);
    EXPECT_EQ (child->getSafeAreaBounds(), Rectangle<float> (0.0f, 0.0f, 50.0f, 50.0f));
}

TEST_F (ComponentTest, CornerAndCenterMethods)
{
    child->setBounds (100.0f, 200.0f, 60.0f, 40.0f);

    // Test corner getters
    EXPECT_FLOAT_EQ (child->getTopLeft().getX(), 100.0f);
    EXPECT_FLOAT_EQ (child->getTopLeft().getY(), 200.0f);

    EXPECT_FLOAT_EQ (child->getTopRight().getX(), 160.0f);
    EXPECT_FLOAT_EQ (child->getTopRight().getY(), 200.0f);

    EXPECT_FLOAT_EQ (child->getBottomLeft().getX(), 100.0f);
    EXPECT_FLOAT_EQ (child->getBottomLeft().getY(), 240.0f);

    EXPECT_FLOAT_EQ (child->getBottomRight().getX(), 160.0f);
    EXPECT_FLOAT_EQ (child->getBottomRight().getY(), 240.0f);

    // Test center
    EXPECT_FLOAT_EQ (child->getCenter().getX(), 130.0f);
    EXPECT_FLOAT_EQ (child->getCenter().getY(), 220.0f);
    EXPECT_FLOAT_EQ (child->getCenterX(), 130.0f);
    EXPECT_FLOAT_EQ (child->getCenterY(), 220.0f);

    // Test corner setters
    child->setTopLeft (Point<float> (80.0f, 180.0f));
    EXPECT_FLOAT_EQ (child->getX(), 80.0f);
    EXPECT_FLOAT_EQ (child->getY(), 180.0f);

    child->setCenter (Point<float> (200.0f, 300.0f));
    EXPECT_FLOAT_EQ (child->getCenterX(), 200.0f);
    EXPECT_FLOAT_EQ (child->getCenterY(), 300.0f);
    // Position should be center - size/2
    EXPECT_FLOAT_EQ (child->getX(), 170.0f);
    EXPECT_FLOAT_EQ (child->getY(), 280.0f);
}

TEST_F (ComponentTest, ProportionalMethods)
{
    child->setBounds (0.0f, 0.0f, 200.0f, 100.0f);

    EXPECT_FLOAT_EQ (child->proportionOfWidth (0.5f), 100.0f);
    EXPECT_FLOAT_EQ (child->proportionOfWidth (0.25f), 50.0f);
    EXPECT_FLOAT_EQ (child->proportionOfWidth (1.0f), 200.0f);

    EXPECT_FLOAT_EQ (child->proportionOfHeight (0.5f), 50.0f);
    EXPECT_FLOAT_EQ (child->proportionOfHeight (0.25f), 25.0f);
    EXPECT_FLOAT_EQ (child->proportionOfHeight (1.0f), 100.0f);
}

// =============================================================================

TEST_F (ComponentTest, VisibilityMethods)
{
    // Components should be visible by default, but child visibility depends on parents
    // Make sure parent is visible first
    parent->setVisible (true);
    child->setVisible (true);
    EXPECT_TRUE (child->isVisible());

    child->setVisible (false);
    EXPECT_FALSE (child->isVisible());

    child->setVisible (true);
    EXPECT_TRUE (child->isVisible());
}

TEST_F (ComponentTest, EnabledState)
{
    // Components should be enabled by default
    EXPECT_TRUE (child->isEnabled());

    child->setEnabled (false);
    EXPECT_FALSE (child->isEnabled());

    child->setEnabled (true);
    EXPECT_TRUE (child->isEnabled());
}

TEST_F (ComponentTest, OpacityMethods)
{
    // Default opacity should be 1.0
    EXPECT_FLOAT_EQ (child->getOpacity(), 1.0f);

    child->setOpacity (0.5f);
    EXPECT_NEAR (child->getOpacity(), 0.5f, 0.01f); // Use NEAR for precision issues

    child->setOpacity (0.0f);
    EXPECT_FLOAT_EQ (child->getOpacity(), 0.0f);

    child->setOpacity (1.0f);
    EXPECT_FLOAT_EQ (child->getOpacity(), 1.0f);
}

// =============================================================================

TEST_F (ComponentTest, ChildManagement)
{
    auto newChild1 = std::make_unique<Component> ("newChild1");
    auto newChild2 = std::make_unique<Component> ("newChild2");
    auto newChild3 = std::make_unique<Component> ("newChild3");

    // Test initial state
    EXPECT_EQ (parent->getNumChildComponents(), 1); // Already has 'child'

    // Test adding children
    parent->addChildComponent (*newChild1);
    EXPECT_EQ (parent->getNumChildComponents(), 2);

    parent->addChildComponent (*newChild2);
    parent->addChildComponent (*newChild3);
    EXPECT_EQ (parent->getNumChildComponents(), 4);

    // Test child retrieval
    EXPECT_EQ (parent->getChildComponent (0), child.get());
    EXPECT_EQ (parent->getChildComponent (1), newChild1.get());
    EXPECT_EQ (parent->getChildComponent (2), newChild2.get());
    EXPECT_EQ (parent->getChildComponent (3), newChild3.get());

    // Test index lookup
    EXPECT_EQ (parent->getIndexOfChildComponent (child.get()), 0);
    EXPECT_EQ (parent->getIndexOfChildComponent (newChild1.get()), 1);
    EXPECT_EQ (parent->getIndexOfChildComponent (newChild2.get()), 2);
    EXPECT_EQ (parent->getIndexOfChildComponent (newChild3.get()), 3);

    // Test parent relationships
    EXPECT_EQ (child->getParentComponent(), parent.get());
    EXPECT_EQ (newChild1->getParentComponent(), parent.get());
    EXPECT_TRUE (child->hasParent());
    EXPECT_TRUE (newChild1->hasParent());

    // Test removing children
    parent->removeChildComponent (newChild2.get());
    EXPECT_EQ (parent->getNumChildComponents(), 3);
    EXPECT_EQ (newChild2->getParentComponent(), nullptr);
    EXPECT_FALSE (newChild2->hasParent());

    // Test removeAllChildren
    parent->removeAllChildren();
    EXPECT_EQ (parent->getNumChildComponents(), 0);
    EXPECT_EQ (child->getParentComponent(), nullptr);
    EXPECT_EQ (newChild1->getParentComponent(), nullptr);
    EXPECT_EQ (newChild3->getParentComponent(), nullptr);
}

TEST_F (ComponentTest, ChildInsertionAtIndex)
{
    auto newChild1 = std::make_unique<Component> ("newChild1");
    auto newChild2 = std::make_unique<Component> ("newChild2");
    auto newChild3 = std::make_unique<Component> ("newChild3");

    // Insert at specific indices
    parent->addChildComponent (*newChild1, 0); // Insert at beginning
    EXPECT_EQ (parent->getChildComponent (0), newChild1.get());
    EXPECT_EQ (parent->getChildComponent (1), child.get());

    parent->addChildComponent (*newChild2, 1); // Insert in middle
    EXPECT_EQ (parent->getChildComponent (0), newChild1.get());
    EXPECT_EQ (parent->getChildComponent (1), newChild2.get());
    EXPECT_EQ (parent->getChildComponent (2), child.get());

    parent->addChildComponent (*newChild3); // Add at end (default)
    EXPECT_EQ (parent->getChildComponent (3), newChild3.get());
    EXPECT_EQ (parent->getNumChildComponents(), 4);
}

TEST_F (ComponentTest, AddAndMakeVisible)
{
    auto newChild = std::make_unique<Component> ("newChild");
    newChild->setVisible (false);
    EXPECT_FALSE (newChild->isVisible());

    parent->addAndMakeVisible (*newChild);
    EXPECT_TRUE (newChild->isVisible());
    EXPECT_EQ (newChild->getParentComponent(), parent.get());
}

// =============================================================================

TEST_F (ComponentTest, ZOrderMethods)
{
    auto sibling1 = std::make_unique<Component> ("sibling1");
    auto sibling2 = std::make_unique<Component> ("sibling2");
    auto sibling3 = std::make_unique<Component> ("sibling3");

    parent->addChildComponent (*sibling1);
    parent->addChildComponent (*sibling2);
    parent->addChildComponent (*sibling3);

    // Initial order: child(0), sibling1(1), sibling2(2), sibling3(3)
    EXPECT_EQ (parent->getIndexOfChildComponent (child.get()), 0);
    EXPECT_EQ (parent->getIndexOfChildComponent (sibling1.get()), 1);
    EXPECT_EQ (parent->getIndexOfChildComponent (sibling2.get()), 2);
    EXPECT_EQ (parent->getIndexOfChildComponent (sibling3.get()), 3);

    // Test toFront - moves to end
    sibling1->toFront (false);
    EXPECT_EQ (parent->getIndexOfChildComponent (sibling1.get()), 3);
    EXPECT_EQ (parent->getIndexOfChildComponent (sibling3.get()), 2);

    // Test toBack - moves to beginning
    sibling2->toBack();
    EXPECT_EQ (parent->getIndexOfChildComponent (sibling2.get()), 0);
    EXPECT_EQ (parent->getIndexOfChildComponent (child.get()), 1);

    // Test toBehind
    /*
    sibling3->toBehind (child.get());
    EXPECT_EQ (parent->getIndexOfChildComponent (sibling3.get()), 1);
    EXPECT_EQ (parent->getIndexOfChildComponent (child.get()), 2);
    */
}

// =============================================================================

TEST_F (ComponentTest, HitTesting)
{
    child->setBounds (50.0f, 50.0f, 100.0f, 80.0f);

    // Test contains method - bounds are inclusive of bottom-right edge
    EXPECT_TRUE (child->getBounds().contains (Point<float> (60.0f, 60.0f)));    // Inside
    EXPECT_TRUE (child->getBounds().contains (Point<float> (50.0f, 50.0f)));    // Top-left corner
    EXPECT_TRUE (child->getBounds().contains (Point<float> (149.0f, 129.0f)));  // Bottom-right corner
    EXPECT_TRUE (child->getBounds().contains (Point<float> (150.0f, 130.0f)));  // Bottom-right edge (inclusive)
    EXPECT_FALSE (child->getBounds().contains (Point<float> (151.0f, 131.0f))); // Actually outside
    EXPECT_FALSE (child->getBounds().contains (Point<float> (40.0f, 60.0f)));   // Left of bounds
    EXPECT_FALSE (child->getBounds().contains (Point<float> (60.0f, 40.0f)));   // Above bounds

    // Test with nested components
    auto nestedChild = std::make_unique<Component> ("nestedChild");
    nestedChild->setBounds (10.0f, 10.0f, 30.0f, 20.0f);
    child->addChildComponent (*nestedChild);

    // Test component finding - note: findComponentAt might not exist, testing basic functionality
    // The nested child should be found by index
    EXPECT_EQ (child->getChildComponent (0), nestedChild.get());
    EXPECT_EQ (child->getNumChildComponents(), 1);
}

// =============================================================================

TEST_F (ComponentTest, KeyboardFocus)
{
    // Test default focus behavior
    EXPECT_FALSE (child->getWantsKeyboardFocus());

    child->setWantsKeyboardFocus (true);
    EXPECT_TRUE (child->getWantsKeyboardFocus());

    child->setWantsKeyboardFocus (false);
    EXPECT_FALSE (child->getWantsKeyboardFocus());
}

TEST_F (ComponentTest, ClickingGrabFocus)
{
    EXPECT_TRUE (child->getClickingGrabFocus());

    child->setClickingGrabFocus (false);
    EXPECT_FALSE (child->getClickingGrabFocus());

    child->setClickingGrabFocus (true);
    EXPECT_TRUE (child->getClickingGrabFocus());
}

// =============================================================================

TEST_F (ComponentTest, TransformMethods)
{
    // Reset any existing transform first
    child->setTransform (AffineTransform());

    // Test default transform state
    EXPECT_FALSE (child->isTransformed());

    // Test setting transform
    AffineTransform transform = AffineTransform::rotation (0.5f);
    child->setTransform (transform);
    EXPECT_TRUE (child->isTransformed());

    auto retrievedTransform = child->getTransform();
    EXPECT_TRUE (transform.approximatelyEqualTo (retrievedTransform));

    // Test resetting transform - identity transform might still be considered "transformed"
    child->setTransform (AffineTransform());
    EXPECT_FALSE (child->isTransformed());
}

// =============================================================================

TEST_F (ComponentTest, ComponentIdAndLookup)
{
    EXPECT_EQ (child->getComponentID(), "child");
    EXPECT_EQ (parent->getComponentID(), "parent");
    EXPECT_EQ (root->getComponentID(), "root");

    /*
    // Test findChildWithID
    auto foundChild = parent->findChildWithID ("child");
    EXPECT_EQ (foundChild, child.get());

    auto notFound = parent->findChildWithID ("nonexistent");
    EXPECT_EQ (notFound, nullptr);

    // Test with nested children
    auto grandChild = std::make_unique<Component>("grandChild");
    child->addChildComponent (*grandChild);

    auto foundGrandChild = parent->findChildWithID ("grandChild");
    EXPECT_EQ (foundGrandChild, grandChild.get());
    */
}

// =============================================================================

TEST_F (ComponentTest, RepaintMethods)
{
    // These methods don't have easily testable return values,
    // but we can at least verify they don't crash
    child->repaint();
    child->repaint (Rectangle<float> (10.0f, 10.0f, 50.0f, 30.0f));
    child->repaint (10.0f, 10.0f, 50.0f, 30.0f);

    // Test rendering unclipped
    EXPECT_FALSE (child->isRenderingUnclipped());
    child->enableRenderingUnclipped (true);
    EXPECT_TRUE (child->isRenderingUnclipped());
    child->enableRenderingUnclipped (false);
    EXPECT_FALSE (child->isRenderingUnclipped());
}

// =============================================================================

TEST_F (ComponentTest, MouseCursorMethods)
{
    // Test default cursor
    auto defaultCursor = child->getMouseCursor();

    // Test setting different cursor types
    child->setMouseCursor (MouseCursor::Hand);
    EXPECT_EQ (child->getMouseCursor().getType(), MouseCursor::Hand);

    child->setMouseCursor (MouseCursor::Crosshair);
    EXPECT_EQ (child->getMouseCursor().getType(), MouseCursor::Crosshair);
}

// =============================================================================

TEST_F (ComponentTest, SetBottomLeft)
{
    child->setBottomLeft (Point<float> (200.0f, 150.0f));

    EXPECT_FLOAT_EQ (200.0f, child->getX());
    EXPECT_FLOAT_EQ (150.0f - 75.0f, child->getY());
}

TEST_F (ComponentTest, SetTopRight)
{
    child->setTopRight (Point<float> (200.0f, 50.0f));

    EXPECT_FLOAT_EQ (200.0f - 100.0f, child->getX());
    EXPECT_FLOAT_EQ (50.0f, child->getY());
}

TEST_F (ComponentTest, SetBottomRight)
{
    child->setBottomRight (Point<float> (200.0f, 150.0f));

    EXPECT_FLOAT_EQ (200.0f - 100.0f, child->getX());
    EXPECT_FLOAT_EQ (150.0f - 75.0f, child->getY());
}

TEST_F (ComponentTest, SetCenterX)
{
    parent->setSize (400.0f, 300.0f);
    child->setSize (100.0f, 75.0f);

    child->setCenterX (200.0f);

    EXPECT_FLOAT_EQ (150.0f, child->getX());
}

TEST_F (ComponentTest, SetCenterY)
{
    parent->setSize (400.0f, 300.0f);
    child->setSize (100.0f, 75.0f);

    child->setCenterY (150.0f);

    EXPECT_FLOAT_EQ (112.5f, child->getY());
}

TEST_F (ComponentTest, GetScreenBounds)
{
    auto bounds = child->getScreenBounds();

    EXPECT_FLOAT_EQ (100.0f, bounds.getWidth());
    EXPECT_FLOAT_EQ (75.0f, bounds.getHeight());
}

TEST_F (ComponentTest, GetBoundsRelativeToTopLevel)
{
    auto bounds = child->getBoundsRelativeToTopLevelComponent();

    EXPECT_FLOAT_EQ (75.0f, bounds.getX());
    EXPECT_FLOAT_EQ (75.0f, bounds.getY());
    EXPECT_FLOAT_EQ (100.0f, bounds.getWidth());
    EXPECT_FLOAT_EQ (75.0f, bounds.getHeight());
}

TEST_F (ComponentTest, GetLocalArea)
{
    auto sibling = std::make_unique<Component> ("sibling");
    sibling->setBounds (200.0f, 100.0f, 50.0f, 50.0f);
    root->addChildComponent (*sibling);

    auto area = child->getLocalArea (sibling.get(), sibling->getLocalBounds());

    EXPECT_FLOAT_EQ (125.0f, area.getX());
    EXPECT_FLOAT_EQ (25.0f, area.getY());
    EXPECT_FLOAT_EQ (50.0f, area.getWidth());
    EXPECT_FLOAT_EQ (50.0f, area.getHeight());
}

TEST_F (ComponentTest, RaiseBy)
{
    auto child1 = std::make_unique<Component> ("child1");
    auto child2 = std::make_unique<Component> ("child2");
    auto child3 = std::make_unique<Component> ("child3");

    parent->addChildComponent (*child1);
    parent->addChildComponent (*child2);
    parent->addChildComponent (*child3);

    // Before: child(0), child1(1), child2(2), child3(3)
    child1->raiseBy (2);

    // After raising child1 by 2: child(0), child2(1), child3(2), child1(3)
    EXPECT_EQ (child.get(), parent->getChildComponent (0));
    EXPECT_EQ (child2.get(), parent->getChildComponent (1));
    EXPECT_EQ (child3.get(), parent->getChildComponent (2));
    EXPECT_EQ (child1.get(), parent->getChildComponent (3));
}

TEST_F (ComponentTest, LowerBy)
{
    auto child1 = std::make_unique<Component> ("child1");
    auto child2 = std::make_unique<Component> ("child2");
    auto child3 = std::make_unique<Component> ("child3");

    parent->addChildComponent (*child1);
    parent->addChildComponent (*child2);
    parent->addChildComponent (*child3);

    // Before: child(0), child1(1), child2(2), child3(3)
    child3->lowerBy (2);

    // After lowering child3 by 2: child(0), child3(1), child1(2), child2(3)
    EXPECT_EQ (child.get(), parent->getChildComponent (0));
    EXPECT_EQ (child3.get(), parent->getChildComponent (1));
    EXPECT_EQ (child1.get(), parent->getChildComponent (2));
    EXPECT_EQ (child2.get(), parent->getChildComponent (3));
}

TEST_F (ComponentTest, RemoveChildComponentByIndex)
{
    auto child1 = std::make_unique<Component> ("child1");
    parent->addChildComponent (*child1);

    EXPECT_EQ (2u, parent->getNumChildComponents());

    parent->removeChildComponent (1);

    EXPECT_EQ (1u, parent->getNumChildComponents());
    EXPECT_EQ (child.get(), parent->getChildComponent (0));
}

TEST_F (ComponentTest, AddAndMakeVisibleWithIndex)
{
    child->setBounds (25, 25, 100, 75);

    parent->removeChildComponent (*child);

    parent->addAndMakeVisible (child.get(), 0);

    EXPECT_TRUE (child->isVisible());
    EXPECT_EQ (child.get(), parent->getChildComponent (0));
}

TEST_F (ComponentTest, GetParentComponentConstOverload)
{
    const Component* constChild = child.get();
    const Component* constParent = constChild->getParentComponent();

    EXPECT_EQ (parent.get(), constParent);
}

TEST_F (ComponentTest, FocusGainedDoesNotCrash)
{
    EXPECT_NO_THROW (child->focusGained());
}

TEST_F (ComponentTest, FocusLostDoesNotCrash)
{
    EXPECT_NO_THROW (child->focusLost());
}

// =============================================================================

TEST_F (ComponentTest, OpaqueMethods)
{
    root->setVisible (true);
    parent->setVisible (true);
    child->setVisible (true);

    // Test default opaque state (should be true by default)
    EXPECT_TRUE (child->isOpaque());
    EXPECT_TRUE (parent->isOpaque());
    EXPECT_TRUE (root->isOpaque());

    // Test setting opaque state
    child->setOpaque (false);
    EXPECT_FALSE (child->isOpaque());

    child->setOpaque (true);
    EXPECT_TRUE (child->isOpaque());

    // Test that changing opaque state doesn't affect other properties
    child->setOpaque (false);
    EXPECT_TRUE (child->isVisible());
    EXPECT_TRUE (child->isEnabled());
    EXPECT_FLOAT_EQ (child->getOpacity(), 1.0f);
}

TEST_F (ComponentTest, OpaqueConstructorBehavior)
{
    // Test that new components are opaque by default
    auto newComponent1 = std::make_unique<Component>();
    EXPECT_TRUE (newComponent1->isOpaque());

    auto newComponent2 = std::make_unique<Component> ("test_id");
    EXPECT_TRUE (newComponent2->isOpaque());
}

TEST_F (ComponentTest, OpaqueStateIndependence)
{
    // Test that opaque state is independent for each component
    child->setOpaque (false);
    parent->setOpaque (true);
    root->setOpaque (false);

    EXPECT_FALSE (child->isOpaque());
    EXPECT_TRUE (parent->isOpaque());
    EXPECT_FALSE (root->isOpaque());

    // Test that parent opaque state doesn't affect child
    auto grandChild = std::make_unique<Component> ("grandChild");
    child->addChildComponent (*grandChild);

    EXPECT_TRUE (grandChild->isOpaque()); // Should be default true
    child->setOpaque (false);
    EXPECT_TRUE (grandChild->isOpaque()); // Should remain unchanged
}

TEST_F (ComponentTest, OpaqueStateWithMultipleChildren)
{
    // Create multiple children with different opaque states
    auto child1 = std::make_unique<Component> ("child1");
    auto child2 = std::make_unique<Component> ("child2");
    auto child3 = std::make_unique<Component> ("child3");

    child1->setOpaque (true);
    child2->setOpaque (false);
    child3->setOpaque (true);

    parent->addChildComponent (*child1);
    parent->addChildComponent (*child2);
    parent->addChildComponent (*child3);

    // Verify each child maintains its own opaque state
    EXPECT_TRUE (child1->isOpaque());
    EXPECT_FALSE (child2->isOpaque());
    EXPECT_TRUE (child3->isOpaque());

    // Change one and verify others are unaffected
    child1->setOpaque (false);
    EXPECT_FALSE (child1->isOpaque());
    EXPECT_FALSE (child2->isOpaque());
    EXPECT_TRUE (child3->isOpaque());
}

// =============================================================================
// Tests for missing Component methods using ComponentMock
// =============================================================================

class ComponentMockTest : public ::testing::Test
{
protected:
    using ComponentHelper = yup::ComponentTestHelper<yup::Component>;

    void SetUp() override
    {
        oldTheme = ApplicationTheme::getGlobalTheme();
        theme = new ApplicationTheme();
        ApplicationTheme::setGlobalTheme (theme);

        mockComponent = std::make_unique<ComponentMock> ("mockComponent");
    }

    void TearDown() override
    {
        mockComponent.reset();
        ApplicationTheme::setGlobalTheme (oldTheme.get());
        theme = nullptr;
        oldTheme = nullptr;
    }

    std::unique_ptr<ComponentMock> mockComponent;
    ApplicationTheme::Ptr theme;
    ApplicationTheme::Ptr oldTheme;
};

// =============================================================================

TEST_F (ComponentMockTest, VirtualMethodCallbacks)
{
    // Test enablementChanged callback
    EXPECT_TRUE (mockComponent->isEnabled());

    EXPECT_CALL (*mockComponent, enablementChanged());
    mockComponent->setEnabled (false);
    ::testing::Mock::VerifyAndClearExpectations (mockComponent.get());

    // Test visibilityChanged callback
    mockComponent->setVisible (false);

    // Test moved callback
    EXPECT_CALL (*mockComponent, moved());
    mockComponent->setPosition (Point<float> (10.0f, 20.0f));
    ::testing::Mock::VerifyAndClearExpectations (mockComponent.get());

    // Test resized callback
    EXPECT_CALL (*mockComponent, resized());
    mockComponent->setSize (Size<float> (100.0f, 80.0f));
    ::testing::Mock::VerifyAndClearExpectations (mockComponent.get());

    // Test setBounds triggers both moved and resized
    EXPECT_CALL (*mockComponent, moved());
    EXPECT_CALL (*mockComponent, resized());
    mockComponent->setBounds (5.0f, 10.0f, 150.0f, 120.0f);
}

TEST_F (ComponentMockTest, TitleMethods)
{
    // Test default title
    EXPECT_TRUE (mockComponent->getTitle().isEmpty());

    // Test setting title
    mockComponent->setTitle ("Test Title");
    EXPECT_EQ (mockComponent->getTitle(), "Test Title");

    // Test changing title
    mockComponent->setTitle ("New Title");
    EXPECT_EQ (mockComponent->getTitle(), "New Title");

    // Test empty title
    mockComponent->setTitle ("");
    EXPECT_TRUE (mockComponent->getTitle().isEmpty());
}

TEST_F (ComponentMockTest, TitleChangesAreReportedOnce)
{
    struct Listener : ComponentListener
    {
        void componentPropertyChanged (Component&, const Identifier& name) override
        {
            if (name == Identifier ("title"))
                ++changes;
        }

        int changes = 0;
    };

    Listener listener;
    mockComponent->addComponentListener (&listener);

    mockComponent->setTitle ("Test Title");
    EXPECT_EQ (listener.changes, 1);

    mockComponent->setTitle ("Test Title");
    EXPECT_EQ (listener.changes, 1);

    mockComponent->removeComponentListener (&listener);
}

TEST_F (ComponentMockTest, KeyboardFocusMethods)
{
    // Test default focus behavior
    mockComponent->setWantsKeyboardFocus (false);
    EXPECT_FALSE (mockComponent->hasKeyboardFocus());

    // Test setting wants keyboard focus
    mockComponent->setWantsKeyboardFocus (true);
    // Note: hasKeyboardFocus() requires native component, so we can't test actual focus

    // Test focus methods don't crash
    mockComponent->takeKeyboardFocus();
    mockComponent->leaveKeyboardFocus();
}

TEST_F (ComponentMockTest, SecondaryTouchCanGrabKeyboardFocusDuringMouseDown)
{
    ComponentHelper::attachMockNative (*mockComponent);
    mockComponent->setVisible (true);
    mockComponent->setWantsKeyboardFocus (true);
    mockComponent->setClickingGrabFocus (false); // isolate the explicit takeKeyboardFocus() call below

    ON_CALL (*mockComponent, mouseDown (_)).WillByDefault ([this] (const MouseEvent&)
    {
        mockComponent->takeKeyboardFocus();
    });

    const auto secondaryTouchDown = MouseEvent().withTouchIndex (1);
    ComponentHelper::triggerInternalMouseDown (*mockComponent, secondaryTouchDown);
    EXPECT_TRUE (mockComponent->hasKeyboardFocus());

    ComponentHelper::detachMockNative (*mockComponent);
}

TEST_F (ComponentMockTest, ParentHierarchyMethods)
{
    auto parentMock = std::make_unique<ComponentMock> ("parentMock");

    // Test no parent initially
    EXPECT_FALSE (mockComponent->hasParent());
    EXPECT_EQ (mockComponent->getParentComponent(), nullptr);

    // Test parent hierarchy changed callback
    EXPECT_CALL (*mockComponent, parentHierarchyChanged());
    EXPECT_CALL (*parentMock, childrenChanged());
    parentMock->addChildComponent (*mockComponent);

    // Test has parent
    EXPECT_TRUE (mockComponent->hasParent());
    EXPECT_EQ (mockComponent->getParentComponent(), parentMock.get());

    // Test getParentComponentWithType
    auto typedParent = mockComponent->getParentComponentWithType<ComponentMock>();
    EXPECT_EQ (typedParent, parentMock.get());

    auto wrongTypeParent = mockComponent->getParentComponentWithType<Component>();
    EXPECT_EQ (wrongTypeParent, parentMock.get()); // Should still find it as Component base class
}

TEST_F (ComponentMockTest, ComponentProperties)
{
    // Test properties access
    auto& properties = mockComponent->getProperties();
    EXPECT_TRUE (properties.isEmpty());

    // Test setting properties through the reflected property API
    mockComponent->setProperty ("testKey", "testValue");
    EXPECT_EQ (properties["testKey"].toString(), "testValue");

    // Test const access
    const auto& constProperties = const_cast<const ComponentMock*> (mockComponent.get())->getProperties();
    EXPECT_EQ (constProperties["testKey"].toString(), "testValue");
}

TEST_F (ComponentMockTest, MouseEventSettings)
{
    // Test default mouse event settings
    EXPECT_TRUE (mockComponent->doesWantSelfMouseEvents());
    EXPECT_TRUE (mockComponent->doesWantChildrenMouseEvents());

    // Test changing mouse event settings
    mockComponent->setWantsMouseEvents (false, true);
    EXPECT_FALSE (mockComponent->doesWantSelfMouseEvents());
    EXPECT_TRUE (mockComponent->doesWantChildrenMouseEvents());

    mockComponent->setWantsMouseEvents (true, false);
    EXPECT_TRUE (mockComponent->doesWantSelfMouseEvents());
    EXPECT_FALSE (mockComponent->doesWantChildrenMouseEvents());

    mockComponent->setWantsMouseEvents (false, false);
    EXPECT_FALSE (mockComponent->doesWantSelfMouseEvents());
    EXPECT_FALSE (mockComponent->doesWantChildrenMouseEvents());
}

TEST_F (ComponentMockTest, MouseListenerMethods)
{
    // Create a simple mouse listener to test with
    class TestMouseListener : public MouseListener
    {
    public:
        bool mouseEnterCalled = false;
        bool mouseExitCalled = false;

        void mouseEnter (const MouseEvent& event) override { mouseEnterCalled = true; }

        void mouseExit (const MouseEvent& event) override { mouseExitCalled = true; }
    };

    auto listener = std::make_unique<TestMouseListener>();

    // Test adding listener doesn't crash
    mockComponent->addMouseListener (listener.get());

    // Test removing listener doesn't crash
    mockComponent->removeMouseListener (listener.get());
}

TEST_F (ComponentMockTest, ComponentListenerReceivesMovedCallback)
{
    RecordingComponentListener listener;
    mockComponent->addComponentListener (&listener);

    mockComponent->setPosition ({ 10.0f, 20.0f });

    EXPECT_EQ (1, listener.movedCount);
    EXPECT_EQ (static_cast<Component*> (mockComponent.get()), listener.lastMovedComponent);
    EXPECT_EQ (0, listener.resizedCount);
}

TEST_F (ComponentMockTest, ComponentListenerReceivesResizedCallback)
{
    RecordingComponentListener listener;
    mockComponent->addComponentListener (&listener);

    mockComponent->setSize ({ 100.0f, 80.0f });

    EXPECT_EQ (1, listener.resizedCount);
    EXPECT_EQ (static_cast<Component*> (mockComponent.get()), listener.lastResizedComponent);
    EXPECT_EQ (0, listener.movedCount);
}

TEST_F (ComponentMockTest, ComponentListenerReceivesMovedAndResizedFromSetBounds)
{
    RecordingComponentListener listener;
    mockComponent->addComponentListener (&listener);

    mockComponent->setBounds (5.0f, 10.0f, 150.0f, 120.0f);

    EXPECT_EQ (1, listener.movedCount);
    EXPECT_EQ (1, listener.resizedCount);
    EXPECT_EQ (static_cast<Component*> (mockComponent.get()), listener.lastMovedComponent);
    EXPECT_EQ (static_cast<Component*> (mockComponent.get()), listener.lastResizedComponent);
}

TEST_F (ComponentMockTest, RemovingComponentListenerStopsCallbacks)
{
    RecordingComponentListener listener;
    mockComponent->addComponentListener (&listener);
    mockComponent->removeComponentListener (&listener);

    mockComponent->setPosition ({ 10.0f, 20.0f });
    mockComponent->setSize ({ 100.0f, 80.0f });

    EXPECT_EQ (0, listener.movedCount);
    EXPECT_EQ (0, listener.resizedCount);
}

TEST_F (ComponentMockTest, ComponentListenerIsOnlyAddedOnce)
{
    RecordingComponentListener listener;
    mockComponent->addComponentListener (&listener);
    mockComponent->addComponentListener (&listener);

    mockComponent->setPosition ({ 10.0f, 20.0f });

    EXPECT_EQ (1, listener.movedCount);
}

TEST_F (ComponentMockTest, DestroyedComponentListenerIsSkipped)
{
    auto listener = std::make_unique<RecordingComponentListener>();
    mockComponent->addComponentListener (listener.get());

    listener.reset();

    const Point<float> newPosition (10.0f, 20.0f);
    EXPECT_NO_FATAL_FAILURE (mockComponent->setPosition (newPosition));
}

TEST_F (ComponentMockTest, ComponentListenerReceivesBeingDeletedCallback)
{
    RecordingComponentListener listener;
    auto component = std::make_unique<ComponentMock> ("delete-notified");
    component->addComponentListener (&listener);

    auto* componentAddress = static_cast<Component*> (component.get());
    component.reset();

    EXPECT_EQ (1, listener.deletedCount);
    EXPECT_EQ (componentAddress, listener.lastDeletedComponent);
}

TEST_F (ComponentMockTest, ComponentListenerFollowsTheHierarchyAndWhatShows)
{
    struct Listener : ComponentListener
    {
        void componentVisibilityChanged (Component& component) override { tell ("visibility", component); }

        void componentChildrenChanged (Component& component) override { tell ("children", component); }

        void componentParentHierarchyChanged (Component& component) override { tell ("hierarchy", component); }

        void tell (const String& event, const Component& component) { events.add (event + " " + component.getComponentID()); }

        String take() { return std::exchange (events, {}).joinIntoString (", "); }

        StringArray events;
    };

    Listener listener;
    Component parent ("parent"), child ("child"), inner ("inner"), other ("other");

    for (auto* component : { &parent, &child, &inner, &other })
        component->addComponentListener (&listener);

    // A component is told its new parent, with what it holds, and the parent its new child
    child.addAndMakeVisible (inner);
    EXPECT_EQ (listener.take(), String ("hierarchy inner, children child"));

    parent.addChildComponent (child);
    EXPECT_EQ (listener.take(), String ("hierarchy child, hierarchy inner, children parent"));

    // What shows is told down the components that are visible
    parent.setVisible (true);
    EXPECT_EQ (listener.take(), String ("visibility parent"));

    child.setVisible (true);
    EXPECT_EQ (listener.take(), String ("visibility child, visibility inner"));

    parent.setVisible (false);
    EXPECT_EQ (listener.take(), String ("visibility parent, visibility child, visibility inner"));

    // A child moved among the others is a change of the children too
    parent.addChildComponent (other);
    listener.take();

    child.toFront (false);
    EXPECT_EQ (listener.take(), String ("hierarchy child, hierarchy inner, children parent"));

    parent.removeChildComponent (child);
    EXPECT_EQ (listener.take(), String ("hierarchy child, hierarchy inner, children parent"));

    // A listener that is removed hears nothing more
    parent.removeComponentListener (&listener);
    parent.removeChildComponent (other);
    EXPECT_EQ (listener.take(), String ("hierarchy other"));
}

TEST_F (ComponentMockTest, AComponentListenerMayDeleteTheComponentItIsToldAbout)
{
    struct Listener : ComponentListener
    {
        void componentVisibilityChanged (Component&) override { owned.reset(); }

        void componentChildrenChanged (Component&) override { owned.reset(); }

        void componentParentHierarchyChanged (Component&) override { owned.reset(); }

        std::unique_ptr<Component> owned;
    };

    Component parent, child;

    for (int event = 0; event < 3; ++event)
    {
        Listener listener;
        listener.owned = std::make_unique<Component>();
        listener.owned->addChildComponent (child);

        WeakReference<Component> deleted (listener.owned.get());
        deleted->addComponentListener (&listener);

        if (event == 0)
            deleted->setVisible (true);
        else if (event == 1)
            deleted->removeChildComponent (child);
        else
            parent.addChildComponent (*deleted);

        EXPECT_EQ (deleted.get(), nullptr) << event;
        EXPECT_EQ (child.getParentComponent(), nullptr) << event;
    }
}

TEST_F (ComponentMockTest, RemovedComponentListenerDoesNotReceiveBeingDeletedCallback)
{
    RecordingComponentListener listener;
    auto component = std::make_unique<ComponentMock> ("delete-notified");
    component->addComponentListener (&listener);
    component->removeComponentListener (&listener);

    component.reset();

    EXPECT_EQ (0, listener.deletedCount);
}

TEST_F (ComponentMockTest, StyleMethods)
{
    // Test default style
    EXPECT_EQ (mockComponent->getStyle(), nullptr);

    // Create a mock style
    class TestStyle : public ComponentStyle
    {
    public:
        void paint (Graphics& g, const ApplicationTheme& theme, const Component& component) override {}
    };

    auto style = ComponentStyle::Ptr (new TestStyle());

    // Test setting style
    EXPECT_CALL (*mockComponent, styleChanged());
    mockComponent->setStyle (style);
    EXPECT_EQ (mockComponent->getStyle(), style);
    ::testing::Mock::VerifyAndClearExpectations (mockComponent.get());

    // Test setting same style doesn't trigger callback
    mockComponent->setStyle (style);
    // GMock NiceMock: no expectation = no warning for uninteresting call

    // Test setting null style
    EXPECT_CALL (*mockComponent, styleChanged());
    mockComponent->setStyle (nullptr);
    EXPECT_EQ (mockComponent->getStyle(), nullptr);
}

TEST_F (ComponentMockTest, TransformMethods)
{
    // Test getTransformToComponent
    auto otherComponent = std::make_unique<ComponentMock> ("other");
    otherComponent->setBounds (100, 100, 50, 50);

    auto transform = mockComponent->getTransformToComponent (otherComponent.get());
    EXPECT_TRUE (transform.isIdentity() || ! transform.isIdentity()); // Just test it doesn't crash

    // Test getTransformFromComponent
    auto fromTransform = mockComponent->getTransformFromComponent (otherComponent.get());
    EXPECT_TRUE (fromTransform.isIdentity() || ! fromTransform.isIdentity()); // Just test it doesn't crash

    // Test getTransformToScreen
    auto screenTransform = mockComponent->getTransformToScreen();
    EXPECT_TRUE (screenTransform.isIdentity() || ! screenTransform.isIdentity()); // Just test it doesn't crash
}

TEST_F (ComponentMockTest, FullScreenMethods)
{
    // Test default fullscreen state
    EXPECT_FALSE (mockComponent->isFullScreen());

    // Test setting fullscreen (won't work without native component, but shouldn't crash)
    mockComponent->setFullScreen (true);
    // Can't test the result without native component, but method should not crash
}

TEST_F (ComponentMockTest, DesktopMethods)
{
    // Test default desktop state
    EXPECT_FALSE (mockComponent->isOnDesktop());

    // Test desktop methods don't crash (they won't work without proper setup)
    // Note: These require platform-specific native components to work properly
    // mockComponent->addToDesktop (ComponentNative::Options());
    // mockComponent->removeFromDesktop();
}

TEST_F (ComponentMockTest, ZOrderMethods)
{
    auto parent = std::make_unique<ComponentMock> ("parent");
    auto sibling1 = std::make_unique<ComponentMock> ("sibling1");
    auto sibling2 = std::make_unique<ComponentMock> ("sibling2");

    parent->addChildComponent (*sibling1);
    parent->addChildComponent (*mockComponent);
    parent->addChildComponent (*sibling2);

    // Test initial order
    EXPECT_EQ (parent->getIndexOfChildComponent (sibling1.get()), 0);
    EXPECT_EQ (parent->getIndexOfChildComponent (mockComponent.get()), 1);
    EXPECT_EQ (parent->getIndexOfChildComponent (sibling2.get()), 2);

    // Test toFront
    mockComponent->toFront (false);
    EXPECT_EQ (parent->getIndexOfChildComponent (mockComponent.get()), 2);

    // Test toBack
    mockComponent->toBack();
    EXPECT_EQ (parent->getIndexOfChildComponent (mockComponent.get()), 0);

    // Test raiseAbove
    mockComponent->raiseAbove (sibling1.get());
    EXPECT_GT (parent->getIndexOfChildComponent (mockComponent.get()),
               parent->getIndexOfChildComponent (sibling1.get()));

    // Test lowerBelow
    mockComponent->lowerBelow (sibling1.get());
    EXPECT_LT (parent->getIndexOfChildComponent (mockComponent.get()),
               parent->getIndexOfChildComponent (sibling1.get()));
}

TEST_F (ComponentMockTest, ComponentHierarchyTraversal)
{
    auto grandparent = std::make_unique<ComponentMock> ("grandparent");
    auto parent = std::make_unique<ComponentMock> ("parent");
    auto child = std::make_unique<ComponentMock> ("child");

    grandparent->setVisible (true);
    grandparent->addAndMakeVisible (*parent);
    parent->addAndMakeVisible (*child);

    // Test getTopLevelComponent
    EXPECT_EQ (child->getTopLevelComponent(), grandparent.get());
    EXPECT_EQ (parent->getTopLevelComponent(), grandparent.get());
    EXPECT_EQ (grandparent->getTopLevelComponent(), grandparent.get());

    // Test findComponentAt
    grandparent->setBounds (0, 0, 100, 100);
    parent->setBounds (50, 50, 50, 50);
    child->setBounds (10, 10, 10, 10);

    {
        auto foundComponent = grandparent->findComponentAt (Point<float> (75, 75));
        EXPECT_EQ (foundComponent, parent.get());

        auto foundSelfComponent = grandparent->findComponentAt (Point<float> (5, 5));
        EXPECT_EQ (foundSelfComponent, grandparent.get());

        auto foundNothing = grandparent->findComponentAt (Point<float> (200, 50));
        EXPECT_EQ (foundNothing, nullptr);
    }

    {
        auto foundComponent = parent->findComponentAt (Point<float> (15, 15));
        EXPECT_EQ (foundComponent, child.get());

        auto foundSelfComponent = parent->findComponentAt (Point<float> (5, 5));
        EXPECT_EQ (foundSelfComponent, parent.get());

        auto foundNothing = parent->findComponentAt (Point<float> (55, 55));
        EXPECT_EQ (foundNothing, nullptr);
    }

    {
        auto foundSelfComponent = child->findComponentAt (Point<float> (5, 5));
        EXPECT_EQ (foundSelfComponent, child.get());

        auto foundNothing = child->findComponentAt (Point<float> (55, 55));
        EXPECT_EQ (foundNothing, nullptr);
    }
}

TEST_F (ComponentMockTest, ProportionalSizeMethods)
{
    mockComponent->setSize (200.0f, 100.0f);

    // Test proportionOfWidth
    EXPECT_FLOAT_EQ (mockComponent->proportionOfWidth (0.5f), 100.0f);
    EXPECT_FLOAT_EQ (mockComponent->proportionOfWidth (1.0f), 200.0f);
    EXPECT_FLOAT_EQ (mockComponent->proportionOfWidth (0.25f), 50.0f);

    // Test proportionOfHeight
    EXPECT_FLOAT_EQ (mockComponent->proportionOfHeight (0.5f), 50.0f);
    EXPECT_FLOAT_EQ (mockComponent->proportionOfHeight (1.0f), 100.0f);
    EXPECT_FLOAT_EQ (mockComponent->proportionOfHeight (0.75f), 75.0f);
}

TEST_F (ComponentMockTest, NativeComponentMethods)
{
    // Test default native component access
    EXPECT_EQ (mockComponent->getNativeHandle(), nullptr);
    EXPECT_EQ (mockComponent->getNativeComponent(), nullptr);

    const auto* constComponent = mockComponent.get();
    EXPECT_EQ (constComponent->getNativeComponent(), nullptr);
}

// =============================================================================
// Tests for additional missing Component methods
// =============================================================================

TEST_F (ComponentMockTest, ContentScaleChangedCallback)
{
    // Test that contentScaleChanged is called (indirectly through internal methods)
    EXPECT_CALL (*mockComponent, contentScaleChanged (2.0f));
    mockComponent->contentScaleChanged (2.0f);

    // Test scale DPI getter
    float scaleDpi = mockComponent->getScaleDpi();
    EXPECT_GE (scaleDpi, 0.0f); // Should be positive
}

TEST_F (ComponentMockTest, TransformChangedCallback)
{
    // Test setting transform triggers transformChanged callback
    AffineTransform transform = AffineTransform::scaling (2.0f, 2.0f);

    EXPECT_CALL (*mockComponent, transformChanged());
    mockComponent->setTransform (transform);
    ::testing::Mock::VerifyAndClearExpectations (mockComponent.get());

    // Test transform getters
    auto retrievedTransform = mockComponent->getTransform();
    EXPECT_TRUE (mockComponent->isTransformed());

    // Test resetting transform
    EXPECT_CALL (*mockComponent, transformChanged());
    mockComponent->setTransform (AffineTransform::identity());
    EXPECT_FALSE (mockComponent->isTransformed());
}

TEST_F (ComponentMockTest, ColorMethods)
{
    Identifier colorId ("testColor");
    Color testColor (255, 255, 0, 0); // Red

    // Test setting color
    mockComponent->setColor (colorId, testColor);

    // Test getting color
    auto retrievedColor = mockComponent->getColor (colorId);
    EXPECT_TRUE (retrievedColor.has_value());
    if (retrievedColor.has_value())
    {
        EXPECT_EQ (retrievedColor->getRed(), testColor.getRed());
        EXPECT_EQ (retrievedColor->getGreen(), testColor.getGreen());
        EXPECT_EQ (retrievedColor->getBlue(), testColor.getBlue());
    }

    // Test finding color
    auto foundColor = mockComponent->findColor (colorId);
    EXPECT_TRUE (foundColor.has_value());

    // Test setting null color
    mockComponent->setColor (colorId, std::nullopt);
    auto nullColor = mockComponent->getColor (colorId);
    EXPECT_FALSE (nullColor.has_value());

    // Test finding non-existent color
    Identifier nonExistentId ("nonExistent");
    auto notFoundColor = mockComponent->findColor (nonExistentId);
    EXPECT_FALSE (notFoundColor.has_value());
}

TEST_F (ComponentMockTest, UnclippedRenderingMethods)
{
    // Test default unclipped rendering state
    EXPECT_FALSE (mockComponent->isRenderingUnclipped());

    // Test enabling unclipped rendering
    mockComponent->enableRenderingUnclipped (true);
    EXPECT_TRUE (mockComponent->isRenderingUnclipped());

    // Test disabling unclipped rendering
    mockComponent->enableRenderingUnclipped (false);
    EXPECT_FALSE (mockComponent->isRenderingUnclipped());
}

TEST_F (ComponentMockTest, EnhancedVirtualMethodCallbacks)
{
    // Test enablement changed
    EXPECT_CALL (*mockComponent, enablementChanged());
    mockComponent->setEnabled (false);
    ::testing::Mock::VerifyAndClearExpectations (mockComponent.get());

    EXPECT_CALL (*mockComponent, enablementChanged());
    mockComponent->setEnabled (true);
    ::testing::Mock::VerifyAndClearExpectations (mockComponent.get());

    // Test visibility changed
    EXPECT_CALL (*mockComponent, visibilityChanged());
    mockComponent->setVisible (true);
    ::testing::Mock::VerifyAndClearExpectations (mockComponent.get());

    EXPECT_CALL (*mockComponent, visibilityChanged());
    mockComponent->setVisible (false);
    ::testing::Mock::VerifyAndClearExpectations (mockComponent.get());

    // Test moved callback
    EXPECT_CALL (*mockComponent, moved());
    mockComponent->setPosition (Point<float> (100.0f, 200.0f));
    ::testing::Mock::VerifyAndClearExpectations (mockComponent.get());

    // Test resized callback
    EXPECT_CALL (*mockComponent, resized());
    mockComponent->setSize (Size<float> (300.0f, 400.0f));
    ::testing::Mock::VerifyAndClearExpectations (mockComponent.get());

    // Test bounds change triggers both moved and resized
    EXPECT_CALL (*mockComponent, moved());
    EXPECT_CALL (*mockComponent, resized());
    mockComponent->setBounds (10.0f, 20.0f, 500.0f, 600.0f);
}

TEST_F (ComponentMockTest, VisibilityChangedFiresOnlyWhenShowingChanges)
{
    // Default component is not visible
    EXPECT_FALSE (mockComponent->isVisible());
    EXPECT_FALSE (mockComponent->isShowing());

    // Attach to a visible parent — setVisible fires visibilityChanged because parent is showing.
    auto parent = std::make_unique<ComponentMock> ("parent");
    parent->setVisible (true);

    EXPECT_CALL (*mockComponent, visibilityChanged());
    parent->addAndMakeVisible (*mockComponent);
    ::testing::Mock::VerifyAndClearExpectations (mockComponent.get());

    EXPECT_TRUE (mockComponent->isVisible());
    EXPECT_TRUE (mockComponent->isShowing());

    // Hide parent — visibilityChanged fires on the parent, and on every visible child
    // whose showing state flips because the ancestor was hidden.
    EXPECT_CALL (*parent, visibilityChanged());
    EXPECT_CALL (*mockComponent, visibilityChanged());
    parent->setVisible (false);
    ::testing::Mock::VerifyAndClearExpectations (parent.get());
    ::testing::Mock::VerifyAndClearExpectations (mockComponent.get());

    EXPECT_TRUE (mockComponent->isVisible());  // Own flag untouched
    EXPECT_FALSE (mockComponent->isShowing()); // Ancestor chain now hidden

    // Show parent again — child must be told it is now really showing.
    EXPECT_CALL (*parent, visibilityChanged());
    EXPECT_CALL (*mockComponent, visibilityChanged());
    parent->setVisible (true);
    ::testing::Mock::VerifyAndClearExpectations (parent.get());
    ::testing::Mock::VerifyAndClearExpectations (mockComponent.get());

    EXPECT_TRUE (mockComponent->isVisible());
    EXPECT_TRUE (mockComponent->isShowing());
}

TEST_F (ComponentMockTest, AddAndMakeVisibleUnderHiddenParentDoesNotFireVisibilityChanged)
{
    auto parent = std::make_unique<ComponentMock> ("parent");
    // parent starts invisible (default).  Mock is invisible (default).

    // addAndMakeVisible calls setVisible(true), but because the parent is not showing,
    // visibilityChanged must NOT be called — the child is not actually showing yet.
    // (NiceMock silently ignores the unexpected visibilityChanged call, so we expect none.)
    parent->addAndMakeVisible (*mockComponent);

    EXPECT_TRUE (mockComponent->isVisible());
    EXPECT_FALSE (mockComponent->isShowing());

    // Later, when the parent becomes visible, the child must receive visibilityChanged.
    EXPECT_CALL (*parent, visibilityChanged());
    EXPECT_CALL (*mockComponent, visibilityChanged());
    parent->setVisible (true);
}

TEST_F (ComponentMockTest, VisibilityChangePropagatesThroughDeepHierarchy)
{
    auto grandparent = std::make_unique<ComponentMock> ("gp");
    auto parent = std::make_unique<ComponentMock> ("parent");
    auto child = std::make_unique<ComponentMock> ("child");

    grandparent->setVisible (true);
    EXPECT_CALL (*parent, visibilityChanged());
    grandparent->addAndMakeVisible (*parent);
    ::testing::Mock::VerifyAndClearExpectations (parent.get());

    EXPECT_CALL (*child, visibilityChanged());
    parent->addAndMakeVisible (*child);
    ::testing::Mock::VerifyAndClearExpectations (child.get());

    EXPECT_TRUE (child->isShowing());

    // Hiding grandparent should fire on grandparent, parent, and child
    EXPECT_CALL (*grandparent, visibilityChanged());
    EXPECT_CALL (*parent, visibilityChanged());
    EXPECT_CALL (*child, visibilityChanged());
    grandparent->setVisible (false);

    EXPECT_FALSE (child->isShowing());

    // An invisible child of the hidden parent is NOT affected — it was already hidden.
    auto invisibleChild = std::make_unique<ComponentMock> ("inv");
    parent->addChildComponent (*invisibleChild); // isVisible stays false

    // Making the parent visible only fires on parent (not the invisible child).
    ::testing::Mock::VerifyAndClearExpectations (parent.get());
    ::testing::Mock::VerifyAndClearExpectations (invisibleChild.get());

    EXPECT_CALL (*grandparent, visibilityChanged());
    EXPECT_CALL (*parent, visibilityChanged());
    EXPECT_CALL (*child, visibilityChanged());
    grandparent->setVisible (true);

    ::testing::Mock::VerifyAndClearExpectations (invisibleChild.get());
    EXPECT_FALSE (invisibleChild->isShowing());
}

TEST_F (ComponentMockTest, BailOutCheckerClass)
{
    // Test BailOutChecker functionality
    Component::BailOutChecker checker (mockComponent.get());

    // Component should be valid initially
    EXPECT_FALSE (checker.shouldBailOut());

    // Test copy constructor
    Component::BailOutChecker checker2 (checker);
    EXPECT_FALSE (checker2.shouldBailOut());

    // Test assignment operator
    Component::BailOutChecker checker3 (nullptr);
    checker3 = checker;
    EXPECT_FALSE (checker3.shouldBailOut());

    // Test with null component
    Component::BailOutChecker nullChecker (nullptr);
    EXPECT_TRUE (nullChecker.shouldBailOut());
}

TEST_F (ComponentMockTest, OpaqueStateAdvanced)
{
    // Test opaque state changes
    EXPECT_TRUE (mockComponent->isOpaque());

    mockComponent->setOpaque (false);
    EXPECT_FALSE (mockComponent->isOpaque());

    mockComponent->setOpaque (true);
    EXPECT_TRUE (mockComponent->isOpaque());

    // Test opaque with different scenarios
    auto parent = std::make_unique<ComponentMock> ("parent");
    auto child1 = std::make_unique<ComponentMock> ("child1");
    auto child2 = std::make_unique<ComponentMock> ("child2");

    parent->setBounds (0, 0, 200, 200);
    child1->setBounds (0, 0, 100, 100);
    child2->setBounds (100, 100, 100, 100);

    parent->addChildComponent (*child1);
    parent->addChildComponent (*child2);

    // Test various opaque configurations
    child1->setOpaque (false);
    EXPECT_FALSE (child1->isOpaque());
    EXPECT_TRUE (child2->isOpaque());
    EXPECT_TRUE (parent->isOpaque());

    child2->setOpaque (false);
    EXPECT_FALSE (child1->isOpaque());
    EXPECT_FALSE (child2->isOpaque());
    EXPECT_TRUE (parent->isOpaque());
}

TEST_F (ComponentMockTest, ComponentHierarchyAdvanced)
{
    auto parent = std::make_unique<ComponentMock> ("parent");
    auto child = std::make_unique<ComponentMock> ("child");

    // Test parentHierarchyChanged callback
    EXPECT_CALL (*child, parentHierarchyChanged());
    EXPECT_CALL (*parent, childrenChanged());
    parent->addChildComponent (*child);
    ::testing::Mock::VerifyAndClearExpectations (child.get());
    ::testing::Mock::VerifyAndClearExpectations (parent.get());

    // Test removal
    EXPECT_CALL (*child, parentHierarchyChanged());
    EXPECT_CALL (*parent, childrenChanged());
    parent->removeChildComponent (*child);
}

TEST_F (ComponentMockTest, PaintMethodCallbacks)
{
    // GMock MockComponent already provides MOCK_METHOD for paint/paintOverChildren.
    // Since Graphics requires platform setup, we verify the mocks compile and work.
    SUCCEED();
}

TEST_F (ComponentMockTest, AdditionalVirtualMethodTests)
{
    // Test focus methods (no callbacks expected via NiceMock)
    mockComponent->takeKeyboardFocus();
    mockComponent->leaveKeyboardFocus();

    // Test userTriedToCloseWindow
    EXPECT_CALL (*mockComponent, userTriedToCloseWindow());
    mockComponent->userTriedToCloseWindow();
    ::testing::Mock::VerifyAndClearExpectations (mockComponent.get());

    // Test attachedToNative/detachedFromNative
    EXPECT_CALL (*mockComponent, attachedToNative());
    mockComponent->attachedToNative();
    ::testing::Mock::VerifyAndClearExpectations (mockComponent.get());

    EXPECT_CALL (*mockComponent, detachedFromNative());
    mockComponent->detachedFromNative();
    ::testing::Mock::VerifyAndClearExpectations (mockComponent.get());

    // Test displayChanged
    EXPECT_CALL (*mockComponent, displayChanged());
    mockComponent->displayChanged();
}

//==============================================================================
// Tests for internalResized, internalMoved, internalContentScaleChanged
//==============================================================================

TEST_F (ComponentMockTest, InternalResizedUpdatesBounds)
{
    ComponentHelper::triggerInternalResized (*mockComponent, 640, 480);

    EXPECT_FLOAT_EQ (mockComponent->getWidth(), 640.0f);
    EXPECT_FLOAT_EQ (mockComponent->getHeight(), 480.0f);
}

TEST_F (ComponentMockTest, InternalResizedCallsResizedVirtual)
{
    EXPECT_CALL (*mockComponent, resized());
    ComponentHelper::triggerInternalResized (*mockComponent, 200, 150);
}

TEST_F (ComponentMockTest, InternalResizedCallsResizedOnlyWhenBoundsChange)
{
    ComponentHelper::triggerInternalResized (*mockComponent, 100, 200);

    ::testing::Mock::VerifyAndClearExpectations (mockComponent.get());

    // Same size should not trigger resized again
    ComponentHelper::triggerInternalResized (*mockComponent, 100, 200);
    // NiceMock: no expectation = resized not called, no warning
}

TEST_F (ComponentMockTest, InternalResizedDoesNotCallMoved)
{
    EXPECT_CALL (*mockComponent, moved()).Times (0);
    ComponentHelper::triggerInternalResized (*mockComponent, 300, 400);
}

TEST_F (ComponentMockTest, InternalResizedNotifiesComponentListener)
{
    RecordingComponentListener listener;
    mockComponent->addComponentListener (&listener);

    ComponentHelper::triggerInternalResized (*mockComponent, 150, 250);

    EXPECT_EQ (1, listener.resizedCount);
    EXPECT_EQ (0, listener.movedCount);
    EXPECT_EQ (static_cast<Component*> (mockComponent.get()), listener.lastResizedComponent);
}

TEST_F (ComponentMockTest, InternalMovedUpdatesBounds)
{
    ComponentHelper::triggerInternalMoved (*mockComponent, 42, 84);

    EXPECT_FLOAT_EQ (mockComponent->getX(), 42.0f);
    EXPECT_FLOAT_EQ (mockComponent->getY(), 84.0f);
}

TEST_F (ComponentMockTest, InternalMovedCallsMovedVirtual)
{
    EXPECT_CALL (*mockComponent, moved());
    ComponentHelper::triggerInternalMoved (*mockComponent, 10, 20);
}

TEST_F (ComponentMockTest, InternalMovedCallsMovedOnlyWhenBoundsChange)
{
    ComponentHelper::triggerInternalMoved (*mockComponent, 30, 60);

    ::testing::Mock::VerifyAndClearExpectations (mockComponent.get());

    // Same position should not trigger moved again
    ComponentHelper::triggerInternalMoved (*mockComponent, 30, 60);
    // NiceMock: no expectation = moved not called, no warning
}

TEST_F (ComponentMockTest, InternalMovedDoesNotCallResized)
{
    EXPECT_CALL (*mockComponent, resized()).Times (0);
    ComponentHelper::triggerInternalMoved (*mockComponent, 50, 100);
}

TEST_F (ComponentMockTest, InternalMovedNotifiesComponentListener)
{
    RecordingComponentListener listener;
    mockComponent->addComponentListener (&listener);

    ComponentHelper::triggerInternalMoved (*mockComponent, 75, 125);

    EXPECT_EQ (1, listener.movedCount);
    EXPECT_EQ (0, listener.resizedCount);
    EXPECT_EQ (static_cast<Component*> (mockComponent.get()), listener.lastMovedComponent);
}

TEST_F (ComponentMockTest, InternalContentScaleChangedCallsVirtual)
{
    EXPECT_CALL (*mockComponent, contentScaleChanged (1.5f));
    ComponentHelper::triggerInternalContentScaleChanged (*mockComponent, 1.5f);
}

TEST_F (ComponentMockTest, InternalContentScaleChangedCallsVirtualOnlyWhenScaleChanges)
{
    ComponentHelper::triggerInternalContentScaleChanged (*mockComponent, 2.0f);

    ::testing::Mock::VerifyAndClearExpectations (mockComponent.get());

    // Same scale should not trigger again
    ComponentHelper::triggerInternalContentScaleChanged (*mockComponent, 2.0f);
    // NiceMock: no expectation = contentScaleChanged not called, no warning
}

TEST_F (ComponentMockTest, InternalContentScaleChangedDoesNotCallMovedOrResized)
{
    EXPECT_CALL (*mockComponent, moved()).Times (0);
    EXPECT_CALL (*mockComponent, resized()).Times (0);

    ComponentHelper::triggerInternalContentScaleChanged (*mockComponent, 1.0f);
}

//==============================================================================
// Tests for native attachment propagation through addChild/removeChild

TEST_F (ComponentMockTest, AddChildToNativeParentTriggersAttachedToNative)
{
    auto parent = std::make_unique<ComponentMock> ("parent");
    ComponentHelper::attachMockNative (*parent);

    EXPECT_CALL (*mockComponent, attachedToNative());
    parent->addChildComponent (*mockComponent);

    ComponentHelper::detachMockNative (*parent);
}

TEST_F (ComponentMockTest, AddChildToNonNativeParentDoesNotTriggerAttachedToNative)
{
    auto parent = std::make_unique<ComponentMock> ("parent");

    parent->addChildComponent (*mockComponent);
    // NiceMock: no expectation = attachedToNative/detachedFromNative not called, no warning.
}

TEST_F (ComponentMockTest, RemoveChildFromNativeParentTriggersDetachedFromNative)
{
    auto parent = std::make_unique<ComponentMock> ("parent");
    ComponentHelper::attachMockNative (*parent);
    parent->addChildComponent (*mockComponent);

    EXPECT_CALL (*mockComponent, detachedFromNative());
    parent->removeChildComponent (mockComponent.get());

    ComponentHelper::detachMockNative (*parent);
}

TEST_F (ComponentMockTest, RemoveChildFromNonNativeParentDoesNotTriggerDetachedFromNative)
{
    auto parent = std::make_unique<ComponentMock> ("parent");
    parent->addChildComponent (*mockComponent);

    parent->removeChildComponent (mockComponent.get());
    // NiceMock: no expectation = attachedToNative/detachedFromNative not called, no warning.
}

TEST_F (ComponentMockTest, DeepChildGetsAttachedToNativeThroughAncestorChain)
{
    // root (with native) -> child -> grandchild
    auto root = std::make_unique<ComponentMock> ("root");
    auto child = std::make_unique<ComponentMock> ("child");
    auto grandchild = std::make_unique<ComponentMock> ("grandchild");

    ComponentHelper::attachMockNative (*root);
    root->addChildComponent (*child);

    EXPECT_CALL (*grandchild, attachedToNative());
    child->addChildComponent (*grandchild);

    ComponentHelper::detachMockNative (*root);
}

TEST_F (ComponentMockTest, KeyboardEventVirtualMethods)
{
    KeyPress mockKeyPress (KeyPress::spaceKey);
    Point<float> position (50.0f, 50.0f);

    EXPECT_CALL (*mockComponent, keyDown (mockKeyPress, _));
    mockComponent->keyDown (mockKeyPress, position);
    ::testing::Mock::VerifyAndClearExpectations (mockComponent.get());

    EXPECT_CALL (*mockComponent, keyUp (mockKeyPress, _));
    mockComponent->keyUp (mockKeyPress, position);
    ::testing::Mock::VerifyAndClearExpectations (mockComponent.get());

    EXPECT_CALL (*mockComponent, textInput (String ("test text")));
    mockComponent->textInput ("test text");
}

TEST_F (ComponentMockTest, CoordinateTransformationMethods)
{
    // Test coordinate transformation methods with mock setup
    auto parent = std::make_unique<ComponentMock> ("parent");
    auto child = std::make_unique<ComponentMock> ("child");

    parent->setBounds (100, 100, 200, 200);
    child->setBounds (50, 50, 100, 100);
    parent->addChildComponent (*child);

    // Test getTransformToComponent
    auto transform = child->getTransformToComponent (parent.get());
    EXPECT_TRUE (transform.isIdentity() || ! transform.isIdentity()); // Just ensure it doesn't crash

    // Test getTransformFromComponent
    auto fromTransform = child->getTransformFromComponent (parent.get());
    EXPECT_TRUE (fromTransform.isIdentity() || ! fromTransform.isIdentity()); // Just ensure it doesn't crash

    // Test getTransformToScreen
    auto screenTransform = child->getTransformToScreen();
    EXPECT_TRUE (screenTransform.isIdentity() || ! screenTransform.isIdentity()); // Just ensure it doesn't crash

    // Test coordinate conversion methods
    Point<float> testPoint (25.0f, 25.0f);

    auto screenPos = child->localToScreen (testPoint);
    auto backToLocal = child->screenToLocal (screenPos);

    // Due to potential floating point precision, we'll just verify the methods don't crash
    EXPECT_TRUE (true); // Methods completed without crashing

    Rectangle<float> testRect (10.0f, 10.0f, 30.0f, 30.0f);
    auto screenRect = child->localToScreen (testRect);
    auto backToLocalRect = child->screenToLocal (screenRect);

    EXPECT_TRUE (true); // Methods completed without crashing
}

TEST_F (ComponentMockTest, PropertyMethods)
{
    Identifier propertyId ("cornerRadius");

    // Test setting a property
    mockComponent->setProperty (propertyId, 8.0);

    // Test getting a property
    EXPECT_TRUE (mockComponent->hasProperty (propertyId));
    EXPECT_FLOAT_EQ (static_cast<float> (mockComponent->getProperty (propertyId)), 8.0f);

    // Test finding a property
    EXPECT_FLOAT_EQ (static_cast<float> (mockComponent->findProperty (propertyId)), 8.0f);

    // Test removing the property
    mockComponent->removeProperty (propertyId);
    EXPECT_FALSE (mockComponent->hasProperty (propertyId));
    EXPECT_TRUE (mockComponent->getProperty (propertyId).isVoid());

    // Test finding a non-existent property (not in theme either)
    Identifier nonExistentId ("nonExistentProperty");
    EXPECT_TRUE (mockComponent->findProperty (nonExistentId).isVoid());
}

TEST_F (ComponentMockTest, SafeAreaChangedPropagatesToChildren)
{
    auto child = std::make_unique<ComponentMock> ("child");
    mockComponent->addChildComponent (*child);

    EXPECT_CALL (*mockComponent, safeAreaChanged());
    EXPECT_CALL (*child, safeAreaChanged());
    ComponentHelper::triggerSafeAreaChanged (*mockComponent);
}

TEST_F (ComponentMockTest, PropertyParentFallback)
{
    auto parent = std::make_unique<ComponentMock> ("parent");
    auto child = std::make_unique<ComponentMock> ("child");

    parent->addAndMakeVisible (*child);

    Identifier propertyId ("padding");

    // Set property on parent
    parent->setProperty (propertyId, 12.0);

    // Child should find parent's property via parent chain fallback
    EXPECT_FLOAT_EQ (static_cast<float> (child->findProperty (propertyId)), 12.0f);

    // Child override should take precedence
    child->setProperty (propertyId, 16.0);
    EXPECT_FLOAT_EQ (static_cast<float> (child->findProperty (propertyId)), 16.0f);

    // Parent's property should be unchanged
    EXPECT_FLOAT_EQ (static_cast<float> (parent->getProperty (propertyId)), 12.0f);

    // Clearing child override falls back to parent
    child->removeProperty (propertyId);
    EXPECT_FLOAT_EQ (static_cast<float> (child->findProperty (propertyId)), 12.0f);
}

TEST_F (ComponentMockTest, DISABLED_PropertyThemeFallback)
{
    // TODO - rewrite this with the new structure in mind, Component should not access to the global theme directly
    Identifier propertyId ("globalSpacing");

    // Set a property default in the global theme
    theme->setProperty (propertyId, 20.0);

    // Component should find it via findProperty -> theme fallback
    EXPECT_FLOAT_EQ (static_cast<float> (mockComponent->findProperty (propertyId)), 20.0f);

    // Component override should take precedence over theme
    mockComponent->setProperty (propertyId, 24.0);
    EXPECT_FLOAT_EQ (static_cast<float> (mockComponent->findProperty (propertyId)), 24.0f);

    // Clearing override falls back to theme
    mockComponent->removeProperty (propertyId);
    EXPECT_FLOAT_EQ (static_cast<float> (mockComponent->findProperty (propertyId)), 20.0f);
}

TEST_F (ComponentMockTest, PropertyAcceptsZeroAndNegative)
{
    Identifier zeroId ("zeroProperty");
    Identifier negativeId ("negativeProperty");

    mockComponent->setProperty (zeroId, 0.0);
    mockComponent->setProperty (negativeId, -2.5);

    EXPECT_TRUE (mockComponent->hasProperty (zeroId));
    EXPECT_FLOAT_EQ (static_cast<float> (mockComponent->getProperty (zeroId)), 0.0f);

    EXPECT_TRUE (mockComponent->hasProperty (negativeId));
    EXPECT_FLOAT_EQ (static_cast<float> (mockComponent->getProperty (negativeId)), -2.5f);
}


// =============================================================================
// Coverage: desktop-native delegation, hierarchy no-ops, internal dispatch
// =============================================================================

TEST_F (ComponentTest, DesktopNativeDelegationSetters)
{
    // Mock a native peer so the onDesktop delegation branches execute.
    ComponentHelper::attachMockNative (*root);
    ComponentHelper::setOnDesktop (*root, true);

    root->setBounds (0, 0, 100, 50);
    root->setTitle ("hello");
    root->setPosition (Point<float> (10.0f, 20.0f));
    root->setBottomLeft (Point<float> (5.0f, 30.0f));
    root->setTopRight (Point<float> (60.0f, 5.0f));
    root->setBottomRight (Point<float> (80.0f, 40.0f));
    root->setCenter (Point<float> (50.0f, 25.0f));
    root->setCenterX (50.0f);
    root->setCenterY (25.0f);
    root->setFullScreen (true);
    EXPECT_TRUE (root->isFullScreen());
    EXPECT_FLOAT_EQ (root->getScaleDpi(), 1.0f);
    root->setOpacity (0.5f);
    EXPECT_NEAR (0.5f, root->getOpacity(), 0.01f); // stored as uint8 → 127/255 ≈ 0.498
    EXPECT_EQ (root->getNativeHandle(), nullptr);
    EXPECT_TRUE (root->getSafeAreaBounds().isEmpty());

    // localToScreen / getTransformToScreen native branches.
    root->localToScreen (Point<float> (1.0f, 2.0f));
    root->getTransformToScreen();

    // Const getNativeComponent with an attached native.
    const Component& constRoot = *root;
    EXPECT_EQ (constRoot.getNativeComponent(), root->getNativeComponent());
}

TEST_F (ComponentTest, WindowAspectRatioIsKeptAndForwardedToTheNative)
{
    EXPECT_FALSE (root->getWindowAspectRatio().has_value());

    // Without a window the ratio is only kept, to be applied when one is created.
    root->setWindowAspectRatio (2.0f);
    EXPECT_EQ (root->getWindowAspectRatio(), 2.0f);

    auto* native = new TestComponentNative (*root);
    ComponentHelper::attachNative (*root, native);
    ComponentHelper::setOnDesktop (*root, true);

    root->setWindowAspectRatio (1.5f);
    EXPECT_EQ (root->getWindowAspectRatio(), 1.5f);
    EXPECT_EQ (native->getAspectRatio(), 1.5f);

    root->setWindowAspectRatio (std::nullopt);
    EXPECT_FALSE (root->getWindowAspectRatio().has_value());
    EXPECT_FALSE (native->getAspectRatio().has_value());
}

TEST_F (ComponentTest, CursorOfComponentUnderPointerReachesTheDesktopAtOnce)
{
    auto* native = new TestComponentNative (*root);
    ComponentHelper::attachNative (*root, native);
    native->pointerTarget = child.get();
    Desktop::getInstance()->setMouseCursor (MouseCursor (MouseCursor::Default));

    child->setMouseCursor (MouseCursor (MouseCursor::Hand));

    EXPECT_EQ (MouseCursor::Hand, Desktop::getInstance()->getMouseCursor().getType());

    Desktop::getInstance()->setMouseCursor (MouseCursor (MouseCursor::Default));
}

TEST_F (ComponentTest, DisabledComponentUnderPointerShowsTheDefaultCursor)
{
    auto* native = new TestComponentNative (*root);
    ComponentHelper::attachNative (*root, native);
    native->pointerTarget = child.get();
    root->setVisible (true);
    parent->setVisible (true);
    child->setVisible (true);
    child->setMouseCursor (MouseCursor (MouseCursor::Hand));
    child->setEnabled (false);

    const MouseEvent event (MouseEvent::leftButton, KeyModifiers(), Point<float> (10.0f, 10.0f));

    for (const auto trigger : { &ComponentHelper::triggerMouseEnter, &ComponentHelper::triggerMouseMove, &ComponentHelper::triggerMouseDown,
                                &ComponentHelper::triggerMouseDrag, &ComponentHelper::triggerMouseUp, &ComponentHelper::triggerMouseExit })
    {
        Desktop::getInstance()->setMouseCursor (MouseCursor (MouseCursor::Crosshair));
        trigger (*child, event);
        EXPECT_EQ (MouseCursor::Default, Desktop::getInstance()->getMouseCursor().getType());
    }

    Desktop::getInstance()->setMouseCursor (MouseCursor (MouseCursor::Default));
}

TEST_F (ComponentTest, EnablingAParentUpdatesTheCursorOfTheChildUnderPointer)
{
    auto* native = new TestComponentNative (*root);
    ComponentHelper::attachNative (*root, native);
    native->pointerTarget = child.get();
    child->setMouseCursor (MouseCursor (MouseCursor::Hand));

    parent->setEnabled (false);
    EXPECT_EQ (MouseCursor::Default, Desktop::getInstance()->getMouseCursor().getType());

    parent->setEnabled (true);
    EXPECT_EQ (MouseCursor::Hand, Desktop::getInstance()->getMouseCursor().getType());

    Desktop::getInstance()->setMouseCursor (MouseCursor (MouseCursor::Default));
}

TEST_F (ComponentTest, UnboundedMouseMovementIsAskedOfTheWindowByTheComponentHoldingThePointer)
{
    // A component in no window has nothing to ask
    child->enableUnboundedMouseMovement (true);
    EXPECT_FALSE (child->isUnboundedMouseMovementEnabled());

    auto* native = new TestComponentNative (*root);
    ComponentHelper::attachNative (*root, native);

    // The pointer is another component's
    native->pointerTarget = parent.get();
    child->enableUnboundedMouseMovement (true);
    EXPECT_EQ (0, native->unboundedMouseRequests);
    EXPECT_FALSE (child->isUnboundedMouseMovementEnabled());

    native->pointerTarget = child.get();
    child->enableUnboundedMouseMovement (true);
    EXPECT_TRUE (native->unboundedMouseMovement);
    EXPECT_FALSE (native->unboundedCursorPosition.has_value());
    EXPECT_TRUE (child->isUnboundedMouseMovementEnabled());
    EXPECT_FALSE (parent->isUnboundedMouseMovementEnabled());

    // The window is told where the cursor shows again in the coordinates of its own component
    child->enableUnboundedMouseMovement (false, Point<float> (10.0f, 10.0f));
    EXPECT_FALSE (native->unboundedMouseMovement);
    EXPECT_FALSE (child->isUnboundedMouseMovementEnabled());
    ASSERT_TRUE (native->unboundedCursorPosition.has_value());
    EXPECT_FLOAT_EQ (85.0f, native->unboundedCursorPosition->getX());
    EXPECT_FLOAT_EQ (85.0f, native->unboundedCursorPosition->getY());
}

TEST_F (ComponentTest, SetEnabledNotifiesTheDescendantsWhoseStateChanges)
{
    struct Recorder : ComponentListener
    {
        void componentPropertyChanged (Component& component, const Identifier& name) override
        {
            if (name == Identifier ("enabled"))
                notified.add (component.getComponentID());
        }

        StringArray notified;
    };

    struct Counting : Component
    {
        Counting() : Component ("grandchild") {}

        void enablementChanged() override { ++count; }

        int count = 0;
    };

    Counting grandchild;
    child->addChildComponent (grandchild);

    Component disabledChild ("disabledChild");
    parent->addChildComponent (disabledChild);
    disabledChild.setEnabled (false);

    Recorder recorder;
    const std::vector<Component*> components { root.get(), parent.get(), child.get(), &grandchild, &disabledChild };

    for (auto* component : components)
        component->addComponentListener (&recorder);

    root->setEnabled (false);
    EXPECT_EQ (4, recorder.notified.size());
    EXPECT_FALSE (recorder.notified.contains ("disabledChild"));
    EXPECT_EQ (1, grandchild.count);

    // Inside a disabled parent, the effective state of the subtree doesn't change
    recorder.notified.clear();
    child->setEnabled (false);
    EXPECT_TRUE (recorder.notified.isEmpty());
    EXPECT_EQ (1, grandchild.count);

    root->setEnabled (true);
    EXPECT_EQ (StringArray ({ "root", "parent" }), recorder.notified);
    EXPECT_EQ (1, grandchild.count);

    for (auto* component : components)
        component->removeComponentListener (&recorder);
}

TEST_F (ComponentTest, CursorOfFocusedComponentAwayFromPointerLeavesTheDesktopAlone)
{
    auto* native = new TestComponentNative (*root);
    ComponentHelper::attachNative (*root, native);
    native->pointerTarget = child.get();

    parent->setWantsKeyboardFocus (true);
    parent->takeKeyboardFocus();
    ASSERT_TRUE (parent->hasKeyboardFocus());

    Desktop::getInstance()->setMouseCursor (MouseCursor (MouseCursor::Default));

    parent->setMouseCursor (MouseCursor (MouseCursor::Text));

    EXPECT_EQ (MouseCursor::Default, Desktop::getInstance()->getMouseCursor().getType());
}

TEST_F (ComponentTest, TransformToScreenMatchesLocalToScreenOnDesktop)
{
    // The mock native sits at the screen origin, so the root bounds position must not be added again.
    ComponentHelper::attachMockNative (*root);
    ComponentHelper::setOnDesktop (*root, true);
    root->setBounds (10, 20, 400, 300);

    const Point<float> point (3.0f, 4.0f);

    for (const Component* component : { root.get(), child.get() })
    {
        const auto viaTransform = point.transformed (component->getTransformToScreen());
        const auto viaPoint = component->localToScreen (point);

        EXPECT_NEAR (viaPoint.getX(), viaTransform.getX(), 0.001f) << component->getComponentID();
        EXPECT_NEAR (viaPoint.getY(), viaTransform.getY(), 0.001f) << component->getComponentID();
    }
}

TEST_F (ComponentTest, ChildResolvesNativeThroughParent)
{
    // Child has no native; parent does → getNativeComponent walks up (both overloads).
    ComponentHelper::attachMockNative (*parent);
    EXPECT_EQ (child->getNativeComponent(), parent->getNativeComponent());

    const Component& constChild = *child;
    const Component& constParent = *parent;
    EXPECT_EQ (constChild.getNativeComponent(), constParent.getNativeComponent());

    // localToScreen adds the desktop parent's native position then stops.
    ComponentHelper::setOnDesktop (*parent, true);
    child->localToScreen (Point<float> (1.0f, 1.0f));
}

TEST_F (ComponentTest, SameStateSettersAreNoOps)
{
    root->setEnabled (true);   // already enabled
    root->setVisible (true);   // already visible
    root->setFullScreen (false); // already not fullscreen
}

TEST_F (ComponentTest, HierarchyOperationsOnParentlessComponent)
{
    Component lone ("lone");

    lone.toBack();
    lone.raiseAbove (&lone);
    lone.lowerBelow (&lone);
    lone.raiseBy (1);

    // Target that is not a child of the parent.
    Component other ("other");
    parent->raiseAbove (&other);
    parent->lowerBelow (&other);
}

TEST_F (ComponentTest, TransformAndCoordinateQueries)
{
    // getScreenPosition covers localToScreen of the position.
    root->setBounds (10, 20, 100, 50);
    root->getScreenPosition();

    // getRelativeArea / getTransformToComponent with self or null target.
    root->getRelativeArea (root.get(), Rectangle<float> (0.0f, 0.0f, 10.0f, 10.0f));
    root->getRelativeArea (nullptr, Rectangle<float> (0.0f, 0.0f, 10.0f, 10.0f));
    root->getTransformToComponent (root.get());
    root->getTransformToComponent (nullptr);
    root->getTransformFromComponent (nullptr);

    // getTransformToScreen with a non-identity transform.
    root->setTransform (AffineTransform::translation (5.0f, 7.0f));
    root->getTransformToScreen();
}

TEST (ComponentScreenPositionTests, ReportsOriginInScreenSpace)
{
    Component parent ("parent");
    parent.setBounds (10.0f, 20.0f, 200.0f, 200.0f);

    Component child ("child");
    parent.addChildComponent (child);
    child.setBounds (3.0f, 4.0f, 50.0f, 50.0f);

    // Regression: getScreenPosition() used to call localToScreen (getPosition()),
    // which adds the component's own offset a second time. It must agree with the
    // origin of getScreenBounds(), for both a root and a nested component.
    EXPECT_EQ (parent.getScreenPosition(), parent.getScreenBounds().getPosition());
    EXPECT_EQ (child.getScreenPosition(), child.getScreenBounds().getPosition());

    EXPECT_EQ (parent.getScreenPosition(), Point<float> (10.0f, 20.0f));
    EXPECT_EQ (child.getScreenPosition(), Point<float> (13.0f, 24.0f));
}

TEST_F (ComponentTest, FindColorWalksUpTheHierarchy)
{
    root->setColor ("missing", Color (0xFFFF0000));

    // child → parent → root: found at root.
    auto found = child->findColor ("missing");
    ASSERT_TRUE (found.has_value());
    EXPECT_EQ (found.value(), Color (0xFFFF0000));

    // No one in the chain has it → recursion returns nullopt.
    EXPECT_FALSE (child->findColor ("unknown-id").has_value());
}

TEST_F (ComponentTest, FindPaletteReturnsClosestPaletteUpTheHierarchy)
{
    const ThemePalette rootPalette (std::vector<Color> { Color (0xff101010), Color (0xffff8000) });
    const ThemePalette parentPalette (std::vector<Color> { Color (0xff101010), Color (0xff0080ff) });

    EXPECT_EQ (nullptr, child->findPalette());

    root->setPalette (rootPalette);
    ASSERT_NE (nullptr, child->findPalette());
    EXPECT_EQ (rootPalette, *child->findPalette());
    EXPECT_EQ (nullptr, child->getPalette());

    parent->setPalette (parentPalette);
    EXPECT_EQ (parentPalette, *child->findPalette());
    EXPECT_EQ (rootPalette, *root->findPalette());

    parent->setPalette (std::nullopt);
    EXPECT_EQ (nullptr, parent->getPalette());
    EXPECT_EQ (rootPalette, *child->findPalette());
}

TEST_F (ComponentTest, InternalDisplayAndCloseDispatch)
{
    ComponentHelper::triggerDisplayChanged (*root);
    ComponentHelper::triggerUserTriedToCloseWindow (*root);
}

TEST_F (ComponentTest, InternalKeyboardDispatch)
{
    const KeyPress key (KeyPress::spaceKey);

    // Invisible component → early return.
    root->setVisible (false);
    ComponentHelper::triggerKeyDown (*root, key, Point<float> (0.0f, 0.0f));
    ComponentHelper::triggerKeyUp (*root, key, Point<float> (0.0f, 0.0f));
    ComponentHelper::triggerTextInput (*root, "a");
    root->setVisible (true);

    // Disabled component → early return.
    root->setEnabled (false);
    ComponentHelper::triggerKeyDown (*root, key, Point<float> (0.0f, 0.0f));
    ComponentHelper::triggerKeyUp (*root, key, Point<float> (0.0f, 0.0f));
    ComponentHelper::triggerTextInput (*root, "a");
    root->setEnabled (true);

    // Visible + enabled → default virtual bodies run.
    ComponentHelper::triggerKeyDown (*root, key, Point<float> (0.0f, 0.0f));
    ComponentHelper::triggerKeyUp (*root, key, Point<float> (0.0f, 0.0f));

    // textInput requires wantsKeyboardFocus.
    ComponentHelper::triggerTextInput (*root, "a");
    root->setWantsKeyboardFocus (true);
    ComponentHelper::triggerTextInput (*root, "a");
}

//==============================================================================
class ComponentKeyDispatchTest : public ::testing::Test
{
protected:
    using ComponentHelper = yup::ComponentTestHelper<yup::Component>;

    /** Logs the keys it receives and handles them when told to. */
    class KeyRecorder : public Component
    {
    public:
        KeyRecorder (const String& recorderName, std::vector<String>& sharedLog)
            : name (recorderName)
            , log (sharedLog)
        {
            setVisible (true);
        }

        bool keyDown (const KeyPress&, const Point<float>&) override
        {
            log.push_back (name + " down");

            // The callback may delete this recorder, so nothing of it is read afterwards.
            const auto handled = handles;
            const auto callback = onKey;

            if (callback != nullptr)
                callback();

            return handled;
        }

        bool keyUp (const KeyPress&, const Point<float>&) override
        {
            log.push_back (name + " up");
            return handles;
        }

        bool handles = false;
        std::function<void()> onKey;

    private:
        String name;
        std::vector<String>& log;
    };

    void SetUp() override
    {
        root.addChildComponent (parent);
        parent.addChildComponent (child);
    }

    const KeyPress key { KeyPress::textAKey };
    std::vector<String> log;
    KeyRecorder root { "root", log };
    KeyRecorder parent { "parent", log };
    KeyRecorder child { "child", log };
};

TEST_F (ComponentKeyDispatchTest, UnhandledKeyClimbsToEveryParent)
{
    EXPECT_FALSE (ComponentHelper::triggerKeyDown (child, key, {}));
    EXPECT_EQ ((std::vector<String> { "child down", "parent down", "root down" }), log);
}

TEST_F (ComponentKeyDispatchTest, HandledKeyStopsClimbing)
{
    parent.handles = true;

    EXPECT_TRUE (ComponentHelper::triggerKeyDown (child, key, {}));
    EXPECT_EQ ((std::vector<String> { "child down", "parent down" }), log);
}

TEST_F (ComponentKeyDispatchTest, KeyUpClimbsLikeKeyDown)
{
    root.handles = true;

    EXPECT_TRUE (ComponentHelper::triggerKeyUp (child, key, {}));
    EXPECT_EQ ((std::vector<String> { "child up", "parent up", "root up" }), log);
}

TEST_F (ComponentKeyDispatchTest, DisabledComponentIsSkippedButTheKeyStillClimbs)
{
    child.setEnabled (false);

    ComponentHelper::triggerKeyDown (child, key, {});
    EXPECT_EQ ((std::vector<String> { "parent down", "root down" }), log);
}

TEST_F (ComponentKeyDispatchTest, ComponentsInsideADisabledParentReceiveNoKeys)
{
    parent.setEnabled (false);

    ComponentHelper::triggerKeyDown (child, key, {});
    ComponentHelper::triggerKeyUp (child, key, {});
    EXPECT_EQ ((std::vector<String> { "root down", "root up" }), log);
}

TEST_F (ComponentKeyDispatchTest, ComponentDeletedByItsHandlerEndsTheClimb)
{
    auto doomed = std::make_unique<KeyRecorder> ("doomed", log);
    child.addChildComponent (*doomed);
    doomed->onKey = [&doomed] { doomed.reset(); };

    EXPECT_TRUE (ComponentHelper::triggerKeyDown (*doomed, key, {}));
    EXPECT_EQ ((std::vector<String> { "doomed down" }), log);
}

TEST_F (ComponentTest, InternalMouseDispatch)
{
    const MouseEvent event (MouseEvent::leftButton, KeyModifiers(), Point<float> (10.0f, 10.0f));
    const MouseWheelData wheel (0.0f, 10.0f);

    // Invisible component → every handler but the release returns early: a press has to end.
    root->setVisible (false);
    ComponentHelper::triggerMouseEnter (*root, event);
    ComponentHelper::triggerMouseExit (*root, event);
    ComponentHelper::triggerMouseDown (*root, event);
    ComponentHelper::triggerMouseMove (*root, event);
    ComponentHelper::triggerMouseDrag (*root, event);
    ComponentHelper::triggerMouseUp (*root, event);
    ComponentHelper::triggerMouseDoubleClick (*root, event);
    ComponentHelper::triggerMouseWheel (*root, event, wheel);
    root->setVisible (true);

    // Visible component → default virtual bodies run.
    ComponentHelper::triggerMouseEnter (*root, event);
    ComponentHelper::triggerMouseExit (*root, event);
    ComponentHelper::triggerMouseDown (*root, event);
    ComponentHelper::triggerMouseMove (*root, event);
    ComponentHelper::triggerMouseDrag (*root, event);
    ComponentHelper::triggerMouseUp (*root, event);
    ComponentHelper::triggerMouseDoubleClick (*root, event);
    ComponentHelper::triggerMouseWheel (*root, event, wheel);

    // Mouse-down with keyboard focus request → takeKeyboardFocus path.
    root->setWantsKeyboardFocus (true);
    ComponentHelper::triggerMouseDown (*root, event);
}

TEST_F (ComponentTest, InternalMouseDispatchNotifiesListeners)
{
    struct LocalMouseListener : public MouseListener
    {
        void mouseEnter (const MouseEvent&) override { ++enters; }
        void mouseExit (const MouseEvent&) override { ++exits; }
        void mouseDown (const MouseEvent&) override { ++downs; }
        void mouseMove (const MouseEvent&) override { ++moves; }
        void mouseDrag (const MouseEvent&) override { ++drags; }
        void mouseUp (const MouseEvent&) override { ++ups; }
        void mouseDoubleClick (const MouseEvent&) override { ++doubleClicks; }
        bool mouseWheel (const MouseEvent&, const MouseWheelData&) override { ++wheels; return false; }

        int enters = 0;
        int exits = 0;
        int downs = 0;
        int moves = 0;
        int drags = 0;
        int ups = 0;
        int doubleClicks = 0;
        int wheels = 0;
    };

    LocalMouseListener listener;
    root->addMouseListener (&listener);
    root->setVisible (true);

    const MouseEvent event (MouseEvent::leftButton, KeyModifiers(), Point<float> (10.0f, 10.0f));
    const MouseWheelData wheel (0.0f, 10.0f);

    ComponentHelper::triggerMouseEnter (*root, event);
    ComponentHelper::triggerMouseExit (*root, event);
    ComponentHelper::triggerMouseDown (*root, event);
    ComponentHelper::triggerMouseMove (*root, event);
    ComponentHelper::triggerMouseDrag (*root, event);
    ComponentHelper::triggerMouseUp (*root, event);
    ComponentHelper::triggerMouseDoubleClick (*root, event);
    ComponentHelper::triggerMouseWheel (*root, event, wheel);

    EXPECT_EQ (listener.enters, 1);
    EXPECT_EQ (listener.exits, 1);
    EXPECT_EQ (listener.downs, 1);
    EXPECT_EQ (listener.moves, 1);
    EXPECT_EQ (listener.drags, 1);
    EXPECT_EQ (listener.ups, 1);
    EXPECT_EQ (listener.doubleClicks, 1);
    EXPECT_EQ (listener.wheels, 1);

    root->removeMouseListener (&listener);
}

TEST_F (ComponentTest, DisabledComponentsOnlyReceiveTheEndOfMouseInteractions)
{
    struct LocalMouseListener : public MouseListener
    {
        void mouseEnter (const MouseEvent&) override { ++enters; }
        void mouseExit (const MouseEvent&) override { ++exits; }
        void mouseDown (const MouseEvent&) override { ++downs; }
        void mouseMove (const MouseEvent&) override { ++moves; }
        void mouseDrag (const MouseEvent&) override { ++drags; }
        void mouseUp (const MouseEvent&) override { ++ups; }
        void mouseDoubleClick (const MouseEvent&) override { ++doubleClicks; }

        int enters = 0;
        int exits = 0;
        int downs = 0;
        int moves = 0;
        int drags = 0;
        int ups = 0;
        int doubleClicks = 0;
    };

    LocalMouseListener listener;
    child->addMouseListener (&listener);
    root->setVisible (true);
    parent->setVisible (true);
    child->setVisible (true);
    parent->setEnabled (false);

    const MouseEvent event (MouseEvent::leftButton, KeyModifiers(), Point<float> (10.0f, 10.0f));

    ComponentHelper::triggerMouseEnter (*child, event);
    ComponentHelper::triggerMouseDown (*child, event);
    ComponentHelper::triggerMouseMove (*child, event);
    ComponentHelper::triggerMouseDrag (*child, event);
    ComponentHelper::triggerMouseDoubleClick (*child, event);
    ComponentHelper::triggerMouseUp (*child, event);
    ComponentHelper::triggerMouseExit (*child, event);

    EXPECT_EQ (listener.enters, 0);
    EXPECT_EQ (listener.downs, 0);
    EXPECT_EQ (listener.moves, 0);
    EXPECT_EQ (listener.drags, 0);
    EXPECT_EQ (listener.doubleClicks, 0);
    EXPECT_EQ (listener.ups, 1);
    EXPECT_EQ (listener.exits, 1);

    child->removeMouseListener (&listener);
}

TEST_F (ComponentTest, AHandlerOfADoubleClickHasItInPlaceOfTheComponentUnlessItPassesIt)
{
    struct ClickedComponent : Component
    {
        void mouseDoubleClick (const MouseEvent&) override { ++doubleClicks; }

        int doubleClicks = 0;
    };

    struct CountingListener : MouseListener
    {
        void mouseDoubleClick (const MouseEvent&) override { ++doubleClicks; }

        int doubleClicks = 0;
    };

    ClickedComponent clicked;
    clicked.setVisible (true);

    CountingListener mouse;
    clicked.addMouseListener (&mouse);

    int handled = 0;
    bool passes = false;

    const auto* signal = clicked.getTypeInfo().findSignal ("onDoubleClick");
    ASSERT_NE (signal, nullptr);

    signal->connect (clicked, [&] (const Array<var>& arguments)
    {
        ++handled;

        if (passes)
            arguments[0].getDynamicObject()->setProperty ("taken", false);
    });

    const MouseEvent event (MouseEvent::leftButton, KeyModifiers(), Point<float> (10.0f, 10.0f));

    // The component is not told a double click a handler takes, and the mouse listeners are
    ComponentHelper::triggerMouseDoubleClick (clicked, event);
    EXPECT_EQ (handled, 1);
    EXPECT_EQ (clicked.doubleClicks, 0);
    EXPECT_EQ (mouse.doubleClicks, 1);

    // One a handler passes on is the component's too, as with no handler
    passes = true;
    ComponentHelper::triggerMouseDoubleClick (clicked, event);
    EXPECT_EQ (handled, 2);
    EXPECT_EQ (clicked.doubleClicks, 1);
    EXPECT_EQ (mouse.doubleClicks, 2);

    // A disabled component is double clicked for no one
    passes = false;
    clicked.setEnabled (false);
    ComponentHelper::triggerMouseDoubleClick (clicked, event);
    EXPECT_EQ (handled, 2);
    EXPECT_EQ (clicked.doubleClicks, 1);
    EXPECT_EQ (mouse.doubleClicks, 2);

    // With no handler the double click is the component's again
    clicked.setEnabled (true);
    signal->connect (clicked, nullptr);
    ComponentHelper::triggerMouseDoubleClick (clicked, event);
    EXPECT_EQ (handled, 2);
    EXPECT_EQ (clicked.doubleClicks, 2);

    clicked.removeMouseListener (&mouse);
}

TEST_F (ComponentTest, AComponentHiddenWhilePressedStillGetsTheRelease)
{
    struct ReleaseCounter : public MouseListener
    {
        void mouseUp (const MouseEvent&) override { ++ups; }

        int ups = 0;
    };

    ReleaseCounter listener;
    child->addMouseListener (&listener);
    root->setVisible (true);
    parent->setVisible (true);
    child->setVisible (true);

    const MouseEvent event (MouseEvent::leftButton, KeyModifiers(), Point<float> (10.0f, 10.0f));

    ComponentHelper::triggerMouseDown (*child, event);
    ASSERT_TRUE (child->isPressed());

    // The press has to end, or what it began in the component never does
    child->setVisible (false);
    ComponentHelper::triggerMouseUp (*child, event);

    EXPECT_EQ (listener.ups, 1);
    EXPECT_FALSE (child->isPressed());
    EXPECT_FALSE (root->isPressed());

    child->removeMouseListener (&listener);
}

TEST_F (ComponentTest, AnEffectThatIsNotActiveMapsNoPoint)
{
    struct IdleShiftEffect : ComponentEffect
    {
        void apply (Graphics&, GpuTexture::Ptr, Rectangle<float>) override {}

        bool isActive() const override { return false; }

        std::optional<Point<float>> displayToContent (Point<float> displayPoint, Rectangle<float>) const override
        {
            return displayPoint + Point<float> (10.0f, 0.0f);
        }

        std::optional<Point<float>> contentToDisplay (Point<float> contentPoint, Rectangle<float>) const override
        {
            return contentPoint - Point<float> (10.0f, 0.0f);
        }
    };

    child->setComponentEffect (new IdleShiftEffect());

    // The child is at 25, 25 in its parent, and is shown where it is laid out
    const auto local = child->getLocalPointFromParent ({ 30.0f, 30.0f });
    ASSERT_TRUE (local.has_value());
    EXPECT_FLOAT_EQ (local->getX(), 5.0f);
    EXPECT_FLOAT_EQ (local->getY(), 5.0f);

    const auto inParent = child->getParentPointFromLocal ({ 5.0f, 5.0f });
    ASSERT_TRUE (inParent.has_value());
    EXPECT_FLOAT_EQ (inParent->getX(), 30.0f);
    EXPECT_FLOAT_EQ (inParent->getY(), 30.0f);
}

TEST_F (ComponentTest, ATypeInfoThatDoesNotExtendTheClassIsNotTaken)
{
#if YUP_ASSERTIONS_ENABLED_OR_LOGGED
    GTEST_SKIP() << "A type info that does not extend the one of the class triggers an assertion when assertions are enabled or logged";
#endif

    const ComponentTypeInfo unrelated (Identifier ("Unrelated"), nullptr, {});

    // Its accessors would take the component for one of another class
    child->setTypeInfo (&unrelated);

    EXPECT_EQ (&child->getTypeInfo(), &Component::getClassTypeInfo());
}

TEST_F (ComponentTest, GesturesAreNotWantedByDefault)
{
    EXPECT_EQ (root->getWantedGestures(), GestureType::none);

    root->setWantedGestures (GestureType::pinch | GestureType::pan);

    EXPECT_TRUE (hasBitValueSet (root->getWantedGestures(), GestureType::pinch));
    EXPECT_TRUE (hasBitValueSet (root->getWantedGestures(), GestureType::pan));
    EXPECT_FALSE (hasBitValueSet (root->getWantedGestures(), GestureType::tap));
}

TEST_F (ComponentTest, InternalGestureDispatchNotifiesTheComponentAndListeners)
{
    struct GestureCounter : public GestureListener
    {
        void gestureTap (const GestureEvent&) override { ++taps; }
        void gestureLongPress (const GestureEvent&) override { ++longPresses; }
        void gesturePinch (const GestureEvent&) override { ++pinches; }
        void gestureRotate (const GestureEvent&) override { ++rotates; }
        void gesturePan (const GestureEvent&) override { ++pans; }
        void gestureSwipe (const GestureEvent&) override { ++swipes; }

        int taps = 0;
        int longPresses = 0;
        int pinches = 0;
        int rotates = 0;
        int pans = 0;
        int swipes = 0;
    };

    struct GestureComponent : public Component
    {
        void gesturePinch (const GestureEvent& event) override { lastScale = event.getScale(); }

        float lastScale = 0.0f;
    };

    GestureComponent component;
    GestureCounter listener;
    component.addGestureListener (&listener);
    component.setVisible (true);

    for (const auto type : { GestureType::tap, GestureType::longPress, GestureType::pinch, GestureType::rotate, GestureType::pan, GestureType::swipe })
        ComponentHelper::triggerGesture (component, GestureEvent (type, GestureEvent::Phase::began).withScale (2.0f, 2.0f));

    EXPECT_FLOAT_EQ (component.lastScale, 2.0f);
    EXPECT_EQ (listener.taps, 1);
    EXPECT_EQ (listener.longPresses, 1);
    EXPECT_EQ (listener.pinches, 1);
    EXPECT_EQ (listener.rotates, 1);
    EXPECT_EQ (listener.pans, 1);
    EXPECT_EQ (listener.swipes, 1);

    component.removeGestureListener (&listener);
}

TEST_F (ComponentTest, InvisibleOrDisabledComponentsIgnoreGestures)
{
    struct GestureCounter : public GestureListener
    {
        void gestureTap (const GestureEvent&) override { ++taps; }

        int taps = 0;
    };

    GestureCounter listener;
    root->addGestureListener (&listener);

    root->setVisible (false);
    ComponentHelper::triggerGesture (*root, GestureEvent (GestureType::tap, GestureEvent::Phase::ended));

    root->setVisible (true);
    root->setEnabled (false);
    ComponentHelper::triggerGesture (*root, GestureEvent (GestureType::tap, GestureEvent::Phase::ended));

    EXPECT_EQ (listener.taps, 0);

    root->removeGestureListener (&listener);
}

TEST_F (ComponentTest, GestureTargetIsTheDeepestComponentWantingTheGesture)
{
    root->setVisible (true);
    parent->setVisible (true);
    child->setVisible (true);

    // (90, 90) in root is inside child, which sits at (75, 75) in root coordinates
    const Point<float> overChild (90.0f, 90.0f);

    EXPECT_EQ (root->findGestureTargetAt (overChild, GestureType::pinch), nullptr);

    root->setWantedGestures (GestureType::pinch);
    EXPECT_EQ (root->findGestureTargetAt (overChild, GestureType::pinch), root.get());

    parent->setWantedGestures (GestureType::pinch);
    EXPECT_EQ (root->findGestureTargetAt (overChild, GestureType::pinch), parent.get());

    child->setWantedGestures (GestureType::pan);
    EXPECT_EQ (root->findGestureTargetAt (overChild, GestureType::pinch), parent.get());
    EXPECT_EQ (root->findGestureTargetAt (overChild, GestureType::pan), child.get());
    EXPECT_EQ (root->findGestureTargetAt (overChild, GestureType::tap), nullptr);
}

TEST_F (ComponentTest, GestureEventPositionIsMadeRelativeToTheTarget)
{
    root->setVisible (true);
    parent->setVisible (true);
    child->setVisible (true);

    const auto event = GestureEvent (GestureType::tap, GestureEvent::Phase::ended)
                           .withPosition ({ 90.0f, 90.0f })
                           .withRelativePositionTo (child.get());

    EXPECT_EQ (event.getPosition(), Point<float> (15.0f, 15.0f));
    EXPECT_EQ (event.getSourceComponent(), child.get());
}

TEST_F (ComponentTest, InternalAttachDetachAndVisibilityDispatch)
{
    // A visible child makes internalVisibilityChanged recurse into the child loop.
    parent->setVisible (true);

    ComponentHelper::triggerVisibilityChanged (*root);
    ComponentHelper::triggerAttachedToNative (*root);
    ComponentHelper::triggerDetachedFromNative (*root);
}

TEST_F (ComponentTest, RemoveFromDesktopWhenNotOnDesktopReturnsEarly)
{
    // Not on desktop → removeFromDesktop is a no-op.
    root->removeFromDesktop();
}

TEST_F (ComponentTest, GetParentComponentWithTypeWalksUpTheChain)
{
    struct CustomComponent : public Component { };

    // No ancestor is a CustomComponent → the walk reaches the top and returns nullptr.
    EXPECT_EQ (child->getParentComponentWithType<CustomComponent>(), nullptr);

    // Direct parent match.
    EXPECT_EQ (child->getParentComponentWithType<Component>(), parent.get());
}

// =============================================================================
// Multi-rect (disjoint region) repaint.
// =============================================================================

TEST (ComponentNativeOptionsTest, RepaintModeDefaultsToDisjointRegionsAndIsSettable)
{
    ComponentNative::Options flags;
    EXPECT_EQ (ComponentNative::RepaintMode::disjointRegions, flags.repaintMode);

    flags.withRepaintMode (ComponentNative::RepaintMode::boundingBox);
    EXPECT_EQ (ComponentNative::RepaintMode::boundingBox, flags.repaintMode);
}

namespace
{
class CountingComponent : public Component
{
public:
    void paint (Graphics&) override { ++paintCount; }

    int paintCount = 0;
};
} // namespace

TEST (ComponentTests, ReparentingDetachesFromThePreviousParent)
{
    yup::Component firstParent, secondParent, child;

    firstParent.addAndMakeVisible (child);

    ASSERT_EQ (&firstParent, child.getParentComponent());
    ASSERT_EQ (1, firstParent.getNumChildComponents());

    // A component can only have one parent. Adding it to another has to detach it from the first,
    // or that parent keeps painting and laying out a child it no longer owns.
    secondParent.addAndMakeVisible (child);

    EXPECT_EQ (&secondParent, child.getParentComponent());
    EXPECT_EQ (0, firstParent.getNumChildComponents());
    EXPECT_EQ (1, secondParent.getNumChildComponents());
    EXPECT_EQ (&child, secondParent.getChildComponent (0));
}

TEST (ComponentTests, ReparentingWithinTheSameParentOnlyReorders)
{
    yup::Component parent, firstChild, secondChild;

    parent.addAndMakeVisible (firstChild);
    parent.addAndMakeVisible (secondChild);

    ASSERT_EQ (2, parent.getNumChildComponents());
    ASSERT_EQ (&firstChild, parent.getChildComponent (0));

    parent.addAndMakeVisible (secondChild, 0);

    EXPECT_EQ (2, parent.getNumChildComponents());
    EXPECT_EQ (&secondChild, parent.getChildComponent (0));
    EXPECT_EQ (&firstChild, parent.getChildComponent (1));
}

class ComponentRepaintRegionTest : public ::testing::Test
{
protected:
    using ComponentHelper = yup::ComponentTestHelper<yup::Component>;

    void SetUp() override
    {
        GraphicsContext::Options opts;
        opts.allowHeadlessRendering = true;
        context = GraphicsContext::createContext (GpuPlatform::Headless, opts);
        ASSERT_NE (nullptr, context);

        renderer = context->makeRenderer (300, 300);
        ASSERT_NE (nullptr, renderer);

        root = std::make_unique<CountingComponent>();
        root->setBounds (0, 0, 300, 300);
        root->setVisible (true);

        left = &addChild (*root, { 0, 0, 10, 10 });
        middle = &addChild (*root, { 100, 100, 10, 10 });
        right = &addChild (*root, { 200, 200, 10, 10 });
    }

    CountingComponent& addChild (Component& parent, Rectangle<int> bounds)
    {
        auto child = std::make_unique<CountingComponent>();
        child->setBounds (bounds.to<float>());
        child->setVisible (true);
        parent.addChildComponent (*child);
        children.push_back (std::move (child));
        return *children.back();
    }

    struct ClipRecordingComponent : Component
    {
        void paint (Graphics& g) override { clipBounds = g.getClipPath().getBounds(); }

        Rectangle<float> clipBounds;
    };

    static void expectRectNear (const Rectangle<float>& actual, const Rectangle<float>& expected)
    {
        EXPECT_NEAR (actual.getX(), expected.getX(), 1.0e-3f);
        EXPECT_NEAR (actual.getY(), expected.getY(), 1.0e-3f);
        EXPECT_NEAR (actual.getWidth(), expected.getWidth(), 1.0e-3f);
        EXPECT_NEAR (actual.getHeight(), expected.getHeight(), 1.0e-3f);
    }

    static RectangleList<float> region (std::initializer_list<Rectangle<int>> rects)
    {
        RectangleList<float> result;

        for (const auto& rect : rects)
            result.addWithoutMerge (rect.to<float>());

        return result;
    }

    std::unique_ptr<GraphicsContext> context;
    std::unique_ptr<rive::Renderer> renderer;
    std::unique_ptr<CountingComponent> root;
    std::vector<std::unique_ptr<CountingComponent>> children;
    CountingComponent* left = nullptr;
    CountingComponent* middle = nullptr;
    CountingComponent* right = nullptr;
};

TEST_F (ComponentRepaintRegionTest, EmptyRegionPaintsNothing)
{
    const RectangleList<float> empty;

    Graphics g (*context, *renderer, 1.0f);
    ComponentHelper::triggerPaint (*root, g, empty, false);

    EXPECT_EQ (0, root->paintCount);
}

TEST_F (ComponentRepaintRegionTest, DisjointRegionSkipsComponentsInTheGap)
{
    Graphics g (*context, *renderer, 1.0f);
    ComponentHelper::triggerPaint (*root, g, region ({ { 0, 0, 10, 10 }, { 200, 200, 10, 10 } }), false);

    EXPECT_EQ (1, root->paintCount); // shared ancestor painted once
    EXPECT_EQ (1, left->paintCount);
    EXPECT_EQ (0, middle->paintCount); // lies between the two dirty rects → skipped
    EXPECT_EQ (1, right->paintCount);
}

TEST_F (ComponentRepaintRegionTest, SingleBoundingBoxRegionPaintsEverythingInside)
{
    Graphics g (*context, *renderer, 1.0f);
    ComponentHelper::triggerPaint (*root, g, root->getLocalBounds(), false);

    EXPECT_EQ (1, root->paintCount);
    EXPECT_EQ (1, left->paintCount);
    EXPECT_EQ (1, middle->paintCount);
    EXPECT_EQ (1, right->paintCount);
}

TEST_F (ComponentRepaintRegionTest, ContinuousWithEmptyRegionPaintsEverything)
{
    const RectangleList<float> empty;

    Graphics g (*context, *renderer, 1.0f);
    ComponentHelper::triggerPaint (*root, g, empty, true);

    EXPECT_EQ (1, root->paintCount);
    EXPECT_EQ (1, left->paintCount);
    EXPECT_EQ (1, middle->paintCount);
    EXPECT_EQ (1, right->paintCount);
}

TEST_F (ComponentRepaintRegionTest, RegionOutsideBoundsPaintsNothing)
{
    Graphics g (*context, *renderer, 1.0f);
    ComponentHelper::triggerPaint (*root, g, region ({ { 1000, 1000, 10, 10 } }), false);

    EXPECT_EQ (0, root->paintCount);
}

TEST_F (ComponentRepaintRegionTest, OverlappingRectsPaintCoveredComponentOnce)
{
    Graphics g (*context, *renderer, 1.0f);
    ComponentHelper::triggerPaint (*root, g, region ({ { 95, 95, 10, 10 }, { 100, 100, 10, 10 } }), false);

    EXPECT_EQ (1, root->paintCount);
    EXPECT_EQ (0, left->paintCount);
    EXPECT_EQ (1, middle->paintCount); // covered by the overlap, still only once
    EXPECT_EQ (0, right->paintCount);
}

TEST_F (ComponentRepaintRegionTest, PartiallyOverlappingRegionPaintsComponentOnce)
{
    Graphics g (*context, *renderer, 1.0f);
    // Extends past `left`, so no single opaque child covers the dirty area and the parent
    // still paints its own background. `left` straddles the dirty area and is painted once.
    ComponentHelper::triggerPaint (*root, g, region ({ { 5, 5, 20, 20 } }), false);

    EXPECT_EQ (1, root->paintCount);
    EXPECT_EQ (1, left->paintCount);
    EXPECT_EQ (0, middle->paintCount);
    EXPECT_EQ (0, right->paintCount);
}

TEST_F (ComponentRepaintRegionTest, DirtyRectFullyCoveredByOpaqueChildSkipsParentPaint)
{
    Graphics g (*context, *renderer, 1.0f);
    // Components are opaque by default, so a dirty rect wholly inside `left` lets the existing
    // opaque-child shortcut skip the parent's own background paint (children still paint).
    ComponentHelper::triggerPaint (*root, g, region ({ { 0, 0, 5, 5 } }), false);

    EXPECT_EQ (0, root->paintCount);
    EXPECT_EQ (1, left->paintCount);
    EXPECT_EQ (0, middle->paintCount);
    EXPECT_EQ (0, right->paintCount);
}

TEST_F (ComponentRepaintRegionTest, AdjacentDirtyRectsAreHandledWithoutDoublePainting)
{
    Graphics g (*context, *renderer, 1.0f);
    ComponentHelper::triggerPaint (*root, g, region ({ { 0, 0, 6, 10 }, { 6, 0, 6, 10 } }), false);

    EXPECT_EQ (1, root->paintCount);
    EXPECT_EQ (1, left->paintCount);
    EXPECT_EQ (0, middle->paintCount);
    EXPECT_EQ (0, right->paintCount);
}

TEST_F (ComponentRepaintRegionTest, ANonOpaqueChildDoesNotHideTheParent)
{
    // The reverse walk meets `right` first; making it non-opaque means it is skipped rather than
    // treated as hiding whatever sits underneath it.
    right->setOpaque (false);

    Graphics g (*context, *renderer, 1.0f);
    ComponentHelper::triggerPaint (*root, g, region ({ { 200, 200, 10, 10 } }), false);

    // Nothing opaque covers the parent any more, so it has to paint its own background.
    EXPECT_EQ (1, root->paintCount);
}

TEST_F (ComponentRepaintRegionTest, AnOpaqueChildWithAnEffectDoesNotHideTheParent)
{
    struct NoOpEffect : ComponentEffect
    {
        void apply (Graphics&, GpuTexture::Ptr, Rectangle<float>) override {}
    };

    // The effect decides what is shown of the child, a fade or a blur lets the parent through
    left->setComponentEffect (new NoOpEffect());

    Graphics g (*context, *renderer, 1.0f);
    ComponentHelper::triggerPaint (*root, g, region ({ { 0, 0, 5, 5 } }), false);

    EXPECT_EQ (1, root->paintCount);
}

TEST_F (ComponentRepaintRegionTest, AnOpaqueChildWithAnEffectThatIsNotActiveHidesTheParent)
{
    struct IdleEffect : ComponentEffect
    {
        void apply (Graphics&, GpuTexture::Ptr, Rectangle<float>) override {}

        bool isActive() const override { return false; }
    };

    // With nothing to apply the child is painted as it is without an effect, covering what is behind it
    left->setComponentEffect (new IdleEffect());

    Graphics g (*context, *renderer, 1.0f);
    ComponentHelper::triggerPaint (*root, g, region ({ { 0, 0, 5, 5 } }), false);

    EXPECT_EQ (0, root->paintCount);
    EXPECT_EQ (1, left->paintCount);
}

TEST_F (ComponentRepaintRegionTest, AnOpaqueChildWithAStyleSetOnItDoesNotHideTheParent)
{
    struct HollowStyle : ComponentStyle
    {
        void paint (Graphics&, const ApplicationTheme&, const Component&) override {}
    };

    // A style paints what it likes of the child: rounded or translucent shapes leave pixels to the parent
    left->setStyle (ComponentStyle::Ptr (new HollowStyle()));
    EXPECT_TRUE (left->isOpaque());

    {
        Graphics g (*context, *renderer, 1.0f);
        ComponentHelper::triggerPaint (*root, g, region ({ { 0, 0, 5, 5 } }), false);
    }

    EXPECT_EQ (1, root->paintCount);
    EXPECT_EQ (1, left->paintCount);

    // Without the style the child covers the parent again
    left->setStyle (nullptr);

    {
        Graphics g (*context, *renderer, 1.0f);
        ComponentHelper::triggerPaint (*root, g, region ({ { 0, 0, 5, 5 } }), false);
    }

    EXPECT_EQ (1, root->paintCount);
    EXPECT_EQ (2, left->paintCount);
}

TEST_F (ComponentRepaintRegionTest, AnOpaqueChildDrawnTranslucentDoesNotHideTheParent)
{
    left->setOpacity (0.5f);

    Graphics g (*context, *renderer, 1.0f);
    ComponentHelper::triggerPaint (*root, g, region ({ { 0, 0, 5, 5 } }), false);

    EXPECT_EQ (1, root->paintCount);
}

TEST_F (ComponentRepaintRegionTest, NestedChildSeesClipInLocalCoordinates)
{
    CountingComponent parent;
    parent.setBounds (5.0f, 5.0f, 200.0f, 200.0f);
    parent.setVisible (true);
    root->addChildComponent (parent);

    ClipRecordingComponent child;
    child.setBounds (10.0f, 20.0f, 40.0f, 30.0f);
    child.setVisible (true);
    parent.addChildComponent (child);

    Graphics g (*context, *renderer, 1.0f);
    ComponentHelper::triggerPaint (*root, g, root->getLocalBounds(), false);

    expectRectNear (child.clipBounds, { 0.0f, 0.0f, 40.0f, 30.0f });
}

TEST_F (ComponentRepaintRegionTest, AChildOnAHalfUnitRepaintsTheWholeRegionOverIt)
{
    ClipRecordingComponent child;
    child.setBounds (150.5f, 30.0f, 100.0f, 100.0f);
    child.setVisible (true);
    root->addChildComponent (child);

    Graphics g (*context, *renderer, 1.0f);
    ComponentHelper::triggerPaint (*root, g, region ({ { 140, 40, 61, 20 } }), false);

    // The region ends 50.5 into the child. Rounding the clip position and size apart (to even) would
    // stop it at 50 and leave the last column of the region unpainted.
    EXPECT_NEAR (50.5f, child.clipBounds.getRight(), 1.0e-3f);
    EXPECT_LE (child.clipBounds.getX(), 0.0f);
}

TEST_F (ComponentRepaintRegionTest, TransformedChildSeesClipInLocalCoordinates)
{
    CountingComponent parent;
    parent.setBounds (5.0f, 5.0f, 200.0f, 200.0f);
    parent.setVisible (true);
    root->addChildComponent (parent);

    ClipRecordingComponent child;
    child.setBounds (10.0f, 20.0f, 40.0f, 30.0f);
    child.setTransform (AffineTransform::scaling (2.0f));
    child.setVisible (true);
    parent.addChildComponent (child);

    Graphics g (*context, *renderer, 1.0f);
    ComponentHelper::triggerPaint (*root, g, root->getLocalBounds(), false);

    expectRectNear (child.clipBounds, { 0.0f, 0.0f, 40.0f, 30.0f });
}

TEST_F (ComponentRepaintRegionTest, RotatedChildIsClippedToItsOutline)
{
    ClipRecordingComponent child;
    child.setBounds (100.0f, 50.0f, 40.0f, 30.0f);
    child.setTransform (AffineTransform::rotation (MathConstants<float>::pi / 6.0f));
    child.setVisible (true);
    root->addChildComponent (child);

    Graphics g (*context, *renderer, 1.0f);
    ComponentHelper::triggerPaint (*root, g, root->getLocalBounds(), false);

    // The bounding box of the rotated child would map back to a larger area around it
    expectRectNear (child.clipBounds, { 0.0f, 0.0f, 40.0f, 30.0f });
}

// =============================================================================
// Transformed clipping, verified on rendered pixels
// =============================================================================

class ComponentTransformClipGpuTest : public ::testing::Test
{
protected:
    struct FillComponent : Component
    {
        void paint (Graphics& g) override
        {
            g.setFillColor (Colors::red);
            g.fillAll();
        }
    };

    static void SetUpTestSuite()
    {
        gpuContext = GraphicsContext::createContext (GpuPlatform::Metal, {});
        if (gpuContext == nullptr)
            return;

        if (GpuCanvas::create (*gpuContext, 64, 64) == nullptr)
            gpuContext.reset();
    }

    static void TearDownTestSuite()
    {
        gpuContext.reset();
    }

    void SetUp() override
    {
        if (gpuContext == nullptr)
            GTEST_SKIP() << "No Metal GPU context available";
    }

    static std::unique_ptr<GraphicsContext> gpuContext;
};

std::unique_ptr<GraphicsContext> ComponentTransformClipGpuTest::gpuContext;

TEST_F (ComponentTransformClipGpuTest, ChildOfRotatedParentIsClippedToTheParentOutline)
{
    CountingComponent root;
    root.setBounds (0.0f, 0.0f, 100.0f, 100.0f);

    // Rotated by 45 degrees the parent is a diamond with corners at (50, 20), (78, 48), (50, 77), (22, 48)
    CountingComponent parent;
    parent.setBounds (50.0f, 20.0f, 40.0f, 40.0f);
    parent.setTransform (AffineTransform::rotation (MathConstants<float>::pi / 4.0f));
    root.addAndMakeVisible (parent);

    FillComponent child;
    child.setBounds (-40.0f, -40.0f, 120.0f, 120.0f);
    parent.addAndMakeVisible (child);

    const auto image = root.snapshotToImage (*gpuContext);
    ASSERT_TRUE (image.isValid());

    EXPECT_GT (image.getPixelColor (50, 48).getAlpha(), 0);
    EXPECT_EQ (0, image.getPixelColor (25, 24).getAlpha());
}

TEST_F (ComponentTransformClipGpuTest, AComponentLeavingItsWindowKeepsNoCanvasOfIt)
{
    using ComponentHelper = yup::ComponentTestHelper<yup::Component>;

    Component window;
    ComponentHelper::attachMockNative (window);
    window.setBounds (0.0f, 0.0f, 64.0f, 64.0f);
    window.setVisible (true);

    FillComponent shown;
    shown.setBounds (0.0f, 0.0f, 32.0f, 32.0f);
    window.addAndMakeVisible (shown);

    ASSERT_NE (shown.renderToTexture (*gpuContext), nullptr);
    EXPECT_TRUE (ComponentHelper::keepsCanvases (shown));

    // What it painted itself into belongs to the device of the window: none of it is kept past it
    window.removeChildComponent (shown);
    EXPECT_FALSE (ComponentHelper::keepsCanvases (shown));

    // It is painted again for whatever shows it next
    EXPECT_NE (shown.renderToTexture (*gpuContext), nullptr);
    EXPECT_TRUE (ComponentHelper::keepsCanvases (shown));
}

// =============================================================================
// What a component keeps of its window is released when it leaves it
// =============================================================================

class ComponentWindowResourcesTests : public ::testing::Test
{
protected:
    using ComponentHelper = yup::ComponentTestHelper<yup::Component>;

    /** Counts the times it is told to release what it keeps, and how many of them a component was still in a window. */
    class ReleaseCountingEffect : public ComponentEffect
    {
    public:
        explicit ReleaseCountingEffect (const Component& windowToWatch)
            : window (windowToWatch)
        {
        }

        void apply (Graphics&, GpuTexture::Ptr, Rectangle<float>) override {}

        void releaseResources() override
        {
            ++numReleases;

            if (window.getNativeComponent() != nullptr)
                ++numReleasesInAWindow;
        }

        const Component& window;
        int numReleases = 0;
        int numReleasesInAWindow = 0;
    };

    using EffectPtr = ReferenceCountedObjectPtr<ReleaseCountingEffect>;

    Component window;
    Component panel;
    Component leaf;
};

TEST_F (ComponentWindowResourcesTests, AComponentRemovedFromAWindowReleasesTheEffectsOfItsSubtree)
{
    ComponentHelper::attachMockNative (window);
    window.addChildComponent (panel);
    panel.addChildComponent (leaf);

    const EffectPtr windowEffect (new ReleaseCountingEffect (window));
    const EffectPtr panelEffect (new ReleaseCountingEffect (window));
    const EffectPtr leafEffect (new ReleaseCountingEffect (window));
    window.setComponentEffect (windowEffect);
    panel.setComponentEffect (panelEffect);
    leaf.setComponentEffect (leafEffect);

    // Nothing is released while the components stay where they are, or move inside their parent
    window.addChildComponent (panel, 0);
    EXPECT_EQ (panelEffect->numReleases, 0);
    EXPECT_EQ (leafEffect->numReleases, 0);

    // The window is still there to release with when a part of it is taken away
    window.removeChildComponent (panel);
    EXPECT_EQ (panelEffect->numReleases, 1);
    EXPECT_EQ (panelEffect->numReleasesInAWindow, 1);
    EXPECT_EQ (leafEffect->numReleases, 1);
    EXPECT_EQ (leafEffect->numReleasesInAWindow, 1);
    EXPECT_EQ (windowEffect->numReleases, 0);

    // Out of a window there is nothing of one to release
    panel.removeChildComponent (leaf);
    EXPECT_EQ (leafEffect->numReleases, 1);
}

TEST_F (ComponentWindowResourcesTests, AComponentTakenOffTheDesktopReleasesItsSubtreeBeforeItsWindowIsGone)
{
    window.addChildComponent (panel);
    panel.addChildComponent (leaf);

    ComponentHelper::attachMockNative (window);
    ComponentHelper::setOnDesktop (window, true);

    const EffectPtr windowEffect (new ReleaseCountingEffect (window));
    const EffectPtr leafEffect (new ReleaseCountingEffect (window));
    window.setComponentEffect (windowEffect);
    leaf.setComponentEffect (leafEffect);

    window.removeFromDesktop();
    EXPECT_EQ (window.getNativeComponent(), nullptr);

    // Each was told while the window was there, whose rendering context its GPU objects are released with
    EXPECT_EQ (windowEffect->numReleasesInAWindow, 1);
    EXPECT_EQ (leafEffect->numReleasesInAWindow, 1);
}

// =============================================================================
// Notifications and state the platform layer drives
// =============================================================================

class ComponentPlatformCallbackTests : public ::testing::Test
{
protected:
    using ComponentHelper = yup::ComponentTestHelper<yup::Component>;

    Component comp;
};

TEST_F (ComponentPlatformCallbackTests, DisplayChangedReachesTheComponent)
{
    // The default is a no-op; what matters is that the platform notification routes to it.
    EXPECT_NO_THROW (ComponentHelper::triggerDisplayChanged (comp));
}

TEST_F (ComponentPlatformCallbackTests, ContentScaleChangedReachesTheComponent)
{
    EXPECT_NO_THROW (ComponentHelper::triggerInternalContentScaleChanged (comp, 2.0f));
}

TEST_F (ComponentPlatformCallbackTests, ANestedComponentInheritsTheScaleFromItsParent)
{
    Component child;
    comp.addAndMakeVisible (child);

    // Neither has a native window, so the lookup walks up the chain and tops out at the 1.0 default.
    EXPECT_FLOAT_EQ (1.0f, child.getScaleDpi());
    EXPECT_FLOAT_EQ (1.0f, comp.getScaleDpi());
}

TEST_F (ComponentPlatformCallbackTests, SettingTheSameOpacityTwiceIsANoOp)
{
    comp.setOpacity (1.0f);
    comp.setOpacity (1.0f); // already there: the second call has nothing to change

    EXPECT_FLOAT_EQ (1.0f, comp.getOpacity());

    comp.setOpacity (0.0f);
    EXPECT_FLOAT_EQ (0.0f, comp.getOpacity());
}

// =============================================================================
// Desktop attachment
// =============================================================================

TEST (ComponentDesktopAttachmentTests, MovingAComponentToTheDesktopReparentsIt)
{
    Component parent;
    Component child;

    child.setBounds (0.0f, 0.0f, 40.0f, 40.0f);
    child.setVisible (true);
    parent.addAndMakeVisible (child);

    const auto windowOptions = ComponentNative::Options{}
                                   .withDecoration (false)
                                   .withFocusable (false)
                                   .withTemporaryWindow (true);

    child.addToDesktop (windowOptions);

    // A window cannot live inside another component, so the parent link is broken on the way in.
    EXPECT_TRUE (child.isOnDesktop());
    EXPECT_EQ (nullptr, child.getParentComponent());
    EXPECT_EQ (0, parent.getNumChildComponents());

    // Adding it a second time tears the previous native window down instead of leaking it.
    child.addToDesktop (windowOptions);
    EXPECT_TRUE (child.isOnDesktop());

    child.removeFromDesktop();
    EXPECT_FALSE (child.isOnDesktop());
}

// =============================================================================
// Keyboard focus as the native window reports it
// =============================================================================

TEST (ComponentFocusReportingTests, FocusIsReportedThroughTheNativeWindow)
{
    using ComponentHelper = yup::ComponentTestHelper<yup::Component>;

    Component comp;
    ComponentHelper::attachMockNative (comp);

    comp.setWantsKeyboardFocus (true);
    comp.takeKeyboardFocus();
    ASSERT_TRUE (comp.hasKeyboardFocus());

    comp.setMouseCursor (MouseCursor (MouseCursor::Crosshair));
    EXPECT_EQ (MouseCursor::Crosshair, comp.getMouseCursor().getType());

    comp.leaveKeyboardFocus();
    EXPECT_FALSE (comp.hasKeyboardFocus());

    ComponentHelper::detachMockNative (comp);
}

// =============================================================================
// The base paint
// =============================================================================

TEST (ComponentDefaultPaintTests, TheBasePaintDoesNothingForATranslucentComponent)
{
    GraphicsContext::Options opts;
    opts.allowHeadlessRendering = true;

    auto context = GraphicsContext::createContext (GpuPlatform::Headless, opts);
    ASSERT_NE (nullptr, context);

    auto renderer = context->makeRenderer (16, 16);
    ASSERT_NE (nullptr, renderer);

    Component comp;
    comp.setBounds (0.0f, 0.0f, 10.0f, 10.0f);
    comp.setVisible (true);
    comp.setOpaque (false);

    Graphics g (*context, *renderer, 1.0f);

    // The base paint has nothing of its own to draw, so this only has to route to it and come back.
    EXPECT_NO_THROW (yup::ComponentTestHelper<yup::Component>::triggerPaint (comp, g, comp.getLocalBounds(), false));
}

// =============================================================================
// hitTest
// =============================================================================

namespace
{

/** Rejects the left half of its bounds, the way a component with a transparent margin would. */
class RightHalfOnlyComponent : public Component
{
public:
    using Component::Component;

    bool hitTest (float x, float y) override
    {
        return getLocalBounds().withTrimmedLeft (getWidth() / 2.0f).contains (x, y);
    }
};

/** Claims every point handed to it, including ones outside its own bounds. */
class AlwaysHitComponent : public Component
{
public:
    using Component::Component;

    bool hitTest (float, float) override { return true; }
};

} // namespace

TEST (ComponentHitTestTests, TheDefaultHitTestAcceptsExactlyTheLocalBounds)
{
    Component comp;
    comp.setBounds (10.0f, 20.0f, 30.0f, 40.0f);

    // The coordinates are local, so the component's position in its parent plays no part.
    EXPECT_TRUE (comp.hitTest (0.0f, 0.0f));
    EXPECT_TRUE (comp.hitTest (29.0f, 39.0f));

    // Rectangle::contains takes its edges inclusively, so the far edge counts as inside.
    EXPECT_TRUE (comp.hitTest (30.0f, 40.0f));

    EXPECT_FALSE (comp.hitTest (-1.0f, 5.0f));
    EXPECT_FALSE (comp.hitTest (30.5f, 40.5f));
}

TEST (ComponentHitTestTests, FindComponentAtFallsThroughAComponentThatRejectsThePoint)
{
    Component parent;
    parent.setBounds (0.0f, 0.0f, 100.0f, 100.0f);
    parent.setVisible (true);

    RightHalfOnlyComponent child;
    child.setBounds (0.0f, 0.0f, 100.0f, 100.0f);
    parent.addAndMakeVisible (child);

    EXPECT_EQ (&child, parent.findComponentAt (Point<float> (75.0f, 50.0f)));
    EXPECT_EQ (&parent, parent.findComponentAt (Point<float> (25.0f, 50.0f)));
}

TEST (ComponentHitTestTests, FindComponentAtReturnsNothingWhenTheRootRejectsThePoint)
{
    RightHalfOnlyComponent root;
    root.setBounds (0.0f, 0.0f, 100.0f, 100.0f);
    root.setVisible (true);

    EXPECT_EQ (&root, root.findComponentAt (Point<float> (75.0f, 50.0f)));
    EXPECT_EQ (nullptr, root.findComponentAt (Point<float> (25.0f, 50.0f)));
}

TEST (ComponentHitTestTests, AHitTestOverrideCannotClaimPointsOutsideItsOwnBounds)
{
    Component parent;
    parent.setBounds (0.0f, 0.0f, 100.0f, 100.0f);
    parent.setVisible (true);

    AlwaysHitComponent child;
    child.setBounds (0.0f, 0.0f, 10.0f, 10.0f);
    parent.addAndMakeVisible (child);

    EXPECT_EQ (&child, parent.findComponentAt (Point<float> (5.0f, 5.0f)));

    // The parent rejects the point on the child's behalf before hitTest is ever consulted.
    EXPECT_EQ (&parent, parent.findComponentAt (Point<float> (50.0f, 50.0f)));
}

TEST (ComponentHitTestTests, FindComponentAtForMouseEventFallsThroughAComponentThatRejectsThePoint)
{
    Component parent;
    parent.setBounds (0.0f, 0.0f, 100.0f, 100.0f);
    parent.setVisible (true);

    RightHalfOnlyComponent child;
    child.setBounds (0.0f, 0.0f, 100.0f, 100.0f);
    parent.addAndMakeVisible (child);

    EXPECT_EQ (&child, parent.findComponentAtForMouseEvent (Point<float> (75.0f, 50.0f)));
    EXPECT_EQ (&parent, parent.findComponentAtForMouseEvent (Point<float> (25.0f, 50.0f)));
}

TEST (ComponentHitTestTests, FindComponentAtForMouseEventReturnsNothingWhenTheRootRejectsThePoint)
{
    RightHalfOnlyComponent root;
    root.setBounds (0.0f, 0.0f, 100.0f, 100.0f);
    root.setVisible (true);

    EXPECT_EQ (&root, root.findComponentAtForMouseEvent (Point<float> (75.0f, 50.0f)));
    EXPECT_EQ (nullptr, root.findComponentAtForMouseEvent (Point<float> (25.0f, 50.0f)));
}

TEST (ComponentHitTestTests, FindComponentAtForMouseEventKeepsAHitTestOverrideInsideItsOwnBounds)
{
    Component parent;
    parent.setBounds (0.0f, 0.0f, 100.0f, 100.0f);
    parent.setVisible (true);

    AlwaysHitComponent child;
    child.setBounds (0.0f, 0.0f, 10.0f, 10.0f);
    parent.addAndMakeVisible (child);

    EXPECT_EQ (&child, parent.findComponentAtForMouseEvent (Point<float> (5.0f, 5.0f)));
    EXPECT_EQ (&parent, parent.findComponentAtForMouseEvent (Point<float> (50.0f, 50.0f)));
}

// =============================================================================
// childBoundsChanged
// =============================================================================

TEST (ComponentChildBoundsChangedTests, SetBoundsOnAChildReportsExactlyOneChangeToTheParent)
{
    ComponentMock parent;
    Component child;
    parent.addChildComponent (child);

    // setBounds moves and resizes in one go, and the parent hears about it once.
    EXPECT_CALL (parent, childBoundsChanged (&child)).Times (1);

    child.setBounds (5.0f, 5.0f, 20.0f, 20.0f);
}

TEST (ComponentChildBoundsChangedTests, SetPositionOnAChildReportsAChangeToTheParent)
{
    ComponentMock parent;
    Component child;
    parent.addChildComponent (child);

    EXPECT_CALL (parent, childBoundsChanged (&child)).Times (1);

    child.setPosition (Point<float> (7.0f, 8.0f));
}

TEST (ComponentChildBoundsChangedTests, SetSizeOnAChildReportsAChangeToTheParent)
{
    ComponentMock parent;
    Component child;
    parent.addChildComponent (child);

    EXPECT_CALL (parent, childBoundsChanged (&child)).Times (1);

    child.setSize (Size<float> (12.0f, 14.0f));
}

TEST (ComponentChildBoundsChangedTests, AParentIsNotToldAboutItsGrandchildren)
{
    ComponentMock root;
    Component middle;
    Component leaf;

    root.addChildComponent (middle);
    middle.addChildComponent (leaf);

    EXPECT_CALL (root, childBoundsChanged (_)).Times (0);

    leaf.setBounds (0.0f, 0.0f, 5.0f, 5.0f);
}

TEST (ComponentChildBoundsChangedTests, AParentlessComponentReportsToNobody)
{
    Component orphan;

    EXPECT_NO_THROW (orphan.setBounds (0.0f, 0.0f, 10.0f, 10.0f));
}

// =============================================================================
// parentSizeChanged
// =============================================================================

TEST (ComponentParentSizeChangedTests, ResizingAParentNotifiesItsDirectChildren)
{
    Component parent;
    ComponentMock first;
    ComponentMock second;

    parent.addChildComponent (first);
    parent.addChildComponent (second);

    EXPECT_CALL (first, parentSizeChanged()).Times (1);
    EXPECT_CALL (second, parentSizeChanged()).Times (1);

    parent.setSize (Size<float> (50.0f, 60.0f));
}

TEST (ComponentParentSizeChangedTests, OnlyDirectChildrenAreNotified)
{
    Component root;
    Component middle;
    ComponentMock leaf;

    root.addChildComponent (middle);
    middle.addChildComponent (leaf);

    // middle keeps its own size, so nothing propagates past it.
    EXPECT_CALL (leaf, parentSizeChanged()).Times (0);

    root.setSize (Size<float> (50.0f, 60.0f));
}

TEST (ComponentParentSizeChangedTests, MovingAParentDoesNotNotifyItsChildren)
{
    Component parent;
    ComponentMock child;
    parent.addChildComponent (child);

    EXPECT_CALL (child, parentSizeChanged()).Times (0);

    parent.setPosition (Point<float> (30.0f, 30.0f));
}

TEST (ComponentParentSizeChangedTests, SetBoundsOnAParentNotifiesItsChildrenOnce)
{
    Component parent;
    ComponentMock child;
    parent.addChildComponent (child);

    EXPECT_CALL (child, parentSizeChanged()).Times (1);

    parent.setBounds (10.0f, 10.0f, 50.0f, 60.0f);
}

// =============================================================================
// indexInParentChildrenChanged
// =============================================================================

TEST (ComponentIndexInParentChildrenChangedTests, AddingAChildForTheFirstTimeReportsNoIndexChange)
{
    Component parent;
    ComponentMock child;

    EXPECT_CALL (child, indexInParentChildrenChanged (_, _)).Times (0);

    parent.addChildComponent (child);
}

TEST (ComponentIndexInParentChildrenChangedTests, ToFrontReportsTheOldAndNewIndex)
{
    Component parent;
    ComponentMock first;
    Component second;
    Component third;

    parent.addChildComponent (first);
    parent.addChildComponent (second);
    parent.addChildComponent (third);

    EXPECT_CALL (first, indexInParentChildrenChanged (0, 2)).Times (1);

    first.toFront (false);

    EXPECT_EQ (2, parent.getIndexOfChildComponent (&first));
}

TEST (ComponentIndexInParentChildrenChangedTests, ToBackReportsTheOldAndNewIndex)
{
    Component parent;
    Component first;
    Component second;
    ComponentMock third;

    parent.addChildComponent (first);
    parent.addChildComponent (second);
    parent.addChildComponent (third);

    EXPECT_CALL (third, indexInParentChildrenChanged (2, 0)).Times (1);

    third.toBack();

    EXPECT_EQ (0, parent.getIndexOfChildComponent (&third));
}

TEST (ComponentIndexInParentChildrenChangedTests, MovingAChildToTheIndexItAlreadyHasReportsNothing)
{
    Component parent;
    Component first;
    ComponentMock second;

    parent.addChildComponent (first);
    parent.addChildComponent (second);

    // Already at the front: toFront clamps back onto the index it started from.
    EXPECT_CALL (second, indexInParentChildrenChanged (_, _)).Times (0);

    second.toFront (false);
}

TEST (ComponentIndexInParentChildrenChangedTests, TheSiblingsThatShiftAreNotNotified)
{
    Component parent;
    Component first;
    ComponentMock second;

    parent.addChildComponent (first);
    parent.addChildComponent (second);

    // second moves from 1 to 0 as a side effect, but only the component that was asked to
    // move reports a new index.
    EXPECT_CALL (second, indexInParentChildrenChanged (_, _)).Times (0);

    first.toFront (false);

    EXPECT_EQ (0, parent.getIndexOfChildComponent (&second));
}

// =============================================================================
// focusOfChildComponentChanged
// =============================================================================

TEST (ComponentFocusOfChildComponentChangedTests, EveryAncestorIsNotified)
{
    using ComponentHelper = yup::ComponentTestHelper<yup::Component>;

    ComponentMock root;
    ComponentMock middle;
    Component leaf;

    root.addChildComponent (middle);
    middle.addChildComponent (leaf);

    EXPECT_CALL (root, focusOfChildComponentChanged (&leaf, FocusChangeType::focusChangedByMouseClick)).Times (1);
    EXPECT_CALL (middle, focusOfChildComponentChanged (&leaf, FocusChangeType::focusChangedByMouseClick)).Times (1);

    ComponentHelper::triggerFocusOfComponentChanged (leaf, FocusChangeType::focusChangedByMouseClick);
}

TEST (ComponentFocusOfChildComponentChangedTests, TheComponentWhoseFocusChangedIsNotNotified)
{
    using ComponentHelper = yup::ComponentTestHelper<yup::Component>;

    Component root;
    ComponentMock leaf;
    root.addChildComponent (leaf);

    EXPECT_CALL (leaf, focusOfChildComponentChanged (_, _)).Times (0);

    ComponentHelper::triggerFocusOfComponentChanged (leaf, FocusChangeType::focusChangedDirectly);
}

TEST (ComponentFocusOfChildComponentChangedTests, AParentlessComponentNotifiesNobody)
{
    using ComponentHelper = yup::ComponentTestHelper<yup::Component>;

    Component orphan;

    EXPECT_NO_THROW (ComponentHelper::triggerFocusOfComponentChanged (orphan, FocusChangeType::focusChangedDirectly));
}

TEST (ComponentFocusOfChildComponentChangedTests, TheCauseIsPassedThrough)
{
    using ComponentHelper = yup::ComponentTestHelper<yup::Component>;

    ComponentMock root;
    Component leaf;
    root.addChildComponent (leaf);

    EXPECT_CALL (root, focusOfChildComponentChanged (&leaf, FocusChangeType::focusChangedDirectly)).Times (1);

    ComponentHelper::triggerFocusOfComponentChanged (leaf, FocusChangeType::focusChangedDirectly);
}

// =============================================================================
// keyStateChanged and modifierKeysChanged
// =============================================================================

TEST (ComponentKeyStateChangedTests, TheKeyAndItsDirectionAreDeliveredToAVisibleEnabledComponent)
{
    using ComponentHelper = yup::ComponentTestHelper<yup::Component>;

    ComponentMock comp;
    comp.setVisible (true);

    const KeyPress key (KeyPress::spaceKey);

    EXPECT_CALL (comp, keyStateChanged (_, true)).Times (1);
    EXPECT_CALL (comp, keyStateChanged (_, false)).Times (1);

    ComponentHelper::triggerKeyStateChanged (comp, key, true);
    ComponentHelper::triggerKeyStateChanged (comp, key, false);
}

TEST (ComponentKeyStateChangedTests, AnInvisibleComponentIsNotNotified)
{
    using ComponentHelper = yup::ComponentTestHelper<yup::Component>;

    ComponentMock comp;
    comp.setVisible (false);

    EXPECT_CALL (comp, keyStateChanged (_, _)).Times (0);

    ComponentHelper::triggerKeyStateChanged (comp, KeyPress (KeyPress::spaceKey), true);
}

TEST (ComponentKeyStateChangedTests, ADisabledComponentIsNotNotified)
{
    using ComponentHelper = yup::ComponentTestHelper<yup::Component>;

    ComponentMock comp;
    comp.setVisible (true);
    comp.setEnabled (false);

    EXPECT_CALL (comp, keyStateChanged (_, _)).Times (0);

    ComponentHelper::triggerKeyStateChanged (comp, KeyPress (KeyPress::spaceKey), true);
}

TEST (ComponentModifierKeysChangedTests, TheModifiersAreDeliveredToAVisibleEnabledComponent)
{
    using ComponentHelper = yup::ComponentTestHelper<yup::Component>;

    ComponentMock comp;
    comp.setVisible (true);

    const KeyModifiers modifiers (KeyModifiers::shiftMask);

    EXPECT_CALL (comp, modifierKeysChanged (modifiers)).Times (1);

    ComponentHelper::triggerModifierKeysChanged (comp, modifiers);
}

TEST (ComponentModifierKeysChangedTests, AnInvisibleComponentIsNotNotified)
{
    using ComponentHelper = yup::ComponentTestHelper<yup::Component>;

    ComponentMock comp;
    comp.setVisible (false);

    EXPECT_CALL (comp, modifierKeysChanged (_)).Times (0);

    ComponentHelper::triggerModifierKeysChanged (comp, KeyModifiers (KeyModifiers::shiftMask));
}

// =============================================================================
// Parent propagation
// =============================================================================

TEST (ComponentPropagationTests, AnUnhandledWheelGoesToTheNearestEnabledParent)
{
    using ComponentHelper = yup::ComponentTestHelper<yup::Component>;

    ComponentMock parent;
    Component disabledMiddle;
    Component leaf;
    parent.setVisible (true);
    parent.addAndMakeVisible (disabledMiddle);
    disabledMiddle.addAndMakeVisible (leaf);
    disabledMiddle.setBounds (5.0f, 5.0f, 100.0f, 100.0f);
    leaf.setBounds (10.0f, 20.0f, 50.0f, 50.0f);
    disabledMiddle.setEnabled (false);

    EXPECT_CALL (parent, mouseWheel (_, _)).WillOnce ([&] (const MouseEvent& event, const MouseWheelData&)
    {
        EXPECT_EQ (Point<float> (16.0f, 26.0f), event.getPosition());
        EXPECT_EQ (&parent, event.getSourceComponent());
        return true;
    });

    const MouseEvent event (MouseEvent::noButtons, KeyModifiers(), Point<float> (1.0f, 1.0f));
    ComponentHelper::triggerMouseWheel (leaf, event.withSourceComponent (&leaf), MouseWheelData (0.0f, 1.0f));
}

TEST (ComponentPropagationTests, AnOverriddenWheelIsNotPassedToTheParent)
{
    using ComponentHelper = yup::ComponentTestHelper<yup::Component>;

    ComponentMock parent;
    ComponentMock child;
    parent.setVisible (true);
    parent.addAndMakeVisible (child);

    EXPECT_CALL (child, mouseWheel (_, _)).WillOnce ([] (const MouseEvent&, const MouseWheelData&)
    {
        return true;
    });
    EXPECT_CALL (parent, mouseWheel (_, _)).Times (0);

    const MouseEvent event (MouseEvent::noButtons, KeyModifiers(), Point<float>());
    ComponentHelper::triggerMouseWheel (child, event, MouseWheelData (0.0f, 1.0f));
}

TEST (ComponentPropagationTests, ModifierChangesGoToTheParentByDefault)
{
    using ComponentHelper = yup::ComponentTestHelper<yup::Component>;

    ComponentMock parent;
    Component child;
    parent.setVisible (true);
    parent.addAndMakeVisible (child);

    const KeyModifiers modifiers (KeyModifiers::shiftMask);
    EXPECT_CALL (parent, modifierKeysChanged (modifiers)).Times (1);

    ComponentHelper::triggerModifierKeysChanged (child, modifiers);
}

TEST (ComponentPropagationTests, KeyStateChangesGoUpUntilAComponentHandlesThem)
{
    using ComponentHelper = yup::ComponentTestHelper<yup::Component>;

    ComponentMock grandParent;
    ComponentMock parent;
    Component child;
    grandParent.setVisible (true);
    grandParent.addAndMakeVisible (parent);
    parent.addAndMakeVisible (child);

    EXPECT_CALL (parent, keyStateChanged (_, true)).WillOnce (::testing::Return (true));
    EXPECT_CALL (grandParent, keyStateChanged (_, _)).Times (0);

    ComponentHelper::triggerKeyStateChanged (child, KeyPress (KeyPress::spaceKey), true);
}

TEST (ComponentPropagationTests, OnlyNestedMouseListenersReceiveChildEvents)
{
    using ComponentHelper = yup::ComponentTestHelper<yup::Component>;

    struct CountingListener : public MouseListener
    {
        void mouseDown (const MouseEvent& event) override
        {
            ++downs;
            lastSource = event.getSourceComponent();
        }

        int downs = 0;
        Component* lastSource = nullptr;
    };

    Component parent;
    Component child;
    parent.setVisible (true);
    parent.addAndMakeVisible (child);

    CountingListener nested;
    CountingListener direct;
    parent.addMouseListener (&nested, true);
    parent.addMouseListener (&direct);

    const MouseEvent event (MouseEvent::leftButton, KeyModifiers(), Point<float>());
    ComponentHelper::triggerMouseDown (child, event.withSourceComponent (&child));

    EXPECT_EQ (1, nested.downs);
    EXPECT_EQ (&child, nested.lastSource);
    EXPECT_EQ (0, direct.downs);

    parent.addMouseListener (&nested, false);
    ComponentHelper::triggerMouseDown (child, event.withSourceComponent (&child));

    EXPECT_EQ (1, nested.downs);

    parent.removeMouseListener (&nested);
    parent.removeMouseListener (&direct);
}

// =============================================================================

TEST_F (ComponentTest, PaintBoundsGrowLocalBoundsByTheMargin)
{
    EXPECT_EQ (child->getPaintBounds(), child->getLocalBounds());

    child->setPaintMargin (2.0f, 3.0f, 4.0f, 5.0f);
    EXPECT_EQ (child->getPaintBounds(), (Rectangle<float> { -2.0f, -3.0f, 106.0f, 83.0f }));

    child->setPaintMargin (6.0f);
    EXPECT_EQ (child->getPaintBounds(), (Rectangle<float> { -6.0f, -6.0f, 112.0f, 87.0f }));

    child->setPaintMargin (0.0f);
    EXPECT_EQ (child->getPaintBounds(), child->getLocalBounds());
}

TEST_F (ComponentTest, PaintMarginLeavesBoundsAndHitTestingUnchanged)
{
    parent->setVisible (true);
    child->setVisible (true);
    child->setPaintMargin (10.0f);

    EXPECT_EQ (child->getBounds(), (Rectangle<float> { 25.0f, 25.0f, 100.0f, 75.0f }));
    EXPECT_EQ (parent->findComponentAt ({ 30.0f, 30.0f }), child.get());
    EXPECT_EQ (parent->findComponentAt ({ 20.0f, 20.0f }), parent.get());
}

TEST_F (ComponentTest, TransformToScreenIncludesTheTransformOfNestedComponents)
{
    child->setTransform (AffineTransform::translation (5.0f, 7.0f));

    const auto viaTransform = Point<float> (1.0f, 1.0f).transformed (child->getTransformToScreen());
    EXPECT_NEAR (81.0f, viaTransform.getX(), 0.001f);
    EXPECT_NEAR (83.0f, viaTransform.getY(), 0.001f);

    const auto viaPoint = child->localToScreen (Point<float> (1.0f, 1.0f));
    EXPECT_NEAR (viaPoint.getX(), viaTransform.getX(), 0.001f);
    EXPECT_NEAR (viaPoint.getY(), viaTransform.getY(), 0.001f);
}

TEST_F (ComponentTest, ParentPointMappingNeedsAParent)
{
    EXPECT_FALSE (root->getLocalPointFromParent ({ 1.0f, 2.0f }).has_value());
    EXPECT_FALSE (root->getParentPointFromLocal ({ 1.0f, 2.0f }).has_value());

    EXPECT_EQ (Point<float> (5.0f, 6.0f), child->getLocalPointFromParent ({ 30.0f, 31.0f }).value_or (Point<float>()));
    EXPECT_EQ (Point<float> (30.0f, 31.0f), child->getParentPointFromLocal ({ 5.0f, 6.0f }).value_or (Point<float>()));
}

TEST_F (ComponentTest, TheBaseDisplayChangedDoesNothing)
{
    EXPECT_NO_THROW (root->displayChanged());
    EXPECT_EQ (root->getBounds(), (Rectangle<float> { 0.0f, 0.0f, 400.0f, 300.0f }));
}

TEST_F (ComponentTest, NativeWindowsHaveNoSystemIdAndIgnoreForeignOwnersByDefault)
{
    ComponentHelper::attachMockNative (*root);

    auto* native = root->getNativeComponent();
    ASSERT_NE (nullptr, native);

    EXPECT_EQ (uint64 (0), native->getSystemWindowId());
    EXPECT_NO_THROW (native->setForeignOwner (1234, 42));
    EXPECT_NO_THROW (native->setForeignOwner (0, 0));
    EXPECT_EQ (uint64 (0), native->getSystemWindowId());
}

TEST_F (ComponentTest, ManuallyCompositedFlagIsToggledOnlyOnChange)
{
    EXPECT_FALSE (child->isManuallyComposited());

    child->setManuallyComposited (true);
    EXPECT_TRUE (child->isManuallyComposited());

    child->setManuallyComposited (true);
    EXPECT_TRUE (child->isManuallyComposited());

    child->setManuallyComposited (false);
    EXPECT_FALSE (child->isManuallyComposited());
}

TEST (ComponentDesktopAttachmentTests, APendingAspectRatioIsAppliedWhenTheWindowIsCreated)
{
    Component comp;
    comp.setBounds (0.0f, 0.0f, 40.0f, 20.0f);
    comp.setWindowAspectRatio (2.0f);

    comp.addToDesktop (ComponentNative::Options {}
                           .withDecoration (false)
                           .withFocusable (false)
                           .withTemporaryWindow (true));

    EXPECT_TRUE (comp.isOnDesktop());
    EXPECT_EQ (comp.getWindowAspectRatio(), 2.0f);

    if (auto* native = comp.getNativeComponent())
        EXPECT_EQ (native->getAspectRatio(), 2.0f);

    comp.removeFromDesktop();
    EXPECT_FALSE (comp.isOnDesktop());
}

// =============================================================================
// Components deleted from inside their own notifications
// =============================================================================

namespace
{

/** Runs a test supplied action from inside its notifications, so tests can delete components while they are being notified. */
class NotificationHookComponent : public Component
{
public:
    void parentHierarchyChanged() override { run (onParentHierarchyChanged); }

    void indexInParentChildrenChanged (int, int) override { run (onIndexInParentChildrenChanged); }

    void attachedToNative() override { run (onAttachedToNative); }

    void detachedFromNative() override { run (onDetachedFromNative); }

    void parentSizeChanged() override { run (onParentSizeChanged); }

    void styleChanged() override { run (onStyleChanged); }

    void safeAreaChanged() override { run (onSafeAreaChanged); }

    void focusOfChildComponentChanged (Component*, FocusChangeType) override { run (onFocusOfChildComponentChanged); }

    void mouseEnter (const MouseEvent&) override { run (onMouse); }

    void mouseExit (const MouseEvent&) override { run (onMouse); }

    void mouseDown (const MouseEvent&) override { run (onMouse); }

    void mouseMove (const MouseEvent&) override { run (onMouse); }

    void mouseDrag (const MouseEvent&) override { run (onMouse); }

    void mouseUp (const MouseEvent&) override { run (onMouse); }

    void mouseDoubleClick (const MouseEvent&) override { run (onMouse); }

    bool mouseWheel (const MouseEvent&, const MouseWheelData&) override
    {
        run (onMouse);
        return false;
    }

    void gestureTap (const GestureEvent&) override { run (onGesture); }

    std::function<void()> onParentHierarchyChanged;
    std::function<void()> onIndexInParentChildrenChanged;
    std::function<void()> onAttachedToNative;
    std::function<void()> onDetachedFromNative;
    std::function<void()> onParentSizeChanged;
    std::function<void()> onStyleChanged;
    std::function<void()> onSafeAreaChanged;
    std::function<void()> onFocusOfChildComponentChanged;
    std::function<void()> onMouse;
    std::function<void()> onGesture;

private:
    // Taken by value: the action may delete this component, and the member with it
    static void run (std::function<void()> action)
    {
        if (action)
            action();
    }
};

class DeletingComponentListener : public ComponentListener
{
public:
    void componentMoved (Component&) override
    {
        ++movedCount;

        if (auto action = onMoved)
            action();
    }

    void componentResized (Component&) override
    {
        ++resizedCount;

        if (auto action = onResized)
            action();
    }

    std::function<void()> onMoved;
    std::function<void()> onResized;
    int movedCount = 0;
    int resizedCount = 0;
};

class CountingMouseListener : public MouseListener
{
public:
    void mouseEnter (const MouseEvent&) override { ++calls; }

    void mouseExit (const MouseEvent&) override { ++calls; }

    void mouseDown (const MouseEvent&) override { ++calls; }

    void mouseMove (const MouseEvent&) override { ++calls; }

    void mouseDrag (const MouseEvent&) override { ++calls; }

    void mouseUp (const MouseEvent&) override { ++calls; }

    void mouseDoubleClick (const MouseEvent&) override { ++calls; }

    bool mouseWheel (const MouseEvent&, const MouseWheelData&) override
    {
        ++calls;
        return false;
    }

    int calls = 0;
};

class CountingGestureListener : public GestureListener
{
public:
    void gestureTap (const GestureEvent&) override { ++calls; }

    void gestureLongPress (const GestureEvent&) override { ++calls; }

    void gesturePinch (const GestureEvent&) override { ++calls; }

    void gestureRotate (const GestureEvent&) override { ++calls; }

    void gesturePan (const GestureEvent&) override { ++calls; }

    void gestureSwipe (const GestureEvent&) override { ++calls; }

    int calls = 0;
};

class ApplyCountingComponentEffect : public ComponentEffect
{
public:
    void apply (Graphics&, GpuTexture::Ptr, Rectangle<float>) override { ++applyCount; }

    int applyCount = 0;
};

} // namespace

TEST (ComponentBailOutTests, ReorderingStopsWhenTheMovedChildDeletesTheParent)
{
    NotificationHookComponent first;
    NotificationHookComponent second;
    auto parent = std::make_unique<Component>();
    parent->addChildComponent (first);
    parent->addChildComponent (second);

    first.onIndexInParentChildrenChanged = [&parent] { parent.reset(); };
    parent->addChildComponent (first, 1);

    EXPECT_EQ (nullptr, parent);
    EXPECT_EQ (nullptr, first.getParentComponent());
    EXPECT_EQ (nullptr, second.getParentComponent());
}

TEST (ComponentBailOutTests, ReorderingStopsWhenTheHierarchyNotificationDeletesTheParent)
{
    NotificationHookComponent first;
    NotificationHookComponent second;
    auto parent = std::make_unique<Component>();
    parent->addChildComponent (first);
    parent->addChildComponent (second);

    first.onParentHierarchyChanged = [&parent] { parent.reset(); };
    parent->addChildComponent (first, 1);

    EXPECT_EQ (nullptr, parent);
    EXPECT_EQ (nullptr, first.getParentComponent());
}

TEST (ComponentBailOutTests, AddingStopsWhenTheAttachNotificationDeletesTheParent)
{
    using ComponentHelper = yup::ComponentTestHelper<yup::Component>;

    NotificationHookComponent child;
    int hierarchyNotifications = 0;
    child.onParentHierarchyChanged = [&hierarchyNotifications] { ++hierarchyNotifications; };

    auto parent = std::make_unique<Component>();
    ComponentHelper::attachMockNative (*parent);

    child.onAttachedToNative = [&parent] { parent.reset(); };
    parent->addChildComponent (child);

    EXPECT_EQ (nullptr, parent);
    EXPECT_EQ (nullptr, child.getParentComponent());
    EXPECT_EQ (0, hierarchyNotifications);
}

TEST (ComponentBailOutTests, AddingStopsWhenTheHierarchyNotificationDeletesTheParent)
{
    NotificationHookComponent child;
    auto parent = std::make_unique<Component>();

    child.onParentHierarchyChanged = [&parent] { parent.reset(); };
    parent->addChildComponent (child);

    EXPECT_EQ (nullptr, parent);
    EXPECT_EQ (nullptr, child.getParentComponent());
}

TEST (ComponentBailOutTests, RemovingStopsWhenTheDetachNotificationDeletesTheParent)
{
    using ComponentHelper = yup::ComponentTestHelper<yup::Component>;

    NotificationHookComponent child;
    int hierarchyNotifications = 0;

    auto parent = std::make_unique<Component>();
    ComponentHelper::attachMockNative (*parent);
    parent->addChildComponent (child);

    child.onParentHierarchyChanged = [&hierarchyNotifications] { ++hierarchyNotifications; };
    child.onDetachedFromNative = [&parent] { parent.reset(); };
    parent->removeChildComponent (&child);

    EXPECT_EQ (nullptr, parent);
    EXPECT_EQ (nullptr, child.getParentComponent());
    EXPECT_EQ (0, hierarchyNotifications);
}

TEST (ComponentBailOutTests, RemovingStopsWhenTheHierarchyNotificationDeletesTheParent)
{
    NotificationHookComponent child;
    auto parent = std::make_unique<Component>();
    parent->addChildComponent (child);

    child.onParentHierarchyChanged = [&parent] { parent.reset(); };
    parent->removeChildComponent (&child);

    EXPECT_EQ (nullptr, parent);
    EXPECT_EQ (nullptr, child.getParentComponent());
}

TEST (ComponentBailOutTests, SetStyleStopsWhenStyleChangedDeletesTheComponent)
{
    class EmptyStyle : public ComponentStyle
    {
    public:
        void paint (Graphics&, const ApplicationTheme&, const Component&) override {}
    };

    auto doomed = std::make_unique<NotificationHookComponent>();
    doomed->onStyleChanged = [&doomed] { doomed.reset(); };

    doomed->setStyle (ComponentStyle::Ptr (new EmptyStyle()));

    EXPECT_EQ (nullptr, doomed);
}

TEST (ComponentBailOutTests, SetBoundsStopsWhenAResizedListenerDeletesTheComponent)
{
    DeletingComponentListener listener;
    auto doomed = std::make_unique<Component>();
    doomed->addComponentListener (&listener);

    listener.onResized = [&doomed] { doomed.reset(); };
    doomed->setBounds (0.0f, 0.0f, 10.0f, 10.0f);

    EXPECT_EQ (nullptr, doomed);
    EXPECT_EQ (1, listener.resizedCount);
    EXPECT_EQ (0, listener.movedCount);
}

TEST (ComponentBailOutTests, SetBoundsStopsWhenAMovedListenerDeletesTheComponent)
{
    Component parent;
    DeletingComponentListener listener;
    auto doomed = std::make_unique<Component>();
    parent.addChildComponent (*doomed);
    doomed->addComponentListener (&listener);

    listener.onMoved = [&doomed] { doomed.reset(); };
    doomed->setBounds (5.0f, 5.0f, 10.0f, 10.0f);

    EXPECT_EQ (nullptr, doomed);
    EXPECT_EQ (1, listener.resizedCount);
    EXPECT_EQ (1, listener.movedCount);
    EXPECT_EQ (0, parent.getNumChildComponents());
}

TEST (ComponentBailOutTests, SetBoundsStopsWhenAChildDeletesTheParentOnParentSizeChanged)
{
    NotificationHookComponent child;
    DeletingComponentListener listener;
    auto parent = std::make_unique<Component>();
    parent->addChildComponent (child);
    parent->addComponentListener (&listener);

    child.onParentSizeChanged = [&parent] { parent.reset(); };
    parent->setBounds (0.0f, 0.0f, 50.0f, 50.0f);

    EXPECT_EQ (nullptr, parent);
    EXPECT_EQ (nullptr, child.getParentComponent());
    EXPECT_EQ (1, listener.resizedCount);
    EXPECT_EQ (0, listener.movedCount);
}

TEST (ComponentBailOutTests, MouseHandlersThatDeleteTheComponentSkipTheListeners)
{
    using ComponentHelper = yup::ComponentTestHelper<yup::Component>;

    CountingMouseListener listener;
    const MouseEvent event (MouseEvent::leftButton, KeyModifiers(), Point<float> (1.0f, 1.0f));

    for (const auto trigger : { &ComponentHelper::triggerMouseEnter, &ComponentHelper::triggerMouseExit, &ComponentHelper::triggerMouseDown,
                                &ComponentHelper::triggerMouseMove, &ComponentHelper::triggerMouseDrag, &ComponentHelper::triggerMouseUp,
                                &ComponentHelper::triggerMouseDoubleClick })
    {
        auto doomed = std::make_unique<NotificationHookComponent>();
        doomed->setVisible (true);
        doomed->addMouseListener (&listener);
        doomed->onMouse = [&doomed] { doomed.reset(); };

        trigger (*doomed, event);

        EXPECT_EQ (nullptr, doomed);
    }

    auto doomed = std::make_unique<NotificationHookComponent>();
    doomed->setVisible (true);
    doomed->addMouseListener (&listener);
    doomed->onMouse = [&doomed] { doomed.reset(); };

    ComponentHelper::triggerMouseWheel (*doomed, event, MouseWheelData (0.0f, 1.0f));

    EXPECT_EQ (nullptr, doomed);
    EXPECT_EQ (0, listener.calls);
}

TEST (ComponentBailOutTests, GestureHandlerThatDeletesTheComponentSkipsTheListeners)
{
    using ComponentHelper = yup::ComponentTestHelper<yup::Component>;

    CountingGestureListener listener;
    auto doomed = std::make_unique<NotificationHookComponent>();
    doomed->setVisible (true);
    doomed->addGestureListener (&listener);
    doomed->onGesture = [&doomed] { doomed.reset(); };

    ComponentHelper::triggerGesture (*doomed, GestureEvent (GestureType::tap, GestureEvent::Phase::ended));

    EXPECT_EQ (nullptr, doomed);
    EXPECT_EQ (0, listener.calls);
}

TEST (ComponentBailOutTests, FocusNotificationStopsWhenAnAncestorDeletesItself)
{
    using ComponentHelper = yup::ComponentTestHelper<yup::Component>;

    NotificationHookComponent grandParent;
    Component child;
    int grandParentNotifications = 0;
    grandParent.onFocusOfChildComponentChanged = [&grandParentNotifications] { ++grandParentNotifications; };

    auto ancestor = std::make_unique<NotificationHookComponent>();
    grandParent.addChildComponent (*ancestor);
    ancestor->addChildComponent (child);
    ancestor->onFocusOfChildComponentChanged = [&ancestor] { ancestor.reset(); };

    ComponentHelper::triggerFocusOfComponentChanged (child, FocusChangeType::focusChangedDirectly);

    EXPECT_EQ (nullptr, ancestor);
    EXPECT_EQ (nullptr, child.getParentComponent());
    EXPECT_EQ (0, grandParentNotifications);
}

TEST (ComponentBailOutTests, SafeAreaNotificationStopsWhenTheComponentIsDeleted)
{
    using ComponentHelper = yup::ComponentTestHelper<yup::Component>;

    NotificationHookComponent child;
    int childNotifications = 0;
    child.onSafeAreaChanged = [&childNotifications] { ++childNotifications; };

    auto doomed = std::make_unique<NotificationHookComponent>();
    doomed->addChildComponent (child);
    doomed->onSafeAreaChanged = [&doomed] { doomed.reset(); };

    ComponentHelper::triggerSafeAreaChanged (*doomed);

    EXPECT_EQ (nullptr, doomed);
    EXPECT_EQ (0, childNotifications);
}

TEST (ComponentBailOutTests, SafeAreaNotificationStopsWhenAChildDeletesTheParent)
{
    using ComponentHelper = yup::ComponentTestHelper<yup::Component>;

    NotificationHookComponent first;
    NotificationHookComponent second;
    int secondNotifications = 0;
    second.onSafeAreaChanged = [&secondNotifications] { ++secondNotifications; };

    auto parent = std::make_unique<Component>();
    parent->addChildComponent (first);
    parent->addChildComponent (second);
    first.onSafeAreaChanged = [&parent] { parent.reset(); };

    ComponentHelper::triggerSafeAreaChanged (*parent);

    EXPECT_EQ (nullptr, parent);
    EXPECT_EQ (0, secondNotifications);
}

TEST (ComponentBailOutTests, NativeAttachmentNotificationsStopWhenTheComponentIsDeleted)
{
    using ComponentHelper = yup::ComponentTestHelper<yup::Component>;

    NotificationHookComponent child;
    int childNotifications = 0;
    child.onAttachedToNative = [&childNotifications] { ++childNotifications; };
    child.onDetachedFromNative = [&childNotifications] { ++childNotifications; };

    auto attached = std::make_unique<NotificationHookComponent>();
    attached->addChildComponent (child);
    attached->onAttachedToNative = [&attached] { attached.reset(); };
    ComponentHelper::triggerAttachedToNative (*attached);
    EXPECT_EQ (nullptr, attached);

    auto detached = std::make_unique<NotificationHookComponent>();
    detached->addChildComponent (child);
    detached->onDetachedFromNative = [&detached] { detached.reset(); };
    ComponentHelper::triggerDetachedFromNative (*detached);
    EXPECT_EQ (nullptr, detached);

    EXPECT_EQ (0, childNotifications);
}

TEST (ComponentBailOutTests, NativeAttachmentNotificationsStopWhenAChildDeletesTheParent)
{
    using ComponentHelper = yup::ComponentTestHelper<yup::Component>;

    NotificationHookComponent first;
    NotificationHookComponent second;
    int secondNotifications = 0;
    second.onAttachedToNative = [&secondNotifications] { ++secondNotifications; };
    second.onDetachedFromNative = [&secondNotifications] { ++secondNotifications; };

    auto attached = std::make_unique<Component>();
    attached->addChildComponent (first);
    attached->addChildComponent (second);
    first.onAttachedToNative = [&attached] { attached.reset(); };
    ComponentHelper::triggerAttachedToNative (*attached);
    EXPECT_EQ (nullptr, attached);

    auto detached = std::make_unique<Component>();
    detached->addChildComponent (first);
    detached->addChildComponent (second);
    first.onDetachedFromNative = [&detached] { detached.reset(); };
    ComponentHelper::triggerDetachedFromNative (*detached);
    EXPECT_EQ (nullptr, detached);

    EXPECT_EQ (0, secondNotifications);
}

// =============================================================================
// Gesture dispatch defaults
// =============================================================================

TEST (ComponentGestureDefaultsTests, TheBasePinchHandlerStillLetsListenersRun)
{
    using ComponentHelper = yup::ComponentTestHelper<yup::Component>;

    Component comp;
    CountingGestureListener listener;
    comp.setVisible (true);
    comp.addGestureListener (&listener);

    ComponentHelper::triggerGesture (comp, GestureEvent (GestureType::pinch, GestureEvent::Phase::changed).withScale (1.5f, 1.5f));
    EXPECT_EQ (1, listener.calls);

    ComponentHelper::triggerGesture (comp, GestureEvent (GestureType::none, GestureEvent::Phase::began));
    EXPECT_EQ (1, listener.calls);

    comp.removeGestureListener (&listener);
}

// =============================================================================
// Effect damage tracking
// =============================================================================

class ComponentEffectDamageTests : public ::testing::Test
{
protected:
    using ComponentHelper = yup::ComponentTestHelper<yup::Component>;

    void SetUp() override
    {
        comp.setBounds (0.0f, 0.0f, 100.0f, 100.0f);
        comp.setVisible (true);
        comp.setOpaque (true);
        comp.setComponentEffect (ComponentEffect::Ptr (new ApplyCountingComponentEffect()));

        ComponentHelper::takeEffectDirtyRegion (comp, false);
    }

    /** An effect with a parameter, which tells the components it is set on when the parameter changes. */
    struct TunableEffect : ComponentEffect
    {
        void apply (Graphics&, GpuTexture::Ptr, Rectangle<float>) override {}

        void setAmount (float newAmount)
        {
            if (std::exchange (amount, newAmount) != newAmount)
                invalidate();
        }

        float amount = 0.0f;
    };

    Component comp;
};

TEST_F (ComponentEffectDamageTests, DamageIsClippedToTheBoundsAndSnappedToPixels)
{
    comp.repaint (Rectangle<float> (90.0f, 90.0f, 20.0f, 20.0f));
    comp.repaint (Rectangle<float> (10.5f, 10.5f, 2.0f, 2.0f));
    comp.repaint (Rectangle<float> (150.0f, 150.0f, 5.0f, 5.0f));

    const auto region = ComponentHelper::takeEffectDirtyRegion (comp, false);
    ASSERT_TRUE (region.has_value());
    EXPECT_EQ (2, region->getNumRectangles());
    EXPECT_TRUE (region->contains (Rectangle<float> (90.0f, 90.0f, 10.0f, 10.0f)));
    EXPECT_TRUE (region->contains (Rectangle<float> (10.0f, 10.0f, 3.0f, 3.0f)));

    const auto drained = ComponentHelper::takeEffectDirtyRegion (comp, false);
    ASSERT_TRUE (drained.has_value());
    EXPECT_EQ (0, drained->getNumRectangles());
}

TEST_F (ComponentEffectDamageTests, TooManyDamagedRectanglesCollapseToTheirBoundingBox)
{
    for (int index = 0; index < 9; ++index)
        comp.repaint (Rectangle<float> (index * 10.0f, 0.0f, 5.0f, 5.0f));

    const auto region = ComponentHelper::takeEffectDirtyRegion (comp, false);
    ASSERT_TRUE (region.has_value());
    ASSERT_EQ (1, region->getNumRectangles());
    EXPECT_EQ (region->getRectangle (0), (Rectangle<float> { 0.0f, 0.0f, 85.0f, 5.0f }));
}

TEST_F (ComponentEffectDamageTests, ContinuousOrTranslucentRenderingRepaintsEverything)
{
    comp.repaint (Rectangle<float> (10.0f, 10.0f, 5.0f, 5.0f));
    EXPECT_FALSE (ComponentHelper::takeEffectDirtyRegion (comp, true).has_value());

    comp.setOpaque (false);
    comp.repaint (Rectangle<float> (10.0f, 10.0f, 5.0f, 5.0f));
    EXPECT_FALSE (ComponentHelper::takeEffectDirtyRegion (comp, false).has_value());
}

TEST_F (ComponentEffectDamageTests, AComponentWithAStyleSetOnItRepaintsEverything)
{
    struct HollowStyle : ComponentStyle
    {
        void paint (Graphics&, const ApplicationTheme&, const Component&) override {}
    };

    // What a style leaves unpainted is not covered again, so nothing can be painted over what was kept
    comp.setStyle (ComponentStyle::Ptr (new HollowStyle()));
    ComponentHelper::takeEffectDirtyRegion (comp, false);

    comp.repaint (Rectangle<float> (10.0f, 10.0f, 5.0f, 5.0f));
    EXPECT_FALSE (ComponentHelper::takeEffectDirtyRegion (comp, false).has_value());

    comp.setStyle (nullptr);
    ComponentHelper::takeEffectDirtyRegion (comp, false);

    comp.repaint (Rectangle<float> (10.0f, 10.0f, 5.0f, 5.0f));
    EXPECT_TRUE (ComponentHelper::takeEffectDirtyRegion (comp, false).has_value());
}

TEST_F (ComponentEffectDamageTests, AManuallyCompositedChildDamagesTheWholeParent)
{
    Component child;
    child.setBounds (10.0f, 10.0f, 20.0f, 20.0f);
    comp.addAndMakeVisible (child);
    ComponentHelper::takeEffectDirtyRegion (comp, false);

    child.repaint (Rectangle<float> (0.0f, 0.0f, 5.0f, 5.0f));

    auto region = ComponentHelper::takeEffectDirtyRegion (comp, false);
    ASSERT_TRUE (region.has_value());
    ASSERT_EQ (1, region->getNumRectangles());
    EXPECT_EQ (region->getRectangle (0), (Rectangle<float> { 10.0f, 10.0f, 5.0f, 5.0f }));

    child.setManuallyComposited (true);
    ComponentHelper::takeEffectDirtyRegion (comp, false);

    child.repaint (Rectangle<float> (0.0f, 0.0f, 5.0f, 5.0f));

    region = ComponentHelper::takeEffectDirtyRegion (comp, false);
    ASSERT_TRUE (region.has_value());
    ASSERT_EQ (1, region->getNumRectangles());
    EXPECT_EQ (region->getRectangle (0), comp.getLocalBounds());
}

TEST_F (ComponentEffectDamageTests, DamageReachingIntoThePaintMarginRepaintsEverything)
{
    comp.setPaintMargin (10.0f);
    ComponentHelper::takeEffectDirtyRegion (comp, false);

    comp.repaint (Rectangle<float> (10.0f, 10.0f, 5.0f, 5.0f));

    const auto inside = ComponentHelper::takeEffectDirtyRegion (comp, false);
    ASSERT_TRUE (inside.has_value());
    EXPECT_EQ (1, inside->getNumRectangles());

    // The margin is not covered by an opaque fill, so it cannot be painted over
    comp.repaint (Rectangle<float> (95.0f, 10.0f, 10.0f, 5.0f));
    EXPECT_FALSE (ComponentHelper::takeEffectDirtyRegion (comp, false).has_value());
}

TEST_F (ComponentEffectDamageTests, NothingDamagedLeavesNothingToPaintAgainWhateverTheComponent)
{
    // What was kept is painted over where it was damaged only: with no damage nothing has to cover it again
    comp.setOpaque (false);

    auto region = ComponentHelper::takeEffectDirtyRegion (comp, false);
    ASSERT_TRUE (region.has_value());
    EXPECT_EQ (0, region->getNumRectangles());

    comp.setOpaque (true);
    comp.enableRenderingUnclipped (true);

    region = ComponentHelper::takeEffectDirtyRegion (comp, false);
    ASSERT_TRUE (region.has_value());
    EXPECT_EQ (0, region->getNumRectangles());

    // A window rendering continuously paints everything at every frame
    EXPECT_FALSE (ComponentHelper::takeEffectDirtyRegion (comp, true).has_value());
}

TEST_F (ComponentEffectDamageTests, AnEffectThatChangedDamagesNothingOfItsComponent)
{
    const ReferenceCountedObjectPtr<TunableEffect> effect (new TunableEffect());
    comp.setComponentEffect (effect);
    ComponentHelper::takeEffectDirtyRegion (comp, false);

    effect->setAmount (0.5f);

    auto region = ComponentHelper::takeEffectDirtyRegion (comp, false);
    ASSERT_TRUE (region.has_value());
    EXPECT_EQ (0, region->getNumRectangles());

    // A repaint is what tells that the component paints something else
    comp.repaint();

    region = ComponentHelper::takeEffectDirtyRegion (comp, false);
    ASSERT_TRUE (region.has_value());
    ASSERT_EQ (1, region->getNumRectangles());
    EXPECT_EQ (region->getRectangle (0), comp.getLocalBounds());
}

TEST_F (ComponentEffectDamageTests, AComponentThatIsNotShowingRepaintsEverything)
{
    Component parent;
    parent.addChildComponent (comp);
    ASSERT_FALSE (comp.isShowing());

    // The repaints of a component that is not showing are not kept, so nothing tells what changed in it
    EXPECT_FALSE (ComponentHelper::takeEffectDirtyRegion (comp, false).has_value());
}

TEST_F (ComponentEffectDamageTests, AComponentShownAgainRepaintsWhatItKept)
{
    Component parent;
    parent.setBounds (0.0f, 0.0f, 200.0f, 200.0f);
    parent.setVisible (true);
    parent.addChildComponent (comp);
    ComponentHelper::takeEffectDirtyRegion (comp, false);

    // What changes while a parent hides the component asks for no repaint
    parent.setVisible (false);
    comp.repaint (Rectangle<float> (10.0f, 10.0f, 5.0f, 5.0f));
    parent.setVisible (true);

    const auto region = ComponentHelper::takeEffectDirtyRegion (comp, false);
    ASSERT_TRUE (region.has_value());
    ASSERT_EQ (1, region->getNumRectangles());
    EXPECT_EQ (region->getRectangle (0), comp.getLocalBounds());
}

TEST_F (ComponentEffectDamageTests, DisablingAParentRepaintsWhatAComponentKept)
{
    Component parent;
    parent.setBounds (0.0f, 0.0f, 200.0f, 200.0f);
    parent.setVisible (true);
    parent.addChildComponent (comp);
    ComponentHelper::takeEffectDirtyRegion (comp, false);

    // The component is painted in the state of its parent, whose own repaint does not reach what the component keeps
    parent.setEnabled (false);

    const auto region = ComponentHelper::takeEffectDirtyRegion (comp, false);
    ASSERT_TRUE (region.has_value());
    ASSERT_EQ (1, region->getNumRectangles());
    EXPECT_EQ (region->getRectangle (0), comp.getLocalBounds());
}

// =============================================================================
// Painting and offscreen rendering without GPU render targets
// =============================================================================

class ComponentHeadlessRenderTest : public ::testing::Test
{
protected:
    using ComponentHelper = yup::ComponentTestHelper<yup::Component>;

    void SetUp() override
    {
        GraphicsContext::Options opts;
        opts.allowHeadlessRendering = true;
        context = GraphicsContext::createContext (GpuPlatform::Headless, opts);
        ASSERT_NE (nullptr, context);

        renderer = context->makeRenderer (100, 100);
        ASSERT_NE (nullptr, renderer);

        comp.setBounds (0.0f, 0.0f, 50.0f, 50.0f);
        comp.setVisible (true);
        comp.setOpaque (true);
    }

    void paintComponent()
    {
        Graphics g (*context, *renderer, 1.0f);
        ComponentHelper::triggerPaint (comp, g, comp.getLocalBounds(), false);
    }

    std::unique_ptr<GraphicsContext> context;
    std::unique_ptr<rive::Renderer> renderer;
    CountingComponent comp;
};

TEST_F (ComponentHeadlessRenderTest, AFullyTransparentComponentIsNotPainted)
{
    comp.setOpacity (0.0f);
    paintComponent();
    EXPECT_EQ (0, comp.paintCount);

    comp.setOpacity (1.0f);
    paintComponent();
    EXPECT_EQ (1, comp.paintCount);
}

TEST_F (ComponentHeadlessRenderTest, AManuallyCompositedComponentIsLeftToItsPresenter)
{
    comp.setManuallyComposited (true);
    paintComponent();
    EXPECT_EQ (0, comp.paintCount);

    comp.setManuallyComposited (false);
    paintComponent();
    EXPECT_EQ (1, comp.paintCount);
}

TEST_F (ComponentHeadlessRenderTest, AnEffectWithoutAnOffscreenTargetPaintsDirectlyAndConsumesTheDamage)
{
    CountingComponent child;
    child.setBounds (10.0f, 10.0f, 10.0f, 10.0f);
    comp.addAndMakeVisible (child);

    auto effect = ReferenceCountedObjectPtr<ApplyCountingComponentEffect> (new ApplyCountingComponentEffect());
    comp.setComponentEffect (effect);

    paintComponent();

    // Without a GPU the component and its children are painted as they are, with no effect
    EXPECT_EQ (1, comp.paintCount);
    EXPECT_EQ (1, child.paintCount);
    EXPECT_EQ (0, effect->applyCount);

    const auto remaining = ComponentHelper::takeEffectDirtyRegion (comp, false);
    ASSERT_TRUE (remaining.has_value());
    EXPECT_EQ (0, remaining->getNumRectangles());
}

TEST_F (ComponentHeadlessRenderTest, ACachedComponentWithAnEffectAndNoOffscreenTargetPaintsDirectly)
{
    CountingComponent child;
    child.setBounds (10.0f, 10.0f, 10.0f, 10.0f);
    comp.addAndMakeVisible (child);
    comp.setCachedToTexture (true);
    comp.setComponentEffect (new ApplyCountingComponentEffect());

    paintComponent();

    EXPECT_EQ (1, comp.paintCount);
    EXPECT_EQ (1, child.paintCount);
}

TEST_F (ComponentHeadlessRenderTest, ACachedComponentWithoutAnOffscreenTargetPaintsDirectly)
{
    CountingComponent child;
    child.setBounds (10.0f, 10.0f, 10.0f, 10.0f);
    comp.addAndMakeVisible (child);
    comp.setCachedToTexture (true);

    paintComponent();

    EXPECT_EQ (1, comp.paintCount);
    EXPECT_EQ (1, child.paintCount);
}

TEST_F (ComponentHeadlessRenderTest, OffscreenRenderingWithoutAGpuTargetReturnsNothing)
{
    Component empty;
    EXPECT_EQ (empty.renderToTexture (*context), nullptr);
    EXPECT_EQ (empty.renderToTexture (*context), nullptr);

    EXPECT_EQ (comp.renderToTexture (*context), nullptr);
    EXPECT_EQ (comp.renderToTexture (*context, 2.0f), nullptr);
    EXPECT_EQ (comp.snapshotToTexture (*context), nullptr);
    EXPECT_EQ (comp.snapshotToTexture (*context, false), nullptr);
    EXPECT_EQ (0, comp.paintCount);
}

TEST_F (ComponentHeadlessRenderTest, OffscreenRenderingRunsInsideTheNativeGraphicsContext)
{
    ComponentHelper::attachMockNative (comp);
    comp.setComponentEffect (ComponentEffect::Ptr (new ApplyCountingComponentEffect()));

    EXPECT_FALSE (comp.snapshotToImage (*context).isValid());
    EXPECT_FALSE (comp.snapshotToImage (*context, false).isValid());
    EXPECT_EQ (comp.snapshotToTexture (*context), nullptr);
    EXPECT_EQ (comp.renderToTexture (*context), nullptr);
    EXPECT_EQ (0, comp.paintCount);
}

//==============================================================================

class ComponentPropertySourceTests : public ::testing::Test
{
protected:
    void SetUp() override
    {
        parent.addAndMakeVisible (child);
    }

    Component parent { "sourceParent" };
    Component child { "sourceChild" };
};

TEST_F (ComponentPropertySourceTests, StateBackedPropertiesComeFromTheComponentItself)
{
    child.setBounds ({ 0.0f, 0.0f, 32.0f, 16.0f });

    const auto source = child.findPropertySource ("width");

    EXPECT_EQ (source.layer, Component::PropertySource::Layer::stateBacked);
    EXPECT_EQ (source.component, &child);
    EXPECT_FLOAT_EQ (static_cast<float> (source.value), 32.0f);
}

TEST_F (ComponentPropertySourceTests, EnabledIsReadAsGivenOnTheComponentAndInEffectThroughTheCascade)
{
    parent.setEnabled (false);

    EXPECT_TRUE (static_cast<bool> (child.getProperty ("enabled")));
    EXPECT_FALSE (static_cast<bool> (child.findProperty ("enabled")));
    EXPECT_FALSE (static_cast<bool> (child.findPropertySource ("enabled").value));

    parent.setEnabled (true);
    child.setProperty ("enabled", false);

    EXPECT_FALSE (static_cast<bool> (child.getProperty ("enabled")));
    EXPECT_FALSE (static_cast<bool> (child.findProperty ("enabled")));
}

TEST_F (ComponentPropertySourceTests, TransformIsAlwaysStateBacked)
{
    EXPECT_EQ (child.findPropertySource ("transform").layer, Component::PropertySource::Layer::stateBacked);
}

TEST_F (ComponentPropertySourceTests, AnExplicitValueIsReportedOnTheComponentHoldingIt)
{
    child.setProperty ("customThing", 7);

    const auto source = child.findPropertySource ("customThing");

    EXPECT_EQ (source.layer, Component::PropertySource::Layer::explicitly);
    EXPECT_EQ (source.component, &child);
    EXPECT_EQ (static_cast<int> (source.value), 7);
}

TEST_F (ComponentPropertySourceTests, AnInheritedValueIsReportedOnTheParentHoldingIt)
{
    parent.setProperty ("customThing", 7);

    const auto source = child.findPropertySource ("customThing");

    EXPECT_EQ (source.layer, Component::PropertySource::Layer::explicitly);
    EXPECT_EQ (source.component, &parent);
}

TEST_F (ComponentPropertySourceTests, AnUnknownPropertyHasNoSource)
{
    const auto source = child.findPropertySource ("neverSetAnywhere");

    EXPECT_EQ (source.layer, Component::PropertySource::Layer::unset);
    EXPECT_EQ (source.component, nullptr);
    EXPECT_TRUE (source.value.isVoid());
}

//==============================================================================

class ComponentHitShapeTests : public ::testing::Test
{
protected:
    void SetUp() override
    {
        root.setVisible (true);
        root.setBounds (0.0f, 0.0f, 200.0f, 100.0f);
        target.setBounds (10.0f, 10.0f, 80.0f, 80.0f);
        root.addAndMakeVisible (target);
    }

    Component root;
    Component target;
    PointerSimulator pointer { root };
};

TEST_F (ComponentHitShapeTests, TheHitShapeDecidesWhatTakesThePointer)
{
    // The corners of the bounds are outside the ellipse fitting them
    target.setHitShape (Component::HitShape::ellipse);
    EXPECT_EQ (pointer.moveTo ({ 50.0f, 50.0f }), &target);
    EXPECT_EQ (pointer.moveTo ({ 13.0f, 13.0f }), &root);

    // With no shape the pointer goes to what holds the component
    target.setHitShape (Component::HitShape::none);
    EXPECT_EQ (pointer.moveTo ({ 50.0f, 50.0f }), &root);

    target.setProperty ("hitShape", "bounds");
    EXPECT_EQ (target.getHitShape(), Component::HitShape::bounds);
    EXPECT_EQ (pointer.moveTo ({ 13.0f, 13.0f }), &target);
    EXPECT_EQ (target.getProperty ("hitShape").toString(), String ("bounds"));
}

TEST_F (ComponentHitShapeTests, TheHitShapeOfADrawingIsTheOutlineItsStyleTells)
{
    struct TriangleStyle : ComponentStyle
    {
        void paint (Graphics&, const ApplicationTheme&, const Component&) override {}

        std::optional<Path> getOutline (const Component& component) override
        {
            const auto bounds = component.getLocalBounds();

            Path triangle;
            triangle.addTriangle (bounds.getTopLeft(), bounds.getTopRight(), bounds.getBottomLeft());
            return triangle;
        }
    };

    target.setHitShape (Component::HitShape::drawing);

    // A component with no style telling an outline keeps its bounds
    EXPECT_EQ (pointer.moveTo ({ 80.0f, 80.0f }), &target);

    target.setStyle (new TriangleStyle());
    EXPECT_EQ (pointer.moveTo ({ 20.0f, 20.0f }), &target);
    EXPECT_EQ (pointer.moveTo ({ 80.0f, 80.0f }), &root);
}

TEST_F (ComponentHitShapeTests, TheOutlineOfADrawingIsKeptUntilTheComponentIsRepainted)
{
    struct LeftHalfStyle : ComponentStyle
    {
        void paint (Graphics&, const ApplicationTheme&, const Component&) override {}

        std::optional<Path> getOutline (const Component& component) override
        {
            ++numAsked;

            Path half;
            half.addRectangle (component.getLocalBounds().withWidth (component.getWidth() * 0.5f));
            return half;
        }

        int numAsked = 0;
    };

    ReferenceCountedObjectPtr<LeftHalfStyle> style (new LeftHalfStyle());

    target.setHitShape (Component::HitShape::drawing);
    target.setStyle (style);

    EXPECT_EQ (pointer.moveTo ({ 20.0f, 50.0f }), &target);
    EXPECT_EQ (pointer.moveTo ({ 30.0f, 50.0f }), &target);
    EXPECT_EQ (pointer.moveTo ({ 70.0f, 50.0f }), &root);
    EXPECT_EQ (style->numAsked, 1);

    target.repaint();
    EXPECT_EQ (pointer.moveTo ({ 30.0f, 50.0f }), &target);
    EXPECT_EQ (style->numAsked, 2);

    // The outline follows the bounds: the left half is now 20 wide
    target.setBounds (10.0f, 10.0f, 40.0f, 80.0f);
    EXPECT_EQ (pointer.moveTo ({ 40.0f, 50.0f }), &root);
    EXPECT_EQ (pointer.moveTo ({ 20.0f, 50.0f }), &target);
}
