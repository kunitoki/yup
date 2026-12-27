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

    // A state with no register to live in is read from its slot and written back.
    std::vector<int> readSlots;

    for (const auto& inst : insts)
    {
        forEachOperand (inst, [&] (size_t value)
        {
            if (! defined[value])
                readFirst[value] = 1;
        });

        if (inst.op == YdspIrOp::loadStateF)
            readSlots.push_back (inst.a);
        else if (inst.op == YdspIrOp::storeStateF && std::find (readSlots.begin(), readSlots.end(), inst.memIndex) != readSlots.end())
            carried[static_cast<size_t> (inst.a)] = 1;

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

// Expose a single affine update before distribution and contraction:
// (x + p * state) - z becomes (x - z) + p * state, regardless of z's origin.
void separateFeedbackProducts (YdspIrFunction& fn)
{
    using Op = YdspIrOp;
    for (const auto& block : fn.blocks)
        for (const auto& op : block.insts)
            if (op.op == Op::floorF || op.op == Op::ceilF || op.op == Op::rintF || op.op == Op::ftoi)
                return;

    const YdspValueUseCounts counts (fn);
    for (const auto& loop : fn.loops)
    {
        if (loop.unrolled || loop.bound.kind != YdspLoopBoundKind::blockSize || loop.exitBlock != loop.headerBlock + 2)
            continue;
        auto& ops = fn.blocks[loop.headerBlock + 1].insts;
        std::vector<YdspIrInst*> def (fn.valueTypes.size());
        const auto single = [&] (int id, Op op)
        {
            return counts.definedOnce (id) && counts.useCount (id) == 1 && def[id] != nullptr
                && def[id]->op == op && ! def[id]->keepsOrder && ! def[id]->keepsSeparateRounding;
        };
        for (auto& op : ops)
            if (counts.definedOnce (op.result))
                def[op.result] = &op;

        for (const auto& move : ops)
        {
            if (move.op != Op::movF || move.result < 0 || counts.definedOnce (move.result)
                || fn.valueTypes[move.result] != YdspValueType::float32Type || fn.laneCountOf (move.result) != 1
                || move.keepsOrder || move.keepsSeparateRounding || move.a < 0 || def[move.a] == nullptr)
                continue;
            auto& difference = *def[move.a];
            if (difference.op != Op::subF || difference.keepsOrder || difference.keepsSeparateRounding
                || ! single (difference.a, Op::addF) || difference.b == move.result || &difference >= &move)
                continue;
            auto& sum = *def[difference.a];
            if (&sum >= &difference || std::any_of (&sum, &difference, [&] (const auto& op) { return op.result == difference.b; }))
                continue;
            for (int product : { sum.a, sum.b })
            {
                if (! single (product, Op::mulF) || def[product] >= &sum
                    || (def[product]->a != move.result && def[product]->b != move.result))
                    continue;
                sum.op = Op::subF;
                sum.a = product == sum.a ? sum.b : sum.a;
                sum.b = difference.b;
                difference.op = Op::addF;
                difference.b = product;
                break;
            }
        }
    }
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
        std::vector<bool> scaledForFeedback (fn.valueTypes.size());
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
            if (inst.op == YdspIrOp::mulF && onRecurrencePath[i])
                scaledForFeedback[inst.a] = scaledForFeedback[inst.b] = true;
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
                if (! isFusableFloat32 (operand) || ! counts.definedOnce (operand))
                    return std::nullopt;

                const auto j = lastWrite[operand];
                if (j < 0 || insts[j].op != YdspIrOp::mulF || ! isFusableFloat32 (insts[j].a) || ! isFusableFloat32 (insts[j].b))
                    return std::nullopt;

                if (lastWrite[insts[j].a] > j || lastWrite[insts[j].b] > j)
                    return std::nullopt;

                // For stage = z + delta; z += k * delta, the next stage can
                // use an FMA while the state update still reads the rounded delta.
                if (counts.useCount (operand) != 1)
                {
                    const int state = insts[i].a == operand ? insts[i].b : insts[i].a;
                    if (! fastMath || ! targetHasFusedMultiplyAdd || fn.laneCountOf (operand) != 1
                        || counts.useCount (operand) != 2 || ! scaledForFeedback[operand] || ! onRecurrencePath[i]
                        || insts[i].op != YdspIrOp::addF || insts[j].keepsSeparateRounding || feedsFloor[operand]
                        || recurrenceDepth[j] < 2 || ! isFusableFloat32 (state) || counts.definedOnce (state) || lastWrite[state] >= 0)
                        return std::nullopt;
                }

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

            const bool subtractAddend = insts[i].op == YdspIrOp::subF && insts[chosen].result == insts[i].a;

            // Taken apart again, this would leave a negation behind.
            if (subtractAddend && ! targetHasFusedMultiplyAdd)
                continue;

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

    // One term of a sum: a, or the product a * b.
    struct Term
    {
        int a = -1, b = -1;
        bool negative = false;

        bool isProduct() const noexcept { return b >= 0; }
    };

    const auto isReorderable = [&] (const YdspIrInst& inst)
    {
        return (inst.op == Op::addF || inst.op == Op::subF || (isFusedOp (inst.op) && inst.isContraction))
            && ! inst.keepsSeparateRounding && ! inst.keepsOrder && fn.laneCountOf (inst.result) == 1
            && fn.valueTypes[static_cast<size_t> (inst.result)] == YdspValueType::float32Type;
    };

    const auto termsOf = [&] (const YdspIrInst& inst) -> std::array<Term, 2>
    {
        if (isFusedOp (inst.op))
            return { Term { inst.c }, Term { inst.a, inst.b, inst.op == Op::fmsubF } };

        return { Term { inst.a }, Term { inst.b, -1, inst.op == Op::subF } };
    };

    const auto makeSum = [] (int result, int plain, const Term& term)
    {
        if (! term.isProduct())
            return YdspIrInst { term.negative ? Op::subF : Op::addF, result, plain, term.a };

        YdspIrInst inst { term.negative ? Op::fmsubF : Op::fmaF, result, term.a, term.b, plain };
        inst.isContraction = true;
        return inst;
    };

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
            if (sum.op != YdspIrOp::addF || ! onRecurrencePath[i]
                || first.op != YdspIrOp::fmsubF || second.op != YdspIrOp::fmsubF
                || ! isReorderable (first) || ! isReorderable (second) || ! isReorderable (sum)
                || second.c != first.result || sum.b != second.result
                || (second.a != sum.a && second.b != sum.a)
                || ! counts.definedOnce (first.result) || counts.useCount (first.result) != 1
                || ! counts.definedOnce (second.result) || counts.useCount (second.result) != 1
                || entryDepth[sum.a] == 0)
                continue;

            std::swap (second.c, sum.a);
        }

        // A sum of three terms adds the one that arrives last in its second step.
        // Each change moves a late term one step further down its chain, so a
        // chain of n settles in at most n rounds.
        for (int round = 0; round < 8; ++round)
        {
            bool changed = false;
            auto depth = entryDepth;
            std::vector<int> definedAt (numValues, -1);

            const auto arrival = [&] (const Term& term)
            {
                return jmax (depth[static_cast<size_t> (term.a)], term.isProduct() ? depth[static_cast<size_t> (term.b)] : 0);
            };

            const auto readyAfter = [&] (int first, int second, bool fused)
            {
                return jmax (first, second) + latencyOf (fused ? Op::fmaF : Op::addF);
            };

            for (size_t r = 0; r < insts.size(); ++r)
            {
                const auto outer = insts[r];
                const auto terms = termsOf (outer);

                for (size_t side = 0; side < 2 && onRecurrencePath[r] && isReorderable (outer); ++side)
                {
                    const auto& sum = terms[side];
                    const auto& other = terms[1 - side];
                    const auto pos = sum.isProduct() ? -1 : definedAt[static_cast<size_t> (sum.a)];

                    if (pos < 0 || ! isReorderable (insts[pos]) || ! counts.definedOnce (sum.a) || counts.useCount (sum.a) != 1)
                        continue;

                    auto [early, late] = termsOf (insts[pos]);
                    if (arrival (early) > arrival (late))
                        std::swap (early, late);

                    // Two products cannot share the first step.
                    if (early.isProduct() && other.isProduct())
                        continue;

                    const bool restIsFused = early.isProduct() || other.isProduct();
                    const auto rest = readyAfter (arrival (early), arrival (other), restIsFused);

                    if (readyAfter (arrival (late), rest, late.isProduct()) >= readyAfter (arrival (other), depth[static_cast<size_t> (sum.a)], isFusedOp (outer.op)))
                        continue;

                    // The terms have to read the same values where they end up.
                    const auto isRewritten = [&] (const Term& term)
                    {
                        return jmax (definedAt[static_cast<size_t> (term.a)], term.isProduct() ? definedAt[static_cast<size_t> (term.b)] : -1) > pos;
                    };
                    const bool sinks = isRewritten (other);

                    if (isRewritten (late) || (sinks && isRewritten (early)))
                        continue;

                    early.negative ^= sum.negative;
                    late.negative ^= sum.negative;

                    // rest = plain + last, or its opposite when the plain term is subtracted.
                    auto plain = early.isProduct() || (! other.isProduct() && early.negative) ? other : early;
                    auto last = early.isProduct() || (! other.isProduct() && early.negative) ? early : other;
                    const bool isOpposite = plain.negative;

                    if (isOpposite && (late.negative || late.isProduct()))
                        continue;

                    last.negative ^= isOpposite;
                    insts[pos] = makeSum (sum.a, plain.a, last);
                    insts[r] = isOpposite ? makeSum (outer.result, late.a, { sum.a, -1, true }) : makeSum (outer.result, sum.a, late);
                    depth[static_cast<size_t> (sum.a)] = rest;

                    if (sinks)
                    {
                        std::rotate (insts.begin() + pos, insts.begin() + pos + 1, insts.begin() + r);
                        std::rotate (onRecurrencePath.begin() + pos, onRecurrencePath.begin() + pos + 1, onRecurrencePath.begin() + r);
                        for (size_t j = static_cast<size_t> (pos); j < r; ++j)
                            if (insts[j].result >= 0)
                                definedAt[static_cast<size_t> (insts[j].result)] = static_cast<int> (j);
                    }

                    changed = true;
                    break;
                }

                const auto& inst = insts[r];

                if (inst.result < 0)
                    continue;

                int latest = 0;

                // A distributed input uses pos + k instead of k. Address arithmetic
                // must not change which feedback product rounds first in the tail.
                if (inst.op != Op::loadInput || inst.distributedStage < 0)
                    forEachOperand (inst, [&] (int value)
                    {
                        latest = jmax (latest, depth[static_cast<size_t> (value)]);
                    });

                depth[static_cast<size_t> (inst.result)] = latest + latencyOf (inst.op);
                definedAt[static_cast<size_t> (inst.result)] = static_cast<int> (r);
            }

            if (! changed)
                break;
        }
    }

    // Retiming w by one sample lets the two feedback paths run in parallel:
    // v' = (x - a*wPrevious) + (1 - a - b)*v, w = wPrevious + v.
    for (const auto& loop : fn.loops)
    {
        if (loop.settledFallback < 0 || loop.unrolled
            || loop.headerBlock < 1 || loop.exitBlock != loop.headerBlock + 2)
            continue;
        auto& preheader = fn.blocks[loop.headerBlock - 1];
        auto& block = fn.blocks[loop.headerBlock + 1];
        auto& insts = block.insts;
        if (block.term != YdspIrTerm::branch || block.termTarget != loop.headerBlock
            || preheader.term != YdspIrTerm::fallthrough)
            continue;

        // Follow the two back edges, not the input and output expressions.
        const auto producer = [&] (int id, Op op) -> YdspIrInst*
        {
            if (! counts.definedOnce (id))
                return nullptr;
            for (auto& inst : insts)
                if (inst.result == id && inst.op == op && isReorderable (inst))
                    return &inst;
            return nullptr;
        };
        const auto writesBack = [&] (int state, const YdspIrInst& update)
        {
            int reads = 0, writes = 0;
            for (const auto& inst : insts)
            {
                reads += (isValueIdOperand (inst.op, 0) && inst.a == state) + (inst.b == state) + (inst.c == state);
                if (inst.result == state && (++writes > 1 || inst.op != Op::movF || inst.keepsOrder || inst.keepsSeparateRounding
                                             || inst.a != update.result || &inst <= &update))
                    return false;
            }
            return reads == 2 && writes == 1;
        };
        YdspIrInst* x = nullptr;
        YdspIrInst* y = nullptr;
        YdspIrInst* v = nullptr;
        YdspIrInst* w = nullptr;
        int stiffness = -1, damping = -1, position = -1, velocity = -1;
        for (const auto& move : insts)
        {
            if (move.op != Op::movF)
                continue;
            w = producer (move.a, Op::addF);
            if (w == nullptr || (w->a != move.result && w->b != move.result))
                continue;
            v = producer (w->a == move.result ? w->b : w->a, Op::addF);
            if (v == nullptr || v >= w)
                continue;
            x = producer (v->a, Op::fmsubF);
            y = producer (v->b, Op::fmsubF);
            if (x == nullptr || y == nullptr)
                continue;
            if (y->a == move.result || y->b == move.result)
                std::swap (x, y);
            if (x >= y || y >= v || (x->a != move.result && x->b != move.result)
                || (y->a != y->c && y->b != y->c) || y->c == move.result
                || counts.useCount (x->result) != 1 || counts.useCount (y->result) != 1
                || ! writesBack (move.result, *w) || ! writesBack (y->c, *v))
                continue;
            stiffness = x->a == move.result ? x->b : x->a;
            damping = y->a == y->c ? y->b : y->a;
            if (! counts.definedOnce (stiffness) || ! counts.definedOnce (damping)
                || std::any_of (insts.begin(), insts.end(), [&] (const auto& op) { return op.result == stiffness || op.result == damping; }))
                continue;
            position = move.result;
            velocity = y->c;
            break;
        }
        if (position < 0)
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
        setup.push_back ({ Op::addF, total, stiffness, damping });
        setup.push_back ({ Op::subF, coeff, one, total });
        setup.push_back ({ Op::subF, prev, position, velocity });
        const int magnitude = fresh(), limit = fresh();
        setup.push_back ({ Op::absF, magnitude, prev });
        setup.push_back ({ Op::constF, limit, -1, -1, -1, -1, std::numeric_limits<float>::max() });
        const int stable = test (Op::andB, bounded (stiffness), bounded (damping));
        preheader.term = YdspIrTerm::branchIf;
        preheader.termCond = test (Op::andB, stable, test (Op::leF, magnitude, limit));
        preheader.termTarget = loop.headerBlock;
        preheader.termTarget2 = loop.settledFallback;
        (x->a == position ? x->a : x->b) = prev;
        *v = { Op::fmaF, v->result, coeff, velocity, x->result };
        v->isContraction = true;
        *y = { Op::addF, prev, prev, velocity };
        (w->a == position ? w->a : w->b) = prev;
    }
}

} // namespace yup
