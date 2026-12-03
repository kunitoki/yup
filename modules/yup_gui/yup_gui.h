/*
  ==============================================================================

   This file is part of the YUP library.
   Copyright (c) 2024 - kunitoki@gmail.com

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

    ID:                   yup_gui
    vendor:               yup
    version:              2.0.1
    name:                 YUP Graphical User Interface
    description:          The essential set of basic YUP user interface.
    website:              https://github.com/kunitoki/yup
    license:              ISC

    dependencies:         yup_events yup_data_model yup_graphics rive
    testDeps:             yup_gui_widgets yup_gui_code yup_gui_theme yup_gui_markup
    appleFrameworks:      Metal
    linuxLibs:            X11
    shaderDirectory:      effects
    shaderBundles:        ComponentBlurEffect
                          ComponentColorMatrixEffect

  END_YUP_MODULE_DECLARATION

  ==============================================================================
*/

#pragma once
#define YUP_GUI_H_INCLUDED

#include <yup_events/yup_events.h>
#include <yup_data_model/yup_data_model.h>
#include <yup_graphics/yup_graphics.h>

#include <rive/rive.h>

//==============================================================================
/** Config: YUP_ENABLE_COMPONENT_PAINT_DEBUGGING

    Enable repaint debugging for components.
*/
#ifndef YUP_ENABLE_COMPONENT_PAINT_DEBUGGING
#define YUP_ENABLE_COMPONENT_PAINT_DEBUGGING 0
#endif

//==============================================================================
/** Config: YUP_ENABLE_GUI_WINDOWING_LOGGING

    Enable logging of windowing events like movement, resizes, mouse interactions.
*/
#ifndef YUP_ENABLE_GUI_WINDOWING_LOGGING
#define YUP_ENABLE_GUI_WINDOWING_LOGGING 0
#endif

//==============================================================================
/** Config: YUP_ENABLE_GUI_POPUPMENU_LOGGING

    Enable logging of PopupMenu events like hover, submenu show/hide, mouse enter/exit.
    Set to 1 to enable, 0 to disable. Off by default.
*/
#ifndef YUP_ENABLE_GUI_POPUPMENU_LOGGING
#define YUP_ENABLE_GUI_POPUPMENU_LOGGING 0
#endif

//==============================================================================

#include <array>
#include <atomic>
#include <optional>
#include <tuple>
#include <unordered_map>

//==============================================================================

#include "profiling/yup_PaintProfileSample.h"
#include "profiling/yup_PaintProfileStats.h"

//==============================================================================

#include "application/yup_Application.h"
#include "keyboard/yup_KeyModifiers.h"
#include "keyboard/yup_KeyPress.h"
#include "keyboard/yup_TextInputTarget.h"
#include "mouse/yup_MouseEvent.h"
#include "mouse/yup_MouseCursor.h"
#include "mouse/yup_MouseWheelData.h"
#include "mouse/yup_GestureEvent.h"
#include "mouse/yup_GestureRecognizer.h"
#include "mouse/yup_MouseListener.h"
#include "mouse/yup_GestureListener.h"
#include "mouse/yup_KineticScroller.h"
#include "clipboard/yup_SystemClipboard.h"
#include "desktop/yup_Screen.h"
#include "desktop/yup_DesktopInputFilter.h"
#include "desktop/yup_Desktop.h"
#include "component/yup_ComponentNative.h"
#include "effects/yup_ComponentEffect.h"
#include "effects/yup_BlurEffect.h"
#include "effects/yup_DropShadowEffect.h"
#include "effects/yup_GlowEffect.h"
#include "effects/yup_ColorMatrixEffect.h"
#include "effects/yup_FilterEffect.h"
#include "effects/yup_ComponentEffectRegistry.h"
#include "themes/yup_ThemePalette.h"
#include "themes/yup_TextLayoutCache.h"
#include "themes/yup_TextSizeCache.h"
#include "component/yup_ComponentStyle.h"
#include "component/yup_ComponentPaintMetrics.h"
#include "component/yup_ComponentListener.h"
#include "component/yup_ComponentProperty.h"
#include "component/yup_ComponentSignal.h"
#include "component/yup_ComponentPart.h"
#include "component/yup_Component.h"
#include "component/yup_FrameAttachment.h"
#include "mouse/yup_PointerSimulator.h"
#include "component/yup_ComponentTypeInfo.h"
#include "component/yup_ComponentTypeRegistry.h"
#include "effects/yup_ShaderProperty.h"
#include "effects/yup_ShaderEffect.h"
#include "drawing/yup_DrawingScope.h"
#include "drawing/yup_PropertyFunctions.h"
#include "drawing/yup_PropertyExpression.h"
#include "drawing/yup_DrawingStyle.h"
#include "binding/yup_BindingProvider.h"
#include "binding/yup_DataTreeBindingProvider.h"
#include "binding/yup_BindingModel.h"
#include "binding/yup_DependencyObserver.h"
#include "binding/yup_BindingGraph.h"
#include "component/yup_ComponentDocument.h"
#include "styling/yup_StyleState.h"
#include "styling/yup_StyleAnimator.h"
#include "styling/yup_StyleSelector.h"
#include "styling/yup_StyleSheet.h"
#include "styling/yup_StyleContext.h"
#include "dragdrop/yup_DragAndDropData.h"
#include "dragdrop/yup_DragAndDropTarget.h"
#include "dragdrop/yup_NativeDragAndDrop.h"
#include "dragdrop/yup_DragImageComponent.h"
#include "dragdrop/yup_DragAndDropSource.h"
#include "dragdrop/yup_DragAndDropManager.h"
#include "menus/yup_PopupMenu.h"
#include "menus/yup_MenuComponent.h"
#include "windowing/yup_ResizableCorner.h"
#include "windowing/yup_DocumentWindow.h"

//==============================================================================

#include "layout/yup_LayoutDistribution.h"
#include "layout/yup_FlexItem.h"
#include "layout/yup_FlexBox.h"
#include "layout/yup_GridItem.h"
#include "layout/yup_Grid.h"
#include "layout/yup_StackLayout.h"
#include "layout/yup_LayoutComponent.h"
#include "layout/yup_FlexBoxComponent.h"
#include "layout/yup_GridComponent.h"
#include "layout/yup_StackComponent.h"
#include "layout/yup_WindowComponent.h"

//==============================================================================

#include "profiling/yup_PaintProfiler.h"

//==============================================================================

#include "native/yup_WindowingHelpers.h"

//==============================================================================

#include "themes/yup_ApplicationTheme.h"
#include "themes/yup_ThemeIcons.h"
