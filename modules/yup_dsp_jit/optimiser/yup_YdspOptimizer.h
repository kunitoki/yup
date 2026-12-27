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
/** The IR of a whole program: one function per processor. */
struct YdspIrProgram
{
    std::vector<std::unique_ptr<YdspIrFunction>> kernels;
    std::vector<std::unique_ptr<YdspIrFunction>> eventHandlers;

    std::vector<YdspTraceSite> traceSites;
    const YdspAnalyzedProgram* analyzed = nullptr;
};

//==============================================================================
/** Builds the typed IR from an analyzed program and optimizes it.

    The builder lowers each processor's AST into a block-structured IR with
    mutable virtual registers, enforcing the parameter sampling semantics
    (params loaded once per block) and lowering the delay primitives (' and
    @) into hidden state. The optimizer then runs constant folding, algebraic
    simplification, copy propagation, dead-code elimination and loop-invariant
    code motion, and can produce a structural execution report.
*/
class YdspOptimizer
{
public:
    //==============================================================================
    /** Constructs an optimizer reporting into the given diagnostics. */
    explicit YdspOptimizer (YdspDiagnostics& diagnostics);

    //==============================================================================
    /** Builds and optimizes the IR for the given analyzed program. */
    std::unique_ptr<YdspIrProgram> build (const YdspAnalyzedProgram& program);

    /** Checks the structural invariants of typed optimizer IR, including intermediate SSA.
        Returns the first invalid loop, branch, value or operand. Does not modify the IR. */
    static Result verifyIr (const YdspIrFunction& fn);

    /** Checks the final IR against the configured target before backend lowering.
        A failed SIMD check permits rebuilding at a smaller width, never relabelling lanes. */
    Result checkTarget (const YdspIrFunction& fn) const;

    //==============================================================================
    /** Enables trace recording in generated kernels (disabled by default). */
    void setTracingEnabled (bool enabled) noexcept { tracingEnabled = enabled; }

    /** Enables the bounded-loop vectorizer (off by default).

        Enable only for a native, generated C or Wasm SIMD target with packed floats.

        @see YdspVectorizer
    */
    void setVectorizationEnabled (bool shouldVectorize) noexcept { vectorizationEnabled = shouldVectorize; }

    /** Sets the float32 lane count used by the vectorizer when enabled.

        Native callers use 4 for SSE2/ASIMD and 8 for AVX2. Invalid widths
        leave the function scalar rather than producing malformed IR.
    */
    void setVectorWidth (int width) noexcept { vectorWidth = width; }

    /** Select the loop schedule within the transforms enabled for this target. */
    void setLoopSchedule (YdspLoopSchedule schedule) noexcept
    {
        keepLoopsSeparate = hasBitValueSet (schedule, YdspLoopSchedule::separate);
        loopSchedule = withBitValueCleared (schedule, YdspLoopSchedule::separate | YdspLoopSchedule::rolled | YdspLoopSchedule::samples);
    }

    /** Enables the constant-trip-count loop unroller (off by default).

        Trading code size for branches is only the right trade where the code is
        already resident: a wasm module is downloaded and parsed before it runs,
        and the browser's own engine re-optimizes the loop anyway, so that target
        leaves it off. Leaving it off also lets a caller inspect the IR a
        specific pass produced without a later one having multiplied it.

        @see fullyUnrollBoundedLoops
    */
    void setUnrollingEnabled (bool shouldUnroll) noexcept { unrollingEnabled = shouldUnroll; }

    /** Allow an extra copy of a small private ring for contiguous tap addressing. */
    void setTapMirroringEnabled (bool enabled) noexcept { tapMirroringEnabled = enabled; }

    /** Keep large scalar banks in state memory rather than spilling loop-carried registers. */
    void setLargeStateLocalityEnabled (bool enabled) noexcept { largeStateLocalityEnabled = enabled; }

    /** Allow independent sections to wait for later inputs and carry matching
        state tuples rather than only pairs of arithmetic updates. */
    void setStateSectionSchedulingEnabled (bool enabled) noexcept { stateSectionSchedulingEnabled = enabled; }

    /** Allow a sample loop to reuse coefficients when a decaying error can no
        longer change their rounded inputs. The error still advances every sample. */
    void setRoundedControlSpecializationEnabled (bool enabled) noexcept { roundedControlSpecializationEnabled = enabled; }

    /** Enables splitting fast-math accumulation chains (off by default).

        Kept separate from the unroller it depends on for two reasons: it
        re-associates a sum a second time, so a caller that wants exactly the
        vectorizer's association can decline it; and whether shortening the
        serial chain wins depends on whether the reduction is latency-bound or
        throughput-bound on the target, which is a measurement rather than a
        rule.

        @see splitWidenedReductionChains
    */
    void setReductionSplittingEnabled (bool shouldSplit) noexcept { reductionSplittingEnabled = shouldSplit; }

    /** Enables rewriting `a * b + c` into a single fused multiply-add (off by
        default).

        Contraction changes rounding, and fusing needs the instruction. On a
        target without it, fast math runs the pass whatever this is set to, to
        regroup the sums of feedback paths: lowerFusedMultiplyAdd() then splits
        the operations again.

        Runs after the vectorizer and the unroller. It forms a widened FMA only
        when setTargetHasPackedFusedMultiplyAdd() permits it; otherwise it
        leaves a bank loop unchanged. The scalar shapes this exists for are
        per-sample recurrences, where it removes a link from the critical path
        rather than an instruction from a throughput-bound body.

        @see contractMultiplyAdd, YdspIrOp::fmaF
    */
    void setContractionEnabled (bool shouldContract) noexcept { contractionEnabled = shouldContract; }

    /** Marks the compile as fast-math, which the codegen answers by lowering
        widened float32 transcendentals to SLEEF's `u35` 4-lane set (instead of
        the `u10` set used when this is false). Scalar float32 transcendentals
        stay on libm either way - the platform libm scalar is per-target tuned,
        and measured SLEEF scalar calls regressed against it.

        The flag is mirrored onto each YdspIrFunction the optimizer builds, so
        the codegen can read it from the IR it is given.

        @see YdspIrFunction::fastMath
    */
    void setFastMath (bool isEnabled) noexcept { fastMath = isEnabled; }

    /** Tells the optimizer whether the target can lower a widened
        transcendental at all (native targets link sleef_library; wasm does
        not).

        When true, the vectorizer admits the SLEEF-backed transcendental
        opcodes to its packed set, so a loop whose widened value feeds a
        `sin()`/`exp()`/... is vectorized instead of being refused. The codegen
        then lowers those calls at `u35` under fastMath and `u10` otherwise.

        @see YdspIrFunction::vectorMathEnabled
    */
    void setTargetHasVectorMath (bool isSupported) noexcept { vectorMathEnabled = isSupported; }

    /** Tells the optimizer whether the target lowers `fmaF` natively (true by
        default).

        When false, an explicit fma() expands into float64 arithmetic that
        still rounds once, and what contraction fused becomes a multiply and an
        add again. Native kernels inherit the host's subnormal handling while
        wasm never flushes to zero.

        @see lowerFusedMultiplyAdd
    */
    void setTargetHasFusedMultiplyAdd (bool isSupported) noexcept { targetHasFusedMultiplyAdd = isSupported; }

    /** Tells the optimizer whether this target can lower packed float32 FMA.

        The contraction pass only forms a widened fmaF when this is true;
        lowerFusedMultiplyAdd() has an exact scalar fallback but deliberately
        does not scalarise a vector operation.
    */
    void setTargetHasPackedFusedMultiplyAdd (bool isSupported) noexcept { targetHasPackedFusedMultiplyAdd = isSupported; }

    /** Tells the vectorizer whether the target can build a vector that counts
        up from a scalar (`vrampF`).

        With it, a bank loop that uses `float (i)` or `float (i + c)` - the
        harmonic number of an additive bank, say - is widened instead of staying
        scalar. Off by default; the native backends lower it.

        @see YdspIrFunction::vectorRampAvailable
    */
    void setTargetHasVectorRamp (bool isSupported) noexcept { targetHasVectorRamp = isSupported; }

    //==============================================================================
    /** Applies target flags, scalar simplification and SSA optimization, returning
        to non-SSA form before sample-loop or cross-voice transforms diverge. */
    void runScalarPasses (YdspIrFunction& fn);

    /** Converts the function into pruned SSA form using Cytron-style iterated
        dominance frontiers and `YdspIrOp::phi` join nodes.

        Multi-definition virtual registers (such as mutable locals, carried
        state registers and loop induction variables) receive a distinct SSA
        value id per definition, and `phi` nodes are placed where definitions
        merge and the variable is live-in. Updates `fn.valueTypes`,
        `fn.valueLanes` and `fn.loops[i].induction` to match the SSA names.

        @returns true if the function was rewritten into SSA form.
    */
    bool constructSsa (YdspIrFunction& fn);

    /** Lowers SSA `phi` nodes out of the function back into standard non-SSA
        IR suitable for the loop transforms, vectorizer and codegen backends.

        Trivial `phi` nodes are simplified, non-interfering preheader values are
        copy-coalesced (preserving canonical constant-bound loop induction moves),
        and remaining `phi` incoming edges are sequentialized into parallel
        copies placed at the end of single-successor predecessors or safely split
        critical-edge blocks that preserve `fn.loops` and structured control
        flow.

        @returns true if any `phi` nodes were lowered.
    */
    bool destructSsa (YdspIrFunction& fn);

    /** Performs dominator-tree Global Value Numbering (GVN) on SSA form.

        Walks the dominator tree in preorder with a scoped expression table,
        canonicalizing commutative operations and eliminating redundant pure
        computations, constants, copies, trivial or duplicate `phi`s, input
        stream loads and unstored parameter loads across dominated blocks.

        @returns true if the function was changed.
    */
    bool globalValueNumbering (YdspIrFunction& fn);

    //==============================================================================
    /** Runs the constant-folding pass over the given function.

        Folds instructions (and constant `phi` / `selectB` nodes) whose
        operands are compile-time constants into a single constant instruction,
        and folds constant conditional branches while updating `phi` incoming
        edges. Only value ids defined exactly once are treated as constant.

        @returns true if the function was changed.
    */
    bool constantFolding (YdspIrFunction& fn);

    /** Removes bounds predicates proven true from scalar int32 ranges.

        Tracks single-definition values through masks, integer clamps, selects,
        copies and nonoverflowing addition/subtraction. Mutable values and
        unknown ranges retain their checks. Returns true when IR changes.
    */
    bool eliminateProvenBoundsChecks (YdspIrFunction& fn);

    /** Runs the algebraic-simplification pass over the given function.

        Applies identity/annihilator peepholes (x + 0, x * 1, x * 0, x / 1,
        x & 0, ...) for instructions whose operands are literal constants in
        the same block. Sums leave out products with a constant zero factor in
        both math modes, so a NaN or an infinity in the other factor is ignored.

        @returns true if the function was changed.
    */
    bool algebraicSimplification (YdspIrFunction& fn);

    /** Runs the copy-propagation pass over the given function.

        Replaces uses of a `mov` destination with its source within a block
        (stopping at redefinitions of either register), and across dominated
        blocks (including `phi` incoming operands) when both source and
        destination are single-definition SSA values with matching type and lane
        shape.

        @returns true if the function was changed.
    */
    bool copyPropagation (YdspIrFunction& fn);

    /** Eliminates common expressions in straight-line regions and shares
        immutable entry-block values with their uses throughout the function.

        Array loads survive stores with the same unchanged index and matching
        element type only when their complete lane ranges are disjoint.

        @returns true if the function was changed.
    */
    bool commonSubexpressionElimination (YdspIrFunction& fn);

    /** Folds a scalar state write-back into the value it moves.

        A sample-mode scalar state update is `v = op (...)` followed by
        `movF`/`movI y = v`, where `y` is the loop-carried state register the
        builder redefines every sample. Folding rewrites the producer to write
        `y` directly, redirects every use of `v` to `y`, and drops the move -
        one instruction and no extra register on the loop-carried chain (the
        ladder filter's per-stage `fmov`s, a ring buffer's `wp = wp + 1`
        `mov`s, and the sample loop's own induction move). The canonical
        write-back of a constant-bound loop's induction is left alone - fusion,
        unrolling and the vectorizer pattern-match the loop body on it before
        this pass runs - while per-sample carried state and the blockSize-bound
        sample-loop induction fold.

        `v` is rarely single-use: the builder binds the *variable* to `v` for
        later in-block reads, and copy propagation plus the inlined-parameter
        moves add more. Every such use must live in the move's own block,
        strictly after the producer, and never in the block's terminator
        condition - a read that survives in a later block (the value carried
        out of an `if`) binds to the state register `y` and would have no
        definition once the producer is renamed, so the fold is refused when
        any use falls outside the block. It is also refused when something
        redefines `y` before a redirected use or reads `y` between the producer
        and the move, and folds into the same `y` are applied one at a time:
        each application can expose such a conflict to the next, which a batch
        rewrite against a static snapshot cannot see.

        Runs after contraction, so the fold applies to fused `fmaF` links too.
    */
    void foldStateWriteBacks (YdspIrFunction& fn);

    /** Turns the counter idiom `n = n + 1; if (n >= N) { n = 0; }` into one
        increment-and-wrap operation.

        After if-conversion and the state write-back fold the idiom is an add, a
        compare and a select, all on the value the loop carries to the next
        sample. As one `advanceWrapI` a backend can test the value before the
        increment and fold the increment into the select, which shortens that
        carried chain - the limit on a sample-and-hold, a clock divider or a
        hand-written ring position.

        Only an increment proven not to overflow is rewritten, so wrapping and
        saturating arithmetic agree on every backend. The incremented value may
        have no reader between the add and the select other than the wrap test.
    */
    void formAdvanceWrap (YdspIrFunction& fn);

    /** Batches independent delay rings connected by a single audio signal.
        Each batch passes its result through the output stream and can process
        consecutive samples together until the first ring wraps.
    */
    void splitAllpassCascade (YdspIrFunction& fn);

    /** Evaluates both attack/release candidates before selecting the result,
        preserving the original arithmetic and rounding of each candidate. */
    void parallelizeEnvelope (YdspIrFunction& fn);

    /** Widens independent samples when a delay matrix's read and write
        windows are contiguous and disjoint for the entire parameter span. */
    bool widenDelayedMix (YdspIrFunction& fn);

    /** Packs independent scalar sections with matching state transitions.
        The group runs after its inputs and before its first scalar consumer.
        Each vector of states advances simultaneously on the sample back edge. */
    void packStateSections (YdspIrFunction& fn);

    /** Rematerializes scalar leaf values that would otherwise be parked around
        a libm call.

        A coefficient that is a parameter load or a compile-time constant,
        defined before a sample loop but used only after the loop body's last
        libm call, crosses that call on every iteration; when the preserved
        pool is full the allocator parks it on the stack around the call (the
        per-sample `str`/`ldr [sp]` traffic in the compressor and chorus
        kernels). Re-defining it right after the call splits its live range so
        it never spans a call: the clone re-executes once per sample - one
        reload, the same value - and the original definition becomes dead,
        which also frees a preserved register for values that cannot be
        recomputed. Leaf defs (`constF`, `constI`, `loadParam`), single
        defs and linear (fall-through) loop bodies are required. Constants
        may also be rematerialized between calls when all their uses are in
        that interval, including operands of the next call. Parameter loads
        remain restricted to uses after the last call. A constant-minus-parameter
        coefficient can also be recomputed there when the parameter is already
        needed in that interval. Other values keep
        their old live range. Dead-code elimination removes the originals.
    */
    void rematerializePostCallLeaves (YdspIrFunction& fn);

    /** Gives a loop its own copy of every value that is live into or out of
        it, when calls ahead of the loop would otherwise decide where those
        values live.

        A register allocator without live range splitting keeps a value in one
        place for its whole life. A coefficient computed before a later
        `exp()` or `tan()` call must therefore sit in one of the few registers
        a call preserves, or in memory - and it is then read from memory on
        every sample, although the sample loop makes no call at all. This is
        the shape of every patch that derives its coefficients from parameters
        ahead of the loop.

        For an outermost loop that makes no call and has one ahead of it, each
        such value is copied into a fresh one in the preheader (constants are
        simply loaded again) and the loop is rewritten to use the copy; values
        the loop writes are copied back in its exit block. The copies cost a
        move per block and are live for the loop only, so the allocator is
        free to place them in any register.
    */
    void splitLiveRangesAtLoops (YdspIrFunction& fn);

    /** Localizes excess loop-carried `int32` state indices (such as 20-32 delay
        line write pointers in reverbs/diffusers) to short load-update-store
        spans inside the sample loop so they do not exhaust GP registers.
    */
    void localizeHighPressureStateIndices (YdspIrFunction& fn);


    /** Runs the if-conversion pass over the given function.

        Turns a short, else-less `if` whose body is one side-effect-free block
        into straight-line code plus a `select` per assignment, so a data
        dependent branch in a sample loop becomes a conditional move.

        No block is added or removed: the condition block absorbs the body and
        both fall through, which leaves every block index - and so every loop
        bound and every region the wasm backend recovers - exactly as it was.

        With `speculateLoopInvariantArms` the pass does one thing only: it turns
        an `if`/`else` or `?:` inside a loop into a select when the condition
        is computed ahead of the loop and both arms are pure (math calls
        included) and read nothing the loop computes. Such a choice is the same
        on every iteration - a coefficient picked from a parameter, say - so the
        hoist that follows computes both arms and the select once, ahead of the
        loop, instead of branching on every sample. The unselected arm is
        evaluated where the source would not have, which costs time once per
        block and is otherwise unobservable. A choice the signal makes is left
        alone.

        @returns true if the function was changed.
    */
    bool ifConversion (YdspIrFunction& fn, bool speculateLoopInvariantArms = false);

    /** Keeps the elements of a small state array in registers across the
        sample loop, the way scalar state already is.

        An array the per-sample kernel only ever indexes with compile-time
        constants (the stages of a phaser or a ladder written as `z[0]`,
        `z[1]`, ...) is a set of scalars in disguise. Each element it touches is
        loaded once ahead of the sample loop, read and written as a register
        inside it, and stored back after it, so the value a stage carries from
        one sample to the next no longer goes through memory.

        Arrays with any other access keep their loads and stores: an index the
        optimizer cannot fold, a widened access, an access outside the sample
        loop. So do arrays longer than a few elements, and everything once the
        kernel already carries enough promoted elements, since each one holds a
        register for the whole loop. Init and event-handler functions are left
        alone; they see the values the kernel stored back.

        @returns true if the function was changed.
    */
    bool promoteStateArrays (YdspIrFunction& fn);

    /** Rewrites `x * k1 * k2` as `x * (k1 * k2)` when k1 and k2 are fixed for
        the whole call (constants, parameters, values computed from them ahead
        of every loop) and x is not, so the per-sample work is one multiply
        instead of two.

        The product of the two fixed factors is computed once in the entry
        block. Regrouping a product changes its rounding, so the optimizer only
        runs this under fastMath.

        @returns true if the function was changed.
    */
    bool combineInvariantFactors (YdspIrFunction& fn);

    /** Runs the store-to-load-forwarding pass over the given function.

        Rewrites a state-array load into a move from the value most recently
        stored to that same element, so `a[i] = x; ... = a[i];` stops going
        through memory.

        Forwards both within a block and across strictly dominating blocks when
        single-definition SSA dominance guarantees that the index and stored
        value remain valid and no intervening aliasing store, `emitEvent`, or
        loop-backedge write reaches the load.
        An intervening store is skipped only when the complete element ranges
        are disjoint. Partial vector overlap, uncertain aliases, different
        element types and event emission block forwarding.

        Preserves value widths and may run after vectorization and unrolling.

        @returns true if the function was changed.
    */
    bool storeToLoadForwarding (YdspIrFunction& fn);

    /** Runs the dead-code-elimination pass over the given function.

        Removes value-producing instructions whose result is never used,
        iterating to a fixed point so removal chains (e.g. an unused load
        feeding an unused multiply) are fully cleaned up.

        @returns true if the function was changed.
    */
    bool deadCodeElimination (YdspIrFunction& fn);
    bool eliminateDeadPrivateArrayStores (YdspIrFunction& fn);

    /** Removes basic blocks unreachable from the entry block.

        A lowered function with early returns leaves the joins of if/else
        regions whose both arms return as blocks nothing ever branches into;
        their edges to live blocks would otherwise confuse the register
        allocator's liveness pass. The pass compacts the reachable blocks and
        rewrites terminator and loop region indices so the codegen never sees a
        dead block.
    */
    void removeUnreachableBlocks (YdspIrFunction& fn);

    /** Runs the loop-invariant-code-motion pass over the given function.

        Hoists pure, invariant computations out of bounded loops into the
        function entry block. Only single-assignment values defined in the
        entry block (or constants) are ever treated as invariant - loop-carried
        registers (the induction variable is written both by the prologue and
        the loop body) and path-dependent registers redefined inside the loop
        are not - and loads from input/output streams, params and state memory
        are conservatively left in place.
    */
    void loopInvariantCodeMotion (YdspIrFunction& fn);

    /** Fuses adjacent loops with identical bounds into one.

        Both loops must start at zero and step by one. Memory must be disjoint
        except for a second loop reading state array elements the first writes
        at the same or an earlier iteration. Only matching positive strides and
        offsets allow forwarding. Index arithmetic must not overflow. Producer-consumer
        loops stay separate if only one can use SIMD. Forwarded reads can
        leave a private intermediate array with no observable stores.

        Runs after loop-invariant code motion and before the vectorizer, so a
        fused loop is widened and unrolled as one.

        @see fullyUnrollBoundedLoops
    */
    void loopFusion (YdspIrFunction& fn);

    /** Fully unrolls every small constant-trip-count loop in the function.

        The body is copied into the preheader once per iteration, in order.
        Iteration-local temporaries receive fresh value IDs; carried and escaping
        values retain their IDs. Known induction values become constants when
        the body does not assign the induction variable itself, preserving the
        final induction value while exposing constant array offsets and FMA
        opportunities. The per-iteration bound compare and back edge disappear.

        No block is added, removed or reordered, which is what the wasm
        backend's region recovery and every loop bound depend on: the header and
        the body are emptied and left falling through, the same trick
        ifConversion() uses. The loop's entry in `fn.loops` stays, so the report
        still knows the worst-case iteration count, but it is marked `unrolled`
        so no backend tries to recover a loop region around blocks that no
        longer branch.

        Runs after the vectorizer, so a widened loop is unrolled at its widened
        trip count (16 modes at four lanes is four copies, not sixteen) - and
        running before it would leave nothing loop-shaped to widen.

        Loops containing math calls are limited to two iterations, one four-lane
        native call per iteration and 64 copied instructions. A conservative
        liveness estimate permits at most two vectors and eight scalar values
        across the call. Scalar calls and targets without vector math stay rolled.
        Short four-lane phase and sine bodies on packed FMA targets can instead
        run two iterations per branch, keeping the original accumulation order.
    */
    void fullyUnrollBoundedLoops (YdspIrFunction& fn);

    /** Balances a widened reduction chain into a tree.

        A serial widened reduction `acc = ((acc + x1) + x2) + ...` has a
        dependency depth of one vector add per unrolled copy. The pass pairs
        the independent addends into a balanced tree (depth ceil(log2(n+1)),
        snapshotting the pre-chain accumulator value as one more leaf) instead
        of a chain, which is what the latency-bound reduction of a widened
        bank-loop is sensitive to. Kept behind the unroller: only an unrolled
        loop exposes the addends as separate values.

        Only plain additions under `fastMath` are reassociated. Explicit
        `fma()` calls retain their original addends. A long fast chain (more
        than eight links) is not balanced into
        a tree, which would hold every addend at once, but summed into four
        running partials that take the addends in turn.
    */
    void splitWidenedReductionChains (YdspIrFunction& fn);

    /** Replaces complete signed Walsh-Hadamard sums with shared butterflies in fast mode. */
    bool factorHadamardSums (YdspIrFunction& fn);

    /** Shares the common and opposite contributions of constant output mixes. */
    bool factorOppositeMixRows (YdspIrFunction& fn);

    /** Rewrites `t = a * b; r = t + c` into `r = fma (a, b, c)`.

        The product must be defined once and both factors must still be
        available at the add. Normally the add is the only reader. In fast
        math a scalar feedback stage can also fuse a product read by a
        second scaling operation, which retains the rounded product. Handles
        packed float32 when the target has a packed FMA instruction.

        When both of the add's operands are such multiplies, only one can be
        fused, and which one is a latency decision - see the comment at the
        choice. Removing the multiply is left to dead-code elimination, which
        has to run afterwards for the pass to pay for itself.

        @see setContractionEnabled
    */
    void contractMultiplyAdd (YdspIrFunction& fn);

    /** Reorders a chain of fused multiply-adds so the term that arrives last
        is added last.

        `a * b + c - d * e` contracts to two chained operations, and the order
        the source spells decides which product has to go through both. When
        `b` is the output of the previous stage (a phaser, a ladder) or the
        value fed back from the previous sample (the `y1` of a biquad), that
        order doubles the latency of the path the kernel is limited by. The
        pass estimates when each operand becomes available, counting a value
        the block recomputes from itself as the latest of all, and regroups
        sums of three terms when that shortens the chain.

        Reordering additions changes the rounding, so this only runs under
        fastMath.

        @see setFastMath, contractMultiplyAdd
    */
    void rebalanceMultiplyAddChains (YdspIrFunction& fn);

    /** Expands scalar fused operations for targets without FMA. An explicit
        fma() keeps its single rounding, one formed by contraction becomes a
        multiply and an add.

        @see setTargetHasFusedMultiplyAdd
    */
    void lowerFusedMultiplyAdd (YdspIrFunction& fn);

    /** Lowers scalar and packed float32 transcendentals (`exp`, `tanh`,
        `sin`, `cos`, `log`, `log10`, `pow`, `atan`, `atan2`) into branchless
        minimax polynomial + range-reduction sequences when `fn.fastMath` is
        enabled, avoiding external `libm`/SLEEF call boundaries.
    */
    bool lowerFastMathTranscendentals (YdspIrFunction& fn);

    /** Lowers widened (`lanes > 1`) float32 `tanh`, and range-proven `sin`/`cos`
        (`|x| <= 128`), into `<= 1 ULP` inline SIMD sequences in strict mode when
        target vector math is available.
    */
    bool lowerStrictVectorTranscendentals (YdspIrFunction& fn);

    /** Distributes mixed stateful+stateless sample loops into strip-mined
        chunked loops so stateless feedforward stages can be widened.
    */
    bool distributeSampleLoop (YdspIrFunction& fn);

    /** Runs the stages of a filter cascade next to each other, each on an earlier sample
        than the one before it, four to a vector. */
    bool staggerCascades (YdspIrFunction& fn);

    /** Rewrites outputs that are sums and fixed multiples of the same signals, such as
        `(x * a + y * b) * c`, as one multiply per signal: `x * (a * c) + y * (b * c)`.

        The factors are worked out once in front of the loop. This changes the rounding, so
        the optimizer only runs it under fastMath, and only where it saves enough of the work.

        @returns true if the function was changed.
    */
    bool foldFixedMixes (YdspIrFunction& fn);

    /** Bypasses stationary per-channel controls after their first update. */
    void specializeControlArrays (YdspIrFunction& fn);

    /** Shares cleared private history cells that receive identical updates. */
    void mergePrivateHistories (YdspIrFunction& fn);

    /** Packs isomorphic parallel scalar chains in basic blocks into 4- or
        8-lane vector operations (Superword-Level Parallelism).
    */
    bool slpVectorize (YdspIrFunction& fn);

    /** Schedules instructions within basic blocks using critical-path latency
        and register-pressure heuristics.
    */
    bool scheduleInstructions (YdspIrFunction& fn);

    //==============================================================================
    /** Populates the execution report from an optimized IR program. */
    static void buildReport (const YdspIrProgram& program, YdspExecutionReport& report);

private:
    void runPasses (YdspIrFunction& fn);
    bool hasMixedVectorization (YdspIrFunction& fn, const YdspIrLoop& first, const YdspIrLoop& second) const;

    YdspDiagnostics& diagnostics;
    bool tracingEnabled = false;
    bool vectorizationEnabled = false;
    int vectorWidth = YdspVectorizer::vectorWidth;
    YdspLoopSchedule loopSchedule = YdspLoopSchedule::automatic;
    bool keepLoopsSeparate = false;
    bool unrollingEnabled = false;
    bool tapMirroringEnabled = false;
    bool largeStateLocalityEnabled = false;
    bool stateSectionSchedulingEnabled = false;
    bool roundedControlSpecializationEnabled = false;
    bool reductionSplittingEnabled = false;
    bool contractionEnabled = false;
    bool fastMath = false;
    bool targetHasFusedMultiplyAdd = true;
    bool targetHasPackedFusedMultiplyAdd = false;
    bool targetHasVectorRamp = false;
    bool vectorMathEnabled = false;
};

} // namespace yup
