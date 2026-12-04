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

#ifdef YUP_GUI_THEME_H_INCLUDED
/* When you add this cpp file to your project, you mustn't include it in a file where you've
   already included any other headers - just put it inside a file on its own, possibly with your config
   flags preceding it, but don't include anything else. That also includes avoiding any automatic prefix
   header files that the compiler may be using.
*/
#error "Incorrect use of YUP cpp file"
#endif

#include "yup_gui_theme.h"

#if YUP_MODULE_AVAILABLE_yup_gui_widgets
#include <yup_gui_widgets/yup_gui_widgets.h>
#endif

#if YUP_MODULE_AVAILABLE_yup_gui_code
#include <yup_gui_code/yup_gui_code.h>
#endif

#if YUP_MODULE_AVAILABLE_yup_gui_dialogs
#include <yup_gui_dialogs/yup_gui_dialogs.h>
#endif

#if YUP_MODULE_AVAILABLE_yup_audio_gui
#include <yup_audio_gui/yup_audio_gui.h>
#endif

//==============================================================================

#include "theme_v1/yup_ThemeVersion1_Helpers.h"

#if YUP_MODULE_AVAILABLE_yup_gui_widgets
#include "theme_v1/yup_ThemeVersion1_Widgets.cpp"
#endif

#if YUP_MODULE_AVAILABLE_yup_gui_code
#include "theme_v1/yup_ThemeVersion1_Code.cpp"
#endif

#if YUP_MODULE_AVAILABLE_yup_gui_dialogs
#include "theme_v1/yup_ThemeVersion1_Dialogs.cpp"
#endif

#if YUP_MODULE_AVAILABLE_yup_audio_gui
#include "theme_v1/yup_ThemeVersion1_AudioGui.cpp"
#endif

#include "theme_v1/yup_ThemeVersion1.cpp"
#include "theme_v1/yup_ThemeVersion1_Resources.cpp"
