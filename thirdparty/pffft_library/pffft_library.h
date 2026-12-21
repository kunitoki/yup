/*
  ==============================================================================

   This file is part of the YUP library.
   Copyright (c) 2025 - kunitoki@gmail.com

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

    ID:               pffft_library
    vendor:           Julien Pommier & Others
    version:          1.3.2
    name:             A pretty fast FFT and fast convolution with PFFASTCONV
    description:      A pretty fast FFT and fast convolution with PFFASTCONV.
    website:          https://github.com/marton78/pffft
    repository:       https://github.com/marton78/pffft.git
    branch:           74d3570c5f291814454447888ae6bcc4d986b4e3
    submodules:       0
    license:          BSD

    defines:          PFFFT_ENABLE_FLOAT=1 PFFFT_ENABLE_DOUBLE=1 PFFFT_STATIC_DEFINE=1 PFFASTCONV_STATIC_DEFINE=1 _USE_MATH_DEFINES=1
    searchpaths:      include include/pffft

  END_YUP_MODULE_DECLARATION

  ==============================================================================
*/

#pragma once

#include <pffft/pffft.h>
#include <pffft/pffft_double.h>
