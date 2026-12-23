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

namespace
{

/** Flags the instructions of a block whose result reaches, inside the block,
    the next value of something the block read before writing it: the ones on
    a path a recurrence pays for on every pass.

    Which product a multiply-add fuses, and the order a chain adds its products
    in, only shorten such a path - and they change the rounding. Anything else
    keeps the form it was written in, so the scalar copy of a stage rounds like
    its widened lanes whatever state the instructions around it carry.
*/
std::vector<char> contractionRecurrencePaths (const YdspIrFunction& fn, const std::vector<YdspIrInst>& insts)
{
    const auto numValues = fn.valueTypes.size();
    std::vector<char> defined (numValues, 0), readFirst (numValues, 0), carried (numValues, 0);

    const auto forEachOperand = [] (const YdspIrInst& inst, auto&& visit)
    {
        if (isValueIdOperand (inst.op, 0) && inst.a >= 0)
            visit (static_cast<size_t> (inst.a));
        if (isValueIdOperand (inst.op, 1) && inst.b >= 0)
            visit (static_cast<size_t> (inst.b));
        if (isValueIdOperand (inst.op, 2) && inst.c >= 0)
            visit (static_cast<size_t> (inst.c));
    };

    for (const auto& inst : insts)
    {
        forEachOperand (inst, [&] (size_t value)
        {
            if (! defined[value])
                readFirst[value] = 1;
        });

        if (inst.result < 0)
            continue;

        const auto result = static_cast<size_t> (inst.result);
        carried[result] = readFirst[result] && isFloatValueType (fn.valueTypes[result]);
        defined[result] = 1;
    }

    std::vector<char> reaches (numValues, 0), onPath (insts.size(), 0);

    for (size_t i = insts.size(); i-- > 0;)
    {
        const auto& inst = insts[i];

        if (inst.result < 0)
            continue;

        const auto result = static_cast<size_t> (inst.result);
        const bool reached = carried[result] || reaches[result];
        reaches[result] = 0;

        if (! reached)
            continue;

        onPath[i] = 1;
        forEachOperand (inst, [&] (size_t value) { reaches[value] = 1; });
    }

    return onPath;
}

} // namespace

//==============================================================================

void YdspOptimizer::contractMultiplyAdd (YdspIrFunction& fn)
{
    const YdspValueUseCounts counts (fn);

    // A one-bit rounding change can move a phase or delay tap by a whole sample.
    std::vector<bool> feedsFloor (fn.valueTypes.size());
    std::vector<const YdspIrInst*> arithmetic (fn.valueTypes.size());
    std::vector<int> pending;
    const auto protect = [&] (int value)
    {
        if (! feedsFloor[value])
        {
            feedsFloor[value] = true;
            pending.push_back (value);
        }
    };

    std::vector<bool> binary (fn.valueTypes.size());
    for (const auto& block : fn.blocks)
        for (const auto& inst : block.insts)
        {
            if (inst.op == YdspIrOp::floorF && inst.a >= 0)
                protect (inst.a);
            if (! counts.definedOnce (inst.result))
                continue;

            if (inst.op == YdspIrOp::addF || inst.op == YdspIrOp::subF || inst.op == YdspIrOp::mulF || inst.op == YdspIrOp::divF
                || inst.op == YdspIrOp::movF)
                arithmetic[inst.result] = &inst;

            if (! fastMath)
                continue;
            switch (inst.op)
            {
                case YdspIrOp::constF: binary[inst.result] = inst.fvalue == 0.0 || inst.fvalue == 1.0; break;
                case YdspIrOp::constI: binary[inst.result] = inst.ivalue == 0 || inst.ivalue == 1; break;
                case YdspIrOp::absF:
                case YdspIrOp::itof: binary[inst.result] = binary[inst.a]; break;
                case YdspIrOp::selectB: binary[inst.result] = binary[inst.b] && binary[inst.c]; break;
                case YdspIrOp::maxF: binary[inst.result] = binary[inst.a] && binary[inst.b]; break;
                default: break;
            }
        }

    // Follow single-definition copies (including split reduction write-backs), but stop at carried state.
    while (! pending.empty())
    {
        const auto* inst = arithmetic[pending.back()];
        pending.pop_back();
        if (inst != nullptr)
        {
            protect (inst->a);
            if (inst->op != YdspIrOp::movF)
                protect (inst->b);
        }
    }

    const auto isFusableFloat32 = [this, &fn] (int value)
    {
        return value >= 0
            && static_cast<size_t> (value) < fn.valueTypes.size()
            && fn.valueTypes[static_cast<size_t> (value)] == YdspValueType::float32Type
            && (fn.laneCountOf (value) == 1 || targetHasPackedFusedMultiplyAdd);
    };

    for (auto& block : fn.blocks)
    {
        auto& insts = block.insts;
        if (std::none_of (insts.begin(), insts.end(), [] (const auto& inst)
            { return inst.op == YdspIrOp::addF || inst.op == YdspIrOp::subF; }))
            continue;

        std::vector<std::pair<size_t, YdspIrInst>> negatedAddends;
        std::optional<size_t> lastContractedAdd;

        // Track paths from carried registers through intermediate expressions,
        // so e.g. a * z + b * (in - z) fuses the later feedback product.
        std::vector<int> depth (fn.valueTypes.size(), -1);
        for (size_t value = 0; value < depth.size(); ++value)
            if (isFusableFloat32 (static_cast<int> (value)) && ! counts.definedOnce (static_cast<int> (value)))
                depth[value] = 0;

        const auto onRecurrencePath = contractionRecurrencePaths (fn, insts);

        std::vector<int> recurrenceDepth (insts.size(), -1);
        for (size_t i = 0; i < insts.size(); ++i)
        {
            const auto& inst = insts[i];
            if (inst.result < 0)
                continue;

            int inputDepth = -1;
            const int operands[] { inst.a, inst.b, inst.c };
            for (int operand = 0; operand < 3; ++operand)
                if (isValueIdOperand (inst.op, operand) && operands[operand] >= 0)
                    inputDepth = std::max (inputDepth, depth[static_cast<size_t> (operands[operand])]);

            const auto resultDepth = inputDepth < 0 ? -1 : inputDepth + (inst.op == YdspIrOp::movF ? 0 : 1);
            depth[static_cast<size_t> (inst.result)] = resultDepth;
            recurrenceDepth[i] = resultDepth;
        }

        // Track the product and both factors without rescanning the block for each add.
        std::vector<int> lastWrite (fn.valueTypes.size(), -1);
        for (size_t i = 0; i < insts.size(); ++i)
        {
            if (i > 0 && insts[i - 1].result >= 0)
                lastWrite[insts[i - 1].result] = static_cast<int> (i - 1);

            if ((insts[i].op != YdspIrOp::addF && insts[i].op != YdspIrOp::subF) || ! isFusableFloat32 (insts[i].result)
                || insts[i].keepsSeparateRounding || feedsFloor[static_cast<size_t> (insts[i].result)])
                continue;

            const auto findMultiply = [&] (int operand) -> std::optional<size_t>
            {
                if (! isFusableFloat32 (operand) || ! counts.definedOnce (operand) || counts.useCount (operand) != 1)
                    return std::nullopt;

                const auto j = lastWrite[operand];
                if (j < 0 || insts[j].op != YdspIrOp::mulF || ! isFusableFloat32 (insts[j].a) || ! isFusableFloat32 (insts[j].b))
                    return std::nullopt;

                if (lastWrite[insts[j].a] > j || lastWrite[insts[j].b] > j)
                    return std::nullopt;

                return static_cast<size_t> (j);
            };

            const auto fromA = findMultiply (insts[i].a);
            const auto fromB = findMultiply (insts[i].b);

            if (! fromA.has_value() && ! fromB.has_value())
                continue;

            auto chosen = fromA.value_or (fromB.value_or (0));

            if (fromA.has_value() && fromB.has_value() && onRecurrencePath[i] && recurrenceDepth[*fromB] > recurrenceDepth[*fromA])
                chosen = *fromB;

            // Multiplying a gate by its coefficient is exact. Fuse the other
            // product to keep the feedback path to a single arithmetic instruction.
            if (fromA && fromB && onRecurrencePath[i] && insts[i].op == YdspIrOp::addF
                && binary[insts[*fromA].a] && ! binary[insts[*fromB].a])
                chosen = *fromB;

            if (insts[i].op == YdspIrOp::subF && fromB.has_value())
            {
                chosen = *fromB;
                // A nearby z2 = z1 rotates the history. Compute the older
                // product first, leaving only the fused operation on z1.
                if (fastMath && fromA && onRecurrencePath[i]
                    && std::any_of (insts.begin() + i + 1, insts.begin() + std::min (insts.size(), i + 17), [&] (const auto& op)
                    { return op.op == YdspIrOp::movF && op.result == insts[*fromB].b && op.a == insts[*fromA].b; }))
                    chosen = *fromA;
            }

            const auto factorA = insts[chosen].a;
            const auto factorB = insts[chosen].b;
            const auto addend = (insts[chosen].result == insts[i].a) ? insts[i].b : insts[i].a;

            if (! isFusableFloat32 (addend))
                continue;

            // Add the returning feedback last: p*z + a*(x + k*y) = (p*z + a*x) + (a*k)*y.
            if (fastMath && onRecurrencePath[i] && insts[i].op == YdspIrOp::addF
                && lastContractedAdd && *lastContractedAdd + 1 == chosen && chosen + 1 == i
                && fn.laneCountOf (insts[i].result) == 1 && fromA && fromB && chosen == *fromB && *fromA < *lastContractedAdd)
            {
                auto& inner = insts[*lastContractedAdd];
                if (inner.result == factorB && counts.definedOnce (factorB) && counts.useCount (factorB) == 1
                    && ! counts.definedOnce (inner.b) && counts.definedOnce (inner.a) && counts.definedOnce (factorA)
                    && depth[inner.a] < 0 && depth[factorA] < 0 && depth[inner.c] < 0
                    && std::any_of (insts.begin() + i + 1, insts.end(), [&] (const auto& op)
                    { return op.op == YdspIrOp::movF && op.result == inner.b; }))
                {
                    const int feedback = inner.b;
                    insts[chosen].b = inner.a;
                    inner.a = factorA;
                    inner.b = inner.c;
                    inner.c = addend;
                    insts[i].op = YdspIrOp::fmaF;
                    insts[i].isContraction = true;
                    insts[i].a = insts[chosen].result;
                    insts[i].b = feedback;
                    insts[i].c = inner.result;
                    continue;
                }
            }

            // In a DC blocker, form the input difference independently of the feedback.
            if (fastMath && onRecurrencePath[i] && insts[i].op == YdspIrOp::addF
                && i + 1 < insts.size() && counts.definedOnce (insts[i].result) && counts.useCount (insts[i].result) == 1)
            {
                auto& next = insts[i + 1];
                const auto saves = [&] (int dst, int src)
                {
                    return std::any_of (insts.begin() + i + 2, insts.end(), [=] (const auto& op)
                    { return op.op == YdspIrOp::movF && op.result == dst && op.a == src; });
                };
                if (next.op == YdspIrOp::subF && next.a == insts[i].result && next.b != next.a
                    && isFusableFloat32 (next.result) && ! next.keepsSeparateRounding
                    && ! feedsFloor[next.result] && saves (next.b, addend)
                    && (saves (factorA, next.result) || saves (factorB, next.result)))
                {
                    insts[i].op = YdspIrOp::subF;
                    insts[i].a = addend;
                    insts[i].b = next.b;
                    next.op = YdspIrOp::fmaF;
                    next.isContraction = true;
                    next.a = factorA;
                    next.b = factorB;
                    next.c = insts[i].result;
                    continue;
                }
            }

            const bool subtractAddend = insts[i].op == YdspIrOp::subF && insts[chosen].result == insts[i].a;
            if (insts[i].op == YdspIrOp::addF)
                lastContractedAdd = i;
            insts[i].op = insts[i].op == YdspIrOp::addF || subtractAddend ? YdspIrOp::fmaF : YdspIrOp::fmsubF;
            insts[i].isContraction = true;
            insts[i].a = factorA;
            insts[i].b = factorB;
            insts[i].c = addend;

            if (subtractAddend)
            {
                const auto negated = static_cast<int> (fn.valueTypes.size());
                const auto lanes = fn.laneCountOf (insts[i].result);
                fn.valueTypes.push_back (YdspValueType::float32Type);
                if (! fn.valueLanes.empty())
                    fn.valueLanes.push_back (lanes);

                negatedAddends.push_back ({ i, { YdspIrOp::negF, negated, addend } });
                insts[i].c = negated;
            }
        }

        for (auto it = negatedAddends.rbegin(); it != negatedAddends.rend(); ++it)
            insts.insert (insts.begin() + static_cast<std::ptrdiff_t> (it->first), it->second);
    }
}
//==============================================================================

void YdspOptimizer::parallelizeEnvelope (YdspIrFunction& fn)
{
    using Op = YdspIrOp;
    for (auto& block : fn.blocks)
    {
        auto& ops = block.insts;
        for (size_t i = 0; i + 4 < ops.size(); ++i)
        {
            const auto& compare = ops[i];
            const auto& pole = ops[i + 1];
            const auto& complement = ops[i + 2];
            const auto& first = ops[i + 3];
            const auto& second = ops[i + 4];
            const bool fused = second.op == Op::fmaF;
            if (compare.op != Op::gtF || pole.op != Op::selectB || compare.result != pole.a
                || complement.op != Op::subF || complement.b != pole.result || first.op != Op::mulF
                || (! fused && (second.op != Op::mulF || i + 5 >= ops.size())))
                continue;

            const auto& update = ops[i + (fused ? 4 : 5)];
            const bool inputFirst = first.a == compare.a && first.b == complement.result
                                 && second.a == compare.b && second.b == pole.result;
            const bool feedbackFirst = first.a == compare.b && first.b == pole.result
                                    && second.a == compare.a && second.b == complement.result;
            if ((! inputFirst && ! feedbackFirst)
                || (fused ? update.c != first.result : update.op != Op::addF || update.a != first.result || update.b != second.result)
                || fn.laneCountOf (update.result) != 1 || fn.valueTypes[update.result] != YdspValueType::float32Type)
                continue;

            const YdspValueUseCounts uses (fn);
            if (! uses.definedOnce (pole.result) || uses.useCount (pole.result) != 2
                || ! uses.definedOnce (complement.result) || uses.useCount (complement.result) != 1
                || ! uses.definedOnce (first.result) || uses.useCount (first.result) != 1
                || (! fused && (! uses.definedOnce (second.result) || uses.useCount (second.result) != 1)))
                continue;

            const int temp = static_cast<int> (fn.valueTypes.size());
            const int length = fused ? 3 : 4;
            fn.valueTypes.resize (temp + length, YdspValueType::float32Type);
            if (! fn.valueLanes.empty())
                fn.valueLanes.resize (temp + length, 1);
            YdspIrInst parallel[9];
            const auto emit = [&] (int offset, int coefficient, int sub, int mul, int product, int result)
            {
                parallel[offset] = { Op::subF, sub, complement.a, coefficient };
                parallel[offset + 1] = { Op::mulF, mul, first.a, inputFirst ? sub : coefficient };
                parallel[offset + 2] = { second.op, fused ? result : product, second.a, inputFirst ? coefficient : sub, fused ? mul : -1 };
                parallel[offset + 2].isContraction = second.isContraction;
                if (! fused)
                    parallel[offset + 3] = { Op::addF, result, mul, product };
            };
            emit (0, pole.b, complement.result, first.result, second.result, pole.result);
            emit (length, pole.c, temp, temp + 1, temp + 2, temp + length - 1);
            parallel[2 * length] = { Op::selectB, update.result, pole.a, pole.result, temp + length - 1 };
            std::copy_n (parallel, length + 1, ops.begin() + i + 1);
            ops.insert (ops.begin() + i + length + 2, parallel + length + 1, parallel + 2 * length + 1);
            i += 2 * length + 1;
        }
    }
}

void YdspOptimizer::rebalanceMultiplyAddChains (YdspIrFunction& fn)
{
    // Rough latencies, in cycles. Only their order matters.
    const auto latencyOf = [] (YdspIrOp op) noexcept
    {
        switch (op)
        {
            case YdspIrOp::fmaF:
            case YdspIrOp::fmsubF:
                return 4;

            case YdspIrOp::mulF:
            case YdspIrOp::loadInput:
            case YdspIrOp::loadOutput:
            case YdspIrOp::loadStateArrayF:
            case YdspIrOp::loadStateArrayI:
                return 3;

            case YdspIrOp::movF:
            case YdspIrOp::movI:
            case YdspIrOp::movB:
            case YdspIrOp::constF:
            case YdspIrOp::constI:
            case YdspIrOp::constB:
                return 0;

            case YdspIrOp::divF:
            case YdspIrOp::sqrtF:
                return 10;

            case YdspIrOp::sinF:
            case YdspIrOp::cosF:
            case YdspIrOp::tanF:
            case YdspIrOp::asinF:
            case YdspIrOp::acosF:
            case YdspIrOp::atanF:
            case YdspIrOp::sinhF:
            case YdspIrOp::coshF:
            case YdspIrOp::tanhF:
            case YdspIrOp::asinhF:
            case YdspIrOp::acoshF:
            case YdspIrOp::atanhF:
            case YdspIrOp::expF:
            case YdspIrOp::logF:
            case YdspIrOp::log10F:
            case YdspIrOp::powF:
            case YdspIrOp::fmodF:
            case YdspIrOp::atan2F:
                return 20;

            default:
                return 2;
        }
    };

    // A value the block reads and then recomputes from itself is carried from
    // one pass over the block to the next: whatever sits between that read and
    // that write is paid on every sample, however early the read comes.
    constexpr int carriedDepth = 1000;
    constexpr size_t maxCarriedValues = 32;

    using Op = YdspIrOp;
    const auto isFusedOp = [] (YdspIrOp op) noexcept { return op == YdspIrOp::fmaF || op == YdspIrOp::fmsubF; };
    const auto numValues = fn.valueTypes.size();
    const YdspValueUseCounts counts (fn);

    for (auto& block : fn.blocks)
    {
        auto& insts = block.insts;

        if (std::count_if (insts.begin(), insts.end(), [&] (const YdspIrInst& inst) { return isFusedOp (inst.op); }) < 2)
            continue;

        const auto forEachOperand = [] (const YdspIrInst& inst, auto&& visit)
        {
            if (isValueIdOperand (inst.op, 0) && inst.a >= 0)
                visit (inst.a);
            if (isValueIdOperand (inst.op, 1) && inst.b >= 0)
                visit (inst.b);
            if (isValueIdOperand (inst.op, 2) && inst.c >= 0)
                visit (inst.c);
        };

        std::vector<int> carried;
        {
            std::vector<char> defined (numValues, 0), readFirst (numValues, 0);

            for (const auto& inst : insts)
            {
                forEachOperand (inst, [&] (int value)
                {
                    if (! defined[static_cast<size_t> (value)])
                        readFirst[static_cast<size_t> (value)] = 1;
                });

                if (inst.result < 0)
                    continue;

                // Float values only: a counter or the sample index is carried
                // too, but through a single add, and marking it late would make
                // everything read from a stream look late with it.
                if (readFirst[static_cast<size_t> (inst.result)] && ! defined[static_cast<size_t> (inst.result)]
                    && isFloatValueType (fn.valueTypes[static_cast<size_t> (inst.result)])
                    && carried.size() < maxCarriedValues)
                    carried.push_back (inst.result);

                defined[static_cast<size_t> (inst.result)] = 1;
            }
        }

        std::vector<int> entryDepth (numValues, 0);

        for (const auto candidate : carried)
        {
            std::vector<char> dependsOnEntry (numValues, 0);
            dependsOnEntry[static_cast<size_t> (candidate)] = 1;

            for (const auto& inst : insts)
            {
                bool depends = false;

                forEachOperand (inst, [&] (int value)
                {
                    depends = depends || dependsOnEntry[static_cast<size_t> (value)];
                });

                if (inst.result == candidate && depends)
                    entryDepth[static_cast<size_t> (candidate)] = carriedDepth;

                if (inst.result >= 0)
                    dependsOnEntry[static_cast<size_t> (inst.result)] = depends ? 1 : 0;
            }
        }

        auto onRecurrencePath = contractionRecurrencePaths (fn, insts);

        // Compute x - a*w and v - b*v independently for coupled integrators.
        for (size_t i = 2; i < insts.size(); ++i)
        {
            auto& sum = insts[i];
            auto& second = insts[i - 1];
            auto& first = insts[i - 2];
            if (sum.op != YdspIrOp::addF || sum.keepsSeparateRounding || ! onRecurrencePath[i]
                || first.op != YdspIrOp::fmsubF || second.op != YdspIrOp::fmsubF
                || second.c != first.result || sum.b != second.result
                || (second.a != sum.a && second.b != sum.a)
                || ! counts.definedOnce (first.result) || counts.useCount (first.result) != 1
                || ! counts.definedOnce (second.result) || counts.useCount (second.result) != 1
                || entryDepth[sum.a] == 0 || fn.laneCountOf (sum.result) != 1
                || fn.valueTypes[sum.result] != YdspValueType::float32Type)
                continue;

            std::swap (second.c, sum.a);
        }

        // Each swap moves a late product one multiply-add further down its
        // chain, so a chain of n settles in at most n rounds.
        for (int round = 0; round < 8; ++round)
        {
            bool changed = false;
            auto depth = entryDepth;
            std::vector<int> definedAt (numValues, -1);

            for (size_t r = 0; r < insts.size(); ++r)
            {
                auto& outer = insts[r];

                const auto sinkBeforeOuter = [&] (size_t pos)
                {
                    std::rotate (insts.begin() + pos, insts.begin() + pos + 1, insts.begin() + r);
                    std::rotate (onRecurrencePath.begin() + pos, onRecurrencePath.begin() + pos + 1, onRecurrencePath.begin() + r);
                    for (size_t j = pos; j < r; ++j)
                        if (insts[j].result >= 0)
                            definedAt[insts[j].result] = static_cast<int> (j);
                };

                const auto recordDepth = [&]
                {
                    if (outer.result < 0)
                        return;

                    int latest = 0;

                    // A distributed input uses pos + k instead of k. Address arithmetic
                    // must not change which feedback product rounds first in the tail.
                    if (outer.op != Op::loadInput || outer.distributedStage < 0)
                        forEachOperand (outer, [&] (int value)
                        {
                            latest = jmax (latest, depth[static_cast<size_t> (value)]);
                        });

                    depth[static_cast<size_t> (outer.result)] = latest + latencyOf (outer.op);
                    definedAt[static_cast<size_t> (outer.result)] = static_cast<int> (r);
                };

                // Fold the two history terms first when the preceding section
                // delivers its current sample later: (a*x + h) + k -> a*x + (h + k).
                if (fastMath && ! fn.isSampleMode && outer.op == Op::addF && ! outer.keepsSeparateRounding
                    && fn.laneCountOf (outer.result) == 1 && fn.valueTypes[outer.result] == YdspValueType::float32Type
                    && definedAt[outer.a] >= 0 && definedAt[outer.b] >= 0 && counts.definedOnce (outer.a)
                    && counts.useCount (outer.a) == 1 && insts[definedAt[outer.b]].op == Op::fmsubF)
                {
                    const auto pos = definedAt[outer.a];
                    const auto mix = insts[pos];
                    if (mix.op == Op::fmaF && mix.isContraction && ! mix.keepsSeparateRounding
                        && definedAt[mix.a] < pos && definedAt[mix.b] < pos && definedAt[mix.c] < pos
                        && jmax (depth[mix.a], depth[mix.b]) > jmax (depth[mix.c], depth[outer.b]))
                    {
                        insts[pos] = { Op::addF, mix.result, mix.c, outer.b };
                        depth[mix.result] = jmax (depth[mix.c], depth[outer.b]) + latencyOf (Op::addF);
                        outer = { Op::fmaF, outer.result, mix.a, mix.b, mix.result };
                        outer.isContraction = mix.isContraction;
                        sinkBeforeOuter (pos);
                        changed = true;
                    }
                }

                const auto innerIndex = isFusedOp (outer.op) && outer.c >= 0 ? definedAt[static_cast<size_t> (outer.c)] : -1;

                if (innerIndex < 0 || ! onRecurrencePath[r] || ! isFusedOp (insts[static_cast<size_t> (innerIndex)].op)
                    || ! outer.isContraction || ! insts[static_cast<size_t> (innerIndex)].isContraction
                    || outer.a == outer.c || outer.b == outer.c || outer.result < 0
                    || ! counts.definedOnce (outer.c) || counts.uses[static_cast<size_t> (outer.c)] != 1
                    || fn.laneCountOf (outer.result) != 1 || fn.laneCountOf (outer.c) != 1)
                {
                    recordDepth();
                    continue;
                }

                auto& inner = insts[static_cast<size_t> (innerIndex)];

                // If an outer factor arrives late, sink the single-use inner
                // operation past its load. The original operands must survive.
                bool movable = true;
                bool delayInner = false;

                for (size_t j = static_cast<size_t> (innerIndex); j < r && movable; ++j)
                {
                    const auto result = insts[j].result;

                    if (result == outer.a || result == outer.b)
                        delayInner = true;
                    movable = result < 0 || j == static_cast<size_t> (innerIndex) || (result != inner.a && result != inner.b);
                }

                if (! movable || (delayInner && definedAt[inner.c] >= innerIndex))
                {
                    recordDepth();
                    continue;
                }

                const auto depthOf = [&depth] (int value) { return depth[static_cast<size_t> (value)]; };
                const auto innerFactors = jmax (depthOf (inner.a), depthOf (inner.b));
                const auto outerFactors = jmax (depthOf (outer.a), depthOf (outer.b));
                const auto addend = depthOf (inner.c);

                const auto current = jmax (jmax (innerFactors, addend) + 4, outerFactors) + 4;
                const auto swapped = jmax (jmax (outerFactors, addend) + 4, innerFactors) + 4;

                if (swapped < current)
                {
                    const auto innerOp = inner.op;
                    const auto innerA = inner.a;
                    const auto innerB = inner.b;

                    inner.op = outer.op;
                    inner.a = outer.a;
                    inner.b = outer.b;

                    outer.op = innerOp;
                    outer.a = innerA;
                    outer.b = innerB;

                    depth[static_cast<size_t> (inner.result)] = jmax (outerFactors, addend) + 4;
                    if (delayInner)
                        sinkBeforeOuter (innerIndex);
                    changed = true;
                }

                recordDepth();
            }

            if (! changed)
                break;
        }
    }

    // Combine the independent history terms while the preceding section
    // is still computing the new input.
    if (fn.directFloatState)
        for (auto& block : fn.blocks)
            for (size_t i = 2; i < block.insts.size(); ++i)
            {
                auto& input = block.insts[i - 2];
                auto& add = block.insts[i - 1];
                auto& mix = block.insts[i];
                if (add.op != YdspIrOp::addF || mix.op != YdspIrOp::fmaF || ! mix.isContraction || add.result != mix.c
                    || input.result != add.b || (input.op != YdspIrOp::subF && input.op != YdspIrOp::fmaF)
                    || ! counts.definedOnce (add.result) || counts.useCount (add.result) != 1
                    || add.keepsSeparateRounding || mix.a == input.result || mix.b == input.result
                    || fn.valueTypes[add.result] != YdspValueType::float32Type || fn.laneCountOf (add.result) != 1)
                    continue;
                const auto history = add.a;
                add = { YdspIrOp::fmaF, add.result, mix.a, mix.b, history };
                add.isContraction = mix.isContraction;
                mix = { YdspIrOp::addF, mix.result, add.result, input.result };
            }

    // Retiming w by one sample lets the two feedback paths run in parallel:
    // v' = (x - a*wPrevious) + (1 - a - b)*v, w = wPrevious + v.
    for (const auto& loop : fn.loops)
    {
        if (loop.settledFallback < 0 || ! targetHasFusedMultiplyAdd || loop.unrolled
            || loop.headerBlock < 1 || loop.exitBlock != loop.headerBlock + 2)
            continue;
        auto& preheader = fn.blocks[loop.headerBlock - 1];
        auto& block = fn.blocks[loop.headerBlock + 1];
        auto& insts = block.insts;
        if (block.term != YdspIrTerm::branch || block.termTarget != loop.headerBlock
            || preheader.term != YdspIrTerm::fallthrough || insts.size() != 10
            || insts[0].op != Op::loadInput || insts[1].op != Op::mulF
            || insts[6].op != Op::storeOutput || insts[9].op != Op::addI)
            continue;
        auto& x = insts[2];
        auto& y = insts[3];
        auto& v = insts[4];
        auto& w = insts[5];
        if (x.op != Op::fmsubF || x.c != insts[1].result || y.op != Op::fmsubF || y.b != y.c
            || v.op != Op::addF || v.keepsSeparateRounding || w.keepsSeparateRounding
            || fn.valueTypes[v.result] != YdspValueType::float32Type || fn.laneCountOf (v.result) != 1
            || ! counts.definedOnce (x.a) || ! counts.definedOnce (y.a)
            || counts.useCount (x.result) != 1 || counts.useCount (y.result) != 1
            || std::any_of (insts.begin(), insts.end(), [&] (const auto& op) { return op.result == x.a || op.result == y.a; })
            || v.a != x.result || v.b != y.result || w.op != Op::addF || w.a != x.b || w.b != v.result
            || x.b == y.b || insts[6].b != v.result
            || insts[7].op != Op::movF || insts[7].result != x.b || insts[7].a != w.result
            || insts[8].op != Op::movF || insts[8].result != y.b || insts[8].a != v.result)
            continue;

        auto& setup = preheader.insts;
        fn.valueLanes.resize (fn.valueTypes.size(), 1);
        const auto fresh = [&] (YdspValueType type = YdspValueType::float32Type)
        {
            fn.valueTypes.push_back (type);
            fn.valueLanes.push_back (1);
            return static_cast<int> (fn.valueTypes.size() - 1);
        };
        const int one = fresh(), minimum = fresh(), total = fresh(), coeff = fresh(), prev = fresh();
        setup.push_back ({ Op::constF, one, -1, -1, -1, -1, 1.0 });
        // Keep lightly damped and extreme poles on the original recurrence.
        setup.push_back ({ Op::constF, minimum, -1, -1, -1, -1, 1.0 / 4096.0 });
        const auto test = [&] (Op op, int a, int b)
        {
            const int result = fresh (YdspValueType::boolType);
            setup.push_back ({ op, result, a, b });
            return result;
        };
        const auto bounded = [&] (int value)
        {
            return test (Op::andB, test (Op::geF, value, minimum), test (Op::leF, value, one));
        };
        setup.push_back ({ Op::addF, total, x.a, y.a });
        setup.push_back ({ Op::subF, coeff, one, total });
        setup.push_back ({ Op::subF, prev, x.b, y.b });
        const int magnitude = fresh(), limit = fresh();
        setup.push_back ({ Op::absF, magnitude, prev });
        setup.push_back ({ Op::constF, limit, -1, -1, -1, -1, std::numeric_limits<float>::max() });
        const int stable = test (Op::andB, bounded (x.a), bounded (y.a));
        preheader.term = YdspIrTerm::branchIf;
        preheader.termCond = test (Op::andB, stable, test (Op::leF, magnitude, limit));
        preheader.termTarget = loop.headerBlock;
        preheader.termTarget2 = loop.settledFallback;
        x.b = prev;
        v = { Op::fmaF, v.result, coeff, y.b, x.result };
        v.isContraction = true;
        y = { Op::addF, prev, prev, y.b };
        w.a = prev;
    }
}

} // namespace yup
