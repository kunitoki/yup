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

//==============================================================================

template <typename Callback>
void forEachValueOperand (const YdspIrInst& inst, Callback&& callback)
{
    if (ydspFirstOperandIsSlot (inst.op))
        return;

    if (inst.a >= 0)
        callback (inst.a);

    if (inst.b >= 0)
        callback (inst.b);

    if (inst.c >= 0)
        callback (inst.c);
}

bool isPackedIntOp (YdspIrOp op) noexcept
{
    switch (op)
    {
        case YdspIrOp::addI:
        case YdspIrOp::subI:
        case YdspIrOp::mulI:
        case YdspIrOp::negI:
        case YdspIrOp::minI:
        case YdspIrOp::maxI:
        case YdspIrOp::absI:
        case YdspIrOp::clampI:
        case YdspIrOp::andI:
        case YdspIrOp::orI:
        case YdspIrOp::xorI:
        case YdspIrOp::shlI:
        case YdspIrOp::shrI:
        case YdspIrOp::movI:
            return true;

        default:
            return false;
    }
}

bool isStateArrayAccess (YdspIrOp op) noexcept
{
    switch (op)
    {
        case YdspIrOp::loadStateArrayF:
        case YdspIrOp::storeStateArrayF:
        case YdspIrOp::loadStateArrayI:
        case YdspIrOp::storeStateArrayI:
            return true;

        default:
            return false;
    }
}

bool isStreamAccess (YdspIrOp op) noexcept
{
    switch (op)
    {
        case YdspIrOp::loadInput:
        case YdspIrOp::loadOutput:
        case YdspIrOp::storeOutput:
            return true;

        default:
            return false;
    }
}

//==============================================================================
/** Widens one loop, or leaves it exactly as it was.

    Analysis never mutates the function: every legality test runs first and only
    a fully-proven loop reaches rewrite(), so a rejected loop costs nothing but
    the analysis.
*/
class LoopWidener
{
public:
    LoopWidener (YdspIrFunction& functionToWiden, const YdspIrLoop& loopToWiden, int width)
        : fn (functionToWiden)
        , loop (loopToWiden)
        , lanes (width)
    {
    }

    static bool supportsWidth (int width) noexcept
    {
        return width == 4 || width == 8 || width == 16;
    }

    bool tryWiden (YdspVectorizationReason& reason)
    {
        if (! analyze())
        {
            reason = rejectionReason;
            return false;
        }

        rewrite();
        return true;
    }

private:
    /** Records why the loop was rejected; the only way a legality test may
        return false. */
    bool fail (YdspVectorizationReason reason) noexcept
    {
        rejectionReason = reason;
        return false;
    }

    /** One host stream: an input or an output endpoint slot. */
    struct StreamRef
    {
        bool isInput = false;
        int slot = -1;

        bool operator== (const StreamRef& other) const noexcept { return isInput == other.isInput && slot == other.slot; }
    };

    /** One recognized `acc = acc +/- x` accumulation in the loop body. */
    struct Reduction
    {
        int accumulator = -1; // the scalar the loop accumulates into
        int addIndex = -1;    // body index of the accumulating addF or subF
        int moveIndex = -1;   // body index of the `movF acc, sum`
        int addend = -1;      // the add's non-accumulator operand
        int vectorAcc = -1;   // the vector accumulator (filled in by the rewrite)
    };

public:
    // Avoid splitting a recurrence that can run as one SIMD loop without scratch.
    bool canWidenRecurrence()
    {
        return analyze() && hasRecurrence();
    }

    // Fusion probes eligibility without rewriting either loop.
    bool analyze()
    {
        if (loop.bound.kind != YdspLoopBoundKind::constant
            && loop.bound.kind != YdspLoopBoundKind::blockSize
            && loop.bound.kind != YdspLoopBoundKind::blockSizeMinusConst
            && loop.bound.kind != YdspLoopBoundKind::blockSizePlusConst)
        {
            return fail (YdspVectorizationReason::unsupportedLoopBound);
        }

        header = loop.headerBlock;
        body = header + 1;
        exit = loop.exitBlock;
        preheader = header - 1;

        if (preheader < 0 || body < 0 || exit != body + 1)
            return fail (YdspVectorizationReason::multiBlockBody); // a multi-block (or nested) body

        if (static_cast<size_t> (exit) >= fn.blocks.size())
            return fail (YdspVectorizationReason::multiBlockBody);

        const auto& bodyBlock = fn.blocks[static_cast<size_t> (body)];

        if (bodyBlock.term != YdspIrTerm::branch || bodyBlock.termTarget != header)
            return fail (YdspVectorizationReason::multiBlockBody);

        numValues = static_cast<int> (fn.valueTypes.size());

        if (numValues <= 0)
            return fail (YdspVectorizationReason::notVectorizable);

        defsInBody.assign (static_cast<size_t> (numValues), 0);
        defsElsewhere.assign (static_cast<size_t> (numValues), 0);
        usesInBody.assign (static_cast<size_t> (numValues), 0);
        usesElsewhere.assign (static_cast<size_t> (numValues), 0);
        definedInHeader.assign (static_cast<size_t> (numValues), false);

        if (! countDefsAndUses())
            return fail (YdspVectorizationReason::notVectorizable);

        if (loop.bound.kind == YdspLoopBoundKind::constant)
        {
            if (loop.bound.constant <= 0)
                return fail (YdspVectorizationReason::unsupportedLoopBound);

            if (! findLoopStart())
                return fail (YdspVectorizationReason::nonConstantStart);

            const auto span = loop.bound.constant - start;

            if (span < lanes)
                return fail (YdspVectorizationReason::shortTripCount); // no full vector trip: the loop is all tail

            tail = span % lanes;
        }
        else
        {
            if (! findHeaderCompare())
                return fail (YdspVectorizationReason::missingHeaderCompare);

            if (! findLoopStart())
                return fail (YdspVectorizationReason::nonConstantStart);

            if (start < 0)
                return fail (YdspVectorizationReason::nonzeroStart);
        }

        if (! findInductionUpdate())
            return fail (YdspVectorizationReason::unrecognizedInductionUpdate);

        findInductionRamps();
        findIndexOffsets();

        if (! findInterleavedAccesses())
            return fail (YdspVectorizationReason::indirectAccess);

        if (! checkInductionUses())
            return fail (YdspVectorizationReason::inductionUsedAsValue);

        if (! findReductions() && ! findRecurrences())
            return fail (YdspVectorizationReason::unrecognizedAccumulation);

        if (! classifyBody())
            return false; // rejectionReason was set by the failing case

        if (hasRecurrence() && ! recurrencesPayOff())
            return fail (YdspVectorizationReason::notVectorizable);

        if (! keepsArrayAccessOrder())
            return fail (YdspVectorizationReason::indirectAccess);

        for (const auto& read : fn.blocks[static_cast<size_t> (body)].insts)
        {
            if (read.op != YdspIrOp::loadOutput || isElementIndex (read.a))
                continue;

            for (const auto& write : fn.blocks[static_cast<size_t> (body)].insts)
                if (write.op == YdspIrOp::storeOutput && write.memIndex == read.memIndex)
                    return fail (YdspVectorizationReason::indirectAccess);
        }

        if (! collectStreamGuards())
            return fail (YdspVectorizationReason::streamOverlapUnprovable);

        if (! checkSingleDefinitionAndLiveOut())
            return fail (YdspVectorizationReason::loopCarriedValue);

        if (! checkTailFeasibility())
            return fail (YdspVectorizationReason::runtimeBoundWithoutStreams);

        if (widenedAccessCount == 0)
            return fail (YdspVectorizationReason::nothingToWiden);

        // A constant-bound loop whose transcendentals depend solely on the
        // induction variable, constants, and compile-time-constant arrays will
        // unroll and fold all of those calls away at compile time; widening it
        // first would keep packed transcendental calls at runtime.
        if (loop.bound.kind == YdspLoopBoundKind::constant && (loop.bound.constant - start) <= 32)
        {
            const auto& bodyInsts = fn.blocks[static_cast<size_t> (body)].insts;
            const bool hasTranscendental = std::any_of (bodyInsts.begin(), bodyInsts.end(), [&] (const YdspIrInst& inst)
            {
                return isLibraryCall (inst.op);
            });

            if (hasTranscendental)
            {
                std::vector<char> foldable (static_cast<size_t> (numValues), 0);

                for (const auto& blk : fn.blocks)
                    for (const auto& inst : blk.insts)
                        if (isConstantOp (inst.op) && inst.result >= 0 && inst.result < numValues
                            && defsInBody[static_cast<size_t> (inst.result)] + defsElsewhere[static_cast<size_t> (inst.result)] == 1)
                            foldable[static_cast<size_t> (inst.result)] = 1;

                if (loop.induction >= 0 && loop.induction < numValues)
                    foldable[static_cast<size_t> (loop.induction)] = 1;

                bool allCallsFoldable = true;

                for (const auto& inst : bodyInsts)
                {
                    if (isFoldableAfterUnrolling (fn, inst))
                    {
                        bool opsOk = true;
                        forEachValueOperand (inst, [&] (int v)
                        {
                            if (! foldable[static_cast<size_t> (v)])
                                opsOk = false;
                        });

                        if (opsOk)
                            foldable[static_cast<size_t> (inst.result)] = 1;
                    }

                    if (isLibraryCall (inst.op) && (inst.result < 0 || ! foldable[static_cast<size_t> (inst.result)]))
                    {
                        allCallsFoldable = false;
                        break;
                    }
                }

                if (allCallsFoldable)
                    return fail (YdspVectorizationReason::keptScalarForFolding);
            }
        }

        return true;
    }

private:
    bool findLoopStart()
    {
        for (const auto& inst : fn.blocks[static_cast<size_t> (preheader)].insts)
            if (inst.op == YdspIrOp::movI && inst.result == loop.induction && inst.a >= 0)
                return readConstantInt (inst.a, start);

        for (size_t b = 0; b < fn.blocks.size(); ++b)
        {
            if (static_cast<int> (b) == body)
                continue;

            for (const auto& inst : fn.blocks[b].insts)
                if (inst.result == loop.induction && inst.op == YdspIrOp::constI)
                {
                    start = static_cast<int> (inst.ivalue);
                    return true;
                }
        }

        return false;
    }

    bool readConstantInt (int value, int& out) const
    {
        if (value < 0 || value >= numValues)
            return false;

        if (defsInBody[static_cast<size_t> (value)] + defsElsewhere[static_cast<size_t> (value)] != 1)
            return false;

        for (const auto& block : fn.blocks)
        {
            for (const auto& inst : block.insts)
            {
                if (inst.result == value)
                {
                    if (inst.op != YdspIrOp::constI)
                        return false;

                    out = static_cast<int> (inst.ivalue);
                    return true;
                }
            }
        }

        return false;
    }

    bool findHeaderCompare()
    {
        int matches = 0;

        for (const auto& inst : fn.blocks[static_cast<size_t> (header)].insts)
            if (inst.op == YdspIrOp::ltI && inst.a == loop.induction && inst.b >= 0)
                ++matches;

        return matches == 1;
    }

    /** Finds the stream pairs a widened body could reorder if the host
        buffers overlap.

        The scalar loop interleaves its accesses sample by sample; the widened
        loop reads and writes `lanes` samples at a time, so a store can land on
        a sample another access of the same vector has yet to reach, or has
        already passed. That needs one of the two accesses to be a store and
        their streams to sit closer than one vector without being the same
        buffer, which only the run time addresses can tell.

        Returns false when no run time check can clear the loop: a store
        beside a read at a fixed index (the rewrite hoists that read out of the
        loop entirely), or a constant-bound loop, which has no scalar remainder
        to fall back to.
    */
    bool collectStreamGuards()
    {
        const auto& insts = fn.blocks[static_cast<size_t> (body)].insts;

        std::vector<StreamRef> stores, accesses;
        bool hasFixedIndexRead = false;
        int commonStreamBase = -2;

        const auto addUnique = [] (std::vector<StreamRef>& list, StreamRef stream)
        {
            if (std::find (list.begin(), list.end(), stream) == list.end())
                list.push_back (stream);
        };

        for (const auto& inst : insts)
        {
            if (! isStreamAccess (inst.op))
                continue;

            const StreamRef stream { inst.op == YdspIrOp::loadInput, inst.memIndex };
            const bool isOffset = inst.a >= 0 && isIndexOffsetValue[static_cast<size_t> (inst.a)];

            if (inst.a != loop.induction && ! isOffset)
            {
                hasFixedIndexRead = true;
                continue;
            }

            const int accessBase = isOffset ? indexOffsetBase[static_cast<size_t> (inst.a)] : -1;

            if (commonStreamBase == -2)
                commonStreamBase = accessBase;
            else if (commonStreamBase != accessBase)
                hasFixedIndexRead = true;

            addUnique (accesses, stream);

            if (inst.op == YdspIrOp::storeOutput)
                addUnique (stores, stream);
        }

        for (const auto& store : stores)
            for (const auto& other : accesses)
                if (! (store == other)
                    && std::find (streamGuards.begin(), streamGuards.end(), std::make_pair (other, store)) == streamGuards.end())
                    streamGuards.emplace_back (store, other);

        if (stores.empty())
            return true;

        if (hasFixedIndexRead)
            return false;

        if (streamGuards.empty())
            return true;

        if (loop.bound.kind != YdspLoopBoundKind::constant)
            return true;

        // A chunked constant-bound loop distributed around a loop-invariant
        // stream offset (`base + k`) can fall back to a scalar remainder loop
        // when the buffers overlap, provided the constant span has no peel tail.
        return commonStreamBase >= 0 && tail == 0 && start >= 0 && findHeaderCompare();
    }

    bool checkTailFeasibility() const
    {
        if (loop.bound.kind != YdspLoopBoundKind::constant && ! hasStreamAccess)
            return false;

        return true;
    }

    bool countDefsAndUses()
    {
        for (size_t b = 0; b < fn.blocks.size(); ++b)
        {
            const bool inBody = (static_cast<int> (b) == body);
            const auto& block = fn.blocks[b];

            for (const auto& inst : block.insts)
            {
                if (inst.result >= 0)
                {
                    if (inst.result >= numValues)
                        return false;

                    ++(inBody ? defsInBody : defsElsewhere)[static_cast<size_t> (inst.result)];

                    if (static_cast<int> (b) == header)
                        definedInHeader[static_cast<size_t> (inst.result)] = true;
                }

                bool operandsValid = true;

                forEachValueOperand (inst, [&] (int value)
                {
                    if (value >= numValues)
                    {
                        operandsValid = false;
                        return;
                    }

                    ++(inBody ? usesInBody : usesElsewhere)[static_cast<size_t> (value)];
                });

                if (! operandsValid)
                    return false;
            }

            if (block.termCond >= 0)
            {
                if (block.termCond >= numValues)
                    return false;

                ++(inBody ? usesInBody : usesElsewhere)[static_cast<size_t> (block.termCond)];
            }
        }

        return true;
    }

    bool findInductionUpdate()
    {
        const auto& insts = fn.blocks[static_cast<size_t> (body)].insts;

        if (insts.size() < 2)
            return false;

        const auto last = static_cast<int> (insts.size()) - 1;
        const auto& move = insts[static_cast<size_t> (last)];

        if (move.op != YdspIrOp::movI || move.result != loop.induction || move.a < 0)
            return false;

        inductionMoveIndex = last;

        for (int j = last; j-- > 0;)
        {
            if (insts[static_cast<size_t> (j)].result == move.a)
            {
                incrementIndex = j;
                break;
            }
        }

        if (incrementIndex < 0)
            return false;

        const auto& increment = insts[static_cast<size_t> (incrementIndex)];

        if (increment.op != YdspIrOp::addI || increment.a != loop.induction)
            return false;

        if (! isConstantInt (increment.b, 1))
            return false;

        const auto step = static_cast<size_t> (increment.result);

        return defsInBody[step] == 1 && defsElsewhere[step] == 0
            && usesInBody[step] == 1 && usesElsewhere[step] == 0;
    }

    bool isConstantInt (int value, int64_t expected) const
    {
        if (value < 0 || value >= numValues)
            return false;

        if (defsInBody[static_cast<size_t> (value)] + defsElsewhere[static_cast<size_t> (value)] != 1)
            return false;

        for (const auto& block : fn.blocks)
        {
            for (const auto& inst : block.insts)
            {
                if (inst.result == value)
                    return inst.op == YdspIrOp::constI && inst.ivalue == expected;
            }
        }

        return false;
    }

    bool checkInductionUses() const
    {
        for (size_t b = 0; b < fn.blocks.size(); ++b)
        {
            const auto& block = fn.blocks[b];

            for (size_t j = 0; j < block.insts.size(); ++j)
            {
                const auto& inst = block.insts[j];

                bool readsInduction = false;

                forEachValueOperand (inst, [&] (int value)
                {
                    if (value == loop.induction)
                        readsInduction = true;
                });

                if (! readsInduction)
                    continue;

                if (static_cast<int> (b) == header)
                    continue;

                if (static_cast<int> (b) != body)
                    return false;

                if (static_cast<int> (j) == incrementIndex || rampOffset[j] || isRampOffset[j] || isIndexOffset[j])
                    continue;

                const bool indexOnly = (isStateArrayAccess (inst.op) || isStreamAccess (inst.op))
                                    && inst.a == loop.induction
                                    && inst.b != loop.induction
                                    && inst.c != loop.induction;

                if (! indexOnly)
                    return false;
            }

            if (block.termCond == loop.induction && static_cast<int> (b) != header)
                return false;
        }

        return true;
    }

    /** Finds the conversions of the loop variable to float: `float (i)` and
        `float (i + c)`, which widen to a vector counting up from the scalar.

        Only for a constant bound, where every value involved is far below
        2^24: there `float (i + c + k)` and `float (i + c) + k` are the same
        number, so the widened loop rounds like the scalar one.
    */
    void findInductionRamps()
    {
        const auto& insts = fn.blocks[static_cast<size_t> (body)].insts;

        rampOffset.resize (insts.size());
        isRampOffset.assign (insts.size(), false);

        constexpr int largestExactCount = 1 << 20;

        if (! fn.vectorRampAvailable || loop.bound.kind != YdspLoopBoundKind::constant
            || start < -largestExactCount || loop.bound.constant > largestExactCount)
            return;

        const auto isFloat32Conversion = [&] (const YdspIrInst& inst, int source)
        {
            return inst.op == YdspIrOp::itof && inst.a == source
                && fn.valueTypes[static_cast<size_t> (inst.result)] == YdspValueType::float32Type;
        };

        // The offset value may feed nothing but float32 conversions: any other
        // reader would see one value per vector instead of one per element.
        const auto convertsOnly = [&] (int value, size_t definedAt)
        {
            const auto v = static_cast<size_t> (value);

            if (defsInBody[v] != 1 || defsElsewhere[v] != 0 || usesElsewhere[v] != 0)
                return false;

            for (size_t k = 0; k < insts.size(); ++k)
            {
                const auto& inst = insts[k];

                if (inst.a != value && inst.b != value && inst.c != value)
                    continue;

                if (k < definedAt || ! isFloat32Conversion (inst, value))
                    return false;
            }

            return true;
        };

        for (size_t j = 0; j < insts.size(); ++j)
        {
            const auto& inst = insts[j];

            if (static_cast<int> (j) == incrementIndex || inst.result < 0)
                continue;

            if (isFloat32Conversion (inst, loop.induction))
            {
                rampOffset[j] = 0;
                continue;
            }

            int offset = 0;

            const bool offsetsInduction = (inst.op == YdspIrOp::addI && inst.a == loop.induction && readConstantInt (inst.b, offset))
                                       || (inst.op == YdspIrOp::addI && inst.b == loop.induction && readConstantInt (inst.a, offset))
                                       || (inst.op == YdspIrOp::subI && inst.a == loop.induction && readConstantInt (inst.b, offset));

            if (! offsetsInduction || offset < -largestExactCount || offset > largestExactCount || ! convertsOnly (inst.result, j))
                continue;

            isRampOffset[j] = true;

            for (size_t k = j + 1; k < insts.size(); ++k)
                if (isFloat32Conversion (insts[k], inst.result))
                    rampOffset[k] = inst.op == YdspIrOp::subI ? -offset : offset;
        }
    }

    /** Recognizes `idx = base + induction` (with loop-invariant `base`) used
        exclusively as the element index of stream and state array accesses
        inside the loop body: those widen like accesses at the loop variable.
        So do state array accesses at `idx = induction - constant`. */
    void findIndexOffsets()
    {
        const auto& insts = fn.blocks[static_cast<size_t> (body)].insts;

        isIndexOffset.assign (insts.size(), false);
        isIndexOffsetValue.assign (static_cast<size_t> (numValues), false);
        indexOffsetBase.assign (static_cast<size_t> (numValues), -1);
        constantIndexOffset.assign (static_cast<size_t> (numValues), std::nullopt);

        for (size_t j = 0; j < insts.size(); ++j)
        {
            const auto& inst = insts[j];

            if (static_cast<int> (j) == incrementIndex || inst.result < 0)
                continue;

            const bool subtracts = inst.op == YdspIrOp::subI;

            if ((inst.op != YdspIrOp::addI && ! subtracts) || inst.saturatingIntegerArithmetic)
                continue;

            if (fn.valueTypes[static_cast<size_t> (inst.result)] != YdspValueType::int32Type)
                continue;

            int base = -1;

            if (inst.a == loop.induction && isLoopInvariant (inst.b))
                base = inst.b;
            else if (! subtracts && inst.b == loop.induction && isLoopInvariant (inst.a))
                base = inst.a;

            int constant = 0;
            const bool isConstant = readConstantInt (base, constant);

            if (base < 0 || (subtracts && ! isConstant))
                continue;

            const auto value = static_cast<size_t> (inst.result);

            if (defsInBody[value] != 1 || defsElsewhere[value] != 0 || usesElsewhere[value] != 0)
                continue;

            if (fn.blocks[static_cast<size_t> (body)].termCond == inst.result)
                continue;

            bool onlyIndexes = false;

            for (size_t k = 0; k < insts.size(); ++k)
            {
                const auto& use = insts[k];
                bool readsValue = false;

                forEachValueOperand (use, [&] (int operand)
                {
                    if (operand == inst.result)
                        readsValue = true;
                });

                if (! readsValue)
                    continue;

                if (k <= j
                    || ! (isStateArrayAccess (use.op) || (isStreamAccess (use.op) && ! subtracts))
                    || use.a != inst.result
                    || use.b == inst.result
                    || use.c == inst.result)
                {
                    onlyIndexes = false;
                    break;
                }

                onlyIndexes = true;
            }

            if (! onlyIndexes)
                continue;

            isIndexOffset[j] = true;
            isIndexOffsetValue[value] = true;
            indexOffsetBase[value] = base;

            if (isConstant)
                constantIndexOffset[value] = subtracts ? -static_cast<int64> (constant) : constant;
        }
    }

    /** Recognize only complete pairs. The scaled indices stay scalar, so
        every use must be an address or the +1 forming the other address. */
    bool findInterleavedAccesses()
    {
        if (loop.bound.kind != YdspLoopBoundKind::constant || start < 0 || lanes > 8)
            return true;

        const auto& insts = fn.blocks[static_cast<size_t> (body)].insts;
        std::map<int, int> channels;
        const auto isOddIndex = [this] (int base, int offset)
        {
            const auto it = interleavedIndex.find (base);
            int constant = 0;
            return it != interleavedIndex.end() && it->second == 0 && readConstantInt (offset, constant) && constant == 1;
        };

        for (size_t j = 0; j < insts.size(); ++j)
        {
            const auto& inst = insts[j];
            if (inst.op != YdspIrOp::mulI && inst.op != YdspIrOp::addI)
                continue;

            const auto result = static_cast<size_t> (inst.result);
            if (inst.result < 0 || defsInBody[result] != 1 || defsElsewhere[result] != 0 || usesElsewhere[result] != 0
                || fn.valueTypes[result] != YdspValueType::int32Type)
                continue;

            if (inst.op == YdspIrOp::mulI)
            {
                const auto scale = inst.a == loop.induction ? inst.b : inst.b == loop.induction ? inst.a : -1;
                int constant = 0;
                if (! readConstantInt (scale, constant) || constant != 2)
                    continue;
                interleavedIndex.emplace (inst.result, 0);
            }
            else if (isOddIndex (inst.a, inst.b) || isOddIndex (inst.b, inst.a))
                interleavedIndex.emplace (inst.result, 1);
            else
                continue;

            isIndexOffset[j] = true;
        }

        if (interleavedIndex.empty())
            return true;

        for (const auto& inst : insts)
        {
            if (interleavedIndex.contains (inst.result))
                continue;

            if (interleavedIndex.contains (inst.b) || interleavedIndex.contains (inst.c))
                return false;

            if (const auto it = interleavedIndex.find (inst.a); it != interleavedIndex.end())
            {
                if (inst.op != YdspIrOp::loadStateArrayF && inst.op != YdspIrOp::storeStateArrayF)
                    return false;
                channels[inst.memIndex] |= 1 << it->second;
            }
        }

        for (const auto& [base, mask] : channels)
            if (mask != 3 || ! std::any_of (fn.stateArrays.begin(), fn.stateArrays.end(), [&] (const auto& array)
                {
                    return array.type == YdspValueType::float32Type && array.base == base && loop.bound.constant <= array.length / 2;
                }))
                return false;

        return ! channels.empty();
    }

    /** Whether a value moves by one element per iteration, so that one packed
        access at it covers what the iterations of a vector access. */
    bool isElementIndex (int value) const
    {
        return value >= 0 && (value == loop.induction || isIndexOffsetValue[static_cast<size_t> (value)]);
    }

    /** Whether the widened body still reaches the elements of every array it
        writes in the order the scalar loop does.

        Each instruction runs all of its lanes before the next one starts, so an
        access may not touch what an instruction before it only reaches in one of
        the following `lanes - 1` iterations: `a[i] = a[i + 1]` can be widened,
        `a[i + 1] = a[i]` cannot. */
    bool keepsArrayAccessOrder() const
    {
        const auto& insts = fn.blocks[static_cast<size_t> (body)].insts;

        const auto keepsOrder = [this] (const YdspIrInst& first, const YdspIrInst& second)
        {
            const auto isFloat = [] (const YdspIrInst& inst)
            {
                return inst.op == YdspIrOp::loadStateArrayF || inst.op == YdspIrOp::storeStateArrayF;
            };

            const bool onlyReads = first.result >= 0 && second.result >= 0;

            if (first.memIndex != second.memIndex || isFloat (first) != isFloat (second) || onlyReads)
                return true;

            // Delay the first store only when its partner is the sole other access.
            if (interleavedIndex.contains (first.a) && interleavedIndex.contains (second.a))
                return first.op == YdspIrOp::storeStateArrayF && second.op == YdspIrOp::storeStateArrayF
                    && interleavedIndex.at (first.a) != interleavedIndex.at (second.a);

            if (! isElementIndex (first.a) || ! isElementIndex (second.a))
                return false;

            if (first.a == second.a)
                return true;

            const auto from = first.a == loop.induction ? 0 : constantIndexOffset[static_cast<size_t> (first.a)];
            const auto to = second.a == loop.induction ? 0 : constantIndexOffset[static_cast<size_t> (second.a)];

            return from.has_value() && to.has_value() && (*to <= *from || *to - *from >= lanes);
        };

        for (size_t second = 0; second < insts.size(); ++second)
            if (isStateArrayAccess (insts[second].op))
                for (size_t first = 0; first < second; ++first)
                    if (isStateArrayAccess (insts[first].op) && ! keepsOrder (insts[first], insts[second]))
                        return false;

        return true;
    }

    bool findReductions()
    {
        const auto& insts = fn.blocks[static_cast<size_t> (body)].insts;

        for (size_t j = 0; j < insts.size(); ++j)
        {
            const auto& move = insts[j];

            if (move.op == YdspIrOp::movI && move.result >= 0 && move.result != loop.induction && defsElsewhere[move.result])
                return false;

            if (move.op != YdspIrOp::movF || move.result < 0)
                continue;

            const auto accumulator = static_cast<size_t> (move.result);

            if (defsElsewhere[accumulator] == 0 && usesElsewhere[accumulator] == 0)
                continue;

            if (defsElsewhere[accumulator] == 0 || defsInBody[accumulator] != 1)
                return false;

            if (fn.valueTypes[accumulator] != YdspValueType::float32Type)
                return false;

            int addIndex = -1;

            for (size_t k = j; k-- > 0;)
            {
                if (insts[k].result == move.a)
                {
                    addIndex = static_cast<int> (k);
                    break;
                }
            }

            if (addIndex < 0)
                return false;

            const auto& add = insts[static_cast<size_t> (addIndex)];

            // A subtractive dot product accumulates negative terms. The
            // reverse subtraction instead negates the seed on every iteration.
            if (add.op != YdspIrOp::addF && ! (add.op == YdspIrOp::subF && add.a == move.result))
                return false;

            const auto sum = static_cast<size_t> (add.result);

            if (defsInBody[sum] != 1 || defsElsewhere[sum] != 0
                || usesInBody[sum] != 1 || usesElsewhere[sum] != 0)
                return false;

            if (usesInBody[accumulator] != 1)
                return false;

            const auto addend = add.a == move.result ? add.b
                              : add.b == move.result ? add.a
                                                     : -1;

            if (addend < 0 || addend == move.result)
                return false;

            if (fn.valueTypes[static_cast<size_t> (addend)] != YdspValueType::float32Type
                || fn.valueTypes[sum] != YdspValueType::float32Type)
                return false;

            reductions.push_back ({ move.result, addIndex, static_cast<int> (j), addend, -1 });
        }

        return true;
    }

    struct AffineUpdate
    {
        int state = -1, product = -1, sum = -1;
        int scale = -1, addend = -1;
    };

    struct Delay
    {
        int state = -1, signal = -1;
    };

    bool hasRecurrence() const noexcept
    {
        return scan.state >= 0 || counter.state >= 0 || delay.state >= 0;
    }

    bool carries (int v) const noexcept
    {
        return v >= 0 && (v == scan.state || v == delay.state || v == counter.state);
    }

    // Match the back edges, not the expression consuming their results.
    bool findRecurrences()
    {
        using Op = YdspIrOp;

        if (! fn.fastMath || ! fn.isSampleMode || lanes != 4 || ! reductions.empty()
            || loop.bound.kind != YdspLoopBoundKind::blockSize || start != 0)
            return false;

        const auto& entry = fn.blocks[preheader];
        if (entry.term != YdspIrTerm::fallthrough && ! (entry.term == YdspIrTerm::branch && entry.termTarget == header))
            return false;

        const auto& ops = fn.blocks[body].insts;
        std::vector<int> def (numValues, -1), firstUse (numValues, -1);
        for (int i = 0; i < static_cast<int> (ops.size()); ++i)
        {
            const auto& op = ops[i];
            if (op.keepsOrder || op.keepsSeparateRounding || isStateArrayAccess (op.op)
                || op.op == Op::floorF || op.op == Op::ceilF || op.op == Op::rintF || op.op == Op::ftoi)
                return false;
            if (op.result >= 0)
                def[op.result] = i;
            forEachValueOperand (op, [&] (int v)
            {
                if (firstUse[v] < 0)
                    firstUse[v] = i;
            });
        }
        for (const auto& op : ops)
        {
            const int v = op.result;
            if (v < 0 || v == loop.induction || ! defsElsewhere[v])
                continue;
            if ((op.op != Op::movF && op.op != Op::movI)
                || defsInBody[v] != 1 || usesInBody[v] != 1 || firstUse[v] < 0 || firstUse[v] >= def[v]
                || fn.laneCountOf (v) != 1 || definedInHeader[v]
                || op.a < 0 || defsElsewhere[op.a] || def[op.a] < 0 || def[op.a] >= def[v])
                return false;

            const bool floating = op.op == Op::movF && fn.valueTypes[v] == YdspValueType::float32Type;
            if (floating && def[op.a] < firstUse[v] && delay.state < 0)
            {
                delay = { v, op.a };
                continue;
            }

            const auto& mul = ops[firstUse[v]];
            const auto& add = ops[def[op.a]];
            if (mul.op != (floating ? Op::mulF : Op::mulI) || add.op != (floating ? Op::addF : Op::addI)
                || mul.result < 0 || usesInBody[mul.result] != 1 || firstUse[v] >= def[op.a]
                || (add.a != mul.result && add.b != mul.result))
                return false;
            const int scale = mul.a == v ? mul.b : mul.a;
            const int addend = add.a == mul.result ? add.b : add.a;
            if (scale < 0 || addend < 0 || fn.valueTypes[scale] != fn.valueTypes[v] || fn.valueTypes[addend] != fn.valueTypes[v])
                return false;
            if (floating)
            {
                if (scan.state >= 0 || ! isLoopInvariant (scale) || def[addend] < 0
                    || defsElsewhere[addend] || def[addend] >= def[op.a])
                    return false;
                scan = { v, mul.result, op.a, scale, addend };
            }
            else
            {
                // Only wrapping arithmetic obeys the jump-ahead identity.
                if (op.op != Op::movI || fn.valueTypes[v] != YdspValueType::int32Type || counter.state >= 0
                    || mul.saturatingIntegerArithmetic || add.saturatingIntegerArithmetic
                    || ! readConstantInt (scale, counterMultiplier) || ! readConstantInt (addend, counterIncrement))
                    return false;
                counter = { v, mul.result, op.a, scale, addend };
            }
        }
        return hasRecurrence();
    }

    bool recurrencesPayOff() const
    {
        if ((scan.state >= 0 && ! isVector[scan.addend]) || (delay.state >= 0 && ! isVector[delay.signal]))
            return false;

        // Extra operations per group over straight widening: slides, partial
        // sums and history updates, including the last lane for the tail.
        const int overhead = (scan.state >= 0 ? 12 : 0) + (delay.state >= 0 ? 3 : 0) + (counter.state >= 0 ? 4 : 0);
        int saved = 0;
        const auto& ops = fn.blocks[body].insts;
        for (size_t i = 0; i < ops.size(); ++i)
            if (widened[i] && ops[i].result >= 0 && ! carries (ops[i].result) && ! isStreamAccess (ops[i].op))
                saved += lanes - 1;
        return saved > overhead;
    }

    bool classifyBody()
    {
        const auto& insts = fn.blocks[static_cast<size_t> (body)].insts;

        isVector.assign (static_cast<size_t> (numValues), false);
        widened.assign (insts.size(), false);

        for (int v : { scan.state, delay.state, counter.state })
            if (v >= 0)
                isVector[v] = true;

        for (size_t j = 0; j < insts.size(); ++j)
        {
            const auto& inst = insts[j];

            if (static_cast<int> (j) == incrementIndex || static_cast<int> (j) == inductionMoveIndex)
                continue;

            if (const auto* reduction = reductionAt (static_cast<int> (j)))
            {
                if (reduction->addIndex == static_cast<int> (j))
                {
                    widened[j] = true;
                    isVector[static_cast<size_t> (inst.result)] = true;
                }

                continue;
            }

            if (rampOffset[j])
            {
                widened[j] = true;
                isVector[static_cast<size_t> (inst.result)] = true;
                continue;
            }

            if (isIndexOffset[j])
                continue;

            switch (inst.op)
            {
                case YdspIrOp::eqF:
                case YdspIrOp::neF:
                case YdspIrOp::ltF:
                case YdspIrOp::leF:
                case YdspIrOp::gtF:
                case YdspIrOp::geF:
                {
                    bool readsVector = false;

                    forEachValueOperand (inst, [&] (int value)
                    {
                        readsVector = readsVector || isVector[static_cast<size_t> (value)];
                    });

                    if (! readsVector)
                        break;

                    if (inst.result < 0 || inst.a < 0 || inst.b < 0
                        || fn.valueTypes[static_cast<size_t> (inst.result)] != YdspValueType::boolType
                        || fn.valueTypes[static_cast<size_t> (inst.a)] != YdspValueType::float32Type
                        || fn.valueTypes[static_cast<size_t> (inst.b)] != YdspValueType::float32Type)
                        return fail (YdspVectorizationReason::unsupportedWidenedType);

                    widened[j] = true;
                    isVector[static_cast<size_t> (inst.result)] = true;
                    break;
                }

                case YdspIrOp::eqI:
                case YdspIrOp::neI:
                case YdspIrOp::ltI:
                case YdspIrOp::leI:
                case YdspIrOp::gtI:
                case YdspIrOp::geI:
                {
                    bool readsVector = false;

                    forEachValueOperand (inst, [&] (int value)
                    {
                        readsVector = readsVector || isVector[static_cast<size_t> (value)];
                    });

                    if (! readsVector)
                        break;

                    if (inst.result < 0 || inst.a < 0 || inst.b < 0
                        || fn.valueTypes[static_cast<size_t> (inst.result)] != YdspValueType::boolType
                        || fn.valueTypes[static_cast<size_t> (inst.a)] != YdspValueType::int32Type
                        || fn.valueTypes[static_cast<size_t> (inst.b)] != YdspValueType::int32Type)
                        return fail (YdspVectorizationReason::unsupportedWidenedType);

                    widened[j] = true;
                    isVector[static_cast<size_t> (inst.result)] = true;
                    break;
                }

                case YdspIrOp::andB:
                case YdspIrOp::orB:
                case YdspIrOp::notB:
                case YdspIrOp::movB:
                {
                    bool readsVector = false;

                    forEachValueOperand (inst, [&] (int value)
                    {
                        readsVector = readsVector || isVector[static_cast<size_t> (value)];
                    });

                    if (! readsVector)
                        break;

                    bool allVectorBool = inst.result >= 0
                                      && fn.valueTypes[static_cast<size_t> (inst.result)] == YdspValueType::boolType;

                    forEachValueOperand (inst, [&] (int value)
                    {
                        if (! isVector[static_cast<size_t> (value)]
                            || fn.valueTypes[static_cast<size_t> (value)] != YdspValueType::boolType)
                            allVectorBool = false;
                    });

                    if (! allVectorBool)
                        return fail (YdspVectorizationReason::unsupportedWidenedType);

                    widened[j] = true;
                    isVector[static_cast<size_t> (inst.result)] = true;
                    break;
                }

                case YdspIrOp::itof:
                {
                    if (inst.a < 0 || ! isVector[static_cast<size_t> (inst.a)])
                        break;

                    if (inst.result < 0
                        || fn.valueTypes[static_cast<size_t> (inst.a)] != YdspValueType::int32Type
                        || fn.valueTypes[static_cast<size_t> (inst.result)] != YdspValueType::float32Type)
                        return fail (YdspVectorizationReason::unsupportedWidenedType);

                    widened[j] = true;
                    isVector[static_cast<size_t> (inst.result)] = true;
                    break;
                }

                case YdspIrOp::ftoi:
                {
                    if (inst.a < 0 || ! isVector[static_cast<size_t> (inst.a)])
                        break;

                    if (inst.result < 0
                        || fn.valueTypes[static_cast<size_t> (inst.a)] != YdspValueType::float32Type
                        || fn.valueTypes[static_cast<size_t> (inst.result)] != YdspValueType::int32Type)
                        return fail (YdspVectorizationReason::unsupportedWidenedType);

                    widened[j] = true;
                    isVector[static_cast<size_t> (inst.result)] = true;
                    break;
                }

                case YdspIrOp::selectB:
                {
                    bool readsVector = false;

                    forEachValueOperand (inst, [&] (int value)
                    {
                        readsVector = readsVector || isVector[static_cast<size_t> (value)];
                    });

                    if (! readsVector)
                        break;

                    if (inst.result < 0 || inst.a < 0 || inst.b < 0 || inst.c < 0
                        || ! isVector[static_cast<size_t> (inst.a)])
                        return fail (YdspVectorizationReason::unsupportedWidenedType);

                    const auto resultType = fn.valueTypes[static_cast<size_t> (inst.result)];

                    if ((resultType != YdspValueType::float32Type && resultType != YdspValueType::int32Type)
                        || fn.valueTypes[static_cast<size_t> (inst.b)] != resultType
                        || fn.valueTypes[static_cast<size_t> (inst.c)] != resultType)
                        return fail (YdspVectorizationReason::unsupportedWidenedType);

                    widened[j] = true;
                    isVector[static_cast<size_t> (inst.result)] = true;
                    break;
                }

                case YdspIrOp::loadStateArrayF:
                {
                    if (isElementIndex (inst.a) || interleavedIndex.contains (inst.a))
                    {
                        if (fn.valueTypes[static_cast<size_t> (inst.result)] != YdspValueType::float32Type)
                            return fail (YdspVectorizationReason::unsupportedWidenedType);

                        widened[j] = true;
                        isVector[static_cast<size_t> (inst.result)] = true;
                        ++widenedAccessCount;
                    }
                    else if (! isLoopInvariant (inst.a))
                    {
                        return fail (YdspVectorizationReason::indirectAccess);
                    }

                    break;
                }

                case YdspIrOp::storeStateArrayF:
                {
                    if (! isElementIndex (inst.a) && ! interleavedIndex.contains (inst.a))
                        return fail (YdspVectorizationReason::indirectAccess);

                    if (inst.b < 0 || fn.valueTypes[static_cast<size_t> (inst.b)] != YdspValueType::float32Type)
                        return fail (YdspVectorizationReason::unsupportedWidenedType);

                    widened[j] = true;
                    ++widenedAccessCount;
                    break;
                }

                case YdspIrOp::loadStateArrayI:
                {
                    if (isElementIndex (inst.a))
                    {
                        if (fn.valueTypes[static_cast<size_t> (inst.result)] != YdspValueType::int32Type)
                            return fail (YdspVectorizationReason::unsupportedWidenedType);

                        widened[j] = true;
                        isVector[static_cast<size_t> (inst.result)] = true;
                        ++widenedAccessCount;
                    }
                    else if (! isLoopInvariant (inst.a))
                    {
                        return fail (YdspVectorizationReason::indirectAccess);
                    }

                    break;
                }

                case YdspIrOp::storeStateArrayI:
                {
                    if (! isElementIndex (inst.a))
                        return fail (YdspVectorizationReason::indirectAccess);

                    if (inst.b < 0 || fn.valueTypes[static_cast<size_t> (inst.b)] != YdspValueType::int32Type)
                        return fail (YdspVectorizationReason::unsupportedWidenedType);

                    widened[j] = true;
                    ++widenedAccessCount;
                    break;
                }

                case YdspIrOp::loadInput:
                case YdspIrOp::loadOutput:
                {
                    if (isElementIndex (inst.a))
                    {
                        if (fn.valueTypes[static_cast<size_t> (inst.result)] != YdspValueType::float32Type)
                            return fail (YdspVectorizationReason::unsupportedWidenedType);

                        widened[j] = true;
                        isVector[static_cast<size_t> (inst.result)] = true;
                        hasStreamAccess = true;
                        ++widenedAccessCount;
                    }
                    else if (! isLoopInvariant (inst.a))
                    {
                        return fail (YdspVectorizationReason::indirectAccess);
                    }

                    break;
                }

                case YdspIrOp::storeOutput:
                {
                    if (! isElementIndex (inst.a))
                        return fail (YdspVectorizationReason::invariantStreamStore);

                    if (inst.b < 0 || fn.valueTypes[static_cast<size_t> (inst.b)] != YdspValueType::float32Type)
                        return fail (YdspVectorizationReason::unsupportedWidenedType);

                    widened[j] = true;
                    hasStreamAccess = true;
                    ++widenedAccessCount;
                    break;
                }

                case YdspIrOp::storeStateF:
                case YdspIrOp::storeStateI:
                case YdspIrOp::storeParam:
                case YdspIrOp::storeParamOut:
                case YdspIrOp::storeEventFieldF:
                case YdspIrOp::storeEventFieldI:
                case YdspIrOp::fft:
                case YdspIrOp::ifft:
                    return fail (YdspVectorizationReason::stateWriteInBody);

                case YdspIrOp::traceInt:
                case YdspIrOp::traceFloat:
                case YdspIrOp::traceCommit:
                    return fail (YdspVectorizationReason::traceInBody);

                case YdspIrOp::emitEvent:
                    return fail (YdspVectorizationReason::emitInBody);

                default:
                {
                    bool readsVector = false;

                    forEachValueOperand (inst, [&] (int value)
                    {
                        if (isVector[static_cast<size_t> (value)])
                            readsVector = true;
                    });

                    if (! readsVector)
                        break;

                    if (isPackedIntOp (inst.op))
                    {
                        if (inst.result < 0 || fn.valueTypes[static_cast<size_t> (inst.result)] != YdspValueType::int32Type)
                            return fail (YdspVectorizationReason::unsupportedWidenedType);

                        bool operandsAreInt32 = true;

                        forEachValueOperand (inst, [&] (int value)
                        {
                            if (fn.valueTypes[static_cast<size_t> (value)] != YdspValueType::int32Type)
                                operandsAreInt32 = false;
                        });

                        if (! operandsAreInt32)
                            return fail (YdspVectorizationReason::unsupportedWidenedType);

                        widened[j] = true;
                        isVector[static_cast<size_t> (inst.result)] = true;
                        break;
                    }

                    if (! isPackedFloatOp (inst.op, fn.vectorMathEnabled, fn.packedFmaAvailable, fn.fastMath) || inst.result < 0)
                        return fail (YdspVectorizationReason::unsupportedWidenedOp);

                    if (fn.valueTypes[static_cast<size_t> (inst.result)] != YdspValueType::float32Type)
                        return fail (YdspVectorizationReason::unsupportedWidenedType);

                    bool operandsAreFloat32 = true;

                    forEachValueOperand (inst, [&] (int value)
                    {
                        if (fn.valueTypes[static_cast<size_t> (value)] != YdspValueType::float32Type)
                            operandsAreFloat32 = false;
                    });

                    if (! operandsAreFloat32)
                        return fail (YdspVectorizationReason::unsupportedWidenedType);

                    widened[j] = true;
                    isVector[static_cast<size_t> (inst.result)] = true;
                    break;
                }
            }
        }

        return true;
    }

    bool checkSingleDefinitionAndLiveOut() const
    {
        for (const auto& inst : fn.blocks[static_cast<size_t> (body)].insts)
        {
            if (inst.result < 0)
                continue;

            const auto result = static_cast<size_t> (inst.result);

            if (defsInBody[result] != 1)
                return false;

            if (inst.result == loop.induction || isReductionAccumulator (inst.result) || carries (inst.result))
                continue;

            if (defsElsewhere[result] != 0 || usesElsewhere[result] != 0)
                return false;
        }

        for (const auto& inst : fn.blocks[static_cast<size_t> (body)].insts)
        {
            bool available = true;

            forEachValueOperand (inst, [&] (int value)
            {
                if (defsInBody[static_cast<size_t> (value)] == 0
                    && definedInHeader[static_cast<size_t> (value)])
                    available = false;
            });

            if (! available)
                return false;
        }

        return true;
    }

    bool isLoopInvariant (int value) const
    {
        return value >= 0
            && value < numValues
            && value != loop.induction
            && defsInBody[static_cast<size_t> (value)] == 0;
    }

    //==============================================================================
    // Rewrite

    const Reduction* reductionAt (int bodyIndex) const
    {
        for (const auto& reduction : reductions)
        {
            if (reduction.addIndex == bodyIndex || reduction.moveIndex == bodyIndex)
                return &reduction;
        }

        return nullptr;
    }

    bool isReductionAccumulator (int value) const
    {
        for (const auto& reduction : reductions)
        {
            if (reduction.accumulator == value)
                return true;
        }

        return false;
    }

    int newValue (YdspValueType type, int laneCount)
    {
        const auto id = static_cast<int> (fn.valueTypes.size());

        fn.valueTypes.push_back (type);
        fn.valueLanes.push_back (laneCount);

        return id;
    }

    void planHoisting (const std::vector<YdspIrInst>& insts)
    {
        hoistToPreheader.assign (insts.size(), false);
        valueHoisted.assign (static_cast<size_t> (numValues), false);

        for (size_t j = 0; j < insts.size(); ++j)
        {
            const auto& inst = insts[j];

            if (widened[j]
                || static_cast<int> (j) == incrementIndex
                || static_cast<int> (j) == inductionMoveIndex
                || reductionAt (static_cast<int> (j)) != nullptr)
                continue;

            if (inst.result < 0)
                continue;

            // An element the body never writes - a coefficient table - is read
            // once, ahead of the loop. One it does write must be read in place.
            const bool isArrayLoad = inst.op == YdspIrOp::loadStateArrayF || inst.op == YdspIrOp::loadStateArrayI;

            if (isArrayLoad && std::any_of (insts.begin(), insts.end(), [&inst] (const YdspIrInst& other)
                {
                    return other.memIndex == inst.memIndex
                        && other.op == (inst.op == YdspIrOp::loadStateArrayF ? YdspIrOp::storeStateArrayF : YdspIrOp::storeStateArrayI);
                }))
                continue;

            bool operandsReady = true;

            forEachValueOperand (inst, [&] (int value)
            {
                if (defsInBody[static_cast<size_t> (value)] > 0 && ! valueHoisted[static_cast<size_t> (value)])
                    operandsReady = false;
            });

            if (! operandsReady)
                continue;

            hoistToPreheader[j] = true;
            valueHoisted[static_cast<size_t> (inst.result)] = true;
        }
    }

    void rewrite()
    {
        if (fn.valueLanes.size() < fn.valueTypes.size())
            fn.valueLanes.resize (fn.valueTypes.size(), 1);

        auto& preheaderInsts = fn.blocks[static_cast<size_t> (preheader)].insts;
        auto& bodyInsts = fn.blocks[static_cast<size_t> (body)].insts;

        const auto oldBody = bodyInsts;

        planHoisting (oldBody);

        const auto step = newValue (YdspValueType::int32Type, 1);
        preheaderInsts.push_back ({ YdspIrOp::constI, step, -1, -1, -1, -1, 0.0, lanes });

        if (fn.fastMath && ! reductions.empty())
        {
            const auto zero = newValue (YdspValueType::float32Type, 1);
            preheaderInsts.push_back ({ YdspIrOp::constF, zero, -1, -1, -1, -1, 0.0 });

            for (auto& reduction : reductions)
            {
                reduction.vectorAcc = newValue (YdspValueType::float32Type, lanes);
                preheaderInsts.push_back ({ YdspIrOp::vsplat, reduction.vectorAcc, zero });
            }
        }

        std::vector<YdspIrInst> newBody;
        newBody.reserve (oldBody.size() + 4);
        int rampStep = -1;

        std::map<int, int> preheaderSplats;
        std::map<int, int> bodySplats;
        std::map<int, std::pair<int, int>> interleavedLoads;
        std::map<int, int> pendingStores;
        int packedBase = -1, packedNext = -1;
        int history = -1;
        if (delay.state >= 0)
        {
            history = newValue (YdspValueType::float32Type, lanes);
            preheaderInsts.push_back ({ YdspIrOp::vsplat, history, delay.state });
        }

        const auto splatOf = [&] (int scalar)
        {
            if (scalar < 0 || scalar >= numValues)
                return scalar;

            if (scalar == delay.state)
            {
                const int previous = newValue (YdspValueType::float32Type, lanes);
                newBody.push_back ({ YdspIrOp::vslideF, previous, history, delay.signal });
                return previous;
            }

            if (isVector[static_cast<size_t> (scalar)])
                return scalar;

            const bool definedInBody = defsInBody[static_cast<size_t> (scalar)] > 0
                                    && ! valueHoisted[static_cast<size_t> (scalar)];

            auto& cache = definedInBody ? bodySplats : preheaderSplats;

            if (const auto existing = cache.find (scalar); existing != cache.end())
                return existing->second;

            const auto splat = newValue (fn.valueTypes[static_cast<size_t> (scalar)], lanes);

            if (definedInBody)
                newBody.push_back ({ YdspIrOp::vsplat, splat, scalar });
            else
                preheaderInsts.push_back ({ YdspIrOp::vsplat, splat, scalar });

            cache[scalar] = splat;
            return splat;
        };

        int sequence = -1, jump = -1, offset = -1;
        if (counter.state >= 0)
        {
            using Op = YdspIrOp;
            constexpr auto integer = YdspValueType::int32Type;
            constexpr auto real = YdspValueType::float32Type;
            const auto constant = [&] (uint32 v)
            {
                const int id = newValue (integer, 1);
                preheaderInsts.push_back ({ Op::constI, id, -1, -1, -1, -1, 0.0, static_cast<int32> (v) });
                return id;
            };
            // Seed consecutive lanes once. Each lane then skips four steps.
            uint32 a = 1, b = 0;
            int packed = -1;
            for (int i = 0; i < lanes; ++i)
            {
                a *= static_cast<uint32> (counterMultiplier);
                b = b * static_cast<uint32> (counterMultiplier) + static_cast<uint32> (counterIncrement);
                const int product = newValue (integer, 1), seed = newValue (integer, 1);
                const int bits = newValue (real, 1), next = newValue (real, lanes);
                preheaderInsts.push_back ({ Op::mulI, product, counter.state, constant (a) });
                preheaderInsts.push_back ({ Op::addI, seed, product, constant (b) });
                preheaderInsts.push_back ({ Op::bitcastItoF, bits, seed });
                preheaderInsts.push_back ({ Op::vinsertF, next, packed, bits, -1, i });
                packed = next;
            }
            sequence = newValue (integer, lanes);
            jump = newValue (integer, lanes);
            offset = newValue (integer, lanes);
            preheaderInsts.push_back ({ Op::bitcastFtoI, sequence, packed });
            preheaderInsts.push_back ({ Op::vsplat, jump, constant (a) });
            preheaderInsts.push_back ({ Op::vsplat, offset, constant (b) });
        }

        const auto isSplatOperand = [this] (int value)
        {
            if (value < 0)
                return false;

            const auto type = fn.valueTypes[static_cast<size_t> (value)];
            return isFloatValueType (type) || type == YdspValueType::int32Type;
        };

        for (size_t j = 0; j < oldBody.size(); ++j)
        {
            auto inst = oldBody[j];

            if (isRampOffset[j] || interleavedIndex.contains (inst.result))
                continue;

            if (hoistToPreheader[j])
            {
                preheaderInsts.push_back (inst);
                continue;
            }

            if (static_cast<int> (j) == incrementIndex)
            {
                inst.b = step;
                newBody.push_back (inst);
                continue;
            }

            if (inst.result >= 0)
            {
                using Op = YdspIrOp;
                constexpr auto real = YdspValueType::float32Type;
                const int v = inst.result;
                if (v == scan.product || v == counter.product)
                    continue;
                if (v == counter.sum)
                {
                    fn.valueLanes[v] = lanes;
                    newBody.push_back ({ Op::movI, v, sequence });
                    continue;
                }
                if (v == counter.state)
                {
                    const int bits = newValue (real, lanes), last = newValue (real, 1);
                    const int scaled = newValue (YdspValueType::int32Type, lanes);
                    newBody.push_back ({ Op::bitcastItoF, bits, sequence });
                    newBody.push_back ({ Op::vextractF, last, bits, -1, -1, lanes - 1 });
                    newBody.push_back ({ Op::bitcastFtoI, v, last });
                    newBody.push_back ({ Op::mulI, scaled, sequence, jump });
                    newBody.push_back ({ Op::addI, sequence, scaled, offset });
                    continue;
                }
                if (v == delay.state || v == scan.state)
                {
                    if (v == delay.state)
                        newBody.push_back ({ Op::movF, history, inst.a });
                    newBody.push_back ({ Op::vextractF, v, inst.a, -1, -1, lanes - 1 });
                    continue;
                }
                if (v == scan.sum)
                {
                    // y[n] = d[n] + p*d[n-1] + p^2*d[n-2] + p^3*d[n-3] + p^4*y[n-4].
                    // Only the last lane of each history carries the incoming state.
                    const int p = scan.scale;
                    const int square = newValue (real, 1), fourth = newValue (real, 1);
                    preheaderInsts.push_back ({ Op::mulF, square, p, p });
                    preheaderInsts.push_back ({ Op::mulF, fourth, square, square });
                    const int squares = newValue (real, lanes), fourths = newValue (real, lanes);
                    preheaderInsts.push_back ({ Op::vsplat, squares, square });
                    preheaderInsts.push_back ({ Op::vsplat, fourths, fourth });
                    const int prev = newValue (real, lanes), prevPairs = newValue (real, lanes), prevSum = newValue (real, lanes);
                    preheaderInsts.push_back ({ Op::vinsertF, prev, -1, scan.state, -1, lanes - 1 });
                    preheaderInsts.push_back ({ Op::movF, prevPairs, prev });
                    preheaderInsts.push_back ({ Op::movF, prevSum, prev });
                    const auto emit = [&] (Op op, int a, int b)
                    {
                        const int value = newValue (real, lanes);
                        newBody.push_back ({ op, value, a, b });
                        return value;
                    };
                    const int d = scan.addend;
                    const int pairs = emit (Op::addF, d, emit (Op::mulF, emit (Op::vslideF, prev, d), splatOf (p)));
                    const int lastPair = emit (Op::vslideF, prevPairs, prevPairs);
                    const int shifted = emit (Op::vslideF, lastPair, emit (Op::vslideF, prevPairs, pairs));
                    const int prefix = emit (Op::addF, pairs, emit (Op::mulF, shifted, squares));
                    const int carried = emit (Op::mulF, prevSum, fourths);
                    fn.valueLanes[v] = lanes;
                    newBody.push_back ({ Op::addF, v, prefix, carried });
                    newBody.push_back ({ Op::movF, prev, d });
                    newBody.push_back ({ Op::movF, prevPairs, pairs });
                    newBody.push_back ({ Op::movF, prevSum, v });
                    continue;
                }
            }

            if (const auto* reduction = reductionAt (static_cast<int> (j)))
            {
                if (reduction->addIndex == static_cast<int> (j))
                {
                    const int addends = splatOf (reduction->addend);
                    if (! fn.fastMath)
                    {
                        // Apply each term to the scalar seed in the original order.
                        int sum = reduction->accumulator;
                        for (int lane = 0; lane < lanes; ++lane)
                        {
                            const int term = newValue (YdspValueType::float32Type, 1);
                            const int next = lane + 1 == lanes ? inst.result : newValue (YdspValueType::float32Type, 1);
                            newBody.push_back ({ YdspIrOp::vextractF, term, addends, -1, -1, lane });
                            newBody.push_back ({ inst.op, next, sum, term });
                            sum = next;
                        }
                        continue;
                    }

                    inst.a = reduction->vectorAcc;
                    inst.b = addends;
                    fn.valueLanes[static_cast<size_t> (inst.result)] = lanes;
                }
                else if (fn.fastMath)
                {
                    inst.result = reduction->vectorAcc;
                }

                newBody.push_back (inst);
                continue;
            }

            if (! widened[j])
            {
                newBody.push_back (inst);
                continue;
            }

            if (rampOffset[j])
            {
                if (rampStep < 0)
                {
                    const auto stride = newValue (YdspValueType::float32Type, 1);
                    preheaderInsts.push_back ({ YdspIrOp::constF, stride, -1, -1, -1, -1, static_cast<double> (lanes) });
                    rampStep = newValue (YdspValueType::float32Type, lanes);
                    preheaderInsts.push_back ({ YdspIrOp::vsplat, rampStep, stride });
                }

                // Seed one vector early so the first add lands just past the scalar peel.
                const auto first = newValue (YdspValueType::float32Type, 1);
                const int seed = start + tail + *rampOffset[j] - lanes;
                preheaderInsts.push_back ({ YdspIrOp::constF, first, -1, -1, -1, -1, static_cast<double> (seed) });
                preheaderInsts.push_back ({ YdspIrOp::vrampF, inst.result, first });
                newBody.push_back ({ YdspIrOp::addF, inst.result, inst.result, rampStep });
                fn.valueLanes[static_cast<size_t> (inst.result)] = lanes;
                continue;
            }

            if (const auto channel = interleavedIndex.find (inst.a); channel != interleavedIndex.end())
            {
                if (packedBase < 0)
                {
                    packedBase = newValue (YdspValueType::int32Type, 1);
                    packedNext = newValue (YdspValueType::int32Type, 1);
                    newBody.push_back ({ YdspIrOp::addI, packedBase, loop.induction, loop.induction });
                    newBody.push_back ({ YdspIrOp::addI, packedNext, packedBase, step });
                }

                if (inst.op == YdspIrOp::storeStateArrayF)
                {
                    const auto value = splatOf (inst.b);
                    const auto [pending, first] = pendingStores.try_emplace (inst.memIndex, value);
                    if (first)
                        continue;

                    const auto even = channel->second == 0 ? value : pending->second;
                    const auto odd = channel->second == 1 ? value : pending->second;
                    for (int half = 0; half < 2; ++half)
                    {
                        const auto packed = newValue (YdspValueType::float32Type, lanes);
                        newBody.push_back ({ YdspIrOp::vinterleaveF, packed, even, odd, -1, half });
                        newBody.push_back ({ YdspIrOp::storeStateArrayF, -1, half == 0 ? packedBase : packedNext, packed, -1, inst.memIndex });
                    }
                    continue;
                }

                auto [it, first] = interleavedLoads.try_emplace (inst.memIndex);
                auto& [low, high] = it->second;
                if (first)
                {
                    low = newValue (YdspValueType::float32Type, lanes);
                    high = newValue (YdspValueType::float32Type, lanes);
                    newBody.push_back ({ YdspIrOp::loadStateArrayF, low, packedBase, -1, -1, inst.memIndex });
                    newBody.push_back ({ YdspIrOp::loadStateArrayF, high, packedNext, -1, -1, inst.memIndex });
                }
                inst = { YdspIrOp::vdeinterleaveF, inst.result, low, high, -1, channel->second };
            }
            else if (inst.op == YdspIrOp::storeStateArrayF || inst.op == YdspIrOp::storeStateArrayI || inst.op == YdspIrOp::storeOutput)
            {
                inst.b = splatOf (inst.b);
            }
            else if (inst.op == YdspIrOp::shlI || inst.op == YdspIrOp::shrI)
            {
                if (isSplatOperand (inst.a))
                    inst.a = splatOf (inst.a);
            }
            else if (inst.op != YdspIrOp::loadStateArrayF
                  && inst.op != YdspIrOp::loadStateArrayI
                  && inst.op != YdspIrOp::loadInput
                  && inst.op != YdspIrOp::loadOutput)
            {
                if (isSplatOperand (inst.a))
                    inst.a = splatOf (inst.a);

                if (isSplatOperand (inst.b))
                    inst.b = splatOf (inst.b);

                if (isSplatOperand (inst.c))
                    inst.c = splatOf (inst.c);
            }

            if (isFloatComparison (inst.op) || isIntComparison (inst.op))
            {
                if (isSplatOperand (inst.a))
                    inst.a = splatOf (inst.a);

                if (isSplatOperand (inst.b))
                    inst.b = splatOf (inst.b);
            }

            if (inst.result >= 0)
                fn.valueLanes[static_cast<size_t> (inst.result)] = lanes;

            newBody.push_back (inst);
        }

        bodyInsts = std::move (newBody);

        tailRemap.assign (static_cast<size_t> (numValues), -1);
        int foldBlock = exit;

        if (loop.bound.kind == YdspLoopBoundKind::constant && streamGuards.empty())
        {
            if (tail > 0)
                emitPeel (oldBody);
        }
        else
        {
            foldBlock = emitRuntimeEpilogue (oldBody);
        }

        if (! fn.fastMath)
            return;

        std::vector<YdspIrInst> reduceOnExit;

        for (const auto& reduction : reductions)
        {
            const auto reduced = newValue (YdspValueType::float32Type, 1);
            reduceOnExit.push_back ({ YdspIrOp::vreduceAddF, reduced, reduction.vectorAcc });

            const auto total = newValue (YdspValueType::float32Type, 1);
            reduceOnExit.push_back ({ YdspIrOp::addF, total, reduction.accumulator, reduced });
            reduceOnExit.push_back ({ YdspIrOp::movF, reduction.accumulator, total });
        }

        auto& exitInsts = fn.blocks[static_cast<size_t> (foldBlock)].insts;
        exitInsts.insert (exitInsts.begin(), reduceOnExit.begin(), reduceOnExit.end());
    }

    int tailId (int value)
    {
        if (value < 0)
            return -1;

        if (value == loop.induction || isReductionAccumulator (value) || carries (value))
            return value;

        const auto v = static_cast<size_t> (value);

        if (defsInBody[v] == 0 || valueHoisted[v])
            return value;

        auto& slot = tailRemap[v];

        if (slot < 0)
            slot = newValue (fn.valueTypes[v], 1);

        return slot;
    }

    void emitPeel (const std::vector<YdspIrInst>& oldBody)
    {
        auto& preheaderInsts = fn.blocks[static_cast<size_t> (preheader)].insts;

        const auto newStart = newValue (YdspValueType::int32Type, 1);
        bool rebased = false;

        for (size_t j = 0; j < preheaderInsts.size(); ++j)
        {
            if (preheaderInsts[j].op != YdspIrOp::movI || preheaderInsts[j].result != loop.induction)
                continue;

            preheaderInsts.insert (preheaderInsts.begin() + static_cast<ptrdiff_t> (j),
                                   YdspIrInst { YdspIrOp::constI, newStart, -1, -1, -1, -1, 0.0, start + tail });
            preheaderInsts[j + 1].a = newStart;
            rebased = true;
            break;
        }

        if (! rebased)
        {
            for (size_t b = 0; b < fn.blocks.size() && ! rebased; ++b)
            {
                if (static_cast<int> (b) == body)
                    continue;

                for (auto& inst : fn.blocks[b].insts)
                {
                    if (inst.result == loop.induction && inst.op == YdspIrOp::constI)
                    {
                        inst.ivalue = start + tail;
                        rebased = true;
                        break;
                    }
                }
            }
        }

        for (int k = 0; k < tail; ++k)
        {
            tailRemap.assign (static_cast<size_t> (numValues), -1);

            const auto index = newValue (YdspValueType::int32Type, 1);
            preheaderInsts.push_back ({ YdspIrOp::constI, index, -1, -1, -1, -1, 0.0, start + k });

            for (size_t j = 0; j < oldBody.size(); ++j)
            {
                if (static_cast<int> (j) == incrementIndex || static_cast<int> (j) == inductionMoveIndex || hoistToPreheader[j])
                    continue;

                auto inst = oldBody[j];

                if (inst.result == loop.induction)
                    continue;

                if (inst.result >= 0)
                    inst.result = tailId (inst.result);

                const auto replaceOperand = [&] (int operand) -> int
                {
                    return operand == loop.induction ? index : tailId (operand);
                };

                inst.a = replaceOperand (inst.a);
                inst.b = replaceOperand (inst.b);
                inst.c = replaceOperand (inst.c);

                preheaderInsts.push_back (inst);
            }
        }
    }

    /** Emits the test for collectStreamGuards' pairs and returns its bool
        value: true when two of the streams are different buffers less than one
        vector apart, in either direction.
    */
    /** Emits the run time test for stream buffers that overlap within one
        vector, and returns the boolean it leaves behind.

        Buffers whose addresses agree modulo the vector size are either the
        same buffer or at least one vector apart, which one pass over the
        addresses settles - the case of every host that hands out aligned
        buffers, or offsets them all alike to split a block. Only when they
        disagree does the pair by pair comparison run, in a block of its own
        that the preheader branches around. Two blocks are inserted ahead of
        the header for that: the comparison, and the new preheader.
    */
    int emitStreamOverlapTest()
    {
        const auto vectorBytes = static_cast<int64_t> (lanes) * 4;

        const auto emit = [this] (int block, YdspIrOp op, YdspValueType type, int a = -1, int b = -1, int64_t literal = 0, int slot = -1)
        {
            const auto result = newValue (type, 1);
            fn.blocks[static_cast<size_t> (block)].insts.push_back ({ op, result, a, b, -1, slot, 0.0, literal });
            return result;
        };

        const auto wide = YdspValueType::int64Type;
        const auto flag = YdspValueType::boolType;
        const int entry = preheader;

        std::vector<std::pair<StreamRef, int>> addresses;

        const auto addressOf = [&] (StreamRef stream)
        {
            for (const auto& [known, value] : addresses)
                if (known == stream)
                    return value;

            addresses.emplace_back (stream, emit (entry, stream.isInput ? YdspIrOp::loadInputAddress : YdspIrOp::loadOutputAddress, wide, -1, -1, 0, stream.slot));
            return addresses.back().second;
        };

        for (const auto& [first, second] : streamGuards)
        {
            addressOf (first);
            addressOf (second);
        }

        int differing = -1;

        for (size_t i = 1; i < addresses.size(); ++i)
        {
            const auto difference = emit (entry, YdspIrOp::xorI, wide, addresses[i].second, addresses[0].second);
            differing = differing < 0 ? difference : emit (entry, YdspIrOp::orI, wide, differing, difference);
        }

        const auto zero = emit (entry, YdspIrOp::constI, wide);
        const auto residues = emit (entry, YdspIrOp::andI, wide, differing, emit (entry, YdspIrOp::constI, wide, -1, -1, vectorBytes - 1));
        const auto misaligned = emit (entry, YdspIrOp::neI, flag, residues, zero);

        const auto overlap = newValue (flag, 1);
        fn.blocks[static_cast<size_t> (entry)].insts.push_back ({ YdspIrOp::constB, overlap });

        // entry -> [pairs] -> new preheader -> header
        const int pairs = header;

        fn.blocks.insert (fn.blocks.begin() + header, 2, YdspIrBlock {});

        for (auto& block : fn.blocks)
        {
            if (block.termTarget >= pairs)
                block.termTarget += 2;

            if (block.termTarget2 >= pairs)
                block.termTarget2 += 2;
        }

        for (auto& loopEntry : fn.loops)
        {
            if (loopEntry.headerBlock >= pairs)
                loopEntry.headerBlock += 2;

            if (loopEntry.exitBlock >= pairs)
                loopEntry.exitBlock += 2;
        }

        header += 2;
        body += 2;
        exit += 2;
        preheader = header - 1;

        auto& entryBlock = fn.blocks[static_cast<size_t> (entry)];
        entryBlock.term = YdspIrTerm::branchIf;
        entryBlock.termCond = misaligned;
        entryBlock.termTarget = pairs;
        entryBlock.termTarget2 = preheader;

        const auto bias = emit (pairs, YdspIrOp::constI, wide, -1, -1, vectorBytes - 1);
        const auto window = emit (pairs, YdspIrOp::constI, wide, -1, -1, 2 * vectorBytes - 1);

        int found = -1;

        for (const auto& [first, second] : streamGuards)
        {
            // 0 < |distance| < vectorBytes, the upper bound as one unsigned compare.
            const auto distance = emit (pairs, YdspIrOp::subI, wide, addressOf (first), addressOf (second));
            const auto withinVector = emit (pairs, YdspIrOp::ltUI, flag, emit (pairs, YdspIrOp::addI, wide, distance, bias), window);
            const auto pair = emit (pairs, YdspIrOp::andB, flag, withinVector, emit (pairs, YdspIrOp::neI, flag, distance, zero));

            found = found < 0 ? pair : emit (pairs, YdspIrOp::orB, flag, found, pair);
        }

        fn.blocks[static_cast<size_t> (pairs)].insts.push_back ({ YdspIrOp::movB, overlap, found });

        return overlap;
    }

    int emitRuntimeEpilogue (const std::vector<YdspIrInst>& oldBody)
    {
        const auto loopId = loop.id;
        const auto induction = loop.induction;

        int boundValue = -1;

        for (const auto& inst : fn.blocks[static_cast<size_t> (header)].insts)
            if (inst.op == YdspIrOp::ltI && inst.a == induction)
                boundValue = inst.b;

        // Looked up at each use: the overlap test below moves the preheader.
        const auto preheaderInstructions = [this]() -> std::vector<YdspIrInst>&
        {
            return fn.blocks[static_cast<size_t> (preheader)].insts;
        };

        int endValue = boundValue;
        int spanValue = boundValue;

        if (start > 0)
        {
            auto& preheaderInsts = preheaderInstructions();

            const auto startValue = newValue (YdspValueType::int32Type, 1);
            preheaderInsts.push_back ({ YdspIrOp::constI, startValue, -1, -1, -1, -1, 0.0, start });

            const auto empty = newValue (YdspValueType::boolType, 1);
            preheaderInsts.push_back ({ YdspIrOp::ltI, empty, boundValue, startValue });
            endValue = newValue (YdspValueType::int32Type, 1);
            preheaderInsts.push_back ({ YdspIrOp::selectB, endValue, empty, startValue, boundValue });

            // Clamp before subtracting so empty ranges cannot wrap into a
            // positive vector trip count, even for a negative runtime bound.
            spanValue = newValue (YdspValueType::int32Type, 1);
            preheaderInsts.push_back ({ YdspIrOp::subI, spanValue, endValue, startValue });
        }

        const auto tailValue = newValue (YdspValueType::int32Type, 1);

        if (loop.bound.kind == YdspLoopBoundKind::constant)
        {
            preheaderInstructions().push_back ({ YdspIrOp::constI, tailValue, -1, -1, -1, -1, 0.0, 0 });
        }
        else
        {
            const auto mask = newValue (YdspValueType::int32Type, 1);
            preheaderInstructions().push_back ({ YdspIrOp::constI, mask, -1, -1, -1, -1, 0.0, lanes - 1 });
            preheaderInstructions().push_back ({ YdspIrOp::andI, tailValue, spanValue, mask });
        }

        // Buffers that overlap leave the whole span to the scalar remainder:
        // the widened loop then runs no iteration at all.
        const auto scalarCount = streamGuards.empty() ? tailValue : newValue (YdspValueType::int32Type, 1);

        if (! streamGuards.empty())
        {
            const auto overlap = emitStreamOverlapTest();
            preheaderInstructions().push_back ({ YdspIrOp::selectB, scalarCount, overlap, spanValue, tailValue });
        }

        auto vectorN = newValue (YdspValueType::int32Type, 1);
        preheaderInstructions().push_back ({ YdspIrOp::subI, vectorN, endValue, scalarCount });
        if (scan.state >= 0)
        {
            const int limit = newValue (YdspValueType::float32Type, 1), magnitude = newValue (YdspValueType::float32Type, 1);
            const int stable = newValue (YdspValueType::boolType, 1), zero = newValue (YdspValueType::int32Type, 1);
            const int guarded = newValue (YdspValueType::int32Type, 1);
            auto& pre = preheaderInstructions();
            // Keep nearly undamped poles on the original sample recurrence.
            pre.push_back ({ YdspIrOp::constF, limit, -1, -1, -1, -1, 1.0 - 1.0 / 4096.0 });
            pre.push_back ({ YdspIrOp::absF, magnitude, scan.scale });
            pre.push_back ({ YdspIrOp::ltF, stable, magnitude, limit });
            pre.push_back ({ YdspIrOp::constI, zero });
            pre.push_back ({ YdspIrOp::selectB, guarded, stable, vectorN, zero });
            vectorN = guarded;
        }

        for (auto& inst : fn.blocks[static_cast<size_t> (header)].insts)
            if (inst.op == YdspIrOp::ltI && inst.a == induction)
                inst.b = vectorN;

        fn.blocks.insert (fn.blocks.begin() + exit, 2, YdspIrBlock {});

        for (auto& block : fn.blocks)
        {
            if (block.termTarget >= exit)
                block.termTarget += 2;

            if (block.termTarget2 >= exit)
                block.termTarget2 += 2;
        }

        for (auto& loopEntry : fn.loops)
        {
            if (loopEntry.headerBlock >= exit)
                loopEntry.headerBlock += 2;

            if (loopEntry.exitBlock >= exit)
                loopEntry.exitBlock += 2;
        }

        fn.loops[static_cast<size_t> (loopId)].exitBlock = exit;
        if (loop.bound.kind == YdspLoopBoundKind::constant)
            fn.loops[static_cast<size_t> (loopId)].bound = { YdspLoopBoundKind::blockSize, 0 };
        fn.blocks[static_cast<size_t> (header)].termTarget2 = exit;

        auto& tailHeaderInsts = fn.blocks[static_cast<size_t> (exit)].insts;

        const auto tailCond = newValue (YdspValueType::boolType, 1);
        tailHeaderInsts.push_back ({ YdspIrOp::ltI, tailCond, induction, boundValue });

        auto& tailHeader = fn.blocks[static_cast<size_t> (exit)];
        tailHeader.term = YdspIrTerm::branchIf;
        tailHeader.termCond = tailCond;
        tailHeader.termTarget = exit + 1;
        tailHeader.termTarget2 = exit + 2;

        auto& tailBodyInsts = fn.blocks[static_cast<size_t> (exit + 1)].insts;

        for (const auto& inst : oldBody)
        {
            auto copy = inst;

            if (copy.result >= 0)
                copy.result = tailId (copy.result);

            copy.a = tailId (copy.a);
            copy.b = tailId (copy.b);
            copy.c = tailId (copy.c);

            tailBodyInsts.push_back (copy);
        }

        auto& tailBody = fn.blocks[static_cast<size_t> (exit + 1)];
        tailBody.term = YdspIrTerm::branch;
        tailBody.termTarget = exit;

        YdspIrLoop tailLoop;
        tailLoop.id = static_cast<int> (fn.loops.size());
        tailLoop.headerBlock = exit;
        tailLoop.exitBlock = exit + 2;
        tailLoop.induction = induction;
        tailLoop.bound = { YdspLoopBoundKind::blockSize, 0 };
        fn.loops.push_back (tailLoop);

        return exit + 2;
    }

    //==============================================================================

    YdspIrFunction& fn;
    const YdspIrLoop loop;
    const int lanes;

    YdspVectorizationReason rejectionReason = YdspVectorizationReason::notVectorizable;

    int header = -1;
    int body = -1;
    int exit = -1;
    int preheader = -1;
    int numValues = 0;

    int incrementIndex = -1;
    int inductionMoveIndex = -1;
    int widenedAccessCount = 0;

    int start = 0;
    int tail = 0;

    bool hasStreamAccess = false;

    std::vector<int> defsInBody, defsElsewhere, usesInBody, usesElsewhere;
    std::vector<bool> definedInHeader;
    std::vector<bool> isVector;
    std::vector<bool> widened;
    std::vector<std::optional<int>> rampOffset;
    std::vector<bool> isRampOffset;
    std::vector<bool> isIndexOffset;
    std::vector<bool> isIndexOffsetValue;
    std::vector<int> indexOffsetBase;
    std::vector<std::optional<int64>> constantIndexOffset;
    std::map<int, int> interleavedIndex;
    std::vector<bool> hoistToPreheader;
    std::vector<bool> valueHoisted;
    std::vector<int> tailRemap;
    std::vector<Reduction> reductions;
    AffineUpdate scan, counter;
    int counterMultiplier = 0, counterIncrement = 0;
    Delay delay;
    std::vector<std::pair<StreamRef, StreamRef>> streamGuards;
};

} // namespace

//==============================================================================

bool YdspVectorizer::run (YdspIrFunction& fn)
{
    return run (fn, vectorWidth);
}

bool YdspVectorizer::run (YdspIrFunction& fn, int targetVectorWidth)
{
    YdspVectorizationReport report;
    return run (fn, targetVectorWidth, report);
}

bool YdspVectorizer::run (YdspIrFunction& fn, int targetVectorWidth, YdspVectorizationReport& report)
{
    if (! LoopWidener::supportsWidth (targetVectorWidth))
        return false;

    bool changed = false;
    const auto loopCount = fn.loops.size();

    // If-conversion leaves empty arm blocks and straight-line joins. Collapse
    // only single-entry loop bodies; genuine branches and nested loops remain.
    for (size_t i = 0; i < loopCount; ++i)
    {
        const int first = fn.loops[i].headerBlock + 1;
        const int end = fn.loops[i].exitBlock;
        if (end <= first + 1 || end > static_cast<int> (fn.blocks.size()))
            continue;

        bool linear = true;
        for (size_t b = 0; b < fn.blocks.size(); ++b)
        {
            const auto& block = fn.blocks[b];
            if (static_cast<int> (b) >= first && static_cast<int> (b) < end)
            {
                const int next = static_cast<int> (b) + 1 == end ? fn.loops[i].headerBlock : static_cast<int> (b) + 1;
                if (! ((block.term == YdspIrTerm::fallthrough && next == static_cast<int> (b) + 1)
                       || (block.term == YdspIrTerm::branch && block.termTarget == next)))
                    linear = false;
            }
            for (const int target : { block.termTarget, block.termTarget2 })
                if (target >= first && target < end && static_cast<int> (b) != target - 1)
                    linear = false;
        }
        for (size_t j = 0; j < loopCount; ++j)
            if (j != i && fn.loops[j].headerBlock >= first && fn.loops[j].headerBlock < end)
                linear = false;
        if (! linear)
            continue;

        auto& merged = fn.blocks[static_cast<size_t> (first)];
        for (int b = first + 1; b < end; ++b)
        {
            const auto& insts = fn.blocks[static_cast<size_t> (b)].insts;
            merged.insts.insert (merged.insts.end(), insts.begin(), insts.end());
        }
        merged.term = YdspIrTerm::branch;
        merged.termCond = -1;
        merged.termTarget = fn.loops[i].headerBlock;
        merged.termTarget2 = -1;
        const int removed = end - first - 1;
        fn.blocks.erase (fn.blocks.begin() + first + 1, fn.blocks.begin() + end);
        const auto rebase = [end, removed] (int& block)
        {
            if (block >= end)
                block -= removed;
        };
        for (auto& block : fn.blocks)
        {
            rebase (block.termTarget);
            rebase (block.termTarget2);
        }
        for (auto& loop : fn.loops)
        {
            rebase (loop.headerBlock);
            rebase (loop.exitBlock);
        }
        changed = true;
    }

    fn.vectorizationResults.clear();
    fn.vectorizationResults.reserve (loopCount);
    bool widened = false;

    for (size_t i = 0; i < loopCount; ++i)
    {
        YdspVectorizationReason reason = YdspVectorizationReason::notVectorizable;

        if (LoopWidener (fn, fn.loops[i], targetVectorWidth).tryWiden (reason))
        {
            changed = true;
            widened = true;
            fn.vectorizationResults.push_back ({ static_cast<int> (i), YdspVectorizationReason::widened, targetVectorWidth });
        }
        else
        {
            fn.vectorizationResults.push_back ({ static_cast<int> (i), reason, 1 });
        }
    }

    report.loops = fn.vectorizationResults;

    if (widened)
    {
        fn.vectorized = true;
        fn.vectorWidth = targetVectorWidth;
    }

    return changed;
}

} // namespace yup
