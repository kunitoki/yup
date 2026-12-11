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

#if YUP_EMSCRIPTEN
#include <emscripten/emscripten.h>
#endif

//==============================================================================

#if YUP_DSP_JIT_ENABLE_COMPILER

// Language front-end: lexer, AST and parser
#include "language/yup_YdspLexer.cpp"
#include "language/yup_YdspParser.cpp"
#include "compiler/yup_YdspBundle.cpp"

// Semantic analysis: type system and realtime-safety enforcement
#include "analysis/semantic/yup_YdspSemanticTypeSystem.cpp"
#include "analysis/semantic/yup_YdspSemanticProgram.cpp"
#include "analysis/semantic/yup_YdspSemanticProcessor.cpp"
#include "analysis/semantic/yup_YdspSemanticStatements.cpp"
#include "analysis/semantic/yup_YdspSemanticGraph.cpp"
#include "analysis/semantic/yup_YdspSemanticGraphForms.cpp"
#include "analysis/semantic/yup_YdspSemanticGraphInline.cpp"
#include "analysis/semantic/yup_YdspSemanticGraphFuse.cpp"
#include "analysis/semantic/yup_YdspSemanticGraphLatency.cpp"
#include "analysis/semantic/yup_YdspSemanticFunctions.cpp"

// Optimisation: typed IL
#include "optimiser/builder/yup_YdspBuilder.h"
#include "optimiser/builder/yup_YdspRingBoundsProof.cpp"
#include "optimiser/builder/yup_YdspBuilderCore.cpp"
#include "optimiser/builder/yup_YdspBuilderExpressions.cpp"
#include "optimiser/builder/yup_YdspBuilderStatements.cpp"
#include "optimiser/builder/yup_YdspBuilderFunctions.cpp"

// Optimisation: compiler passes
#include "optimiser/passes/yup_YdspPassesShared.cpp"
#include "optimiser/passes/yup_YdspPassesSsa.cpp"
#include "optimiser/passes/yup_YdspPassesConstantFolding.cpp"
#include "optimiser/passes/yup_YdspPassesBoundsChecks.cpp"
#include "optimiser/passes/yup_YdspPassesAlgebraicSimplification.cpp"
#include "optimiser/passes/yup_YdspPassesCopyPropagation.cpp"
#include "optimiser/passes/yup_YdspPassesIfConversion.cpp"
#include "optimiser/passes/yup_YdspPassesDistributeSampleLoop.cpp"
#include "optimiser/passes/yup_YdspPassesFullyUnrollBoundedLoops.cpp"
#include "optimiser/passes/yup_YdspPassesSlpVectorize.cpp"
#include "optimiser/passes/yup_YdspPassesFastMath.cpp"
#include "optimiser/passes/yup_YdspPassesSplitWidenedReductionChains.cpp"
#include "optimiser/passes/yup_YdspPassesStoreToLoadForwarding.cpp"
#include "optimiser/passes/yup_YdspPassesPromoteStateArrays.cpp"
#include "optimiser/passes/yup_YdspPassesDeadCodeElimination.cpp"
#include "optimiser/passes/yup_YdspPassesLoopInvariantCodeMotion.cpp"
#include "optimiser/passes/yup_YdspPassesLoopLiveRanges.cpp"
#include "optimiser/passes/yup_YdspPassesLoopFusion.cpp"
#include "optimiser/passes/yup_YdspPassesContractMultiplyAdd.cpp"
#include "optimiser/passes/yup_YdspPassesLowerFusedMultiplyAdd.cpp"
#include "optimiser/passes/yup_YdspPassesSchedule.cpp"

// Optimisation: vectorisation
#include "optimiser/yup_YdspVectorizer.cpp"
#include "optimiser/yup_YdspOptimizer.cpp"

// Backend: native emission on every compiler host; installation is native-only.
#include "backend/yup_YdspAsmJitCodegen.cpp"
#include "backend/yup_YdspAsmJitCodegenX64.cpp"
#include "backend/yup_YdspAsmJitCodegenARM64.cpp"

// WebAssembly backend: wasm binary emission and IR lowering (pure C++)
#include "backend/yup_YdspWasmEmitter.cpp"
#include "backend/yup_YdspWasmCodegen.cpp"

// C backend: IR lowering to the kernels of a generated program (pure C++)
#include "backend/yup_YdspKernelSources.inc"
#include "backend/yup_YdspCCodegen.cpp"

#endif // YUP_DSP_JIT_ENABLE_COMPILER

// Kernels: what the graph calls, whichever backend made them
#include "backend/yup_YdspWasmRuntime.h"

// WebAssembly backend: JS glue for the browser's native WebAssembly API
#if YUP_EMSCRIPTEN
#include "native/yup_YdspWasmRuntime_emscripten.cpp"
#endif

// Runtime: the realtime graph
#include "runtime/yup_YdspStreamConnection.h"
#include "runtime/yup_YdspRateConverter.h"
#include "runtime/yup_YdspVoiceGroup.h"
#include "runtime/yup_YdspParameterBank.h"
#include "runtime/yup_YdspGraphInternal.h"
#include "runtime/yup_YdspStreamConnection.cpp"
#include "runtime/yup_YdspRateConverter.cpp"
#include "runtime/yup_YdspVoiceGroup.cpp"
#include "runtime/yup_YdspParameterBank.cpp"
#include "runtime/yup_YdspGraphDescription.cpp"
#include "runtime/yup_YdspAudioGraph.cpp"
#include "runtime/yup_YdspGraphBuilder.cpp"
#include "runtime/yup_YdspPatch.cpp"
#include "runtime/yup_YdspGraphPimpl.cpp"
#include "runtime/yup_YdspGraphQuery.cpp"

#include "compiler/yup_YdspDiagnostics.cpp"

// Compiler: the control-thread compiler
#if YUP_DSP_JIT_ENABLE_COMPILER
#include "compiler/yup_YdspProject.cpp"
#include "compiler/yup_YdspCompiler.cpp"
#endif

// Processor: a program as an AudioProcessor
#if YUP_MODULE_AVAILABLE_yup_audio_processors
#include "processor/yup_YdspProcessor.cpp"
#endif
