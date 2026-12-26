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

void collectSuccessors (const YdspIrFunction& fn, int index, std::vector<int>& out)
{
    out.clear();

    const auto& block = fn.blocks[static_cast<size_t> (index)];

    switch (block.term)
    {
        case YdspIrTerm::fallthrough:
            if (index + 1 < static_cast<int> (fn.blocks.size()))
                out.push_back (index + 1);

            break;

        case YdspIrTerm::branch:
            if (block.termTarget >= 0)
                out.push_back (block.termTarget);

            break;

        case YdspIrTerm::branchIf:
            if (block.termTarget >= 0)
                out.push_back (block.termTarget);

            if (block.termTarget2 >= 0)
                out.push_back (block.termTarget2);

            break;
    }
}

std::vector<std::vector<char>> computeDominators (const YdspIrFunction& fn)
{
    const auto count = fn.blocks.size();

    std::vector<std::vector<int>> predecessors (count);
    std::vector<int> successors;

    for (size_t b = 0; b < count; ++b)
    {
        collectSuccessors (fn, static_cast<int> (b), successors);

        for (const int successor : successors)
            predecessors[static_cast<size_t> (successor)].push_back (static_cast<int> (b));
    }

    std::vector<std::vector<char>> dominators (count, std::vector<char> (count, 1));

    if (count > 0)
    {
        std::fill (dominators[0].begin(), dominators[0].end(), 0);
        dominators[0][0] = 1;
    }

    for (bool changed = true; changed;)
    {
        changed = false;

        for (size_t b = 1; b < count; ++b)
        {
            std::vector<char> updated (count, 0);

            if (! predecessors[b].empty())
            {
                std::fill (updated.begin(), updated.end(), 1);

                for (const int predecessor : predecessors[b])
                    for (size_t d = 0; d < count; ++d)
                        updated[d] = static_cast<char> (updated[d] && dominators[static_cast<size_t> (predecessor)][d]);
            }

            updated[b] = 1;

            if (updated != dominators[b])
            {
                dominators[b] = std::move (updated);
                changed = true;
            }
        }
    }

    return dominators;
}

} // namespace

//==============================================================================

void YdspOptimizer::loopInvariantCodeMotion (YdspIrFunction& fn)
{
    if (fn.isEventHandler || fn.blocks.empty())
        return;

    // Give successive writes to iteration-local temporaries distinct values.
    // If-converted clamps otherwise look loop-carried to the invariant pass.
    for (const auto& loop : fn.loops)
    {
        const int first = loop.headerBlock + 1;
        const int end = loop.exitBlock;
        if (first >= end || end > static_cast<int> (fn.blocks.size()))
            continue;

        // Rename the straight-line prefix even when later array guards branch.
        // Its definitions dominate the remainder of each iteration.
        int prefixEnd = first;
        std::vector<int> successors;
        for (int b = first; b < end; ++b)
        {
            prefixEnd = b + 1;
            collectSuccessors (fn, b, successors);
            const int next = b + 1 == end ? loop.headerBlock : b + 1;
            if (successors.size() != 1 || successors[0] != next)
                break;
        }
        bool singleEntry = true;
        for (size_t b = 0; b < fn.blocks.size(); ++b)
        {
            collectSuccessors (fn, static_cast<int> (b), successors);
            for (const int target : successors)
                if (target >= first && target < prefixEnd && static_cast<int> (b) != target - 1)
                    singleEntry = false;
        }
        if (! singleEntry)
            continue;

        const auto count = fn.valueTypes.size();
        std::vector<bool> local (count, true), defined (count, false);
        std::vector<int> writes (count, 0), replacement (count, -1);
        for (size_t b = 0; b < fn.blocks.size(); ++b)
        {
            const bool inside = static_cast<int> (b) >= first && static_cast<int> (b) < end;
            const auto read = [&] (int value)
            {
                if (value >= 0 && (! inside || ! defined[static_cast<size_t> (value)]))
                    local[static_cast<size_t> (value)] = false;
            };
            for (const auto& inst : fn.blocks[b].insts)
            {
                if (inst.op == YdspIrOp::phi)
                {
                    for (const auto& incoming : inst.phiIncoming)
                        if (incoming.second >= 0)
                            local[static_cast<size_t> (incoming.second)] = false;

                    if (inst.result >= 0)
                        local[static_cast<size_t> (inst.result)] = false;

                    continue;
                }

                if (isValueIdOperand (inst.op, 0))
                    read (inst.a);
                if (isValueIdOperand (inst.op, 1))
                    read (inst.b);
                if (isValueIdOperand (inst.op, 2))
                    read (inst.c);
                if (inst.result >= 0)
                {
                    const auto id = static_cast<size_t> (inst.result);
                    if (! inside || static_cast<int> (b) >= prefixEnd)
                        local[id] = false;
                    else
                    {
                        defined[id] = true;
                        ++writes[id];
                    }
                }
            }
            read (fn.blocks[b].termCond);
        }

        for (int b = first; b < end; ++b)
        {
            for (auto& inst : fn.blocks[static_cast<size_t> (b)].insts)
            {
                const auto remap = [&] (int& value)
                {
                    if (value >= 0 && replacement[static_cast<size_t> (value)] >= 0)
                        value = replacement[static_cast<size_t> (value)];
                };
                if (isValueIdOperand (inst.op, 0))
                    remap (inst.a);
                if (isValueIdOperand (inst.op, 1))
                    remap (inst.b);
                if (isValueIdOperand (inst.op, 2))
                    remap (inst.c);
                if (inst.result < 0)
                    continue;
                const auto id = static_cast<size_t> (inst.result);
                if (! local[id] || writes[id] < 2)
                    continue;
                const int fresh = static_cast<int> (fn.valueTypes.size());
                const auto type = fn.valueTypes[id];
                const auto lanes = fn.laneCountOf (inst.result);
                fn.valueLanes.resize (fn.valueTypes.size(), 1);
                fn.valueTypes.push_back (type);
                fn.valueLanes.push_back (lanes);
                replacement[id] = fresh;
                inst.result = fresh;
            }
            auto& condition = fn.blocks[static_cast<size_t> (b)].termCond;
            if (condition >= 0 && replacement[static_cast<size_t> (condition)] >= 0)
                condition = replacement[static_cast<size_t> (condition)];
        }
    }

    std::unordered_set<int> storedParamSlots;

    for (const auto& block : fn.blocks)
        for (const auto& inst : block.insts)
            if (inst.op == YdspIrOp::storeParam)
                storedParamSlots.insert (inst.memIndex);

    std::unordered_map<int, int> definitionCount;

    for (const auto& block : fn.blocks)
        for (const auto& inst : block.insts)
            if (inst.result >= 0)
                ++definitionCount[inst.result];

    const auto valueTypes = resolveValueTypes (fn);
    const auto dominators = computeDominators (fn);

    struct ArrayRegionKey
    {
        bool isFloat = false;
        bool is64Bit = false;
        int memIndex = -1;

        bool operator== (const ArrayRegionKey& other) const noexcept = default;
    };

    struct ArrayRegionKeyHash
    {
        size_t operator() (const ArrayRegionKey& key) const noexcept
        {
            return (static_cast<size_t> (key.memIndex) << 2)
                 ^ (static_cast<size_t> (key.isFloat) << 1)
                 ^ static_cast<size_t> (key.is64Bit);
        }
    };

    for (const auto& loop : fn.loops)
    {
        if (loop.unrolled)
            continue;

        const int loopStart = loop.headerBlock;
        const int loopEnd = loop.exitBlock;

        const int preheader = loopStart - 1;
        if (preheader < 0 || loopEnd > static_cast<int> (fn.blocks.size()))
            continue;

        std::unordered_set<ArrayRegionKey, ArrayRegionKeyHash> writtenArrayRegions;

        for (int b = loopStart; b < loopEnd; ++b)
        {
            for (const auto& inst : fn.blocks[static_cast<size_t> (b)].insts)
            {
                if (isFourierTransform (inst.op))
                {
                    const auto& plan = fn.transforms[static_cast<size_t> (inst.memIndex)];
                    writtenArrayRegions.insert ({ true, false, plan.outputOffset / static_cast<int> (sizeof (float)) });
                    continue;
                }

                if (inst.op != YdspIrOp::storeStateArrayF && inst.op != YdspIrOp::storeStateArrayI)
                    continue;

                const bool isFloat = inst.op == YdspIrOp::storeStateArrayF;

                if (inst.b >= 0 && static_cast<size_t> (inst.b) < valueTypes.size())
                {
                    const bool is64 = is64BitValueType (valueTypes[static_cast<size_t> (inst.b)]);
                    writtenArrayRegions.insert ({ isFloat, is64, inst.memIndex });
                }
                else
                {
                    writtenArrayRegions.insert ({ isFloat, false, inst.memIndex });
                    writtenArrayRegions.insert ({ isFloat, true, inst.memIndex });
                }
            }
        }

        const auto isArrayRegionWrittenInLoop = [&] (const YdspIrInst& load)
        {
            if (load.memIndex < 0)
                return true;

            const bool isFloat = load.op == YdspIrOp::loadStateArrayF;
            const auto loadType = static_cast<size_t> (load.result) < valueTypes.size()
                                    ? valueTypes[static_cast<size_t> (load.result)]
                                    : inferTypeFromOp (load.op);
            const bool is64 = is64BitValueType (loadType);

            if (writtenArrayRegions.count ({ isFloat, is64, load.memIndex }) != 0)
                return true;

            for (const auto& array : fn.stateArrays)
            {
                if (isFloatValueType (array.type) == isFloat
                    && is64BitValueType (array.type) == is64
                    && load.memIndex >= array.base
                    && load.memIndex < array.base + array.length)
                {
                    for (const auto& written : writtenArrayRegions)
                    {
                        if (written.isFloat == isFloat
                            && written.is64Bit == is64
                            && written.memIndex >= array.base
                            && written.memIndex < array.base + array.length)
                            return true;
                    }
                }
            }

            return false;
        };

        const auto& preheaderDominators = dominators[static_cast<size_t> (preheader)];
        std::vector<int> latches;
        for (int b = loopStart; b < loopEnd; ++b)
        {
            std::vector<int> successors;
            collectSuccessors (fn, b, successors);
            if (std::find (successors.begin(), successors.end(), loopStart) != successors.end())
                latches.push_back (b);
        }

        auto& preheaderInsts = fn.blocks[static_cast<size_t> (preheader)].insts;

        size_t hoistBase = preheaderInsts.size();

        if (fn.isSampleMode && preheader == 0)
        {
            hoistBase = 0;

            for (size_t i = 0; i < preheaderInsts.size(); ++i)
            {
                const auto op = preheaderInsts[i].op;

                if (op != YdspIrOp::loadParam && op != YdspIrOp::loadBlockSize)
                    break;

                hoistBase = i + 1;
            }
        }

        const auto insertionPointFor = [&preheaderInsts, hoistBase] (const YdspIrInst& inst)
        {
            auto point = hoistBase;

            for (size_t i = 0; i < preheaderInsts.size(); ++i)
            {
                const auto defined = preheaderInsts[i].result;

                if (defined >= 0 && (defined == inst.a || defined == inst.b || defined == inst.c))
                    point = std::max (point, i + 1);
            }

            return point;
        };

        std::unordered_set<int> unavailable;

        for (size_t b = 0; b < fn.blocks.size(); ++b)
        {
            if (preheaderDominators[b])
                continue;

            for (const auto& inst : fn.blocks[b].insts)
                if (inst.result >= 0)
                    unavailable.insert (inst.result);
        }

        const auto isAvailableAtPreheader = [&unavailable] (int value)
        {
            return value < 0 || unavailable.count (value) == 0;
        };

        for (bool changed = true; changed;)
        {
            changed = false;

            for (int block = loopStart; block < loopEnd; ++block)
            {
                const bool dominatesAllLatches = ! latches.empty()
                    && std::all_of (latches.begin(), latches.end(), [&] (int latch)
                       { return dominators[static_cast<size_t> (latch)][static_cast<size_t> (block)]; });

                // A guarded expression must not execute on an unselected path.
                // Only hoist blocks visited on every iteration backedge.
                if (fn.hasGuardedControlFlow && ! dominatesAllLatches)
                    continue;

                auto& insts = fn.blocks[static_cast<size_t> (block)].insts;

                for (size_t i = 0; i < insts.size(); ++i)
                {
                    const auto inst = insts[i];

                    if (inst.result < 0 || ! hasValueResult (inst.op))
                        continue;

                    if (definitionCount[inst.result] != 1)
                        continue;

                    if (inst.op == YdspIrOp::phi
                        || inst.op == YdspIrOp::loadSample
                        || inst.op == YdspIrOp::loadInput
                        || inst.op == YdspIrOp::loadOutput
                        || inst.op == YdspIrOp::loadParamOut
                        || inst.op == YdspIrOp::loadStateF || inst.op == YdspIrOp::loadStateI)
                        continue;

                    if (inst.op == YdspIrOp::loadStateArrayF || inst.op == YdspIrOp::loadStateArrayI)
                    {
                        if (! dominatesAllLatches || fn.laneCountOf (inst.result) != 1 || isArrayRegionWrittenInLoop (inst))
                            continue;
                    }

                    if (inst.op == YdspIrOp::loadParam && storedParamSlots.count (inst.a) != 0)
                        continue;

                    const auto operandAvailable = [&] (int operand, int value)
                    {
                        return ! isValueIdOperand (inst.op, operand) || isAvailableAtPreheader (value);
                    };
                    if (! operandAvailable (0, inst.a) || ! operandAvailable (1, inst.b) || ! operandAvailable (2, inst.c))
                        continue;

                    const auto insertPoint = insertionPointFor (inst);

                    fn.blocks[static_cast<size_t> (preheader)].insts.insert (fn.blocks[static_cast<size_t> (preheader)].insts.begin() + static_cast<std::ptrdiff_t> (insertPoint), inst);

                    unavailable.erase (inst.result);

                    insts.erase (insts.begin() + static_cast<std::ptrdiff_t> (i));
                    --i;

                    changed = true;
                }
            }
        }
    }
}
} // namespace yup
