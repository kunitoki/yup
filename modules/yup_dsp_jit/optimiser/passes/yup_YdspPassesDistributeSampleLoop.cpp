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

class SampleLoopDistributor
{
public:
    SampleLoopDistributor (YdspIrFunction& functionToDistribute, int targetWidth, bool allowRoundedControls)
        : fn (functionToDistribute)
        , vectorWidth (targetWidth)
        , roundedControls (allowRoundedControls)
    {
    }

    bool run()
    {
        if (! fn.isSampleMode || fn.isInit || fn.isEventHandler)
            return false;

        if (fn.loops.size() != 1 || fn.blocks.size() < 4)
            return false;

        const auto origLoop = fn.loops[0];

        if (origLoop.unrolled
            || origLoop.bound.kind != YdspLoopBoundKind::blockSize
            || origLoop.headerBlock != 1
            || origLoop.exitBlock < 3 || origLoop.exitBlock >= static_cast<int> (fn.blocks.size())
            || origLoop.induction < 0)
            return false;

        const auto& preheader = fn.blocks[0];
        const auto& header = fn.blocks[1];
        bodyIndex = origLoop.exitBlock - 1;
        const auto& body = fn.blocks[bodyIndex];

        const bool validPreheaderTerm = preheader.term == YdspIrTerm::fallthrough
                                     || (preheader.term == YdspIrTerm::branch && preheader.termTarget == 1);

        if (! validPreheaderTerm
            || header.term != YdspIrTerm::branchIf || header.termTarget != 2 || header.termTarget2 != origLoop.exitBlock
            || body.term != YdspIrTerm::branch || body.termTarget != 1)
            return false;

        // A forward-only conditional prefix stays intact on both paths. Only
        // the unconditional suffix can contribute to the fixed-point proof.
        if (bodyIndex != 2 && ((fn.fastMath && vectorWidth != 4) || bodyIndex > 5 || fn.getInstructionCount() > 256))
            return false;
        for (int b = 2; b < bodyIndex; ++b)
        {
            const auto& prefix = fn.blocks[b];
            const auto forward = [&] (int target) { return target > b && target <= bodyIndex; };
            if (prefix.term != YdspIrTerm::fallthrough
                && ! (prefix.term == YdspIrTerm::branch && forward (prefix.termTarget))
                && ! (prefix.term == YdspIrTerm::branchIf && forward (prefix.termTarget) && forward (prefix.termTarget2)))
                return false;
            for (const auto& op : prefix.insts)
                if (op.result < 0 || op.op == YdspIrOp::phi || op.result == origLoop.induction)
                    return false;
        }

        for (size_t b = origLoop.exitBlock; b < fn.blocks.size(); ++b)
        {
            const auto& block = fn.blocks[b];

            if ((block.termTarget >= 0 && block.termTarget < 3)
                || (block.termTarget2 >= 0 && block.termTarget2 < 3))
                return false;
        }

        if (header.insts.size() != 1)
            return false;

        const auto& headerCmp = header.insts[0];

        if (headerCmp.op != YdspIrOp::ltI
            || headerCmp.result != header.termCond
            || headerCmp.a != origLoop.induction
            || headerCmp.b < 0)
            return false;

        const int blockSizeVal = headerCmp.b;

        numValues = static_cast<int> (fn.valueTypes.size());

        if (numValues <= 0 || blockSizeVal >= numValues || origLoop.induction >= numValues)
            return false;

        if (! verifyPreheaderZeroStart (origLoop.induction))
            return false;

        if (body.insts.size() < 3)
            return false;

        const auto& movInst = body.insts.back();

        if (movInst.op != YdspIrOp::movI || movInst.result != origLoop.induction || movInst.a < 0)
            return false;

        std::vector<LoopValue> values;
        if (! analyseLoopValues (fn, origLoop.headerBlock, bodyIndex, values))
            return false;

        const auto& index = values[origLoop.induction];
        const auto& increment = values[movInst.a];
        if (index.definitions != 1 || index.outsideUses != 1 || ! increment.isLocal() || increment.uses != 1)
            return false;

        const int incIndex = increment.firstDefinition;
        const auto& incInst = body.insts[static_cast<size_t> (incIndex)];

        if (incInst.op != YdspIrOp::addI
            || incInst.a != origLoop.induction
            || incInst.result < 0
            || ! isConstantInt (incInst.b, 1))
            return false;

        isCarried.assign (values.size(), false);
        std::vector<size_t> payloadIndices;
        payloadIndices.reserve (body.insts.size() - 2);

        for (size_t i = 0; i + 1 < body.insts.size(); ++i)
            if (i != static_cast<size_t> (incIndex))
            {
                const int result = body.insts[i].result;
                if (result >= 0)
                    isCarried[result] = values[result].crossesBoundary();
                payloadIndices.push_back (i);
            }

        if (payloadIndices.empty())
            return false;

        if (! analyseBody (origLoop.induction, payloadIndices))
            return false;

        if (! hasAnyStateful)
            return specializeOutputSelect (origLoop, blockSizeVal);

        if (specializeSettledControls (origLoop, bodyIndex == 2 ? 2 : 1))
            return true;

        if (bodyIndex != 2)
            return false;

        // Distribution also helps while a control moves, so a single one is only checked without it.
        if (! partitionStages())
            return specializeSettledControls (origLoop, 1);

        rewrite (origLoop, blockSizeVal);
        return true;
    }

private:
    int bodyIndex = 2;
    bool hasAnyStateful = false;
    bool readsAfterOutput = false;
    bool accessesNonFloat32Stream = false;
    static constexpr int maxChunkSize = 64;
    int chunkSize = maxChunkSize;
    static constexpr int minVectorizableFloatOps = 4;
    static constexpr size_t maxBoundaryScalarsPerStage = 2;
    static constexpr size_t maxHeavyTranscendentalBoundary = 4;
    static constexpr size_t maxTotalScratchBuffers = 4;

    static bool boundaryFits (size_t boundaryCount, int transcendentalCount, int floatOpCount) noexcept
    {
        if (boundaryCount <= maxBoundaryScalarsPerStage)
            return transcendentalCount >= 1 || floatOpCount >= minVectorizableFloatOps;

        return boundaryCount <= maxHeavyTranscendentalBoundary
            && transcendentalCount > static_cast<int> (boundaryCount)
            && transcendentalCount >= 4;
    }

    struct StreamRef
    {
        bool isInput = false;
        int slot = -1;

        bool operator== (const StreamRef& other) const noexcept
        {
            return isInput == other.isInput && slot == other.slot;
        }
    };

    struct Node
    {
        YdspIrInst inst;
        size_t bodyIndex = 0;
        int opNode[3] = { -1, -1, -1 };

        bool readsInitialCarried = false;
        bool writesCarried = false;
        bool isStatefulOp = false;
        bool isVectorizableOp = false;
        bool isVectorizableTranscendental = false;
        bool isVectorizableFloatOp = false;
        bool isLoadInput = false;
        bool isStoreOutput = false;

        bool dependsOnStateful = false;
        bool feedsStateful = false;
        bool dependsOnPerSample = false;
    };

    bool isConstantInt (int value, int64_t expected) const
    {
        if (value < 0 || value >= numValues)
            return false;

        int defs = 0;
        bool matches = false;

        for (const auto& block : fn.blocks)
        {
            for (const auto& inst : block.insts)
            {
                if (inst.result != value)
                    continue;

                ++defs;
                matches = (inst.op == YdspIrOp::constI && inst.ivalue == expected);
            }
        }

        return defs == 1 && matches;
    }

    bool verifyPreheaderZeroStart (int induction) const
    {
        const auto& preInsts = fn.blocks[0].insts;

        for (size_t i = preInsts.size(); i-- > 0;)
        {
            const auto& inst = preInsts[i];

            if (inst.result != induction)
                continue;

            if (inst.op == YdspIrOp::movI)
                return isConstantInt (inst.a, 0);

            if (inst.op == YdspIrOp::constI)
                return inst.ivalue == 0;

            return false;
        }

        return false;
    }

    void classifyVectorizability (Node& node, int induction) const
    {
        const auto& inst = node.inst;

        const auto isF32 = [this] (int v) noexcept
        {
            return v >= 0
                && static_cast<size_t> (v) < fn.valueTypes.size()
                && fn.valueTypes[static_cast<size_t> (v)] == YdspValueType::float32Type;
        };

        const auto isBool = [this] (int v) noexcept
        {
            return v >= 0
                && static_cast<size_t> (v) < fn.valueTypes.size()
                && fn.valueTypes[static_cast<size_t> (v)] == YdspValueType::boolType;
        };

        switch (inst.op)
        {
            case YdspIrOp::constF:
                node.isVectorizableOp = isF32 (inst.result);
                return;

            case YdspIrOp::constB:
                node.isVectorizableOp = isBool (inst.result);
                return;

            case YdspIrOp::loadInput:
                if (inst.a == induction && isF32 (inst.result))
                {
                    node.isLoadInput = true;
                    node.isVectorizableOp = true;
                }
                return;

            case YdspIrOp::storeOutput:
                if (inst.a == induction && isF32 (inst.b))
                {
                    node.isStoreOutput = true;
                    node.isVectorizableOp = true;
                }
                return;

            case YdspIrOp::movF:
                node.isVectorizableOp = isF32 (inst.result) && isF32 (inst.a);
                return;

            case YdspIrOp::movB:
                node.isVectorizableOp = isBool (inst.result) && isBool (inst.a);
                return;

            case YdspIrOp::negF:
            case YdspIrOp::absF:
            case YdspIrOp::sqrtF:
            case YdspIrOp::floorF:
            case YdspIrOp::ceilF:
            case YdspIrOp::rintF:
                if (isF32 (inst.result) && isF32 (inst.a))
                {
                    node.isVectorizableOp = true;
                    node.isVectorizableFloatOp = true;
                }
                return;

            case YdspIrOp::addF:
            case YdspIrOp::subF:
            case YdspIrOp::mulF:
            case YdspIrOp::divF:
            case YdspIrOp::minF:
            case YdspIrOp::maxF:
                if (isF32 (inst.result) && isF32 (inst.a) && isF32 (inst.b))
                {
                    node.isVectorizableOp = true;
                    node.isVectorizableFloatOp = true;
                }
                return;

            case YdspIrOp::clampF:
            case YdspIrOp::lerpF:
                if (isF32 (inst.result) && isF32 (inst.a) && isF32 (inst.b) && isF32 (inst.c))
                {
                    node.isVectorizableOp = true;
                    node.isVectorizableFloatOp = true;
                }
                return;

            case YdspIrOp::fmaF:
            case YdspIrOp::fmsubF:
                if (fn.packedFmaAvailable && isF32 (inst.result) && isF32 (inst.a) && isF32 (inst.b) && isF32 (inst.c))
                {
                    node.isVectorizableOp = true;
                    node.isVectorizableFloatOp = true;
                }
                return;

            case YdspIrOp::eqF:
            case YdspIrOp::neF:
            case YdspIrOp::ltF:
            case YdspIrOp::leF:
            case YdspIrOp::gtF:
            case YdspIrOp::geF:
                if (isBool (inst.result) && isF32 (inst.a) && isF32 (inst.b))
                {
                    node.isVectorizableOp = true;
                    node.isVectorizableFloatOp = true;
                }
                return;

            case YdspIrOp::andB:
            case YdspIrOp::orB:
                if (isBool (inst.result) && isBool (inst.a) && isBool (inst.b))
                {
                    node.isVectorizableOp = true;
                    node.isVectorizableFloatOp = true;
                }
                return;

            case YdspIrOp::notB:
                if (isBool (inst.result) && isBool (inst.a))
                {
                    node.isVectorizableOp = true;
                    node.isVectorizableFloatOp = true;
                }
                return;

            case YdspIrOp::selectB:
                if (isBool (inst.a) && isF32 (inst.result) && isF32 (inst.b) && isF32 (inst.c))
                {
                    node.isVectorizableOp = true;
                    node.isVectorizableFloatOp = true;
                }
                return;

            default:
                if (isTranscendental (inst.op))
                {
                    const bool canWiden = fn.vectorMathEnabled || (fn.fastMath && isInlineFastMathTranscendental (inst.op));

                    if (! canWiden || ! isF32 (inst.result) || ! isF32 (inst.a))
                        return;

                    if ((inst.op == YdspIrOp::powF || inst.op == YdspIrOp::atan2F || inst.op == YdspIrOp::fmodF)
                        && ! isF32 (inst.b))
                        return;

                    node.isVectorizableOp = true;
                    node.isVectorizableTranscendental = true;
                }
                return;
        }
    }

    bool analyseBody (int induction, const std::vector<size_t>& payloadIndices)
    {
        const auto& bodyInsts = fn.blocks[bodyIndex].insts;
        const size_t payloadCount = payloadIndices.size();

        bool sawStoreOutput = false;

        for (size_t i = 0; i < payloadCount; ++i)
        {
            const auto& inst = bodyInsts[payloadIndices[i]];

            if (inst.result >= 0 && fn.laneCountOf (inst.result) > 1)
                return false;

            switch (inst.op)
            {
                case YdspIrOp::phi:
                case YdspIrOp::loadOutput:
                case YdspIrOp::traceInt:
                case YdspIrOp::traceFloat:
                case YdspIrOp::traceCommit:
                case YdspIrOp::fft:
                case YdspIrOp::ifft:
                case YdspIrOp::emitEvent:
                case YdspIrOp::storeParam:
                case YdspIrOp::storeParamOut:
                case YdspIrOp::storeEventFieldF:
                case YdspIrOp::storeEventFieldI:
                case YdspIrOp::vsplat:
                case YdspIrOp::vrampF:
                case YdspIrOp::vreduceAddF:
                case YdspIrOp::loadInputAddress:
                case YdspIrOp::loadOutputAddress:
                    return false;

                case YdspIrOp::loadInput:
                    readsAfterOutput |= sawStoreOutput;
                    break;

                case YdspIrOp::storeOutput:
                    sawStoreOutput = true;
                    break;

                default:
                    break;
            }

            for (int operand = 0; operand < 3; ++operand)
            {
                if (! isValueIdOperand (inst.op, operand))
                    continue;

                const int val = operand == 0 ? inst.a : (operand == 1 ? inst.b : inst.c);

                if (val == induction && ((inst.op != YdspIrOp::loadInput && inst.op != YdspIrOp::storeOutput) || operand != 0))
                    return false;
            }
        }

        if (fn.blocks[bodyIndex].termCond == induction)
            return false;

        // Build per-iteration versioned DAG nodes.
        nodes.resize (payloadCount);
        std::vector<int> currentDef (static_cast<size_t> (numValues), -1);

        for (size_t i = 0; i < payloadCount; ++i)
        {
            auto& node = nodes[i];
            node.inst = bodyInsts[payloadIndices[i]];
            node.bodyIndex = payloadIndices[i];

            for (int operand = 0; operand < 3; ++operand)
            {
                if (! isValueIdOperand (node.inst.op, operand))
                    continue;

                const int val = operand == 0 ? node.inst.a : (operand == 1 ? node.inst.b : node.inst.c);

                if (val < 0 || val == induction)
                    continue;

                if (currentDef[static_cast<size_t> (val)] >= 0)
                    node.opNode[operand] = currentDef[static_cast<size_t> (val)];
                else if (isCarried[static_cast<size_t> (val)])
                    node.readsInitialCarried = true;
            }

            if (node.inst.result >= 0)
            {
                if (isCarried[static_cast<size_t> (node.inst.result)])
                    node.writesCarried = true;

                currentDef[static_cast<size_t> (node.inst.result)] = static_cast<int> (i);
            }

            classifyVectorizability (node, induction);

            // The stage loops only re-index the float32 streams.
            if (isValueIdOperand (node.inst.op, 0) && node.inst.a == induction && ! node.isLoadInput && ! node.isStoreOutput)
                accessesNonFloat32Stream = true;

            const bool isMemoryStateful = node.inst.op == YdspIrOp::loadStateF
                                       || node.inst.op == YdspIrOp::storeStateF
                                       || node.inst.op == YdspIrOp::loadStateI
                                       || node.inst.op == YdspIrOp::storeStateI
                                       || node.inst.op == YdspIrOp::loadStateArrayF
                                       || node.inst.op == YdspIrOp::storeStateArrayF
                                       || node.inst.op == YdspIrOp::loadStateArrayI
                                       || node.inst.op == YdspIrOp::storeStateArrayI
                                       || node.inst.op == YdspIrOp::loadParamOut
                                       || node.inst.op == YdspIrOp::storeParamOut;

            node.isStatefulOp = isMemoryStateful
                             || node.readsInitialCarried
                             || node.writesCarried
                             || (! node.isVectorizableOp && ! node.isStoreOutput);

            if (node.isStatefulOp)
                hasAnyStateful = true;
        }

        if (! hasAnyStateful)
            return true;

        // Forward pass: dependsOnStateful & dependsOnPerSample.
        for (size_t i = 0; i < payloadCount; ++i)
        {
            auto& node = nodes[i];
            node.dependsOnStateful = node.isStatefulOp;
            node.dependsOnPerSample = node.isLoadInput || node.isStatefulOp;

            for (int operand = 0; operand < 3; ++operand)
            {
                const int dep = node.opNode[operand];

                if (dep < 0)
                    continue;

                node.dependsOnStateful |= nodes[static_cast<size_t> (dep)].dependsOnStateful;
                node.dependsOnPerSample |= nodes[static_cast<size_t> (dep)].dependsOnPerSample;
            }
        }

        // Backward pass: feedsStateful.
        for (size_t i = payloadCount; i-- > 0;)
        {
            auto& node = nodes[i];

            if (node.isStatefulOp)
                node.feedsStateful = true;

            if (! node.feedsStateful)
                continue;

            for (int operand = 0; operand < 3; ++operand)
            {
                const int dep = node.opNode[operand];

                if (dep >= 0)
                    nodes[static_cast<size_t> (dep)].feedsStateful = true;
            }
        }

        return true;
    }

    // A scalar condition cannot serve as a SIMD mask. Dispatch once and give
    // each arm its own preheader for the vectorizer's stream overlap check.
    bool specializeOutputSelect (const YdspIrLoop& loop, int blockSize)
    {
        constexpr size_t maxNodes = 32;
        if (bodyIndex != 2 || fn.blocks.size() != 4 || ! fn.transforms.empty()
            || nodes.size() > maxNodes || nodes.size() < 3 || ! nodes.back().isStoreOutput
            || fn.getInstructionCount() > 256
            || fn.blocks.back().termTarget >= 0 || fn.blocks.back().termTarget2 >= 0)
            return false;

        const auto& choice = nodes[nodes.size() - 2];
        if (choice.inst.op != YdspIrOp::selectB || choice.inst.result != nodes.back().inst.b
            || choice.opNode[0] >= 0 || choice.opNode[1] < 0 || choice.opNode[2] < 0
            || std::none_of (fn.blocks.front().insts.begin(), fn.blocks.front().insts.end(),
                             [&] (const auto& inst) { return inst.result == choice.inst.a; }))
            return false;

        // Trace both output slices together. Only duplicate the shared input
        // and a bounded amount of arithmetic, never a state update or a call.
        std::array<int, maxNodes> arms {};
        arms[choice.opNode[1]] = 1;
        arms[choice.opNode[2]] |= 2;
        int exclusive[3] {};
        int inputs = 0;
        for (size_t i = nodes.size() - 2; i-- > 0;)
        {
            const auto& node = nodes[i];
            if (node.isLoadInput)
            {
                if (++inputs > 1 || arms[i] != 3)
                    return false;
            }
            else if (node.inst.op != YdspIrOp::addF && node.inst.op != YdspIrOp::subF && node.inst.op != YdspIrOp::mulF)
                return false;
            else if (arms[i] == 1 || arms[i] == 2)
                ++exclusive[arms[i]];

            for (const int dep : node.opNode)
                if (dep >= 0)
                    arms[dep] |= arms[i];
        }
        if (inputs != 1 || exclusive[1] < minVectorizableFloatOps || exclusive[2] < minVectorizableFloatOps)
            return false;

        auto exit = std::move (fn.blocks.back());
        fn.blocks.resize (1);
        fn.loops.clear();
        fn.blocks.front().term = YdspIrTerm::branchIf;
        fn.blocks.front().termCond = choice.inst.a;
        std::array<int, maxNodes> values {};
        for (int arm = 1; arm <= 2; ++arm)
        {
            const int start = static_cast<int> (fn.blocks.size());
            fn.blocks.resize (start + 4);
            auto& entry = fn.blocks.front();
            (arm == 1 ? entry.termTarget : entry.termTarget2) = start;
            auto& setup = fn.blocks[start].insts;
            auto& header = fn.blocks[start + 1];
            auto& body = fn.blocks[start + 2];
            const int induction = emitConstI (setup, 0);
            const int one = emitConstI (setup, 1);
            header.term = YdspIrTerm::branchIf;
            header.termCond = newValue (YdspValueType::boolType);
            header.insts.push_back ({ YdspIrOp::ltI, header.termCond, induction, blockSize });
            header.termTarget = start + 2;
            header.termTarget2 = start + 3;
            for (size_t i = 0; i < nodes.size() - 2; ++i)
            {
                if ((arms[i] & arm) == 0)
                    continue;
                auto inst = nodes[i].inst;
                if (nodes[i].isLoadInput)
                    inst.a = induction;
                for (int operand = 0; operand < 2; ++operand)
                    if (const int dep = nodes[i].opNode[operand]; dep >= 0)
                        setOperand (inst, operand, values[dep]);
                inst.result = newValue (YdspValueType::float32Type);
                values[i] = inst.result;
                body.insts.push_back (inst);
            }
            auto store = nodes.back().inst;
            store.a = induction;
            store.b = values[choice.opNode[arm]];
            body.insts.push_back (store);
            const int next = newValue (YdspValueType::int32Type);
            body.insts.push_back ({ YdspIrOp::addI, next, induction, one });
            body.insts.push_back ({ YdspIrOp::movI, induction, next });
            body.term = YdspIrTerm::branch;
            body.termTarget = start + 1;
            fn.loops.push_back ({ arm - 1, start + 1, start + 3, induction, loop.bound });
        }

        auto& skip = fn.blocks[fn.loops.front().exitBlock];
        skip.term = YdspIrTerm::branch;
        skip.termTarget = static_cast<int> (fn.blocks.size());
        fn.blocks.push_back (std::move (exit));
        return true;
    }

    bool partitionStages (bool movingControls = false)
    {
        if (readsAfterOutput || accessesNonFloat32Stream)
            return false;

        const size_t n = nodes.size();
        inStage0.assign (n, false);
        inStage2.assign (n, false);

        // Candidate Stage 0: per-sample vectorizable nodes that do not depend on stateful work.
        int stage0Transcendentals = 0;
        int stage0FloatOps = 0;

        for (size_t i = 0; i < n; ++i)
        {
            const auto& node = nodes[i];

            if (! node.dependsOnStateful && ! node.isStoreOutput && node.isVectorizableOp && node.dependsOnPerSample)
            {
                inStage0[i] = true;

                if (node.isVectorizableTranscendental)
                    ++stage0Transcendentals;
                else if (node.isVectorizableFloatOp)
                    ++stage0FloatOps;
            }
        }

        // Find Stage 0 exports (per-sample, non-loadInput Stage 0 nodes consumed outside Stage 0).
        std::vector<bool> exportedFromStage0 (n, false);

        for (size_t i = 0; i < n; ++i)
        {
            if (inStage0[i])
                continue;

            for (int operand = 0; operand < 3; ++operand)
            {
                const int dep = nodes[i].opNode[operand];

                if (dep >= 0 && inStage0[static_cast<size_t> (dep)] && ! nodes[static_cast<size_t> (dep)].isLoadInput)
                    exportedFromStage0[static_cast<size_t> (dep)] = true;
            }
        }

        stage0Exports.clear();

        for (size_t i = 0; i < n; ++i)
            if (exportedFromStage0[i])
                stage0Exports.push_back (static_cast<int> (i));

        useStage0 = ! stage0Exports.empty()
                 && boundaryFits (stage0Exports.size(), stage0Transcendentals, stage0FloatOps);

        if (! useStage0)
        {
            std::fill (inStage0.begin(), inStage0.end(), false);
            stage0Exports.clear();
        }

        // Candidate Stage 2: per-sample/storeOutput vectorizable nodes that do not feed stateful work.
        int stage2Transcendentals = 0;
        int stage2FloatOps = 0;
        int totalStoreOutputs = 0;
        int stage2StoreOutputs = 0;

        for (size_t i = 0; i < n; ++i)
        {
            const auto& node = nodes[i];

            if (node.isStoreOutput)
                ++totalStoreOutputs;

            if (! inStage0[i]
                && ! node.feedsStateful
                && ! node.isStatefulOp
                && node.isVectorizableOp
                && (node.dependsOnPerSample || node.isStoreOutput))
            {
                inStage2[i] = true;

                if (node.isStoreOutput)
                    ++stage2StoreOutputs;
                else if (node.isVectorizableTranscendental)
                    ++stage2Transcendentals;
                else if (node.isVectorizableFloatOp)
                    ++stage2FloatOps;
            }
        }

        // All storeOutput instructions must move to Stage 2 if Stage 2 is extracted,
        // so output streams are only written in the final stage.
        const bool allStoresInStage2 = totalStoreOutputs > 0 && stage2StoreOutputs == totalStoreOutputs;

        // Find Stage 2 imports from Stage 1 (excluding loadInput and Stage 0 exports).
        std::vector<bool> importedToStage2 (n, false);

        for (size_t i = 0; i < n; ++i)
        {
            if (! inStage2[i])
                continue;

            for (int operand = 0; operand < 3; ++operand)
            {
                const int dep = nodes[i].opNode[operand];

                if (dep < 0)
                    continue;

                const auto u = static_cast<size_t> (dep);

                if (! inStage2[u] && ! inStage0[u] && ! nodes[u].isLoadInput && nodes[u].dependsOnPerSample)
                    importedToStage2[u] = true;
            }
        }

        stage2Imports.clear();

        for (size_t i = 0; i < n; ++i)
            if (importedToStage2[i])
                stage2Imports.push_back (static_cast<int> (i));

        // A substantial nonlinear output stage can amortize a third scratch stream.
        const bool heavyOutput = stage2Imports.size() == 3
                              && stage2Transcendentals > 0 && stage2FloatOps >= 2 * minVectorizableFloatOps;
        const bool controlBank = movingControls && ! useStage0
                              && stage2Imports.size() > maxTotalScratchBuffers && stage2Imports.size() <= 2 * maxTotalScratchBuffers
                              && stage2Transcendentals >= 2 * static_cast<int> (stage2Imports.size());
        useStage2 = allStoresInStage2
                 && (controlBank || heavyOutput || boundaryFits (stage2Imports.size(), stage2Transcendentals, stage2FloatOps));

        if (! useStage2)
        {
            std::fill (inStage2.begin(), inStage2.end(), false);
            stage2Imports.clear();
        }

        if (! useStage0 && ! useStage2)
        {
            if (! partitionDecoupledThreeStage (movingControls))
                return false;
        }

        // Halve the span for large control banks to keep the same scratch budget.
        if (chunkSize * (stage0Exports.size() + stage2Imports.size()) > maxChunkSize * maxTotalScratchBuffers)
        {
            if (! controlBank)
                return false;
            chunkSize /= 2;
        }

        // Both partitions spill their boundary values to float32 scratch.
        const auto allF32 = [&] (const std::vector<int>& ids)
        {
            return std::all_of (ids.begin(), ids.end(), [&] (int idx)
            {
                const int r = nodes[static_cast<size_t> (idx)].inst.result;
                return r >= 0 && static_cast<size_t> (r) < fn.valueTypes.size()
                    && fn.valueTypes[static_cast<size_t> (r)] == YdspValueType::float32Type;
            });
        };

        return allF32 (stage0Exports) && allF32 (stage2Imports);
    }

    bool partitionDecoupledThreeStage (bool movingControls)
    {
        // Split [StagePre (decoupled scalar state, e.g. LFO phase)]
        //   ->  [StageMid (vectorizable stateless work, e.g. sin/pow/tan)]
        //   ->  [StagePost (remaining stateful filter + stream outputs)].
        const size_t n = nodes.size();

        std::vector<bool> taintedForPre (n, false);

        for (size_t i = 0; i < n; ++i)
        {
            const auto op = nodes[i].inst.op;
            const bool touchesNonScalarState = nodes[i].isLoadInput
                                            || nodes[i].isStoreOutput
                                            || op == YdspIrOp::loadStateF || op == YdspIrOp::storeStateF
                                            || op == YdspIrOp::loadStateI || op == YdspIrOp::storeStateI
                                            || op == YdspIrOp::loadStateArrayF || op == YdspIrOp::storeStateArrayF
                                            || op == YdspIrOp::loadStateArrayI || op == YdspIrOp::storeStateArrayI
                                            || op == YdspIrOp::loadParamOut || op == YdspIrOp::storeParamOut
                                            || (! nodes[i].isVectorizableOp && ! nodes[i].readsInitialCarried && ! nodes[i].writesCarried);

            if (touchesNonScalarState)
                taintedForPre[i] = true;
        }

        for (bool prop = true; prop;)
        {
            prop = false;

            // Forward: any node depending on a tainted node is tainted.
            for (size_t i = 0; i < n; ++i)
            {
                if (taintedForPre[i])
                    continue;

                for (int operand = 0; operand < 3; ++operand)
                {
                    const int dep = nodes[i].opNode[operand];
                    if (dep >= 0 && taintedForPre[static_cast<size_t> (dep)])
                    {
                        taintedForPre[i] = true;
                        prop = true;
                        break;
                    }
                }
            }

            // Carried register equivalence: if any reader/writer of carried reg
            // `v` is tainted, taint every node reading/writing `v`.
            std::vector<bool> taintedCarried (static_cast<size_t> (numValues), false);

            for (size_t i = 0; i < n; ++i)
            {
                if (! taintedForPre[i])
                    continue;

                if (nodes[i].writesCarried && nodes[i].inst.result >= 0)
                    taintedCarried[static_cast<size_t> (nodes[i].inst.result)] = true;

                for (int operand = 0; operand < 3; ++operand)
                {
                    if (! isValueIdOperand (nodes[i].inst.op, operand))
                        continue;

                    const int val = operand == 0 ? nodes[i].inst.a : (operand == 1 ? nodes[i].inst.b : nodes[i].inst.c);
                    if (val >= 0 && isCarried[static_cast<size_t> (val)])
                        taintedCarried[static_cast<size_t> (val)] = true;
                }
            }

            for (size_t i = 0; i < n; ++i)
            {
                if (taintedForPre[i])
                    continue;

                if (nodes[i].writesCarried && nodes[i].inst.result >= 0
                    && taintedCarried[static_cast<size_t> (nodes[i].inst.result)])
                {
                    taintedForPre[i] = true;
                    prop = true;
                    continue;
                }

                for (int operand = 0; operand < 3; ++operand)
                {
                    if (! isValueIdOperand (nodes[i].inst.op, operand))
                        continue;

                    const int val = operand == 0 ? nodes[i].inst.a : (operand == 1 ? nodes[i].inst.b : nodes[i].inst.c);
                    if (val >= 0 && taintedCarried[static_cast<size_t> (val)])
                    {
                        taintedForPre[i] = true;
                        prop = true;
                        break;
                    }
                }
            }
        }

        // StagePre = untainted stateful nodes + their untainted predecessors.
        std::vector<bool> inPre (n, false);
        bool hasPreStateful = false;

        for (size_t i = n; i-- > 0;)
        {
            if (taintedForPre[i])
                continue;

            if (nodes[i].isStatefulOp)
            {
                inPre[i] = true;
                hasPreStateful = true;
            }

            if (! inPre[i])
                continue;

            for (int operand = 0; operand < 3; ++operand)
            {
                const int dep = nodes[i].opNode[operand];
                if (dep >= 0 && ! taintedForPre[static_cast<size_t> (dep)])
                    inPre[static_cast<size_t> (dep)] = true;
            }
        }

        if (! hasPreStateful)
            return false;

        // StageMid can shape the input with moving coefficients before the feedback loop.
        std::vector<bool> inMid (n, false);
        std::vector<bool> dependsOnPre (n, false);

        for (size_t i = 0; i < n; ++i)
        {
            if (inPre[i])
            {
                dependsOnPre[i] = true;
                continue;
            }

            for (int operand = 0; operand < 3; ++operand)
            {
                const int dep = nodes[i].opNode[operand];
                if (dep >= 0 && dependsOnPre[static_cast<size_t> (dep)])
                    dependsOnPre[i] = true;
            }

            if ((movingControls || ! taintedForPre[i]) && dependsOnPre[i] && nodes[i].isVectorizableOp && ! nodes[i].isStatefulOp && ! nodes[i].isStoreOutput)
                inMid[i] = true;
        }

        // Any node in StageMid whose operand is NOT in StagePre/StageMid and not constant must move to StagePost.
        for (bool changed = true; changed;)
        {
            changed = false;

            for (size_t i = 0; i < n; ++i)
            {
                if (! inMid[i])
                    continue;

                for (int operand = 0; operand < 3; ++operand)
                {
                    const int dep = nodes[i].opNode[operand];
                    if (dep < 0)
                        continue;

                    const auto d = static_cast<size_t> (dep);
                    if (movingControls && nodes[d].isLoadInput)
                        continue;
                    if (! inPre[d] && ! inMid[d] && (nodes[d].dependsOnPerSample || nodes[d].isStatefulOp))
                    {
                        inMid[i] = false;
                        changed = true;
                        break;
                    }
                }
            }
        }

        const auto computeBoundary = [&] (const std::vector<bool>& srcMask, const std::vector<bool>& dstMask)
        {
            std::vector<bool> exported (n, false);

            for (size_t i = 0; i < n; ++i)
            {
                if (! dstMask[i])
                    continue;

                for (int operand = 0; operand < 3; ++operand)
                {
                    const int dep = nodes[i].opNode[operand];
                    if (dep >= 0 && srcMask[static_cast<size_t> (dep)])
                        exported[static_cast<size_t> (dep)] = true;
                }
            }

            std::vector<int> list;
            for (size_t i = 0; i < n; ++i)
                if (exported[i])
                    list.push_back (static_cast<int> (i));

            return list;
        };

        // Trim non-transcendental exports of StageMid to StagePost (e.g. a1/a2/a3
        // computed from `g`) so the StageMid->StagePost boundary stays <= 2 scalars.
        std::vector<bool> inPost (n, false);
        for (size_t i = 0; i < n; ++i)
            inPost[i] = ! inPre[i] && ! inMid[i];

        auto midExports = computeBoundary (inMid, inPost);

        while (midExports.size() > maxBoundaryScalarsPerStage)
        {
            int peelIdx = -1;

            for (auto it = midExports.rbegin(); it != midExports.rend(); ++it)
            {
                if (! nodes[static_cast<size_t> (*it)].isVectorizableTranscendental)
                {
                    peelIdx = *it;
                    break;
                }
            }

            if (peelIdx < 0)
                break;

            inMid[static_cast<size_t> (peelIdx)] = false;
            inPost[static_cast<size_t> (peelIdx)] = true;

            for (size_t i = static_cast<size_t> (peelIdx) + 1; i < n; ++i)
            {
                if (! inMid[i])
                    continue;

                for (int operand = 0; operand < 3; ++operand)
                {
                    const int dep = nodes[i].opNode[operand];
                    if (dep >= 0 && inPost[static_cast<size_t> (dep)])
                    {
                        inMid[i] = false;
                        inPost[i] = true;
                        break;
                    }
                }
            }

            midExports = computeBoundary (inMid, inPost);
        }

        std::vector<bool> notPre (n, false);
        for (size_t i = 0; i < n; ++i)
            notPre[i] = ! inPre[i];

        auto preExports = computeBoundary (inPre, notPre);

        int midTranscendentals = 0;
        int midFloatOps = 0;
        for (size_t i = 0; i < n; ++i)
        {
            if (! inMid[i])
                continue;

            if (nodes[i].isVectorizableTranscendental)
                ++midTranscendentals;
            else if (nodes[i].isVectorizableFloatOp)
                ++midFloatOps;
        }

        int totalStores = 0;
        int postStores = 0;
        for (size_t i = 0; i < n; ++i)
        {
            if (nodes[i].isStoreOutput)
            {
                ++totalStores;
                if (inPost[i])
                    ++postStores;
            }
        }

        const bool heavyControls = movingControls && ! fn.fastMath && preExports.size() > maxBoundaryScalarsPerStage && midTranscendentals >= 3;
        if (preExports.empty() || preExports.size() > (heavyControls ? maxHeavyTranscendentalBoundary : maxBoundaryScalarsPerStage))
            return false;

        if (midExports.empty() || midExports.size() > maxBoundaryScalarsPerStage)
            return false;

        if (totalStores == 0 || postStores != totalStores)
            return false;

        if (midTranscendentals < 1 && midFloatOps < minVectorizableFloatOps)
            return false;

        // Amortize the stage transitions for expensive control chains.
        if (heavyControls || (! movingControls && ! fn.fastMath && midTranscendentals >= 2))
            chunkSize = maxChunkSize / 2;
        else if (movingControls)
            chunkSize = fn.fastMath && (vectorWidth == 8 || vectorWidth == 16) ? vectorWidth : 4;

        inStage0 = std::move (inPre);
        inStage2 = std::move (inPost);
        stage0Exports = std::move (preExports);
        stage2Imports = std::move (midExports);
        useStage0 = true;
        useStage2 = true;
        return true;
    }

    // Probe a linear update with four unit states in parallel and a unit input
    // separately. Its input may come from arbitrary per-sample processing.
    void packLinearFeedback (YdspIrBlock& setup, YdspIrBlock& hot, YdspIrBlock& finish, const YdspIrLoop& loop)
    {
        using Op = YdspIrOp;
        constexpr auto real = YdspValueType::float32Type;
        if (hot.insts.size() > 128)
            return;

        std::vector<int> states, updates;
        for (const auto& op : hot.insts)
            if (op.op == Op::movF)
            {
                if (op.result < 0 || op.result >= numValues || ! isCarried[op.result] || fn.valueTypes[op.result] != real
                    || op.keepsOrder || op.keepsSeparateRounding)
                    return;
                states.push_back (op.result);
                updates.push_back (op.a);
            }
        if (states.size() != static_cast<size_t> (vectorWidth))
            return;

        std::vector<bool> fixed (fn.valueTypes.size()), linear (fn.valueTypes.size());
        for (const auto* block : { &fn.blocks.front(), &setup })
            for (const auto& op : block->insts)
                if (op.result >= 0)
                    fixed[op.result] = true;
        for (int b = 2; b < bodyIndex; ++b)
            for (const auto& op : fn.blocks[b].insts)
            {
                fixed[op.result] = false;
                for (int state : states)
                    if ((isValueIdOperand (op.op, 0) && op.a == state) || op.b == state || op.c == state || op.result == state)
                        return;
            }
        for (const auto& op : hot.insts)
            if (op.result >= 0)
                fixed[op.result] = false;
        for (int state : states)
            linear[state] = true;

        // Follow the state dependencies. Independent work, including a late
        // input load, stays in sample order before the packed update.
        int input = -1, output = -1;
        bool writing = false;
        std::array<int, 4> deltas { -1, -1, -1, -1 };
        YdspIrBlock step;
        std::vector<const YdspIrInst*> arithmetic;
        for (const auto& op : hot.insts)
        {
            if (op.op == Op::movI)
            {
                step.insts.push_back (op);
                continue;
            }
            if (op.op == Op::movF)
            {
                // Every lane must have a row. A later move could otherwise
                // read an already updated state instead of the old vector.
                if (op.a < 0 || ! linear[op.a] || std::find (states.begin(), states.end(), op.a) != states.end())
                    return;
                writing = true;
                continue;
            }
            if (writing)
                return;
            if (op.op == Op::storeOutput && op.a == loop.induction && (output < 0 || op.b == output))
            {
                output = op.b;
                if (! linear[output])
                    return;
                continue;
            }
            if (op.result < 0)
                return;
            if (! (isValueIdOperand (op.op, 0) && op.a >= 0 && linear[op.a])
                && ! (op.b >= 0 && linear[op.b]) && ! (op.c >= 0 && linear[op.c]))
            {
                if (output >= 0)
                    return;
                step.insts.push_back (op);
                continue;
            }
            if ((op.op != Op::mulF && op.op != Op::addF && op.op != Op::subF)
                || op.keepsOrder || op.keepsSeparateRounding || op.a < 0 || op.b < 0
                || fn.valueTypes[op.result] != real || linear[op.result])
                return;
            if (op.op == Op::mulF && fixed[op.a] == fixed[op.b])
                return;
            for (int v : { op.a, op.b })
            {
                if (linear[v] || (op.op == Op::mulF && fixed[v]))
                    continue;
                if (fixed[v] || input >= 0)
                    return;
                input = v;
                linear[v] = true;
            }
            linear[op.result] = true;
            arithmetic.push_back (&op);
            if (op.op == Op::addF)
                for (int j = 0; j < 4; ++j)
                    if (op.result == updates[j] && (op.a == states[j] || op.b == states[j]))
                        deltas[j] = op.a == states[j] ? op.b : op.a;
        }
        // The packed update still needs four broadcasts, five products, the
        // sum tree and a dot product for the output.
        if (input < 0 || output < 0 || arithmetic.size() <= 20)
            return;
        const bool incremental = std::find (deltas.begin(), deltas.end(), -1) == deltas.end();
        const int* contributions = incremental ? deltas.data() : updates.data();

        fn.valueLanes.resize (fn.valueTypes.size(), 1);
        const auto emit = [&] (YdspIrBlock& block, Op op, int a, int b = -1, int lanes = 4, int lane = -1)
        {
            const int id = newValue (real);
            fn.valueLanes[id] = lanes;
            block.insts.push_back ({ op, id, a, b, -1, lane });
            return id;
        };
        const int zero = newValue (real), one = newValue (real);
        setup.insts.push_back ({ Op::constF, zero });
        setup.insts.push_back ({ Op::constF, one, -1, -1, -1, -1, 1.0 });
        std::vector<int> row (linear.size(), -1), gain (linear.size(), -1);
        row[input] = emit (setup, Op::vsplat, zero);
        gain[input] = one;
        int state = -1;
        int basis[4];
        for (int i = 0; i < 4; ++i)
        {
            basis[i] = row[states[i]] = emit (setup, Op::vinsertF, -1, one, 4, i);
            gain[states[i]] = zero;
            state = emit (setup, Op::vinsertF, state, states[i], 4, i);
        }
        for (const auto* inst : arithmetic)
        {
            const auto& op = *inst;
            for (int v : { op.a, op.b })
                if (fixed[v] && row[v] < 0)
                {
                    row[v] = emit (setup, Op::vsplat, v);
                    gain[v] = v;
                }
            row[op.result] = emit (setup, op.op, row[op.a], row[op.b]);
            gain[op.result] = emit (setup, op.op, gain[op.a], gain[op.b], 1);
        }

        // Positive pivots of (1 - margin) I - |A| prove contraction in some
        // weighted max norm, without assuming an ordering or tuning weights.
        // Cross-multiply during elimination so rejected matrices never divide by zero.
        const int limit = newValue (real);
        setup.insts.push_back ({ Op::constF, limit, -1, -1, -1, -1, 1.0 - 1.0 / 65536.0 });
        const int limits = emit (setup, Op::vsplat, limit);
        int test[4];
        for (int i = 0; i < 4; ++i)
            test[i] = emit (setup, Op::subF, emit (setup, Op::mulF, basis[i], limits), emit (setup, Op::absF, row[updates[i]]));

        int valid = -1, drive = -1;
        for (int i = 0; i < 4; ++i)
        {
            const int pivot = emit (setup, Op::vextractF, test[i], -1, 1, i);
            const int bounded = newValue (YdspValueType::boolType);
            setup.insts.push_back ({ Op::gtF, bounded, pivot, zero });
            if (valid < 0)
                valid = bounded;
            else
            {
                const int both = newValue (YdspValueType::boolType);
                setup.insts.push_back ({ Op::andB, both, valid, bounded });
                valid = both;
            }
            const int diagonal = emit (setup, Op::vsplat, pivot);
            for (int j = i + 1; j < 4; ++j)
            {
                const int factor = emit (setup, Op::vsplat, emit (setup, Op::vextractF, test[j], -1, 1, i));
                test[j] = emit (setup, Op::subF, emit (setup, Op::mulF, diagonal, test[j]), emit (setup, Op::mulF, factor, test[i]));
            }
            drive = emit (setup, Op::vinsertF, drive, gain[contributions[i]], 4, i);
        }
        setup.term = YdspIrTerm::branchIf;
        setup.termCond = valid;
        setup.termTarget = loop.headerBlock;
        setup.termTarget2 = loop.settledFallback;

        const int sum = emit (step, Op::vreduceAddF, emit (step, Op::mulF, row[output], state), -1, 1);
        const int y = emit (step, Op::addF, sum, emit (step, Op::mulF, gain[output], input, 1), 1);
        for (auto op : hot.insts)
            if (op.op == Op::storeOutput)
            {
                op.b = y;
                step.insts.push_back (op);
            }

        // Transpose the increments, not the next states: small corrections
        // should not round away in a coefficient close to one.
        int products[4];
        for (int half = 0; half < 2; ++half)
        {
            const int even = emit (setup, Op::vinterleaveF, row[contributions[0]], row[contributions[2]], 4, half);
            const int odd = emit (setup, Op::vinterleaveF, row[contributions[1]], row[contributions[3]], 4, half);
            for (int k = 0; k < 2; ++k)
            {
                const int lane = 2 * half + k;
                const int column = emit (setup, Op::vinterleaveF, even, odd, 4, k);
                const int value = emit (step, Op::vextractF, state, -1, 1, lane);
                products[lane] = emit (step, Op::mulF, column, emit (step, Op::vsplat, value));
                finish.insts.push_back ({ Op::vextractF, states[lane], state, -1, -1, lane });
            }
        }
        const int driven = emit (step, Op::mulF, drive, emit (step, Op::vsplat, input));
        const int left = emit (step, Op::addF, emit (step, Op::addF, driven, products[0]), products[1]);
        const int right = emit (step, Op::addF, products[2], products[3]);
        if (incremental)
            step.insts.push_back ({ Op::addF, state, state, emit (step, Op::addF, left, right) });
        else
            step.insts.push_back ({ Op::addF, state, left, right });
        hot.insts = std::move (step.insts);
        fn.vectorized = true;
        fn.vectorWidth = 4;
    }

    struct ControlRange
    {
        bool varies = false, observed = false;
        int pole = -1, delta = -1;
        int limit = -1, live = -1;
    };

    // For s' = p * (s + d), d == +0 and 0 < p <= 1 put every subsequent
    // value between the first and +0. Follow monotone operations with one
    // varying operand up to the inputs we want to reuse, not through a call.
    std::vector<ControlRange> controlRanges (const std::vector<bool>& fixed, const std::vector<bool>& defined,
                                             const std::vector<bool>& guard) const
    {
        using Op = YdspIrOp;
        std::vector<ControlRange> ranges (fixed.size());
        int recurrences = 0;
        for (const auto& node : nodes)
        {
            const int state = node.inst.result;
            if (! node.writesCarried || ! fixed[state] || node.opNode[0] < 0)
                continue;
            const auto& product = nodes[node.opNode[0]];
            if (product.inst.op != Op::mulF)
                continue;
            const int side = product.opNode[0] >= 0 ? 0 : 1;
            const int pole = side == 0 ? product.inst.b : product.inst.a;
            if (product.opNode[side] < 0 || defined[pole])
                continue;
            const auto& sum = nodes[product.opNode[side]].inst;
            if (sum.op != Op::addF || (sum.a != state && sum.b != state))
                continue;

            auto& range = ranges[state];
            range.pole = pole;
            range.delta = sum.a == state ? sum.b : sum.a;
            range.varies = ranges[sum.result].varies = ranges[product.inst.result].varies = true;
            if (++recurrences > 4)
                return {};
        }
        if (recurrences == 0)
            return {};

        // Bound the duplicated arithmetic even for long chains with one use.
        int projections = 0, checks = 0;
        for (const auto& node : nodes)
        {
            const auto& op = node.inst;
            if (op.result < 0 || ! fixed[op.result])
                continue;
            int varying = 0;
            forEachValueOperand (op, [&] (int v) { varying += ranges[v].varies; });
            if (varying == 0)
                continue;

            // No other state update may depend on a changing value. In
            // particular the drive and pole must themselves stay fixed.
            if (guard[op.result] || node.writesCarried)
            {
                if (! ranges[op.result].varies || varying != 1)
                    return {};
                continue;
            }
            if ((op.op == Op::addF || op.op == Op::subF || op.op == Op::mulF)
                && varying == 1 && ! defined[ranges[op.a].varies ? op.b : op.a])
            {
                if (++projections > 32)
                    return {};
                ranges[op.result].varies = true;
                continue;
            }
            forEachValueOperand (op, [&] (int v)
            {
                if (ranges[v].varies && ! ranges[v].observed)
                {
                    ranges[v].observed = true;
                    ++checks;
                }
            });
        }
        if (projections == 0 || checks == 0 || checks > 8)
            return {};
        return ranges;
    }

    // A single control has to save a math call to pay for its check.
    bool specializeSettledControls (const YdspIrLoop& loop, int minUpdates)
    {
        if (static_cast<int> (fn.blocks.size()) != loop.exitBlock + 1 || nodes.size() > 2048 || fn.blocks.back().termTarget >= 0 || fn.blocks.back().termTarget2 >= 0)
            return false;

        // Find input-independent control recurrences, including dependencies
        // through the back edge. Keep integer delay heads and all memory accesses in the loop.
        std::vector<bool> fixed (fn.valueTypes.size());
        std::vector<bool> defined (fn.valueTypes.size());
        for (const auto& inst : fn.blocks.front().insts)
            if (inst.result >= 0)
                fixed[static_cast<size_t> (inst.result)] = true;
        for (int b = 2; b < bodyIndex; ++b)
            for (const auto& op : fn.blocks[b].insts)
                fixed[op.result] = false;

        int updates = 0;
        for (const auto& node : nodes)
        {
            const auto& inst = node.inst;
            if (inst.result < 0)
                continue;
            const auto dst = static_cast<size_t> (inst.result);
            if (defined[dst] || (node.writesCarried && (! fixed[dst] || (inst.op != YdspIrOp::movF && inst.op != YdspIrOp::movI))))
                return false;
            defined[dst] = true;
            // Hoisting a scalar math call does not require a SIMD implementation.
            fixed[dst] = (node.isVectorizableOp && ! node.isLoadInput)
                      || (fn.valueTypes[dst] == YdspValueType::float32Type && isTranscendental (inst.op))
                      || (inst.op == YdspIrOp::selectB && fn.valueTypes[dst] == YdspValueType::boolType)
                      || inst.op == YdspIrOp::ftoi || inst.op == YdspIrOp::addI
                      || inst.op == YdspIrOp::minI || inst.op == YdspIrOp::maxI;
            if (node.writesCarried && inst.op == YdspIrOp::movF && node.opNode[0] < 0)
                ++updates;
        }
        // A single moving control normally favors distribution. Only displace
        // that choice if the settled copy can also pack the feedback itself.
        const bool canPack = fn.fastMath && vectorWidth == 4;
        const bool requirePacking = fn.fastMath && (bodyIndex != 2 || updates < minUpdates);
        if (updates == 0 || (updates < minUpdates && ! canPack))
            return false;

        // Keep coupled arithmetic (e.g. a quadrature oscillator) out of the guard.
        // A select can stop a crossfade, so break the coupling heuristic there.
        // The fixed-point proof below still checks the condition and both arms.
        std::vector<int> source (fixed.size(), -1);
        for (const auto& node : nodes)
            if (node.writesCarried && node.opNode[0] >= 0)
                source[node.inst.result] = node.inst.result;
        for (const auto& node : nodes)
        {
            const auto& inst = node.inst;
            if (inst.result < 0 || ! fixed[inst.result] || inst.op == YdspIrOp::selectB)
                continue;
            const int operands[] { inst.a, inst.b, inst.c };
            auto& origin = source[inst.result];
            for (int i = 0; i < 3; ++i)
                if (isValueIdOperand (inst.op, i) && operands[i] >= 0 && source[operands[i]] != -1)
                    origin = origin == -1 || origin == source[operands[i]] ? source[operands[i]] : -2;
            if (node.writesCarried && origin == -2)
                fixed[inst.result] = false;
        }

        bool changed;
        do
        {
            changed = false;
            for (const auto& node : nodes)
            {
                const auto& inst = node.inst;
                if (inst.result < 0 || ! fixed[inst.result])
                    continue;
                const int operands[] { inst.a, inst.b, inst.c };
                for (int i = 0; i < 3; ++i)
                {
                    if (isValueIdOperand (inst.op, i) && operands[i] >= 0 && ! fixed[operands[i]])
                    {
                        fixed[inst.result] = false;
                        changed = true;
                        break;
                    }
                }
            }
        } while (changed);

        const auto settled = [&] (const Node& node) { return node.inst.result >= 0 && fixed[node.inst.result]; };
        const bool hasControlMath = std::any_of (nodes.begin(), nodes.end(), [&] (const Node& n) { return settled (n) && isTranscendental (n.inst.op); });
        if ((minUpdates == 1 || requirePacking) && ! hasControlMath)
            return false;
        if (std::count_if (nodes.begin(), nodes.end(), settled) < 8
            || std::none_of (nodes.begin(), nodes.end(), [&] (const Node& n) { return n.writesCarried && settled (n); }))
            return false;

        // Only evaluate the guard's dependencies when smoothing is still active.
        std::vector<bool> guard (fixed.size());
        for (auto it = nodes.rbegin(); it != nodes.rend(); ++it)
        {
            if (! settled (*it) || (! it->writesCarried && ! guard[it->inst.result]))
                continue;
            for (const auto producer : it->opNode)
                if (producer >= 0)
                    guard[nodes[producer].inst.result] = true;
        }

        std::vector<ControlRange> ranges;
        if (roundedControls && hasControlMath && ! requirePacking && bodyIndex == 2)
            ranges = controlRanges (fixed, defined, guard);

        // Keep the settled copy, but let the moving path widen expensive control math.
        auto header = fn.blocks[1];
        if (! requirePacking && minUpdates > 1 && fn.vectorMathEnabled && hasControlMath
            && (! fn.fastMath || std::any_of (nodes.begin(), nodes.end(), [&] (const Node& n) { return settled (n) && n.inst.op == YdspIrOp::expF; }))
            && partitionStages (true))
            rewrite (loop, header.insts.front().b, true);

        auto& entry = fn.blocks[0];
        const auto entrySize = entry.insts.size();
        YdspIrBlock setup;
        YdspIrBlock hot;
        auto other = loop;
        other.induction = emitConstI (setup.insts, 0);
        std::vector<int> remap (fixed.size(), -1);
        using Op = YdspIrOp;
        using Type = YdspValueType;
        const auto emit = [&] (Op op, int a, int b = -1, Type type = Type::boolType)
        {
            const int id = newValue (type);
            entry.insts.push_back ({ op, id, a, b });
            return id;
        };
        const auto bits = [&] (int v) { return emit (Op::bitcastFtoI, v, -1, Type::int32Type); };
        const auto same = [&] (int a, int b)
        {
            const int before = bits (a);
            return emit (Op::eqI, before, bits (b));
        };
        const auto require = [&] (int& test, int value) { test = test < 0 ? value : emit (Op::andB, test, value); };
        int condition = -1, exact = -1, rounded = -1;
        int zero = -1, oneF = -1;
        if (! ranges.empty())
        {
            zero = emit (Op::constF, -1, -1, Type::float32Type);
            oneF = emit (Op::constF, -1, -1, Type::float32Type);
            entry.insts.back().fvalue = 1.0;
            for (auto& range : ranges)
                if (range.varies)
                    range.limit = zero;
        }
        for (const auto& node : nodes)
        {
            auto inst = node.inst;
            const int id = inst.result;
            const bool hoist = settled (node);
            const bool varies = ! ranges.empty() && id >= 0 && ranges[id].varies;
            if ((inst.op == YdspIrOp::loadInput || inst.op == YdspIrOp::storeOutput) && inst.a == loop.induction)
                inst.a = other.induction;
            for (int i = 0; i < 3; ++i)
                if (node.opNode[i] >= 0)
                {
                    const int v = nodes[node.opNode[i]].inst.result;
                    if (! hoist && ! ranges.empty() && ranges[v].live >= 0)
                        setOperand (inst, i, ranges[v].live);
                    else if (remap[v] >= 0)
                        setOperand (inst, i, remap[v]);
                }

            if (varies)
            {
                // Only the coefficient is constant. Replay the recurrence
                // for direct audio uses and for the next block's state.
                inst.keepsSeparateRounding = inst.keepsOrder = true;
                auto live = inst;
                auto limit = inst;
                const int operands[] { node.inst.a, node.inst.b };
                for (int i = 0; i < 2; ++i)
                    if (const int v = operands[i]; v >= 0 && ranges[v].varies)
                    {
                        if (ranges[v].live >= 0)
                            setOperand (live, i, ranges[v].live);
                        setOperand (limit, i, ranges[v].limit);
                    }
                if (! node.writesCarried)
                    live.result = ranges[id].live = newValue (Type::float32Type);
                hot.insts.push_back (live);
                if (! guard[id] && ! node.writesCarried)
                {
                    limit.result = ranges[id].limit = newValue (Type::float32Type);
                    entry.insts.push_back (limit);
                }
            }

            if (node.writesCarried && hoist)
            {
                // A bitwise fixed point preserves signed zero and denormals.
                require (varies ? exact : condition, same (id, inst.a));
                if (varies)
                {
                    const auto& range = ranges[id];
                    require (rounded, emit (Op::gtF, range.pole, zero));
                    require (rounded, emit (Op::leF, range.pole, oneF));
                    require (rounded, same (remap[range.delta] >= 0 ? remap[range.delta] : range.delta, zero));
                }
                continue;
            }

            auto& destination = ! hoist ? hot : (guard[id] || varies) ? entry : setup;
            if (inst.result >= 0 && ! node.writesCarried)
            {
                inst.result = newValue (fn.valueTypes[id]);
                remap[id] = inst.result;
            }
            destination.insts.push_back (inst);
        }
        if (! ranges.empty())
        {
            for (int v = 0; v < numValues; ++v)
                if (ranges[v].observed)
                {
                    const int first = remap[v] >= 0 ? remap[v] : v;
                    // Reject NaNs even when their payloads match; the bit test
                    // also distinguishes opposite zeros and flushed subnormals.
                    require (rounded, emit (Op::eqF, first, ranges[v].limit));
                    require (rounded, same (first, ranges[v].limit));
                }
            require (condition, emit (Op::orB, exact, rounded));
        }

        YdspIrBlock finish;
        const int offset = static_cast<int> (fn.blocks.size());
        other.headerBlock = loop.headerBlock + offset;
        other.exitBlock = loop.exitBlock + offset;
        other.settledFallback = 1;
        if (canPack)
        {
            packLinearFeedback (setup, hot, finish, other);
            if (requirePacking && finish.insts.empty())
            {
                entry.insts.resize (entrySize);
                fn.valueTypes.resize (numValues);
                if (! fn.valueLanes.empty())
                    fn.valueLanes.resize (numValues);
                return false;
            }
        }

        const int one = emitConstI (setup.insts, 1);
        const int next = newValue (YdspValueType::int32Type);
        hot.insts.push_back ({ YdspIrOp::addI, next, other.induction, one });
        hot.insts.push_back ({ YdspIrOp::movI, other.induction, next });
        hot.term = YdspIrTerm::branch;
        hot.termTarget = other.headerBlock;
        entry.term = YdspIrTerm::branchIf;
        entry.termCond = condition;
        entry.termTarget = offset;
        entry.termTarget2 = 1;
        auto exit = std::move (fn.blocks.back());
        fn.blocks.back() = {};
        fn.blocks.back().term = YdspIrTerm::branch;
        fn.blocks.back().termTarget = other.exitBlock + 1;
        fn.blocks.push_back (std::move (setup));
        header.termCond = newValue (YdspValueType::boolType);
        header.insts.front().result = header.termCond;
        header.insts.front().a = other.induction;
        header.termTarget += offset;
        header.termTarget2 += offset;
        fn.blocks.push_back (std::move (header));
        for (int b = 2; b < bodyIndex; ++b)
        {
            auto prefix = fn.blocks[b];
            if (prefix.termTarget >= 0)
                prefix.termTarget += offset;
            if (prefix.termTarget2 >= 0)
                prefix.termTarget2 += offset;
            fn.blocks.push_back (std::move (prefix));
        }
        fn.blocks.push_back (std::move (hot));
        fn.blocks.push_back (std::move (finish));
        fn.blocks.push_back (std::move (exit));
        other.id = static_cast<int> (fn.loops.size());
        fn.loops.push_back (other);
        return true;
    }

    int newValue (YdspValueType type)
    {
        const int id = static_cast<int> (fn.valueTypes.size());
        fn.valueTypes.push_back (type);

        if (! fn.valueLanes.empty())
            fn.valueLanes.push_back (1);

        return id;
    }

    static void setOperand (YdspIrInst& inst, int operand, int value) noexcept
    {
        if (operand == 0)
            inst.a = value;
        else if (operand == 1)
            inst.b = value;
        else
            inst.c = value;
    }

    int emitConstI (std::vector<YdspIrInst>& out, int64_t value, YdspValueType type = YdspValueType::int32Type)
    {
        const int id = newValue (type);
        out.push_back ({ YdspIrOp::constI, id, -1, -1, -1, -1, 0.0, value });
        return id;
    }

    void rewrite (const YdspIrLoop& origLoop, int blockSizeVal, bool movingControls = false)
    {
        const size_t n = nodes.size();
        const int oldInt32Offset = fn.int32ArrayRegionOffset();

        // Align the first scratch buffer to 16 elements.
        if (fn.float32ArrayElements % 16 != 0)
            fn.float32ArrayElements += 16 - (fn.float32ArrayElements % 16);

        std::vector<int> scratchBase (n, -1);

        for (const int nodeIdx : stage0Exports)
        {
            scratchBase[static_cast<size_t> (nodeIdx)] = fn.float32ArrayElements;
            fn.float32ArrayElements += chunkSize;
        }

        for (const int nodeIdx : stage2Imports)
        {
            scratchBase[static_cast<size_t> (nodeIdx)] = fn.float32ArrayElements;
            fn.float32ArrayElements += chunkSize;
        }

        // All array regions after f32 shift by the same aligned byte count.
        const auto shift = static_cast<size_t> (fn.int32ArrayRegionOffset() - oldInt32Offset);
        for (auto& slot : fn.persistentState)
            if (slot.arraySize > 0 && slot.type != YdspValueType::float32Type)
                slot.byteOffset += shift;

        // Skip chunk setup and stream overlap checks when the controls have settled.
        std::vector<YdspIrBlock> newBlocks;
        auto& preInsts = movingControls ? newBlocks.emplace_back().insts : fn.blocks[0].insts;
        fn.blocks[0].term = YdspIrTerm::fallthrough;
        fn.blocks[0].termTarget = -1;
        fn.blocks[0].termTarget2 = -1;

        const int zeroI = emitConstI (preInsts, 0);
        const int oneI = emitConstI (preInsts, 1);
        const int chunkConst = emitConstI (preInsts, chunkSize);
        const int chunkMask = emitConstI (preInsts, chunkSize - 1);

        const int rem = newValue (YdspValueType::int32Type);
        preInsts.push_back ({ YdspIrOp::andI, rem, blockSizeVal, chunkMask });

        const int aligned = newValue (YdspValueType::int32Type);
        preInsts.push_back ({ YdspIrOp::subI, aligned, blockSizeVal, rem });

        const int tooSmall = newValue (YdspValueType::boolType);
        preInsts.push_back ({ YdspIrOp::ltI, tooSmall, blockSizeVal, chunkConst });

        const int chunkEnd = newValue (YdspValueType::int32Type);
        preInsts.push_back ({ YdspIrOp::selectB, chunkEnd, tooSmall, zeroI, aligned });

        // Guard the chunked outer loop if any stream store can overlap another
        // accessed stream within one chunk (excluding exact in-place alias dist == 0).
        std::vector<StreamRef> stores, accesses;

        const auto addUniqueStream = [] (std::vector<StreamRef>& list, StreamRef stream)
        {
            if (std::find (list.begin(), list.end(), stream) == list.end())
                list.push_back (stream);
        };

        for (const auto& node : nodes)
        {
            if (node.isLoadInput)
                addUniqueStream (accesses, { true, node.inst.memIndex });
            else if (node.isStoreOutput)
            {
                addUniqueStream (accesses, { false, node.inst.memIndex });
                addUniqueStream (stores, { false, node.inst.memIndex });
            }
        }

        std::vector<std::pair<StreamRef, StreamRef>> overlapPairs;

        for (const auto& store : stores)
            for (const auto& other : accesses)
                if (! (store == other)
                    && std::find (overlapPairs.begin(), overlapPairs.end(), std::make_pair (other, store)) == overlapPairs.end())
                    overlapPairs.emplace_back (store, other);

        int effectiveEnd = chunkEnd;

        if (! overlapPairs.empty())
        {
            std::vector<std::pair<StreamRef, int>> addresses;

            const auto addrOf = [&] (StreamRef stream)
            {
                for (const auto& [known, val] : addresses)
                    if (known == stream)
                        return val;

                const int val = newValue (YdspValueType::int64Type);
                preInsts.push_back ({ stream.isInput ? YdspIrOp::loadInputAddress : YdspIrOp::loadOutputAddress,
                                      val, -1, -1, -1, stream.slot });
                addresses.emplace_back (stream, val);
                return val;
            };

            const int64 chunkBytes = static_cast<int64> (chunkSize) * 4;
            const int zero64 = emitConstI (preInsts, 0, YdspValueType::int64Type);
            const int bias64 = emitConstI (preInsts, chunkBytes - 1, YdspValueType::int64Type);
            const int window64 = emitConstI (preInsts, 2 * chunkBytes - 1, YdspValueType::int64Type);

            int anyOverlap = -1;

            for (const auto& [first, second] : overlapPairs)
            {
                const int dist = newValue (YdspValueType::int64Type);
                preInsts.push_back ({ YdspIrOp::subI, dist, addrOf (first), addrOf (second) });

                const int shifted = newValue (YdspValueType::int64Type);
                preInsts.push_back ({ YdspIrOp::addI, shifted, dist, bias64 });

                const int inWindow = newValue (YdspValueType::boolType);
                preInsts.push_back ({ YdspIrOp::ltUI, inWindow, shifted, window64 });

                const int nonZero = newValue (YdspValueType::boolType);
                preInsts.push_back ({ YdspIrOp::neI, nonZero, dist, zero64 });

                const int pair = newValue (YdspValueType::boolType);
                preInsts.push_back ({ YdspIrOp::andB, pair, inWindow, nonZero });

                if (anyOverlap < 0)
                {
                    anyOverlap = pair;
                }
                else
                {
                    const int combined = newValue (YdspValueType::boolType);
                    preInsts.push_back ({ YdspIrOp::orB, combined, anyOverlap, pair });
                    anyOverlap = combined;
                }
            }

            effectiveEnd = newValue (YdspValueType::int32Type);
            preInsts.push_back ({ YdspIrOp::selectB, effectiveEnd, anyOverlap, zeroI, chunkEnd });
        }

        const int pos = newValue (YdspValueType::int32Type);
        preInsts.push_back ({ YdspIrOp::movI, pos, zeroI });

        // Build replacement blocks starting at block index 1.
        std::vector<YdspIrLoop> newLoops;

        const int outerHeaderBlock = 1 + static_cast<int> (newBlocks.size());
        newBlocks.emplace_back(); // placeholder for outerHeader

        newLoops.push_back ({ 0, outerHeaderBlock, -1, pos, { YdspLoopBoundKind::blockSize, 0 }, false });

        const auto cloneConstantNode = [&] (int nodeIdx, std::vector<YdspIrInst>& dest, std::vector<int>& cache) -> int
        {
            auto self = [&] (auto& rec, int idx) -> int
            {
                if (cache[static_cast<size_t> (idx)] >= 0)
                    return cache[static_cast<size_t> (idx)];

                auto copy = nodes[static_cast<size_t> (idx)].inst;

                for (int operand = 0; operand < 3; ++operand)
                {
                    const int dep = nodes[static_cast<size_t> (idx)].opNode[operand];

                    if (dep >= 0)
                        setOperand (copy, operand, rec (rec, dep));
                }

                if (copy.result >= 0)
                    copy.result = newValue (fn.valueTypes[static_cast<size_t> (copy.result)]);

                dest.push_back (copy);
                cache[static_cast<size_t> (idx)] = copy.result;
                return copy.result;
            };

            return self (self, nodeIdx);
        };

        const auto addStageLoop = [&] (int k, const std::vector<YdspIrInst>& stageInsts)
        {
            const int preIdx = 1 + static_cast<int> (newBlocks.size());
            const int hdrIdx = preIdx + 1;
            const int bdyIdx = preIdx + 2;
            const int nxtIdx = preIdx + 3;

            YdspIrBlock stagePre;
            stagePre.insts.push_back ({ YdspIrOp::movI, k, zeroI });
            stagePre.term = YdspIrTerm::fallthrough;
            newBlocks.push_back (std::move (stagePre));

            YdspIrBlock stageHdr;
            const int cond = newValue (YdspValueType::boolType);
            stageHdr.insts.push_back ({ YdspIrOp::ltI, cond, k, chunkConst });
            stageHdr.term = YdspIrTerm::branchIf;
            stageHdr.termCond = cond;
            stageHdr.termTarget = bdyIdx;
            stageHdr.termTarget2 = nxtIdx;
            newBlocks.push_back (std::move (stageHdr));

            YdspIrBlock stageBdy;
            stageBdy.insts = stageInsts;
            const int kNext = newValue (YdspValueType::int32Type);
            stageBdy.insts.push_back ({ YdspIrOp::addI, kNext, k, oneI });
            stageBdy.insts.back().overflowFreeIntegerArithmetic = true;
            stageBdy.insts.push_back ({ YdspIrOp::movI, k, kNext });
            stageBdy.term = YdspIrTerm::branch;
            stageBdy.termTarget = hdrIdx;
            newBlocks.push_back (std::move (stageBdy));

            YdspIrLoop stageLoop;
            stageLoop.id = static_cast<int> (newLoops.size());
            stageLoop.headerBlock = hdrIdx;
            stageLoop.exitBlock = nxtIdx;
            stageLoop.induction = k;
            stageLoop.bound = { YdspLoopBoundKind::constant, chunkSize };
            newLoops.push_back (stageLoop);
        };

        // ---- Stage 0 (optional pre-stateful stateless loop) ----
        if (useStage0)
        {
            const int k0 = newValue (YdspValueType::int32Type);
            std::vector<YdspIrInst> insts;
            std::vector<int> valMap (n, -1);

            bool needsStreamIdx = false;

            for (size_t i = 0; i < n; ++i)
                if (inStage0[i] && nodes[i].isLoadInput)
                    needsStreamIdx = true;

            int streamIdx = -1;

            if (needsStreamIdx)
            {
                streamIdx = newValue (YdspValueType::int32Type);
                insts.push_back ({ YdspIrOp::addI, streamIdx, pos, k0 });
            }

            for (size_t i = 0; i < n; ++i)
            {
                if (! inStage0[i])
                    continue;

                auto copy = nodes[i].inst;
                copy.distributedStage = 0;

                if (nodes[i].isLoadInput)
                {
                    copy.a = streamIdx;
                }
                else
                {
                    for (int operand = 0; operand < 3; ++operand)
                    {
                        const int dep = nodes[i].opNode[operand];

                        if (dep < 0)
                            continue;

                        const int mapped = inStage0[static_cast<size_t> (dep)]
                                             ? valMap[static_cast<size_t> (dep)]
                                             : cloneConstantNode (dep, insts, valMap);
                        setOperand (copy, operand, mapped);
                    }
                }

                if (copy.result >= 0 && ! nodes[i].writesCarried)
                    copy.result = newValue (fn.valueTypes[static_cast<size_t> (copy.result)]);

                valMap[i] = copy.result;
                insts.push_back (copy);

                if (scratchBase[i] >= 0)
                    insts.push_back ({ YdspIrOp::storeStateArrayF, -1, k0, copy.result, -1, scratchBase[i] });
            }

            addStageLoop (k0, insts);
        }

        // Stage 1 is the stateful core, stage 2 the optional stateless output loop.
        for (int stage = 1; stage <= (useStage2 ? 2 : 1); ++stage)
        {
            const auto inStage = [&] (size_t i) -> bool
            {
                return stage == 1 ? ! inStage0[i] && ! inStage2[i] : inStage2[i];
            };

            const auto needsInputReload = [&] (size_t i)
            {
                return nodes[i].isLoadInput && ! inStage (i);
            };

            const int k = newValue (YdspValueType::int32Type);
            std::vector<YdspIrInst> insts;
            std::vector<int> valMap (n, -1);

            bool needsStreamIdx = false;

            for (size_t i = 0; i < n; ++i)
            {
                if (! inStage (i))
                    continue;

                if (nodes[i].isLoadInput || nodes[i].isStoreOutput)
                {
                    needsStreamIdx = true;
                    break;
                }

                for (int operand = 0; operand < 3; ++operand)
                {
                    const int dep = nodes[i].opNode[operand];

                    if (dep >= 0 && needsInputReload (static_cast<size_t> (dep)))
                        needsStreamIdx = true;
                }
            }

            int streamIdx = -1;

            if (needsStreamIdx)
            {
                streamIdx = newValue (YdspValueType::int32Type);
                insts.push_back ({ YdspIrOp::addI, streamIdx, pos, k });
            }

            const auto loadScratch = [&] (size_t index)
            {
                const int loaded = newValue (YdspValueType::float32Type);
                insts.push_back ({ YdspIrOp::loadStateArrayF, loaded, k, -1, -1, scratchBase[index] });
                valMap[index] = loaded;
            };

            for (const int expIdx : stage0Exports)
            {
                bool used = false;

                for (size_t i = 0; i < n && ! used; ++i)
                {
                    if (! inStage (i))
                        continue;

                    for (int operand = 0; operand < 3; ++operand)
                        if (nodes[i].opNode[operand] == expIdx)
                            used = true;
                }

                if (used)
                    loadScratch (static_cast<size_t> (expIdx));
            }

            if (stage == 2)
                for (const int impIdx : stage2Imports)
                    loadScratch (static_cast<size_t> (impIdx));

            const auto reloadInput = [&] (size_t index)
            {
                auto load = nodes[index].inst;
                load.a = streamIdx;
                load.result = newValue (YdspValueType::float32Type);
                insts.push_back (load);
                valMap[index] = load.result;
            };

            // The host may pass one buffer for an input and the output of the
            // same index, so the reads left in this stage go before the write.
            const auto reloadInputsBeforeStore = [&] (size_t store)
            {
                for (size_t i = store + 1; i < n; ++i)
                {
                    if (! inStage (i))
                        continue;

                    for (const int dep : nodes[i].opNode)
                        if (dep >= 0 && valMap[static_cast<size_t> (dep)] < 0 && needsInputReload (static_cast<size_t> (dep))
                            && nodes[static_cast<size_t> (dep)].inst.memIndex == nodes[store].inst.memIndex)
                            reloadInput (static_cast<size_t> (dep));
                }
            };

            for (size_t i = 0; i < n; ++i)
            {
                if (! inStage (i))
                    continue;

                if (nodes[i].isStoreOutput)
                    reloadInputsBeforeStore (i);

                auto copy = nodes[i].inst;
                copy.distributedStage = stage;

                if (nodes[i].isLoadInput)
                {
                    copy.a = streamIdx;
                }
                else
                {
                    if (nodes[i].isStoreOutput)
                        copy.a = streamIdx;

                    for (int operand = 0; operand < 3; ++operand)
                    {
                        const int dep = nodes[i].opNode[operand];

                        if (dep < 0)
                            continue;

                        const auto depIdx = static_cast<size_t> (dep);

                        if (valMap[depIdx] < 0)
                        {
                            if (needsInputReload (depIdx))
                                reloadInput (depIdx);
                            else
                                cloneConstantNode (dep, insts, valMap);
                        }

                        setOperand (copy, operand, valMap[depIdx]);
                    }
                }

                if (copy.result >= 0 && ! nodes[i].writesCarried)
                    copy.result = newValue (fn.valueTypes[static_cast<size_t> (copy.result)]);

                valMap[i] = copy.result;
                insts.push_back (copy);

                if (stage == 1 && scratchBase[i] >= 0)
                    insts.push_back ({ YdspIrOp::storeStateArrayF, -1, k, copy.result, -1, scratchBase[i] });
            }

            addStageLoop (k, insts);
        }

        // ---- Outer latch ----
        {
            YdspIrBlock outerLatch;
            const int posNext = newValue (YdspValueType::int32Type);
            outerLatch.insts.push_back ({ YdspIrOp::addI, posNext, pos, chunkConst });
            outerLatch.insts.back().overflowFreeIntegerArithmetic = true;
            outerLatch.insts.push_back ({ YdspIrOp::movI, pos, posNext });
            outerLatch.term = YdspIrTerm::branch;
            outerLatch.termTarget = outerHeaderBlock;
            newBlocks.push_back (std::move (outerLatch));
        }

        const int tailPreheaderBlock = 1 + static_cast<int> (newBlocks.size());
        const int tailHeaderBlock = tailPreheaderBlock + 1;
        const int tailBodyBlock = tailPreheaderBlock + 2;
        const int newExitBlock = tailPreheaderBlock + 3;

        // Fill outerHeader now that tailPreheaderBlock is known.
        newLoops[0].exitBlock = tailPreheaderBlock;
        {
            auto& outerHdr = newBlocks[outerHeaderBlock - 1];
            const int outerCond = newValue (YdspValueType::boolType);
            outerHdr.insts.push_back ({ YdspIrOp::ltI, outerCond, pos, effectiveEnd });
            outerHdr.term = YdspIrTerm::branchIf;
            outerHdr.termCond = outerCond;
            outerHdr.termTarget = outerHeaderBlock + 1;
            outerHdr.termTarget2 = tailPreheaderBlock;
        }

        // ---- Scalar remainder tail loop ----
        {
            YdspIrBlock tailPre;
            tailPre.insts.push_back ({ YdspIrOp::movI, origLoop.induction, pos });
            tailPre.term = YdspIrTerm::fallthrough;
            newBlocks.push_back (std::move (tailPre));

            auto tailHdr = std::move (fn.blocks[1]);
            tailHdr.termTarget = tailBodyBlock;
            tailHdr.termTarget2 = newExitBlock;
            newBlocks.push_back (std::move (tailHdr));

            auto tailBdy = std::move (fn.blocks[2]);
            tailBdy.term = YdspIrTerm::branch;
            tailBdy.termTarget = tailHeaderBlock;
            newBlocks.push_back (std::move (tailBdy));

            YdspIrLoop tailLoop;
            tailLoop.id = static_cast<int> (newLoops.size());
            tailLoop.headerBlock = tailHeaderBlock;
            tailLoop.exitBlock = newExitBlock;
            tailLoop.induction = origLoop.induction;
            tailLoop.bound = { YdspLoopBoundKind::blockSize, 0 };
            newLoops.push_back (tailLoop);
        }

        // Splice newBlocks in place of old blocks [1, 3) and rebase old blocks >= 3.
        const int delta = newExitBlock - 3;

        for (size_t b = 3; b < fn.blocks.size(); ++b)
        {
            auto& block = fn.blocks[b];

            if (block.termTarget >= 3)
                block.termTarget += delta;

            if (block.termTarget2 >= 3)
                block.termTarget2 += delta;
        }

        fn.blocks.erase (fn.blocks.begin() + 1, fn.blocks.begin() + 3);
        fn.blocks.insert (fn.blocks.begin() + 1,
                          std::make_move_iterator (newBlocks.begin()),
                          std::make_move_iterator (newBlocks.end()));

        fn.loops = std::move (newLoops);
    }

    YdspIrFunction& fn;
    const int vectorWidth;
    const bool roundedControls;
    int numValues = 0;

    std::vector<bool> isCarried;
    std::vector<Node> nodes;
    std::vector<bool> inStage0;
    std::vector<bool> inStage2;
    std::vector<int> stage0Exports;
    std::vector<int> stage2Imports;
    bool useStage0 = false;
    bool useStage2 = false;
};

} // namespace

//==============================================================================

bool YdspOptimizer::distributeSampleLoop (YdspIrFunction& fn)
{
    return SampleLoopDistributor (fn, vectorWidth, roundedControlSpecializationEnabled).run();
}

} // namespace yup
