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

#if ! YUP_MODULE_AVAILABLE_yup_gui_widgets
#error This binding file requires adding the yup_gui_widgets module in the project
#else
#include <yup_gui_widgets/yup_gui_widgets.h>
#endif

#include "yup_YupGui_bindings.h"

namespace yup::Bindings
{

// =================================================================================================

void registerYupGuiWidgetsBindings (pybind11::module_& m);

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

} // namespace yup::Bindings
