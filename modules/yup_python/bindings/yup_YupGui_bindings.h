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

#pragma once

#if ! YUP_MODULE_AVAILABLE_yup_gui
#error This binding file requires adding the yup_gui module in the project
#else
#include <yup_gui/yup_gui.h>
#endif

#include "yup_YupCore_bindings.h"

#include "../scripting/yup_ScriptBindings.h"

#define YUP_PYTHON_INCLUDE_PYBIND11_FUNCTIONAL
#define YUP_PYTHON_INCLUDE_PYBIND11_IOSTREAM
#define YUP_PYTHON_INCLUDE_PYBIND11_OPERATORS
#include "../utilities/yup_PyBind11Includes.h"
#include "../pybind11/trampoline_self_life_support.h"

#include <atomic>
#include <cstddef>
#include <exception>
#include <functional>
#include <map>
#include <memory>
#include <typeinfo>
#include <vector>
#include <utility>

// =================================================================================================

namespace PYBIND11_NAMESPACE
{

// In the header: every file that hands a Component to Python has to convert it the same way
template <>
struct polymorphic_type_hook<yup::Component>
{
    static const void* get (const yup::Component* src, const std::type_info*& type)
    {
        if (src == nullptr)
            return src;

        auto& map = yup::Bindings::getComponentTypeMap();
        auto demangledName = yup::Helpers::demangleClassName (typeid (*src).name());

        auto it = map.typeMap.find (demangledName);
        if (it != map.typeMap.end())
            return it->second (src, type);

        return src;
    }
};

} // namespace PYBIND11_NAMESPACE

namespace yup::Bindings
{

// =================================================================================================

void registerYupGuiBindings (pybind11::module_& m);

// =================================================================================================

/** Reports an exception that escaped into one of the YUP dispatch loops or worker threads.

    This is the single entry point behind PyYUPApplication::unhandledException, and it never
    throws: every caller is a YUP_CATCH_EXCEPTION handler running inside a C or Objective-C frame
    (an SDL event watch, a CFRunLoop timer, the render thread loop), where letting an exception
    escape leaves the platform locks in an unrecoverable state.

    When called from a thread other than the message thread it never acquires the GIL, and marshals
    the reporting to the message thread instead. The message thread can be holding the GIL while it
    joins the calling thread - tearing a window down joins the render thread - so acquiring the GIL
    here would deadlock the two threads against each other.

    That is necessary but not sufficient: the caller's catch handler still destroys the exception on
    the throwing thread, and pybind11's deleter takes the GIL when that was the last reference. The
    matching half of the fix is PyComponent's destructor, which releases the GIL across the join.

    @param application    The application to report to, may be nullptr.
    @param ex             The exception being reported, may be nullptr for unknown exceptions.
    @param sourceFilename The name of the file the exception was caught in.
    @param lineNumber     The line the exception was caught at.
*/
void reportUnhandledException (yup::YUPApplication* application,
                               const std::exception* ex,
                               const yup::String& sourceFilename,
                               int lineNumber) noexcept;

// =================================================================================================

struct Options
{
    std::atomic_bool catchExceptionsAndContinue = false;
    std::atomic_bool caughtKeyboardInterrupt = false;
    std::atomic_int messageManagerGranularityMilliseconds = 200;
};

Options& globalOptions() noexcept;

// =================================================================================================

struct PyYUPApplication : yup::YUPApplication
{
    yup::String getApplicationName() override
    {
        PYBIND11_OVERRIDE_PURE (yup::String, yup::YUPApplication, getApplicationName);
    }

    yup::String getApplicationVersion() override
    {
        PYBIND11_OVERRIDE_PURE (yup::String, yup::YUPApplication, getApplicationVersion);
    }

    bool moreThanOneInstanceAllowed() override
    {
        PYBIND11_OVERRIDE (bool, yup::YUPApplication, moreThanOneInstanceAllowed);
    }

    void initialise (const yup::String& commandLineParameters) override
    {
        PYBIND11_OVERRIDE_PURE (void, yup::YUPApplication, initialise, commandLineParameters);
    }

    void shutdown() override
    {
        PYBIND11_OVERRIDE_PURE (void, yup::YUPApplication, shutdown);
    }

    void anotherInstanceStarted (const yup::String& commandLine) override
    {
        PYBIND11_OVERRIDE (void, yup::YUPApplication, anotherInstanceStarted, commandLine);
    }

    void systemRequestedQuit() override
    {
        PYBIND11_OVERRIDE (void, yup::YUPApplication, systemRequestedQuit);
    }

    void suspended() override
    {
        PYBIND11_OVERRIDE (void, yup::YUPApplication, suspended);
    }

    void resumed() override
    {
        PYBIND11_OVERRIDE (void, yup::YUPApplication, resumed);
    }

    void unhandledException (const std::exception* ex, const yup::String& sourceFilename, int lineNumber) override
    {
        reportUnhandledException (this, ex, sourceFilename, lineNumber);
    }

    void memoryWarningReceived() override
    {
        PYBIND11_OVERRIDE (void, yup::YUPApplication, memoryWarningReceived);
    }

    bool backButtonPressed() override
    {
        PYBIND11_OVERRIDE (bool, yup::YUPApplication, backButtonPressed);
    }
};

// =================================================================================================

template <class Base = yup::MouseListener>
struct PyMouseListener : Base, pybind11::trampoline_self_life_support
{
    using Base::Base;

    void mouseMove (const yup::MouseEvent& event) override
    {
        PYBIND11_OVERRIDE (void, Base, mouseMove, event);
    }

    void mouseEnter (const yup::MouseEvent& event) override
    {
        {
            pybind11::gil_scoped_acquire gil;

            if (pybind11::function override_ = pybind11::get_override (static_cast<Base*> (this), "mouseEnter"))
            {
                override_ (event);
                return;
            }
        }

        //if constexpr (! std::is_same_v<Base, yup::TooltipWindow>)
        //    Base::mouseEnter (event);
    }

    void mouseExit (const yup::MouseEvent& event) override
    {
        {
            pybind11::gil_scoped_acquire gil;

            if (pybind11::function override_ = pybind11::get_override (static_cast<Base*> (this), "mouseExit"))
            {
                override_ (event);
                return;
            }
        }

        //if constexpr (! std::is_same_v<Base, yup::TooltipWindow>)
        //    Base::mouseExit (event);
    }

    void mouseDown (const yup::MouseEvent& event) override
    {
        {
            pybind11::gil_scoped_acquire gil;

            if (pybind11::function override_ = pybind11::get_override (static_cast<Base*> (this), "mouseDown"))
            {
                override_ (event);
                return;
            }
        }

        //if constexpr (! std::is_same_v<Base, yup::TooltipWindow>)
        //    Base::mouseDown (event);
    }

    void mouseDrag (const yup::MouseEvent& event) override
    {
        PYBIND11_OVERRIDE (void, Base, mouseDrag, event);
    }

    void mouseUp (const yup::MouseEvent& event) override
    {
        PYBIND11_OVERRIDE (void, Base, mouseUp, event);
    }

    void mouseDoubleClick (const yup::MouseEvent& event) override
    {
        PYBIND11_OVERRIDE (void, Base, mouseDoubleClick, event);
    }

    bool mouseWheel (const yup::MouseEvent& event, const yup::MouseWheelData& wheel) override
    {
        {
            pybind11::gil_scoped_acquire gil;

            if (pybind11::function override_ = pybind11::get_override (static_cast<Base*> (this), "mouseWheel"))
            {
                return override_ (event, wheel).cast<bool>();
            }
        }

        return Base::mouseWheel (event, wheel);
    }
};

// =================================================================================================

/** Gesture overrides shared by the GestureListener and Component trampolines. */
template <class Base = yup::GestureListener>
struct PyGestureListener : Base
{
    using Base::Base;

    void gestureTap (const yup::GestureEvent& event) override
    {
        PYBIND11_OVERRIDE (void, Base, gestureTap, event);
    }

    void gestureLongPress (const yup::GestureEvent& event) override
    {
        PYBIND11_OVERRIDE (void, Base, gestureLongPress, event);
    }

    void gesturePinch (const yup::GestureEvent& event) override
    {
        PYBIND11_OVERRIDE (void, Base, gesturePinch, event);
    }

    void gestureRotate (const yup::GestureEvent& event) override
    {
        PYBIND11_OVERRIDE (void, Base, gestureRotate, event);
    }

    void gesturePan (const yup::GestureEvent& event) override
    {
        PYBIND11_OVERRIDE (void, Base, gesturePan, event);
    }

    void gestureSwipe (const yup::GestureEvent& event) override
    {
        PYBIND11_OVERRIDE (void, Base, gestureSwipe, event);
    }
};

struct PyGestureListenerTrampoline : PyGestureListener<>, pybind11::trampoline_self_life_support
{
};

// =================================================================================================

/** Trampoline for TextInputTarget, whose getTextInputRect() is pure virtual. */
template <class Base = yup::TextInputTarget>
struct PyTextInputTarget : Base
{
    using Base::Base;

    yup::Rectangle<float> getTextInputRect() const override
    {
        PYBIND11_OVERRIDE_PURE (yup::Rectangle<float>, Base, getTextInputRect);
    }
};

// =================================================================================================

/** Trampoline for ComponentListener, so a Python subclass receives component lifecycle events. */
template <class Base = yup::ComponentListener>
struct PyComponentListener : Base
{
    using Base::Base;

    void componentMoved (yup::Component& component) override
    {
        PYBIND11_OVERRIDE (void, Base, componentMoved, component);
    }

    void componentResized (yup::Component& component) override
    {
        PYBIND11_OVERRIDE (void, Base, componentResized, component);
    }

    void componentVisibilityChanged (yup::Component& component) override
    {
        PYBIND11_OVERRIDE (void, Base, componentVisibilityChanged, component);
    }

    void componentChildrenChanged (yup::Component& component) override
    {
        PYBIND11_OVERRIDE (void, Base, componentChildrenChanged, component);
    }

    void componentParentHierarchyChanged (yup::Component& component) override
    {
        PYBIND11_OVERRIDE (void, Base, componentParentHierarchyChanged, component);
    }

    void componentBeingDeleted (yup::Component& component) override
    {
        PYBIND11_OVERRIDE (void, Base, componentBeingDeleted, component);
    }

    void componentPaintCompleted (yup::Component& component, const yup::ComponentPaintMetrics& metrics) override
    {
        PYBIND11_OVERRIDE (void, Base, componentPaintCompleted, component, metrics);
    }
};

// =================================================================================================

/** Trampoline for ComponentEffect, whose apply() is pure virtual. */
template <class Base = yup::ComponentEffect>
struct PyComponentEffect : Base
{
    using Base::Base;

    void apply (yup::Graphics& g, yup::GpuTexture::Ptr inputTexture, yup::Rectangle<float> bounds) override
    {
        PYBIND11_OVERRIDE_PURE (void, Base, apply, g, inputTexture, bounds);
    }

    bool isActive() const override
    {
        PYBIND11_OVERRIDE (bool, Base, isActive);
    }

    void releaseResources() override
    {
        PYBIND11_OVERRIDE (void, Base, releaseResources);
    }

    std::optional<yup::Point<float>> displayToContent (yup::Point<float> displayPoint, yup::Rectangle<float> bounds) const override
    {
        PYBIND11_OVERRIDE (std::optional<yup::Point<float>>, Base, displayToContent, displayPoint, bounds);
    }

    std::optional<yup::Point<float>> contentToDisplay (yup::Point<float> contentPoint, yup::Rectangle<float> bounds) const override
    {
        PYBIND11_OVERRIDE (std::optional<yup::Point<float>>, Base, contentToDisplay, contentPoint, bounds);
    }
};

// =================================================================================================

template <class Base = yup::Component>
struct PyComponent : PyGestureListener<PyMouseListener<Base>>
{
    using PyGestureListener<PyMouseListener<Base>>::PyGestureListener;

    ~PyComponent()
    {
        if (! Base::isOnDesktop() || MessageManager::getInstanceWithoutCreating() == nullptr)
            return;

        pybind11::gil_scoped_release release;

        Base::removeFromDesktop();
    }

    void setTitle (const yup::String& newName) override
    {
        PYBIND11_OVERRIDE (void, Base, setTitle, newName);
    }

    void setVisible (bool shouldBeVisible) override
    {
        PYBIND11_OVERRIDE (void, Base, setVisible, shouldBeVisible);
    }

    void attachedToNative() override
    {
        PYBIND11_OVERRIDE (void, Base, attachedToNative);
    }

    void detachedFromNative() override
    {
        PYBIND11_OVERRIDE (void, Base, detachedFromNative);
    }

    void displayChanged() override
    {
        PYBIND11_OVERRIDE (void, Base, displayChanged);
    }

    void contentScaleChanged (float dpiScale) override
    {
        PYBIND11_OVERRIDE (void, Base, contentScaleChanged, dpiScale);
    }

    void opacityChanged() override
    {
        PYBIND11_OVERRIDE (void, Base, opacityChanged);
    }

    void transformChanged() override
    {
        PYBIND11_OVERRIDE (void, Base, transformChanged);
    }

    void visibilityChanged() override
    {
        PYBIND11_OVERRIDE (void, Base, visibilityChanged);
    }

    void userTriedToCloseWindow() override
    {
        PYBIND11_OVERRIDE (void, Base, userTriedToCloseWindow);
    }

    //void minimisationStateChanged(bool isNowMinimised) override
    //{
    //    PYBIND11_OVERRIDE (void, Base, minimisationStateChanged, isNowMinimised);
    //}

    //float getDesktopScaleFactor() const override
    //{
    //    PYBIND11_OVERRIDE (float, Base, getDesktopScaleFactor);
    //}

    void parentHierarchyChanged() override
    {
        PYBIND11_OVERRIDE (void, Base, parentHierarchyChanged);
    }

    void childrenChanged() override
    {
        PYBIND11_OVERRIDE (void, Base, childrenChanged);
    }

    void indexInParentChildrenChanged (int oldIndex, int newIndex) override
    {
        PYBIND11_OVERRIDE (void, Base, indexInParentChildrenChanged, oldIndex, newIndex);
    }

    bool hitTest (float x, float y) override
    {
        PYBIND11_OVERRIDE (bool, Base, hitTest, x, y);
    }

    std::optional<yup::Point<float>> getChildPointFromLocal (const yup::Component& child, yup::Point<float> localPoint) const override
    {
        PYBIND11_OVERRIDE (std::optional<yup::Point<float>>, Base, getChildPointFromLocal, child, localPoint);
    }

    std::optional<yup::Point<float>> getLocalPointFromChild (const yup::Component& child, yup::Point<float> childPoint) const override
    {
        PYBIND11_OVERRIDE (std::optional<yup::Point<float>>, Base, getLocalPointFromChild, child, childPoint);
    }

    //void lookAndFeelChanged() override
    //{
    //    PYBIND11_OVERRIDE (void, Base, lookAndFeelChanged);
    //}

    void enablementChanged() override
    {
        PYBIND11_OVERRIDE (void, Base, enablementChanged);
    }

    void safeAreaChanged() override
    {
        PYBIND11_OVERRIDE (void, Base, safeAreaChanged);
    }

    void paint (yup::Graphics& g) override
    {
        {
            pybind11::gil_scoped_acquire gil;

            if (pybind11::function override_ = pybind11::get_override (static_cast<const Base*> (this), "paint"); override_)
            {
                override_ (std::addressof (g));
                return;
            }
        }

        //if constexpr (! std::is_same_v<Base, yup::TooltipWindow>)
        //    Base::paint (g);
    }

    void paintOverChildren (yup::Graphics& g) override
    {
        {
            pybind11::gil_scoped_acquire gil;

            if (pybind11::function override_ = pybind11::get_override (static_cast<const Base*> (this), "paintOverChildren"); override_)
            {
                override_ (std::addressof (g));
                return;
            }
        }

        Base::paintOverChildren (g);
    }

    void styleChanged() override
    {
        PYBIND11_OVERRIDE (void, Base, styleChanged);
    }

    bool keyDown (const yup::KeyPress& key, const Point<float>& position) override
    {
        PYBIND11_OVERRIDE (bool, Base, keyDown, key, position);
    }

    bool keyUp (const yup::KeyPress& key, const Point<float>& position) override
    {
        PYBIND11_OVERRIDE (bool, Base, keyUp, key, position);
    }

    void textInput (const String& text) override
    {
        PYBIND11_OVERRIDE (void, Base, textInput, text);
    }

    bool keyStateChanged (const yup::KeyPress& key, bool isDown) override
    {
        PYBIND11_OVERRIDE (bool, Base, keyStateChanged, key, isDown);
    }

    void modifierKeysChanged (const yup::KeyModifiers& modifiers) override
    {
        PYBIND11_OVERRIDE (void, Base, modifierKeysChanged, modifiers);
    }

    void focusGained() override
    {
        PYBIND11_OVERRIDE (void, Base, focusGained);
    }

    void focusLost() override
    {
        PYBIND11_OVERRIDE (void, Base, focusLost);
    }

    void focusOfChildComponentChanged (yup::Component* child, yup::FocusChangeType cause) override
    {
        PYBIND11_OVERRIDE (void, Base, focusOfChildComponentChanged, child, cause);
    }

    void resized() override
    {
        PYBIND11_OVERRIDE (void, Base, resized);
    }

    void moved() override
    {
        PYBIND11_OVERRIDE (void, Base, moved);
    }

    void childBoundsChanged (yup::Component* child) override
    {
        PYBIND11_OVERRIDE (void, Base, childBoundsChanged, child);
    }

    void parentSizeChanged() override
    {
        PYBIND11_OVERRIDE (void, Base, parentSizeChanged);
    }

    //void broughtToFront() override
    //{
    //    PYBIND11_OVERRIDE (void, Base, broughtToFront);
    //}

    //void colourChanged () override
    //{
    //    PYBIND11_OVERRIDE (void, Base, colourChanged);
    //}
};

// ============================================================================================

template <class Base = yup::DragAndDropTargetComponent>
struct PyDragAndDropTargetComponent : PyComponent<Base>
{
    using PyComponent<Base>::PyComponent;

    bool isInterestedInDragSource (const yup::DragAndDropSourceDetails& details) override
    {
        PYBIND11_OVERRIDE (bool, Base, isInterestedInDragSource, details);
    }

    void itemDragEnter (const yup::DragAndDropSourceDetails& details) override
    {
        PYBIND11_OVERRIDE (void, Base, itemDragEnter, details);
    }

    void itemDragMove (const yup::DragAndDropSourceDetails& details) override
    {
        PYBIND11_OVERRIDE (void, Base, itemDragMove, details);
    }

    void itemDragExit (const yup::DragAndDropSourceDetails& details) override
    {
        PYBIND11_OVERRIDE (void, Base, itemDragExit, details);
    }

    bool itemDropped (const yup::DragAndDropSourceDetails& details) override
    {
        PYBIND11_OVERRIDE (bool, Base, itemDropped, details);
    }
};

// ============================================================================================

/** Trampoline for the drag source mixin. Unlike DragAndDropTarget, which carries its trampoline on
    DragAndDropTargetComponent, there is no convenience source component, so the mixin itself has to
    forward: a Python class deriving from Component and DragAndDropSource gets its virtuals called.

    It derives from pybind11::trampoline_self_life_support directly instead of through a PyComponent
    chain, which is what keeps the Python wrapper alive while C++ owns the object. The target
    trampoline inherits that support from PyComponent; this one has nowhere else to get it from, and
    py::smart_holder rejects a trampoline without it. */
template <class Base = yup::DragAndDropSource>
struct PyDragAndDropSource : Base, pybind11::trampoline_self_life_support
{
    using Base::Base;

    void dragOperationStarted (const yup::DragAndDropData& data) override
    {
        PYBIND11_OVERRIDE (void, Base, dragOperationStarted, data);
    }

    void dragOperationEnded (const yup::DragAndDropData& data, yup::DragAndDropAction performed) override
    {
        PYBIND11_OVERRIDE (void, Base, dragOperationEnded, data, performed);
    }
};

// ============================================================================================

template <class Base = yup::DocumentWindow>
struct PyDocumentWindow : PyComponent<Base>
{
    using PyComponent<Base>::PyComponent;

    //void closeButtonPressed() override
    //{
    //    PYBIND11_OVERRIDE (void, Base, closeButtonPressed);
    //}

    //void minimiseButtonPressed() override
    //{
    //    PYBIND11_OVERRIDE (void, Base, minimiseButtonPressed);
    //}

    //void maximiseButtonPressed() override
    //{
    //    PYBIND11_OVERRIDE (void, Base, maximiseButtonPressed);
    //}

    void userTriedToCloseWindow() override
    {
        PYBIND11_OVERRIDE (void, Base, userTriedToCloseWindow);
    }
};

// ============================================================================================

template <class Base = yup::Button>
struct PyButton : PyComponent<Base>
{
    using PyComponent<Base>::PyComponent;

    void paintButton (yup::Graphics& g) override
    {
        PYBIND11_OVERRIDE_PURE (void, Base, paintButton, g);
    }
};

// ============================================================================================

template <class Base = yup::Slider>
struct PySlider : PyComponent<Base>
{
    using PyComponent<Base>::PyComponent;

    void valueChanged() override
    {
        PYBIND11_OVERRIDE (void, Base, valueChanged);
    }

    void minValueChanged() override
    {
        PYBIND11_OVERRIDE (void, Base, minValueChanged);
    }

    void maxValueChanged() override
    {
        PYBIND11_OVERRIDE (void, Base, maxValueChanged);
    }
};

// ============================================================================================

template <class Base = yup::ProgressBar>
struct PyProgressBar : PyComponent<Base>
{
    using PyComponent<Base>::PyComponent;

    void progressChanged() override
    {
        PYBIND11_OVERRIDE (void, Base, progressChanged);
    }
};

// ============================================================================================

template <class Base = yup::SwitchButton>
struct PySwitchButton : PyButton<Base>
{
    using PyButton<Base>::PyButton;

    void toggleStateChanged() override
    {
        PYBIND11_OVERRIDE (void, Base, toggleStateChanged);
    }
};

// ============================================================================================

template <class Base = yup::ComboBox>
struct PyComboBox : PyComponent<Base>
{
    using PyComponent<Base>::PyComponent;

    void selectedItemChanged() override
    {
        PYBIND11_OVERRIDE (void, Base, selectedItemChanged);
    }
};

// ============================================================================================

/** Trampoline for ListBoxModel, which is entirely virtual and is never owned by a ListBox.

    refreshRowComponent is deliberately absent: it hands the ListBox ownership of the row
    component, which pybind11 cannot take away from a Python-owned instance without risking a
    double free. A Python model shows its rows through the built-in item, via getRowText/getRowIcon.
*/
template <class Base = yup::ListBoxModel>
struct PyListBoxModel : Base
{
    // ListBoxModel keeps its own constructor protected, so the trampoline exposes one.
    PyListBoxModel() = default;

    int getNumRows() override
    {
        PYBIND11_OVERRIDE_PURE (int, Base, getNumRows);
    }

    float getRowSize (int rowIndex) override
    {
        PYBIND11_OVERRIDE (float, Base, getRowSize, rowIndex);
    }

    yup::String getRowText (int rowIndex) override
    {
        PYBIND11_OVERRIDE (yup::String, Base, getRowText, rowIndex);
    }

    yup::Image getRowIcon (int rowIndex) override
    {
        PYBIND11_OVERRIDE (yup::Image, Base, getRowIcon, rowIndex);
    }

    void selectedRowsChanged (const yup::Array<int>& selectedRows) override
    {
        PYBIND11_OVERRIDE (void, Base, selectedRowsChanged, selectedRows);
    }

    void rowClicked (int rowIndex, const yup::MouseEvent& event) override
    {
        PYBIND11_OVERRIDE (void, Base, rowClicked, rowIndex, event);
    }

    void rowDoubleClicked (int rowIndex, const yup::MouseEvent& event) override
    {
        PYBIND11_OVERRIDE (void, Base, rowDoubleClicked, rowIndex, event);
    }

    void returnKeyPressed (int currentRow) override
    {
        PYBIND11_OVERRIDE (void, Base, returnKeyPressed, currentRow);
    }

    void deleteKeyPressed (const yup::Array<int>& selectedRows) override
    {
        PYBIND11_OVERRIDE (void, Base, deleteKeyPressed, selectedRows);
    }

    yup::var getDragSourceDescription (const yup::Array<int>& selectedRows) override
    {
        PYBIND11_OVERRIDE (yup::var, Base, getDragSourceDescription, selectedRows);
    }
};

// ============================================================================================

/** Trampoline for TreeViewItem and DataTreeViewItem.

    Items are owned by their parent item or by the TreeView, so Python instances are handed over as
    std::unique_ptr: trampoline_self_life_support keeps the Python object alive while C++ owns it,
    which keeps the overrides reachable. refreshItemComponent is deliberately absent, for the same
    ownership reason as ListBoxModel::refreshRowComponent, and so is DataTreeViewItem::createSubItem.
*/
template <class Base = yup::TreeViewItem>
struct PyTreeViewItem : Base, pybind11::trampoline_self_life_support
{
    using Base::Base;

    bool mightContainSubItems() const override
    {
        PYBIND11_OVERRIDE (bool, Base, mightContainSubItems);
    }

    yup::String getItemText() const override
    {
        PYBIND11_OVERRIDE (yup::String, Base, getItemText);
    }

    yup::Image getItemIcon() const override
    {
        PYBIND11_OVERRIDE (yup::Image, Base, getItemIcon);
    }

    bool hasItemIcon() const override
    {
        PYBIND11_OVERRIDE (bool, Base, hasItemIcon);
    }

    void paintItemIcon (yup::Graphics& g, yup::Rectangle<float> area, bool isSelected) const override
    {
        PYBIND11_OVERRIDE (void, Base, paintItemIcon, g, area, isSelected);
    }

    yup::String getUniqueName() const override
    {
        PYBIND11_OVERRIDE (yup::String, Base, getUniqueName);
    }

    float getItemHeight() const override
    {
        PYBIND11_OVERRIDE (float, Base, getItemHeight);
    }

    void itemOpennessChanged (bool isNowOpen) override
    {
        PYBIND11_OVERRIDE (void, Base, itemOpennessChanged, isNowOpen);
    }

    void itemClicked (const yup::MouseEvent& event) override
    {
        PYBIND11_OVERRIDE (void, Base, itemClicked, event);
    }

    void itemDoubleClicked (const yup::MouseEvent& event) override
    {
        PYBIND11_OVERRIDE (void, Base, itemDoubleClicked, event);
    }

    void itemSelectionChanged (bool isNowSelected) override
    {
        PYBIND11_OVERRIDE (void, Base, itemSelectionChanged, isNowSelected);
    }

    void itemEntered() override
    {
        PYBIND11_OVERRIDE (void, Base, itemEntered);
    }

    void itemExited() override
    {
        PYBIND11_OVERRIDE (void, Base, itemExited);
    }

    yup::var getDragSourceDescription() const override
    {
        PYBIND11_OVERRIDE (yup::var, Base, getDragSourceDescription);
    }

    bool isInterestedInDragSource (const yup::DragAndDropSourceDetails& details) const override
    {
        PYBIND11_OVERRIDE (bool, Base, isInterestedInDragSource, details);
    }

    void itemDropped (const yup::DragAndDropSourceDetails& details, int insertIndex) override
    {
        PYBIND11_OVERRIDE (void, Base, itemDropped, details, insertIndex);
    }
};

// ============================================================================================

/** Trampoline for TextEditor, which implements TextInputTarget's pure virtual.

    The bindings can only declare Component as TextEditor's Python base, so the TextInputTarget
    half is exposed as plain methods on TextEditor, and this override is what routes a Python
    subclass's getTextInputRect back into the text input system.
*/
template <class Base = yup::TextEditor>
struct PyTextEditor : PyComponent<Base>
{
    using PyComponent<Base>::PyComponent;

    yup::Rectangle<float> getTextInputRect() const override
    {
        PYBIND11_OVERRIDE (yup::Rectangle<float>, Base, getTextInputRect);
    }
};

// ============================================================================================

/** Trampoline for BindingProvider, so a Python subclass can be the model of a `.yui` document.

    A provider is never owned by the document it is set on, so it needs no self life support:
    YuiDocument.setModel keeps the Python object alive instead.
*/
template <class Base = yup::BindingProvider>
struct PyBindingProvider : Base
{
    using Base::Base;

    // Protected in BindingProvider, and what a Python subclass reports its changes with.
    using Base::notifyListChanged;
    using Base::notifyValueChanged;

    std::vector<yup::BindingProvider::Property> getProperties() const override
    {
        PYBIND11_OVERRIDE_PURE (std::vector<yup::BindingProvider::Property>, Base, getProperties);
    }

    std::optional<yup::BindingProvider::Property> findProperty (const yup::Identifier& name) const override
    {
        PYBIND11_OVERRIDE (std::optional<yup::BindingProvider::Property>, Base, findProperty, name);
    }

    yup::var getValue (const yup::Identifier& name) const override
    {
        PYBIND11_OVERRIDE_PURE (yup::var, Base, getValue, name);
    }

    void setValue (const yup::Identifier& name, const yup::var& value) override
    {
        PYBIND11_OVERRIDE_PURE (void, Base, setValue, name, value);
    }

    void beginGesture (const yup::Identifier& name) override
    {
        PYBIND11_OVERRIDE (void, Base, beginGesture, name);
    }

    void endGesture (const yup::Identifier& name) override
    {
        PYBIND11_OVERRIDE (void, Base, endGesture, name);
    }

    std::optional<int> getNumItems (const yup::Identifier& list) const override
    {
        PYBIND11_OVERRIDE (std::optional<int>, Base, getNumItems, list);
    }

    // The record is an object the Python provider keeps, only borrowed here. One it does not keep would be gone
    // once this returns: it is kept for it, until the place it was asked for is asked for again
    yup::BindingProvider* getItem (const yup::Identifier& list, int index) override
    {
        pybind11::gil_scoped_acquire gil;

        auto override_ = pybind11::get_override (static_cast<const Base*> (this), "getItem");
        if (! override_)
            return Base::getItem (list, index);

        auto record = override_ (list, index);
        auto* provider = record.is_none() ? nullptr : record.template cast<yup::BindingProvider*>();

        const auto place = std::make_pair (list.toString(), index);

        if (provider != nullptr && record.ref_count() == 1)
            keptRecords[place] = std::move (record);
        else
            keptRecords.erase (place);

        return provider;
    }

    std::optional<yup::String> getTextForValue (const yup::Identifier& name, const yup::var& value) const override
    {
        PYBIND11_OVERRIDE (std::optional<yup::String>, Base, getTextForValue, name, value);
    }

    std::optional<yup::var> getValueForText (const yup::Identifier& name, const yup::String& text) const override
    {
        PYBIND11_OVERRIDE (std::optional<yup::var>, Base, getValueForText, name, text);
    }

private:
    std::map<std::pair<yup::String, int>, pybind11::object> keptRecords;
};

} // namespace yup::Bindings
