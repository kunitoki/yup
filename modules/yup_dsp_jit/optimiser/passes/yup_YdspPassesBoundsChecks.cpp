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

bool YdspOptimizer::eliminateProvenBoundsChecks (YdspIrFunction& fn)
{
    struct Range
    {
        int64_t lower = std::numeric_limits<int32_t>::min();
        int64_t upper = std::numeric_limits<int32_t>::max();
    };

    // An int64 range is only tracked while it stays well inside the type, so
    // the interval arithmetic below cannot itself overflow.
    constexpr int64_t wideLimit = int64_t (1) << 62;

    const auto wholeTypeOf = [&fn] (int value) -> Range
    {
        if (value >= 0 && fn.valueTypes[static_cast<size_t> (value)] == YdspValueType::int64Type)
            return { std::numeric_limits<int64_t>::min(), std::numeric_limits<int64_t>::max() };
        return {};
    };

    const auto isTracked = [&fn] (int value)
    {
        const auto type = fn.valueTypes[static_cast<size_t> (value)];
        return (type == YdspValueType::int32Type || type == YdspValueType::int64Type) && fn.laneCountOf (value) == 1;
    };

    bool arithmeticChanged = false;
    const auto count = fn.valueTypes.size();
    std::vector<int> definitions (count, 0);
    std::vector<Range> ranges (count);
    for (size_t value = 0; value < count; ++value)
        ranges[value] = wholeTypeOf (static_cast<int> (value));
    for (const auto& block : fn.blocks)
        for (const auto& inst : block.insts)
            if (inst.result >= 0)
                ++definitions[static_cast<size_t> (inst.result)];

    // A value written more than once is only known to fit its type.
    const auto rangeOf = [&] (int value) -> Range
    {
        if (value < 0 || definitions[static_cast<size_t> (value)] != 1 || ! isTracked (value))
            return wholeTypeOf (value);
        return ranges[static_cast<size_t> (value)];
    };

    const auto fitsWide = [] (double value) { return std::abs (value) <= static_cast<double> (wideLimit); };

    // Begin with the full domain and only narrow it. A bounded number of
    // rounds limits compile time; stopping early merely keeps more checks.
    for (int round = 0; round < 16; ++round)
    {
        bool changed = false;
        for (auto& block : fn.blocks)
            for (auto& inst : block.insts)
            {
                if (inst.result < 0 || definitions[static_cast<size_t> (inst.result)] != 1 || ! isTracked (inst.result))
                    continue;
                const bool wide = fn.valueTypes[static_cast<size_t> (inst.result)] == YdspValueType::int64Type;
                const auto a = rangeOf (inst.a);
                const auto b = rangeOf (inst.b);
                const auto c = rangeOf (inst.c);

                // Near the ends of int64 the interval arithmetic would itself
                // overflow: check the corners in floating point first, and
                // leave such a result at its whole type.
                if (inst.op == YdspIrOp::addI || inst.op == YdspIrOp::subI || inst.op == YdspIrOp::mulI)
                {
                    const auto corner = [&inst] (int64_t x, int64_t y)
                    {
                        const auto left = static_cast<double> (x), right = static_cast<double> (y);
                        return inst.op == YdspIrOp::addI ? left + right : (inst.op == YdspIrOp::subI ? left - right : left * right);
                    };

                    if (! (fitsWide (corner (a.lower, b.lower)) && fitsWide (corner (a.lower, b.upper))
                           && fitsWide (corner (a.upper, b.lower)) && fitsWide (corner (a.upper, b.upper))))
                        continue;
                }

                Range result = wholeTypeOf (inst.result);
                switch (inst.op)
                {
                    case YdspIrOp::constI:
                        result = wide ? Range { inst.ivalue, inst.ivalue }
                                      : Range { static_cast<int32_t> (inst.ivalue), static_cast<int32_t> (inst.ivalue) };
                        break;
                    case YdspIrOp::extI:
                        result = a;
                        break;
                    case YdspIrOp::movI:
                        result = a;
                        break;
                    case YdspIrOp::andI:
                        if (a.lower >= 0 || b.lower >= 0)
                            result = { 0, std::min (a.lower >= 0 ? a.upper : result.upper,
                                                   b.lower >= 0 ? b.upper : result.upper) };
                        break;
                    case YdspIrOp::minI:
                        result = { std::min (a.lower, b.lower), std::min (a.upper, b.upper) };
                        break;
                    case YdspIrOp::maxI:
                        result = { std::max (a.lower, b.lower), std::max (a.upper, b.upper) };
                        break;
                    case YdspIrOp::clampI:
                        // clamp is min(max(a, b), c), including reversed bounds.
                        result = { std::min (std::max (a.lower, b.lower), c.lower),
                                   std::min (std::max (a.upper, b.upper), c.upper) };
                        break;
                    case YdspIrOp::selectB:
                        result = { std::min (b.lower, c.lower), std::max (b.upper, c.upper) };
                        break;
                    case YdspIrOp::addI:
                        result = { a.lower + b.lower, a.upper + b.upper };
                        break;
                    case YdspIrOp::subI:
                        result = { a.lower - b.upper, a.upper - b.lower };
                        break;
                    case YdspIrOp::mulI:
                    {
                        const auto limits = std::minmax ({ a.lower * b.lower, a.lower * b.upper,
                                                          a.upper * b.lower, a.upper * b.upper });
                        result = { limits.first, limits.second };
                        break;
                    }
                    default:
                        continue;
                }
                // Never use wrapping arithmetic as an address-range proof.
                if (wide ? std::max (std::abs (static_cast<double> (result.lower)), std::abs (static_cast<double> (result.upper))) > static_cast<double> (wideLimit)
                         : result.lower < std::numeric_limits<int32_t>::min() || result.upper > std::numeric_limits<int32_t>::max())
                    continue;
                if (inst.saturatingIntegerArithmetic && (inst.op == YdspIrOp::addI || inst.op == YdspIrOp::subI || inst.op == YdspIrOp::mulI))
                {
                    inst.saturatingIntegerArithmetic = false;
                    inst.overflowFreeIntegerArithmetic = true;
                    arithmeticChanged = true;
                }
                auto& known = ranges[static_cast<size_t> (inst.result)];
                if (result.lower != known.lower || result.upper != known.upper)
                {
                    known = result;
                    changed = true;
                }
            }
        if (! changed)
            break;
    }

    std::vector<std::vector<int>> predecessors;
    const auto guardedRange = [&] (int index, int block, Range range)
    {
        if (definitions[static_cast<size_t> (index)] != 1 || ! isTracked (index) || block == 0)
            return range;

        if (predecessors.empty())
        {
            predecessors.resize (fn.blocks.size());
            std::vector<int> successors;
            for (int b = 0; b < static_cast<int> (fn.blocks.size()); ++b)
            {
                detail::collectCfgSuccessors (fn, b, successors);
                for (const int successor : successors)
                    predecessors[static_cast<size_t> (successor)].push_back (b);
            }
        }

        const auto definition = [&] (int b, int value) -> const YdspIrInst*
        {
            const auto& insts = fn.blocks[static_cast<size_t> (b)].insts;
            for (auto it = insts.rbegin(); it != insts.rend(); ++it)
                if (it->result == value)
                    return &*it;
            return nullptr;
        };
        const auto predicate = [&] (int b, int value)
        {
            const auto* test = definition (b, value);
            if (test != nullptr && test->op == YdspIrOp::movB && test->a >= 0 && definitions[static_cast<size_t> (test->a)] == 1)
                return definition (b, test->a);
            return test;
        };

        // Only follow unique forward edges. A join normally ends the proof.
        while (block > 0 && predecessors[static_cast<size_t> (block)].size() == 1 && definition (block, index) == nullptr)
        {
            const int parent = predecessors[static_cast<size_t> (block)].front();
            if (parent >= block)
                break;
            const auto& branch = fn.blocks[static_cast<size_t> (parent)];
            const bool taken = branch.termTarget == block;
            block = parent;
            if (branch.term != YdspIrTerm::branchIf || branch.termTarget == branch.termTarget2 || branch.termCond < 0)
                continue;

            const auto condition = branch.termCond;
            const auto* test = predicate (block, condition);
            if (test == nullptr && block > 0 && definitions[static_cast<size_t> (condition)] == 2 && definition (block, index) == nullptr)
            {
                // For `a && b` the two arms write b and false. On the true
                // edge only the b arm could have run (dual for `a || b`).
                const auto& arms = predecessors[static_cast<size_t> (block)];
                if (arms.size() != 2 || arms[0] >= block || arms[1] >= block)
                    break;
                for (int arm : arms)
                {
                    const auto* value = predicate (arm, condition);
                    if (value != nullptr && value->op == YdspIrOp::constB && value->bvalue != taken)
                    {
                        const int other = arms[0] == arm ? arms[1] : arms[0];
                        if (const auto* incoming = predicate (other, condition))
                        {
                            block = other;
                            test = incoming;
                        }
                        break;
                    }
                }
            }
            if (test == nullptr)
                continue;

            const auto refine = [&] (const YdspIrInst& comparison)
            {
                const auto op = comparison.op;
                if (op != YdspIrOp::ltI && op != YdspIrOp::leI && op != YdspIrOp::gtI && op != YdspIrOp::geI)
                    return;
                const bool reversed = comparison.b == index;
                if (! reversed && comparison.a != index)
                    return;
                const int limit = reversed ? comparison.a : comparison.b;
                if (limit < 0 || fn.valueTypes[static_cast<size_t> (limit)] != YdspValueType::int32Type)
                    return;

                // Adjust strict int32 endpoints in int64, never in the index type.
                const auto bound = rangeOf (limit);
                const bool less = (op == YdspIrOp::ltI || op == YdspIrOp::leI) != reversed;
                const bool strict = (op == YdspIrOp::ltI || op == YdspIrOp::gtI) == taken;
                if (less == taken)
                    range.upper = std::min (range.upper, bound.upper - strict);
                else
                    range.lower = std::max (range.lower, bound.lower + strict);
            };
            if ((taken && test->op == YdspIrOp::andB) || (! taken && test->op == YdspIrOp::orB))
            {
                for (int operand : { test->a, test->b })
                    if (operand >= 0 && definitions[static_cast<size_t> (operand)] == 1)
                        if (const auto* comparison = predicate (block, operand))
                            refine (*comparison);
            }
            else
                refine (*test);
        }
        return range;
    };

    std::unordered_set<int> proven;
    for (size_t b = 0; b < fn.blocks.size(); ++b)
        for (const auto& inst : fn.blocks[b].insts)
        {
            if (inst.op != YdspIrOp::ltUI || inst.result < 0
                || definitions[static_cast<size_t> (inst.result)] != 1
                || fn.valueTypes[static_cast<size_t> (inst.a)] != YdspValueType::int32Type
                || fn.valueTypes[static_cast<size_t> (inst.b)] != YdspValueType::int32Type)
                continue;
            auto index = rangeOf (inst.a);
            const auto bound = rangeOf (inst.b);
            if (index.lower < 0 || index.upper >= bound.lower)
                index = guardedRange (inst.a, static_cast<int> (b), index);
            if (index.lower >= 0 && index.lower <= index.upper && index.upper < bound.lower)
                proven.insert (inst.result);
        }
    if (proven.empty())
        return arithmeticChanged;

    for (auto& block : fn.blocks)
    {
        for (auto& inst : block.insts)
        {
            if (inst.op == YdspIrOp::ltUI && proven.count (inst.result) != 0)
            {
                inst.op = YdspIrOp::constB;
                inst.a = inst.b = inst.c = -1;
                inst.bvalue = true;
            }
            else if (inst.op == YdspIrOp::selectB && proven.count (inst.a) != 0)
            {
                inst.op = moveOpcodeFor (fn.valueTypes[static_cast<size_t> (inst.result)]);
                inst.a = inst.b;
                inst.b = inst.c = -1;
            }
        }
        if (block.term == YdspIrTerm::branchIf && proven.count (block.termCond) != 0)
        {
            block.term = YdspIrTerm::branch;
            block.termCond = block.termTarget2 = -1;
            block.preservesConditionalEvaluation = false;
        }
    }
    return true;
}

} // namespace yup
