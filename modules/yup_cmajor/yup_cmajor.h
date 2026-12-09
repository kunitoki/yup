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

    ID:                   yup_cmajor
    vendor:               yup
    version:              2.0.1
    name:                 YUP Cmajor
    description:          Runs the C++ generated from Cmajor patches as YUP audio processors.
    website:              https://github.com/kunitoki/yup
    license:              ISC

    dependencies:         yup_audio_processors
    optionalDeps:         yup_audio_gui
    windowsOptions:       /Zc:__cplusplus

  END_YUP_MODULE_DECLARATION

  ==============================================================================
*/

#pragma once
#define YUP_CMAJOR_H_INCLUDED

#include <yup_audio_processors/yup_audio_processors.h>

//==============================================================================

#include <functional>
#include <memory>

//==============================================================================

#include "processor/yup_CmajorProgram.h"
#include "processor/yup_CmajorProcessor.h"
