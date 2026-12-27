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

#pragma once

namespace yup
{

//==============================================================================
/** The optimization policy applied to a YDSP compilation.

    `automatic` selects the native target available on the compiler's host.
    It is spelt out instead of `auto`, which is a C++ keyword.
*/
enum class YdspOptimizationTier
{
    baseline,
    automatic,
    aggressive /**< Also consider scheduling independent state updates together and reusing rounded control values. */
};

//==============================================================================
/** Chooses whether compilation follows the host CPU or a portable baseline. */
enum class YdspTargetPolicy
{
    host,
    baseline
};

//==============================================================================
/** Native instruction-set targets supported by the YDSP compiler. */
enum class YdspNativeTarget
{
    scalar,
    sse2,
    avx2,
    avx512,
    asimd
};

//==============================================================================
/** Loop transformation and instruction scheduling policy for optimized kernels.

    Use `yup_dsp_compiler tune` offline to compare schedules on a deployment
    CPU. Combine one instruction policy with any of the `separate`, `rolled`
    and `samples` flags using `|`, e.g. `YdspLoopSchedule::mix2 | YdspLoopSchedule::rolled`.
    None of these changes the math policy, ISA or baseline tier.
*/
enum class YdspLoopSchedule
{
    automatic, /**< Balance dependency latency and register pressure. */
    natural,   /**< Keep the order produced by the preceding optimizations. */
    latency,   /**< Schedule critical paths first, even under register pressure. */
    pressure,  /**< Prefer instructions that release registers early. */
    mix2,      /**< Schedule shared-input dot products in groups of two outputs. */
    mix4,      /**< Schedule shared-input dot products in groups of four outputs. */

    separate = 1 << 3, /**< Keep adjacent loops separate. */
    rolled = 1 << 4,   /**< Keep bounded loops rolled, retaining SIMD. */
    samples = 1 << 5   /**< Prefer sample SIMD to voice batching when the sample loop widened. */
};

YUP_DECLARE_SCOPED_ENUM_BITWISE_OPERATORS (YdspLoopSchedule)

//==============================================================================
/** Options controlling one YdspCompiler::compile() call.

    The default `automatic` tier enables `fastMath`. This permits inline
    float32 approximations in scalar and SIMD code, reassociation of arithmetic
    chains and, on targets with a fused multiply-add instruction, multiply-add
    contraction. Set `fastMath` to false to disable these fast-math
    transformations. Neither mode guarantees identical rounding across
    instruction sets and math libraries.
*/
struct YdspCompileOptions
{
    /** The target policy to use for this compilation. */
    YdspTargetPolicy targetPolicy = YdspTargetPolicy::host;

    /** The baseline target to use when the target policy is set to baseline. */
    YdspNativeTarget baselineTarget = YdspNativeTarget::scalar;

    /** The optimization tier to use for this compilation. */
    YdspOptimizationTier optimizationTier = YdspOptimizationTier::automatic;

    /** Whether to enable fast-math optimizations. */
    bool fastMath = true;

    /** Whether to emit an optimization report after compilation. */
    bool emitOptimizationReport = false;

    /** Whether the diagnostics receive the assembly of every kernel, as info items.
        Writing it out takes about a third of a compilation. */
    bool emitAssemblyListing = false;

    /** Emit bounded trace recording. False removes all trace work from kernels.
        Trace strings and names are checked even when recording is disabled. */
    bool enableTracing = false;

    /** Unsaved editor contents keyed by absolute source or manifest path.
        Overrides disk reads during compilation, including explicit imports.
        The map must not be modified while compilation is in progress.
    */
    std::unordered_map<String, String> sourceOverrides;

    /** Optionally inspects the resolved topology after successful semantic analysis,
        before code generation. The graph and its pointers are borrowed only for
        the duration of this synchronous call. Do not reenter the compiler. */
    std::function<void (const YdspAnalyzedGraph&)> onGraphAnalyzed;

    /** Pin a schedule chosen offline. Compilation and playback never run a benchmark. */
    YdspLoopSchedule loopSchedule = YdspLoopSchedule::automatic;
};

//==============================================================================
/** The code generation decisions made by the most recent compilation.

    The report is populated when the compile or generation options enable
    `emitOptimizationReport`. It records the target actually emitted after capability and
    profitability checks, rather than merely echoing the requested target.
*/
struct YdspOptimizationReport
{
    YdspOptimizationTier optimizationTier = YdspOptimizationTier::automatic;
    bool fastMath = false;
    YdspNativeTarget selectedIsa = YdspNativeTarget::scalar;
    String selectedMicroarchitecture;
    int vectorWidth = 1;
    bool vectorizationEnabled = false;
    bool unrollingEnabled = false;
    bool reductionSplittingEnabled = false;
    bool contractionEnabled = false;
    StringArray rejectedTransforms;
    size_t generatedCodeSize = 0;
    double compileTimeMilliseconds = 0.0;
    bool cacheHit = false;
    String cacheDecision;
    String benchmarkDecision;

    /** Kernel, handler and graph structure for C11 generation only.
        For live compilation use YdspAudioGraph::getExecutionReport() instead. */
    YdspExecutionReport executionReport;

    /** Schedule used for this compilation, before per-loop legality checks. */
    YdspLoopSchedule loopSchedule = YdspLoopSchedule::automatic;
};

//==============================================================================
/** Deployment target for generated C11, independent of the generator CPU. */
enum class YdspGenerateTarget
{
    portable, /**< Four lanes using the C compiler's platform SIMD support. */
    avx2      /**< Up to eight lanes. Requires x86-64 with AVX2, and FMA when built with -mfma or by MSVC. */
};

/** Options controlling one YdspCompiler::generateSource() call. */
struct YdspGenerateOptions
{
    /** The name of the generated class, a C identifier. The kernels are C
        functions named after it, so it is unique among the programs of a binary. */
    String className;

    /** Whether to enable fast-math optimizations, as YdspCompileOptions::fastMath. */
    bool fastMath = true;

    /** Emit bounded trace recording, as YdspCompileOptions::enableTracing. */
    bool enableTracing = false;

    /** Whether loops and voice batches may use four-lane transcendental math.
        Enable this when the generated C will link sleef_library, regardless
        of the platform running the generator. */
    bool vectorMath = true;

    /** Whether `#line` directives map the kernels to the statements of the
        patch, for a debugger or a profiler to show those. */
    bool lineDirectives = true;

    /** The path the kernels will be saved at, which the directives give to
        what belongs to no statement. Empty for the class name with `.c`. */
    String kernelSourcePath;

    /** Populate YdspCompiler::getOptimizationReport() for this generation.
        generatedCodeSize counts UTF-8 kernel source bytes, excluding the header. */
    bool emitOptimizationReport = false;

    /** Select the instruction set required by the generated kernels. There is
        no runtime dispatch; use portable for mixed or unknown CPUs. */
    YdspGenerateTarget target = YdspGenerateTarget::portable;

    /** Pin the loop schedule for the generated kernels. Measure on the deployment CPU. */
    YdspLoopSchedule loopSchedule = YdspLoopSchedule::automatic;

    /** Select the same loop transformations as live compilation, independently
        of the deployment target and the fast-math policy. */
    YdspOptimizationTier optimizationTier = YdspOptimizationTier::automatic;
};

//==============================================================================
/** A patch as generated by YdspCompiler::generateSource(). */
struct YdspGeneratedSource
{
    /** The kernels: a C source needing the C library alone. */
    String kernelSource;

    /** The C++ header of the class describing the graph, for YdspPatch::fromGenerated.
        It includes nothing. */
    String programHeader;
};

} // namespace yup
