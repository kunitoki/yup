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

    ID:                   yup_dsp_jit
    vendor:               yup
    version:              3.0.0
    name:                 YUP DSP JIT
    description:          YDSP, a realtime JIT-compiled audio DSP language.
    website:              https://github.com/kunitoki/yup
    license:              ISC

    dependencies:         yup_core yup_yaml yup_dsp yup_audio_basics yup_audio_mpe
    optionalDeps:         yup_audio_processors yup_audio_gui
    bundledResources:     backend/yup_YdspKernelSupport.h backend/yup_YdspKernelAbi.h stdlib
    macDeps:              asmjit_library sleef_library
    linuxDeps:            asmjit_library sleef_library
    windowsDeps:          asmjit_library sleef_library
    androidDeps:          asmjit_library sleef_library
    wasmDeps:             asmjit_library

  END_YUP_MODULE_DECLARATION

  ==============================================================================
*/

#pragma once
#define YUP_DSP_JIT_H_INCLUDED

#include <yup_core/yup_core.h>
#include <yup_yaml/yup_yaml.h>
#include <yup_audio_basics/yup_audio_basics.h>
#include <yup_audio_mpe/yup_audio_mpe.h>
#include <yup_dsp/yup_dsp.h>

#if YUP_MODULE_AVAILABLE_yup_audio_processors
#include <yup_audio_processors/yup_audio_processors.h>
#endif

//==============================================================================
/** Config: YUP_DSP_JIT_ENABLE_COMPILER

    Set to 0 to leave the YDSP compiler out of the build: the language, its optimizer, the JIT
    and bundles. What remains runs the programs `yup_dsp_compiler generate` makes of patches
    when building, with YdspPatch, YdspProcessor and YdspAudioGraph: all an application that
    ships its patches compiled needs.

    It is always 0 on iOS, where no code can be made when running.
*/
#ifndef YUP_DSP_JIT_ENABLE_COMPILER
#if YUP_IOS
#define YUP_DSP_JIT_ENABLE_COMPILER 0
#else
#define YUP_DSP_JIT_ENABLE_COMPILER 1
#endif
#endif

/** Config: YUP_DSP_JIT_VERIFY_PASSES

    Check typed IR after each optimizer pass and diagnose the first failure
    with before/after IR. Off by default because each check snapshots a kernel.
*/
#ifndef YUP_DSP_JIT_VERIFY_PASSES
#define YUP_DSP_JIT_VERIFY_PASSES 0
#endif

#if YUP_IOS && YUP_DSP_JIT_ENABLE_COMPILER
#error "The YDSP compiler is not supported on iOS targets: generate the patches when building"
#endif

#if YUP_DSP_JIT_ENABLE_COMPILER
#include <asmjit_library/asmjit_library.h>
#if ! YUP_WASM
#include <sleef_library/sleef_library.h>
#endif
#endif

//==============================================================================

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <functional>
#include <cstdio>
#include <cstring>
#include <memory>
#include <optional>
#include <span>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <variant>
#include <vector>

//==============================================================================

#include "backend/yup_YdspKernelAbi.h"
#include "backend/yup_YdspAbi.h"

// Runtime: the realtime graph API
#include "runtime/yup_YdspValueType.h"
#include "runtime/yup_YdspProcessRequest.h"
#include "runtime/yup_YdspParameterInfo.h"
#include "runtime/yup_YdspExecutionReport.h"
#include "compiler/yup_YdspInputLimits.h"
#include "compiler/yup_YdspDiagnostics.h"

// Runtime: what a graph is made of
#include "backend/yup_YdspWasmRuntime.h"
#include "runtime/yup_YdspAlignedBytes.h"
#include "runtime/yup_YdspStreamConnection.h"
#include "runtime/yup_YdspRateConverter.h"
#include "runtime/yup_YdspVoiceGroup.h"
#include "runtime/yup_YdspParameterBank.h"
#include "runtime/yup_YdspGraphNode.h"
#include "runtime/yup_YdspEventRouter.h"
#include "runtime/yup_YdspAudioGraph.h"

// Program: a patch compiled into the application, and the types that describe one
#include "runtime/yup_YdspGraphDescription.h"
#include "runtime/yup_YdspPatch.h"

#if YUP_DSP_JIT_ENABLE_COMPILER

// Language, analysis and IR: what the compiler works on
#include "language/yup_YdspAst.h"
#include "analysis/yup_YdspAnalyzedProgram.h"
#include "optimiser/yup_YdspIr.h"

// Compiler: the control-thread compile API
#include "compiler/yup_YdspRecursionGuard.h"
#include "compiler/yup_YdspCompileOptions.h"
#include "compiler/yup_YdspProject.h"
#include "compiler/yup_YdspBundle.h"
#include "compiler/yup_YdspCompiler.h"

#include "language/yup_YdspAstVisitor.h"
#include "language/yup_YdspLexer.h"
#include "language/yup_YdspParser.h"
#include "analysis/yup_YdspSemanticAnalyzer.h"
#include "optimiser/yup_YdspUtils.h"
#include "optimiser/yup_YdspVectorizer.h"
#include "optimiser/yup_YdspOptimizer.h"
#include "backend/yup_YdspWasmEmitter.h"

#include "backend/yup_YdspAsmJitCodegen.h"
#include "backend/yup_YdspAsmJitCodegenX64.h"
#include "backend/yup_YdspAsmJitCodegenARM64.h"

#include "backend/yup_YdspWasmCodegen.h"
#include "backend/yup_YdspCCodegen.h"

#endif // YUP_DSP_JIT_ENABLE_COMPILER

// Processor: a program as an AudioProcessor, when yup_audio_processors is part of the build
#if YUP_MODULE_AVAILABLE_yup_audio_processors
#include "processor/yup_YdspProcessor.h"
#endif
