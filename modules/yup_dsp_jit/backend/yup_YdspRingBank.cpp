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

// A straight-line sample loop can defer wrapping these indices until the first ring boundary.
std::map<int, int> findRingBank (const YdspIrFunction& fn, const std::vector<YdspValueType>& valueTypes, const YdspValueUseCounts& counts)
{
    using Op = YdspIrOp;
    if (! fn.isSampleMode || fn.isInit || fn.isEventHandler || fn.int32Scalars < 4 || valueTypes.size() != counts.definitions.size()
        || fn.loops.size() != 1 || fn.blocks.size() != 4)
        return {};

    const auto& loop = fn.loops.front();
    const auto& entry = fn.blocks[0];
    const auto& head = fn.blocks[1];
    const auto& body = fn.blocks[2];
    const int frame = loop.induction;
    if (loop.unrolled || loop.headerBlock != 1 || loop.exitBlock != 3 || loop.bound.kind != YdspLoopBoundKind::blockSize
        || entry.term != YdspIrTerm::fallthrough || fn.blocks[3].term != YdspIrTerm::fallthrough
        || head.term != YdspIrTerm::branchIf || head.termTarget != 2 || head.termTarget2 != 3
        || head.insts.size() != 1 || head.insts.front().op != Op::ltI || head.insts.front().a != frame
        || head.termCond != head.insts.front().result || body.term != YdspIrTerm::branch || body.termTarget != 1)
        return {};

    const auto fromEntry = [&] (int id, Op opcode, int literal = 0)
    {
        return counts.definedOnce (id) && std::any_of (entry.insts.begin(), entry.insts.end(), [=] (const auto& op)
        { return op.result == id && op.op == opcode && (opcode != Op::constI || op.ivalue == literal); });
    };
    const auto scalarIndex = [&] (int id)
    {
        return static_cast<size_t> (id) < valueTypes.size() && valueTypes[id] == YdspValueType::int32Type
            && fn.laneCountOf (id) <= 1 && counts.definitions[id] == 2;
    };
    const auto setsFrame = [frame] (const auto& op) { return op.result == frame; };
    const auto start = std::find_if (entry.insts.begin(), entry.insts.end(), setsFrame);
    const auto step = std::find_if (body.insts.begin(), body.insts.end(), setsFrame);
    if (! scalarIndex (frame) || ! fromEntry (head.insts.front().b, Op::loadBlockSize)
        || start == entry.insts.end() || start->op != Op::movI || ! fromEntry (start->a, Op::constI, 0)
        || step == body.insts.end() || step->op != Op::addI || step->a != frame || ! fromEntry (step->b, Op::constI, 1))
        return {};

    // A direct array index is already proven in range, but may start past the wrap point.
    // A read after the step would see the unwrapped position on the last sample of a span.
    std::vector<bool> indexed (valueTypes.size());
    std::vector<const YdspIrInst*> lastUse (valueTypes.size());
    forEachValueUse (fn, [&] (int block, int index, int operand, int value)
    {
        if (block != 2 || static_cast<size_t> (value) >= valueTypes.size())
            return;

        const auto& op = body.insts[index];
        lastUse[value] = &op;
        if (operand == 0 && (op.op == Op::loadStateArrayF || op.op == Op::loadStateArrayI))
            indexed[value] = true;
    });

    std::map<int, int> ringLengths;
    for (const auto& load : entry.insts)
    {
        const int id = load.result;
        if (load.op != Op::loadStateI || ! scalarIndex (id) || ! indexed[id])
            continue;

        const auto& advance = *lastUse[id];
        if (advance.op == Op::advanceWrapI && advance.result == id && advance.a == id
            && advance.ivalue >= 64 && advance.ivalue <= std::numeric_limits<int32>::max())
            ringLengths.emplace (id, static_cast<int> (advance.ivalue));
    }

    if (ringLengths.size() < 4)
        ringLengths.clear();

    return ringLengths;
}

} // namespace

} // namespace yup
