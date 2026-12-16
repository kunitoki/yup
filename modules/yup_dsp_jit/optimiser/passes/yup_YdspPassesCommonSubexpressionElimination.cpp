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

//==============================================================================

namespace
{

bool isCseEligible (YdspIrOp op) noexcept
{
    // Input streams are read-only. Array reads are reusable until an array
    // store invalidates the cache below; index redefinitions also invalidate it.
    // Other mutable loads remain excluded.
    if (! hasValueResult (op) || isConstantOp (op) || op == YdspIrOp::phi
        || op == YdspIrOp::loadBlockSize || op == YdspIrOp::loadSampleRate
        || op == YdspIrOp::loadContext
        || op == YdspIrOp::loadParam || op == YdspIrOp::loadParamOut
        || op == YdspIrOp::loadStateF || op == YdspIrOp::loadStateI
        || op == YdspIrOp::loadOutput
        || op == YdspIrOp::loadEventFieldF || op == YdspIrOp::loadEventFieldI)
        return false;

    return true;
}

bool sameCseExpression (const YdspIrInst& a, YdspValueType aType, const YdspIrInst& b, YdspValueType bType) noexcept
{
    return a.op == b.op && aType == bType && a.a == b.a && a.b == b.b && a.c == b.c
        && a.memIndex == b.memIndex && a.ivalue == b.ivalue && a.bvalue == b.bvalue
        && a.saturatingIntegerArithmetic == b.saturatingIntegerArithmetic
        && a.overflowFreeIntegerArithmetic == b.overflowFreeIntegerArithmetic
        && a.boundedFloatToInt == b.boundedFloatToInt
        && std::bit_cast<uint64_t> (a.fvalue) == std::bit_cast<uint64_t> (b.fvalue);
}

} // namespace

//==============================================================================

bool YdspOptimizer::commonSubexpressionElimination (YdspIrFunction& fn)
{
    bool changed = false;
    const YdspValueUseCounts counts (fn);
    std::vector<int> sharedValues (fn.valueTypes.size(), -1);
    const bool entryRunsOnce = std::none_of (fn.blocks.begin(), fn.blocks.end(), [] (const YdspIrBlock& block)
    {
        return block.termTarget == 0 || block.termTarget2 == 0;
    });
    const auto shareUse = [&] (int& value)
    {
        if (value >= 0 && sharedValues[static_cast<size_t> (value)] >= 0)
        {
            value = sharedValues[static_cast<size_t> (value)];
            changed = true;
        }
    };

    struct Expression
    {
        YdspIrInst inst;
        int result = -1;
        YdspValueType type = YdspValueType::boolType;
    };

    // The IR is non-SSA: a value id may be redefined at several points, and a
    // use refers to the most recent definition on the path that reached it.
    // Inside a single block that is unambiguous (the existing pass's rule).
    // Across blocks it stays sound only while execution is strictly linear -
    // one block, then the next, with no other way in and no back edge. Find
    // those maximal straight-line runs: block k flows to k+1, and no other
    // terminator targets k+1.
    const auto flowsToNext = [&fn] (int blockIndex) -> bool
    {
        const auto& block = fn.blocks[static_cast<size_t> (blockIndex)];

        if (block.term == YdspIrTerm::fallthrough)
            return true;

        return block.term == YdspIrTerm::branch && block.termTarget == blockIndex + 1;
    };

    const auto hasOtherPredecessor = [&fn] (int blockIndex, int from) -> bool
    {
        for (int b = 0; b < static_cast<int> (fn.blocks.size()); ++b)
        {
            if (b == from)
                continue;

            const auto& block = fn.blocks[static_cast<size_t> (b)];

            if (block.termTarget == blockIndex || block.termTarget2 == blockIndex)
                return true;
        }

        return false;
    };

    std::vector<std::pair<int, int>> segments;

    for (int start = 0; start < static_cast<int> (fn.blocks.size());)
    {
        int end = start;

        while (end + 1 < static_cast<int> (fn.blocks.size())
               && flowsToNext (end) && ! hasOtherPredecessor (end + 1, end))
            ++end;

        segments.emplace_back (start, end);
        start = end + 1;
    }

    for (const auto& [start, end] : segments)
    {
        std::vector<Expression> expressions;

        for (int blockIndex = start; blockIndex <= end; ++blockIndex)
        {
            for (auto& inst : fn.blocks[static_cast<size_t> (blockIndex)].insts)
            {
                if (inst.op == YdspIrOp::phi)
                {
                    for (auto& incoming : inst.phiIncoming)
                        shareUse (incoming.second);

                    continue;
                }

                if (isValueIdOperand (inst.op, 0))
                    shareUse (inst.a);
                if (isValueIdOperand (inst.op, 1))
                    shareUse (inst.b);
                if (isValueIdOperand (inst.op, 2))
                    shareUse (inst.c);

                if (isFourierTransform (inst.op))
                    std::erase_if (expressions, [] (const Expression& expression) { return expression.inst.op == YdspIrOp::loadStateArrayF; });

                if (inst.op == YdspIrOp::storeStateArrayF || inst.op == YdspIrOp::storeStateArrayI)
                {
                    const auto load = inst.op == YdspIrOp::storeStateArrayF ? YdspIrOp::loadStateArrayF : YdspIrOp::loadStateArrayI;
                    std::erase_if (expressions, [&fn, &inst, load] (const Expression& expression)
                    {
                        if (expression.inst.op != load)
                            return false;

                        if (inst.a < 0 || expression.inst.a != inst.a || inst.b < 0
                            || static_cast<size_t> (inst.b) >= fn.valueTypes.size()
                            || expression.type != fn.valueTypes[static_cast<size_t> (inst.b)])
                            return true;

                        const int64_t readStart = expression.inst.memIndex;
                        const int64_t writeStart = inst.memIndex;
                        return readStart < writeStart + fn.laneCountOf (inst.b)
                            && writeStart < readStart + fn.laneCountOf (expression.result);
                    });
                }

                if (inst.result >= 0)
                {
                    expressions.erase (std::remove_if (expressions.begin(), expressions.end(), [&] (const Expression& expression)
                    {
                        return expression.result == inst.result || expression.inst.a == inst.result
                            || expression.inst.b == inst.result || expression.inst.c == inst.result;
                    }),
                                      expressions.end());
                }

                if (inst.result < 0)
                    continue;

                const bool shareEntryValue = blockIndex == 0 && entryRunsOnce && counts.definedOnce (inst.result);
                if (! isCseEligible (inst.op) && ! (shareEntryValue && isConstantOp (inst.op)))
                    continue;

                const auto type = static_cast<size_t> (inst.result) < fn.valueTypes.size()
                                    ? fn.valueTypes[static_cast<size_t> (inst.result)]
                                    : inferTypeFromOp (inst.op);

                const auto match = std::find_if (expressions.begin(), expressions.end(), [&] (const Expression& expression)
                {
                    return sameCseExpression (expression.inst, expression.type, inst, type)
                        && fn.laneCountOf (expression.result) == fn.laneCountOf (inst.result);
                });

                if (match != expressions.end())
                {
                    if (shareEntryValue && counts.definedOnce (match->result))
                        sharedValues[static_cast<size_t> (inst.result)] = match->result;

                    changed |= inst.op != moveOpcodeFor (type) || inst.a != match->result
                            || inst.b != -1 || inst.c != -1 || inst.memIndex != -1;
                    inst.op = moveOpcodeFor (type);
                    inst.a = match->result;
                    inst.b = -1;
                    inst.c = -1;
                    inst.memIndex = -1;
                    continue;
                }

                expressions.push_back ({ inst, inst.result, type });
            }
            shareUse (fn.blocks[static_cast<size_t> (blockIndex)].termCond);
        }
    }
    return changed;
}

} // namespace yup
