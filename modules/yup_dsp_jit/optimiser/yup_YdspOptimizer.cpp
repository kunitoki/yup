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

Result YdspOptimizer::verifyIr (const YdspIrFunction& fn)
{
    using Op = YdspIrOp;
    const auto validBlock = [&] (int b) { return static_cast<size_t> (b) < fn.blocks.size(); };
    const auto validValue = [&] (int v) { return static_cast<size_t> (v) < fn.valueTypes.size(); };
    for (const auto& loop : fn.loops)
        if (! loop.unrolled && (! validBlock (loop.headerBlock) || ! validBlock (loop.exitBlock)
                                || loop.exitBlock <= loop.headerBlock || ! validValue (loop.induction)
                                || fn.valueTypes[loop.induction] != YdspValueType::int32Type))
            return Result::fail ("Invalid loop " + String (loop.id));

    const YdspValueUseCounts counts (fn);
    int missing = -1;
    forEachValueUse (fn, [&] (int, int, int, int value)
    {
        if (missing < 0 && (! validValue (value) || counts.definitions[value] == 0))
            missing = value;
    });
    if (missing >= 0)
        return Result::fail ("Undefined value v" + String (missing));

    for (int b = 0; b < static_cast<int> (fn.blocks.size()); ++b)
    {
        const auto& block = fn.blocks[b];
        if ((block.term != YdspIrTerm::fallthrough && ! validBlock (block.termTarget))
            || (block.term == YdspIrTerm::branchIf && (! validBlock (block.termTarget2) || ! validValue (block.termCond)
                                                       || fn.laneCountOf (block.termCond) != 1)))
            return Result::fail ("Invalid branch in block " + String (b));

        for (const auto& inst : block.insts)
        {
            const int id = inst.result;
            if (id == -1)
                continue;
            if (! validValue (id))
                return Result::fail ("Invalid result in block " + String (b));
            const int lanes = fn.laneCountOf (id);
            if (lanes != 1 && ! LoopWidener::supportsWidth (lanes))
                return Result::fail ("Invalid width for v" + String (id));
            const auto matches = [&] (int v)
            {
                return validValue (v) && fn.valueTypes[v] == fn.valueTypes[id] && fn.laneCountOf (v) == lanes;
            };
            if (inst.op == Op::phi)
                for (const auto& [pred, value] : inst.phiIncoming)
                    if (! validBlock (pred) || ! matches (value))
                        return Result::fail ("Invalid phi input for v" + String (id));

            const bool fused = inst.op == Op::fmaF || inst.op == Op::fmsubF;
            if (fused || inst.op == Op::addF || inst.op == Op::subF || inst.op == Op::mulF || inst.op == Op::divF)
                if (! isFloatValueType (fn.valueTypes[id]) || ! matches (inst.a) || ! matches (inst.b) || (fused && ! matches (inst.c)))
                    return Result::fail ("Invalid arithmetic operands for v" + String (id));
            if ((inst.op == Op::vinterleaveF || inst.op == Op::vdeinterleaveF || inst.op == Op::vslideF)
                && (lanes == 1 || ! matches (inst.a) || ! matches (inst.b)
                    || (inst.op != Op::vslideF && inst.memIndex != 0 && inst.memIndex != 1)))
                return Result::fail ("Invalid shuffle for v" + String (id));
        }
    }
    return Result::ok();
}

Result YdspOptimizer::checkTarget (const YdspIrFunction& fn) const
{
    using Op = YdspIrOp;
    const int limit = vectorizationEnabled ? vectorWidth : 1;
    for (const auto& block : fn.blocks)
        for (const auto& inst : block.insts)
        {
            if (inst.op == Op::phi)
                return Result::fail ("Unlowered phi in " + fn.name);
            const int lanes = fn.laneCountOf (inst.result);
            if (lanes == 1)
                continue;
            if (lanes > limit || ! LoopWidener::supportsWidth (lanes)
                || ((inst.op == Op::vinterleaveF || inst.op == Op::vdeinterleaveF) && lanes > 8)
                || (inst.op == Op::vrampF && ! targetHasVectorRamp)
                || ((inst.op == Op::fmaF || inst.op == Op::fmsubF) && ! targetHasPackedFusedMultiplyAdd)
                || (isTranscendental (inst.op) && (! vectorMathEnabled || lanes != 4)))
                return Result::fail ("Unsupported " + String (lanes) + "-lane operation at v" + String (inst.result) + " in " + fn.name);
        }
    return Result::ok();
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
            return "an element is reached through an index that does not follow the loop variable, or that another iteration writes";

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

        case YdspVectorizationReason::keptScalarForFolding:
            return "the calls of the body fold to constants once the loop is unrolled";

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

static String describeIterationExpression (const std::vector<const YdspIrLoop*>& loops)
{
    if (loops.empty())
        return "1";

    String expression;
    std::vector<int> exits;
    for (size_t i = 0; i < loops.size(); ++i)
    {
        const auto& loop = *loops[i];
        if (loop.headerBlock < 0 || loop.exitBlock <= loop.headerBlock
            || (i > 0 && loops[i - 1]->headerBlock == loop.headerBlock)
            || (! exits.empty() && loop.exitBlock > exits.back())
            || (loop.bound.kind == YdspLoopBoundKind::constant && loop.bound.constant < 0))
            return {};

        if (loop.bound.kind == YdspLoopBoundKind::blockSizeMinusConst)
            expression << "max(0, " << loop.bound.toString() << ")";
        else if (loop.bound.kind == YdspLoopBoundKind::blockSizePlusConst)
            expression << "(" << loop.bound.toString() << ")";
        else
            expression << loop.bound.toString();

        const auto next = i + 1 < loops.size() ? loops[i + 1]->headerBlock : std::numeric_limits<int>::max();
        if (next < loop.exitBlock)
        {
            expression << " * (";
            exits.push_back (loop.exitBlock);
            continue;
        }

        while (! exits.empty() && exits.back() <= next)
        {
            expression << ")";
            exits.pop_back();
        }
        if (i + 1 < loops.size())
            expression << " + ";
    }
    return expression;
}

void YdspOptimizer::buildReport (const YdspIrProgram& program, YdspExecutionReport& report)
{
    const auto describe = [] (const auto& kernel)
    {
        YdspKernelReport entry;
        entry.name = String (kernel->name);
        entry.isInit = kernel->isInit;
        entry.eventInput = kernel->eventInputName;
        entry.instructionCount = kernel->getInstructionCount();

        std::vector<const YdspIrLoop*> loops;
        for (const auto& loop : kernel->loops)
        {
            entry.loopBounds.add (String (loop.bound.toString()));
            loops.push_back (&loop);
        }

        // Builders finish inner loops first. Walk in header order instead.
        std::sort (loops.begin(), loops.end(), [] (const auto* a, const auto* b)
        {
            return a->headerBlock < b->headerBlock;
        });

        entry.iterationExpression = describeIterationExpression (loops);

        for (size_t block = 0; block < kernel->blocks.size(); ++block)
        {
            for (const auto& inst : kernel->blocks[block].insts)
            {
                if (! isFourierTransform (inst.op))
                    continue;

                auto& site = entry.transforms.emplace_back();
                site.inverse = inst.op == YdspIrOp::ifft;
                const auto index = static_cast<size_t> (inst.memIndex);
                if (index < kernel->transforms.size())
                {
                    const auto& plan = kernel->transforms[index];
                    site.size = plan.size;
                    site.bounded = YdspTransform::supportsSize (plan.size) && plan.inverse == site.inverse;
                }

                if (entry.iterationExpression.isNotEmpty())
                {
                    std::vector<const YdspIrLoop*> enclosing;
                    for (const auto* loop : loops)
                        if (loop->headerBlock <= static_cast<int> (block) && static_cast<int> (block) < loop->exitBlock)
                            enclosing.push_back (loop);

                    site.iterationExpression = describeIterationExpression (enclosing);
                }
            }
        }

        // Preserve the constant-only projection used by boundedIterationCount.
        std::erase_if (loops, [] (const auto* loop) { return loop->bound.kind != YdspLoopBoundKind::constant; });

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
        entry.provenRealtimeSafe = entry.provenRealtimeSafe && entry.iterationExpression.isNotEmpty()
                                && std::all_of (entry.transforms.begin(), entry.transforms.end(), [] (const auto& site) { return site.bounded; });
        entry.vectorized = kernel->vectorized;
        entry.vectorWidth = kernel->vectorWidth;
        entry.loopVectorization.loops = kernel->vectorizationResults;

        entry.unrolled = std::any_of (kernel->loops.begin(), kernel->loops.end(), [] (const YdspIrLoop& loop)
        {
            return loop.unrolled;
        });

        entry.reductionSplit = kernel->reductionSplit;

        return entry;
    };

    report.kernels.clear();
    report.handlers.clear();
    for (const auto& kernel : program.kernels)
        report.kernels.push_back (describe (kernel));
    for (const auto& handler : program.eventHandlers)
        report.handlers.push_back (describe (handler));
}

//==============================================================================

namespace
{

// SLEEF calls require four lanes. Inlined fast math can use the full width.
int effectiveVectorWidth (const YdspIrFunction& fn, int width)
{
    if (fn.vectorMathEnabled && width > 4)
        for (const auto& block : fn.blocks)
            for (const auto& inst : block.insts)
                if (isTranscendental (inst.op) && ! (fn.fastMath && isInlineFastMathTranscendental (inst.op)))
                    return 4;

    return width;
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

// Four consecutive outputs can share a tap without changing the order of
// any sum. Leave short tails, unaligned cursors and forward overlap to the
// original one-sample loop.
void widenFirSamples (YdspIrFunction& fn, const std::vector<YdspIrInst>& taps, int n)
{
    using Op = YdspIrOp;
    if (fn.blocks.size() != 6 || fn.loops.size() != 2 || ! fn.loops[0].unrolled
        || fn.loops[1].headerBlock != 1 || fn.loops[1].exitBlock != 5 || fn.loops[1].bound.kind != YdspLoopBoundKind::blockSize
        || fn.blocks[0].term != YdspIrTerm::fallthrough || fn.blocks[2].term != YdspIrTerm::fallthrough
        || ! fn.blocks[3].insts.empty() || fn.blocks[3].term != YdspIrTerm::fallthrough
        || fn.blocks[4].term != YdspIrTerm::branch || fn.blocks[4].termTarget != 1)
        return;

    auto& entry = fn.blocks[0].insts;
    auto& header = fn.blocks[1];
    const auto& step = fn.blocks[4].insts;
    const int index = fn.loops[1].induction, cursor = taps[1].a;
    if (header.term != YdspIrTerm::branchIf || header.termTarget != 2 || header.termTarget2 != 5
        || header.insts.size() != 1 || header.insts[0].op != Op::ltI || header.insts[0].a != index
        || header.termCond != header.insts[0].result || fn.blocks[5].term != YdspIrTerm::fallthrough
        || fn.valueTypes[cursor] != YdspValueType::int32Type || taps[0].a != index
        || step.size() != 6 || step[0].op != Op::addI || step[0].a != cursor
        || step[1].op != Op::andI || step[1].a != step[0].result || step[1].b != taps[6].b
        || step[2].op != Op::storeOutput || step[2].a != index || step[2].b != taps[2].result
        || step[3].op != Op::addI || step[3].a != index || step[3].b != step[0].b
        || step[4].op != Op::movI || step[4].a != step[1].result || step[4].result != cursor
        || step[5].op != Op::movI || step[5].a != step[3].result || step[5].result != index
        || fn.blocks[5].insts.size() != 1 || fn.blocks[5].insts[0].op != Op::storeStateI || fn.blocks[5].insts[0].a != cursor
        || std::none_of (entry.begin(), entry.end(), [&] (const auto& op)
        { return op.op == Op::constI && op.result == step[0].b && op.ivalue == 1; }))
        return;

    constexpr auto integer = YdspValueType::int32Type;
    constexpr auto address = YdspValueType::int64Type;
    constexpr auto flag = YdspValueType::boolType;
    constexpr auto real = YdspValueType::float32Type;
    const auto emit = [&] (auto& out, Op op, YdspValueType type, int a = -1, int b = -1, int slot = -1, int literal = 0)
    {
        const int result = static_cast<int> (fn.valueTypes.size());
        fn.valueTypes.push_back (type);
        fn.valueLanes.push_back (type == real ? 4 : 1);
        out.push_back (YdspIrInst { op, result, a, b, -1, slot, 0.0, literal });
        return result;
    };
    const int input = emit (entry, Op::loadInputAddress, address, -1, -1, taps[0].memIndex);
    const int output = emit (entry, Op::loadOutputAddress, address, -1, -1, step[2].memIndex);
    const int distance = emit (entry, Op::subI, address, output, input);
    const int lastByte = emit (entry, Op::constI, address, -1, -1, -1, 4 * sizeof (float) - 1);
    const int safe = emit (entry, Op::orB, flag, emit (entry, Op::eqI, flag, input, output), emit (entry, Op::ltUI, flag, lastByte, distance));
    const int four = emit (entry, Op::constI, integer, -1, -1, -1, 4);
    const int three = emit (entry, Op::constI, integer, -1, -1, -1, 3);
    const int zero = emit (entry, Op::constI, integer);
    const int aligned = emit (entry, Op::eqI, flag, emit (entry, Op::andI, integer, cursor, three), zero);
    const int limit = emit (entry, Op::subI, integer, header.insts[0].b, three);
    const int end = emit (entry, Op::selectB, integer, emit (entry, Op::andB, flag, aligned, safe), limit);
    entry.back().c = zero;

    YdspIrBlock check, body;
    check.term = YdspIrTerm::branchIf;
    check.termCond = emit (check.insts, Op::ltI, flag, index, end);
    check.termTarget = 2;
    check.termTarget2 = 3;
    auto& hot = body.insts;
    const int base = taps[1].memIndex;
    const int samples = emit (hot, Op::loadInput, real, index, -1, taps[0].memIndex);
    // Write only the upper copy until the oldest taps have read the lower one.
    hot.push_back ({ Op::storeStateArrayF, -1, cursor, samples, -1, base + n });
    int sum = emit (entry, Op::vsplat, real, taps[2].a);
    for (int i = 0; i < n; ++i)
    {
        const int weight = emit (entry, Op::vsplat, real, taps[4 + 8 * i].result);
        const int window = i == 0 ? samples : emit (hot, Op::loadStateArrayF, real, cursor, -1, base + n - i);
        const int product = emit (hot, Op::mulF, real, window, weight);
        sum = emit (hot, Op::addF, real, sum, product);
    }
    hot.push_back ({ Op::storeStateArrayF, -1, cursor, samples, -1, base });
    hot.push_back ({ Op::storeOutput, -1, index, sum, -1, step[2].memIndex });
    const int next = emit (hot, Op::addI, integer, cursor, four);
    hot.push_back ({ Op::andI, cursor, next, step[1].b });
    hot.push_back ({ Op::addI, index, index, four });
    body.term = YdspIrTerm::branch;
    body.termTarget = 1;

    header.termTarget += 2;
    header.termTarget2 += 2;
    fn.blocks[4].termTarget += 2;
    for (auto& loop : fn.loops)
    {
        loop.headerBlock += 2;
        loop.exitBlock += 2;
    }
    fn.blocks.insert (fn.blocks.begin() + 1, 2, YdspIrBlock {});
    fn.blocks[1] = std::move (check);
    fn.blocks[2] = std::move (body);
    fn.loops.push_back ({ 2, 1, 3, index, { YdspLoopBoundKind::blockSize, 0 } });
}

// Reverse each group of weights once, then read the mirrored history in
// ascending address order.
bool packFirTaps (YdspIrFunction& fn, bool splitSums)
{
    using Op = YdspIrOp;
    if (! fn.isSampleMode || fn.isInit || fn.isEventHandler || fn.vectorized || fn.stateArrays.size() != 2 || fn.blocks.empty()
        || fn.int32ArrayElements || fn.float64ArrayElements || fn.int64ArrayElements)
        return false;

    const auto& coefficients = fn.stateArrays.front();
    const auto& ring = fn.stateArrays.back();
    const int n = ring.length;
    if (! ring.privateToProcess || ! ring.startsCleared || ! coefficients.readOnlyInProcess
        || ring.type != YdspValueType::float32Type || coefficients.type != ring.type
        || n < 16 || n > 64 || ! isPowerOfTwo (n) || coefficients.length != n || ring.base + n != fn.float32ArrayElements)
        return false;

    const YdspValueUseCounts counts (fn);
    auto& entry = fn.blocks.front().insts;
    const auto literal = [&] (int v, int value)
    {
        return counts.definedOnce (v) && std::any_of (entry.begin(), entry.end(), [=] (const auto& op)
        { return op.op == Op::constI && op.result == v && op.ivalue == value; });
    };
    int writes = 0;
    for (const auto& block : fn.blocks)
        for (const auto& op : block.insts)
            if (op.op == Op::storeStateArrayF && op.memIndex == ring.base)
                ++writes;
    if (writes != 1)
        return false;

    for (auto& block : fn.blocks)
    {
        auto& ops = block.insts;
        if (&ops == &entry || ops.size() < static_cast<size_t> (3 + 8 * n) || ops[0].op != Op::loadInput
            || ops[1].op != Op::storeStateArrayF || ops[1].memIndex != ring.base || ops[1].b != ops[0].result || ops[2].op != Op::movF)
            continue;
        const int cursor = ops[1].a, acc = ops[2].result;
        if (fn.valueTypes[acc] != ring.type || fn.laneCountOf (ops[1].b) != 1 || ! counts.definedOnce (ops[2].a)
            || std::none_of (entry.begin(), entry.end(), [&] (const auto& op)
            { return op.op == Op::constF && op.result == ops[2].a && op.fvalue == 0; }))
            return false;
        for (int i = 0; i < n; ++i)
        {
            const auto* t = &ops[3 + 8 * i];
            for (int k = 0; k < 7; ++k)
                if (! counts.definedOnce (t[k].result) || counts.useCount (t[k].result) != (k == 0 ? 2 : 1)
                    || t[k].keepsSeparateRounding)
                    return false;
            if (t[0].op != Op::constI || t[0].ivalue != i
                || t[1].op != Op::loadStateArrayF || t[1].memIndex != coefficients.base || t[1].a != t[0].result
                || t[2].op != Op::subI || t[2].a != cursor || t[2].b != t[0].result
                || (t[2].saturatingIntegerArithmetic && ! t[2].overflowFreeIntegerArithmetic)
                || t[3].op != Op::andI || t[3].a != t[2].result || ! literal (t[3].b, n - 1)
                || t[4].op != Op::loadStateArrayF || t[4].a != t[3].result || t[4].memIndex != ring.base
                || t[5].op != Op::mulF || t[5].a != t[1].result || t[5].b != t[4].result
                || t[6].op != Op::addF || t[6].a != acc || t[6].b != t[5].result
                || t[7].op != Op::movF || t[7].result != acc || t[7].a != t[6].result)
                return false;
        }
        fn.valueLanes.resize (fn.valueTypes.size(), 1);
        const auto vector = [&]
        {
            fn.valueTypes.push_back (YdspValueType::float32Type);
            fn.valueLanes.push_back (4);
            return static_cast<int> (fn.valueTypes.size() - 1);
        };
        // Mirroring makes every group contiguous, oldest sample first.
        std::vector<YdspIrInst> hot { ops[0], ops[1], ops[1] };
        hot.back().memIndex += n;
        int ordered = ops[2].a;
        int sums[4] { -1, -1, -1, -1 };
        for (int i = 0; i < n; i += 4)
        {
            int weights = -1;
            for (int lane = 0; lane < 4; ++lane)
            {
                const auto* t = &ops[3 + 8 * (i + 3 - lane)];
                entry.push_back (t[0]);
                entry.push_back (t[1]);
                const int packed = vector();
                entry.push_back ({ Op::vinsertF, packed, weights, t[1].result, -1, lane });
                weights = packed;
            }
            const int samples = vector(), next = vector();
            hot.push_back ({ Op::loadStateArrayF, samples, cursor, -1, -1, ring.base + n - i - 3 });
            if (! splitSums)
            {
                // Only the products are independent. Replay the original sum from tap zero.
                hot.push_back ({ Op::mulF, next, weights, samples });
                for (int lane = 3; lane >= 0; --lane)
                {
                    const auto* t = &ops[3 + 8 * (i + 3 - lane)];
                    hot.push_back ({ Op::vextractF, t[5].result, next, -1, -1, lane });
                    hot.push_back ({ Op::addF, t[6].result, ordered, t[5].result });
                    ordered = t[6].result;
                }
                continue;
            }
            auto& sum = sums[(i / 4) % 4];
            hot.push_back ({ sum < 0 ? Op::mulF : Op::fmaF, next, samples, weights, sum });
            hot.back().isContraction = sum >= 0;
            sum = next;
        }
        if (splitSums)
        {
            for (int stride : { 2, 1 })
                for (int i = 0; i < stride; ++i)
                {
                    const int next = vector();
                    hot.push_back ({ Op::addF, next, sums[i], sums[i + stride] });
                    sums[i] = next;
                }
            hot.push_back ({ Op::vreduceAddF, acc, sums[0] });
        }
        else
            hot.push_back ({ Op::movF, acc, ordered });
        hot.insert (hot.end(), ops.begin() + 3 + 8 * n, ops.end());
        ops.swap (hot);
        fn.float32ArrayElements += n;
        fn.vectorized = true;
        fn.vectorWidth = 4;
        if (fn.blocks.size() > 2 && &block == &fn.blocks[2] && hot.size() == static_cast<size_t> (3 + 8 * n))
            widenFirSamples (fn, hot, n);
        return true;
    }
    return false;
}

// True when some path through one sample writes an output and then reads the
// input of the same index, which a shared host buffer would have replaced.
bool readsInputAfterOutput (const YdspIrFunction& fn)
{
    int sampleHeader = std::numeric_limits<int>::max();
    for (const auto& loop : fn.loops)
        sampleHeader = jmin (sampleHeader, loop.headerBlock);

    std::vector<std::vector<bool>> writtenOnEntry (fn.blocks.size(), std::vector<bool> (static_cast<size_t> (fn.numOutputs)));
    std::vector<int> successors;

    for (bool changed = true; changed;)
    {
        changed = false;

        for (size_t b = 0; b < fn.blocks.size(); ++b)
        {
            auto written = writtenOnEntry[b];

            for (const auto& inst : fn.blocks[b].insts)
            {
                if (inst.op == YdspIrOp::storeOutput)
                    written[static_cast<size_t> (inst.memIndex)] = true;
                else if (inst.op == YdspIrOp::loadInput && inst.memIndex < fn.numOutputs && written[static_cast<size_t> (inst.memIndex)])
                    return true;
            }

            detail::collectCfgSuccessors (fn, static_cast<int> (b), successors);

            for (const int successor : successors)
            {
                if (successor == sampleHeader)
                    continue;

                auto& reached = writtenOnEntry[static_cast<size_t> (successor)];

                for (size_t o = 0; o < written.size(); ++o)
                    if (written[o] && ! reached[o])
                        reached[o] = changed = true;
            }
        }
    }

    return false;
}

} // namespace

//==============================================================================

bool YdspOptimizer::hasMixedVectorization (YdspIrFunction& fn, const YdspIrLoop& first, const YdspIrLoop& second) const
{
    if (! vectorizationEnabled || fn.isEventHandler)
        return false;

    const auto width = effectiveVectorWidth (fn, vectorWidth);
    if (! LoopWidener::supportsWidth (width))
        return false;

    const bool producerWidens = LoopWidener (fn, first, width).analyze();
    return producerWidens != LoopWidener (fn, second, width).analyze();
}

#if YUP_DSP_JIT_VERIFY_PASSES
namespace
{
String describePassIr (const YdspIrFunction& fn)
{
    String text;
    for (const auto& loop : fn.loops)
        text << "loop " << loop.id << ": " << loop.headerBlock << " -> " << loop.exitBlock << " iv=" << loop.induction << "\n";
    int b = 0;
    for (const auto& block : fn.blocks)
    {
        text << "block " << b++ << ":\n";
        for (const auto& inst : block.insts)
        {
            text << "  v" << inst.result << " x" << fn.laneCountOf (inst.result) << " = op" << static_cast<int> (inst.op)
                 << " " << inst.a << " " << inst.b << " " << inst.c << " slot=" << inst.memIndex;
            for (const auto& [pred, value] : inst.phiIncoming)
                text << " [" << pred << ":v" << value << "]";
            text << "\n";
        }
        text << "  term " << static_cast<int> (block.term) << " " << block.termCond << " " << block.termTarget << " " << block.termTarget2 << "\n";
    }
    return text;
}

template <typename Pass>
bool checkedYdspPass (YdspIrFunction& fn, YdspDiagnostics& diagnostics, const char* name, Pass pass)
{
    if (diagnostics.hasErrors())
        return false;

    auto before = fn;
    bool changed = true;
    if constexpr (std::is_void_v<decltype (pass())>)
        pass();
    else
        changed = pass();

    if (const auto result = YdspOptimizer::verifyIr (fn); result.failed())
    {
        diagnostics.addError ({}, fn.name + ": " + name + ": " + result.getErrorMessage()
                                      + "\nBefore:\n" + describePassIr (before) + "After:\n" + describePassIr (fn));
        fn = std::move (before);
        return false;
    }
    return changed;
}
} // namespace
#define YDSP_PASS(call) checkedYdspPass (fn, diagnostics, #call, [&] { return call; })
#else
#define YDSP_PASS(call) call
#endif

void YdspOptimizer::runScalarPasses (YdspIrFunction& fn)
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
            bool changed = YDSP_PASS (constantFolding (fn));
            changed |= YDSP_PASS (algebraicSimplification (fn));
            changed |= YDSP_PASS (ifConversion (fn));
            changed |= YDSP_PASS (storeToLoadForwarding (fn));
            changed |= YDSP_PASS (copyPropagation (fn));
            changed |= YDSP_PASS (eliminateProvenBoundsChecks (fn));
            changed |= YDSP_PASS (commonSubexpressionElimination (fn));
            changed |= YDSP_PASS (deadCodeElimination (fn));

            if (! changed)
                break;
        }
    };

    simplify();

    // Once the indices are folded: the moves this leaves behind are what the
    // second round and the write-back fold clean up.
    if (YDSP_PASS (promoteStateArrays (fn)))
        simplify();

    // Construct SSA, run dominator-tree GVN and cross-block scalar passes to a
    // fixed point, hoist loop invariants, then lower cleanly out of SSA before
    // structured loop transforms, vectorization and backend codegen.
    YDSP_PASS (constructSsa (fn));

    for (int i = 0; i < 4; ++i)
    {
        bool changed = YDSP_PASS (constantFolding (fn));
        changed |= YDSP_PASS (globalValueNumbering (fn));
        changed |= YDSP_PASS (storeToLoadForwarding (fn));
        changed |= YDSP_PASS (copyPropagation (fn));

        while (YDSP_PASS (deadCodeElimination (fn)))
            changed = true;

        if (! changed)
            break;
    }

    YDSP_PASS (loopInvariantCodeMotion (fn));
    YDSP_PASS (globalValueNumbering (fn));

    while (YDSP_PASS (deadCodeElimination (fn))) {}

    YDSP_PASS (destructSsa (fn));

    // A `?:` whose arms the hoist has shown to be fixed for the block: as a
    // select it leaves the sample loop too, with everything computed from it.
    if (YDSP_PASS (ifConversion (fn, true)))
    {
        YDSP_PASS (loopInvariantCodeMotion (fn));
        YDSP_PASS (commonSubexpressionElimination (fn));
        YDSP_PASS (deadCodeElimination (fn));
    }

    // After the hoist, which is what puts a constant factor in the entry block.
    if (fastMath && YDSP_PASS (combineInvariantFactors (fn)))
        YDSP_PASS (deadCodeElimination (fn));
}

void YdspOptimizer::runPasses (YdspIrFunction& fn)
{
    // build() drops the program, and a rejected kernel can be huge.
    if (diagnostics.hasErrors())
        return;

    runScalarPasses (fn);

    if (fastMath && (vectorizationEnabled || contractionEnabled || ! targetHasFusedMultiplyAdd)
        && fn.isSampleMode && ! fn.isEventHandler && ! fn.isInit)
        YDSP_PASS (separateFeedbackProducts (fn));

    // Repeated reads are gone and the sample loop is still one loop.
    fn.readsOverwrittenInputs = fn.isSampleMode && readsInputAfterOutput (fn);

    // Fuse adjacent same-bound loops before the vectorizer so the merged loop
    // is widened and unrolled as one (the per-loop overhead it removes only
    // matters once loop transforms run, so the scalar baseline skips it).
    if ((vectorizationEnabled || unrollingEnabled) && fn.transforms.empty() && ! keepLoopsSeparate)
        YDSP_PASS (loopFusion (fn));

    // The vectorizer runs last, and deliberately so: it relies on LICM having
    // already hoisted the loop-invariant work (a bank's shared drive term, its
    // coefficients) into the preheader, where it stays scalar and is broadcast
    // once, and the scalar algebraic passes do not preserve lanes - constant
    // folding a `vsplat` of a literal, say, would silently drop its width.
    if (vectorizationEnabled && ! fn.isEventHandler)
    {
        YDSP_PASS (removeUnreachableBlocks (fn));
        YDSP_PASS (detail::mergeStraightLineBlocks (fn));
        if (fn.isSampleMode && fn.loops.size() == 1)
            for (int round = 0; round < 4 && fn.blocks.size() > 4 && YDSP_PASS (ifConversion (fn)); ++round)
            {
                YDSP_PASS (removeUnreachableBlocks (fn));
                YDSP_PASS (detail::mergeStraightLineBlocks (fn));
            }

        const bool widenTogether = fastMath && fn.isSampleMode && fn.loops.size() == 1 && vectorWidth == 4
                                && LoopWidener (fn, fn.loops.front(), vectorWidth).canWidenRecurrence();
        if (! widenTogether && YDSP_PASS (distributeSampleLoop (fn)))
            YDSP_PASS (deadCodeElimination (fn));
        if (fn.directFloatState)
            YDSP_PASS (specializeControlArrays (fn));
        if (fastMath && YDSP_PASS (foldFixedMixes (fn)))
            YDSP_PASS (deadCodeElimination (fn));

        if (YDSP_PASS (YdspVectorizer::run (fn, effectiveVectorWidth (fn, vectorWidth))))
            YDSP_PASS (deadCodeElimination (fn));

        if (vectorWidth >= 4 && YDSP_PASS (staggerCascades (fn)))
            YDSP_PASS (deadCodeElimination (fn));
    }

    // After the vectorizer, so a widened loop is unrolled at its widened trip
    // count - four copies of a four-lane body, not sixteen of a scalar one -
    // and because unrolling first would leave nothing loop-shaped to widen.
    // The DCE that follows collects the bound compare the unroll orphans.
    if (unrollingEnabled)
    {
        YDSP_PASS (fullyUnrollBoundedLoops (fn));
        YDSP_PASS (deadCodeElimination (fn));

        // Unrolling exposes constant indices into compile-time-constant arrays
        // (such as constant pan/gain tables); fold them before forwarding and SLP.
        if (YDSP_PASS (constantFolding (fn)))
            YDSP_PASS (deadCodeElimination (fn));
    }

    // This cleanup compares full access ranges and preserves vector lane counts.
    // The scalar algebraic passes above must not run on the widened function.
    if ((fn.vectorized || unrollingEnabled) && YDSP_PASS (storeToLoadForwarding (fn)))
    {
        if (unrollingEnabled)
            YDSP_PASS (eliminateDeadPrivateArrayStores (fn));
        YDSP_PASS (deadCodeElimination (fn));
    }

    // Coalesce duplicate histories before choosing which arrays fit in registers.
    if (! fn.isSampleMode && unrollingEnabled)
        YDSP_PASS (mergePrivateHistories (fn));

    // Promote small constant-indexed state arrays exposed by loop unrolling
    // (for example, unrolled biquad cascades) before SLP vectorizes copies.
    if (unrollingEnabled && YDSP_PASS (promoteStateArrays (fn)))
    {
        YDSP_PASS (copyPropagation (fn));
        YDSP_PASS (deadCodeElimination (fn));
    }

    if (YDSP_PASS (factorHadamardSums (fn)) || YDSP_PASS (factorOppositeMixRows (fn)))
        YDSP_PASS (deadCodeElimination (fn));

    // Pack parallel unrolled / scalar chains (Reverb combs, parallel filters)
    // once unrolling has exposed them and before fast-math lowering expands
    // transcendentals into polynomial sequences.
    const bool delayedMix = vectorizationEnabled && vectorWidth == 4 && YDSP_PASS (widenDelayedMix (fn));
    if (fn.directFloatState && vectorizationEnabled && vectorWidth == 4 && targetHasPackedFusedMultiplyAdd)
        YDSP_PASS (packStateSections (fn));
    if (vectorizationEnabled && ! fn.isEventHandler && YDSP_PASS (slpVectorize (fn)))
        YDSP_PASS (deadCodeElimination (fn));

    const bool packedFir = vectorizationEnabled && vectorWidth == 4
                        && YDSP_PASS (packFirTaps (fn, contractionEnabled && reductionSplittingEnabled && targetHasPackedFusedMultiplyAdd));

    // Lower float32 fast-math transcendentals inline for both scalar and
    // widened loops/SLP trees before reduction splitting, FMA contraction, and
    // scheduling.
    if (fastMath && YDSP_PASS (lowerFastMathTranscendentals (fn)))
        YDSP_PASS (deadCodeElimination (fn));
    else if (! fastMath && fn.vectorMathEnabled && YDSP_PASS (lowerStrictVectorTranscendentals (fn)))
        YDSP_PASS (deadCodeElimination (fn));

    // Only reachable once the copies exist: a rolled loop has one add into the
    // accumulator per body, so there is no chain in any single block to split.
    // Nothing downstream re-associates, so this runs last.
    if (reductionSplittingEnabled)
        YDSP_PASS (splitWidenedReductionChains (fn));

    // After the loop transforms, deliberately: contraction forms a widened
    // operation only when the selected target supports packed FMA. Running it
    // earlier would otherwise fuse work the vectorizer was about to widen and
    // then have to decline. The dead-code pass collects the multiplies it
    // orphans - without it the pass adds an instruction rather than removing
    // one.
    // Fast mode also runs it without a fused instruction, for the shorter feedback
    // paths: lowerFusedMultiplyAdd() takes the operations apart again.
    const bool regroupsSums = contractionEnabled || (fastMath && ! targetHasFusedMultiplyAdd);

    if (regroupsSums)
    {
        YDSP_PASS (contractMultiplyAdd (fn));
        YDSP_PASS (deadCodeElimination (fn));
    }

    YDSP_PASS (parallelizeEnvelope (fn));
    if (regroupsSums && fastMath)
        YDSP_PASS (rebalanceMultiplyAddChains (fn));

    // Last of all, and outside the switch above: a patch that spells `fma()`
    // out has an `fmaF` to lower whether or not anything was contracted, and
    // the wasm backend rejects the opcode outright rather than guessing.
    if (! targetHasFusedMultiplyAdd)
        YDSP_PASS (lowerFusedMultiplyAdd (fn));

    // After contraction: folds each scalar state write-back (`movF y = v`
    // where v is a fresh arithmetic result used only by that move) into the
    // producer, so the loop-carried chain keeps no per-sample move (the
    // ladder filter's per-stage `fmov`s). Runs last so it sees the fused
    // `fmaF` links; safe for non-SSA redefinitions because nothing reads the
    // carried value between the producer and the move.
    YDSP_PASS (foldStateWriteBacks (fn));

    // After the fold, which leaves a carried counter incremented in place.
    YDSP_PASS (formAdvanceWrap (fn));
    if (fn.directFloatState)
        for (auto& block : fn.blocks)
            for (size_t i = 1; i < block.insts.size(); ++i)
            {
                const auto& store = block.insts[i - 1];
                auto& load = block.insts[i];
                if (store.op == YdspIrOp::storeStateF && load.op == YdspIrOp::loadStateF && store.memIndex == load.a
                    && fn.valueTypes[store.a] == fn.valueTypes[load.result] && fn.laneCountOf (store.a) == fn.laneCountOf (load.result))
                {
                    load.op = YdspIrOp::movF;
                    load.a = store.a;
                }
            }
    YDSP_PASS (splitAllpassCascade (fn));

    // Split constants used in one interval between calls, and parameter loads
    // used only after the last call, out of the calls' live ranges.
    YDSP_PASS (rematerializePostCallLeaves (fn));

    // Last, so no pass has to see through the copies.
    YDSP_PASS (splitLiveRangesAtLoops (fn));
    YDSP_PASS (deadCodeElimination (fn));

    YDSP_PASS (localizeHighPressureStateIndices (fn));

    if (! fn.directFloatState && ! delayedMix && ! packedFir)
        YDSP_PASS (scheduleInstructions (fn));

    if (tapMirroringEnabled && unrollingEnabled && YDSP_PASS (mirrorTapHistory (fn)))
        YDSP_PASS (deadCodeElimination (fn));

    YDSP_PASS (removeUnreachableBlocks (fn));
}

#undef YDSP_PASS

void YdspOptimizer::specializeControlArrays (YdspIrFunction& fn)
{
    using Op = YdspIrOp;
    if (fn.blocks.size() != 7 || fn.loops.size() != 2 || fn.isEventHandler || ! fn.isSampleMode
        || fn.blocks[0].term != YdspIrTerm::fallthrough || fn.blocks[1].term != YdspIrTerm::branchIf
        || fn.blocks[1].termTarget != 2 || fn.blocks[1].termTarget2 != 6
        || fn.blocks[2].term != YdspIrTerm::fallthrough || fn.blocks[3].term != YdspIrTerm::branchIf
        || fn.blocks[3].termTarget != 4 || fn.blocks[3].termTarget2 != 5
        || fn.blocks[4].term != YdspIrTerm::branch || fn.blocks[4].termTarget != 3
        || fn.blocks[5].term != YdspIrTerm::branch || fn.blocks[5].termTarget != 1
        || fn.blocks[6].term != YdspIrTerm::fallthrough)
        return;

    auto& inner = fn.loops[fn.loops[0].headerBlock == 3 ? 0 : 1];
    auto& outer = fn.loops[fn.loops[0].headerBlock == 3 ? 1 : 0];
    const auto n = inner.bound.constant;
    if (outer.headerBlock != 1 || outer.exitBlock != 6 || outer.bound.kind != YdspLoopBoundKind::blockSize
        || inner.headerBlock != 3 || inner.exitBlock != 5 || inner.bound.kind != YdspLoopBoundKind::constant
        || n < 4 || n > 32 || fn.blocks[3].insts.size() != 1 || fn.blocks[3].insts.front().op != Op::ltI)
        return;

    auto& prefix = fn.blocks[2];
    auto& entry = fn.blocks.front().insts;
    const auto& body = fn.blocks[4].insts;
    if (prefix.insts.empty() || prefix.insts.back().op != Op::movI || prefix.insts.back().result != inner.induction
        || body.size() < 3 || body.back().op != Op::movI || body.back().result != inner.induction
        || body[body.size() - 2].op != Op::addI || body[body.size() - 2].a != inner.induction
        || body[body.size() - 2].result != body.back().a)
        return;

    const YdspValueUseCounts counts (fn);
    std::vector<bool> available (fn.valueTypes.size());
    std::vector<bool> local (fn.valueTypes.size());
    for (const auto& op : entry)
        if (counts.definedOnce (op.result))
            available[op.result] = true;

    const auto& comparison = fn.blocks[3].insts.front();
    if (comparison.a != inner.induction || ! available[comparison.b] || ! available[prefix.insts.back().a]
        || ! available[body[body.size() - 2].b])
        return;

    auto split = std::find_if (prefix.insts.begin(), prefix.insts.end(), [] (const auto& op) { return op.op == Op::storeStateArrayF; });
    if (split == prefix.insts.end())
        return;
    for (auto it = split; it != prefix.insts.end() - 1; ++it)
        if (it->op != Op::storeStateArrayF || ! available[it->a] || ! available[it->b])
            return;

    std::set<int> reads, writes;
    bool expensive = false;
    for (size_t i = 0; i + 2 < body.size(); ++i)
    {
        const auto& op = body[i];
        if (op.op == Op::loadStateArrayF || op.op == Op::storeStateArrayF)
        {
            if (op.a != inner.induction || (op.op == Op::storeStateArrayF && ! available[op.b]))
                return;
            (op.op == Op::loadStateArrayF ? reads : writes).insert (op.memIndex);
        }
        else
        {
            if (op.op != Op::addF && op.op != Op::subF && op.op != Op::mulF
                && op.op != Op::minF && op.op != Op::maxF && op.op != Op::expF && op.op != Op::powF)
                return;
            if (! available[op.a] || (op.b >= 0 && ! available[op.b]))
                return;
            expensive |= op.op == Op::expF || op.op == Op::powF;
        }
        if (op.result >= 0)
        {
            if (! counts.definedOnce (op.result) || fn.valueTypes[op.result] != YdspValueType::float32Type)
                return;
            available[op.result] = true;
            local[op.result] = true;
        }
    }
    if (! expensive)
        return;

    bool escapes = false;
    forEachValueUse (fn, [&] (int block, int, int, int value)
    {
        if (block != 4 && (local[value] || (value == inner.induction && block != 3)))
            escapes = true;
    });
    if (escapes)
        return;

    for (const auto& op : fn.blocks[5].insts)
        if (op.op == Op::storeStateArrayF)
            return;
    std::vector<int> feedback;
    for (int base : reads)
    {
        if (! writes.count (base))
            continue;
        if (std::none_of (fn.stateArrays.begin(), fn.stateArrays.end(), [&] (const auto& array)
            { return array.base == base && array.type == YdspValueType::float32Type && array.length == n; }))
            return;
        feedback.push_back (base);
    }
    if (feedback.empty() || feedback.size() * n > 32)
        return;

    fn.valueLanes.resize (fn.valueTypes.size(), 1);
    {
        YdspIrBlock setup, check, compare;
        setup.insts.assign (split, prefix.insts.end());
        prefix.insts.erase (split, prefix.insts.end());
        const auto emit = [&] (auto& ops, Op op, YdspValueType type, int a = -1, int b = -1, int base = -1)
        {
            const int id = static_cast<int> (fn.valueTypes.size());
            fn.valueTypes.push_back (type);
            fn.valueLanes.push_back (1);
            ops.push_back ({ op, id, a, b, -1, base });
            return id;
        };
        const auto integer = YdspValueType::int32Type;
        const auto real = YdspValueType::float32Type;
        const auto boolean = YdspValueType::boolType;
        const int zero = emit (entry, Op::constI, integer);
        const int run = emit (entry, Op::constI, integer);
        entry.back().ivalue = 1;
        int dirty = -1;
        for (int i = 0; i < n; ++i)
        {
            const int index = emit (entry, Op::constI, integer);
            entry.back().ivalue = i;
            for (int base : feedback)
            {
                const int before = emit (entry, Op::loadStateArrayF, real, index, -1, base);
                const int after = emit (compare.insts, Op::loadStateArrayF, real, index, -1, base);
                const int a = emit (compare.insts, Op::bitcastFtoI, integer, before);
                const int b = emit (compare.insts, Op::bitcastFtoI, integer, after);
                const int diff = emit (compare.insts, Op::xorI, integer, a, b);
                dirty = dirty < 0 ? diff : emit (compare.insts, Op::orI, integer, dirty, diff);
            }
        }
        compare.insts.push_back ({ Op::movI, run, dirty });
        prefix.term = YdspIrTerm::branchIf;
        prefix.termCond = emit (prefix.insts, Op::neI, boolean, run, zero);
        prefix.termTarget = 3;
        prefix.termTarget2 = 8;
        check.term = YdspIrTerm::branchIf;
        check.termCond = emit (check.insts, Op::eqI, boolean, outer.induction, zero);
        check.termTarget = 7;
        check.termTarget2 = 8;
        fn.blocks[1].termTarget2 = 9;
        fn.blocks[3].termTarget = 5;
        fn.blocks[3].termTarget2 = 6;
        fn.blocks[4].termTarget = 4;
        fn.blocks.insert (fn.blocks.begin() + 3, std::move (setup));
        fn.blocks.insert (fn.blocks.begin() + 6, std::move (check));
        fn.blocks.insert (fn.blocks.begin() + 7, std::move (compare));
        inner.headerBlock = 4;
        inner.exitBlock = 6;
        outer.exitBlock = 9;
    }
}

} // namespace yup
