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
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <vector>

using namespace yup;

namespace
{

//==============================================================================

std::unique_ptr<YdspIrProgram> vectorizerBuildIr (StringRef source, YdspDiagnostics& diagnostics, bool vectorRamp = false)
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
    optimizer.setTargetHasVectorRamp (vectorRamp);

    return optimizer.build (*analyzed);
}

String vectorizerPatch (StringRef processorBody)
{
    return String (processorBody)
         + "\ngraph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }";
}

int vectorizerCountInst (const YdspIrFunction& fn, YdspIrOp op)
{
    int count = 0;

    for (const auto& block : fn.blocks)
        for (const auto& inst : block.insts)
            if (inst.op == op)
                ++count;

    return count;
}

bool vectorizerWidens (StringRef processorBody)
{
    YdspDiagnostics diagnostics;
    auto ir = vectorizerBuildIr (vectorizerPatch (processorBody), diagnostics);

    EXPECT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    EXPECT_NE (nullptr, ir);

    if (ir == nullptr || ir->kernels.empty())
        return false;

    return ir->kernels[0]->vectorized;
}

// The tests read the assembly of the kernels in the diagnostics of the graph
std::unique_ptr<YdspAudioGraph> vectorizerCompileGraph (StringRef source, YdspCompiler& compiler, const YdspCompileOptions& options)
{
    auto listingOptions = options;
    listingOptions.emitAssemblyListing = true;

    auto result = compiler.compile (source, listingOptions);
    EXPECT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();

    if (! result.wasOk())
        return {};

    return std::move (result).getValue();
}

std::unique_ptr<YdspAudioGraph> vectorizerCompileGraph (StringRef source, YdspCompiler& compiler)
{
    return vectorizerCompileGraph (source, compiler, YdspCompileOptions {});
}

void vectorizerRunBlock (YdspAudioGraph& graph, const float* input, float* output, int numSamples)
{
    std::vector<YdspInputBuffer> inputs;
    inputs.emplace_back (Span<const float> (input, static_cast<size_t> (numSamples)));

    std::vector<YdspOutputBuffer> outputs;
    outputs.emplace_back (Span<float> (output, static_cast<size_t> (numSamples)));

    graph.process (yup::YdspProcessRequest { inputs, outputs, numSamples });
}

constexpr auto vectorizerBankSource = R"YDSP(
    let modes = 8;

    processor P {
        input stream in;
        output stream out;

        state float z[modes];

        process {
            float sum = 0.0;

            for i in 0..modes {
                z[i] = z[i] * 0.5 + in;
                sum = sum + z[i];
            }

            out = sum;
        }
    }
)YDSP";

constexpr auto vectorizerElementWiseSource = R"YDSP(
    let taps = 4;

    processor P {
        input stream in;
        output stream out;

        state float a[taps];

        process {
            for i in 0..taps {
                a[i] = a[i] * 0.5 + in * 0.25;
            }

            out = a[0] + a[3];
        }
    }
)YDSP";

// Three loops: loop 0 widens (constant span, bounded state-array accesses),
// loop 1 trips on a rounding op consuming a widened value (transcendentals are only admitted to
// the packed set when the target reports vector math, so this stays a
// rejection on both native and wasm), loop 2 is shorter than one vector.
// Fusing the producer with the scalar-only consumer would lose SIMD on loop 0.
// (The state arrays avoid the built-in constant names `pi`, `e` and `inf`.)
constexpr auto vectorizerMixedReasonsSource = R"YDSP(
    processor P {
        input stream in;
        output stream out;

        state float z[8];
        state float w[8];
        state float r[2];

        process block {
            let sample = in[0];
            for i in 0..8 { z[i] = z[i] * 0.5 + sample; }
            for j in 0..8 { w[j] = round (z[j]); }
            for k in 0..2 { r[k] = r[k] * 0.5; }

            out[0] = z[0] + w[0] + r[0];
        }
    }
)YDSP";

} // namespace

//==============================================================================

TEST (YdspVectorizerTests, WidensAConstantBoundBankLoop)
{
    YdspDiagnostics diagnostics;
    auto ir = vectorizerBuildIr (vectorizerPatch (vectorizerBankSource), diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    ASSERT_FALSE (ir->kernels.empty());

    const auto& fn = *ir->kernels[0];

    EXPECT_TRUE (fn.vectorized);
    EXPECT_EQ (YdspVectorizer::vectorWidth, fn.vectorWidth);

    EXPECT_GT (vectorizerCountInst (fn, YdspIrOp::vsplat), 0);
    EXPECT_EQ (0, vectorizerCountInst (fn, YdspIrOp::vreduceAddF));
    EXPECT_EQ (fn.vectorWidth, vectorizerCountInst (fn, YdspIrOp::vextractF));

    bool foundWidenedLoad = false;

    for (const auto& block : fn.blocks)
        for (const auto& inst : block.insts)
            if (inst.op == YdspIrOp::loadStateArrayF && fn.laneCountOf (inst.result) == fn.vectorWidth)
                foundWidenedLoad = true;

    EXPECT_TRUE (foundWidenedLoad);
}

TEST (YdspVectorizerTests, WidensAnElementWiseLoopWithNoReduction)
{
    YdspDiagnostics diagnostics;
    auto ir = vectorizerBuildIr (vectorizerPatch (vectorizerElementWiseSource), diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    ASSERT_FALSE (ir->kernels.empty());

    const auto& fn = *ir->kernels[0];

    EXPECT_TRUE (fn.vectorized);
    EXPECT_EQ (0, vectorizerCountInst (fn, YdspIrOp::vreduceAddF));
}

TEST (YdspVectorizerTests, IsOffUnlessEnabled)
{
    YdspDiagnostics diagnostics;

    YdspLexer lexer (vectorizerPatch (vectorizerBankSource), diagnostics);
    auto tokens = lexer.tokenize();

    YdspParser parser (std::move (tokens), diagnostics);
    auto program = parser.parseProgram();
    ASSERT_NE (nullptr, program);

    YdspSemanticAnalyzer analyzer (diagnostics);
    auto analyzed = analyzer.analyze (std::move (program));
    ASSERT_NE (nullptr, analyzed);

    YdspOptimizer optimizer (diagnostics); // no setVectorizationEnabled
    auto ir = optimizer.build (*analyzed);

    ASSERT_NE (nullptr, ir);
    ASSERT_FALSE (ir->kernels.empty());

    EXPECT_FALSE (ir->kernels[0]->vectorized);
    EXPECT_EQ (1, ir->kernels[0]->vectorWidth);
    EXPECT_TRUE (ir->kernels[0]->valueLanes.empty());
}

//==============================================================================

TEST (YdspVectorizerTests, WidensATripCountWithAScalarTail)
{
    // 6 modes with 4 lanes: two scalar iterations peeled, one vector trip.
    YdspDiagnostics diagnostics;
    auto ir = vectorizerBuildIr (vectorizerPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[6];
            process {
                for i in 0..6 { z[i] = z[i] * 0.5 + in; }
                out = z[0];
            }
        }
    )YDSP"), diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    ASSERT_FALSE (ir->kernels.empty());

    const auto& fn = *ir->kernels[0];

    EXPECT_TRUE (fn.vectorized);

    // The peel is straight-line code in the preheader: one constI index per
    // leading scalar iteration, plus the re-started induction at start + tail.
    const auto& preheader = fn.blocks[static_cast<size_t> (ir->kernels[0]->loops[0].headerBlock - 1)];
    bool foundPeelIndexZero = false;
    bool foundPeelIndexOne = false;
    bool foundVectorStart = false;

    for (const auto& inst : preheader.insts)
    {
        if (inst.op != YdspIrOp::constI)
            continue;

        foundPeelIndexZero = foundPeelIndexZero || inst.ivalue == 0;
        foundPeelIndexOne = foundPeelIndexOne || inst.ivalue == 1;
        foundVectorStart = foundVectorStart || inst.ivalue == 2;
    }

    EXPECT_TRUE (foundPeelIndexZero) << "the first scalar iteration must be peeled at index 0";
    EXPECT_TRUE (foundPeelIndexOne) << "the second scalar iteration must be peeled at index 1";
    EXPECT_TRUE (foundVectorStart) << "the vector loop must start at start + tail = 2";
}

TEST (YdspVectorizerTests, LeavesATripCountShorterThanOneVectorScalar)
{
    // 2 modes never fill a single 4-lane vector: no widening to gain from.
    EXPECT_FALSE (vectorizerWidens (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[2];
            process {
                for i in 0..2 { z[i] = z[i] * 0.5 + in; }
                out = z[0];
            }
        }
    )YDSP"));
}

TEST (YdspVectorizerTests, WidensAConstantBoundLoopWithANonZeroStart)
{
    // span = 12 - 2 = 10: two leading scalar iterations (i = 2, 3) and two
    // vector trips over [4, 12). The old divisibility-only rule would have
    // stepped from i = 2 by 4 and overrun the bound.
    EXPECT_TRUE (vectorizerWidens (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[12];
            process {
                for i in 2..12 { z[i] = z[i] * 0.5 + in; }
                out = z[2] + z[11];
            }
        }
    )YDSP"));
}

TEST (YdspVectorizerTests, RejectsARuntimeLoopBound)
{
    EXPECT_FALSE (vectorizerWidens (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[64];
            process block {
                for i in 0..blockSize { z[i] = z[i] * 0.5; }
                out[0] = z[0];
            }
        }
    )YDSP"));
}

TEST (YdspVectorizerTests, RejectsAnIndirectIndex)
{
    EXPECT_FALSE (vectorizerWidens (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[8];
            process {
                for i in 0..8 {
                    let j = 7 - i;
                    z[j] = z[j] * 0.5 + in;
                }
                out = z[0];
            }
        }
    )YDSP"));
}

TEST (YdspVectorizerTests, DeinterleavesTwoPackedReadsWithANonzeroStartAndPeel)
{
    const auto source = vectorizerPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float a[20] = { 0.0, 0.0, 1.0, 11.0, 2.0, 12.0, 3.0, 13.0, 4.0, 14.0,
                                  5.0, 15.0, 6.0, 16.0, 7.0, 17.0, 8.0, 18.0, 9.0, 19.0 };
            state float w[10];
            state int pos = 1;
            process {
                for i in 1..10 { w[i] = a[2 * i + 1] - a[i * 2] * in; }
                out = w[pos];
                pos = pos + 1;
            }
        }
    )YDSP");

    YdspDiagnostics diagnostics;
    auto ir = vectorizerBuildIr (source, diagnostics);
    ASSERT_NE (nullptr, ir) << diagnostics.toString();
    const auto& fn = *ir->kernels.front();
    EXPECT_EQ (2, vectorizerCountInst (fn, YdspIrOp::vdeinterleaveF));
    int loads = 0;
    for (const auto& block : fn.blocks)
        for (const auto& inst : block.insts)
            if (inst.op == YdspIrOp::loadStateArrayF && fn.laneCountOf (inst.result) == 4)
                ++loads;
    EXPECT_EQ (2, loads);

    YdspCompiler compiler;
    auto graph = vectorizerCompileGraph (source, compiler);
    ASSERT_NE (nullptr, graph);
    graph->prepare (48000.0, 9);
    std::vector<float> input (9, 3.0f), output (9);
    vectorizerRunBlock (*graph, input.data(), output.data(), 9);
    for (int i = 1; i <= 9; ++i)
        EXPECT_FLOAT_EQ (10.0f - 2.0f * i, output[static_cast<size_t> (i - 1)]);
}

TEST (YdspVectorizerTests, InterleavesReversedStoresWithANonzeroStartAndPeel)
{
    const auto source = vectorizerPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float src[10] = { 0.0, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0, 9.0 };
            state float dst[20];
            state int pos = 0;
            process {
                for i in 1..10 {
                    dst[2 * i + 1] = src[i] + in;
                    dst[i * 2] = src[i] * in;
                }
                out = dst[pos];
                pos = pos + 1;
            }
        }
    )YDSP");

    YdspDiagnostics diagnostics;
    auto ir = vectorizerBuildIr (source, diagnostics);
    ASSERT_NE (nullptr, ir) << diagnostics.toString();
    EXPECT_EQ (2, vectorizerCountInst (*ir->kernels.front(), YdspIrOp::vinterleaveF));

    YdspCompiler compiler;
    auto graph = vectorizerCompileGraph (source, compiler);
    ASSERT_NE (nullptr, graph);
    graph->prepare (48000.0, 20);
    std::vector<float> input (20, 10.0f), output (20);
    vectorizerRunBlock (*graph, input.data(), output.data(), 20);
    EXPECT_FLOAT_EQ (0.0f, output[0]);
    EXPECT_FLOAT_EQ (0.0f, output[1]);
    for (size_t i = 1; i < 10; ++i)
    {
        EXPECT_FLOAT_EQ (10.0f * i, output[2 * i]);
        EXPECT_FLOAT_EQ (10.0f + i, output[2 * i + 1]);
    }
}

TEST (YdspVectorizerTests, KeepsUnpairedAliasingAndEscapingScaledAccessesScalar)
{
    const String processor = R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float a[32], b[32], w[16];
            process {
                a[0] = in;
                b[1] = in;
                for i in 0..16 { BODY }
                out = w[0] + a[0] + b[1];
            }
        }
    )YDSP";
    for (const auto* body : { "w[i] = a[2 * i];",
                              "w[i] = a[2 * i] + b[2 * i + 1];",
                              "w[i] = a[2 * i] + a[2 * i + 1]; a[i] = in;",
                              "w[i] = a[2 * i] + a[2 * i + 1] + float (2 * i);",
                              "w[i] = a[2 * i] + a[2 * i + 3];",
                              "a[2 * i] = in;",
                              "a[2 * i] = in; b[2 * i + 1] = in;",
                              "a[2 * i] = in; a[2 * i + 1] = a[2 * i + 1] + in;",
                              "a[2 * i] = in; a[2 * i + 1] = a[i];",
                              "a[2 * i] = in; a[2 * i + 1] = in; a[i] = in;" })
        EXPECT_FALSE (vectorizerWidens (processor.replace ("BODY", body))) << body;
}

TEST (YdspVectorizerTests, WidensOffsetArrayAccessesThatKeepTheScalarOrder)
{
    struct Loop
    {
        const char* body;
        bool widens;
    };

    const Loop loops[] = {
        { "z[i] = z[i + 1] * 0.5 + in;", true },
        { "z[i - 2] = z[i - 1] * 0.5 + z[i] * 0.25 + in;", true },
        { "z[i + 8] = z[i] * 0.5 + in;", true },
        { "z[i + 8] = z[i + 8] * 0.5 + z[i]; z[i] = z[i] * 0.25 + in;", true },
        { "z[i + 3] = in * 0.5; z[i] = in + 1.0;", true },
        { "z[i + 1] = z[i] * 0.5 + in;", false },
        { "z[i] = z[i - 2] * 0.5 + in;", false },
        { "z[i] = in + 1.0; z[i + 3] = in * 0.5;", false },
        { "z[i] = in + 1.0; w[i] = z[i + 1];", false },
    };

    for (const auto& loop : loops)
    {
        const auto processor = String (R"YDSP(
            processor P {
                input stream in;
                output stream out;
                state float z[40];
                state float w[40];
                process {
                    for i in 2..29 { BODY }
                    float sum = 0.0;
                    for j in 0..40 { sum = sum * 0.9 + z[j] - w[j] * 0.7; }
                    out = sum;
                }
            }
        )YDSP").replace ("BODY", loop.body);

        EXPECT_EQ (loop.widens, vectorizerWidens (processor)) << loop.body;

        YdspCompileOptions scalarOptions;
        scalarOptions.optimizationTier = YdspOptimizationTier::baseline;

        YdspCompiler compiler;
        const auto scalar = vectorizerCompileGraph (vectorizerPatch (processor), compiler, scalarOptions);
        const auto widened = vectorizerCompileGraph (vectorizerPatch (processor), compiler);
        ASSERT_TRUE (scalar != nullptr && widened != nullptr);

        const std::vector<float> input { 0.5f, -1.0f, 0.25f, 0.0f, 0.75f, 1.0f, -0.125f, 0.3f };
        std::vector<float> expected (input.size()), output (input.size());

        scalar->prepare (48000.0, 8);
        widened->prepare (48000.0, 8);
        vectorizerRunBlock (*scalar, input.data(), expected.data(), 8);
        vectorizerRunBlock (*widened, input.data(), output.data(), 8);

        EXPECT_EQ (expected, output) << loop.body;
    }
}

TEST (YdspVectorizerTests, RejectsTheInductionVariableUsedAsAValue)
{
    EXPECT_FALSE (vectorizerWidens (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[8];
            process {
                for i in 0..8 { z[i] = z[i] * 0.5 + float (i); }
                out = z[0];
            }
        }
    )YDSP"));
}

TEST (YdspVectorizerTests, RejectsATranscendentalOnAWidenedValueWithoutVectorMath)
{
    // The IR-level helper builds with vector math unset, which is what a wasm
    // or SLEEF-less target reports: the transcendental stays outside the
    // packed set and the loop is refused. The compiler path on native admits
    // it - see WidensATranscendentalLoopWithVectorMath below.
    EXPECT_FALSE (vectorizerWidens (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[8];
            process {
                for i in 0..8 { z[i] = sin (z[i]) * 0.5 + in; }
                out = z[0];
            }
        }
    )YDSP"));
}

#if ! YUP_WASM
TEST (YdspVectorizerTests, WidensATranscendentalLoopWithVectorMath)
{
    // The full compiler path reports vector math on native (sleef_library is
    // linked), so the same shape now widens and is lowered to 4-lane SLEEF
    // calls rather than being refused. The block-mode body keeps the loop
    // count at exactly the one explicit `for`, like the mixed-reasons source.
    YdspCompileOptions options;
    options.emitOptimizationReport = true;

    YdspCompiler compiler;
    auto graphOwner = vectorizerCompileGraph (vectorizerPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[8];
            process block {
                let sample = in[0];
                for i in 0..8 { z[i] = sin (z[i]) * 0.5 + sample; }
                out[0] = z[0];
            }
        }
    )YDSP"), compiler, options);

    ASSERT_TRUE (graphOwner != nullptr) << compiler.getDiagnostics().toString();
    auto& graph = *graphOwner;

    const auto& report = graph.getExecutionReport().getKernels()[0].loopVectorization;

    ASSERT_EQ (1u, report.loops.size());
    EXPECT_TRUE (report.loops[0].widened());
    EXPECT_EQ (1, report.countWidened());
}
#endif

TEST (YdspVectorizerTests, WidensAFloatSelectOnWidenedValues)
{
    EXPECT_TRUE (vectorizerWidens (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[8];
            state float w[8];
            process {
                for i in 0..8 { z[i] = select (z[i] > w[i], z[i], w[i]); }
                out = z[0];
            }
        }
    )YDSP"));
}

TEST (YdspVectorizerTests, WidenedSelectUsesAVectorPredicateAndSelect)
{
    YdspDiagnostics diagnostics;
    auto ir = vectorizerBuildIr (vectorizerPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[8];
            process {
                for i in 0..8 { z[i] = select (z[i] > 0.0, z[i], in); }
                out = z[0];
            }
        }
    )YDSP"), diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    ASSERT_FALSE (ir->kernels.empty());

    const auto& fn = *ir->kernels[0];
    EXPECT_TRUE (fn.vectorized);

    bool foundVectorPredicate = false;
    bool foundVectorSelect = false;

    for (const auto& block : fn.blocks)
        for (const auto& inst : block.insts)
        {
            if (inst.op == YdspIrOp::gtF && fn.laneCountOf (inst.result) == fn.vectorWidth)
                foundVectorPredicate = true;

            if (inst.op == YdspIrOp::selectB && fn.laneCountOf (inst.result) == fn.vectorWidth)
                foundVectorSelect = true;
        }

    EXPECT_TRUE (foundVectorPredicate);
    EXPECT_TRUE (foundVectorSelect);
}

TEST (YdspVectorizerTests, RejectsAScalarStateWriteInsideTheLoop)
{
    EXPECT_FALSE (vectorizerWidens (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[8];
            state float env;
            process {
                for i in 0..8 {
                    z[i] = z[i] * 0.5 + in;
                    env = env * 0.5 + z[i];
                }
                out = env;
            }
        }
    )YDSP"));
}

TEST (YdspVectorizerTests, WidensASampleLoopOverStreams)
{
    // The canonical per-sample gain shape: stream accesses at the induction
    // variable of the blockSize-bound sample loop.
    YdspDiagnostics diagnostics;
    auto ir = vectorizerBuildIr (vectorizerPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process { out = in * 0.5 + 0.25; }
        }
    )YDSP"), diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    ASSERT_FALSE (ir->kernels.empty());

    const auto& fn = *ir->kernels[0];

    EXPECT_TRUE (fn.vectorized);
    EXPECT_EQ (YdspVectorizer::vectorWidth, fn.vectorWidth);

    // One widened stream load and one widened stream store in the loop body.
    bool foundWidenedLoad = false;
    bool foundWidenedStore = false;

    for (const auto& block : fn.blocks)
        for (const auto& inst : block.insts)
        {
            if (inst.op == YdspIrOp::loadInput && fn.laneCountOf (inst.result) == fn.vectorWidth)
                foundWidenedLoad = true;

            if (inst.op == YdspIrOp::storeOutput && fn.laneCountOf (inst.b) == fn.vectorWidth)
                foundWidenedStore = true;
        }

    EXPECT_TRUE (foundWidenedLoad);
    EXPECT_TRUE (foundWidenedStore);

    // The runtime remainder is a second blockSize-bound loop appended after
    // the widened sample loop.
    ASSERT_EQ (2u, fn.loops.size());
    EXPECT_EQ (YdspLoopBoundKind::blockSize, fn.loops[1].bound.kind);
}

TEST (YdspVectorizerTests, WidensABlockSizeBoundStreamLoop)
{
    EXPECT_TRUE (vectorizerWidens (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process block {
                for i in 0..blockSize { out[i] = in[i] * 0.5 + 0.25; }
            }
        }
    )YDSP"));
}

TEST (YdspVectorizerTests, WidensABlockSizeMinusOneBoundStreamLoop)
{
    // The builder records `0..blockSize - 1` as a blockSizeMinusConst bound.
    // It is a runtime bound like plain blockSize, so it needs a stream access
    // for the remainder loop, and the whole-vector trip count is computed from
    // the runtime `blockSize - 1` value by the same epilogue machinery.
    EXPECT_TRUE (vectorizerWidens (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process block {
                for i in 0..blockSize - 1 { out[i] = in[i] * 0.5 + 0.25; }
            }
        }
    )YDSP"));
}

TEST (YdspVectorizerTests, KeepsConstantBoundStreamLoopScalarWithoutABlockLengthProof)
{
    // A valid process call may supply fewer than ten samples.
    EXPECT_FALSE (vectorizerWidens (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process block {
                for i in 0..10 { out[i] = in[i] * 0.5 + 0.25; }
            }
        }
    )YDSP"));
}

TEST (YdspVectorizerTests, WidensPositiveStartsWithRuntimeBounds)
{
    for (const int start : { 1, 3, 4, 7, 16 })
        EXPECT_TRUE (vectorizerWidens (String (R"YDSP(
            processor P {
                input stream in;
                output stream out;
                process block {
                    for i in )YDSP") + String (start) + R"YDSP(..blockSize - 1 { out[i] = in[i] * 0.5; }
                }
            }
        )YDSP"));
}

TEST (YdspVectorizerTests, WidensIfConvertedStreamLoops)
{
    EXPECT_TRUE (vectorizerWidens (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process block {
                for i in 0..blockSize {
                    float v;
                    if (in[i] > 0.0) v = in[i] * 0.5; else v = in[i] * 0.25;
                    out[i] = v;
                }
            }
        }
    )YDSP"));
}

TEST (YdspVectorizerTests, RejectsFixedIndexReadsFromWrittenArrays)
{
    EXPECT_FALSE (vectorizerWidens (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[8];
            process {
                for i in 0..8 { z[i] = z[0] + in; }
                out = z[7];
            }
        }
    )YDSP"));

    EXPECT_FALSE (vectorizerWidens (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process block {
                for i in 0..blockSize { out[i] = out[0] + in[i]; }
            }
        }
    )YDSP"));
}

TEST (YdspVectorizerTests, WidensALoopContainingRoundingIntrinsics)
{
    // floor/ceil/rint lower to one native packed instruction on both SIMD
    // targets (frintm/frintp/frintn, roundps), so a quantizer loop may widen.
    EXPECT_TRUE (vectorizerWidens (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process block {
                for i in 0..blockSize {
                    out[i] = floor (in[i] * 4.0) * 0.25 + ceil (in[i]) * 0.5 + rint (in[i]) * 0.125;
                }
            }
        }
    )YDSP"));
}

TEST (YdspVectorizerTests, KeepsStreamLoopScalarWhenItMayExceedTheStateArray)
{
    // blockSize may exceed the eight-element state allocation.
    EXPECT_FALSE (vectorizerWidens (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[8];
            process block {
                for i in 0..blockSize { out[i] = z[i] + in[i]; }
            }
        }
    )YDSP"));
}

TEST (YdspVectorizerTests, WidensAStreamLoopWithAReduction)
{
    YdspDiagnostics diagnostics;
    auto ir = vectorizerBuildIr (vectorizerPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process block {
                float s = 0.0;
                for i in 0..blockSize { s = s + in[i]; }
                out[0] = s;
            }
        }
    )YDSP"), diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    ASSERT_FALSE (ir->kernels.empty());

    const auto& fn = *ir->kernels[0];

    EXPECT_TRUE (fn.vectorized);

    EXPECT_EQ (0, vectorizerCountInst (fn, YdspIrOp::vreduceAddF));
    EXPECT_EQ (fn.vectorWidth, vectorizerCountInst (fn, YdspIrOp::vextractF));
}

TEST (YdspVectorizerTests, StrictReductionKeepsItsSeedAndLaneOrderBeforeTheTail)
{
    YdspCompileOptions options;
    options.fastMath = false;
    YdspCompiler compiler;
    auto graph = vectorizerCompileGraph (vectorizerPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process block {
                float sum = 1.0;
                for i in 0..blockSize { sum = sum + in[i]; }
                out[0] = sum;
            }
        }
    )YDSP"), compiler, options);
    ASSERT_NE (nullptr, graph) << compiler.getDiagnostics().toString();
    ASSERT_TRUE (graph->prepare (48000.0, 17).wasOk());
    std::vector<float> input (17), output (17);
    input[0] = 0x1p26f;
    input[1] = -0x1p26f;
    input[16] = 2.0f;
    vectorizerRunBlock (*graph, input.data(), output.data(), 17);
    EXPECT_EQ (2.0f, output[0]);
}

TEST (YdspVectorizerTests, SubtractiveDotProductKeepsTheSeedAndScalarTail)
{
    const auto source = vectorizerPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process block {
                float sum = 3.0;
                for i in 0..blockSize { sum = sum - in[i] * in[i]; }
                out[0] = sum;
            }
        }
    )YDSP");
    YdspDiagnostics diagnostics;
    auto ir = vectorizerBuildIr (source, diagnostics);
    ASSERT_NE (nullptr, ir) << diagnostics.toString();
    const auto& fn = *ir->kernels.front();
    EXPECT_TRUE (fn.vectorized);
    EXPECT_EQ (fn.vectorWidth, vectorizerCountInst (fn, YdspIrOp::vextractF));

    std::vector<float> input (17, 0.5f), output (17);
    input.back() = 2.0f;
    for (const bool fastMath : { false, true })
    {
        YdspCompiler compiler;
        YdspCompileOptions options;
        options.fastMath = fastMath;
        auto graph = vectorizerCompileGraph (source, compiler, options);
        ASSERT_NE (nullptr, graph) << compiler.getDiagnostics().toString();
        ASSERT_TRUE (graph->prepare (48000.0, 17).wasOk());
        for (int frames : { 1, 4, 8, 17 })
        {
            vectorizerRunBlock (*graph, input.data(), output.data(), frames);
            EXPECT_EQ (frames == 17 ? -5.0f : 3.0f - 0.25f * frames, output.front());
        }
    }
}

TEST (YdspVectorizerTests, RejectsReversedSubtractionAsAReduction)
{
    EXPECT_FALSE (vectorizerWidens (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process block {
                float sum = 3.0;
                for i in 0..blockSize { sum = in[i] * in[i] - sum; }
                out[0] = sum;
            }
        }
    )YDSP"));
}

TEST (YdspVectorizerTests, RejectsAStreamStoreAtANonInductionIndex)
{
    EXPECT_FALSE (vectorizerWidens (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[8];
            process block {
                for i in 0..8 { out[0] = z[i] + in[i]; }
            }
        }
    )YDSP"));
}

TEST (YdspVectorizerTests, WidensEveryStreamLoopInAKernel)
{
    // Two blockSize-bound stream loops: widening the first appends its scalar
    // tail loop, which must not shift the second loop's index or be widened
    // itself.
    YdspDiagnostics diagnostics;
    auto ir = vectorizerBuildIr (vectorizerPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process block {
                for i in 0..blockSize { out[i] = in[i] * 0.5; }
                for j in 0..blockSize { out[j] = out[j] + 1.0; }
            }
        }
    )YDSP"), diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    ASSERT_FALSE (ir->kernels.empty());

    const auto& fn = *ir->kernels[0];

    EXPECT_TRUE (fn.vectorized);

    // Two widened stream loads (one per loop) and two widened stream stores.
    int widenedLoads = 0;
    int widenedStores = 0;

    for (const auto& block : fn.blocks)
        for (const auto& inst : block.insts)
        {
            if ((inst.op == YdspIrOp::loadInput || inst.op == YdspIrOp::loadOutput)
                && fn.laneCountOf (inst.result) == fn.vectorWidth)
                ++widenedLoads;

            if (inst.op == YdspIrOp::storeOutput && fn.laneCountOf (inst.b) == fn.vectorWidth)
                ++widenedStores;
        }

    EXPECT_EQ (2, widenedLoads);
    EXPECT_EQ (2, widenedStores);

    // Each widened loop appended exactly one scalar tail.
    EXPECT_EQ (4u, fn.loops.size());
}

TEST (YdspVectorizerTests, WidensTheRemainingLoopsAfterADeadOneIsRemoved)
{
    // The first loop never runs and is removed: the ids of the two others have
    // to follow, since widening looks a loop up by its id.
    YdspDiagnostics diagnostics;
    auto ir = vectorizerBuildIr (vectorizerPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[8];
            process block {
                if (false) { for k in 0..8 { z[k] = 0.0; } }
                for i in 0..blockSize { out[i] = in[i] * 0.5; }
                for j in 0..blockSize { out[j] = out[j] + 1.0; }
            }
        }
    )YDSP"), diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    ASSERT_FALSE (ir->kernels.empty());

    // Each widened loop appended exactly one scalar tail.
    EXPECT_EQ (4u, ir->kernels[0]->loops.size());
}

TEST (YdspVectorizerTests, RejectsControlFlowInsideTheLoop)
{
    EXPECT_FALSE (vectorizerWidens (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[8];
            process {
                for i in 0..8 {
                    if (in > 0.5) { z[i] = z[i] * 0.5; } else { z[i] = z[i] * 0.25; }
                }
                out = z[0];
            }
        }
    )YDSP"));
}

TEST (YdspVectorizerTests, RejectsANestedLoop)
{
    EXPECT_FALSE (vectorizerWidens (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[8];
            process {
                for i in 0..8 {
                    for j in 0..4 { z[i] = z[i] * 0.5 + in; }
                }
                out = z[0];
            }
        }
    )YDSP"));
}

TEST (YdspVectorizerTests, RejectsALoopWithNoArrayAccessToWiden)
{
    EXPECT_FALSE (vectorizerWidens (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process {
                float sum = 0.0;
                for i in 0..8 { sum = sum + in; }
                out = sum;
            }
        }
    )YDSP"));
}

TEST (YdspVectorizerTests, WidensALoopUsingIntegerMin)
{
    EXPECT_TRUE (vectorizerWidens (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state int buf[16];
            process {
                for i in 0..16 { buf[i] = min (buf[i], 10); }
                out = in + float32 (buf[0]);
            }
        }
    )YDSP"));
}

TEST (YdspVectorizerTests, RejectsAnInt64Loop)
{
    EXPECT_FALSE (vectorizerWidens (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state int64 buf[16];
            process {
                for i in 0..16 { buf[i] = buf[i] + 1; }
                out = in + float32 (buf[0]);
            }
        }
    )YDSP"));
}

TEST (YdspVectorizerTests, RejectsAnEmitInsideTheLoop)
{
    YdspDiagnostics diagnostics;

    auto ir = vectorizerBuildIr (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            output event noteOn;
            state float z[8];
            process {
                for i in 0..8 {
                    z[i] = z[i] * 0.5 + in;
                    emit noteOn (pitch: 60, velocity: 0.8) -> noteOn;
                }
                out = z[0];
            }
        }
        graph G { input stream x; output stream y; output event noteOn; node p = P; connection { x -> p.in; p.out -> y; p.noteOn -> noteOn; } }
    )YDSP",
                                  diagnostics);

    EXPECT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    ASSERT_FALSE (ir->kernels.empty());
    EXPECT_FALSE (ir->kernels[0]->vectorized);
}

//==============================================================================

TEST (YdspVectorizerTests, WidenedBankProducesTheExpectedOutput)
{
    YdspCompiler compiler;
    auto graphOwner = vectorizerCompileGraph (vectorizerPatch (vectorizerBankSource), compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 8);

    const std::vector<float> input (8, 1.0f);
    std::vector<float> output (8, 0.0f);

    vectorizerRunBlock (graph, input.data(), output.data(), 8);

    float expected = 0.0f;

    for (int sample = 0; sample < 8; ++sample)
    {
        expected = expected * 0.5f + 1.0f;
        EXPECT_FLOAT_EQ (8.0f * expected, output[static_cast<size_t> (sample)]) << "sample " << sample;
    }

    if (::testing::Test::HasFailure())
        std::cout << "\n[AsmJit] " << graph.getDiagnostics().toString() << std::endl;
}

TEST (YdspVectorizerTests, SplitAccumulatorBankProducesTheExpectedOutput)
{
    for (const int modes : { 16, 32 })
    {
        YdspCompiler compiler;

        auto graphOwner = vectorizerCompileGraph (vectorizerPatch (String ("let modes = ") + String (modes) + R"YDSP(;

            processor P {
                input stream in;
                output stream out;

                state float z[modes];

                process {
                    float sum = 0.0;

                    for i in 0..modes {
                        z[i] = z[i] * 0.5 + in;
                        sum = sum + z[i];
                    }

                    out = sum;
                }
            }
        )YDSP"),
                                             compiler);

        ASSERT_TRUE (graphOwner != nullptr) << compiler.getDiagnostics().toString();
        auto& graph = *graphOwner;
        graph.prepare (44100.0, 8);

        const std::vector<float> input (8, 1.0f);
        std::vector<float> output (8, 0.0f);

        vectorizerRunBlock (graph, input.data(), output.data(), 8);

        float expected = 0.0f;

        for (int sample = 0; sample < 8; ++sample)
        {
            expected = expected * 0.5f + 1.0f;

            EXPECT_FLOAT_EQ (static_cast<float> (modes) * expected, output[static_cast<size_t> (sample)])
                << modes << " modes, sample " << sample;
        }

        if (::testing::Test::HasFailure())
            std::cout << "\n[AsmJit] " << graph.getDiagnostics().toString() << std::endl;
    }
}

TEST (YdspVectorizerTests, WidenedElementWiseLoopIsBitExact)
{
    YdspCompiler compiler;
    auto graphOwner = vectorizerCompileGraph (vectorizerPatch (vectorizerElementWiseSource), compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 8);

    const std::vector<float> input (8, 1.0f);
    std::vector<float> output (8, 0.0f);

    vectorizerRunBlock (graph, input.data(), output.data(), 8);

    float tap = 0.0f;

    for (int sample = 0; sample < 8; ++sample)
    {
        tap = tap * 0.5f + 0.25f;
        EXPECT_FLOAT_EQ (2.0f * tap, output[static_cast<size_t> (sample)]) << "sample " << sample;
    }

    if (::testing::Test::HasFailure())
        std::cout << "\n[AsmJit] " << graph.getDiagnostics().toString() << std::endl;
}

TEST (YdspVectorizerTests, ReportsTheLaneCountPerKernel)
{
    YdspCompiler compiler;
    auto graphOwner = vectorizerCompileGraph (vectorizerPatch (vectorizerBankSource), compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 8);

    const auto& kernels = graph.getExecutionReport().getKernels();
    ASSERT_FALSE (kernels.empty());

    bool foundVectorized = false;

    for (const auto& kernel : kernels)
    {
        if (! kernel.vectorized)
            continue;

        foundVectorized = true;
        EXPECT_TRUE (kernel.vectorWidth == 4 || kernel.vectorWidth == 8);

        EXPECT_EQ (8, kernel.boundedIterationCount);
    }

#if ! YUP_WASM || defined (__wasm_simd128__)
    EXPECT_TRUE (foundVectorized);
#else
    EXPECT_FALSE (foundVectorized); // a scalar wasm build (no -msimd128) stays scalar
#endif
}

#if ! YUP_WASM

TEST (YdspVectorizerTests, EmitsPackedInstructions)
{
    YdspCompiler compiler;
    auto graphOwner = vectorizerCompileGraph (vectorizerPatch (vectorizerBankSource), compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;

    const auto listing = graph.getDiagnostics().toString();
    ASSERT_FALSE (listing.isEmpty());

#if ASMJIT_ARCH_ARM
    EXPECT_TRUE (listing.contains ("v0.4s") || listing.contains (".4s"))
        << "expected an ASIMD vector form in the listing";
    EXPECT_TRUE (listing.contains ("faddp"));
#elif ASMJIT_ARCH_X86
    EXPECT_TRUE (listing.contains ("mulps") || listing.contains ("addps"));
    EXPECT_TRUE (listing.contains ("shufps"));
#endif

    if (::testing::Test::HasFailure())
        std::cout << "\n[AsmJit] " << listing << std::endl;
}

#endif

//==============================================================================

TEST (YdspVectorizerTests, PeeledBankProducesTheExpectedOutput)
{
    for (const int modes : { 6, 10, 14 })
    {
        YdspCompiler compiler;

        auto graphOwner = vectorizerCompileGraph (vectorizerPatch (String ("let modes = ") + String (modes) + R"YDSP(;

            processor P {
                input stream in;
                output stream out;

                state float z[modes];

                process {
                    float sum = 0.0;

                    for i in 0..modes {
                        z[i] = z[i] * 0.5 + in;
                        sum = sum + z[i];
                    }

                    out = sum;
                }
            }
        )YDSP"),
                                             compiler);

        ASSERT_TRUE (graphOwner != nullptr) << compiler.getDiagnostics().toString();
        auto& graph = *graphOwner;
        graph.prepare (44100.0, 8);

        const std::vector<float> input (8, 1.0f);
        std::vector<float> output (8, 0.0f);

        vectorizerRunBlock (graph, input.data(), output.data(), 8);

        float expected = 0.0f;

        for (int sample = 0; sample < 8; ++sample)
        {
            expected = expected * 0.5f + 1.0f;

            EXPECT_FLOAT_EQ (static_cast<float> (modes) * expected, output[static_cast<size_t> (sample)])
                << modes << " modes, sample " << sample;
        }

        if (::testing::Test::HasFailure())
            std::cout << "\n[AsmJit] " << graph.getDiagnostics().toString() << std::endl;
    }
}

TEST (YdspVectorizerTests, PeeledNonZeroStartLoopProducesTheExpectedOutput)
{
    YdspCompiler compiler;

    auto graphOwner = vectorizerCompileGraph (vectorizerPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;

            state float z[12];

            process {
                for i in 2..12 { z[i] = z[i] * 0.5 + in; }
                out = z[2] + z[11];
            }
        }
    )YDSP"),
                                         compiler);

    ASSERT_TRUE (graphOwner != nullptr) << compiler.getDiagnostics().toString();
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 8);

    const std::vector<float> input (8, 1.0f);
    std::vector<float> output (8, 0.0f);

    vectorizerRunBlock (graph, input.data(), output.data(), 8);

    // The state starts zeroed: z[2] and z[11] decay identically per sample.
    float z = 0.0f;

    for (int sample = 0; sample < 8; ++sample)
    {
        z = z * 0.5f + 1.0f;

        EXPECT_FLOAT_EQ (2.0f * z, output[static_cast<size_t> (sample)]) << "sample " << sample;
    }

    if (::testing::Test::HasFailure())
        std::cout << "\n[AsmJit] " << graph.getDiagnostics().toString() << std::endl;
}

TEST (YdspVectorizerTests, BlockSizeMinusOneStreamLoopProducesTheExpectedOutput)
{
    // The widened loop plus its scalar remainder must cover exactly the
    // `blockSize - 1` samples - the last sample of the block is never touched,
    // at block sizes that are and are not whole multiples of the vector width.
    for (const int blockSize : { 10, 63 })
    {
        YdspCompiler compiler;

        auto graphOwner = vectorizerCompileGraph (vectorizerPatch (R"YDSP(
            processor P {
                input stream in;
                output stream out;
                process block {
                    for i in 0..blockSize - 1 { out[i] = in[i] * 0.5 + in[i] * in[i]; }
                }
            }
        )YDSP"),
                                             compiler);

        ASSERT_TRUE (graphOwner != nullptr) << compiler.getDiagnostics().toString();
        auto& graph = *graphOwner;
        graph.prepare (44100.0, blockSize);

        std::vector<float> input (static_cast<size_t> (blockSize));
        std::vector<float> output (static_cast<size_t> (blockSize), 0.0f);

        for (int s = 0; s < blockSize; ++s)
            input[static_cast<size_t> (s)] = 0.25f * static_cast<float> (s);

        vectorizerRunBlock (graph, input.data(), output.data(), blockSize);

        for (int s = 0; s < blockSize - 1; ++s)
        {
            const auto in = input[static_cast<size_t> (s)];

            EXPECT_FLOAT_EQ (in * 0.5f + in * in, output[static_cast<size_t> (s)])
                << blockSize << " samples, sample " << s;
        }

        if (::testing::Test::HasFailure())
            std::cout << "\n[AsmJit] " << graph.getDiagnostics().toString() << std::endl;
    }
}

TEST (YdspVectorizerTests, PositiveStartStreamLoopsPreservePrefixesAndTails)
{
    for (const int start : { 1, 3, 4, 7, 16 })
    {
        YdspCompiler compiler;
        auto graphOwner = vectorizerCompileGraph (vectorizerPatch (String (R"YDSP(
            processor P {
                input stream in;
                output stream out;
                process block {
                    for j in 0..blockSize { out[j] = -2.0; }
                    for i in )YDSP") + String (start) + R"YDSP(..blockSize - 1 { out[i] = in[i] * 0.5; }
                }
            }
        )YDSP"), compiler);
        ASSERT_TRUE (graphOwner != nullptr) << compiler.getDiagnostics().toString();
        auto& graph = *graphOwner;
        graph.prepare (44100.0, 65);

        for (int size = 1; size <= 65; ++size)
        {
            std::vector<float> input (static_cast<size_t> (size), 3.0f);
            std::vector<float> output (static_cast<size_t> (size), 99.0f);
            vectorizerRunBlock (graph, input.data(), output.data(), size);
            for (int i = 0; i < size; ++i)
                EXPECT_FLOAT_EQ (i >= start && i < size - 1 ? 1.5f : -2.0f, output[static_cast<size_t> (i)])
                    << "start " << start << ", size " << size << ", sample " << i;
        }
    }
}

TEST (YdspVectorizerTests, IfConvertedStreamLoopsMatchScalarAcrossBlockSizes)
{
    YdspCompiler compiler;
    auto graphOwner = vectorizerCompileGraph (vectorizerPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process block {
                for i in 0..blockSize {
                    float v;
                    if (in[i] > 0.0) v = in[i] * 0.5; else v = in[i] * 0.25;
                    out[i] = v;
                }
                for j in 0..blockSize { out[j] = out[j] + 1.0; }
            }
        }
    )YDSP"), compiler);
    ASSERT_TRUE (graphOwner != nullptr) << compiler.getDiagnostics().toString();
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 65);
    for (int size = 1; size <= 65; ++size)
    {
        std::vector<float> input (static_cast<size_t> (size));
        std::vector<float> output (static_cast<size_t> (size));
        for (int i = 0; i < size; ++i)
            input[static_cast<size_t> (i)] = static_cast<float> (i % 7 - 3);
        vectorizerRunBlock (graph, input.data(), output.data(), size);
        for (int i = 0; i < size; ++i)
        {
            const float x = input[static_cast<size_t> (i)];
            EXPECT_FLOAT_EQ (x * (x > 0.0f ? 0.5f : 0.25f) + 1.0f, output[static_cast<size_t> (i)])
                << "size " << size << ", sample " << i;
        }
    }
}

TEST (YdspVectorizerTests, TernaryShaperIsWidenedAndPicksTheRightArm)
{
    // Fast math keeps a loop with a multiply-add scalar where only scalars can be fused.
    YdspCompileOptions options;
    options.fastMath = false;

    YdspCompiler compiler;
    auto graph = vectorizerCompileGraph (vectorizerPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process { out = abs (in) > 1.0 ? in * 0.25 + 0.5 : in * (1.5 - 0.5 * in * in); }
        }
    )YDSP"), compiler, options);
    ASSERT_TRUE (graph != nullptr);

#if ! YUP_WASM || defined (__wasm_simd128__)
    EXPECT_TRUE (graph->getExecutionReport().getKernels()[0].vectorized);
#endif

    constexpr float inf = std::numeric_limits<float>::infinity();
    const std::vector<float> input { -2.0f, 1.0f, -0.5f, inf, std::numeric_limits<float>::quiet_NaN(), 0.5f, 3.0f, -1.0f, -inf, 0.25f, 1.5f };
    std::vector<float> output (input.size());

    graph->prepare (48000.0, static_cast<int> (input.size()));
    vectorizerRunBlock (*graph, input.data(), output.data(), static_cast<int> (input.size()));

    for (size_t i = 0; i < input.size(); ++i)
    {
        const float x = input[i];

        if (std::isnan (x))
            EXPECT_TRUE (std::isnan (output[i]));
        else
            EXPECT_FLOAT_EQ (std::abs (x) > 1.0f ? x * 0.25f + 0.5f : x * (1.5f - 0.5f * x * x), output[i]) << x;
    }
}

TEST (YdspVectorizerTests, TernaryThatFeedsAStateKeepsItsBranch)
{
    // Waiting for both arms on every sample costs more than a predicted branch.
    YdspDiagnostics diagnostics;
    auto ir = vectorizerBuildIr (vectorizerPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float phase;
            process {
                let next = phase + 0.01;
                phase = next >= 1.0 ? next - 1.0 : next;
                out = phase * in;
            }
        }
    )YDSP"), diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    EXPECT_EQ (0, vectorizerCountInst (*ir->kernels[0], YdspIrOp::selectB));
}

TEST (YdspVectorizerTests, FixedIndexArrayReadsObserveEarlierIterations)
{
    YdspCompiler compiler;
    auto graphOwner = vectorizerCompileGraph (vectorizerPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[8];
            process {
                for i in 0..8 { z[i] = z[0] + in; }
                out = z[7];
            }
        }
    )YDSP"), compiler);
    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 8);
    std::vector<float> input (8, 1.0f), output (8);
    for (int block = 0; block < 2; ++block)
    {
        vectorizerRunBlock (graph, input.data(), output.data(), 8);
        for (int i = 0; i < 8; ++i)
            EXPECT_FLOAT_EQ (static_cast<float> (block * 8 + i + 2), output[static_cast<size_t> (i)]);
    }
}

TEST (YdspVectorizerTests, LoopsWithDifferentStartsKeepTheirOwnRange)
{
    YdspCompiler compiler;
    auto graphOwner = vectorizerCompileGraph (vectorizerPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[8];
            state float w[8];
            process block {
                let sample = in[0];
                for i in 2..8 { z[i] = z[i] * 0.5 + sample; }
                for j in 0..8 { w[j] = w[j] * 0.5 + 0.02; }
                out[0] = z[2] + w[0];
            }
        }
    )YDSP"), compiler);
    ASSERT_TRUE (graphOwner != nullptr) << compiler.getDiagnostics().toString();
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 8);
    const float input = 0.25f;
    float output = 0.0f;
    vectorizerRunBlock (graph, &input, &output, 1);
    EXPECT_FLOAT_EQ (0.25f + 0.02f, output);
}

TEST (YdspVectorizerTests, LoopReadsTheFinalValuesOfThePreviousLoop)
{
    YdspCompiler compiler;
    auto graphOwner = vectorizerCompileGraph (vectorizerPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float a[8];
            state float b[8];
            state float c[8];
            process block {
                let sample = in[0];
                float last = 0.0;
                float other = 0.0;
                for i in 0..8 { last = a[i]; other = c[i]; }
                for j in 0..8 { b[j] = last + other; }
                a[7] = sample;
                c[7] = sample * 0.5;
                out[0] = b[0];
            }
        }
    )YDSP"), compiler);
    ASSERT_TRUE (graphOwner != nullptr) << compiler.getDiagnostics().toString();
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 8);
    const float input = 1.0f;

    // The second block reads what the first one left in the last elements.
    for (const float expected : { 0.0f, 1.5f })
    {
        float output = -1.0f;
        vectorizerRunBlock (graph, &input, &output, 1);
        EXPECT_FLOAT_EQ (expected, output);
    }
}

TEST (YdspVectorizerTests, ParameterReadBeforeAStoreKeepsItsValueAfterCalls)
{
    // Without fast math tanh() stays a call, which is what makes the optimizer
    // consider reading the parameter again after it.
    YdspCompileOptions options;
    options.fastMath = false;

    YdspCompiler compiler;
    auto graphOwner = vectorizerCompileGraph (vectorizerPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float gain = 0.5;
            process block {
                let before = gain;
                gain = in[0];
                float y = 0.0;
                for i in 0..blockSize { y = tanh (in[i] + y) * before; out[i] = y; }
            }
        }
    )YDSP"), compiler, options);
    ASSERT_TRUE (graphOwner != nullptr) << compiler.getDiagnostics().toString();
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 4);
    const std::vector<float> input { 0.9f, -0.3f, 0.6f, 0.2f };
    std::vector<float> output (4);
    vectorizerRunBlock (graph, input.data(), output.data(), 4);

    float y = 0.0f;
    for (size_t i = 0; i < input.size(); ++i)
    {
        y = std::tanh (input[i] + y) * 0.5f;
        EXPECT_NEAR (y, output[i], 1.0e-5f) << "sample " << i;
    }
}

TEST (YdspVectorizerTests, WidenedRoundingLoopProducesTheExpectedOutput)
{
    // Rounding widens element-wise and each op rounds once, so the widened
    // kernel must be bit-identical to the scalar formula - including negative
    // inputs and the rint ties-to-even cases (-2.5 -> -2, -0.5 -> -0, 1.5 -> 2).
    for (const int blockSize : { 10, 63 })
    {
        YdspCompiler compiler;

        auto graphOwner = vectorizerCompileGraph (vectorizerPatch (R"YDSP(
            processor P {
                input stream in;
                output stream out;
                process block {
                    for i in 0..blockSize {
                        out[i] = floor (in[i] * 4.0) * 0.25 + ceil (in[i]) * 0.5 + rint (in[i]) * 0.125;
                    }
                }
            }
        )YDSP"),
                                             compiler);

        ASSERT_TRUE (graphOwner != nullptr) << compiler.getDiagnostics().toString();
        auto& graph = *graphOwner;
        graph.prepare (44100.0, blockSize);

        std::vector<float> input (static_cast<size_t> (blockSize));
        std::vector<float> output (static_cast<size_t> (blockSize), 0.0f);

        for (int s = 0; s < blockSize; ++s)
        {
            const auto base = static_cast<float> ((s % 7) - 3);
            input[static_cast<size_t> (s)] = base + ((s % 2) == 0 ? 0.0f : 0.5f);
        }

        vectorizerRunBlock (graph, input.data(), output.data(), blockSize);

        for (int s = 0; s < blockSize; ++s)
        {
            const auto in = input[static_cast<size_t> (s)];

            const auto expected = std::floor (in * 4.0f) * 0.25f
                                + std::ceil (in) * 0.5f
                                + std::rint (in) * 0.125f;

            EXPECT_FLOAT_EQ (expected, output[static_cast<size_t> (s)])
                << blockSize << " samples, sample " << s << " (in = " << in << ")";
        }

        if (::testing::Test::HasFailure())
            std::cout << "\n[AsmJit] " << graph.getDiagnostics().toString() << std::endl;
    }
}

TEST (YdspVectorizerTests, StreamLoopProducesTheExpectedOutput)
{
    for (const int blockSize : { 10, 63 })
    {
        YdspCompiler compiler;

        auto graphOwner = vectorizerCompileGraph (vectorizerPatch (R"YDSP(
            processor P {
                input stream in;
                output stream out;
                process block {
                    for i in 0..blockSize { out[i] = in[i] * 0.5 + in[i] * in[i]; }
                }
            }
        )YDSP"),
                                             compiler);

        ASSERT_TRUE (graphOwner != nullptr) << compiler.getDiagnostics().toString();
        auto& graph = *graphOwner;
        graph.prepare (44100.0, blockSize);

        std::vector<float> input (static_cast<size_t> (blockSize));
        std::vector<float> output (static_cast<size_t> (blockSize), 0.0f);

        for (int s = 0; s < blockSize; ++s)
            input[static_cast<size_t> (s)] = 0.25f * static_cast<float> (s);

        vectorizerRunBlock (graph, input.data(), output.data(), blockSize);

        for (int s = 0; s < blockSize; ++s)
        {
            const auto in = input[static_cast<size_t> (s)];

            EXPECT_FLOAT_EQ (in * 0.5f + in * in, output[static_cast<size_t> (s)])
                << blockSize << " samples, sample " << s;
        }

        if (::testing::Test::HasFailure())
            std::cout << "\n[AsmJit] " << graph.getDiagnostics().toString() << std::endl;
    }
}

TEST (YdspVectorizerTests, SampleModeGainProducesTheExpectedOutput)
{
    YdspCompiler compiler;

    auto graphOwner = vectorizerCompileGraph (vectorizerPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process { out = in * 0.5 + 0.25; }
        }
    )YDSP"),
                                         compiler);

    ASSERT_TRUE (graphOwner != nullptr) << compiler.getDiagnostics().toString();
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 10);

    const std::vector<float> input (10, 1.0f);
    std::vector<float> output (10, 0.0f);

    vectorizerRunBlock (graph, input.data(), output.data(), 10);

    for (int s = 0; s < 10; ++s)
        EXPECT_FLOAT_EQ (0.75f, output[static_cast<size_t> (s)]) << "sample " << s;

    if (::testing::Test::HasFailure())
        std::cout << "\n[AsmJit] " << graph.getDiagnostics().toString() << std::endl;
}

TEST (YdspVectorizerTests, StreamLoopReductionProducesTheExpectedOutput)
{
    for (const int blockSize : { 10, 63 })
    {
        YdspCompiler compiler;

        auto graphOwner = vectorizerCompileGraph (vectorizerPatch (R"YDSP(
            processor P {
                input stream in;
                output stream out;
                process block {
                    float s = 0.0;
                    for i in 0..blockSize { s = s + in[i]; }
                    out[0] = s;
                }
            }
        )YDSP"),
                                             compiler);

        ASSERT_TRUE (graphOwner != nullptr) << compiler.getDiagnostics().toString();
        auto& graph = *graphOwner;
        graph.prepare (44100.0, blockSize);

        // 0.25 is a power of two, so every reassociated partial sum is exact:
        // the folded vector result must equal the scalar-ordered sum bit for bit.
        std::vector<float> input (static_cast<size_t> (blockSize), 0.25f);
        std::vector<float> output (static_cast<size_t> (blockSize), 0.0f);

        vectorizerRunBlock (graph, input.data(), output.data(), blockSize);

        EXPECT_FLOAT_EQ (0.25f * static_cast<float> (blockSize), output[0])
            << blockSize << " samples";

        if (::testing::Test::HasFailure())
            std::cout << "\n[AsmJit] " << graph.getDiagnostics().toString() << std::endl;
    }
}

#if ! YUP_WASM

TEST (YdspVectorizerTests, EmitsPackedStreamInstructions)
{
    YdspCompiler compiler;
    auto graphOwner = vectorizerCompileGraph (vectorizerPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process block {
                for i in 0..blockSize { out[i] = in[i] * 0.5 + 0.25; }
            }
        }
    )YDSP"),
                                         compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;

    const auto listing = graph.getDiagnostics().toString();
    ASSERT_FALSE (listing.isEmpty());

#if ASMJIT_ARCH_ARM
    EXPECT_TRUE (listing.contains (".4s"))
        << "expected an ASIMD vector form for the stream loop in the listing";
#elif ASMJIT_ARCH_X86
    const auto& features = asmjit::CpuInfo::host().features().x86();

    EXPECT_TRUE (listing.contains ("movups"))
        << "expected packed stream loads/stores in the listing";
    EXPECT_EQ (features.has_avx2() && features.has_fma(), listing.contains ("vfmadd") || listing.contains ("vfmsub"))
        << "expected a packed fused multiply-add in the listing only when the host has one";
#endif

    if (::testing::Test::HasFailure())
        std::cout << "\n[AsmJit] " << listing << std::endl;
}

#if ASMJIT_ARCH_X86

TEST (YdspVectorizerTests, RecurrenceStateStaysInARegisterNextToWidenedCode)
{
    YdspCompiler compiler;
    auto graphOwner = vectorizerCompileGraph (vectorizerPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float env;
            process {
                let a = abs (in);
                env = select (a > env, a, env * 0.9995);
                let hi = select (in > 0.7, 0.7, in);
                let lo = select (hi < -0.7, -0.7, hi);
                out = lo * (1.0 - env * 0.5);
            }
        }
    )YDSP"),
                                         compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;

    // A stack slot that an innermost loop both reads and writes is state carried through
    // memory: the widened half of the kernel must not take every vector register from it.
    const auto listing = graph.getDiagnostics().toString();
    String loopLabel;
    StringArray read, written;

    for (const auto& line : StringArray::fromLines (listing))
    {
        const auto text = line.upToFirstOccurrenceOf (";", false, false).trim();

        if (text.startsWith ("L") && text.endsWith (":"))
        {
            loopLabel = text.dropLastCharacters (1);
            read.clear();
            written.clear();
            continue;
        }

        const auto operands = StringArray::fromTokens (text.fromFirstOccurrenceOf (" ", false, false), ",", {});

        for (int i = 0; i < operands.size(); ++i)
            if (operands[i].contains ("[rsp"))
                (i == 0 ? written : read).addIfNotAlreadyThere (operands[i].fromFirstOccurrenceOf ("[rsp", true, false));

        if ((text.startsWith ("j") || text.startsWith ("short j")) && loopLabel.isNotEmpty() && text.endsWith (" " + loopLabel))
            for (const auto& slot : written)
                EXPECT_FALSE (read.contains (slot)) << slot << " is carried through memory in the loop at " << loopLabel;

        // The loop counter indexes the buffers of a chunk: no pointer is stepped next to it
        if (text.startsWith ("lea "))
        {
            const auto pointer = operands[0].trim();
            EXPECT_FALSE (operands.size() == 2 && operands[1].trim().startsWith ("[" + pointer + "+")) << text;
        }
    }

    if (::testing::Test::HasFailure())
        std::cout << "\n[AsmJit] " << listing << std::endl;
}

#endif

#endif

//==============================================================================

TEST (YdspVectorizerTests, ReportsWhyEachLoopWasNotVectorized)
{
    YdspDiagnostics diagnostics;
    auto ir = vectorizerBuildIr (vectorizerPatch (vectorizerMixedReasonsSource), diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    ASSERT_FALSE (ir->kernels.empty());

    const auto& fn = *ir->kernels[0];
    const auto& results = fn.vectorizationResults;

    ASSERT_EQ (3u, results.size());

    EXPECT_TRUE (results[0].widened());
    EXPECT_EQ (0, results[0].loopId);
    EXPECT_EQ (YdspVectorizer::vectorWidth, results[0].laneCount);

    EXPECT_FALSE (results[1].widened());
    EXPECT_EQ (YdspVectorizationReason::unsupportedWidenedOp, results[1].reason);
    EXPECT_TRUE (results[1].describe().contains ("was not vectorized"));
    EXPECT_TRUE (results[1].describe().contains ("unsupported operation"));

    EXPECT_FALSE (results[2].widened());
    EXPECT_EQ (YdspVectorizationReason::shortTripCount, results[2].reason);

    // The report aggregates the rejection reasons, deduplicated.
    YdspVectorizationReport report;
    report.loops = results;

    EXPECT_EQ (1, report.countWidened());
    EXPECT_EQ (2, report.rejectionReasons().size());
}

TEST (YdspVectorizerTests, ReportsARuntimeStartAsTheReason)
{
    YdspDiagnostics diagnostics;
    auto ir = vectorizerBuildIr (vectorizerPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[8];
            state float offset;
            process block {
                let start = int32 (offset);
                let sample = in[0];
                for i in start..8 { z[0] = z[0] * 0.5 + sample; }
                out[0] = z[0];
            }
        }
    )YDSP"), diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    ASSERT_FALSE (ir->kernels.empty());

    const auto& results = ir->kernels[0]->vectorizationResults;

    ASSERT_EQ (1u, results.size());
    EXPECT_EQ (YdspVectorizationReason::nonConstantStart, results[0].reason);
}

TEST (YdspVectorizerTests, ExecutionReportCarriesPerLoopReasons)
{
#if ! YUP_WASM || defined (__wasm_simd128__)
    YdspCompileOptions options;
    options.emitOptimizationReport = true;

    YdspCompiler compiler;
    auto graphOwner = vectorizerCompileGraph (vectorizerPatch (vectorizerMixedReasonsSource), compiler, options);

    ASSERT_TRUE (graphOwner != nullptr) << compiler.getDiagnostics().toString();
    auto& graph = *graphOwner;

    const auto& kernels = graph.getExecutionReport().getKernels();
    ASSERT_FALSE (kernels.empty());

    const auto& report = kernels[0].loopVectorization;

    ASSERT_EQ (3u, report.loops.size());
    EXPECT_EQ (1, report.countWidened());
    EXPECT_TRUE (report.loops[0].widened());
    EXPECT_EQ (YdspVectorizationReason::unsupportedWidenedOp, report.loops[1].reason);
    EXPECT_EQ (YdspVectorizationReason::shortTripCount, report.loops[2].reason);

    EXPECT_TRUE (report.rejectionReasons().contains ("an unsupported operation consumes a widened value"));
    EXPECT_TRUE (report.rejectionReasons().contains ("the loop span is shorter than one vector"));
#endif
}

TEST (YdspVectorizerTests, MissedVectorizationAppearsAsInfoDiagnostics)
{
#if ! YUP_WASM || defined (__wasm_simd128__)
    YdspCompileOptions options;
    options.emitOptimizationReport = true;

    YdspCompiler compiler;
    auto graphOwner = vectorizerCompileGraph (vectorizerPatch (vectorizerMixedReasonsSource), compiler, options);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;

    // A successful compile moves the diagnostics into the graph.
    const auto text = graph.getDiagnostics().toString();

    EXPECT_TRUE (text.contains ("kernel 'P': loop 1 was not vectorized"))
        << "expected the select rejection as an info diagnostic";
    EXPECT_TRUE (text.contains ("kernel 'P': loop 2 was not vectorized"))
        << "expected the short-trip-count rejection as an info diagnostic";
    EXPECT_FALSE (text.contains ("loop 0 was not vectorized"))
        << "the widened loop must not be reported as a miss";
#endif
}

TEST (YdspVectorizerTests, MissedVectorizationIsSilentUnlessRequested)
{
    // Without emitOptimizationReport no info diagnostics are produced.
    YdspCompiler compiler;
    auto graphOwner = vectorizerCompileGraph (vectorizerPatch (vectorizerMixedReasonsSource), compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;

    EXPECT_FALSE (graph.getDiagnostics().toString().contains ("was not vectorized"));
}

//==============================================================================
// Widened comparison values.
//
// Each relational operator contributes a distinct power of two to the sum, so
// the per-sample result is a bitmask and a single wrong predicate names itself.
// The values are whole numbers, so the comparison below is exact.
//
// Worth having as a *value* test rather than a "did it assemble" one: the
// legacy SSE2 CMPPS is two-operand and only decodes a three-bit predicate, so
// the four-lane x86 path has to seed its destination and swap the operands of
// the greater-than forms, none of which an assembler would reject.

namespace
{

constexpr auto vectorizerCompareSource = R"YDSP(
    processor P {
        input stream in;
        output stream out;
        process block {
            for i in 0..blockSize {
                let x = in[i];
                out[i] = select (x >  0.0,  1.0, 0.0)
                       + select (x >= 0.0,  2.0, 0.0)
                       + select (x <  0.0,  4.0, 0.0)
                       + select (x <= 0.0,  8.0, 0.0)
                       + select (x == 0.0, 16.0, 0.0)
                       + select (x != 0.0, 32.0, 0.0);
            }
        }
    }
)YDSP";

/** The mask the six operators produce for `x`, computed the way the patch
    spells them. */
float vectorizerCompareExpected (float x)
{
    return (x > 0.0f ? 1.0f : 0.0f)
         + (x >= 0.0f ? 2.0f : 0.0f)
         + (x < 0.0f ? 4.0f : 0.0f)
         + (x <= 0.0f ? 8.0f : 0.0f)
         + (x == 0.0f ? 16.0f : 0.0f)
         + (x != 0.0f ? 32.0f : 0.0f);
}

void vectorizerCheckCompares (YdspAudioGraph& graph, const char* what)
{

    // Not a multiple of four, so the widened body and the scalar remainder both
    // run and both have to agree.
    constexpr int numSamples = 11;

    graph.prepare (44100.0, numSamples);

    const auto nan = std::numeric_limits<float>::quiet_NaN();
    const std::vector<float> input { 1.0f, -1.0f, 0.0f, nan, -2.5f, -0.0f, 0.25f, -0.25f, nan, -7.0f, 0.0f };
    std::vector<float> output (numSamples, 0.0f);

    vectorizerRunBlock (graph, input.data(), output.data(), numSamples);

    for (int i = 0; i < numSamples; ++i)
    {
        const auto x = input[static_cast<size_t> (i)];

        EXPECT_EQ (vectorizerCompareExpected (x), output[static_cast<size_t> (i)])
            << what << ": sample " << i << " (x = " << x << ")";
    }
}

} // namespace

TEST (YdspVectorizerTests, WidenedComparesProduceTheExpectedValues)
{
    YdspCompiler compiler;
    auto graphOwner = vectorizerCompileGraph (vectorizerPatch (vectorizerCompareSource), compiler);
    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;

    vectorizerCheckCompares (graph, "host target");

    if (::testing::Test::HasFailure())
        std::cout << "\n[AsmJit] " << graph.getDiagnostics().toString() << std::endl;
}

TEST (YdspVectorizerTests, WidenedComparesAgreeOnTheFourLaneBaselineTarget)
{
    // Requesting the SSE2 baseline is what reaches the legacy four-lane CMPPS
    // path on x86-64; on a host without SSE2 the request is declined and the
    // kernel compiles scalar, which still has to produce the same values.
    YdspCompileOptions options;
    options.targetPolicy = YdspTargetPolicy::baseline;
    options.baselineTarget = YdspNativeTarget::sse2;

    YdspCompiler compiler;
    auto graphOwner = vectorizerCompileGraph (vectorizerPatch (vectorizerCompareSource), compiler, options);
    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;

    vectorizerCheckCompares (graph, "sse2 baseline target");

    if (::testing::Test::HasFailure())
        std::cout << "\n[AsmJit] " << graph.getDiagnostics().toString() << std::endl;
}

TEST (YdspVectorizerTests, MatchAndIfRetainEquivalentOptimizedLoops)
{
    const struct { const char* selector; const char* ifBody; const char* matchBody; bool mustVectorize; } cases[] {
        { "v > 0.0", "if (choice) { y = v * 0.5; } else { y = v + dry; }",
          "match (choice) { true => { y = v * 0.5; }, _ => { y = v + dry; } }", true },
        { "v > 0.0", "if (!choice) { y = v + dry; } else { y = v * 0.5; }",
          "match (choice) { false => { y = v + dry; }, _ => { y = v * 0.5; } }", false },
        { "1 + 1", "if (choice == 1) { y = v - dry; } else if (choice == 2) { y = v * 0.5; } else { y = dry; }",
          "match (choice) { 1 => { y = v - dry; }, 2 => { y = v * 0.5; }, _ => { y = dry; } }", true },
        { "int (dry)", "if (choice == 1) { y = v - dry; } else if (choice == 2) { y = v * 0.5; } else { y = dry; }",
          "match (choice) { 1 => { y = v - dry; }, 2 => { y = v * 0.5; }, _ => { y = dry; } }", false },
    };
    for (const auto& item : cases)
    {
        SCOPED_TRACE (item.matchBody);
        const auto source = [&] (const char* body)
        {
            const String statement (body);
            const auto selection = statement.startsWith ("match")
                                     ? statement.replace ("match (choice)", String ("match (") + item.selector + ")")
                                     : String ("let choice = ") + item.selector + "; " + statement;
            return vectorizerPatch (String ("processor P { input stream in; output stream out; state float z[32]; process { let dry = in; for i in 0..32 { let v = z[i]; float y = 0.0; ")
                                    + selection + " z[i] = y; } out = z[0]; } }");
        };
        YdspDiagnostics ifDiagnostics, matchDiagnostics;
        auto ifIr = vectorizerBuildIr (source (item.ifBody), ifDiagnostics);
        auto matchIr = vectorizerBuildIr (source (item.matchBody), matchDiagnostics);
        ASSERT_FALSE (ifDiagnostics.hasErrors()) << ifDiagnostics.toString();
        ASSERT_FALSE (matchDiagnostics.hasErrors()) << matchDiagnostics.toString();
        ASSERT_NE (nullptr, ifIr);
        ASSERT_NE (nullptr, matchIr);
        ASSERT_EQ (1u, ifIr->kernels.size());
        ASSERT_EQ (1u, matchIr->kernels.size());
        const auto& reference = *ifIr->kernels[0];
        const auto& actual = *matchIr->kernels[0];
        EXPECT_EQ (reference.vectorized, actual.vectorized);
        EXPECT_EQ (reference.vectorWidth, actual.vectorWidth);
        if (item.mustVectorize)
            EXPECT_TRUE (actual.vectorized);
        ASSERT_EQ (reference.vectorizationResults.size(), actual.vectorizationResults.size());
        for (size_t i = 0; i < reference.vectorizationResults.size(); ++i)
        {
            EXPECT_EQ (reference.vectorizationResults[i].reason, actual.vectorizationResults[i].reason);
            EXPECT_EQ (reference.vectorizationResults[i].laneCount, actual.vectorizationResults[i].laneCount);
        }
        const auto shape = [] (const YdspIrFunction& fn)
        {
            std::map<std::pair<int, int>, int> counts;
            for (const auto& block : fn.blocks)
            {
                if (block.term == YdspIrTerm::branchIf)
                    ++counts[{ -1, 0 }];
                for (const auto& inst : block.insts)
                    ++counts[{ static_cast<int> (inst.op), inst.result >= 0 ? fn.laneCountOf (inst.result) : 0 }];
            }
            return counts;
        };
        EXPECT_EQ (shape (reference), shape (actual));
    }
}

//==============================================================================
// Host buffers that overlap: a widened stream loop reads a whole vector before
// it writes one, so it must fall back to the scalar loop unless the buffers are
// disjoint or exactly the same.

namespace
{

constexpr int vectorizerOverlapSamples = 67;
constexpr int vectorizerOverlapPadding = 16;

// One allocation holding the input at `padding` and the output `offset`
// samples after it, filled with a ramp.
std::vector<float> vectorizerOverlapStorage()
{
    std::vector<float> storage (static_cast<size_t> (vectorizerOverlapSamples + 2 * vectorizerOverlapPadding));

    for (size_t i = 0; i < storage.size(); ++i)
        storage[i] = 1.0f + 0.25f * static_cast<float> (i);

    return storage;
}

} // namespace

TEST (YdspVectorizerTests, WidenedStreamLoopMatchesScalarOrderForOverlappingBuffers)
{
    const auto source = vectorizerPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process { out = in * 0.5; }
        }
    )YDSP");

    for (const int offset : { 0, 1, 3, 9, 16, -1, -5 })
    {
        SCOPED_TRACE (offset);

        YdspCompiler compiler;
        auto graphOwner = vectorizerCompileGraph (source, compiler);
        ASSERT_TRUE (graphOwner != nullptr);
        auto& graph = *graphOwner;
        graph.prepare (48000.0, 128);

        auto expected = vectorizerOverlapStorage();
        {
            const auto* in = expected.data() + vectorizerOverlapPadding;
            auto* out = expected.data() + vectorizerOverlapPadding + offset;

            for (int i = 0; i < vectorizerOverlapSamples; ++i)
                out[i] = in[i] * 0.5f;
        }

        auto actual = vectorizerOverlapStorage();
        vectorizerRunBlock (graph,
                            actual.data() + vectorizerOverlapPadding,
                            actual.data() + vectorizerOverlapPadding + offset,
                            vectorizerOverlapSamples);

        EXPECT_EQ (expected, actual);
    }
}

TEST (YdspVectorizerTests, WidenedStreamLoopMatchesScalarOrderWhenOutputOverlapsOneOfTwoInputs)
{
    const auto source = String (R"YDSP(
        processor P {
            input stream a;
            input stream b;
            output stream out;
            process { out = a + b; }
        }
        graph G { input stream x; input stream w; output stream y; node p = P; connection { x -> p.a; w -> p.b; p.out -> y; } }
    )YDSP");

    for (const int offset : { 0, 1, 2, 7 })
    {
        SCOPED_TRACE (offset);

        YdspCompiler compiler;
        auto graphOwner = vectorizerCompileGraph (source, compiler);
        ASSERT_TRUE (graphOwner != nullptr);
        auto& graph = *graphOwner;
        graph.prepare (48000.0, 128);

        std::vector<float> first (static_cast<size_t> (vectorizerOverlapSamples));

        for (size_t i = 0; i < first.size(); ++i)
            first[i] = 0.5f * static_cast<float> (i);

        auto expected = vectorizerOverlapStorage();
        {
            const auto* in = expected.data() + vectorizerOverlapPadding;
            auto* out = expected.data() + vectorizerOverlapPadding + offset;

            for (int i = 0; i < vectorizerOverlapSamples; ++i)
                out[i] = first[static_cast<size_t> (i)] + in[i];
        }

        auto actual = vectorizerOverlapStorage();

        const auto numSamples = static_cast<size_t> (vectorizerOverlapSamples);
        std::vector<YdspInputBuffer> inputs;
        inputs.emplace_back (Span<const float> (first.data(), numSamples));
        inputs.emplace_back (Span<const float> (actual.data() + vectorizerOverlapPadding, numSamples));

        std::vector<YdspOutputBuffer> outputs;
        outputs.emplace_back (Span<float> (actual.data() + vectorizerOverlapPadding + offset, numSamples));

        ASSERT_EQ (YdspProcessResult::ok, graph.process (YdspProcessRequest { inputs, outputs, vectorizerOverlapSamples }));

        EXPECT_EQ (expected, actual);
    }
}

TEST (YdspVectorizerTests, GuardsOnlyTheStreamPairsAWidenedStoreCanReorder)
{
    YdspDiagnostics diagnostics;
    auto ir = vectorizerBuildIr (vectorizerPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process block {
                for i in 0..blockSize { out[i] = in[i] * 0.5; }
                for j in 0..blockSize { out[j] = out[j] + 1.0; }
            }
        }
    )YDSP"), diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    ASSERT_FALSE (ir->kernels.empty());

    const auto& fn = *ir->kernels[0];

    // Both loops widen, but only the first one touches two streams.
    int widenedLoops = 0;

    for (const auto& result : fn.vectorizationResults)
        widenedLoops += result.widened() ? 1 : 0;

    EXPECT_EQ (2, widenedLoops);
    EXPECT_EQ (1, vectorizerCountInst (fn, YdspIrOp::loadInputAddress));
    EXPECT_EQ (1, vectorizerCountInst (fn, YdspIrOp::loadOutputAddress));
}

//==============================================================================
// A filter cascade runs four stages at once, each on an earlier sample than the
// stage before it, which must not show in what comes out.

namespace
{

String vectorizerCascadeSource (int stages)
{
    return vectorizerPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;

            state float gain[STAGES], pole[STAGES], z1[STAGES], z2[STAGES];

            init {
                for k in 0..STAGES {
                    gain[k] = 0.4 + 0.02 * float (k);
                    pole[k] = 0.1 - 0.03 * float (k);
                }
            }

            process {
                float x = in * 0.7;

                for k in 0..STAGES {
                    let y = gain[k] * x + z1[k];
                    z1[k] = 0.3 * x - pole[k] * y + z2[k];
                    z2[k] = gain[k] * x - 0.2 * y;
                    x = y;
                }

                out = x + in * 0.1;
            }
        }
    )YDSP").replace ("STAGES", String (stages));
}

} // namespace

TEST (YdspVectorizerTests, StaggersOnlyStagesThatKeepTheirStateToThemselves)
{
    const auto countSlides = [] (const String& source)
    {
        YdspDiagnostics diagnostics;
        auto ir = vectorizerBuildIr (source, diagnostics);
        EXPECT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();

        return ir != nullptr ? vectorizerCountInst (*ir->kernels[0], YdspIrOp::vslideF) : -1;
    };

    const auto cascade = vectorizerCascadeSource (6);

    EXPECT_GT (countSlides (cascade), 0);
    EXPECT_EQ (0, countSlides (cascade.replace ("+ z2[k]", "+ z2[0]")));
    EXPECT_EQ (0, countSlides (cascade.replace ("in * 0.7", "in * 0.7 + z1[5]")));
}

TEST (YdspVectorizerTests, StaggeredCascadesMatchOneSampleAtATime)
{
    std::vector<float> input (480);

    for (size_t i = 0; i < input.size(); ++i)
        input[i] = std::sin (0.37f * static_cast<float> (i)) + 0.01f * static_cast<float> (i % 7);

    for (const bool fastMath : { false, true })
    {
        for (const int stages : { 6, 7, 8, 13 })
        {
            SCOPED_TRACE (String (stages) + (fastMath ? " fast" : " strict"));

            YdspCompileOptions options;
            options.fastMath = fastMath;

            YdspCompiler compiler;
            const auto source = vectorizerCascadeSource (stages);
            auto graph = vectorizerCompileGraph (source, compiler, options);

            // Fast math may round a sample differently, but not depending on the block it is in
            if (! fastMath)
                options.optimizationTier = YdspOptimizationTier::baseline;

            auto reference = vectorizerCompileGraph (source, compiler, options);
            ASSERT_TRUE (graph != nullptr && reference != nullptr);

#if ! YUP_WASM || defined (__wasm_simd128__)
            EXPECT_TRUE (graph->getExecutionReport().getKernels()[0].vectorized);
#endif

            graph->prepare (48000.0, 128);
            reference->prepare (48000.0, 128);

            std::vector<float> expected (input.size()), output (input.size());

            for (size_t i = 0; i < input.size(); ++i)
                vectorizerRunBlock (*reference, &input[i], &expected[i], 1);

            size_t start = 0;

            for (const int size : { 7, 33, 64, 2, 21, 1, 12, 100, 8, 128, 24, 80 })
            {
                vectorizerRunBlock (*graph, &input[start], &output[start], size);
                start += static_cast<size_t> (size);
            }

            ASSERT_EQ (input.size(), start);
            EXPECT_EQ (expected, output);
        }
    }
}

TEST (YdspVectorizerTests, StaggeredCascadesMatchScalarOrderForOverlappingBuffers)
{
    // The first of six stages works ten samples ahead of the last one
    for (const int offset : { 0, 1, 9, 10, 11, -1, -5 })
    {
        SCOPED_TRACE (offset);

        YdspCompiler compiler;
        const auto source = vectorizerCascadeSource (6);
        auto graph = vectorizerCompileGraph (source, compiler);
        auto reference = vectorizerCompileGraph (source, compiler);
        ASSERT_TRUE (graph != nullptr && reference != nullptr);

        graph->prepare (48000.0, 128);
        reference->prepare (48000.0, 128);

        auto expected = vectorizerOverlapStorage();

        for (int i = 0; i < vectorizerOverlapSamples; ++i)
        {
            const auto* in = expected.data() + vectorizerOverlapPadding + i;
            vectorizerRunBlock (*reference, in, expected.data() + vectorizerOverlapPadding + offset + i, 1);
        }

        auto actual = vectorizerOverlapStorage();
        vectorizerRunBlock (*graph,
                            actual.data() + vectorizerOverlapPadding,
                            actual.data() + vectorizerOverlapPadding + offset,
                            vectorizerOverlapSamples);

        EXPECT_EQ (expected, actual);
    }
}

TEST (YdspVectorizerTests, PeeledIterationsRoundLikeTheWidenedLanes)
{
    // Six elements are one vector plus two peeled iterations. Every element
    // runs the same recurrence on the same input, so they must stay bit-equal:
    // a peeled iteration may not round its multiply-add differently from a lane.
    const auto source = vectorizerPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[6];
            process {
                for i in 0..6 { z[i] = z[i] * 0.9 + in * 0.3; }
                out = z[0] - z[5];
            }
        }
    )YDSP");

    YdspCompiler compiler;
    auto graphOwner = vectorizerCompileGraph (source, compiler);
    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (48000.0, 64);

    std::vector<float> input (64), output (64, 1.0f);

    for (size_t i = 0; i < input.size(); ++i)
        input[i] = 0.1f + 0.37f * static_cast<float> (i % 7);

    vectorizerRunBlock (graph, input.data(), output.data(), 64);

    EXPECT_EQ (std::vector<float> (64, 0.0f), output);
}

TEST (YdspVectorizerTests, PeeledIterationsReuseTheHoistedLoopInvariantWork)
{
    YdspDiagnostics diagnostics;
    auto ir = vectorizerBuildIr (vectorizerPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[6];
            process {
                for i in 0..6 { z[i] = z[i] * 0.9 + in * 0.3; }
                out = z[0];
            }
        }
    )YDSP"), diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);

    const auto& fn = *ir->kernels[0];
    ASSERT_TRUE (fn.vectorized);

    // `in * 0.3` is computed once; the other multiplies are one per peeled
    // iteration plus the widened one.
    EXPECT_EQ (4, vectorizerCountInst (fn, YdspIrOp::mulF));
}

#if ! YUP_WASM
TEST (YdspVectorizerTests, CountsOffsetRampsFromTheFirstUnpeeledElement)
{
    const auto source = vectorizerPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[67];
            process {
                float sum = 0.0;
                for i in 0..67 {
                    z[i] += in * float (i - 13);
                    sum += z[i] * float (i + 1);
                }
                out = sum;
            }
        }
    )YDSP");
    YdspDiagnostics diagnostics;
    const auto ir = vectorizerBuildIr (source, diagnostics, true);
    ASSERT_NE (nullptr, ir) << diagnostics.toString();
    const auto& fn = *ir->kernels.front();
    ASSERT_TRUE (fn.vectorized);
    const auto& loop = fn.loops.front();
    for (const auto& op : fn.blocks[loop.headerBlock + 1].insts)
        EXPECT_NE (YdspIrOp::itof, op.op);

    YdspCompiler compiler;
    YdspCompileOptions options;
    options.fastMath = false;
    auto graph = vectorizerCompileGraph (source, compiler, options);
    options.optimizationTier = YdspOptimizationTier::baseline;
    auto baseline = vectorizerCompileGraph (source, compiler, options);
    ASSERT_NE (nullptr, graph);
    ASSERT_NE (nullptr, baseline);
    ASSERT_TRUE (graph->prepare (48000.0, 5).wasOk());
    ASSERT_TRUE (baseline->prepare (48000.0, 5).wasOk());
    const float input[] { 0.3f, -0.75f, 0.125f, 0.61f, -0.19f };
    float actual[5], expected[5];
    vectorizerRunBlock (*graph, input, actual, 5);
    vectorizerRunBlock (*baseline, input, expected, 5);
    EXPECT_EQ (0, std::memcmp (actual, expected, sizeof (actual)));
}

TEST (YdspVectorizerTests, WidensALoopThatConvertsItsVariableToFloat)
{
    // `float (i + 1)` is the harmonic number of an additive bank. Widened, it
    // is a vector that counts up from the scalar conversion, which is exact
    // for a constant bound - so the widened loop gives the scalar loop's
    // samples bit for bit.
    const auto source = vectorizerPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[10];
            process block {
                for n in 0..blockSize {
                    for i in 0..10 { z[i] = z[i] * 0.5 + in[n] * float (i + 1); }
                    out[n] = z[0] + z[4] + z[9];
                }
            }
        }
    )YDSP");

    YdspCompileOptions widened;
    widened.fastMath = false;
    widened.emitOptimizationReport = true;

    auto scalar = widened;
    scalar.optimizationTier = YdspOptimizationTier::baseline;

    YdspCompiler compiler;
    auto widenedGraphOwner = vectorizerCompileGraph (source, compiler, widened);
    ASSERT_TRUE (widenedGraphOwner != nullptr);
    auto& widenedGraph = *widenedGraphOwner;
    auto scalarGraphOwner = vectorizerCompileGraph (source, compiler, scalar);
    ASSERT_TRUE (scalarGraphOwner != nullptr);
    auto& scalarGraph = *scalarGraphOwner;

    ASSERT_TRUE (widenedGraph.prepare (48000.0, 64).wasOk() && scalarGraph.prepare (48000.0, 64).wasOk());

    const auto& loops = widenedGraph.getExecutionReport().getKernels()[0].loopVectorization.loops;
    ASSERT_FALSE (loops.empty());
    EXPECT_TRUE (loops[0].widened()) << loops[0].describe();

    std::vector<float> input (64), widenedOutput (64, 0.0f), scalarOutput (64, 0.0f);

    for (size_t i = 0; i < input.size(); ++i)
        input[i] = std::sin (static_cast<float> (i) * 0.37f);

    vectorizerRunBlock (widenedGraph, input.data(), widenedOutput.data(), 64);
    vectorizerRunBlock (scalarGraph, input.data(), scalarOutput.data(), 64);

    for (size_t i = 0; i < input.size(); ++i)
        EXPECT_EQ (scalarOutput[i], widenedOutput[i]) << i;
}

TEST (YdspVectorizerTests, WidenedMixPreservesGainLanesAndStrictOrderThroughTheTail)
{
    constexpr int channels = 17, frames = 19;
    String ports, routes, sum;
    std::vector<std::vector<float>> data (channels, std::vector<float> (frames));
    std::vector<YdspInputBuffer> inputs;
    std::vector<float> expected (frames);
    for (int ch = 0; ch < channels; ++ch)
    {
        ports << (ch == 0 ? "" : ", ") << "x" << ch;
        routes << "x" << ch << " -> m.x" << ch << "; ";
        sum << (ch == 0 ? "" : " + ") << "x" << ch << "[i] * gain[" << ch << "]";
        for (int i = 0; i < frames; ++i)
        {
            const float sample = static_cast<float> ((i * 7 + ch * 3) % 23 - 11);
            data[ch][i] = sample;
            expected[i] += sample * static_cast<float> (ch - 9);
        }
        inputs.emplace_back (Span<const float> (data[ch]));
    }

    String source;
    source << "processor Mix { input stream " << ports << "; output stream out;"
           << " state float gain[17]; init { for j in 0..17 { gain[j] = float (j) - 9.0; } }"
           << " process block { for i in 0..blockSize { out[i] = " << sum << "; } } }"
           << " graph G { input stream " << ports << "; output stream out; node m = Mix;"
           << " connection { " << routes << "m.out -> out; } }";

    for (const bool fastMath : { true, false })
    {
        YdspCompiler compiler;
        YdspCompileOptions options;
        options.fastMath = fastMath;
        options.emitAssemblyListing = true;
        auto graph = vectorizerCompileGraph (source, compiler, options);
        ASSERT_NE (nullptr, graph) << compiler.getDiagnostics().toString();
        graph->prepare (48000.0, frames);

       #if YUP_ARM && YUP_64BIT
        const auto listing = compiler.getDiagnostics().toString();
        EXPECT_TRUE (listing.contains (".4s[3]")) << listing;
        EXPECT_EQ (fastMath, listing.contains ("fmla ")) << listing;
       #endif

        if (! fastMath)
        {
            // The two large products cancel before the fourth term in source order.
            for (auto& channel : data)
                std::fill (channel.begin(), channel.end(), 0.0f);
            std::fill (data[0].begin(), data[0].end(), -7.0f * 0x1p26f);
            std::fill (data[2].begin(), data[2].end(), 9.0f * 0x1p26f);
            std::fill (data[3].begin(), data[3].end(), -1.0f);
            std::fill (expected.begin(), expected.end(), 6.0f);
        }

        std::vector<float> output (frames);
        std::vector<YdspOutputBuffer> outputs { Span<float> (output) };
        ASSERT_EQ (YdspProcessResult::ok, graph->process ({ inputs, outputs, frames }));
        EXPECT_EQ (expected, output);
    }
}

TEST (YdspVectorizerTests, UnrolledAccumulationIsSplitIntoPartialSumsOnlyUnderFastMath)
{
    // The taps of a FIR: 32 products added into one sum. Unrolled, each add
    // waits on the one before it; fast math may sum them in four interleaved
    // partials instead, strict math keeps the order as written.
    const auto source = vectorizerPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float c[32], h[32];
            state int idx;
            process block {
                for n in 0..blockSize {
                    h[idx] = in[n];
                    float acc = 0.0;
                    for i in 0..32 { acc = acc + c[i] * h[(idx - i) & 31]; }
                    idx = (idx + 1) & 31;
                    out[n] = acc;
                }
            }
        }
    )YDSP");

    for (const bool fastMath : { false, true })
    {
        YdspCompileOptions options;
        options.fastMath = fastMath;
        options.emitOptimizationReport = true;

        YdspCompiler compiler;
        auto graphOwner = vectorizerCompileGraph (source, compiler, options);
        ASSERT_TRUE (graphOwner != nullptr);
        auto& graph = *graphOwner;

        const auto& kernel = graph.getExecutionReport().getKernels()[0];
        EXPECT_TRUE (kernel.unrolled) << fastMath;
        EXPECT_EQ (fastMath, kernel.reductionSplit) << fastMath;
    }
}
#endif

//==============================================================================
// Packed int32, int32 <-> float32 conversions, and integer comparisons/select.

TEST (YdspVectorizerTests, WidensInt32StateArrayAndConversionOpsInIr)
{
    YdspDiagnostics diagnostics;
    auto ir = vectorizerBuildIr (vectorizerPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state int a[10];
            state int b[10];
            process {
                for i in 0..10 {
                    let v = int (in * 10.0) + a[i];
                    let c = clamp (abs (v), 0, 255);
                    let m = select (c > 100, c & 15, (b[i] ^ 7) << 1);
                    a[i] = max (m, -b[i]);
                    b[i] = min (a[i] >> 1, 64);
                }
                out = float (a[0] + b[9]);
            }
        }
    )YDSP"), diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    ASSERT_FALSE (ir->kernels.empty());

    const auto& fn = *ir->kernels[0];
    EXPECT_TRUE (fn.vectorized);

    bool foundWidenedLoadI = false;
    bool foundWidenedStoreI = false;
    bool foundWidenedSplatI = false;
    bool foundWidenedSelectI = false;
    bool foundWidenedGtI = false;

    for (const auto& block : fn.blocks)
    {
        for (const auto& inst : block.insts)
        {
            if (inst.op == YdspIrOp::loadStateArrayI && fn.laneCountOf (inst.result) == fn.vectorWidth)
                foundWidenedLoadI = true;

            if (inst.op == YdspIrOp::storeStateArrayI && fn.laneCountOf (inst.b) == fn.vectorWidth)
                foundWidenedStoreI = true;

            if (inst.op == YdspIrOp::vsplat && fn.laneCountOf (inst.result) == fn.vectorWidth
                && static_cast<size_t> (inst.result) < fn.valueTypes.size()
                && fn.valueTypes[static_cast<size_t> (inst.result)] == YdspValueType::int32Type)
                foundWidenedSplatI = true;

            if (inst.op == YdspIrOp::selectB && fn.laneCountOf (inst.result) == fn.vectorWidth
                && static_cast<size_t> (inst.result) < fn.valueTypes.size()
                && fn.valueTypes[static_cast<size_t> (inst.result)] == YdspValueType::int32Type)
                foundWidenedSelectI = true;

            if (inst.op == YdspIrOp::gtI && fn.laneCountOf (inst.result) == fn.vectorWidth)
                foundWidenedGtI = true;
        }
    }

    EXPECT_TRUE (foundWidenedLoadI);
    EXPECT_TRUE (foundWidenedStoreI);
    EXPECT_TRUE (foundWidenedSplatI);
    EXPECT_TRUE (foundWidenedSelectI);
    EXPECT_TRUE (foundWidenedGtI);
}

TEST (YdspVectorizerTests, WidenedInt32StateBankMatchesScalarReference)
{
    const auto source = vectorizerPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state int acc[11];
            process {
                let drive = int (in);
                for i in 0..11 {
                    let x = acc[i] + drive - 3;
                    let scaled = x * 2;
                    let clamped = clamp (abs (scaled), 1, 200);
                    let masked = ((clamped & 127) | 4) ^ 1;
                    let shifted = (masked << 2) >> 1;
                    acc[i] = select (shifted >= 20, min (shifted, 150), max (-shifted, -50));
                }
                out = float (acc[0] + acc[3] + acc[10]);
            }
        }
    )YDSP");

    YdspCompileOptions baselineOptions;
    baselineOptions.optimizationTier = YdspOptimizationTier::baseline;

    YdspCompileOptions hostOptions;
    hostOptions.emitOptimizationReport = true;

    YdspCompileOptions sse2Options;
    sse2Options.targetPolicy = YdspTargetPolicy::baseline;
    sse2Options.baselineTarget = YdspNativeTarget::sse2;

    YdspCompiler compiler;
    auto scalarGraphOwner = vectorizerCompileGraph (source, compiler, baselineOptions);
    ASSERT_TRUE (scalarGraphOwner != nullptr);
    auto& scalarGraph = *scalarGraphOwner;
    auto hostGraphOwner = vectorizerCompileGraph (source, compiler, hostOptions);
    ASSERT_TRUE (hostGraphOwner != nullptr);
    auto& hostGraph = *hostGraphOwner;
    auto sse2GraphOwner = vectorizerCompileGraph (source, compiler, sse2Options);
    ASSERT_TRUE (sse2GraphOwner != nullptr);
    auto& sse2Graph = *sse2GraphOwner;


#if ! YUP_WASM || defined (__wasm_simd128__)
    EXPECT_TRUE (hostGraph.getExecutionReport().getKernels()[0].vectorized);
#endif

    scalarGraph.prepare (48000.0, 16);
    hostGraph.prepare (48000.0, 16);
    sse2Graph.prepare (48000.0, 16);

    const std::vector<float> input { 10.0f, -5.0f, 0.0f, 33.0f, -12.0f, 7.0f, 100.0f, -40.0f,
                                     1.0f, -1.0f, 15.0f, -20.0f, 4.0f, 8.0f, -9.0f, 25.0f };
    std::vector<float> scalarOut (16, 0.0f), hostOut (16, 0.0f), sse2Out (16, 0.0f);

    vectorizerRunBlock (scalarGraph, input.data(), scalarOut.data(), 16);
    vectorizerRunBlock (hostGraph, input.data(), hostOut.data(), 16);
    vectorizerRunBlock (sse2Graph, input.data(), sse2Out.data(), 16);

    for (size_t i = 0; i < input.size(); ++i)
    {
        EXPECT_EQ (scalarOut[i], hostOut[i]) << "host sample " << i;
        EXPECT_EQ (scalarOut[i], sse2Out[i]) << "sse2 sample " << i;
    }
}

TEST (YdspVectorizerTests, WidenedFloatIntConversionsAndSelectMatchScalarReference)
{
    const auto source = vectorizerPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process block {
                for i in 0..blockSize {
                    let n = int (in[i]);
                    let adjusted = select (n < 0, n - 5, n + 7);
                    let f = float (adjusted);
                    out[i] = select (n == 0, 99.0, f);
                }
            }
        }
    )YDSP");

    YdspCompileOptions baselineOptions;
    baselineOptions.optimizationTier = YdspOptimizationTier::baseline;

    YdspCompileOptions hostOptions;
    hostOptions.emitOptimizationReport = true;

    YdspCompileOptions sse2Options;
    sse2Options.targetPolicy = YdspTargetPolicy::baseline;
    sse2Options.baselineTarget = YdspNativeTarget::sse2;

    YdspCompiler compiler;
    auto scalarGraphOwner = vectorizerCompileGraph (source, compiler, baselineOptions);
    ASSERT_TRUE (scalarGraphOwner != nullptr);
    auto& scalarGraph = *scalarGraphOwner;
    auto hostGraphOwner = vectorizerCompileGraph (source, compiler, hostOptions);
    ASSERT_TRUE (hostGraphOwner != nullptr);
    auto& hostGraph = *hostGraphOwner;
    auto sse2GraphOwner = vectorizerCompileGraph (source, compiler, sse2Options);
    ASSERT_TRUE (sse2GraphOwner != nullptr);
    auto& sse2Graph = *sse2GraphOwner;


#if ! YUP_WASM || defined (__wasm_simd128__)
    EXPECT_TRUE (hostGraph.getExecutionReport().getKernels()[0].vectorized);
#endif

    const std::vector<float> input {
        0.0f, -0.0f, 3.75f, -4.25f,
        2147483520.0f, 2147483648.0f, -2147483648.0f, -1e12f,
        1e12f, std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN(),
        42.5f, -19.9f, 0.25f, -0.25f,
        100.0f, -100.0f, 7.0f
    };

    const int numSamples = static_cast<int> (input.size());
    scalarGraph.prepare (48000.0, numSamples);
    hostGraph.prepare (48000.0, numSamples);
    sse2Graph.prepare (48000.0, numSamples);

    std::vector<float> scalarOut (input.size(), 0.0f), hostOut (input.size(), 0.0f), sse2Out (input.size(), 0.0f);

    vectorizerRunBlock (scalarGraph, input.data(), scalarOut.data(), numSamples);
    vectorizerRunBlock (hostGraph, input.data(), hostOut.data(), numSamples);
    vectorizerRunBlock (sse2Graph, input.data(), sse2Out.data(), numSamples);

    for (size_t i = 0; i < input.size(); ++i)
    {
        EXPECT_EQ (scalarOut[i], hostOut[i]) << "host sample " << i << " (in=" << input[i] << ")";
        EXPECT_EQ (scalarOut[i], sse2Out[i]) << "sse2 sample " << i << " (in=" << input[i] << ")";
    }
}

TEST (YdspVectorizerTests, WidenedInt32ComparesProduceExpectedValues)
{
    const auto source = vectorizerPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process block {
                for i in 0..blockSize {
                    let x = int (in[i]);
                    let mask = select (x >  0,  1, 0)
                             + select (x >= 0,  2, 0)
                             + select (x <  0,  4, 0)
                             + select (x <= 0,  8, 0)
                             + select (x == 0, 16, 0)
                             + select (x != 0, 32, 0);
                    out[i] = float (mask);
                }
            }
        }
    )YDSP");

    YdspCompileOptions baselineOptions;
    baselineOptions.optimizationTier = YdspOptimizationTier::baseline;

    YdspCompileOptions hostOptions;
    hostOptions.emitOptimizationReport = true;

    YdspCompileOptions sse2Options;
    sse2Options.targetPolicy = YdspTargetPolicy::baseline;
    sse2Options.baselineTarget = YdspNativeTarget::sse2;

    YdspCompiler compiler;
    auto scalarGraphOwner = vectorizerCompileGraph (source, compiler, baselineOptions);
    ASSERT_TRUE (scalarGraphOwner != nullptr);
    auto& scalarGraph = *scalarGraphOwner;
    auto hostGraphOwner = vectorizerCompileGraph (source, compiler, hostOptions);
    ASSERT_TRUE (hostGraphOwner != nullptr);
    auto& hostGraph = *hostGraphOwner;
    auto sse2GraphOwner = vectorizerCompileGraph (source, compiler, sse2Options);
    ASSERT_TRUE (sse2GraphOwner != nullptr);
    auto& sse2Graph = *sse2GraphOwner;


#if ! YUP_WASM || defined (__wasm_simd128__)
    EXPECT_TRUE (hostGraph.getExecutionReport().getKernels()[0].vectorized);
#endif

    const std::vector<float> input { 1.0f, -1.0f, 0.0f, 5.0f, -5.0f, 0.0f, 2147483648.0f, -2147483648.0f, 3.0f, -3.0f, 0.0f };
    const int numSamples = static_cast<int> (input.size());

    scalarGraph.prepare (48000.0, numSamples);
    hostGraph.prepare (48000.0, numSamples);
    sse2Graph.prepare (48000.0, numSamples);

    std::vector<float> scalarOut (input.size(), 0.0f), hostOut (input.size(), 0.0f), sse2Out (input.size(), 0.0f);

    vectorizerRunBlock (scalarGraph, input.data(), scalarOut.data(), numSamples);
    vectorizerRunBlock (hostGraph, input.data(), hostOut.data(), numSamples);
    vectorizerRunBlock (sse2Graph, input.data(), sse2Out.data(), numSamples);

    for (size_t i = 0; i < input.size(); ++i)
    {
        EXPECT_EQ (scalarOut[i], hostOut[i]) << "host sample " << i;
        EXPECT_EQ (scalarOut[i], sse2Out[i]) << "sse2 sample " << i;
    }
}

TEST (YdspVectorizerTests, WidenedSaturatingInt32ArithmeticAndShiftsMatchScalar)
{
    const auto source = String (R"YDSP(
        processor P {
            input stream a;
            input stream b;
            output stream out;
            state int s[11];
            process block {
                for i in 0..blockSize {
                    let x = int (a[i]);
                    let y = int (b[i]);
                    let sum = x + y;
                    let diff = x - y;
                    let prod = x * y;
                    let n = -x;
                    let ab = abs (x);
                    let shl = x << y;
                    let shr = x >> y;
                    let fixed = (x >> 31) ^ (y << 5);
                    out[i] = float ((sum ^ diff ^ prod ^ n ^ ab ^ shl ^ shr ^ fixed) & 65535);
                }
                for j in 0..11 {
                    s[j] = s[j] + 2147483647;
                }
            }
        }
        graph G {
            input stream xa;
            input stream xb;
            output stream y;
            node p = P;
            connection { xa -> p.a; xb -> p.b; p.out -> y; }
        }
    )YDSP");

    YdspCompileOptions baselineOptions;
    baselineOptions.optimizationTier = YdspOptimizationTier::baseline;

    YdspCompileOptions hostOptions;
    hostOptions.emitOptimizationReport = true;

    YdspCompileOptions sse2Options;
    sse2Options.targetPolicy = YdspTargetPolicy::baseline;
    sse2Options.baselineTarget = YdspNativeTarget::sse2;

    YdspCompiler compiler;
    auto scalarGraphOwner = vectorizerCompileGraph (source, compiler, baselineOptions);
    ASSERT_TRUE (scalarGraphOwner != nullptr);
    auto& scalarGraph = *scalarGraphOwner;
    auto hostGraphOwner = vectorizerCompileGraph (source, compiler, hostOptions);
    ASSERT_TRUE (hostGraphOwner != nullptr);
    auto& hostGraph = *hostGraphOwner;
    auto sse2GraphOwner = vectorizerCompileGraph (source, compiler, sse2Options);
    ASSERT_TRUE (sse2GraphOwner != nullptr);
    auto& sse2Graph = *sse2GraphOwner;


#if ! YUP_WASM || defined (__wasm_simd128__)
    EXPECT_TRUE (hostGraph.getExecutionReport().getKernels()[0].vectorized);
#endif

    const std::vector<float> inA {
        2147483648.0f, -2147483648.0f, -2147483648.0f, 100000.0f,
        -100000.0f, 2147483520.0f, -7.0f, 42.0f,
        -2147483648.0f, 0.0f, 123456.0f
    };
    const std::vector<float> inB {
        1.0f, 1.0f, -1.0f, 100000.0f,
        100000.0f, 1000.0f, 33.0f, -1.0f,
        -2147483648.0f, 31.0f, 3.0f
    };

    const int numSamples = static_cast<int> (inA.size());
    scalarGraph.prepare (48000.0, numSamples);
    hostGraph.prepare (48000.0, numSamples);
    sse2Graph.prepare (48000.0, numSamples);

    std::vector<float> scalarOut (inA.size(), 0.0f), hostOut (inA.size(), 0.0f), sse2Out (inA.size(), 0.0f);

    auto runTwo = [numSamples] (YdspAudioGraph& graph, const std::vector<float>& a, const std::vector<float>& b, std::vector<float>& out)
    {
        std::vector<YdspInputBuffer> inputs;
        inputs.emplace_back (Span<const float> (a.data(), static_cast<size_t> (numSamples)));
        inputs.emplace_back (Span<const float> (b.data(), static_cast<size_t> (numSamples)));

        std::vector<YdspOutputBuffer> outputs;
        outputs.emplace_back (Span<float> (out.data(), static_cast<size_t> (numSamples)));

        ASSERT_EQ (YdspProcessResult::ok, graph.process (YdspProcessRequest { inputs, outputs, numSamples }));
    };

    runTwo (scalarGraph, inA, inB, scalarOut);
    runTwo (hostGraph, inA, inB, hostOut);
    runTwo (sse2Graph, inA, inB, sse2Out);

    for (size_t i = 0; i < inA.size(); ++i)
    {
        EXPECT_EQ (scalarOut[i], hostOut[i]) << "host sample " << i;
        EXPECT_EQ (scalarOut[i], sse2Out[i]) << "sse2 sample " << i;
    }
}


