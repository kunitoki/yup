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

bool YdspOptimizer::foldFixedMixes (YdspIrFunction& fn)
{
    using Op = YdspIrOp;

    // A signal, and the fixed value a mix multiplies it by: -1 where it does not.
    struct Term
    {
        int signal, factor;
    };

    using Insts = std::vector<YdspIrInst>;

    constexpr size_t maxSignals = 64;
    bool changed = false;

    for (const auto& loop : fn.loops)
    {
        const auto body = loop.headerBlock + 1;

        const auto jumpsToLoop = [&loop] (const YdspIrBlock& block)
        {
            return block.termTarget == loop.headerBlock || block.termTarget2 == loop.headerBlock;
        };

        // The block in front works the factors out, once each time the loop is entered.
        if (loop.unrolled || loop.headerBlock < 1 || loop.exitBlock != body + 1
            || fn.blocks[body - 2].term != YdspIrTerm::fallthrough
            || std::count_if (fn.blocks.begin(), fn.blocks.end(), jumpsToLoop) != 1)
            continue;

        auto& insts = fn.blocks[body].insts;
        const YdspValueUseCounts counts (fn);
        const auto numValues = fn.valueTypes.size();
        std::vector<char> varies (numValues, 0), mixed (numValues, 0);

        for (const auto b : { loop.headerBlock, body })
            for (const auto& inst : fn.blocks[b].insts)
                if (inst.result >= 0)
                    varies[inst.result] = 1;

        // Still what it is now when the outputs are written.
        const auto isSignal = [&] (int value)
        {
            return varies[value] && counts.definedOnce (value);
        };

        const auto isMix = [&] (const YdspIrInst& inst)
        {
            if (! counts.definedOnce (inst.result) || fn.laneCountOf (inst.result) != 1
                || fn.valueTypes[inst.result] != YdspValueType::float32Type)
                return false;

            if (inst.op == Op::addF || inst.op == Op::subF)
                return isSignal (inst.a) && isSignal (inst.b);

            return ((inst.op == Op::mulF || inst.op == Op::divF) && isSignal (inst.a) && ! varies[inst.b])
                || (inst.op == Op::mulF && ! varies[inst.a] && isSignal (inst.b));
        };

        for (auto inst = insts.rbegin(); inst != insts.rend(); ++inst)
            if (inst->op == Op::storeOutput)
                mixed[inst->b] = 1;
            else if (isMix (*inst) && mixed[inst->result])
                mixed[inst->a] = mixed[inst->b] = 1;

        const auto emit = [&fn] (Insts& target, Op op, int a, int b)
        {
            fn.valueTypes.push_back (YdspValueType::float32Type);
            if (! fn.valueLanes.empty())
                fn.valueLanes.push_back (1);
            target.push_back ({ op, static_cast<int> (fn.valueTypes.size()) - 1, a, b });
            return target.back().result;
        };

        Insts setup;

        const auto combine = [&] (Op op, int a, int b)
        {
            if (op == Op::mulF && a < 0)
                return b;

            for (auto* factor : { &a, &b })
                if (*factor < 0)
                {
                    *factor = emit (setup, Op::constF, -1, -1);
                    setup.back().fvalue = 1.0;
                }

            return emit (setup, op, a, op == Op::negF ? -1 : b);
        };

        std::vector<std::vector<Term>> mixes (numValues);

        const auto mixOf = [&mixes] (int value)
        {
            return mixes[value].empty() ? std::vector<Term> { { value, -1 } } : mixes[value];
        };

        for (const auto& inst : insts)
        {
            if (! isMix (inst) || ! mixed[inst.result])
                continue;

            const bool scalesB = ! varies[inst.a];
            auto mix = mixOf (scalesB ? inst.b : inst.a);

            if (inst.op == Op::mulF || inst.op == Op::divF)
                for (auto& term : mix)
                    term.factor = combine (inst.op, term.factor, scalesB ? inst.a : inst.b);
            else
                for (const auto& term : mixOf (inst.b))
                {
                    const auto hasSameSignal = [&term] (const Term& other)
                    {
                        return other.signal == term.signal;
                    };

                    const auto same = std::find_if (mix.begin(), mix.end(), hasSameSignal);

                    if (same != mix.end())
                        same->factor = combine (inst.op, same->factor, term.factor);
                    else
                        mix.push_back ({ term.signal, inst.op == Op::addF ? term.factor : combine (Op::negF, term.factor, term.factor) });
                }

            if (mix.size() <= maxSignals)
                mixes[inst.result] = std::move (mix);
        }

        Insts rewritten;

        for (auto inst : insts)
        {
            if (inst.op == Op::storeOutput)
            {
                int sum = -1;

                for (const auto& [signal, factor] : mixes[inst.b])
                {
                    const auto scaled = factor < 0 ? signal : emit (rewritten, Op::mulF, signal, factor);
                    sum = sum < 0 ? scaled : emit (rewritten, Op::addF, sum, scaled);
                }

                inst.b = sum < 0 ? inst.b : sum;
            }

            rewritten.push_back (inst);
        }

        // What only the outputs read is no longer needed.
        auto uses = counts.uses;
        int removed = 0;

        for (auto inst = insts.rbegin(); inst != insts.rend(); ++inst)
            if (inst->op == Op::storeOutput)
                --uses[inst->b];
            else if (inst->result >= 0 && uses[inst->result] == 0 && ! mixes[inst->result].empty())
            {
                --uses[inst->a];
                --uses[inst->b];
                ++removed;
            }

        // Worth it when an eighth of the work goes: later passes know some of the shapes this
        // takes apart. And when a short block already pays for the factors.
        const int saved = removed - static_cast<int> (rewritten.size() - insts.size());

        if (saved * 8 < std::max (removed, static_cast<int> (setup.size())) || saved == 0)
        {
            fn.valueTypes.resize (numValues);
            if (! fn.valueLanes.empty())
                fn.valueLanes.resize (numValues);
            continue;
        }

        insts = std::move (rewritten);
        auto& before = fn.blocks[body - 2].insts;
        before.insert (before.end(), setup.begin(), setup.end());
        changed = true;
    }

    return changed;
}

} // namespace yup
