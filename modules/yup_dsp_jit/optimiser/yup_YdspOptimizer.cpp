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

namespace yup
{

int YdspIrFunction::getInstructionCount() const noexcept
{
    int count = 0;

    for (const auto& block : blocks)
        count += static_cast<int> (block.insts.size());

    return count;
}

//==============================================================================

namespace
{

String vectorizationReasonText (YdspVectorizationReason reason)
{
    switch (reason)
    {
        case YdspVectorizationReason::widened:
            return "widened";

        case YdspVectorizationReason::notVectorizable:
            return "the loop is not vectorizable";

        case YdspVectorizationReason::unsupportedLoopBound:
            return "the loop bound is not a compile-time constant or blockSize";

        case YdspVectorizationReason::multiBlockBody:
            return "the loop body contains control flow (an if or a nested loop)";

        case YdspVectorizationReason::nonConstantStart:
            return "the loop start is not a compile-time constant";

        case YdspVectorizationReason::nonzeroStart:
            return "a blockSize loop must start at 0";

        case YdspVectorizationReason::shortTripCount:
            return "the loop span is shorter than one vector";

        case YdspVectorizationReason::missingHeaderCompare:
            return "the loop header does not hold exactly one `i < bound` compare";

        case YdspVectorizationReason::unrecognizedInductionUpdate:
            return "the loop body does not end with `next = i + 1; i = next`";

        case YdspVectorizationReason::inductionUsedAsValue:
            return "the loop variable is used as a value instead of only as an array/stream index";

        case YdspVectorizationReason::indirectAccess:
            return "an element is reached through an index other than the loop variable";

        case YdspVectorizationReason::unrecognizedAccumulation:
            return "a value carried across iterations is not of the form `acc = acc + x`";

        case YdspVectorizationReason::loopCarriedValue:
            return "the loop writes a value that escapes the loop (scalar state, `'`, `@` or `smooth`)";

        case YdspVectorizationReason::unsupportedWidenedOp:
            return "an unsupported operation consumes a widened value";

        case YdspVectorizationReason::unsupportedWidenedType:
            return "a widened value is not float32";

        case YdspVectorizationReason::stateWriteInBody:
            return "the loop writes scalar state, a param or an event field";

        case YdspVectorizationReason::invariantStreamStore:
            return "a stream store does not go through the loop variable";

        case YdspVectorizationReason::traceInBody:
            return "the loop records a trace message";

        case YdspVectorizationReason::emitInBody:
            return "the loop emits an output event";

        case YdspVectorizationReason::nothingToWiden:
            return "the loop has no array or stream access to widen";

        case YdspVectorizationReason::runtimeBoundWithoutStreams:
            return "a blockSize-bound loop needs a stream access at the loop variable";

        case YdspVectorizationReason::streamOverlapUnprovable:
            return "a stream store may overlap another stream the loop reads at a fixed index, or the loop has no scalar remainder to fall back to";

        case YdspVectorizationReason::keptScalarForContraction:
            return "the body has a fused multiply-add chain that must stay scalar to round once";

        default:
            break;
    }

    return "the loop is not vectorizable";
}

} // namespace

//==============================================================================

String YdspVectorizationResult::describe() const
{
    if (reason == YdspVectorizationReason::widened)
        return "loop " + String (loopId) + " was widened to " + String (laneCount) + " lanes";

    return "loop " + String (loopId) + " was not vectorized: " + vectorizationReasonText (reason);
}

int YdspVectorizationReport::countWidened() const noexcept
{
    int count = 0;

    for (const auto& result : loops)
        if (result.widened())
            ++count;

    return count;
}

StringArray YdspVectorizationReport::rejectionReasons() const
{
    StringArray reasons;

    for (const auto& result : loops)
    {
        if (result.widened())
            continue;

        const auto text = vectorizationReasonText (result.reason);

        if (! reasons.contains (text))
            reasons.add (text);
    }

    return reasons;
}

//==============================================================================

YdspOptimizer::YdspOptimizer (YdspDiagnostics& diagnostics)
    : diagnostics (diagnostics)
{
}

//==============================================================================

std::unique_ptr<YdspIrProgram> YdspOptimizer::build (const YdspAnalyzedProgram& program)
{
    auto ir = std::make_unique<YdspIrProgram>();
    ir->analyzed = &program;

    for (const auto& processor : program.processors)
    {
        // The state layout is computed once per processor and shared by the
        // kernel, the init kernel and every event-handler function.
        const auto layout = detail::computeStateLayout (processor, diagnostics);
        if (diagnostics.hasErrors())
            return nullptr;

        // Beyond several register files, carrying every slot makes the back edge copy spills to spills.
        const bool directState = largeStateLocalityEnabled && processor.mode == YdspProcessMode::sample
                              && layout.float32ScalarSlots.size() >= 128;
        auto function = YdspIrBuilder::buildProcessKernel (processor, layout, &program.functions, tracingEnabled ? &ir->traceSites : nullptr, diagnostics, directState);

        // Resolve the voice-activity flag to a byte offset in the scalar
        // segment, whose region order is [f32][i32][f64][i64]. This has to run
        // after build(): the hidden ' / @ / smooth slots it allocates grow
        // float32Scalars past the declared layout and so shift the i32 region
        // base (the declared slot index itself is stable). The optimizer passes
        // never change the counts, so running before or after them is the same.
        if (processor.activityState != nullptr)
        {
            const auto slot = layout.int32ScalarSlots.find (processor.activityState);

            if (slot != layout.int32ScalarSlots.end())
                function->activityByteOffset = function->float32Scalars * 4 + slot->second * 4;
        }

        function->name = processor.decl->name;

        runPasses (*function);

        ir->kernels.push_back (std::move (function));

        // A processor with an init block gets a second one-shot kernel that
        // runs once before audio (it shares the processor's state layout).
        if (processor.decl->init != nullptr)
        {
            auto initFunction = std::make_unique<YdspIrFunction>();

            YdspIrBuilder::Config initConfig;
            initConfig.isInit = true;
            initConfig.sharedLayout = ir->kernels.back().get();
            initConfig.programFunctions = &program.functions;
            initConfig.traceSites = tracingEnabled ? &ir->traceSites : nullptr;

            YdspIrBuilder initBuilder (*initFunction, processor, diagnostics, layout, initConfig);
            initBuilder.build();

            initFunction->name = processor.decl->name;

            runPasses (*initFunction);

            ir->kernels.push_back (std::move (initFunction));
        }

        // One generated machine function per event handler, sharing the
        // kernel's state layout (ir->kernels.back() is the init kernel when
        // one exists, which itself adopted the kernel's final counts).
        for (const auto& handler : processor.eventHandlers)
        {
            auto handlerFunction = std::make_unique<YdspIrFunction>();

            YdspIrBuilder::Config handlerConfig;
            handlerConfig.isEventHandler = true;
            handlerConfig.eventHandler = &handler;
            handlerConfig.sharedLayout = ir->kernels.back().get();
            handlerConfig.programFunctions = &program.functions;
            handlerConfig.traceSites = tracingEnabled ? &ir->traceSites : nullptr;

            YdspIrBuilder handlerBuilder (*handlerFunction, processor, diagnostics, layout, handlerConfig);
            handlerBuilder.build();

            handlerFunction->name = processor.decl->name + "." + handler.decl->shapeName;

            runPasses (*handlerFunction);

            ir->eventHandlers.push_back (std::move (handlerFunction));
        }
    }

    if (diagnostics.hasErrors())
        return nullptr;

    return ir;
}

//==============================================================================

void YdspOptimizer::buildReport (const YdspIrProgram& program, YdspExecutionReport& report)
{
    report.getKernels().clear();

    for (const auto& kernel : program.kernels)
    {
        YdspKernelReport entry;
        entry.name = String (kernel->name);
        entry.instructionCount = kernel->getInstructionCount();

        std::vector<const YdspIrLoop*> loops;
        for (const auto& loop : kernel->loops)
        {
            entry.loopBounds.add (String (loop.bound.toString()));
            if (loop.bound.kind == YdspLoopBoundKind::constant)
                loops.push_back (&loop);
        }

        // Builders finish inner loops first. Walk in header order instead,
        // accumulating the enclosing product only at each innermost loop.
        std::sort (loops.begin(), loops.end(), [] (const auto* a, const auto* b)
        {
            return a->headerBlock < b->headerBlock;
        });

        struct Region
        {
            int exit;
            int product;
        };

        std::vector<Region> parents;
        int boundedIterations = loops.empty() ? 1 : 0;
        for (size_t i = 0; i < loops.size(); ++i)
        {
            const auto& loop = *loops[i];
            while (! parents.empty() && parents.back().exit <= loop.headerBlock)
                parents.pop_back();

            const int outer = parents.empty() ? 1 : parents.back().product;
            const int bound = loop.bound.constant;
            if (bound < 0 || (bound > 0 && outer > std::numeric_limits<int>::max() / bound)
                || loop.headerBlock < 0 || loop.exitBlock <= loop.headerBlock
                || (! parents.empty() && loop.exitBlock > parents.back().exit))
            {
                entry.provenRealtimeSafe = false;
                break;
            }

            const int product = outer * bound;
            if (i + 1 < loops.size() && loops[i + 1]->headerBlock < loop.exitBlock)
                parents.push_back ({ loop.exitBlock, product });
            else if (product > std::numeric_limits<int>::max() - boundedIterations)
            {
                entry.provenRealtimeSafe = false;
                break;
            }
            else
                boundedIterations += product;
        }

        entry.boundedIterationCount = entry.provenRealtimeSafe ? boundedIterations : 0;
        entry.vectorized = kernel->vectorized;
        entry.vectorWidth = kernel->vectorWidth;
        entry.loopVectorization.loops = kernel->vectorizationResults;

        entry.unrolled = std::any_of (kernel->loops.begin(), kernel->loops.end(), [] (const YdspIrLoop& loop)
        {
            return loop.unrolled;
        });

        entry.reductionSplit = kernel->reductionSplit;

        report.getKernels().push_back (std::move (entry));
    }
}

//==============================================================================

namespace
{

/** True when the function holds a transcendental that a widened loop would
    lower through the 4-lane SLEEF set (under `fastMath`, the 9 IR-lowered
    ops run inline at full target width instead of calling SLEEF).
*/
bool functionUsesSleefVectorMath (const YdspIrFunction& fn)
{
    for (const auto& block : fn.blocks)
        for (const auto& inst : block.insts)
            if (isTranscendental (inst.op) && ! (fn.fastMath && isInlineFastMathTranscendental (inst.op)))
                return true;

    return false;
}

// Mirror the last ring so (cursor - tap) & mask becomes a constant
// displacement from the first tap. Do this after scheduling: the overlapping
// bases must not be treated as independent arrays by memory optimizations.
bool mirrorTapHistory (YdspIrFunction& fn)
{
    if (fn.int32ArrayElements || fn.float64ArrayElements || fn.int64ArrayElements)
        return false;

    const auto ring = std::find_if (fn.stateArrays.begin(), fn.stateArrays.end(), [&] (const auto& array)
    {
        return array.privateToProcess && array.startsCleared && array.type == YdspValueType::float32Type
            && array.length >= 8 && array.length <= 128 && isPowerOfTwo (array.length)
            && array.base + array.length == fn.float32ArrayElements;
    });
    if (ring == fn.stateArrays.end())
        return false;

    const YdspValueUseCounts counts (fn);
    std::vector<const YdspIrInst*> defs (fn.valueTypes.size());
    YdspIrBlock* body = nullptr;
    YdspIrInst* store = nullptr;
    for (auto& block : fn.blocks)
        for (auto& inst : block.insts)
        {
            if (inst.op == YdspIrOp::constI && counts.definedOnce (inst.result))
                defs[static_cast<size_t> (inst.result)] = &inst;
            if (inst.op != YdspIrOp::storeStateArrayF || inst.memIndex != ring->base)
                continue;
            if (store != nullptr || fn.laneCountOf (inst.b) != 1)
                return false;
            body = &block;
            store = &inst;
        }
    if (store == nullptr)
        return false;

    const auto definition = [&] (int id) { return id >= 0 ? defs[static_cast<size_t> (id)] : nullptr; };
    std::vector<std::pair<YdspIrInst*, int>> taps;
    for (auto& load : body->insts)
    {
        if (load.result == store->a)
            break;
        if ((load.op == YdspIrOp::subI || load.op == YdspIrOp::andI) && counts.definedOnce (load.result))
            defs[static_cast<size_t> (load.result)] = &load;
        if (&load < store)
            continue;
        if (load.op != YdspIrOp::loadStateArrayF || load.memIndex != ring->base || fn.laneCountOf (load.result) != 1)
            continue;
        const auto* mask = definition (load.a);
        if (mask == nullptr || mask->op != YdspIrOp::andI)
            continue;
        const auto* lengthMask = definition (mask->b);
        const auto* index = definition (mask->a);
        if (lengthMask == nullptr || lengthMask->op != YdspIrOp::constI || lengthMask->ivalue != ring->length - 1
            || index == nullptr || index->op != YdspIrOp::subI || index->a != store->a
            || (index->saturatingIntegerArithmetic && ! index->overflowFreeIntegerArithmetic))
            continue;
        const auto* tap = definition (index->b);
        if (tap != nullptr && tap->op == YdspIrOp::constI && tap->ivalue >= 0 && tap->ivalue < ring->length)
            taps.emplace_back (&load, static_cast<int> (tap->ivalue));
    }
    if (taps.size() < 8)
        return false;

    for (const auto& [load, tap] : taps)
    {
        load->a = store->a;
        if (tap != 0)
            load->memIndex += ring->length - tap;
    }
    auto mirror = *store;
    mirror.memIndex += ring->length;
    body->insts.insert (body->insts.begin() + (store - body->insts.data()) + 1, mirror);
    fn.float32ArrayElements += ring->length;
    return true;
}

} // namespace

//==============================================================================

void YdspOptimizer::runPasses (YdspIrFunction& fn)
{
    // Mirror the compile-mode flags onto the function so the codegen - which
    // receives only the IR - can pick the math lowering (SLEEF u35 vs u10 vs
    // libm) without an options object.
    fn.fastMath = fastMath;
    fn.vectorMathEnabled = vectorMathEnabled;
    fn.packedFmaAvailable = targetHasPackedFusedMultiplyAdd;
    fn.vectorRampAvailable = targetHasVectorRamp;

    const auto simplify = [this, &fn]
    {
        for (int i = 0; i < 4; ++i)
        {
            bool changed = constantFolding (fn);
            changed |= algebraicSimplification (fn);
            changed |= ifConversion (fn);
            changed |= storeToLoadForwarding (fn);
            changed |= copyPropagation (fn);
            changed |= eliminateProvenBoundsChecks (fn);
            changed |= commonSubexpressionElimination (fn);
            changed |= deadCodeElimination (fn);

            if (! changed)
                break;
        }
    };

    simplify();

    // Once the indices are folded: the moves this leaves behind are what the
    // second round and the write-back fold clean up.
    if (promoteStateArrays (fn))
        simplify();

    // Construct SSA, run dominator-tree GVN and cross-block scalar passes to a
    // fixed point, hoist loop invariants, then lower cleanly out of SSA before
    // structured loop transforms, vectorization and backend codegen.
    constructSsa (fn);

    for (int i = 0; i < 4; ++i)
    {
        bool changed = constantFolding (fn);
        changed |= globalValueNumbering (fn);
        changed |= storeToLoadForwarding (fn);
        changed |= copyPropagation (fn);

        while (deadCodeElimination (fn))
            changed = true;

        if (! changed)
            break;
    }

    loopInvariantCodeMotion (fn);
    globalValueNumbering (fn);

    while (deadCodeElimination (fn)) {}

    destructSsa (fn);

    // A `?:` whose arms the hoist has shown to be fixed for the block: as a
    // select it leaves the sample loop too, with everything computed from it.
    if (ifConversion (fn, true))
    {
        loopInvariantCodeMotion (fn);
        commonSubexpressionElimination (fn);
        deadCodeElimination (fn);
    }

    // After the hoist, which is what puts a constant factor in the entry block.
    if (fastMath && combineInvariantFactors (fn))
        deadCodeElimination (fn);

    // Fuse adjacent same-bound loops before the vectorizer so the merged loop
    // is widened and unrolled as one (the per-loop overhead it removes only
    // matters once loop transforms run, so the scalar baseline skips it).
    if (vectorizationEnabled || unrollingEnabled)
        loopFusion (fn);

    // The vectorizer runs last, and deliberately so: it relies on LICM having
    // already hoisted the loop-invariant work (a bank's shared drive term, its
    // coefficients) into the preheader, where it stays scalar and is broadcast
    // once, and the scalar algebraic passes do not preserve lanes - constant
    // folding a `vsplat` of a literal, say, would silently drop its width.
    //
    // On a target that contracts but has no packed fused multiply-add, an
    // implicit per-sample stream loop holding a fusable mul->add/sub chain is
    // kept scalar (see the vectorizer docs): the chain is fused here
    // afterwards and lowered through the exact float64 expansion, whereas a
    // widened chain would round twice. Constant-bound bank loops are
    // unaffected.
    if (vectorizationEnabled && ! fn.isEventHandler)
    {
        removeUnreachableBlocks (fn);
        detail::mergeStraightLineBlocks (fn);

        if (distributeSampleLoop (fn))
            deadCodeElimination (fn);

        const int effectiveWidth = (fn.vectorMathEnabled && vectorWidth > 4 && functionUsesSleefVectorMath (fn))
                                     ? 4
                                     : vectorWidth;

        if (YdspVectorizer::run (fn, effectiveWidth, contractionEnabled && ! targetHasPackedFusedMultiplyAdd))
            deadCodeElimination (fn);
    }

    // After the vectorizer, so a widened loop is unrolled at its widened trip
    // count - four copies of a four-lane body, not sixteen of a scalar one -
    // and because unrolling first would leave nothing loop-shaped to widen.
    // The DCE that follows collects the bound compare the unroll orphans.
    if (unrollingEnabled)
    {
        fullyUnrollBoundedLoops (fn);
        deadCodeElimination (fn);

        // Unrolling exposes constant indices into compile-time-constant arrays
        // (such as constant pan/gain tables); fold them before forwarding and SLP.
        if (constantFolding (fn))
            deadCodeElimination (fn);
    }

    // This cleanup compares full access ranges and preserves vector lane counts.
    // The scalar algebraic passes above must not run on the widened function.
    if ((fn.vectorized || unrollingEnabled) && storeToLoadForwarding (fn))
    {
        if (unrollingEnabled)
            eliminateDeadPrivateArrayStores (fn);
        deadCodeElimination (fn);
    }

    // Promote small constant-indexed state arrays exposed by loop unrolling
    // (for example, unrolled biquad cascades) before SLP vectorizes copies.
    if (unrollingEnabled && promoteStateArrays (fn))
    {
        copyPropagation (fn);
        deadCodeElimination (fn);
    }

    // Pack parallel unrolled / scalar chains (Reverb combs, parallel filters)
    // once unrolling has exposed them and before fast-math lowering expands
    // transcendentals into polynomial sequences.
    if (vectorizationEnabled && ! fn.isEventHandler && slpVectorize (fn))
        deadCodeElimination (fn);

    // Lower float32 fast-math transcendentals inline for both scalar and
    // widened loops/SLP trees before reduction splitting, FMA contraction, and
    // scheduling.
    if (fastMath && lowerFastMathTranscendentals (fn))
        deadCodeElimination (fn);
    else if (! fastMath && fn.vectorMathEnabled && lowerStrictVectorTranscendentals (fn))
        deadCodeElimination (fn);

    // Only reachable once the copies exist: a rolled loop has one add into the
    // accumulator per body, so there is no chain in any single block to split.
    // Nothing downstream re-associates, so this runs last.
    if (reductionSplittingEnabled)
        splitWidenedReductionChains (fn);

    // After the loop transforms, deliberately: contraction forms a widened
    // operation only when the selected target supports packed FMA. Running it
    // earlier would otherwise fuse work the vectorizer was about to widen and
    // then have to decline. The dead-code pass collects the multiplies it
    // orphans - without it the pass adds an instruction rather than removing
    // one.
    if (contractionEnabled)
    {
        contractMultiplyAdd (fn);
        deadCodeElimination (fn);

        if (fastMath)
            rebalanceMultiplyAddChains (fn);
    }

    // Last of all, and outside the switch above: a patch that spells `fma()`
    // out has an `fmaF` to lower whether or not anything was contracted, and
    // the wasm backend rejects the opcode outright rather than guessing.
    if (! targetHasFusedMultiplyAdd)
        lowerFusedMultiplyAdd (fn);

    // After contraction: folds each scalar state write-back (`movF y = v`
    // where v is a fresh arithmetic result used only by that move) into the
    // producer, so the loop-carried chain keeps no per-sample move (the
    // ladder filter's per-stage `fmov`s). Runs last so it sees the fused
    // `fmaF` links; safe for non-SSA redefinitions because nothing reads the
    // carried value between the producer and the move.
    foldStateWriteBacks (fn);

    // After the fold, which leaves a carried counter incremented in place.
    formAdvanceWrap (fn);

    // Split constants used in one interval between calls, and parameter loads
    // used only after the last call, out of the calls' live ranges.
    rematerializePostCallLeaves (fn);

    // Last, so no pass has to see through the copies.
    splitLiveRangesAtLoops (fn);
    deadCodeElimination (fn);

    localizeHighPressureStateIndices (fn);

    // Scheduling across a large bank separates each section's loads from its consumers.
    if (! fn.directFloatState)
        scheduleInstructions (fn);

    if (tapMirroringEnabled && unrollingEnabled && mirrorTapHistory (fn))
        deadCodeElimination (fn);

    // Finally, drop blocks that became unreachable during lowering (the joins
    // of if/else regions whose both arms return early). Their dangling edges to
    // live blocks would otherwise reach the register allocator's liveness pass
    // as a block it never allocated liveness bits for.
    removeUnreachableBlocks (fn);
}

} // namespace yup
