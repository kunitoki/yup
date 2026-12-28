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

enum class MemAccess
{
    none,
    read,
    write
};

struct FusionIndex
{
    int64 stride = 0;
    int64 offset = 0;

    bool isDisjointFrom (FusionIndex other, int count) const noexcept
    {
        if (stride == 0 || other.stride == 0 || count <= 0)
            return false;

        // A shared element requires overlapping ranges and an offset difference
        // divisible by both strides' greatest common divisor.
        return offset + stride * (count - 1) < other.offset
            || other.offset + other.stride * (count - 1) < offset
            || (offset - other.offset) % std::gcd (stride, other.stride) != 0;
    }
};

struct MemKey
{
    int kind = 0; // MemKind family discriminator
    int base = 0; // slot/region/endpoint index within that family
    FusionIndex index {};
    int subscript = -1;
};

enum MemKind
{
    kStream = 1,
    kStateF = 2,
    kStateI = 3,
    kStateArrayF = 4,
    kStateArrayI = 5,
    kParam = 6,
    kParamOut = 7,
    kEventField = 8,
    kEmitEvent = 9
};

bool isMemoryOp (const YdspIrInst& inst, MemAccess& access, MemKey& key)
{
    const auto op = inst.op;

    switch (op)
    {
        case YdspIrOp::loadInput:
        case YdspIrOp::loadOutput:
            access = MemAccess::read;
            key = { kStream, inst.memIndex };
            return true;

        case YdspIrOp::storeOutput:
            access = MemAccess::write;
            key = { kStream, inst.memIndex };
            return true;

        case YdspIrOp::loadStateF:
            access = MemAccess::read;
            key = { kStateF, inst.a };
            return true;
        case YdspIrOp::storeStateF:
            access = MemAccess::write;
            key = { kStateF, inst.memIndex };
            return true;

        case YdspIrOp::loadStateI:
            access = MemAccess::read;
            key = { kStateI, inst.a };
            return true;
        case YdspIrOp::storeStateI:
            access = MemAccess::write;
            key = { kStateI, inst.memIndex };
            return true;

        case YdspIrOp::loadStateArrayF:
            access = MemAccess::read;
            key = { kStateArrayF, inst.memIndex };
            return true;
        case YdspIrOp::storeStateArrayF:
            access = MemAccess::write;
            key = { kStateArrayF, inst.memIndex };
            return true;

        case YdspIrOp::loadStateArrayI:
            access = MemAccess::read;
            key = { kStateArrayI, inst.memIndex };
            return true;
        case YdspIrOp::storeStateArrayI:
            access = MemAccess::write;
            key = { kStateArrayI, inst.memIndex };
            return true;

        case YdspIrOp::loadParam:
            access = MemAccess::read;
            key = { kParam, inst.a };
            return true;
        case YdspIrOp::storeParam:
            access = MemAccess::write;
            key = { kParam, inst.memIndex };
            return true;

        case YdspIrOp::loadParamOut:
            access = MemAccess::read;
            key = { kParamOut, inst.a };
            return true;
        case YdspIrOp::storeParamOut:
            access = MemAccess::write;
            key = { kParamOut, inst.memIndex };
            return true;

        case YdspIrOp::loadEventFieldF:
        case YdspIrOp::loadEventFieldI:
            access = MemAccess::read;
            key = { kEventField, inst.memIndex };
            return true;
        case YdspIrOp::storeEventFieldF:
        case YdspIrOp::storeEventFieldI:
            access = MemAccess::write;
            key = { kEventField, inst.memIndex };
            return true;

        case YdspIrOp::traceInt:
        case YdspIrOp::traceFloat:
        case YdspIrOp::traceCommit:
            access = MemAccess::write;
            key = { kEmitEvent, -1 };
            return true;

        case YdspIrOp::emitEvent:
            access = MemAccess::write;
            key = { kEmitEvent, inst.memIndex };
            return true;

        default:
            return false;
    }
}

} // namespace

//==============================================================================
// Fuses two adjacent loops with identical bounds into one, halving the
// per-sample loop overhead (header compare + back edge).

void YdspOptimizer::loopFusion (YdspIrFunction& fn)
{
    auto& blocks = fn.blocks;
    if (fn.loops.size() < 2)
        return;

    bool fusedProducer = false;
    const YdspValueUseCounts counts (fn);
    std::unordered_map<int, int64> literals;
    for (const auto& block : blocks)
        for (const auto& inst : block.insts)
            if (inst.op == YdspIrOp::constI && counts.definedOnce (inst.result)
                && fn.valueTypes[inst.result] == YdspValueType::int32Type)
                literals.emplace (inst.result, static_cast<int32> (inst.ivalue));

    for (size_t loopIndex = 0; loopIndex + 1 < fn.loops.size();)
    {
        const auto& first = fn.loops[loopIndex];
        const auto& second = fn.loops[loopIndex + 1];

        const bool fuseable =
            first.bound.kind == second.bound.kind && first.bound.constant == second.bound.constant
            && first.unrolled == false && second.unrolled == false;

        if (! fuseable)
        {
            ++loopIndex;
            continue;
        }

        // Structural fingerprint: single body blocks, laid out back to back as
        //   h1 b1 e1 h2 b2 e2
        // where e1 (the exit of the first loop, and preheader of the second)
        // may only initialize the second induction variable from the literal 0.
        const auto h1 = first.headerBlock;
        const auto b1 = h1 + 1;
        const auto e1 = h1 + 2;
        const auto h2 = second.headerBlock;
        const auto b2 = h2 + 1;
        const auto e2 = h2 + 2;

        if (h1 < 1 || h2 != e1 + 1 || b1 >= static_cast<int> (blocks.size()) || e2 >= static_cast<int> (blocks.size()))
        {
            ++loopIndex;
            continue;
        }

        const auto& header1 = blocks[static_cast<size_t> (h1)];
        const auto& body1 = blocks[static_cast<size_t> (b1)];
        const auto& exit1 = blocks[static_cast<size_t> (e1)];
        const auto& header2 = blocks[static_cast<size_t> (h2)];
        const auto& body2 = blocks[static_cast<size_t> (b2)];

        if (header1.term != YdspIrTerm::branchIf || header1.termTarget != b1 || header1.termTarget2 != e1
            || header2.term != YdspIrTerm::branchIf || header2.termTarget != b2 || header2.termTarget2 != e2
            || body1.term != YdspIrTerm::branch || body1.termTarget != h1
            || body2.term != YdspIrTerm::branch || body2.termTarget != h2
            || exit1.term != YdspIrTerm::fallthrough)
        {
            ++loopIndex;
            continue;
        }

        // The induction update at the end of each body must be the canonical
        // `next = i + 1; i = next` pair.
        const auto trailingUpdateEnd = [&] (const YdspIrBlock& block, int induction) -> int
        {
            if (block.insts.empty())
                return -1;

            const auto moveIndex = static_cast<int> (block.insts.size()) - 1;

            if (block.insts[static_cast<size_t> (moveIndex)].op != YdspIrOp::movI
                || block.insts[static_cast<size_t> (moveIndex)].result != induction
                || moveIndex < 1
                || block.insts[static_cast<size_t> (moveIndex - 1)].op != YdspIrOp::addI
                || block.insts[static_cast<size_t> (moveIndex - 1)].result != block.insts[static_cast<size_t> (moveIndex)].a)
                return -1;

            return moveIndex - 1; // index of the addI; both trailing insts are the update
        };

        const auto firstUpdate = trailingUpdateEnd (body1, first.induction);
        const auto secondUpdate = trailingUpdateEnd (body2, second.induction);

        if (firstUpdate < 0 || secondUpdate < 0)
        {
            ++loopIndex;
            continue;
        }

        // exit1 is the second loop's preheader: LICM may have parked pure,
        // side-effect-free invariants there (constants, arithmetic). Those
        // move into the merged body verbatim - recomputing an invariant per
        // iteration is equivalent, and it keeps their definitions alive. The
        // only thing dropped is the second induction's `i2 = 0` init chain.
        const auto isPureValueOp = [] (YdspIrOp op)
        {
            switch (op)
            {
                case YdspIrOp::constF:
                case YdspIrOp::constI:
                case YdspIrOp::constB:
                case YdspIrOp::movF:
                case YdspIrOp::movI:
                case YdspIrOp::addF:
                case YdspIrOp::addI:
                case YdspIrOp::subF:
                case YdspIrOp::subI:
                case YdspIrOp::mulF:
                case YdspIrOp::mulI:
                case YdspIrOp::negF:
                case YdspIrOp::negI:
                case YdspIrOp::absF:
                case YdspIrOp::absI:
                case YdspIrOp::minF:
                case YdspIrOp::minI:
                case YdspIrOp::maxF:
                case YdspIrOp::maxI:
                    return true;

                default:
                    return false;
            }
        };

        std::vector<YdspIrInst> hoisted;
        hoisted.reserve (exit1.insts.size());
        bool exitOk = true;

        // The merged body runs over the range of the first loop, so both have to start at zero.
        const auto startsAtZero = [&literals] (const YdspIrBlock& preheader, int induction)
        {
            for (auto inst = preheader.insts.rbegin(); inst != preheader.insts.rend(); ++inst)
                if (inst->result == induction)
                    return inst->op == YdspIrOp::movI ? literals.contains (inst->a) && literals.at (inst->a) == 0
                                                      : (inst->op == YdspIrOp::constI && inst->ivalue == 0);

            return false;
        };

        if (! startsAtZero (blocks[static_cast<size_t> (h1 - 1)], first.induction)
            || ! startsAtZero (exit1, second.induction))
        {
            ++loopIndex;
            continue;
        }

        for (const auto& inst : exit1.insts)
        {
            if (inst.result == second.induction)
                continue;

            if (! isPureValueOp (inst.op))
            {
                exitOk = false; // something else lives between the loops
                break;
            }

            hoisted.push_back (inst);
        }

        if (! exitOk)
        {
            ++loopIndex;
            continue;
        }

        // Only a unit step with no other writes to the counter describes the
        // same iteration in both bodies.
        const auto unitStep = [&] (const YdspIrBlock& body, int update, int induction)
        {
            const auto& add = body.insts[update];
            return add.a == induction && literals.contains (add.b) && literals.at (add.b) == 1
                && counts.definitions[induction] == 2 && counts.definedOnce (add.result);
        };
        if (! unitStep (body1, firstUpdate, first.induction) || ! unitStep (body2, secondUpdate, second.induction))
        {
            ++loopIndex;
            continue;
        }

        struct MemoryFootprint
        {
            std::vector<MemKey> reads;
            std::vector<MemKey> writes;
            bool emitsEvents = false;
        };

        const auto memoryKeys = [&] (const YdspIrBlock& block, int induction)
        {
            MemoryFootprint footprint;
            std::unordered_map<int, FusionIndex> indices;
            indices.emplace (induction, FusionIndex { 1, 0 });

            for (const auto& inst : block.insts)
            {
                // Normalize positive stride * i + offset. Bound each intermediate
                // separately so saturation or wrapping can never alias two iterations.
                if (first.bound.kind == YdspLoopBoundKind::constant && first.bound.constant > 0
                    && (inst.op == YdspIrOp::addI || inst.op == YdspIrOp::mulI)
                    && counts.definedOnce (inst.result) && fn.valueTypes[inst.result] == YdspValueType::int32Type)
                {
                    const bool swap = literals.contains (inst.a);
                    const auto index = indices.find (swap ? inst.b : inst.a);
                    const auto literal = literals.find (swap ? inst.a : inst.b);
                    if (index != indices.end() && literal != literals.end() && literal->second >= 0)
                    {
                        auto form = index->second;
                        if (inst.op == YdspIrOp::addI)
                            form.offset += literal->second;
                        else
                        {
                            form.stride *= literal->second;
                            form.offset *= literal->second;
                        }
                        constexpr auto limit = std::numeric_limits<int32>::max();
                        if (form.stride > 0 && form.stride <= limit && form.offset <= limit
                            && form.stride * (first.bound.constant - 1) + form.offset <= limit)
                            indices.emplace (inst.result, form);
                    }
                }

                MemAccess access = MemAccess::none;
                MemKey key;

                if (! isMemoryOp (inst, access, key))
                    continue;

                if (key.kind == kEmitEvent)
                {
                    footprint.emitsEvents = true;
                    continue;
                }

                if (key.kind == kStateArrayF || key.kind == kStateArrayI)
                {
                    key.subscript = inst.a;
                    if (const auto index = indices.find (inst.a); index != indices.end())
                        key.index = index->second;
                }

                if (access == MemAccess::read)
                    footprint.reads.push_back (key);
                else if (access == MemAccess::write)
                    footprint.writes.push_back (key);
            }

            return footprint;
        };

        const auto firstKeys = memoryKeys (body1, first.induction);
        const auto secondKeys = memoryKeys (body2, second.induction);

        if (firstKeys.emitsEvents || secondKeys.emitsEvents)
        {
            ++loopIndex;
            continue;
        }

        // Only state arrays have proven affine indices, never aliased host streams.
        std::unordered_map<int, int> forwardedIndices;
        bool sharesArray = false;
        const auto conflicts = [&] (const auto& writes, const auto& otherReads, const auto& otherWrites, bool producer)
        {
            const auto touches = [&] (const MemKey& w, const std::vector<MemKey>& others, bool allowForward)
            {
                for (const auto& o : others)
                {
                    if (w.kind != o.kind || w.base != o.base)
                        continue;
                    sharesArray = true;
                    if (first.bound.kind == YdspLoopBoundKind::constant && w.index.isDisjointFrom (o.index, first.bound.constant))
                        continue;

                    // A positive-stride producer that starts ahead and advances at
                    // least as fast cannot write the consumer's element later.
                    if (! allowForward || o.index.stride == 0 || w.index.stride < o.index.stride || w.index.offset < o.index.offset)
                        return true;

                    if (w.index.stride == o.index.stride && w.index.offset == o.index.offset)
                        forwardedIndices.emplace (o.subscript, w.subscript);
                }
                return false;
            };

            for (const auto& w : writes)
                if (touches (w, otherReads, producer) || touches (w, otherWrites, false))
                    return true;

            return false;
        };

        if (conflicts (firstKeys.writes, secondKeys.reads, secondKeys.writes, true)
            || conflicts (secondKeys.writes, firstKeys.reads, firstKeys.writes, false))
        {
            ++loopIndex;
            continue;
        }

        // Registers carry values across too. The second body may only read what
        // exit1 prepares for it: the first body would hand over intermediate
        // values, and the second header goes away.
        const auto readsFrom = [] (const std::vector<YdspIrInst>& readers, const std::vector<YdspIrInst>& writers)
        {
            std::unordered_set<int> written;

            for (const auto& inst : writers)
                if (inst.result >= 0)
                    written.insert (inst.result);

            return std::any_of (readers.begin(), readers.end(), [&written] (const YdspIrInst& inst)
            {
                return (isValueIdOperand (inst.op, 0) && written.count (inst.a) != 0)
                    || (isValueIdOperand (inst.op, 1) && written.count (inst.b) != 0)
                    || (isValueIdOperand (inst.op, 2) && written.count (inst.c) != 0);
            });
        };

        if (readsFrom (body2.insts, body1.insts) || readsFrom (body2.insts, header2.insts)
            || readsFrom (hoisted, body1.insts) || readsFrom (hoisted, body2.insts)
            || readsFrom (body1.insts, body2.insts) || readsFrom (body1.insts, hoisted))
        {
            ++loopIndex;
            continue;
        }

        // Nothing kept after fusion may reference the second loop's induction
        // once its definitions vanish (all other values are moved or dropped
        // with their blocks).
        const auto referencedElsewhere = [&] (int value)
        {
            for (int blockIndex = 0; blockIndex < static_cast<int> (blocks.size()); ++blockIndex)
            {
                if (blockIndex == e1 || blockIndex == h2 || blockIndex == b2)
                    continue;

                for (const auto& inst : blocks[static_cast<size_t> (blockIndex)].insts)
                    if (inst.a == value || inst.b == value || inst.c == value)
                        return true;
            }

            return false;
        };

        // What was computed between the loops would be missing after a merged loop that never ran.
        const bool mayNotRun = first.bound.kind == YdspLoopBoundKind::blockSizeMinusConst
                            || (first.bound.kind == YdspLoopBoundKind::constant && first.bound.constant < 1);

        if (referencedElsewhere (second.induction)
            || (sharesArray && hasMixedVectorization (fn, first, second))
            || (mayNotRun && std::any_of (hoisted.begin(), hoisted.end(), [&] (const YdspIrInst& inst)
        {
            return referencedElsewhere (inst.result);
        })))
        {
            ++loopIndex;
            continue;
        }

        // ---- fuse ----
        fusedProducer |= ! forwardedIndices.empty();
        // 1. Merge the second body into the first, before the first body's own
        //    induction update, rebinding the second induction to the first.
        std::vector<YdspIrInst> merged;
        merged.reserve (hoisted.size() + static_cast<size_t> (firstUpdate) + body2.insts.size() + 2);

        merged.insert (merged.end(), hoisted.begin(), hoisted.end());
        merged.insert (merged.end(), body1.insts.begin(), body1.insts.begin() + static_cast<size_t> (firstUpdate));

        for (size_t i = 0; i < static_cast<size_t> (secondUpdate); ++i)
        {
            auto inst = body2.insts[i];

            if (inst.op == YdspIrOp::loadStateArrayF || inst.op == YdspIrOp::loadStateArrayI)
                if (const auto index = forwardedIndices.find (inst.a); index != forwardedIndices.end())
                    inst.a = index->second;

            if (inst.a == second.induction && isValueIdOperand (inst.op, 0))
                inst.a = first.induction;

            if (inst.b == second.induction)
                inst.b = first.induction;

            if (inst.c == second.induction)
                inst.c = first.induction;

            merged.push_back (inst);
        }

        merged.insert (merged.end(),
                       body1.insts.begin() + static_cast<size_t> (firstUpdate),
                       body1.insts.end());

        // 2. Drop the blocks e1 (dead init), h2 and b2 (folded into b1), and
        //    retarget the first loop's exit onto e2. termTarget2 is set to the
        //    *pre-remap* e2 here; the generic remap below folds it to e2 - 3,
        //    which is exactly where e2 lands once the three blocks are gone.
        const auto removedStart = e1;
        const auto newExit = e2 - 3; // three blocks removed before it

        auto remap = [removedStart] (int value) -> int
        {
            if (value < 0 || value < removedStart)
                return value;

            return value - 3;
        };

        std::vector<YdspIrBlock> newBlocks;
        newBlocks.reserve (blocks.size() - 3);

        for (int blockIndex = 0; blockIndex < static_cast<int> (blocks.size()); ++blockIndex)
        {
            if (blockIndex >= removedStart && blockIndex < removedStart + 3)
                continue;

            auto block = blocks[static_cast<size_t> (blockIndex)];

            if (blockIndex == b1)
                block.insts = std::move (merged);

            if (blockIndex == h1)
                block.termTarget2 = e2;

            block.termTarget = remap (block.termTarget);
            block.termTarget2 = remap (block.termTarget2);
            newBlocks.push_back (std::move (block));
        }

        fn.blocks = std::move (newBlocks);

        // 3. Fix up the loop records: erase the second loop and renumber.
        fn.loops.erase (fn.loops.begin() + static_cast<ptrdiff_t> (loopIndex + 1));

        for (auto& loop : fn.loops)
        {
            loop.headerBlock = remap (loop.headerBlock);
            loop.exitBlock = remap (loop.exitBlock);
        }

        for (size_t i = 0; i < fn.loops.size(); ++i)
            fn.loops[i].id = static_cast<int> (i);

        // First loop's exit is now e2's new location; its header already jumps there.
        fn.loops[loopIndex].exitBlock = newExit;

        // Keep `loopIndex` so a chain of three fusable loops merges in one pass.
    }

    if (fusedProducer)
    {
        if (storeToLoadForwarding (fn))
        {
            copyPropagation (fn);
            eliminateDeadPrivateArrayStores (fn);
        }
        deadCodeElimination (fn);
    }
}

} // namespace yup
