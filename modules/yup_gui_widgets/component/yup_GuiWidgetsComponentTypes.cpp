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

namespace yup
{

void registerGuiWidgetsComponentTypes()
{
    ComponentTypeRegistry::getInstance().registerDefaultTypes ({
        Button::getClassTypeInfo(),
        Label::getClassTypeInfo(),
        Slider::getClassTypeInfo(),
        TextButton::getClassTypeInfo(),
        ToggleButton::getClassTypeInfo(),
        SwitchButton::getClassTypeInfo(),
        ComboBox::getClassTypeInfo(),
        TextEditor::getClassTypeInfo(),
        ProgressBar::getClassTypeInfo(),
        ImageComponent::getClassTypeInfo(),
        ScrollBar::getClassTypeInfo(),
        ListBoxItem::getClassTypeInfo(),
        ListBox::getClassTypeInfo(),
        TreeViewRow::getClassTypeInfo(),
        TreeView::getClassTypeInfo(),
        TreeItemComponent::getClassTypeInfo(),
        Viewport::getClassTypeInfo(),
        TabButton::getClassTypeInfo(),
        TabBar::getClassTypeInfo(),
        TabComponent::getClassTypeInfo(),
        ResizableDivider::getClassTypeInfo(),
        JoystickComponent::getClassTypeInfo(),
    });
}

} // namespace yup
