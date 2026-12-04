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

#ifdef YUP_GUI_WIDGETS_H_INCLUDED
/* When you add this cpp file to your project, you mustn't include it in a file where you've
   already included any other headers - just put it inside a file on its own, possibly with your config
   flags preceding it, but don't include anything else. That also includes avoiding any automatic prefix
   header files that the compiler may be using.
*/
#error "Incorrect use of YUP cpp file"
#endif

#include "yup_gui_widgets.h"

//==============================================================================

#include <yup_gui/drawing/yup_DrawingSourceHelpers.h>

//==============================================================================

#include "buttons/yup_Button.cpp"
#include "buttons/yup_TextButton.cpp"
#include "buttons/yup_ToggleButton.cpp"
#include "buttons/yup_ImageButton.cpp"
#include "buttons/yup_SwitchButton.cpp"
#include "text/yup_TextEditor.cpp"
#include "text/yup_InPlaceTextEditor.cpp"
#include "text/yup_Label.cpp"
#include "controls/yup_Slider.cpp"
#include "controls/yup_ComboBox.cpp"
#include "containers/yup_ScrollBar.cpp"
#include "containers/yup_Viewport.cpp"
#include "display/yup_ProgressBar.cpp"
#include "display/yup_ImageComponent.cpp"
#include "containers/yup_ResizableDivider.cpp"
#include "controls/yup_JoystickComponent.cpp"
#include "lists/yup_RowContentHolder.h"
#include "lists/yup_RowContentHolder.cpp"
#include "lists/yup_ListBoxItem.cpp"
#include "lists/yup_ListBox.cpp"
#include "trees/yup_TreeViewItem.cpp"
#include "trees/yup_TreeViewRow.cpp"
#include "trees/yup_TreeItemComponent.cpp"
#include "trees/yup_TreeView.cpp"
#include "trees/yup_DataTreeViewItem.cpp"
#include "tabs/yup_TabButton.cpp"
#include "tabs/yup_TabBar.cpp"
#include "tabs/yup_TabComponent.cpp"
#include "component/yup_GuiWidgetsComponentTypes.cpp"
