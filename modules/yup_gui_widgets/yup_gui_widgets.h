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

/*
  ==============================================================================

  BEGIN_YUP_MODULE_DECLARATION

    ID:                   yup_gui_widgets
    vendor:               yup
    version:              2.0.1
    name:                 YUP GUI Widgets
    description:          The YUP widgets, buttons, text editing, lists, trees, tabs and scrolling.
    website:              https://github.com/kunitoki/yup
    license:              ISC

    dependencies:         yup_gui
    testDeps:             yup_gui_theme yup_gui_markup

  END_YUP_MODULE_DECLARATION

  ==============================================================================
*/

#pragma once
#define YUP_GUI_WIDGETS_H_INCLUDED

#include <yup_gui/yup_gui.h>

//==============================================================================

#include "buttons/yup_Button.h"
#include "buttons/yup_TextButton.h"
#include "buttons/yup_ToggleButton.h"
#include "buttons/yup_SwitchButton.h"
#include "buttons/yup_ImageButton.h"
#include "text/yup_TextEditor.h"
#include "text/yup_InPlaceTextEditor.h"
#include "text/yup_Label.h"
#include "controls/yup_Slider.h"
#include "controls/yup_ComboBox.h"
#include "containers/yup_ScrollBar.h"
#include "containers/yup_Viewport.h"
#include "display/yup_ProgressBar.h"
#include "display/yup_ImageComponent.h"
#include "containers/yup_ResizableDivider.h"
#include "controls/yup_JoystickComponent.h"
#include "lists/yup_ListBoxItem.h"
#include "lists/yup_ListBox.h"
#include "trees/yup_TreeViewItem.h"
#include "trees/yup_TreeViewRow.h"
#include "trees/yup_TreeView.h"
#include "trees/yup_DataTreeViewItem.h"
#include "tabs/yup_TabButton.h"
#include "tabs/yup_TabBar.h"
#include "tabs/yup_TabComponent.h"
#include "trees/yup_TreeItemComponent.h"
#include "component/yup_GuiWidgetsComponentTypes.h"
