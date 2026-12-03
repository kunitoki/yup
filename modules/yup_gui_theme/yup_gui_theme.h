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

    ID:                   yup_gui_theme
    vendor:               yup
    version:              2.0.1
    name:                 YUP GUI Theme
    description:          The stock YUP theme and its embedded fonts.
    website:              https://github.com/kunitoki/yup
    license:              ISC

    dependencies:         yup_gui
    optionalDeps:         yup_gui_widgets yup_gui_code yup_gui_dialogs yup_audio_gui
    testDeps:             yup_gui_markup
    providesTheme:        ON

  END_YUP_MODULE_DECLARATION

  ==============================================================================
*/

#pragma once
#define YUP_GUI_THEME_H_INCLUDED

#include <yup_gui/yup_gui.h>

//==============================================================================
/** Config: YUP_EMBED_DEFAULT_THEME_TEXT_SERIF_FONT

    Select if the default theme serif text font should be embedded in the binary. If set to 0, the
    default theme serif text font will be loaded from the system fonts. If set to 1, the default
    theme serif text font will be embedded in the binary. The default is 0, except on Emscripten
    where it is forced to 1.
*/
#ifndef YUP_EMBED_DEFAULT_THEME_TEXT_SERIF_FONT
#define YUP_EMBED_DEFAULT_THEME_TEXT_SERIF_FONT 0
#endif

/** Config: YUP_EMBED_DEFAULT_THEME_TEXT_MONOSPACE_FONT

    Select if the default theme monospace text font should be embedded in the binary. If set to 0,
    the default theme monospace text font will be loaded from the system fonts. If set to 1, the
    default theme monospace text font will be embedded in the binary. The default is 0, except on
    Emscripten where it is forced to 1.
*/
#ifndef YUP_EMBED_DEFAULT_THEME_TEXT_MONOSPACE_FONT
#define YUP_EMBED_DEFAULT_THEME_TEXT_MONOSPACE_FONT 0
#endif

/** Config: YUP_EMBED_DEFAULT_THEME_ICON_FONT

    Select if the default theme icon fonts should be embedded in the binary. If set to 0, the
    default theme icon fonts will be loaded from the system fonts. If set to 1, the default
    theme icon fonts will be embedded in the binary. The default is 1.
*/
#ifndef YUP_EMBED_DEFAULT_THEME_ICON_FONT
#define YUP_EMBED_DEFAULT_THEME_ICON_FONT 1
#endif

//==============================================================================

#if ! YUP_EMBED_DEFAULT_THEME_TEXT_SERIF_FONT && YUP_EMSCRIPTEN
#undef YUP_EMBED_DEFAULT_THEME_TEXT_SERIF_FONT
#define YUP_EMBED_DEFAULT_THEME_TEXT_SERIF_FONT 1
#endif

#if ! YUP_EMBED_DEFAULT_THEME_TEXT_MONOSPACE_FONT && YUP_EMSCRIPTEN
#undef YUP_EMBED_DEFAULT_THEME_TEXT_MONOSPACE_FONT
#define YUP_EMBED_DEFAULT_THEME_TEXT_MONOSPACE_FONT 1
#endif

//==============================================================================

#include "theme_v1/yup_ThemeVersion1.h"
