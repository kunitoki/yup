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

void YdspOptimizer::foldStateWriteBacks (YdspIrFunction& fn)
{
    const auto isFoldableProducer = [] (YdspIrOp op) noexcept
    {
        switch (op)
        {
            case YdspIrOp::movF:
            case YdspIrOp::movI:
            case YdspIrOp::fmaF:
            case YdspIrOp::fmsubF:
            case YdspIrOp::addF:
            case YdspIrOp::subF:
            case YdspIrOp::mulF:
            case YdspIrOp::negF:
            case YdspIrOp::absF:
            case YdspIrOp::sqrtF:
            case YdspIrOp::minF:
            case YdspIrOp::maxF:
            case YdspIrOp::addI:
            case YdspIrOp::subI:
            case YdspIrOp::mulI:
            case YdspIrOp::negI:
            case YdspIrOp::absI:
            case YdspIrOp::minI:
            case YdspIrOp::maxI:
            case YdspIrOp::clampI:
            case YdspIrOp::andI:
            case YdspIrOp::orI:
            case YdspIrOp::xorI:
            case YdspIrOp::shlI:
            case YdspIrOp::shrI:
            case YdspIrOp::selectB:
                return true;

            default:
                return false;
        }
    };

    const auto hasSameShape = [&fn] (int a, int b) noexcept
    {
        if (a < 0 || b < 0 || static_cast<size_t> (a) >= fn.valueTypes.size()
            || static_cast<size_t> (b) >= fn.valueTypes.size())
            return false;

        return fn.valueTypes[static_cast<size_t> (a)] == fn.valueTypes[static_cast<size_t> (b)]
            && fn.laneCountOf (a) == fn.laneCountOf (b);
    };

    const auto isConstantBoundLoopInduction = [&fn] (int value) noexcept
    {
        for (const auto& loop : fn.loops)
            if (loop.induction == value
                && loop.bound.kind == YdspLoopBoundKind::constant
                && ! loop.unrolled)
                return true;

        return false;
    };

    bool applied = true;

    while (applied)
    {
        applied = false;

        for (size_t blockIndex = 0; blockIndex < fn.blocks.size() && ! applied; ++blockIndex)
        {
            auto& block = fn.blocks[blockIndex];
            auto& insts = block.insts;

            for (size_t move = 0; move < insts.size() && ! applied; ++move)
            {
                const auto& mov = insts[move];

                if ((mov.op != YdspIrOp::movF && mov.op != YdspIrOp::movI)
                    || mov.result < 0 || mov.result == mov.a)
                    continue;

                const int carried = mov.result;
                const int produced = mov.a;

                if (isConstantBoundLoopInduction (carried))
                    continue;

                if (! hasSameShape (produced, carried))
                    continue;

                // The producer must define `produced` exactly once, and in this
                // same block: folding a producer hoisted into another block
                // would drag loop-invariant work back into the loop, and a
                // second definition would make some use read a different value.
                int producer = -1;
                bool producerIsUnique = true;

                for (const auto& otherBlock : fn.blocks)
                {
                    for (size_t j = 0; j < otherBlock.insts.size(); ++j)
                    {
                        if (otherBlock.insts[j].result != produced)
                            continue;

                        if (producer >= 0 || &otherBlock != &block)
                        {
                            producerIsUnique = false;
                            break;
                        }

                        producer = static_cast<int> (j);
                    }

                    if (! producerIsUnique)
                        break;
                }

                if (! producerIsUnique || producer < 0 || static_cast<size_t> (producer) >= move)
                    continue;

                if (! isFoldableProducer (insts[static_cast<size_t> (producer)].op))
                    continue;

                bool valid = true;

                std::vector<int> earlyCopies;

                forEachValueUse (fn, [&] (int useBlock, int useInst, int operand, int value)
                {
                    (void) operand;

                    if (! valid || value != produced)
                        return;

                    if (useInst < 0 || useBlock != static_cast<int> (blockIndex) || useInst <= producer)
                    {
                        valid = false;
                        return;
                    }

                    for (int j = producer + 1; j < useInst && valid; ++j)
                    {
                        if (j == static_cast<int> (move))
                            continue;

                        const auto& between = insts[static_cast<size_t> (j)];

                        if (between.result == carried)
                        {
                            valid = false;
                            return;
                        }

                        if (j < static_cast<int> (move))
                        {
                            for (int readOperand = 0; readOperand < 3; ++readOperand)
                            {
                                if (! isValueIdOperand (between.op, readOperand))
                                    continue;

                                const int readValue = readOperand == 0 ? between.a
                                                     : (readOperand == 1 ? between.b : between.c);

                                if (readValue != carried)
                                    continue;

                                if (isMoveOpcode (between.op) && between.result != carried && between.result != produced)
                                {
                                    if (std::find (earlyCopies.begin(), earlyCopies.end(), j) == earlyCopies.end())
                                        earlyCopies.push_back (j);

                                    continue;
                                }

                                valid = false;
                                return;
                            }
                        }
                    }
                });

                if (! valid)
                    continue;

                auto moveIndex = move;

                if (! earlyCopies.empty())
                {
                    const int saved = static_cast<int> (fn.valueTypes.size());
                    fn.valueTypes.push_back (fn.valueTypes[static_cast<size_t> (carried)]);

                    if (! fn.valueLanes.empty())
                        fn.valueLanes.push_back (fn.laneCountOf (carried));

                    for (const auto copy : earlyCopies)
                        insts[static_cast<size_t> (copy)].a = saved;

                    YdspIrInst save;
                    save.op = moveOpcodeFor (fn.valueTypes[static_cast<size_t> (carried)]);
                    save.result = saved;
                    save.a = carried;
                    insts.insert (insts.begin() + producer, save);

                    ++producer;
                    ++moveIndex;
                }

                insts[static_cast<size_t> (producer)].result = carried;

                for (auto& inst : insts)
                {
                    for (int operand = 0; operand < 3; ++operand)
                    {
                        if (! isValueIdOperand (inst.op, operand))
                            continue;

                        if (operand == 0)
                        {
                            if (inst.a == produced)
                                inst.a = carried;
                        }
                        else if (operand == 1)
                        {
                            if (inst.b == produced)
                                inst.b = carried;
                        }
                        else if (inst.c == produced)
                        {
                            inst.c = carried;
                        }
                    }
                }

                insts.erase (insts.begin() + static_cast<std::ptrdiff_t> (moveIndex));
                applied = true;
            }
        }
    }
}

} // namespace yup
