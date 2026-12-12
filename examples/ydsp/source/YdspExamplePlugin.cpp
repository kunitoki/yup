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

#include <yup_dsp_jit/yup_dsp_jit.h>

// Generated from patch/YdspExample.ydsp when building, by yup_add_ydsp_patch
#include "YdspExample.h"

//==============================================================================
/** The whole plugin: the patch as a processor, with the generic editor a YdspProcessor opens. */
extern "C" yup::AudioProcessor* createPluginProcessor()
{
    return new yup::YdspProcessor (yup::YdspPatch::fromGenerated<YdspExample>(), "YupYdsp");
}
