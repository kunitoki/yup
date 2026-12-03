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

    ID:                   yup_audio_mpe
    vendor:               yup
    version:              2.0.1
    name:                 YUP Audio MPE
    description:          MIDI Polyphonic Expression zones, instruments and synthesisers.
    website:              https://github.com/kunitoki/yup
    license:              ISC

    dependencies:         yup_audio_basics

  END_YUP_MODULE_DECLARATION

  ==============================================================================
*/

#pragma once
#define YUP_AUDIO_MPE_H_INCLUDED

#include <yup_audio_basics/yup_audio_basics.h>

//==============================================================================

#include "mpe/yup_MPEValue.h"
#include "mpe/yup_MPENote.h"
#include "mpe/yup_MPEZoneLayout.h"
#include "mpe/yup_MPEInstrument.h"
#include "mpe/yup_MPEMessages.h"
#include "mpe/yup_MPESynthesiserBase.h"
#include "mpe/yup_MPESynthesiserVoice.h"
#include "mpe/yup_MPESynthesiser.h"
#include "mpe/yup_MPEUtils.h"
