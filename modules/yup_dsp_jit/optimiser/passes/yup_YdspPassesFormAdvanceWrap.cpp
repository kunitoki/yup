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

void YdspOptimizer::formAdvanceWrap (YdspIrFunction& fn)
{
    const YdspValueUseCounts counts (fn);
    std::vector<const YdspIrInst*> constants (fn.valueTypes.size(), nullptr);

    for (const auto& block : fn.blocks)
        for (const auto& inst : block.insts)
            if (inst.op == YdspIrOp::constI && counts.definedOnce (inst.result))
                constants[static_cast<size_t> (inst.result)] = &inst;

    const auto constantOf = [&] (int value) -> std::optional<int64_t>
    {
        if (value < 0 || constants[static_cast<size_t> (value)] == nullptr)
            return std::nullopt;

        return constants[static_cast<size_t> (value)]->ivalue;
    };

    const auto reads = [] (const YdspIrInst& inst, int value) noexcept
    {
        return (isValueIdOperand (inst.op, 0) && inst.a == value)
            || (isValueIdOperand (inst.op, 1) && inst.b == value)
            || (isValueIdOperand (inst.op, 2) && inst.c == value);
    };

    for (auto& block : fn.blocks)
    {
        for (auto& inst : block.insts)
        {
            if (inst.op == YdspIrOp::addI && ! inst.saturatingIntegerArithmetic
                && constantOf (inst.a).has_value() && ! constantOf (inst.b).has_value())
            {
                std::swap (inst.a, inst.b);
            }
            else if ((inst.op == YdspIrOp::gtI || inst.op == YdspIrOp::leI)
                     && constantOf (inst.a) == 0 && ! constantOf (inst.b).has_value())
            {
                inst.op = inst.op == YdspIrOp::gtI ? YdspIrOp::ltI : YdspIrOp::geI;
                std::swap (inst.a, inst.b);
            }
        }
    }

    for (auto& block : fn.blocks)
    {
        auto& insts = block.insts;

        for (size_t i = 0; i < insts.size(); ++i)
        {
            auto& add = insts[i];

            if (add.op != YdspIrOp::addI || ! add.overflowFreeIntegerArithmetic || add.result < 0
                || fn.valueTypes[static_cast<size_t> (add.result)] != YdspValueType::int32Type)
                continue;

            const auto counter = constantOf (add.b) == 1 ? add.a
                               : constantOf (add.a) == 1 ? add.b
                                                         : -1;
            if (counter < 0)
                continue;

            // The only readers of the incremented value up to the select are
            // the wrap test and the select itself, and nothing redefines it.
            size_t compareIndex = insts.size(), selectIndex = insts.size();
            int64_t bound = 0;
            bool invertedCompare = false;

            for (size_t j = i + 1; j < insts.size(); ++j)
            {
                const auto& inst = insts[j];

                if (compareIndex == insts.size())
                {
                    const auto limit = constantOf (inst.b);

                    if ((inst.op == YdspIrOp::geI || inst.op == YdspIrOp::gtI) && inst.a == add.result && limit.has_value()
                        && counts.definedOnce (inst.result) && counts.uses[static_cast<size_t> (inst.result)] == 1)
                    {
                        compareIndex = j;
                        bound = *limit + (inst.op == YdspIrOp::gtI ? 1 : 0);
                        invertedCompare = false;
                        continue;
                    }

                    if ((inst.op == YdspIrOp::ltI || inst.op == YdspIrOp::leI) && inst.a == add.result && limit.has_value()
                        && counts.definedOnce (inst.result) && counts.uses[static_cast<size_t> (inst.result)] == 1)
                    {
                        compareIndex = j;
                        bound = *limit + (inst.op == YdspIrOp::leI ? 1 : 0);
                        invertedCompare = true;
                        continue;
                    }
                }
                else if (inst.op == YdspIrOp::selectB && inst.a == insts[compareIndex].result
                         && inst.result >= 0
                         && fn.valueTypes[static_cast<size_t> (inst.result)] == YdspValueType::int32Type
                         && ((! invertedCompare && constantOf (inst.b) == 0 && inst.c == add.result)
                             || (invertedCompare && inst.b == add.result && constantOf (inst.c) == 0)))
                {
                    if (inst.result == add.result
                        || (counts.definedOnce (add.result) && counts.useCount (add.result) == 2))
                    {
                        bool resultTouchedBetween = false;

                        if (inst.result != add.result)
                        {
                            for (size_t k = i + 1; k < j; ++k)
                            {
                                if (insts[k].result == inst.result || reads (insts[k], inst.result))
                                {
                                    resultTouchedBetween = true;
                                    break;
                                }
                            }
                        }

                        if (! resultTouchedBetween)
                        {
                            selectIndex = j;
                            break;
                        }
                    }
                }

                if (inst.result == add.result || reads (inst, add.result))
                    break;
            }

            if (selectIndex == insts.size() || bound < 1 || bound > std::numeric_limits<int32_t>::max())
                continue;

            add.op = YdspIrOp::advanceWrapI;
            add.result = insts[selectIndex].result;
            add.a = counter;
            add.b = -1;
            add.ivalue = bound;
            add.overflowFreeIntegerArithmetic = false;

            insts.erase (insts.begin() + static_cast<std::ptrdiff_t> (selectIndex));
            insts.erase (insts.begin() + static_cast<std::ptrdiff_t> (compareIndex));
        }
    }
}

} // namespace yup
