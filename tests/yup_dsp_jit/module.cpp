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

#include "yup_YdspDiagnosticsTests.cpp"
#include "yup_YdspBundleTests.cpp"
#include "yup_YdspCompilerOptionsTests.cpp"
#include "yup_YdspExamplePatchTests.cpp"
#include "yup_YdspFusionTests.cpp"
#include "yup_YdspFusedMultiplyAddTests.cpp"
#include "yup_YdspGraphTests.cpp"
#include "yup_YdspGraphFeedbackTests.cpp"
#include "yup_YdspRuntimeOptimizationTests.cpp"
#include "yup_YdspSampleBankTests.cpp"
#include "yup_YdspLatencyTests.cpp"
#include "yup_YdspLexerParserTests.cpp"
#include "yup_YdspOptimizerTests.cpp"
#include "yup_YdspProjectTests.cpp"
#include "yup_YdspSemanticAnalyzerTests.cpp"
#include "yup_YdspSmokeTests.cpp"
#include "yup_YdspSubgraphTests.cpp"
#include "yup_YdspVectorizerTests.cpp"
#include "yup_YdspSlpVectorizerTests.cpp"
#include "yup_YdspLoopDistributionTests.cpp"
#include "yup_YdspFastMathTests.cpp"
#include "yup_YdspSchedulerTests.cpp"
#include "yup_YdspWasmBackendTests.cpp"
#include "yup_YdspWasmTests.cpp"
#include "yup_YdspWasmTextTests.cpp"

#if ! YUP_WASM
#include "yup_YdspAsmJitCodegenTests.cpp"
#include "yup_SleefLibraryTests.cpp"
#endif

#include "yup_YdspKernelSupportTests.cpp"
#include "yup_YdspCCodegenTests.cpp"
#include "yup_YdspSourceGenerationTests.cpp"
#include "yup_YdspGeneratedProgramTests.cpp"
#include "yup_YdspGraphDescriptionTests.cpp"
#include "yup_YdspProcessorTests.cpp"

#include "yup_YdspBenchmarkTests.cpp"
