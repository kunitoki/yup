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

void YdspOptimizer::lowerFusedMultiplyAdd (YdspIrFunction& fn)
{
    const auto newValue = [&fn] (YdspValueType type)
    {
        const auto id = static_cast<int> (fn.valueTypes.size());

        fn.valueTypes.push_back (type);

        if (! fn.valueLanes.empty())
            fn.valueLanes.push_back (1);

        return id;
    };

    for (auto& block : fn.blocks)
    {
        if (std::none_of (block.insts.begin(), block.insts.end(), [] (const YdspIrInst& inst)
        {
            return inst.op == YdspIrOp::fmaF || inst.op == YdspIrOp::fmsubF;
        }))
            continue;

        std::vector<YdspIrInst> lowered;
        lowered.reserve (block.insts.size());

        for (const auto& inst : block.insts)
        {
            if (inst.op != YdspIrOp::fmaF && inst.op != YdspIrOp::fmsubF)
            {
                lowered.push_back (inst);
                continue;
            }

            // A widened fma (formed by the contraction pass on a target with
            // packed FMA) cannot be scalarised into lane-1 float64 temporaries:
            // each operand carries `lanes` lanes. Leave it for the codegen,
            // which refuses the opcode if the target truly has no fused form.
            if (fn.laneCountOf (inst.result) > 1)
            {
                lowered.push_back (inst);
                continue;
            }

            using Op = YdspIrOp;
            const auto emit = [&] (Op op, int a, int b = -1, int c = -1)
            {
                const auto id = newValue (op == Op::eqF || op == Op::gtF ? YdspValueType::boolType : YdspValueType::float64Type);
                lowered.push_back ({ op, id, a, b, c });
                return id;
            };
            const auto constant = [&] (double value)
            {
                const auto id = emit (Op::constF, -1);
                lowered.back().fvalue = value;
                return id;
            };

            const auto wideA = emit (Op::extF, inst.a);
            const auto wideB = emit (Op::extF, inst.b);
            const auto wideC = emit (Op::extF, inst.c);
            const auto product = emit (Op::mulF, wideA, wideB);
            const auto sum = inst.op == Op::fmaF ? emit (Op::addF, product, wideC) : emit (Op::subF, wideC, product);
            auto result = sum;

            if (! inst.isContraction)
            {
                // The product is exact. TwoSum recovers the bits the addition lost.
                const auto term = inst.op == Op::fmaF ? product : emit (Op::negF, product);
                const auto cPart = emit (Op::subF, sum, term);
                const auto productPart = emit (Op::subF, sum, cPart);
                const auto productError = emit (Op::subF, term, productPart);
                const auto error = emit (Op::addF, productError, emit (Op::subF, wideC, cPart));

                // Drop at least 26 low bits. Every float32 midpoint survives
                // (at most 25 significant bits), and all other survivors are
                // far enough from a midpoint that a tiny nudge cannot cross it.
                const auto scaled = emit (Op::mulF, sum, constant (0x1p26));
                const auto high = emit (Op::subF, emit (Op::addF, scaled, sum), scaled);
                const auto magnitude = emit (Op::absF, sum);
                const auto step = emit (Op::mulF, magnitude, constant (0x1p-52));
                const auto zero = constant (0.0);
                const auto below = emit (Op::subF, sum, step);
                const auto above = emit (Op::addF, sum, step);
                const auto down = emit (Op::selectB, emit (Op::gtF, zero, error), below, sum);
                const auto adjusted = emit (Op::selectB, emit (Op::gtF, error, zero), above, down);
                result = emit (Op::selectB, emit (Op::eqF, high, sum), adjusted, sum);
            }

            lowered.push_back ({ Op::truncF, inst.result, result });
        }

        block.insts = std::move (lowered);
    }
}
} // namespace yup
