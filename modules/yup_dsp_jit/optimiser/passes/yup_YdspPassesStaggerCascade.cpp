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

/** Runs the stages of a filter cascade next to each other instead of one after the other.

        for n in 0..blockSize { head; for k in 0..stages { x = stage (k, x) } tail }

    Stage k needs what stage k - 1 made of the same sample, and its own state after the
    sample before. So one step can run every stage at once, four to a vector, when stage k
    works on the sample `lag * k` behind the one that arrives. Each operation keeps its
    operands, and with them its rounding.

    The first `lead` steps fill the cascade and the last ones empty it: the stages whose
    sample is outside of the block keep their state then. A block of fewer than `lead`
    samples is over before the cascade is full, so that no steps are left in between.
*/
class CascadeStaggerer
{
    using Op = YdspIrOp;
    using Type = YdspValueType;
    using Insts = std::vector<YdspIrInst>;
    using Values = std::unordered_map<int, int>;

    enum class Phase
    {
        filling,
        steady,
        emptying
    };

    /** Four neighboring stages. The last ones overlap those before them when `stages` is no
        multiple of four: both then compute the same values. */
    struct Unit
    {
        int first = 0;
        int index = -1;             // `first` as a value
        int starts = -1;            // the step that brings the first sample to each stage
        int ends = -1;              // the one after the last sample
        std::vector<int> outputs;   // of the last `lag` steps, newest first
        std::vector<int> states;    // parallel to `written`
    };

    static constexpr int lanes = 4;
    static constexpr int lag = 2; // a step more than needed, for the latency of a stage
    static constexpr int addedBlocks = 11;

public:
    CascadeStaggerer (YdspIrFunction& functionToRewrite, int cascadeLoop)
        : fn (functionToRewrite)
        , innerLoop (cascadeLoop)
        , inner (functionToRewrite.loops[static_cast<size_t> (cascadeLoop)])
        , header (inner.headerBlock - 2)
        , stages (inner.bound.constant)
        , lead (lag * (inner.bound.constant - 1))
    {
    }

    /** Matches the blocks of the nest: outer header, head, inner header, body, tail. */
    bool findNest()
    {
        if (inner.unrolled || inner.settledFallback >= 0 || inner.bound.kind != YdspLoopBoundKind::constant
            || stages < lanes || header < 1 || inner.exitBlock != header + 4
            || header + 5 >= static_cast<int> (fn.blocks.size()))
            return false;

        const auto outer = std::find_if (fn.loops.begin(), fn.loops.end(), [this] (const YdspIrLoop& loop)
        {
            return loop.headerBlock == header && loop.exitBlock == header + 5 && ! loop.unrolled
                && loop.settledFallback < 0 && loop.bound.kind == YdspLoopBoundKind::blockSize;
        });

        if (outer == fn.loops.end())
            return false;

        outerLoop = static_cast<size_t> (outer - fn.loops.begin());
        sample = outer->induction;

        const auto isHeader = [this] (int offset, int counter, int exit)
        {
            const auto& block = blockAt (offset);

            return block.insts.size() == 1 && block.insts.front().op == Op::ltI && block.insts.front().a == counter
                && block.term == YdspIrTerm::branchIf && block.termCond == block.insts.front().result
                && block.termTarget == header + offset + 1 && block.termTarget2 == header + exit;
        };

        const auto continuesAt = [this] (int offset, YdspIrTerm term, int target)
        {
            const auto& block = blockAt (offset);
            return block.term == term && (term == YdspIrTerm::fallthrough || block.termTarget == header + target);
        };

        if (! isHeader (0, sample, 5) || ! isHeader (2, inner.induction, 4)
            || ! continuesAt (-1, YdspIrTerm::fallthrough, 0) || ! continuesAt (1, YdspIrTerm::fallthrough, 2)
            || ! continuesAt (3, YdspIrTerm::branch, 2) || ! continuesAt (4, YdspIrTerm::branch, 0))
            return false;

        std::vector<int> successors;

        for (int b = 0; b < static_cast<int> (fn.blocks.size()); ++b)
        {
            if (b == header - 1 || isInNest (b))
                continue;

            detail::collectCfgSuccessors (fn, b, successors);

            if (std::any_of (successors.begin(), successors.end(), [this] (int next) { return isInNest (next); }))
                return false;
        }

        return true;
    }

    /** Adds up every sum of a stage in the order its terms get ready, so that what the step
        before has computed goes through one more fused operation only. Changes the rounding. */
    void orderSums (YdspIrFunction& source) const
    {
        enum { early, arriving, stepBefore, sameStep };

        struct Term
        {
            int ready = early;
            int value = -1;
            int a = -1, b = -1; // the factors of a product
            bool negative = false;
        };

        auto& insts = source.blocks[static_cast<size_t> (header + 3)].insts;
        const YdspValueUseCounts counts (source);
        std::vector<const YdspIrInst*> definition (source.valueTypes.size(), nullptr);
        std::vector<int> ready (source.valueTypes.size(), early);
        Values stored;

        for (const auto& inst : insts)
        {
            if (inst.op == Op::floorF) // one bit can move it by a whole step
                return;

            if (inst.op == Op::storeStateArrayF)
                stored[inst.memIndex] = inst.b;
            else if (inst.result >= 0 && counts.definedOnce (inst.result))
                definition[static_cast<size_t> (inst.result)] = &inst;
            else if (inst.op == Op::movF)
                ready[static_cast<size_t> (inst.result)] = arriving;
        }

        const auto isSum = [&] (const YdspIrInst& inst)
        {
            return (inst.op == Op::addF || inst.op == Op::subF) && ! inst.keepsSeparateRounding
                && source.valueTypes[static_cast<size_t> (inst.result)] == Type::float32Type;
        };

        const auto collect = [&] (auto&& self, int value, bool negative, std::vector<Term>& terms) -> void
        {
            const auto* inst = counts.useCount (value) == 1 ? definition[static_cast<size_t> (value)] : nullptr;

            if (inst != nullptr && isSum (*inst))
            {
                self (self, inst->a, negative, terms);
                self (self, inst->b, negative != (inst->op == Op::subF), terms);
            }
            else if (inst != nullptr && inst->op == Op::mulF)
            {
                terms.push_back ({ jmax (ready[static_cast<size_t> (inst->a)], ready[static_cast<size_t> (inst->b)]), value, inst->a, inst->b, negative });
            }
            else
            {
                terms.push_back ({ ready[static_cast<size_t> (value)], value, -1, -1, negative });
            }
        };

        Insts ordered;
        size_t i = 0;

        // Up to the new value of the signal, which the terms before it must not see.
        for (; i < insts.size() && (insts[i].result < 0 || counts.definedOnce (insts[i].result)); ++i)
        {
            const auto& inst = insts[i];

            if (inst.op == Op::loadStateArrayF)
            {
                const auto found = stored.find (inst.memIndex);
                const auto* origin = found != stored.end() ? definition[static_cast<size_t> (found->second)] : nullptr;

                if (origin != nullptr && origin->op != Op::loadStateArrayF)
                    ready[static_cast<size_t> (inst.result)] = stepBefore;
            }
            else if (inst.result >= 0)
            {
                for (const int operand : { inst.a, inst.b, inst.c })
                    if (operand >= 0 && ready[static_cast<size_t> (operand)] != early)
                        ready[static_cast<size_t> (inst.result)] = sameStep;
            }

            std::vector<Term> terms;

            if (isSum (inst))
            {
                collect (collect, inst.a, false, terms);
                collect (collect, inst.b, inst.op == Op::subF, terms);
                std::stable_sort (terms.begin(), terms.end(), [] (const Term& a, const Term& b) { return a.ready < b.ready; });
            }

            auto first = std::find_if (terms.begin(), terms.end(), [] (const Term& term) { return ! term.negative; });

            if (first == terms.end())
            {
                ordered.push_back (inst);
                continue;
            }

            // x + a * b is one operation, a * b + x would be two.
            if (const auto next = first + 1; first->a >= 0 && next != terms.end() && next->a < 0 && ! next->negative)
                first = next;

            std::rotate (terms.begin(), first, first + 1);
            int sum = terms.front().value;

            for (size_t t = 1; t < terms.size(); ++t)
            {
                const auto& term = terms[t];
                const bool last = t + 1 == terms.size();
                const int result = last ? inst.result : static_cast<int> (source.valueTypes.size());

                if (! last)
                    source.valueTypes.push_back (Type::float32Type);

                if (term.a >= 0)
                    ordered.push_back ({ term.negative ? Op::fmsubF : Op::fmaF, result, term.a, term.b, sum });
                else
                    ordered.push_back ({ term.negative ? Op::subF : Op::addF, result, sum, term.value });

                ordered.back().isContraction = term.a >= 0;
                sum = result;
            }
        }

        ordered.insert (ordered.end(), insts.begin() + static_cast<std::ptrdiff_t> (i), insts.end());
        insts = std::move (ordered);
        source.valueLanes.resize (source.valueTypes.size(), 1);
    }

    /** Takes the instructions of the nest from `source`, a copy of the function, when a stage
        only depends on the signal, its state and what never changes in the nest. */
    bool takeInstructions (YdspIrFunction& source)
    {
        for (const int offset : { 1, 3, 4 })
            for (auto& inst : source.blocks[static_cast<size_t> (header + offset)].insts)
                inst.keepsSeparateRounding = inst.keepsOrder = true;

        const auto instsAt = [&] (int offset) { return source.blocks[static_cast<size_t> (header + offset)].insts; };
        const YdspValueUseCounts counts (source);
        const int counter = inner.induction;

        const auto startsAtZero = [&] (Insts& insts, int value)
        {
            const auto move = take (insts, value);
            return move.has_value() && move->op == Op::movI && constantIntValue (source, move->a) == 0;
        };

        const auto countsByOne = [&] (Insts& insts, int value)
        {
            if (insts.empty() || insts.back().op != Op::movI || insts.back().result != value)
                return false;

            const int next = insts.back().a;
            insts.pop_back();

            const auto step = take (insts, next);
            return step.has_value() && step->op == Op::addI && step->a == value && constantIntValue (source, step->b) == 1
                && counts.definedOnce (next) && counts.useCount (next) == 1;
        };

        auto entry = instsAt (-1);
        head = instsAt (1);
        body = instsAt (3);
        tail = instsAt (4);

        if (counts.definitions[static_cast<size_t> (sample)] != 2 || counts.definitions[static_cast<size_t> (counter)] != 2
            || ! startsAtZero (entry, sample) || ! countsByOne (tail, sample)
            || ! startsAtZero (head, counter) || ! countsByOne (body, counter)
            || constantIntValue (source, blockAt (2).insts.front().b) != stages)
            return false;

        std::vector<char> inside (source.valueTypes.size(), 0);

        for (int offset = 0; offset < 5; ++offset)
            for (const auto& inst : instsAt (offset))
                if (inst.result >= 0)
                    inside[static_cast<size_t> (inst.result)] = 1;

        bool escapes = false;

        forEachValueUse (source, [&] (int block, int, int, int value)
        {
            escapes |= inside[static_cast<size_t> (value)] && ! isInNest (block);
        });

        for (const auto& inst : body)
            if (inst.result >= 0 && ! counts.definedOnce (inst.result))
                signal = inst.result;

        if (escapes || signal < 0 || counts.definitions[static_cast<size_t> (signal)] != 2 || inside[static_cast<size_t> (blockAt (0).insts.front().b)])
            return false;

        std::vector<char> ready (inside.size(), 0);

        const auto accepts = [&] (const Insts& insts, Op load, Op store, int index)
        {
            const auto isFloat = [&] (int value)
            {
                return source.valueTypes[static_cast<size_t> (value)] == Type::float32Type && source.laneCountOf (value) == 1;
            };

            for (const auto& inst : insts)
            {
                const bool memory = inst.op == load || inst.op == store;

                if (memory ? inst.a != index : ! isPackedFloatOp (inst.op, false, source.packedFmaAvailable, false))
                    return false;

                for (const int operand : { memory ? -1 : inst.a, inst.b, inst.c })
                    if (operand >= 0 && (! isFloat (operand) || (inside[static_cast<size_t> (operand)] ? ! ready[static_cast<size_t> (operand)] : static_cast<size_t> (operand) >= fn.valueTypes.size())))
                        return false;

                if (inst.result < 0)
                    continue;

                if (! isFloat (inst.result) || (inst.result != signal && ! counts.definedOnce (inst.result)))
                    return false;

                ready[static_cast<size_t> (inst.result)] = 1;
            }

            return true;
        };

        if (! accepts (head, Op::loadInput, Op::loadInput, sample) || ! ready[static_cast<size_t> (signal)]
            || ! accepts (tail, Op::loadInput, Op::storeOutput, sample))
            return false;

        std::fill (ready.begin(), ready.end(), 0);
        ready[static_cast<size_t> (signal)] = 1;

        if (! accepts (body, Op::loadStateArrayF, Op::storeStateArrayF, counter))
            return false;

        for (const auto& inst : body)
            if (inst.op == Op::storeStateArrayF && std::find (written.begin(), written.end(), inst.memIndex) == written.end())
                written.push_back (inst.memIndex);

        // Another offset into an array that changes would be the state of another stage.
        for (const auto& inst : body)
            for (const int base : written)
                if (inst.memIndex >= 0 && inst.memIndex != base && std::abs (inst.memIndex - base) < stages)
                    return false;

        const int work = static_cast<int> (body.size());
        const int vectors = (stages + lanes - 1) / lanes;

        return stages * work >= 64 && vectors * work <= 256;
    }

    /** Adds the staggered loops ahead of the nest, which short blocks and overlapping buffers
        still go through. */
    void rewrite (YdspIrFunction& source)
    {
        fn.valueTypes = std::move (source.valueTypes);
        fn.valueLanes = std::move (source.valueLanes);
        fn.valueLanes.resize (fn.valueTypes.size(), 1);

        for (const int offset : { 1, 3, 4 })
            blockAt (offset).insts = std::move (source.blocks[static_cast<size_t> (header + offset)].insts);

        const int limit = blockAt (0).insts.front().b;
        int inOrder = -1;

        {
            auto& entry = blockAt (-1).insts;
            take (entry, sample);

            zero = emitInt (entry, 0);
            one = emitInt (entry, 1);
            leadValue = emitInt (entry, lead);
            inOrder = emitOrderTest (entry, limit);
        }

        fn.blocks.insert (fn.blocks.begin() + header + 5, YdspIrBlock {});
        fn.blocks.insert (fn.blocks.begin() + header, addedBlocks, YdspIrBlock {});

        const auto rebase = [this] (int& block)
        {
            if (block >= header)
                block += addedBlocks + (block > header + 4 ? 1 : 0);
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
            rebase (loop.settledFallback);
        }

        // The nest leaves through a block of its own, for what a later pass stores after it.
        const int nestExit = header + addedBlocks + 5;
        blockAt (addedBlocks).termTarget2 = nestExit;
        fn.loops[outerLoop].exitBlock = nestExit;

        auto& entry = blockAt (-1);
        entry.term = YdspIrTerm::branchIf;
        entry.termCond = inOrder;
        entry.termTarget = header + addedBlocks - 1;
        entry.termTarget2 = header;

        steadySteps = emit (setup(), Op::subI, Type::int32Type, 1, limit, leadValue);
        lastSample = emit (setup(), Op::subI, Type::int32Type, 1, limit, one);
        addUnits (limit);

        const int emptied = emit (setup(), Op::maxI, Type::int32Type, 1, emit (setup(), Op::subI, Type::int32Type, 1, leadValue, limit), zero);

        addLoop (0, Phase::filling, zero, leadValue, { YdspLoopBoundKind::constant, lead });
        addLoop (3, Phase::steady, zero, steadySteps, { YdspLoopBoundKind::blockSizeMinusConst, lead });
        addLoop (6, Phase::emptying, emptied, leadValue, { YdspLoopBoundKind::constant, lead });

        auto& finish = blockAt (9);

        for (const auto& unit : units)
            for (size_t i = 0; i < written.size(); ++i)
                finish.insts.push_back ({ Op::storeStateArrayF, -1, unit.index, unit.states[i], -1, written[i] });

        finish.term = YdspIrTerm::branch;
        finish.termTarget = nestExit + 1;

        blockAt (addedBlocks - 1).insts.push_back ({ Op::movI, sample, zero });

        fn.vectorized = true;
        fn.vectorWidth = std::max (fn.vectorWidth, lanes);

        if (static_cast<size_t> (innerLoop) < fn.vectorizationResults.size())
            fn.vectorizationResults[static_cast<size_t> (innerLoop)] = { innerLoop, YdspVectorizationReason::widened, lanes };
    }

private:
    YdspIrBlock& blockAt (int offset) { return fn.blocks[static_cast<size_t> (header + offset)]; }

    Insts& setup() { return blockAt (0).insts; }

    bool isInNest (int block) const noexcept { return block >= header && block < header + 5; }

    /** Removes the instruction that defines a value. */
    static std::optional<YdspIrInst> take (Insts& insts, int value)
    {
        const auto found = std::find_if (insts.begin(), insts.end(), [value] (const YdspIrInst& inst) { return inst.result == value; });

        if (found == insts.end())
            return std::nullopt;

        const auto inst = *found;
        insts.erase (found);
        return inst;
    }

    int newValue (Type type, int laneCount)
    {
        fn.valueTypes.push_back (type);
        fn.valueLanes.push_back (laneCount);
        return static_cast<int> (fn.valueTypes.size()) - 1;
    }

    int emit (Insts& out, Op op, Type type, int laneCount, int a = -1, int b = -1, int c = -1, int memIndex = -1)
    {
        const int result = newValue (type, laneCount);
        out.push_back ({ op, result, a, b, c, memIndex });
        return result;
    }

    int emitVector (Insts& out, Op op, int a, int b = -1, int c = -1, int memIndex = -1)
    {
        return emit (out, op, Type::float32Type, lanes, a, b, c, memIndex);
    }

    int emitInt (Insts& out, int value, Type type = Type::int32Type)
    {
        const int result = newValue (type, 1);
        out.push_back ({ Op::constI, result, -1, -1, -1, -1, 0.0, value });
        return result;
    }

    int emitFloat (Insts& out, int value)
    {
        const int result = newValue (Type::float32Type, 1);
        out.push_back ({ Op::constF, result, -1, -1, -1, -1, static_cast<double> (value) });
        return result;
    }

    /** What the nest never changes, for four stages at once. */
    int splat (int value)
    {
        const auto [known, added] = splats.try_emplace (value, -1);

        if (added)
            known->second = emitVector (setup(), Op::vsplat, value);

        return known->second;
    }

    /** True at run time when the block is too short to be worth it, or when an output is so
        close ahead of an input that it changes samples the cascade reads early. */
    int emitOrderTest (Insts& out, int limit)
    {
        constexpr auto wide = Type::int64Type;
        int inOrder = emit (out, Op::ltI, Type::boolType, 1, limit, emitInt (out, 4 + stages / 2));

        for (const auto& load : head)
        {
            for (const auto& store : tail)
            {
                if (load.op != Op::loadInput || store.op != Op::storeOutput)
                    continue;

                // From 1 to 4 * lead + 3 bytes ahead, as one unsigned compare.
                const int read = emit (out, Op::loadInputAddress, wide, 1, -1, -1, -1, load.memIndex);
                const int write = emit (out, Op::loadOutputAddress, wide, 1, -1, -1, -1, store.memIndex);
                const int distance = emit (out, Op::subI, wide, 1, write, read);
                const int offset = emitInt (out, 1, wide);
                const int beyond = emit (out, Op::subI, wide, 1, distance, offset);
                const int window = emitInt (out, 4 * lead + 3, wide);
                const int close = emit (out, Op::ltUI, Type::boolType, 1, beyond, window);
                inOrder = emit (out, Op::orB, Type::boolType, 1, inOrder, close);
            }
        }

        return inOrder;
    }

    void addUnits (int limit)
    {
        const int silence = splat (emitFloat (setup(), 0));
        const int length = splat (emit (setup(), Op::itof, Type::float32Type, 1, limit));

        for (int stage = 0; stage < stages; stage += lanes)
        {
            auto& unit = units.emplace_back();
            unit.first = std::min (stage, stages - lanes);
            unit.index = emitInt (setup(), unit.first);

            for (int lane = 0; lane < lanes; ++lane)
                unit.starts = emitVector (setup(), Op::vinsertF, unit.starts, emitFloat (setup(), lag * (unit.first + lane)), -1, lane);

            unit.ends = emitVector (setup(), Op::addF, unit.starts, length);

            for (int i = 0; i < lag; ++i)
                unit.outputs.push_back (emitVector (setup(), Op::movF, silence));

            for (const int base : written)
                unit.states.push_back (emitVector (setup(), Op::loadStateArrayF, unit.index, -1, -1, base));
        }
    }

    /** Fills the preheader, header and body at an offset, all but the last of them empty so far. */
    void addLoop (int offset, Phase phase, int first, int limit, YdspLoopBound bound)
    {
        const int counter = newValue (Type::int32Type, 1);

        auto& step = blockAt (offset + 2);
        emitStep (step.insts, counter, phase);

        const int next = emit (step.insts, Op::addI, Type::int32Type, 1, counter, one);
        step.insts.back().overflowFreeIntegerArithmetic = true;
        step.insts.push_back ({ Op::movI, counter, next });
        step.term = YdspIrTerm::branch;
        step.termTarget = header + offset + 1;

        auto& test = blockAt (offset + 1);
        test.termCond = emit (test.insts, Op::ltI, Type::boolType, 1, counter, limit);
        test.term = YdspIrTerm::branchIf;
        test.termTarget = header + offset + 2;
        test.termTarget2 = header + offset + 3;

        blockAt (offset).insts.push_back ({ Op::movI, counter, first });

        fn.loops.push_back ({ static_cast<int> (fn.loops.size()), header + offset + 1, header + offset + 3, counter, bound });
    }

    /** Runs every stage once, the last ones first: they read what the ones before them left. */
    void emitStep (Insts& out, int counter, Phase phase)
    {
        Values values;
        int arriving = -1, now = -1;

        if (phase != Phase::emptying)
        {
            const bool filling = phase == Phase::filling;
            cloneScalars (out, head, emit (out, filling ? Op::minI : Op::addI, Type::int32Type, 1, counter, filling ? lastSample : leadValue), values);
            arriving = emitVector (out, Op::vsplat, values.at (signal));
        }

        if (phase != Phase::steady)
            now = emitVector (out, Op::vsplat, emit (out, Op::itof, Type::float32Type, 1, counter));

        for (size_t u = units.size(); u-- > 0;)
        {
            auto& unit = units[u];
            int before = arriving >= 0 ? arriving : unit.outputs.back();

            if (u > 0)
            {
                const auto& previous = units[u - 1];
                before = previous.outputs.back();

                if (const int lane = unit.first - previous.first - 1; lane < lanes - 1)
                    before = emitVector (out, Op::vsplat, emit (out, Op::vextractF, Type::float32Type, 1, before, -1, -1, lane));
            }

            auto states = unit.states;
            const int output = cloneStages (out, unit, emitVector (out, Op::vslideF, before, unit.outputs.back()), states);

            if (phase != Phase::steady)
            {
                int valid = emit (out, phase == Phase::filling ? Op::leF : Op::gtF, Type::boolType, lanes, unit.starts, now);

                if (phase == Phase::filling)
                    valid = emit (out, Op::andB, Type::boolType, lanes, valid, emit (out, Op::gtF, Type::boolType, lanes, unit.ends, now));

                for (size_t i = 0; i < states.size(); ++i)
                    states[i] = emitVector (out, Op::selectB, valid, states[i], unit.states[i]);
            }

            std::vector<std::pair<int, int>> moves;

            for (size_t i = unit.outputs.size(); --i > 0;)
                moves.emplace_back (unit.outputs[i], unit.outputs[i - 1]);

            moves.emplace_back (unit.outputs.front(), output);

            for (size_t i = 0; i < states.size(); ++i)
                moves.emplace_back (unit.states[i], states[i]);

            moveAll (out, std::move (moves));
        }

        if (phase == Phase::filling)
            return;

        const int index = phase == Phase::steady ? counter : emit (out, Op::addI, Type::int32Type, 1, steadySteps, counter);

        values.clear();
        cloneScalars (out, head, index, values);
        values[signal] = emit (out, Op::vextractF, Type::float32Type, 1, units.back().outputs.front(), -1, -1, lanes - 1);
        cloneScalars (out, tail, index, values);
    }

    /** Copies the code ahead of the cascade or behind it, for the sample at `index`. */
    void cloneScalars (Insts& out, const Insts& insts, int index, Values& values)
    {
        values[sample] = index;

        const auto mapped = [&values] (int value)
        {
            const auto found = values.find (value);
            return found != values.end() ? found->second : value;
        };

        for (auto inst : insts)
        {
            inst.a = mapped (inst.a);
            inst.b = mapped (inst.b);
            inst.c = mapped (inst.c);

            if (inst.result >= 0)
            {
                const int copy = newValue (Type::float32Type, 1);
                values[inst.result] = copy;
                inst.result = copy;
            }

            out.push_back (inst);
        }
    }

    /** Runs four stages on their input signals, updates the values of their states and returns
        their output signals. */
    int cloneStages (Insts& out, const Unit& unit, int input, std::vector<int>& states)
    {
        Values values { { signal, input } };

        const auto mapped = [&] (int value)
        {
            const auto found = values.find (value);
            return value < 0 ? value : (found != values.end() ? found->second : splat (value));
        };

        for (const auto& inst : body)
        {
            const auto slot = static_cast<size_t> (std::find (written.begin(), written.end(), inst.memIndex) - written.begin());

            if (inst.op == Op::storeStateArrayF)
            {
                states[slot] = mapped (inst.b);
            }
            else if (inst.op == Op::movF)
            {
                values[inst.result] = mapped (inst.a);
            }
            else if (slot < written.size())
            {
                values[inst.result] = states[slot];
            }
            else
            {
                auto copy = inst;
                copy.a = inst.op == Op::loadStateArrayF ? unit.index : mapped (inst.a);
                copy.b = mapped (inst.b);
                copy.c = mapped (inst.c);
                copy.result = newValue (Type::float32Type, lanes);
                values[inst.result] = copy.result;
                out.push_back (copy);
            }
        }

        return values.at (signal);
    }

    /** Assigns pairs of target and source as if all at once: a source can be a target as well. */
    void moveAll (Insts& out, std::vector<std::pair<int, int>> moves)
    {
        for (size_t i = 0; i < moves.size(); ++i)
        {
            const auto [target, source] = moves[i];

            if (target == source)
                continue;

            int saved = -1;

            for (size_t j = i + 1; j < moves.size(); ++j)
            {
                if (moves[j].second != target)
                    continue;

                if (saved < 0)
                    saved = emitVector (out, Op::movF, target);

                moves[j].second = saved;
            }

            out.push_back ({ Op::movF, target, source });
        }
    }

    YdspIrFunction& fn;
    const int innerLoop;
    const YdspIrLoop inner;
    const int header;
    const int stages;
    const int lead; // how many samples the last stage is behind the first

    size_t outerLoop = 0;
    int sample = -1; // counters of the loops and the signal they carry
    int signal = -1;
    Insts head, body, tail;
    std::vector<int> written; // the state arrays the stages change

    std::vector<Unit> units;
    Values splats;
    int zero = -1, one = -1, leadValue = -1, steadySteps = -1, lastSample = -1;
};

} // namespace

//==============================================================================

bool YdspOptimizer::staggerCascades (YdspIrFunction& fn)
{
    bool changed = false;

    for (int loop = 0, count = static_cast<int> (fn.loops.size()); loop < count; ++loop)
    {
        CascadeStaggerer cascade (fn, loop);

        if (! cascade.findNest())
            continue;

        // Contracted before there are two of them, both copies of the nest round alike.
        auto source = fn;

        // Without fused operations the new order would add rounding noise.
        if (fastMath && contractionEnabled && targetHasPackedFusedMultiplyAdd)
        {
            cascade.orderSums (source);
            deadCodeElimination (source);
        }

        if (! cascade.takeInstructions (source))
            continue;

        cascade.rewrite (source);
        changed = true;
    }

    return changed;
}

} // namespace yup
