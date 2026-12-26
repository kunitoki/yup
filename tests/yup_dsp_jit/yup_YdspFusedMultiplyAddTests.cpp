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

#include <cmath>
#include <map>
#include <memory>
#include <vector>

namespace yup::test
{

namespace
{

//==============================================================================
// The fused multiply-add: `fma (a, b, c)` in a patch, and the contraction pass
// that produces the same operation from `a * b + c`.
//
// Explicit fma() must match std::fma even where a fast contraction's
// intermediate float64 rounding would land exactly on a float32 midpoint.

/** Builds IR the way the native compile path does, with the passes a test asks
    for. Deliberately drives YdspOptimizer to exercise individual lowering
    capabilities; YdspCompileOptions supplies those capabilities in normal
    compilation. */
std::unique_ptr<YdspIrProgram> fmaBuildIr (StringRef source,
                                           YdspDiagnostics& diagnostics,
                                           bool contract,
                                           bool targetHasFma = true,
                                           bool targetHasPackedFma = false,
                                           bool vectorize = false)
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
    optimizer.setContractionEnabled (contract);
    optimizer.setTargetHasFusedMultiplyAdd (targetHasFma);
    optimizer.setTargetHasPackedFusedMultiplyAdd (targetHasPackedFma);
    optimizer.setVectorizationEnabled (vectorize);

    return optimizer.build (*analyzed);
}

/** Wraps a processor in the smallest graph that drives it. */
String fmaPatch (StringRef processorBody)
{
    return String (processorBody)
         + "\ngraph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }";
}

int fmaCountInst (const YdspIrFunction& fn, YdspIrOp op)
{
    int count = 0;

    for (const auto& block : fn.blocks)
        for (const auto& inst : block.insts)
            if (inst.op == op)
                ++count;

    return count;
}

/** The kernel of the single processor in a built program. */
const YdspIrFunction* fmaKernel (const YdspIrProgram& ir)
{
    return ir.kernels.empty() ? nullptr : ir.kernels.front().get();
}

/** Compiles and runs a patch over one block, returning the output. `listing`,
    when given, receives the listing of the kernel that actually ran, taken from
    the same graph the output came from - a second compile of the same source is
    not guaranteed to take the same path. */
std::vector<float> fmaRun (StringRef source, const std::vector<float>& input, String* listing = nullptr, bool fastMath = true,
                           YdspTargetPolicy target = YdspTargetPolicy::host)
{
    YdspCompiler compiler;

    YdspCompileOptions options;
    options.targetPolicy = target;
    options.fastMath = fastMath;
    options.emitAssemblyListing = listing != nullptr;

    auto result = compiler.compile (source, options);
    EXPECT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();

    if (! result.wasOk())
        return {};

    auto graphOwner = std::move (result).getValue();
    auto& graph = *graphOwner;
    graph.prepare (48000.0, static_cast<int> (input.size()));

    if (listing != nullptr)
        *listing = graph.getDiagnostics().toString();

    std::vector<float> output (input.size(), 0.0f);

    std::vector<YdspInputBuffer> inputs { YdspInputBuffer (Span<const float> (input.data(), input.size())) };
    std::vector<YdspOutputBuffer> outputs { YdspOutputBuffer (Span<float> (output.data(), output.size())) };

    graph.process (yup::YdspProcessRequest { inputs, outputs, static_cast<int> (input.size()) });

    return output;
}

/** Operands for which fusing is observable, which is a stronger requirement
    than it sounds and is asserted below rather than assumed.

    Fusing only removes a rounding, so it can only change the answer where that
    rounding was doing something. Multiplying by an exact power of two rounds to
    itself, so `x * 0.5 + y * 0.5` is bit-identical either way; and awkward-
    looking operands are no guarantee either - a first attempt at this test used
    1.0000001 / 0.30000001 / 0.70000005 and those agree exactly too.

    `0.1 * 0.6 + 1.0` does not: two roundings give 1.05999994, one gives
    1.06000006. Spelled the same way in the YDSP source below, as literals in
    both places, so that what the lexer parses is what the reference computes
    with. */
constexpr float fmaAwkwardA = 0.1f;
constexpr float fmaAwkwardB = 0.6f;
constexpr float fmaAwkwardC = 1.0f;

constexpr auto fmaIntrinsicSource = R"(
    processor P {
        input stream in;
        output stream out;
        process { out = fma (in, 0.6, 1.0); }
    }
)";

/** The same requirement for the fused multiply-*subtract* contraction forms
    from `c - a * b`, and a separate triple because the fma one does not meet
    it: `1.0 - 0.1 * 0.6` is 0.939999998 whichever way it is computed.

    `1.0 - 0.3 * 0.7` does differ - two roundings give 0.789999962, one gives
    0.790000021 - so it is the triple the fmsub tests below use. */
constexpr float fmsubAwkwardA = 0.3f;
constexpr float fmsubAwkwardB = 0.7f;
constexpr float fmsubAwkwardC = 1.0f;

constexpr auto fmsubContractedSource = R"(
    processor P {
        input stream in;
        output stream out;
        process { out = 1.0 - in * 0.7; }
    }
)";

/** What a fast math kernel makes of `a * b + c` on this host: one rounding where the target
    has the instruction, the multiply and the add it was written as anywhere else. */
float fmaContracted (float a, float b, float c)
{
    static const bool fuses = []
    {
        YdspCompiler compiler;
        YdspCompileOptions options;
        options.emitOptimizationReport = true;
        EXPECT_TRUE (compiler.compile (fmaPatch (fmaIntrinsicSource), options).wasOk());
        return compiler.getOptimizationReport().contractionEnabled;
    }();

    const volatile float product = a * b;
    return fuses ? std::fma (a, b, c) : product + c;
}

constexpr auto fmaVectorBankSource = R"(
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
)";

} // namespace

//==============================================================================

TEST (YdspFusedMultiplyAddTests, LowersTheIntrinsicToASingleOp)
{
    YdspDiagnostics diagnostics;

    const auto ir = fmaBuildIr (fmaPatch (R"(
        processor P {
            input stream in;
            output stream out;
            process { out = fma (in, 0.3, 0.7); }
        }
    )"),
                                diagnostics,
                                false);

    ASSERT_NE (nullptr, ir);
    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();

    const auto* kernel = fmaKernel (*ir);
    ASSERT_NE (nullptr, kernel);

    EXPECT_EQ (1, fmaCountInst (*kernel, YdspIrOp::fmaF));
}

TEST (YdspFusedMultiplyAddTests, RejectsFloat64Operands)
{
    YdspDiagnostics diagnostics;

    fmaBuildIr (fmaPatch (R"(
        processor P {
            input stream in;
            output stream out;
            process {
                float64 wide = float64 (in);
                out = float32 (fma (wide, wide, wide));
            }
        }
    )"),
                diagnostics,
                false);

    EXPECT_TRUE (diagnostics.hasErrors());
    EXPECT_TRUE (diagnostics.toString().contains ("float32 only"));
}

TEST (YdspFusedMultiplyAddTests, ExpandsToFloat64WhenTheTargetHasNoInstruction)
{
    YdspDiagnostics diagnostics;

    const auto ir = fmaBuildIr (fmaPatch (R"(
        processor P {
            input stream in;
            output stream out;
            process { out = fma (in, 0.3, 0.7); }
        }
    )"),
                                diagnostics,
                                false,
                                false);

    ASSERT_NE (nullptr, ir);
    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();

    const auto* kernel = fmaKernel (*ir);
    ASSERT_NE (nullptr, kernel);

    // Nothing is left for a backend that cannot lower it, and what replaced it
    // is the widen / multiply / add / narrow sequence.
    EXPECT_EQ (0, fmaCountInst (*kernel, YdspIrOp::fmaF));
    EXPECT_EQ (3, fmaCountInst (*kernel, YdspIrOp::extF));
    EXPECT_EQ (1, fmaCountInst (*kernel, YdspIrOp::truncF));
}

TEST (YdspFusedMultiplyAddTests, DoesNotExpandWhenTheTargetHasTheInstruction)
{
    YdspDiagnostics diagnostics;

    const auto ir = fmaBuildIr (fmaPatch (R"(
        processor P {
            input stream in;
            output stream out;
            process { out = fma (in, 0.3, 0.7); }
        }
    )"),
                                diagnostics,
                                false,
                                true);

    ASSERT_NE (nullptr, ir);

    const auto* kernel = fmaKernel (*ir);
    ASSERT_NE (nullptr, kernel);

    EXPECT_EQ (1, fmaCountInst (*kernel, YdspIrOp::fmaF));
    EXPECT_EQ (0, fmaCountInst (*kernel, YdspIrOp::extF));
}

//==============================================================================

TEST (YdspFusedMultiplyAddTests, ContractionDoesNothingUnlessEnabled)
{
    YdspDiagnostics diagnostics;

    const auto ir = fmaBuildIr (fmaPatch (R"(
        processor P {
            input stream in;
            output stream out;
            process { out = in * 0.3 + 0.7; }
        }
    )"),
                                diagnostics,
                                false);

    ASSERT_NE (nullptr, ir);

    const auto* kernel = fmaKernel (*ir);
    ASSERT_NE (nullptr, kernel);

    EXPECT_EQ (0, fmaCountInst (*kernel, YdspIrOp::fmaF));
}

TEST (YdspFusedMultiplyAddTests, ContractionFusesAMultiplyFeedingAnAdd)
{
    YdspDiagnostics diagnostics;

    const auto ir = fmaBuildIr (fmaPatch (R"(
        processor P {
            input stream in;
            output stream out;
            state float last;
            process {
                last = last * 0.3 + in;
                out = last;
            }
        }
    )"),
                                diagnostics,
                                true);

    ASSERT_NE (nullptr, ir);
    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();

    const auto* kernel = fmaKernel (*ir);
    ASSERT_NE (nullptr, kernel);

    EXPECT_EQ (1, fmaCountInst (*kernel, YdspIrOp::fmaF));

    // The multiply it consumed is gone rather than merely unread - the pass
    // only pays for itself if the dead-code pass behind it collects the
    // orphan.
    EXPECT_EQ (0, fmaCountInst (*kernel, YdspIrOp::mulF));
}

TEST (YdspFusedMultiplyAddTests, ContractionFusesTheMultiplyOnTheRecurrence)
{
    YdspDiagnostics diagnostics;

    // The wave folder's one-pole, and the case the choice exists for: *both*
    // operands of the add are fusable multiplies, only one can be fused, and
    // they are not equivalent. Fusing the `last` multiply leaves
    // `last -> fma -> last`; fusing the `y` one leaves
    // `last -> mul -> fma -> last`, a link longer round the chain that is the
    // whole critical path of this shape.
    const auto ir = fmaBuildIr (fmaPatch (R"(
        processor P {
            input stream in;
            output stream out;
            state float last;
            process {
                let y = in * 3.0;
                last = last * 0.5 + y * 0.5;
                out = last;
            }
        }
    )"),
                                diagnostics,
                                true);

    ASSERT_NE (nullptr, ir);
    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();

    const auto* kernel = fmaKernel (*ir);
    ASSERT_NE (nullptr, kernel);
    ASSERT_EQ (1, fmaCountInst (*kernel, YdspIrOp::fmaF));

    // One multiply survives - the one that was not fused - so counting alone
    // cannot say which was chosen. What identifies it is that the fused
    // operands are the ones feeding the surviving multiply's *consumer*: the
    // fused op must read the state register, not the multiply's result.
    const YdspIrInst* fused = nullptr;
    const YdspIrInst* survivor = nullptr;

    for (const auto& block : kernel->blocks)
    {
        for (const auto& inst : block.insts)
        {
            if (inst.op == YdspIrOp::fmaF)
                fused = &inst;
            else if (inst.op == YdspIrOp::mulF)
                survivor = &inst;
        }
    }

    ASSERT_NE (nullptr, fused);
    ASSERT_NE (nullptr, survivor);

    // The surviving multiply is `y * 0.5`, so it feeds the fused op's *addend*.
    // Had the other one been chosen, it would feed a factor instead.
    EXPECT_EQ (survivor->result, fused->c);
    EXPECT_NE (survivor->result, fused->a);
    EXPECT_NE (survivor->result, fused->b);
}

TEST (YdspFusedMultiplyAddTests, ContractionFollowsIndirectFeedbackDependencies)
{
    const auto source = fmaPatch (R"(
        processor P {
            input stream in; output stream out; state float z;
            process { z = 0.37 * z + 0.63 * (in - z); out = z; }
        }
    )");
    YdspDiagnostics diagnostics;
    const auto ir = fmaBuildIr (source, diagnostics, true);
    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    const auto* kernel = fmaKernel (*ir);
    ASSERT_NE (nullptr, kernel);

    const YdspIrInst* difference = nullptr;
    const YdspIrInst* fused = nullptr;
    for (const auto& block : kernel->blocks)
        for (const auto& inst : block.insts)
        {
            if (inst.op == YdspIrOp::subF)
                difference = &inst;
            if (inst.op == YdspIrOp::fmaF)
                fused = &inst;
        }

    ASSERT_NE (nullptr, difference);
    ASSERT_NE (nullptr, fused);
    EXPECT_TRUE (fused->a == difference->result || fused->b == difference->result);

    std::vector<float> input (2049);
    for (size_t i = 0; i < input.size(); ++i)
        input[i] = static_cast<float> (static_cast<int> (i % 31) - 15) / 16.0f;
    const auto output = fmaRun (source, input);
    ASSERT_EQ (input.size(), output.size());
    float state = 0.0f;
    for (size_t i = 0; i < input.size(); ++i)
    {
        const float differenceValue = input[i] - state;
        const float direct = 0.37f * state;
        state = fmaContracted (0.63f, differenceValue, direct);
        EXPECT_EQ (state, output[i]) << i;
    }
}

TEST (YdspFusedMultiplyAddTests, ContractionFusesTheRightProductOfADifference)
{
    const auto source = fmaPatch (R"(
        processor P {
            input stream in; output stream out;
            process { out = in * 0.3 - (in + 0.1) * 0.7; }
        }
    )");
    YdspDiagnostics diagnostics;
    const auto ir = fmaBuildIr (source, diagnostics, true);
    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    const auto* kernel = fmaKernel (*ir);
    ASSERT_NE (nullptr, kernel);
    EXPECT_EQ (1, fmaCountInst (*kernel, YdspIrOp::fmsubF));
    EXPECT_EQ (1, fmaCountInst (*kernel, YdspIrOp::mulF));

    const std::vector<float> input { -0.9f, -0.1f, 0.0f, 0.3f, 0.9f };
    const auto output = fmaRun (source, input);
    ASSERT_EQ (input.size(), output.size());
    for (size_t i = 0; i < input.size(); ++i)
    {
        const float left = input[i] * 0.3f;
        const float right = input[i] + 0.1f;
        EXPECT_EQ (fmaContracted (-right, 0.7f, left), output[i]);
    }
}

TEST (YdspFusedMultiplyAddTests, ContractionRequiresBothFactorsToSurviveUntilTheAdd)
{
    using Op = YdspIrOp;
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);
    for (const int destination : { 0, 1, 4 })
    {
        YdspIrFunction fn;
        fn.valueTypes.resize (6, YdspValueType::float32Type);
        auto& ops = fn.blocks.emplace_back().insts;
        ops = {
            { Op::loadStateF, 0, 0 },
            { Op::loadStateF, 1, 1 },
            { Op::loadStateF, 2, 2 },
            { Op::mulF, 3, 0, 1 },
            { Op::movF, destination, 2 },
            { Op::addF, 5, 2, 3 }
        };
        optimizer.contractMultiplyAdd (fn);
        EXPECT_EQ (destination == 4 ? Op::fmaF : Op::addF, ops.back().op);
    }
}

TEST (YdspFusedMultiplyAddTests, ContractionLeavesAMultiplyWithASecondReader)
{
    YdspDiagnostics diagnostics;

    // `scaled` is read by the add *and* by the output, so folding the multiply
    // into the add would delete a value something else still needs.
    const auto ir = fmaBuildIr (fmaPatch (R"(
        processor P {
            input stream in;
            output stream out;
            state float last;
            process {
                let scaled = in * 0.3;
                last = scaled + last;
                out = last + scaled;
            }
        }
    )"),
                                diagnostics,
                                true);

    ASSERT_NE (nullptr, ir);
    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();

    const auto* kernel = fmaKernel (*ir);
    ASSERT_NE (nullptr, kernel);

    EXPECT_EQ (0, fmaCountInst (*kernel, YdspIrOp::fmaF));
    EXPECT_EQ (1, fmaCountInst (*kernel, YdspIrOp::mulF));
}

TEST (YdspFusedMultiplyAddTests, FeedbackFusesTheStageButKeepsItsRoundedStateIncrement)
{
    const auto source = fmaPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z, last;
            process {
                let delta = (in - z) * 0.6;
                let stage = z + delta;
                z += 2.0 * delta;
                out = last;
                last = stage;
            }
        }
    )YDSP");
    const std::vector<float> input { 0.1f, 0.3f, -0.5f, 0.7f, -1.0f, 0.25f, -0.125f, 0.0f };
    for (const bool fastMath : { false, true })
    {
        const auto output = fmaRun (source, input, nullptr, fastMath);
        ASSERT_EQ (input.size(), output.size());
        float z = 0.0f, last = 0.0f;
        for (size_t i = 0; i < input.size(); ++i)
        {
            EXPECT_EQ (last, output[i]) << i << ", fastMath=" << fastMath;
            const float error = input[i] - z;
            const volatile float delta = error * 0.6f;
            last = fastMath ? fmaContracted (error, 0.6f, z) : z + delta;
            z += 2.0f * delta;
        }
    }
}

TEST (YdspFusedMultiplyAddTests, ContractionLeavesABankLoopUnfusedWithoutPackedFma)
{
    YdspDiagnostics diagnostics;

    // A non-FMA vector target retains packed multiply then add. It must not
    // form fmaF and rely on the scalar exact fallback, which cannot lower a
    // whole vector without changing the loop shape.
    const auto ir = fmaBuildIr (fmaPatch (fmaVectorBankSource), diagnostics, true, true, false, true);
    ASSERT_NE (nullptr, ir);

    const auto* kernel = fmaKernel (*ir);
    ASSERT_NE (nullptr, kernel);
    ASSERT_TRUE (kernel->vectorized);

    EXPECT_EQ (0, fmaCountInst (*kernel, YdspIrOp::fmaF));
}

TEST (YdspFusedMultiplyAddTests, ContractionFormsPackedFmaWhenTargetSupportsIt)
{
    YdspDiagnostics diagnostics;

    const auto ir = fmaBuildIr (fmaPatch (fmaVectorBankSource), diagnostics, true, true, true, true);
    ASSERT_NE (nullptr, ir);
    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();

    const auto* kernel = fmaKernel (*ir);
    ASSERT_NE (nullptr, kernel);
    ASSERT_TRUE (kernel->vectorized);

    EXPECT_EQ (1, fmaCountInst (*kernel, YdspIrOp::fmaF));
}

//==============================================================================
// The arithmetic. These run the compiled kernel, so they check whichever
// lowering this build selected - the instruction on a target that has one, the
// float64 expansion otherwise - against the same reference either way.

TEST (YdspFusedMultiplyAddTests, TheOperandsMakeFusingObservable)
{
    // The guard on every test below. Fusing only removes a rounding, so with
    // operands where that rounding did nothing the arithmetic tests would pass
    // against either lowering and prove nothing at all.
    EXPECT_NE (std::fma (fmaAwkwardA, fmaAwkwardB, fmaAwkwardC),
               fmaAwkwardA * fmaAwkwardB + fmaAwkwardC);
}

TEST (YdspFusedMultiplyAddTests, TheIntrinsicRoundsOnce)
{
    const std::vector<float> input (8, fmaAwkwardA);
    const auto output = fmaRun (fmaPatch (fmaIntrinsicSource), input);

    ASSERT_EQ (input.size(), output.size());

    // Exact equality, not EXPECT_FLOAT_EQ: that admits 4 ULP, and the whole
    // difference this test exists to see is one.
    const auto expected = std::fma (fmaAwkwardA, fmaAwkwardB, fmaAwkwardC);

    for (const auto sample : output)
        EXPECT_EQ (expected, sample);
}

TEST (YdspFusedMultiplyAddTests, MidpointKeepsTheDirectionOfTheTinyAddend)
{
    // 1.5 * (1 + 2^-23) lies halfway between the first two floats above 1.5.
    const auto runtime = fmaPatch (R"(
        processor P {
            input stream in;
            output stream out;
            process { out = fma (1.5, 1.00000011920928955078125, in); }
        }
    )");
    const auto folded = fmaPatch (R"(
        processor P {
            input stream in;
            output stream out;
            process { out = fma (1.5, 1.00000011920928955078125, -1.0e-30); }
        }
    )");
    const std::vector<float> input { -1.0e-30f, 0.0f, 1.0e-30f };
    const float below = 0x1.800002p0f;
    const float above = 0x1.800004p0f;
    for (const bool fast : { false, true })
    {
        EXPECT_EQ (std::vector<float> (input.size(), below), fmaRun (folded, input, nullptr, fast));
        for (const auto target : { YdspTargetPolicy::host, YdspTargetPolicy::baseline })
            EXPECT_EQ ((std::vector<float> { below, above, above }), fmaRun (runtime, input, nullptr, fast, target));
    }
}

TEST (YdspFusedMultiplyAddTests, ExplicitFmaChainRetainsTheInitialAddend)
{
    const auto source = fmaPatch (R"(
        processor P {
            input stream in;
            output stream out;
            process {
                float acc = -1.5;
                acc = fma (in, 1.00000011920928955078125, acc);
                acc = fma (in, 0.0, acc);
                acc = fma (in, 0.0, acc);
                acc = fma (in, 0.0, acc);
                out = acc;
            }
        }
    )");
    const std::vector<float> input (17, 1.5f);
    const auto expected = std::fma (1.5f, 0x1.000002p0f, -1.5f);
    for (const bool fast : { false, true })
        EXPECT_EQ (std::vector<float> (input.size(), expected), fmaRun (source, input, nullptr, fast));
}

TEST (YdspFusedMultiplyAddTests, MidpointKeepsTheResidualOfASmallProduct)
{
    // The product is just below half an ulp: 2^-24 * (1 - 2^-46).
    const auto source = fmaPatch (R"(
        processor P {
            input stream in;
            output stream out;
            process { out = fma (in, 5.960463766996327e-8, 1.00000011920928955078125); }
        }
    )");
    const std::vector<float> input { 0x1.000002p0f };
    EXPECT_EQ (input, fmaRun (source, input, nullptr, false, YdspTargetPolicy::baseline));
}

TEST (YdspFusedMultiplyAddTests, TheExpansionMatchesTheInstruction)
{
    // Both lowerings of one source. The portability property the whole design
    // rests on is that these are the same value, so the comparison is exact.
    YdspDiagnostics withInstruction;
    YdspDiagnostics withExpansion;

    const auto source = fmaPatch (fmaIntrinsicSource);

    const auto native = fmaBuildIr (source, withInstruction, false, true);
    const auto expanded = fmaBuildIr (source, withExpansion, false, false);

    ASSERT_NE (nullptr, native);
    ASSERT_NE (nullptr, expanded);

    // The two IR shapes differ, which is the point of the pass.
    EXPECT_EQ (1, fmaCountInst (*fmaKernel (*native), YdspIrOp::fmaF));
    EXPECT_EQ (0, fmaCountInst (*fmaKernel (*expanded), YdspIrOp::fmaF));

    // What must not differ is the value. This build compiles through whichever
    // path its host supports; the reference is the same either way.
    const std::vector<float> input (8, fmaAwkwardA);
    const auto output = fmaRun (source, input);

    ASSERT_EQ (input.size(), output.size());

    for (const auto sample : output)
        EXPECT_EQ (std::fma (fmaAwkwardA, fmaAwkwardB, fmaAwkwardC), sample);
}

//==============================================================================
// The fused multiply-subtract. There is no `fmsub()` to spell in a patch, so
// the only way to reach `fmsubF` is contraction of `c - a * b` - which is
// exactly why its rounding needs pinning: on AArch64 the operation has a
// hardware instruction (`fmsub d, n, m, a` = a - n * m, one rounding), where
// `fmul` + `fsub` would round twice.

TEST (YdspFusedMultiplyAddTests, TheFmsubOperandsMakeFusingObservable)
{
    // The guard on the two tests below, for the same reason the fma one exists:
    // with operands where the removed rounding did nothing, they would pass
    // against either lowering.
    EXPECT_NE (std::fma (-fmsubAwkwardA, fmsubAwkwardB, fmsubAwkwardC),
               fmsubAwkwardC - fmsubAwkwardA * fmsubAwkwardB);
}

TEST (YdspFusedMultiplyAddTests, ContractionFusesAMultiplyFeedingASubtract)
{
    YdspDiagnostics diagnostics;

    const auto ir = fmaBuildIr (fmaPatch (fmsubContractedSource), diagnostics, true);

    ASSERT_NE (nullptr, ir);
    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();

    const auto* kernel = fmaKernel (*ir);
    ASSERT_NE (nullptr, kernel);

    EXPECT_EQ (1, fmaCountInst (*kernel, YdspIrOp::fmsubF));
    EXPECT_EQ (0, fmaCountInst (*kernel, YdspIrOp::mulF));
}

TEST (YdspFusedMultiplyAddTests, ContractionFusesAProductMinusAnAddend)
{
    const auto source = fmaPatch (R"(
        processor P {
            input stream in; output stream out;
            process { out = in * 0.7 - 0.21; }
        }
    )");
    for (const bool contract : { false, true })
    {
        YdspDiagnostics diagnostics;
        const auto ir = fmaBuildIr (source, diagnostics, contract);
        ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
        ASSERT_NE (nullptr, ir);
        const auto* kernel = fmaKernel (*ir);
        ASSERT_NE (nullptr, kernel);
        EXPECT_EQ (contract ? 1 : 0, fmaCountInst (*kernel, YdspIrOp::fmaF));
        EXPECT_EQ (contract ? 0 : 1, fmaCountInst (*kernel, YdspIrOp::mulF));
    }

    const std::vector<float> input { -0.3f, 0.0f, 0.3f, 1.0f };
    String listing;
    const auto output = fmaRun (source, input, &listing);
    ASSERT_EQ (input.size(), output.size());

    for (size_t i = 0; i < input.size(); ++i)
        EXPECT_EQ (fmaContracted (input[i], 0.7f, -0.21f), output[i]) << std::endl
                                                                     << listing.toRawUTF8();
}

TEST (YdspFusedMultiplyAddTests, FusedProductSubtractPreservesTheOldStateAddend)
{
    const auto source = fmaPatch (R"(
        processor P {
            input stream in; output stream out; state float z;
            process { z = fma (0.7, in, -z); out = z; }
        }
    )");
    const std::vector<float> input { 0.3f, -0.1f, 0.0f, 0.9f, -0.7f, 0.2f };
    const auto output = fmaRun (source, input);
    ASSERT_EQ (input.size(), output.size());
    float state = 0.0f;
    for (size_t i = 0; i < input.size(); ++i)
    {
        state = std::fma (0.7f, input[i], -state);
        EXPECT_EQ (state, output[i]);
    }
}

TEST (YdspFusedMultiplyAddTests, FusedSubtractWriteBackPreservesEitherOldStateFactor)
{
    for (const auto* expression : { "in - z * 0.7", "in - 0.7 * z" })
    {
        const auto source = fmaPatch (String ("processor P { input stream in; output stream out; state float z; process { z = ")
                                     + expression + "; out = z; } }");
        const std::vector<float> input { 0.3f, -0.1f, 0.0f, 0.9f, -0.7f, 0.2f };
        const auto output = fmaRun (source, input);
        ASSERT_EQ (input.size(), output.size());
        float state = 0.0f;
        for (size_t i = 0; i < input.size(); ++i)
        {
            state = fmaContracted (-state, 0.7f, input[i]);
            EXPECT_EQ (state, output[i]);
        }
    }
}

TEST (YdspFusedMultiplyAddTests, TheContractedSubtractRoundsOnceWhereItIsFused)
{
    // `c - a * b` fused is `fma (-a, b, c)`: the product is formed exactly and
    // the subtraction rounds once. Exact equality, not EXPECT_FLOAT_EQ - the
    // whole difference under test is a single ULP.
    const std::vector<float> input (8, fmsubAwkwardA);
    const auto output = fmaRun (fmaPatch (fmsubContractedSource), input);

    ASSERT_EQ (input.size(), output.size());

    const auto expected = fmaContracted (-fmsubAwkwardA, fmsubAwkwardB, fmsubAwkwardC);

    for (const auto sample : output)
        EXPECT_EQ (expected, sample);
}

TEST (YdspFusedMultiplyAddTests, WithoutTheInstructionOnlyAnExplicitFmaRoundsOnce)
{
    // The scalar baseline has no fused multiply-add on any host. Emulating one costs
    // more than the multiply and the add, so fast math leaves those as they are.
    const auto source = fmaPatch ("processor P { input stream in; output stream out; process { out = in * 0.6 + 1.0; } }");
    const std::vector<float> input (8, fmaAwkwardA);

    EXPECT_EQ (fmaRun (source, input, nullptr, false, YdspTargetPolicy::baseline),
               fmaRun (source, input, nullptr, true, YdspTargetPolicy::baseline));
    EXPECT_EQ (std::vector<float> (8, std::fma (fmaAwkwardA, fmaAwkwardB, fmaAwkwardC)),
               fmaRun (fmaPatch (fmaIntrinsicSource), input, nullptr, true, YdspTargetPolicy::baseline));
}

//==============================================================================

TEST (YdspFusedMultiplyAddTests, FastMathFeedsTheCarriedValueThroughOneMultiplyAdd)
{
    const auto source = R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float x1;
            state float y1;
            state float y2;
            process {
                let y = 0.2 * in + 0.4 * x1 + 0.37 * y1 - 0.19 * y2;
                x1 = in;
                y2 = y1;
                y1 = y;
                out = y;
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP";

    for (const auto [fastMath, targetHasFma] : { std::pair { false, true }, { true, true }, { true, false } })
    {
        SCOPED_TRACE (::testing::Message() << fastMath << ", " << targetHasFma);

        YdspDiagnostics diagnostics;
        YdspLexer lexer (source, diagnostics);
        YdspParser parser (lexer.tokenize(), diagnostics);
        auto program = parser.parseProgram();
        ASSERT_NE (nullptr, program);

        YdspSemanticAnalyzer analyzer (diagnostics);
        auto analyzed = analyzer.analyze (std::move (program));
        ASSERT_NE (nullptr, analyzed);

        YdspOptimizer optimizer (diagnostics);
        optimizer.setContractionEnabled (targetHasFma);
        optimizer.setTargetHasFusedMultiplyAdd (targetHasFma);
        optimizer.setFastMath (fastMath);
        auto ir = optimizer.build (*analyzed);
        ASSERT_NE (nullptr, ir) << diagnostics.toString();

        // y1 is fed back from the previous sample, so the multiply-add it enters
        // is on the path every sample has to wait for. As written that is the
        // third of four chained operations; reordered, it is the last one, which
        // then both reads and writes y1. Without the instruction it is a product
        // and the sum that ends the chain.
        int carriedThroughOne = 0;

        for (const auto& block : ir->kernels[0]->blocks)
            for (const auto& inst : block.insts)
            {
                if ((inst.op == YdspIrOp::fmaF || inst.op == YdspIrOp::fmsubF)
                    && (inst.result == inst.a || inst.result == inst.b))
                    ++carriedThroughOne;

                if (inst.op == YdspIrOp::mulF)
                    for (const auto& sum : block.insts)
                        if ((sum.op == YdspIrOp::addF || sum.op == YdspIrOp::subF) && sum.b == inst.result
                            && (sum.result == inst.a || sum.result == inst.b))
                            ++carriedThroughOne;
            }

        EXPECT_EQ (fastMath ? 1 : 0, carriedThroughOne);
        EXPECT_EQ (0, fmaCountInst (*ir->kernels[0], YdspIrOp::extF));
    }
}

//==============================================================================

TEST (YdspFusedMultiplyAddTests, UnrollsFir32AndPeq10ScalarLoops)
{
    const auto fir32Source = fmaPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float c[32], h[32];
            state int idx;
            process {
                h[idx] = in;
                float acc = 0.0;
                for i in 0..32 { acc = acc + c[i] * h[(idx - i) & 31]; }
                idx = (idx + 1) & 31;
                out = acc;
            }
        }
    )YDSP");

    const auto peq10Source = fmaPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float b0[10], b1[10], b2[10], a1[10], a2[10];
            state float z1[10], z2[10];
            process {
                float x = in;
                for i in 0..10 {
                    let y = b0[i] * x + z1[i];
                    z1[i] = b1[i] * x - a1[i] * y + z2[i];
                    z2[i] = b2[i] * x - a2[i] * y;
                    x = y;
                }
                out = x;
            }
        }
    )YDSP");

    for (const auto& source : { fir32Source, peq10Source })
    {
        YdspDiagnostics diagnostics;
        YdspLexer lexer (source, diagnostics);
        YdspParser parser (lexer.tokenize(), diagnostics);
        auto program = parser.parseProgram();
        ASSERT_NE (nullptr, program) << diagnostics.toString();

        YdspSemanticAnalyzer analyzer (diagnostics);
        auto analyzed = analyzer.analyze (std::move (program));
        ASSERT_NE (nullptr, analyzed) << diagnostics.toString();

        YdspOptimizer optimizer (diagnostics);
        optimizer.setUnrollingEnabled (true);
        auto ir = optimizer.build (*analyzed);
        ASSERT_NE (nullptr, ir) << diagnostics.toString();
        ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();

        const auto* kernel = fmaKernel (*ir);
        ASSERT_NE (nullptr, kernel);

        const auto constantLoop = std::find_if (kernel->loops.begin(), kernel->loops.end(), [] (const YdspIrLoop& loop)
        {
            return loop.bound.kind == YdspLoopBoundKind::constant;
        });
        ASSERT_NE (kernel->loops.end(), constantLoop);
        EXPECT_TRUE (constantLoop->unrolled);
    }
}

TEST (YdspFusedMultiplyAddTests, AttackReleasePreservesSelectedUpdateAcrossTransitions)
{
    const auto source = fmaPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float attack = 0.27, release = 0.873;
            state float level;
            process {
                let pole = select (in > level, attack, release);
                level = in * (1.0 - pole) + level * pole;
                out = level;
            }
        }
    )YDSP");
    const std::vector<float> input { 0.0f, 1.0f, 0.75f, 0.0f, 0.125f, 1.0f, -0.5f, 0.5f, 0.0f };
    const auto output = fmaRun (source, input);
    const auto strict = fmaRun (source, input, nullptr, false);
    ASSERT_EQ (input.size(), output.size());
    ASSERT_EQ (input.size(), strict.size());
    float level = 0.0f;
    float strictLevel = 0.0f;
    for (size_t i = 0; i < input.size(); ++i)
    {
        const float pole = input[i] > level ? 0.27f : 0.873f;
        level = fmaContracted (input[i], 1.0f - pole, level * pole);
        EXPECT_EQ (level, output[i]);
        const float strictPole = input[i] > strictLevel ? 0.27f : 0.873f;
        const volatile float signal = input[i] * (1.0f - strictPole);
        const volatile float feedback = strictLevel * strictPole;
        strictLevel = signal + feedback;
        EXPECT_EQ (strictLevel, strict[i]);
    }
}

TEST (YdspFusedMultiplyAddTests, ParallelEnvelopeUpdatesStayOptionalContractions)
{
    using Op = YdspIrOp;
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);
    for (const bool contraction : { false, true })
    {
        // 0: input, 1: level, 2: attack, 3: release, 4: one, 5: the input is above the level
        YdspIrFunction fn;
        fn.valueTypes.resize (10, YdspValueType::float32Type);
        fn.valueTypes[5] = YdspValueType::boolType;
        auto& ops = fn.blocks.emplace_back().insts;
        ops = {
            { Op::gtF, 5, 0, 1 },
            { Op::selectB, 6, 5, 2, 3 },
            { Op::subF, 7, 4, 6 },
            { Op::mulF, 8, 0, 7 },
            { Op::fmaF, 9, 1, 6, 8 }
        };
        ops.back().isContraction = contraction;
        optimizer.parallelizeEnvelope (fn);
        ASSERT_EQ (8u, ops.size());
        for (const auto update : { 3u, 6u })
        {
            EXPECT_EQ (Op::fmaF, ops[update].op);
            EXPECT_EQ (contraction, ops[update].isContraction);
        }
    }
}

TEST (YdspFusedMultiplyAddTests, DelaysFeedbackUntilTheCoefficientIsAvailableUnlessTheAddendChanges)
{
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);
    optimizer.setFastMath (true);
    for (const bool overwrite : { false, true })
    {
        YdspIrFunction fn;
        fn.fastMath = true;
        fn.valueTypes.resize (7, YdspValueType::float32Type);
        auto& ops = fn.blocks.emplace_back().insts;
        ops = {
            { YdspIrOp::fmaF, 4, 0, 1, 2 },
            { YdspIrOp::loadStateF, 5, 0 },
            { YdspIrOp::movF, overwrite ? 2 : 6, 3 },
            { YdspIrOp::fmaF, 0, 5, 3, 4 }
        };
        optimizer.rebalanceMultiplyAddChains (fn);
        EXPECT_EQ (0, ops.front().a);
        EXPECT_EQ (5, ops.back().a);
        ops.front().isContraction = ops.back().isContraction = true;
        optimizer.rebalanceMultiplyAddChains (fn);
        EXPECT_EQ (overwrite ? 5 : 0, ops.back().a);
        EXPECT_EQ (overwrite ? YdspIrOp::fmaF : YdspIrOp::loadStateF, ops.front().op);
        EXPECT_EQ (overwrite ? 0 : 5, ops[overwrite ? 0 : 2].a);
    }
}

TEST (YdspFusedMultiplyAddTests, CombinesHistoriesOnlyWhileLateInputIsAvailable)
{
    using Op = YdspIrOp;
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);
    optimizer.setFastMath (true);
    for (const bool overwrite : { false, true })
    {
        YdspIrFunction fn;
        fn.isSampleMode = false;
        fn.fastMath = true;
        fn.valueTypes.resize (11, YdspValueType::float32Type);
        auto& ops = fn.blocks.emplace_back().insts;
        ops = {
            { Op::mulF, 4, 0, 1 },
            { Op::addF, 5, 4, 2 },
            { Op::fmaF, 6, 5, 1, 3 },
            { Op::movF, overwrite ? 5 : 7, 9 },
            { Op::fmsubF, 8, 0, 1, 2 },
            { Op::addF, 9, 6, 8 }
        };
        ops[2].isContraction = true;
        optimizer.rebalanceMultiplyAddChains (fn);
        EXPECT_EQ (overwrite ? Op::addF : Op::fmaF, ops.back().op);
        if (! overwrite)
        {
            EXPECT_EQ (Op::addF, ops[4].op);
            EXPECT_EQ (3, ops[4].a);
            EXPECT_EQ (8, ops[4].b);
            EXPECT_EQ (5, ops.back().a);
            EXPECT_EQ (ops[4].result, ops.back().c);
        }
    }
}

TEST (YdspFusedMultiplyAddTests, SumsThatFeedAStateAddTheLatestTermLast)
{
    using Op = YdspIrOp;
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);
    optimizer.setFastMath (true);

    // (late +- history) +- input in every operand order. Small integers add up
    // exactly in any order, so only a wrong sign or operand changes the value.
    for (int form = 0; form < 32; ++form)
    {
        const bool feedsState = (form & 16) != 0;
        const auto combine = [] (bool subtracts, int result, int x, int y, bool swapped)
        {
            const auto op = subtracts ? Op::subF : Op::addF;
            return swapped ? YdspIrInst { op, result, y, x } : YdspIrInst { op, result, x, y };
        };

        YdspIrFunction fn;
        fn.fastMath = true;
        fn.valueTypes.resize (6, YdspValueType::float32Type);
        auto& ops = fn.blocks.emplace_back().insts;
        ops = {
            { Op::loadStateF, 1, 0 },
            { Op::fmaF, 2, 0, 0, 0 },
            { Op::fmaF, 3, 2, 0, 0 },
            combine ((form & 1) != 0, 4, 3, 1, (form & 2) != 0),
            combine ((form & 4) != 0, 5, 4, 0, (form & 8) != 0),
            { Op::storeStateF, -1, 5 }
        };
        ops.back().memIndex = feedsState ? 0 : 1;

        const auto evaluate = [&ops]
        {
            std::array<float, 6> values { 3.0f, 7.0f };
            for (const auto& op : ops)
                if (op.op == Op::fmaF)
                    values[op.result] = values[op.a] * values[op.b] + values[op.c];
                else if (op.op == Op::addF)
                    values[op.result] = values[op.a] + values[op.b];
                else if (op.op == Op::subF)
                    values[op.result] = values[op.a] - values[op.b];
            return values[5];
        };

        const auto expected = evaluate();
        optimizer.rebalanceMultiplyAddChains (fn);
        EXPECT_EQ (expected, evaluate()) << form;
        EXPECT_EQ (feedsState, ops[4].a == 3 || ops[4].b == 3) << form;
    }
}

TEST (YdspFusedMultiplyAddTests, RotatingFeedbackFusesTheMostRecentSample)
{
    const auto source = fmaPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float a = 1.53, b = 0.72;
            state float z1, z2;
            process {
                let y = in + (a * z1 - b * z2);
                z2 = z1;
                z1 = y;
                out = y;
            }
        }
    )YDSP");
    std::vector<float> input (64);
    input.front() = 1.0f;
    const auto output = fmaRun (source, input);
    ASSERT_EQ (input.size(), output.size());
    float z1 = 0.0f, z2 = 0.0f;
    for (size_t i = 0; i < input.size(); ++i)
    {
        const float y = input[i] + fmaContracted (1.53f, z1, -0.72f * z2);
        EXPECT_EQ (y, output[i]) << i;
        z2 = z1;
        z1 = y;
    }
}

TEST (YdspFusedMultiplyAddTests, BinaryGateFusesTheReturningLevel)
{
    const auto source = fmaPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float attack = 0.27, release = 0.873;
            state float level;
            process {
                let gate = abs (max (float (select (in > 0.5, 1, 0)), select (in < 0.0, 1.0, 0.0)));
                let pole = select (gate > level, attack, release);
                level = gate * (1.0 - pole) + level * pole;
                out = level;
            }
        }
    )YDSP");
    const std::vector<float> input { 1.0f, 0.0f, -1.0f, 0.25f, 1.0f, 1.0f, 0.0f, -0.5f };
    const auto output = fmaRun (source, input);
    ASSERT_EQ (input.size(), output.size());
    float level = 0.0f;
    for (size_t i = 0; i < input.size(); ++i)
    {
        const bool open = input[i] > 0.5f || input[i] < 0.0f;
        level = fmaContracted (level, open ? 0.27f : 0.873f, open ? 1.0f - 0.27f : 0.0f);
        EXPECT_EQ (level, output[i]);
    }
}

TEST (YdspFusedMultiplyAddTests, LadderFeedbackRetainsTheInputAndReturningState)
{
    const auto source = fmaPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float amount = 0.17, feedback = -1.75;
            state float a, b, c, d;
            process {
                let pole = 1.0 - amount;
                a = pole * a + amount * (in + feedback * d);
                b = pole * b + amount * a;
                c = pole * c + amount * b;
                d = pole * d + amount * c;
                out = d;
            }
        }
    )YDSP");
    std::vector<float> input (4096);
    input[0] = 1.0f;
    input[27] = -0.5f;
    const auto output = fmaRun (source, input);
    ASSERT_EQ (input.size(), output.size());
    double stages[4] {};
    for (size_t i = 0; i < input.size(); ++i)
    {
        double x = input[i] - 1.75 * stages[3];
        for (auto& stage : stages)
        {
            stage += 0.17 * (x - stage);
            x = stage;
        }
        EXPECT_NEAR (x, output[i], 1e-7) << i;
    }
}

TEST (YdspFusedMultiplyAddTests, CoupledIntegratorKeepsBothFeedbackTerms)
{
    const auto source = fmaPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float v, w;
            process {
                let next = v + (in - 0.125 * w - 0.25 * v);
                w = w + next;
                v = next;
                out = next;
            }
        }
    )YDSP");
    std::vector<float> input (257);
    input[0] = 1.0f;
    input[43] = -0.75f;
    const auto output = fmaRun (source, input);
    ASSERT_EQ (input.size(), output.size());
    double v = 0.0, w = 0.0;
    for (size_t i = 0; i < input.size(); ++i)
    {
        v += input[i] - 0.125 * w - 0.25 * v;
        w += v;
        EXPECT_NEAR (v, output[i], 2e-7) << i;
    }
}

TEST (YdspFusedMultiplyAddTests, HadamardButterfliesPreserveEverySignedRow)
{
    using Op = YdspIrOp;
    constexpr const char* signs[] = { "++++++++", "+-+-+-+-", "++--++--", "+--++--+",
                                      "++++----", "+-+--+-+", "++----++", "+--+-++-" };
    constexpr float samples[] = { 3, -5, 11, -17, 23, 29, -31, 43 };
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);
    YdspIrFunction fn;
    for (const int lanes : { 1, 4 })
    {
        auto& ops = fn.blocks.emplace_back().insts;
        const int base = static_cast<int> (fn.valueTypes.size());
        const auto value = [&]
        {
            fn.valueLanes.push_back (lanes);
            fn.valueTypes.push_back (YdspValueType::float32Type);
            return static_cast<int> (fn.valueTypes.size() - 1);
        };
        for (int i = 0; i < 8; ++i)
            ops.push_back ({ Op::loadStateF, value(), i });
        std::map<std::string, int> prefixes;
        for (int row = 0; row < 8; ++row)
        {
            int sum = base;
            for (int k = 1; k < 8; ++k)
            {
                auto [it, inserted] = prefixes.emplace (std::string (signs[row], k + 1), -1);
                if (inserted)
                {
                    it->second = value();
                    ops.push_back ({ signs[row][k] == '+' ? Op::addF : Op::subF, it->second, sum, base + k });
                }
                sum = it->second;
            }
            ops.push_back ({ Op::storeStateF, -1, sum, -1, -1, row });
        }
    }
    optimizer.setFastMath (false);
    EXPECT_FALSE (optimizer.factorHadamardSums (fn));
    optimizer.setFastMath (true);
    for (auto& block : fn.blocks)
        block.insts[8].keepsSeparateRounding = true;
    EXPECT_FALSE (optimizer.factorHadamardSums (fn));
    for (auto& block : fn.blocks)
        block.insts[8].keepsSeparateRounding = false;
    ASSERT_TRUE (optimizer.factorHadamardSums (fn));
    optimizer.deadCodeElimination (fn);
    EXPECT_EQ (48, fmaCountInst (fn, Op::addF) + fmaCountInst (fn, Op::subF));
    std::vector<float> values (fn.valueTypes.size());
    for (const auto& block : fn.blocks)
    {
        int rows = 0;
        for (const auto& op : block.insts)
        {
            if (op.op == Op::loadStateF)
                values[op.result] = samples[op.a];
            else if (op.op == Op::storeStateF)
            {
                float expected = 0;
                for (int k = 0; k < 8; ++k)
                    expected += signs[op.memIndex][k] == '+' ? samples[k] : -samples[k];
                EXPECT_EQ (expected, values[op.a]);
                ++rows;
            }
            else
            {
                ASSERT_TRUE (op.op == Op::addF || op.op == Op::subF);
                EXPECT_EQ (fn.laneCountOf (op.a), fn.laneCountOf (op.result));
                values[op.result] = values[op.a] + (op.op == Op::addF ? values[op.b] : -values[op.b]);
            }
        }
        EXPECT_EQ (8, rows);
    }
}

TEST (YdspFusedMultiplyAddTests, ShortBalancedMixRetainsFusedProducts)
{
    YdspDiagnostics diagnostics;
    YdspOptimizer optimizer (diagnostics);
    optimizer.setFastMath (true);
    optimizer.setContractionEnabled (true);
    optimizer.setTargetHasPackedFusedMultiplyAdd (true);

    for (const int lanes : { 1, 4 })
    {
        YdspIrFunction fn;
        fn.fastMath = true;
        fn.vectorized = lanes > 1;
        fn.valueTypes.resize (31, YdspValueType::float32Type);
        fn.valueLanes.resize (31, lanes);
        auto& ops = fn.blocks.emplace_back().insts;
        for (int i = 0; i < 16; ++i)
            ops.push_back ({ YdspIrOp::loadStateF, i, i });
        for (int i = 0; i < 8; ++i)
            ops.push_back ({ YdspIrOp::mulF, 16 + i, i, i + 8 });
        int sum = 16;
        for (int i = 1; i < 8; ++i)
        {
            ops.push_back ({ YdspIrOp::addF, 23 + i, sum, 16 + i });
            sum = 23 + i;
        }
        ops.push_back ({ YdspIrOp::storeStateF, -1, sum, -1, -1, 0 });
        optimizer.splitWidenedReductionChains (fn);
        ASSERT_TRUE (fn.reductionSplit);
        optimizer.contractMultiplyAdd (fn);
        EXPECT_EQ (4, fmaCountInst (fn, YdspIrOp::fmaF));
    }
}

TEST (YdspFusedMultiplyAddTests, SplitsScalarReductionChainOnlyUnderFastMath)
{
    const auto fir32Source = fmaPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float c[32], h[32];
            state int idx;
            process {
                h[idx] = in;
                float acc = 0.0;
                for i in 0..32 { acc = acc + c[i] * h[(idx - i) & 31]; }
                idx = (idx + 1) & 31;
                out = acc;
            }
        }
    )YDSP");

    for (const bool fastMath : { false, true })
    {
        SCOPED_TRACE (fastMath);

        YdspDiagnostics diagnostics;
        YdspLexer lexer (fir32Source, diagnostics);
        YdspParser parser (lexer.tokenize(), diagnostics);
        auto program = parser.parseProgram();
        ASSERT_NE (nullptr, program);

        YdspSemanticAnalyzer analyzer (diagnostics);
        auto analyzed = analyzer.analyze (std::move (program));
        ASSERT_NE (nullptr, analyzed);

        YdspOptimizer optimizer (diagnostics);
        optimizer.setUnrollingEnabled (true);
        optimizer.setReductionSplittingEnabled (true);
        optimizer.setContractionEnabled (true);
        optimizer.setFastMath (fastMath);

        auto ir = optimizer.build (*analyzed);
        ASSERT_NE (nullptr, ir) << diagnostics.toString();
        ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();

        const auto* kernel = fmaKernel (*ir);
        ASSERT_NE (nullptr, kernel);
        EXPECT_FALSE (kernel->vectorized);
        EXPECT_EQ (fastMath, kernel->reductionSplit);

        if (fastMath)
        {
            EXPECT_EQ (4, fmaCountInst (*kernel, YdspIrOp::mulF));
            EXPECT_EQ (28, fmaCountInst (*kernel, YdspIrOp::fmaF));
            EXPECT_EQ (4, fmaCountInst (*kernel, YdspIrOp::addF));
        }
        else
        {
            EXPECT_EQ (0, fmaCountInst (*kernel, YdspIrOp::mulF));
            EXPECT_EQ (32, fmaCountInst (*kernel, YdspIrOp::fmaF));
            EXPECT_EQ (0, fmaCountInst (*kernel, YdspIrOp::addF));
        }
    }

    // Splitting explicit fma() calls would round the first products separately.
    const auto fmaFir32Source = fmaPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float c[32], h[32];
            state int idx;
            process {
                h[idx] = in;
                float acc = 0.0;
                for i in 0..32 { acc = fma (c[i], h[(idx - i) & 31], acc); }
                idx = (idx + 1) & 31;
                out = acc;
            }
        }
    )YDSP");

    for (const bool fastMath : { false, true })
    {
        SCOPED_TRACE (fastMath);

        YdspDiagnostics diagnostics;
        YdspLexer lexer (fmaFir32Source, diagnostics);
        YdspParser parser (lexer.tokenize(), diagnostics);
        auto program = parser.parseProgram();
        ASSERT_NE (nullptr, program);

        YdspSemanticAnalyzer analyzer (diagnostics);
        auto analyzed = analyzer.analyze (std::move (program));
        ASSERT_NE (nullptr, analyzed);

        YdspOptimizer optimizer (diagnostics);
        optimizer.setUnrollingEnabled (true);
        optimizer.setReductionSplittingEnabled (true);
        optimizer.setFastMath (fastMath);

        auto ir = optimizer.build (*analyzed);
        ASSERT_NE (nullptr, ir) << diagnostics.toString();
        ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();

        const auto* kernel = fmaKernel (*ir);
        ASSERT_NE (nullptr, kernel);
        EXPECT_FALSE (kernel->reductionSplit);
        EXPECT_EQ (0, fmaCountInst (*kernel, YdspIrOp::mulF));
        EXPECT_EQ (32, fmaCountInst (*kernel, YdspIrOp::fmaF));
    }
}

TEST (YdspFusedMultiplyAddTests, StrengthReducesIntegerAndHalfPowersOnlyUnderFastMath)
{
    struct Case
    {
        const char* exponent;
        int expectedMul;
        int expectedDiv;
        int expectedSqrt;
        int expectedLoads;
    };

    const Case cases[] {
        { "0.0", 0, 0, 0, 0 },
        { "1.0", 0, 0, 0, 1 },
        { "2.0", 1, 0, 0, 1 },
        { "3.0", 2, 0, 0, 1 },
        { "4.0", 2, 0, 0, 1 },
        { "-1.0", 0, 1, 0, 1 },
        { "-2.0", 1, 1, 0, 1 },
        { "-4.0", 2, 1, 0, 1 },
        { "0.5", 0, 0, 1, 1 },
    };

    for (const auto& item : cases)
    {
        const auto source = fmaPatch (String ("processor P { input stream in; output stream out; process { out = pow (in, ")
                                     + item.exponent + "); } }");

        for (const bool fastMath : { false, true })
        {
            SCOPED_TRACE (String (item.exponent) + (fastMath ? " fast" : " strict"));

            YdspDiagnostics diagnostics;
            YdspLexer lexer (source, diagnostics);
            YdspParser parser (lexer.tokenize(), diagnostics);
            auto program = parser.parseProgram();
            ASSERT_NE (nullptr, program);

            YdspSemanticAnalyzer analyzer (diagnostics);
            auto analyzed = analyzer.analyze (std::move (program));
            ASSERT_NE (nullptr, analyzed);

            YdspOptimizer optimizer (diagnostics);
            optimizer.setFastMath (fastMath);

            auto ir = optimizer.build (*analyzed);
            ASSERT_NE (nullptr, ir) << diagnostics.toString();
            ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();

            const auto* kernel = fmaKernel (*ir);
            ASSERT_NE (nullptr, kernel);

            if (fastMath)
            {
                EXPECT_EQ (0, fmaCountInst (*kernel, YdspIrOp::powF));
                EXPECT_EQ (0, fmaCountInst (*kernel, YdspIrOp::expF));
                EXPECT_EQ (item.expectedMul, fmaCountInst (*kernel, YdspIrOp::mulF));
                EXPECT_EQ (item.expectedDiv, fmaCountInst (*kernel, YdspIrOp::divF));
                EXPECT_EQ (item.expectedSqrt, fmaCountInst (*kernel, YdspIrOp::sqrtF));
                EXPECT_EQ (item.expectedLoads, fmaCountInst (*kernel, YdspIrOp::loadInput));
            }
            else
            {
                EXPECT_EQ (1, fmaCountInst (*kernel, YdspIrOp::powF));
            }
        }
    }

    // Widened powF(x, -4.0) preserves 4-lane shape and broadcasts 1.0 via vsplat.
    {
        YdspDiagnostics diagnostics;
        YdspOptimizer optimizer (diagnostics);
        YdspIrFunction fn;
        fn.fastMath = true;
        fn.vectorized = true;
        fn.vectorWidth = 4;
        fn.valueTypes = { YdspValueType::float32Type, YdspValueType::float32Type, YdspValueType::float32Type, YdspValueType::float32Type };
        fn.valueLanes = { 4, 1, 4, 4 };
        fn.blocks.resize (1);
        fn.blocks[0].insts = {
            { YdspIrOp::loadParam, 0, 0 },
            { YdspIrOp::constF, 1, -1, -1, -1, -1, -4.0 },
            { YdspIrOp::vsplat, 2, 1 },
            { YdspIrOp::powF, 3, 0, 2 }
        };

        EXPECT_TRUE (optimizer.algebraicSimplification (fn));
        EXPECT_EQ (0, fmaCountInst (fn, YdspIrOp::powF));
        EXPECT_EQ (2, fmaCountInst (fn, YdspIrOp::mulF));
        EXPECT_EQ (1, fmaCountInst (fn, YdspIrOp::divF));
        EXPECT_EQ (2, fmaCountInst (fn, YdspIrOp::vsplat));
        EXPECT_EQ (4, fn.laneCountOf (3));
    }

    // Compiled execution check for pow(x, 3.0) and pow(x, -4.0).
    const std::vector<float> input { 0.5f, 1.0f, 2.0f, 3.0f };

    const auto cubeOut = fmaRun (fmaPatch ("processor P { input stream in; output stream out; process { out = pow (in, 3.0); } }"), input);
    ASSERT_EQ (input.size(), cubeOut.size());
    for (size_t i = 0; i < input.size(); ++i)
        EXPECT_FLOAT_EQ (input[i] * input[i] * input[i], cubeOut[i]);

    const auto invQuarticOut = fmaRun (fmaPatch ("processor P { input stream in; output stream out; process { out = pow (in, -4.0); } }"), input);
    ASSERT_EQ (input.size(), invQuarticOut.size());
    for (size_t i = 0; i < input.size(); ++i)
    {
        const float x2 = input[i] * input[i];
        EXPECT_FLOAT_EQ (1.0f / (x2 * x2), invQuarticOut[i]);
    }
}

} // namespace yup::test
