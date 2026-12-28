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

// Recover the loop arguments after SSA lowering, on the body the transform
// will actually rewrite. A read on the defining instruction sees the old value.
struct LoopValue
{
    int definitions = 0, outsideDefinitions = 0;
    int uses = 0, outsideUses = 0;
    int firstDefinition = -1, firstUse = -1;
    bool definedInHeader = false;

    bool definedOnce() const noexcept { return definitions + outsideDefinitions == 1; }
    bool readsIncoming() const noexcept { return firstUse >= 0 && firstUse <= firstDefinition; }
    bool crossesBoundary() const noexcept { return definitions > 0 && (readsIncoming() || outsideDefinitions || outsideUses); }
    bool isLocal() const noexcept { return definitions == 1 && ! crossesBoundary(); }
};

bool analyseLoopValues (const YdspIrFunction& fn, int header, int body, std::vector<LoopValue>& values)
{
    const int count = static_cast<int> (fn.valueTypes.size());
    values.assign (fn.valueTypes.size(), {});
    for (int b = 0; b < static_cast<int> (fn.blocks.size()); ++b)
    {
        const auto& block = fn.blocks[b];
        const auto read = [&] (int v, int index)
        {
            auto& value = values[v];
            if (b != body)
                ++value.outsideUses;
            else if (++value.uses == 1)
                value.firstUse = index;
        };
        for (int i = 0; i < static_cast<int> (block.insts.size()); ++i)
        {
            const auto& inst = block.insts[i];
            if (inst.result >= count || inst.op == YdspIrOp::phi)
                return false;
            if (inst.result >= 0)
            {
                auto& value = values[inst.result];
                value.definedInHeader |= b == header;
                if (b != body)
                    ++value.outsideDefinitions;
                else if (++value.definitions == 1)
                    value.firstDefinition = i;
            }
            bool valid = true;
            forEachValueOperand (inst, [&] (int v)
            {
                if (v >= count)
                    valid = false;
                else
                    read (v, i);
            });
            if (! valid)
                return false;
        }
        if (block.termCond >= count)
            return false;
        if (block.termCond >= 0)
            read (block.termCond, static_cast<int> (block.insts.size()));
    }
    return true;
}

bool hasValueResult (YdspIrOp op)
{
    switch (op)
    {
        case YdspIrOp::constF:
        case YdspIrOp::constI:
        case YdspIrOp::constB:
        case YdspIrOp::loadBlockSize:
        case YdspIrOp::loadSampleRate:
        case YdspIrOp::loadSample:
        case YdspIrOp::loadSampleField:
        case YdspIrOp::loadContext:
        case YdspIrOp::loadParam:
        case YdspIrOp::loadParamOut:
        case YdspIrOp::loadStateF:
        case YdspIrOp::loadStateI:
        case YdspIrOp::loadStateArrayF:
        case YdspIrOp::loadStateArrayI:
        case YdspIrOp::loadInput:
        case YdspIrOp::loadOutput:
        case YdspIrOp::loadEventFieldF:
        case YdspIrOp::loadEventFieldI:
        case YdspIrOp::addF:
        case YdspIrOp::subF:
        case YdspIrOp::mulF:
        case YdspIrOp::divF:
        case YdspIrOp::negF:
        case YdspIrOp::addI:
        case YdspIrOp::subI:
        case YdspIrOp::mulI:
        case YdspIrOp::divI:
        case YdspIrOp::modI:
        case YdspIrOp::negI:
        case YdspIrOp::wrapI:
        case YdspIrOp::minI:
        case YdspIrOp::maxI:
        case YdspIrOp::absI:
        case YdspIrOp::clampI:
        case YdspIrOp::signI:
        case YdspIrOp::andI:
        case YdspIrOp::orI:
        case YdspIrOp::xorI:
        case YdspIrOp::shlI:
        case YdspIrOp::shrI:
        case YdspIrOp::eqF:
        case YdspIrOp::neF:
        case YdspIrOp::ltF:
        case YdspIrOp::leF:
        case YdspIrOp::gtF:
        case YdspIrOp::geF:
        case YdspIrOp::eqI:
        case YdspIrOp::neI:
        case YdspIrOp::ltI:
        case YdspIrOp::ltUI:
        case YdspIrOp::leI:
        case YdspIrOp::gtI:
        case YdspIrOp::geI:
        case YdspIrOp::andB:
        case YdspIrOp::orB:
        case YdspIrOp::notB:
        case YdspIrOp::itof:
        case YdspIrOp::ftoi:
        case YdspIrOp::extI:
        case YdspIrOp::truncI:
        case YdspIrOp::extF:
        case YdspIrOp::truncF:
        case YdspIrOp::absF:
        case YdspIrOp::sqrtF:
        case YdspIrOp::floorF:
        case YdspIrOp::ceilF:
        case YdspIrOp::rintF:
        case YdspIrOp::sinF:
        case YdspIrOp::cosF:
        case YdspIrOp::tanF:
        case YdspIrOp::asinF:
        case YdspIrOp::acosF:
        case YdspIrOp::atanF:
        case YdspIrOp::sinhF:
        case YdspIrOp::coshF:
        case YdspIrOp::tanhF:
        case YdspIrOp::expF:
        case YdspIrOp::logF:
        case YdspIrOp::log10F:
        case YdspIrOp::signF:
        case YdspIrOp::powF:
        case YdspIrOp::minF:
        case YdspIrOp::maxF:
        case YdspIrOp::fmodF:
        case YdspIrOp::atan2F:
        case YdspIrOp::clampF:
        case YdspIrOp::lerpF:
        case YdspIrOp::fmaF:
        case YdspIrOp::fmsubF:
        case YdspIrOp::asinhF:
        case YdspIrOp::acoshF:
        case YdspIrOp::atanhF:
        case YdspIrOp::roundF:
        case YdspIrOp::copysignF:
        case YdspIrOp::selectB:
        case YdspIrOp::movF:
        case YdspIrOp::movI:
        case YdspIrOp::movB:
        case YdspIrOp::bitcastFtoI:
        case YdspIrOp::bitcastItoF:
        case YdspIrOp::vinsertF:
        case YdspIrOp::vextractF:
        case YdspIrOp::vslideF:
        case YdspIrOp::vdeinterleaveF:
        case YdspIrOp::vinterleaveF:
        case YdspIrOp::phi:
            return true;

        // `vsplat` and `vreduceAddF` are deliberately absent. They are pure, so
        // listing them would be sound for dead-code elimination - but it would
        // also expose them to constant folding and copy propagation, which know
        // nothing about lanes and would happily fold a splat of a literal into a
        // scalar constant. Only the vectorizer creates them, it runs after every
        // pass here, and it never creates one that is unused.
        default:
            return false;
    }
}

//==============================================================================

bool isConstantOp (YdspIrOp op)
{
    return op == YdspIrOp::constF || op == YdspIrOp::constI || op == YdspIrOp::constB;
}

bool isPackedFloatOp (YdspIrOp op, bool allowVectorMath, bool allowPackedFma, bool allowFastMath) noexcept
{
    switch (op)
    {
        case YdspIrOp::addF:
        case YdspIrOp::subF:
        case YdspIrOp::mulF:
        case YdspIrOp::divF:
        case YdspIrOp::minF:
        case YdspIrOp::maxF:
        case YdspIrOp::negF:
        case YdspIrOp::absF:
        case YdspIrOp::sqrtF:
        case YdspIrOp::floorF:
        case YdspIrOp::ceilF:
        case YdspIrOp::rintF:
        case YdspIrOp::clampF:
        case YdspIrOp::lerpF:
        case YdspIrOp::movF:
            return true;

        default:
            break;
    }

    // A spelled fma()/fmsub() may widen only when the target actually has a
    // packed fused multiply-add: x86's vector FMA lowering emits vfmadd213ps
    // unconditionally, so an SSE2 target would fault on the widened loop (the
    // contraction pass forms widened fmaF under the same flag).
    if (allowPackedFma)
    {
        switch (op)
        {
            case YdspIrOp::fmaF:
            case YdspIrOp::fmsubF:
                return true;

            default:
                break;
        }
    }

    // The SLEEF-backed transcendental family: only reachable once the target
    // reported vector math (native builds link sleef_library). Under fastMath,
    // the 9 IR-lowered transcendentals run inline without SLEEF on every
    // SIMD target (including AVX2 8-lane and WASM SIMD128).
    if (allowFastMath && isInlineFastMathTranscendental (op))
        return true;

    return allowVectorMath && isTranscendental (op);
}

} // namespace

namespace detail
{

inline void collectCfgSuccessors (const YdspIrFunction& fn, int blockIndex, std::vector<int>& out)
{
    out.clear();

    if (blockIndex < 0 || blockIndex >= static_cast<int> (fn.blocks.size()))
        return;

    const auto& block = fn.blocks[static_cast<size_t> (blockIndex)];

    const auto pushUnique = [&] (int target)
    {
        if (target >= 0 && target < static_cast<int> (fn.blocks.size())
            && std::find (out.begin(), out.end(), target) == out.end())
            out.push_back (target);
    };

    switch (block.term)
    {
        case YdspIrTerm::fallthrough:
            pushUnique (blockIndex + 1);
            break;

        case YdspIrTerm::branch:
            pushUnique (block.termTarget);
            break;

        case YdspIrTerm::branchIf:
            pushUnique (block.termTarget);
            pushUnique (block.termTarget2);
            break;
    }
}

struct YdspDomTree
{
    int numBlocks = 0;
    std::vector<int> rpo;
    std::vector<int> rpoIndex;
    std::vector<std::vector<int>> preds;
    std::vector<std::vector<int>> succs;
    std::vector<int> idom;
    std::vector<std::vector<int>> domChildren;
    std::vector<int> domIn;
    std::vector<int> domOut;

    explicit YdspDomTree (const YdspIrFunction& fn)
    {
        build (fn);
    }

    void build (const YdspIrFunction& fn)
    {
        numBlocks = static_cast<int> (fn.blocks.size());
        rpo.clear();
        rpoIndex.assign (static_cast<size_t> (numBlocks), -1);
        preds.assign (static_cast<size_t> (numBlocks), {});
        succs.assign (static_cast<size_t> (numBlocks), {});
        idom.assign (static_cast<size_t> (numBlocks), -1);
        domChildren.assign (static_cast<size_t> (numBlocks), {});
        domIn.assign (static_cast<size_t> (numBlocks), -1);
        domOut.assign (static_cast<size_t> (numBlocks), -1);

        if (numBlocks == 0)
            return;

        std::vector<char> visited (static_cast<size_t> (numBlocks), 0);
        std::vector<int> postorder;
        postorder.reserve (static_cast<size_t> (numBlocks));

        struct Frame
        {
            int block = 0;
            size_t nextSucc = 0;
        };

        std::vector<Frame> stack;
        visited[0] = 1;
        collectCfgSuccessors (fn, 0, succs[0]);
        stack.push_back ({ 0, 0 });

        while (! stack.empty())
        {
            auto& top = stack.back();
            const auto& blockSuccs = succs[static_cast<size_t> (top.block)];

            if (top.nextSucc < blockSuccs.size())
            {
                const int next = blockSuccs[top.nextSucc++];

                if (! visited[static_cast<size_t> (next)])
                {
                    visited[static_cast<size_t> (next)] = 1;
                    collectCfgSuccessors (fn, next, succs[static_cast<size_t> (next)]);
                    stack.push_back ({ next, 0 });
                }
            }
            else
            {
                postorder.push_back (top.block);
                stack.pop_back();
            }
        }

        rpo.assign (postorder.rbegin(), postorder.rend());

        for (int i = 0; i < static_cast<int> (rpo.size()); ++i)
            rpoIndex[static_cast<size_t> (rpo[static_cast<size_t> (i)])] = i;

        for (const int b : rpo)
            for (const int s : succs[static_cast<size_t> (b)])
                preds[static_cast<size_t> (s)].push_back (b);

        idom[0] = 0;

        const auto intersect = [this] (int b1, int b2) noexcept -> int
        {
            int f1 = b1;
            int f2 = b2;

            while (f1 != f2)
            {
                while (rpoIndex[static_cast<size_t> (f1)] > rpoIndex[static_cast<size_t> (f2)])
                    f1 = idom[static_cast<size_t> (f1)];

                while (rpoIndex[static_cast<size_t> (f2)] > rpoIndex[static_cast<size_t> (f1)])
                    f2 = idom[static_cast<size_t> (f2)];
            }

            return f1;
        };

        for (bool changed = true; changed;)
        {
            changed = false;

            for (size_t i = 1; i < rpo.size(); ++i)
            {
                const int b = rpo[i];
                int newIdom = -1;

                for (const int p : preds[static_cast<size_t> (b)])
                {
                    if (idom[static_cast<size_t> (p)] >= 0)
                    {
                        newIdom = p;
                        break;
                    }
                }

                if (newIdom < 0)
                    continue;

                for (const int p : preds[static_cast<size_t> (b)])
                    if (p != newIdom && idom[static_cast<size_t> (p)] >= 0)
                        newIdom = intersect (p, newIdom);

                if (idom[static_cast<size_t> (b)] != newIdom)
                {
                    idom[static_cast<size_t> (b)] = newIdom;
                    changed = true;
                }
            }
        }

        for (size_t i = 1; i < rpo.size(); ++i)
        {
            const int b = rpo[i];
            const int parent = idom[static_cast<size_t> (b)];

            if (parent >= 0)
                domChildren[static_cast<size_t> (parent)].push_back (b);
        }

        int timer = 0;
        std::vector<Frame> domStack;
        domIn[0] = timer++;
        domStack.push_back ({ 0, 0 });

        while (! domStack.empty())
        {
            auto& top = domStack.back();
            const auto& children = domChildren[static_cast<size_t> (top.block)];

            if (top.nextSucc < children.size())
            {
                const int child = children[top.nextSucc++];
                domIn[static_cast<size_t> (child)] = timer++;
                domStack.push_back ({ child, 0 });
            }
            else
            {
                domOut[static_cast<size_t> (top.block)] = timer++;
                domStack.pop_back();
            }
        }
    }

    bool isReachable (int b) const noexcept
    {
        return b >= 0 && b < numBlocks && rpoIndex[static_cast<size_t> (b)] >= 0;
    }

    bool dominates (int a, int b) const noexcept
    {
        if (! isReachable (a) || ! isReachable (b))
            return false;

        return domIn[static_cast<size_t> (a)] <= domIn[static_cast<size_t> (b)]
            && domOut[static_cast<size_t> (b)] <= domOut[static_cast<size_t> (a)];
    }

    std::vector<std::vector<int>> computeDominanceFrontiers() const
    {
        std::vector<std::vector<int>> df (static_cast<size_t> (numBlocks));

        for (const int b : rpo)
        {
            if (b == 0)
                continue;

            const auto& bPreds = preds[static_cast<size_t> (b)];

            if (bPreds.size() < 2)
                continue;

            const int stop = idom[static_cast<size_t> (b)];

            for (const int p : bPreds)
            {
                int runner = p;

                while (runner >= 0 && runner != stop)
                {
                    auto& frontier = df[static_cast<size_t> (runner)];

                    if (std::find (frontier.begin(), frontier.end(), b) == frontier.end())
                        frontier.push_back (b);

                    if (runner == 0)
                        break;

                    runner = idom[static_cast<size_t> (runner)];
                }
            }
        }

        return df;
    }
};

} // namespace detail

//==============================================================================

// The operations that always lower to a call, which only the registers the
// calling convention preserves survive.
bool isCallBoundary (YdspIrOp op) noexcept
{
    // exp() is inlined where it is fast math
    return op != YdspIrOp::expF && isLibraryCall (op);
}

namespace detail
{

void mergeStraightLineBlocks (YdspIrFunction& fn)
{
    for (const auto& block : fn.blocks)
        for (const auto& inst : block.insts)
            if (inst.op == YdspIrOp::phi)
                return;

    bool merged = true;

    while (merged)
    {
        merged = false;

        for (size_t b = 0; b + 1 < fn.blocks.size(); ++b)
        {
            const auto& cur = fn.blocks[b];
            const bool flowsToNext = cur.term == YdspIrTerm::fallthrough
                                  || (cur.term == YdspIrTerm::branch && cur.termTarget == static_cast<int> (b + 1));

            if (! flowsToNext)
                continue;

            const int nextIdx = static_cast<int> (b + 1);
            bool hasOtherPred = false;

            for (size_t other = 0; other < fn.blocks.size(); ++other)
            {
                if (other == b)
                    continue;

                const auto& ob = fn.blocks[other];

                if (ob.termTarget == nextIdx || ob.termTarget2 == nextIdx
                    || (ob.term == YdspIrTerm::fallthrough && static_cast<int> (other + 1) == nextIdx))
                {
                    hasOtherPred = true;
                    break;
                }
            }

            if (hasOtherPred)
                continue;

            bool loopBoundary = false;

            for (const auto& loop : fn.loops)
                if (loop.headerBlock == nextIdx || loop.exitBlock == nextIdx)
                    loopBoundary = true;

            if (loopBoundary)
                continue;

            auto& dst = fn.blocks[b];
            auto& src = fn.blocks[static_cast<size_t> (nextIdx)];

            dst.insts.insert (dst.insts.end(), src.insts.begin(), src.insts.end());
            dst.term = src.term;
            dst.termCond = src.termCond;
            dst.termTarget = src.termTarget;
            dst.termTarget2 = src.termTarget2;
            dst.preservesConditionalEvaluation = dst.preservesConditionalEvaluation || src.preservesConditionalEvaluation;

            fn.blocks.erase (fn.blocks.begin() + nextIdx);

            const auto rebase = [nextIdx] (int& target)
            {
                if (target > nextIdx)
                    --target;
            };

            for (auto& blk : fn.blocks)
            {
                rebase (blk.termTarget);
                rebase (blk.termTarget2);
            }

            for (auto& loop : fn.loops)
            {
                rebase (loop.headerBlock);
                rebase (loop.exitBlock);
            }

            merged = true;
            break;
        }
    }
}

} // namespace detail

} // namespace yup
