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

void YdspOptimizer::rematerializePostCallLeaves (YdspIrFunction& fn)
{
    std::unordered_set<int> storedParamSlots;

    // A parameter the function stores to no longer holds the value it had when it was read.
    const auto isLeafDef = [&storedParamSlots] (const YdspIrInst& def)
    {
        return def.op == YdspIrOp::constF || def.op == YdspIrOp::constI
            || (def.op == YdspIrOp::loadParam && storedParamSlots.count (def.a) == 0);
    };

    std::vector<std::pair<int, int>> defs (fn.valueTypes.size(), { -1, -1 });
    std::vector<char> multiDef (fn.valueTypes.size(), 0);

    for (size_t b = 0; b < fn.blocks.size(); ++b)
    {
        for (size_t i = 0; i < fn.blocks[b].insts.size(); ++i)
        {
            if (fn.blocks[b].insts[i].op == YdspIrOp::storeParam)
                storedParamSlots.insert (fn.blocks[b].insts[i].memIndex);

            const auto result = fn.blocks[b].insts[i].result;

            if (result < 0 || static_cast<size_t> (result) >= defs.size())
                continue;

            if (defs[static_cast<size_t> (result)].first >= 0)
                multiDef[static_cast<size_t> (result)] = 1;
            else
                defs[static_cast<size_t> (result)] = { static_cast<int> (b), static_cast<int> (i) };
        }
    }

    for (const auto& loop : fn.loops)
    {
        if (loop.unrolled)
            continue;

        if (loop.headerBlock < 0 || loop.exitBlock <= loop.headerBlock + 1
            || loop.exitBlock >= static_cast<int> (fn.blocks.size()))
            continue;

        struct FlatInst
        {
            int block;
            int index;
        };

        std::vector<FlatInst> flatInsts;
        bool linear = true;

        for (int b = loop.headerBlock + 1; b < loop.exitBlock && linear; ++b)
        {
            const auto& block = fn.blocks[static_cast<size_t> (b)];

            for (size_t i = 0; i < block.insts.size(); ++i)
                flatInsts.push_back ({ b, static_cast<int> (i) });

            if (b == loop.exitBlock - 1)
                linear = block.term == YdspIrTerm::branch && block.termTarget == loop.headerBlock;
            else
                linear = block.term == YdspIrTerm::fallthrough
                      || (block.term == YdspIrTerm::branch && block.termTarget == b + 1);
        }

        if (! linear || flatInsts.empty())
            continue;

        std::vector<int> calls;
        for (size_t i = 0; i < flatInsts.size(); ++i)
            if (isCallBoundary (fn.blocks[static_cast<size_t> (flatInsts[i].block)].insts[static_cast<size_t> (flatInsts[i].index)].op))
                calls.push_back (static_cast<int> (i));

        // Work backwards so inserted clones do not shift earlier regions.
        for (size_t region = calls.size(); region-- > 0;)
        {
            const int lastCall = calls[region];
            const int regionEnd = region + 1 < calls.size() ? calls[region + 1] + 1
                                                           : static_cast<int> (flatInsts.size());

            struct RematCandidate
            {
                int value;
                YdspIrInst clone;
                YdspIrInst constant;
                bool hasConstant = false;
            };

            std::vector<RematCandidate> candidates;

            for (size_t i = static_cast<size_t> (lastCall) + 1; i < static_cast<size_t> (regionEnd); ++i)
            {
                const auto& use = fn.blocks[static_cast<size_t> (flatInsts[i].block)].insts[static_cast<size_t> (flatInsts[i].index)];

                const auto consider = [&] (int operand, int value)
                {
                    if (! isValueIdOperand (use.op, operand) || value < 0 || static_cast<size_t> (value) >= defs.size())
                        return;

                    if (multiDef[static_cast<size_t> (value)])
                        return;

                    const auto defBlock = defs[static_cast<size_t> (value)].first;
                    const auto defIndex = defs[static_cast<size_t> (value)].second;

                    if (defBlock < 0 || (defBlock > loop.headerBlock && defBlock < loop.exitBlock))
                        return;

                    const auto& def = fn.blocks[static_cast<size_t> (defBlock)].insts[static_cast<size_t> (defIndex)];

                    YdspIrInst constant;
                    bool rematerializeDifference = false;
                    if (defBlock == 0 && def.op == YdspIrOp::subF && region + 1 == calls.size()
                        && def.a >= 0 && def.b >= 0 && ! multiDef[static_cast<size_t> (def.a)] && ! multiDef[static_cast<size_t> (def.b)]
                        && defs[static_cast<size_t> (def.a)].first == 0 && defs[static_cast<size_t> (def.b)].first == 0)
                    {
                        constant = fn.blocks[0].insts[static_cast<size_t> (defs[static_cast<size_t> (def.a)].second)];
                        const auto& parameter = fn.blocks[0].insts[static_cast<size_t> (defs[static_cast<size_t> (def.b)].second)];
                        if (constant.op == YdspIrOp::constF && parameter.op == YdspIrOp::loadParam)
                        {
                            // Reuse a parameter already needed after the call;
                            // only the derived coefficient leaves the live set.
                            for (int f = lastCall + 1; f < regionEnd; ++f)
                            {
                                const auto& position = flatInsts[static_cast<size_t> (f)];
                                const auto& consumer = fn.blocks[static_cast<size_t> (position.block)].insts[static_cast<size_t> (position.index)];
                                rematerializeDifference |= (isValueIdOperand (consumer.op, 0) && consumer.a == def.b)
                                                        || (isValueIdOperand (consumer.op, 1) && consumer.b == def.b)
                                                        || (isValueIdOperand (consumer.op, 2) && consumer.c == def.b);
                            }
                        }
                    }

                    const bool broadcast = def.op == YdspIrOp::vsplat && def.a >= 0 && static_cast<size_t> (def.a) < defs.size() && ! multiDef[def.a]
                                        && defs[def.a].first >= 0 && defs[def.a].first < loop.headerBlock;
                    if ((! isLeafDef (def) && ! rematerializeDifference && ! broadcast)
                        || (def.op == YdspIrOp::loadParam && region + 1 < calls.size()))
                        return;

                    for (const auto& candidate : candidates)
                        if (candidate.value == value)
                            return;

                    bool valid = true;

                    forEachValueUse (fn, [&] (int useBlock, int useInst, int operand, int useValue)
                    {
                        (void) operand;

                        if (! valid || useValue != value)
                            return;

                        int position = -1;

                        for (size_t f = 0; f < flatInsts.size(); ++f)
                            if (flatInsts[f].block == useBlock && flatInsts[f].index == useInst)
                            {
                                position = static_cast<int> (f);
                                break;
                            }

                        if (position <= lastCall || position >= regionEnd)
                            valid = false;
                    });

                    if (! valid)
                        return;

                    auto clone = def;
                    clone.result = -1; // fresh id assigned below
                    candidates.push_back ({ value, clone, constant, rematerializeDifference });
                };

                consider (0, use.a);
                consider (1, use.b);
                consider (2, use.c);
            }

            if (candidates.empty())
                continue;

            auto& callBlockInsts = fn.blocks[static_cast<size_t> (flatInsts[static_cast<size_t> (lastCall)].block)].insts;
            const auto callInstIndex = flatInsts[static_cast<size_t> (lastCall)].index;

            std::vector<YdspIrInst> clones;
            clones.reserve (candidates.size());

            for (auto& candidate : candidates)
            {
                const auto type = fn.valueTypes[static_cast<size_t> (candidate.value)];
                const auto lanes = fn.laneCountOf (candidate.value);

                if (candidate.hasConstant)
                {
                    const int constantId = static_cast<int> (fn.valueTypes.size());
                    fn.valueLanes.resize (fn.valueTypes.size(), 1);
                    fn.valueTypes.push_back (type);
                    fn.valueLanes.push_back (lanes);
                    candidate.constant.result = constantId;
                    clones.push_back (candidate.constant);
                    candidate.clone.a = constantId;
                }

                const auto newId = static_cast<int> (fn.valueTypes.size());
                fn.valueTypes.push_back (type);

                if (fn.valueLanes.size() < fn.valueTypes.size())
                    fn.valueLanes.resize (fn.valueTypes.size(), 1);

                fn.valueLanes[static_cast<size_t> (newId)] = lanes;
                candidate.clone.result = newId;
                clones.push_back (candidate.clone);
            }

            const auto remap = [&candidates] (int value)
            {
                for (const auto& candidate : candidates)
                    if (candidate.value == value)
                        return candidate.clone.result;

                return value;
            };

            for (int b = loop.headerBlock + 1; b < loop.exitBlock; ++b)
            {
                auto& blockInsts = fn.blocks[static_cast<size_t> (b)].insts;

                for (auto& inst : blockInsts)
                {
                    if (isValueIdOperand (inst.op, 0))
                        inst.a = remap (inst.a);

                    if (isValueIdOperand (inst.op, 1))
                        inst.b = remap (inst.b);

                    if (isValueIdOperand (inst.op, 2))
                        inst.c = remap (inst.c);
                }
            }

            callBlockInsts.insert (callBlockInsts.begin() + (callInstIndex + 1), clones.begin(), clones.end());
        }
    }
}

} // namespace yup
