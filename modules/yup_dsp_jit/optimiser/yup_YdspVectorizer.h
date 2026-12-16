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
/** Widens constant-bound loops over parallel state arrays to SIMD lanes.

    An IR → IR pass, so it is testable without a JIT and every backend sees the
    same widened IR. It does not introduce a new instruction set: a widened
    value simply carries `lanes > 1`, and the existing arithmetic opcodes are
    reused (`addF` on a 4-lane value *is* a packed add). `vsplat` broadcasts
    scalars. Reductions use `vreduceAddF` under fast math or `vextractF`
    followed by scalar adds in iteration order under strict math.

    The target shapes are a bank of parallel `state float[N]` arrays stepped
    once per sample - an additive oscillator bank, a modal filter bank - and
    the per-sample stream loop (`out[i] = in[i] * k`, or a block-mode
    `for i in 0..blockSize` over streams), both unit-stride, same-index
    read-then-write loops, usually with one accumulating reduction.

    Deliberate restrictions, each of which keeps a whole class of risk out:

    - **Only a straight-line loop body.** Single-entry block chains left by
      if-conversion are combined before widening; genuine branches remain scalar.
    - **Constant starts and blockSize-derived bounds only.** A constant trip
      count peels `span % lanes` scalar iterations in the preheader; a runtime
      bound (`blockSize`, `blockSize - k`, `blockSize + k`) widens to
      whole vectors from a nonnegative constant start plus a scalar remainder
      loop. Empty ranges stay empty. Runtime-bound widening is only
      admitted when the body has a stream access the remainder can touch.
    - **Stream accesses are widened only at the induction variable.**
    - **Host buffers may overlap.** A loop that stores to a stream and touches
      another one tests their addresses on entry and leaves the whole span to
      its scalar remainder unless the buffers are the same or at least one
      vector apart. A loop with no scalar remainder, or one that also reads a
      stream at a fixed index, stays scalar.
    - **A transcendental on a widened value disqualifies the loop**, unless the
      target reported vector math (sleef_library is linked), in which case the
      SLEEF-backed family (sin/cos/exp/log/tanh/...) is widened and the codegen
      lowers it to 4-lane SLEEF calls.
    - **Only float comparisons feeding float selects are widened**

    @see YdspOptimizer::setVectorizationEnabled
*/
class YdspVectorizer
{
public:
    /** The compatibility lane count: SSE2 / ASIMD baseline. */
    static constexpr int vectorWidth = 4;

    /** Widens every qualifying loop in the function.

        Returns true if at least one loop was widened, in which case
        `fn.vectorized` is set and `fn.valueLanes` is populated.
    */
    static bool run (YdspIrFunction& fn);

    /** Widens every qualifying loop using a target-derived float32 width.

        Only 4, 8 and 16 lanes are accepted. The 4-lane overload above is
        retained for IR clients that target the portable SSE2 / ASIMD subset.

        When `scalarOnlyContraction` is true (the target contracts fused
        multiply-add but has no packed fused multiply-add instruction), an
        implicit per-sample stream loop (runtime blockSize bound) whose body
        holds a fusable mul->add/sub chain is kept scalar: the chain is fused
        and lowered through the exact float64 expansion instead of being
        widened into a chain that would round twice. Constant-bound bank
        `for i in 0..N` loops are unaffected - they widen and stay unfused on
        such targets by design.
    */
    static bool run (YdspIrFunction& fn, int targetVectorWidth, bool scalarOnlyContraction = false);

    /** Widens every qualifying loop, recording each loop's outcome.

        Same behavior as run (fn, targetVectorWidth); additionally, every
        original loop gets a YdspVectorizationResult - `widened` with its lane
        count, or the exact reason it stayed scalar - which is also stored on
        fn.vectorizationResults for the execution report.
    */
    static bool run (YdspIrFunction& fn, int targetVectorWidth, YdspVectorizationReport& report, bool scalarOnlyContraction = false);
};

} // namespace yup
