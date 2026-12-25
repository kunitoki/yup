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
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <vector>

namespace yup::test
{

//==============================================================================

class YdspFastMathTests : public ::testing::Test
{
protected:
    static constexpr float piValue = 3.14159265358979323846f;

    static YdspIrFunction makeUnaryFunction (YdspIrOp op, YdspValueType type, int lanes, bool fastMath)
    {
        YdspIrFunction fn;
        fn.fastMath = fastMath;

        // value 0 = loaded input, value 1 = transcendental result
        fn.valueTypes = { type, type };
        if (lanes > 1)
            fn.valueLanes = { lanes, lanes };

        YdspIrBlock block;
        block.insts.push_back ({ YdspIrOp::loadStateF, 0, 0 });
        block.insts.push_back ({ op, 1, 0 });
        block.insts.push_back ({ YdspIrOp::storeStateF, -1, 1, -1, -1, 0 });
        fn.blocks.push_back (std::move (block));

        return fn;
    }

    static YdspIrFunction makeBinaryFunction (YdspIrOp op, YdspValueType type, int lanes, bool fastMath)
    {
        YdspIrFunction fn;
        fn.fastMath = fastMath;

        fn.valueTypes = { type, type, type };
        if (lanes > 1)
            fn.valueLanes = { lanes, lanes, lanes };

        YdspIrBlock block;
        block.insts.push_back ({ YdspIrOp::loadStateF, 0, 0 });
        block.insts.push_back ({ YdspIrOp::loadStateF, 1, 1 });
        block.insts.push_back ({ op, 2, 0, 1 });
        block.insts.push_back ({ YdspIrOp::storeStateF, -1, 2, -1, -1, 0 });
        fn.blocks.push_back (std::move (block));

        return fn;
    }

    static int countInst (const YdspIrFunction& fn, YdspIrOp op)
    {
        int count = 0;

        for (const auto& block : fn.blocks)
            for (const auto& inst : block.insts)
                if (inst.op == op)
                    ++count;

        return count;
    }

    static int countTranscendentals (const YdspIrFunction& fn)
    {
        return countInst (fn, YdspIrOp::tanhF)
             + countInst (fn, YdspIrOp::sinF)
             + countInst (fn, YdspIrOp::cosF)
             + countInst (fn, YdspIrOp::tanF)
             + countInst (fn, YdspIrOp::atanF)
             + countInst (fn, YdspIrOp::atan2F)
             + countInst (fn, YdspIrOp::expF)
             + countInst (fn, YdspIrOp::logF)
             + countInst (fn, YdspIrOp::log10F)
             + countInst (fn, YdspIrOp::powF);
    }

    static void verifyVectorLanesWellFormed (const YdspIrFunction& fn, int expectedLanes)
    {
        EXPECT_EQ (fn.valueTypes.size(), fn.valueLanes.size());

        for (const auto& block : fn.blocks)
        {
            for (const auto& inst : block.insts)
            {
                if (inst.op == YdspIrOp::constF || inst.op == YdspIrOp::constI)
                {
                    EXPECT_EQ (1, fn.laneCountOf (inst.result));
                    continue;
                }

                if (inst.op == YdspIrOp::vsplat)
                {
                    EXPECT_EQ (expectedLanes, fn.laneCountOf (inst.result));
                    EXPECT_EQ (1, fn.laneCountOf (inst.a));
                    continue;
                }

                if (inst.op == YdspIrOp::shlI || inst.op == YdspIrOp::shrI)
                {
                    EXPECT_EQ (expectedLanes, fn.laneCountOf (inst.result));
                    EXPECT_EQ (expectedLanes, fn.laneCountOf (inst.a));
                    EXPECT_EQ (1, fn.laneCountOf (inst.b));
                    continue;
                }

                if (inst.result >= 0 && inst.op != YdspIrOp::loadStateF)
                    EXPECT_EQ (expectedLanes, fn.laneCountOf (inst.result));

                if (inst.op == YdspIrOp::bitcastFtoI)
                {
                    EXPECT_EQ (YdspValueType::int32Type, fn.valueTypes[static_cast<size_t> (inst.result)]);
                    EXPECT_EQ (YdspValueType::float32Type, fn.valueTypes[static_cast<size_t> (inst.a)]);
                }
                else if (inst.op == YdspIrOp::bitcastItoF)
                {
                    EXPECT_EQ (YdspValueType::float32Type, fn.valueTypes[static_cast<size_t> (inst.result)]);
                    EXPECT_EQ (YdspValueType::int32Type, fn.valueTypes[static_cast<size_t> (inst.a)]);
                }
            }
        }
    }

    static std::unique_ptr<YdspIrProgram> buildIr (StringRef source, YdspDiagnostics& diagnostics, bool fastMath, bool transformLoops = false, bool packedFma = false)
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
        optimizer.setVectorizationEnabled (transformLoops);
        optimizer.setVectorWidth (1);
        optimizer.setTargetHasPackedFusedMultiplyAdd (packedFma);

        return optimizer.build (*analyzed);
    }

    static std::vector<float> runUnary (StringRef expr, const std::vector<float>& input, const YdspCompileOptions& options)
    {
        const String source = "processor P { input stream in; output stream out; process { out = " + String (expr) + "; } }\n"
                              "graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }";

        YdspCompiler compiler;
        auto result = compiler.compile (source, options);
        EXPECT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();

        if (! result.wasOk())
            return {};

        auto graphOwner = std::move (result).getValue();
        auto& graph = *graphOwner;
        graph.prepare (48000.0, static_cast<int> (input.size()));

        std::vector<float> output (input.size(), 0.0f);
        std::vector<YdspInputBuffer> inputs { YdspInputBuffer (Span<const float> (input.data(), input.size())) };
        std::vector<YdspOutputBuffer> outputs { YdspOutputBuffer (Span<float> (output.data(), output.size())) };
        graph.process (YdspProcessRequest { inputs, outputs, static_cast<int> (input.size()) });

        return output;
    }

    static std::vector<float> runBinary (StringRef expr, const std::vector<float>& inputA, const std::vector<float>& inputB, const YdspCompileOptions& options)
    {
        const String source = "processor P { input stream a; input stream b; output stream out; process { out = " + String (expr) + "; } }\n"
                              "graph G { input stream x; input stream y; output stream z; node p = P; connection { x -> p.a; y -> p.b; p.out -> z; } }";

        YdspCompiler compiler;
        auto result = compiler.compile (source, options);
        EXPECT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();

        if (! result.wasOk())
            return {};

        auto graphOwner = std::move (result).getValue();
        auto& graph = *graphOwner;
        graph.prepare (48000.0, static_cast<int> (inputA.size()));

        std::vector<float> output (inputA.size(), 0.0f);
        std::vector<YdspInputBuffer> inputs
        {
            YdspInputBuffer (Span<const float> (inputA.data(), inputA.size())),
            YdspInputBuffer (Span<const float> (inputB.data(), inputB.size()))
        };
        std::vector<YdspOutputBuffer> outputs { YdspOutputBuffer (Span<float> (output.data(), output.size())) };
        graph.process (YdspProcessRequest { inputs, outputs, static_cast<int> (inputA.size()) });

        return output;
    }

    static YdspCompileOptions scalarFastMathOptions()
    {
        YdspCompileOptions options;
        options.targetPolicy = YdspTargetPolicy::baseline;
        options.baselineTarget = YdspNativeTarget::scalar;
        options.optimizationTier = YdspOptimizationTier::baseline;
        options.fastMath = true;
        return options;
    }

    static YdspCompileOptions hostFastMathOptions()
    {
        YdspCompileOptions options;
        options.targetPolicy = YdspTargetPolicy::host;
        options.optimizationTier = YdspOptimizationTier::automatic;
        options.fastMath = true;
        return options;
    }

    static YdspCompileOptions hostStrictOptions()
    {
        YdspCompileOptions options;
        options.targetPolicy = YdspTargetPolicy::host;
        options.optimizationTier = YdspOptimizationTier::automatic;
        options.fastMath = false;
        return options;
    }
};

//==============================================================================
// IR pass tests

TEST_F (YdspFastMathTests, ReturnsFalseWhenFastMathDisabled)
{
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);

    auto fn = makeUnaryFunction (YdspIrOp::sinF, YdspValueType::float32Type, 1, false);
    EXPECT_FALSE (optimizer.lowerFastMathTranscendentals (fn));
    EXPECT_EQ (1, countInst (fn, YdspIrOp::sinF));
}

TEST_F (YdspFastMathTests, LeavesFloat64Untouched)
{
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);

    const YdspIrOp unaryOps[] { YdspIrOp::tanhF, YdspIrOp::sinF, YdspIrOp::cosF, YdspIrOp::tanF, YdspIrOp::atanF,
                                YdspIrOp::expF, YdspIrOp::logF, YdspIrOp::log10F };

    for (const auto op : unaryOps)
    {
        auto fn = makeUnaryFunction (op, YdspValueType::float64Type, 1, true);
        EXPECT_FALSE (optimizer.lowerFastMathTranscendentals (fn));
        EXPECT_EQ (1, countInst (fn, op));
    }

    for (const auto op : { YdspIrOp::powF, YdspIrOp::atan2F })
    {
        auto fn = makeBinaryFunction (op, YdspValueType::float64Type, 1, true);
        EXPECT_FALSE (optimizer.lowerFastMathTranscendentals (fn));
        EXPECT_EQ (1, countInst (fn, op));
    }
}

TEST_F (YdspFastMathTests, SharesSinCosReductionOnlyUntilInputIsOverwritten)
{
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);
    for (const int lanes : { 1, 4, 8 })
    {
        auto fn = makeUnaryFunction (YdspIrOp::cosF, YdspValueType::float32Type, lanes, true);
        fn.valueTypes.resize (4, YdspValueType::float32Type);
        fn.valueLanes.resize (4, lanes);
        auto& insts = fn.blocks.front().insts;
        insts.push_back ({ YdspIrOp::sinF, 2, 0 });
        insts.push_back ({ YdspIrOp::loadStateF, 0, 1 });
        insts.push_back ({ YdspIrOp::cosF, 3, 0 });
        ASSERT_TRUE (optimizer.lowerFastMathTranscendentals (fn));
        EXPECT_EQ (2, countInst (fn, YdspIrOp::rintF));
        if (lanes > 1)
            verifyVectorLanesWellFormed (fn, lanes);
    }
}

TEST_F (YdspFastMathTests, InterleavedScalarAndVectorAnglesShareTheirOwnReductions)
{
    using Op = YdspIrOp;
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);
    YdspIrFunction fn;
    fn.fastMath = true;
    fn.valueTypes.assign (6, YdspValueType::float32Type);
    fn.valueLanes = { 1, 4, 1, 4, 1, 4 };
    fn.blocks.emplace_back().insts = {
        { Op::loadStateF, 0, 0 },
        { Op::loadStateF, 1, 1 },
        { Op::sinF, 2, 0 },
        { Op::cosF, 3, 1 },
        { Op::cosF, 4, 0 },
        { Op::sinF, 5, 1 }
    };
    ASSERT_TRUE (optimizer.lowerFastMathTranscendentals (fn));
    EXPECT_EQ (2, countInst (fn, Op::rintF));
    EXPECT_EQ (0, countTranscendentals (fn));
}

TEST_F (YdspFastMathTests, OnlyBoundedUnpairedFastSineSkipsQuadrantSelection)
{
    using Op = YdspIrOp;
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);
    for (const int lanes : { 1, 4, 8 })
    {
        for (const bool paired : { false, true })
        {
            YdspIrFunction fn;
            fn.fastMath = true;
            fn.valueTypes.resize (5, YdspValueType::float32Type);
            fn.valueLanes.resize (5, lanes);
            auto& ops = fn.blocks.emplace_back().insts;
            ops = {
                { Op::loadStateF, 0, 0 },
                { Op::floorF, 1, 0 },
                { Op::subF, 2, 0, 1 },
                { Op::sinF, 3, 2 }
            };
            if (paired)
                ops.push_back ({ Op::cosF, 4, 2 });

            ASSERT_TRUE (optimizer.lowerFastMathTranscendentals (fn));
            EXPECT_EQ (0, countInst (fn, Op::sinF));
            EXPECT_EQ (1, countInst (fn, Op::rintF));
            EXPECT_EQ (paired ? 2 : 0, countInst (fn, Op::selectB));
        }

        auto unbounded = makeUnaryFunction (Op::sinF, YdspValueType::float32Type, lanes, true);
        ASSERT_TRUE (optimizer.lowerFastMathTranscendentals (unbounded));
        EXPECT_EQ (1, countInst (unbounded, Op::selectB));
    }
}

TEST_F (YdspFastMathTests, LowersScalarFloat32Transcendentals)
{
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);

    const YdspIrOp unaryOps[] { YdspIrOp::tanhF, YdspIrOp::sinF, YdspIrOp::cosF, YdspIrOp::tanF, YdspIrOp::atanF,
                                YdspIrOp::expF, YdspIrOp::logF, YdspIrOp::log10F };

    for (const auto op : unaryOps)
    {
        auto fn = makeUnaryFunction (op, YdspValueType::float32Type, 1, true);
        EXPECT_TRUE (optimizer.lowerFastMathTranscendentals (fn));
        EXPECT_EQ (0, countTranscendentals (fn));
        EXPECT_TRUE (fn.valueLanes.empty());
        EXPECT_GT (fn.valueTypes.size(), 2u);

        if (op != YdspIrOp::tanhF && op != YdspIrOp::tanF)
        {
            EXPECT_GT (countInst (fn, YdspIrOp::bitcastFtoI) + countInst (fn, YdspIrOp::bitcastItoF), 0);
        }
    }

    for (const auto op : { YdspIrOp::powF, YdspIrOp::atan2F })
    {
        auto fn = makeBinaryFunction (op, YdspValueType::float32Type, 1, true);
        EXPECT_TRUE (optimizer.lowerFastMathTranscendentals (fn));
        EXPECT_EQ (0, countTranscendentals (fn));
        EXPECT_TRUE (fn.valueLanes.empty());
        EXPECT_GT (countInst (fn, YdspIrOp::bitcastFtoI), 0);
        EXPECT_GT (countInst (fn, YdspIrOp::bitcastItoF), 0);
    }
}

TEST_F (YdspFastMathTests, LowersPackedVectorFloat32Transcendentals4Lanes)
{
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);

    const YdspIrOp unaryOps[] { YdspIrOp::tanhF, YdspIrOp::sinF, YdspIrOp::cosF, YdspIrOp::tanF, YdspIrOp::atanF,
                                YdspIrOp::expF, YdspIrOp::logF, YdspIrOp::log10F };

    for (const auto op : unaryOps)
    {
        auto fn = makeUnaryFunction (op, YdspValueType::float32Type, 4, true);
        EXPECT_TRUE (optimizer.lowerFastMathTranscendentals (fn));
        EXPECT_EQ (0, countTranscendentals (fn));
        EXPECT_GT (countInst (fn, YdspIrOp::vsplat), 0);
        verifyVectorLanesWellFormed (fn, 4);
    }

    for (const auto op : { YdspIrOp::powF, YdspIrOp::atan2F })
    {
        auto fn = makeBinaryFunction (op, YdspValueType::float32Type, 4, true);
        EXPECT_TRUE (optimizer.lowerFastMathTranscendentals (fn));
        EXPECT_EQ (0, countTranscendentals (fn));
        EXPECT_GT (countInst (fn, YdspIrOp::vsplat), 0);
        verifyVectorLanesWellFormed (fn, 4);
    }
}

TEST_F (YdspFastMathTests, LowersPackedVectorFloat32Transcendentals8Lanes)
{
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);

    const YdspIrOp unaryOps[] { YdspIrOp::tanhF, YdspIrOp::sinF, YdspIrOp::cosF, YdspIrOp::tanF, YdspIrOp::atanF,
                                YdspIrOp::expF, YdspIrOp::logF, YdspIrOp::log10F };

    for (const auto op : unaryOps)
    {
        auto fn = makeUnaryFunction (op, YdspValueType::float32Type, 8, true);
        EXPECT_TRUE (optimizer.lowerFastMathTranscendentals (fn));
        EXPECT_EQ (0, countTranscendentals (fn));
        EXPECT_GT (countInst (fn, YdspIrOp::vsplat), 0);
        verifyVectorLanesWellFormed (fn, 8);
    }

    for (const auto op : { YdspIrOp::powF, YdspIrOp::atan2F })
    {
        auto fn = makeBinaryFunction (op, YdspValueType::float32Type, 8, true);
        EXPECT_TRUE (optimizer.lowerFastMathTranscendentals (fn));
        EXPECT_EQ (0, countTranscendentals (fn));
        EXPECT_GT (countInst (fn, YdspIrOp::vsplat), 0);
        verifyVectorLanesWellFormed (fn, 8);
    }
}

//==============================================================================
// Optimizer pipeline integration

TEST_F (YdspFastMathTests, OptimizerPipelineLowersTranscendentalsOnlyUnderFastMath)
{
    const char* source = R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process {
                float a = sin (in) + cos (in) + tanh (in) + atan (in);
                float b = exp (in * 0.25) + log (abs (in) + 1.0) + log10 (abs (in) + 1.0);
                out = a + b + pow (abs (in) + 1.0, 1.5) + atan2 (in, 1.0);
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP";

    {
        YdspDiagnostics diagnostics;
        auto ir = buildIr (source, diagnostics, true);
        ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
        ASSERT_NE (nullptr, ir);
        ASSERT_FALSE (ir->kernels.empty());
        EXPECT_EQ (0, countTranscendentals (*ir->kernels[0]));
    }

    {
        YdspDiagnostics diagnostics;
        auto ir = buildIr (source, diagnostics, false);
        ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
        ASSERT_NE (nullptr, ir);
        ASSERT_FALSE (ir->kernels.empty());
        EXPECT_EQ (9, countTranscendentals (*ir->kernels[0]));
    }
}

//==============================================================================
// End-to-end accuracy and parity tests

TEST_F (YdspFastMathTests, PhaseWrapDoesNotJumpACycleAtARoundedProduct)
{
    // (1 + 2^-23) * (1 - 2^-23) rounds to one. Fusing the subtraction
    // leaves a negative residual, which floor turns into a whole cycle.
    const std::vector<float> input (17, 1.0f + std::numeric_limits<float>::epsilon());
    for (const auto& options : { scalarFastMathOptions(), hostFastMathOptions() })
    {
        const auto out = runUnary ("floor (in * 0.99999988079071044921875 - 1.0)", input, options);
        ASSERT_EQ (input.size(), out.size());
        for (const auto sample : out)
            EXPECT_EQ (0.0f, sample);
    }
}

TEST_F (YdspFastMathTests, FractionalTapOffsetPreservesTheRoundedProduct)
{
    // The product is halfway between floats. Fusing the first subtraction
    // leaves the tap just below zero instead of exactly on the boundary.
    const std::vector<float> input (17, 1.0f + std::numeric_limits<float>::epsilon());
    for (const auto& options : { scalarFastMathOptions(), hostFastMathOptions() })
    {
        const auto out = runUnary ("floor ((in * 1.5 - 1.2500002384185791015625) - 0.25)", input, options);
        ASSERT_EQ (input.size(), out.size());
        for (const auto sample : out)
            EXPECT_EQ (0.0f, sample);
    }
}

TEST_F (YdspFastMathTests, ScaledDelayKeepsRoundingUpstreamOfFloor)
{
    const std::vector<float> input (129, 1.0f + std::numeric_limits<float>::epsilon());
    for (const auto& options : { scalarFastMathOptions(), hostFastMathOptions() })
    {
        // The rounded difference is zero, but fusing it moves the scaled tap to -1.
        const auto taps = runUnary ("floor ((in * 0.99999988079071044921875 - 1.0) * 3.0 / (in + 1.0))", input, options);
        ASSERT_EQ (input.size(), taps.size());
        for (const auto tap : taps)
            ASSERT_EQ (0.0f, tap);
    }
}

TEST_F (YdspFastMathTests, FloorKeepsTheRoundedProductAcrossASplitSum)
{
    // Four additions trigger reduction splitting. The first term rounds to zero, not a negative residual.
    const std::vector<float> input (129, 1.0f + std::numeric_limits<float>::epsilon());
    const std::vector<float> zeros (input.size(), 0.0f);
    EXPECT_EQ (zeros, runBinary ("floor ((a * 0.99999988079071044921875 - 1.0) + b + b + b + b)", input, zeros, hostFastMathOptions()));
}

TEST_F (YdspFastMathTests, FixedMixesMultiplyEachSignalOnce)
{
    struct Mix
    {
        const char* process;
        int operations, folded; // per sample
    };

    const Mix mixes[] {
        // Mixes a, b, c and held. Not `last`, which is a new value by the time the outputs are written.
        { R"YDSP(
            let mid = (a + b) * gain;
            let side = (a - b) * width / gain;
            let held = last * width;
            last = a;
            let near = (mid - side * 0.5) * width;
            let far = (side - held) / gain + near;
            left = (far - near * gain) * gain + c;
            right = c - (far - held) * width;
        )YDSP", 19, 13 },
        // One gain on a long sum: not worth taking apart.
        { "left = (a * 0.1 + b * 0.2 + c * 0.3 + a * b * 0.4 + b * c * 0.5) * gain; right = c;", 12, 12 },
        // The gain on the sum moves.
        { "last = last + 0.01 * (gain - last); left = ((a * gain + b) * width + b * gain) * last; right = c;", 9, 9 }
    };

    for (const auto& mix : mixes)
    {
        SCOPED_TRACE (mix.process);

        const auto source = String (R"YDSP(
            processor P {
                input stream a; input stream b; input stream c;
                output stream left; output stream right;
                input parameter float gain = 0.7;
                input parameter float width = 0.3;
                state float last;
                process { )YDSP") + mix.process + R"YDSP( }
            }
            graph G {
                input stream a; input stream b; input stream c;
                output stream left; output stream right;
                node p = P;
                connection { a -> p.a; b -> p.b; c -> p.c; p.left -> left; p.right -> right; }
            }
        )YDSP";

        const auto operationsPerSample = [&source] (bool fastMath, bool packedFma)
        {
            YdspDiagnostics diagnostics;
            const auto ir = buildIr (source, diagnostics, fastMath, true, packedFma);
            EXPECT_NE (nullptr, ir) << diagnostics.toString();
            int count = 0;

            if (ir == nullptr)
                return count;

            // The last loop does a whole sample: `last` can split off another one.
            const auto& fn = *ir->kernels[0];

            for (const auto& inst : fn.blocks[fn.loops.back().headerBlock + 1].insts)
                count += inst.op == YdspIrOp::addF || inst.op == YdspIrOp::subF || inst.op == YdspIrOp::mulF || inst.op == YdspIrOp::divF;

            return count;
        };

        EXPECT_EQ (mix.operations, operationsPerSample (false, true));
        EXPECT_EQ (mix.operations, operationsPerSample (true, false));
        EXPECT_EQ (mix.folded, operationsPerSample (true, true));

        constexpr int numSamples = 37;
        std::vector<float> in[3], out[2][2];

        for (int channel = 0; channel < 3; ++channel)
            for (int i = 0; i < numSamples; ++i)
                in[channel].push_back (std::sin (static_cast<float> (i * (channel + 2)) * 0.37f + 0.5f));

        for (const bool fastMath : { false, true })
        {
            YdspCompiler compiler;
            auto result = compiler.compile (source, fastMath ? hostFastMathOptions() : hostStrictOptions());
            ASSERT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();
            auto graph = std::move (result).getValue();
            ASSERT_TRUE (graph->prepare (48000.0, numSamples).wasOk());

            std::vector<YdspInputBuffer> inputs;
            std::vector<YdspOutputBuffer> outputs;

            for (const auto& channel : in)
                inputs.emplace_back (Span<const float> (channel));

            for (auto& channel : out[fastMath])
            {
                channel.resize (numSamples);
                outputs.emplace_back (Span<float> (channel));
            }

            ASSERT_EQ (YdspProcessResult::ok, graph->process ({ inputs, outputs, numSamples }));
        }

        for (int channel = 0; channel < 2; ++channel)
            for (int i = 0; i < numSamples; ++i)
                EXPECT_NEAR (out[0][channel][i], out[1][channel][i], 2.0e-6f) << channel << " " << i;
    }
}

TEST_F (YdspFastMathTests, LargeAnglesKeepWrappedAndClampedIndicesInRange)
{
    const std::vector<float> input { 1.0e9f, -1.0e9f, 0.0f };
    for (const auto& options : { scalarFastMathOptions(), hostFastMathOptions() })
    {
        for (const auto* expr : { "float (wrapIndex (int (abs (sin (in)) * 7.0), 8))",
                                  "float (clampIndex (int (abs (cos (in)) * 7.0), 8))" })
        {
            const auto out = runUnary (expr, input, options);
            ASSERT_EQ (input.size(), out.size());
            for (const auto index : out)
                EXPECT_TRUE (index >= 0.0f && index < 8.0f) << expr << ": " << index;
        }
    }
}

TEST_F (YdspFastMathTests, SinAndCosMatchLibm)
{
    std::vector<float> input;
    for (int i = -250; i <= 250; ++i)
        input.push_back (static_cast<float> (i) * 0.2f);

    input.push_back (0.0f);
    input.push_back (-0.0f);
    input.push_back (piValue * 0.5f);
    input.push_back (-piValue * 0.5f);
    input.push_back (piValue);
    input.push_back (piValue * 1.5f);

    for (const auto& options : { scalarFastMathOptions(), hostFastMathOptions() })
    {
        const auto sinOut = runUnary ("sin (in)", input, options);
        const auto cosOut = runUnary ("cos (in)", input, options);
        const auto paired = runUnary ("cos (in) - sin (in)", input, options);
        ASSERT_EQ (input.size(), sinOut.size());
        ASSERT_EQ (input.size(), cosOut.size());
        ASSERT_EQ (input.size(), paired.size());

        for (size_t i = 0; i < input.size(); ++i)
        {
            EXPECT_NEAR (std::sin (input[i]), sinOut[i], 1.0e-5f) << "x=" << input[i];
            EXPECT_NEAR (std::cos (input[i]), cosOut[i], 1.0e-5f) << "x=" << input[i];
            EXPECT_NEAR (std::cos (input[i]) - std::sin (input[i]), paired[i], 2.0e-5f) << "x=" << input[i];
        }
    }
}

TEST_F (YdspFastMathTests, WrappedFastSineMatchesLibmAcrossHalfTurns)
{
    std::vector<float> input;
    for (int i = 0; i <= 8192; ++i)
        input.push_back (static_cast<float> (i) / 8192.0f);

    for (const auto& options : { scalarFastMathOptions(), hostFastMathOptions() })
    {
        const auto out = runUnary ("sin (64.0 * (in - floor (in)) - 32.0)", input, options);
        ASSERT_EQ (input.size(), out.size());
        for (size_t i = 0; i < input.size(); ++i)
        {
            const auto angle = 64.0f * (input[i] - std::floor (input[i])) - 32.0f;
            EXPECT_NEAR (std::sin (angle), out[i], 3.0e-7f) << "angle=" << angle;
        }
    }
}

TEST_F (YdspFastMathTests, TanhMatchesLibmAcrossFullRange)
{
    std::vector<float> input;
    for (int i = -150; i <= 150; ++i)
        input.push_back (static_cast<float> (i) * 0.1f);

    input.push_back (0.0f);
    input.push_back (1.0e-4f);
    input.push_back (-1.0e-4f);
    input.push_back (100.0f);
    input.push_back (-100.0f);
    input.push_back (std::numeric_limits<float>::infinity());
    input.push_back (-std::numeric_limits<float>::infinity());
    input.push_back (-0.0f);

    for (const auto& options : { scalarFastMathOptions(), hostFastMathOptions() })
    {
        const auto out = runUnary ("tanh (in)", input, options);
        ASSERT_EQ (input.size(), out.size());

        for (size_t i = 0; i < input.size(); ++i)
            EXPECT_NEAR (std::tanh (input[i]), out[i], 1.2e-7f) << "x=" << input[i];
        EXPECT_TRUE (std::signbit (out.back()));
    }
}

TEST_F (YdspFastMathTests, ExpMatchesLibmAndHandlesOverflowUnderflow)
{
    std::vector<float> input;
    for (int i = -100; i <= 100; ++i)
        input.push_back (static_cast<float> (i) * 0.2f);

    input.push_back (0.0f);
    input.push_back (-87.3f);
    input.push_back (-100.0f);
    input.push_back (88.5f);
    input.push_back (89.5f);

    for (const auto& options : { scalarFastMathOptions(), hostFastMathOptions() })
    {
        const auto out = runUnary ("exp (in)", input, options);
        ASSERT_EQ (input.size(), out.size());

        for (size_t i = 0; i < input.size(); ++i)
        {
            const float x = input[i];

            if (x > 89.0f)
            {
                EXPECT_TRUE (std::isinf (out[i]) && out[i] > 0.0f) << "x=" << x;
                continue;
            }

            if (x < -87.34f)
            {
                EXPECT_EQ (0.0f, out[i]) << "x=" << x;
                continue;
            }

            const float ref = std::exp (x);
            EXPECT_NEAR (ref, out[i], std::max (1.0e-6f, ref * 1.0e-5f)) << "x=" << x;
        }
    }
}

TEST_F (YdspFastMathTests, FastLogSkipsDomainChecksOnlyForPositiveNormalFloors)
{
    for (const auto floor : { 0.0f, std::numeric_limits<float>::denorm_min(), std::numeric_limits<float>::min() })
    {
        auto fn = makeBinaryFunction (YdspIrOp::maxF, YdspValueType::float32Type, 1, true);
        auto& ops = fn.blocks.front().insts;
        ops[1].op = YdspIrOp::constF;
        ops[1].fvalue = floor;
        fn.valueTypes.push_back (YdspValueType::float32Type);
        ops.back().a = 3;
        ops.insert (ops.end() - 1, YdspIrInst { YdspIrOp::logF, 3, 2 });

        YdspDiagnostics diagnostics;
        YdspOptimizer optimizer (diagnostics);
        ASSERT_TRUE (optimizer.lowerFastMathTranscendentals (fn));
        EXPECT_EQ (floor == std::numeric_limits<float>::min() ? 1 : 2, countInst (fn, YdspIrOp::maxF));
    }

    const auto inf = std::numeric_limits<float>::infinity();
    const auto output = runUnary ("log10 (max (0.01, in))", { -1.0f, 0.0f, 1.0f, inf, 10.0f }, hostFastMathOptions());
    ASSERT_EQ (5u, output.size());
    EXPECT_NEAR (-2.0f, output[0], 1e-6f);
    EXPECT_EQ (output[0], output[1]);
    EXPECT_EQ (0.0f, output[2]);
    EXPECT_EQ (inf, output[3]);
    EXPECT_NEAR (1.0f, output[4], 1e-6f);
}

TEST_F (YdspFastMathTests, FastExpAndLogHandleRangeReductionBoundaries)
{
    const auto inf = std::numeric_limits<float>::infinity();
    const auto nan = std::numeric_limits<float>::quiet_NaN();
    std::vector<float> values { 1.0f, std::nextafter (1.0f, 0.0f), std::nextafter (1.0f, inf) };
    for (int e = -126; e <= 127; ++e)
    {
        const float center = std::ldexp (std::sqrt (2.0f), e);
        values.push_back (std::nextafter (center, 0.0f));
        values.push_back (center);
        values.push_back (std::nextafter (center, inf));
    }

    for (const auto& options : { scalarFastMathOptions(), hostFastMathOptions() })
    {
        const auto logs = runUnary ("log (in)", values, options);
        ASSERT_EQ (values.size(), logs.size());
        EXPECT_EQ (0.0f, logs[0]);
        const auto restored = runUnary ("exp (in)", logs, options);
        ASSERT_EQ (values.size(), restored.size());
        for (size_t i = 0; i < values.size(); ++i)
        {
            SCOPED_TRACE (values[i]);
            const double x = values[i];
            EXPECT_NEAR (std::log (x), logs[i], 3.0e-7 * std::abs (std::log (x)));
            EXPECT_NEAR (1.0, restored[i] / x, 1.0e-5);
        }

        const float overflow = 88.722839f;
        const std::vector<float> edge { inf, nan, -inf, 0.0f, std::nextafter (overflow, 0.0f), overflow, inf, nan, inf };
        const auto expOut = runUnary ("exp (in)", edge, options);
        ASSERT_EQ (edge.size(), expOut.size());
        EXPECT_EQ (inf, expOut[0]);
        EXPECT_TRUE (std::isnan (expOut[1]));
        EXPECT_EQ (0.0f, expOut[2]);
        EXPECT_EQ (1.0f, expOut[3]);
        EXPECT_TRUE (std::isfinite (expOut[4]));
        EXPECT_EQ (inf, expOut[5]);
        for (const auto* expr : { "log (in)", "log10 (in)" })
        {
            const auto out = runUnary (expr, edge, options);
            ASSERT_EQ (edge.size(), out.size());
            EXPECT_EQ (inf, out[0]);
            EXPECT_TRUE (std::isnan (out[1]));
            EXPECT_TRUE (std::isnan (out[2]));
            EXPECT_EQ (-inf, out[3]);
            EXPECT_EQ (inf, out.back());
        }
    }
}

TEST_F (YdspFastMathTests, LogAndLog10MatchLibmAndHandleZeroAndNegative)
{
    std::vector<float> input { 1.0e-6f, 1.0e-4f, 0.01f, 0.25f, 0.5f, 0.70710678f, 1.0f, 1.41421356f,
                               2.0f, 3.5f, 10.0f, 100.0f, 1000.0f, 1.0e6f };

    for (const auto& options : { scalarFastMathOptions(), hostFastMathOptions() })
    {
        const auto logOut = runUnary ("log (in)", input, options);
        const auto log10Out = runUnary ("log10 (in)", input, options);
        ASSERT_EQ (input.size(), logOut.size());
        ASSERT_EQ (input.size(), log10Out.size());

        for (size_t i = 0; i < input.size(); ++i)
        {
            EXPECT_NEAR (std::log (input[i]), logOut[i], 1.0e-5f) << "x=" << input[i];
            EXPECT_NEAR (std::log10 (input[i]), log10Out[i], 1.0e-5f) << "x=" << input[i];
        }

        const std::vector<float> edge { 0.0f, -1.0f };
        const auto edgeLog = runUnary ("log (in)", edge, options);
        const auto edgeLog10 = runUnary ("log10 (in)", edge, options);
        ASSERT_EQ (2u, edgeLog.size());
        ASSERT_EQ (2u, edgeLog10.size());
        EXPECT_TRUE (std::isinf (edgeLog[0]) && edgeLog[0] < 0.0f);
        EXPECT_TRUE (std::isnan (edgeLog[1]));
        EXPECT_TRUE (std::isinf (edgeLog10[0]) && edgeLog10[0] < 0.0f);
        EXPECT_TRUE (std::isnan (edgeLog10[1]));
    }
}

TEST_F (YdspFastMathTests, PowMatchesLibmAndHandlesZeroBase)
{
    const std::vector<float> bases { 0.5f, 2.0f, 10.0f, 10.0f, 4.0f, 0.25f, 1.0f, 0.0f, 0.0f, 0.0f };
    const std::vector<float> exps  { 2.0f, 3.5f, -2.0f, 1.2f, 0.5f, -0.5f, 7.0f, 2.0f, 0.5f, 0.0f };

    for (const auto& options : { scalarFastMathOptions(), hostFastMathOptions() })
    {
        const auto out = runBinary ("pow (a, b)", bases, exps, options);
        ASSERT_EQ (bases.size(), out.size());

        for (size_t i = 0; i < bases.size(); ++i)
        {
            const float ref = std::pow (bases[i], exps[i]);
            EXPECT_NEAR (ref, out[i], std::max (1.0e-6f, std::abs (ref) * 1.0e-5f))
                << "a=" << bases[i] << ", b=" << exps[i];
        }
    }
}

TEST_F (YdspFastMathTests, PowersAndScaledExponentialsStayWithinAFewUlp)
{
    std::vector<float> bases, exponents, wide;
    for (int i = 0; i <= 4000; ++i)
    {
        bases.push_back (std::exp2 (static_cast<float> (i * 37 % 4001) * 0.005f - 10.0f));
        exponents.push_back (static_cast<float> (i) * 0.002f - 4.0f);
        wide.push_back (9.0f * exponents.back());
    }

    const auto expectWithin = [] (double maxUlps, const std::vector<float>& out, auto&& exact)
    {
        for (size_t i = 0; i < out.size(); ++i)
        {
            const double expected = exact (i);
            const auto rounded = static_cast<float> (expected);
            const double ulp = std::nextafter (rounded, std::numeric_limits<float>::infinity()) - rounded;
            ASSERT_NEAR (expected, out[i], maxUlps * ulp) << "index " << i;
        }
    };

    for (const auto& options : { scalarFastMathOptions(), hostFastMathOptions() })
    {
        expectWithin (4.0, runBinary ("pow (a, b)", bases, exponents, options), [&] (size_t i) { return std::pow (static_cast<double> (bases[i]), static_cast<double> (exponents[i])); });
        expectWithin (1.5, runUnary ("pow (2.0, in)", wide, options), [&] (size_t i) { return std::exp2 (static_cast<double> (wide[i])); });
        expectWithin (1.5, runUnary ("exp (0.75 * in)", wide, options), [&] (size_t i) { return std::exp (0.75 * wide[i]); });

        // A factor fixed for the block must not be merged into the base.
        const auto scaled = runUnary ("sampleRate * 0.00002 * in", wide, options);
        expectWithin (1.5, runUnary ("pow (10.0, sampleRate * 0.00002 * in)", wide, options), [&] (size_t i) { return std::pow (10.0, static_cast<double> (scaled[i])); });
    }
}

TEST_F (YdspFastMathTests, PowDistinguishesOddEvenAndFractionalExponentsOnNegativeBases)
{
    const auto inf = std::numeric_limits<float>::infinity();
    const auto nan = std::numeric_limits<float>::quiet_NaN();
    const std::vector<float> bases { -2, -2, -2, -2, -2, -2, -1, -1,
                                     -2, -2, -1, -1, -0.0f, -0.0f, 4, -2,
                                     inf, -inf, -inf, -inf, -inf, -inf, nan, nan,
                                     1, 1, -1, -1, -1, 0, -2, 0.5f, -inf };
    const std::vector<float> exps { 3, 4, -3, -4, 0, 1.5f, 16777215, 16777216,
                                    std::nextafter (3.0f, 0.0f), std::nextafter (-4.0f, -5.0f),
                                    -16777215, -16777216, 3, -3, -0.5f, -0.5f,
                                    0.5f, 0.5f, -0.5f, 3, -3, 2, 0, 2,
                                    nan, inf, inf, -inf, nan, nan, -inf, inf, -0.5f };

    for (const auto& options : { scalarFastMathOptions(), hostFastMathOptions(), hostStrictOptions() })
    {
        const auto out = runBinary ("pow (a, b)", bases, exps, options);
        ASSERT_EQ (bases.size(), out.size());

        for (size_t i = 0; i < out.size(); ++i)
        {
            SCOPED_TRACE (i);
            const auto ref = std::pow (bases[i], exps[i]);
            if (std::isnan (ref))
                EXPECT_TRUE (std::isnan (out[i]));
            else if (std::isinf (ref))
                EXPECT_EQ (ref, out[i]);
            else
            {
                EXPECT_NEAR (ref, out[i], std::max (1.0e-6f, std::abs (ref) * 1.0e-5f));
                EXPECT_EQ (std::signbit (ref), std::signbit (out[i]));
            }
        }
    }
}

TEST_F (YdspFastMathTests, HalfPowerPreservesPowSemanticsAtNegativeZeroAndInfinity)
{
    const auto inf = std::numeric_limits<float>::infinity();
    const std::vector<float> input { -0.0f, -inf, -4, 4, 0, 1, inf, -1, -0.0f, -inf };
    for (const auto& options : { scalarFastMathOptions(), hostFastMathOptions() })
    {
        const auto out = runUnary ("pow (in, 0.5)", input, options);
        ASSERT_EQ (input.size(), out.size());
        for (size_t i = 0; i < input.size(); ++i)
        {
            const auto expected = std::pow (input[i], 0.5f);
            if (std::isnan (expected))
                EXPECT_TRUE (std::isnan (out[i]));
            else
            {
                EXPECT_EQ (expected, out[i]);
                EXPECT_FALSE (std::signbit (out[i]));
            }
        }
    }
}

TEST_F (YdspFastMathTests, SmallConstantPowersPreserveNegativeInputsAndScalarTails)
{
    const std::vector<float> input { -2, -1, -0.25f, 0, 0.125f, 0.5f, 1, 2, -0.5f };
    for (int exponent = 2; exponent <= 10; ++exponent)
    {
        SCOPED_TRACE (exponent);
        const auto out = runUnary ("pow (in, " + String (exponent) + ".0)", input, hostFastMathOptions());
        ASSERT_EQ (input.size(), out.size());
        for (size_t i = 0; i < input.size(); ++i)
            EXPECT_FLOAT_EQ (std::pow (input[i], static_cast<float> (exponent)), out[i]);
    }
}

TEST_F (YdspFastMathTests, AtanAndAtan2MatchLibmAcrossAllQuadrants)
{
    std::vector<float> input;
    for (int i = -100; i <= 100; ++i)
        input.push_back (static_cast<float> (i) * 0.2f);

    const std::vector<float> ys { 1.0f, 1.0f, -1.0f, -1.0f, 0.0f, 1.0f, 0.0f, -1.0f, 0.0f, 0.3f, -2.7f };
    const std::vector<float> xs { 1.0f, -1.0f, -1.0f, 1.0f, 1.0f, 0.0f, -1.0f, 0.0f, 0.0f, -1.5f, 0.4f };

    for (const auto& options : { scalarFastMathOptions(), hostFastMathOptions() })
    {
        const auto atanOut = runUnary ("atan (in)", input, options);
        ASSERT_EQ (input.size(), atanOut.size());

        for (size_t i = 0; i < input.size(); ++i)
            EXPECT_NEAR (std::atan (input[i]), atanOut[i], 1.0e-5f) << "x=" << input[i];

        const auto atan2Out = runBinary ("atan2 (a, b)", ys, xs, options);
        ASSERT_EQ (ys.size(), atan2Out.size());

        for (size_t i = 0; i < ys.size(); ++i)
            EXPECT_NEAR (std::atan2 (ys[i], xs[i]), atan2Out[i], 1.0e-5f)
                << "y=" << ys[i] << ", x=" << xs[i];
    }
}

TEST_F (YdspFastMathTests, TanMatchesLibmAcrossSvfAndQuadrants)
{
    std::vector<float> input;
    for (int i = -140; i <= 140; ++i)
    {
        const float x = static_cast<float> (i) * 0.02f;
        if (std::abs (std::abs (x) - piValue * 0.5f) > 0.05f)
            input.push_back (x);
    }

    for (const auto& options : { scalarFastMathOptions(), hostFastMathOptions() })
    {
        const auto tanOut = runUnary ("tan (in)", input, options);
        ASSERT_EQ (input.size(), tanOut.size());

        for (size_t i = 0; i < input.size(); ++i)
        {
            const float ref = std::tan (input[i]);
            EXPECT_NEAR (ref, tanOut[i], std::max (1.0e-6f, std::abs (ref) * 2.0e-6f)) << "x=" << input[i];
        }
    }
}

TEST_F (YdspFastMathTests, VectorizedBankLoopMatchesStrictLibm)
{
    const char* source = R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[8];

            process {
                float sum = 0.0;

                for i in 0..8 {
                    float phase = in + float (i) * 0.125;
                    z[i] = sin (phase) * 0.5 + cos (phase) * 0.25 + tanh (phase) * 0.25;
                    sum = sum + z[i];
                }

                out = sum;
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP";

    std::vector<float> input (64);
    for (size_t i = 0; i < input.size(); ++i)
        input[i] = -4.0f + static_cast<float> (i) * 0.125f;

    const auto runPatch = [&] (const YdspCompileOptions& options)
    {
        YdspCompiler compiler;
        auto result = compiler.compile (source, options);
        EXPECT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();
        auto graphOwner = std::move (result).getValue();
        auto& graph = *graphOwner;
        graph.prepare (48000.0, static_cast<int> (input.size()));
        std::vector<float> output (input.size(), 0.0f);
        std::vector<YdspInputBuffer> inputs { YdspInputBuffer (Span<const float> (input.data(), input.size())) };
        std::vector<YdspOutputBuffer> outputs { YdspOutputBuffer (Span<float> (output.data(), output.size())) };
        graph.process (YdspProcessRequest { inputs, outputs, static_cast<int> (input.size()) });
        return output;
    };

    const auto fastOut = runPatch (hostFastMathOptions());
    const auto strictOut = runPatch (hostStrictOptions());
    ASSERT_EQ (strictOut.size(), fastOut.size());

    for (size_t i = 0; i < fastOut.size(); ++i)
        EXPECT_NEAR (strictOut[i], fastOut[i], 2.0e-5f) << "sample=" << i;
}

TEST_F (YdspFastMathTests, StrictPairedAnglesKeepOneUlpAcrossRangeReductions)
{
    YdspCompiler compiler;
    auto result = compiler.compile (R"YDSP(
        processor P {
            input stream x;
            output stream s, c;
            process { s = sin (x); c = cos (x); }
        }
        graph G {
            input stream x;
            output stream s, c;
            node p = P;
            connection { x -> p.x; p.s -> s; p.c -> c; }
        }
    )YDSP", hostStrictOptions());
    ASSERT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();
    auto graph = std::move (result).getValue();
    const auto inf = std::numeric_limits<float>::infinity();
    std::vector<float> input { -0.0f, 0.0f, -inf, inf, std::numeric_limits<float>::quiet_NaN(),
                               -128.0f, 128.0f, std::numeric_limits<float>::max() };
    for (int i = -1024; i <= 1024; ++i)
        input.push_back (i * piValue * 0.5f);
    const int frames = static_cast<int> (input.size());
    ASSERT_TRUE (graph->prepare (48000.0, frames).wasOk());
    std::vector<float> sine (frames), cosine (frames);
    YdspInputBuffer inputs[] { Span<const float> (input) };
    YdspOutputBuffer outputs[] { Span<float> (sine), Span<float> (cosine) };
    ASSERT_EQ (YdspProcessResult::ok, graph->process ({ inputs, outputs, frames }));
    EXPECT_TRUE (std::signbit (sine.front()));
    for (int i = 0; i < frames; ++i)
    {
        const double x = input[i];
        for (const auto [actual, expected] : { std::pair { sine[i], static_cast<float> (std::sin (x)) },
                                               { cosine[i], static_cast<float> (std::cos (x)) } })
        {
            if (std::isnan (expected))
                EXPECT_TRUE (std::isnan (actual));
            else
                EXPECT_EQ (actual, std::nextafter (expected, actual)) << x;
        }
    }
}

TEST_F (YdspFastMathTests, StrictVectorPowersKeepOneUlpAcrossRangeBoundaries)
{
    const auto source = R"YDSP(
        processor P {
            input stream x;
            output stream a, b;
            process { a = pow (2.0, x); b = pow (10.0, x); }
        }
        graph G {
            input stream x;
            output stream a, b;
            node p = P;
            connection { x -> p.x; p.a -> a; p.b -> b; }
        }
    )YDSP";
    YdspCompiler compiler;
    auto result = compiler.compile (source, hostStrictOptions());
    ASSERT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();
    auto graph = std::move (result).getValue();
    const float inf = std::numeric_limits<float>::infinity();
    std::vector<float> input { -inf, inf, std::numeric_limits<float>::quiet_NaN(), -0.0f,
                               -150.0f, -149.0f, -126.0f, std::nextafter (128.0f, 0.0f),
                               128.0f, -45.0f, 38.53184f, std::nextafter (38.53184f, 0.0f) };
    for (int i = -2048; i <= 2048; ++i)
        input.push_back (i * 0.019f);
    const int frames = static_cast<int> (input.size());
    ASSERT_TRUE (graph->prepare (48000.0, frames).wasOk());
    std::vector<float> a (frames), b (frames);
    YdspInputBuffer inputs[] { Span<const float> (input) };
    YdspOutputBuffer outputs[] { Span<float> (a), Span<float> (b) };
    ASSERT_EQ (YdspProcessResult::ok, graph->process ({ inputs, outputs, frames }));
    for (int base : { 2, 10 })
        for (int i = 0; i < frames; ++i)
        {
            const float expected = static_cast<float> (std::pow (static_cast<double> (base), input[i]));
            const float actual = base == 2 ? a[i] : b[i];
            if (std::isnan (expected))
                EXPECT_TRUE (std::isnan (actual));
            else if (expected == 0 || std::isinf (expected))
                EXPECT_EQ (expected, actual);
            else
                EXPECT_LE (std::abs (static_cast<int64> (std::bit_cast<uint32> (actual)) - std::bit_cast<uint32> (expected)), 1)
                    << base << " ^ " << input[i];
        }
}

TEST_F (YdspFastMathTests, StrictShaperMovesPastOnlyIndependentCalls)
{
    using Op = YdspIrOp;
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);
    for (const bool dependent : { false, true })
    {
        auto fn = makeUnaryFunction (Op::tanhF, YdspValueType::float32Type, 4, false);
        fn.vectorMathEnabled = true;
        fn.valueTypes.push_back (YdspValueType::float32Type);
        fn.valueLanes.push_back (4);
        auto& ops = fn.blocks.front().insts;
        ops.insert (ops.begin() + 2, YdspIrInst { Op::atanF, 2, dependent ? 1 : 0 });
        ASSERT_TRUE (optimizer.lowerStrictVectorTranscendentals (fn));
        const auto call = std::find_if (ops.begin(), ops.end(), [] (const auto& op) { return op.op == Op::atanF; });
        const auto result = std::find_if (ops.begin(), ops.end(), [] (const auto& op) { return op.result == 1; });
        ASSERT_NE (ops.end(), call);
        ASSERT_NE (ops.end(), result);
        EXPECT_EQ (dependent, result < call);
    }
}

TEST_F (YdspFastMathTests, StrictSineUsesOnlyProvenExtractedLaneBounds)
{
    using Op = YdspIrOp;
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);
    for (const bool bounded : { false, true })
    {
        YdspIrFunction fn;
        fn.fastMath = false;
        fn.vectorMathEnabled = true;
        fn.valueTypes.assign (6, YdspValueType::float32Type);
        fn.valueLanes = { 4, 4, 4, 1, 4, 4 };
        fn.blocks.emplace_back().insts = {
            { Op::loadStateF, 0, 0 },
            { Op::floorF, 1, 0 },
            { Op::subF, 2, 0, 1 },
            { Op::vextractF, 3, bounded ? 2 : 0, -1, -1, 2 },
            { Op::vsplat, 4, 3 },
            { Op::sinF, 5, 4 }
        };
        EXPECT_EQ (bounded, optimizer.lowerStrictVectorTranscendentals (fn));
        EXPECT_EQ (bounded ? 0 : 1, countInst (fn, Op::sinF));
    }
}

TEST_F (YdspFastMathTests, StrictBoundedTrigUsesPackedFmaOnlyWhenAvailable)
{
    using Op = YdspIrOp;
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);
    for (const bool packedFma : { false, true })
    {
        YdspIrFunction fn;
        fn.fastMath = false;
        fn.vectorMathEnabled = true;
        fn.packedFmaAvailable = packedFma;
        fn.valueTypes.assign (5, YdspValueType::float32Type);
        fn.valueLanes.assign (5, 4);
        fn.blocks.emplace_back().insts = {
            { Op::loadStateF, 0, 0 },
            { Op::floorF, 1, 0 },
            { Op::subF, 2, 0, 1 },
            { Op::sinF, 3, 2 },
            { Op::cosF, 4, 2 }
        };
        auto sineOnly = fn;
        sineOnly.blocks.front().insts.pop_back();
        ASSERT_TRUE (optimizer.lowerStrictVectorTranscendentals (sineOnly));
        EXPECT_EQ (packedFma ? 0 : 1, countInst (sineOnly, Op::selectB));
        verifyVectorLanesWellFormed (sineOnly, 4);

        ASSERT_TRUE (optimizer.lowerStrictVectorTranscendentals (fn));
        EXPECT_EQ (1, countInst (fn, Op::rintF));
        EXPECT_EQ (2, countInst (fn, Op::selectB));
        EXPECT_EQ (packedFma, countInst (fn, Op::fmaF) > 0);
        EXPECT_EQ (packedFma, countInst (fn, Op::fmsubF) > 0);
        verifyVectorLanesWellFormed (fn, 4);
    }
}

TEST_F (YdspFastMathTests, StrictWrappedTrigKeepsOneUlpAcrossQuadrants)
{
    std::vector<float> input;
    for (int i = 0; i < 65536; ++i)
        input.push_back (static_cast<float> (i) / 65536.0f);
    for (uint32 bits = std::bit_cast<uint32> (0x1p-22f); bits < std::bit_cast<uint32> (1.0f); bits += 8191)
        input.push_back (std::bit_cast<float> (bits));
    for (int i = 1; i <= 81; ++i)
    {
        const auto phase = static_cast<float> (i * MathConstants<double>::pi / 256.0);
        input.push_back (std::nextafter (phase, 0.0f));
        input.push_back (phase);
        input.push_back (std::nextafter (phase, 1.0f));
    }

    const auto sine = runUnary ("sin (128.0 * (in - floor (in)))", input, hostStrictOptions());
    const auto cosine = runUnary ("cos (128.0 * (in - floor (in)))", input, hostStrictOptions());
    ASSERT_EQ (input.size(), sine.size());
    ASSERT_EQ (input.size(), cosine.size());
    for (size_t i = 0; i < input.size(); ++i)
    {
        const double angle = input[i] * 128.0;
        ASSERT_EQ (sine[i], std::nextafter (static_cast<float> (std::sin (angle)), sine[i])) << angle;
        ASSERT_EQ (cosine[i], std::nextafter (static_cast<float> (std::cos (angle)), cosine[i])) << angle;
    }
}

TEST_F (YdspFastMathTests, LowerStrictVectorTranscendentalsPreservesOneUlpOnTanhAndBoundedSin)
{
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);
    optimizer.setTargetHasVectorMath (true);

    // 1. The small-argument correction needs no division.
    for (const bool packedFma : { false, true })
    {
        auto fn = makeUnaryFunction (YdspIrOp::tanhF, YdspValueType::float32Type, 4, false);
        fn.vectorMathEnabled = true;
        fn.packedFmaAvailable = packedFma;
        EXPECT_TRUE (optimizer.lowerStrictVectorTranscendentals (fn));
        EXPECT_EQ (0, countInst (fn, YdspIrOp::tanhF));
        EXPECT_EQ (1, countInst (fn, YdspIrOp::divF));
        EXPECT_EQ (packedFma, countInst (fn, YdspIrOp::fmaF) > 0);
        verifyVectorLanesWellFormed (fn, 4);
    }

    const auto buildNativeStrict = [&] (StringRef source) -> std::unique_ptr<YdspIrProgram>
    {
        YdspLexer lexer (source, diagnostics);
        auto program = YdspParser (lexer.tokenize(), diagnostics).parseProgram();
        if (program == nullptr)
            return nullptr;
        auto analyzed = YdspSemanticAnalyzer (diagnostics).analyze (std::move (program));
        if (analyzed == nullptr)
            return nullptr;
        YdspOptimizer opt (diagnostics);
        opt.setFastMath (false);
        opt.setVectorizationEnabled (true);
        opt.setVectorWidth (4);
        opt.setTargetHasVectorMath (true);
        opt.setTargetHasVectorRamp (true);
        opt.setUnrollingEnabled (true);
        return opt.build (*analyzed);
    };

    // 2. Widened strict sin lowers inline when input is bounded via x - floor(x),
    //    and leaves unbounded inputs on Sleef u10.
    {
        const auto boundedSource = R"YDSP(
            processor P {
                output stream out;
                state float phase[8];
                process {
                    float acc = 0.0;
                    for k in 0..8 {
                        float p = phase[k] + 0.01 * float (k + 1);
                        p = p - floor (p);
                        phase[k] = p;
                        acc = acc + sin (2.0 * pi * p);
                    }
                    out = acc;
                }
            }
            graph G { output stream y; node p = P; connection { p.out -> y; } }
        )YDSP";

        auto ir = buildNativeStrict (boundedSource);
        ASSERT_NE (nullptr, ir) << diagnostics.toString();
        EXPECT_TRUE (ir->kernels[0]->vectorized);
        EXPECT_EQ (0, countInst (*ir->kernels[0], YdspIrOp::sinF));

        const auto unboundedSource = R"YDSP(
            processor P {
                input stream in;
                output stream out;
                state float z[8];
                process {
                    float acc = 0.0;
                    for k in 0..8 {
                        z[k] = sin (in * 200.0 + float (k));
                        acc = acc + z[k];
                    }
                    out = acc;
                }
            }
            graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
        )YDSP";

        auto unboundedIr = buildNativeStrict (unboundedSource);
        ASSERT_NE (nullptr, unboundedIr) << diagnostics.toString();
        EXPECT_GT (countInst (*unboundedIr->kernels[0], YdspIrOp::sinF), 0);
    }

    // 3. Verify strict tanh runtime accuracy (<= 1 ULP) against std::tanh across [-12, 12] and -0.0/NaN.
    const auto tanhSource = R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process { out = tanh (in); }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP";

    YdspCompiler compiler;
    auto strictResult = compiler.compile (tanhSource, hostStrictOptions());
    ASSERT_TRUE (strictResult.wasOk()) << compiler.getDiagnostics().toString();
    auto graphOwner = std::move (strictResult).getValue();
    auto& graph = *graphOwner;

    std::vector<float> input;
    input.push_back (-0.0f);
    input.push_back (std::numeric_limits<float>::quiet_NaN());
    input.push_back (std::numeric_limits<float>::infinity());
    input.push_back (-std::numeric_limits<float>::infinity());
    for (const float edge : { -9.5f, -0.625f, 0.625f, 9.5f })
    {
        input.push_back (std::nextafter (edge, 0.0f));
        input.push_back (edge);
        input.push_back (std::nextafter (edge, 2.0f * edge));
    }
    for (uint32 bits = std::bit_cast<uint32> (0x1p-14f); bits < std::bit_cast<uint32> (9.5f); bits += 8191)
        input.push_back (std::bit_cast<float> (bits));
    for (int i = -1200; i <= 1200; ++i)
        input.push_back (static_cast<float> (i) * 0.01f);

    ASSERT_TRUE (graph.prepare (48000.0, static_cast<int> (input.size())).wasOk());
    std::vector<float> output (input.size(), 0.0f);
    YdspInputBuffer inBuf[] { Span<const float> (input) };
    YdspOutputBuffer outBuf[] { Span<float> (output) };
    ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inBuf, outBuf, static_cast<int> (input.size()) }));

    for (size_t i = 0; i < input.size(); ++i)
    {
        if (std::isnan (input[i]))
        {
            EXPECT_TRUE (std::isnan (output[i]));
            continue;
        }
        if (input[i] == 0.0f)
        {
            EXPECT_EQ (0.0f, output[i]);
            EXPECT_EQ (std::signbit (input[i]), std::signbit (output[i]));
            continue;
        }

        // Rounded from the double result: a libm tanhf can itself be 2 ULP off.
        const float ref = static_cast<float> (std::tanh (static_cast<double> (input[i])));
        auto toOrdered = [] (float v) -> int32_t
        {
            const auto bits = std::bit_cast<int32_t> (v);
            return bits < 0 ? (std::numeric_limits<int32_t>::min() - bits) : bits;
        };
        const int32_t ulp = std::abs (toOrdered (output[i]) - toOrdered (ref));
        EXPECT_LE (ulp, 1) << "x=" << input[i] << " got=" << output[i] << " ref=" << ref;
    }
}

} // namespace yup::test
