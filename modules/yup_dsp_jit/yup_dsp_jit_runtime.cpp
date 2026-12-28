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

#if YUP_MODULE_AVAILABLE_yup_audio_processors && YUP_MODULE_AVAILABLE_yup_audio_gui
#include <yup_audio_gui/yup_audio_gui.h>
#endif

#if YUP_DSP_JIT_ENABLE_COMPILER
#include <yup_module_resources/yup_dsp_jit.h>
#endif

//==============================================================================

#if YUP_EMSCRIPTEN
#include <emscripten/emscripten.h>
#endif

//==============================================================================

#include <algorithm>
#include <cmath>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <limits>
#include <initializer_list>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

//==============================================================================

// Kernels: wasm backend and runtime support
#if YUP_EMSCRIPTEN
#include "native/yup_YdspWasmRuntime_emscripten.cpp"
#endif

// Runtime: the realtime graph
#include "runtime/yup_YdspStreamConnection.cpp"
#include "runtime/yup_YdspRateConverter.cpp"
#include "runtime/yup_YdspVoiceGroup.cpp"
#include "runtime/yup_YdspParameterBank.cpp"
#include "runtime/yup_YdspEventRouter.cpp"
#include "runtime/yup_YdspGraphDescription.cpp"
#include "runtime/yup_YdspAudioGraph.cpp"
#include "runtime/yup_YdspAudioGraphBuild.cpp"
#include "runtime/yup_YdspAudioGraphProcess.cpp"
#include "runtime/yup_YdspAudioGraphQuery.cpp"
#include "runtime/yup_YdspPatch.cpp"

// Compiler: the control-thread compiler
#include "compiler/yup_YdspDiagnostics.cpp"
#if YUP_DSP_JIT_ENABLE_COMPILER
#include "optimiser/builder/yup_YdspBuilder.h"
#include "compiler/yup_YdspBundle.cpp"
#include "compiler/yup_YdspProject.cpp"
#include "compiler/yup_YdspCompiler.cpp"
#endif

// Processor: a program as an AudioProcessor
#if YUP_MODULE_AVAILABLE_yup_audio_processors
#include "processor/yup_YdspProcessor.cpp"
#endif
