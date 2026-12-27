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

#ifdef YUP_GUI_H_INCLUDED
/* When you add this cpp file to your project, you mustn't include it in a file where you've
   already included any other headers - just put it inside a file on its own, possibly with your config
   flags preceding it, but don't include anything else. That also includes avoiding any automatic prefix
   header files that the compiler may be using.
*/
#error "Incorrect use of YUP cpp file"
#endif

#define YUP_CORE_INCLUDE_OBJC_HELPERS 1
#define YUP_CORE_INCLUDE_COM_SMART_PTR 1
#define YUP_CORE_INCLUDE_JNI_HELPERS 1
#define YUP_CORE_INCLUDE_NATIVE_HEADERS 1
#define YUP_EVENTS_INCLUDE_WIN32_MESSAGE_WINDOW 1

#include "yup_gui.h"

//==============================================================================

#include <atomic>

//==============================================================================

#include <rive/renderer/render_context.hpp>

//==============================================================================

#include <SDL3/SDL.h>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_system.h>
#include <SDL3/SDL_video.h>
#if YUP_RIVE_USE_VULKAN
#include <SDL3/SDL_vulkan.h>
#endif
#define SDL_MAIN_HANDLED
#include <SDL3/SDL_main.h>

//==============================================================================

#if YUP_APPLE
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>

#if YUP_MAC
#import <AppKit/AppKit.h>
#import <Cocoa/Cocoa.h>

#include "native/yup_Windowing_mac.mm"
#include "native/yup_NativeDragAndDrop_mac.mm"
#endif

#if YUP_IOS
#import <UIKit/UIKit.h>

#include "native/yup_Windowing_ios.mm"
#endif

//==============================================================================

#elif YUP_LINUX
#include <X11/Xlib.h>
#include <X11/Xatom.h>
#include <dlfcn.h>
#include <fcntl.h>

#undef None
#undef KeyPress
#undef SIZEOF

#include "native/yup_Windowing_linux.cpp"
#include "native/yup_NativeDragAndDrop_linux.cpp"

//==============================================================================

#elif YUP_WINDOWS
#if ! YUP_DONT_AUTOLINK_TO_WIN32_LIBRARIES
#pragma comment(lib, "shell32.lib")
#endif

#include "native/yup_Windowing_windows.cpp"
#include "native/yup_NativeDragAndDrop_windows.cpp"

//==============================================================================

#elif YUP_EMSCRIPTEN
#include <emscripten/emscripten.h>
#include <emscripten/html5.h>
#include <emscripten/bind.h>

#include "native/yup_SystemClipboard_emscripten.cpp"
#endif

//==============================================================================

#include "profiling/yup_PaintProfileStats.cpp"
#include "profiling/yup_PaintProfiler.cpp"

//==============================================================================

#include "application/yup_Application.cpp"
#include "desktop/yup_Desktop.cpp"
#include "keyboard/yup_KeyPress.cpp"
#include "keyboard/yup_TextInputTarget.cpp"
#include "mouse/yup_MouseEvent.cpp"
#include "mouse/yup_GestureEvent.cpp"
#include "mouse/yup_GestureRecognizer.cpp"
#include "mouse/yup_MouseCursor.cpp"
#include "mouse/yup_KineticScroller.cpp"
#include "clipboard/yup_SystemClipboard.cpp"
#include "component/yup_GuiParsingHelpers.h"
#include "component/yup_ComponentInputSignals.h"
#include "component/yup_ComponentNative.cpp"
#include "component/yup_ComponentTypeInfo.cpp"
#include "component/yup_ComponentTypeRegistry.cpp"
#include "component/yup_ComponentInputSignals.cpp"
#include "component/yup_Component.cpp"
#include "keyboard/yup_FocusTraversal.cpp"
#include "component/yup_FrameAttachment.cpp"
#include "mouse/yup_PointerSimulator.cpp"
#include "effects/yup_ComponentEffect.cpp"
#include "effects/yup_BlurEffect.cpp"
#include "effects/yup_DropShadowEffect.cpp"
#include "effects/yup_GlowEffect.cpp"
#include "effects/yup_ColorMatrixEffect.cpp"
#include "effects/yup_FilterEffect.cpp"
#include "effects/yup_ComponentEffectRegistry.cpp"
#include "effects/yup_ShaderProperty.cpp"
#include "effects/yup_ShaderEffect.cpp"
#include "drawing/yup_DrawingScope.cpp"
#include "drawing/yup_PropertyFunctions.cpp"
#include "drawing/yup_PropertyExpression.cpp"
#include "drawing/yup_DrawingSourceHelpers.h"
#include "drawing/yup_DrawingStyle.cpp"
#include "binding/yup_DataTreeBindingProvider.cpp"
#include "binding/yup_BindingModel.cpp"
#include "binding/yup_DependencyObserver.cpp"
#include "binding/yup_BindingGraph.cpp"
#include "component/yup_ComponentDocument.cpp"
#include "styling/yup_StyleState.cpp"
#include "styling/yup_StyleAnimator.cpp"
#include "styling/yup_StyleSelector.cpp"
#include "styling/yup_StyleSheet.cpp"
#include "styling/yup_StyleContext.cpp"
#include "dragdrop/yup_DragAndDropData.cpp"
#include "dragdrop/yup_DragAndDropTarget.cpp"
#include "dragdrop/yup_DragImageComponent.cpp"
#include "dragdrop/yup_DragAndDropSource.cpp"
#include "dragdrop/yup_DragAndDropManager.cpp"
#include "dragdrop/yup_NativeDragAndDrop.cpp"
#include "menus/yup_PopupMenu.cpp"
#include "menus/yup_MenuComponent.cpp"
#include "windowing/yup_ResizableCorner.cpp"
#include "windowing/yup_DocumentWindow.cpp"
#include "layout/yup_FlexItem.cpp"
#include "layout/yup_FlexBox.cpp"
#include "layout/yup_GridItem.cpp"
#include "layout/yup_Grid.cpp"
#include "layout/yup_StackLayout.cpp"
#include "layout/yup_LayoutComponent.cpp"
#include "layout/yup_FlexBoxComponent.cpp"
#include "layout/yup_GridComponent.cpp"
#include "layout/yup_StackComponent.cpp"
#include "layout/yup_WindowComponent.cpp"
#include "themes/yup_ThemePalette.cpp"
#include "themes/yup_TextSizeCache.cpp"
#include "themes/yup_ApplicationTheme.cpp"

//==============================================================================

#include "native/yup_WindowingUtilities_sdl.cpp"
#include "native/yup_Windowing_sdl.h"
#include "native/yup_Windowing_sdl.cpp"
#include "native/yup_Desktop_sdl.cpp"
#include "native/yup_Initialisation_sdl.cpp"
