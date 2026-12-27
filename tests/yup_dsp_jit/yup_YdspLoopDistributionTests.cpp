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
#include <initializer_list>
#include <memory>
#include <vector>

using namespace yup;

namespace
{

//==============================================================================

String loopDistPatch (StringRef processorBody)
{
    return String (processorBody)
         + "\ngraph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }";
}

std::unique_ptr<YdspIrProgram> loopDistBuildIr (StringRef source,
                                                YdspDiagnostics& diagnostics,
                                                bool vectorMath = true,
                                                bool fastMath = true,
                                                bool packedFma = false,
                                                bool splitReductions = false,
                                                int vectorWidth = 4,
                                                YdspOptimizationTier tier = YdspOptimizationTier::automatic)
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
    optimizer.setContractionEnabled (fastMath && packedFma);
    optimizer.setTargetHasFusedMultiplyAdd (packedFma);
    optimizer.setTargetHasPackedFusedMultiplyAdd (packedFma);
    optimizer.setReductionSplittingEnabled (splitReductions);
    optimizer.setLargeStateLocalityEnabled (packedFma);
    optimizer.setStateSectionSchedulingEnabled (tier == YdspOptimizationTier::aggressive);
    optimizer.setRoundedControlSpecializationEnabled (tier == YdspOptimizationTier::aggressive);
    optimizer.setTargetHasVectorMath (vectorMath);
    optimizer.setVectorizationEnabled (true);
    optimizer.setVectorWidth (vectorWidth);
    optimizer.setUnrollingEnabled (true);

    return optimizer.build (*analyzed);
}

int loopDistCountWidenedOp (const YdspIrFunction& fn, YdspIrOp op)
{
    int count = 0;

    for (const auto& block : fn.blocks)
        for (const auto& inst : block.insts)
            if (inst.op == op && inst.result >= 0 && fn.laneCountOf (inst.result) > 1)
                ++count;

    return count;
}

const YdspIrLoop* loopDistSettledLoop (const YdspIrFunction& fn)
{
    for (const auto& loop : fn.loops)
        if (loop.settledFallback >= 0)
            return &loop;

    return nullptr;
}

std::unique_ptr<YdspAudioGraph> loopDistCompileGraph (StringRef source, YdspCompiler& compiler, const YdspCompileOptions& options = {})
{
    auto result = compiler.compile (source, options);
    EXPECT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();

    if (! result.wasOk())
        return {};

    return std::move (result).getValue();
}

void loopDistRunBlock (YdspAudioGraph& graph, const float* input, float* output, int numSamples)
{
    std::vector<YdspInputBuffer> inputs;
    inputs.emplace_back (Span<const float> (input, static_cast<size_t> (numSamples)));

    std::vector<YdspOutputBuffer> outputs;
    outputs.emplace_back (Span<float> (output, static_cast<size_t> (numSamples)));

    ASSERT_EQ (YdspProcessResult::ok, graph.process (YdspProcessRequest { inputs, outputs, numSamples }));
}

std::vector<float> loopDistMakeSignal (int numSamples)
{
    std::vector<float> data (static_cast<size_t> (numSamples));

    for (int i = 0; i < numSamples; ++i)
        data[static_cast<size_t> (i)] = 0.6f * std::sin (0.13f * static_cast<float> (i))
                                       + 0.3f * std::cos (0.37f * static_cast<float> (i));

    return data;
}

String loopDistFilterSections (std::initializer_list<const char*> inputs)
{
    String body;
    int i = 0;
    for (const auto* input : inputs)
    {
        body << "let u" << i << " = (" << input << " - a" << i << " - 0.375 * (0.25 * a" << i << " + b" << i << ")) * 0.5;\n"
             << "let v" << i << " = 0.25 * u" << i << " + a" << i << ";\n"
             << "let z" << i << " = 0.25 * v" << i << " + b" << i << ";\n"
             << "let y" << i << " = u" << i << " - v" << i << " + 0.375 * z" << i << ";\n"
             << "a" << i << " = 2.0 * v" << i << " - a" << i << "; b" << i << " = 2.0 * z" << i << " - b" << i << ";\n";
        ++i;
    }
    return body;
}

constexpr auto loopDistDistortionSource = R"YDSP(
    processor P {
        input stream in;
        output stream out;

        input parameter float drive = 1.8;
        input parameter float tone = 0.5;
        input parameter float mix = 0.7;

        state float z1;

        process {
            float shaped = tanh (in * drive);

            float k = 0.05 + 0.95 * tone;
            z1 = z1 + k * (shaped - z1);

            out = in + mix * (z1 - in);
        }
    }
)YDSP";

constexpr auto loopDistCompressorSource = R"YDSP(
    processor P {
        input stream in;
        output stream out;

        input parameter float threshold = -18.0;
        input parameter float ratio = 4.0;
        input parameter float attack = 0.005;
        input parameter float release = 0.15;
        input parameter float makeup = 1.0;

        state float env;

        process {
            float attackCoeff = 1.0 - exp (-1.0 / (attack * sampleRate));
            float releaseCoeff = 1.0 - exp (-1.0 / (release * sampleRate));

            float level = abs (in);
            float coeff = level > env ? attackCoeff : releaseCoeff;
            env = env + coeff * (level - env);

            float envDb = 20.0 * log10 (env + 1e-6);
            float gainDb = 0.0;
            if (envDb > threshold) { gainDb = (threshold - envDb) * (1.0 - 1.0 / ratio); }

            float gain = pow (10.0, gainDb / 20.0);
            out = in * gain * makeup;
        }
    }
)YDSP";

} // namespace

//==============================================================================

TEST (YdspLoopDistributionTests, BlockModeSelectWidensBothArmsAndTracksChanges)
{
    const auto patch = loopDistPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter int mode = 0;
            process {
                let x = in;
                let a = x * (0.9 + x * (0.3 - x * (0.2 + x * 0.1)));
                let b = x * (0.7 - x * (0.4 + x * (0.3 - x * 0.2)));
                out = CONDITION ? a : b;
            }
        }
    )YDSP");

    const auto source = patch.replace ("CONDITION", "mode == 0");
    for (const bool fastMath : { false, true })
    {
        YdspDiagnostics diagnostics;
        const auto ir = loopDistBuildIr (source, diagnostics, true, fastMath);
        ASSERT_NE (nullptr, ir) << diagnostics.toString();
        const auto& fn = *ir->kernels.front();
        ASSERT_EQ (YdspIrTerm::branchIf, fn.blocks.front().term);
        ASSERT_EQ (2u, fn.vectorizationResults.size());
        for (const auto& result : fn.vectorizationResults)
            EXPECT_TRUE (result.widened());

        YdspCompiler compiler;
        YdspCompileOptions options;
        options.fastMath = fastMath;
        auto optimized = loopDistCompileGraph (source, compiler, options);
        options.optimizationTier = YdspOptimizationTier::baseline;
        auto baseline = loopDistCompileGraph (source, compiler, options);
        ASSERT_NE (nullptr, optimized);
        ASSERT_NE (nullptr, baseline);
        ASSERT_TRUE (optimized->prepare (48000.0, 257).wasOk());
        ASSERT_TRUE (baseline->prepare (48000.0, 257).wasOk());
        for (const int frames : { 1, 3, 5, 7, 9, 257 })
        {
            for (const int mode : { 0, 1 })
            {
                auto actual = loopDistMakeSignal (frames);
                auto reference = actual;
                optimized->setIntParameter ("p.mode", mode);
                baseline->setIntParameter ("p.mode", mode);
                loopDistRunBlock (*optimized, actual.data(), actual.data(), frames);
                loopDistRunBlock (*baseline, reference.data(), reference.data(), frames);
                for (int i = 0; i < frames; ++i)
                    EXPECT_NEAR (actual[i], reference[i], fastMath ? 1.0e-6f : 0.0f);
            }
        }
    }

    const auto oversized = source.replace ("let a = x", "let a = " + String::repeatedString ("x * ", 32) + "x");
    for (const auto& rejected : { patch.replace ("CONDITION", "x > 0.0"), oversized })
    {
        YdspDiagnostics diagnostics;
        const auto ir = loopDistBuildIr (rejected, diagnostics, true, false);
        ASSERT_NE (nullptr, ir) << diagnostics.toString();
        EXPECT_EQ (1u, ir->kernels.front()->vectorizationResults.size());
    }
}

TEST (YdspLoopDistributionTests, SettledCoefficientKeepsConditionalPhaseWrapRunning)
{
    const auto patch = loopDistPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float gain = 0.0;
            state float previous, error;
            state int phase;
            process {
                let next = phase + 3;
                phase = next & 15;
                let angle = float (phase) * 0.0625;
                let wave = next > 15 ? WRAPPED : angle;
                error = 0.5 * ((previous - gain) + error);
                previous = gain;
                let level = gain + error;
                let coefficient = tan (0.001 * pow (10.0, 1.0 + 2.0 * level));
                out = wave * coefficient + in;
            }
        }
    )YDSP");

    // A division stays behind its branch, a product becomes a select
    for (const auto [wrapped, term] : { std::pair { "angle / 3.0 + 1.0", YdspIrTerm::branchIf }, { "angle * 0.5 + 1.0", YdspIrTerm::branch } })
    {
        SCOPED_TRACE (wrapped);
        const auto source = patch.replace ("WRAPPED", wrapped);
        YdspDiagnostics diagnostics;
        const auto ir = loopDistBuildIr (source, diagnostics, true, false);
        ASSERT_NE (nullptr, ir) << diagnostics.toString();
        const auto& fn = *ir->kernels.front();
        ASSERT_EQ (2u, fn.loops.size());
        for (const auto& loop : fn.loops)
            EXPECT_EQ (term, fn.blocks[loop.headerBlock + 1].term);

        const auto scalarMath = loopDistBuildIr (source, diagnostics, false, false);
        ASSERT_NE (nullptr, scalarMath) << diagnostics.toString();
        const auto& scalarKernel = *scalarMath->kernels.front();
        const auto* settled = loopDistSettledLoop (scalarKernel);
        ASSERT_NE (nullptr, settled);
        const auto& setup = scalarKernel.blocks[settled->headerBlock - 1].insts;
        EXPECT_TRUE (std::any_of (setup.begin(), setup.end(), [] (const auto& op) { return op.op == YdspIrOp::tanF; }));

        YdspCompiler compiler;
        YdspCompileOptions options;
        options.fastMath = false;
        auto optimized = loopDistCompileGraph (source, compiler, options);
        options.optimizationTier = YdspOptimizationTier::baseline;
        auto baseline = loopDistCompileGraph (source, compiler, options);
        ASSERT_NE (nullptr, optimized);
        ASSERT_NE (nullptr, baseline);
        ASSERT_TRUE (optimized->prepare (48000.0, 257).wasOk());
        ASSERT_TRUE (baseline->prepare (48000.0, 257).wasOk());
        const auto input = loopDistMakeSignal (257);
        std::vector<float> actual (257), reference (257);
        for (const auto [gain, frames] : { std::pair { 0.0f, 17 }, { 0.5f, 1 }, { 0.5f, 257 }, { 0.5f, 31 }, { -0.0f, 9 } })
        {
            optimized->setParameter ("p.gain", gain);
            baseline->setParameter ("p.gain", gain);
            loopDistRunBlock (*optimized, input.data(), actual.data(), frames);
            loopDistRunBlock (*baseline, input.data(), reference.data(), frames);
            EXPECT_EQ (0, std::memcmp (reference.data(), actual.data(), frames * sizeof (float)));
        }
    }
}

TEST (YdspLoopDistributionTests, OppositeMixGainsCanMultiplyEitherSideOfASignal)
{
    const auto source = R"YDSP(
        processor P {
            input stream a, b, c, d;
            output stream left, right;
            process {
                let shared = 0.25 * a + b * 0.125;
                left = shared + c * 0.75 + 0.5 * d;
                right = shared + (-0.75) * c + d * (-0.5);
            }
        }
        graph G {
            input stream a, b, c, d;
            output stream l, r;
            node p = P;
            connection { a -> p.a; b -> p.b; c -> p.c; d -> p.d; p.left -> l; p.right -> r; }
        }
    )YDSP";
    for (bool fastMath : { false, true })
    {
        YdspDiagnostics diagnostics;
        const auto ir = loopDistBuildIr (source, diagnostics, true, fastMath);
        ASSERT_NE (nullptr, ir) << diagnostics.toString();
        const auto& fn = *ir->kernels.front();
        EXPECT_EQ (4, loopDistCountWidenedOp (fn, YdspIrOp::mulF));
        EXPECT_EQ (fastMath ? 1 : 2, loopDistCountWidenedOp (fn, YdspIrOp::subF));
    }
}

TEST (YdspLoopDistributionTests, SettledLinearFeedbackKeepsPhaseAndStateWhenControlsMove)
{
    const auto source = loopDistPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float gain = 0.0;
            state int phase;
            state float previous, error, a, b, c, d;
            process {
                let next = phase + 3;
                phase = next & 15;
                let angle = float (phase) * 0.0625;
                let wave = next > 15 ? angle * (1.0 - gain) + 1.0 : angle;
                let signal = in + wave;
                error = 0.25 * ((previous - gain) + error);
                previous = gain;
                let k = tan (0.01 * pow (10.0, 1.0 + gain + error));
                let u = signal - d * k - c * k - b * k;
                let da = k * (u - a);
                let db = k * (0.5 * (a + da) - b);
                let dc = k * (0.5 * (b + db) - c);
                let dd = k * (0.5 * (c + dc) - d);
                out = d + dd;
                a = a + da * 2.0;
                b = b + db * 2.0;
                c = c + dc * 2.0;
                d = d + dd * 2.0;
            }
        }
    )YDSP");
    YdspDiagnostics diagnostics;
    const auto ir = loopDistBuildIr (source, diagnostics);
    ASSERT_NE (nullptr, ir) << diagnostics.toString();
    const auto& kernel = *ir->kernels.front();
    const auto* settled = loopDistSettledLoop (kernel);
    ASSERT_NE (nullptr, settled);
    const auto& setup = kernel.blocks[settled->headerBlock - 1];
    EXPECT_EQ (YdspIrTerm::branchIf, setup.term);
    EXPECT_EQ (settled->settledFallback, setup.termTarget2);
    EXPECT_GT (loopDistCountWidenedOp (kernel, YdspIrOp::vinterleaveF), 0);

    const auto nonlinear = loopDistBuildIr (source.replace ("d * k", "d * d"), diagnostics);
    ASSERT_NE (nullptr, nonlinear) << diagnostics.toString();
    EXPECT_EQ (0, loopDistCountWidenedOp (*nonlinear->kernels.front(), YdspIrOp::vinterleaveF));

    const auto straight = source.replace ("next > 15 ? angle * (1.0 - gain) + 1.0 : angle", "angle");
    for (const auto& variant : { source, straight })
    {
        const auto reordered = loopDistBuildIr (variant.replace ("a, b, c, d;", "c, a, d, b;"), diagnostics);
        ASSERT_NE (nullptr, reordered) << diagnostics.toString();
        EXPECT_GT (loopDistCountWidenedOp (*reordered->kernels.front(), YdspIrOp::vinterleaveF), 0);
    }

    YdspCompiler compiler;
    YdspCompileOptions options;
    auto optimized = loopDistCompileGraph (source, compiler, options);
    options.optimizationTier = YdspOptimizationTier::baseline;
    auto baseline = loopDistCompileGraph (source, compiler, options);
    ASSERT_NE (nullptr, optimized);
    ASSERT_NE (nullptr, baseline);
    ASSERT_TRUE (optimized->prepare (48000.0, 257).wasOk());
    ASSERT_TRUE (baseline->prepare (48000.0, 257).wasOk());
    const auto input = loopDistMakeSignal (257);
    std::vector<float> actual (257), reference (257);
    for (const auto [gain, frames] : { std::pair { 0.0f, 257 }, { 0.125f, 1 }, { 0.125f, 129 }, { 0.125f, 31 }, { 0.75f, 129 }, { 0.75f, 17 }, { 0.0f, 17 } })
    {
        optimized->setParameter ("p.gain", gain);
        baseline->setParameter ("p.gain", gain);
        loopDistRunBlock (*optimized, input.data(), actual.data(), frames);
        loopDistRunBlock (*baseline, input.data(), reference.data(), frames);
        for (int i = 0; i < frames; ++i)
            EXPECT_NEAR (reference[i], actual[i], 0.00001f) << i;
    }
}

TEST (YdspLoopDistributionTests, SettledFeedbackPacksDenseStateUpdatesWithoutAnIntegratorChain)
{
    const auto source = loopDistPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float gain = 0.0;
            state float previous, error, a, b, c, d;
            process {
                error = 0.25 * ((previous - gain) + error);
                previous = gain;
                let k = tan (0.1 + 0.25 * (gain + error));
                let p = k * a + 0.2 * b - 0.1 * c + 0.05 * d + in;
                let q = 0.1 * a + k * b + 0.3 * c - 0.2 * d;
                let r = 0.4 * a - 0.1 * b + k * c + 0.125 * d;
                let s = 0.2 * a + 0.1 * b - 0.25 * c + k * d;
                out = p + q - r + s;
                a = p; b = q; c = r; d = s;
            }
        }
    )YDSP");
    YdspDiagnostics diagnostics;
    const auto ir = loopDistBuildIr (source, diagnostics);
    ASSERT_NE (nullptr, ir) << diagnostics.toString();
    EXPECT_GT (loopDistCountWidenedOp (*ir->kernels.front(), YdspIrOp::vinterleaveF), 0);

    YdspCompiler compiler;
    auto graph = loopDistCompileGraph (source, compiler);
    YdspCompileOptions options;
    options.optimizationTier = YdspOptimizationTier::baseline;
    auto baseline = loopDistCompileGraph (source, compiler, options);
    ASSERT_NE (nullptr, graph);
    ASSERT_NE (nullptr, baseline);
    ASSERT_TRUE (graph->prepare (48000.0, 129).wasOk());
    ASSERT_TRUE (baseline->prepare (48000.0, 129).wasOk());
    const auto input = loopDistMakeSignal (129);
    std::vector<float> actual (129), reference (129);
    for (const int frames : { 129, 1, 17 })
    {
        loopDistRunBlock (*graph, input.data(), actual.data(), frames);
        loopDistRunBlock (*baseline, input.data(), reference.data(), frames);
        for (int i = 0; i < frames; ++i)
            EXPECT_NEAR (reference[i], actual[i], 1.0e-6f) << i;
    }
}

TEST (YdspLoopDistributionTests, AffineRecurrencesComposeWithIndependentWorkAcrossTails)
{
    for (const auto* inputStage : { "let x = in * in; y = x - prev + pole * y; prev = x;",
                                    "let x = in * in; y = y * pole + x - prev; prev = x;",
                                    "y = in * in + pole * y - 0.125;",
                                    "seed = int32 (int64 (seed) * 1103515245 + 12345); y = pole * y + float (seed) * 0.0000000001;",
                                    "y = pole * y + max (-0.5, min (0.5, in * in + in));" })
    {
        SCOPED_TRACE (inputStage);
        const auto patch = loopDistPatch (R"YDSP(
            processor P {
                input stream in;
                output stream out;
                input parameter float pole = 0.8;
                state float y, prev;
                state int seed;
                process {
                    INPUT_STAGE
                    out = 0.25 * y + 0.125 * in;
                }
            }
        )YDSP").replace ("INPUT_STAGE", inputStage);
        YdspDiagnostics diagnostics;
        const auto ir = loopDistBuildIr (patch, diagnostics);
        ASSERT_NE (nullptr, ir) << diagnostics.toString();
        EXPECT_GT (loopDistCountWidenedOp (*ir->kernels.front(), YdspIrOp::vslideF), 0);
        const auto strict = loopDistBuildIr (patch, diagnostics, true, false);
        ASSERT_NE (nullptr, strict);
        EXPECT_EQ (loopDistCountWidenedOp (*strict->kernels.front(), YdspIrOp::vslideF), 0);

        YdspCompiler compiler;
        YdspCompileOptions options;
        auto optimized = loopDistCompileGraph (patch, compiler, options);
        options.optimizationTier = YdspOptimizationTier::baseline;
        auto baseline = loopDistCompileGraph (patch, compiler, options);
        ASSERT_NE (nullptr, optimized);
        ASSERT_NE (nullptr, baseline);
        ASSERT_TRUE (optimized->prepare (48000.0, 257).wasOk());
        ASSERT_TRUE (baseline->prepare (48000.0, 257).wasOk());
        const auto input = loopDistMakeSignal (257);

        // Compare overlap from identical state: the shifted output feeds back as input.
        auto shifted = input;
        auto expected = input;
        loopDistRunBlock (*baseline, expected.data(), expected.data() + 1, 256);
        loopDistRunBlock (*optimized, shifted.data(), shifted.data() + 1, 256);
        for (int i = 1; i <= 256; ++i)
            EXPECT_NEAR (expected[i], shifted[i], 0.00001f) << i;

        std::vector<float> actual (257), reference (257);
        for (const auto [pole, frames] : { std::pair { 0.8f, 1 }, { -0.5f, 4 }, { 0.9f, 257 }, { 1.0f, 8 }, { 0.0f, 3 }, { 0.75f, 31 }, { 0.995f, 256 } })
        {
            optimized->setParameter ("p.pole", pole);
            baseline->setParameter ("p.pole", pole);
            loopDistRunBlock (*optimized, input.data(), actual.data(), frames);
            loopDistRunBlock (*baseline, input.data(), reference.data(), frames);
            for (int i = 0; i < frames; ++i)
                EXPECT_NEAR (reference[i], actual[i], 0.00001f) << i;
        }
    }
}

TEST (YdspLoopDistributionTests, IndependentDelayAndWrappingCounterDoNotNeedAFilter)
{
    for (const auto* stage : { "let x = in * in; out = 0.25 * (x + prev) - in; prev = x;",
                               "seed = int32 (7 + int64 (seed) * 1664525); out = in + float (seed) * 0.0000000001;" })
    {
        SCOPED_TRACE (stage);
        const auto patch = loopDistPatch (R"YDSP(
            processor P {
                input stream in;
                output stream out;
                state float prev;
                state int seed;
                process { STAGE }
            }
        )YDSP").replace ("STAGE", stage);
        YdspDiagnostics diagnostics;
        const auto ir = loopDistBuildIr (patch, diagnostics);
        ASSERT_NE (nullptr, ir) << diagnostics.toString();
        EXPECT_GT (loopDistCountWidenedOp (*ir->kernels.front(), YdspIrOp::loadInput), 0);
        YdspCompiler compiler;
        auto graph = loopDistCompileGraph (patch, compiler);
        YdspCompileOptions options;
        options.optimizationTier = YdspOptimizationTier::baseline;
        auto baseline = loopDistCompileGraph (patch, compiler, options);
        ASSERT_NE (nullptr, graph);
        ASSERT_NE (nullptr, baseline);
        ASSERT_TRUE (graph->prepare (48000.0, 65).wasOk());
        ASSERT_TRUE (baseline->prepare (48000.0, 65).wasOk());
        const auto input = loopDistMakeSignal (65);
        std::vector<float> actual (65), reference (65);
        for (int frames : { 5, 64, 3, 65 })
        {
            loopDistRunBlock (*graph, input.data(), actual.data(), frames);
            loopDistRunBlock (*baseline, input.data(), reference.data(), frames);
            for (int i = 0; i < frames; ++i)
                EXPECT_NEAR (reference[i], actual[i], 1e-6f);
        }
    }
}

TEST (YdspLoopDistributionTests, SaturatingIntegerUpdatesCannotSkipSteps)
{
    const auto patch = loopDistPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state int seed;
            state float y;
            process {
                seed = seed * 1103515245 + 12345;
                y = float (seed) * 0.0000000001 + y * 0.8;
                out = y;
            }
        }
    )YDSP");
    YdspDiagnostics diagnostics;
    const auto ir = loopDistBuildIr (patch, diagnostics);
    ASSERT_NE (nullptr, ir) << diagnostics.toString();
    EXPECT_EQ (0, loopDistCountWidenedOp (*ir->kernels.front(), YdspIrOp::vslideF));
    EXPECT_EQ (0, loopDistCountWidenedOp (*ir->kernels.front(), YdspIrOp::mulI));
}

TEST (YdspLoopDistributionTests, SingleControlStaysVectorizedWhileItMoves)
{
    const auto source = loopDistPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float cutoff = 0.0;
            state float previous, error, z;
            process {
                error = 0.99 * ((previous - cutoff) + error);
                previous = cutoff;
                z = z + tan (0.1 + cutoff + error) * (in - z);
                out = z;
            }
        }
    )YDSP");
    YdspDiagnostics diagnostics;
    const auto ir = loopDistBuildIr (source, diagnostics, true, false);
    ASSERT_NE (nullptr, ir) << diagnostics.toString();
    const auto& fn = *ir->kernels.front();
    EXPECT_GT (loopDistCountWidenedOp (fn, YdspIrOp::tanF), 0);
    for (const auto& loop : fn.loops)
        EXPECT_LT (loop.settledFallback, 0);
}

TEST (YdspLoopDistributionTests, MovingGainCanWidenWithoutLosingTheSettledLoop)
{
    const auto source = loopDistPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float gain = 0.0, bias = 0.0;
            state float lastGain, gainError, lastBias, biasError, z;
            process {
                gainError = 0.5 * ((lastGain - gain) + gainError);
                lastGain = gain;
                biasError = 0.75 * ((lastBias - bias) + biasError);
                lastBias = bias;
                let x = min (1.0, bias + in * pow (10.0, 2.0 * (gain + gainError)) + biasError);
                z = 0.25 * z + x;
                out = z + 0.125 * in;
            }
        }
    )YDSP");
    const auto input = loopDistMakeSignal (513);
    std::vector<float> reference (513);
    for (const bool fastMath : { false, true })
    {
        SCOPED_TRACE (fastMath);
        YdspDiagnostics diagnostics;
        const auto ir = loopDistBuildIr (source, diagnostics, true, fastMath);
        ASSERT_NE (nullptr, ir) << diagnostics.toString();
        const auto& fn = *ir->kernels.front();
        if (! fastMath)
            EXPECT_GT (loopDistCountWidenedOp (fn, YdspIrOp::powF), 0);
        EXPECT_GT (loopDistCountWidenedOp (fn, YdspIrOp::loadInput), 0);
        EXPECT_GT (loopDistCountWidenedOp (fn, YdspIrOp::minF), 0);
        const auto* settled = loopDistSettledLoop (fn);
        ASSERT_NE (nullptr, settled);
        EXPECT_EQ (fn.blocks.front().termTarget2, settled->settledFallback);

        const auto wide = loopDistBuildIr (source, diagnostics, true, fastMath, true, false, 8);
        ASSERT_NE (nullptr, wide) << diagnostics.toString();
        EXPECT_EQ (fastMath ? 8 : 4, wide->kernels.front()->vectorWidth);
        EXPECT_GT (loopDistCountWidenedOp (*wide->kernels.front(), YdspIrOp::minF), 0);

        YdspCompiler compiler;
        YdspCompileOptions options;
        options.fastMath = fastMath;
        auto optimized = loopDistCompileGraph (source, compiler, options);
        options.fastMath = false;
        options.optimizationTier = YdspOptimizationTier::baseline;
        auto baseline = loopDistCompileGraph (source, compiler, options);
        ASSERT_NE (nullptr, optimized);
        ASSERT_NE (nullptr, baseline);
        ASSERT_TRUE (optimized->prepare (48000.0, 513).wasOk());
        ASSERT_TRUE (baseline->prepare (48000.0, 513).wasOk());
        for (const auto [gain, bias, frames] : { std::tuple { 0.0f, 0.0f, 64 }, { 0.125f, 0.25f, 1 }, { 0.125f, 0.25f, 63 },
                                                { 0.125f, 0.25f, 513 }, { 0.125f, 0.25f, 65 }, { -0.25f, 0.25f, 128 } })
        {
            for (auto* graph : { optimized.get(), baseline.get() })
            {
                graph->setParameter ("p.gain", gain);
                graph->setParameter ("p.bias", bias);
            }
            auto actual = input;
            loopDistRunBlock (*optimized, actual.data(), actual.data(), frames);
            loopDistRunBlock (*baseline, input.data(), reference.data(), frames);
            for (int i = 0; i < frames; ++i)
                EXPECT_NEAR (reference[i], actual[i], 5.0e-7f) << frames << " frames, sample " << i;
        }
    }
}

TEST (YdspLoopDistributionTests, TilesThreeMovingControlsBeforeFeedback)
{
    const auto source = loopDistPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float a = 0.0, b = 0.25, c = 0.5;
            state float p, q, r, z;
            process {
                let u = p + a; p = a;
                let v = q + b; q = b;
                let w = r + c; r = c;
                let gain = atan2 (sin (u) + v, 2.0 + cos (w));
                z = 0.25 * z + in * gain;
                out = z;
            }
        }
    )YDSP");
    YdspDiagnostics diagnostics;
    const auto ir = loopDistBuildIr (source, diagnostics, true, false);
    ASSERT_NE (nullptr, ir) << diagnostics.toString();
    const auto& fn = *ir->kernels.front();
    EXPECT_GT (loopDistCountWidenedOp (fn, YdspIrOp::atan2F), 0);
    EXPECT_LE (fn.float32ArrayElements, 256);

    YdspCompiler compiler;
    YdspCompileOptions options;
    options.fastMath = false;
    auto graph = loopDistCompileGraph (source, compiler, options);
    ASSERT_NE (nullptr, graph);
    ASSERT_TRUE (graph->prepare (48000.0, 65).wasOk());
    const auto input = loopDistMakeSignal (65);
    float p = 0, q = 0, r = 0, z = 0;
    for (const auto [a, frames] : { std::pair { 0.5f, 65 }, { 0.5f, 32 }, { -0.25f, 31 }, { 0.125f, 32 } })
    {
        graph->setParameter ("p.a", a);
        auto actual = input;
        loopDistRunBlock (*graph, actual.data(), actual.data(), frames);
        for (int i = 0; i < frames; ++i)
        {
            const float gain = std::atan2 (std::sin (p + a) + (q + 0.25f), 2.0f + std::cos (r + 0.5f));
            p = a;
            q = 0.25f;
            r = 0.5f;
            z = 0.25f * z + input[i] * gain;
            EXPECT_NEAR (z, actual[i], 1.0e-6f) << i;
        }
    }
}

TEST (YdspLoopDistributionTests, MovingControlBankFitsTheScratchBudgetAndRespectsOverlap)
{
    const auto source = loopDistPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float a = 0.0, b = 0.1, c = 0.2, d = 0.3, f = 0.4;
            state float p, q, r, s, t;
            process {
                let u = p + a; p = a;
                let v = q + b; q = b;
                let w = r + c; r = c;
                let x = s + d; s = d;
                let y = t + f; t = f;
                out = 0.25 * in + sin (u) + cos (u) + sin (v) + cos (v) + sin (w) + cos (w)
                    + sin (x) + cos (x) + sin (y) + cos (y);
            }
        }
    )YDSP");
    YdspDiagnostics diagnostics;
    const auto ir = loopDistBuildIr (source, diagnostics, true, false);
    ASSERT_NE (nullptr, ir) << diagnostics.toString();
    const auto& fn = *ir->kernels.front();
    EXPECT_GT (fn.float32ArrayElements, 0);
    EXPECT_LE (fn.float32ArrayElements, 256);
    EXPECT_GT (loopDistCountWidenedOp (fn, YdspIrOp::sinF), 0);

    YdspCompiler compiler;
    YdspCompileOptions options;
    options.fastMath = false;
    auto optimized = loopDistCompileGraph (source, compiler, options);
    options.optimizationTier = YdspOptimizationTier::baseline;
    auto baseline = loopDistCompileGraph (source, compiler, options);
    ASSERT_NE (nullptr, optimized);
    ASSERT_NE (nullptr, baseline);
    ASSERT_TRUE (optimized->prepare (48000.0, 65).wasOk());
    ASSERT_TRUE (baseline->prepare (48000.0, 65).wasOk());
    for (const auto [target, offset] : { std::pair { 0.5f, 0 }, { 0.5f, 1 }, { -0.25f, 1 }, { -0.25f, 0 } })
    {
        auto actual = loopDistMakeSignal (66);
        auto reference = actual;
        optimized->setParameter ("p.a", target);
        baseline->setParameter ("p.a", target);
        loopDistRunBlock (*optimized, actual.data(), actual.data() + offset, 65);
        loopDistRunBlock (*baseline, reference.data(), reference.data() + offset, 65);
        for (int i = offset; i < 65 + offset; ++i)
            EXPECT_NEAR (reference[i], actual[i], 2.0e-6f) << i;
    }
}

TEST (YdspLoopDistributionTests, SettledControlsResumeSmoothingOnParameterChanges)
{
    const auto source = loopDistPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float gain = 0.0;
            input parameter float bias = 0.0;
            state float gx, ge, bx, be, previous, y;
            process {
                ge = 0.5 * ((gx - gain) + ge);
                gx = gain;
                be = 0.25 * ((bx - bias) + be);
                bx = bias;
                let x = (gain + ge) * in + (bias + be);
                y = 0.875 * y + x - previous;
                previous = x;
                out = y;
            }
        }
    )YDSP");
    YdspDiagnostics diagnostics;
    auto ir = loopDistBuildIr (source, diagnostics);
    ASSERT_NE (nullptr, ir) << diagnostics.toString();
    ASSERT_EQ (2u, ir->kernels.front()->loops.size());
    const auto strict = loopDistBuildIr (source, diagnostics, true, false);
    ASSERT_NE (nullptr, strict) << diagnostics.toString();
    EXPECT_EQ (2u, strict->kernels.front()->loops.size());
    YdspCompiler compiler;
    auto graph = loopDistCompileGraph (source, compiler);
    ASSERT_NE (nullptr, graph);
    graph->prepare (48000.0, 257);
    YdspCompileOptions options;
    options.fastMath = false;
    auto optimized = loopDistCompileGraph (source, compiler, options);
    options.optimizationTier = YdspOptimizationTier::baseline;
    auto baseline = loopDistCompileGraph (source, compiler, options);
    ASSERT_NE (nullptr, optimized);
    ASSERT_NE (nullptr, baseline);
    ASSERT_TRUE (optimized->prepare (48000.0, 257).wasOk());
    ASSERT_TRUE (baseline->prepare (48000.0, 257).wasOk());
    std::vector<float> actual (257), reference (257);
    const auto input = loopDistMakeSignal (257);
    std::vector<float> output (257);
    float gx = 0, ge = 0, bx = 0, be = 0, previous = 0;
    double y = 0;
    for (const auto [gain, bias, frames] : { std::tuple { 0.0f, 0.0f, 17 }, { 1.0f, 0.5f, 1 },
                                            { 1.0f, 0.5f, 257 }, { 1.0f, 0.5f, 31 }, { 0.25f, 0.5f, 9 } })
    {
        for (auto* target : { graph.get(), optimized.get(), baseline.get() })
        {
            target->setParameter ("p.gain", gain);
            target->setParameter ("p.bias", bias);
        }
        loopDistRunBlock (*optimized, input.data(), actual.data(), frames);
        loopDistRunBlock (*baseline, input.data(), reference.data(), frames);
        EXPECT_EQ (0, std::memcmp (actual.data(), reference.data(), frames * sizeof (float)));
        loopDistRunBlock (*graph, input.data(), output.data(), frames);
        for (int i = 0; i < frames; ++i)
        {
            ge = 0.5f * ((gx - gain) + ge);
            be = 0.25f * ((bx - bias) + be);
            gx = gain;
            bx = bias;
            const float x = (gain + ge) * input[i] + (bias + be);
            y = 0.875 * y + x - previous;
            previous = x;
            EXPECT_NEAR (y, output[i], 1e-6) << i;
        }
    }
}

TEST (YdspLoopDistributionTests, RoundedCoefficientsKeepAdvancingTheResidual)
{
    const auto source = loopDistPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float target = 0.0, pole = 0.5, level = 0.0;
            state float last, residual, previous, error;
            process {
                residual = pole * (residual + (last - target));
                last = target;
                error = ((previous - level) + error) * 0.5;
                previous = level;
                let angle = 1.0 + 0.25 * (target + residual);
                let gain = sin (angle) + cos (level - error);
                out = in * gain + residual;
            }
        }
    )YDSP");
    auto input = loopDistMakeSignal (65);
    input.front() = 0.0f; // Expose the residual exactly at each block boundary.
    for (const bool fastMath : { false, true })
    {
        SCOPED_TRACE (fastMath);
        YdspDiagnostics diagnostics;
        const auto ir = loopDistBuildIr (source, diagnostics, false, fastMath, true, false, 4, YdspOptimizationTier::aggressive);
        ASSERT_NE (nullptr, ir) << diagnostics.toString();
        const auto& fn = *ir->kernels.front();
        ASSERT_TRUE (YdspOptimizer::verifyIr (fn).wasOk());
        const auto* settled = loopDistSettledLoop (fn);
        ASSERT_NE (nullptr, settled);
        const auto& entry = fn.blocks.front().insts;
        EXPECT_TRUE (std::any_of (entry.begin(), entry.end(), [] (const auto& op) { return op.op == YdspIrOp::orB; }));
        if (! fastMath)
        {
            const auto& setup = fn.blocks[settled->headerBlock - 1].insts;
            EXPECT_TRUE (std::any_of (setup.begin(), setup.end(), [] (const auto& op) { return op.op == YdspIrOp::sinF; }));
        }
        const auto& body = fn.blocks[settled->headerBlock + 1].insts;
        EXPECT_TRUE (std::any_of (body.begin(), body.end(), [] (const auto& op) { return op.op == YdspIrOp::mulF && op.keepsOrder; }));

        YdspCompiler compiler;
        YdspCompileOptions options;
        options.fastMath = fastMath;
        options.optimizationTier = YdspOptimizationTier::aggressive;
        auto graph = loopDistCompileGraph (source, compiler, options);
        ASSERT_NE (nullptr, graph);
        ASSERT_TRUE (graph->prepare (48000.0, 65).wasOk());
        std::vector<float> output (65);
        float last = 0, residual = 0, previous = 0, error = 0;
        // The rounded angle is stable after 28 samples. Amplify the remaining
        // error again to expose a skipped update or an unsafe growing pole.
        for (const auto [target, pole, frames] : { std::tuple { 0.5f, 0.5f, 28 }, { 0.5f, 0.5f, 7 },
                                                 { 0.5f, 2.0f, 26 }, { -0.25f, -0.5f, 1 }, { -0.25f, -0.5f, 31 },
                                                 { 0.0f, 0.5f, 29 }, { 0.0f, 0.5f, 65 } })
        {
            graph->setParameter ("p.target", target);
            graph->setParameter ("p.pole", pole);
            graph->setParameter ("p.level", 0.25f);
            loopDistRunBlock (*graph, input.data(), output.data(), frames);
            for (int i = 0; i < frames; ++i)
            {
                residual = pole * (residual + (last - target));
                last = target;
                error = ((previous - 0.25f) + error) * 0.5f;
                previous = 0.25f;
                const float angle = 1.0f + 0.25f * (target + residual);
                const float gain = std::sin (angle) + std::cos (0.25f - error);
                if (i == 0)
                    EXPECT_EQ (residual, output[i]);
                else
                    EXPECT_NEAR (input[i] * gain + residual, output[i], 1.0e-6f) << i;
            }
        }
    }
}

TEST (YdspLoopDistributionTests, EqualEndpointsDoNotProveANonlinearControlIsConstant)
{
    const auto source = loopDistPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float target = 0.0, gain = 0.0;
            state float last, previous, residual = 1.0;
            process {
                residual = 0.5 * ((last - target) + residual);
                last = target;
                let u = residual * (0.5 - residual);
                out = in + sin (u) + previous;
                previous = gain;
            }
        }
    )YDSP");
    YdspCompiler compiler;
    YdspCompileOptions options;
    options.fastMath = false;
    options.optimizationTier = YdspOptimizationTier::aggressive;
    auto graph = loopDistCompileGraph (source, compiler, options);
    ASSERT_NE (nullptr, graph);
    ASSERT_TRUE (graph->prepare (48000.0, 3).wasOk());
    const float input[3] {};
    float output[3] {};
    loopDistRunBlock (*graph, input, output, 3);
    EXPECT_EQ (0.0f, output[0]);
    EXPECT_NEAR (std::sin (0.0625f), output[1], 1.0e-7f);
    EXPECT_NEAR (std::sin (0.046875f), output[2], 1.0e-7f);
}

TEST (YdspLoopDistributionTests, SettledAnglesKeepTableReadsAndIntegerPhaseInSampleOrder)
{
    const auto source = loopDistPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float angle = 0.0, gain = 0.0;
            state float previous, delta, lastGain, error;
            state float table[4];
            state int phase;
            init { for i in 0..4 { table[i] = float (i); } }
            process {
                delta = 0.5 * (delta + (previous - angle));
                previous = angle;
                error = 0.5 * (error + (lastGain - gain));
                lastGain = gain;
                let a = angle + delta;
                out = in * cos (a) + table[phase] * sin (a) + (gain + error);
                phase = (phase + 1) & 3;
            }
        }
    )YDSP");
    YdspDiagnostics diagnostics;
    const auto ir = loopDistBuildIr (source, diagnostics);
    ASSERT_NE (nullptr, ir) << diagnostics.toString();
    ASSERT_EQ (2u, ir->kernels.front()->loops.size());
    YdspCompiler compiler;
    auto graph = loopDistCompileGraph (source, compiler);
    ASSERT_NE (nullptr, graph);
    graph->prepare (48000.0, 257);
    graph->setParameter ("p.angle", 0.5f);
    const auto input = loopDistMakeSignal (257);
    std::vector<float> output (257);
    int sample = 0;
    for (int frames : { 257, 13, 31 })
    {
        loopDistRunBlock (*graph, input.data(), output.data(), frames);
        for (int i = 0; i < frames; ++i, ++sample)
        {
            const double angle = 0.5 - std::ldexp (0.5, -sample - 1);
            EXPECT_NEAR (input[i] * std::cos (angle) + (sample & 3) * std::sin (angle), output[i], 2e-6) << sample;
        }
    }
}

TEST (YdspLoopDistributionTests, PairedSineVectorsKeepThePhaseOfEveryPartial)
{
    for (int count : { 18, 22 })
    {
        const auto source = loopDistPatch (R"YDSP(
            processor P {
                input stream in;
                output stream out;
                state float phase[N], rate[N];
                init { for i in 0..N { rate[i] = float (i + 1) / 32.0; } }
                process {
                    float sum = 0.0;
                    for i in 0..N {
                        float p = phase[i] + rate[i] * in;
                        p -= floor (p);
                        phase[i] = p;
                        sum += sin (2.0 * pi * p);
                    }
                    out = sum;
                }
            }
        )YDSP").replace ("N", String (count));
        const auto input = loopDistMakeSignal (65);
        for (bool fastMath : { false, true })
        {
            YdspDiagnostics diagnostics;
            const auto ir = loopDistBuildIr (source, diagnostics, true, fastMath, true, fastMath);
            ASSERT_NE (nullptr, ir) << diagnostics.toString();
            EXPECT_EQ (count == 18 ? 2 : 1, loopDistCountWidenedOp (*ir->kernels.front(), YdspIrOp::floorF));

            YdspCompiler compiler;
            YdspCompileOptions options;
            options.fastMath = fastMath;
            auto graph = loopDistCompileGraph (source, compiler, options);
            options.optimizationTier = YdspOptimizationTier::baseline;
            auto baseline = loopDistCompileGraph (source, compiler, options);
            ASSERT_NE (nullptr, graph);
            ASSERT_NE (nullptr, baseline);
            ASSERT_TRUE (graph->prepare (48000.0, 65).wasOk());
            ASSERT_TRUE (baseline->prepare (48000.0, 65).wasOk());
            float actual[65], expected[65];
            for (int frames : { 65, 3, 17 })
            {
                loopDistRunBlock (*graph, input.data(), actual, frames);
                loopDistRunBlock (*baseline, input.data(), expected, frames);
                for (int i = 0; i < frames; ++i)
                    EXPECT_NEAR (expected[i], actual[i], 5.0e-6f) << count << ", " << fastMath << ", " << i;
            }
        }
    }
}

TEST (YdspLoopDistributionTests, PackedFirKeepsTapOrderAcrossWrapsAndReset)
{
    const auto source = loopDistPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float weights[32], history[32];
            state int cursor;
            init {
                for k in 0..32 { weights[k] = float (k - 13) / 32.0; }
            }
            process {
                history[cursor] = in;
                float sum = 0.0;
                for k in 0..32 { sum += weights[k] * history[(cursor - k) & 31]; }
                cursor = (cursor + 1) & 31;
                out = sum;
            }
        }
    )YDSP");
    for (const bool initialized : { false, true })
    {
        const auto patch = initialized ? source.replace ("init {", "init { history[7] = 1.0;") : source;

        for (const bool packedFma : { false, true })
        {
            YdspDiagnostics diagnostics;

            // Eight for one sample, and one per tap but the newest for four samples at once.
            const auto ir = loopDistBuildIr (patch, diagnostics, true, true, packedFma, true);
            ASSERT_NE (nullptr, ir) << diagnostics.toString();
            EXPECT_EQ (initialized ? 0 : 8 + 31, loopDistCountWidenedOp (*ir->kernels.front(), YdspIrOp::loadStateArrayF));

            const auto strict = loopDistBuildIr (patch, diagnostics, true, false, packedFma);
            ASSERT_NE (nullptr, strict) << diagnostics.toString();
            EXPECT_EQ (initialized ? 0 : 32, loopDistCountWidenedOp (*strict->kernels.front(), YdspIrOp::addF));
        }
    }

    YdspCompiler compiler;
    auto graph = loopDistCompileGraph (source, compiler);
    ASSERT_NE (nullptr, graph);
    ASSERT_TRUE (graph->prepare (48000.0, 65).wasOk());
    YdspCompileOptions options;
    options.fastMath = false;
    auto strict = loopDistCompileGraph (source, compiler, options);
    ASSERT_NE (nullptr, strict);
    ASSERT_TRUE (strict->prepare (48000.0, 65).wasOk());
    const auto input = loopDistMakeSignal (128);
    float output[65] {}, ordered[65] {};
    for (int pass = 0; pass < 2; ++pass)
    {
        graph->reset();
        strict->reset();
        int time = 0;
        for (int frames : { 65, 1, 30, 2, 13 })
        {
            loopDistRunBlock (*graph, input.data() + time, output, frames);
            loopDistRunBlock (*strict, input.data() + time, ordered, frames);
            for (int i = 0; i < frames; ++i, ++time)
            {
                double expected = 0.0;
                float serial = 0.0f;
                for (int k = 0; k < 32 && k <= time; ++k)
                {
                    expected += (k - 13) / 32.0 * input[time - k];
                    const volatile float product = (k - 13) / 32.0f * input[time - k];
                    serial += product;
                }
                EXPECT_EQ (std::bit_cast<uint32> (serial), std::bit_cast<uint32> (ordered[i])) << time;
                EXPECT_NEAR (expected, output[i], 2.0e-6) << time;
            }
        }
    }

    options.optimizationTier = YdspOptimizationTier::baseline;
    auto reference = loopDistCompileGraph (source, compiler, options);
    ASSERT_NE (nullptr, reference);
    ASSERT_TRUE (reference->prepare (48000.0, 65).wasOk());
    for (int offset : { 0, 1, 3, 4, -1 })
    {
        reference->reset();
        strict->reset();
        graph->reset();
        auto expected = input, actual = input, fast = input;
        for (int frames : { 31, 65, 4, 3 })
        {
            loopDistRunBlock (*reference, expected.data() + 4, expected.data() + 4 + offset, frames);
            loopDistRunBlock (*strict, actual.data() + 4, actual.data() + 4 + offset, frames);
            loopDistRunBlock (*graph, fast.data() + 4, fast.data() + 4 + offset, frames);
            EXPECT_EQ (0, std::memcmp (expected.data(), actual.data(), actual.size() * sizeof (float))) << offset << ", " << frames;

            // An output written ahead of the input feeds the filter back into itself, so the samples grow.
            float peak = 1.0f;
            for (const float sample : expected)
                peak = jmax (peak, std::abs (sample));
            for (size_t i = 0; i < fast.size(); ++i)
                ASSERT_NEAR (expected[i], fast[i], 1.0e-5f * peak) << offset << ", " << frames << ", " << i;
        }
    }
}

TEST (YdspLoopDistributionTests, DelayedMixPreservesShiftedBuffersAcrossCoefficientChanges)
{
    const auto patch = loopDistPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float k0 = 24.0, k1 = 25.0, k2 = 26.0, k3 = 27.0;
            input parameter float a0 = 0.5, a1 = 0.5, a2 = 0.5, a3 = 0.5;
            input parameter float b0 = 0.25, b1 = 0.25, b2 = 0.25, b3 = 0.25;
            state float a[128], b[128], c[128], d[128];
            state float p, q, r, s;
            state int w;
            process {
                let x = in;
                a[w] = a0 * x + b0 * p;
                let u = a[(w - int (k0)) & 127];
                b[w] = a1 * x + b1 * p;
                let v = b[(w - int (k1)) & 127];
                c[w] = a2 * x + b2 * p;
                let z = c[(w - int (k2)) & 127];
                d[w] = a3 * x + b3 * p;
                let t = d[(w - int (k3)) & 127];
                p = u; q = v; r = z; s = t;
                out = u + v + z + t;
                w += 1; if (w >= 128) { w = 0; }
            }
        }
    )YDSP");
    for (const bool fastMath : { false, true })
    {
        for (const bool packedFma : { false, true })
        {
            YdspDiagnostics diagnostics;
            const auto ir = loopDistBuildIr (patch, diagnostics, true, fastMath, packedFma);
            ASSERT_NE (nullptr, ir) << diagnostics.toString();
            EXPECT_EQ (3u, ir->kernels.front()->loops.size());
            const auto& entry = ir->kernels.front()->blocks.front().insts;
            for (const auto op : { YdspIrOp::loadInputAddress, YdspIrOp::loadOutputAddress })
                EXPECT_TRUE (std::any_of (entry.begin(), entry.end(), [op] (const auto& inst) { return inst.op == op; }));
        }
    }
    YdspCompiler compiler;
    auto graph = loopDistCompileGraph (patch, compiler);
    ASSERT_NE (nullptr, graph);
    ASSERT_TRUE (graph->prepare (48000.0, 16).wasOk());
    YdspCompileOptions options;
    options.fastMath = false;
    auto ordered = loopDistCompileGraph (patch, compiler, options);
    ASSERT_NE (nullptr, ordered);
    ASSERT_TRUE (ordered->prepare (48000.0, 16).wasOk());
    constexpr int padding = 4;
    const auto signal = loopDistMakeSignal (2 * 16 + padding);
    float history[4][128] {}, previous = 0;
    int w = 0;
    for (const float gain : { 0.5f, 0.125f, 0.5f })
    {
        graph->setParameter ("p.a2", gain);
        ordered->setParameter ("p.a2", gain);
        for (const auto [frames, shift] : { std::pair { 16, 1 }, { 16, 0 }, { 7, 16 }, { 16, 3 }, { 16, -1 }, { 16, 4 }, { 16, 16 } })
        {
            SCOPED_TRACE (shift);
            auto expected = signal, actual = signal, strictSamples = signal;
            auto* input = expected.data() + padding;
            loopDistRunBlock (*graph, actual.data() + padding, actual.data() + padding + shift, frames);
            loopDistRunBlock (*ordered, strictSamples.data() + padding, strictSamples.data() + padding + shift, frames);
            for (int i = 0; i < frames; ++i)
            {
                float sum = 0;
                for (int j = 0; j < 4; ++j)
                {
                    history[j][w] = (j == 2 ? gain : 0.5f) * input[i] + 0.25f * previous;
                    sum += history[j][(w - 24 - j) & 127];
                }
                previous = history[0][(w - 24) & 127];
                input[i + shift] = sum;
                EXPECT_NEAR (sum, actual[padding + i + shift], 0.000002f);
                w = (w + 1) & 127;
            }
            EXPECT_EQ (expected, strictSamples);
        }
    }
}

TEST (YdspLoopDistributionTests, DelayedMixHandlesChangingDelaysWrapsAndShortFeedback)
{
    const auto patch = loopDistPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float tap0 = 23.0, tap1 = 23.0, tap2 = 23.0, tap3 = 23.0;
            state float a[128], b[128], c[128], d[128];
            state float p, q, r, s;
            state int w;
            process {
                let k0 = int (min (127.0, max (0.0, tap0)));
                let k1 = int (min (127.0, max (0.0, tap1)));
                let k2 = int (min (127.0, max (0.0, tap2)));
                let k3 = int (min (127.0, max (0.0, tap3)));
                let x = in;
                a[w] = x + 0.5 * s;
                let u = a[(w - k0) & 127];
                b[w] = x + 0.25 * p;
                let v = b[(w - k1) & 127];
                c[w] = x + 0.125 * q;
                let z = c[(w - k2) & 127];
                d[w] = x + 0.375 * r;
                let t = d[(w - k3) & 127];
                p = u; q = v; r = z; s = t;
                out = u + v + z + t;
                w += 1; if (w >= 128) { w = 0; }
            }
        }
    )YDSP");
    YdspDiagnostics diagnostics;
    const auto ir = loopDistBuildIr (patch, diagnostics, true, true, true);
    ASSERT_NE (nullptr, ir) << diagnostics.toString();
    EXPECT_GT (ir->kernels.front()->loops.size(), 1u);

    YdspCompiler compiler;
    auto graph = loopDistCompileGraph (patch, compiler);
    ASSERT_NE (nullptr, graph);
    ASSERT_TRUE (graph->prepare (48000.0, 64).wasOk());
    const auto input = loopDistMakeSignal (64);
    std::vector<float> output (64);
    float history[4][128] {};
    float previous[4] {};
    const float gain[] { 0.5f, 0.25f, 0.125f, 0.375f };
    int w = 0;
    for (const int delay : { 23, 37, 0, 1, 127, 48 })
    {
        for (int j = 0; j < 4; ++j)
            graph->setParameter ("p.tap" + String (j), static_cast<float> ((delay + j) & 127));
        for (const int frames : { 16, 16, 7, 32, 17, 64 })
        {
            loopDistRunBlock (*graph, input.data(), output.data(), frames);
            for (int i = 0; i < frames; ++i)
            {
                for (int j = 0; j < 4; ++j)
                    history[j][w] = std::fma (gain[j], previous[(j + 3) % 4], input[i]);
                float sum = 0.0f;
                for (int j = 0; j < 4; ++j)
                {
                    previous[j] = history[j][(w - delay - j) & 127];
                    sum += previous[j];
                }
                EXPECT_NEAR (sum, output[i], 0.000002f) << delay << ", " << w;
                w = (w + 1) & 127;
            }
        }
    }
}

TEST (YdspLoopDistributionTests, OnlyBinaryIntegerGatesReplaceMultiplication)
{
    for (int enabled : { 1, 2 })
    {
        const auto patch = loopDistPatch (String (R"YDSP(
            processor P {
                input stream in;
                output stream out;
                process {
                    let gate = select (in < 0.0, ENABLED, 0);
                    out = float (int (in) * gate);
                }
            }
        )YDSP").replace ("ENABLED", String (enabled)));
        YdspDiagnostics diagnostics;
        auto ir = loopDistBuildIr (patch, diagnostics, true, false);
        ASSERT_NE (nullptr, ir) << diagnostics.toString();
        int products = 0;
        for (const auto& block : ir->kernels.front()->blocks)
            for (const auto& op : block.insts)
                products += op.op == YdspIrOp::mulI;
        EXPECT_EQ (enabled == 1, products == 0);

        YdspCompiler compiler;
        YdspCompileOptions options;
        options.fastMath = false;
        auto graph = loopDistCompileGraph (patch, compiler, options);
        ASSERT_NE (nullptr, graph);
        ASSERT_TRUE (graph->prepare (48000.0, 16).wasOk());
        const float input[] { -9, 7, 0, -1, -2147483648.0f };
        float output[std::size (input)] {};
        loopDistRunBlock (*graph, input, output, static_cast<int> (std::size (input)));
        for (size_t i = 0; i < std::size (input); ++i)
            EXPECT_EQ (std::max (-2147483648.0f, std::min (input[i], 0.0f) * enabled), output[i]);
    }
}

TEST (YdspLoopDistributionTests, HeldCounterSelectsFloorEvenAtIntegerMinimum)
{
    const auto patch = loopDistPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float minimum = -7.0;
            process {
                let held = max (int (minimum), int (in) - 1);
                out = float (held);
            }
        }
    )YDSP");
    YdspCompiler compiler;
    auto graph = loopDistCompileGraph (patch, compiler);
    ASSERT_NE (nullptr, graph);
    ASSERT_TRUE (graph->prepare (48000.0, 16).wasOk());
    const float input[] { -2147483648.0f, -9, -7, -6, -5, 0, 13, -2147483648.0f, 2 };
    float output[std::size (input)] {};
    loopDistRunBlock (*graph, input, output, static_cast<int> (std::size (input)));
    for (size_t i = 0; i < std::size (input); ++i)
        EXPECT_EQ (std::max (-7.0f, input[i] - 1.0f), output[i]) << i;
}

TEST (YdspLoopDistributionTests, CascadeSharesOnlyIdenticalClearedHistories)
{
    const auto patch = loopDistPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float priorIn[4], priorOut[4];
            process block {
                for n in 0..blockSize {
                    float x = in[n];
                    for k in 0..4 {
                        let y = x + 0.25 * priorIn[k] - 0.125 * priorOut[k];
                        priorIn[k] = x;
                        priorOut[k] = y;
                        x = y;
                    }
                    out[n] = x;
                }
            }
        }
    )YDSP");
    YdspDiagnostics diagnostics;
    for (const bool fastMath : { false, true })
    {
        const auto ir = loopDistBuildIr (patch, diagnostics, true, fastMath);
        ASSERT_NE (nullptr, ir) << diagnostics.toString();
        int stores = 0;
        for (const auto& block : ir->kernels.front()->blocks)
            for (const auto& op : block.insts)
                if (op.op == YdspIrOp::storeStateArrayF)
                    stores += ir->kernels.front()->laneCountOf (op.b);
        EXPECT_EQ (5, stores);
    }

    YdspCompiler compiler;
    auto graph = loopDistCompileGraph (patch, compiler);
    ASSERT_NE (nullptr, graph);
    ASSERT_TRUE (graph->prepare (48000.0, 64).wasOk());
    const auto input = loopDistMakeSignal (64);
    std::vector<float> output (64);
    float priorIn[4] {}, priorOut[4] {};
    for (int frames : { 17, 1, 64, 3 })
    {
        loopDistRunBlock (*graph, input.data(), output.data(), frames);
        for (int i = 0; i < frames; ++i)
        {
            float x = input[i];
            for (int k = 0; k < 4; ++k)
            {
                const float y = x + 0.25f * priorIn[k] - 0.125f * priorOut[k];
                priorIn[k] = x;
                priorOut[k] = y;
                x = y;
            }
            EXPECT_NEAR (x, output[i], 1e-6f) << i;
        }
    }
}

TEST (YdspLoopDistributionTests, PackedSectionsAndControlArraysResumeAcrossBlocks)
{
    String source = "processor P { input stream in; output stream out; input parameter float gain = 0.0;\n";
    for (int i = 0; i < 64; ++i)
        source << "state float a" << i << ", b" << i << ";\n";
    source << "state float level[6], target[6], scale[6];\n";
    source << "process { let x = in;\n" << loopDistFilterSections ({ "x", "x", "x", "x" });
    source << R"YDSP(
        target[0] = gain; target[1] = gain; target[2] = gain;
        target[3] = gain; target[4] = gain; target[5] = gain;
        for i in 0..6 {
            level[i] = 0.5 * (level[i] + target[i]);
            scale[i] = exp (level[i]);
        }
        out = (y0 + y1 + y2 + y3) * scale[5];
    } })YDSP";
    const auto patch = loopDistPatch (source);
    YdspDiagnostics diagnostics;
    const auto ir = loopDistBuildIr (patch, diagnostics, true, true, true);
    ASSERT_NE (nullptr, ir) << diagnostics.toString();
    const auto& fn = *ir->kernels.front();
    EXPECT_GT (loopDistCountWidenedOp (fn, YdspIrOp::vinsertF), 0);
    EXPECT_GT (fn.blocks.size(), 7u);
    const auto strict = loopDistBuildIr (patch.replace ("exp (level[i])", "pow (10.0, level[i])"), diagnostics, true, false, true);
    ASSERT_NE (nullptr, strict) << diagnostics.toString();
    EXPECT_GT (loopDistCountWidenedOp (*strict->kernels.front(), YdspIrOp::vinsertF), 0);
    EXPECT_GT (strict->kernels.front()->blocks.size(), 7u);

    YdspCompiler compiler;
    for (const bool fastMath : { false, true })
    {
        YdspGenerateOptions options;
        options.className = "FilterBank";
        options.fastMath = fastMath;
        const auto generated = compiler.generateSource (patch, options);
        ASSERT_TRUE (generated.wasOk()) << generated.getErrorMessage();
        const auto& kernel = generated.getReference().kernelSource;
        EXPECT_TRUE (kernel.contains (" = ydsp_f32x4_insert ("));
        EXPECT_TRUE (kernel.contains (" = ydsp_f32_bits ("));
    }

    auto graph = loopDistCompileGraph (patch, compiler);
    ASSERT_NE (nullptr, graph);
    ASSERT_TRUE (graph->prepare (48000.0, 127).wasOk());
    const auto input = loopDistMakeSignal (127);
    std::vector<float> output (127);
    float a = 0, b = 0, level = 0;
    for (auto [gain, frames] : { std::pair { 0.0f, 13 }, { 0.5f, 1 }, { 0.5f, 127 }, { 0.5f, 17 }, { -0.25f, 31 } })
    {
        graph->setParameter ("p.gain", gain);
        loopDistRunBlock (*graph, input.data(), output.data(), frames);
        for (int i = 0; i < frames; ++i)
        {
            const float u = (input[i] - a - 0.375f * (0.25f * a + b)) * 0.5f;
            const float v = 0.25f * u + a;
            const float z = 0.25f * v + b;
            a = 2 * v - a;
            b = 2 * z - b;
            level = 0.5f * (level + gain);
            EXPECT_NEAR (4 * (u - v + 0.375f * z) * std::exp (level), output[i], 2e-5f) << i;
        }
    }
}

TEST (YdspLoopDistributionTests, PacksIndependentHistoriesWhenTheirDrivesBecomeAvailable)
{
    String source = "processor P { input stream in; output stream out; input parameter float gain = 0.5;\n";
    for (int i = 0; i < 64; ++i)
        source << "state float a" << i << " = " << i << ".0; state float b" << i << ";\n";

    source << "state float c0, c1, c2, c3;\nprocess {\n";
    for (int i = 0; i < 4; ++i)
    {
        source << "let drive" << i << " = in * (gain + " << i + 1 << ".0);\n"
               << "let old" << i << " = a" << i << ";\n"
               << "let older" << i << " = b" << i << ";\n"
               << "let w" << i << " = drive" << i << " - (0.125 * old" << i << " + 0.25 * older" << i << ");\n"
               << "let y" << i << " = 0.5 * (c" << i << " + (w" << i << " - 2.0 * old" << i << "));\n";
        if (i % 2 == 0)
            source << "a" << i << " = w" << i << "; b" << i << " = old" << i << "; c" << i << " = older" << i << ";\n";
        else
            source << "c" << i << " = older" << i << "; b" << i << " = old" << i << "; a" << i << " = w" << i << ";\n";
    }
    const auto patch = loopDistPatch (source + "out = y0 + y1 - y2 + y3; } }");
    YdspDiagnostics diagnostics;
    const auto build = [&] (StringRef program, YdspOptimizationTier tier)
    {
        return loopDistBuildIr (program, diagnostics, true, false, true, false, 4, tier);
    };
    const auto ir = build (patch, YdspOptimizationTier::aggressive);
    ASSERT_NE (nullptr, ir) << diagnostics.toString();
    const auto& fn = *ir->kernels.front();
    ASSERT_TRUE (YdspOptimizer::verifyIr (fn).wasOk());
    ASSERT_GT (fn.blocks.size(), 2u);
    const auto& body = fn.blocks[2].insts;
    EXPECT_EQ (12, std::count_if (fn.blocks.front().insts.begin(), fn.blocks.front().insts.end(),
                                  [] (const auto& op) { return op.op == YdspIrOp::loadStateF; }));
    EXPECT_TRUE (std::none_of (body.begin(), body.end(), [] (const auto& op)
    {
        return op.op == YdspIrOp::storeStateF || op.op == YdspIrOp::vreduceAddF;
    }));

    const auto cascade = patch.replace ("drive1 = in", "drive1 = y0")
                              .replace ("drive2 = in", "drive2 = y1")
                              .replace ("drive3 = in", "drive3 = y2");
    const auto expectUnpacked = [&] (StringRef program, YdspOptimizationTier tier)
    {
        const auto unpacked = build (program, tier);
        ASSERT_NE (nullptr, unpacked) << diagnostics.toString();
        const auto& entry = unpacked->kernels.front()->blocks.front().insts;
        EXPECT_TRUE (std::none_of (entry.begin(), entry.end(), [] (const auto& op) { return op.op == YdspIrOp::loadStateF; }));
    };
    expectUnpacked (patch, YdspOptimizationTier::automatic);
    expectUnpacked (cascade, YdspOptimizationTier::aggressive);

    YdspCompiler compiler;
    YdspGenerateOptions settings;
    settings.className = "HistoryBank";
    settings.fastMath = false;
    settings.emitOptimizationReport = true;
    for (auto tier : { YdspOptimizationTier::baseline, YdspOptimizationTier::automatic, YdspOptimizationTier::aggressive })
    {
        settings.optimizationTier = tier;
        auto generated = compiler.generateSource (patch, settings);
        ASSERT_TRUE (generated.wasOk()) << generated.getErrorMessage();
        EXPECT_EQ (tier, compiler.getOptimizationReport().optimizationTier);
        EXPECT_EQ (tier != YdspOptimizationTier::baseline, compiler.getOptimizationReport().vectorizationEnabled);
        if (tier == YdspOptimizationTier::aggressive)
            EXPECT_TRUE (generated.getReference().kernelSource.contains (" = ydsp_f32x4_insert ("));
    }

    YdspCompileOptions options;
    options.fastMath = false;
    options.optimizationTier = YdspOptimizationTier::aggressive;
    auto optimized = loopDistCompileGraph (patch, compiler, options);
    options.optimizationTier = YdspOptimizationTier::baseline;
    auto baseline = loopDistCompileGraph (patch, compiler, options);
    ASSERT_NE (nullptr, optimized);
    ASSERT_NE (nullptr, baseline);
    ASSERT_TRUE (optimized->prepare (48000.0, 65).wasOk());
    ASSERT_TRUE (baseline->prepare (48000.0, 65).wasOk());
    const auto input = loopDistMakeSignal (65);
    std::vector<float> actual (65), reference (65);
    for (auto [gain, frames] : { std::pair { 0.25f, 1 }, { -0.75f, 17 }, { 0.5f, 65 }, { 0.0f, 3 } })
    {
        optimized->setParameter ("p.gain", gain);
        baseline->setParameter ("p.gain", gain);
        loopDistRunBlock (*optimized, input.data(), actual.data(), frames);
        loopDistRunBlock (*baseline, input.data(), reference.data(), frames);
        EXPECT_EQ (0, std::memcmp (reference.data(), actual.data(), frames * sizeof (float)));
    }
}

TEST (YdspLoopDistributionTests, UnevenFilterCascadesKeepTheirActiveLanesAcrossBlocks)
{
    String source = "processor P { input stream in; output stream out;\n";
    for (int i = 0; i < 64; ++i)
        source << "state float a" << i << " = " << i << ".0; state float b" << i << ";\n";

    source << "process { let x = in; let other = -x;\n";
    source << loopDistFilterSections ({ "x", "x", "x", "x", "y0", "y1", "y2", "other", "y4", "y5", "y6", "y8", "y9" });
    const auto patch = loopDistPatch (source + "out = y3 + y7 + y10 + y11 + y12; } }");
    YdspDiagnostics diagnostics;
    const auto ir = loopDistBuildIr (patch, diagnostics, true, false, true);
    ASSERT_NE (nullptr, ir) << diagnostics.toString();
    const auto& body = ir->kernels.front()->blocks[2].insts;
    EXPECT_EQ (1, std::count_if (body.begin(), body.end(), [] (const auto& op) { return op.op == YdspIrOp::vinsertF; }));
    EXPECT_TRUE (std::none_of (body.begin(), body.end(), [] (const auto& op) { return op.op == YdspIrOp::storeStateF; }));

    YdspCompiler compiler;
    YdspCompileOptions options;
    options.fastMath = false;
    auto optimized = loopDistCompileGraph (patch, compiler, options);
    options.optimizationTier = YdspOptimizationTier::baseline;
    auto baseline = loopDistCompileGraph (patch, compiler, options);
    ASSERT_NE (nullptr, optimized);
    ASSERT_NE (nullptr, baseline);
    ASSERT_TRUE (optimized->prepare (48000.0, 127).wasOk());
    ASSERT_TRUE (baseline->prepare (48000.0, 127).wasOk());
    const auto input = loopDistMakeSignal (127);
    std::vector<float> actual (127), reference (127);
    for (int frames : { 17, 1, 127, 3 })
    {
        loopDistRunBlock (*optimized, input.data(), actual.data(), frames);
        loopDistRunBlock (*baseline, input.data(), reference.data(), frames);
        EXPECT_EQ (0, std::memcmp (reference.data(), actual.data(), frames * sizeof (float)));
    }
}

TEST (YdspLoopDistributionTests, SettledIntegratorPreservesPhaseAcrossCoefficientChanges)
{
    const auto patch = loopDistPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float damping = 0.25, stiffness = 0.125;
            state float a, b, pa, pb, w, v;
            process {
                a = 0.5 * (a + (pa - stiffness)); pa = stiffness;
                b = 0.5 * (b + (pb - damping)); pb = damping;
                let next = v + (0.75 * in - (stiffness + a) * w - (damping + b) * v);
                w = w + next;
                v = next;
                out = next;
            }
        }
    )YDSP");
    for (const bool packedFma : { false, true })
    {
        YdspDiagnostics diagnostics;
        for (const auto& source : { patch, patch.replace ("0.75 * in", "in * in + 0.25 * in").replace ("out = next;", "out = next * 0.5;") })
        {
            const auto ir = loopDistBuildIr (source, diagnostics, true, true, packedFma);
            ASSERT_NE (nullptr, ir) << diagnostics.toString();
            const auto* settled = loopDistSettledLoop (*ir->kernels.front());
            ASSERT_NE (nullptr, settled);

            // Poles that the settled loop does not take go back to the loop that smooths.
            const auto& setup = ir->kernels.front()->blocks[static_cast<size_t> (settled->headerBlock) - 1];
            EXPECT_EQ (YdspIrTerm::branchIf, setup.term);
            EXPECT_EQ (settled->settledFallback, setup.termTarget2);
        }
    }
    YdspCompiler compiler;
    auto graph = loopDistCompileGraph (patch, compiler);
    ASSERT_NE (nullptr, graph);
    ASSERT_TRUE (graph->prepare (48000.0, 257).wasOk());
    const auto input = loopDistMakeSignal (257);
    std::vector<float> output (257);
    float a = 0, b = 0, pa = 0, pb = 0, v = 0, w = 0;
    for (float damping : { 0.25f, 0.25f, 0.0f, 0.0f, 0.375f, 0.375f })
    {
        graph->setParameter ("p.damping", damping);
        loopDistRunBlock (*graph, input.data(), output.data(), 257);
        for (int i = 0; i < 257; ++i)
        {
            a = 0.5f * (a + (pa - 0.125f));
            b = 0.5f * (b + (pb - damping));
            pa = 0.125f;
            pb = damping;
            v += 0.75f * input[i] - (pa + a) * w - (pb + b) * v;
            w += v;
            EXPECT_NEAR (v, output[i], 2e-5f) << i;
        }
    }
}

TEST (YdspLoopDistributionTests, AllpassBatchesKeepIndependentHeadsAcrossUnevenBlocks)
{
    constexpr int stages = 17;
    String source = "processor P { input stream in; output stream out;\n";
    String reversed = source;
    String body = "process { float x = in; float r = 0.0; float u = 0.0;\n";
    std::vector<std::vector<float>> lines;
    for (int i = 0; i < stages; ++i)
    {
        const String index = "i" + String (i);
        const String line = "b" + String (i);
        const String length (17 + i);
        source << "state float " << line << "[" << length << "]; state int " << index << ";\n";
        const int j = stages - 1 - i;
        reversed << "state int i" << (i + 5) % stages << "; state float b" << j << "[" << 17 + j << "];\n";
        body << "r = " << line << "[" << index << "]; u = x - 0.625 * r; " << line << "[" << index << "] = u;\n"
             << index << " += 1; if (" << index << " >= " << length << ") { " << index << " = 0; } x = r + 0.625 * u;\n";
        lines.emplace_back (17 + i, 0.0f);
    }
    const auto patch = loopDistPatch (source + body + "out = x; } }");
    const auto mixed = loopDistPatch (reversed + body + "out = x; } }")
                           .replace ("r + 0.625 * u", "r - 0.25 * u")
                           .replace ("b4[i4] = u;", "b4[i4] = u + 0.125 * x;");
    YdspDiagnostics diagnostics;
    for (const auto& variant : { patch, mixed })
        for (const bool fastMath : { false, true })
        {
            const auto ir = loopDistBuildIr (variant, diagnostics, true, fastMath);
            ASSERT_NE (nullptr, ir) << diagnostics.toString();
            EXPECT_GT (ir->kernels.front()->loops.size(), 1u);
            EXPECT_GT (loopDistCountWidenedOp (*ir->kernels.front(), YdspIrOp::loadStateArrayF), 0);
        }

    const auto bypass = loopDistBuildIr (mixed.replace ("b4[i4] = u + 0.125 * x;", "b4[i4] = u + in;"), diagnostics);
    ASSERT_NE (nullptr, bypass) << diagnostics.toString();
    EXPECT_EQ (0, loopDistCountWidenedOp (*bypass->kernels.front(), YdspIrOp::loadStateArrayF));

    YdspCompiler compiler;
    auto graph = loopDistCompileGraph (patch, compiler);
    ASSERT_NE (nullptr, graph);
    ASSERT_TRUE (graph->prepare (48000.0, 257).wasOk());
    YdspCompileOptions options;
    options.fastMath = false;
    auto strict = loopDistCompileGraph (mixed, compiler, options);
    options.optimizationTier = YdspOptimizationTier::baseline;
    auto baseline = loopDistCompileGraph (mixed, compiler, options);
    ASSERT_NE (nullptr, strict);
    ASSERT_NE (nullptr, baseline);
    ASSERT_TRUE (strict->prepare (48000.0, 257).wasOk());
    ASSERT_TRUE (baseline->prepare (48000.0, 257).wasOk());
    const auto input = loopDistMakeSignal (257);
    std::vector<float> output (257), actual (257), reference (257);
    size_t frame = 0;
    for (int frames : { 1, 3, 4, 5, 17, 257, 63, 129 })
    {
        loopDistRunBlock (*strict, input.data(), actual.data(), frames);
        loopDistRunBlock (*baseline, input.data(), reference.data(), frames);
        EXPECT_EQ (0, std::memcmp (actual.data(), reference.data(), frames * sizeof (float)));
        loopDistRunBlock (*graph, input.data(), output.data(), frames);
        for (int i = 0; i < frames; ++i, ++frame)
        {
            float x = input[i];
            for (auto& line : lines)
            {
                auto& slot = line[frame % line.size()];
                const float delayed = slot;
                slot = std::fma (-0.625f, delayed, x);
                x = std::fma (0.625f, slot, delayed);
            }
            EXPECT_NEAR (x, output[i], 0.00001f) << frame;
        }
    }

    auto shifted = input;
    auto expected = input;
    loopDistRunBlock (*baseline, expected.data(), expected.data() + 1, 256);
    loopDistRunBlock (*strict, shifted.data(), shifted.data() + 1, 256);
    EXPECT_EQ (expected, shifted);
}

TEST (YdspLoopDistributionTests, SettledControlsLeaveCoupledOscillatorRunning)
{
    const auto source = loopDistPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float gain = 0.5, gate = 0.5;
            state float lastGate, lastGain, error, a = 1.0, b;
            process {
                float rate = 0.0;
                if (gate > 0.0 && gate < 1.0) rate = 0.5;
                error = rate * (error + (lastGain - gain));
                lastGain = gain;
                let level = (gain + error) * (gate + lastGate);
                lastGate = gate;
                let nextA = 0.6 * a - 0.8 * b;
                let nextB = 0.8 * a + 0.6 * b;
                a = nextA;
                b = nextB;
                out = in * level + a;
            }
        }
    )YDSP");
    YdspDiagnostics diagnostics;
    const auto ir = loopDistBuildIr (source, diagnostics);
    ASSERT_NE (nullptr, ir) << diagnostics.toString();
    const auto& kernel = *ir->kernels.front();
    ASSERT_EQ (2u, kernel.loops.size());
    const auto& entry = kernel.blocks.front().insts;
    EXPECT_EQ (6, std::count_if (entry.begin(), entry.end(), [] (const auto& inst) { return inst.op == YdspIrOp::bitcastFtoI; }));

    YdspCompiler compiler;
    auto graph = loopDistCompileGraph (source, compiler);
    ASSERT_NE (nullptr, graph);
    ASSERT_TRUE (graph->prepare (48000.0, 257).wasOk());
    const std::vector<float> input (257, 1.0f);
    std::vector<float> output (257);
    double a = 1.0, b = 0.0;
    int frame = 0;
    for (int frames : { 257, 17, 31 })
    {
        loopDistRunBlock (*graph, input.data(), output.data(), frames);
        for (int i = 0; i < frames; ++i, ++frame)
        {
            const auto nextA = 0.6 * a - 0.8 * b;
            b = 0.8 * a + 0.6 * b;
            a = nextA;
            const auto gain = (0.5 - std::ldexp (0.25, -frame)) * (frame == 0 ? 0.5 : 1.0);
            EXPECT_NEAR (gain + a, output[i], 0.00002) << frame;
        }
    }
}

TEST (YdspLoopDistributionTests, SettledCrossfadeResumesWhenTheTargetChanges)
{
    const auto source = loopDistPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float target = 0.0, gain = 1.0;
            state float lastGain, lastTarget, step, mix, held;
            process {
                let level = 0.5 * (gain + lastGain);
                let goal = 0.5 * (target + lastTarget);
                lastGain = gain;
                lastTarget = target;
                step = select (mix == goal, 0.0, select (step != 0.0, step, select (mix < goal, 0.25, -0.25)));
                mix = clamp (mix + step, 0.0, 1.0);
                held = select (in > 0.0, in, held);
                out = held * level * mix + step;
            }
        }
    )YDSP");
    for (const bool fastMath : { false, true })
    {
        YdspDiagnostics diagnostics;
        const auto ir = loopDistBuildIr (source, diagnostics, true, fastMath);
        ASSERT_NE (nullptr, ir) << diagnostics.toString();
        const auto& fn = *ir->kernels.front();
        ASSERT_EQ (2u, fn.loops.size());
        const auto& hot = fn.loops.back();
        ASSERT_EQ (fn.loops.front().headerBlock, hot.settledFallback);
        const auto countSelects = [&] (int header)
        {
            const auto& body = fn.blocks[header + 1].insts;
            return std::count_if (body.begin(), body.end(), [] (const auto& op) { return op.op == YdspIrOp::selectB; });
        };
        EXPECT_GT (countSelects (hot.settledFallback), 1);
        EXPECT_EQ (1, countSelects (hot.headerBlock)); // Only the input-dependent hold remains.

        YdspCompiler compiler;
        YdspCompileOptions options;
        options.fastMath = fastMath;
        auto graph = loopDistCompileGraph (source, compiler, options);
        options.optimizationTier = YdspOptimizationTier::baseline;
        auto baseline = loopDistCompileGraph (source, compiler, options);
        ASSERT_NE (nullptr, graph);
        ASSERT_NE (nullptr, baseline);
        ASSERT_TRUE (graph->prepare (48000.0, 31).wasOk());
        ASSERT_TRUE (baseline->prepare (48000.0, 31).wasOk());
        const auto input = loopDistMakeSignal (31);
        std::vector<float> output (31), reference (31);
        for (const auto [target, frames] : { std::pair { 0.0f, 17 }, { 1.0f, 1 }, { 1.0f, 2 }, { 1.0f, 17 },
                                             { 1.0f, 31 }, { 0.0f, 2 }, { 0.0f, 17 }, { 0.0f, 3 } })
        {
            graph->setParameter ("p.target", target);
            baseline->setParameter ("p.target", target);
            loopDistRunBlock (*graph, input.data(), output.data(), frames);
            loopDistRunBlock (*baseline, input.data(), reference.data(), frames);
            for (int i = 0; i < frames; ++i)
                EXPECT_NEAR (reference[i], output[i], fastMath ? 1e-7f : 0.0f) << i;
        }
    }
}

TEST (YdspLoopDistributionTests, SettledLoopIsWidenedAndPassesItsSumOn)
{
    constexpr auto source = R"YDSP(
        processor P {
            input stream in;
            input event midi;
            output stream out, total;
            input parameter float gain = 0.5, tone = 0.25;
            state float lastGain, lastTone, gainError, toneError, sum, seen;
            event midi (e: noteOn) { seen = sum; }
            process {
                gainError = 0.5 * (gainError + (lastGain - gain));
                lastGain = gain;
                toneError = 0.5 * (toneError + (lastTone - tone));
                lastTone = tone;
                let level = gain + gainError;
                sum = sum + abs (in) * level;
                out = in * level + in * in * (tone + toneError);
                total = seen;
            }
        }
        graph G {
            input stream x; input event midi; output stream y, z; node p = P;
            connection { x -> p.in; midi -> p.midi; p.out -> y; p.total -> z; }
        }
    )YDSP";
    YdspDiagnostics diagnostics;
    const auto ir = loopDistBuildIr (source, diagnostics, true, true, true);
    ASSERT_NE (nullptr, ir) << diagnostics.toString();
    EXPECT_EQ (1, loopDistCountWidenedOp (*ir->kernels.front(), YdspIrOp::absF));

    YdspCompiler compiler;
    auto graph = loopDistCompileGraph (source, compiler);
    ASSERT_NE (nullptr, graph);
    ASSERT_TRUE (graph->prepare (48000.0, 256).wasOk());
    const std::vector<float> input (256, 0.25f);
    std::vector<float> output (256), total (256);
    MidiBuffer midi;
    midi.addEvent (MidiMessage::noteOn (1, 60, 0.5f), 0);
    double expected = 0.0, error = 0.0, lastGain = 0.0;

    // The controls settle within a block, and move again halfway: the sum goes through both loops
    for (int block = 0; block < 12; ++block)
    {
        const double gain = block < 6 ? 0.5 : 0.75;
        const auto frames = static_cast<size_t> (block % 2 == 0 ? 256 : 255);
        graph->setParameter ("p.gain", static_cast<float> (gain));

        const YdspInputBuffer inputs[] { Span<const float> (input.data(), frames) };
        YdspOutputBuffer outputs[] { Span<float> (output.data(), frames), Span<float> (total.data(), frames) };
        const MidiBuffer* events[] { &midi };
        ASSERT_EQ (YdspProcessResult::ok, graph->process ({ inputs, outputs, static_cast<int> (frames), Span<const MidiBuffer*> (events, 1), {} }));
        EXPECT_NEAR (expected, total[0], 0.01) << block;

        for (size_t i = 0; i < frames; ++i)
        {
            error = 0.5 * (error + (lastGain - gain));
            lastGain = gain;
            expected += 0.25 * (gain + error);
        }
    }
}

TEST (YdspLoopDistributionTests, SettledDelayReevaluatesTheTapWhenTheGateChanges)
{
    const auto source = loopDistPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float gate = 0.0, depth = 0.0;
            state float history[16];
            state int head;
            state float lastGate, lastDepth, error;
            process {
                let hold = select (gate == lastGate || gate == 0.0, 0.5, 0.0);
                lastGate = gate;
                error = hold * (error + (lastDepth - depth));
                lastDepth = depth;
                let tap = 1 + min (14, max (0, int (8.0 * (depth + error))));
                history[head] = in;
                out = history[(head - tap) & 15];
                head = (head + 1) & 15;
            }
        }
    )YDSP");
    YdspDiagnostics diagnostics;
    const auto ir = loopDistBuildIr (source, diagnostics);
    ASSERT_NE (nullptr, ir) << diagnostics.toString();
    ASSERT_EQ (2u, ir->kernels.front()->loops.size());
    YdspCompiler compiler;
    auto graph = loopDistCompileGraph (source, compiler);
    ASSERT_NE (nullptr, graph);
    ASSERT_TRUE (graph->prepare (48000.0, 257).wasOk());
    const auto input = loopDistMakeSignal (257);
    std::vector<float> output (257);
    float history[16] {};
    int head = 0;
    float lastGate = 0.0f, lastDepth = 0.0f, error = 0.0f;
    for (const auto [gate, depth, frames] : { std::tuple { 1.0f, 0.5f, 1 }, { 1.0f, 0.5f, 35 },
                                             { 0.0f, 1.0f, 257 }, { 0.0f, 1.0f, 31 }, { 1.0f, 0.25f, 17 } })
    {
        graph->setParameter ("p.gate", gate);
        graph->setParameter ("p.depth", depth);
        loopDistRunBlock (*graph, input.data(), output.data(), frames);
        for (int i = 0; i < frames; ++i)
        {
            error = gate == lastGate || gate == 0.0f ? 0.5f * (error + (lastDepth - depth)) : 0.0f;
            lastGate = gate;
            lastDepth = depth;
            const int tap = 1 + static_cast<int> (8.0f * (depth + error));
            history[head] = input[i];
            EXPECT_EQ (history[(head - tap) & 15], output[i]) << i;
            head = (head + 1) & 15;
        }
    }
}

TEST (YdspLoopDistributionTests, SkipsTrivialStatefulLoopsWithoutHeavyStatelessWork)
{
    const char* trivialSources[] = {
        R"YDSP(
            processor P {
                input stream in;
                output stream out;
                state float z1;
                process {
                    z1 = z1 * 0.9 + in * 0.1;
                    out = z1;
                }
            }
        )YDSP",
        R"YDSP(
            processor P {
                input stream in;
                output stream out;
                state float s1, s2, s3, s4;
                process {
                    let x = in - 0.5 * s4;
                    s1 = s1 + 0.25 * (x - s1);
                    s2 = s2 + 0.25 * (s1 - s2);
                    s3 = s3 + 0.25 * (s2 - s3);
                    s4 = s4 + 0.25 * (s3 - s4);
                    out = s4;
                }
            }
        )YDSP"
    };

    for (const auto* body : trivialSources)
    {
        YdspDiagnostics diagnostics;
        auto ir = loopDistBuildIr (loopDistPatch (body), diagnostics);

        ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
        ASSERT_NE (nullptr, ir);
        ASSERT_FALSE (ir->kernels.empty());

        const auto& fn = *ir->kernels[0];

        EXPECT_FALSE (fn.vectorized);
        EXPECT_EQ (1u, fn.loops.size());
        EXPECT_EQ (0, fn.float32ArrayElements);
    }
}

TEST (YdspLoopDistributionTests, SkipsPureStatelessLoopSoVectorizerWidensDirectly)
{
    const auto source = loopDistPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process {
                out = tanh (in * 3.0);
            }
        }
    )YDSP");

    {
        YdspDiagnostics scalarDiag;
        YdspLexer lexer (source, scalarDiag);
        auto tokens = lexer.tokenize();
        YdspParser parser (std::move (tokens), scalarDiag);
        auto program = parser.parseProgram();
        ASSERT_NE (nullptr, program);

        YdspSemanticAnalyzer analyzer (scalarDiag);
        auto analyzed = analyzer.analyze (std::move (program));
        ASSERT_NE (nullptr, analyzed);

        YdspOptimizer scalarOpt (scalarDiag);
        scalarOpt.setFastMath (true);
        scalarOpt.setTargetHasVectorMath (true);
        scalarOpt.setVectorizationEnabled (false);

        auto scalarIr = scalarOpt.build (*analyzed);
        ASSERT_NE (nullptr, scalarIr);
        ASSERT_FALSE (scalarIr->kernels.empty());
        EXPECT_FALSE (scalarOpt.distributeSampleLoop (*scalarIr->kernels[0]));
    }

    YdspDiagnostics diagnostics;
    auto ir = loopDistBuildIr (source, diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    ASSERT_FALSE (ir->kernels.empty());

    const auto& fn = *ir->kernels[0];

    EXPECT_TRUE (fn.vectorized);
    EXPECT_EQ (0, fn.float32ArrayElements);
    EXPECT_EQ (0, loopDistCountWidenedOp (fn, YdspIrOp::tanhF));
    EXPECT_GT (loopDistCountWidenedOp (fn, YdspIrOp::divF), 0);
}

TEST (YdspLoopDistributionTests, SkipsDistributionWhenBoundaryExceedsTwoScalars)
{
    YdspDiagnostics diagnostics;
    auto ir = loopDistBuildIr (loopDistPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z1, z2, z3;
            process {
                let a = tanh (in * 1.5);
                let b = tanh (in * 2.5);
                let c = tanh (in * 3.5);
                z1 = z1 * 0.8 + a * 0.05;
                z2 = z2 * 0.7 + b * 0.05;
                z3 = z3 * 0.6 + c * 0.05;
                out = z1 + z2 + z3;
            }
        }
    )YDSP"), diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    ASSERT_FALSE (ir->kernels.empty());

    const auto& fn = *ir->kernels[0];

    EXPECT_FALSE (fn.vectorized);
    EXPECT_EQ (1u, fn.loops.size());
    EXPECT_EQ (0, fn.float32ArrayElements);
}

TEST (YdspLoopDistributionTests, DistributesAndVectorizesDistortionAcrossBlockSizes)
{
    YdspDiagnostics diagnostics;
    auto ir = loopDistBuildIr (loopDistPatch (loopDistDistortionSource), diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    ASSERT_FALSE (ir->kernels.empty());

    const auto& fn = *ir->kernels[0];

    EXPECT_TRUE (fn.vectorized);
    EXPECT_GE (fn.float32ArrayElements, 64);
    EXPECT_EQ (0, loopDistCountWidenedOp (fn, YdspIrOp::tanhF));
    EXPECT_GT (loopDistCountWidenedOp (fn, YdspIrOp::divF), 0);

    const auto source = loopDistPatch (loopDistDistortionSource);

    for (const int blockSize : { 1, 7, 63, 64, 65, 129, 512 })
    {
        SCOPED_TRACE (blockSize);

        YdspCompiler compiler;
        auto graphOwner = loopDistCompileGraph (source, compiler);
        ASSERT_TRUE (graphOwner != nullptr);
        auto& graph = *graphOwner;
        ASSERT_TRUE (graph.prepare (48000.0, blockSize).wasOk());

#if ! YUP_WASM
        const auto& kernels = graph.getExecutionReport().getKernels();
        ASSERT_FALSE (kernels.empty());
        EXPECT_TRUE (kernels[0].vectorized);
#endif

        const int totalSamples = blockSize * 3;
        const auto input = loopDistMakeSignal (totalSamples);
        std::vector<float> actual (static_cast<size_t> (totalSamples), 0.0f);
        std::vector<float> expected (static_cast<size_t> (totalSamples), 0.0f);

        float z1 = 0.0f;
        const float k = 0.05f + 0.95f * 0.5f;

        for (int i = 0; i < totalSamples; ++i)
        {
            const float x = input[static_cast<size_t> (i)];
            const float shaped = std::tanh (x * 1.8f);
            z1 = z1 + k * (shaped - z1);
            expected[static_cast<size_t> (i)] = x + 0.7f * (z1 - x);
        }

        for (int b = 0; b < 3; ++b)
        {
            const auto offset = static_cast<size_t> (b * blockSize);
            loopDistRunBlock (graph, input.data() + offset, actual.data() + offset, blockSize);
        }

        for (int i = 0; i < totalSamples; ++i)
            EXPECT_NEAR (expected[static_cast<size_t> (i)], actual[static_cast<size_t> (i)], 1.0e-5f)
                << "sample " << i;
    }
}

TEST (YdspLoopDistributionTests, NonlinearOutputCanConsumeThreeFeedbackStreams)
{
    const auto source = loopDistPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float a, b, c;
            process {
                a = 0.5 * a + in;
                b = 0.25 * b + a;
                c = 0.125 * c + b;
                let x = a * exp (0.25 * (b - c));
                out = 0.5 * in + 0.25 * (x - 0.125 * (x * x * x));
            }
        }
    )YDSP");
    YdspDiagnostics diagnostics;
    auto ir = loopDistBuildIr (source, diagnostics);
    ASSERT_NE (nullptr, ir) << diagnostics.toString();
    EXPECT_TRUE (ir->kernels.front()->vectorized);
    EXPECT_GE (ir->kernels.front()->float32ArrayElements, 3 * 64);

    YdspCompiler compiler;
    auto graph = loopDistCompileGraph (source, compiler);
    ASSERT_NE (nullptr, graph);
    ASSERT_TRUE (graph->prepare (48000.0, 129).wasOk());
    const auto input = loopDistMakeSignal (129);
    std::vector<float> output (129);
    loopDistRunBlock (*graph, input.data(), output.data(), 129);
    double a = 0.0, b = 0.0, c = 0.0;
    for (size_t i = 0; i < input.size(); ++i)
    {
        a = 0.5 * a + input[i];
        b = 0.25 * b + a;
        c = 0.125 * c + b;
        const auto x = a * std::exp (0.25 * (b - c));
        EXPECT_NEAR (0.5 * input[i] + 0.25 * (x - 0.125 * x * x * x), output[i], 1e-6) << i;
    }
}

TEST (YdspLoopDistributionTests, NonlinearOutputDoesNotPassPredicatesThroughFloatScratch)
{
    const auto source = loopDistPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float a, b;
            process {
                let rising = in > a;
                a = select (rising, in, a * 0.5);
                b = 0.25 * b + a;
                let x = a * exp (0.25 * (b - a));
                out = select (rising, x, 0.5 * in + 0.25 * (x - 0.125 * (x * x * x)));
            }
        }
    )YDSP");
    YdspDiagnostics diagnostics;
    auto ir = loopDistBuildIr (source, diagnostics);
    ASSERT_NE (nullptr, ir) << diagnostics.toString();
    EXPECT_EQ (0, ir->kernels.front()->float32ArrayElements);
}

TEST (YdspLoopDistributionTests, DistributesAndVectorizesCompressorAcrossBlockSizes)
{
    YdspDiagnostics diagnostics;
    auto ir = loopDistBuildIr (loopDistPatch (loopDistCompressorSource), diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    ASSERT_FALSE (ir->kernels.empty());

    const auto& fn = *ir->kernels[0];

    EXPECT_TRUE (fn.vectorized);
    EXPECT_GE (fn.float32ArrayElements, 64);
    EXPECT_EQ (0, loopDistCountWidenedOp (fn, YdspIrOp::log10F));
    EXPECT_EQ (0, loopDistCountWidenedOp (fn, YdspIrOp::powF));
    EXPECT_GT (loopDistCountWidenedOp (fn, YdspIrOp::divF), 0);

    const auto source = loopDistPatch (loopDistCompressorSource);

    for (const int blockSize : { 1, 7, 63, 64, 65, 129, 512 })
    {
        SCOPED_TRACE (blockSize);

        YdspCompiler compiler;
        auto graphOwner = loopDistCompileGraph (source, compiler);
        ASSERT_TRUE (graphOwner != nullptr);
        auto& graph = *graphOwner;
        ASSERT_TRUE (graph.prepare (48000.0, blockSize).wasOk());

#if ! YUP_WASM
        const auto& kernels = graph.getExecutionReport().getKernels();
        ASSERT_FALSE (kernels.empty());
        EXPECT_TRUE (kernels[0].vectorized);
#endif

        const int totalSamples = blockSize * 3;
        const auto input = loopDistMakeSignal (totalSamples);
        std::vector<float> actual (static_cast<size_t> (totalSamples), 0.0f);
        std::vector<float> expected (static_cast<size_t> (totalSamples), 0.0f);

        float env = 0.0f;
        const float attackCoeff = 1.0f - std::exp (-1.0f / (0.005f * 48000.0f));
        const float releaseCoeff = 1.0f - std::exp (-1.0f / (0.15f * 48000.0f));

        for (int i = 0; i < totalSamples; ++i)
        {
            const float x = input[static_cast<size_t> (i)];
            const float level = std::fabs (x);
            const float coeff = level > env ? attackCoeff : releaseCoeff;
            env = env + coeff * (level - env);

            const float envDb = 20.0f * std::log10 (env + 1.0e-6f);
            float gainDb = 0.0f;
            if (envDb > -18.0f)
                gainDb = (-18.0f - envDb) * (1.0f - 1.0f / 4.0f);

            const float gain = std::pow (10.0f, gainDb / 20.0f);
            expected[static_cast<size_t> (i)] = x * gain;
        }

        for (int b = 0; b < 3; ++b)
        {
            const auto offset = static_cast<size_t> (b * blockSize);
            loopDistRunBlock (graph, input.data() + offset, actual.data() + offset, blockSize);
        }

        for (int i = 0; i < totalSamples; ++i)
            EXPECT_NEAR (expected[static_cast<size_t> (i)], actual[static_cast<size_t> (i)], 1.0e-4f)
                << "sample " << i;
    }
}

TEST (YdspLoopDistributionTests, DistributedCompressorGivesTheSameSamplesAtEveryBlockSize)
{
    constexpr int totalSamples = 4096;
    const auto source = loopDistPatch (loopDistCompressorSource);
    const auto input = loopDistMakeSignal (totalSamples);

    // A block shorter than a chunk, or the end of a longer one, runs the scalar form of the
    // stage the chunks run widened: both have to fuse and order their products alike - and
    // where the lanes cannot fuse at all, neither may their scalar copy.
    const auto render = [&] (int blockSize)
    {
        YdspCompiler compiler;
        auto graphOwner = loopDistCompileGraph (source, compiler);
        std::vector<float> output (static_cast<size_t> (totalSamples), 0.0f);

        if (graphOwner == nullptr || ! graphOwner->prepare (48000.0, 512).wasOk())
            return output;

        auto& graph = *graphOwner;

        for (int offset = 0; offset < totalSamples; offset += blockSize)
            loopDistRunBlock (graph, input.data() + offset, output.data() + offset, std::min (blockSize, totalSamples - offset));

        return output;
    };

    const auto expected = render (512);

    for (const int blockSize : { 1, 7, 32, 63, 64, 65, 100, 129 })
        EXPECT_EQ (expected, render (blockSize)) << "block size " << blockSize;
}

TEST (YdspLoopDistributionTests, WidensArithmeticHeavyStageWithoutVectorMath)
{
    const auto source = loopDistPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;

            state float z1;

            process {
                let x = in * 1.5;
                let shaped = clamp (x - x * x * x * 0.3333333, -1.0, 1.0);
                z1 = z1 * 0.9 + shaped * 0.1;
                out = z1;
            }
        }
    )YDSP");

    YdspDiagnostics diagnostics;
    for (const bool fastMath : { false, true })
    {
        const auto ir = loopDistBuildIr (source, diagnostics, false, fastMath);
        ASSERT_NE (nullptr, ir) << diagnostics.toString();
        ASSERT_FALSE (ir->kernels.empty());
        const auto& fn = *ir->kernels.front();
        EXPECT_GT (loopDistCountWidenedOp (fn, YdspIrOp::clampF), 0);
        EXPECT_EQ (fastMath, loopDistCountWidenedOp (fn, YdspIrOp::vslideF) > 0);
        if (fastMath)
            EXPECT_EQ (0, fn.float32ArrayElements);
        else
            EXPECT_GE (fn.float32ArrayElements, 64);
    }

    for (const int blockSize : { 1, 7, 63, 64, 65, 129, 512 })
    {
        SCOPED_TRACE (blockSize);

        YdspCompiler compiler;
        auto graphOwner = loopDistCompileGraph (source, compiler);
        ASSERT_TRUE (graphOwner != nullptr);
        auto& graph = *graphOwner;
        ASSERT_TRUE (graph.prepare (48000.0, blockSize).wasOk());

        const auto input = loopDistMakeSignal (blockSize);
        std::vector<float> actual (static_cast<size_t> (blockSize), 0.0f);
        std::vector<float> expected (static_cast<size_t> (blockSize), 0.0f);

        float z1 = 0.0f;

        for (int i = 0; i < blockSize; ++i)
        {
            const float x = input[static_cast<size_t> (i)] * 1.5f;
            const float poly = x - x * x * x * 0.3333333f;
            const float shaped = std::min (std::max (poly, -1.0f), 1.0f);
            z1 = z1 * 0.9f + shaped * 0.1f;
            expected[static_cast<size_t> (i)] = z1;
        }

        loopDistRunBlock (graph, input.data(), actual.data(), blockSize);

        for (int i = 0; i < blockSize; ++i)
            EXPECT_NEAR (expected[static_cast<size_t> (i)], actual[static_cast<size_t> (i)], 1.0e-5f)
                << "sample " << i;
    }
}

TEST (YdspLoopDistributionTests, ScratchPreservesPersistentArraysAcrossOptimizationTiers)
{
    const auto source = loopDistPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state int cursor [[ role: persistent ]];
            state float history[4] [[ role: persistent ]];
            state int hits[4] [[ role: persistent ]];
            state float64 level[4] [[ role: persistent ]];
            state int64 ticks[4] [[ role: persistent ]];
            process {
                let shaped = tanh (in);
                let i = cursor & 3;
                out = history[i] + float (hits[i]) + float (level[i]) + float (ticks[i]);
                history[i] = shaped;
                hits[i] += 1;
                level[i] += float64 (2.0);
                ticks[i] += int64 (4);
                cursor += 1;
            }
        }
    )YDSP");
    YdspDiagnostics diagnostics;
    const auto ir = loopDistBuildIr (source, diagnostics, true, false);
    ASSERT_NE (nullptr, ir) << diagnostics.toString();
    const auto& fn = *ir->kernels.front();
    ASSERT_GT (fn.float32ArrayElements, 4);
    ASSERT_EQ (5u, fn.persistentState.size());
    for (const auto& slot : fn.persistentState)
    {
        if (slot.arraySize > 0)
        {
            EXPECT_EQ (fn.stateScalarSize() + static_cast<size_t> (fn.stateArrayByteOffset (slot.type, 0)), slot.byteOffset) << slot.name;
        }
    }

    YdspCompiler compiler;
    YdspCompileOptions options;
    options.fastMath = false;
    auto optimized = loopDistCompileGraph (source, compiler, options);
    options.optimizationTier = YdspOptimizationTier::baseline;
    auto baseline = loopDistCompileGraph (source, compiler, options);
    ASSERT_NE (nullptr, optimized);
    ASSERT_NE (nullptr, baseline);
    ASSERT_TRUE (optimized->prepare (48000.0, 67).wasOk());
    ASSERT_TRUE (baseline->prepare (48000.0, 67).wasOk());
    const auto input = loopDistMakeSignal (67);
    std::vector<float> expected (67), actual (67);
    loopDistRunBlock (*optimized, input.data(), actual.data(), 67);
    ASSERT_TRUE (baseline->transferPersistentStateFrom (*optimized));
    loopDistRunBlock (*optimized, input.data(), expected.data(), 4);
    loopDistRunBlock (*baseline, input.data(), actual.data(), 4);
    for (int i = 0; i < 4; ++i)
        EXPECT_EQ (expected[i], actual[i]);
}

TEST (YdspLoopDistributionTests, DistributesBothPreAndPostStatefulStages)
{
    const auto source = loopDistPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;

            state float z1;

            process {
                let pre = tanh (in * 2.0);
                z1 = z1 * 0.8 + pre * 0.2 + in;
                out = tanh (z1 * 1.5) + in;
            }
        }
    )YDSP");

    YdspDiagnostics diagnostics;
    auto ir = loopDistBuildIr (source, diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, ir);
    ASSERT_FALSE (ir->kernels.empty());

    const auto& fn = *ir->kernels[0];

    EXPECT_TRUE (fn.vectorized);
    EXPECT_GE (fn.float32ArrayElements, 128);
    EXPECT_EQ (0, loopDistCountWidenedOp (fn, YdspIrOp::tanhF));
    EXPECT_GE (loopDistCountWidenedOp (fn, YdspIrOp::divF), 2);

    for (const int blockSize : { 1, 7, 63, 64, 65, 129, 512 })
    {
        SCOPED_TRACE (blockSize);

        YdspCompiler compiler;
        auto graphOwner = loopDistCompileGraph (source, compiler);
        ASSERT_TRUE (graphOwner != nullptr);
        auto& graph = *graphOwner;
        ASSERT_TRUE (graph.prepare (48000.0, blockSize).wasOk());

        const auto input = loopDistMakeSignal (blockSize);
        std::vector<float> actual (static_cast<size_t> (blockSize), 0.0f);
        std::vector<float> expected (static_cast<size_t> (blockSize), 0.0f);

        float z1 = 0.0f;

        for (int i = 0; i < blockSize; ++i)
        {
            const float sample = input[static_cast<size_t> (i)];
            const float pre = std::tanh (sample * 2.0f);
            z1 = z1 * 0.8f + pre * 0.2f + sample;
            expected[static_cast<size_t> (i)] = std::tanh (z1 * 1.5f) + sample;
        }

        loopDistRunBlock (graph, input.data(), actual.data(), blockSize);

        for (int i = 0; i < blockSize; ++i)
            EXPECT_NEAR (expected[static_cast<size_t> (i)], actual[static_cast<size_t> (i)], 1.0e-5f)
                << "sample " << i;
    }
}

TEST (YdspLoopDistributionTests, OverlappingHostBuffersMatchScalarOrder)
{
    constexpr int numSamples = 131;
    constexpr int padding = 16;

    for (const auto* body : { loopDistDistortionSource, loopDistCompressorSource })
    {
        const auto source = loopDistPatch (body);

        for (const int offset : { 0, 1, 3, 16, -1, -5 })
        {
            SCOPED_TRACE (offset);

            YdspCompileOptions baselineOptions;
            baselineOptions.optimizationTier = YdspOptimizationTier::baseline;

            YdspCompiler compiler;
            auto scalarGraphOwner = loopDistCompileGraph (source, compiler, baselineOptions);
            ASSERT_TRUE (scalarGraphOwner != nullptr);
            auto& scalarGraph = *scalarGraphOwner;
            auto optGraphOwner = loopDistCompileGraph (source, compiler);
            ASSERT_TRUE (optGraphOwner != nullptr);
            auto& optGraph = *optGraphOwner;

            ASSERT_TRUE (scalarGraph.prepare (48000.0, 256).wasOk());
            ASSERT_TRUE (optGraph.prepare (48000.0, 256).wasOk());

            std::vector<float> expectedStorage (static_cast<size_t> (numSamples + 2 * padding));

            for (size_t i = 0; i < expectedStorage.size(); ++i)
                expectedStorage[i] = 0.3f * std::sin (0.17f * static_cast<float> (i));

            auto actualStorage = expectedStorage;

            loopDistRunBlock (scalarGraph,
                              expectedStorage.data() + padding,
                              expectedStorage.data() + padding + offset,
                              numSamples);

            loopDistRunBlock (optGraph,
                              actualStorage.data() + padding,
                              actualStorage.data() + padding + offset,
                              numSamples);

            for (size_t i = 0; i < expectedStorage.size(); ++i)
                EXPECT_NEAR (expectedStorage[i], actualStorage[i], 1.0e-4f) << "index " << i;
        }
    }
}

TEST (YdspLoopDistributionTests, DistributesThreeStageModulatedFilterAndMatchesReference)
{
    const auto source = loopDistPatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float base = 800.0;
            input parameter float depth = 2.0;
            input parameter float rate = 0.5;
            input parameter float q = 2.0;

            state float ph, ic1, ic2;

            process {
                let k = 1.0 / q;
                ph = ph + rate / sampleRate;
                ph = ph - floor (ph);
                let lfo = sin (2.0 * pi * ph);
                let fc = base * pow (2.0, depth * lfo);
                let g = tan (pi * fc / sampleRate);
                let a1 = 1.0 / (1.0 + g * (g + k));
                let a2 = g * a1;
                let a3 = g * a2;
                let v3 = in - ic2;
                let v1 = a1 * ic1 + a2 * v3;
                let v2 = ic2 + a2 * ic1 + a3 * v3;
                ic1 = 2.0 * v1 - ic1;
                ic2 = 2.0 * v2 - ic2;
                out = v2;
            }
        }
    )YDSP");

    for (const bool fastMath : { false, true })
    {
        SCOPED_TRACE (fastMath);
        YdspDiagnostics diagnostics;
        auto ir = loopDistBuildIr (source, diagnostics, true, fastMath);
        ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
        ASSERT_NE (nullptr, ir);
        ASSERT_FALSE (ir->kernels.empty());

        const auto& fn = *ir->kernels[0];
        EXPECT_TRUE (fn.vectorized);
        if (fastMath)
        {
            EXPECT_GE (fn.float32ArrayElements, 128);
            EXPECT_GT (loopDistCountWidenedOp (fn, YdspIrOp::divF), 0);
        }
        else
        {
            EXPECT_EQ (96, fn.float32ArrayElements);
            EXPECT_GT (loopDistCountWidenedOp (fn, YdspIrOp::tanF), 0);
        }
    }

    for (const auto [blockSize, fastMath] : { std::pair { 1, true }, { 7, true }, { 31, false }, { 32, false }, { 33, false },
                                              { 63, true }, { 64, true }, { 65, true }, { 129, true }, { 512, true }, { 129, false } })
    {
        SCOPED_TRACE (blockSize);
        YdspCompileOptions baselineOptions;
        baselineOptions.optimizationTier = YdspOptimizationTier::baseline;
        baselineOptions.fastMath = false;

        YdspCompiler compiler;
        auto refGraphOwner = loopDistCompileGraph (source, compiler, baselineOptions);
        ASSERT_TRUE (refGraphOwner != nullptr);
        auto& refGraph = *refGraphOwner;
        YdspCompileOptions options;
        options.fastMath = fastMath;
        auto optGraphOwner = loopDistCompileGraph (source, compiler, options);
        ASSERT_TRUE (optGraphOwner != nullptr);
        auto& optGraph = *optGraphOwner;
        ASSERT_TRUE (refGraph.prepare (48000.0, blockSize).wasOk());
        ASSERT_TRUE (optGraph.prepare (48000.0, blockSize).wasOk());

        const int totalSamples = blockSize * 3;
        const auto input = loopDistMakeSignal (totalSamples);
        std::vector<float> expected (static_cast<size_t> (totalSamples), 0.0f);
        std::vector<float> actual (static_cast<size_t> (totalSamples), 0.0f);

        for (int b = 0; b < 3; ++b)
        {
            const auto offset = static_cast<size_t> (b * blockSize);
            loopDistRunBlock (refGraph, input.data() + offset, expected.data() + offset, blockSize);
            loopDistRunBlock (optGraph, input.data() + offset, actual.data() + offset, blockSize);
        }

        for (int i = 0; i < totalSamples; ++i)
            EXPECT_NEAR (expected[static_cast<size_t> (i)], actual[static_cast<size_t> (i)], 1.0e-5f) << "sample=" << i;
    }
}

TEST (YdspLoopDistributionTests, DistributesFourAccumulatorFmPadWhenStatelessHasHeavyTranscendentals)
{
    const auto source = R"YDSP(
        processor P {
            output stream out;
            input parameter float freq = 220.0;
            input parameter float ratio = 1.5;
            input parameter float index = 3.0;
            input parameter float drive = 2.0;
            input parameter float detune = 1.003;
            state float pc1, pm1, pc2, pm2;
            process {
                pc1 = pc1 + freq / sampleRate;
                pc1 = pc1 - floor (pc1);
                pm1 = pm1 + freq * ratio / sampleRate;
                pm1 = pm1 - floor (pm1);
                pc2 = pc2 + freq * detune / sampleRate;
                pc2 = pc2 - floor (pc2);
                pm2 = pm2 + freq * detune * ratio / sampleRate;
                pm2 = pm2 - floor (pm2);
                let v1 = tanh (drive * sin (2.0 * pi * pc1 + index * sin (2.0 * pi * pm1)));
                let v2 = tanh (drive * sin (2.0 * pi * pc2 + index * sin (2.0 * pi * pm2)));
                out = (v1 + v2) * 0.25;
            }
        }
        graph G { output stream y; node p = P; connection { p.out -> y; } }
    )YDSP";

    for (const bool fastMath : { false, true })
    {
        SCOPED_TRACE (fastMath);
        YdspDiagnostics diagnostics;
        auto ir = loopDistBuildIr (source, diagnostics, true, fastMath);
        ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
        ASSERT_NE (nullptr, ir);
        ASSERT_FALSE (ir->kernels.empty());

        const auto& fn = *ir->kernels[0];
        EXPECT_TRUE (fn.vectorized);
        EXPECT_GE (fn.float32ArrayElements, 256);
    }

    for (const int blockSize : { 1, 7, 64, 65, 256 })
    {
        SCOPED_TRACE (blockSize);
        YdspCompileOptions baselineOptions;
        baselineOptions.optimizationTier = YdspOptimizationTier::baseline;
        baselineOptions.fastMath = false;

        YdspCompiler compiler;
        auto refGraphOwner = loopDistCompileGraph (source, compiler, baselineOptions);
        ASSERT_TRUE (refGraphOwner != nullptr);
        auto& refGraph = *refGraphOwner;
        auto optGraphOwner = loopDistCompileGraph (source, compiler);
        ASSERT_TRUE (optGraphOwner != nullptr);
        auto& optGraph = *optGraphOwner;
        ASSERT_TRUE (refGraph.prepare (48000.0, blockSize).wasOk());
        ASSERT_TRUE (optGraph.prepare (48000.0, blockSize).wasOk());

        std::vector<float> expected (static_cast<size_t> (blockSize), 0.0f);
        std::vector<float> actual (static_cast<size_t> (blockSize), 0.0f);
        YdspOutputBuffer refOut[] { Span<float> (expected) };
        YdspOutputBuffer optOut[] { Span<float> (actual) };
        ASSERT_EQ (YdspProcessResult::ok, refGraph.process ({ {}, refOut, blockSize }));
        ASSERT_EQ (YdspProcessResult::ok, optGraph.process ({ {}, optOut, blockSize }));

        for (int i = 0; i < blockSize; ++i)
            EXPECT_NEAR (expected[static_cast<size_t> (i)], actual[static_cast<size_t> (i)], 1.0e-4f) << "sample=" << i;
    }
}

TEST (YdspLoopDistributionTests, Float64StreamAdvancesWithTheSamples)
{
    const auto source = R"YDSP(
        processor P {
            input stream a;
            input stream float64 x;
            output stream s;
            state float z;
            process {
                z = z * 0.5 + tanh (a * 1.5);
                s = tanh (z * 0.7) + float32 (x);
            }
        }
        graph G { node p = P; input p.a; input p.x; output p.s; }
    )YDSP";

    for (const int blockSize : { 63, 64, 65, 129 })
    {
        SCOPED_TRACE (blockSize);

        YdspCompiler compiler;
        auto graphOwner = loopDistCompileGraph (source, compiler);
        ASSERT_TRUE (graphOwner != nullptr);
        auto& graph = *graphOwner;
        ASSERT_TRUE (graph.prepare (48000.0, blockSize).wasOk());

        const auto a = loopDistMakeSignal (blockSize);
        std::vector<double> x (a.size());
        std::vector<float> s (a.size());

        for (size_t i = 0; i < x.size(); ++i)
            x[i] = 0.01 * static_cast<double> (i);

        const YdspInputBuffer inputs[] { Span<const float> (a), Span<const double> (x) };
        YdspOutputBuffer outputs[] { Span<float> (s) };
        ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, blockSize }));

        float z = 0.0f;

        for (size_t i = 0; i < s.size(); ++i)
        {
            z = z * 0.5f + std::tanh (a[i] * 1.5f);
            EXPECT_NEAR (std::tanh (z * 0.7f) + static_cast<float> (x[i]), s[i], 1.0e-4f) << "sample " << i;
        }
    }
}
