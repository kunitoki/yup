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

#ifdef YUP_GUI_DIALOGS_H_INCLUDED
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

#include "yup_gui_dialogs.h"

//==============================================================================

#if YUP_MAC
#import <AppKit/AppKit.h>
#import <Cocoa/Cocoa.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

#include "native/yup_FileChooser_mac.mm"
#include "native/yup_NativeMessageBox_mac.mm"

//==============================================================================

#elif YUP_IOS
#import <UIKit/UIKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

#include "native/yup_FileChooser_ios.mm"
#include "native/yup_NativeMessageBox_ios.mm"

//==============================================================================

#elif YUP_LINUX
#include "native/yup_FileChooser_linux.cpp"
#include "native/yup_NativeMessageBox_linux.cpp"

//==============================================================================

#elif YUP_WINDOWS
#include <commdlg.h>
#include <shobjidl.h>
#include <shlwapi.h>
#include <objbase.h>

#include <thread>

#if ! YUP_DONT_AUTOLINK_TO_WIN32_LIBRARIES
#pragma comment(lib, "shell32.lib")
#endif

#include "native/yup_FileChooser_windows.cpp"
#include "native/yup_NativeMessageBox_windows.cpp"

//==============================================================================

#elif YUP_ANDROID
#include <jni.h>

#include "native/yup_FileChooser_android.cpp"
#include "native/yup_NativeMessageBox_android.cpp"

//==============================================================================

#elif YUP_EMSCRIPTEN
#include <emscripten/emscripten.h>

#include "native/yup_FileChooser_wasm.cpp"
#include "native/yup_NativeMessageBox_wasm.cpp"
#endif

//==============================================================================

#include "dialogs/yup_FileChooser.cpp"
#include "dialogs/yup_DialogWindow.cpp"
#include "dialogs/yup_NativeMessageBox.cpp"
#include "dialogs/yup_GuiDialogsComponentTypes.cpp"
