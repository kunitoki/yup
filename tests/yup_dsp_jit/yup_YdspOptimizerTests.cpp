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

#include <gtest/gtest.h>

#include <yup_dsp_jit/yup_dsp_jit.h>

#include <algorithm>
#include <limits>
#include <memory>
#include <vector>

using namespace yup;

namespace
{

std::unique_ptr<YdspIrProgram> buildIr (StringRef source, YdspDiagnostics& diagnostics, bool fastMath, bool vectorize = false)
{
    YdspLexer lexer (source, diagnostics);
    auto tokens = lexer.tokenize();

    YdspParser parser (std::move (tokens), diagnostics);
    auto program = parser.parseProgram();
    if (program == nullptr)
        return nullptr;

    YdspSemanticAnalyzer analyzer (diagnostics);
    auto analyzed = analyzer.analyze (std::move (program));
    if (analyzed == nullptr)
        return nullptr;

    YdspOptimizer optimizer (diagnostics);
    optimizer.setFastMath (fastMath);
    optimizer.setVectorizationEnabled (vectorize);

    return optimizer.build (*analyzed);
}

std::unique_ptr<YdspIrProgram> buildIr (StringRef source, YdspDiagnostics& diagnostics)
{
    return buildIr (source, diagnostics, false);
}

std::unique_ptr<YdspIrProgram> buildIrWithLoopTransforms (StringRef source, YdspDiagnostics& diagnostics, bool mirrorTaps = false)
{
    YdspLexer lexer (source, diagnostics);
    auto tokens = lexer.tokenize();

    YdspParser parser (std::move (tokens), diagnostics);
    auto program = parser.parseProgram();
    if (program == nullptr)
        return nullptr;

    YdspSemanticAnalyzer analyzer (diagnostics);
    auto analyzed = analyzer.analyze (std::move (program));
    if (analyzed == nullptr)
        return nullptr;

    // Host-like tier: vectorization at four lanes plus unrolling, which is the
    // configuration under which loop fusion is enabled.
    YdspOptimizer optimizer (diagnostics);
    optimizer.setVectorizationEnabled (true);
    optimizer.setVectorWidth (4);
    optimizer.setUnrollingEnabled (true);
    optimizer.setTapMirroringEnabled (mirrorTaps);

    return optimizer.build (*analyzed);
}

int countInst (const YdspIrFunction& fn, YdspIrOp op)
{
    int count = 0;

    for (const auto& block : fn.blocks)
        for (const auto& inst : block.insts)
            if (inst.op == op)
                ++count;

    return count;
}

bool hasConstF (const YdspIrFunction& fn, double value)
{
    for (const auto& block : fn.blocks)
        for (const auto& inst : block.insts)
            if (inst.op == YdspIrOp::constF && inst.fvalue == value)
                return true;

    return false;
}

bool hasConstI (const YdspIrFunction& fn, int64_t value)
{
    for (const auto& block : fn.blocks)
        for (const auto& inst : block.insts)
            if (inst.op == YdspIrOp::constI && inst.ivalue == value)
                return true;

    return false;
}

} // namespace

//==============================================================================
// IR building (the optimizer's default pipeline)
//==============================================================================

TEST (YdspOptimizerTests, BuildsSampleLoopIR)
{
    YdspDiagnostics diagnostics;

    auto ir = buildIr (R"YDSP(
        processor P { input stream in; output stream out; process { out = in; } }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors());
    ASSERT_NE (nullptr, ir);
    ASSERT_EQ (1u, ir->kernels.size());

    const auto& fn = *ir->kernels[0];
    EXPECT_TRUE (fn.isSampleMode);
    EXPECT_EQ (1, fn.numInputs);
    EXPECT_EQ (1, fn.numOutputs);
    ASSERT_EQ (1u, fn.loops.size());
    EXPECT_EQ (YdspLoopBoundKind::blockSize, fn.loops[0].bound.kind);
    EXPECT_EQ (1, countInst (fn, YdspIrOp::loadInput));
    EXPECT_EQ (1, countInst (fn, YdspIrOp::storeOutput));
}

TEST (YdspOptimizerTests, VerifierRejectsBrokenLoopsValuesAndLanes)
{
    YdspDiagnostics diagnostics;
    auto program = buildIr (R"YDSP(
        processor P { input stream x; output stream y; process { y = x * 0.5; } }
        graph G { node p = P; input p.x; output p.y; }
    )YDSP", diagnostics);
    ASSERT_NE (nullptr, program) << diagnostics.toString();
    auto fn = *program->kernels.front();
    ASSERT_TRUE (YdspOptimizer::verifyIr (fn).wasOk());
    ASSERT_FALSE (fn.loops.empty());
    fn.loops.front().exitBlock = fn.loops.front().headerBlock;
    EXPECT_TRUE (YdspOptimizer::verifyIr (fn).failed());

    fn = *program->kernels.front();
    for (auto& block : fn.blocks)
        for (auto& inst : block.insts)
            if (inst.op == YdspIrOp::mulF)
            {
                fn.valueLanes.resize (fn.valueTypes.size(), 1);
                fn.valueLanes[inst.a] = 4;
                EXPECT_TRUE (YdspOptimizer::verifyIr (fn).failed());
                fn.valueLanes.clear();
                inst.a = fn.loops.front().induction;
                EXPECT_TRUE (YdspOptimizer::verifyIr (fn).failed());
                inst.a = static_cast<int> (fn.valueTypes.size());
                EXPECT_TRUE (YdspOptimizer::verifyIr (fn).failed());
                return;
            }
    FAIL() << "Expected a multiply in the sample loop";
}

TEST (YdspOptimizerTests, ChecksTargetCapabilitiesBeforeLowering)
{
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);
    optimizer.setVectorizationEnabled (true);
    optimizer.setVectorWidth (4);
    YdspIrFunction fn;
    fn.valueTypes.assign (3, YdspValueType::float32Type);
    fn.valueLanes.assign (3, 8);
    fn.blocks.emplace_back().insts.push_back ({ YdspIrOp::mulF, 2, 0, 1 });
    EXPECT_TRUE (optimizer.checkTarget (fn).failed());
    optimizer.setVectorWidth (8);
    EXPECT_TRUE (optimizer.checkTarget (fn).wasOk());
    fn.blocks.front().insts.front().op = YdspIrOp::fmaF;
    fn.blocks.front().insts.front().c = 0;
    optimizer.setTargetHasPackedFusedMultiplyAdd (false);
    EXPECT_TRUE (optimizer.checkTarget (fn).failed());
    optimizer.setTargetHasPackedFusedMultiplyAdd (true);
    EXPECT_TRUE (optimizer.checkTarget (fn).wasOk());
}

TEST (YdspOptimizerTests, BuildsBlockModeLoop)
{
    YdspDiagnostics diagnostics;

    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process block {
                for i in 0..blockSize { out[i] = in[i] * 2; }
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    const auto& fn = *ir->kernels[0];
    EXPECT_FALSE (fn.isSampleMode);
    ASSERT_EQ (1u, fn.loops.size());
    EXPECT_EQ (YdspLoopBoundKind::blockSize, fn.loops[0].bound.kind);
}

//==============================================================================
// Constant folding
//==============================================================================

TEST (YdspOptimizerTests, ConstantFoldsArithmetic)
{
    YdspDiagnostics diagnostics;

    auto ir = buildIr (R"YDSP(
        processor P { input stream in; output stream out; process { out = in + (2.0 + 3.0); } }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    const auto& fn = *ir->kernels[0];

    EXPECT_EQ (1, countInst (fn, YdspIrOp::addF));
    EXPECT_EQ (0, countInst (fn, YdspIrOp::mulF));
    EXPECT_TRUE (hasConstF (fn, 5.0));
}

TEST (YdspOptimizerTests, ConstantFoldsArithmeticInsideSampleLoop)
{
    YdspDiagnostics diagnostics;

    auto ir = buildIr (R"YDSP(
        processor P { input stream in; output stream out; process { out = in + (2.0 * 3.0); } }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    const auto& fn = *ir->kernels[0];

    EXPECT_EQ (0, countInst (fn, YdspIrOp::mulF));
    EXPECT_EQ (1, countInst (fn, YdspIrOp::addF));
    EXPECT_TRUE (hasConstF (fn, 6.0));
}

TEST (YdspOptimizerTests, ConstantFoldingSaturatesInt64MinDividedByMinusOne)
{
    YdspDiagnostics diagnostics;

    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process {
                int64 a = -9223372036854775808;
                int64 b = -1;
                out = in + float (a / b);
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    const auto& fn = *ir->kernels[0];

    EXPECT_EQ (0, countInst (fn, YdspIrOp::divI));
    EXPECT_TRUE (hasConstF (fn, static_cast<float> (std::numeric_limits<int64_t>::max())));
}

TEST (YdspOptimizerTests, ConstantFoldingDoesNotShiftInt64ByAnOutOfRangeAmount)
{
    YdspDiagnostics diagnostics;

    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process {
                int64 a = 1;
                int64 b = 100;
                out = in + float (a << b);
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
}

TEST (YdspOptimizerTests, ConstantFoldingSaturatesSourceInt64Addition)
{
    YdspDiagnostics diagnostics;

    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process {
                int64 half = 0x4000000000000000;
                out = in + float (half + half);
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    const auto& fn = *ir->kernels[0];

    bool foundSaturated = hasConstF (fn, static_cast<double> (std::numeric_limits<int64_t>::max()));

    for (const auto& block : fn.blocks)
        for (const auto& inst : block.insts)
            if (inst.op == YdspIrOp::constI && inst.ivalue == std::numeric_limits<int64_t>::max())
                foundSaturated = true;

    EXPECT_TRUE (foundSaturated)
        << "constI=" << countInst (fn, YdspIrOp::constI)
        << " constF=" << countInst (fn, YdspIrOp::constF)
        << " addI=" << countInst (fn, YdspIrOp::addI)
        << " itof=" << countInst (fn, YdspIrOp::itof);
}

TEST (YdspOptimizerTests, ConstantFoldingKeepsSampleLoopInductionLive)
{
    YdspDiagnostics diagnostics;

    auto ir = buildIr (R"YDSP(
        processor P { input stream in; output stream out; process { out = in; } }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    const auto& fn = *ir->kernels[0];

    // The induction add stays (constant folding must not turn the loop counter
    // into a constant), and its write-back move has folded into the add, which
    // now updates the loop-carried register in place.
    EXPECT_EQ (1, countInst (fn, YdspIrOp::ltI));
    EXPECT_EQ (1, countInst (fn, YdspIrOp::addI));
    EXPECT_EQ (0, countInst (fn, YdspIrOp::movI));
}

TEST (YdspOptimizerTests, ConstantFoldingKeepsBoundedLoopInductionLive)
{
    YdspDiagnostics diagnostics;

    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process block {
                for i in 0..16 { out[i] = in[i]; }
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    const auto& fn = *ir->kernels[0];

    // The loop condition and deduplicated stream bounds guard must remain.
    EXPECT_EQ (1, countInst (fn, YdspIrOp::ltI));
    EXPECT_EQ (1, countInst (fn, YdspIrOp::ltUI));
    EXPECT_TRUE (fn.hasGuardedControlFlow);
    EXPECT_EQ (1, countInst (fn, YdspIrOp::addI));
    // The constant-bound loop keeps its canonical seed and write-back moves
    // (fusion, unrolling and the vectorizer pattern-match on them), so both
    // movIs survive the write-back fold.
    EXPECT_EQ (2, countInst (fn, YdspIrOp::movI));
}

//==============================================================================
// if-conversion
//==============================================================================

TEST (YdspOptimizerTests, IfConversionSpeculatesASampleHoldInputLoad)
{
    YdspDiagnostics diagnostics;

    // The 12:1 sample-hold shape: `if (counter == 0) { held = in; }` reads the
    // input stream inside the branch. The load reads the sample loop's own
    // induction, so it is provably in-bounds and read-only - if-conversion may
    // load it unconditionally and select, turning the periodic branch (which
    // mispredicts every 12th sample) into straight-line code. The counter wrap
    // was already a select; after the change the hold must be one too.
    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float held;
            state int counter;
            process {
                if (counter == 0) { held = in; }
                counter = counter + 1;
                if (counter >= 12) { counter = 0; }
                out = held;
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    ASSERT_EQ (1u, ir->kernels.size());

    const auto& fn = *ir->kernels[0];

    // Only the sample loop header still branches: the hold is a straight-line
    // select, and the increment, wrap test and wrap select are one operation.
    int branchIfCount = 0;

    for (const auto& block : fn.blocks)
        if (block.term == YdspIrTerm::branchIf)
            ++branchIfCount;

    EXPECT_EQ (1, branchIfCount);
    EXPECT_EQ (1, countInst (fn, YdspIrOp::selectB));
    EXPECT_EQ (1, countInst (fn, YdspIrOp::advanceWrapI));
    EXPECT_EQ (0, countInst (fn, YdspIrOp::geI));
}

TEST (YdspOptimizerTests, HoistsALoopInvariantTernaryOutOfTheSampleLoop)
{
    YdspDiagnostics diagnostics;

    // The choice depends on a parameter only, so it is the same on every
    // sample: both arms and the select belong ahead of the loop, not behind a
    // branch (and a call) inside it.
    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float f = 0.5;
            process {
                let c = f > 0.49 * sampleRate ? -1.0 : cos (2.0 * pi * f / sampleRate);
                out = in * sqrt (1.0 - c);
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    const auto& fn = *ir->kernels[0];
    ASSERT_EQ (1u, fn.loops.size());

    const auto header = static_cast<size_t> (fn.loops[0].headerBlock);
    const auto countBefore = [&] (YdspIrOp op)
    {
        int count = 0;

        for (size_t b = 0; b < header; ++b)
            for (const auto& inst : fn.blocks[b].insts)
                count += inst.op == op ? 1 : 0;

        return count;
    };

    int branchIfCount = 0;

    for (const auto& block : fn.blocks)
        if (block.term == YdspIrTerm::branchIf)
            ++branchIfCount;

    EXPECT_EQ (1, branchIfCount);
    EXPECT_EQ (1, countInst (fn, YdspIrOp::cosF));
    EXPECT_EQ (1, countBefore (YdspIrOp::cosF));
    EXPECT_EQ (1, countBefore (YdspIrOp::selectB));
    EXPECT_EQ (1, countBefore (YdspIrOp::sqrtF));
}

TEST (YdspOptimizerTests, RematerializesOnlySingleRegionBroadcasts)
{
    using Op = YdspIrOp;
    YdspIrFunction fn;
    fn.valueTypes.resize (6, YdspValueType::float32Type);
    fn.valueLanes = { 1, 4, 4, 4, 4, 4 };
    fn.blocks.resize (4);
    fn.loops.resize (1);
    fn.loops.front().headerBlock = 1;
    fn.loops.front().exitBlock = 3;
    fn.blocks[0].insts = { { Op::loadParam, 0, 0 }, { Op::vsplat, 1, 0 }, { Op::vsplat, 2, 0 } };
    auto& body = fn.blocks[2];
    body.term = YdspIrTerm::branch;
    body.termTarget = 1;
    body.insts = { { Op::sinF, 3, 1 }, { Op::mulF, 4, 3, 2 }, { Op::addF, 5, 4, 1 } };
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);
    optimizer.rematerializePostCallLeaves (fn);
    ASSERT_EQ (4u, body.insts.size());
    EXPECT_EQ (Op::vsplat, body.insts[1].op);
    EXPECT_EQ (4, fn.laneCountOf (body.insts[1].result));
    EXPECT_EQ (body.insts[1].result, body.insts[2].b);
    EXPECT_EQ (1, body.insts.back().b);
}

TEST (YdspOptimizerTests, RematerializesConstantsBetweenCallsAndAfterTheLastCall)
{
    YdspDiagnostics diagnostics;
    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in; output stream out;
            process { out = pow (10.0, log10 (in) * 0.05) + 0.25; }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP", diagnostics);
    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    ASSERT_EQ (1u, ir->kernels.size());

    bool sawLog = false;
    bool sawPow = false;
    int middleConstants = 0;
    int tailConstants = 0;
    for (const auto& block : ir->kernels[0]->blocks)
        for (const auto& inst : block.insts)
        {
            if (inst.op == YdspIrOp::log10F)
                sawLog = true;
            if (inst.op == YdspIrOp::powF)
                sawPow = true;
            if (inst.op == YdspIrOp::constF && (inst.fvalue == 10.0 || inst.fvalue == 0.05))
            {
                EXPECT_TRUE (sawLog);
                EXPECT_FALSE (sawPow);
                ++middleConstants;
            }
            if (inst.op == YdspIrOp::constF && inst.fvalue == 0.25)
            {
                EXPECT_TRUE (sawPow);
                ++tailConstants;
            }
        }
    EXPECT_EQ (2, middleConstants);
    EXPECT_EQ (1, tailConstants);
}

TEST (YdspOptimizerTests, KeepsConstantsWhoseUsesSpanMultipleCallRegions)
{
    YdspDiagnostics diagnostics;
    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in; output stream out;
            process { out = pow (10.0, log10 (in + 0.25) * 0.25) + 0.25; }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP", diagnostics);
    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    ASSERT_EQ (1u, ir->kernels.size());
    int constants = 0;
    for (size_t b = 0; b < ir->kernels[0]->blocks.size(); ++b)
        for (const auto& inst : ir->kernels[0]->blocks[b].insts)
            if (inst.op == YdspIrOp::constF && inst.fvalue == 0.25)
            {
                EXPECT_EQ (0u, b);
                ++constants;
            }
    EXPECT_EQ (1, constants);
}

TEST (YdspOptimizerTests, RematerializesDryCoefficientAfterCall)
{
    YdspDiagnostics diagnostics;
    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in; output stream out;
            input parameter float wet = 0.25;
            process { let shaped = sin (in); out = (1.0 - wet) * in + wet * shaped; }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP", diagnostics);
    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    bool sawCall = false;
    int differences = 0;
    for (const auto& block : ir->kernels[0]->blocks)
        for (const auto& inst : block.insts)
        {
            sawCall |= inst.op == YdspIrOp::sinF;
            if (inst.op == YdspIrOp::subF)
            {
                EXPECT_TRUE (sawCall);
                ++differences;
            }
        }
    EXPECT_EQ (1, differences);
}

TEST (YdspOptimizerTests, RematerializesPostCallParameterUse)
{
    YdspDiagnostics diagnostics;

    // The `g` parameter is loaded before the sample loop but only multiplied
    // after the tanh call, so it crosses the per-sample libm call and gets
    // parked around it. The remat pass re-defines it right after the call:
    // one per-sample reload, no parking, and the pre-loop load disappears.
    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float g = 2.0;
            process { out = tanh (in) * g; }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    ASSERT_EQ (1u, ir->kernels.size());

    const auto& fn = *ir->kernels[0];

    // Exactly one parameter load remains, and it sits in the sample loop body
    // after the tanh call instead of before the loop.
    int paramLoads = 0;
    bool loadAfterCall = false;

    for (const auto& block : fn.blocks)
    {
        int callIndex = -1;
        int loadIndex = -1;

        for (size_t i = 0; i < block.insts.size(); ++i)
        {
            if (block.insts[i].op == YdspIrOp::tanhF)
                callIndex = static_cast<int> (i);

            if (block.insts[i].op == YdspIrOp::loadParam)
            {
                ++paramLoads;
                loadIndex = static_cast<int> (i);
            }
        }

        if (callIndex >= 0 && loadIndex > callIndex)
            loadAfterCall = true;
    }

    EXPECT_EQ (1, paramLoads);
    EXPECT_TRUE (loadAfterCall);
}

//==============================================================================
// Loop fusion
//==============================================================================

TEST (YdspOptimizerTests, LoopFusionMergesAdjacentDisjointLoops)
{
    // Two consecutive 8-iteration loops over disjoint arrays fuse into one
    // loop (the host tier enables fusion via vectorization/unrolling).
    YdspDiagnostics diagnostics;

    auto ir = buildIrWithLoopTransforms (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[8];
            state float w[8];
            process block {
                let sample = in[0];
                for i in 0..8 { z[i] = z[i] * 0.5 + sample; }
                for j in 0..8 { w[j] = w[j] * 0.5 + 0.02; }
                out[0] = z[0] + w[0];
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    ASSERT_EQ (1u, ir->kernels.size());

    const auto& fn = *ir->kernels[0];
    EXPECT_EQ (1u, fn.loops.size()) << "the two loops should have fused into one";
}

TEST (YdspOptimizerTests, LoopFusionForwardsTheCurrentElementButKeepsTheHistory)
{
    YdspDiagnostics diagnostics;

    auto ir = buildIrWithLoopTransforms (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[8];
            state float w[8];
            process block {
                let sample = in[0];
                for i in 0..8 { z[i] = z[i] * 0.5 + sample; }
                for j in 0..8 { w[j] = w[j] * 0.5 + z[j]; }
                out[0] = z[0] + w[0];
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    ASSERT_EQ (1u, ir->kernels.size());

    const auto& fn = *ir->kernels[0];
    EXPECT_EQ (1u, fn.loops.size());
}

TEST (YdspOptimizerTests, LoopFusionRemovesOnlyUnobservableIntermediateTraffic)
{
    const String patch = R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float temp[64] ATTR;
            state float result[64];
            process block {
                let x = in[0];
                for i in 0..64 { temp[i] = x; }
                for j in 0..64 { result[j] = temp[j] + 0.25; }
                out[0] = result[17];
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP";
    for (const bool persistent : { false, true })
    {
        YdspDiagnostics diagnostics;
        auto ir = buildIrWithLoopTransforms (patch.replace ("ATTR", persistent ? "[[ role: persistent ]]" : ""), diagnostics);
        ASSERT_NE (nullptr, ir) << diagnostics.toString();
        const auto& fn = *ir->kernels.front();
        ASSERT_EQ (1u, fn.loops.size());
        bool storesTemp = false;
        for (const auto& block : fn.blocks)
            for (const auto& inst : block.insts)
                if (inst.memIndex == 0)
                {
                    EXPECT_NE (YdspIrOp::loadStateArrayF, inst.op);
                    storesTemp |= inst.op == YdspIrOp::storeStateArrayF;
                }
        EXPECT_EQ (persistent, storesTemp);
    }
}

TEST (YdspOptimizerTests, LoopFusionRequiresIndependentAffineIterations)
{
    const String patch = R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[64];
            state float w[16];
            process block {
                let x = in[0];
                for i in 0..16 { z[2 * i + 1] = x + float (i); }
                for j in 0..16 { w[j] = z[INDEX]; }
                out[0] = w[0];
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP";
    for (const auto [index, expected] : { std::pair { "j * 2 + 1", 1u },
                                          { "2 * j", 1u },
                                          { "4 * j + 2", 1u },
                                          { "2 * j + 33", 1u },
                                          { "2 * j + 31", 2u },
                                          { "4 * j + 1", 2u },
                                          { "4 * j + 3", 2u },
                                          { "2 * j + 3", 2u },
                                          { "3", 2u } })
    {
        SCOPED_TRACE (index);
        YdspDiagnostics diagnostics;
        auto ir = buildIrWithLoopTransforms (patch.replace ("INDEX", index), diagnostics);
        ASSERT_NE (nullptr, ir) << diagnostics.toString();
        EXPECT_EQ (expected, ir->kernels.front()->loops.size());
    }
}

TEST (YdspOptimizerTests, LoopFusionExitsIntoItsRecordedExitBlock)
{
    // The fused loop's terminator must jump to the block the loop record names
    // as its exit. The old code retargeted the header to e2's *post-remap*
    // index and then remapped it a second time, aiming the fused loop at the
    // block before its own header.
    YdspDiagnostics diagnostics;

    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[8];
            state float w[8];
            process block {
                let sample = in[0];
                for i in 0..8 { z[i] = z[i] * 0.5 + sample; }
                for j in 0..8 { w[j] = w[j] * 0.5 + 0.02; }
                out[0] = z[0] + w[0];
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    ASSERT_EQ (1u, ir->kernels.size());

    // Run only the fusion pass (the default pipeline leaves loop fusion off),
    // exactly as the loop-transform tier would before vectorizing/unrolling.
    YdspIrFunction fn = *ir->kernels[0];
    YdspOptimizer optimizer (diagnostics);
    optimizer.loopFusion (fn);

    ASSERT_EQ (1u, fn.loops.size()) << "the two loops should have fused into one";

    const auto& fusedLoop = fn.loops[0];
    ASSERT_GE (fusedLoop.headerBlock, 0);
    ASSERT_LT (static_cast<size_t> (fusedLoop.headerBlock), fn.blocks.size());
    ASSERT_LT (static_cast<size_t> (fusedLoop.exitBlock), fn.blocks.size());

    const auto& header = fn.blocks[static_cast<size_t> (fusedLoop.headerBlock)];

    EXPECT_EQ (YdspIrTerm::branchIf, header.term);
    EXPECT_EQ (fusedLoop.exitBlock, header.termTarget2)
        << "the fused loop's terminator must target the block its loop record names as the exit";

    // Every remaining terminator target must name a block that still exists.
    for (int blockIndex = 0; blockIndex < static_cast<int> (fn.blocks.size()); ++blockIndex)
    {
        const auto& block = fn.blocks[static_cast<size_t> (blockIndex)];

        if (block.termTarget >= static_cast<int> (fn.blocks.size()))
            FAIL() << "dangling termTarget " << block.termTarget << " in block " << blockIndex;

        if (block.termTarget2 >= static_cast<int> (fn.blocks.size()))
            FAIL() << "dangling termTarget2 " << block.termTarget2 << " in block " << blockIndex;
    }
}

TEST (YdspOptimizerTests, LoopFusionSkipsALoopWhoseInductionDoesNotStartAtZero)
{
    // The second loop runs j over 3..8: its `j = 3` init must survive, so the
    // loops cannot fuse. The old code treated any movI into the second
    // induction as a droppable "init from literal 0" and silently restarted it
    // at the first loop's value.
    YdspDiagnostics diagnostics;

    auto ir = buildIrWithLoopTransforms (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[8];
            state float w[8];
            process block {
                for i in 0..8 { z[i] = z[i] * 0.5 + in[i]; }
                for j in 3..8 { w[j] = w[j] * 0.5 + 0.02; }
                out[0] = z[0] + w[0];
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    ASSERT_EQ (1u, ir->kernels.size());

    const auto& fn = *ir->kernels[0];
    EXPECT_EQ (2u, fn.loops.size()) << "a non-zero second start must block fusion";
}

TEST (YdspOptimizerTests, LoopFusionKeepsStateSlotsAndTheValuesReadAfterTheLoops)
{
    for (const auto kind : { YdspLoopBoundKind::blockSize, YdspLoopBoundKind::blockSizeMinusConst })
    {
        YdspDiagnostics diagnostics;
        YdspOptimizer optimizer (diagnostics);

        YdspIrFunction fn;
        fn.isSampleMode = false;
        fn.valueTypes = {
            YdspValueType::int32Type,   // 0: zero
            YdspValueType::int32Type,   // 1: the bound of both loops
            YdspValueType::int32Type,   // 2: one
            YdspValueType::int32Type,   // 3: the first induction, its test and its next value
            YdspValueType::boolType,    // 4
            YdspValueType::int32Type,   // 5
            YdspValueType::int32Type,   // 6: the second induction, its test and its next value
            YdspValueType::boolType,    // 7
            YdspValueType::int32Type,   // 8
            YdspValueType::float32Type, // 9: the level, computed between the loops
            YdspValueType::float32Type, // 10: what the first loop stores
            YdspValueType::float32Type, // 11: the state the second loop reads
            YdspValueType::float32Type  // 12: and writes back
        };

        // The state slot has the number of the second induction
        constexpr int slot = 6;

        // Entry, then header, body and exit of each loop
        fn.blocks.resize (7);
        fn.blocks[0].insts = {
            { YdspIrOp::constI, 0, -1, -1, -1, -1, 0.0, 0 },
            { YdspIrOp::constI, 1, -1, -1, -1, -1, 0.0, 8 },
            { YdspIrOp::constI, 2, -1, -1, -1, -1, 0.0, 1 },
            { YdspIrOp::movI, 3, 0 }
        };
        fn.blocks[1].insts = { { YdspIrOp::ltI, 4, 3, 1 } };
        fn.blocks[2].insts = {
            { YdspIrOp::itof, 10, 3 },
            { YdspIrOp::storeStateArrayF, -1, 3, 10, -1, 0 },
            { YdspIrOp::addI, 5, 3, 2 },
            { YdspIrOp::movI, 3, 5 }
        };
        fn.blocks[3].insts = {
            { YdspIrOp::constF, 9, -1, -1, -1, -1, 0.5 },
            { YdspIrOp::movI, 6, 0 }
        };
        fn.blocks[4].insts = { { YdspIrOp::ltI, 7, 6, 1 } };
        fn.blocks[5].insts = {
            { YdspIrOp::loadStateF, 11, slot },
            { YdspIrOp::addF, 12, 11, 9 },
            { YdspIrOp::storeStateF, -1, 12, -1, -1, slot },
            { YdspIrOp::addI, 8, 6, 2 },
            { YdspIrOp::movI, 6, 8 }
        };
        fn.blocks[6].insts = { { YdspIrOp::storeOutput, -1, 0, 9, -1, 0 } };

        for (const int header : { 1, 4 })
        {
            auto& test = fn.blocks[static_cast<size_t> (header)];
            test.term = YdspIrTerm::branchIf;
            test.termCond = test.insts[0].result;
            test.termTarget = header + 1;
            test.termTarget2 = header + 2;

            auto& body = fn.blocks[static_cast<size_t> (header + 1)];
            body.term = YdspIrTerm::branch;
            body.termTarget = header;

            YdspIrLoop loop;
            loop.id = static_cast<int> (fn.loops.size());
            loop.headerBlock = header;
            loop.exitBlock = header + 2;
            loop.induction = test.insts[0].a;
            loop.bound = { kind, kind == YdspLoopBoundKind::blockSize ? 0 : 4 };
            fn.loops.push_back (loop);
        }

        optimizer.loopFusion (fn);

        // `blockSize - 4` iterations may be none, and the exit still reads the level
        EXPECT_EQ (kind == YdspLoopBoundKind::blockSize ? 1u : 2u, fn.loops.size());

        for (const auto& block : fn.blocks)
            for (const auto& inst : block.insts)
                if (inst.op == YdspIrOp::loadStateF)
                    EXPECT_EQ (slot, inst.a);
    }
}

//==============================================================================
// Algebraic simplification
//==============================================================================

TEST (YdspOptimizerTests, AlgebraicSimplifiesMulByOne)
{
    YdspDiagnostics diagnostics;

    auto ir = buildIr (R"YDSP(
        processor P { input stream in; output stream out; process { out = in * 1.0; } }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    const auto& fn = *ir->kernels[0];

    EXPECT_EQ (0, countInst (fn, YdspIrOp::mulF));
    EXPECT_EQ (1, countInst (fn, YdspIrOp::loadInput));
}

TEST (YdspOptimizerTests, AlgebraicSimplifiesMulByZero)
{
    YdspDiagnostics diagnostics;

    // The x * 0.0 -> 0.0 identity is fast-math only (it is wrong for signed
    // zero, NaN and infinity); strict-mode coverage lives in the graph tests.
    auto ir = buildIr (R"YDSP(
        processor P { input stream in; output stream out; process { out = in * 0; } }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics, true);

    ASSERT_FALSE (diagnostics.hasErrors());
    ASSERT_NE (nullptr, ir);

    const auto& fn = *ir->kernels[0];

    EXPECT_EQ (0, countInst (fn, YdspIrOp::mulF));
    EXPECT_EQ (0, countInst (fn, YdspIrOp::loadInput));
}

TEST (YdspOptimizerTests, ReciprocalMultiplyReplacesDivisionByConstantOnlyUnderFastMath)
{
    // x / c -> x * (1 / c) removes the division but changes rounding, so it is
    // gated on fastMath and must leave the strict build untouched.
    constexpr auto source = R"YDSP(
        processor P { input stream in; output stream out; process { out = in / 0.25; } }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP";

    YdspDiagnostics strictDiagnostics;
    auto strict = buildIr (source, strictDiagnostics, false);
    ASSERT_FALSE (strictDiagnostics.hasErrors()) << strictDiagnostics.toString();
    ASSERT_NE (nullptr, strict);
    EXPECT_EQ (1, countInst (*strict->kernels[0], YdspIrOp::divF));

    YdspDiagnostics fastDiagnostics;
    auto fast = buildIr (source, fastDiagnostics, true);
    ASSERT_FALSE (fastDiagnostics.hasErrors()) << fastDiagnostics.toString();
    ASSERT_NE (nullptr, fast);

    const auto& fn = *fast->kernels[0];
    EXPECT_EQ (0, countInst (fn, YdspIrOp::divF));
    EXPECT_EQ (1, countInst (fn, YdspIrOp::mulF));
    EXPECT_TRUE (hasConstF (fn, 4.0));
}

TEST (YdspOptimizerTests, PowSquaredBecomesAMultiplyOnlyUnderFastMath)
{
    // pow (x, 2.0) -> x * x is a rounding change (libm pow rounds once with
    // its own algorithm), so it is fast-math only; strict keeps the intrinsic.
    YdspDiagnostics diagnostics;

    auto strict = buildIr (R"YDSP(
        processor P { input stream in; output stream out; process { out = pow (in, 2.0); } }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                           diagnostics, false);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, strict);
    EXPECT_EQ (1, countInst (*strict->kernels[0], YdspIrOp::powF));
    EXPECT_EQ (0, countInst (*strict->kernels[0], YdspIrOp::mulF));

    YdspDiagnostics fastDiagnostics;

    auto fast = buildIr (R"YDSP(
        processor P { input stream in; output stream out; process { out = pow (in, 2.0); } }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                         fastDiagnostics, true);

    ASSERT_FALSE (fastDiagnostics.hasErrors()) << fastDiagnostics.toString();
    ASSERT_NE (nullptr, fast);
    EXPECT_EQ (0, countInst (*fast->kernels[0], YdspIrOp::powF));
    EXPECT_EQ (1, countInst (*fast->kernels[0], YdspIrOp::mulF));
}

TEST (YdspOptimizerTests, Pow2ModuloOfMaskedValueBecomesAMask)
{
    // i is masked to 0..15 before the modulo, so `i % 8` is provably
    // non-negative and rewrites to `i & 7` without changing the result - in
    // every tier, not just fastMath.
    YdspDiagnostics diagnostics;

    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process {
                let i = int32 (in * 127.0) & 15;
                out = float (i % 8) * 0.001;
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    const auto& fn = *ir->kernels[0];

    EXPECT_EQ (0, countInst (fn, YdspIrOp::modI));
    EXPECT_EQ (2, countInst (fn, YdspIrOp::andI)); // the source `& 15` plus the rewritten `& 7`
    EXPECT_TRUE (hasConstI (fn, 7));
}

TEST (YdspOptimizerTests, DoesNotSimplifyAgainstAnOverwrittenLiteral)
{
    // `t` is bound to the literal 0 by its declaration and then reassigned, all
    // in one block. Treating the literal as `t`'s value would fold `t + 1.0` to
    // a constant and drop the input entirely - the IR is not SSA, so a constant
    // writing a register does not mean the register holds it at a later use.
    YdspDiagnostics diagnostics;

    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process { float t = 0.0; t = in * 2.0; out = t + 1.0; }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    const auto& fn = *ir->kernels[0];

    // The multiply and the add both have to survive, and the input still has to
    // be read: the output depends on it.
    EXPECT_EQ (1, countInst (fn, YdspIrOp::loadInput));
    EXPECT_EQ (1, countInst (fn, YdspIrOp::mulF));
    EXPECT_EQ (1, countInst (fn, YdspIrOp::addF));
}

//==============================================================================
// Copy propagation
//==============================================================================

TEST (YdspOptimizerTests, ReusesIdenticalPureExpressions)
{
    YdspDiagnostics diagnostics;

    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process { let x = in; let k = 2.0; out = x * k + x * k; }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    const auto& fn = *ir->kernels[0];
    EXPECT_EQ (1, countInst (fn, YdspIrOp::mulF));
    EXPECT_EQ (1, countInst (fn, YdspIrOp::addF));
}

TEST (YdspOptimizerTests, InlinesReadOnlyArrayViewsWithTheCallersBounds)
{
    const auto source = R"YDSP(
        func get (a: float[], i: int): float { return a[i]; }
        func get (a: float, i: int): float { return a; }
        processor P {
            input stream in;
            output stream out;
            state float a[2] = { 1.0, 2.0 }, b[3] = { 4.0, 5.0, 6.0 };
            func read (a: float[], i: int): float {
                return get (a, i) + float (size (a));
            }
            process {
                let i = int (in);
                out = read (a, i) + read (b, i);
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP";

    YdspDiagnostics diagnostics;
    auto ir = buildIr (source, diagnostics);
    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir) << diagnostics.toString();
    const auto& fn = *ir->kernels.front();
    EXPECT_EQ (2u, fn.stateArrays.size());
    EXPECT_EQ (2, countInst (fn, YdspIrOp::loadStateArrayF));
    EXPECT_EQ (0, countInst (fn, YdspIrOp::storeStateArrayF));
    YdspCCodegen::Options options;
    options.functionName = "readViews";
    EXPECT_TRUE (YdspCCodegen::compile (fn, options, diagnostics).isNotEmpty()) << diagnostics.toString();

    YdspCompiler compiler;
    auto result = compiler.compile (source);
    ASSERT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();
    auto graph = std::move (result).getValue();
    graph->prepare (48000.0, 5);
    const float input[] { -1, 0, 1, 2, 3 };
    float output[5] {};
    const YdspInputBuffer inputs[] { Span<const float> (input) };
    YdspOutputBuffer outputs[] { Span<float> (output) };
    ASSERT_EQ (YdspProcessResult::ok, graph->process ({ inputs, outputs, 5 }));
    const float expected[] { 5, 10, 12, 11, 5 };
    for (size_t i = 0; i < std::size (expected); ++i)
        EXPECT_FLOAT_EQ (expected[i], output[i]) << "index " << input[i];
}

TEST (YdspOptimizerTests, AcceptsViewSizeAsAStaticLoopBound)
{
    YdspDiagnostics diagnostics;
    auto ir = buildIr (R"YDSP(
        func sum (a: int[]): int {
            int total = 0;
            for i in 0..size (a) { total += a[i]; }
            return total;
        }
        processor P {
            input stream in; output stream out;
            state int table[8];
            process { out = in + float (sum (table) + sum (slice (table, 2, 4))); }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);
    ASSERT_NE (nullptr, ir) << diagnostics.toString();
    const auto& fn = *ir->kernels.front();
    EXPECT_GT (countInst (fn, YdspIrOp::loadStateArrayI), 0);
    EXPECT_EQ (0, countInst (fn, YdspIrOp::ltUI));
}

TEST (YdspOptimizerTests, ChecksForwardedSlicesRelativeToTheirOwnBounds)
{
    const auto source = R"YDSP(
        func get (a: float[], i: int): float { return a[i] + float (size (a)); }
        func read (a: float[], i: int): float { return get (a, i); }
        func middle (a: float[], i: int): float { return read (slice (a, 1, 2), i); }
        processor P {
            input stream in; output stream out;
            state float table[] = { 1.0, 2.0, 3.0, 4.0, 5.0 };
            process {
                table[2] = in;
                out = middle (slice (table, 1, 4), int (in)) + float (size (slice (table, 0, 1)));
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP";

    YdspDiagnostics diagnostics;
    auto ir = buildIr (source, diagnostics);
    ASSERT_NE (nullptr, ir) << diagnostics.toString();
    const auto& fn = *ir->kernels.front();
    EXPECT_EQ (1u, fn.stateArrays.size());
    YdspCCodegen::Options options;
    options.functionName = "readSlice";
    EXPECT_TRUE (YdspCCodegen::compile (fn, options, diagnostics).isNotEmpty()) << diagnostics.toString();

    YdspCompiler compiler;
    auto result = compiler.compile (source);
    ASSERT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();
    auto graph = std::move (result).getValue();
    graph->prepare (48000.0, 4);
    const float input[] { -1, 0.5f, 1, 2 };
    float output[4] {};
    const YdspInputBuffer inputs[] { Span<const float> (input) };
    YdspOutputBuffer outputs[] { Span<float> (output) };
    ASSERT_EQ (YdspProcessResult::ok, graph->process ({ inputs, outputs, 4 }));
    const float expected[] { 3, 3.5f, 7, 3 };
    for (size_t i = 0; i < std::size (expected); ++i)
        EXPECT_FLOAT_EQ (expected[i], output[i]) << "index " << input[i];
}

TEST (YdspOptimizerTests, RejectsInvalidSliceRanges)
{
    for (const auto* range : { "-1, 1", "0, 0", "1, 2", "2147483647, 2", "i, 1", "0, 1.0" })
    {
        YdspDiagnostics diagnostics;
        buildIr (String (R"YDSP(
            func first (a: float[]): float { return a[0]; }
            func read (a: float[], i: int): float { return first (slice (a, )YDSP") + range + R"YDSP()); }
            processor P {
                input stream in; output stream out;
                state float table[8];
                process { out = read (slice (table, 1, 2), int (in)); }
            }
            graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
        )YDSP",
                 diagnostics);
        EXPECT_TRUE (diagnostics.hasErrors()) << range;
        EXPECT_TRUE (diagnostics.toString().containsIgnoreCase ("slice")) << diagnostics.toString();
    }
}

TEST (YdspOptimizerTests, RejectsViewWritesAndMismatchedArguments)
{
    for (const auto* body : { "a[0] = 1.0; return a[0];", "return a;", "return take (a[0]);", "return take (ints);", "return scalar (a);" })
    {
        YdspDiagnostics diagnostics;
        buildIr (String (R"YDSP(
            processor P {
                input stream in; output stream out;
                state int ints[2];
                state float table[2];
                func take (x: float[]): float { return x[0]; }
                func scalar (x: float): float { return x; }
                func bad (a: float[]): float { )YDSP") + body + R"YDSP( }
                process { out = in + bad (table); }
            }
            graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
        )YDSP",
                 diagnostics);
        EXPECT_TRUE (diagnostics.hasErrors()) << body;
    }
}

TEST (YdspOptimizerTests, CopyPropagatesFunctionParameterCopies)
{
    YdspDiagnostics diagnostics;

    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            func doubleIt(x: float) : float { return x * 2.0; }
            process { out = doubleIt(in); }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    const auto& fn = *ir->kernels[0];

    EXPECT_EQ (0, countInst (fn, YdspIrOp::movF));
    EXPECT_EQ (1, countInst (fn, YdspIrOp::mulF));
    EXPECT_EQ (1, countInst (fn, YdspIrOp::loadInput));

    int loadResult = -1;

    for (const auto& block : fn.blocks)
        for (const auto& inst : block.insts)
            if (inst.op == YdspIrOp::loadInput)
                loadResult = inst.result;

    bool propagatesIntoMul = false;

    for (const auto& block : fn.blocks)
        for (const auto& inst : block.insts)
            if (inst.op == YdspIrOp::mulF)
                propagatesIntoMul = (inst.a == loadResult);

    EXPECT_TRUE (propagatesIntoMul);
}

//==============================================================================
// Dead code elimination
//==============================================================================

TEST (YdspOptimizerTests, DeadCodeEliminationRemovesUnusedComputation)
{
    YdspDiagnostics diagnostics;

    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process {
                float32 dead = in * 2.0;
                out = in;
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    const auto& fn = *ir->kernels[0];

    EXPECT_EQ (0, countInst (fn, YdspIrOp::mulF));
    EXPECT_EQ (1, countInst (fn, YdspIrOp::loadInput));
    EXPECT_EQ (1, countInst (fn, YdspIrOp::storeOutput));
}

//==============================================================================
// Loop-invariant code motion
//==============================================================================

TEST (YdspOptimizerTests, HoistsInvariantParamComputation)
{
    YdspDiagnostics diagnostics;

    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float drive = 0.5;
            process block {
                for i in 0..blockSize { out[i] = in[i] * (1 - drive); }
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    auto& fn = *ir->kernels[0];

    YdspOptimizer optimizer (diagnostics);
    optimizer.loopInvariantCodeMotion (fn);

    // (1 - drive) is loop-invariant and must be hoisted into the entry block.
    bool sawHoistedSubF = false;

    for (const auto& inst : fn.blocks[0].insts)
        if (inst.op == YdspIrOp::subF)
            sawHoistedSubF = true;

    EXPECT_TRUE (sawHoistedSubF);
}

TEST (YdspOptimizerTests, GuardsPreserveConditionalWorkWithoutBlockingUnconditionalHoisting)
{
    YdspDiagnostics diagnostics;
    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in; output stream out;
            input parameter float attack = 0.005, release = 0.15;
            input parameter int index = 0;
            state float data[8];
            process {
                let attackCoeff = exp (-1.0 / (attack * sampleRate));
                let releaseCoeff = exp (-1.0 / (release * sampleRate));
                let selected = in > 0.0 ? exp (attack) : releaseCoeff;
                float polarity = 1.0;
                if (in < 0.0) { polarity = -1.0; }
                data[index] = in;
                out = polarity * selected * attackCoeff;
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP", diagnostics);
    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    const auto& fn = *ir->kernels[0];
    ASSERT_TRUE (fn.hasGuardedControlFlow);
    EXPECT_EQ (3, countInst (fn, YdspIrOp::expF));
    EXPECT_EQ (2, std::count_if (fn.blocks[0].insts.begin(), fn.blocks[0].insts.end(), [] (const YdspIrInst& inst)
    {
        return inst.op == YdspIrOp::expF;
    }));
    EXPECT_EQ (1, countInst (fn, YdspIrOp::selectB));
    EXPECT_EQ (0, std::count_if (fn.blocks[0].insts.begin(), fn.blocks[0].insts.end(), [] (const YdspIrInst& inst)
    {
        return inst.op == YdspIrOp::loadStateArrayF;
    }));
    EXPECT_EQ (2, std::count_if (fn.blocks.begin(), fn.blocks.end(), [] (const YdspIrBlock& block)
    {
        return block.preservesConditionalEvaluation && block.term == YdspIrTerm::branchIf;
    }));
}

TEST (YdspOptimizerTests, HoistsIterationLocalClampAndConversionChain)
{
    YdspDiagnostics diagnostics;
    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float delay = 3.5;
            process {
                float d = delay;
                if (d > 8.0) d = 8.0;
                if (d < 1.0) d = 1.0;
                let whole = int32 (d);
                out = in * (d - float (whole));
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP", diagnostics);
    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    const auto& fn = *ir->kernels[0];
    int entrySelects = 0;
    int entryConversions = 0;
    for (const auto& inst : fn.blocks[0].insts)
    {
        entrySelects += inst.op == YdspIrOp::selectB;
        entryConversions += inst.op == YdspIrOp::ftoi;
    }
    // The two clamps, plus the NaN guard of a conversion whose operand is
    // now known to lie in [1, 8].
    EXPECT_EQ (3, entrySelects);
    EXPECT_EQ (1, entryConversions);
    EXPECT_EQ (1, countInst (fn, YdspIrOp::ftoi));
}

TEST (YdspOptimizerTests, ProvesPersistentRingCounterAndWrappedClampedTaps)
{
    YdspDiagnostics diagnostics;
    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in; output stream out;
            input parameter float delay = 3.5;
            state float data[8]; state int wp;
            process {
                float d = delay;
                if (d > 8.0) { d = 8.0; }
                if (d < 1.0) { d = 1.0; }
                int count = int (d);
                int a = wp - count;
                if (a < 0) { a = a + 8; }
                int b = a - 1;
                if (b < 0) { b = b + 8; }
                out = data[a] + data[b];
                data[wp] = in;
                wp = wp + 1;
                if (wp >= 8) { wp = 0; }
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP", diagnostics);
    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    EXPECT_EQ (0, countInst (*ir->kernels[0], YdspIrOp::ltUI));
    EXPECT_EQ (2, countInst (*ir->kernels[0], YdspIrOp::loadStateArrayF));
    EXPECT_EQ (1, countInst (*ir->kernels[0], YdspIrOp::storeStateArrayF));
    for (const auto& block : ir->kernels[0]->blocks)
        for (const auto& inst : block.insts)
            if (inst.op == YdspIrOp::addI || inst.op == YdspIrOp::subI || inst.op == YdspIrOp::mulI)
                EXPECT_FALSE (inst.saturatingIntegerArithmetic);
}

TEST (YdspOptimizerTests, RemovesOnlyRedundantIntegerTapClamps)
{
    YdspDiagnostics diagnostics;
    const auto ir = buildIr (R"YDSP(
        processor P {
            input stream in; output stream out;
            state float data[16];
            process {
                let tap = int (min (15.0, max (0.0, in)));
                let a = min (15, max (0, tap));
                let b = max (min (tap + 1, 15), 0);
                let c = clamp (tap, 0, 15);
                let d = clamp (tap + 1, 0, 15);
                out = data[a] + data[b] + data[c] + data[d];
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP", diagnostics);
    ASSERT_NE (nullptr, ir) << diagnostics.toString();
    EXPECT_EQ (0, countInst (*ir->kernels.front(), YdspIrOp::maxI));
    EXPECT_EQ (1, countInst (*ir->kernels.front(), YdspIrOp::minI));
    EXPECT_EQ (1, countInst (*ir->kernels.front(), YdspIrOp::clampI));
}

TEST (YdspOptimizerTests, RingProofAuditsInitializationEventsAndEveryUpdate)
{
    for (const auto* change : { "init { wp = 3; }", "init { wp = 8; }",
                               "event midi (e: noteOn) { wp = 0; }", "event midi (e: noteOn) { wp = int (e.pitch); }" })
    {
        const bool event = String (change).startsWith ("event");
        YdspDiagnostics diagnostics;
        const auto source = String (R"YDSP(
            processor P {
                input stream in; output stream out; EVENT_INPUT
                state float data[8]; state int wp;
                CHANGE
                process {
                    out = data[wp]; data[wp] = in;
                    wp = wp + 1; if (wp >= 8) { wp = 0; }
                }
            }
            graph G { input stream x; output stream y; EVENT_INPUT
                node p = P; connection { x -> p.in; p.out -> y; EVENT_EDGE } }
        )YDSP").replace ("CHANGE", change)
                           .replace ("EVENT_INPUT", event ? "input event midi;" : "")
                           .replace ("EVENT_EDGE", event ? "midi -> p.midi;" : "");
        auto ir = buildIr (source, diagnostics);
        ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
        ASSERT_NE (nullptr, ir);
        const bool safe = String (change).contains ("wp = 3") || String (change).contains ("wp = 0");
        EXPECT_EQ (safe, countInst (*ir->kernels[0], YdspIrOp::ltUI) == 0) << change;
    }
    for (const auto* extra : { "wp = wp + 1;", "wp = -1;", "wp = int (in);" })
    {
        YdspDiagnostics diagnostics;
        auto ir = buildIr (String (R"YDSP(
            processor P {
                input stream in; output stream out;
                state float data[8]; state int wp;
                process {
                    EXTRA
                    out = data[wp]; data[wp] = in;
                    wp = wp + 1; if (wp >= 8) { wp = 0; }
                }
            }
            graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
        )YDSP").replace ("EXTRA", extra), diagnostics);
        ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
        ASSERT_NE (nullptr, ir);
        const auto& fn = *ir->kernels[0];
        if (String (extra) == "wp = -1;")
        {
            // Constant folding and unreachable-block cleanup eliminate the dead
            // guarded access when wp is proven -1, leaving only the 0.0 fallback.
            EXPECT_EQ (0, countInst (fn, YdspIrOp::loadStateArrayF));
            EXPECT_EQ (0, countInst (fn, YdspIrOp::storeStateArrayF));
            EXPECT_EQ (1, countInst (fn, YdspIrOp::storeOutput));
            EXPECT_TRUE (hasConstF (fn, 0.0));
        }
        else
            EXPECT_GT (countInst (fn, YdspIrOp::ltUI), 0) << extra;
    }
}

TEST (YdspOptimizerTests, RingProofRetainsChecksForIncompleteTapBounds)
{
    for (const auto* tap : {
             "int a = wp - int (delay); if (a < 0) { a = a + 8; }",
             "float d = delay; if (d > 9.0) { d = 9.0; } if (d < 1.0) { d = 1.0; } int a = wp - int (d); if (a < 0) { a = a + 8; }",
             "int a = wp - 1;",
             "int a = wp + 1;" })
    {
        YdspDiagnostics diagnostics;
        auto ir = buildIr (String (R"YDSP(
            processor P {
                input stream in; output stream out;
                input parameter float delay = 3.5;
                state float data[8]; state int wp;
                process {
                    TAP
                    out = data[a]; data[wp] = in;
                    wp = wp + 1; if (wp >= 8) { wp = 0; }
                }
            }
            graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
        )YDSP").replace ("TAP", tap), diagnostics);
        ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
        ASSERT_NE (nullptr, ir);
        EXPECT_GT (countInst (*ir->kernels[0], YdspIrOp::ltUI), 0) << tap;
    }
}

TEST (YdspOptimizerTests, IndexHelpersNormalizeSignedExtremesBeforeNarrowing)
{
    const auto source = R"YDSP(
        let length = 2147483647;
        processor P {
            input stream int64 in;
            output stream int32 wrapped, clipped, narrow;
            process {
                wrapped = wrapIndex (in, length);
                clipped = clampIndex (in, length);
                narrow = wrapIndex (int32 (in), length);
            }
        }
        graph G {
            input stream int64 x;
            output stream int32 a, b, c;
            node p = P;
            connection { x -> p.in; p.wrapped -> a; p.clipped -> b; p.narrow -> c; }
        }
    )YDSP";
    YdspCompiler compiler;
    auto result = compiler.compile (source);
    ASSERT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();
    auto graph = std::move (result).getValue();
    const int64_t input[] { std::numeric_limits<int64_t>::min(), -2147483648LL, -1, 0, 2147483646, 2147483647, std::numeric_limits<int64_t>::max() };
    constexpr int count = static_cast<int> (std::size (input));
    ASSERT_TRUE (graph->prepare (48000.0, count).wasOk());
    int32_t wrapped[count] {}, clipped[count] {}, narrow[count] {};
    const YdspInputBuffer inputs[] { Span<const int64_t> (input) };
    YdspOutputBuffer outputs[] { Span<int32_t> (wrapped), Span<int32_t> (clipped), Span<int32_t> (narrow) };
    ASSERT_EQ (YdspProcessResult::ok, graph->process ({ inputs, outputs, count }));
    for (int i = 0; i < count; ++i)
    {
        constexpr int64_t length = 2147483647;
        EXPECT_EQ ((input[i] % length + length) % length, wrapped[i]);
        EXPECT_EQ (std::clamp<int64_t> (input[i], 0, length - 1), clipped[i]);
        EXPECT_EQ ((static_cast<int32_t> (input[i]) % length + length) % length, narrow[i]);
    }
}

TEST (YdspOptimizerTests, IndexHelpersRespectInlinedViewLengths)
{
    const auto source = R"YDSP(
        func read (a: float[], i: int): float {
            return a[wrapIndex (i, size (a))] + a[clampIndex (i, size (a))];
        }
        processor P {
            input stream in; output stream out;
            state float data[4] = { 1.0, 2.0, 4.0, 8.0 };
            process {
                let i = int (in);
                out = read (data, i) + read (slice (data, 1, 3), i) + read (slice (data, 1, 1), i);
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP";
    YdspDiagnostics diagnostics;
    auto ir = buildIr (source, diagnostics);
    ASSERT_NE (nullptr, ir) << diagnostics.toString();
    const auto& fn = *ir->kernels.front();
    EXPECT_EQ (0, countInst (fn, YdspIrOp::ltUI));
    EXPECT_EQ (1, countInst (fn, YdspIrOp::andI));
    EXPECT_EQ (1, countInst (fn, YdspIrOp::modI));

    YdspCompiler compiler;
    auto result = compiler.compile (source);
    ASSERT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();
    auto graph = std::move (result).getValue();
    ASSERT_TRUE (graph->prepare (48000.0, 4).wasOk());
    const float input[] { -1, 0, 3, 4 };
    float output[4] {};
    const YdspInputBuffer inputs[] { Span<const float> (input) };
    YdspOutputBuffer outputs[] { Span<float> (output) };
    ASSERT_EQ (YdspProcessResult::ok, graph->process ({ inputs, outputs, 4 }));
    const float expected[] { 23, 10, 30, 25 };
    for (size_t i = 0; i < std::size (expected); ++i)
        EXPECT_FLOAT_EQ (expected[i], output[i]);
}

TEST (YdspOptimizerTests, IndexHelpersReuseProvenRingBounds)
{
    YdspDiagnostics diagnostics;
    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in; output stream out;
            state int cursor;
            state float data[7];
            process {
                out = data[wrapIndex (cursor, 7)];
                data[clampIndex (cursor, 7)] = in;
                cursor = wrapIndex (int (in), 7);
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP", diagnostics);
    ASSERT_NE (nullptr, ir) << diagnostics.toString();
    const auto& fn = *ir->kernels.front();
    EXPECT_EQ (0, countInst (fn, YdspIrOp::ltUI));
    EXPECT_EQ (0, countInst (fn, YdspIrOp::clampI));
    EXPECT_EQ (1, countInst (fn, YdspIrOp::modI));
}

TEST (YdspOptimizerTests, IndexHelpersRejectInvalidOperands)
{
    for (const auto* expression : { "wrapIndex (in, 8)", "clampIndex (true, 8)", "wrapIndex (0, 0)", "clampIndex (0, -1)",
                                   "wrapIndex (0, 1.0)", "clampIndex (0, blockSize)", "wrapIndex (0, 2147483648)" })
    {
        YdspDiagnostics diagnostics;
        buildIr (String (R"YDSP(
            processor P {
                input stream in; output stream out;
                process { out = float (EXPRESSION); }
            }
            graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
        )YDSP").replace ("EXPRESSION", expression), diagnostics);
        EXPECT_TRUE (diagnostics.hasErrors()) << expression;
    }
}

TEST (YdspOptimizerTests, RemovesBoundsChecksForProvenIntegerRanges)
{
    for (const auto* expression : { "raw & 7", "clamp (raw, 0, 7)", "min (max (raw, 0), 7)",
                                   "wrapIndex (raw, size (data) - 1)", "clampIndex (raw, size (data))",
                                   "(raw & 3) + 4", "(raw & 3) - 0", "select (raw < 0, int32 (0), int32 (7))" })
    {
        YdspDiagnostics diagnostics;
        auto ir = buildIr (String (R"YDSP(
            processor P {
                input stream in; output stream out;
                state float data[8];
                process {
                    let raw = int32 (in);
                    let index = EXPRESSION;
                    out = data[index];
                    data[index] = in;
                }
            }
            graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
        )YDSP").replace ("EXPRESSION", expression), diagnostics);
        ASSERT_FALSE (diagnostics.hasErrors()) << expression << diagnostics.toString();
        ASSERT_NE (nullptr, ir);
        EXPECT_EQ (0, countInst (*ir->kernels[0], YdspIrOp::ltUI)) << expression;
    }
}

TEST (YdspOptimizerTests, UsesBranchGuardsOnlyInsideTheGuardedArm)
{
    for (const auto* guard : { "i >= 0 && i < 64", "0 <= i && n > i" })
    {
        YdspDiagnostics diagnostics;
        auto ir = buildIr (String (R"YDSP(
            processor P {
                input stream in; output stream out;
                state float data[64];
                process {
                    let i = int32 (in);
                    let n = int32 (64);
                    if (GUARD) {
                        data[i] = in;
                    }
                    out = data[i];
                }
            }
            graph G { node p = P; input p.in; output p.out; }
        )YDSP").replace ("GUARD", guard), diagnostics);
        ASSERT_NE (nullptr, ir) << guard << diagnostics.toString();
        EXPECT_EQ (1, countInst (*ir->kernels[0], YdspIrOp::ltUI)) << guard;
    }
}

TEST (YdspOptimizerTests, RetainsBoundsChecksForNegativeAndOversizedRanges)
{
    for (const auto* expression : { "raw & 15", "clamp (raw, -1, 7)", "(raw & 7) - 1", "raw + 1",
                                   "wrapIndex (raw, 9)", "clampIndex (raw, 9)" })
    {
        YdspDiagnostics diagnostics;
        auto ir = buildIr (String (R"YDSP(
            processor P {
                input stream in; output stream out;
                state float data[8];
                process { let raw = int32 (in); out = data[EXPRESSION]; }
            }
            graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
        )YDSP").replace ("EXPRESSION", expression), diagnostics);
        ASSERT_FALSE (diagnostics.hasErrors()) << expression << diagnostics.toString();
        ASSERT_NE (nullptr, ir);
        EXPECT_GT (countInst (*ir->kernels[0], YdspIrOp::ltUI), 0) << expression;
    }
}

TEST (YdspOptimizerTests, RetainsBoundsChecksForUninitializedLocalsAssignedLater)
{
    for (const auto* index : { "x", "x + 0" })
    {
        YdspDiagnostics diagnostics;
        auto ir = buildIr (String (R"YDSP(
            processor P {
                input stream in; output stream out;
                state float buf[8];
                state int k;
                process {
                    int x;
                    x = k * 4096 - 1000000;
                    out = buf[INDEX];
                    k = k + 1;
                }
            }
            graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
        )YDSP").replace ("INDEX", index), diagnostics);
        ASSERT_FALSE (diagnostics.hasErrors()) << index << diagnostics.toString();
        ASSERT_NE (nullptr, ir);
        EXPECT_GT (countInst (*ir->kernels[0], YdspIrOp::ltUI), 0) << index;
    }
}

TEST (YdspOptimizerTests, RetainsBoundsChecksForUninitializedLocalsStoredAfterAssignment)
{
    YdspDiagnostics diagnostics;
    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in; output stream out;
            state float buf[8];
            state int k;
            process {
                int x;
                x = k * 4096 - 1000000;
                buf[x] = in;
                out = in;
                k = k + 1;
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP", diagnostics);
    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    EXPECT_GT (countInst (*ir->kernels[0], YdspIrOp::ltUI), 0);
}

TEST (YdspOptimizerTests, CheckedArrayReadsSelectASafeIndexBeforeLoading)
{
    YdspDiagnostics diagnostics;
    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in; output stream out;
            state float data[8];
            process { out = data[int32 (in)]; }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP", diagnostics);
    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    const auto& fn = *ir->kernels[0];
    EXPECT_EQ (1, countInst (fn, YdspIrOp::ltUI));
    EXPECT_EQ (2, countInst (fn, YdspIrOp::selectB));
    EXPECT_EQ (1, std::count_if (fn.blocks.begin(), fn.blocks.end(), [] (const YdspIrBlock& block)
    {
        return block.term == YdspIrTerm::branchIf;
    }));
    for (const auto& block : fn.blocks)
        for (size_t i = 0; i < block.insts.size(); ++i)
            if (block.insts[i].op == YdspIrOp::loadStateArrayF)
            {
                const auto safeIndex = block.insts[i].a;
                EXPECT_TRUE (std::any_of (block.insts.begin(), block.insts.begin() + static_cast<std::ptrdiff_t> (i), [safeIndex] (const YdspIrInst& inst)
                {
                    return inst.op == YdspIrOp::selectB && inst.result == safeIndex;
                }));
            }
}

TEST (YdspOptimizerTests, HoistsClampAndConversionBeforeAnArrayGuard)
{
    YdspDiagnostics diagnostics;
    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float delay = 3.5;
            state float data[8];
            process {
                float d = delay;
                if (d > 8.0) d = 8.0;
                if (d < 1.0) d = 1.0;
                let whole = int32 (d);
                data[int32 (in)] = in;
                out = in * (d - float (whole));
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP", diagnostics);
    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    const auto& fn = *ir->kernels[0];
    EXPECT_EQ (1, countInst (fn, YdspIrOp::ltUI));
    EXPECT_EQ (0, countInst (fn, YdspIrOp::andB));
    int entrySelects = 0;
    int entryConversions = 0;
    for (const auto& inst : fn.blocks[0].insts)
    {
        entrySelects += inst.op == YdspIrOp::selectB;
        entryConversions += inst.op == YdspIrOp::ftoi;
    }
    // The two clamps, plus the NaN guard of the bounded conversion.
    EXPECT_EQ (3, entrySelects);
    EXPECT_EQ (1, entryConversions);
    EXPECT_EQ (2, countInst (fn, YdspIrOp::ftoi));
}

TEST (YdspOptimizerTests, LoopInvariantCodeMotionKeepsInputLoadsInLoop)
{
    YdspDiagnostics diagnostics;

    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float drive = 0.5;
            process block {
                for i in 0..blockSize { out[i] = in[i] * (1 - drive); }
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    auto& fn = *ir->kernels[0];

    YdspOptimizer optimizer (diagnostics);
    optimizer.loopInvariantCodeMotion (fn);

    // The input load depends on the sample index and must not leave the loop.
    bool sawLoadInEntry = false;

    for (const auto& inst : fn.blocks[0].insts)
        if (inst.op == YdspIrOp::loadInput)
            sawLoadInEntry = true;

    EXPECT_FALSE (sawLoadInEntry);
    EXPECT_EQ (1, countInst (fn, YdspIrOp::loadInput));
}

TEST (YdspOptimizerTests, LoopInvariantCodeMotionKeepsInductionUpdateInLoop)
{
    YdspDiagnostics diagnostics;

    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process block {
                for i in 0..16 { out[i] = in[i]; }
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    auto& fn = *ir->kernels[0];

    YdspOptimizer optimizer (diagnostics);
    optimizer.loopInvariantCodeMotion (fn);

    bool sawIncrementInEntry = false;

    for (const auto& inst : fn.blocks[0].insts)
        if (inst.op == YdspIrOp::addI)
            sawIncrementInEntry = true;

    EXPECT_FALSE (sawIncrementInEntry);
    EXPECT_EQ (1, countInst (fn, YdspIrOp::addI));
}

TEST (YdspOptimizerTests, LoopInvariantCodeMotionKeepsSampleInductionInLoop)
{
    YdspDiagnostics diagnostics;

    auto ir = buildIr (R"YDSP(
        processor P { input stream in; output stream out; process { out = in; } }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    auto& fn = *ir->kernels[0];

    YdspOptimizer optimizer (diagnostics);
    optimizer.loopInvariantCodeMotion (fn);

    bool sawIncrementInEntry = false;

    for (const auto& inst : fn.blocks[0].insts)
        if (inst.op == YdspIrOp::addI)
            sawIncrementInEntry = true;

    EXPECT_FALSE (sawIncrementInEntry);
    EXPECT_EQ (1, countInst (fn, YdspIrOp::addI));
    // The sample-loop induction write-back folded into the increment during
    // the build; LICM must leave that in-place increment in the loop.
    EXPECT_EQ (0, countInst (fn, YdspIrOp::movI));
}

TEST (YdspOptimizerTests, LoopInvariantCodeMotionKeepsPathDependentValuesInLoop)
{
    YdspDiagnostics diagnostics;

    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[64];
            process block {
                for i in 0..blockSize {
                    float32 v;
                    // A state-array load inside the arm keeps this diamond
                    // branchy (if-conversion only speculates pure values and
                    // in-bounds input-stream reads, never state-array loads);
                    // v's definitions stay path-dependent in the loop.
                    if (in[i] > 0.5) v = z[i]; else v = 3.0;
                    out[i] = v;
                }
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors());
    ASSERT_NE (nullptr, ir);

    auto& fn = *ir->kernels[0];

    YdspOptimizer optimizer (diagnostics);
    optimizer.loopInvariantCodeMotion (fn);

    bool sawCopyInEntry = false;

    for (const auto& inst : fn.blocks[0].insts)
        if (inst.op == YdspIrOp::movF)
            sawCopyInEntry = true;

    EXPECT_FALSE (sawCopyInEntry);
    // SSA eliminates the overwritten zero-init copy; the array arm's select
    // folds its write-back while the constant arm's copy stays in the loop.
    EXPECT_EQ (1, countInst (fn, YdspIrOp::movF));
    EXPECT_EQ (0, std::count_if (fn.blocks[0].insts.begin(), fn.blocks[0].insts.end(), [] (const YdspIrInst& inst)
    {
        return inst.op == YdspIrOp::loadStateArrayF;
    }));
}

TEST (YdspOptimizerTests, LoopInvariantCodeMotionKeepsIfConvertedSelectInLoop)
{
    YdspDiagnostics diagnostics;

    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process block {
                for i in 0..blockSize {
                    float32 v;
                    // Both arms move pure constants, so if-conversion fuses
                    // the diamond into one selectB; that select depends on the
                    // per-sample input test and must stay in the loop.
                    if (in[i] > 0.5) v = 2.0; else v = 3.0;
                    out[i] = v;
                }
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors());
    ASSERT_NE (nullptr, ir);

    auto& fn = *ir->kernels[0];

    YdspOptimizer optimizer (diagnostics);
    optimizer.loopInvariantCodeMotion (fn);

    bool sawSelectInEntry = false;

    for (const auto& inst : fn.blocks[0].insts)
        if (inst.op == YdspIrOp::selectB)
            sawSelectInEntry = true;

    EXPECT_FALSE (sawSelectInEntry);
    EXPECT_EQ (0, countInst (fn, YdspIrOp::movF));
    EXPECT_EQ (1, countInst (fn, YdspIrOp::selectB));
}

//==============================================================================
// State lowering and execution reports
//==============================================================================

TEST (YdspOptimizerTests, LowersPrevIntoHiddenState)
{
    YdspDiagnostics diagnostics;

    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z;
            process { out = z'; z = in; }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    const auto& fn = *ir->kernels[0];

    EXPECT_EQ (2, fn.float32Scalars);
    EXPECT_EQ (0, fn.float64Scalars);
}

TEST (YdspOptimizerTests, MirrorsOnlyZeroInitializedPrivateTapHistory)
{
    for (const bool initialized : { false, true })
    {
        YdspDiagnostics diagnostics;
        const String source = String (R"YDSP(
            processor Filter {
                input stream in;
                output stream out;
                state float history[32];
                state int cursor;
        )YDSP") + (initialized ? "init { history[3] = 1.0; }" : "") + R"YDSP(
                process {
                    history[cursor] = in;
                    float sum = 0.0;
                    for i in 0..32 { sum += history[(cursor - i) & 31]; }
                    cursor = (cursor + 1) & 31;
                    out = sum;
                }
            }
            graph G { input stream x; output stream y; node f = Filter; connection { x -> f.in; f.out -> y; } }
        )YDSP";
        const auto ir = buildIrWithLoopTransforms (source, diagnostics, true);
        ASSERT_NE (nullptr, ir) << diagnostics.toString();
        const auto& fn = *ir->kernels.front();
        EXPECT_EQ (initialized ? 32 : 64, fn.float32ArrayElements);
        EXPECT_EQ (initialized ? 1 : 2, countInst (fn, YdspIrOp::storeStateArrayF));
        if (! initialized)
            EXPECT_LE (countInst (fn, YdspIrOp::andI), 2);
    }
}

TEST (YdspOptimizerTests, LowersDelayIntoRingBuffer)
{
    YdspDiagnostics diagnostics;

    auto ir = buildIr (R"YDSP(
        processor P { input stream in; output stream out; process { out = in @ 3; } }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    const auto& fn = *ir->kernels[0];

    EXPECT_EQ (4, fn.float32ArrayElements);
    EXPECT_EQ (1, fn.int32Scalars);
}

TEST (YdspOptimizerTests, SharesUnconditionalInputDelayHistories)
{
    YdspDiagnostics diagnostics;
    const auto ir = buildIr (R"YDSP(
        processor P {
            input stream in; output stream out;
            process { out = (in @ 127) + (in @ 509) + (in @ 251); }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP", diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    const auto& fn = *ir->kernels[0];
    EXPECT_EQ (512, fn.float32ArrayElements);
    EXPECT_EQ (1, fn.int32Scalars);
    EXPECT_EQ (1, countInst (fn, YdspIrOp::storeStateArrayF));
    EXPECT_EQ (3, countInst (fn, YdspIrOp::loadStateArrayF));
    EXPECT_EQ (0, countInst (fn, YdspIrOp::advanceWrapI));
}

TEST (YdspOptimizerTests, SharedInputDelaysKeepStreamsSeparateAndAcceptTheMaximumDelay)
{
    YdspDiagnostics diagnostics;
    const auto ir = buildIr (R"YDSP(
        processor P {
            input stream left; input stream right; output stream out;
            process {
                out = (left @ 1) + (left @ 65536) + (right @ 1) + (right @ 3);
            }
        }
        graph G {
            input stream x; input stream y; output stream z; node p = P;
            connection { x -> p.left; y -> p.right; p.out -> z; }
        }
    )YDSP", diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    const auto& fn = *ir->kernels[0];
    EXPECT_EQ (131072 + 4, fn.float32ArrayElements);
    EXPECT_EQ (2, fn.int32Scalars);
    EXPECT_EQ (2, countInst (fn, YdspIrOp::storeStateArrayF));
    EXPECT_EQ (4, countInst (fn, YdspIrOp::loadStateArrayF));
}

TEST (YdspOptimizerTests, KeepsConditionalAndMutableDelayHistoriesSeparate)
{
    YdspDiagnostics diagnostics;
    const auto ir = buildIr (R"YDSP(
        processor P {
            input stream in; output stream out; state float z;
            process {
                let a = z @ 3;
                z = in;
                let b = z @ 7;
                float c = 0.0;
                if (in > 0.0) { c = in @ 3; }
                out = a + b + c + (in @ 7);
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP", diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    const auto& fn = *ir->kernels[0];
    EXPECT_EQ (24, fn.float32ArrayElements);
    EXPECT_EQ (4, fn.int32Scalars);
    EXPECT_EQ (4, countInst (fn, YdspIrOp::storeStateArrayF));
}

TEST (YdspOptimizerTests, BuildsExecutionReport)
{
    YdspDiagnostics diagnostics;

    auto ir = buildIr (R"YDSP(
        processor Taps {
            input stream in;
            output stream out;
            process block {
                for i in 0..16 { out[i] = in[i]; }
            }
        }
        graph G { input stream x; output stream y; node t = Taps; connection { x -> t.in; t.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    YdspExecutionReport report;
    YdspOptimizer::buildReport (*ir, report);

    ASSERT_EQ (1u, report.getKernels().size());
    const auto& kernel = report.getKernels()[0];
    EXPECT_EQ ("Taps", kernel.name);
    EXPECT_GT (kernel.instructionCount, 0);
    EXPECT_EQ (16, kernel.boundedIterationCount);
    EXPECT_TRUE (kernel.provenRealtimeSafe);
    EXPECT_TRUE (kernel.transforms.empty());
    ASSERT_EQ (1u, kernel.loopBounds.size());
    EXPECT_EQ ("16", kernel.loopBounds[0]);
    EXPECT_TRUE (report.isProvenRealtimeSafe());
}

TEST (YdspOptimizerTests, ReportsPreparedTransformsSeparatelyFromLoopCounts)
{
    YdspDiagnostics diagnostics;
    auto ir = buildIr (R"YDSP(
        processor Spectrum {
            output stream out;
            state float samples[64], bins[128], frame[128], spectrum[256];
            process block {
                fft (samples, bins);
                for i in 0..3 { ifft (bins, samples); }
                for n in 0..blockSize {
                    fft (frame, spectrum);
                    out[n] = spectrum[0] + samples[0];
                }
                fft (samples, bins);
            }
        }
        graph G { output stream y; node s = Spectrum; connection { s.out -> y; } }
    )YDSP",
                       diagnostics);
    ASSERT_NE (nullptr, ir) << diagnostics.toString();

    YdspExecutionReport report;
    YdspOptimizer::buildReport (*ir, report);
    ASSERT_EQ (1u, report.getKernels().size());
    const auto& kernel = report.getKernels()[0];
    EXPECT_TRUE (report.isProvenRealtimeSafe());
    EXPECT_EQ (3, report.getTotalBoundedIterations());
    EXPECT_EQ ("3 + blockSize", kernel.iterationExpression);
    ASSERT_EQ (4u, kernel.transforms.size());
    EXPECT_EQ (64, kernel.transforms[0].size);
    EXPECT_FALSE (kernel.transforms[0].inverse);
    EXPECT_TRUE (kernel.transforms[0].bounded);
    EXPECT_EQ ("1", kernel.transforms[0].iterationExpression);
    EXPECT_EQ (64, kernel.transforms[1].size);
    EXPECT_TRUE (kernel.transforms[1].inverse);
    EXPECT_EQ ("3", kernel.transforms[1].iterationExpression);
    EXPECT_EQ (128, kernel.transforms[2].size);
    EXPECT_FALSE (kernel.transforms[2].inverse);
    EXPECT_EQ ("blockSize", kernel.transforms[2].iterationExpression);
    EXPECT_EQ ("1", kernel.transforms[3].iterationExpression);
}

TEST (YdspOptimizerTests, DoesNotProveTransformWorkWithInvalidOrMissingPlans)
{
    YdspDiagnostics diagnostics;
    auto ir = buildIr (R"YDSP(
        processor Spectrum {
            output stream out;
            state float samples[64], bins[128];
            process block { fft (samples, bins); out[0] = bins[0]; }
        }
        graph G { output stream y; node s = Spectrum; connection { s.out -> y; } }
    )YDSP",
                       diagnostics);
    ASSERT_NE (nullptr, ir) << diagnostics.toString();
    auto& plans = ir->kernels[0]->transforms;
    ASSERT_EQ (1u, plans.size());

    YdspExecutionReport report;
    plans[0].size = 63;
    YdspOptimizer::buildReport (*ir, report);
    EXPECT_FALSE (report.isProvenRealtimeSafe());
    EXPECT_EQ (1, report.getTotalBoundedIterations());

    plans[0].size = 64;
    plans[0].inverse = true;
    YdspOptimizer::buildReport (*ir, report);
    EXPECT_FALSE (report.isProvenRealtimeSafe());

    plans.clear();
    YdspOptimizer::buildReport (*ir, report);
    EXPECT_FALSE (report.isProvenRealtimeSafe());
    ASSERT_EQ (1u, report.getKernels()[0].transforms.size());
    EXPECT_EQ (0, report.getKernels()[0].transforms[0].size);
    EXPECT_FALSE (report.getKernels()[0].transforms[0].bounded);
}

TEST (YdspOptimizerTests, RecordsEachNestedLoopsOwnBound)
{
    YdspDiagnostics diagnostics;

    // The outer loop's bound is resolved before its body is lowered, but only
    // recorded afterwards - so lowering the inner loop in between must not
    // clobber it. With the bound held in a builder member both loops reported
    // the inner bound, and the structural count came out as 5 x 5.
    auto ir = buildIr (R"YDSP(
        processor Nested {
            input stream in;
            output stream out;
            state float acc;
            process block {
                for i in 0..7 {
                    for j in 0..5 { acc = acc + 1.0; }
                    out[i] = in[i] + acc;
                }
            }
        }
        graph G { input stream x; output stream y; node n = Nested; connection { x -> n.in; n.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    YdspExecutionReport report;
    YdspOptimizer::buildReport (*ir, report);

    ASSERT_EQ (1u, report.getKernels().size());
    const auto& kernel = report.getKernels()[0];

    ASSERT_EQ (2u, kernel.loopBounds.size());

    StringArray bounds (kernel.loopBounds);
    bounds.sort (false);

    EXPECT_EQ ("5", bounds[0]);
    EXPECT_EQ ("7", bounds[1]);
    EXPECT_EQ (35, kernel.boundedIterationCount);
}

TEST (YdspOptimizerTests, AddsSiblingLoopBoundsWithinEachEnclosingIteration)
{
    YdspDiagnostics diagnostics;
    auto ir = buildIr (R"YDSP(
        processor Mixed {
            output stream out;
            state float acc;
            process block {
                for i in 0..7 {
                    for j in 0..5 { acc = acc + 1.0; }
                    for k in 0..3 { acc = acc * 0.5; }
                }
                for l in 0..2 { acc = acc - 1.0; }
                out[0] = acc;
            }
        }
        graph G { output stream y; node n = Mixed; connection { n.out -> y; } }
    )YDSP",
                       diagnostics);
    ASSERT_NE (nullptr, ir) << diagnostics.toString();
    YdspExecutionReport report;
    YdspOptimizer::buildReport (*ir, report);
    EXPECT_TRUE (report.isProvenRealtimeSafe());
    EXPECT_EQ (7 * (5 + 3) + 2, report.getTotalBoundedIterations());
}

TEST (YdspOptimizerTests, PreservesBlockDependentNestingAlongsideTheConstantCount)
{
    YdspDiagnostics diagnostics;
    auto ir = buildIr (R"YDSP(
        processor Mixed {
            output stream out;
            state float acc;
            process block {
                for i in 0..blockSize {
                    for j in 0..5 { acc = acc + 1.0; }
                    for k in 0..3 { acc = acc * 0.5; }
                }
                for l in 0..blockSize - 1 { acc = acc - 1.0; }
                out[0] = acc;
            }
        }
        graph G { output stream y; node n = Mixed; connection { n.out -> y; } }
    )YDSP",
                       diagnostics);
    ASSERT_NE (nullptr, ir) << diagnostics.toString();
    YdspExecutionReport report;
    YdspOptimizer::buildReport (*ir, report);
    ASSERT_EQ (1u, report.getKernels().size());
    EXPECT_EQ ("blockSize * (5 + 3) + max(0, blockSize - 1)", report.getKernels()[0].iterationExpression);
    EXPECT_EQ (8, report.getTotalBoundedIterations());
    EXPECT_TRUE (report.isProvenRealtimeSafe());

    auto& loops = ir->kernels[0]->loops;
    ASSERT_FALSE (loops.empty());
    loops.back().exitBlock = loops.back().headerBlock;
    YdspOptimizer::buildReport (*ir, report);
    EXPECT_TRUE (report.getKernels()[0].iterationExpression.isEmpty());
    EXPECT_FALSE (report.isProvenRealtimeSafe());
}

TEST (YdspOptimizerTests, RejectsExecutionCountsThatOverflowTheReport)
{
    YdspDiagnostics diagnostics;
    auto ir = buildIr (R"YDSP(
        processor Nested {
            output stream out;
            state float acc;
            process block {
                for i in 0..2048 {
                    for j in 0..2048 {
                        for k in 0..1024 { acc = acc + 1.0; }
                    }
                }
                out[0] = acc;
            }
        }
        graph G { output stream y; node n = Nested; connection { n.out -> y; } }
    )YDSP",
                       diagnostics);
    ASSERT_NE (nullptr, ir) << diagnostics.toString();
    YdspExecutionReport report;
    YdspOptimizer::buildReport (*ir, report);
    ASSERT_EQ (1u, report.getKernels().size());
    EXPECT_FALSE (report.isProvenRealtimeSafe());
    EXPECT_EQ (0, report.getTotalBoundedIterations());
    EXPECT_EQ (3u, report.getKernels()[0].loopBounds.size());
    EXPECT_EQ ("2048 * (2048 * (1024))", report.getKernels()[0].iterationExpression);

    report.getKernels().assign (2, YdspKernelReport {});
    report.getKernels()[0].boundedIterationCount = std::numeric_limits<int>::max();
    report.getKernels()[1].boundedIterationCount = 1;
    EXPECT_FALSE (report.isProvenRealtimeSafe());
    EXPECT_EQ (0, report.getTotalBoundedIterations());
}

TEST (YdspOptimizerTests, LowersDelayWrapWithoutAnIntegerDivision)
{
    YdspDiagnostics diagnostics;

    // The `@` ring wrap used to emit modI, which on x86-64 is a call into a
    // helper - once per delay tap per sample. The write pointer is provably
    // within [0, n], so the dedicated increment-and-wrap operation is exact.
    auto ir = buildIr (R"YDSP(
        processor P { input stream in; output stream out; process { out = in @ 8; } }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    const auto& fn = *ir->kernels[0];

    EXPECT_EQ (1, countInst (fn, YdspIrOp::advanceWrapI));
    EXPECT_EQ (0, countInst (fn, YdspIrOp::wrapI));
    EXPECT_EQ (0, countInst (fn, YdspIrOp::modI));
    EXPECT_EQ (0, countInst (fn, YdspIrOp::divI));
}

TEST (YdspOptimizerTests, ConvertsAShortElselessIfIntoSelects)
{
    YdspDiagnostics diagnostics;

    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;

            process {
                float y = in * 3.0;

                if (y > 1.0) { y = 2.0 - y; }
                if (y < -1.0) { y = -2.0 - y; }

                out = y;
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    const auto& fn = *ir->kernels[0];

    // Both folds become selects ...
    EXPECT_EQ (2, countInst (fn, YdspIrOp::selectB));

    const auto branches = std::count_if (fn.blocks.begin(), fn.blocks.end(), [] (const YdspIrBlock& block)
    {
        return block.term == YdspIrTerm::branchIf;
    });

    // ... leaving only the sample loop's own termination test, which is a real
    // loop back-edge rather than a diamond and is never a conversion candidate.
    EXPECT_EQ (1, branches);
}

TEST (YdspOptimizerTests, FusesATwoSidedIfOfMovesIntoASelect)
{
    YdspDiagnostics diagnostics;

    // if (cond) { y = a; } else { y = b; } - both arms a single move into the
    // same value - becomes one select, killing the branch (the wavefolder and
    // clipper shapes).
    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process {
                float y = 0.0;
                if (in > 0.5) { y = -1.0; }
                else { y = 1.0; }
                out = y;
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    ASSERT_EQ (1u, ir->kernels.size());

    const auto& fn = *ir->kernels[0];

    EXPECT_EQ (1, countInst (fn, YdspIrOp::selectB)) << "both arms should fuse into a select";

    const auto branches = std::count_if (fn.blocks.begin(), fn.blocks.end(), [] (const YdspIrBlock& block)
    {
        return block.term == YdspIrTerm::branchIf;
    });

    // Only the sample loop's own termination test remains.
    EXPECT_EQ (1, branches);
}

TEST (YdspOptimizerTests, DoesNotIfConvertABodyThatTouchesMemory)
{
    YdspDiagnostics diagnostics;

    // The array read is guarded: running it unconditionally would index the
    // array with whatever `idx` holds when the guard is false.
    auto ir = buildIr (R"YDSP(
        let size = 4;

        processor P {
            input stream in;
            output stream out;

            input parameter float pick = 0.0;

            state float bank[size];

            process {
                let idx = int (pick);

                float y = in;

                if (idx < size) { y = bank[idx]; }

                out = y;
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    const auto& fn = *ir->kernels[0];

    const auto branches = std::count_if (fn.blocks.begin(), fn.blocks.end(), [] (const YdspIrBlock& block)
    {
        return block.term == YdspIrTerm::branchIf;
    });

    // The sample-loop header and source condition remain branchy.
    EXPECT_EQ (2, branches);
}

TEST (YdspOptimizerTests, DoesNotIfConvertABodyThatOverwritesItsConditionFirst)
{
    // `if (gate) { gate = false; level = 1.0; }`, and the same with the two assignments swapped
    for (const bool clearsFirst : { true, false })
    {
        YdspDiagnostics diagnostics;
        YdspOptimizer optimizer (diagnostics);

        YdspIrFunction fn;
        fn.valueTypes = {
            YdspValueType::boolType,    // 0: the gate, which is the condition too
            YdspValueType::float32Type, // 1: the level
            YdspValueType::boolType,    // 2: false
            YdspValueType::float32Type  // 3: one
        };

        fn.blocks.resize (3);
        fn.blocks[0].term = YdspIrTerm::branchIf;
        fn.blocks[0].termCond = 0;
        fn.blocks[0].termTarget = 1;
        fn.blocks[0].termTarget2 = 2;

        fn.blocks[1].insts = { { YdspIrOp::movB, 0, 2 }, { YdspIrOp::movF, 1, 3 } };
        if (! clearsFirst)
            std::swap (fn.blocks[1].insts[0], fn.blocks[1].insts[1]);

        // The level's select would read the gate that the body has just cleared
        EXPECT_EQ (! clearsFirst, optimizer.ifConversion (fn));
        EXPECT_EQ (clearsFirst ? YdspIrTerm::branchIf : YdspIrTerm::fallthrough, fn.blocks[0].term);
        EXPECT_EQ (clearsFirst ? 2u : 0u, fn.blocks[1].insts.size());
    }
}

TEST (YdspOptimizerTests, HoistsInnerLoopInvariantWorkIntoItsOwnPreheader)
{
    YdspDiagnostics diagnostics;

    // `drive` does not depend on `i`, so it belongs in the inner loop's
    // preheader - but it *does* depend on `env`, which changes every sample, so
    // it must not climb any further than that. Hoisting it to the entry block
    // would freeze it at the value `env` had before the first sample.
    auto ir = buildIr (R"YDSP(
        let modes = 8;

        processor P {
            input stream in;
            output stream out;

            input parameter float damping = 0.5;

            state float z[modes];
            state float env;

            process {
                env = env * 0.999 + abs (in) * 0.001;

                float sum = 0.0;

                for i in 0..modes {
                    let drive = exp (-env * damping) * (1.0 - damping);

                    z[i] = z[i] * 0.9 + in * drive;
                    sum = sum + z[i];
                }

                out = sum;
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    const auto& fn = *ir->kernels[0];

    // The inner `for` is the constant-bound loop; the sample loop is bounded by
    // blockSize.
    const auto inner = std::find_if (fn.loops.begin(), fn.loops.end(), [] (const YdspIrLoop& loop)
    {
        return loop.bound.kind == YdspLoopBoundKind::constant;
    });

    ASSERT_NE (fn.loops.end(), inner);
    ASSERT_GT (inner->headerBlock, 0);

    const auto countIn = [&fn] (int block, YdspIrOp op)
    {
        const auto& insts = fn.blocks[static_cast<size_t> (block)].insts;

        return static_cast<int> (std::count_if (insts.begin(), insts.end(), [op] (const YdspIrInst& inst)
        {
            return inst.op == op;
        }));
    };

    // Evaluated once per sample in the preheader ...
    EXPECT_EQ (1, countIn (inner->headerBlock - 1, YdspIrOp::expF));

    // ... not once per mode inside the loop ...
    for (int block = inner->headerBlock; block < inner->exitBlock; ++block)
        EXPECT_EQ (0, countIn (block, YdspIrOp::expF)) << "block " << block;

    // ... and not lifted clear of the sample loop, where `env` would be stale.
    EXPECT_EQ (0, countIn (0, YdspIrOp::expF));
}

TEST (YdspOptimizerTests, ForwardsAStoredArrayElementToALaterLoad)
{
    YdspDiagnostics diagnostics;

    // `bank[i]` is written and read back in the same iteration, with a write to
    // a *different* array through the same index in between - which cannot
    // alias, so the read still forwards.
    auto ir = buildIr (R"YDSP(
        let size = 8;

        processor P {
            input stream in;
            output stream out;

            state float bank[size];
            state float other[size];

            process {
                float sum = 0.0;

                for i in 0..size {
                    bank[i] = bank[i] + in;
                    other[i] = in;
                    sum = sum + bank[i];
                }

                out = sum;
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    const auto& fn = *ir->kernels[0];

    // Two reads of bank[i] in the source, but the second is satisfied from the
    // value just stored, leaving one real load.
    EXPECT_EQ (1, countInst (fn, YdspIrOp::loadStateArrayF));
    EXPECT_EQ (2, countInst (fn, YdspIrOp::storeStateArrayF));
}

TEST (YdspOptimizerTests, DoesNotForwardAcrossAPossiblyAliasingStore)
{
    YdspDiagnostics diagnostics;

    // The intervening write uses a *different* index into the same array, so
    // `bank[j]` may be `bank[i]` at runtime and the read has to stay a load.
    auto ir = buildIr (R"YDSP(
        let size = 8;

        processor P {
            input stream in;
            output stream out;

            state float bank[size];

            process {
                float sum = 0.0;

                for i in 0..size {
                    let j = size - 1 - i;

                    bank[i] = in;
                    bank[j] = in * 2.0;
                    sum = sum + bank[i];
                }

                out = sum;
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    EXPECT_EQ (1, countInst (*ir->kernels[0], YdspIrOp::loadStateArrayF));
}

TEST (YdspOptimizerTests, ArrayCsePreservesLoadsAcrossDisjointStores)
{
    for (const auto type : { YdspValueType::float32Type, YdspValueType::float64Type,
                             YdspValueType::int32Type, YdspValueType::int64Type })
        for (const int lanes : { 1, 4, 8 })
            for (const int offset : { -8, -1, 0, 1, 4, 8 })
                for (const int hazard : { 0, 1, 2, 3 })
                {
                    SCOPED_TRACE (::testing::Message() << "type=" << static_cast<int> (type)
                                                      << " lanes=" << lanes << " offset=" << offset << " hazard=" << hazard);
                    const bool integer = type == YdspValueType::int32Type || type == YdspValueType::int64Type;
                    const auto load = integer ? YdspIrOp::loadStateArrayI : YdspIrOp::loadStateArrayF;
                    const auto store = integer ? YdspIrOp::storeStateArrayI : YdspIrOp::storeStateArrayF;
                    YdspIrFunction fn;
                    fn.valueTypes = { YdspValueType::int32Type, type, type, type, YdspValueType::int32Type };
                    fn.valueLanes = { 1, lanes, lanes, lanes, 1 };
                    fn.blocks.resize (1);
                    auto& insts = fn.blocks[0].insts;
                    insts = {
                        { load, 1, 0, -1, -1, 16 },
                        { store, -1, hazard == 1 ? 4 : 0, 2, -1, 16 + offset }
                    };
                    if (hazard == 2)
                        insts.push_back ({ YdspIrOp::constI, 0, -1, -1, -1, -1, 0.0, 1 });
                    if (hazard == 3)
                        fn.valueTypes[2] = integer ? YdspValueType::int64Type : YdspValueType::float64Type;
                    insts.push_back ({ load, 3, 0, -1, -1, 16 });
                    YdspDiagnostics diagnostics;
                    YdspOptimizer optimizer (diagnostics);
                    const bool sameType = fn.valueTypes[1] == fn.valueTypes[2];
                    const bool expected = hazard != 1 && hazard != 2 && sameType
                                       && (offset >= lanes || offset + lanes <= 0);
                    EXPECT_EQ (expected, optimizer.commonSubexpressionElimination (fn));
                    EXPECT_EQ (expected ? (integer ? YdspIrOp::movI : YdspIrOp::movF) : load, insts.back().op);
                    if (expected)
                        EXPECT_EQ (1, insts.back().a);
                }
}

TEST (YdspOptimizerTests, ArrayForwardingUsesConstantRangesAndExactLaneShapes)
{
    for (const auto type : { YdspValueType::float32Type, YdspValueType::float64Type,
                             YdspValueType::int32Type, YdspValueType::int64Type })
        for (const int lanes : { 1, 4, 8 })
            for (const int offset : { 0, 1, 4, 8 })
            {
                SCOPED_TRACE (::testing::Message() << "type=" << static_cast<int> (type)
                                                  << ", lanes=" << lanes << ", offset=" << offset);
                const bool integer = type == YdspValueType::int32Type || type == YdspValueType::int64Type;
                const auto load = integer ? YdspIrOp::loadStateArrayI : YdspIrOp::loadStateArrayF;
                const auto store = integer ? YdspIrOp::storeStateArrayI : YdspIrOp::storeStateArrayF;
                YdspIrFunction fn;
                fn.valueTypes = { YdspValueType::int32Type, YdspValueType::int32Type,
                                  type, type, type, YdspValueType::int32Type };
                fn.valueLanes = { 1, 1, lanes, lanes, lanes, 1 };
                fn.blocks.resize (1);
                fn.blocks[0].insts = {
                    { YdspIrOp::constI, 0, -1, -1, -1, -1, 0.0, 0 },
                    { YdspIrOp::constI, 1, -1, -1, -1, -1, 0.0, offset },
                    { YdspIrOp::constI, 5, -1, -1, -1, -1, 0.0, 0 },
                    { load, 2, 0, -1, -1, 32 },
                    { load, 3, 0, -1, -1, 64 },
                    { store, -1, 0, 2, -1, 0 },
                    { store, -1, 1, 3, -1, 0 },
                    { load, 4, 5, -1, -1, 0 }
                };
                YdspDiagnostics diagnostics;
                YdspOptimizer optimizer (diagnostics);
                const bool expected = offset == 0 || offset >= lanes;
                EXPECT_EQ (expected, optimizer.storeToLoadForwarding (fn));
                const auto& result = fn.blocks[0].insts.back();
                EXPECT_EQ (expected ? (integer ? YdspIrOp::movI : YdspIrOp::movF) : load, result.op);
                if (expected)
                    EXPECT_EQ (offset == 0 ? 3 : 2, result.a);
                EXPECT_EQ (lanes, fn.laneCountOf (result.result));
            }
}

TEST (YdspOptimizerTests, ArrayForwardingRejectsWidthTypeAndRedefinitionHazards)
{
    for (const int hazard : { 0, 1, 2, 3, 4, 5 })
    {
        SCOPED_TRACE (hazard);
        YdspIrFunction fn;
        fn.valueTypes = { YdspValueType::int32Type, YdspValueType::float32Type, YdspValueType::float32Type };
        fn.valueLanes = { 1, 4, 4 };
        fn.blocks.resize (1);
        auto& insts = fn.blocks[0].insts;
        insts = {
            { YdspIrOp::constI, 0, -1, -1, -1, -1, 0.0, 0 },
            { YdspIrOp::loadStateArrayF, 1, 0, -1, -1, 16 },
            { YdspIrOp::storeStateArrayF, -1, 0, 1, -1, 0 }
        };
        if (hazard == 0)
            fn.valueLanes[2] = 1;
        else if (hazard == 1)
            fn.valueTypes[2] = YdspValueType::float64Type;
        else if (hazard == 2)
            insts.push_back ({ YdspIrOp::constI, 0, -1, -1, -1, -1, 0.0, 1 });
        else if (hazard == 3)
            insts.push_back ({ YdspIrOp::loadStateArrayF, 1, 0, -1, -1, 32 });
        else if (hazard == 4)
            insts.push_back ({ YdspIrOp::storeStateArrayF, -1, 0, 1, -1, 1 });
        else
            insts.push_back ({ YdspIrOp::emitEvent });
        insts.push_back ({ YdspIrOp::loadStateArrayF, 2, 0, -1, -1, 0 });
        YdspDiagnostics diagnostics;
        YdspOptimizer optimizer (diagnostics);
        EXPECT_FALSE (optimizer.storeToLoadForwarding (fn));
        EXPECT_EQ (YdspIrOp::loadStateArrayF, insts.back().op);
    }
}

TEST (YdspOptimizerTests, DoesNotForwardTheDelayRingRead)
{
    YdspDiagnostics diagnostics;

    // `@` writes the ring at the write pointer and reads it one slot later, so
    // the two indices differ and the read must not be forwarded - that would
    // turn the delay into a pass-through.
    auto ir = buildIr (R"YDSP(
        processor P { input stream in; output stream out; process { out = in @ 6; } }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    const auto& fn = *ir->kernels[0];

    EXPECT_EQ (1, countInst (fn, YdspIrOp::loadStateArrayF));
    EXPECT_EQ (1, countInst (fn, YdspIrOp::storeStateArrayF));
}

TEST (YdspOptimizerTests, PromotesScalarStateOutOfTheSampleLoop)
{
    YdspDiagnostics diagnostics;

    auto ir = buildIr (R"YDSP(
        processor OnePole {
            input stream in;
            output stream out;
            state float z;
            process { z = z * 0.5 + in * 0.5; out = z; }
        }
        graph G { input stream x; output stream y; node p = OnePole; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    const auto& fn = *ir->kernels[0];
    ASSERT_FALSE (fn.blocks.empty());

    const auto countIn = [] (const YdspIrBlock& block, YdspIrOp op)
    {
        return static_cast<int> (std::count_if (block.insts.begin(), block.insts.end(), [op] (const YdspIrInst& inst)
        {
            return inst.op == op;
        }));
    };

    // The load belongs to the prologue and the store to the epilogue (the last
    // block); the per-sample body in between must touch neither.
    EXPECT_EQ (1, countIn (fn.blocks.front(), YdspIrOp::loadStateF));
    EXPECT_EQ (1, countIn (fn.blocks.back(), YdspIrOp::storeStateF));

    for (size_t i = 1; i + 1 < fn.blocks.size(); ++i)
    {
        EXPECT_EQ (0, countIn (fn.blocks[i], YdspIrOp::loadStateF)) << "block " << i;
        EXPECT_EQ (0, countIn (fn.blocks[i], YdspIrOp::storeStateF)) << "block " << i;
    }
}

TEST (YdspOptimizerTests, LowersFloat64AndInt64Values)
{
    YdspDiagnostics diagnostics;

    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float64 z;
            state int64 wp;
            process {
                float64 d = 0.5;
                int64 j = 2;
                float32 f = 0.25;
                z = z + d;
                wp = wp + j;
                out = in + f;
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    const auto& fn = *ir->kernels[0];

    // Per-width state layout: one f64 scalar and one i64 scalar.
    EXPECT_EQ (1, fn.float64Scalars);
    EXPECT_EQ (1, fn.int64Scalars);
    EXPECT_EQ (0, fn.float32Scalars);
    EXPECT_EQ (0, fn.int32Scalars);

    bool sawF32 = false, sawF64 = false, sawI32 = false, sawI64 = false;

    for (const auto& block : fn.blocks)
        for (const auto& inst : block.insts)
        {
            if (inst.op == YdspIrOp::constF)
            {
                if (fn.valueTypes[static_cast<size_t> (inst.result)] == YdspValueType::float64Type)
                    sawF64 = true;
                if (fn.valueTypes[static_cast<size_t> (inst.result)] == YdspValueType::float32Type)
                    sawF32 = true;
            }

            if (inst.op == YdspIrOp::constI)
            {
                if (fn.valueTypes[static_cast<size_t> (inst.result)] == YdspValueType::int64Type)
                    sawI64 = true;
                if (fn.valueTypes[static_cast<size_t> (inst.result)] == YdspValueType::int32Type)
                    sawI32 = true;
            }
        }

    EXPECT_TRUE (sawF64);
    EXPECT_TRUE (sawI64);
    EXPECT_TRUE (sawF32);
    EXPECT_TRUE (sawI32);

    // The f64 scalar state is loaded as a float64-typed value.
    bool sawF64Load = false;

    for (const auto& block : fn.blocks)
        for (const auto& inst : block.insts)
            if (inst.op == YdspIrOp::loadStateF && inst.result >= 0
                && fn.valueTypes[static_cast<size_t> (inst.result)] == YdspValueType::float64Type)
                sawF64Load = true;

    EXPECT_TRUE (sawF64Load);
}

TEST (YdspOptimizerTests, KeepsFloat64StateArraysSeparate)
{
    YdspDiagnostics diagnostics;

    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float64 mem[8];
            process block {
                for i in 0..blockSize { out[i] = float32(mem[i]); }
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    const auto& fn = *ir->kernels[0];
    EXPECT_EQ (8, fn.float64ArrayElements);
    EXPECT_EQ (0, fn.float32ArrayElements);
    EXPECT_EQ (0, fn.int64ArrayElements);
}

TEST (YdspOptimizerTests, CopyPropagationDoesNotClobberDelayWritePointerSlots)
{
    YdspDiagnostics diagnostics;

    auto ir = buildIr (R"YDSP(
        processor ReverbLike {
            input stream in;
            output stream out;

            input parameter float mix = 0.3;
            input parameter float feedback = 0.7;
            input parameter float damping = 0.5;

            state float c1; state float c2; state float c3; state float c4;
            state float c5; state float c6; state float c7; state float c8;
            state float l1; state float l2; state float l3; state float l4;
            state float l5; state float l6; state float l7; state float l8;

            process {
                let d1 = c1 @ 10;  l1 = l1 * damping + d1 * (1.0 - damping);  c1 = l1 * feedback + in;
                let d2 = c2 @ 11;  l2 = l2 * damping + d2 * (1.0 - damping);  c2 = l2 * feedback + in;
                let d3 = c3 @ 12;  l3 = l3 * damping + d3 * (1.0 - damping);  c3 = l3 * feedback + in;
                let d4 = c4 @ 13;  l4 = l4 * damping + d4 * (1.0 - damping);  c4 = l4 * feedback + in;
                let d5 = c5 @ 14;  l5 = l5 * damping + d5 * (1.0 - damping);  c5 = l5 * feedback + in;
                let d6 = c6 @ 15;  l6 = l6 * damping + d6 * (1.0 - damping);  c6 = l6 * feedback + in;
                let d7 = c7 @ 16;  l7 = l7 * damping + d7 * (1.0 - damping);  c7 = l7 * feedback + in;
                let d8 = c8 @ 17;  l8 = l8 * damping + d8 * (1.0 - damping);  c8 = l8 * feedback + in;
                let d9 = c1 @ 18;  c1 = l1 * feedback + in;
                let d10 = c2 @ 19; c2 = l2 * feedback + in;
                let d11 = c3 @ 20; c3 = l3 * feedback + in;
                let d12 = c4 @ 21; c4 = l4 * feedback + in;
                out = (d1 + d2 + d3 + d4 + d5 + d6 + d7 + d8 + d9 + d10 + d11 + d12) * mix;
            }
        }
        graph G { input stream x; output stream y; node p = ReverbLike; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    const auto& fn = *ir->kernels[0];

    std::vector<int> wpLoadSlots;
    std::vector<int> wpStoreSlots;

    for (const auto& block : fn.blocks)
    {
        for (const auto& inst : block.insts)
        {
            if (inst.op == YdspIrOp::loadStateI)
                wpLoadSlots.push_back (inst.a);

            if (inst.op == YdspIrOp::storeStateI)
                wpStoreSlots.push_back (inst.memIndex);
        }
    }

    EXPECT_EQ (12u, wpLoadSlots.size());
    EXPECT_EQ (12u, wpStoreSlots.size());

    // Every write-pointer load must stay within the int32 scalar segment...
    for (const auto slot : wpLoadSlots)
        EXPECT_LT (slot, fn.int32Scalars) << "write-pointer load addressed slot " << slot;

    // ... and must pair up with the matching store (same slot).
    for (const auto slot : wpLoadSlots)
        EXPECT_NE (wpStoreSlots.end(), std::find (wpStoreSlots.begin(), wpStoreSlots.end(), slot))
            << "no write-pointer store for load slot " << slot;
}

//==============================================================================
// Event-handler lowering
//==============================================================================

namespace
{

const YdspIrFunction* findEventHandler (const YdspIrProgram& ir, const char* name)
{
    for (const auto& fn : ir.eventHandlers)
        if (fn->name == name)
            return fn.get();

    return nullptr;
}

/** Collects the byte offsets carried by every event-field load of one opcode. */
std::vector<int> eventFieldOffsets (const YdspIrFunction& fn, YdspIrOp op)
{
    std::vector<int> offsets;

    for (const auto& block : fn.blocks)
        for (const auto& inst : block.insts)
            if (inst.op == op)
                offsets.push_back (inst.memIndex);

    return offsets;
}

constexpr const char* eventShapeIrSource = R"YDSP(
    processor Voice {
        output stream out;
        input event midi;
        state float f;
        state int i;
        event midi (e: noteOn)        { f = e.pitch + e.velocity; if (e.isLegato) { f = 0.0; } }
        event midi (e: pitchBend)     { f = e.bendSemitones; }
        event midi (e: controlChange) { i = e.control; f = e.value; }
        process { out = f; }
    }
    graph G { input event midi; output stream y; node v = Voice; connection { midi -> v.midi; v.out -> y; } }
)YDSP";

} // namespace

TEST (YdspOptimizerTests, LowersEventFieldsToOffsetCarryingLoads)
{
    YdspDiagnostics diagnostics;

    auto ir = buildIr (eventShapeIrSource, diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    const auto* noteOn = findEventHandler (*ir, "Voice.noteOn");
    ASSERT_NE (nullptr, noteOn);

    // `.pitch` and `.velocity` are float loads at their ABI offsets, and
    // `.isLegato` is an int load of the flags word (no dedicated opcode).
    const auto noteOnFloats = eventFieldOffsets (*noteOn, YdspIrOp::loadEventFieldF);
    ASSERT_EQ (2u, noteOnFloats.size());
    EXPECT_EQ (static_cast<int> (offsetof (YdspEventContext, pitch)), noteOnFloats[0]);
    EXPECT_EQ (static_cast<int> (offsetof (YdspEventContext, velocity)), noteOnFloats[1]);

    const auto noteOnInts = eventFieldOffsets (*noteOn, YdspIrOp::loadEventFieldI);
    ASSERT_EQ (1u, noteOnInts.size());
    EXPECT_EQ (static_cast<int> (offsetof (YdspEventContext, flags)), noteOnInts[0]);

    // `.isLegato` masks bit 0 and compares against zero.
    EXPECT_EQ (1, countInst (*noteOn, YdspIrOp::andI));
    EXPECT_EQ (1, countInst (*noteOn, YdspIrOp::neI));

    const auto* pitchBend = findEventHandler (*ir, "Voice.pitchBend");
    ASSERT_NE (nullptr, pitchBend);

    const auto bendFloats = eventFieldOffsets (*pitchBend, YdspIrOp::loadEventFieldF);
    ASSERT_EQ (1u, bendFloats.size());
    EXPECT_EQ (static_cast<int> (offsetof (YdspEventContext, bend)), bendFloats[0]);

    const auto* controlChange = findEventHandler (*ir, "Voice.controlChange");
    ASSERT_NE (nullptr, controlChange);

    const auto controlInts = eventFieldOffsets (*controlChange, YdspIrOp::loadEventFieldI);
    ASSERT_EQ (1u, controlInts.size());
    EXPECT_EQ (static_cast<int> (offsetof (YdspEventContext, index)), controlInts[0]);

    const auto controlFloats = eventFieldOffsets (*controlChange, YdspIrOp::loadEventFieldF);
    ASSERT_EQ (1u, controlFloats.size());
    EXPECT_EQ (static_cast<int> (offsetof (YdspEventContext, value)), controlFloats[0]);
}

//==============================================================================
// Output-event ('emit') lowering
//==============================================================================

namespace
{

int storeEventFieldValueFor (const YdspIrFunction& fn, YdspIrOp storeOp, int byteOffset)
{
    for (const auto& block : fn.blocks)
        for (const auto& inst : block.insts)
            if (inst.op == storeOp && inst.memIndex == byteOffset)
                return inst.a;

    return -1;
}

bool isZeroConst (const YdspIrFunction& fn, int valueId)
{
    for (const auto& block : fn.blocks)
        for (const auto& inst : block.insts)
            if (inst.result == valueId)
                return (inst.op == YdspIrOp::constF && inst.fvalue == 0.0)
                    || (inst.op == YdspIrOp::constI && inst.ivalue == 0)
                    || (inst.op == YdspIrOp::constB && ! inst.bvalue);

    return false;
}

bool isDefinedByOp (const YdspIrFunction& fn, int valueId, YdspIrOp op)
{
    for (const auto& block : fn.blocks)
        for (const auto& inst : block.insts)
            if (inst.result == valueId)
                return inst.op == op;

    return false;
}

} // namespace

TEST (YdspOptimizerTests, EmitZeroFillsFieldsOmittedFromTheEmitCall)
{
    YdspDiagnostics diagnostics;

    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            output event noteOn;
            process {
                emit noteOn (pitch: in) -> noteOn;
                out = in;
            }
        }
        graph G { input stream x; output stream y; output event noteOn; node p = P; connection { x -> p.in; p.out -> y; p.noteOn -> noteOn; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    ASSERT_EQ (1u, ir->kernels.size());

    const auto& fn = *ir->kernels[0];

    // Only pitch is given. Every other field must still be staged as zero.
    EXPECT_EQ (3, countInst (fn, YdspIrOp::storeEventFieldF));
    EXPECT_EQ (3, countInst (fn, YdspIrOp::storeEventFieldI));
    EXPECT_EQ (1, countInst (fn, YdspIrOp::emitEvent));

    const auto pitchOffset = static_cast<int> (offsetof (YdspEventContext, pitch));
    const auto velocityOffset = static_cast<int> (offsetof (YdspEventContext, velocity));
    const auto bendOffset = static_cast<int> (offsetof (YdspEventContext, bend));
    const auto flagsOffset = static_cast<int> (offsetof (YdspEventContext, flags));
    const auto channelOffset = static_cast<int> (offsetof (YdspEventContext, channel));
    const auto noteIdValue = storeEventFieldValueFor (fn, YdspIrOp::storeEventFieldI, offsetof (YdspEventContext, index));
    ASSERT_GE (noteIdValue, 0);
    EXPECT_TRUE (isZeroConst (fn, noteIdValue));

    const auto pitchValue = storeEventFieldValueFor (fn, YdspIrOp::storeEventFieldF, pitchOffset);
    ASSERT_GE (pitchValue, 0);
    EXPECT_TRUE (isDefinedByOp (fn, pitchValue, YdspIrOp::loadInput)) << "pitch was given and must come from the real expression, not a zero-fill";

    const auto velocityValue = storeEventFieldValueFor (fn, YdspIrOp::storeEventFieldF, velocityOffset);
    ASSERT_GE (velocityValue, 0);
    EXPECT_TRUE (isZeroConst (fn, velocityValue)) << "velocity was omitted and must be zero-filled";

    const auto bendValue = storeEventFieldValueFor (fn, YdspIrOp::storeEventFieldF, bendOffset);
    ASSERT_GE (bendValue, 0);
    EXPECT_TRUE (isZeroConst (fn, bendValue)) << "bendSemitones was omitted and must be zero-filled";

    const auto flagsValue = storeEventFieldValueFor (fn, YdspIrOp::storeEventFieldI, flagsOffset);
    ASSERT_GE (flagsValue, 0);
    EXPECT_TRUE (isZeroConst (fn, flagsValue)) << "isLegato was omitted and must be zero-filled";

    const auto channelValue = storeEventFieldValueFor (fn, YdspIrOp::storeEventFieldI, channelOffset);
    ASSERT_GE (channelValue, 0);
    EXPECT_TRUE (isZeroConst (fn, channelValue)) << "channel was omitted and must be zero-filled";
}

//==============================================================================
// Parameter smoothing
//==============================================================================

TEST (YdspOptimizerTests, HoistsSmoothCoefficientOutOfSampleLoop)
{
    YdspDiagnostics diagnostics;

    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float gain = 0.5;
            process { out = in * smooth (gain, 0.02); }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    ASSERT_EQ (1u, ir->kernels.size());

    const auto& fn = *ir->kernels[0];

    // The whole coefficient chain (1 - exp (-samplePeriod / tau)) depends only
    // on sampleRate and a literal, so it must be hoisted into the entry block
    // and paid once per kernel invocation rather than once per sample. This is
    // the performance claim behind smooth() being one lerp per sample.
    int entryExpF = 0;

    for (const auto& inst : fn.blocks[0].insts)
        if (inst.op == YdspIrOp::expF)
            ++entryExpF;

    EXPECT_EQ (1, entryExpF);
    EXPECT_EQ (1, countInst (fn, YdspIrOp::expF));

    // The per-sample work is the lerp plus the snap compare/select.
    EXPECT_EQ (1, countInst (fn, YdspIrOp::lerpF));
    EXPECT_EQ (1, countInst (fn, YdspIrOp::selectB));
    EXPECT_EQ (1, countInst (fn, YdspIrOp::eqF));
}

TEST (YdspOptimizerTests, SmoothingAnnotationLowersIdenticallyToExplicitSmoothLocal)
{
    YdspDiagnostics sugarDiagnostics;

    auto sugar = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float gain = 0.5 [[ smoothing: 0.02 ]];
            process { out = in * gain; }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                          sugarDiagnostics);

    YdspDiagnostics explicitDiagnostics;

    auto explicitForm = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float gain = 0.5;
            process {
                float gainSmoothed = smooth (gain, 0.02);
                out = in * gainSmoothed;
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                                 explicitDiagnostics);

    ASSERT_FALSE (sugarDiagnostics.hasErrors()) << sugarDiagnostics.toString();
    ASSERT_FALSE (explicitDiagnostics.hasErrors()) << explicitDiagnostics.toString();
    ASSERT_NE (nullptr, sugar);
    ASSERT_NE (nullptr, explicitForm);

    // `[[ smoothing: t ]]` emits literally `smooth (param, t)`, so the two
    // forms must produce the same opcodes against the same state slots. Value
    // ids are deliberately not compared: they are an emission-order artifact,
    // not part of what the sugar promises. YdspJitGraphTests'
    // SmoothIntrinsicMatchesSmoothingAnnotation pins the observable property
    // (identical output samples).
    ASSERT_EQ (sugar->kernels.size(), explicitForm->kernels.size());

    const auto& a = *sugar->kernels[0];
    const auto& b = *explicitForm->kernels[0];

    EXPECT_EQ (a.float32Scalars, b.float32Scalars);
    EXPECT_EQ (a.int32Scalars, b.int32Scalars);

    ASSERT_EQ (a.blocks.size(), b.blocks.size());

    for (size_t block = 0; block < a.blocks.size(); ++block)
    {
        const auto& lhs = a.blocks[block].insts;
        const auto& rhs = b.blocks[block].insts;

        ASSERT_EQ (lhs.size(), rhs.size()) << "block " << block;

        for (size_t i = 0; i < lhs.size(); ++i)
        {
            EXPECT_EQ (lhs[i].op, rhs[i].op) << "block " << block << " inst " << i;
            EXPECT_EQ (lhs[i].memIndex, rhs[i].memIndex) << "block " << block << " inst " << i;
        }
    }
}

TEST (YdspOptimizerTests, SmoothAllocatesOneHiddenSlotPairPerCallSite)
{
    YdspDiagnostics diagnostics;

    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float gain = 0.5;
            input parameter float pan = 0.5;
            process { out = in * smooth (gain, 0.02) * smooth (pan, 0.05); }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    const auto& fn = *ir->kernels[0];

    // The scalar layout counts only declared `state`, and this processor has
    // none, so every slot here is a smoother's: two float slots (the running
    // values) and two int slots (the primed flags).
    EXPECT_EQ (2, fn.float32Scalars);
    EXPECT_EQ (2, fn.int32Scalars);
    EXPECT_EQ (2, countInst (fn, YdspIrOp::lerpF));
    EXPECT_EQ (2, countInst (fn, YdspIrOp::loadStateF));
    EXPECT_EQ (2, countInst (fn, YdspIrOp::storeStateF));
    EXPECT_EQ (2, countInst (fn, YdspIrOp::loadStateI));
    EXPECT_EQ (2, countInst (fn, YdspIrOp::storeStateI));
}

//==============================================================================
// Parameter hoisting
//==============================================================================

TEST (YdspOptimizerTests, ParameterDerivedCoefficientIsHoistedOutOfSampleLoop)
{
    YdspDiagnostics diagnostics;

    // Parameters are sampled once per kernel invocation - the builder loads
    // them in the prologue, and automation is applied *between* invocations
    // because the runtime splits the block at each event offset. So a
    // coefficient built only from parameters is loop-invariant and its exp is
    // paid once per (sub-)block, which is what lets a patch compute a filter
    // coefficient straight from a parameter without per-sample cost. Both the
    // smoothing docs and the Analog Saw / Pulse Bass patches rely on this.
    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float cutoff = 400.0;
            state float z1;
            process {
                float k = 1.0 - exp (-6.283185307 * cutoff / sampleRate);
                z1 = z1 + k * (in - z1);
                out = z1;
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    const auto& fn = *ir->kernels[0];

    bool paramLoadInEntry = false;
    bool coefficientInEntry = false;

    for (const auto& inst : fn.blocks[0].insts)
    {
        if (inst.op == YdspIrOp::loadParam)
            paramLoadInEntry = true;

        if (inst.op == YdspIrOp::expF)
            coefficientInEntry = true;
    }

    EXPECT_TRUE (paramLoadInEntry);
    EXPECT_TRUE (coefficientInEntry);
    EXPECT_EQ (1, countInst (fn, YdspIrOp::loadParam));
    EXPECT_EQ (1, countInst (fn, YdspIrOp::expF));

    // The recurrence itself must stay in the loop: z1 is updated per sample.
    int loopStores = 0;

    for (size_t block = 1; block < fn.blocks.size(); ++block)
        for (const auto& inst : fn.blocks[block].insts)
            if (inst.op == YdspIrOp::storeStateF)
                ++loopStores;

    EXPECT_GT (loopStores, 0);
}

//==============================================================================
// The [[ role: voiceActivity ]] flag's resolved byte offset.

TEST (YdspOptimizerTests, ResolvesActivityByteOffsetPastHiddenSlots)
{
    YdspDiagnostics diagnostics;

    // Two declared f32 scalars, then a ' and a smooth() - both of which
    // allocate hidden f32 slots *past* the declared layout and so push the i32
    // region base out. A naive `declaredFloat32Scalars * 4` would land on the
    // wrong slot; the offset must be computed off the kernel's final counts.
    auto ir = buildIr (R"YDSP(
        processor V {
            input stream in;
            output stream out;
            input event midi;
            state float env;
            state float z;
            state int other;
            state int active [[ role: voiceActivity ]];
            event midi (e: noteOn) { env = e.velocity; active = 1; }
            process {
                other = other + 1;
                env = env * 0.999;
                active = select (env < 0.000001, 0, 1);
                z = in;
                out = smooth (env, 0.003) * z';
            }
        }
        graph G { input stream x; input event midi; output stream y; node v = V[4]; connection { x -> v.in; midi -> v.midi; v.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    ASSERT_FALSE (ir->kernels.empty());

    const auto& fn = *ir->kernels[0];

    // The hidden slots really are there: more f32 scalars than the two declared.
    EXPECT_GT (fn.float32Scalars, 2);

    // Hidden i32 slots are appended past the declared ones too, so this is a
    // lower bound rather than an equality.
    EXPECT_GE (fn.int32Scalars, 2);

    // `active` is the second *declared* i32 scalar - declared slots come first
    // within the region - and the i32 region starts after *every* f32 scalar,
    // hidden ones included.
    EXPECT_EQ (fn.float32Scalars * 4 + 4, fn.activityByteOffset);

    // ... and it lands inside the scalar segment.
    EXPECT_LT (static_cast<size_t> (fn.activityByteOffset), fn.stateScalarSize());
}

TEST (YdspOptimizerTests, LeavesActivityByteOffsetUnsetWithoutTheAnnotation)
{
    YdspDiagnostics diagnostics;

    auto ir = buildIr (R"YDSP(
        processor V {
            output stream out;
            input event midi;
            state float env;
            state int active;
            event midi (e: noteOn) { env = e.velocity; active = 1; }
            process { out = env * float (active); }
        }
        graph G { input event midi; output stream y; node v = V[4]; connection { midi -> v.midi; v.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    ASSERT_FALSE (ir->kernels.empty());

    EXPECT_EQ (-1, ir->kernels[0]->activityByteOffset);
}

//==============================================================================
// Full unroll of constant-trip-count loops
//==============================================================================

namespace
{

/** buildIr with the unroller switched on, as the compiler runs it natively. */
std::unique_ptr<YdspIrProgram> buildUnrolledIr (StringRef source, YdspDiagnostics& diagnostics)
{
    YdspLexer lexer (source, diagnostics);
    auto tokens = lexer.tokenize();

    YdspParser parser (std::move (tokens), diagnostics);
    auto program = parser.parseProgram();
    if (program == nullptr)
        return nullptr;

    YdspSemanticAnalyzer analyzer (diagnostics);
    auto analyzed = analyzer.analyze (std::move (program));
    if (analyzed == nullptr)
        return nullptr;

    YdspOptimizer optimizer (diagnostics);
    optimizer.setUnrollingEnabled (true);

    return optimizer.build (*analyzed);
}

/** buildIr with the native transforms on, optionally including the split. */
std::unique_ptr<YdspIrProgram> buildNativeIr (StringRef source, YdspDiagnostics& diagnostics, bool splitReductions)
{
    YdspLexer lexer (source, diagnostics);
    auto tokens = lexer.tokenize();

    YdspParser parser (std::move (tokens), diagnostics);
    auto program = parser.parseProgram();
    if (program == nullptr)
        return nullptr;

    YdspSemanticAnalyzer analyzer (diagnostics);
    auto analyzed = analyzer.analyze (std::move (program));
    if (analyzed == nullptr)
        return nullptr;

    YdspOptimizer optimizer (diagnostics);
    optimizer.setVectorizationEnabled (true);
    optimizer.setUnrollingEnabled (true);
    optimizer.setFastMath (true);
    optimizer.setReductionSplittingEnabled (splitReductions);

    return optimizer.build (*analyzed);
}

/** A bank whose 8 modes widen to two lanes' worth of copies and accumulate. */
constexpr auto accumulatingBankSource = R"YDSP(
    processor P {
        input stream in;
        output stream out;
        state float z[16];
        process {
            float sum = 0.0;
            for i in 0..16 {
                z[i] = z[i] * 0.9 + in;
                sum = sum + z[i];
            }
            out = sum;
        }
    }
    graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
)YDSP";

/** The `for` loop of a single-processor patch, i.e. not the sample loop. */
const YdspIrLoop* innerLoop (const YdspIrFunction& fn)
{
    for (const auto& loop : fn.loops)
        if (loop.bound.kind == YdspLoopBoundKind::constant)
            return &loop;

    return nullptr;
}

} // namespace

TEST (YdspOptimizerTests, FullyUnrollsAConstantTripCountLoop)
{
    YdspDiagnostics diagnostics;

    auto ir = buildUnrolledIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[4];
            process {
                for i in 0..4 { z[i] = z[i] * 0.5 + in; }
                out = z[0];
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                               diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    ASSERT_FALSE (ir->kernels.empty());

    const auto& fn = *ir->kernels[0];
    const auto* loop = innerLoop (fn);

    ASSERT_NE (nullptr, loop);
    EXPECT_TRUE (loop->unrolled);

    // The header and the body are what the loop was; both are emptied and left
    // falling through, so no block index moved.
    EXPECT_TRUE (fn.blocks[static_cast<size_t> (loop->headerBlock)].insts.empty());
    EXPECT_TRUE (fn.blocks[static_cast<size_t> (loop->headerBlock + 1)].insts.empty());
    EXPECT_EQ (YdspIrTerm::fallthrough, fn.blocks[static_cast<size_t> (loop->headerBlock)].term);
    EXPECT_EQ (YdspIrTerm::fallthrough, fn.blocks[static_cast<size_t> (loop->headerBlock + 1)].term);

    // Four copies of the body: four element loads rather than one.
    EXPECT_EQ (4, countInst (fn, YdspIrOp::storeStateArrayF));

    // ... and the worst-case iteration count the report reads is untouched, so
    // "how many iterations could this run" still answers 4 rather than 1.
    EXPECT_EQ (4, loop->bound.constant);
}

TEST (YdspOptimizerTests, HalvesAWidenedAccumulator)
{
    YdspDiagnostics rolledUpDiagnostics, splitDiagnostics;

    auto single = buildNativeIr (accumulatingBankSource, rolledUpDiagnostics, false);
    auto split = buildNativeIr (accumulatingBankSource, splitDiagnostics, true);

    ASSERT_FALSE (rolledUpDiagnostics.hasErrors()) << rolledUpDiagnostics.toString();
    ASSERT_FALSE (splitDiagnostics.hasErrors()) << splitDiagnostics.toString();
    ASSERT_NE (nullptr, single);
    ASSERT_NE (nullptr, split);

    const auto& singleFn = *single->kernels[0];
    const auto& splitFn = *split->kernels[0];

    ASSERT_TRUE (singleFn.vectorized) << "the split only ever applies to a widened accumulator";
    ASSERT_TRUE (splitFn.vectorized);

    // The balanced tree over a 4-link chain adds five vector values: the
    // pre-chain accumulator snapshot and four internal pair sums (leaves = 5,
    // depth 2). No addend is written again, so none needs a snapshot.
    ASSERT_EQ (singleFn.valueTypes.size() + 5, splitFn.valueTypes.size());
    EXPECT_EQ (YdspVectorizer::vectorWidth, splitFn.laneCountOf (static_cast<int> (splitFn.valueTypes.size()) - 1));

    // The add count is unchanged: the four serial chain adds become the four
    // tree adds.
    EXPECT_EQ (countInst (singleFn, YdspIrOp::addF), countInst (splitFn, YdspIrOp::addF));

    // Still one horizontal fold: the tree is built before it, not beside it.
    EXPECT_EQ (countInst (singleFn, YdspIrOp::vreduceAddF), countInst (splitFn, YdspIrOp::vreduceAddF));
    EXPECT_EQ (1, countInst (splitFn, YdspIrOp::vreduceAddF));
}

TEST (YdspOptimizerTests, HalvesALongAccumulatorRepeatedly)
{
    YdspDiagnostics singleDiagnostics, splitDiagnostics;

    // 32 modes over four lanes is eight links. The balanced tree adds nine
    // vector values for that chain: the pre-chain accumulator snapshot and
    // eight internal pair sums (leaves = 9).
    constexpr auto source = R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[32];
            process {
                float sum = 0.0;
                for i in 0..32 {
                    z[i] = z[i] * 0.5 + in;
                    sum = sum + z[i];
                }
                out = sum;
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP";

    auto single = buildNativeIr (source, singleDiagnostics, false);
    auto split = buildNativeIr (source, splitDiagnostics, true);

    ASSERT_FALSE (singleDiagnostics.hasErrors()) << singleDiagnostics.toString();
    ASSERT_FALSE (splitDiagnostics.hasErrors()) << splitDiagnostics.toString();
    ASSERT_NE (nullptr, single);
    ASSERT_NE (nullptr, split);

    ASSERT_TRUE (single->kernels[0]->vectorized);

    EXPECT_EQ (single->kernels[0]->valueTypes.size() + 9, split->kernels[0]->valueTypes.size());

    EXPECT_EQ (1, countInst (*split->kernels[0], YdspIrOp::vreduceAddF));
}

TEST (YdspOptimizerTests, LeavesAScalarAccumulatorAlone)
{
    YdspDiagnostics plainDiagnostics, splitDiagnostics;

    // No vectorizer, so the accumulator never becomes a widened one - and a
    // scalar sum carries no licence to be re-associated.
    const auto build = [] (YdspDiagnostics& diagnostics, bool splitReductions)
    {
        YdspLexer lexer (accumulatingBankSource, diagnostics);
        auto tokens = lexer.tokenize();

        YdspParser parser (std::move (tokens), diagnostics);
        auto program = parser.parseProgram();

        YdspSemanticAnalyzer analyzer (diagnostics);
        auto analyzed = analyzer.analyze (std::move (program));

        YdspOptimizer optimizer (diagnostics);
        optimizer.setUnrollingEnabled (true);
        optimizer.setReductionSplittingEnabled (splitReductions);

        return optimizer.build (*analyzed);
    };

    auto plain = build (plainDiagnostics, false);
    auto split = build (splitDiagnostics, true);

    ASSERT_FALSE (plainDiagnostics.hasErrors()) << plainDiagnostics.toString();
    ASSERT_FALSE (splitDiagnostics.hasErrors()) << splitDiagnostics.toString();
    ASSERT_NE (nullptr, plain);
    ASSERT_NE (nullptr, split);

    ASSERT_FALSE (plain->kernels[0]->vectorized);

    EXPECT_EQ (plain->kernels[0]->valueTypes.size(), split->kernels[0]->valueTypes.size())
        << "a scalar accumulator was re-associated";
    EXPECT_EQ (countInst (*plain->kernels[0], YdspIrOp::addF),
               countInst (*split->kernels[0], YdspIrOp::addF));
}

TEST (YdspOptimizerTests, ReportsWhetherAKernelWasUnrolled)
{
    YdspDiagnostics rolledDiagnostics, unrolledDiagnostics;

    constexpr auto source = R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[4];
            process {
                for i in 0..4 { z[i] = z[i] * 0.5 + in; }
                out = z[0];
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP";

    auto rolled = buildIr (source, rolledDiagnostics);
    auto unrolled = buildUnrolledIr (source, unrolledDiagnostics);

    ASSERT_FALSE (rolledDiagnostics.hasErrors()) << rolledDiagnostics.toString();
    ASSERT_FALSE (unrolledDiagnostics.hasErrors()) << unrolledDiagnostics.toString();
    ASSERT_NE (nullptr, rolled);
    ASSERT_NE (nullptr, unrolled);

    YdspExecutionReport rolledReport, unrolledReport;
    YdspOptimizer::buildReport (*rolled, rolledReport);
    YdspOptimizer::buildReport (*unrolled, unrolledReport);

    ASSERT_FALSE (rolledReport.getKernels().empty());
    ASSERT_FALSE (unrolledReport.getKernels().empty());

    EXPECT_FALSE (rolledReport.getKernels()[0].unrolled);
    EXPECT_TRUE (unrolledReport.getKernels()[0].unrolled);

    EXPECT_EQ (rolledReport.getKernels()[0].boundedIterationCount,
               unrolledReport.getKernels()[0].boundedIterationCount);
}

TEST (YdspOptimizerTests, LeavesARuntimeBoundLoopRolled)
{
    YdspDiagnostics diagnostics;

    auto ir = buildUnrolledIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process block {
                for i in 0..blockSize { out[i] = in[i] * 0.5; }
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                               diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    ASSERT_FALSE (ir->kernels.empty());

    const auto& fn = *ir->kernels[0];

    ASSERT_FALSE (fn.loops.empty());

    for (const auto& loop : fn.loops)
        EXPECT_FALSE (loop.unrolled) << "a loop with no constant trip count was unrolled";
}

TEST (YdspOptimizerTests, LeavesALoopTooLargeToUnrollRolled)
{
    YdspDiagnostics diagnostics;

    auto ir = buildUnrolledIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[32];
            process {
                float sum = 0.0;
                for i in 0..32 {
                    z[i] = z[i] * 0.9 + in * 0.1 + z[i] * z[i] * 0.01 - in * in * 0.02;
                    sum = sum + z[i] * 0.5 + z[i] * 0.25;
                }
                out = sum;
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                               diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    ASSERT_FALSE (ir->kernels.empty());

    const auto& fn = *ir->kernels[0];
    const auto* loop = innerLoop (fn);

    ASSERT_NE (nullptr, loop);
    EXPECT_FALSE (loop->unrolled);
    EXPECT_EQ (YdspIrTerm::branchIf, fn.blocks[static_cast<size_t> (loop->headerBlock)].term);
}

TEST (YdspOptimizerTests, LeavesAHighPressureScalarLoopRolled)
{
    YdspDiagnostics diagnostics;

    auto ir = buildUnrolledIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[16];
            process {
                float sum = 0.0;
                for i in 0..16 {
                    z[i] = z[i] * 0.9 + in * 0.1 + z[i] * z[i] * 0.01 - in * in * 0.02;
                    sum = sum + z[i] * 0.5 + z[i] * 0.25;
                }
                out = sum;
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                               diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    ASSERT_FALSE (ir->kernels.empty());

    const auto& fn = *ir->kernels[0];
    const auto* loop = innerLoop (fn);

    ASSERT_NE (nullptr, loop);
    EXPECT_FALSE (loop->unrolled);
    EXPECT_EQ (YdspIrTerm::branchIf, fn.blocks[static_cast<size_t> (loop->headerBlock)].term);
}

TEST (YdspOptimizerTests, LeavesAScalarLoopWithNativeCallsRolled)
{
    YdspDiagnostics diagnostics;

    auto ir = buildUnrolledIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[4];
            process {
                for i in 0..4 { z[i] = pow (abs (z[i]) + 1.0, 0.5) + in; }
                out = z[0];
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                               diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    ASSERT_FALSE (ir->kernels.empty());

    const auto& fn = *ir->kernels[0];
    const auto* loop = innerLoop (fn);

    ASSERT_NE (nullptr, loop);
    EXPECT_FALSE (loop->unrolled);
    EXPECT_EQ (YdspIrTerm::branchIf, fn.blocks[static_cast<size_t> (loop->headerBlock)].term);
}

TEST (YdspOptimizerTests, LeavesANestedLoopRolled)
{
    YdspDiagnostics diagnostics;

    auto ir = buildUnrolledIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[4];
            process {
                for i in 0..4 {
                    for j in 0..2 { z[i] = z[i] * 0.5 + in; }
                }
                out = z[0];
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                               diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    ASSERT_FALSE (ir->kernels.empty());

    const auto& fn = *ir->kernels[0];

    int unrolledCount = 0;

    for (const auto& loop : fn.loops)
        if (loop.unrolled)
            ++unrolledCount;

    EXPECT_LE (unrolledCount, 1);

    for (const auto& loop : fn.loops)
        if (loop.unrolled)
            EXPECT_EQ (2, loop.bound.constant) << "the outer loop was unrolled";
}

//==============================================================================

TEST (YdspOptimizerTests, FoldsStateWriteBackMovesIntoTheirProducers)
{
    YdspDiagnostics diagnostics;

    // Three chained per-sample scalar state updates. Each becomes a fresh
    // arithmetic result plus a `movF` write-back into the loop-carried state
    // register; the fold removes the moves so the state chain stays in
    // registers without a per-sample hop through a second register.
    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float y0;
            state float y1;
            state float y2;
            process {
                y0 = y0 + in;
                y1 = y1 * 0.5 + y0;
                y2 = y2 * 0.25 + y1;
                out = y2;
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    ASSERT_EQ (1u, ir->kernels.size());

    const auto& fn = *ir->kernels[0];

    // The integer induction update folds exactly like the float chains now: no
    // write-back move survives - each increment writes the loop-carried
    // register directly.
    EXPECT_EQ (0, countInst (fn, YdspIrOp::movF));
    EXPECT_EQ (0, countInst (fn, YdspIrOp::movI));
}

//==============================================================================
// foldStateWriteBacks validity: every IR read must resolve to a definition.
//==============================================================================

namespace
{

// Mirrors the module's isValueIdOperand: which operands hold a value id at
// all. A scalar load's first operand is a state/param slot, not a value.
bool ydspIsValueIdOperandForTest (YdspIrOp op, int operand)
{
    switch (op)
    {
        case YdspIrOp::loadParam:
        case YdspIrOp::loadParamOut:
        case YdspIrOp::loadStateF:
        case YdspIrOp::loadStateI:
            return operand != 0;

        default:
            return true;
    }
}

// True when every value-id operand and every branchIf terminator condition has
// at least one instruction anywhere in the function writing that value. A read
// with no definition is the <Reg-0>?255 asmjit renders on AArch64.
bool ydspEveryUseIsDefined (const YdspIrFunction& fn)
{
    std::vector<char> defined (fn.valueTypes.size(), 0);

    for (const auto& block : fn.blocks)
    {
        for (const auto& inst : block.insts)
        {
            if (inst.result >= 0 && static_cast<size_t> (inst.result) < defined.size())
                defined[static_cast<size_t> (inst.result)] = 1;
        }
    }

    const auto isDefined = [&defined, &fn] (int value)
    {
        if (value < 0)
            return true;

        const auto index = static_cast<size_t> (value);

        return index < fn.valueTypes.size() && index < defined.size() && defined[index] != 0;
    };

    for (const auto& block : fn.blocks)
    {
        for (const auto& inst : block.insts)
        {
            if (ydspIsValueIdOperandForTest (inst.op, 0) && ! isDefined (inst.a))
                return false;

            if (ydspIsValueIdOperandForTest (inst.op, 1) && ! isDefined (inst.b))
                return false;

            if (ydspIsValueIdOperandForTest (inst.op, 2) && ! isDefined (inst.c))
                return false;
        }

        if (block.term == YdspIrTerm::branchIf && ! isDefined (block.termCond))
            return false;
    }

    return true;
}

YdspIrInst ydspInst (YdspIrOp op, int result, int a = -1, int b = -1, int c = -1)
{
    YdspIrInst inst;
    inst.op = op;
    inst.result = result;
    inst.a = a;
    inst.b = b;
    inst.c = c;
    return inst;
}

} // namespace

TEST (YdspOptimizerTests, ConstantFoldingUnsignedBoundsRejectsNegativeIndices)
{
    for (const auto type : { YdspValueType::int32Type, YdspValueType::int64Type })
        for (const int64_t index : { int64_t { -2147483648 }, int64_t { -1 }, int64_t { 0 }, int64_t { 7 }, int64_t { 8 }, int64_t { 2147483647 } })
        {
            YdspDiagnostics diagnostics;
            YdspOptimizer optimizer (diagnostics);
            YdspIrFunction fn;
            fn.valueTypes = { type, type, YdspValueType::boolType };
            YdspIrBlock block;
            block.insts = { ydspInst (YdspIrOp::constI, 0), ydspInst (YdspIrOp::constI, 1), ydspInst (YdspIrOp::ltUI, 2, 0, 1) };
            block.insts[0].ivalue = index;
            block.insts[1].ivalue = 8;
            fn.blocks.push_back (std::move (block));
            EXPECT_TRUE (optimizer.constantFolding (fn));
            EXPECT_EQ (YdspIrOp::constB, fn.blocks[0].insts[2].op);
            EXPECT_EQ (index >= 0 && index < 8, fn.blocks[0].insts[2].bvalue);
        }
}

TEST (YdspOptimizerTests, BoundsProofRejectsRedefinedValuesAndOverflow)
{
    for (const bool redefine : { false, true })
    {
        YdspDiagnostics diagnostics;
        YdspOptimizer optimizer (diagnostics);
        YdspIrFunction fn;
        fn.valueTypes = { YdspValueType::int32Type, YdspValueType::int32Type,
                          YdspValueType::int32Type, YdspValueType::int32Type,
                          YdspValueType::boolType };
        fn.blocks.resize (1);
        auto& insts = fn.blocks[0].insts;
        insts = { ydspInst (YdspIrOp::constI, 0), ydspInst (YdspIrOp::constI, 1),
                  ydspInst (YdspIrOp::addI, 2, 0, 1), ydspInst (YdspIrOp::constI, 3),
                  ydspInst (YdspIrOp::ltUI, 4, 2, 3) };
        insts[0].ivalue = redefine ? 0 : std::numeric_limits<int32_t>::max();
        insts[1].ivalue = 1;
        insts[3].ivalue = 8;
        if (redefine)
        {
            auto overwrite = ydspInst (YdspIrOp::constI, 2);
            overwrite.ivalue = -1;
            insts.insert (insts.begin() + 3, overwrite);
        }
        EXPECT_FALSE (optimizer.eliminateProvenBoundsChecks (fn));
        EXPECT_EQ (YdspIrOp::ltUI, insts.back().op);
    }
}

TEST (YdspOptimizerTests, ShortCircuitBoundsProofRequiresBothComparisonsOnTheSameValue)
{
    enum class Guard { valid, oversized, redefined, bypass, wrongArm, overflow };
    for (const auto guard : { Guard::valid, Guard::oversized, Guard::redefined, Guard::bypass, Guard::wrongArm, Guard::overflow })
    {
        YdspDiagnostics diagnostics;
        YdspOptimizer optimizer (diagnostics);
        YdspIrFunction fn;
        fn.valueTypes.assign (9, YdspValueType::boolType);
        std::fill_n (fn.valueTypes.begin(), 4, YdspValueType::int32Type);
        fn.blocks.resize (6);
        auto& entry = fn.blocks[0];
        entry.insts = { ydspInst (YdspIrOp::loadParam, 0), ydspInst (YdspIrOp::constI, 1),
                        ydspInst (YdspIrOp::constI, 2), ydspInst (YdspIrOp::constI, 3),
                        ydspInst (YdspIrOp::geI, 4, 0, 1) };
        entry.insts[2].ivalue = guard == Guard::oversized ? 65 : 64;
        entry.insts[3].ivalue = 64;
        entry.term = YdspIrTerm::branchIf;
        entry.termCond = 4;
        entry.termTarget = 1;
        entry.termTarget2 = 2;
        fn.blocks[1].insts = { ydspInst (YdspIrOp::ltI, 5, 0, 2), ydspInst (YdspIrOp::movB, 6, 5) };
        fn.blocks[1].term = YdspIrTerm::branch;
        fn.blocks[1].termTarget = 3;
        fn.blocks[2].insts = { ydspInst (YdspIrOp::constB, 6) };
        fn.blocks[2].insts.back().bvalue = guard == Guard::wrongArm;
        fn.blocks[2].term = YdspIrTerm::branch;
        fn.blocks[2].termTarget = guard == Guard::bypass ? 4 : 3;
        fn.blocks[3].term = YdspIrTerm::branchIf;
        fn.blocks[3].termCond = 6;
        fn.blocks[3].termTarget = 4;
        fn.blocks[3].termTarget2 = 5;
        if (guard == Guard::redefined)
            fn.blocks[4].insts.push_back (ydspInst (YdspIrOp::loadParam, 0));
        int index = 0;
        if (guard == Guard::overflow)
        {
            fn.valueTypes.insert (fn.valueTypes.end(), 2, YdspValueType::int32Type);
            fn.blocks[4].insts.push_back (ydspInst (YdspIrOp::constI, 9));
            fn.blocks[4].insts.back().ivalue = std::numeric_limits<int32_t>::max();
            fn.blocks[4].insts.push_back (ydspInst (YdspIrOp::addI, 10, 0, 9));
            fn.blocks[4].insts.back().saturatingIntegerArithmetic = true;
            index = 10;
        }
        fn.blocks[4].insts.push_back (ydspInst (YdspIrOp::ltUI, 7, index, 3));
        fn.blocks[5].insts.push_back (ydspInst (YdspIrOp::ltUI, 8, 0, 3));

        EXPECT_EQ (guard == Guard::valid, optimizer.eliminateProvenBoundsChecks (fn));
        EXPECT_EQ (guard == Guard::valid ? YdspIrOp::constB : YdspIrOp::ltUI, fn.blocks[4].insts.back().op);
        EXPECT_EQ (YdspIrOp::ltUI, fn.blocks[5].insts.back().op);
    }
}

TEST (YdspOptimizerTests, BoundsProofHandlesSignedProductsAndRetainsOverflowChecks)
{
    struct Case
    {
        int64_t lowerA, upperA, lowerB, upperB, offset, bound;
        bool proven;
    };
    const Case cases[] {
        { 0, 3, 4, 4, 3, 16, true },
        { -3, 0, -4, -2, 0, 13, true },
        { -3, 2, -4, 5, 15, 31, true },
        { -3, 2, -4, 5, 15, 25, false },
        { -3, 2, -4, 5, 14, 31, false },
        { 0, 4, 4, 4, 0, 16, false },
        { -2147483648, 2147483647, 0, 0, 0, 1, true },
        { 0, 65536, 0, 65536, 0, 2147483647, false },
        { -2147483648, -2147483648, -1, -1, 0, 2147483647, false },
        { -2147483648, -2147483648, -2147483648, -2147483648, 0, 1, false },
    };
    for (const auto& item : cases)
        for (const bool redefine : { false, true })
        {
            SCOPED_TRACE (::testing::Message() << "a=[" << item.lowerA << "," << item.upperA
                                              << "], b=[" << item.lowerB << "," << item.upperB
                                              << "], offset=" << item.offset << ", bound=" << item.bound
                                              << ", redefine=" << redefine);
            YdspDiagnostics diagnostics;
            YdspOptimizer optimizer (diagnostics);
            YdspIrFunction fn;
            fn.valueTypes.assign (13, YdspValueType::int32Type);
            fn.valueTypes[12] = YdspValueType::boolType;
            fn.blocks.resize (1);
            auto& insts = fn.blocks[0].insts;
            insts = {
                ydspInst (YdspIrOp::loadParam, 0), ydspInst (YdspIrOp::loadParam, 1),
                ydspInst (YdspIrOp::constI, 2), ydspInst (YdspIrOp::constI, 3),
                ydspInst (YdspIrOp::constI, 4), ydspInst (YdspIrOp::constI, 5),
                ydspInst (YdspIrOp::clampI, 6, 0, 2, 3),
                ydspInst (YdspIrOp::clampI, 7, 1, 4, 5),
                ydspInst (YdspIrOp::mulI, 8, 6, 7),
                ydspInst (YdspIrOp::constI, 9),
                ydspInst (YdspIrOp::addI, 10, 8, 9),
                ydspInst (YdspIrOp::constI, 11),
                ydspInst (YdspIrOp::ltUI, 12, 10, 11),
            };
            insts[2].ivalue = item.lowerA;
            insts[3].ivalue = item.upperA;
            insts[4].ivalue = item.lowerB;
            insts[5].ivalue = item.upperB;
            insts[9].ivalue = item.offset;
            insts[11].ivalue = item.bound;
            if (redefine)
                insts.insert (insts.begin() + 9, ydspInst (YdspIrOp::loadParam, 8));
            const bool expected = item.proven && ! redefine;
            EXPECT_EQ (expected, optimizer.eliminateProvenBoundsChecks (fn));
            EXPECT_EQ (expected ? YdspIrOp::constB : YdspIrOp::ltUI, insts.back().op);
            if (expected)
                EXPECT_TRUE (insts.back().bvalue);
        }
}

TEST (YdspOptimizerTests, RemovesBoundsChecksForMaskedStridedArrayAccess)
{
    YdspDiagnostics diagnostics;
    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float table[16];
            process {
                int32 index = (int32 (in) & 3) * 4 + 3;
                out = table[index];
                table[index] = in;
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP", diagnostics);
    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    EXPECT_EQ (0, countInst (*ir->kernels[0], YdspIrOp::ltUI));
    EXPECT_EQ (1, countInst (*ir->kernels[0], YdspIrOp::loadStateArrayF));
    EXPECT_EQ (1, countInst (*ir->kernels[0], YdspIrOp::storeStateArrayF));
}

TEST (YdspOptimizerTests, ConstantFoldingSignExtendsInt32Constants)
{
    for (const int64_t bits : { int64_t { 0 }, int64_t { 7 }, int64_t { -1 }, int64_t { 0x7fffffff }, int64_t { 0x80000000 }, int64_t { 0xffffffff } })
    {
        YdspDiagnostics diagnostics;
        YdspOptimizer optimizer (diagnostics);
        YdspIrFunction fn;
        fn.valueTypes = { YdspValueType::int32Type, YdspValueType::int64Type };
        YdspIrBlock block;
        block.insts = { ydspInst (YdspIrOp::constI, 0), ydspInst (YdspIrOp::extI, 1, 0) };
        block.insts[0].ivalue = bits;
        fn.blocks.push_back (std::move (block));

        EXPECT_TRUE (optimizer.constantFolding (fn));
        const auto& result = fn.blocks[0].insts[1];
        EXPECT_EQ (YdspIrOp::constI, result.op);
        EXPECT_EQ (static_cast<int64_t> (static_cast<int32_t> (bits)), result.ivalue) << bits;
        EXPECT_EQ (YdspValueType::int64Type, fn.valueTypes[1]);
        EXPECT_FALSE (optimizer.constantFolding (fn));
    }
}

TEST (YdspOptimizerTests, BoundsUnrollingAroundFourLaneMathCalls)
{
    for (const int modes : { 4, 8, 16 })
        for (const int calls : { 1, 2 })
        {
            SCOPED_TRACE (::testing::Message() << "modes=" << modes << ", calls=" << calls);
            YdspDiagnostics diagnostics;
            const auto source = String (R"YDSP(
                processor P {
                    input stream in;
                    output stream out;
                    state float phase[MODES];
                    process {
                        float sum = 0.0;
                        for i in 0..MODES {
                            phase[i] = phase[i] + in;
                            sum = sum + (SHAPE);
                        }
                        out = sum;
                    }
                }
                graph G { input stream x; output stream y; node p = P;
                    connection { x -> p.in; p.out -> y; } }
            )YDSP")
                                    .replace ("MODES", String (modes))
                                    .replace ("SHAPE", calls == 1 ? "sinh (phase[i])" : "sinh (phase[i]) + asinh (phase[i])");
            YdspLexer lexer (source, diagnostics);
            YdspParser parser (lexer.tokenize(), diagnostics);
            auto parsed = parser.parseProgram();
            ASSERT_NE (nullptr, parsed) << diagnostics.toString();
            YdspSemanticAnalyzer analyzer (diagnostics);
            auto analyzed = analyzer.analyze (std::move (parsed));
            ASSERT_NE (nullptr, analyzed) << diagnostics.toString();
            YdspOptimizer optimizer (diagnostics);
            optimizer.setFastMath (true);
            optimizer.setVectorizationEnabled (true);
            optimizer.setVectorWidth (4);
            optimizer.setTargetHasVectorMath (true);
            auto ir = optimizer.build (*analyzed);
            ASSERT_NE (nullptr, ir) << diagnostics.toString();
            ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
            ASSERT_FALSE (ir->kernels.empty());
            auto& fn = *ir->kernels[0];
            StringArray vectorizationDecisions;
            for (const auto& result : fn.vectorizationResults)
                vectorizationDecisions.add (result.describe());
            ASSERT_TRUE (fn.vectorized) << vectorizationDecisions.joinIntoString ("\n");
            if (modes <= 8 && calls == 1)
            {
                auto unsupported = fn;
                unsupported.vectorMathEnabled = false;
                optimizer.fullyUnrollBoundedLoops (unsupported);
                ASSERT_NE (nullptr, innerLoop (unsupported));
                EXPECT_FALSE (innerLoop (unsupported)->unrolled);

                auto pressured = fn;
                ASSERT_NE (nullptr, innerLoop (pressured));
                const auto& loop = *innerLoop (pressured);
                auto& preheader = pressured.blocks[static_cast<size_t> (loop.headerBlock - 1)].insts;
                auto& body = pressured.blocks[static_cast<size_t> (loop.headerBlock + 1)].insts;
                const auto scalar = static_cast<int> (pressured.valueTypes.size());
                pressured.valueTypes.push_back (YdspValueType::float32Type);
                pressured.valueLanes.push_back (1);
                preheader.push_back ({ YdspIrOp::constF, scalar, -1, -1, -1, -1, 0.25 });
                for (int index = 0; index < 3; ++index)
                {
                    const auto value = static_cast<int> (pressured.valueTypes.size());
                    pressured.valueTypes.push_back (YdspValueType::float32Type);
                    pressured.valueLanes.push_back (4);
                    preheader.push_back ({ YdspIrOp::vsplat, value, scalar });
                    body.insert (body.end() - 2, { YdspIrOp::storeStateArrayF, -1, loop.induction, value, -1, pressured.float32ArrayElements });
                    pressured.float32ArrayElements += modes;
                }
                ASSERT_LE (body.size() * 2, 64u);
                optimizer.fullyUnrollBoundedLoops (pressured);
                EXPECT_EQ (modes == 4, innerLoop (pressured)->unrolled);
            }
            optimizer.fullyUnrollBoundedLoops (fn);
            ASSERT_NE (nullptr, innerLoop (fn));
            const bool expected = modes <= 8 && calls == 1;
            EXPECT_EQ (expected, innerLoop (fn)->unrolled);
            EXPECT_EQ (expected ? modes / 4 : 1, countInst (fn, YdspIrOp::sinhF));
            EXPECT_TRUE (ydspEveryUseIsDefined (fn));
            for (const auto& block : fn.blocks)
                for (const auto& inst : block.insts)
                    if (inst.op == YdspIrOp::sinhF)
                        EXPECT_EQ (4, fn.laneCountOf (inst.result));
        }
}

TEST (YdspOptimizerTests, UnrolledBanksExposeUniqueProductsAndConstantIndices)
{
    for (const bool vector : { false, true })
    {
        YdspDiagnostics diagnostics;
        const auto source = vector ? String (accumulatingBankSource) : String (accumulatingBankSource).replace ("16", "4");
        auto ir = vector ? buildNativeIr (source, diagnostics, false)
                         : buildUnrolledIr (source, diagnostics);
        ASSERT_NE (nullptr, ir) << diagnostics.toString();
        ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
        auto& fn = *ir->kernels[0];
        ASSERT_NE (nullptr, innerLoop (fn));
        ASSERT_TRUE (innerLoop (fn)->unrolled);
        const int lanes = vector ? 4 : 1;
        const int copies = 4;
        EXPECT_EQ (copies, countInst (fn, YdspIrOp::mulF));
        std::vector<int> definitions (fn.valueTypes.size(), 0);
        std::vector<int64_t> literals (fn.valueTypes.size(), -1);
        for (const auto& block : fn.blocks)
            for (const auto& inst : block.insts)
            {
                if (inst.result >= 0)
                    ++definitions[static_cast<size_t> (inst.result)];
                if (inst.op == YdspIrOp::constI)
                    literals[static_cast<size_t> (inst.result)] = inst.ivalue;
            }
        int stores = 0;
        for (const auto& block : fn.blocks)
            for (const auto& inst : block.insts)
            {
                if (inst.op == YdspIrOp::mulF)
                {
                    EXPECT_EQ (1, definitions[static_cast<size_t> (inst.result)]);
                    EXPECT_EQ (lanes, fn.laneCountOf (inst.result));
                }
                if (inst.op == YdspIrOp::storeStateArrayF)
                {
                    EXPECT_EQ (1, definitions[static_cast<size_t> (inst.a)]);
                    EXPECT_EQ (stores++ * lanes, literals[static_cast<size_t> (inst.a)]);
                }
            }
        EXPECT_EQ (copies, stores);
        YdspOptimizer optimizer (diagnostics);
        optimizer.setTargetHasPackedFusedMultiplyAdd (true);
        optimizer.contractMultiplyAdd (fn);
        optimizer.deadCodeElimination (fn);
        EXPECT_EQ (copies, countInst (fn, YdspIrOp::fmaF));
        EXPECT_EQ (0, countInst (fn, YdspIrOp::mulF));
        EXPECT_TRUE (ydspEveryUseIsDefined (fn));
    }
}

TEST (YdspOptimizerTests, ArrayLoadSharingStopsAtStoresAndIndexChanges)
{
    for (const bool integer : { false, true })
    {
        YdspDiagnostics diagnostics;
        YdspOptimizer optimizer (diagnostics);
        YdspIrFunction fn;
        const auto type = integer ? YdspValueType::int32Type : YdspValueType::float32Type;
        const auto load = integer ? YdspIrOp::loadStateArrayI : YdspIrOp::loadStateArrayF;
        const auto store = integer ? YdspIrOp::storeStateArrayI : YdspIrOp::storeStateArrayF;
        fn.valueTypes = { YdspValueType::int32Type, type, type, type, type };
        fn.blocks.resize (1);
        fn.blocks[0].insts = {
            { YdspIrOp::constI, 0, -1, -1, -1, -1, 0.0, 0 },
            { load, 1, 0, -1, -1, 0 },
            { load, 2, 0, -1, -1, 0 },
            { store, -1, 0, 2, -1, 0 },
            { load, 3, 0, -1, -1, 0 },
            { YdspIrOp::constI, 0, -1, -1, -1, -1, 0.0, 1 },
            { load, 4, 0, -1, -1, 0 }
        };
        EXPECT_TRUE (optimizer.commonSubexpressionElimination (fn));
        EXPECT_EQ (integer ? YdspIrOp::movI : YdspIrOp::movF, fn.blocks[0].insts[2].op);
        EXPECT_EQ (load, fn.blocks[0].insts[4].op);
        EXPECT_EQ (load, fn.blocks[0].insts[6].op);
    }
}

TEST (YdspOptimizerTests, CombinesConstantProductsOnlyUnderFastMath)
{
    for (const auto type : { YdspValueType::float32Type, YdspValueType::float64Type })
        for (const bool fast : { false, true })
            for (const bool modified : { false, true })
            {
                YdspDiagnostics diagnostics;
                YdspOptimizer optimizer (diagnostics);
                YdspIrFunction fn;
                fn.fastMath = fast;
                fn.valueTypes.assign (5, type);
                fn.blocks.resize (1);
                fn.blocks[0].insts = {
                    { YdspIrOp::loadParam, 0, 0 },
                    { YdspIrOp::constF, 1, -1, -1, -1, -1, 0.05 },
                    { YdspIrOp::constF, 2, -1, -1, -1, -1, 2.302585092994046 },
                    { YdspIrOp::mulF, 3, 0, 1 }
                };
                if (modified)
                    fn.blocks[0].insts.push_back ({ YdspIrOp::loadParam, 0, 1 });
                fn.blocks[0].insts.push_back ({ YdspIrOp::mulF, 4, 3, 2 });
                fn.blocks[0].insts.push_back ({ YdspIrOp::storeParamOut, -1, 4, -1, -1, 0 });
                optimizer.algebraicSimplification (fn);
                optimizer.deadCodeElimination (fn);
                EXPECT_EQ (fast && ! modified ? 1 : 2, countInst (fn, YdspIrOp::mulF));
                EXPECT_TRUE (ydspEveryUseIsDefined (fn));
            }
}

TEST (YdspOptimizerTests, SharedConstantDivisorsKeepTheirOtherUses)
{
    for (const auto type : { YdspValueType::float32Type, YdspValueType::float64Type })
        for (const bool fastMath : { false, true })
        {
            YdspDiagnostics diagnostics;
            YdspOptimizer optimizer (diagnostics);
            YdspIrFunction fn;
            fn.fastMath = fastMath;
            fn.valueTypes.assign (5, type);
            fn.blocks.resize (1);
            fn.blocks[0].insts = {
                ydspInst (YdspIrOp::loadParam, 0, 0),
                ydspInst (YdspIrOp::constF, 1),
                ydspInst (YdspIrOp::divF, 2, 0, 1),
                ydspInst (YdspIrOp::divF, 3, 0, 1),
                ydspInst (YdspIrOp::addF, 4, 0, 1)
            };
            fn.blocks[0].insts[1].fvalue = 4.0;
            EXPECT_EQ (fastMath, optimizer.algebraicSimplification (fn));
            EXPECT_EQ (fastMath ? 0 : 2, countInst (fn, YdspIrOp::divF));
            EXPECT_EQ (fastMath ? 2 : 0, countInst (fn, YdspIrOp::mulF));
            EXPECT_EQ (4.0, fn.blocks[0].insts[1].fvalue);
            EXPECT_EQ (1, fn.blocks[0].insts.back().b);
        }
}

TEST (YdspOptimizerTests, RemovesOnlyStrictlyWeakerOuterFloatLimits)
{
    for (const auto op : { YdspIrOp::minF, YdspIrOp::maxF })
        for (const double limit : { -1.0, -0.0, 1.0 })
        {
            YdspDiagnostics diagnostics;
            YdspOptimizer optimizer (diagnostics);
            YdspIrFunction fn;
            fn.valueTypes.assign (5, YdspValueType::float32Type);
            fn.blocks.resize (1);
            auto& ops = fn.blocks.front().insts;
            ops = {
                ydspInst (YdspIrOp::loadParam, 0, 0),
                ydspInst (YdspIrOp::constF, 1),
                ydspInst (op, 2, 1, 0),
                ydspInst (YdspIrOp::constF, 3),
                ydspInst (op, 4, 3, 2)
            };
            ops[3].fvalue = limit;
            const bool redundant = op == YdspIrOp::maxF ? limit < 0.0 : limit > 0.0;
            EXPECT_EQ (redundant, optimizer.algebraicSimplification (fn));
            EXPECT_EQ (redundant ? YdspIrOp::movF : op, ops.back().op);
            if (redundant)
                EXPECT_EQ (2, ops.back().a);
        }
}

TEST (YdspOptimizerTests, SmallPowersShareIntermediateProducts)
{
    const int multiplies[] { 1, 2, 2, 3, 3, 4, 3, 4, 4 };
    for (int power = 2; power <= 10; ++power)
    {
        SCOPED_TRACE (power);
        YdspDiagnostics diagnostics;
        YdspOptimizer optimizer (diagnostics);
        YdspIrFunction fn;
        fn.fastMath = true;
        fn.valueTypes.assign (3, YdspValueType::float32Type);
        fn.blocks.resize (1);
        fn.blocks[0].insts = {
            ydspInst (YdspIrOp::loadParam, 0, 0),
            ydspInst (YdspIrOp::constF, 1),
            ydspInst (YdspIrOp::powF, 2, 0, 1)
        };
        fn.blocks[0].insts[1].fvalue = power;
        EXPECT_TRUE (optimizer.algebraicSimplification (fn));
        EXPECT_EQ (0, countInst (fn, YdspIrOp::powF));
        EXPECT_EQ (multiplies[power - 2], countInst (fn, YdspIrOp::mulF));
        EXPECT_EQ (2, fn.blocks[0].insts.back().result);
    }
}

TEST (YdspOptimizerTests, ConstantBasePowerSpecializationRespectsMathPolicyAndDomain)
{
    for (const bool fastMath : { false, true })
        for (const double base : { -2.0, -0.0, 0.0, 0.5, 1.0, 10.0, std::numeric_limits<double>::infinity() })
        {
            YdspDiagnostics diagnostics;
            YdspOptimizer optimizer (diagnostics);
            YdspIrFunction fn;
            fn.fastMath = fastMath;
            fn.valueTypes.assign (3, YdspValueType::float32Type);
            fn.blocks.resize (1);
            fn.blocks[0].insts = {
                ydspInst (YdspIrOp::loadParam, 0, 0),
                ydspInst (YdspIrOp::constF, 1),
                ydspInst (YdspIrOp::powF, 2, 1, 0)
            };
            fn.blocks[0].insts[1].fvalue = base;
            const bool specialize = fastMath && base > 0.0 && base != 1.0 && std::isfinite (base);
            EXPECT_EQ (specialize, optimizer.algebraicSimplification (fn));
            EXPECT_EQ (specialize ? 0 : 1, countInst (fn, YdspIrOp::powF));
            EXPECT_EQ (specialize ? 1 : 0, countInst (fn, YdspIrOp::expF));
            EXPECT_EQ (specialize ? 1 : 0, countInst (fn, YdspIrOp::mulF));
        }
}

TEST (YdspOptimizerTests, FoldStateWriteBacksKeepsAMoveWhoseSourceIsReadInAnotherBlock)
{
    YdspDiagnostics diagnostics;

    // `f` reassigns its parameter inside an `if`, so the read of `t` in the
    // continuation after the (inlined) call lives in a different block than
    // the parameter-copy `movF` the builder emitted. Folding that copy into
    // its producer would rename the producer's result and leave the later read
    // with no definition at all - the <Reg-0>?255 ten YdspExamplePatchTests
    // fail with on AArch64.
    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;

            func f (t: float) : float {
                float r = 0.0;
                if (t < 0.5) {
                    t = t * 2.0;
                    r = t;
                }
                return r;
            }

            process {
                float x = in * 0.5;
                out = x - f (x);
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    ASSERT_EQ (1u, ir->kernels.size());

    const auto& fn = *ir->kernels[0];

    EXPECT_TRUE (ydspEveryUseIsDefined (fn));
}

TEST (YdspOptimizerTests, FoldsIntegerStateWriteBackMovesIntoTheirProducers)
{
    YdspDiagnostics diagnostics;

    // A sample-mode integer state chain, the ring-buffer shape: two carried
    // counters updated every sample. Each update is a fresh add plus a `movI`
    // write-back; folding removes the moves so the counters stay in registers
    // without a per-sample hop through a second register.
    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state int reads;
            state int writes;
            process {
                reads = reads + 1;
                writes = writes + 2;
                out = in + float (reads + writes);
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    ASSERT_EQ (1u, ir->kernels.size());

    const auto& fn = *ir->kernels[0];

    EXPECT_EQ (0, countInst (fn, YdspIrOp::movI));

    // The two per-sample increments and the `reads + writes` sum still exist
    // (plus the sample-loop induction increment), each state update now
    // writing its carried register in place.
    EXPECT_EQ (4, countInst (fn, YdspIrOp::addI));
    EXPECT_TRUE (ydspEveryUseIsDefined (fn));
}

TEST (YdspOptimizerTests, FoldStateWriteBacksCollapsesCopiesWithoutRereadingTheirSource)
{
    for (const auto type : { YdspValueType::float32Type, YdspValueType::float64Type,
                             YdspValueType::int32Type, YdspValueType::int64Type })
    {
        const bool floating = type == YdspValueType::float32Type || type == YdspValueType::float64Type;
        const auto move = floating ? YdspIrOp::movF : YdspIrOp::movI;
        YdspDiagnostics diagnostics;
        YdspOptimizer optimizer (diagnostics);
        YdspIrFunction fn;
        fn.valueTypes.assign (4, type);
        fn.blocks.resize (1);
        auto& insts = fn.blocks.front().insts;
        insts = {
            ydspInst (floating ? YdspIrOp::loadStateF : YdspIrOp::loadStateI, 0, 0),
            ydspInst (YdspIrOp::loadParam, 1, 0),
            ydspInst (move, 2, 1),
            ydspInst (floating ? YdspIrOp::constF : YdspIrOp::constI, 1),
            ydspInst (move, 0, 2),
            ydspInst (floating ? YdspIrOp::addF : YdspIrOp::addI, 3, 2, 0)
        };

        optimizer.foldStateWriteBacks (fn);

        ASSERT_EQ (5u, insts.size());
        EXPECT_EQ (move, insts[2].op);
        EXPECT_EQ (0, insts[2].result);
        EXPECT_EQ (1, insts[2].a);
        EXPECT_EQ (1, insts[3].result); // The source changes after the snapshot.
        EXPECT_EQ (0, insts.back().a);
        EXPECT_EQ (0, insts.back().b);
        EXPECT_TRUE (ydspEveryUseIsDefined (fn));
    }
}

TEST (YdspOptimizerTests, FoldStateWriteBackCopiesPreserveOldStateAndLaterSnapshotReads)
{
    for (const bool floating : { false, true })
    {
        for (const bool readOldState : { false, true })
        {
            const auto move = floating ? YdspIrOp::movF : YdspIrOp::movI;
            const auto add = floating ? YdspIrOp::addF : YdspIrOp::addI;
            YdspDiagnostics diagnostics;
            YdspOptimizer optimizer (diagnostics);
            YdspIrFunction fn;
            fn.valueTypes.assign (5, floating ? YdspValueType::float32Type : YdspValueType::int32Type);
            fn.blocks.resize (1);
            auto& insts = fn.blocks.front().insts;
            insts = {
                ydspInst (floating ? YdspIrOp::loadStateF : YdspIrOp::loadStateI, 0, 0),
                ydspInst (YdspIrOp::loadParam, 1, 0),
                ydspInst (move, 2, 1)
            };
            if (readOldState)
                insts.push_back (ydspInst (add, 3, 0, 1));
            insts.push_back (ydspInst (move, 0, 2));
            if (! readOldState)
                insts.push_back (ydspInst (floating ? YdspIrOp::constF : YdspIrOp::constI, 0));
            insts.push_back (ydspInst (add, 4, 2, 0));

            optimizer.foldStateWriteBacks (fn);

            ASSERT_EQ (6u, insts.size());
            EXPECT_EQ (2, insts[2].result);
            EXPECT_EQ (1, insts[2].a);
            EXPECT_EQ (2, insts.back().a);
            EXPECT_TRUE (ydspEveryUseIsDefined (fn));
        }
    }
}

TEST (YdspOptimizerTests, FoldFusedSubtractWriteBacksWithEachCarriedOperand)
{
    for (const auto type : { YdspValueType::float32Type, YdspValueType::float64Type })
    {
        for (int carriedOperand = 0; carriedOperand < 3; ++carriedOperand)
        {
            YdspDiagnostics diagnostics;
            YdspOptimizer optimizer (diagnostics);
            YdspIrFunction fn;
            fn.valueTypes.assign (5, type);
            fn.blocks.resize (1);
            int operands[] { 1, 2, 0 };
            std::swap (operands[carriedOperand], operands[2]);
            auto& insts = fn.blocks.front().insts;
            insts = {
                ydspInst (YdspIrOp::loadStateF, 0, 0),
                ydspInst (YdspIrOp::loadParam, 1, 0),
                ydspInst (YdspIrOp::loadParam, 2, 1),
                ydspInst (YdspIrOp::fmsubF, 3, operands[0], operands[1], operands[2]),
                ydspInst (YdspIrOp::movF, 0, 3),
                ydspInst (YdspIrOp::addF, 4, 3, 1)
            };

            optimizer.foldStateWriteBacks (fn);

            ASSERT_EQ (5u, insts.size());
            EXPECT_EQ (YdspIrOp::fmsubF, insts[3].op);
            EXPECT_EQ (0, insts[3].result);
            EXPECT_EQ (operands[0], insts[3].a);
            EXPECT_EQ (operands[1], insts[3].b);
            EXPECT_EQ (operands[2], insts[3].c);
            EXPECT_EQ (0, insts.back().a);
        }
    }
}

TEST (YdspOptimizerTests, FoldStateWriteBacksDoesNotTouchSlotIndexOperands)
{
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);

    // Hand-built block where the `produced` value id (2) numerically equals a
    // state slot carried in loadStateF's first operand. The fold rewrites uses
    // of `produced` - the move and the add below - never the slot field.
    constexpr int constZero = 0;
    constexpr int constHalf = 1;
    constexpr int produced = 2;
    constexpr int carried = 3;
    constexpr int loaded = 4;
    constexpr int used = 5;

    YdspIrFunction fn;
    fn.valueTypes.assign (6, YdspValueType::float32Type);

    YdspIrBlock block;
    block.insts =
    {
        ydspInst (YdspIrOp::constF, constZero, -1, -1, -1),
        ydspInst (YdspIrOp::constF, constHalf, -1, -1, -1),
        ydspInst (YdspIrOp::mulF, produced, constZero, constHalf),
        ydspInst (YdspIrOp::movF, carried, produced),
        ydspInst (YdspIrOp::loadStateF, loaded, produced), // slot index == produced!
        ydspInst (YdspIrOp::addF, used, produced, carried),
    };
    fn.blocks.push_back (std::move (block));

    optimizer.foldStateWriteBacks (fn);

    const auto& insts = fn.blocks[0].insts;

    // The fold applied (no movF left) and redirected the real uses of the
    // produced value, but the loadStateF slot index must be untouched.
    bool sawLoad = false;
    bool sawAdd = false;
    int moveCount = 0;

    for (const auto& inst : insts)
    {
        if (inst.op == YdspIrOp::movF)
            ++moveCount;

        if (inst.op == YdspIrOp::loadStateF)
        {
            sawLoad = true;
            EXPECT_EQ (produced, inst.a);
        }

        if (inst.op == YdspIrOp::addF)
        {
            sawAdd = true;
            EXPECT_EQ (carried, inst.a);
        }
    }

    EXPECT_EQ (0, moveCount);
    EXPECT_TRUE (sawLoad);
    EXPECT_TRUE (sawAdd);
    EXPECT_TRUE (ydspEveryUseIsDefined (fn));
}

TEST (YdspOptimizerTests, FoldStateWriteBacksAppliesOverlappingFoldsOneAtATime)
{
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);

    // Two candidate write-backs into the same carried register, with a read of
    // the first producer's value between the second producer and its move:
    //
    //   v1 = a * b;        carried = v1;    (candidate fold 1)
    //   v2 = c + d;                          (candidate fold 2's producer)
    //   use = v1 + e;                        (reads v1, after v2's producer)
    //   carried = v2;                        (candidate fold 2's move)
    //
    // Folding fold 1 first redirects `use` to `carried`, which makes fold 2
    // unsafe: its producer would redefine `carried` before that redirected
    // read. A batch rewrite validated against the pre-fold snapshot cannot see
    // that - both folds look valid - so folds must be applied one at a time.
    constexpr int constA = 0;
    constexpr int constB = 1;
    constexpr int constC = 2;
    constexpr int produced1 = 3;
    constexpr int produced2 = 4;
    constexpr int carried = 5;
    constexpr int used = 6;

    YdspIrFunction fn;
    fn.valueTypes.assign (7, YdspValueType::float32Type);

    YdspIrBlock block;
    block.insts =
    {
        ydspInst (YdspIrOp::constF, constA, -1, -1, -1),
        ydspInst (YdspIrOp::constF, constB, -1, -1, -1),
        ydspInst (YdspIrOp::constF, constC, -1, -1, -1),
        ydspInst (YdspIrOp::mulF, produced1, constA, constB),
        ydspInst (YdspIrOp::movF, carried, produced1),
        ydspInst (YdspIrOp::addF, produced2, constA, constB),
        ydspInst (YdspIrOp::addF, used, produced1, constC),
        ydspInst (YdspIrOp::movF, carried, produced2),
    };
    fn.blocks.push_back (std::move (block));

    optimizer.foldStateWriteBacks (fn);

    const auto& insts = fn.blocks[0].insts;

    // Fold 1 applies (its producer now writes the carried register and its
    // move is gone); fold 2 is refused, so its move and its producer's result
    // id survive.
    bool sawFirstProducer = false;
    bool sawSecondProducer = false;
    bool sawUse = false;
    int moveCount = 0;

    for (const auto& inst : insts)
    {
        if (inst.op == YdspIrOp::movF)
            ++moveCount;

        if (inst.op == YdspIrOp::mulF)
        {
            sawFirstProducer = true;
            EXPECT_EQ (carried, inst.result);
        }

        if (inst.op == YdspIrOp::addF && inst.result == produced2)
            sawSecondProducer = true;

        if (inst.op == YdspIrOp::addF && inst.result == used)
        {
            sawUse = true;
            EXPECT_EQ (carried, inst.a);
        }
    }

    EXPECT_EQ (1, moveCount);
    EXPECT_TRUE (sawFirstProducer);
    EXPECT_TRUE (sawSecondProducer);
    EXPECT_TRUE (sawUse);
    EXPECT_TRUE (ydspEveryUseIsDefined (fn));
}

TEST (YdspOptimizerTests, ConstantFoldingShiftsRespectWidthAndMaskedCounts)
{
    struct Case
    {
        int64_t value, count, left32, right32, left64, right64;
    };
    const Case cases[] {
        { 1, 32, 1, 1, 4294967296, 0 },
        { 3, 33, 6, 1, 25769803776, 0 },
        { 3, 64, 3, 3, 3, 3 },
        { -8, 1, -16, -4, -16, -4 },
        { -1, -1, std::numeric_limits<int32_t>::min(), -1, std::numeric_limits<int64_t>::min(), -1 },
        { 2147483648, 0, std::numeric_limits<int32_t>::min(), std::numeric_limits<int32_t>::min(), 2147483648, 2147483648 },
        { 4294967295, 1, -2, -1, 8589934590, 2147483647 },
    };
    for (const auto& item : cases)
        for (const bool wide : { false, true })
            for (const bool left : { false, true })
            {
                SCOPED_TRACE (::testing::Message() << "value=" << item.value << ", count=" << item.count << ", wide=" << wide << ", left=" << left);
                YdspDiagnostics diagnostics;
                YdspOptimizer optimizer (diagnostics);
                YdspIrFunction fn;
                fn.valueTypes.assign (3, wide ? YdspValueType::int64Type : YdspValueType::int32Type);
                YdspIrBlock block;
                block.insts = {
                    ydspInst (YdspIrOp::constI, 0),
                    ydspInst (YdspIrOp::constI, 1),
                    ydspInst (left ? YdspIrOp::shlI : YdspIrOp::shrI, 2, 0, 1),
                };
                block.insts[0].ivalue = item.value;
                block.insts[1].ivalue = item.count;
                fn.blocks.push_back (std::move (block));
                ASSERT_TRUE (optimizer.constantFolding (fn));
                const auto& result = fn.blocks[0].insts[2];
                EXPECT_EQ (YdspIrOp::constI, result.op);
                EXPECT_EQ (wide ? (left ? item.left64 : item.right64) : (left ? item.left32 : item.right32), result.ivalue);
            }
}

TEST (YdspOptimizerTests, ConstantIntegerArithmeticPreservesWidthBeforeConsumers)
{
    struct Case
    {
        YdspIrOp op;
        int64_t a, b, narrow, wide;
    };
    const Case cases[] {
        { YdspIrOp::addI, 2147483647, 1, -2147483648, 2147483648 },
        { YdspIrOp::subI, -2147483648, 1, 2147483647, -2147483649 },
        { YdspIrOp::mulI, 65536, 65536, 0, 4294967296 },
        { YdspIrOp::mulI, 2147483647, 2, -2, 4294967294 },
        { YdspIrOp::minI, 4294967295, 1, -1, 1 },
        { YdspIrOp::maxI, 4294967295, 1, 1, 4294967295 },
        { YdspIrOp::andI, 4294967295, 2147483648, -2147483648, 2147483648 },
        { YdspIrOp::orI, 2147483648, 1, -2147483647, 2147483649 },
        { YdspIrOp::xorI, 4294967295, 1, -2, 4294967294 },
    };
    for (const auto& item : cases)
        for (const bool wide : { false, true })
        {
            SCOPED_TRACE (::testing::Message() << "op=" << static_cast<int> (item.op) << ", wide=" << wide);
            YdspDiagnostics diagnostics;
            YdspOptimizer optimizer (diagnostics);
            YdspIrFunction fn;
            fn.valueTypes.assign (6, wide ? YdspValueType::int64Type : YdspValueType::int32Type);
            fn.valueTypes[4] = YdspValueType::boolType;
            fn.valueTypes[5] = YdspValueType::float64Type;
            YdspIrBlock block;
            block.insts = {
                ydspInst (YdspIrOp::constI, 0),
                ydspInst (YdspIrOp::constI, 1),
                ydspInst (item.op, 2, 0, 1),
                ydspInst (YdspIrOp::constI, 3),
                ydspInst (YdspIrOp::ltI, 4, 2, 3),
                ydspInst (YdspIrOp::itof, 5, 2),
            };
            block.insts[0].ivalue = item.a;
            block.insts[1].ivalue = item.b;
            fn.blocks.push_back (std::move (block));
            ASSERT_TRUE (optimizer.constantFolding (fn));
            const auto expected = wide ? item.wide : item.narrow;
            const auto& insts = fn.blocks[0].insts;
            EXPECT_EQ (YdspIrOp::constI, insts[2].op);
            EXPECT_EQ (expected, insts[2].ivalue);
            EXPECT_EQ (YdspIrOp::constB, insts[4].op);
            EXPECT_EQ (expected < 0, insts[4].bvalue);
            EXPECT_EQ (YdspIrOp::constF, insts[5].op);
            EXPECT_EQ (static_cast<double> (expected), insts[5].fvalue);
        }
}

TEST (YdspOptimizerTests, ConstantFloatToIntFoldingRespectsBothWidths)
{
    struct Case
    {
        double value;
        int64_t narrow, wide;
    };
    const Case cases[] {
        { 7.9, 7, 7 }, { -7.9, -7, -7 },
        { 2147483647.75, 2147483647, 2147483647 },
        { 2147483648.0, 2147483647, 2147483648 },
        { -2147483648.75, -2147483648, -2147483648 },
        { -2147483649.0, -2147483648, -2147483649 },
        { 9223372036854775808.0, 2147483647, std::numeric_limits<int64_t>::max() },
        { -9223372036854775808.0, -2147483648, std::numeric_limits<int64_t>::min() },
        { std::numeric_limits<double>::infinity(), 2147483647, std::numeric_limits<int64_t>::max() },
        { -std::numeric_limits<double>::infinity(), -2147483648, std::numeric_limits<int64_t>::min() },
        { std::numeric_limits<double>::quiet_NaN(), 0, 0 },
    };
    for (const auto& item : cases)
        for (const bool wide : { false, true })
        {
            SCOPED_TRACE (::testing::Message() << "value=" << item.value << ", wide=" << wide);
            YdspDiagnostics diagnostics;
            YdspOptimizer optimizer (diagnostics);
            YdspIrFunction fn;
            fn.valueTypes = { YdspValueType::float64Type, wide ? YdspValueType::int64Type : YdspValueType::int32Type };
            YdspIrBlock block;
            block.insts = { ydspInst (YdspIrOp::constF, 0), ydspInst (YdspIrOp::ftoi, 1, 0) };
            block.insts[0].fvalue = item.value;
            fn.blocks.push_back (std::move (block));
            EXPECT_TRUE (optimizer.constantFolding (fn));
            EXPECT_EQ (YdspIrOp::constI, fn.blocks[0].insts[1].op);
            EXPECT_EQ (wide ? item.wide : item.narrow, fn.blocks[0].insts[1].ivalue);
        }
}

TEST (YdspOptimizerTests, ConstantConversionsRespectSourceStorageWidth)
{
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);
    YdspIrFunction fn;
    fn.valueTypes = { YdspValueType::int32Type, YdspValueType::float64Type,
                      YdspValueType::float32Type, YdspValueType::int32Type, YdspValueType::int64Type };
    YdspIrBlock block;
    block.insts = {
        ydspInst (YdspIrOp::constI, 0), ydspInst (YdspIrOp::itof, 1, 0),
        ydspInst (YdspIrOp::constF, 2), ydspInst (YdspIrOp::ftoi, 3, 2), ydspInst (YdspIrOp::ftoi, 4, 2),
    };
    block.insts[0].ivalue = 4294967295;
    block.insts[2].fvalue = 2147483647.0; // Rounds to 2^31 in float32 storage.
    fn.blocks.push_back (std::move (block));
    ASSERT_TRUE (optimizer.constantFolding (fn));
    EXPECT_EQ (YdspIrOp::constF, fn.blocks[0].insts[1].op);
    EXPECT_EQ (-1.0, fn.blocks[0].insts[1].fvalue);
    EXPECT_EQ (YdspIrOp::constI, fn.blocks[0].insts[3].op);
    EXPECT_EQ (2147483647, fn.blocks[0].insts[3].ivalue);
    EXPECT_EQ (YdspIrOp::constI, fn.blocks[0].insts[4].op);
    EXPECT_EQ (2147483648, fn.blocks[0].insts[4].ivalue);
}

TEST (YdspOptimizerTests, ConstantFoldingDoesNotMaterializeAnUnknownConversion)
{
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);
    YdspIrFunction fn;
    fn.valueTypes = { YdspValueType::float64Type, YdspValueType::int64Type };
    YdspIrBlock block;
    block.insts = { ydspInst (YdspIrOp::loadInput, 0), ydspInst (YdspIrOp::ftoi, 1, 0) };
    fn.blocks.push_back (std::move (block));
    EXPECT_FALSE (optimizer.constantFolding (fn));
    EXPECT_EQ (YdspIrOp::ftoi, fn.blocks[0].insts[1].op);
    EXPECT_EQ (0, fn.blocks[0].insts[1].a);
}

TEST (YdspOptimizerTests, ConstantFoldingEvaluatesUnaryFloatFunctions)
{
    struct Case
    {
        YdspIrOp op;
        double input;
        double expected;
    };

    const Case cases[] {
        { YdspIrOp::absF, -2.5, 2.5 },
        { YdspIrOp::sqrtF, 9.0, 3.0 },
        { YdspIrOp::floorF, -2.25, -3.0 },
        { YdspIrOp::ceilF, 2.25, 3.0 },
        { YdspIrOp::rintF, 3.5, 4.0 }, // rint rounds halfway cases to even
        { YdspIrOp::rintF, 2.5, 2.0 },
        { YdspIrOp::roundF, 2.5, 3.0 }, // round rounds them away from zero
        { YdspIrOp::roundF, -2.5, -3.0 },
        { YdspIrOp::sinF, 0.0, 0.0 },
        { YdspIrOp::cosF, 0.0, 1.0 },
        { YdspIrOp::tanF, 0.0, 0.0 },
        { YdspIrOp::asinF, 1.0, 1.5707963267948966 },
        { YdspIrOp::acosF, 1.0, 0.0 },
        { YdspIrOp::atanF, 1.0, 0.7853981633974483 },
        { YdspIrOp::sinhF, 0.0, 0.0 },
        { YdspIrOp::coshF, 0.0, 1.0 },
        { YdspIrOp::tanhF, 0.0, 0.0 },
        { YdspIrOp::expF, 0.0, 1.0 },
        { YdspIrOp::logF, 1.0, 0.0 },
        { YdspIrOp::log10F, 1000.0, 3.0 },
        { YdspIrOp::asinhF, 1.0, 0.881373587019543 },
        { YdspIrOp::acoshF, 2.0, 1.3169578969248166 },
        { YdspIrOp::atanhF, 0.5, 0.5493061443340549 },
        { YdspIrOp::signF, -4.0, -1.0 },
        { YdspIrOp::signF, 4.0, 1.0 },
        { YdspIrOp::signF, 0.0, 0.0 },
    };

    for (const auto& item : cases)
    {
        YdspDiagnostics diagnostics;
        YdspOptimizer optimizer (diagnostics);
        YdspIrFunction fn;
        fn.valueTypes = { YdspValueType::float64Type, YdspValueType::float64Type };
        YdspIrBlock block;
        block.insts = { ydspInst (YdspIrOp::constF, 0), ydspInst (item.op, 1, 0) };
        block.insts[0].fvalue = item.input;
        fn.blocks.push_back (std::move (block));

        ASSERT_TRUE (optimizer.constantFolding (fn));

        const auto& result = fn.blocks[0].insts[1];
        EXPECT_EQ (YdspIrOp::constF, result.op);
        EXPECT_NEAR (item.expected, result.fvalue, 1.0e-12) << "op " << static_cast<int> (item.op) << " of " << item.input;
        EXPECT_EQ (-1, result.a);
    }
}

TEST (YdspOptimizerTests, ConstantFoldingEvaluatesFloatFunctionsOfSeveralConstants)
{
    struct Case
    {
        YdspIrOp op;
        double a;
        double b;
        double c;
        int numOperands;
        double expected;
        YdspValueType type = YdspValueType::float64Type;
    };

    const Case cases[] {
        { YdspIrOp::powF, 2.0, 10.0, 0.0, 2, 1024.0 },
        { YdspIrOp::minF, 3.0, -1.0, 0.0, 2, -1.0 },
        { YdspIrOp::maxF, 3.0, -1.0, 0.0, 2, 3.0 },
        { YdspIrOp::fmodF, 7.5, 2.0, 0.0, 2, 1.5 },
        { YdspIrOp::fmodF, 16777217.0, 3.0, 0.0, 2, 1.0, YdspValueType::float32Type },
        { YdspIrOp::fmodF, 16777217.0, 3.0, 0.0, 2, 2.0 },
        { YdspIrOp::atan2F, 1.0, 1.0, 0.0, 2, 0.7853981633974483 },
        { YdspIrOp::clampF, 5.0, 0.0, 2.0, 3, 2.0 },
        { YdspIrOp::lerpF, 2.0, 6.0, 0.25, 3, 3.0 },
        { YdspIrOp::lerpF, 67108864.0, 1.0, 1.0, 3, 0.0, YdspValueType::float32Type },
        { YdspIrOp::fmaF, 2.0, 3.0, 4.0, 3, 10.0 },
    };

    for (const auto& item : cases)
    {
        YdspDiagnostics diagnostics;
        YdspOptimizer optimizer (diagnostics);
        YdspIrFunction fn;
        fn.valueTypes.assign (4, item.type);
        YdspIrBlock block;
        block.insts = {
            ydspInst (YdspIrOp::constF, 0),
            ydspInst (YdspIrOp::constF, 1),
            ydspInst (YdspIrOp::constF, 2),
            ydspInst (item.op, 3, 0, 1, item.numOperands == 3 ? 2 : -1),
        };
        block.insts[0].fvalue = item.a;
        block.insts[1].fvalue = item.b;
        block.insts[2].fvalue = item.c;
        fn.blocks.push_back (std::move (block));

        ASSERT_TRUE (optimizer.constantFolding (fn));

        const auto& result = fn.blocks[0].insts[3];
        EXPECT_EQ (YdspIrOp::constF, result.op);
        EXPECT_NEAR (item.expected, result.fvalue, 1.0e-12) << "op " << static_cast<int> (item.op);
    }
}

TEST (YdspOptimizerTests, CopyPropagationDoesNotRetargetATerminatorPastARedefinition)
{
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);

    // c = a; c = p && q; branchIf c: the terminator reads the *second* c (a
    // non-move, so nothing later can legitimately retarget it). Copy
    // propagation over the first move must leave the terminator alone; the
    // old code stopped at the redefinition but still retargeted it to `a`.
    YdspIrFunction fn;
    fn.valueTypes.assign (4, YdspValueType::boolType);

    YdspIrBlock block;
    block.insts =
    {
        ydspInst (YdspIrOp::constB, 0, -1, -1, -1), // a = true
        ydspInst (YdspIrOp::movB, 1, 0),            // c = a
        ydspInst (YdspIrOp::constB, 2, -1, -1, -1), // p = false
        ydspInst (YdspIrOp::constB, 3, -1, -1, -1), // q = false
        ydspInst (YdspIrOp::andB, 1, 2, 3),         // c = p && q (redefinition)
    };

    block.insts[0].bvalue = true;
    block.insts[2].bvalue = false;
    block.insts[3].bvalue = true;

    block.term = YdspIrTerm::branchIf;
    block.termCond = 1;
    block.termTarget = 0;
    block.termTarget2 = 0;
    fn.blocks.push_back (std::move (block));

    optimizer.copyPropagation (fn);

    EXPECT_EQ (1, fn.blocks[0].termCond) << "the terminator must keep reading the redefined c";
}

TEST (YdspOptimizerTests, DeadCodeWorklistRemovesLongDependencyChains)
{
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);
    YdspIrFunction fn;
    fn.valueTypes.assign (4096, YdspValueType::float32Type);
    fn.blocks.resize (1);
    auto& instructions = fn.blocks.front().insts;
    instructions.push_back (ydspInst (YdspIrOp::constF, 0));

    for (int id = 1; id < 4096; ++id)
        instructions.push_back (ydspInst (YdspIrOp::movF, id, id - 1));

    EXPECT_TRUE (optimizer.deadCodeElimination (fn));
    EXPECT_TRUE (instructions.empty());
    EXPECT_FALSE (optimizer.deadCodeElimination (fn));
}

TEST (YdspOptimizerTests, DeadCodeEliminationRemovesUnusedRoundingAndInverseHyperbolicCalls)
{
    for (const auto op : { YdspIrOp::roundF, YdspIrOp::asinhF, YdspIrOp::acoshF, YdspIrOp::atanhF })
    {
        YdspDiagnostics diagnostics;
        YdspOptimizer optimizer (diagnostics);
        YdspIrFunction fn;
        fn.valueTypes.assign (2, YdspValueType::float32Type);
        fn.blocks.resize (1);
        fn.blocks[0].insts = { ydspInst (YdspIrOp::loadParam, 0, 0), ydspInst (op, 1, 0) };

        // The call goes, and with it the parameter that only it read
        EXPECT_TRUE (optimizer.deadCodeElimination (fn)) << static_cast<int> (op);
        EXPECT_TRUE (fn.blocks[0].insts.empty()) << static_cast<int> (op);
    }
}

TEST (YdspOptimizerTests, DeadCodeEliminationRemovesUnusedConversionsSignCopiesAndWraps)
{
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);
    YdspIrFunction fn;
    fn.valueTypes = {
        YdspValueType::float32Type, // 0 to 3: what the instructions read
        YdspValueType::float64Type,
        YdspValueType::int32Type,
        YdspValueType::int64Type,
        YdspValueType::float64Type, // 4 to 8: their unused results
        YdspValueType::float32Type,
        YdspValueType::int32Type,
        YdspValueType::float32Type,
        YdspValueType::int32Type
    };
    fn.blocks.resize (1);
    fn.blocks[0].insts = {
        ydspInst (YdspIrOp::extF, 4, 0),
        ydspInst (YdspIrOp::truncF, 5, 1),
        ydspInst (YdspIrOp::truncI, 6, 3),
        ydspInst (YdspIrOp::copysignF, 7, 0, 0),
        ydspInst (YdspIrOp::wrapI, 8, 2, 2)
    };

    EXPECT_TRUE (optimizer.deadCodeElimination (fn));
    EXPECT_TRUE (fn.blocks[0].insts.empty());
}

TEST (YdspOptimizerTests, DeadCodeWorklistPreservesAllDefinitionsOfATerminatorCondition)
{
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);
    YdspIrFunction fn;
    fn.valueTypes.assign (3, YdspValueType::boolType);
    fn.blocks.resize (1);
    auto& block = fn.blocks.front();
    block.insts = {
        ydspInst (YdspIrOp::constB, 0),
        ydspInst (YdspIrOp::movB, 1, 0),
        ydspInst (YdspIrOp::constB, 1),
        ydspInst (YdspIrOp::movB, 2, 0),
        ydspInst (YdspIrOp::constB, 2)
    };
    block.term = YdspIrTerm::branchIf;
    block.termCond = 1;
    block.termTarget = block.termTarget2 = 0;

    EXPECT_TRUE (optimizer.deadCodeElimination (fn));
    ASSERT_EQ (3u, block.insts.size());
    EXPECT_EQ (0, block.insts[0].result);
    EXPECT_EQ (1, block.insts[1].result);
    EXPECT_EQ (1, block.insts[2].result);
    EXPECT_FALSE (optimizer.deadCodeElimination (fn));
}

TEST (YdspOptimizerTests, SubtractZeroIdentityRespectsItsSignInStrictMode)
{
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);

    for (const bool fastMath : { false, true })
    {
        for (const double zero : { 0.0, -0.0 })
        {
            YdspIrFunction fn;
            fn.fastMath = fastMath;
            fn.valueTypes.assign (3, YdspValueType::float64Type);
            fn.blocks.resize (1);
            auto& instructions = fn.blocks.front().insts;
            instructions = {
                ydspInst (YdspIrOp::loadParam, 0, 0),
                ydspInst (YdspIrOp::constF, 1),
                ydspInst (YdspIrOp::subF, 2, 0, 1)
            };
            instructions[1].fvalue = zero;
            const bool shouldSimplify = fastMath || ! std::signbit (zero);

            EXPECT_EQ (shouldSimplify, optimizer.algebraicSimplification (fn));
            EXPECT_EQ (shouldSimplify ? YdspIrOp::movF : YdspIrOp::subF, instructions.back().op);
            EXPECT_FALSE (optimizer.algebraicSimplification (fn));
        }
    }
}

TEST (YdspOptimizerTests, SharesImmutableEntryCoefficientsAcrossBlocks)
{
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);
    YdspIrFunction fn;
    fn.valueTypes.assign (6, YdspValueType::float32Type);
    fn.valueTypes[5] = YdspValueType::int32Type;
    fn.blocks.resize (3);
    fn.blocks[0].insts = {
        ydspInst (YdspIrOp::loadParam, 0, 0),
        ydspInst (YdspIrOp::constF, 1),
        ydspInst (YdspIrOp::subF, 2, 1, 0),
        ydspInst (YdspIrOp::constF, 3),
        ydspInst (YdspIrOp::subF, 4, 3, 0),
        ydspInst (YdspIrOp::constI, 5)
    };
    fn.blocks[0].insts[1].fvalue = fn.blocks[0].insts[3].fvalue = 1.0;
    fn.blocks[1].insts = { ydspInst (YdspIrOp::storeOutput, -1, 5, 2) };
    fn.blocks[2].insts = { ydspInst (YdspIrOp::storeOutput, -1, 5, 4) };

    EXPECT_TRUE (optimizer.commonSubexpressionElimination (fn));
    EXPECT_TRUE (optimizer.deadCodeElimination (fn));
    EXPECT_EQ (1, countInst (fn, YdspIrOp::constF));
    EXPECT_EQ (1, countInst (fn, YdspIrOp::subF));
    EXPECT_EQ (0, countInst (fn, YdspIrOp::movF));
    EXPECT_EQ (2, fn.blocks[2].insts[0].b);
    EXPECT_FALSE (optimizer.commonSubexpressionElimination (fn));
}

TEST (YdspOptimizerTests, EntrySharingPreservesMutableValuesAndReenteredBlocks)
{
    for (const bool reentered : { false, true })
    {
        YdspDiagnostics diagnostics;
        YdspOptimizer optimizer (diagnostics);
        YdspIrFunction fn;
        fn.valueTypes.assign (4, YdspValueType::float32Type);
        fn.blocks.resize (2);
        fn.blocks[0].insts = {
            ydspInst (YdspIrOp::constF, 0),
            ydspInst (YdspIrOp::constF, 1)
        };
        fn.blocks[1].insts = { ydspInst (YdspIrOp::addF, 2, 0, 1) };
        if (reentered)
        {
            fn.blocks[1].term = YdspIrTerm::branch;
            fn.blocks[1].termTarget = 0;
        }
        else
        {
            fn.blocks[1].insts.push_back (ydspInst (YdspIrOp::constF, 1));
            fn.blocks[1].insts.back().fvalue = 2.0;
            fn.blocks[1].insts.push_back (ydspInst (YdspIrOp::addF, 3, 0, 1));
        }

        optimizer.commonSubexpressionElimination (fn);
        EXPECT_EQ (1, fn.blocks[1].insts[0].b);
        if (! reentered)
            EXPECT_EQ (1, fn.blocks[1].insts.back().b);
    }
}

TEST (YdspOptimizerTests, EntryConstantSharingPreservesSignedZeroAndTypes)
{
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);
    YdspIrFunction fn;
    fn.valueTypes = { YdspValueType::float32Type, YdspValueType::float32Type,
                      YdspValueType::float64Type, YdspValueType::int32Type };
    fn.blocks.resize (2);
    fn.blocks[0].insts = {
        ydspInst (YdspIrOp::constF, 0),
        ydspInst (YdspIrOp::constF, 1),
        ydspInst (YdspIrOp::constF, 2),
        ydspInst (YdspIrOp::constI, 3)
    };
    fn.blocks[0].insts[1].fvalue = -0.0;
    for (int value = 0; value < 3; ++value)
        fn.blocks[1].insts.push_back (ydspInst (YdspIrOp::storeOutput, -1, 3, value));

    EXPECT_FALSE (optimizer.commonSubexpressionElimination (fn));
    for (int value = 0; value < 3; ++value)
        EXPECT_EQ (value, fn.blocks[1].insts[static_cast<size_t> (value)].b);
}

TEST (YdspOptimizerTests, CleanupPassesReportAnAlreadyStableFunction)
{
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);
    YdspIrFunction fn;
    fn.valueTypes.assign (1, YdspValueType::float32Type);
    fn.blocks.resize (1);
    fn.blocks.front().insts = {
        ydspInst (YdspIrOp::constF, 0),
        ydspInst (YdspIrOp::storeStateF, -1, 0)
    };

    EXPECT_FALSE (optimizer.constantFolding (fn));
    EXPECT_FALSE (optimizer.algebraicSimplification (fn));
    EXPECT_FALSE (optimizer.ifConversion (fn));
    EXPECT_FALSE (optimizer.storeToLoadForwarding (fn));
    EXPECT_FALSE (optimizer.copyPropagation (fn));
    EXPECT_FALSE (optimizer.commonSubexpressionElimination (fn));
    EXPECT_FALSE (optimizer.deadCodeElimination (fn));
}

TEST (YdspOptimizerTests, StateArraySegmentAndRegionsStartOnCacheLineBoundaries)
{
    YdspDiagnostics diagnostics;

    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float a[3];
            state int n[70];
            state float64 d[5];
            process {
                a[0] = in; n[0] = 1; d[0] = 0.5;
                out = (in @ 200) + a[0];
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    const auto& fn = *ir->kernels[0];

    // Arrays stay packed inside their region: 3 declared elements, then the
    // 201 element hidden delay ring.
    EXPECT_EQ (204, fn.float32ArrayElements);

    // The array segment and each typed region inside it start on a cache line,
    // so every element sits at a multiple of its own size.
    EXPECT_GT (fn.stateScalarSize(), 0u);
    EXPECT_EQ (0u, fn.stateScalarSize() % 64);
    EXPECT_EQ (832, fn.int32ArrayRegionOffset());
    EXPECT_EQ (832 + 320, fn.float64ArrayRegionOffset());
    EXPECT_EQ (832 + 320 + 64, fn.int64ArrayRegionOffset());
    EXPECT_EQ (fn.stateScalarSize() + 832u + 320u + 64u, fn.stateSize());
}

TEST (YdspOptimizerTests, TernaryBetweenExistingValuesBecomesASelect)
{
    YdspDiagnostics diagnostics;
    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float attack = 0.2, release = 0.01;
            state float env;
            process {
                let level = abs (in);
                let coeff = level > env ? attack : release;
                env = env + coeff * (level - env);
                out = env > 0.5 ? 1.0 : exp (env);
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP", diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    const auto& fn = *ir->kernels[0];

    // Choosing between two parameters evaluates nothing, so it is a select; the
    // second `?:` still branches around its exp().
    EXPECT_EQ (1, countInst (fn, YdspIrOp::selectB));
    EXPECT_EQ (1, std::count_if (fn.blocks.begin(), fn.blocks.end(), [] (const YdspIrBlock& block)
    {
        return block.preservesConditionalEvaluation && block.term == YdspIrTerm::branchIf;
    }));
}

TEST (YdspOptimizerTests, StateRotationKeepsNoMoveOnTheCarriedChain)
{
    YdspDiagnostics diagnostics;
    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float y1;
            state float y2;
            process {
                let y = in + 0.5 * y1 - 0.25 * y2;
                y2 = y1;
                y1 = y;
                out = y;
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP", diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    const auto& fn = *ir->kernels[0];

    // `y1 = y` is folded into the instruction that computes y even though
    // `y2 = y1` reads y1 in between, which leaves that one copy as the only move.
    EXPECT_EQ (1, countInst (fn, YdspIrOp::movF));

    for (const auto& block : fn.blocks)
        for (const auto& inst : block.insts)
            if (inst.op == YdspIrOp::storeOutput)
                for (const auto& producer : block.insts)
                    if (producer.result == inst.b)
                        EXPECT_EQ (YdspIrOp::subF, producer.op);
}

TEST (YdspOptimizerTests, ConstantIndexedStateArraysAreKeptInRegisters)
{
    YdspDiagnostics diagnostics;
    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter int k = 1;
            state float z[4];
            state float big[32];
            state float v[4];
            process {
                let a = in + z[0] * 0.5;
                z[0] = a;
                z[1] = a - z[3];
                big[0] = a;
                v[k] = a;
                out = z[1] + big[0] + v[0];
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP", diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    const auto& fn = *ir->kernels[0];
    ASSERT_EQ (3u, fn.stateArrays.size());

    const auto exitBlock = static_cast<size_t> (fn.loops[0].exitBlock);

    const auto countAccesses = [&fn] (size_t firstBlock, size_t lastBlock, int base, bool stores)
    {
        int count = 0;

        for (size_t b = firstBlock; b < lastBlock; ++b)
            for (const auto& inst : fn.blocks[b].insts)
                if (inst.memIndex == base && inst.op == (stores ? YdspIrOp::storeStateArrayF : YdspIrOp::loadStateArrayF))
                    ++count;

        return count;
    };

    // z is only ever indexed by constants: its three touched elements are
    // loaded ahead of the sample loop, live in registers inside it, and the two
    // that are written are stored back after it.
    const auto z = fn.stateArrays[0].base;
    EXPECT_EQ (3, countAccesses (0, 1, z, false));
    EXPECT_EQ (0, countAccesses (1, exitBlock, z, false) + countAccesses (1, exitBlock, z, true));
    EXPECT_EQ (2, countAccesses (exitBlock, exitBlock + 1, z, true));

    // big is too long to spend registers on, and v has an index only known at
    // run time: both stay in memory.
    EXPECT_GT (countAccesses (1, exitBlock, fn.stateArrays[1].base, true), 0);
    EXPECT_GT (countAccesses (1, exitBlock, fn.stateArrays[2].base, true), 0);
    EXPECT_EQ (0, countAccesses (0, 1, fn.stateArrays[2].base, false));
}

TEST (YdspOptimizerTests, FastMathMultipliesByTwoFixedFactorsOnce)
{
    for (const bool fastMath : { false, true })
    {
        SCOPED_TRACE (fastMath);

        YdspDiagnostics diagnostics;
        auto ir = buildIr (R"YDSP(
            processor P {
                input stream in;
                output stream out;
                input parameter float drive = 2.0;
                process { out = floor (in * 64.0) * 0.015625 * drive; }
            }
            graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
        )YDSP", diagnostics, fastMath);

        ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
        ASSERT_NE (nullptr, ir);

        const auto& fn = *ir->kernels[0];

        const auto multipliesIn = [&fn] (size_t firstBlock, size_t lastBlock)
        {
            int count = 0;

            for (size_t b = firstBlock; b < lastBlock; ++b)
                for (const auto& inst : fn.blocks[b].insts)
                    count += inst.op == YdspIrOp::mulF ? 1 : 0;

            return count;
        };

        // `0.015625 * drive` is the same for every sample: fast math computes
        // it once ahead of the loop, strict math keeps the order as written.
        EXPECT_EQ (fastMath ? 1 : 0, multipliesIn (0, 1));
        EXPECT_EQ (fastMath ? 2 : 3, multipliesIn (1, fn.blocks.size()));
    }
}

//==============================================================================
// block processes, range proofs and tables
//==============================================================================

namespace
{

const YdspIrFunction& processKernelOf (const YdspIrProgram& ir)
{
    for (const auto& kernel : ir.kernels)
        if (! kernel->isInit && ! kernel->isEventHandler)
            return *kernel;

    return *ir.kernels[0];
}

int countSaturatingArithmetic (const YdspIrFunction& fn)
{
    int count = 0;

    for (const auto& block : fn.blocks)
        for (const auto& inst : block.insts)
            count += inst.saturatingIntegerArithmetic ? 1 : 0;

    return count;
}

} // namespace

TEST (YdspOptimizerTests, BlockProcessKeepsScalarStateInARegisterAcrossItsLoop)
{
    YdspDiagnostics diagnostics;

    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z;
            process block {
                for n in 0..blockSize { z = z * 0.5 + in[n]; out[n] = z; }
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    const auto& fn = processKernelOf (*ir);
    ASSERT_EQ (1u, fn.loops.size());

    // Read once on the way in and written once on the way out: the recurrence
    // itself never touches the state memory.
    EXPECT_EQ (1, countInst (fn, YdspIrOp::loadStateF));
    EXPECT_EQ (1, countInst (fn, YdspIrOp::storeStateF));

    for (int b = fn.loops[0].headerBlock; b < fn.loops[0].exitBlock; ++b)
        for (const auto& inst : fn.blocks[static_cast<size_t> (b)].insts)
            EXPECT_TRUE (inst.op != YdspIrOp::loadStateF && inst.op != YdspIrOp::storeStateF);
}

TEST (YdspOptimizerTests, RangeProofCoversMaskedPositionsAndLoopVariablesInABlockProcess)
{
    for (const auto* advance : { "idx = (idx + 1) & 31;", "idx = idx + 1;" })
    {
        YdspDiagnostics diagnostics;

        // A FIR over a ring written the usual way: the position is masked, the
        // taps count down from it.
        auto ir = buildIr (String (R"YDSP(
            processor P {
                input stream in;
                output stream out;
                state float h[32];
                state int idx;
                process block {
                    for n in 0..blockSize {
                        h[idx & 31] = in[n];
                        float acc = 0.0;
                        for i in 0..32 { acc = acc + h[(idx - i) & 31]; }
                        ADVANCE
                        out[n] = acc;
                    }
                }
            }
            graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
        )YDSP").replace ("ADVANCE", advance),
                           diagnostics);

        ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
        ASSERT_NE (nullptr, ir);

        const auto& fn = processKernelOf (*ir);
        const bool masked = String (advance).contains ("&");

        // Every index is masked into range either way. Only the masked
        // position is known to stay small, so only then can `idx - i` and
        // `idx + 1` not overflow.
        EXPECT_EQ (0, countInst (fn, YdspIrOp::ltUI)) << advance;
        EXPECT_EQ (masked, countSaturatingArithmetic (fn) == 0) << advance;
    }
}

TEST (YdspOptimizerTests, BoundsRoundedDifferencesAndMaskedStateBeforeIntegerAddition)
{
    for (const auto* mask : { "255", "int (in)" })
    {
        YdspDiagnostics diagnostics;
        auto ir = buildIr (String (R"YDSP(
            processor P {
                input stream in;
                output stream out;
                state int cursor, mask;
                process {
                    let x = in * 0.125;
                    let y = (x - rint (x)) * 1024.0;
                    let base = floor (y);
                    let fraction = int ((y - base) * 256.0);
                    cursor = (cursor + int (base) + fraction) & mask;
                    mask = MASK;
                    out = float (cursor);
                }
            }
            graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
        )YDSP").replace ("MASK", mask),
                           diagnostics);
        ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
        ASSERT_NE (nullptr, ir);
        EXPECT_EQ (String (mask) == "255" ? 0 : 2, countSaturatingArithmetic (processKernelOf (*ir))) << mask;
    }
}

TEST (YdspOptimizerTests, MaskedStateWithConditionalResetRequiresBothArmsToBeBounded)
{
    for (const auto* reset : { "0", "int (in)" })
    {
        YdspDiagnostics diagnostics;
        auto ir = buildIr (String (R"YDSP(
            processor P {
                input stream in;
                output stream out;
                state int cursor;
                process {
                    cursor = select (in > 0.0, (cursor + 3) & 31, RESET);
                    out = float (cursor);
                }
            }
            graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
        )YDSP").replace ("RESET", reset),
                           diagnostics);
        ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
        ASSERT_NE (nullptr, ir);
        EXPECT_EQ (String (reset) == "0" ? 0 : 1, countSaturatingArithmetic (processKernelOf (*ir))) << reset;
    }
}

TEST (YdspOptimizerTests, RoundingADifferentValueDoesNotBoundTheDifference)
{
    YdspDiagnostics diagnostics;
    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process {
                float x = in;
                let previous = floor (x);
                x = -in;
                out = float (int (x - previous) + 1);
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP", diagnostics);
    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    EXPECT_EQ (1, countSaturatingArithmetic (processKernelOf (*ir)));
}

TEST (YdspOptimizerTests, RoundedResidualsKeepTighterOperandBoundsInEitherOrder)
{
    YdspDiagnostics diagnostics;
    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float table[5];
            process {
                let x = clamp (in, 0.0, 0.25);
                let y = in * 0.5;
                let a = table[int ((x - floor (x)) * 16.0)];
                let b = table[int ((ceil (y) - y) * 2.0) + 2];
                out = a + b;
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP", diagnostics);
    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    EXPECT_EQ (0, countInst (processKernelOf (*ir), YdspIrOp::ltUI));
}

TEST (YdspOptimizerTests, WideIntermediateOfA32BitCongruentialStepDoesNotSaturate)
{
    YdspDiagnostics diagnostics;

    auto ir = buildIr (R"YDSP(
        processor P {
            output stream out;
            state int seed;
            process {
                seed = int32 (int64 (seed) * 1103515245 + 12345);
                out = float (seed) * (1.0 / 2147483647.0);
            }
        }
        graph G { output stream y; node p = P; connection { p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    // An int32 times a constant below 2^31, plus a small constant, is far
    // inside int64: neither operation needs its overflow check.
    const auto& fn = processKernelOf (*ir);
    EXPECT_EQ (1, countInst (fn, YdspIrOp::mulI));
    EXPECT_EQ (0, countSaturatingArithmetic (fn));
}

TEST (YdspOptimizerTests, StateArrayWrittenOnlyByItsInitializerIsATableOfConstants)
{
    for (const auto* extra : { "", "m[3] = in;" })
    {
        YdspDiagnostics diagnostics;

        auto ir = buildIr (String (R"YDSP(
            processor P {
                input stream in;
                output stream out;
                state float m[4] = { 0.5, -0.25, 2.0 };
                process {
                    EXTRA
                    out = in * m[1] + m[2] + m[3];
                }
            }
            graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
        )YDSP").replace ("EXTRA", extra),
                           diagnostics);

        ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
        ASSERT_NE (nullptr, ir);

        const auto& fn = processKernelOf (*ir);
        const bool isTable = String (extra).isEmpty();

        bool readsCoefficientAsConstant = false;

        for (const auto& block : fn.blocks)
            for (const auto& inst : block.insts)
                readsCoefficientAsConstant |= inst.op == YdspIrOp::constF && inst.fvalue == -0.25;

        // Nothing but the declaration writes the table, so its elements are
        // their initial values (zero past the list). One write anywhere in the
        // processor and they are state again.
        EXPECT_EQ (isTable, readsCoefficientAsConstant) << extra;
        EXPECT_EQ (isTable, countInst (fn, YdspIrOp::loadStateArrayF) == 0) << extra;
    }
}

TEST (YdspOptimizerTests, SampleLoopReadsCopiesOfWhatIsLiveAcrossTheCallsAheadOfIt)
{
    YdspDiagnostics diagnostics;

    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float a = 0.5, b = 0.25;
            state float z;
            process {
                let g = exp (-a);
                let h = sin (b);
                z = z * g + in * h;
                out = z;
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    const auto& fn = processKernelOf (*ir);
    ASSERT_EQ (1u, fn.loops.size());
    ASSERT_GT (fn.loops[0].headerBlock, 0);

    // Where the last call ahead of the loop is, and where each value is made.
    std::pair<int, int> lastCall { -1, -1 };
    std::vector<std::pair<int, int>> definedAt (fn.valueTypes.size(), { -1, -1 });

    for (int b = 0; b < static_cast<int> (fn.blocks.size()); ++b)
    {
        const auto& insts = fn.blocks[static_cast<size_t> (b)].insts;

        for (int i = 0; i < static_cast<int> (insts.size()); ++i)
        {
            if (insts[static_cast<size_t> (i)].op == YdspIrOp::expF || insts[static_cast<size_t> (i)].op == YdspIrOp::sinF)
                lastCall = { b, i };

            if (insts[static_cast<size_t> (i)].result >= 0)
                definedAt[static_cast<size_t> (insts[static_cast<size_t> (i)].result)] = { b, i };
        }
    }

    ASSERT_LT (lastCall.first, fn.loops[0].headerBlock);
    ASSERT_GE (lastCall.first, 0);

    // Nothing the loop touches was made before that call: a value that is
    // live across a call can only sit in the few registers a call preserves.
    for (int b = fn.loops[0].headerBlock; b < fn.loops[0].exitBlock; ++b)
    {
        for (const auto& inst : fn.blocks[static_cast<size_t> (b)].insts)
        {
            const int operands[] { inst.a, inst.b, inst.c };

            for (int operand = 0; operand < 3; ++operand)
            {
                if (operands[operand] < 0 || ! ydspIsValueIdOperandForTest (inst.op, operand))
                    continue;

                const auto made = definedAt[static_cast<size_t> (operands[operand])];
                EXPECT_TRUE (made.first >= fn.loops[0].headerBlock || made > lastCall) << "value " << operands[operand];
            }
        }
    }

    EXPECT_TRUE (ydspEveryUseIsDefined (fn));
}

//==============================================================================
// SSA, Global Value Numbering (GVN) and cross-block optimizations
//==============================================================================

TEST (YdspOptimizerTests, SsaConstructionAndDestructionPreservesLoopsAndDefinitions)
{
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);

    // Hand-built bounded loop:
    // B0 (preheader): zero = constI 0, one = constI 1, bound = constI 8, acc = constF 1.0, i = movI zero
    // B1 (header):    cond = ltI i, bound; branchIf cond -> B2, B3
    // B2 (body):      acc_next = addF acc, acc; acc = movF acc_next; next = addI i, one; i = movI next; branch B1
    // B3 (exit):      storeOutput out = acc
    YdspIrFunction fn;
    fn.valueTypes = {
        YdspValueType::int32Type,   // 0: zero
        YdspValueType::int32Type,   // 1: one
        YdspValueType::int32Type,   // 2: bound
        YdspValueType::int32Type,   // 3: i (induction)
        YdspValueType::boolType,    // 4: cond
        YdspValueType::int32Type,   // 5: next
        YdspValueType::float32Type, // 6: acc
        YdspValueType::float32Type  // 7: acc_next
    };

    fn.blocks.resize (4);
    fn.blocks[0].insts = {
        { YdspIrOp::constI, 0, -1, -1, -1, -1, 0.0, 0 },
        { YdspIrOp::constI, 1, -1, -1, -1, -1, 0.0, 1 },
        { YdspIrOp::constI, 2, -1, -1, -1, -1, 0.0, 8 },
        { YdspIrOp::constF, 6, -1, -1, -1, -1, 1.0 },
        { YdspIrOp::movI, 3, 0 }
    };
    fn.blocks[0].term = YdspIrTerm::fallthrough;

    fn.blocks[1].insts = { ydspInst (YdspIrOp::ltI, 4, 3, 2) };
    fn.blocks[1].term = YdspIrTerm::branchIf;
    fn.blocks[1].termCond = 4;
    fn.blocks[1].termTarget = 2;
    fn.blocks[1].termTarget2 = 3;

    fn.blocks[2].insts = {
        ydspInst (YdspIrOp::addF, 7, 6, 6),
        ydspInst (YdspIrOp::movF, 6, 7),
        ydspInst (YdspIrOp::addI, 5, 3, 1),
        ydspInst (YdspIrOp::movI, 3, 5)
    };
    fn.blocks[2].term = YdspIrTerm::branch;
    fn.blocks[2].termTarget = 1;

    fn.blocks[3].insts = {
        { YdspIrOp::storeOutput, -1, 0, 6, -1, 0 }
    };

    YdspIrLoop loop;
    loop.id = 0;
    loop.headerBlock = 1;
    loop.exitBlock = 3;
    loop.induction = 3;
    loop.bound = { YdspLoopBoundKind::constant, 8 };
    fn.loops.push_back (loop);

    EXPECT_TRUE (optimizer.constructSsa (fn));

    // Loop header must receive phi nodes for both `i` and `acc`.
    EXPECT_EQ (2, std::count_if (fn.blocks[1].insts.begin(), fn.blocks[1].insts.end(), [] (const YdspIrInst& inst)
    {
        return inst.op == YdspIrOp::phi && inst.phiIncoming.size() == 2;
    }));

    // In SSA form every value id must have at most one definition.
    std::vector<int> defs (fn.valueTypes.size(), 0);
    for (const auto& block : fn.blocks)
        for (const auto& inst : block.insts)
            if (inst.result >= 0)
                ++defs[static_cast<size_t> (inst.result)];

    for (const int count : defs)
        EXPECT_LE (count, 1);

    EXPECT_TRUE (optimizer.copyPropagation (fn));
    EXPECT_TRUE (optimizer.deadCodeElimination (fn));
    EXPECT_TRUE (optimizer.destructSsa (fn));

    // No phi ops remain after destruction, loop layout is preserved, and the
    // canonical preheader movI into loop.induction survives for constant-bound loops.
    EXPECT_EQ (0, countInst (fn, YdspIrOp::phi));
    ASSERT_EQ (1u, fn.loops.size());
    EXPECT_EQ (1, fn.loops[0].headerBlock);
    EXPECT_EQ (3, fn.loops[0].exitBlock);
    EXPECT_TRUE (ydspEveryUseIsDefined (fn));

    const int induction = fn.loops[0].induction;
    EXPECT_GE (induction, 0);
    EXPECT_TRUE (std::any_of (fn.blocks[0].insts.begin(), fn.blocks[0].insts.end(), [induction] (const YdspIrInst& inst)
    {
        return inst.op == YdspIrOp::movI && inst.result == induction;
    }));
}

TEST (YdspOptimizerTests, SsaDestructionHandlesCriticalEdgesAndSwapCycles)
{
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);

    // B0 -> B2 is a critical edge (else-less if), and B1 -> B2 has a swap cycle
    // (p0, p1) = (p1, p0) that must be sequentialized through a temporary.
    YdspIrFunction fn;
    fn.valueTypes = {
        YdspValueType::boolType,    // 0: cond
        YdspValueType::float32Type, // 1: v0
        YdspValueType::float32Type, // 2: v1
        YdspValueType::float32Type, // 3: p0
        YdspValueType::float32Type, // 4: p1
        YdspValueType::float32Type, // 5: sum
        YdspValueType::int32Type    // 6: idx
    };

    fn.blocks.resize (3);
    fn.blocks[0].insts = {
        ydspInst (YdspIrOp::loadBlockSize, 6),
        { YdspIrOp::constB, 0, -1, -1, -1, -1, 0.0, 0, true },
        { YdspIrOp::constF, 1, -1, -1, -1, -1, 1.0 },
        { YdspIrOp::constF, 2, -1, -1, -1, -1, 2.0 }
    };
    fn.blocks[0].term = YdspIrTerm::branchIf;
    fn.blocks[0].termCond = 0;
    fn.blocks[0].termTarget = 1;
    fn.blocks[0].termTarget2 = 2;

    fn.blocks[1].insts = {};
    fn.blocks[1].term = YdspIrTerm::branch;
    fn.blocks[1].termTarget = 2;

    YdspIrInst phiA;
    phiA.op = YdspIrOp::phi;
    phiA.result = 3;
    phiA.phiIncoming = { { 0, 1 }, { 1, 4 } };

    YdspIrInst phiB;
    phiB.op = YdspIrOp::phi;
    phiB.result = 4;
    phiB.phiIncoming = { { 0, 2 }, { 1, 3 } };

    fn.blocks[2].insts = {
        phiA,
        phiB,
        ydspInst (YdspIrOp::addF, 5, 3, 4),
        { YdspIrOp::storeOutput, -1, 6, 5, -1, 0 }
    };

    EXPECT_TRUE (optimizer.destructSsa (fn));
    EXPECT_EQ (0, countInst (fn, YdspIrOp::phi));
    EXPECT_TRUE (ydspEveryUseIsDefined (fn));

    // Critical edge B0 -> B2 was split into structured B0 -> B1 / B2(else) -> B3(join).
    ASSERT_EQ (4u, fn.blocks.size());
    EXPECT_EQ (1, fn.blocks[0].termTarget);
    EXPECT_EQ (2, fn.blocks[0].termTarget2);
    EXPECT_EQ (3, fn.blocks[1].termTarget);
    EXPECT_EQ (YdspIrTerm::fallthrough, fn.blocks[2].term);

    // Swap cycle in B1 must break through a fresh temporary (3 movFs: tmp=p0, p0=p1, p1=tmp).
    EXPECT_EQ (3, std::count_if (fn.blocks[1].insts.begin(), fn.blocks[1].insts.end(), [] (const YdspIrInst& inst)
    {
        return inst.op == YdspIrOp::movF;
    }));
}

TEST (YdspOptimizerTests, GlobalValueNumberingEliminatesRedundantExpressionsAcrossDominatedDiamonds)
{
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);

    // B0 (entry): p = loadParam 0; k = constF 2.0; e0 = mulF(p, k); branchIf cond -> B1, B2
    // B1 (then):  e1 = mulF(k, p); branch -> B3   (commuted duplicate of e0 -> eliminated!)
    // B2 (else):  s2 = addF(p, k); e2 = mulF(p, k); branch -> B3  (e2 eliminated, s2 unique to B2)
    // B3 (join):  e3 = mulF(p, k); s3 = addF(p, k);  (e3 eliminated, s3 NOT eliminated because B2 does not dominate B3!)
    YdspIrFunction fn;
    fn.valueTypes.assign (9, YdspValueType::float32Type);
    fn.valueTypes[2] = YdspValueType::boolType;

    fn.blocks.resize (4);
    fn.blocks[0].insts = {
        { YdspIrOp::loadParam, 0, 0 },
        { YdspIrOp::constF, 1, -1, -1, -1, -1, 2.0 },
        ydspInst (YdspIrOp::ltF, 2, 0, 1),
        ydspInst (YdspIrOp::mulF, 3, 0, 1)
    };
    fn.blocks[0].term = YdspIrTerm::branchIf;
    fn.blocks[0].termCond = 2;
    fn.blocks[0].termTarget = 1;
    fn.blocks[0].termTarget2 = 2;

    fn.blocks[1].insts = {
        ydspInst (YdspIrOp::mulF, 4, 1, 0) // commuted p * k
    };
    fn.blocks[1].term = YdspIrTerm::branch;
    fn.blocks[1].termTarget = 3;

    fn.blocks[2].insts = {
        ydspInst (YdspIrOp::addF, 5, 0, 1),
        ydspInst (YdspIrOp::mulF, 6, 0, 1)
    };
    fn.blocks[2].term = YdspIrTerm::branch;
    fn.blocks[2].termTarget = 3;

    fn.blocks[3].insts = {
        ydspInst (YdspIrOp::mulF, 7, 0, 1),
        ydspInst (YdspIrOp::addF, 8, 0, 1)
    };

    EXPECT_TRUE (optimizer.globalValueNumbering (fn));
    EXPECT_EQ (1, countInst (fn, YdspIrOp::mulF));
    EXPECT_EQ (2, countInst (fn, YdspIrOp::addF)); // B2 and B3 must both keep their addF
    EXPECT_TRUE (ydspEveryUseIsDefined (fn));
}

TEST (YdspOptimizerTests, SsaCrossBlockConstantFoldingAndCopyPropagation)
{
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);

    // B0: cond = constB true; x0 = constF 4.0; c0 = movF x0; branchIf cond -> B1, B2
    // B1: x1 = addF c0, x0; branch -> B3
    // B2: x2 = constF 9.0; branch -> B3
    // B3: phiRes = phi(B1: x1, B2: x2); out = addF phiRes, c0
    YdspIrFunction fn;
    fn.valueTypes = {
        YdspValueType::boolType,    // 0: cond
        YdspValueType::float32Type, // 1: x0
        YdspValueType::float32Type, // 2: c0
        YdspValueType::float32Type, // 3: x1
        YdspValueType::float32Type, // 4: x2
        YdspValueType::float32Type, // 5: phiRes
        YdspValueType::float32Type, // 6: out
        YdspValueType::int32Type    // 7: idx
    };

    fn.blocks.resize (4);
    fn.blocks[0].insts = {
        { YdspIrOp::loadBlockSize, 7 },
        { YdspIrOp::constB, 0, -1, -1, -1, -1, 0.0, 0, true },
        { YdspIrOp::constF, 1, -1, -1, -1, -1, 4.0 },
        ydspInst (YdspIrOp::movF, 2, 1)
    };
    fn.blocks[0].term = YdspIrTerm::branchIf;
    fn.blocks[0].termCond = 0;
    fn.blocks[0].termTarget = 1;
    fn.blocks[0].termTarget2 = 2;

    fn.blocks[1].insts = { ydspInst (YdspIrOp::addF, 3, 2, 1) };
    fn.blocks[1].term = YdspIrTerm::branch;
    fn.blocks[1].termTarget = 3;

    fn.blocks[2].insts = { { YdspIrOp::constF, 4, -1, -1, -1, -1, 9.0 } };
    fn.blocks[2].term = YdspIrTerm::branch;
    fn.blocks[2].termTarget = 3;

    YdspIrInst phiInst;
    phiInst.op = YdspIrOp::phi;
    phiInst.result = 5;
    phiInst.phiIncoming = { { 1, 3 }, { 2, 4 } };

    fn.blocks[3].insts = {
        phiInst,
        ydspInst (YdspIrOp::addF, 6, 5, 2),
        { YdspIrOp::storeOutput, -1, 7, 6, -1, 0 }
    };

    EXPECT_TRUE (optimizer.copyPropagation (fn));
    EXPECT_TRUE (optimizer.constantFolding (fn));
    // Dead block B2 was pruned and phiIncoming updated to only B1: 8.0; folding again
    // collapses the single-incoming phi and final addF into constF 12.0.
    EXPECT_TRUE (optimizer.constantFolding (fn));
    EXPECT_TRUE (hasConstF (fn, 12.0));
    EXPECT_EQ (0, countInst (fn, YdspIrOp::addF));
    EXPECT_TRUE (ydspEveryUseIsDefined (fn));
}

TEST (YdspOptimizerTests, CrossBlockStoreToLoadForwardingAcrossDominatedBlocksAndDiamonds)
{
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);

    // Part 1: Store in B0 forwards across a diamond (B1 clean, B2 writes disjoint element 1) into B3.
    {
        YdspIrFunction fn;
        fn.valueTypes = {
            YdspValueType::int32Type,   // 0: idx0 = 0
            YdspValueType::int32Type,   // 1: idx1 = 1
            YdspValueType::float32Type, // 2: v0
            YdspValueType::float32Type, // 3: v1
            YdspValueType::boolType,    // 4: cond
            YdspValueType::float32Type  // 5: loaded
        };

        fn.blocks.resize (4);
        fn.blocks[0].insts = {
            { YdspIrOp::constI, 0, -1, -1, -1, -1, 0.0, 0 },
            { YdspIrOp::constI, 1, -1, -1, -1, -1, 0.0, 1 },
            { YdspIrOp::loadParam, 2, 0 },
            { YdspIrOp::loadParam, 3, 1 },
            ydspInst (YdspIrOp::ltF, 4, 2, 3),
            { YdspIrOp::storeStateArrayF, -1, 0, 2, -1, 0 }
        };
        fn.blocks[0].term = YdspIrTerm::branchIf;
        fn.blocks[0].termCond = 4;
        fn.blocks[0].termTarget = 1;
        fn.blocks[0].termTarget2 = 2;

        fn.blocks[1].insts = {};
        fn.blocks[1].term = YdspIrTerm::branch;
        fn.blocks[1].termTarget = 3;

        fn.blocks[2].insts = { { YdspIrOp::storeStateArrayF, -1, 1, 3, -1, 0 } };
        fn.blocks[2].term = YdspIrTerm::branch;
        fn.blocks[2].termTarget = 3;

        fn.blocks[3].insts = { { YdspIrOp::loadStateArrayF, 5, 0, -1, -1, 0 } };

        EXPECT_TRUE (optimizer.storeToLoadForwarding (fn));
        EXPECT_EQ (0, countInst (fn, YdspIrOp::loadStateArrayF));
        EXPECT_EQ (YdspIrOp::movF, fn.blocks[3].insts[0].op);
        EXPECT_EQ (2, fn.blocks[3].insts[0].a);
    }

    // Part 2: Aliasing store to element 0 in B2 must block forwarding from B0 to B3.
    {
        YdspIrFunction fn;
        fn.valueTypes = {
            YdspValueType::int32Type,   // 0: idx0 = 0
            YdspValueType::float32Type, // 1: v0
            YdspValueType::float32Type, // 2: v1
            YdspValueType::boolType,    // 3: cond
            YdspValueType::float32Type  // 4: loaded
        };

        fn.blocks.resize (4);
        fn.blocks[0].insts = {
            { YdspIrOp::constI, 0, -1, -1, -1, -1, 0.0, 0 },
            { YdspIrOp::loadParam, 1, 0 },
            { YdspIrOp::loadParam, 2, 1 },
            ydspInst (YdspIrOp::ltF, 3, 1, 2),
            { YdspIrOp::storeStateArrayF, -1, 0, 1, -1, 0 }
        };
        fn.blocks[0].term = YdspIrTerm::branchIf;
        fn.blocks[0].termCond = 3;
        fn.blocks[0].termTarget = 1;
        fn.blocks[0].termTarget2 = 2;

        fn.blocks[1].insts = {};
        fn.blocks[1].term = YdspIrTerm::branch;
        fn.blocks[1].termTarget = 3;

        fn.blocks[2].insts = { { YdspIrOp::storeStateArrayF, -1, 0, 2, -1, 0 } };
        fn.blocks[2].term = YdspIrTerm::branch;
        fn.blocks[2].termTarget = 3;

        fn.blocks[3].insts = { { YdspIrOp::loadStateArrayF, 4, 0, -1, -1, 0 } };

        EXPECT_FALSE (optimizer.storeToLoadForwarding (fn));
        EXPECT_EQ (1, countInst (fn, YdspIrOp::loadStateArrayF));
    }

    // Part 3: Store in B0 must NOT forward into a loop when the loop body writes the same element after the load.
    {
        YdspIrFunction fn;
        fn.valueTypes = {
            YdspValueType::int32Type,   // 0: idx0 = 0
            YdspValueType::float32Type, // 1: v0
            YdspValueType::float32Type, // 2: loaded
            YdspValueType::boolType     // 3: cond
        };

        fn.blocks.resize (4);
        fn.blocks[0].insts = {
            { YdspIrOp::constI, 0, -1, -1, -1, -1, 0.0, 0 },
            { YdspIrOp::loadParam, 1, 0 },
            { YdspIrOp::storeStateArrayF, -1, 0, 1, -1, 0 }
        };
        fn.blocks[0].term = YdspIrTerm::fallthrough;

        fn.blocks[1].insts = { { YdspIrOp::constB, 3, -1, -1, -1, -1, 0.0, 0, true } };
        fn.blocks[1].term = YdspIrTerm::branchIf;
        fn.blocks[1].termCond = 3;
        fn.blocks[1].termTarget = 2;
        fn.blocks[1].termTarget2 = 3;

        fn.blocks[2].insts = {
            { YdspIrOp::loadStateArrayF, 2, 0, -1, -1, 0 },
            { YdspIrOp::storeStateArrayF, -1, 0, 1, -1, 0 }
        };
        fn.blocks[2].term = YdspIrTerm::branch;
        fn.blocks[2].termTarget = 1;

        fn.blocks[3].insts = {};

        EXPECT_FALSE (optimizer.storeToLoadForwarding (fn));
        EXPECT_EQ (1, countInst (fn, YdspIrOp::loadStateArrayF));
    }
}

TEST (YdspOptimizerTests, EndToEndSsaGvnDeduplicatesAcrossControlFlow)
{
    YdspDiagnostics diagnostics;

    // `sin (in[i] + drive)` is computed in the dominating block and repeated inside
    // both arms of a branchy `if/else` (kept branchy by state-array loads).
    // Dominator-tree GVN must reuse the dominating sin() call across all blocks
    // and destructSsa must leave zero phi nodes and valid definitions.
    auto ir = buildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float drive = 0.5;
            state float table[32];
            process block {
                for i in 0..blockSize {
                    let s = sin (in[i] + drive);
                    float y;
                    if (in[i] > 0.0) {
                        y = table[i & 31] + sin (drive + in[i]);
                    } else {
                        y = table[(i + 1) & 31] - sin (in[i] + drive);
                    }
                    out[i] = y + s;
                }
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    const auto& fn = processKernelOf (*ir);
    EXPECT_EQ (0, countInst (fn, YdspIrOp::phi));
    EXPECT_EQ (1, countInst (fn, YdspIrOp::sinF));
    EXPECT_TRUE (ydspEveryUseIsDefined (fn));
}

//==============================================================================
// Read-only state array hoisting & constant-table folding
//==============================================================================

TEST (YdspOptimizerTests, ConstantFoldingFoldsLiteralStateArraysAndRespectsWrites)
{
    // 1. hoa_decoder-style matrix with zeros + int64 constant table:
    //    M[1] == 0.0 folds to constF 0.0 and algebraicSimplification drops 0.0 * in and + 0.0.
    {
        YdspDiagnostics diagnostics;

        auto ir = buildIr (R"YDSP(
            processor P {
                input stream in;
                output stream out;
                state float M[8] = { 0.5, 0.0, -0.25, 0.0, 0.0, 0.75, 0.0, 0.0 };
                state int64 K[2] = { 4611686018427387905, -2 };
                process {
                    let offset = float (K[0] - 4611686018427387905 + K[1] + 2);
                    out = M[0] * in + M[1] * in + M[2] * in + offset;
                }
            }
            graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
        )YDSP",
                           diagnostics,
                           true);

        ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
        ASSERT_NE (nullptr, ir);
        ASSERT_EQ (2u, ir->kernels.size());

        const auto& fn = processKernelOf (*ir);
        ASSERT_EQ (2u, fn.stateArrays.size());

        EXPECT_TRUE (fn.stateArrays[0].readOnlyInProcess);
        EXPECT_TRUE (fn.stateArrays[0].compileTimeConstant);
        ASSERT_EQ (8u, fn.stateArrays[0].constFloatValues.size());
        EXPECT_DOUBLE_EQ (0.5, fn.stateArrays[0].constFloatValues[0]);
        EXPECT_DOUBLE_EQ (0.0, fn.stateArrays[0].constFloatValues[1]);
        EXPECT_DOUBLE_EQ (-0.25, fn.stateArrays[0].constFloatValues[2]);
        EXPECT_DOUBLE_EQ (0.75, fn.stateArrays[0].constFloatValues[5]);

        EXPECT_TRUE (fn.stateArrays[1].readOnlyInProcess);
        EXPECT_TRUE (fn.stateArrays[1].compileTimeConstant);
        ASSERT_EQ (2u, fn.stateArrays[1].constIntValues.size());
        EXPECT_EQ (int64_t { 4611686018427387905 }, fn.stateArrays[1].constIntValues[0]);
        EXPECT_EQ (int64_t { -2 }, fn.stateArrays[1].constIntValues[1]);

        EXPECT_EQ (0, countInst (fn, YdspIrOp::loadStateArrayF));
        EXPECT_EQ (0, countInst (fn, YdspIrOp::loadStateArrayI));
        EXPECT_EQ (2, countInst (fn, YdspIrOp::mulF));
        EXPECT_EQ (1, countInst (fn, YdspIrOp::addF));

        const auto& initFn = *ir->kernels[1];
        ASSERT_TRUE (initFn.isInit);
        ASSERT_EQ (2u, initFn.stateArrays.size());
        EXPECT_FALSE (initFn.stateArrays[0].readOnlyInProcess);
        EXPECT_FALSE (initFn.stateArrays[0].compileTimeConstant);
        EXPECT_FALSE (initFn.stateArrays[1].readOnlyInProcess);
        EXPECT_FALSE (initFn.stateArrays[1].compileTimeConstant);
    }

    // 2. Writes in init (via loop), process, or eventHandlers (direct or via helper) must prevent constant folding.
    {
        YdspDiagnostics diagnostics;

        auto ir = buildIr (R"YDSP(
            processor P {
                input stream in;
                output stream out;
                input event midi;
                state float initLoop[4] = { 1.0, 2.0, 3.0, 4.0 };
                state float procWritten[4] = { 1.0, 2.0, 3.0, 4.0 };
                state float eventWritten[4] = { 1.0, 2.0, 3.0, 4.0 };
                state float eventHelperWritten[4] = { 1.0, 2.0, 3.0, 4.0 };

                func writeHelper (idx: int) : int { return idx; }
                func writeHelper (idx: int, v: float) : float {
                    eventHelperWritten[idx] = v;
                    return v;
                }

                init {
                    for i in 0..4 { initLoop[i] = float (i) + 1.0; }
                }

                event midi (e: controlChange) {
                    if (e.control == 1) { eventWritten[0] = e.value; }
                    if (e.control == 2) { let unused = writeHelper (0, e.value); }
                }

                process {
                    procWritten[1] = in;
                    out = initLoop[0] + procWritten[0] + eventWritten[0] + eventHelperWritten[0];
                }
            }
            graph G { input stream x; input event midi; output stream y; node p = P; connection { x -> p.in; midi -> p.midi; p.out -> y; } }
        )YDSP",
                           diagnostics);

        ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
        ASSERT_NE (nullptr, ir);

        const auto& fn = processKernelOf (*ir);
        ASSERT_EQ (4u, fn.stateArrays.size());

        EXPECT_TRUE (fn.stateArrays[0].readOnlyInProcess);
        EXPECT_FALSE (fn.stateArrays[0].compileTimeConstant);

        EXPECT_FALSE (fn.stateArrays[1].readOnlyInProcess);
        EXPECT_FALSE (fn.stateArrays[1].compileTimeConstant);

        EXPECT_FALSE (fn.stateArrays[2].readOnlyInProcess);
        EXPECT_FALSE (fn.stateArrays[2].compileTimeConstant);

        EXPECT_FALSE (fn.stateArrays[3].readOnlyInProcess);
        EXPECT_FALSE (fn.stateArrays[3].compileTimeConstant);

        EXPECT_FALSE (hasConstF (fn, 1.0));
        EXPECT_GE (countInst (fn, YdspIrOp::loadStateArrayF), 4);
    }
}

TEST (YdspOptimizerTests, LicmHoistsReadOnlyStateArrayLoadsAndDependentMathOutOfLoops)
{
    // 1. Sample mode: arrays populated in an init loop (not compile-time constants)
    //    must have both constant-indexed and parameter-indexed loads plus
    //    dependent pow/cos/sin hoisted out of the sample loop, while arrays written
    //    inside the loop or indexed by a loop-variant value remain in the loop.
    {
        YdspDiagnostics diagnostics;

        auto ir = buildIr (R"YDSP(
            processor P {
                input stream in;
                output stream out;
                input parameter int ch = 3;
                state float gain[16];
                state float pan[16];
                state float buf[16];

                init {
                    for i in 0..16 {
                        gain[i] = float (i) * -0.5;
                        pan[i] = float (i) * 0.0625;
                        buf[i] = 0.0;
                    }
                }

                process {
                    let g0 = pow (10.0, gain[0] * 0.05);
                    let gCh = pow (10.0, gain[ch] * 0.05);
                    let p0 = pan[0] * (pi * 0.5);
                    buf[0] = in;
                    let variantIdx = int32 (abs (in) * 15.0) & 15;
                    out = (in * g0 * cos (p0) + in * gCh * sin (p0)) + buf[0] + gain[variantIdx];
                }
            }
            graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
        )YDSP",
                           diagnostics);

        ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
        ASSERT_NE (nullptr, ir);

        const auto& fn = processKernelOf (*ir);
        ASSERT_EQ (1u, fn.loops.size());
        const int header = fn.loops[0].headerBlock;
        const int exit = fn.loops[0].exitBlock;

        const auto countInRange = [&] (int beginBlock, int endBlock, YdspIrOp op)
        {
            int count = 0;

            for (int b = beginBlock; b < endBlock; ++b)
                for (const auto& inst : fn.blocks[static_cast<size_t> (b)].insts)
                    if (inst.op == op)
                        ++count;

            return count;
        };

        // gain[0], gain[ch], pan[0] plus dependent pow/cos/sin hoist into block 0.
        EXPECT_EQ (3, countInRange (0, header, YdspIrOp::loadStateArrayF));
        EXPECT_EQ (2, countInRange (0, header, YdspIrOp::powF));
        EXPECT_EQ (1, countInRange (0, header, YdspIrOp::cosF));
        EXPECT_EQ (1, countInRange (0, header, YdspIrOp::sinF));

        // Only gain[variantIdx] stays inside the sample loop (buf[0] was forwarded from store).
        EXPECT_EQ (0, countInRange (header, exit, YdspIrOp::powF));
        EXPECT_EQ (0, countInRange (header, exit, YdspIrOp::cosF));
        EXPECT_EQ (0, countInRange (header, exit, YdspIrOp::sinF));
        EXPECT_EQ (1, countInRange (header, exit, YdspIrOp::loadStateArrayF));
    }

    // 2. Direct LICM unit check: a loop writing array A[0] keeps A[0] load in the
    //    loop while hoisting read-only array B[0] load to preheader; loop-variant
    //    index load on B stays in the loop.
    {
        YdspDiagnostics diagnostics;
        YdspOptimizer optimizer (diagnostics);

        YdspIrFunction fn;
        fn.stateArrays = {
            { YdspValueType::float32Type, 0, 8, {}, {}, false, false },
            { YdspValueType::float32Type, 8, 8, {}, {}, true, false }
        };
        fn.valueTypes = {
            YdspValueType::int32Type,   // 0: zero
            YdspValueType::int32Type,   // 1: one
            YdspValueType::int32Type,   // 2: bound = 4
            YdspValueType::int32Type,   // 3: i
            YdspValueType::boolType,    // 4: cond
            YdspValueType::int32Type,   // 5: next
            YdspValueType::float32Type, // 6: valA
            YdspValueType::float32Type, // 7: valB_inv
            YdspValueType::float32Type, // 8: valB_var
            YdspValueType::float32Type, // 9: sum1
            YdspValueType::float32Type  // 10: sum2
        };

        fn.blocks.resize (4);
        fn.blocks[0].insts = {
            { YdspIrOp::constI, 0, -1, -1, -1, -1, 0.0, 0 },
            { YdspIrOp::constI, 1, -1, -1, -1, -1, 0.0, 1 },
            { YdspIrOp::constI, 2, -1, -1, -1, -1, 0.0, 4 },
            { YdspIrOp::movI, 3, 0 }
        };
        fn.blocks[1].insts = { ydspInst (YdspIrOp::ltI, 4, 3, 2) };
        fn.blocks[1].term = YdspIrTerm::branchIf;
        fn.blocks[1].termCond = 4;
        fn.blocks[1].termTarget = 2;
        fn.blocks[1].termTarget2 = 3;

        fn.blocks[2].insts = {
            { YdspIrOp::loadStateArrayF, 6, 0, -1, -1, 0 },
            { YdspIrOp::loadStateArrayF, 7, 0, -1, -1, 8 },
            { YdspIrOp::loadStateArrayF, 8, 3, -1, -1, 8 },
            ydspInst (YdspIrOp::addF, 9, 6, 7),
            ydspInst (YdspIrOp::addF, 10, 9, 8),
            { YdspIrOp::storeStateArrayF, -1, 0, 10, -1, 0 },
            ydspInst (YdspIrOp::addI, 5, 3, 1),
            ydspInst (YdspIrOp::movI, 3, 5)
        };
        fn.blocks[2].term = YdspIrTerm::branch;
        fn.blocks[2].termTarget = 1;

        YdspIrLoop loop;
        loop.id = 0;
        loop.headerBlock = 1;
        loop.exitBlock = 3;
        loop.induction = 3;
        loop.bound = { YdspLoopBoundKind::constant, 4 };
        fn.loops.push_back (loop);

        optimizer.loopInvariantCodeMotion (fn);

        // Preheader receives only valB_inv (memIndex 8, index 0).
        const auto hoistedLoad = std::find_if (fn.blocks[0].insts.begin(), fn.blocks[0].insts.end(), [] (const YdspIrInst& inst)
        {
            return inst.op == YdspIrOp::loadStateArrayF;
        });
        ASSERT_NE (fn.blocks[0].insts.end(), hoistedLoad);
        EXPECT_EQ (1, std::count_if (fn.blocks[0].insts.begin(), fn.blocks[0].insts.end(), [] (const YdspIrInst& inst)
        {
            return inst.op == YdspIrOp::loadStateArrayF;
        }));
        EXPECT_EQ (8, hoistedLoad->memIndex);
        EXPECT_EQ (0, hoistedLoad->a);

        // valA (written in loop) and valB_var (loop-variant index) remain in loop body.
        EXPECT_EQ (2, std::count_if (fn.blocks[2].insts.begin(), fn.blocks[2].insts.end(), [] (const YdspIrInst& inst)
        {
            return inst.op == YdspIrOp::loadStateArrayF;
        }));
    }

    // 3. Block mode: pre-loop write loop followed by sample loop reading coefficients
    //    hoists coefficients to the sample loop's preheader, not ahead of the write loop.
    {
        YdspDiagnostics diagnostics;

        auto ir = buildIr (R"YDSP(
            processor P {
                input stream in;
                output stream out;
                input parameter float drive = 0.5;
                state float coeffs[4];
                process block {
                    for k in 0..4 { coeffs[k] = drive * float (k + 1) * 0.25; }
                    for n in 0..blockSize { out[n] = in[n] * (coeffs[0] + coeffs[1]); }
                }
            }
            graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
        )YDSP",
                           diagnostics);

        ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
        ASSERT_NE (nullptr, ir);

        const auto& fn = processKernelOf (*ir);
        ASSERT_EQ (2u, fn.loops.size());

        const auto& writeLoop = fn.loops[0];
        const auto& audioLoop = fn.loops[1];
        const int audioPreheader = audioLoop.headerBlock - 1;

        ASSERT_GE (audioPreheader, writeLoop.exitBlock);

        int loadsInPreheader = 0;
        for (const auto& inst : fn.blocks[static_cast<size_t> (audioPreheader)].insts)
            if (inst.op == YdspIrOp::loadStateArrayF)
                ++loadsInPreheader;

        int loadsInAudioLoop = 0;
        for (int b = audioLoop.headerBlock; b < audioLoop.exitBlock; ++b)
            for (const auto& inst : fn.blocks[static_cast<size_t> (b)].insts)
                if (inst.op == YdspIrOp::loadStateArrayF)
                    ++loadsInAudioLoop;

        EXPECT_EQ (2, loadsInPreheader);
        EXPECT_EQ (0, loadsInAudioLoop);
    }
}

TEST (YdspOptimizerTests, Mixer16AndHoaDecoderEndToEndNumericalEquivalence)
{
    const String mixer16Source = R"YDSP(
        processor Mixer16 {
            input stream in0, in1, in2, in3, in4, in5, in6, in7;
            input stream in8, in9, in10, in11, in12, in13, in14, in15;
            output stream out;
            input event midi;
            state float gain[16];
            state float pan[16];

            init {
                for i in 0..16 {
                    gain[i] = -6.0 + float (i) * 0.5;
                    pan[i] = float (i) / 15.0;
                }
            }

            event midi (e: controlChange) {
                if (e.control >= 0 && e.control < 16) {
                    gain[e.control] = e.value * 12.0 - 12.0;
                }
            }

            process {
                let halfPi = pi * 0.5;
                let l0 = in0 * pow (10.0, gain[0] * 0.05) * cos (pan[0] * halfPi);
                let r0 = in0 * pow (10.0, gain[0] * 0.05) * sin (pan[0] * halfPi);
                let l1 = in1 * pow (10.0, gain[1] * 0.05) * cos (pan[1] * halfPi);
                let r1 = in1 * pow (10.0, gain[1] * 0.05) * sin (pan[1] * halfPi);
                let l2 = in2 * pow (10.0, gain[2] * 0.05) * cos (pan[2] * halfPi);
                let r2 = in2 * pow (10.0, gain[2] * 0.05) * sin (pan[2] * halfPi);
                let l3 = in3 * pow (10.0, gain[3] * 0.05) * cos (pan[3] * halfPi);
                let r3 = in3 * pow (10.0, gain[3] * 0.05) * sin (pan[3] * halfPi);
                let l4 = in4 * pow (10.0, gain[4] * 0.05) * cos (pan[4] * halfPi);
                let r4 = in4 * pow (10.0, gain[4] * 0.05) * sin (pan[4] * halfPi);
                let l5 = in5 * pow (10.0, gain[5] * 0.05) * cos (pan[5] * halfPi);
                let r5 = in5 * pow (10.0, gain[5] * 0.05) * sin (pan[5] * halfPi);
                let l6 = in6 * pow (10.0, gain[6] * 0.05) * cos (pan[6] * halfPi);
                let r6 = in6 * pow (10.0, gain[6] * 0.05) * sin (pan[6] * halfPi);
                let l7 = in7 * pow (10.0, gain[7] * 0.05) * cos (pan[7] * halfPi);
                let r7 = in7 * pow (10.0, gain[7] * 0.05) * sin (pan[7] * halfPi);
                let l8 = in8 * pow (10.0, gain[8] * 0.05) * cos (pan[8] * halfPi);
                let r8 = in8 * pow (10.0, gain[8] * 0.05) * sin (pan[8] * halfPi);
                let l9 = in9 * pow (10.0, gain[9] * 0.05) * cos (pan[9] * halfPi);
                let r9 = in9 * pow (10.0, gain[9] * 0.05) * sin (pan[9] * halfPi);
                let l10 = in10 * pow (10.0, gain[10] * 0.05) * cos (pan[10] * halfPi);
                let r10 = in10 * pow (10.0, gain[10] * 0.05) * sin (pan[10] * halfPi);
                let l11 = in11 * pow (10.0, gain[11] * 0.05) * cos (pan[11] * halfPi);
                let r11 = in11 * pow (10.0, gain[11] * 0.05) * sin (pan[11] * halfPi);
                let l12 = in12 * pow (10.0, gain[12] * 0.05) * cos (pan[12] * halfPi);
                let r12 = in12 * pow (10.0, gain[12] * 0.05) * sin (pan[12] * halfPi);
                let l13 = in13 * pow (10.0, gain[13] * 0.05) * cos (pan[13] * halfPi);
                let r13 = in13 * pow (10.0, gain[13] * 0.05) * sin (pan[13] * halfPi);
                let l14 = in14 * pow (10.0, gain[14] * 0.05) * cos (pan[14] * halfPi);
                let r14 = in14 * pow (10.0, gain[14] * 0.05) * sin (pan[14] * halfPi);
                let l15 = in15 * pow (10.0, gain[15] * 0.05) * cos (pan[15] * halfPi);
                let r15 = in15 * pow (10.0, gain[15] * 0.05) * sin (pan[15] * halfPi);

                let outL = l0 + l1 + l2 + l3 + l4 + l5 + l6 + l7 + l8 + l9 + l10 + l11 + l12 + l13 + l14 + l15;
                let outR = r0 + r1 + r2 + r3 + r4 + r5 + r6 + r7 + r8 + r9 + r10 + r11 + r12 + r13 + r14 + r15;
                out = outL + 0.5 * outR;
            }
        }
        graph G {
            input stream i0, i1, i2, i3, i4, i5, i6, i7, i8, i9, i10, i11, i12, i13, i14, i15;
            input event midi;
            output stream out;
            node m = Mixer16;
            connection {
                midi -> m.midi;
                i0 -> m.in0; i1 -> m.in1; i2 -> m.in2; i3 -> m.in3;
                i4 -> m.in4; i5 -> m.in5; i6 -> m.in6; i7 -> m.in7;
                i8 -> m.in8; i9 -> m.in9; i10 -> m.in10; i11 -> m.in11;
                i12 -> m.in12; i13 -> m.in13; i14 -> m.in14; i15 -> m.in15;
                m.out -> out;
            }
        }
    )YDSP";

    const String hoaDecoderSource = R"YDSP(
        processor HoaDecoder {
            input stream w, y, z, x;
            output stream s0, s1, s2, s3, s4, s5, s6, s7, s8, s9, s10, s11, s12, s13;
            state float M[56] = {
                0.25, 0.0,  0.0,  0.25,
                0.25, 0.25, 0.0,  0.0,
                0.25, 0.0,  0.0, -0.25,
                0.25, -0.25, 0.0, 0.0,
                0.25, 0.0,  0.25, 0.0,
                0.25, 0.0, -0.25, 0.0,
                0.25, 0.15, 0.15, 0.125,
                0.25, -0.15, 0.15, 0.0,
                0.25, 0.15, -0.15, 0.0,
                0.25, -0.15, -0.15, 0.125,
                0.25, 0.0,  0.15, 0.15,
                0.25, 0.0,  0.15, -0.15,
                0.25, 0.0, -0.15, 0.15,
                0.25, 0.0, -0.15, -0.15
            };

            process {
                s0  = M[0]  * w + M[1]  * y + M[2]  * z + M[3]  * x;
                s1  = M[4]  * w + M[5]  * y + M[6]  * z + M[7]  * x;
                s2  = M[8]  * w + M[9]  * y + M[10] * z + M[11] * x;
                s3  = M[12] * w + M[13] * y + M[14] * z + M[15] * x;
                s4  = M[16] * w + M[17] * y + M[18] * z + M[19] * x;
                s5  = M[20] * w + M[21] * y + M[22] * z + M[23] * x;
                s6  = M[24] * w + M[25] * y + M[26] * z + M[27] * x;
                s7  = M[28] * w + M[29] * y + M[30] * z + M[31] * x;
                s8  = M[32] * w + M[33] * y + M[34] * z + M[35] * x;
                s9  = M[36] * w + M[37] * y + M[38] * z + M[39] * x;
                s10 = M[40] * w + M[41] * y + M[42] * z + M[43] * x;
                s11 = M[44] * w + M[45] * y + M[46] * z + M[47] * x;
                s12 = M[48] * w + M[49] * y + M[50] * z + M[51] * x;
                s13 = M[52] * w + M[53] * y + M[54] * z + M[55] * x;
            }
        }
        graph G {
            input stream w, y, z, x;
            output stream o0, o1, o2, o3, o4, o5, o6, o7, o8, o9, o10, o11, o12, o13;
            node d = HoaDecoder;
            connection {
                w -> d.w; y -> d.y; z -> d.z; x -> d.x;
                d.s0 -> o0; d.s1 -> o1; d.s2 -> o2; d.s3 -> o3;
                d.s4 -> o4; d.s5 -> o5; d.s6 -> o6; d.s7 -> o7;
                d.s8 -> o8; d.s9 -> o9; d.s10 -> o10; d.s11 -> o11;
                d.s12 -> o12; d.s13 -> o13;
            }
        }
    )YDSP";

    // IR verification for both patches
    {
        YdspDiagnostics diagnostics;
        auto mixerIr = buildIr (mixer16Source, diagnostics, true);
        ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
        ASSERT_NE (nullptr, mixerIr);

        const auto& mixerFn = processKernelOf (*mixerIr);
        ASSERT_EQ (1u, mixerFn.loops.size());
        const int header = mixerFn.loops[0].headerBlock;
        const int exit = mixerFn.loops[0].exitBlock;

        for (int b = header; b < exit; ++b)
            for (const auto& inst : mixerFn.blocks[static_cast<size_t> (b)].insts)
            {
                EXPECT_NE (YdspIrOp::loadStateArrayF, inst.op);
                EXPECT_NE (YdspIrOp::powF, inst.op);
                EXPECT_NE (YdspIrOp::expF, inst.op);
                EXPECT_NE (YdspIrOp::cosF, inst.op);
                EXPECT_NE (YdspIrOp::sinF, inst.op);
            }

        auto hoaIr = buildIr (hoaDecoderSource, diagnostics, true);
        ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
        ASSERT_NE (nullptr, hoaIr);

        const auto& hoaFn = processKernelOf (*hoaIr);
        EXPECT_EQ (0, countInst (hoaFn, YdspIrOp::loadStateArrayF));
        EXPECT_LE (countInst (hoaFn, YdspIrOp::mulF), 36);

        auto packed = buildIr (hoaDecoderSource, diagnostics, true, true);
        ASSERT_NE (nullptr, packed) << diagnostics.toString();
        EXPECT_GT (countInst (processKernelOf (*packed), YdspIrOp::subF), 0);
        auto strict = buildIr (hoaDecoderSource, diagnostics, false, true);
        ASSERT_NE (nullptr, strict) << diagnostics.toString();
        EXPECT_GT (countInst (processKernelOf (*strict), YdspIrOp::subF), 0);
    }

    YdspCompileOptions baselineOptions;
    baselineOptions.targetPolicy = YdspTargetPolicy::baseline;
    baselineOptions.baselineTarget = YdspNativeTarget::scalar;
    baselineOptions.optimizationTier = YdspOptimizationTier::baseline;
    baselineOptions.fastMath = false;

    YdspCompileOptions fastOptions;
    fastOptions.targetPolicy = YdspTargetPolicy::host;
    fastOptions.optimizationTier = YdspOptimizationTier::automatic;
    fastOptions.fastMath = true;

    constexpr int numSamples = 64;

    // End-to-end Mixer16 execution equivalence (including mid-block CC event)
    {
        YdspCompiler compiler;
        auto refResult = compiler.compile (mixer16Source, baselineOptions);
        ASSERT_TRUE (refResult.wasOk()) << compiler.getDiagnostics().toString();
        auto optResult = compiler.compile (mixer16Source, fastOptions);
        ASSERT_TRUE (optResult.wasOk()) << compiler.getDiagnostics().toString();

        auto refGraphOwner = std::move (refResult).getValue();
        auto& refGraph = *refGraphOwner;
        auto optGraphOwner = std::move (optResult).getValue();
        auto& optGraph = *optGraphOwner;

        refGraph.prepare (48000.0, numSamples);
        optGraph.prepare (48000.0, numSamples);

        std::vector<std::vector<float>> inputs (16, std::vector<float> (static_cast<size_t> (numSamples)));
        std::vector<YdspInputBuffer> inputBuffers;

        for (int ch = 0; ch < 16; ++ch)
        {
            for (int n = 0; n < numSamples; ++n)
                inputs[static_cast<size_t> (ch)][static_cast<size_t> (n)] = 0.05f * static_cast<float> (ch + 1) + 0.01f * static_cast<float> (n);

            inputBuffers.emplace_back (Span<const float> (inputs[static_cast<size_t> (ch)]));
        }

        std::vector<float> refOut (numSamples), optOut (numSamples);
        std::vector<YdspOutputBuffer> refOutputs { Span<float> (refOut) };
        std::vector<YdspOutputBuffer> optOutputs { Span<float> (optOut) };

        MidiBuffer midi;
        midi.addEvent (MidiMessage::controllerEvent (1, 3, 100), 16);
        const MidiBuffer* midiPtrs[] { &midi };

        ASSERT_EQ (YdspProcessResult::ok, refGraph.process ({ inputBuffers, refOutputs, numSamples, Span<const MidiBuffer*> (midiPtrs, 1) }));
        ASSERT_EQ (YdspProcessResult::ok, optGraph.process ({ inputBuffers, optOutputs, numSamples, Span<const MidiBuffer*> (midiPtrs, 1) }));

        for (int n = 0; n < numSamples; ++n)
            EXPECT_NEAR (refOut[static_cast<size_t> (n)], optOut[static_cast<size_t> (n)], 1e-4f) << "sample " << n;
    }

    // End-to-end HoaDecoder execution equivalence
    for (const bool fastMath : { false, true })
    {
        fastOptions.fastMath = fastMath;
        YdspCompiler compiler;
        auto refResult = compiler.compile (hoaDecoderSource, baselineOptions);
        ASSERT_TRUE (refResult.wasOk()) << compiler.getDiagnostics().toString();
        auto optResult = compiler.compile (hoaDecoderSource, fastOptions);
        ASSERT_TRUE (optResult.wasOk()) << compiler.getDiagnostics().toString();

        auto refGraphOwner = std::move (refResult).getValue();
        auto& refGraph = *refGraphOwner;
        auto optGraphOwner = std::move (optResult).getValue();
        auto& optGraph = *optGraphOwner;

        refGraph.prepare (48000.0, numSamples);
        optGraph.prepare (48000.0, numSamples);

        std::vector<std::vector<float>> inputs (4, std::vector<float> (static_cast<size_t> (numSamples)));
        std::vector<YdspInputBuffer> inputBuffers;

        for (int ch = 0; ch < 4; ++ch)
        {
            for (int n = 0; n < numSamples; ++n)
                inputs[static_cast<size_t> (ch)][static_cast<size_t> (n)] = std::sin (0.1f * static_cast<float> (n + ch * 3));

            inputBuffers.emplace_back (Span<const float> (inputs[static_cast<size_t> (ch)]));
        }

        std::vector<std::vector<float>> refOut (14, std::vector<float> (static_cast<size_t> (numSamples)));
        std::vector<std::vector<float>> optOut (14, std::vector<float> (static_cast<size_t> (numSamples)));
        std::vector<YdspOutputBuffer> refOutputs, optOutputs;

        for (int ch = 0; ch < 14; ++ch)
        {
            refOutputs.emplace_back (Span<float> (refOut[static_cast<size_t> (ch)]));
            optOutputs.emplace_back (Span<float> (optOut[static_cast<size_t> (ch)]));
        }

        ASSERT_EQ (YdspProcessResult::ok, refGraph.process ({ inputBuffers, refOutputs, numSamples }));
        ASSERT_EQ (YdspProcessResult::ok, optGraph.process ({ inputBuffers, optOutputs, numSamples }));

        if (! fastMath)
            for (int ch = 0; ch < 14; ++ch)
                EXPECT_EQ (0, std::memcmp (refOut[ch].data(), optOut[ch].data(), numSamples * sizeof (float))) << ch;

        for (int ch = 0; ch < 14; ++ch)
            for (int n = 0; n < numSamples; ++n)
                EXPECT_NEAR (refOut[static_cast<size_t> (ch)][static_cast<size_t> (n)],
                             optOut[static_cast<size_t> (ch)][static_cast<size_t> (n)],
                             1e-5f)
                    << "channel " << ch << " sample " << n;
    }
}


TEST (YdspOptimizerTests, AlgebraicIdentitiesRewriteAnOperationWithAConstantOperand)
{
    const auto f32 = YdspValueType::float32Type;
    const auto i32 = YdspValueType::int32Type;
    const auto flag = YdspValueType::boolType;

    struct Case
    {
        YdspIrOp op;
        YdspValueType type;
        bool literalFirst;
        double literal; // the constant operand: an integer or a truth value for the operations taking one
        bool fastMath;
        YdspIrOp expected; // a move of the other operand, a constant, or the operation left as it is
        double expectedConstant;
    };

    const Case cases[] {
        { YdspIrOp::addF, f32, false, 0.0, true, YdspIrOp::movF, 0.0 },
        { YdspIrOp::addF, f32, true, 0.0, true, YdspIrOp::movF, 0.0 },
        { YdspIrOp::addF, f32, false, 0.0, false, YdspIrOp::addF, 0.0 },
        { YdspIrOp::addI, i32, false, 0.0, false, YdspIrOp::movI, 0.0 },
        { YdspIrOp::addI, i32, true, 0.0, false, YdspIrOp::movI, 0.0 },
        { YdspIrOp::subF, f32, true, 0.0, true, YdspIrOp::subF, 0.0 },
        { YdspIrOp::subI, i32, false, 0.0, false, YdspIrOp::movI, 0.0 },
        { YdspIrOp::subI, i32, true, 0.0, false, YdspIrOp::subI, 0.0 },

        { YdspIrOp::mulF, f32, false, 1.0, false, YdspIrOp::movF, 0.0 },
        { YdspIrOp::mulF, f32, true, 1.0, false, YdspIrOp::movF, 0.0 },
        { YdspIrOp::mulF, f32, false, 0.0, true, YdspIrOp::constF, 0.0 },
        { YdspIrOp::mulF, f32, true, 0.0, true, YdspIrOp::constF, 0.0 },
        { YdspIrOp::mulF, f32, false, 0.0, false, YdspIrOp::mulF, 0.0 },
        { YdspIrOp::mulI, i32, false, 1.0, false, YdspIrOp::movI, 0.0 },
        { YdspIrOp::mulI, i32, true, 1.0, false, YdspIrOp::movI, 0.0 },
        { YdspIrOp::mulI, i32, false, 0.0, false, YdspIrOp::constI, 0.0 },

        { YdspIrOp::divF, f32, false, 1.0, false, YdspIrOp::movF, 0.0 },
        { YdspIrOp::divF, f32, true, 1.0, false, YdspIrOp::divF, 0.0 },
        { YdspIrOp::divF, f32, false, 0.0, true, YdspIrOp::divF, 0.0 },
        { YdspIrOp::divF, f32, false, std::numeric_limits<double>::infinity(), true, YdspIrOp::divF, 0.0 },
        { YdspIrOp::divI, i32, false, 1.0, false, YdspIrOp::movI, 0.0 },
        { YdspIrOp::modI, i32, false, 1.0, false, YdspIrOp::constI, 0.0 },

        { YdspIrOp::andI, i32, false, 0.0, false, YdspIrOp::constI, 0.0 },
        { YdspIrOp::andI, i32, true, 0.0, false, YdspIrOp::constI, 0.0 },
        { YdspIrOp::andI, i32, false, -1.0, false, YdspIrOp::movI, 0.0 },
        { YdspIrOp::andI, i32, true, -1.0, false, YdspIrOp::movI, 0.0 },
        { YdspIrOp::orI, i32, false, 0.0, false, YdspIrOp::movI, 0.0 },
        { YdspIrOp::orI, i32, true, 0.0, false, YdspIrOp::movI, 0.0 },
        { YdspIrOp::orI, i32, false, -1.0, false, YdspIrOp::constI, -1.0 },
        { YdspIrOp::orI, i32, true, -1.0, false, YdspIrOp::constI, -1.0 },
        { YdspIrOp::xorI, i32, false, 0.0, false, YdspIrOp::movI, 0.0 },
        { YdspIrOp::xorI, i32, true, 0.0, false, YdspIrOp::movI, 0.0 },
        { YdspIrOp::shlI, i32, false, 0.0, false, YdspIrOp::movI, 0.0 },
        { YdspIrOp::shrI, i32, false, 0.0, false, YdspIrOp::movI, 0.0 },
        { YdspIrOp::shlI, i32, true, 0.0, false, YdspIrOp::shlI, 0.0 },

        { YdspIrOp::andB, flag, false, 1.0, false, YdspIrOp::movB, 0.0 },
        { YdspIrOp::andB, flag, true, 1.0, false, YdspIrOp::movB, 0.0 },
        { YdspIrOp::andB, flag, false, 0.0, false, YdspIrOp::constB, 0.0 },
        { YdspIrOp::andB, flag, true, 0.0, false, YdspIrOp::andB, 0.0 },
        { YdspIrOp::orB, flag, false, 0.0, false, YdspIrOp::movB, 0.0 },
        { YdspIrOp::orB, flag, true, 0.0, false, YdspIrOp::movB, 0.0 },
        { YdspIrOp::orB, flag, false, 1.0, false, YdspIrOp::constB, 1.0 },
        { YdspIrOp::orB, flag, true, 1.0, false, YdspIrOp::orB, 0.0 },
    };

    for (const auto& item : cases)
    {
        YdspDiagnostics diagnostics;
        YdspOptimizer optimizer (diagnostics);
        YdspIrFunction fn;
        fn.fastMath = item.fastMath;
        fn.valueTypes.assign (3, item.type);
        fn.blocks.resize (1);

        auto& instructions = fn.blocks[0].insts;
        instructions = {
            ydspInst (YdspIrOp::loadParam, 0, 0),
            ydspInst (item.type == f32 ? YdspIrOp::constF : (item.type == i32 ? YdspIrOp::constI : YdspIrOp::constB), 1),
            item.literalFirst ? ydspInst (item.op, 2, 1, 0) : ydspInst (item.op, 2, 0, 1)
        };

        if (item.type == f32)
            instructions[1].fvalue = item.literal;
        else if (item.type == i32)
            instructions[1].ivalue = static_cast<int64> (item.literal);
        else
            instructions[1].bvalue = item.literal != 0.0;

        const auto description = "op " + String (static_cast<int> (item.op)) + (item.literalFirst ? " of the constant " : " by the constant ") + String (item.literal);
        const bool rewritten = item.expected != item.op;

        EXPECT_EQ (rewritten, optimizer.algebraicSimplification (fn)) << description;
        ASSERT_EQ (3u, instructions.size()) << description;

        const auto& result = instructions[2];
        EXPECT_EQ (item.expected, result.op) << description;

        if (isMoveOpcode (item.expected))
        {
            EXPECT_EQ (0, result.a) << description;
            EXPECT_EQ (-1, result.b) << description;
        }
        else if (rewritten)
        {
            EXPECT_EQ (-1, result.a) << description;
            EXPECT_EQ (-1, result.b) << description;

            if (item.expected == YdspIrOp::constF)
                EXPECT_EQ (item.expectedConstant, result.fvalue) << description;
            else if (item.expected == YdspIrOp::constI)
                EXPECT_EQ (static_cast<int64> (item.expectedConstant), result.ivalue) << description;
            else
                EXPECT_EQ (item.expectedConstant != 0.0, result.bvalue) << description;
        }
        else
        {
            EXPECT_EQ (item.literalFirst ? 1 : 0, result.a) << description;
            EXPECT_EQ (item.literalFirst ? 0 : 1, result.b) << description;
        }
    }
}

TEST (YdspOptimizerTests, RemainderByAPowerOfTwoIsMaskedOnlyForAProvenNonNegativeDividend)
{
    // Runs the pass, and tells whether the remainder at the given index became a mask of the divisor minus one
    const auto masks = [] (YdspIrFunction& fn, size_t remainder, size_t divisor)
    {
        YdspDiagnostics diagnostics;
        YdspOptimizer optimizer (diagnostics);
        fn.valueTypes.assign (8, YdspValueType::int32Type);

        const bool changed = optimizer.algebraicSimplification (fn);
        const auto& instructions = fn.blocks[0].insts;
        const bool masked = instructions[remainder].op == YdspIrOp::andI;

        EXPECT_EQ (masked, changed);
        EXPECT_EQ (masked ? YdspIrOp::andI : YdspIrOp::modI, instructions[remainder].op);
        EXPECT_EQ (masked ? 7 : 8, instructions[divisor].ivalue);

        return masked;
    };

    const auto constant = [] (int result, int64 value)
    {
        auto inst = ydspInst (YdspIrOp::constI, result);
        inst.ivalue = value;
        return inst;
    };

    // A constant: its sign is known
    for (const int64 dividend : { int64 { 5 }, int64 { -5 } })
    {
        YdspIrFunction fn;
        fn.blocks.resize (1);
        fn.blocks[0].insts = { constant (0, dividend), constant (1, 8), ydspInst (YdspIrOp::modI, 2, 0, 1) };
        EXPECT_EQ (dividend >= 0, masks (fn, 2, 1)) << dividend;
    }

    // A value masked by a non-negative constant, on either side, has its sign bit cleared
    for (const bool maskFirst : { false, true })
    {
        YdspIrFunction fn;
        fn.blocks.resize (1);
        fn.blocks[0].insts = {
            ydspInst (YdspIrOp::loadParam, 0, 0),
            constant (1, 255),
            maskFirst ? ydspInst (YdspIrOp::andI, 2, 1, 0) : ydspInst (YdspIrOp::andI, 2, 0, 1),
            constant (3, 8),
            ydspInst (YdspIrOp::modI, 4, 2, 3)
        };
        EXPECT_TRUE (masks (fn, 4, 3)) << maskFirst;
    }

    // Two unknown values masking each other prove nothing
    {
        YdspIrFunction fn;
        fn.blocks.resize (1);
        fn.blocks[0].insts = {
            ydspInst (YdspIrOp::loadParam, 0, 0),
            ydspInst (YdspIrOp::loadParam, 1, 1),
            ydspInst (YdspIrOp::andI, 2, 0, 1),
            constant (3, 8),
            ydspInst (YdspIrOp::modI, 4, 2, 3)
        };
        EXPECT_FALSE (masks (fn, 4, 3));
    }

    // Copies are followed back to a constant, but no further than four of them
    for (const int numCopies : { 3, 4 })
    {
        YdspIrFunction fn;
        fn.blocks.resize (1);
        auto& instructions = fn.blocks[0].insts;
        instructions.push_back (constant (0, 5));

        for (int copy = 1; copy <= numCopies; ++copy)
            instructions.push_back (ydspInst (YdspIrOp::movI, copy, copy - 1));

        instructions.push_back (constant (6, 8));
        instructions.push_back (ydspInst (YdspIrOp::modI, 7, numCopies, 6));

        EXPECT_EQ (numCopies < 4, masks (fn, instructions.size() - 1, instructions.size() - 2)) << numCopies;
    }

    // A value that is written twice is non-negative only as the induction of a loop counting up from a constant
    for (const bool isInduction : { false, true })
    {
        YdspIrFunction fn;
        fn.blocks.resize (1);
        fn.blocks[0].insts = {
            constant (0, 0),
            ydspInst (YdspIrOp::movI, 1, 0),
            constant (2, 8),
            ydspInst (YdspIrOp::modI, 3, 1, 2),
            constant (4, 1),
            ydspInst (YdspIrOp::addI, 1, 1, 4)
        };

        if (isInduction)
        {
            YdspIrLoop loop;
            loop.induction = 1;
            loop.bound.kind = YdspLoopBoundKind::constant;
            loop.bound.constant = 16;
            fn.loops.push_back (loop);
        }

        EXPECT_EQ (isInduction, masks (fn, 3, 2)) << isInduction;
    }
}

TEST (YdspOptimizerTests, OppositeRotationsShareOnlyStableFastMathAngles)
{
    for (const bool fast : { false, true })
        for (const bool overwrite : { false, true })
        {
            YdspDiagnostics diagnostics;
            YdspOptimizer optimizer (diagnostics);
            YdspIrFunction fn;
            fn.fastMath = fast;
            fn.valueTypes.assign (9, YdspValueType::float32Type);
            fn.blocks.resize (1);
            auto& insts = fn.blocks[0].insts;
            using Op = YdspIrOp;
            insts = {
                { Op::loadParam, 0 }, { Op::constF, 1, -1, -1, -1, -1, 0.5 },
                { Op::constF, 2, -1, -1, -1, -1, -0.5 },
                { Op::mulF, 3, 1, 0 }, { Op::cosF, 4, 3 }, { Op::sinF, 5, 3 },
                { Op::mulF, 6, 2, 0 }, { Op::cosF, 7, 6 }, { Op::sinF, 8, 6 }
            };
            if (overwrite)
                insts.insert (insts.begin() + 6, YdspIrInst { Op::loadParam, 0 });

            const bool shared = fast && ! overwrite;
            EXPECT_EQ (shared, optimizer.algebraicSimplification (fn));
            EXPECT_EQ (shared ? Op::movF : Op::cosF, insts[insts.size() - 2].op);
            EXPECT_EQ (shared ? 4 : 6, insts[insts.size() - 2].a);
            EXPECT_EQ (shared ? Op::negF : Op::sinF, insts.back().op);
            EXPECT_EQ (shared ? 5 : 6, insts.back().a);
        }
}

TEST (YdspOptimizerTests, ConstantProductsAreNotCombinedAcrossTypesOrOutOfRange)
{
    for (const bool mixedTypes : { false, true })
    {
        YdspDiagnostics diagnostics;
        YdspOptimizer optimizer (diagnostics);
        YdspIrFunction fn;
        fn.fastMath = true;
        fn.valueTypes.assign (5, YdspValueType::float64Type);
        fn.blocks.resize (1);
        fn.blocks[0].insts = {
            ydspInst (YdspIrOp::loadParam, 0, 0),
            ydspInst (YdspIrOp::constF, 1),
            ydspInst (YdspIrOp::constF, 2),
            ydspInst (YdspIrOp::mulF, 3, 0, 1),
            ydspInst (YdspIrOp::mulF, 4, 3, 2)
        };

        // Either the outer constant is of another type, or the product of the two overflows
        if (mixedTypes)
            fn.valueTypes[2] = YdspValueType::float32Type;

        fn.blocks[0].insts[1].fvalue = mixedTypes ? 0.5 : 1.0e200;
        fn.blocks[0].insts[2].fvalue = mixedTypes ? 0.25 : 1.0e200;

        EXPECT_FALSE (optimizer.algebraicSimplification (fn)) << mixedTypes;
        EXPECT_EQ (5u, fn.blocks[0].insts.size()) << mixedTypes;
        EXPECT_EQ (2, countInst (fn, YdspIrOp::mulF)) << mixedTypes;
    }
}

TEST (YdspOptimizerTests, ConstantExponentPowerOfAScalarBaseIsSplatToTheLanesOfTheResult)
{
    for (const double exponent : { 0.0, 0.5, 2.0 })
    {
        YdspDiagnostics diagnostics;
        YdspOptimizer optimizer (diagnostics);
        YdspIrFunction fn;
        fn.fastMath = true;
        fn.valueTypes.assign (3, YdspValueType::float32Type);
        fn.valueLanes = { 1, 1, 4 };
        fn.blocks.resize (1);

        auto& instructions = fn.blocks[0].insts;
        instructions = {
            ydspInst (YdspIrOp::loadParam, 0, 0),
            ydspInst (YdspIrOp::constF, 1),
            ydspInst (YdspIrOp::powF, 2, 0, 1)
        };
        instructions[1].fvalue = exponent;

        EXPECT_TRUE (optimizer.algebraicSimplification (fn)) << exponent;
        ASSERT_GE (instructions.size(), 4u) << exponent;
        ASSERT_EQ (instructions.size(), fn.valueTypes.size()) << exponent;

        const auto& inserted = instructions[2];
        const auto& result = instructions.back();
        EXPECT_EQ (3, inserted.result) << exponent;
        EXPECT_EQ (2, result.result) << exponent;

        if (exponent == 0.0)
        {
            // One, on every lane
            EXPECT_EQ (3, result.a);
            EXPECT_EQ (YdspIrOp::constF, inserted.op);
            EXPECT_EQ (1.0, inserted.fvalue);
            EXPECT_EQ (1, fn.laneCountOf (3));
            EXPECT_EQ (YdspIrOp::vsplat, result.op);
            continue;
        }

        EXPECT_EQ (YdspIrOp::vsplat, inserted.op) << exponent;
        EXPECT_EQ (0, inserted.a) << exponent;
        EXPECT_EQ (4, fn.laneCountOf (3)) << exponent;
        if (exponent == 0.5)
        {
            const auto& argument = instructions[instructions.size() - 3];
            const auto& root = instructions[instructions.size() - 2];
            EXPECT_EQ (YdspIrOp::selectB, argument.op);
            EXPECT_EQ (inserted.result, argument.c);
            EXPECT_EQ (YdspIrOp::sqrtF, root.op);
            EXPECT_EQ (argument.result, root.a);
            EXPECT_EQ (4, fn.laneCountOf (root.result));
            EXPECT_EQ (YdspIrOp::absF, result.op);
            EXPECT_EQ (root.result, result.a);
            continue;
        }

        EXPECT_EQ (YdspIrOp::mulF, result.op);
        EXPECT_EQ (3, result.a);
        EXPECT_EQ (3, result.b);
    }
}

TEST (YdspOptimizerTests, ConstantExponentPowerIsSpecializedInFloat64)
{
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);
    YdspIrFunction fn;
    fn.fastMath = true;
    fn.valueTypes.assign (3, YdspValueType::float64Type);
    fn.blocks.resize (1);

    auto& instructions = fn.blocks[0].insts;
    instructions = {
        ydspInst (YdspIrOp::loadParam, 0, 0),
        ydspInst (YdspIrOp::constF, 1),
        ydspInst (YdspIrOp::powF, 2, 0, 1)
    };
    instructions[1].fvalue = 2.0;

    EXPECT_TRUE (optimizer.algebraicSimplification (fn));
    ASSERT_EQ (3u, instructions.size());
    EXPECT_EQ (YdspIrOp::mulF, instructions[2].op);
    EXPECT_EQ (0, instructions[2].a);
    EXPECT_EQ (0, instructions[2].b);
}

TEST (YdspOptimizerTests, ConstantFoldingEvaluatesComparisonsAndLogic)
{
    struct Case
    {
        YdspIrOp op;
        YdspValueType type;
        double a;
        double b;
        bool expected;
    };

    const auto f64 = YdspValueType::float64Type;
    const auto i32 = YdspValueType::int32Type;
    const auto flag = YdspValueType::boolType;

    const Case cases[] {
        { YdspIrOp::eqF, f64, 2.0, 2.0, true },
        { YdspIrOp::eqF, f64, 2.0, 3.0, false },
        { YdspIrOp::neF, f64, 2.0, 3.0, true },
        { YdspIrOp::neF, f64, 2.0, 2.0, false },
        { YdspIrOp::ltF, f64, 2.0, 3.0, true },
        { YdspIrOp::leF, f64, 2.0, 2.0, true },
        { YdspIrOp::leF, f64, 3.0, 2.0, false },
        { YdspIrOp::gtF, f64, 3.0, 2.0, true },
        { YdspIrOp::geF, f64, 2.0, 2.0, true },
        { YdspIrOp::geF, f64, 1.0, 2.0, false },

        { YdspIrOp::eqI, i32, 4.0, 4.0, true },
        { YdspIrOp::neI, i32, 3.0, 4.0, true },
        { YdspIrOp::neI, i32, 4.0, 4.0, false },
        { YdspIrOp::ltI, i32, -1.0, 4.0, true },
        { YdspIrOp::leI, i32, 4.0, 4.0, true },
        { YdspIrOp::leI, i32, 5.0, 4.0, false },
        { YdspIrOp::gtI, i32, 5.0, 4.0, true },
        { YdspIrOp::geI, i32, 4.0, 4.0, true },

        { YdspIrOp::andB, flag, 1.0, 1.0, true },
        { YdspIrOp::andB, flag, 1.0, 0.0, false },
        { YdspIrOp::orB, flag, 1.0, 0.0, true },
        { YdspIrOp::orB, flag, 0.0, 0.0, false },
    };

    for (const auto& item : cases)
    {
        YdspDiagnostics diagnostics;
        YdspOptimizer optimizer (diagnostics);
        YdspIrFunction fn;
        fn.valueTypes = { item.type, item.type, flag };
        fn.blocks.resize (1);

        const auto constantOp = item.type == f64 ? YdspIrOp::constF : (item.type == i32 ? YdspIrOp::constI : YdspIrOp::constB);
        auto& instructions = fn.blocks[0].insts;
        instructions = { ydspInst (constantOp, 0), ydspInst (constantOp, 1), ydspInst (item.op, 2, 0, 1) };

        for (const auto operand : { 0, 1 })
        {
            const auto value = operand == 0 ? item.a : item.b;
            instructions[static_cast<size_t> (operand)].fvalue = value;
            instructions[static_cast<size_t> (operand)].ivalue = static_cast<int64> (value);
            instructions[static_cast<size_t> (operand)].bvalue = value != 0.0;
        }

        const auto description = "op " + String (static_cast<int> (item.op)) + " of " + String (item.a) + " and " + String (item.b);

        ASSERT_TRUE (optimizer.constantFolding (fn)) << description;
        EXPECT_EQ (YdspIrOp::constB, instructions[2].op) << description;
        EXPECT_EQ (item.expected, instructions[2].bvalue) << description;
        EXPECT_EQ (-1, instructions[2].a) << description;
        EXPECT_EQ (-1, instructions[2].b) << description;
    }
}

TEST (YdspOptimizerTests, ConstantFoldingReadsBoolsStoredAsIntegers)
{
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);
    YdspIrFunction fn;
    fn.valueTypes = {
        YdspValueType::boolType,    // 0: true
        YdspValueType::boolType,    // 1: false
        YdspValueType::int32Type,   // 2: the variable holding true
        YdspValueType::int32Type,   // 3: the variable holding false
        YdspValueType::boolType,    // 4: ! true
        YdspValueType::boolType,    // 5: true && true
        YdspValueType::boolType,    // 6: false || true
        YdspValueType::float32Type, // 7: 1.0
        YdspValueType::float32Type, // 8: 2.0
        YdspValueType::float32Type  // 9: true ? 1.0 : 2.0
    };
    fn.blocks.resize (1);

    auto& instructions = fn.blocks[0].insts;
    instructions = {
        ydspInst (YdspIrOp::constB, 0),
        ydspInst (YdspIrOp::constB, 1),
        ydspInst (YdspIrOp::movI, 2, 0),
        ydspInst (YdspIrOp::movI, 3, 1),
        ydspInst (YdspIrOp::notB, 4, 2),
        ydspInst (YdspIrOp::andB, 5, 2, 2),
        ydspInst (YdspIrOp::orB, 6, 3, 2),
        ydspInst (YdspIrOp::constF, 7),
        ydspInst (YdspIrOp::constF, 8),
        ydspInst (YdspIrOp::selectB, 9, 2, 7, 8)
    };
    instructions[0].bvalue = true;
    instructions[7].fvalue = 1.0;
    instructions[8].fvalue = 2.0;

    ASSERT_TRUE (optimizer.constantFolding (fn));
    EXPECT_EQ (YdspIrOp::constB, instructions[4].op);
    EXPECT_FALSE (instructions[4].bvalue);
    EXPECT_EQ (YdspIrOp::constB, instructions[5].op);
    EXPECT_TRUE (instructions[5].bvalue);
    EXPECT_EQ (YdspIrOp::constB, instructions[6].op);
    EXPECT_TRUE (instructions[6].bvalue);
    EXPECT_EQ (YdspIrOp::constF, instructions[9].op);
    EXPECT_EQ (1.0, instructions[9].fvalue);
}

TEST (YdspOptimizerTests, AlgebraicSimplificationReadsBoolsStoredAsIntegers)
{
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);
    YdspIrFunction fn;
    fn.valueTypes.assign (8, YdspValueType::boolType);
    fn.blocks.resize (1);

    // 0 is unknown, 1 and 2 are variables holding true and false.
    auto& instructions = fn.blocks[0].insts;
    instructions = {
        ydspInst (YdspIrOp::loadParam, 0, 0),
        ydspInst (YdspIrOp::constI, 1),
        ydspInst (YdspIrOp::constI, 2),
        ydspInst (YdspIrOp::andB, 3, 0, 1),
        ydspInst (YdspIrOp::andB, 4, 0, 2),
        ydspInst (YdspIrOp::orB, 5, 0, 1),
        ydspInst (YdspIrOp::orB, 6, 0, 2),
        ydspInst (YdspIrOp::orB, 7, 1, 0)
    };
    instructions[1].ivalue = 1;

    ASSERT_TRUE (optimizer.algebraicSimplification (fn));
    EXPECT_EQ (YdspIrOp::movB, instructions[3].op);
    EXPECT_EQ (YdspIrOp::constB, instructions[4].op);
    EXPECT_FALSE (instructions[4].bvalue);
    EXPECT_EQ (YdspIrOp::constB, instructions[5].op);
    EXPECT_TRUE (instructions[5].bvalue);
    EXPECT_EQ (YdspIrOp::movB, instructions[6].op);
    EXPECT_EQ (YdspIrOp::orB, instructions[7].op);
}

TEST (YdspOptimizerTests, ConstantFoldingEvaluatesRemainderClampAndSign)
{
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);
    YdspIrFunction fn;
    fn.valueTypes.assign (10, YdspValueType::int32Type);
    fn.valueTypes[0] = fn.valueTypes[1] = fn.valueTypes[2] = YdspValueType::float64Type;
    fn.blocks.resize (1);

    auto& instructions = fn.blocks[0].insts;
    instructions = {
        ydspInst (YdspIrOp::constF, 0),
        ydspInst (YdspIrOp::constF, 1),
        ydspInst (YdspIrOp::fmodF, 2, 0, 1),
        ydspInst (YdspIrOp::constI, 3),
        ydspInst (YdspIrOp::constI, 4),
        ydspInst (YdspIrOp::constI, 5),
        ydspInst (YdspIrOp::clampI, 6, 5, 4, 3),
        ydspInst (YdspIrOp::signI, 7, 3),
        ydspInst (YdspIrOp::signI, 8, 4),
        ydspInst (YdspIrOp::signI, 9, 5)
    };
    instructions[0].fvalue = -0x1p56;
    instructions[1].fvalue = 3.0;
    instructions[3].ivalue = -15;
    instructions[4].ivalue = 0;
    instructions[5].ivalue = 10;

    ASSERT_TRUE (optimizer.constantFolding (fn));

    EXPECT_EQ (YdspIrOp::constF, instructions[2].op);
    EXPECT_EQ (-1.0, instructions[2].fvalue);
    EXPECT_EQ (YdspIrOp::constI, instructions[6].op);
    EXPECT_EQ (-15, instructions[6].ivalue);
    EXPECT_EQ (YdspIrOp::constI, instructions[7].op);
    EXPECT_EQ (-1, instructions[7].ivalue);
    EXPECT_EQ (YdspIrOp::constI, instructions[8].op);
    EXPECT_EQ (0, instructions[8].ivalue);
    EXPECT_EQ (YdspIrOp::constI, instructions[9].op);
    EXPECT_EQ (1, instructions[9].ivalue);
}

TEST (YdspOptimizerTests, ConstantFoldingKeepsTheElementsATableDoesNotHold)
{
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);
    YdspIrFunction fn;
    fn.valueTypes.assign (6, YdspValueType::int32Type);
    fn.valueTypes[1] = fn.valueTypes[3] = YdspValueType::float32Type;

    // Both tables are longer than the values their initializer lists gave them
    YdspIrFunction::StateArray floats;
    floats.type = YdspValueType::float32Type;
    floats.length = 4;
    floats.constFloatValues = { 1.0, 2.0 };
    floats.compileTimeConstant = true;

    YdspIrFunction::StateArray integers;
    integers.type = YdspValueType::int32Type;
    integers.length = 4;
    integers.constIntValues = { 7 };
    integers.compileTimeConstant = true;

    fn.stateArrays = { floats, integers };
    fn.blocks.resize (1);

    auto& instructions = fn.blocks[0].insts;
    instructions = {
        ydspInst (YdspIrOp::constI, 0),
        ydspInst (YdspIrOp::loadStateArrayF, 1, 0),
        ydspInst (YdspIrOp::constI, 2),
        ydspInst (YdspIrOp::loadStateArrayF, 3, 2),
        ydspInst (YdspIrOp::loadStateArrayI, 4, 2),

        // A float load whose result is an integer reads no table
        ydspInst (YdspIrOp::loadStateArrayF, 5, 0)
    };
    instructions[0].ivalue = 1;
    instructions[2].ivalue = 3;

    for (auto& inst : instructions)
        if (inst.op != YdspIrOp::constI)
            inst.memIndex = 0;

    ASSERT_TRUE (optimizer.constantFolding (fn));

    EXPECT_EQ (YdspIrOp::constF, instructions[1].op);
    EXPECT_EQ (2.0, instructions[1].fvalue);
    EXPECT_EQ (YdspIrOp::loadStateArrayF, instructions[3].op);
    EXPECT_EQ (YdspIrOp::loadStateArrayI, instructions[4].op);
    EXPECT_EQ (YdspIrOp::loadStateArrayF, instructions[5].op);
}

TEST (YdspOptimizerTests, ConstantFoldingFoldsAPhiOfOneConstantAndItself)
{
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);
    YdspIrFunction fn;
    fn.valueTypes = { YdspValueType::float64Type, YdspValueType::float64Type };
    fn.blocks.resize (2);
    fn.blocks[0].insts = { ydspInst (YdspIrOp::constF, 0) };
    fn.blocks[0].insts[0].fvalue = 2.5;
    fn.blocks[1].insts = { ydspInst (YdspIrOp::phi, 1) };
    fn.blocks[1].insts[0].phiIncoming = { { 0, 0 }, { 1, 1 } };

    ASSERT_TRUE (optimizer.constantFolding (fn));

    const auto& folded = fn.blocks[1].insts[0];
    EXPECT_EQ (YdspIrOp::constF, folded.op);
    EXPECT_EQ (2.5, folded.fvalue);
    EXPECT_TRUE (folded.phiIncoming.empty());
}

TEST (YdspOptimizerTests, ConstantFoldingOfABranchDropsItFromThePhisOfTheTargetItNoLongerReaches)
{
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);
    YdspIrFunction fn;
    fn.valueTypes = { YdspValueType::boolType, YdspValueType::float32Type, YdspValueType::float32Type, YdspValueType::float32Type };
    fn.blocks.resize (3);

    // The first block always goes to the second, which falls into the third
    fn.blocks[0].insts = { ydspInst (YdspIrOp::constB, 0), ydspInst (YdspIrOp::loadParam, 1, 0) };
    fn.blocks[0].insts[0].bvalue = true;
    fn.blocks[0].term = YdspIrTerm::branchIf;
    fn.blocks[0].termCond = 0;
    fn.blocks[0].termTarget = 1;
    fn.blocks[0].termTarget2 = 2;

    fn.blocks[1].insts = { ydspInst (YdspIrOp::loadParam, 2, 1) };

    fn.blocks[2].insts = { ydspInst (YdspIrOp::phi, 3) };
    fn.blocks[2].insts[0].phiIncoming = { { 0, 1 }, { 1, 2 } };

    ASSERT_TRUE (optimizer.constantFolding (fn));
    ASSERT_EQ (3u, fn.blocks.size());

    EXPECT_EQ (YdspIrTerm::branch, fn.blocks[0].term);
    EXPECT_EQ (1, fn.blocks[0].termTarget);
    EXPECT_EQ (-1, fn.blocks[0].termTarget2);
    EXPECT_EQ (-1, fn.blocks[0].termCond);

    const auto& phi = fn.blocks[2].insts[0];
    ASSERT_EQ (YdspIrOp::phi, phi.op);
    ASSERT_EQ (1u, phi.phiIncoming.size());
    EXPECT_EQ (1, phi.phiIncoming[0].first);
    EXPECT_EQ (2, phi.phiIncoming[0].second);
}

TEST (YdspOptimizerTests, ConstantFoldingOfABranchInTheOnlyBlockLeavesItAJump)
{
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);
    YdspIrFunction fn;
    fn.valueTypes = { YdspValueType::boolType };
    fn.blocks.resize (1);
    fn.blocks[0].insts = { ydspInst (YdspIrOp::constB, 0) };
    fn.blocks[0].term = YdspIrTerm::branchIf;
    fn.blocks[0].termCond = 0;
    fn.blocks[0].termTarget = fn.blocks[0].termTarget2 = 0;

    EXPECT_TRUE (optimizer.constantFolding (fn));
    ASSERT_EQ (1u, fn.blocks.size());
    EXPECT_EQ (YdspIrTerm::branch, fn.blocks[0].term);
    EXPECT_EQ (0, fn.blocks[0].termTarget);
    EXPECT_FALSE (optimizer.constantFolding (fn));
}

TEST (YdspOptimizerTests, ConstantFoldingLeavesASelectionOfAMissingOperandAlone)
{
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);
    YdspIrFunction fn;
    fn.valueTypes = { YdspValueType::boolType, YdspValueType::float64Type, YdspValueType::float64Type };
    fn.blocks.resize (1);
    fn.blocks[0].insts = { ydspInst (YdspIrOp::constB, 0), ydspInst (YdspIrOp::constF, 1), ydspInst (YdspIrOp::selectB, 2, 0, 1) };

    // The condition is false, and there is no value to take for it: the selection must not become a zero
    EXPECT_FALSE (optimizer.constantFolding (fn));
    EXPECT_EQ (YdspIrOp::selectB, fn.blocks[0].insts[2].op);
    EXPECT_EQ (0, fn.blocks[0].insts[2].a);
    EXPECT_EQ (1, fn.blocks[0].insts[2].b);
}

TEST (YdspOptimizerTests, StateArraysOfABlockKernelArePromotedOnlyAroundALoopWithOneWayInAndOneWayOut)
{
    // Entry, preheader, header, body and exit: the body reads and writes one element of a state array
    const auto blockKernel = []
    {
        YdspIrFunction fn;
        fn.isSampleMode = false;
        fn.stateArrays.push_back ({ YdspValueType::float32Type, 0, 4, {} });
        fn.valueTypes = {
            YdspValueType::int32Type,   // 0: the index of the element
            YdspValueType::int32Type,   // 1: one
            YdspValueType::int32Type,   // 2: the block size
            YdspValueType::int32Type,   // 3: the sample index
            YdspValueType::boolType,    // 4: the condition of the loop
            YdspValueType::float32Type, // 5: the element
            YdspValueType::float32Type, // 6: what is written back
            YdspValueType::int32Type    // 7: the next sample index
        };

        fn.blocks.resize (5);
        fn.blocks[0].insts = {
            { YdspIrOp::constI, 0, -1, -1, -1, -1, 0.0, 2 },
            { YdspIrOp::constI, 1, -1, -1, -1, -1, 0.0, 1 },
            { YdspIrOp::loadBlockSize, 2 }
        };

        fn.blocks[1].insts = {
            { YdspIrOp::constI, 3, -1, -1, -1, -1, 0.0, 0 }
        };

        fn.blocks[2].insts = {
            { YdspIrOp::ltI, 4, 3, 2 }
        };
        fn.blocks[2].term = YdspIrTerm::branchIf;
        fn.blocks[2].termCond = 4;
        fn.blocks[2].termTarget = 3;
        fn.blocks[2].termTarget2 = 4;

        fn.blocks[3].insts = {
            { YdspIrOp::loadStateArrayF, 5, 0, -1, -1, 0 },
            { YdspIrOp::addF, 6, 5, 5 },
            { YdspIrOp::storeStateArrayF, -1, 0, 6, -1, 0 },
            { YdspIrOp::addI, 7, 3, 1 },
            { YdspIrOp::movI, 3, 7 }
        };
        fn.blocks[3].term = YdspIrTerm::branch;
        fn.blocks[3].termTarget = 2;

        YdspIrLoop loop;
        loop.id = 0;
        loop.headerBlock = 2;
        loop.exitBlock = 4;
        loop.induction = 3;
        loop.bound = { YdspLoopBoundKind::blockSize, 0 };
        fn.loops.push_back (loop);

        return fn;
    };

    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);

    // The loop as it is: the element is read in the preheader and written back in the exit
    {
        auto fn = blockKernel();

        EXPECT_TRUE (optimizer.promoteStateArrays (fn));
        ASSERT_EQ (3u, fn.blocks[1].insts.size());
        EXPECT_EQ (YdspIrOp::loadStateArrayF, fn.blocks[1].insts[2].op);
        EXPECT_EQ (YdspIrOp::movF, fn.blocks[3].insts[0].op);
        EXPECT_EQ (YdspIrOp::movF, fn.blocks[3].insts[2].op);
        ASSERT_EQ (1u, fn.blocks[4].insts.size());
        EXPECT_EQ (YdspIrOp::storeStateArrayF, fn.blocks[4].insts[0].op);
    }

    const auto staysInMemory = [&optimizer] (YdspIrFunction fn)
    {
        const bool promoted = optimizer.promoteStateArrays (fn);

        return ! promoted
            && fn.blocks[3].insts[0].op == YdspIrOp::loadStateArrayF
            && fn.blocks[3].insts[2].op == YdspIrOp::storeStateArrayF;
    };

    // The preheader may skip the loop
    {
        auto fn = blockKernel();
        fn.blocks[1].term = YdspIrTerm::branchIf;
        fn.blocks[1].termCond = 4;
        fn.blocks[1].termTarget = 2;
        fn.blocks[1].termTarget2 = 4;

        EXPECT_TRUE (staysInMemory (fn));
    }

    // The entry may jump into the body
    {
        auto fn = blockKernel();
        fn.blocks[0].term = YdspIrTerm::branchIf;
        fn.blocks[0].termCond = 4;
        fn.blocks[0].termTarget = 1;
        fn.blocks[0].termTarget2 = 3;

        EXPECT_TRUE (staysInMemory (fn));
    }

    // The exit goes back to the header
    {
        auto fn = blockKernel();
        fn.blocks[4].term = YdspIrTerm::branch;
        fn.blocks[4].termTarget = 2;

        EXPECT_TRUE (staysInMemory (fn));
    }
}

TEST (YdspOptimizerTests, StateArraysOfABlockKernelArePromotedPastTheBlocksNothingReaches)
{
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);

    YdspIrFunction fn;
    fn.isSampleMode = false;
    fn.stateArrays.push_back ({ YdspValueType::float32Type, 0, 4, {} });
    fn.valueTypes = {
        YdspValueType::int32Type,   // 0: the index of the element
        YdspValueType::int32Type,   // 1: one
        YdspValueType::int32Type,   // 2: the block size
        YdspValueType::int32Type,   // 3: the sample index
        YdspValueType::boolType,    // 4: the condition of the loop
        YdspValueType::float32Type, // 5: the element
        YdspValueType::float32Type, // 6: what is written back
        YdspValueType::int32Type    // 7: the next sample index
    };

    // Entry, preheader, header, body and exit, with a block nothing reaches ahead of the loop (1) and one in it (5)
    fn.blocks.resize (7);
    fn.blocks[0].insts = {
        { YdspIrOp::constI, 0, -1, -1, -1, -1, 0.0, 2 },
        { YdspIrOp::constI, 1, -1, -1, -1, -1, 0.0, 1 },
        { YdspIrOp::loadBlockSize, 2 }
    };
    fn.blocks[0].term = YdspIrTerm::branch;
    fn.blocks[0].termTarget = 2;

    fn.blocks[2].insts = {
        { YdspIrOp::constI, 3, -1, -1, -1, -1, 0.0, 0 }
    };

    fn.blocks[3].insts = {
        { YdspIrOp::ltI, 4, 3, 2 }
    };
    fn.blocks[3].term = YdspIrTerm::branchIf;
    fn.blocks[3].termCond = 4;
    fn.blocks[3].termTarget = 4;
    fn.blocks[3].termTarget2 = 6;

    fn.blocks[4].insts = {
        { YdspIrOp::loadStateArrayF, 5, 0, -1, -1, 0 },
        { YdspIrOp::addF, 6, 5, 5 },
        { YdspIrOp::storeStateArrayF, -1, 0, 6, -1, 0 },
        { YdspIrOp::addI, 7, 3, 1 },
        { YdspIrOp::movI, 3, 7 }
    };
    fn.blocks[4].term = YdspIrTerm::branch;
    fn.blocks[4].termTarget = 3;

    YdspIrLoop loop;
    loop.id = 0;
    loop.headerBlock = 3;
    loop.exitBlock = 6;
    loop.induction = 3;
    loop.bound = { YdspLoopBoundKind::blockSize, 0 };
    fn.loops.push_back (loop);

    EXPECT_TRUE (optimizer.promoteStateArrays (fn));

    ASSERT_EQ (3u, fn.blocks[2].insts.size());
    EXPECT_EQ (YdspIrOp::loadStateArrayF, fn.blocks[2].insts[2].op);
    EXPECT_EQ (YdspIrOp::movF, fn.blocks[4].insts[0].op);
    EXPECT_EQ (YdspIrOp::movF, fn.blocks[4].insts[2].op);
    ASSERT_EQ (1u, fn.blocks[6].insts.size());
    EXPECT_EQ (YdspIrOp::storeStateArrayF, fn.blocks[6].insts[0].op);
    EXPECT_TRUE (fn.blocks[1].insts.empty());
    EXPECT_TRUE (fn.blocks[5].insts.empty());
}

TEST (YdspOptimizerTests, MergesHistoriesFedByMergedHistories)
{
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);

    YdspIrFunction fn;
    fn.isSampleMode = false;

    // Two histories of two samples, private to the process and starting cleared
    for (const int base : { 0, 2 })
        fn.stateArrays.push_back ({ YdspValueType::float32Type, base, 2, {}, {}, false, false, true, true });

    fn.valueTypes = {
        YdspValueType::int32Type,   // 0: the index of the last sample
        YdspValueType::int32Type,   // 1: the index of the one before
        YdspValueType::float32Type, // 2: the input
        YdspValueType::float32Type, // 3: the last sample of the first history
        YdspValueType::float32Type, // 4: and the one before
        YdspValueType::float32Type, // 5: the last sample of the second history
        YdspValueType::float32Type  // 6: and the one before
    };

    // Entry, header, body and exit
    fn.blocks.resize (4);
    fn.blocks[0].insts = {
        { YdspIrOp::constI, 0, -1, -1, -1, -1, 0.0, 0 },
        { YdspIrOp::constI, 1, -1, -1, -1, -1, 0.0, 1 }
    };
    fn.blocks[2].insts = {
        { YdspIrOp::loadInput, 2, 0, -1, -1, 0 },
        { YdspIrOp::loadStateArrayF, 3, 0, -1, -1, 0 },
        { YdspIrOp::loadStateArrayF, 4, 1, -1, -1, 0 },
        { YdspIrOp::storeStateArrayF, -1, 0, 2, -1, 0 },
        { YdspIrOp::storeStateArrayF, -1, 1, 3, -1, 0 },
        { YdspIrOp::loadStateArrayF, 5, 0, -1, -1, 2 },
        { YdspIrOp::loadStateArrayF, 6, 1, -1, -1, 2 },
        { YdspIrOp::storeStateArrayF, -1, 0, 2, -1, 2 },
        { YdspIrOp::storeStateArrayF, -1, 1, 5, -1, 2 }
    };

    YdspIrLoop loop;
    loop.id = 0;
    loop.headerBlock = 1;
    loop.exitBlock = 3;
    loop.bound = { YdspLoopBoundKind::blockSize, 0 };
    fn.loops.push_back (loop);

    optimizer.mergePrivateHistories (fn);

    // The older samples are known to be the same only once the last ones are shared
    EXPECT_EQ (2, countInst (fn, YdspIrOp::loadStateArrayF));
    EXPECT_EQ (2, countInst (fn, YdspIrOp::storeStateArrayF));
}

TEST (YdspOptimizerTests, KeepsHistoriesOfOtherElementTypesSeparate)
{
    // Both types number their elements from 0, but only the float32 arrays are private and start cleared
    for (const auto type : { YdspValueType::float32Type, YdspValueType::float64Type })
    {
        YdspDiagnostics diagnostics;
        YdspOptimizer optimizer (diagnostics);

        YdspIrFunction fn;
        fn.isSampleMode = false;

        for (const int base : { 0, 1 })
        {
            fn.stateArrays.push_back ({ YdspValueType::float32Type, base, 1, {}, {}, false, false, true, true });
            fn.stateArrays.push_back ({ YdspValueType::float64Type, base, 1, {} });
        }

        fn.valueTypes = { YdspValueType::int32Type, type, type, type };

        // Entry, header, body and exit: the body writes the same value to both elements of the type
        fn.blocks.resize (4);
        fn.blocks[0].insts = { { YdspIrOp::constI, 0, -1, -1, -1, -1, 0.0, 0 } };
        fn.blocks[2].insts = {
            { YdspIrOp::constF, 1, -1, -1, -1, -1, 1.0 },
            { YdspIrOp::loadStateArrayF, 2, 0, -1, -1, 0 },
            { YdspIrOp::storeStateArrayF, -1, 0, 1, -1, 0 },
            { YdspIrOp::loadStateArrayF, 3, 0, -1, -1, 1 },
            { YdspIrOp::storeStateArrayF, -1, 0, 1, -1, 1 }
        };

        YdspIrLoop loop;
        loop.id = 0;
        loop.headerBlock = 1;
        loop.exitBlock = 3;
        loop.bound = { YdspLoopBoundKind::blockSize, 0 };
        fn.loops.push_back (loop);

        optimizer.mergePrivateHistories (fn);

        EXPECT_EQ (type == YdspValueType::float32Type ? 1 : 2, countInst (fn, YdspIrOp::storeStateArrayF));
    }
}

TEST (YdspOptimizerTests, PromotesIntegerStateArraysAndTheMostAccessedArrayFirst)
{
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);

    YdspIrFunction fn;
    fn.isSampleMode = true;

    // A float array read once a sample, one read twice, and an integer one
    fn.stateArrays.push_back ({ YdspValueType::float32Type, 0, 4, {} });
    fn.stateArrays.push_back ({ YdspValueType::float32Type, 4, 4, {} });
    fn.stateArrays.push_back ({ YdspValueType::int32Type, 0, 4, {} });
    fn.valueTypes = {
        YdspValueType::int32Type,   // 0: the index of the elements
        YdspValueType::int32Type,   // 1: one
        YdspValueType::int32Type,   // 2: the block size
        YdspValueType::int32Type,   // 3: the sample index
        YdspValueType::boolType,    // 4: the condition of the loop
        YdspValueType::float32Type, // 5: the element read once
        YdspValueType::float32Type, // 6: the element read twice
        YdspValueType::float32Type, // 7: and again
        YdspValueType::int32Type,   // 8: the integer element
        YdspValueType::int32Type    // 9: the next sample index
    };

    fn.blocks.resize (5);
    fn.blocks[0].insts = {
        { YdspIrOp::constI, 0, -1, -1, -1, -1, 0.0, 2 },
        { YdspIrOp::constI, 1, -1, -1, -1, -1, 0.0, 1 },
        { YdspIrOp::loadBlockSize, 2 }
    };

    fn.blocks[1].insts = {
        { YdspIrOp::constI, 3, -1, -1, -1, -1, 0.0, 0 }
    };

    fn.blocks[2].insts = {
        { YdspIrOp::ltI, 4, 3, 2 }
    };
    fn.blocks[2].term = YdspIrTerm::branchIf;
    fn.blocks[2].termCond = 4;
    fn.blocks[2].termTarget = 3;
    fn.blocks[2].termTarget2 = 4;

    fn.blocks[3].insts = {
        { YdspIrOp::loadStateArrayF, 5, 0, -1, -1, 0 },
        { YdspIrOp::loadStateArrayF, 6, 0, -1, -1, 4 },
        { YdspIrOp::loadStateArrayF, 7, 0, -1, -1, 4 },
        { YdspIrOp::loadStateArrayI, 8, 0, -1, -1, 0 },
        { YdspIrOp::addI, 9, 3, 1 },
        { YdspIrOp::movI, 3, 9 }
    };
    fn.blocks[3].term = YdspIrTerm::branch;
    fn.blocks[3].termTarget = 2;

    YdspIrLoop loop;
    loop.id = 0;
    loop.headerBlock = 2;
    loop.exitBlock = 4;
    loop.induction = 3;
    loop.bound = { YdspLoopBoundKind::blockSize, 0 };
    fn.loops.push_back (loop);

    EXPECT_TRUE (optimizer.promoteStateArrays (fn));

    // The elements are read ahead of the loop, the one of the array read twice first
    std::vector<int> floatBases;
    int numIntegerLoads = 0;

    for (const auto& inst : fn.blocks[0].insts)
    {
        if (inst.op == YdspIrOp::loadStateArrayF)
            floatBases.push_back (inst.memIndex);
        else if (inst.op == YdspIrOp::loadStateArrayI)
            ++numIntegerLoads;
    }

    EXPECT_EQ ((std::vector<int> { 4, 0 }), floatBases);
    EXPECT_EQ (1, numIntegerLoads);

    // Nothing was written, so nothing is written back
    EXPECT_EQ (2, countInst (fn, YdspIrOp::loadStateArrayF));
    EXPECT_EQ (1, countInst (fn, YdspIrOp::loadStateArrayI));
    EXPECT_EQ (0, countInst (fn, YdspIrOp::storeStateArrayF) + countInst (fn, YdspIrOp::storeStateArrayI));
    EXPECT_EQ (3, countInst (fn, YdspIrOp::movF));
}
