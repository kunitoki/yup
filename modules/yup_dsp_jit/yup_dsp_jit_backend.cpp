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

#ifdef YUP_DSP_JIT_H_INCLUDED
/* When you add this cpp file to your project, you mustn't include it in a file where you've
   already included any other headers - just put it inside a file on its own, possibly with your config
   flags preceding it, but don't include anything else. That also includes avoiding any automatic prefix
   header files that the compiler may be using.
*/
#error "Incorrect use of YUP cpp file"
#endif

#include "yup_dsp_jit.h"

//==============================================================================

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <limits>
#include <initializer_list>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

//==============================================================================

#if YUP_DSP_JIT_ENABLE_COMPILER

// Backend: native emission on every compiler host; installation is native-only.
#include "backend/yup_YdspAsmJitCodegen.cpp"
#include "backend/yup_YdspAsmJitCodegenX64.cpp"
#include "backend/yup_YdspAsmJitCodegenARM64.cpp"
#include "backend/yup_YdspWasmEmitter.cpp"
#include "backend/yup_YdspWasmCodegen.cpp"
#include "backend/yup_YdspKernelSources.inc"
#include "backend/yup_YdspCCodegen.cpp"

#endif // YUP_DSP_JIT_ENABLE_COMPILER
