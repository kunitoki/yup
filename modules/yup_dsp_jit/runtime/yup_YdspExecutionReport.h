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
/** Why a bounded loop was widened, or left scalar, by the vectorizer.

    One entry per original loop, in loop order, produced only when the
    vectorizer actually ran for the kernel (the automatic/aggressive tiers on
    a target with a packed float unit). `widened` means the loop now runs at
    `laneCount` float32 lanes; any other value is the exact reason the loop
    stayed scalar - the "why is this loop scalar?" answer a host can show or
    log directly.
*/
enum class YdspVectorizationReason
{
    widened,                     //!< the loop was widened to `laneCount` lanes
    notVectorizable,             //!< malformed IR; no more specific cause is known
    unsupportedLoopBound,        //!< the bound is neither a constant nor blockSize
    multiBlockBody,              //!< the body contains an `if` or a nested loop
    nonConstantStart,            //!< the loop start is not a compile-time constant
    nonzeroStart,                //!< a blockSize loop must start at 0
    shortTripCount,              //!< the loop span is shorter than one vector
    missingHeaderCompare,        //!< the header does not hold exactly one `i < bound`
    unrecognizedInductionUpdate, //!< the body does not end with `next = i + 1; i = next`
    inductionUsedAsValue,        //!< the loop variable is used outside an array/stream index
    indirectAccess,              //!< an element is reached through a non-loop-variable index
    unrecognizedAccumulation,    //!< a carried value is not of the form `acc = acc + x`
    loopCarriedValue,            //!< the body writes a value that escapes the loop
    unsupportedWidenedOp,        //!< a select, comparison, transcendental or rounding consumes a widened value
    unsupportedWidenedType,      //!< a widened value is not float32
    stateWriteInBody,            //!< the body writes scalar state, a param or an event field
    invariantStreamStore,        //!< a stream store does not go through the loop variable
    traceInBody,                 //!< the loop records a trace message
    emitInBody,                  //!< the body emits an output event
    nothingToWiden,              //!< the body has no array or stream access
    runtimeBoundWithoutStreams,  //!< a blockSize loop needs a stream access at the loop variable
    streamOverlapUnprovable,     //!< widening would reorder a stream store against another stream that no run time check can clear
    keptScalarForContraction     //!< an implicit per-sample stream loop holds a fusable mul->add/sub chain and the target contracts without a packed fused multiply-add
};

//==============================================================================
/** The outcome of trying to widen one bounded loop. */
struct YdspVectorizationResult
{
    /** The loop's index into YdspIrFunction::loops (stable across the pass). */
    int loopId = -1;

    /** widened, or the exact reason the loop stayed scalar. */
    YdspVectorizationReason reason = YdspVectorizationReason::notVectorizable;

    /** The widened lane count when reason == widened, else 1. */
    int laneCount = 1;

    /** True when the loop was widened to SIMD lanes. */
    bool widened() const noexcept
    {
        return reason == YdspVectorizationReason::widened;
    }

    /** Renders "loop 2 was widened to 4 lanes" or
        "loop 2 was not vectorized: <reason text>". */
    String describe() const;
};

//==============================================================================
/** The vectorizer's outcome for one kernel: one entry per original loop. */
struct YdspVectorizationReport
{
    /** Per-loop outcomes, parallel to the kernel's original loops. */
    std::vector<YdspVectorizationResult> loops;

    /** The number of loops that were widened. */
    int countWidened() const noexcept;

    /** The distinct "stayed scalar" reasons, deduplicated, as human text. */
    StringArray rejectionReasons() const;
};

//==============================================================================
/** One prepared real FFT call site in the optimized kernel. */
struct YdspTransformReport
{
    /** Real sample count N, or zero if the referenced plan is missing. */
    int size = 0;

    /** True for ifft, false for fft. */
    bool inverse = false;

    /** Whether the instruction references a supported fixed size and matching direction. */
    bool bounded = false;

    /** Structural product of enclosing loop endpoints, not a dynamic call count.
        "1" outside loops, empty for invalid loop nesting. */
    String iterationExpression;
};

//==============================================================================
/** The optimizer's structural loop and transform analysis for one generated kernel.

    Constant loop bounds are multiplied across nesting and summed across
    siblings. Block-dependent bounds remain symbolic.
*/
struct YdspKernelReport
{
    /** The name of the kernel. */
    String name;

    /** The number of instructions in the kernel's IR after optimization. */
    int instructionCount = 0;

    /** Structural count after omitting block-dependent loops, one without
        constant loops, or zero if the count cannot be represented. This is
        not a bound on iterations per audio block. */
    int boundedIterationCount = 0;

    /** True when the constant loop count fits in an int, loop nesting is valid
        and all transform calls have bounded plans. Not a deadline guarantee. */
    bool provenRealtimeSafe = true;

    /** Rendered loop bounds ("16", "blockSize", "blockSize - 1"), one per loop. */
    yup::StringArray loopBounds;

    /** True when at least one loop was widened to SIMD lanes, and the lane count
        that was used (1 when nothing was widened, and on the wasm backend, which
        stays scalar). A widened reduction reassociates, so a kernel reporting
        `vectorized` is not bit-identical to the scalar one. */
    bool vectorized = false;
    int vectorWidth = 1;

    /** Per-loop widening outcomes: `widened` or the exact reason each *original*
        loop stayed scalar - the loops that existed before the vectorizer ran,
        in their order (synthetic scalar tail loops the vectorizer appends are
        not reported). Empty when the vectorizer did not run for this kernel. */
    yup::YdspVectorizationReport loopVectorization;

    /** True when at least one loop was fully unrolled. Unrolling retains the
        original loop bound for the structural count. */
    bool unrolled = false;

    /** True when a widened accumulator was halved. Separate from `vectorized`
        because it re-associates the sum a *second* time, and separate from
        `unrolled` because it only fires on chains long enough to be worth it -
        so neither of those answers "did this kernel's reduction get shortened". */
    bool reductionSplit = false;

    /** Structural estimate using all reported loop bounds, including synthetic
        loops. Nested bounds multiply and siblings add, e.g. `blockSize * (5 + 3)`.
        Uses loop endpoints rather than exact trip counts. Returns "1" for a
        loop-free kernel and is empty for invalid loop nesting. */
    String iterationExpression;

    /** One entry per fft or ifft instruction in IR order. Transform work is
        separate from boundedIterationCount and iterationExpression. */
    std::vector<YdspTransformReport> transforms;
};

//==============================================================================
/** Kernel loop bounds and transform sites exposed through YdspAudioGraph::getExecutionReport().

    These do not account for event handlers, voice counts or host overhead and
    do not prove that an audio callback will meet its deadline.
*/
class YdspExecutionReport
{
public:
    /** Returns the per-kernel structural estimates. */
    const std::vector<YdspKernelReport>& getKernels() const noexcept;

    /** Returns mutable structural estimates for the optimizer. */
    std::vector<YdspKernelReport>& getKernels() noexcept;

    /** Sums the constant-only kernel counts, or returns zero if the sum is out of range. */
    int getTotalBoundedIterations() const noexcept;

    /** Returns true when kernel structural checks pass and the constant-only sum fits.
        This does not check block-dependent costs or guarantee realtime safety. */
    bool isProvenRealtimeSafe() const noexcept;

private:
    friend class YdspAudioGraph;

    std::vector<YdspKernelReport> kernels;
};

} // namespace yup
