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

/** What algebraicSimplification knows of a function while it rewrites its instructions, an operation at a time. */
class AlgebraicSimplifier
{
public:
    explicit AlgebraicSimplifier (YdspIrFunction& functionToSimplify)
        : fn (functionToSimplify)
        , counts (fn)
        , definitions (fn.valueTypes.size(), nullptr)
        , definitionBlocks (fn.valueTypes.size(), nullptr)
        , boundedInduction (fn.valueTypes.size(), false)
        , nonNegativeInduction (fn.valueTypes.size(), false)
    {
        for (const auto& loop : fn.loops)
            if (loop.induction >= 0 && loop.bound.kind == YdspLoopBoundKind::constant && loop.bound.constant >= 0)
                boundedInduction[static_cast<size_t> (loop.induction)] = true;

        for (auto& block : fn.blocks)
            for (auto& inst : block.insts)
                if (counts.definedOnce (inst.result))
                {
                    definitions[static_cast<size_t> (inst.result)] = &inst;
                    definitionBlocks[static_cast<size_t> (inst.result)] = &block;
                }

        for (const auto& block : fn.blocks)
            for (const auto& inst : block.insts)
                if (inst.op == YdspIrOp::movI && inst.result >= 0
                    && boundedInduction[static_cast<size_t> (inst.result)] && counts.definedOnce (inst.a))
                {
                    const auto* initial = definitions[static_cast<size_t> (inst.a)];
                    if (definitionBlocks[static_cast<size_t> (inst.a)] == &block
                        && initial->op == YdspIrOp::constI && initial->ivalue >= 0)
                        nonNegativeInduction[static_cast<size_t> (inst.result)] = true;
                }
    }

    /** Simplifies every instruction, and returns true when one changed. */
    bool run()
    {
        for (auto& block : fn.blocks)
        {
            const YdspIrInst* sine = nullptr;
            const YdspIrInst* cosine = nullptr;
            for (auto& inst : block.insts)
            {
                if (inst.result < 0)
                    continue;
                if (fn.fastMath && (inst.op == YdspIrOp::sinF || inst.op == YdspIrOp::cosF))
                    simplifyRotation (block, inst, inst.op == YdspIrOp::sinF ? sine : cosine);
                else
                    simplify (block, inst);
            }
        }

        for (auto it = insertedOperands.rbegin(); it != insertedOperands.rend(); ++it)
            it->block->insts.insert (it->block->insts.begin() + static_cast<std::ptrdiff_t> (it->index), it->instructions.begin(), it->instructions.end());

        return changed;
    }

private:
    //==============================================================================
    struct InsertedOperands
    {
        YdspIrBlock* block;
        size_t index;
        std::vector<YdspIrInst> instructions;
    };

    void simplify (YdspIrBlock& block, YdspIrInst& inst)
    {
        switch (inst.op)
        {
            case YdspIrOp::addF:
                simplifyAddF (block, inst);
                break;

            case YdspIrOp::addI:
                simplifyAddI (block, inst);
                break;

            case YdspIrOp::subF:
                simplifySubF (block, inst);
                break;

            case YdspIrOp::subI:
                simplifySubI (block, inst);
                break;

            case YdspIrOp::maxI:
                simplifyMaxI (block, inst);
                break;

            case YdspIrOp::minF:
            case YdspIrOp::maxF:
            {
                // Keep the variable on the right for unordered inputs, and exclude signed-zero ties.
                const auto* inner = definitions[inst.b];
                const auto* outerLimit = definitions[inst.a];
                if (inner == nullptr || inner->op != inst.op || outerLimit == nullptr || outerLimit->op != YdspIrOp::constF)
                    break;
                const auto* innerLimit = definitions[inner->a];
                if (innerLimit == nullptr || innerLimit->op != YdspIrOp::constF)
                    break;
                const bool narrow = fn.valueTypes[inst.result] == YdspValueType::float32Type;
                const auto a = narrow ? static_cast<float> (outerLimit->fvalue) : outerLimit->fvalue;
                const auto b = narrow ? static_cast<float> (innerLimit->fvalue) : innerLimit->fvalue;
                if (inst.op == YdspIrOp::maxF ? a < b : a > b)
                {
                    inst.op = YdspIrOp::movF;
                    inst.a = inst.b;
                    inst.b = -1;
                    changed = true;
                }
                break;
            }

            case YdspIrOp::mulF:
                simplifyMulF (block, inst);
                break;

            case YdspIrOp::mulI:
                simplifyMulI (block, inst);
                break;

            case YdspIrOp::divF:
                simplifyDivF (block, inst);
                break;

            case YdspIrOp::modI:
                simplifyModI (block, inst);
                break;

            case YdspIrOp::divI:
                simplifyDivI (block, inst);
                break;

            case YdspIrOp::andI:
                simplifyAndI (block, inst);
                break;

            case YdspIrOp::orI:
                simplifyOrI (block, inst);
                break;

            case YdspIrOp::xorI:
                simplifyXorI (block, inst);
                break;

            case YdspIrOp::shlI:
            case YdspIrOp::shrI:
                simplifyShiftI (block, inst);
                break;

            case YdspIrOp::andB:
                simplifyAndB (block, inst);
                break;

            case YdspIrOp::orB:
                simplifyOrB (block, inst);
                break;

            case YdspIrOp::powF:
                simplifyPowF (block, inst);
                break;

            case YdspIrOp::truncI:
                simplifyTruncI (block, inst);
                break;

            default:
                break;
        }
    }

    //==============================================================================
    /** Returns the constant a value is, when it is defined once and in this block. */
    YdspIrInst* literalOf (const YdspIrBlock& block, int id) const
    {
        if (! counts.definedOnce (id) || definitionBlocks[static_cast<size_t> (id)] != &block)
            return nullptr;

        auto* definition = definitions[static_cast<size_t> (id)];
        return isConstantOp (definition->op) ? definition : nullptr;
    }

    /** Reads a bool literal, which a variable keeps as an integer. */
    static bool isTrue (const YdspIrInst& literal) noexcept
    {
        return literal.op == YdspIrOp::constI ? literal.ivalue != 0 : literal.bvalue;
    }

    void simplifyRotation (const YdspIrBlock& block, YdspIrInst& inst, const YdspIrInst*& previous)
    {
        const auto* prior = previous;
        previous = &inst;
        if (prior == nullptr || ! counts.definedOnce (prior->result)
            || fn.valueTypes[inst.result] != YdspValueType::float32Type || fn.laneCountOf (inst.result) != 1
            || fn.valueTypes[prior->result] != fn.valueTypes[inst.result] || fn.laneCountOf (prior->result) != 1
            || prior->keepsSeparateRounding != inst.keepsSeparateRounding)
            return;

        const auto* x = definitions[prior->a];
        const auto* y = definitions[inst.a];
        if (x == nullptr || y == nullptr || x->op != YdspIrOp::mulF || y->op != YdspIrOp::mulF
            || definitionBlocks[prior->a] != &block || definitionBlocks[inst.a] != &block || x >= prior || y >= &inst)
            return;

        const bool left = x->b == y->b;
        const int input = left ? x->b : x->a;
        if (input != (left ? y->b : y->a) || ! counts.definedOnce (input)
            || definitionBlocks[input] != &block || definitions[input] >= std::min (x, y))
            return;

        const auto* a = literalOf (block, left ? x->a : x->b);
        const auto* b = literalOf (block, left ? y->a : y->b);
        if (a == nullptr || b == nullptr || a >= x || b >= y || a->op != YdspIrOp::constF || b->op != YdspIrOp::constF
            || a->fvalue != -b->fvalue || ! std::isnormal (static_cast<float> (a->fvalue)))
            return;

        // Opposite rotations share cosine and have opposite sines.
        inst.op = inst.op == YdspIrOp::sinF ? YdspIrOp::negF : YdspIrOp::movF;
        inst.a = prior->result;
        previous = prior;
        changed = true;
    }

    static bool isPowerOfTwo (int64_t value) noexcept
    {
        return value > 0 && (value & (value - 1)) == 0;
    }

    /** Proves a value is non-negative by looking at its (single) definition: a non-negative
        constant, a copy of a known non-negative value, or the result of AND with a
        non-negative constant mask (which clears the sign bit). */
    bool knownNonNegative (const YdspIrBlock& block, int id) const
    {
        if (id >= 0 && nonNegativeInduction[static_cast<size_t> (id)])
            return true;

        for (int depth = 0; depth < 4 && id >= 0; ++depth)
        {
            if (! counts.definedOnce (id) || definitionBlocks[static_cast<size_t> (id)] != &block)
                return false;

            const auto* definition = definitions[static_cast<size_t> (id)];

            switch (definition->op)
            {
                case YdspIrOp::constI:
                    return definition->ivalue >= 0;

                case YdspIrOp::movI:
                    id = definition->a;
                    continue;

                case YdspIrOp::andI:
                    if (const auto* mask = literalOf (block, definition->a); mask != nullptr && mask->ivalue >= 0)
                        return true;

                    if (const auto* mask = literalOf (block, definition->b); mask != nullptr && mask->ivalue >= 0)
                        return true;

                    return false;

                default:
                    return false;
            }
        }

        return false;
    }

    /** Whether a value is a product with a constant zero factor, such as an unused gain of a matrix. */
    bool isZeroProduct (int id, bool isFactor = false, int depth = 0) const
    {
        if (depth == 4 || ! counts.definedOnce (id))
            return false;

        const auto& value = *definitions[static_cast<size_t> (id)];
        if (value.op == YdspIrOp::constF)
            return isFactor && value.fvalue == 0.0;

        if (value.op == YdspIrOp::movF)
            return isZeroProduct (value.a, isFactor, depth + 1);

        return value.op == YdspIrOp::mulF
            && (isZeroProduct (value.a, true, depth + 1) || isZeroProduct (value.b, true, depth + 1));
    }

    //==============================================================================
    void simplifyAddF (YdspIrBlock& block, YdspIrInst& inst)
    {
        // Dropped in strict mode too: only a NaN, an infinity or the sign of a zero can tell.
        if (isZeroProduct (inst.a))
            std::swap (inst.a, inst.b);

        if (isZeroProduct (inst.b))
        {
            changed = true;
            inst.op = YdspIrOp::movF;
            inst.b = -1;
            return;
        }

        // x + 0.0 -> x is not exact in strict mode: x = -0.0 gives
        // +0.0, so it is fast-math only (subtraction needs a positive zero).
        if (fn.fastMath)
        {
            if (const auto* lit = literalOf (block, inst.b); lit != nullptr && lit->fvalue == 0.0)
            {
                changed = true;
                inst.op = YdspIrOp::movF;
                inst.b = -1;
                return;
            }

            if (const auto* lit = literalOf (block, inst.a); lit != nullptr && lit->fvalue == 0.0)
            {
                changed = true;
                inst.op = YdspIrOp::movF;
                inst.a = inst.b;
                inst.b = -1;
                return;
            }


        }
    }

    void simplifyAddI (YdspIrBlock& block, YdspIrInst& inst)
    {
        if (const auto* lit = literalOf (block, inst.b); lit != nullptr && lit->ivalue == 0)
        {
            changed = true;
            inst.op = YdspIrOp::movI;
            inst.b = -1;
            return;
        }

        if (const auto* lit = literalOf (block, inst.a); lit != nullptr && lit->ivalue == 0)
        {
            changed = true;
            inst.op = YdspIrOp::movI;
            inst.a = inst.b;
            inst.b = -1;
            return;
        }
    }

    void simplifySubF (YdspIrBlock& block, YdspIrInst& inst)
    {
        const auto* lit = literalOf (block, inst.b);
        if (isZeroProduct (inst.b) || (lit != nullptr && lit->fvalue == 0.0 && (fn.fastMath || ! std::signbit (lit->fvalue))))
        {
            changed = true;
            inst.op = YdspIrOp::movF;
            inst.b = -1;
            return;
        }

        if (isZeroProduct (inst.a))
        {
            changed = true;
            inst.op = YdspIrOp::negF;
            inst.a = inst.b;
            inst.b = -1;
        }
    }

    void simplifySubI (YdspIrBlock& block, YdspIrInst& inst)
    {
        if (const auto* lit = literalOf (block, inst.b); lit != nullptr && lit->ivalue == 0)
        {
            changed = true;
            inst.op = YdspIrOp::movI;
            inst.b = -1;
            return;
        }
    }

    void simplifyTruncI (YdspIrBlock& block, YdspIrInst& inst)
    {
        // The low 32 bits of a wrapping sum or product depend only on those of
        // its operands: a noise generator that multiplies in int64 stays in int32.
        std::vector<YdspIrInst> narrow;
        if (fn.laneCountOf (inst.result) != 1 || narrowed (block, inst.a, inst, narrow) < 0
            || narrow.empty() || narrow.back().op == YdspIrOp::constI)
            return;

        const int result = inst.result;
        inst = narrow.back();
        inst.result = result;
        narrow.pop_back();
        fn.valueTypes.resize (fn.valueTypes.size() + narrow.size(), YdspValueType::int32Type);
        if (! fn.valueLanes.empty())
            fn.valueLanes.resize (fn.valueTypes.size(), 1);
        insertedOperands.push_back ({ &block, static_cast<size_t> (&inst - block.insts.data()), std::move (narrow) });
        changed = true;
    }

    /** Appends int32 instructions computing the low half of an int64 value ahead of `reader`, and returns their result or -1. */
    int narrowed (const YdspIrBlock& block, int value, const YdspIrInst& reader, std::vector<YdspIrInst>& narrow) const
    {
        if (! counts.definedOnce (value) || definitionBlocks[static_cast<size_t> (value)] != &block
            || definitions[static_cast<size_t> (value)] >= &reader)
            return -1;

        const auto& definition = *definitions[static_cast<size_t> (value)];
        auto inst = definition;

        if (definition.op == YdspIrOp::extI)
        {
            const bool stillHeld = fn.valueTypes[static_cast<size_t> (definition.a)] == YdspValueType::int32Type
                                && std::none_of (&definition, &reader, [&definition] (const YdspIrInst& between)
            {
                return between.result == definition.a;
            });
            return stillHeld ? definition.a : -1;
        }

        if (definition.op == YdspIrOp::constI)
        {
            inst.ivalue = static_cast<int32_t> (definition.ivalue);
        }
        else
        {
            if ((definition.op != YdspIrOp::addI && definition.op != YdspIrOp::subI && definition.op != YdspIrOp::mulI)
                || definition.saturatingIntegerArithmetic || counts.useCount (value) != 1)
                return -1;

            inst.a = narrowed (block, definition.a, reader, narrow);
            inst.b = inst.a < 0 ? -1 : narrowed (block, definition.b, reader, narrow);
            if (inst.b < 0)
                return -1;

            inst.overflowFreeIntegerArithmetic = false;
        }

        inst.result = static_cast<int> (fn.valueTypes.size() + narrow.size());
        narrow.push_back (inst);
        return inst.result;
    }

    void simplifyMaxI (YdspIrBlock& block, YdspIrInst& inst)
    {
        if (! counts.definedOnce (inst.b) || counts.useCount (inst.b) != 1 || definitionBlocks[inst.b] != &block)
            return;
        auto& sub = *definitions[inst.b];
        if (sub.op != YdspIrOp::subI || ! sub.saturatingIntegerArithmetic || sub.overflowFreeIntegerArithmetic
            || ! counts.definedOnce (sub.b) || definitions[sub.b]->op != YdspIrOp::constI || definitions[sub.b]->ivalue != 1
            || &sub + 1 != &inst || sub.a == sub.result || fn.laneCountOf (inst.result) != 1
            || fn.valueTypes[sub.a] != fn.valueTypes[inst.a] || fn.valueTypes[sub.a] != fn.valueTypes[sub.result])
            return;

        // max(floor, saturate(x - 1)) only needs the decrement when x > floor.
        // Even at INT_MIN the wrapped value is never selected.
        sub.saturatingIntegerArithmetic = false;
        const int condition = static_cast<int> (fn.valueTypes.size());
        fn.valueTypes.push_back (YdspValueType::boolType);
        if (! fn.valueLanes.empty())
            fn.valueLanes.push_back (1);
        insertedOperands.push_back ({ &block, static_cast<size_t> (&inst - block.insts.data()),
                                      { { YdspIrOp::gtI, condition, sub.a, inst.a } } });
        inst = { YdspIrOp::selectB, inst.result, condition, sub.result, inst.a };
        changed = true;
    }

    void simplifyMulF (YdspIrBlock& block, YdspIrInst& inst)
    {
        const int result = inst.result;

        if (fn.fastMath)
        {
            for (const bool swap : { false, true })
            {
                const int product = swap ? inst.b : inst.a;
                const auto* outerConstant = literalOf (block, swap ? inst.a : inst.b);
                if (outerConstant == nullptr || outerConstant->op != YdspIrOp::constF
                    || ! counts.definedOnce (product) || counts.useCount (product) != 1
                    || definitionBlocks[static_cast<size_t> (product)] != &block)
                    continue;
                const auto* inner = definitions[static_cast<size_t> (product)];
                if (inner->op != YdspIrOp::mulF || inner >= &inst)
                    continue;
                const auto* innerConstant = literalOf (block, inner->b);
                int input = inner->a;
                if (innerConstant == nullptr || innerConstant->op != YdspIrOp::constF)
                {
                    innerConstant = literalOf (block, inner->a);
                    input = inner->b;
                }
                if (innerConstant == nullptr || innerConstant->op != YdspIrOp::constF)
                    continue;
                const auto type = fn.valueTypes[static_cast<size_t> (result)];
                if (fn.valueTypes[static_cast<size_t> (product)] != type
                    || fn.valueTypes[static_cast<size_t> (input)] != type
                    || fn.valueTypes[static_cast<size_t> (innerConstant->result)] != type
                    || fn.valueTypes[static_cast<size_t> (outerConstant->result)] != type)
                    continue;
                bool stable = true;
                for (auto* between = inner + 1; between < &inst; ++between)
                    if (between->result == input)
                        stable = false;
                if (! stable)
                    continue;
                const bool single = type == YdspValueType::float32Type;
                const double a = single ? static_cast<float> (innerConstant->fvalue) : innerConstant->fvalue;
                const double b = single ? static_cast<float> (outerConstant->fvalue) : outerConstant->fvalue;
                const double combined = single ? static_cast<double> (static_cast<float> (a * b)) : a * b;
                if (! std::isnormal (a) || ! std::isnormal (b)
                    || ! std::isnormal (combined)
                    || (single && (! std::isnormal (static_cast<float> (a)) || ! std::isnormal (static_cast<float> (b))
                                   || ! std::isnormal (static_cast<float> (combined)))))
                    continue;
                const int constant = static_cast<int> (fn.valueTypes.size());
                fn.valueLanes.resize (fn.valueTypes.size(), 1);
                fn.valueTypes.push_back (type);
                fn.valueLanes.push_back (fn.laneCountOf (result));
                insertedOperands.push_back ({ &block, static_cast<size_t> (&inst - block.insts.data()),
                                              { { YdspIrOp::constF, constant, -1, -1, -1, -1, combined } } });
                inst.a = input;
                inst.b = constant;
                changed = true;
                break;
            }
        }

        if (const auto* lit = literalOf (block, inst.b); lit != nullptr && lit->fvalue == 1.0)
        {
            changed = true;
            inst.op = YdspIrOp::movF;
            inst.b = -1;
            return;
        }

        if (const auto* lit = literalOf (block, inst.a); lit != nullptr && lit->fvalue == 1.0)
        {
            changed = true;
            inst.op = YdspIrOp::movF;
            inst.a = inst.b;
            inst.b = -1;
            return;
        }

        // x * 0.0 -> 0.0 is not exact: NaN * 0.0 and inf * 0.0 are
        // NaN, and -0.0 * 0.0 is -0.0, so it is fast-math only.
        if (fn.fastMath)
        {
            if (const auto* lit = literalOf (block, inst.b); lit != nullptr && lit->fvalue == 0.0)
            {
                changed = true;
                inst.op = YdspIrOp::constF;
                inst.a = inst.b = -1;
                inst.fvalue = 0.0;
                return;
            }

            if (const auto* lit = literalOf (block, inst.a); lit != nullptr && lit->fvalue == 0.0)
            {
                changed = true;
                inst.op = YdspIrOp::constF;
                inst.a = inst.b = -1;
                inst.fvalue = 0.0;
                return;
            }
        }
    }

    void simplifyMulI (YdspIrBlock& block, YdspIrInst& inst)
    {
        if (const auto* gate = definitions[inst.b]; gate != nullptr && gate->op == YdspIrOp::selectB
            && definitionBlocks[inst.b] == &block && gate < &inst && counts.definedOnce (gate->a) && counts.useCount (inst.b) == 1
            && (definitionBlocks[gate->a] != &block || definitions[gate->a] < gate)
            && fn.valueTypes[inst.a] == fn.valueTypes[inst.result] && fn.laneCountOf (inst.result) == 1)
        {
            const auto* on = definitions[gate->b];
            const auto* off = definitions[gate->c];
            if (on != nullptr && off != nullptr && on->op == YdspIrOp::constI && on->ivalue == 1
                && off->op == YdspIrOp::constI && off->ivalue == 0 && fn.valueTypes[gate->c] == fn.valueTypes[inst.result])
            {
                inst = { YdspIrOp::selectB, inst.result, gate->a, inst.a, gate->c };
                changed = true;
                return;
            }
        }

        if (const auto* lit = literalOf (block, inst.b); lit != nullptr && lit->ivalue == 1)
        {
            changed = true;
            inst.op = YdspIrOp::movI;
            inst.b = -1;
            return;
        }

        if (const auto* lit = literalOf (block, inst.a); lit != nullptr && lit->ivalue == 1)
        {
            changed = true;
            inst.op = YdspIrOp::movI;
            inst.a = inst.b;
            inst.b = -1;
            return;
        }

        if (const auto* lit = literalOf (block, inst.b); lit != nullptr && lit->ivalue == 0)
        {
            changed = true;
            inst.op = YdspIrOp::constI;
            inst.a = inst.b = -1;
            inst.ivalue = 0;
            return;
        }
    }

    void simplifyDivF (YdspIrBlock& block, YdspIrInst& inst)
    {
        const int result = inst.result;

        if (const auto* lit = literalOf (block, inst.b); lit != nullptr && lit->fvalue == 1.0)
        {
            changed = true;
            inst.op = YdspIrOp::movF;
            inst.b = -1;
            return;
        }

        // Keep the original constant intact: other divisions and
        // non-division uses may share it. CSE shares the reciprocals.
        if (fn.fastMath)
        {
            if (const auto* lit = literalOf (block, inst.b); lit != nullptr && lit->op == YdspIrOp::constF)
            {
                const auto type = fn.valueTypes[static_cast<size_t> (result)];
                const bool narrow = type == YdspValueType::float32Type;
                const double denominator = narrow ? static_cast<double> (static_cast<float> (lit->fvalue)) : lit->fvalue;
                if (! std::isfinite (denominator) || denominator == 0.0)
                    return;
                const double reciprocal = narrow ? static_cast<double> (1.0f / static_cast<float> (denominator)) : 1.0 / denominator;
                if (narrow ? std::isnormal (static_cast<float> (reciprocal)) : std::isnormal (reciprocal))
                {
                    const int value = static_cast<int> (fn.valueTypes.size());
                    fn.valueTypes.push_back (type);
                    fn.valueLanes.resize (fn.valueTypes.size(), 1);
                    fn.valueLanes[static_cast<size_t> (value)] = fn.laneCountOf (result);
                    insertedOperands.push_back ({ &block, static_cast<size_t> (&inst - block.insts.data()),
                                                  { { YdspIrOp::constF, value, -1, -1, -1, -1, reciprocal } } });
                    inst.op = YdspIrOp::mulF;
                    inst.b = value;
                    changed = true;
                }
            }
        }
    }

    void simplifyModI (YdspIrBlock& block, YdspIrInst& inst)
    {
        if (const auto* lit = literalOf (block, inst.b); lit != nullptr && lit->ivalue == 1)
        {
            changed = true;
            inst.op = YdspIrOp::constI;
            inst.a = inst.b = -1;
            inst.ivalue = 0;
            return;
        }

        // x % 2^k -> x & (2^k - 1) is only equivalent to the C
        // remainder when x is non-negative, so it is gated on a
        // proof of that rather than on fastMath: a masked value
        // (x & m) or a non-negative constant is safe.
        if (const auto* lit = literalOf (block, inst.b); lit != nullptr
            && isPowerOfTwo (lit->ivalue) && knownNonNegative (block, inst.a))
        {
            if (counts.useCount (inst.b) == 1)
            {
                if (auto* mut = literalOf (block, inst.b); mut != nullptr)
                {
                    mut->ivalue -= 1;
                    changed = true;
                    inst.op = YdspIrOp::andI;
                    return;
                }
            }
        }
    }

    void simplifyDivI (YdspIrBlock& block, YdspIrInst& inst)
    {
        if (const auto* lit = literalOf (block, inst.b); lit != nullptr && lit->ivalue == 1)
        {
            changed = true;
            inst.op = YdspIrOp::movI;
            inst.b = -1;
            return;
        }
    }

    void simplifyAndI (YdspIrBlock& block, YdspIrInst& inst)
    {
        if (const auto* lit = literalOf (block, inst.b); lit != nullptr && lit->ivalue == 0)
        {
            changed = true;
            inst.op = YdspIrOp::constI;
            inst.a = inst.b = -1;
            inst.ivalue = 0;
            return;
        }

        if (const auto* lit = literalOf (block, inst.a); lit != nullptr && lit->ivalue == 0)
        {
            changed = true;
            inst.op = YdspIrOp::constI;
            inst.a = inst.b = -1;
            inst.ivalue = 0;
            return;
        }

        if (const auto* lit = literalOf (block, inst.b); lit != nullptr && lit->ivalue == -1)
        {
            changed = true;
            inst.op = YdspIrOp::movI;
            inst.b = -1;
            return;
        }

        if (const auto* lit = literalOf (block, inst.a); lit != nullptr && lit->ivalue == -1)
        {
            changed = true;
            inst.op = YdspIrOp::movI;
            inst.a = inst.b;
            inst.b = -1;
            return;
        }
    }

    void simplifyOrI (YdspIrBlock& block, YdspIrInst& inst)
    {
        if (const auto* lit = literalOf (block, inst.b); lit != nullptr && lit->ivalue == 0)
        {
            changed = true;
            inst.op = YdspIrOp::movI;
            inst.b = -1;
            return;
        }

        if (const auto* lit = literalOf (block, inst.a); lit != nullptr && lit->ivalue == 0)
        {
            changed = true;
            inst.op = YdspIrOp::movI;
            inst.a = inst.b;
            inst.b = -1;
            return;
        }

        if (const auto* lit = literalOf (block, inst.b); lit != nullptr && lit->ivalue == -1)
        {
            changed = true;
            inst.op = YdspIrOp::constI;
            inst.a = inst.b = -1;
            inst.ivalue = -1;
            return;
        }

        if (const auto* lit = literalOf (block, inst.a); lit != nullptr && lit->ivalue == -1)
        {
            changed = true;
            inst.op = YdspIrOp::constI;
            inst.a = inst.b = -1;
            inst.ivalue = -1;
            return;
        }
    }

    void simplifyXorI (YdspIrBlock& block, YdspIrInst& inst)
    {
        if (const auto* lit = literalOf (block, inst.b); lit != nullptr && lit->ivalue == 0)
        {
            changed = true;
            inst.op = YdspIrOp::movI;
            inst.b = -1;
            return;
        }

        if (const auto* lit = literalOf (block, inst.a); lit != nullptr && lit->ivalue == 0)
        {
            changed = true;
            inst.op = YdspIrOp::movI;
            inst.a = inst.b;
            inst.b = -1;
            return;
        }
    }

    void simplifyShiftI (YdspIrBlock& block, YdspIrInst& inst)
    {
        if (const auto* lit = literalOf (block, inst.b); lit != nullptr && lit->ivalue == 0)
        {
            changed = true;
            inst.op = YdspIrOp::movI;
            inst.b = -1;
            return;
        }
    }

    void simplifyAndB (YdspIrBlock& block, YdspIrInst& inst)
    {
        if (const auto* lit = literalOf (block, inst.b); lit != nullptr && isTrue (*lit))
        {
            changed = true;
            inst.op = YdspIrOp::movB;
            inst.b = -1;
            return;
        }

        if (const auto* lit = literalOf (block, inst.a); lit != nullptr && isTrue (*lit))
        {
            changed = true;
            inst.op = YdspIrOp::movB;
            inst.a = inst.b;
            inst.b = -1;
            return;
        }

        if (const auto* lit = literalOf (block, inst.b); lit != nullptr && ! isTrue (*lit))
        {
            changed = true;
            inst.op = YdspIrOp::constB;
            inst.a = inst.b = -1;
            inst.bvalue = false;
            return;
        }
    }

    void simplifyOrB (YdspIrBlock& block, YdspIrInst& inst)
    {
        if (const auto* lit = literalOf (block, inst.b); lit != nullptr && ! isTrue (*lit))
        {
            changed = true;
            inst.op = YdspIrOp::movB;
            inst.b = -1;
            return;
        }

        if (const auto* lit = literalOf (block, inst.a); lit != nullptr && ! isTrue (*lit))
        {
            changed = true;
            inst.op = YdspIrOp::movB;
            inst.a = inst.b;
            inst.b = -1;
            return;
        }

        if (const auto* lit = literalOf (block, inst.b); lit != nullptr && isTrue (*lit))
        {
            changed = true;
            inst.op = YdspIrOp::constB;
            inst.a = inst.b = -1;
            inst.bvalue = true;
            return;
        }
    }

    void simplifyPowF (YdspIrBlock& block, YdspIrInst& inst)
    {
        const int result = inst.result;

        // Strength-reducing small constant exponents and constant
        // bases changes rounding relative to libm pow, so strict
        // mode keeps the intrinsic.
        if (fn.fastMath)
        {
            const auto type = fn.valueTypes[static_cast<size_t> (result)];
            const int lanes = fn.laneCountOf (result);
            const auto instIndex = static_cast<size_t> (&inst - block.insts.data());

            auto floatLiteralValue = [&] (int id) -> std::optional<double>
            {
                if (const auto* lit = literalOf (block, id); lit != nullptr && lit->op == YdspIrOp::constF)
                    return lit->fvalue;

                if (counts.definedOnce (id) && definitionBlocks[static_cast<size_t> (id)] == &block)
                {
                    const auto* def = definitions[static_cast<size_t> (id)];

                    if (def->op == YdspIrOp::vsplat)
                        if (const auto* lit = literalOf (block, def->a); lit != nullptr && lit->op == YdspIrOp::constF)
                            return lit->fvalue;
                }

                return std::nullopt;
            };

            const auto newTemp = [&] (int valueLanes)
            {
                const int id = static_cast<int> (fn.valueTypes.size());
                fn.valueTypes.push_back (type);

                if (! fn.valueLanes.empty() || valueLanes > 1)
                {
                    fn.valueLanes.resize (static_cast<size_t> (id), 1);
                    fn.valueLanes.push_back (valueLanes);
                }

                return id;
            };

            const auto emitFloatConst = [&] (double val, std::vector<YdspIrInst>& ops)
            {
                const int scalarId = newTemp (1);
                ops.push_back ({ YdspIrOp::constF, scalarId, -1, -1, -1, -1, val });

                if (lanes <= 1)
                    return scalarId;

                const int vecId = newTemp (lanes);
                ops.push_back ({ YdspIrOp::vsplat, vecId, scalarId });
                return vecId;
            };

            if (const auto rawExp = floatLiteralValue (inst.b); rawExp.has_value())
            {
                const double exp = type == YdspValueType::float32Type
                                     ? static_cast<double> (static_cast<float> (*rawExp))
                                     : *rawExp;

                std::vector<YdspIrInst> ops;
                int base = inst.a;

                if (lanes > 1 && fn.laneCountOf (base) == 1 && exp != 0.0 && exp != 1.0)
                {
                    const int splatted = newTemp (lanes);
                    ops.push_back ({ YdspIrOp::vsplat, splatted, base });
                    base = splatted;
                }

                if (exp == 0.0)
                {
                    if (lanes <= 1)
                    {
                        inst.op = YdspIrOp::constF;
                        inst.a = inst.b = inst.c = -1;
                        inst.fvalue = 1.0;
                    }
                    else
                    {
                        const int scalarOne = newTemp (1);
                        insertedOperands.push_back ({ &block, instIndex, { { YdspIrOp::constF, scalarOne, -1, -1, -1, -1, 1.0 } } });
                        inst.op = YdspIrOp::vsplat;
                        inst.a = scalarOne;
                        inst.b = inst.c = -1;
                    }

                    changed = true;
                    return;
                }

                if (exp == 1.0)
                {
                    inst.op = (lanes > 1 && fn.laneCountOf (inst.a) == 1) ? YdspIrOp::vsplat : YdspIrOp::movF;
                    inst.b = inst.c = -1;
                    changed = true;
                    return;
                }

                if (exp >= 2.0 && exp <= 10.0 && exp == std::trunc (exp))
                {
                    // Split the power into two balanced factors, sharing their squares.
                    const auto multiply = [&] (int a, int b)
                    {
                        const int id = newTemp (lanes);
                        ops.push_back ({ YdspIrOp::mulF, id, a, b });
                        return id;
                    };

                    const int power = static_cast<int> (exp);
                    const int x2 = power >= 3 ? multiply (base, base) : -1;
                    const int x3 = power >= 5 && power != 8 ? multiply (x2, base) : -1;
                    const int x4 = power == 7 || power == 8 ? multiply (x2, x2) : -1;
                    const int x5 = power == 10 ? multiply (x3, x2) : -1;
                    const int factors[] { base, x2, x3, x4, x5 };
                    inst.a = power == 9 ? multiply (x3, x3) : factors[(power - 1) / 2];
                    inst.b = power == 9 ? x3 : factors[power / 2 - 1];

                    if (! ops.empty())
                        insertedOperands.push_back ({ &block, instIndex, std::move (ops) });

                    inst.op = YdspIrOp::mulF;
                    inst.c = -1;
                    changed = true;
                    return;
                }

                if (exp == -1.0)
                {
                    const int one = emitFloatConst (1.0, ops);
                    insertedOperands.push_back ({ &block, instIndex, std::move (ops) });
                    inst.op = YdspIrOp::divF;
                    inst.a = one;
                    inst.b = base;
                    inst.c = -1;
                    changed = true;
                    return;
                }

                if (exp == -2.0)
                {
                    const int x2 = newTemp (lanes);
                    ops.push_back ({ YdspIrOp::mulF, x2, base, base });
                    const int one = emitFloatConst (1.0, ops);
                    insertedOperands.push_back ({ &block, instIndex, std::move (ops) });
                    inst.op = YdspIrOp::divF;
                    inst.a = one;
                    inst.b = x2;
                    inst.c = -1;
                    changed = true;
                    return;
                }

                if (exp == -4.0)
                {
                    const int x2 = newTemp (lanes);
                    const int x4 = newTemp (lanes);
                    ops.push_back ({ YdspIrOp::mulF, x2, base, base });
                    ops.push_back ({ YdspIrOp::mulF, x4, x2, x2 });
                    const int one = emitFloatConst (1.0, ops);
                    insertedOperands.push_back ({ &block, instIndex, std::move (ops) });
                    inst.op = YdspIrOp::divF;
                    inst.a = one;
                    inst.b = x4;
                    inst.c = -1;
                    changed = true;
                    return;
                }

                if (exp == 0.5)
                {
                    // Unlike sqrt, pow(-inf, 0.5) is +inf and pow(-0, 0.5) is +0.
                    const auto infinity = std::numeric_limits<double>::infinity();
                    const int negativeInfinity = emitFloatConst (-infinity, ops);
                    const int positiveInfinity = emitFloatConst (infinity, ops);
                    const int special = newTemp (lanes);
                    fn.valueTypes[static_cast<size_t> (special)] = YdspValueType::boolType;
                    const int argument = newTemp (lanes);
                    const int root = newTemp (lanes);
                    ops.push_back ({ YdspIrOp::eqF, special, base, negativeInfinity });
                    ops.push_back ({ YdspIrOp::selectB, argument, special, positiveInfinity, base });
                    ops.push_back ({ YdspIrOp::sqrtF, root, argument });
                    insertedOperands.push_back ({ &block, instIndex, std::move (ops) });
                    inst.op = YdspIrOp::absF;
                    inst.a = root;
                    inst.b = inst.c = -1;
                    changed = true;
                    return;
                }
            }

            if (const auto* lit = literalOf (block, inst.a); lit != nullptr && lit->op == YdspIrOp::constF)
            {
                const double base = type == YdspValueType::float32Type ? static_cast<double> (static_cast<float> (lit->fvalue))
                                                                     : lit->fvalue;
                if (base > 0.0 && base != 1.0 && std::isfinite (base))
                {
                    const int logarithm = newTemp (lanes);
                    const int product = newTemp (lanes);
                    insertedOperands.push_back ({ &block, instIndex,
                                                  { { YdspIrOp::constF, logarithm, -1, -1, -1, -1, std::log (base) },
                                                    { YdspIrOp::mulF, product, inst.b, logarithm } } });
                    inst.op = YdspIrOp::expF;
                    inst.a = product;
                    inst.b = inst.c = -1;
                    changed = true;
                }
            }
        }
    }

    //==============================================================================
    YdspIrFunction& fn;
    bool changed = false;
    std::vector<InsertedOperands> insertedOperands;

    const YdspValueUseCounts counts;
    std::vector<YdspIrInst*> definitions;
    std::vector<const YdspIrBlock*> definitionBlocks;
    std::vector<bool> boundedInduction;
    std::vector<bool> nonNegativeInduction;
};

} // namespace

//==============================================================================

bool YdspOptimizer::algebraicSimplification (YdspIrFunction& fn)
{
    return AlgebraicSimplifier (fn).run();
}
} // namespace yup
