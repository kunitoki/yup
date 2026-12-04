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

    ID:                   yup_gui_dialogs
    vendor:               yup
    version:              2.0.1
    name:                 YUP GUI Dialogs
    description:          The YUP dialog window, native file chooser and native message box.
    website:              https://github.com/kunitoki/yup
    license:              ISC

    dependencies:         yup_gui_widgets
    testDeps:             yup_gui_theme
    appleWeakFrameworks:  UniformTypeIdentifiers

  END_YUP_MODULE_DECLARATION

  ==============================================================================
*/

#pragma once
#define YUP_GUI_DIALOGS_H_INCLUDED

#include <yup_gui_widgets/yup_gui_widgets.h>

//==============================================================================

#include "dialogs/yup_FileChooser.h"
#include "dialogs/yup_DialogWindow.h"
#include "dialogs/yup_NativeMessageBox.h"
#include "dialogs/yup_GuiDialogsComponentTypes.h"
