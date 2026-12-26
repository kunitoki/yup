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

//==============================================================================

void YdspOptimizer::splitAllpassCascade (YdspIrFunction& fn)
{
    constexpr size_t ringsPerLoop = 8;
    const auto count = fn.stateArrays.size();
    if (! fn.isSampleMode || fn.isInit || fn.isEventHandler || fn.vectorized
        || count < 2 * ringsPerLoop || count != static_cast<size_t> (fn.int32Scalars)
        || fn.numInputs != 1 || fn.numOutputs != 1 || fn.outputTypes.empty() || fn.blocks.size() != 4 || fn.loops.size() != 1)
        return;

    const auto loop = fn.loops.front();
    const auto& entry = fn.blocks[0].insts;
    const auto& header = fn.blocks[1];
    const auto& body = fn.blocks[2].insts;
    const auto& exit = fn.blocks[3].insts;
    const size_t stride = contractionEnabled ? 5 : 7;
    if (loop.unrolled || loop.headerBlock != 1 || loop.exitBlock != 3 || loop.bound.kind != YdspLoopBoundKind::blockSize
        || fn.blocks[0].term != YdspIrTerm::fallthrough || fn.blocks[3].term != YdspIrTerm::fallthrough
        || header.insts.size() != 1 || header.insts.front().op != YdspIrOp::ltI || header.insts.front().a != loop.induction
        || header.term != YdspIrTerm::branchIf || header.termTarget != 2 || header.termTarget2 != 3
        || fn.blocks[2].term != YdspIrTerm::branch || fn.blocks[2].termTarget != 1
        || entry.size() <= count || entry.back().op != YdspIrOp::movI || entry.back().result != loop.induction
        || exit.size() != count || body.size() != stride * count + 3 || body.front().op != YdspIrOp::loadInput
        || body.front().a != loop.induction || fn.valueTypes[body.front().result] != YdspValueType::float32Type
        || body.back().op != YdspIrOp::addI || body.back().a != loop.induction || body.back().result != loop.induction)
        return;

    const auto firstLoad = entry.size() - count - 1;
    const YdspValueUseCounts uses (fn);
    std::unordered_set<int> invariants;
    for (size_t i = 0; i < firstLoad; ++i)
        if (uses.definedOnce (entry[i].result))
            invariants.insert (entry[i].result);
    int signal = body.front().result;
    for (size_t i = 0; i < count; ++i)
    {
        const auto& array = fn.stateArrays[i];
        const auto& load = entry[firstLoad + i];
        const auto start = stride * i;
        const auto& read = body[start + 1];
        const auto& update = body[start + (contractionEnabled ? 2 : 3)];
        const auto& write = body[start + (contractionEnabled ? 3 : 4)];
        const auto& advance = body[start + (contractionEnabled ? 4 : 5)];
        const auto& mix = body[start + stride];
        const int index = load.result;

        // Only the signal may cross a boundary. Each private cursor is read
        // by its own load, store, advance and final write-back.
        if (! invariants.contains (body[start + 2].a)
            || array.type != YdspValueType::float32Type || load.op != YdspIrOp::loadStateI || load.a != static_cast<int> (i)
            || exit[i].op != YdspIrOp::storeStateI || exit[i].a != index || exit[i].memIndex != load.a || uses.useCount (index) != 4
            || read.op != YdspIrOp::loadStateArrayF || read.a != index || read.memIndex != array.base
            || write.op != YdspIrOp::storeStateArrayF || write.a != index || write.memIndex != array.base || write.b != update.result
            || advance.op != YdspIrOp::advanceWrapI || advance.a != index || advance.result != index || advance.ivalue != array.length
            || ! uses.definedOnce (read.result) || ! uses.definedOnce (update.result) || ! uses.definedOnce (mix.result)
            || uses.useCount (read.result) != 2 || uses.useCount (update.result) != 2 || uses.useCount (signal) != 1)
            return;

        if (contractionEnabled)
        {
            if (update.op != YdspIrOp::fmsubF || update.b != read.result || update.c != signal
                || mix.op != YdspIrOp::fmaF || mix.a != update.a || mix.b != update.result || mix.c != read.result)
                return;
        }
        else
        {
            const auto& feedback = body[start + 2];
            const auto& feedforward = body[start + 6];
            if (feedback.op != YdspIrOp::mulF || feedback.b != read.result
                || update.op != YdspIrOp::subF || update.a != signal || update.b != feedback.result
                || feedforward.op != YdspIrOp::mulF || feedforward.a != feedback.a || feedforward.b != update.result
                || mix.op != YdspIrOp::addF || mix.a != read.result || mix.b != feedforward.result
                || ! uses.definedOnce (feedback.result) || uses.useCount (feedback.result) != 1
                || ! uses.definedOnce (feedforward.result) || uses.useCount (feedforward.result) != 1)
                return;
        }

        signal = mix.result;
    }

    const auto& output = body[body.size() - 2];
    if (output.op != YdspIrOp::storeOutput || output.a != loop.induction || output.b != signal
        || uses.useCount (signal) != 1 || fn.outputTypes.front() != YdspValueType::float32Type)
        return;

    const auto newId = [&] (YdspValueType type)
    {
        fn.valueTypes.push_back (type);
        if (! fn.valueLanes.empty())
            fn.valueLanes.push_back (1);
        return static_cast<int> (fn.valueTypes.size() - 1);
    };

    std::vector<YdspIrBlock> blocks (1);
    blocks.front().insts.assign (entry.begin(), entry.begin() + firstLoad);
    // A forward-shifted output feeds later input samples. Run all stages for
    // one frame at a time in that case, without cloning the cascade.
    using Op = YdspIrOp;
    using Type = YdspValueType;
    const auto frames = header.insts.front().b;
    const auto emit = [&] (Op op, Type type, int a = -1, int b = -1, int slot = -1, int literal = 0)
    {
        const int result = newId (type);
        blocks.front().insts.push_back ({ op, result, a, b, -1, slot, 0.0, literal });
        return result;
    };
    const auto inputAddress = emit (Op::loadInputAddress, Type::int64Type, -1, -1, 0);
    const auto outputAddress = emit (Op::loadOutputAddress, Type::int64Type, -1, -1, 0);
    const auto distance = emit (Op::subI, Type::int64Type, outputAddress, inputAddress);
    const auto wideFrames = emit (Op::extI, Type::int64Type, frames);
    const auto four = emit (Op::constI, Type::int64Type, -1, -1, -1, 4);
    const auto bytes = emit (Op::mulI, Type::int64Type, wideFrames, four);
    const auto within = emit (Op::ltUI, Type::boolType, distance, bytes);
    const auto shifted = emit (Op::neI, Type::boolType, inputAddress, outputAddress);
    const auto overlap = emit (Op::andB, Type::boolType, within, shifted);
    const auto pos = emit (Op::movI, Type::int32Type, entry.back().a);
    const auto next = newId (Type::int32Type);
    const auto limit = newId (Type::int32Type);
    fn.loops.front().induction = pos;
    blocks.emplace_back (header).insts.front().a = pos;
    auto& span = blocks.emplace_back();
    span.insts.push_back ({ Op::addI, next, pos, body.back().b });
    span.insts.push_back ({ Op::selectB, limit, overlap, next, frames });
    for (size_t start = 0; start < count; start += ringsPerLoop)
    {
        const auto end = std::min (count, start + ringsPerLoop);
        auto stage = loop;
        stage.id = static_cast<int> (fn.loops.size());
        stage.headerBlock = static_cast<int> (blocks.size());
        stage.exitBlock = stage.headerBlock + 2;
        stage.induction = newId (YdspValueType::int32Type);
        fn.loops.push_back (stage);

        auto& pre = blocks.back();
        pre.insts.insert (pre.insts.end(), entry.begin() + firstLoad + start, entry.begin() + firstLoad + end);
        pre.insts.push_back ({ YdspIrOp::movI, stage.induction, pos });
        pre.term = YdspIrTerm::branch;
        pre.termTarget = stage.headerBlock;

        auto& head = blocks.emplace_back (header);
        head.termTarget = stage.headerBlock + 1;
        head.termTarget2 = stage.exitBlock;
        head.termCond = newId (YdspValueType::boolType);
        head.insts.front().result = head.termCond;
        head.insts.front().a = stage.induction;
        head.insts.front().b = limit;

        auto& hot = blocks.emplace_back();
        hot.term = YdspIrTerm::branch;
        hot.termTarget = stage.headerBlock;
        hot.insts.push_back ({ start == 0 ? YdspIrOp::loadInput : YdspIrOp::loadOutput, newId (YdspValueType::float32Type), stage.induction, -1, -1, 0 });
        hot.insts.insert (hot.insts.end(), body.begin() + stride * start + 1, body.begin() + stride * end + 1);
        if (contractionEnabled)
            hot.insts[2].c = hot.insts.front().result;
        else
            hot.insts[3].a = hot.insts.front().result;
        hot.insts.push_back ({ YdspIrOp::storeOutput, -1, stage.induction, hot.insts.back().result, -1, 0 });
        hot.insts.push_back ({ YdspIrOp::addI, stage.induction, stage.induction, body.back().b });
        blocks.emplace_back().insts.assign (exit.begin() + start, exit.begin() + end);
    }

    blocks.back().insts.push_back ({ Op::movI, pos, limit });
    blocks.back().term = YdspIrTerm::branch;
    blocks.back().termTarget = loop.headerBlock;
    fn.loops.front().exitBlock = static_cast<int> (blocks.size());
    blocks[loop.headerBlock].termTarget2 = fn.loops.front().exitBlock;
    blocks.emplace_back();
    fn.blocks = std::move (blocks);
}

//==============================================================================

bool YdspOptimizer::widenDelayedMix (YdspIrFunction& fn)
{
    using Op = YdspIrOp;
    const auto n = fn.stateArrays.size();
    if (! fn.isSampleMode || fn.isEventHandler || fn.isInit || fn.vectorized || n < 4 || fn.blocks.size() != 4 || fn.loops.size() != 1
        || fn.int32Scalars != 1 || fn.float32Scalars != static_cast<int> (n))
        return false;

    auto loop = fn.loops.front();
    auto& entry = fn.blocks[0];
    auto header = fn.blocks[1];
    const auto& ops = fn.blocks[2].insts;
    if (loop.unrolled || loop.headerBlock != 1 || loop.exitBlock != 3 || loop.bound.kind != YdspLoopBoundKind::blockSize
        || entry.term != YdspIrTerm::fallthrough || header.term != YdspIrTerm::branchIf || header.termTarget != 2 || header.termTarget2 != 3
        || fn.blocks[2].term != YdspIrTerm::branch || fn.blocks[2].termTarget != 1 || fn.blocks[3].term != YdspIrTerm::fallthrough
        || header.insts.size() != 1 || header.insts.front().op != Op::ltI || header.insts.front().a != loop.induction
        || ops.size() < n + 6 || entry.insts.size() < n + 2)
        return false;

    const int length = fn.stateArrays.front().length;
    if (length < 8 || ! std::has_single_bit (static_cast<uint32> (length)))
        return false;
    const auto& cursor = entry.insts[entry.insts.size() - 2];
    const int w = cursor.result;
    const auto tail = ops.size() - n - 6;
    const auto& inc = ops[tail];
    const auto& cmp = ops[tail + 1];
    const auto& wrap = ops[tail + 2];
    const auto& step = ops[tail + 3];
    const auto literal = [&] (int id, int value)
    {
        return std::any_of (entry.insts.begin(), entry.insts.end(), [=] (const auto& op)
        { return op.op == Op::constI && op.result == id && op.ivalue == value; });
    };
    if (entry.insts.back().op != Op::movI || entry.insts.back().result != loop.induction || ! literal (entry.insts.back().a, 0)
        || cursor.op != Op::loadStateI || inc.op != Op::addI || inc.a != w || ! literal (inc.b, 1)
        || cmp.op != Op::geI || cmp.a != inc.result || ! literal (cmp.b, length)
        || wrap.op != Op::selectB || wrap.a != cmp.result || ! literal (wrap.b, 0) || wrap.c != inc.result
        || step.op != Op::addI || step.a != loop.induction || step.b != inc.b
        || ops[ops.size() - 2].op != Op::movI || ops[ops.size() - 2].result != w || ops[ops.size() - 2].a != wrap.result
        || ops.back().op != Op::movI || ops.back().result != loop.induction || ops.back().a != step.result)
        return false;

    struct Line
    {
        int delay, current, previous, base;
    };
    std::vector<Line> lines;
    std::vector<bool> available (fn.valueTypes.size());
    std::vector<bool> invariant (fn.valueTypes.size());
    const YdspValueUseCounts uses (fn);
    for (const auto& op : entry.insts)
        if (op.result >= 0)
        {
            invariant[op.result] = uses.definedOnce (op.result);
            available[op.result] = fn.valueTypes[op.result] == YdspValueType::float32Type;
        }
    for (const auto& op : fn.blocks[3].insts)
        if ((op.op != Op::storeStateI && op.op != Op::storeStateF) || (op.a != w && ! available[op.a]))
            return false;
    bool output = false;
    for (size_t i = 0; i < tail; ++i)
    {
        const auto& op = ops[i];
        if (op.op == Op::storeStateArrayF)
        {
            const size_t k = lines.size();
            if (k >= n || i + 3 >= tail || op.a != w || ! available[op.b])
                return false;
            const auto& array = fn.stateArrays[k];
            const auto& sub = ops[++i];
            const auto& mask = ops[++i];
            const auto& read = ops[++i];
            const auto& save = ops[tail + 4 + k];
            const auto& initial = entry.insts[entry.insts.size() - n - 2 + k];
            if (array.length != length || array.type != YdspValueType::float32Type || op.memIndex != array.base
                || sub.op != Op::subI || sub.a != w || ! invariant[sub.b] || mask.op != Op::andI || mask.a != sub.result || ! literal (mask.b, length - 1)
                || read.op != Op::loadStateArrayF || read.memIndex != array.base || read.a != mask.result
                || initial.op != Op::loadStateF || save.op != Op::movF || save.a != read.result || save.result != initial.result)
                return false;
            lines.push_back ({ sub.b, read.result, save.result, array.base });
            available[read.result] = true;
            continue;
        }
        if (op.op == Op::storeOutput && op.a == loop.induction && available[op.b])
        {
            output = true;
            continue;
        }
        if (op.op == Op::loadInput && ! output && op.a == loop.induction && fn.valueTypes[op.result] == YdspValueType::float32Type)
            available[op.result] = true;
        else if ((op.op == Op::addF || op.op == Op::mulF) && available[op.a] && available[op.b])
            available[op.result] = true;
        else
            return false;
    }
    if (lines.size() != n || ! output)
        return false;

    fn.valueLanes.resize (fn.valueTypes.size(), 1);
    const auto id = [&] (YdspValueType type, int lanes = 1)
    {
        fn.valueTypes.push_back (type);
        fn.valueLanes.push_back (lanes);
        return static_cast<int> (fn.valueTypes.size() - 1);
    };
    constexpr auto integer = YdspValueType::int32Type;
    constexpr auto real = YdspValueType::float32Type;
    constexpr auto boolean = YdspValueType::boolType;
    const auto emit = [&] (YdspIrBlock& block, Op op, int a, int b, YdspValueType type = YdspValueType::int32Type, int lanes = 1, int base = -1)
    {
        const int result = id (type, lanes);
        block.insts.push_back ({ op, result, a, b, -1, base });
        return result;
    };
    // The scalar loop handles tails, wraps and short feedback. A parameter
    // change can also invalidate the previous tap, even on disjoint windows.
    const int frames = header.insts.front().b;
    const int four = id (integer);
    entry.insts.push_back ({ Op::constI, four, -1, -1, -1, -1, 0.0, 4 });
    const int three = emit (entry, Op::subI, four, inc.b);
    const int last = emit (entry, Op::subI, cmp.b, frames);
    int valid = emit (entry, Op::eqI, emit (entry, Op::andI, frames, three), wrap.b, boolean);
    const auto require = [&] (Op op, int a, int b)
    {
        valid = emit (entry, Op::andB, valid, emit (entry, op, a, b, boolean), boolean);
    };
    require (Op::geI, frames, four);
    require (Op::geI, w, wrap.b);
    require (Op::ltI, w, last);
    const int mask = emit (entry, Op::subI, cmp.b, inc.b);
    YdspIrBlock setup, hot, finish;
    const int index = emit (setup, Op::movI, wrap.b, -1);
    const int write = emit (hot, Op::addI, w, index);
    std::vector<int> mapped (available.size(), -1);
    std::map<int, std::pair<int, int>> taps;
    for (const auto& line : lines)
    {
        require (Op::geI, line.delay, frames);
        require (Op::ltI, line.delay, last);
        const int start = emit (entry, Op::andI, emit (entry, Op::subI, w, line.delay), mask);
        require (Op::gtI, start, wrap.b);
        require (Op::leI, start, last);
        const int prev = emit (entry, Op::andI, emit (entry, Op::subI, start, inc.b), mask);
        const int saved = emit (entry, Op::loadStateArrayF, prev, -1, real, 1, line.base);
        require (Op::eqI, emit (entry, Op::bitcastFtoI, saved, -1), emit (entry, Op::bitcastFtoI, line.previous, -1));
        taps.emplace (line.previous, std::make_pair (prev, line.base));
        taps.emplace (line.current, std::make_pair (start, line.base));
        const int finalTap = emit (finish, Op::addI, prev, frames);
        finish.insts.push_back ({ Op::loadStateArrayF, line.previous, finalTap, -1, -1, line.base });
    }
    const auto wide = [&] (int v)
    {
        if (mapped[v] < 0)
        {
            if (const auto tap = taps.find (v); tap != taps.end())
                mapped[v] = emit (hot, Op::loadStateArrayF, emit (hot, Op::addI, tap->second.first, index), -1, real, 4, tap->second.second);
            else
                mapped[v] = emit (setup, Op::vsplat, v, -1, real, 4);
        }
        return mapped[v];
    };
    for (size_t i = 0; i < tail; ++i)
    {
        const auto& op = ops[i];
        if (op.op == Op::loadInput)
            mapped[op.result] = emit (hot, op.op, index, -1, real, 4, op.memIndex);
        else if (op.op == Op::storeStateArrayF || op.op == Op::storeOutput)
        {
            hot.insts.push_back ({ op.op, -1, op.op == Op::storeOutput ? index : write, wide (op.b), -1, op.memIndex });
            if (op.op == Op::storeStateArrayF)
                i += 3;
        }
        else
        {
            const bool swap = fn.fastMath && op.op == Op::mulF && invariant[op.a];
            mapped[op.result] = emit (hot, op.op, wide (swap ? op.b : op.a), wide (swap ? op.a : op.b), real, 4);
        }
    }
    // A forward-shifted store can change a later lane of a stream already
    // read or written in this vector. Backward and in-place stores are safe.
    constexpr auto addressType = YdspValueType::int64Type;
    const int lastByte = id (addressType);
    entry.insts.push_back ({ Op::constI, lastByte, -1, -1, -1, -1, 0.0, 4 * sizeof (float) - 1 });
    std::vector<int> addresses;
    for (auto& op : hot.insts)
    {
        if (op.op == Op::addI)
            op.overflowFreeIntegerArithmetic = true;

        if (op.op != Op::loadInput && op.op != Op::storeOutput)
            continue;

        const auto address = emit (entry, op.op == Op::loadInput ? Op::loadInputAddress : Op::loadOutputAddress, -1, -1, addressType, 1, op.memIndex);
        if (op.op == Op::storeOutput)
            for (const auto earlier : addresses)
            {
                const int distance = emit (entry, Op::subI, address, earlier, addressType);
                const int outsideVector = emit (entry, Op::ltUI, lastByte, distance, boolean);
                const int inPlace = emit (entry, Op::eqI, address, earlier, boolean);
                require (Op::orB, outsideVector, inPlace);
            }
        addresses.push_back (address);
    }
    hot.insts.push_back ({ Op::addI, index, index, four });
    hot.term = YdspIrTerm::branch;

    // Share a row only when its arithmetic tree and all varying leaves
    // match. Check the remaining (block-rate) coefficients bit for bit.
    std::map<int, int> coefficients;
    for (const auto& op : setup.insts)
        if (op.op == Op::vsplat)
            coefficients.emplace (op.result, op.a);
    std::map<int, const YdspIrInst*> definitions;
    std::set<std::pair<int, int>> checks;
    int comparisons = 0;
    const auto matches = [&] (auto& self, int a, int b, int depth) -> bool
    {
        if (++comparisons > 512)
            return false;
        if (a == b)
            return true;
        if (coefficients.count (a) && coefficients.count (b))
        {
            checks.emplace (coefficients.at (a), coefficients.at (b));
            return true;
        }
        if (depth == 0 || ! definitions.count (a) || ! definitions.count (b))
            return false;
        const auto& x = *definitions.at (a);
        const auto& y = *definitions.at (b);
        return x.op == y.op && self (self, x.a, y.a, depth - 1) && self (self, x.b, y.b, depth - 1);
    };
    int firstRow = -1, firstOutput = -1;
    bool shared = true;
    for (const auto& op : hot.insts)
    {
        if (op.op == Op::addF || op.op == Op::mulF)
            definitions.emplace (op.result, &op);
        if (op.op != Op::storeStateArrayF && op.op != Op::storeOutput)
            continue;
        auto& first = op.op == Op::storeOutput ? firstOutput : firstRow;
        if (first < 0)
            first = op.b;
        else if (! matches (matches, first, op.b, 16))
        {
            shared = false;
            break;
        }
    }
    shared = shared && checks.size() >= n && checks.size() <= 128;
    YdspIrBlock guard, commonSetup, commonHeader, commonHot;
    int commonIndex = -1;
    if (shared)
    {
        int equal = -1;
        for (const auto& [a, b] : checks)
        {
            const int same = emit (guard, Op::eqI, emit (guard, Op::bitcastFtoI, a, -1), emit (guard, Op::bitcastFtoI, b, -1), boolean);
            equal = equal < 0 ? same : emit (guard, Op::andB, equal, same, boolean);
        }
        guard.term = YdspIrTerm::branchIf;
        guard.termCond = equal;
        guard.termTarget = 9;
        guard.termTarget2 = 5;
        std::map<int, int> renamed;
        const auto rename = [&] (int v) { return renamed.count (v) ? renamed.at (v) : v; };
        const auto clone = [&] (const YdspIrBlock& src, YdspIrBlock& dst)
        {
            for (auto op : src.insts)
            {
                if (op.op == Op::storeStateArrayF)
                    op.b = firstRow;
                if (op.op == Op::storeOutput)
                    op.b = firstOutput;
                op.a = rename (op.a);
                op.b = rename (op.b);
                if (op.result >= 0)
                {
                    if (! renamed.count (op.result))
                        renamed[op.result] = id (fn.valueTypes[op.result], fn.laneCountOf (op.result));
                    op.result = renamed.at (op.result);
                }
                dst.insts.push_back (op);
            }
        };
        clone (setup, commonSetup);
        clone (hot, commonHot);
        commonIndex = rename (index);
        commonHeader.term = YdspIrTerm::branchIf;
        commonHeader.termCond = emit (commonHeader, Op::ltI, commonIndex, frames, boolean);
        commonHeader.termTarget = 11;
        commonHeader.termTarget2 = 12;
        commonHot.term = YdspIrTerm::branch;
        commonHot.termTarget = 10;
    }
    finish.insts.push_back ({ Op::addI, w, w, frames });
    entry.term = YdspIrTerm::branchIf;
    entry.termCond = valid;
    entry.termTarget = 4;
    entry.termTarget2 = 1;
    header.termCond = id (boolean);
    header.insts.front().result = header.termCond;
    header.insts.front().a = index;
    const int vectorHeader = shared ? 6 : 5;
    hot.termTarget = vectorHeader;
    header.termTarget = vectorHeader + 1;
    header.termTarget2 = vectorHeader + 2;
    auto exit = std::move (fn.blocks[3]);
    fn.blocks[3] = {};
    fn.blocks[3].term = YdspIrTerm::branch;
    fn.blocks[3].termTarget = shared ? 13 : 8;
    if (shared)
        fn.blocks.push_back (std::move (guard));
    fn.blocks.push_back (std::move (setup));
    fn.blocks.push_back (std::move (header));
    fn.blocks.push_back (std::move (hot));
    if (shared)
    {
        auto& done = fn.blocks.emplace_back();
        done.term = YdspIrTerm::branch;
        done.termTarget = 12;
        fn.blocks.push_back (std::move (commonSetup));
        fn.blocks.push_back (std::move (commonHeader));
        fn.blocks.push_back (std::move (commonHot));
    }
    fn.blocks.push_back (std::move (finish));
    fn.blocks.push_back (std::move (exit));
    loop.id = 1;
    loop.induction = index;
    loop.headerBlock = vectorHeader;
    loop.exitBlock = vectorHeader + 2;
    fn.loops.push_back (loop);
    if (shared)
    {
        loop.id = 2;
        loop.induction = commonIndex;
        loop.headerBlock = 10;
        loop.exitBlock = 12;
        fn.loops.push_back (loop);
        deadCodeElimination (fn);
    }
    fn.vectorized = true;
    fn.vectorWidth = 4;
    return true;
}

} // namespace yup
