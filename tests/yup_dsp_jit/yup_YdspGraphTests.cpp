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

#include "yup_YdspTestPatches.h"
#include "yup_YdspAllocationCounter.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <tuple>
#include <atomic>
#include <thread>

namespace yup::test
{

namespace
{

using patches::compilePatch;
using patches::makeRamp;

void runProcess32 (yup::YdspAudioGraph& graph,
                   const float* const* inputs,
                   float* const* outputs,
                   int numSamples)
{
    std::vector<yup::YdspInputBuffer> inputBuffers;
    inputBuffers.reserve (static_cast<size_t> (graph.getInputStreamCount()));

    for (int i = 0; i < graph.getInputStreamCount(); ++i)
        inputBuffers.emplace_back (yup::Span<const float> (inputs[i], static_cast<size_t> (numSamples)));

    std::vector<yup::YdspOutputBuffer> outputBuffers;
    outputBuffers.reserve (static_cast<size_t> (graph.getOutputStreamCount()));

    for (int i = 0; i < graph.getOutputStreamCount(); ++i)
        outputBuffers.emplace_back (yup::Span<float> (outputs[i], static_cast<size_t> (numSamples)));

    graph.process (yup::YdspProcessRequest { inputBuffers, outputBuffers, numSamples });
}

void runProcess (yup::YdspAudioGraph& graph,
                 const float* const* inputs,
                 int numInputs,
                 float* const* outputs,
                 int numOutputs,
                 int numSamples,
                 const yup::MidiBuffer* midi = nullptr,
                 const yup::YdspAutomationEvent* automation = nullptr,
                 int numAutomationEvents = 0)
{
    std::vector<yup::YdspInputBuffer> inputBuffers;
    inputBuffers.reserve (static_cast<size_t> (numInputs));

    for (int i = 0; i < numInputs; ++i)
        inputBuffers.emplace_back (yup::Span<const float> (inputs[i], static_cast<size_t> (numSamples)));

    std::vector<yup::YdspOutputBuffer> outputBuffers;
    outputBuffers.reserve (static_cast<size_t> (numOutputs));

    for (int i = 0; i < numOutputs; ++i)
        outputBuffers.emplace_back (yup::Span<float> (outputs[i], static_cast<size_t> (numSamples)));

    const yup::MidiBuffer* processEventInputs[] { midi };

    graph.process (yup::YdspProcessRequest {
        inputBuffers,
        outputBuffers,
        numSamples,
        yup::Span<const yup::MidiBuffer*> (processEventInputs, graph.getEventInputCount() > 0 ? 1 : 0),
        yup::Span<const yup::YdspAutomationEvent> (automation, static_cast<size_t> (numAutomationEvents))
    });
}

void dumpAsmOnFailure (const YdspAudioGraph& graph)
{
    if (::testing::Test::HasFailure())
    {
        const auto asmText = graph.getDiagnostics().toString();

        if (! asmText.isEmpty())
            std::cout << "\n[AsmJit] graph kernels:\n"
                      << asmText << std::endl;
    }
}

} // namespace

//==============================================================================

TEST (YdspJitGraphTests, NodeArraysZipAndSumIndependentInstances)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor Sum {
            input stream in;
            output stream out;
            input parameter float gain = 1.0;
            state float total;
            process { total = total + in * gain; out = total; }
        }
        graph G {
            input stream x;
            output stream first, mix;
            node a[2] = Sum (gain = 2.0);
            node b[2] = Sum;
            connection {
                x -> a.in;
                a.out -> b.in;
                b[0].out -> first;
                b.out -> mix;
            }
        }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph) << compiler.getDiagnostics().toString();
    ASSERT_TRUE (graph->prepare (44100.0, 3).wasOk());
    graph->setParameter ("a[1].gain", 3.0f);

    const float input[] { 1, 0, 1 };
    const float* inputs[] { input };
    float first[3] {}, mix[3] {};
    float* outputs[] { first, mix };
    runProcess32 (*graph, inputs, outputs, 3);
    EXPECT_FLOAT_EQ (first[2], 8.0f);
    EXPECT_FLOAT_EQ (mix[2], 20.0f);
}

TEST (YdspJitGraphTests, NodeArrayFeedbackUsesSeparateDelayLines)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor Echo {
            input stream in, previous;
            output stream out;
            process { out = in + previous; }
        }
        graph G {
            input stream x, y;
            output stream a, b;
            node e[2] = Echo;
            connection {
                x -> e[0].in; y -> e[1].in;
                e.out -> [1] -> e.previous;
                e[0].out -> a; e[1].out -> b;
            }
        }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph) << compiler.getDiagnostics().toString();
    ASSERT_TRUE (graph->prepare (44100.0, 3).wasOk());
    const float x[] { 1, 0, 0 }, y[] { 0, 2, 0 };
    const float* inputs[] { x, y };
    float a[3] {}, b[3] {};
    float* outputs[] { a, b };
    runProcess32 (*graph, inputs, outputs, 3);
    EXPECT_FLOAT_EQ (a[2], 1.0f);
    EXPECT_FLOAT_EQ (b[2], 2.0f);
}

TEST (YdspJitGraphTests, StreamBusesZipAcrossSubgraphsAndKeepHostChannelOrder)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor P { input stream in; output stream out; process { out = in * 2.0; } }
        graph Pair {
            input stream x[2]; output stream y[2];
            node p[2] = P;
            connection { x -> p.in; p.out -> y; }
        }
        graph Main (N: int = 2) [[ main ]] {
            input stream x[N]; output stream mix, y[N];
            node pair = Pair;
            connection {
                x -> pair.x;
                pair.y[N - 1] -> y[0]; pair.y[0] -> y[N - 1];
                pair.y -> mix;
            }
        }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph) << compiler.getDiagnostics().toString();
    ASSERT_TRUE (graph->prepare (44100.0, 1).wasOk());
    const float left = 3, right = -1;
    const float* inputs[] { &left, &right };
    float mix {}, a {}, b {};
    float* outputs[] { &mix, &a, &b };
    runProcess32 (*graph, inputs, outputs, 1);
    EXPECT_FLOAT_EQ (mix, 4);
    EXPECT_FLOAT_EQ (a, -2);
    EXPECT_FLOAT_EQ (b, 6);
}

TEST (YdspJitGraphTests, RejectsInvalidNodeArraySizesAndConnections)
{
    const auto rejects = [] (String body, String diagnostic)
    {
        YdspCompiler compiler;
        const auto result = compiler.compile (String (R"YDSP(
            processor P { input stream in; output stream out; process { out = in; } }
            graph G { input stream x; output stream y;
        )YDSP") + body + " }");
        EXPECT_FALSE (result.wasOk()) << body;
        EXPECT_TRUE (compiler.getDiagnostics().toString().contains (diagnostic)) << compiler.getDiagnostics().toString();
    };

    rejects ("node a[0] = P; connection { x -> a.in; a.out -> y; }", "node array size");
    rejects ("node a[257] = P; connection { x -> a.in; a.out -> y; }", "node array size");
    rejects ("node a = P; connection { x -> a[0].in; a.out -> y; }", "not an array");
    rejects ("node a[2] = P; connection { x -> a.in; a[2].out -> y; }", "out of range");
    rejects ("node a[2] = P; node b[3] = P; connection { x -> a.in; a.out -> b.in; b.out -> y; }", "same size");
    rejects ("input stream bus[3]; node a[2] = P; connection { bus -> a.in; a.out -> y; }", "same size");
    rejects ("input stream bus[2]; node a = P; connection { bus[2] -> a.in; a.out -> y; }", "out of range");
    rejects ("input stream bus[257]; node a = P; connection { bus -> a.in; a.out -> y; }", "channel count");
    rejects ("input stream x[2]; node a = P; connection { x -> a.in; a.out -> y; }", "Duplicate stream bus");
    rejects ("node a[16 * 16] = P; connection { " + String::repeatedString ("x -> a.in; ", 256) + "a.out -> y; }", "expanded connection limit");
}

TEST (YdspJitGraphTests, NodeArrayLimitIncludesInlinedSubgraphs)
{
    YdspCompiler compiler;
    const auto result = compiler.compile (R"YDSP(
        processor Tone { output stream out; process { out = 1.0; } }
        graph Layer {
            output stream out;
            node tones[17] = Tone;
            connection { tones.out -> out; }
        }
        graph G [[ main ]] {
            output stream out;
            node layers[256] = Layer;
            connection { layers.out -> out; }
        }
    )YDSP");
    EXPECT_FALSE (result.wasOk());
    EXPECT_TRUE (compiler.getDiagnostics().toString().contains ("expanded node limit")) << compiler.getDiagnostics().toString();
}

TEST (YdspJitGraphTests, ArrayReadBackAfterWriteMatchesMemory)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        let size = 4;

        processor P {
            input stream in;
            output stream out;

            state float bank[size];
            state float other[size];

            process {
                float sum = 0.0;

                for i in 0..size {
                    let j = size - 1 - i;

                    bank[i] = in + float (i);
                    sum = sum + bank[i];

                    other[i] = in * 2.0;
                    sum = sum + bank[i] + other[i];

                    bank[j] = in * 3.0;
                    sum = sum + bank[i];
                }

                out = sum;
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 4);

    std::vector<float> input { 1.0f, 2.0f, -0.5f, 0.25f };
    std::vector<float> output (4, 0.0f);

    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 4);

    const auto expected = [] (float v)
    {
        float bank[4] {}, other[4] {};
        auto sum = 0.0f;

        for (int i = 0; i < 4; ++i)
        {
            const auto j = 3 - i;

            bank[i] = v + static_cast<float> (i);
            sum += bank[i];

            other[i] = v * 2.0f;
            sum += bank[i] + other[i];

            bank[j] = v * 3.0f;
            sum += bank[i]; // j == i never happens for size 4, but the compiler cannot know
        }

        return sum;
    };

    for (int i = 0; i < 4; ++i)
        EXPECT_NEAR (expected (input[static_cast<size_t> (i)]), output[static_cast<size_t> (i)], 1e-4f)
            << "sample " << i;

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, OutputsReadBackAfterBranchesAndLoopsAreCurrent)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor P {
            input stream in;
            output stream branched;
            output stream branchedCopy;
            output stream looped;
            output stream loopedCopy;
            output stream early;
            output stream earlyCopy;
            state float z = 3.0;
            func leave (x: float): float {
                if (x > 0.0) { early = 0.0; return 1.0; }
                early = z;
                return 2.0;
            }
            process {
                branched = 1.0;
                if (in > 0.0) { branched = 2.0; } else { branched = branched + 4.0; }
                branchedCopy = branched;

                looped = 1.0;
                let start = in > 0.0 ? 0 : 3;
                for i in start..3 { looped = looped + in; }
                loopedCopy = looped;

                early = z;
                let result = leave (in);
                earlyCopy = early + result;
            }
        }
        graph G {
            node p = P;
            input p.in;
            output p.branched;
            output p.branchedCopy;
            output p.looped;
            output p.loopedCopy;
            output p.early;
            output p.earlyCopy;
        }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph) << compiler.getDiagnostics().toString();
    ASSERT_TRUE (graph->prepare (48000.0, 2).wasOk());

    const float input[] { 1.0f, -1.0f };
    const float expected[6][2] { { 2.0f, 5.0f }, { 2.0f, 5.0f }, { 4.0f, 1.0f }, { 4.0f, 1.0f }, { 0.0f, 3.0f }, { 1.0f, 5.0f } };
    float output[6][2] {};
    const float* inputs[] { input };
    float* outputs[] { output[0], output[1], output[2], output[3], output[4], output[5] };
    runProcess32 (*graph, inputs, outputs, 2);
    for (int stream = 0; stream < 6; ++stream)
        for (int i = 0; i < 2; ++i)
            EXPECT_FLOAT_EQ (expected[stream][i], output[stream][i]) << stream << " " << i;
}

TEST (YdspJitGraphTests, OutputsReadBackKeepTheirValueWhenItsSourceChanges)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor P {
            input stream in;
            output stream a;
            output stream aCopy;
            output stream b;
            output stream bCopy;
            output stream c;
            output stream cDelayed;
            state float z = 3.0;
            process {
                a = z;
                z = in;
                aCopy = a;

                float t = in;
                b = t;
                t += 1.0;
                bCopy = b;

                c = t';
                cDelayed = c';
            }
        }
        graph G {
            node p = P;
            input p.in;
            output p.a;
            output p.aCopy;
            output p.b;
            output p.bCopy;
            output p.c;
            output p.cDelayed;
        }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph) << compiler.getDiagnostics().toString();
    ASSERT_TRUE (graph->prepare (48000.0, 3).wasOk());

    const float input[] { 1.0f, 2.0f, 4.0f };
    const float expected[6][3] { { 3.0f, 1.0f, 2.0f }, { 3.0f, 1.0f, 2.0f }, { 1.0f, 2.0f, 4.0f }, { 1.0f, 2.0f, 4.0f }, { 0.0f, 2.0f, 3.0f }, { 0.0f, 0.0f, 2.0f } };
    float output[6][3] {};
    const float* inputs[] { input };
    float* outputs[] { output[0], output[1], output[2], output[3], output[4], output[5] };
    runProcess32 (*graph, inputs, outputs, 3);
    for (int stream = 0; stream < 6; ++stream)
        for (int i = 0; i < 3; ++i)
            EXPECT_FLOAT_EQ (expected[stream][i], output[stream][i]) << stream << " " << i;
}

TEST (YdspJitGraphTests, OperandsKeepTheirValueAcrossCallsThatWriteState)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor P {
            output stream difference;
            output stream total;
            state float counter;
            func advance (): float { counter += 1.0; return counter; }
            process {
                difference = advance() - advance();
                total = counter + advance();
            }
        }
        graph G { node p = P; output p.difference; output p.total; }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph) << compiler.getDiagnostics().toString();
    ASSERT_TRUE (graph->prepare (48000.0, 2).wasOk());

    float difference[2] {};
    float total[2] {};
    float* outputs[] { difference, total };
    runProcess32 (*graph, nullptr, outputs, 2);
    EXPECT_EQ (-1.0f, difference[0]);
    EXPECT_EQ (-1.0f, difference[1]);
    EXPECT_EQ (5.0f, total[0]);
    EXPECT_EQ (11.0f, total[1]);
}

TEST (YdspJitGraphTests, LocalsReadByPrevAreZeroWhenTheirBlockIsSkipped)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process { if (in > 0.0) { let x = in * 2.0; out = x - x'; } else { out = 0.0; } }
        }
        graph G { node p = P; input p.in; output p.out; }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph) << compiler.getDiagnostics().toString();
    ASSERT_TRUE (graph->prepare (48000.0, 4).wasOk());

    const float input[] { 1.0f, 3.0f, -1.0f, 1.0f };
    const float expected[] { 2.0f, 4.0f, 0.0f, 2.0f };
    float output[4] {};
    const float* inputs[] { input };
    float* outputs[] { output };
    runProcess32 (*graph, inputs, outputs, 4);
    for (int i = 0; i < 4; ++i)
        EXPECT_FLOAT_EQ (expected[i], output[i]) << i;
}

TEST (YdspJitGraphTests, SharedDelayTapsInABranchTrackEverySample)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process { out = in > 0.0 ? (in @ 1) : (in @ 2); }
        }
        graph G { node p = P; input p.in; output p.out; }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph) << compiler.getDiagnostics().toString();
    ASSERT_TRUE (graph->prepare (48000.0, 4).wasOk());

    const float input[] { 1.0f, -1.0f, 2.0f, -2.0f };
    const float expected[] { 0.0f, 0.0f, -1.0f, -1.0f };
    float output[4] {};
    const float* inputs[] { input };
    float* outputs[] { output };
    runProcess32 (*graph, inputs, outputs, 4);
    for (int i = 0; i < 4; ++i)
        EXPECT_FLOAT_EQ (expected[i], output[i]) << i;
}

TEST (YdspJitGraphTests, BoundsChecksStayWhereTheIndexIsNotProvenWhenItIsUsed)
{
    struct Case
    {
        const char* expression;
        bool checked;
    };

    // select() computes both arguments, and the operand of a delay runs at the
    // end of the sample, after `j` has changed.
    for (const auto& [expression, checked] : { Case { "i < 4 ? a[i] : 0.0", false },
                                               Case { "select (i < 4, a[i], 0.0)", true },
                                               Case { "a[j]'", true },
                                               Case { "mem (a[j])", true } })
    {
        SCOPED_TRACE (expression);
        const auto source = String (R"YDSP(
            processor P {
                input stream in;
                output stream out;
                state float a[4];
                process {
                    let i = int (in) & 7;
                    int j = 2;
                    a[0] = in;
                    out = EXPRESSION;
                    j = 9 + int (in);
                }
            }
            graph G { node p = P; input p.in; output p.out; }
        )YDSP").replace ("EXPRESSION", expression);

        YdspDiagnostics diagnostics;
        YdspLexer lexer (source, diagnostics);
        YdspParser parser (lexer.tokenize(), diagnostics);
        auto program = parser.parseProgram();
        ASSERT_NE (nullptr, program) << diagnostics.toString();
        YdspSemanticAnalyzer analyzer (diagnostics);
        const auto analyzed = analyzer.analyze (std::move (program));
        ASSERT_NE (nullptr, analyzed) << diagnostics.toString();
        YdspOptimizer optimizer (diagnostics);
        const auto ir = optimizer.build (*analyzed);
        ASSERT_NE (nullptr, ir) << diagnostics.toString();

        const auto& blocks = ir->kernels.front()->blocks;
        EXPECT_EQ (checked, std::any_of (blocks.begin(), blocks.end(), [] (const YdspIrBlock& block)
        {
            return std::any_of (block.insts.begin(), block.insts.end(), [] (const YdspIrInst& inst) { return inst.op == YdspIrOp::ltUI; });
        }));
    }
}

TEST (YdspJitGraphTests, SelectsSharingAndReusingComparisons)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Selects {
            input stream in;
            output stream out;

            process {
                let wide = in > 0.25;
                let a = select (wide, 1.0, 2.0);
                let b = select (wide, 10.0, 20.0);

                float x = in;
                let isBig = x > 0.5;
                x = x * 100.0;
                let moved = select (isBig, x, -x);

                let plain = select (in < 0.0, -1.0, 1.0);

                out = a + b + moved + plain;
            }
        }
        graph G { input stream x; output stream y; node s = Selects; connection { x -> s.in; s.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 4);

    std::vector<float> input { -1.0f, 0.3f, 0.75f, 0.0f };
    std::vector<float> output (4, 0.0f);

    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 4);

    const auto expected = [] (float v)
    {
        const auto a = v > 0.25f ? 1.0f : 2.0f;
        const auto b = v > 0.25f ? 10.0f : 20.0f;
        const auto isBig = v > 0.5f;
        const auto x = v * 100.0f;
        const auto moved = isBig ? x : -x;
        const auto plain = v < 0.0f ? -1.0f : 1.0f;

        return a + b + moved + plain;
    };

    for (int i = 0; i < 4; ++i)
        EXPECT_NEAR (expected (input[static_cast<size_t> (i)]), output[static_cast<size_t> (i)], 1e-4f)
            << "sample " << i;

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, NegatingZeroProducesNegativeZero)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Neg {
            input stream in;
            output stream out;
            process { out = -in; }
        }
        graph G { input stream x; output stream y; node n = Neg; connection { x -> n.in; n.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 8);

    std::vector<float> input { 0.0f, -0.0f, 1.0f, -1.0f, 0.0f, 0.0f, 0.0f, 0.0f };
    std::vector<float> output (8, 1.0f);

    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 8);

    EXPECT_TRUE (std::signbit (output[0])) << "-(+0.0) must be -0.0";
    EXPECT_FALSE (std::signbit (output[1])) << "-(-0.0) must be +0.0";
    EXPECT_EQ (-1.0f, output[2]);
    EXPECT_EQ (1.0f, output[3]);

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, SamplerReadsOwnedPlanarDataAtSourceRateAndZeroPads)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor Sampler {
            output stream out;
            state float position = 0.0;
            process {
                let frame = int (position) - 1;
                out = readSample (sampleChannels - 1, frame)
                    + readSample (0, frame - sampleFrames)
                    + readSample (-1, frame) + readSample (sampleChannels, frame);
                position = position + sampleSourceRate / sampleRate;
            }
        }
        graph G { node s = Sampler; output s.out; }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph);
    ASSERT_TRUE (graph->prepare (48000.0, 10).wasOk());
    std::array<float, 10> samples {};
    YdspOutputBuffer outputs[] { Span<float> (samples) };
    YdspProcessRequest request { {}, outputs, 10 };
    ASSERT_EQ (YdspProcessResult::ok, graph->process (request));
    EXPECT_EQ ((std::array<float, 10> {}), samples);
    {
        AudioBuffer<float> source (2, 2);
        source.setSample (0, 0, 1.0f);
        source.setSample (0, 1, 2.0f);
        source.setSample (1, 0, 3.0f);
        source.setSample (1, 1, 4.0f);
        ASSERT_TRUE (graph->bindSample (source, 24000.0).wasOk());
        source.clear();
        EXPECT_TRUE (graph->bindSample (source, 0.0).failed());
    }
    graph->reset();
#if YUP_ENABLE_ALLOCATION_HOOKS
    YdspAllocationCounter allocations;
    allocations.start();
#endif
    const auto result = graph->process (request);
#if YUP_ENABLE_ALLOCATION_HOOKS
    EXPECT_EQ (0u, allocations.stop());
#endif
    ASSERT_EQ (YdspProcessResult::ok, result);
    EXPECT_EQ ((std::array<float, 10> { 0, 0, 3, 3, 4, 4, 1, 1, 2, 2 }), samples);
}

TEST (YdspJitGraphTests, SelectsIndependentSamplesPerFrameAndReplacesOneSlot)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor Player {
            output stream out;
            state int slot = -1;
            process {
                out = readSample (slot, sampleChannels (slot) - 1, sampleFrames (slot) - 1)
                    * sampleSourceRate (slot) / sampleRate + float (sampleCount);
                slot += 1;
            }
        }
        graph G { node p = Player; output p.out; }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph) << compiler.getDiagnostics().toString();
    AudioBuffer<float> a (1, 1), b (2, 3);
    a.setSample (0, 0, 4.0f);
    b.clear();
    b.setSample (1, 2, 3.0f);
    EXPECT_TRUE (graph->bindSample (-1, a, 48000.0).failed());
    EXPECT_TRUE (graph->bindSample (1, a, 48000.0).failed());
    ASSERT_TRUE (graph->bindSample (a, 24000.0).wasOk());
    ASSERT_TRUE (graph->bindSample (1, b, 48000.0).wasOk());
    b.clear();
    const float* channels[] { b.getReadPointer (0), b.getReadPointer (1) };
    EXPECT_TRUE (graph->bindSample (1, channels, std::numeric_limits<int>::max(), 48000.0).failed());
    channels[1] = nullptr;
    EXPECT_TRUE (graph->bindSample (1, channels, 3, 48000.0).failed());
    EXPECT_TRUE (graph->bindSample (1, {}, 3, 48000.0).failed());
    ASSERT_TRUE (graph->prepare (48000.0, 4).wasOk());
    std::array<float, 4> output {};
    YdspOutputBuffer outputs[] { Span<float> (output) };
    ASSERT_EQ (YdspProcessResult::ok, graph->process ({ {}, outputs, 4 }));
    EXPECT_EQ ((std::array<float, 4> { 2, 4, 5, 2 }), output);
    ASSERT_TRUE (graph->bindSample (0, a, 48000.0).wasOk());
    EXPECT_TRUE (graph->bindSample (1, b, -1.0).failed());
    graph->reset();
    ASSERT_EQ (YdspProcessResult::ok, graph->process ({ {}, outputs, 4 }));
    EXPECT_EQ ((std::array<float, 4> { 2, 6, 5, 2 }), output);
}

TEST (YdspJitGraphTests, RangesMapLinearlyAndClampNormalizedValues)
{
    const auto check = [&]<typename Sample> (const char* type)
    {
        SCOPED_TRACE (type);
        const auto source = String (R"YDSP(
            import std.math.Ranges as ranges;
            processor Probe {
                input stream Scalar x;
                input stream Scalar a;
                input stream Scalar b;
                input stream Scalar t;
                output stream Scalar mapped;
                output stream Scalar normalized;
                output stream Scalar restored;
                process {
                    mapped = ranges.mapLinear (x, a, b, Scalar (6), Scalar (2));
                    normalized = ranges.toNormalized (x, a, b);
                    restored = ranges.fromNormalized (t, a, b);
                }
            }
            graph Main {
                node p = Probe;
                input p.x;
                input p.a;
                input p.b;
                input p.t;
                output p.mapped;
                output p.normalized;
                output p.restored;
            }
        )YDSP").replace ("Scalar", type);

        YdspCompiler compiler;
        auto compiled = compiler.compile (source);
        ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();
        auto& graph = *compiled.getReference();
        constexpr int frames = 7;
        ASSERT_TRUE (graph.prepare (48000.0, frames).wasOk());
        const Sample x[] { 2, 10, 4, 4, 0, 12, 8 };
        const Sample a[] { 2, 2, 2, 10, 2, 2, 5 };
        const Sample b[] { 10, 10, 10, 2, 10, 10, 5 };
        const Sample t[] { 0, 1, 0.25, 0.25, -1, 2, 0.5 };
        const YdspInputBuffer inputs[] { Span<const Sample> (x), Span<const Sample> (a), Span<const Sample> (b), Span<const Sample> (t) };
        std::array<Sample, frames> mapped {}, normalized {}, restored {};
        YdspOutputBuffer outputs[] { Span<Sample> (mapped), Span<Sample> (normalized), Span<Sample> (restored) };
        ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, frames }));
        EXPECT_EQ ((std::array<Sample, frames> { 6, 2, 5, 3, 7, 1, 6 }), mapped);
        EXPECT_EQ ((std::array<Sample, frames> { 0, 1, 0.25, 0.75, 0, 1, 0 }), normalized);
        EXPECT_EQ ((std::array<Sample, frames> { 2, 10, 4, 8, 2, 10, 5 }), restored);
    };

    check.operator()<float> ("float32");
    check.operator()<double> ("float64");
}

TEST (YdspJitGraphTests, MidiConversionsPreserveBendEndpointsAndShapeVelocity)
{
    const auto check = [&]<typename Sample> (const char* type)
    {
        SCOPED_TRACE (type);
        const auto source = String (R"YDSP(
            import std.midi.Conversions as convert;
            processor Probe {
                input stream Scalar wheel, cc, velocity, exponent;
                output stream Scalar bend, normalized, gain;
                process {
                    bend = convert.pitchBendToSemitones (wheel, Scalar (12));
                    normalized = convert.controllerToNormalized (cc);
                    gain = convert.velocityCurve (velocity, exponent);
                }
            }
            graph Main {
                node p = Probe;
                input p.wheel; input p.cc; input p.velocity; input p.exponent;
                output p.bend; output p.normalized; output p.gain;
            }
        )YDSP").replace ("Scalar", type);

        YdspCompiler compiler;
        auto compiled = compiler.compile (source);
        ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();
        auto& graph = *compiled.getReference();
        constexpr int frames = 7;
        ASSERT_TRUE (graph.prepare (48000.0, frames).wasOk());
        const Sample wheel[] { -1, 0, 4096, 8192, 12288, 16383, 16384 };
        const Sample cc[] { -1, 0, 1, 64, 126, 127, 128 };
        const Sample velocity[] { -1, 0, 0.5, 0.25, 0.75, 1, 2 };
        const Sample exponent[] { 2, 0.5, 2, 0.5, 0, 2, 2 };
        const YdspInputBuffer inputs[] { Span<const Sample> (wheel), Span<const Sample> (cc), Span<const Sample> (velocity), Span<const Sample> (exponent) };
        std::array<Sample, frames> bend {}, normalized {}, gain {};
        YdspOutputBuffer outputs[] { Span<Sample> (bend), Span<Sample> (normalized), Span<Sample> (gain) };
        ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, frames }));

        EXPECT_EQ (-12, bend[0]);
        EXPECT_EQ (-12, bend[1]);
        EXPECT_EQ (-6, bend[2]);
        EXPECT_EQ (0, bend[3]);
        EXPECT_NEAR (12.0 * 4096 / 8191, bend[4], 1e-6);
        EXPECT_EQ (12, bend[5]);
        EXPECT_EQ (12, bend[6]);
        for (size_t i = 0; i < frames; ++i)
            EXPECT_NEAR (std::clamp (cc[i] / 127.0, 0.0, 1.0), normalized[i], 1e-7);
        EXPECT_EQ ((std::array<Sample, frames> { 0, 0, 0.25, 0.5, 0.75, 1, 1 }), gain);
    };

    check.operator()<float> ("float32");
    check.operator()<double> ("float64");
}

TEST (YdspJitGraphTests, SlewLimitsEachDirectionAtTheExplicitRateWithoutOvershoot)
{
    const auto check = [&]<typename Sample> (const char* type)
    {
        SCOPED_TRACE (type);
        const auto source = String (R"YDSP(
            import std.synth.Smoothing as smoothing;
            processor Probe {
                input stream Scalar target, rise, fall, rate;
                output stream Scalar out;
                state Scalar level;
                process {
                    level = smoothing.slew (level, target, rise, fall, rate);
                    out = level;
                }
            }
            graph Main {
                node p = Probe;
                input p.target;
                input p.rise;
                input p.fall;
                input p.rate;
                output p.out;
            }
        )YDSP").replace ("Scalar", type);

        YdspCompiler compiler;
        auto compiled = compiler.compile (source);
        ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();
        auto& graph = *compiled.getReference();
        constexpr int frames = 14;
        ASSERT_TRUE (graph.prepare (48000.0, frames).wasOk());
        const Sample target[] { 0.625, 0.625, 0.625, 0.625, -0.5, -0.5, -0.5, 1, 1, -1, -1, 1, -1, 1 };
        const Sample rise[] { 2, 2, 2, 2, 2, 2, 2, 0, -2, 2, 2, 2, 2, 2 };
        const Sample fall[] { 4, 4, 4, 4, 4, 4, 4, 4, 4, 0, -4, 4, 4, 0 };
        const Sample rate[] { 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 0, -8, 4 };
        const YdspInputBuffer inputs[] { Span<const Sample> (target), Span<const Sample> (rise), Span<const Sample> (fall), Span<const Sample> (rate) };
        std::array<Sample, frames> output {};
        YdspOutputBuffer outputs[] { Span<Sample> (output) };
        ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, frames }));
        EXPECT_EQ ((std::array<Sample, frames> { 0.25, 0.5, 0.625, 0.625, 0.125, -0.375, -0.5, -0.5, -0.5, -0.5, -0.5, -0.5, -0.5, 0 }), output);
    };

    check.operator()<float> ("float32");
    check.operator()<double> ("float64");
}

TEST (YdspJitGraphTests, SamplePlaybackInterpolatesAcrossLoopSeamsAndStopsOneShots)
{
    YdspCompiler compiler;
    auto compiled = compiler.compile (R"YDSP(
        import std.math.SamplePlayback as player;
        processor Probe {
            output stream line, curve, loopLine, loopCurve;
            state float64 once, repeated;
            process {
                line = player.linear (1, 1, once, false);
                curve = player.cubic (1, 1, once, false);
                loopLine = player.linear (1, 1, repeated, true);
                loopCurve = player.cubic (1, 1, repeated, true);
                once = player.advance (1, once, 1.0, false);
                repeated = player.advance (1, repeated, 17.0, true);
            }
        }
        graph G {
            node p = Probe;
            output p.line;
            output p.curve;
            output p.loopLine;
            output p.loopCurve;
        }
    )YDSP");
    ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();
    auto& graph = *compiled.getReference();
    ASSERT_TRUE (graph.prepare (48000.0, 10).wasOk());
    std::array<float, 10> line {}, curve {}, loopLine {}, loopCurve {};
    YdspOutputBuffer outputs[] { Span<float> (line), Span<float> (curve), Span<float> (loopLine), Span<float> (loopCurve) };
    ASSERT_EQ (YdspProcessResult::ok, graph.process ({ {}, outputs, 10 }));
    EXPECT_EQ ((std::array<float, 10> {}), loopCurve);

    AudioBuffer<float> source (2, 4);
    source.clear();
    for (int i = 0; i < 4; ++i)
        source.setSample (1, i, static_cast<float> (i * i));

    ASSERT_TRUE (graph.bindSample (source, 48000.0).wasOk());
    ASSERT_TRUE (graph.bindSample (1, source, 24000.0).wasOk());
    ASSERT_EQ (YdspProcessResult::ok, graph.process ({ {}, outputs, 10 }));

    // At half frames the Hermite weights are (-1, 9, 9, -1) / 16.
    // At 17x, each step skips two whole loops plus half a frame.
    EXPECT_EQ ((std::array<float, 10> { 0, 0.5f, 1, 2.5f, 4, 6.5f, 9, 4.5f, 0, 0 }), line);
    EXPECT_EQ ((std::array<float, 10> { 0, 0.3125f, 1, 2.25f, 4, 7.25f, 9, 4.8125f, 0, 0 }), curve);
    EXPECT_EQ ((std::array<float, 10> { 0, 0.5f, 1, 2.5f, 4, 6.5f, 9, 4.5f, 0, 0.5f }), loopLine);
    EXPECT_EQ ((std::array<float, 10> { 0, -0.25f, 1, 2.25f, 4, 7.25f, 9, 4.75f, 0, -0.25f }), loopCurve);

    AudioBuffer<float> single (2, 1);
    single.clear();
    single.setSample (1, 0, 4.0f);
    ASSERT_TRUE (graph.bindSample (1, single, 24000.0).wasOk());
    graph.reset();
    ASSERT_EQ (YdspProcessResult::ok, graph.process ({ {}, outputs, 10 }));
    EXPECT_EQ ((std::array<float, 10> { 4, 2.25f }), curve);
    for (auto sample : loopCurve)
        EXPECT_EQ (4.0f, sample);
}

TEST (YdspJitGraphTests, NeuralEffectMatchesDenseReferenceAndBypassesInvalidWeights)
{
    const auto synths = yup::test::patches::exampleSynthsFolder();
    if (! synths.isDirectory())
        GTEST_SKIP() << "example synth folder not available on this platform";

    YdspCompiler compiler;
    auto compiled = compiler.compile (R"YDSP(
        import samples.Neural as fx;
        graph G {
            input stream x;
            output stream y;
            node model = fx.DenseTanh (slot = 1);
            connection { x -> model.in; model.out -> y; }
        }
    )YDSP", synths.getChildFile ("Probe.ydsp").getFullPathName());
    ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();
    auto& graph = *compiled.getReference();
    ASSERT_TRUE (graph.prepare (48000.0, 7).wasOk());

    const std::array<float, 7> input { -2, -0.75f, -0.125f, 0, 0.25f, 0.875f, 3 };
    std::array<float, 7> output {};
    const YdspInputBuffer inputs[] { Span<const float> (input) };
    YdspOutputBuffer outputs[] { Span<float> (output) };
    const auto checkBypass = [&]
    {
        output.fill (0);
        ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, 7 }));
        EXPECT_EQ (input, output);
    };

    float weights[] { 1, -2, 0.5f, 3, 0.25f, -0.5f, 0.125f, -0.25f, -1, 0.25f, 2, 0.5f, 0.125f, 0 };
    const float* mono[] { weights };
    const float* stereo[] { weights, weights };
    ASSERT_TRUE (graph.bindSample (0, mono, 13, 44100.0).wasOk());
    checkBypass();
    ASSERT_TRUE (graph.bindSample (1, mono, 12, 44100.0).wasOk());
    checkBypass();
    ASSERT_TRUE (graph.bindSample (1, mono, 14, 44100.0).wasOk());
    checkBypass();
    ASSERT_TRUE (graph.bindSample (1, stereo, 13, 44100.0).wasOk());
    checkBypass();

    ASSERT_TRUE (graph.bindSample (1, mono, 13, 44100.0).wasOk());
    ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, 7 }));
    for (size_t i = 0; i < input.size(); ++i)
    {
        const double x = input[i];
        const double expected = std::tanh (0.125 - std::tanh (x + 0.25)
                                           + 0.25 * std::tanh (-2 * x - 0.5)
                                           + 2 * std::tanh (0.5 * x + 0.125)
                                           + 0.5 * std::tanh (3 * x - 0.25));
        EXPECT_NEAR (expected, output[i], 1.0e-6) << i;
    }

    for (const float invalid : { std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN() })
    {
        weights[12] = invalid;
        ASSERT_TRUE (graph.bindSample (1, mono, 13, 44100.0).wasOk());
        checkBypass();
    }
}

TEST (YdspJitGraphTests, TransportSnapshotSurvivesAutomationAndEventSplits)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor Transport {
            input event notes;
            input parameter float offset = 0.0;
            output stream out;
            state float captured = 0.0;
            event notes (e: noteOn) {
                let active = hostPlaying && hostRecording && hostLooping && hostHasLoopPoints;
                captured = active && hostLoopStart < hostLoopEnd ? float (hostPpq) : -hostTempo;
            }
            process { out = (hostPlaying ? hostTempo : -hostTempo) + captured + offset; }
        }
        processor Position {
            output stream float64 beat;
            output stream float64 bar;
            output stream int64 timeline;
            output stream int meter;
            process {
                beat = hostPpq;
                bar = hostBarStart;
                timeline = hostTimeInSamples;
                let available = hostHasPosition && hostHasTempo && hostHasPpq && hostHasBarStart
                             && hostHasTimeSignature && hostHasTimeInSamples;
                meter = (available ? 10000 : 0) + hostNumerator * 100 + hostDenominator;
            }
        }
        graph G {
            node t = Transport;
            node p = Position;
            input t.notes;
            output t.out;
            output p.beat;
            output p.bar;
            output p.timeline;
            output p.meter;
        }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph);
    ASSERT_TRUE (graph->prepare (512.0, 17).wasOk());

    std::array<float, 17> samples {};
    std::array<double, 17> beats {}, bars {};
    std::array<int64_t, 17> timeline {};
    std::array<int32_t, 17> meter {};
    YdspOutputBuffer outputs[] { Span<float> (samples), Span<double> (beats), Span<double> (bars),
                                 Span<int64_t> (timeline), Span<int32_t> (meter) };
    YdspProcessRequest request { {}, outputs, 17 };
    ASSERT_EQ (YdspProcessResult::ok, graph->process (request));
    EXPECT_FLOAT_EQ (-120.0f, samples.front());
    EXPECT_EQ (404, meter.front());
    EXPECT_EQ (0, timeline.back());
    EXPECT_EQ (0.0, beats.back());
    EXPECT_EQ (0.0, bars.back());

    MidiBuffer midi;
    midi.addEvent (MidiMessage::noteOn (1, 60, static_cast<uint8> (100)), 7);
    const MidiBuffer* inputs[] { &midi };
    const YdspAutomationEvent step { graph->getParameterSlot ("t.offset"), 11, 1.0f };
    request.eventInputs = { inputs, 1 };
    request.automation = { &step, 1 };
    AudioPlayHead::PositionInfo position;
    constexpr int64 origin = (int64 (1) << 53) + 1;
    position.setTimeInSamples (origin);
    position.setTimeSignature (AudioPlayHead::TimeSignature { 7, 8 });
    position.setPpqPosition (3.375);
    position.setPpqPositionOfLastBarStart (0.0);
    position.setBpm (60.0);
    position.setIsPlaying (true);
    position.setIsRecording (true);
    position.setIsLooping (true);
    position.setLoopPoints (AudioPlayHead::LoopPoints { 0.0, 3.5 });
    request.transport = &position;
    request.transportSampleOffset = 56;
#if YUP_ENABLE_ALLOCATION_HOOKS
    YdspAllocationCounter allocations;
    allocations.start();
#endif
    const auto result = graph->process (request);
#if YUP_ENABLE_ALLOCATION_HOOKS
    EXPECT_EQ (0u, allocations.stop());
#endif
    ASSERT_EQ (YdspProcessResult::ok, result);
    for (size_t i = 0; i < samples.size(); ++i)
    {
        const float captured = i < 7 ? 0.0f : 3.375f + 63.0f / 512.0f;
        EXPECT_FLOAT_EQ (60.0f + captured + (i < 11 ? 0.0f : 1.0f), samples[i]);
        EXPECT_EQ (origin + 56 + static_cast<int64_t> (i), timeline[i]);
        EXPECT_DOUBLE_EQ (3.375 + (56.0 + static_cast<double> (i)) / 512.0, beats[i]);
        EXPECT_DOUBLE_EQ (i < 8 ? 0.0 : 3.5, bars[i]);
        EXPECT_EQ (10708, meter[i]);
    }

    request.automation = {};
    request.eventInputs = {};
    position.setPpqPosition (0.0);
    position.setTimeInSamples (0);
    request.transportSampleOffset = 0;
    ASSERT_EQ (YdspProcessResult::ok, graph->process (request));
    EXPECT_DOUBLE_EQ (0.0, beats.front());
    EXPECT_DOUBLE_EQ (16.0 / 512.0, beats.back());
    EXPECT_DOUBLE_EQ (0.0, bars.front());
    EXPECT_EQ (0, timeline.front());

    position.setPpqPosition (3.375);
    position.setTimeInSamples (origin);
    request.transportSampleOffset = 56;
    position.setIsPlaying (false);
    position.setIsRecording (false);
    graph->setParameterBySlot (step.parameterSlot, 0.0f);
    for (double bpm : { 0.0, -1.0, std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::max() })
    {
        position.setBpm (bpm);
        ASSERT_EQ (YdspProcessResult::ok, graph->process (request));
        EXPECT_FLOAT_EQ (-120.0f + 3.375f + 63.0f / 512.0f, samples.front());
        EXPECT_EQ (708, meter.front());
        EXPECT_DOUBLE_EQ (3.375, beats.back());
        EXPECT_EQ (origin, timeline.back());
    }

    position = {};
    position.setIsPlaying (true);
    ASSERT_EQ (YdspProcessResult::ok, graph->process (request));
    EXPECT_DOUBLE_EQ (0.0, beats.back());
    EXPECT_DOUBLE_EQ (0.0, bars.back());
    EXPECT_EQ (0, timeline.back());

    position.setPpqPosition (123456789.125);
    position.setTimeInSamples (std::numeric_limits<int64_t>::max() - 1);
    request.transportSampleOffset = 0;
    ASSERT_EQ (YdspProcessResult::ok, graph->process (request));
    EXPECT_DOUBLE_EQ (123456789.125 + 16.0 / 256.0, beats.back());
    EXPECT_DOUBLE_EQ (0.0, bars.back());
    EXPECT_EQ (std::numeric_limits<int64_t>::max(), timeline.back());

    request.transportSampleOffset = -1;
    EXPECT_EQ (YdspProcessResult::invalidArgument, graph->process (request));
}

TEST (YdspJitGraphTests, TransportChangesReplaceTheSnapshotBeforeHandlersAndAcrossNodes)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor Clock {
            input event notes;
            input parameter float offset = 0.0;
            output stream out;
            state float captured = 0.0;
            event notes (e: noteOn) { captured = hostTempo + float (hostTimeInSamples); }
            process { out = captured + offset + float (hostPpq); }
        }
        processor Timeline {
            output stream int64 frames;
            process { frames = hostTimeInSamples; }
        }
        graph G {
            node c = Clock;
            node t = Timeline;
            input c.notes;
            output c.out;
            output t.frames;
        }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph);
    ASSERT_TRUE (graph->prepare (512.0, 8).wasOk());

    std::array<float, 8> samples {};
    std::array<int64_t, 8> frames {};
    YdspOutputBuffer outputs[] { Span<float> (samples), Span<int64_t> (frames) };
    MidiBuffer midi;
    midi.addEvent (MidiMessage::noteOn (1, 60, static_cast<uint8> (100)), 2);
    const MidiBuffer* inputs[] { &midi };
    const YdspAutomationEvent step { graph->getParameterSlot ("c.offset"), 4, 1.0f };
    YdspProcessRequest request { {}, outputs, 8, inputs, { &step, 1 } };
    AudioPlayHead::PositionInfo start, seek, stop;
    start.setIsPlaying (true);
    start.setTimeInSamples (10);
    seek.setIsPlaying (true);
    seek.setTimeInSamples (100);
    seek.setPpqPosition (3.0);
    seek.setBpm (60.0);
    stop.setTimeInSamples (-8);
    request.transport = &start;
    request.transportSampleOffset = 5;
    request.transportChanges = { static_cast<const YdspTransportChange*> (nullptr), 1 };
    EXPECT_EQ (YdspProcessResult::invalidArgument, graph->process (request));
    YdspTransportChange changes[] { { 2, &seek }, { 6, &stop } };
    request.transportChanges = changes;
    for (int invalid : { -1, 1, 2, 8 })
    {
        changes[1].sampleOffset = invalid;
        EXPECT_EQ (YdspProcessResult::invalidArgument, graph->process (request));
    }
    changes[1] = { 6, nullptr };
    EXPECT_EQ (YdspProcessResult::invalidArgument, graph->process (request));
    EXPECT_EQ (0, frames.front());
    changes[1].position = &stop;
#if YUP_ENABLE_ALLOCATION_HOOKS
    YdspAllocationCounter allocations;
    allocations.start();
#endif
    const auto result = graph->process (request);
#if YUP_ENABLE_ALLOCATION_HOOKS
    EXPECT_EQ (0u, allocations.stop());
#endif
    ASSERT_EQ (YdspProcessResult::ok, result);
    EXPECT_EQ ((std::array<int64_t, 8> { 15, 16, 100, 101, 102, 103, -8, -8 }), frames);
    EXPECT_EQ ((std::array<float, 8> { 0, 0, 163, 163 + 1.0f / 512, 164 + 2.0f / 512, 164 + 3.0f / 512, 161, 161 }), samples);
}

TEST (YdspJitGraphTests, UndersampledTransportUsesTheSnapshotAtGroupCompletion)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor Clock {
            output stream out;
            output parameter float total;
            state float sum = 0.0;
            process {
                sum += float (hostTimeInSamples);
                total = sum;
                out = 0.0;
            }
        }
        graph G { node c = Clock / 4; output c.out; }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph);
    ASSERT_TRUE (graph->prepare (48000.0, 8).wasOk());
    std::array<float, 8> samples {};
    YdspOutputBuffer outputs[] { Span<float> (samples) };
    YdspProcessRequest request { {}, outputs, 8 };
    AudioPlayHead::PositionInfo start, seek;
    start.setIsPlaying (true);
    start.setTimeInSamples (10);
    seek.setIsPlaying (true);
    seek.setTimeInSamples (100);
    const YdspTransportChange changes[] { { 0, &start }, { 5, &seek } };
    request.transportChanges = changes;
    ASSERT_EQ (YdspProcessResult::ok, graph->process (request));
    EXPECT_FLOAT_EQ (13.0f + 102.0f, graph->getOutputValue ("c.total"));
}

TEST (YdspJitGraphTests, BarCountAdvancesOnlyAcrossKnownBarBoundaries)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor Transport {
            output stream int64 bars;
            output stream int available;
            process {
                bars = hostBarCount;
                available = hostHasBarCount ? 1 : 0;
            }
        }
        graph G {
            node t = Transport;
            output t.bars;
            output t.available;
        }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph);
    ASSERT_TRUE (graph->prepare (512.0, 4).wasOk());

    std::array<int64_t, 4> bars {};
    std::array<int32, 4> available {};
    YdspOutputBuffer outputs[] { Span<int64_t> (bars), Span<int32> (available) };
    YdspProcessRequest request { {}, outputs, 4 };
    AudioPlayHead::PositionInfo position;
    position.setIsPlaying (true);
    position.setBpm (60.0);
    position.setTimeSignature (AudioPlayHead::TimeSignature { 7, 8 });
    position.setPpqPositionOfLastBarStart (8.0);
    position.setPpqPosition (11.5 - 2.0 / 512.0);
    request.transport = &position;
    request.transportSampleOffset = 1792; // One full bar, then another boundary at sample 2.
    ASSERT_EQ (YdspProcessResult::ok, graph->process (request));
    EXPECT_EQ (0, bars.back());
    EXPECT_EQ (0, available.back());

    constexpr int64 origin = (int64 (1) << 53) + 1;
    position.setBarCount (origin);
    ASSERT_EQ (YdspProcessResult::ok, graph->process (request));
    EXPECT_EQ (1, available.front());
    EXPECT_EQ (origin + 1, bars[1]);
    EXPECT_EQ (origin + 2, bars[2]);

    position.setBarCount (std::numeric_limits<int64>::max() - 1);
    ASSERT_EQ (YdspProcessResult::ok, graph->process (request));
    EXPECT_EQ (std::numeric_limits<int64>::max(), bars.back());

    position.setBarCount (0);
    position.setIsPlaying (false);
    ASSERT_EQ (YdspProcessResult::ok, graph->process (request));
    EXPECT_EQ (1, available.back());
    EXPECT_EQ (0, bars.back());

    position.setIsPlaying (true);
    position.setBarCount (-3);
    position.setPpqPositionOfLastBarStart (std::nullopt);
    ASSERT_EQ (YdspProcessResult::ok, graph->process (request));
    EXPECT_EQ (1, available.back());
    EXPECT_EQ (-3, bars.back());
}

TEST (YdspJitGraphTests, LoopPointsAndTransportFlagsAreIndependent)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor Transport {
            output stream int flags;
            output stream float64 first;
            output stream float64 last;
            process {
                flags = (hostRecording ? 1 : 0) + (hostLooping ? 2 : 0) + (hostHasLoopPoints ? 4 : 0);
                first = hostLoopStart;
                last = hostLoopEnd;
            }
        }
        graph G {
            node t = Transport;
            output t.flags;
            output t.first;
            output t.last;
        }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph);
    ASSERT_TRUE (graph->prepare (48000.0, 8).wasOk());

    std::array<int32, 8> flags {};
    std::array<double, 8> first {}, last {};
    YdspOutputBuffer outputs[] { Span<int32> (flags), Span<double> (first), Span<double> (last) };
    YdspProcessRequest request { {}, outputs, 8 };
    const auto check = [&] (int expectedFlags, double start, double end)
    {
        ASSERT_EQ (YdspProcessResult::ok, graph->process (request));
        EXPECT_EQ (expectedFlags, flags.back());
        EXPECT_DOUBLE_EQ (start, first.back());
        EXPECT_DOUBLE_EQ (end, last.back());
    };

    check (0, 0.0, 0.0);
    AudioPlayHead::PositionInfo position;
    request.transport = &position;
    using Points = AudioPlayHead::LoopPoints;
    position.setLoopPoints (Points { -0.25, 123456789.125 });
    check (4, -0.25, 123456789.125);
    position.setIsPlaying (true);
    position.setIsRecording (true);
    check (5, -0.25, 123456789.125);
    position.setIsRecording (false);
    position.setIsLooping (true);
    position.setLoopPoints (std::nullopt);
    check (2, 0.0, 0.0);
    for (const auto points : { Points { 1.0, 1.0 }, Points { 2.0, 1.0 },
                               Points { -std::numeric_limits<double>::infinity(), 1.0 },
                               Points { 1.0, std::numeric_limits<double>::infinity() },
                               Points { 1.0, std::numeric_limits<double>::quiet_NaN() } })
    {
        position.setLoopPoints (points);
        check (2, 0.0, 0.0);
    }
}

TEST (YdspJitGraphTests, RunsGainKernel)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Gain {
            input stream in;
            output stream out;
            process { out = in * 2; }
        }
        graph G { input stream x; output stream y; node g = Gain; connection { x -> g.in; g.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    auto input = makeRamp (64);
    std::vector<float> output (64, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 64);

    for (int i = 0; i < 64; ++i)
        EXPECT_NEAR (input[static_cast<size_t> (i)] * 2.0f, output[static_cast<size_t> (i)], 1e-5f);

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, RunsOversampledNodeThroughResampler)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Pass {
            input stream in;
            output stream out;
            process { out = in; }
        }
        graph G { input stream x; output stream y; node p = Pass * 2; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    std::vector<float> input (64, 1.0f);
    std::vector<float> output (64, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 64);

    EXPECT_NEAR (0.0f, output[0], 0.1f);
    EXPECT_NEAR (1.0f, output[63], 1e-3f);

    std::vector<float> steadyOutput (64, 0.0f);
    float* steadyPtrs[] = { steadyOutput.data() };

    runProcess32 (graph, inPtrs, steadyPtrs, 64);

    for (int i = 0; i < 64; ++i)
        EXPECT_NEAR (1.0f, steadyOutput[static_cast<size_t> (i)], 1e-3f);

    graph.reset();

    std::vector<float> resetOutput (64, 0.0f);
    float* resetPtrs[] = { resetOutput.data() };

    runProcess32 (graph, inPtrs, resetPtrs, 64);

    EXPECT_NEAR (0.0f, resetOutput[0], 0.1f);
    EXPECT_NEAR (1.0f, resetOutput[63], 1e-3f);

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, RunsOnePoleWithPrevState)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor OnePole {
            input stream in;
            output stream out;
            input parameter float a = 0.5;
            process { out = (1 - a) * in + a * out'; }
        }
        graph G { input stream x; output stream y; node p = OnePole; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 32);

    auto input = makeRamp (32);
    std::vector<float> output (32, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 32);

    float previous = 0.0f;

    for (int i = 0; i < 32; ++i)
    {
        const auto expected = 0.5f * input[static_cast<size_t> (i)] + 0.5f * previous;
        EXPECT_NEAR (expected, output[static_cast<size_t> (i)], 1e-5f);
        previous = output[static_cast<size_t> (i)];
    }

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, StatePersistsAcrossBlocks)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor OnePole {
            input stream in;
            output stream out;
            process { out = 0.5 * in + 0.5 * out'; }
        }
        graph G { input stream x; output stream y; node p = OnePole; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 16);

    std::vector<float> fullInput (32);
    std::vector<float> fullOutput (32);

    for (int i = 0; i < 32; ++i)
        fullInput[static_cast<size_t> (i)] = 0.1f;

    const float* inA[] = { fullInput.data() };
    float* outA[] = { fullOutput.data() };
    const float* inB[] = { fullInput.data() + 16 };
    float* outB[] = { fullOutput.data() + 16 };

    runProcess32 (graph, inA, outA, 16);
    runProcess32 (graph, inB, outB, 16);

    float previous = 0.0f;

    for (int i = 0; i < 32; ++i)
    {
        const auto expected = 0.5f * 0.1f + 0.5f * previous;
        EXPECT_NEAR (expected, fullOutput[static_cast<size_t> (i)], 1e-5f);
        previous = fullOutput[static_cast<size_t> (i)];
    }

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, CommaSeparatedStateDeclarationsStayIndependentAcrossBlocks)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Counter {
            output stream out;
            state float x, y, z;
            process {
                x = x + 1.0;
                y = y + 2.0;
                z = z + 3.0;
                out = x + y + z;
            }
        }
        graph G { output stream y; node c = Counter; connection { c.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 4);

    std::vector<float> output (12, 0.0f);
    float* outPtrs[] = { output.data() };

    for (int block = 0; block < 3; ++block)
    {
        runProcess32 (graph, nullptr, outPtrs, 4);
        outPtrs[0] += 4;
    }

    // Each sample advances x by 1, y by 2 and z by 3, so the sum grows by 6
    // per sample and keeps counting across block boundaries.
    for (int i = 0; i < 12; ++i)
        EXPECT_NEAR (6.0f * static_cast<float> (i + 1), output[static_cast<size_t> (i)], 1e-4f);

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, RunsTanhIntrinsic)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Tanh {
            input stream in;
            output stream out;
            process { out = tanh (in); }
        }
        graph G { input stream x; output stream y; node t = Tanh; connection { x -> t.in; t.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (48000.0, 64);

    auto input = makeRamp (64, -0.5f);
    std::vector<float> output (64, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 64);

    for (int i = 0; i < 64; ++i)
        EXPECT_NEAR (tanhf (input[static_cast<size_t> (i)]), output[static_cast<size_t> (i)], 1e-5f);

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, RunsTanhAndMathIntrinsics)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor SoftClip {
            input stream in;
            output stream out;
            process { out = tanh (in) * sqrt (abs (in) + 1); }
        }
        graph G { input stream x; output stream y; node s = SoftClip; connection { x -> s.in; s.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (48000.0, 64);

    auto input = makeRamp (64, -0.5f);
    std::vector<float> output (64, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 64);

    for (int i = 0; i < 64; ++i)
    {
        const auto x = input[static_cast<size_t> (i)];
        const auto expected = tanhf (x) * sqrtf (fabsf (x) + 1.0f);
        EXPECT_NEAR (expected, output[static_cast<size_t> (i)], 1e-4f);
    }

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, RunsFixedDelayPrimitive)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Delay3 {
            input stream in;
            output stream out;
            process { out = in @ 3; }
        }
        graph G { input stream x; output stream y; node d = Delay3; connection { x -> d.in; d.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 32);

    auto input = makeRamp (32);
    std::vector<float> output (32, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 32);

    for (int i = 0; i < 32; ++i)
    {
        const auto expected = i >= 3 ? input[static_cast<size_t> (i - 3)] : 0.0f;
        EXPECT_NEAR (expected, output[static_cast<size_t> (i)], 1e-6f);
    }

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, GraphParameterDrivesSeveralNodeParameters)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Gain { input stream in; output stream out; input parameter float g = 1.0; process { out = in * g; } }
        graph G {
            input stream x;
            output stream y;
            input parameter float master = 2.0 [[ name: "Master", min: 0.0, max: 8.0 ]];
            node a = Gain;
            node b = Gain;
            connection { x -> a.in; a.out -> b.in; b.out -> y; master -> a.g; master -> b.g; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 16);

    EXPECT_EQ (graph.getParameterSlot ("master"), graph.getParameterSlot ("a.g"));
    EXPECT_EQ (graph.getParameterSlot ("master"), graph.getParameterSlot ("b.g"));

    graph.setParameter ("master", 3.0f);

    auto input = makeRamp (16, 1.0f);
    std::vector<float> output (16, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 16);

    for (int i = 0; i < 16; ++i)
        EXPECT_NEAR (input[static_cast<size_t> (i)] * 9.0f, output[static_cast<size_t> (i)], 1e-4f);

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, AutomationReachesEveryNodeAGraphParameterDrives)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Gain { input stream in; output stream out; input parameter float g = 1.0; process { out = in * g; } }
        graph G {
            input stream x;
            output stream y;
            input parameter float master = 1.0;
            node a = Gain;
            node b = Gain;
            connection { x -> a.in; a.out -> b.in; b.out -> y; master -> a.g; master -> b.g; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 16);

    const auto slot = graph.getParameterSlot ("master");
    ASSERT_GE (slot, 0);

    const YdspAutomationEvent events[] = { { slot, 8, 2.0f } };

    std::vector<float> input (16, 1.0f);
    std::vector<float> output (16, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    runProcess (graph, inPtrs, 1, outPtrs, 1, 16, nullptr, events, 1);

    for (int i = 0; i < 16; ++i)
        EXPECT_NEAR (i < 8 ? 1.0f : 4.0f, output[static_cast<size_t> (i)], 1e-5f);

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, RunsInlineConnectionDelay)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Pass { input stream in; output stream out; process { out = in; } }
        graph G { input stream x; output stream y; node p = Pass; connection { x -> [3] -> p.in; p.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 32);

    auto input = makeRamp (32, 1.0f);
    const auto original = input;

    std::vector<float> output (32, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 32);

    for (int i = 0; i < 32; ++i)
    {
        const auto expected = i >= 3 ? original[static_cast<size_t> (i - 3)] : 0.0f;
        EXPECT_NEAR (expected, output[static_cast<size_t> (i)], 1e-6f);
    }

    EXPECT_EQ (original, input);

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, RejectsAnInlineDelayOnANonFloat32Stream)
{
    YdspCompiler compiler;

    auto result = compiler.compile (R"YDSP(
        processor Pass { input stream float64 in; output stream float64 out; process { out = in; } }
        graph G { input stream float64 x; output stream float64 y; node p = Pass; connection { x -> [3] -> p.in; p.out -> y; } }
    )YDSP");

    EXPECT_FALSE (result.wasOk());
    EXPECT_TRUE (compiler.getDiagnostics().toString().contains ("inline delay is only supported on a float32 stream"));
}

TEST (YdspJitGraphTests, PreparesTwiceAtDifferentBlockSizesWithAnInlineDelay)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Pass { input stream in; output stream out; process { out = in; } }
        graph G { input stream x; output stream y; node p = Pass; connection { x -> [3] -> p.in; p.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;

    for (const int blockSize : { 16, 64, 32 })
    {
        graph.prepare (44100.0, blockSize);

        auto input = makeRamp (blockSize, 1.0f);
        const auto original = input;

        std::vector<float> output (static_cast<size_t> (blockSize), 0.0f);
        const float* inPtrs[] = { input.data() };
        float* outPtrs[] = { output.data() };

        runProcess32 (graph, inPtrs, outPtrs, blockSize);

        for (int i = 0; i < blockSize; ++i)
        {
            const auto expected = i >= 3 ? original[static_cast<size_t> (i - 3)] : 0.0f;
            EXPECT_NEAR (expected, output[static_cast<size_t> (i)], 1e-6f) << "block " << blockSize << " sample " << i;
        }
    }
}

TEST (YdspJitGraphTests, ResetClearsTheInlineDelayRing)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Pass { input stream in; output stream out; process { out = in; } }
        graph G { input stream x; output stream y; node p = Pass; connection { x -> [3] -> p.in; p.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 8);

    std::vector<float> loud (8, 1.0f);
    std::vector<float> output (8, 0.0f);

    {
        const float* inPtrs[] = { loud.data() };
        float* outPtrs[] = { output.data() };
        runProcess32 (graph, inPtrs, outPtrs, 8);
    }

    // The ring now holds the last three 1.0 samples of that block.
    graph.reset();

    std::vector<float> silence (8, 0.0f);
    std::fill (output.begin(), output.end(), -1.0f);

    {
        const float* inPtrs[] = { silence.data() };
        float* outPtrs[] = { output.data() };
        runProcess32 (graph, inPtrs, outPtrs, 8);
    }

    for (int i = 0; i < 8; ++i)
        EXPECT_NEAR (0.0f, output[static_cast<size_t> (i)], 1e-6f) << "sample " << i;
}

TEST (YdspJitGraphTests, ResolvesImportsRelativeToBasePath)
{
    const auto tempDir = File::getSpecialLocation (File::tempDirectory)
                             .getChildFile ("yup_ydsp_import_test");

    tempDir.deleteRecursively();
    auto effectsDir = tempDir.getChildFile ("fx");
    effectsDir.createDirectory();

    effectsDir.getChildFile ("Trim.ydsp")
        .replaceWithText (R"YDSP(
            processor Trim { input stream in; output stream out; process { out = in * 0.5; } }
        )YDSP");

    effectsDir.getChildFile ("Gain.ydsp")
        .replaceWithText (R"YDSP(
            import Trim as trim;
            processor Gain { input stream in; output stream out; input parameter float gain = 2.0; process { out = in * gain; } }
        )YDSP");

    const auto patch = R"YDSP(
        import fx.Gain as fx;
        graph G { input stream x; output stream y;
                  node g = fx.Gain (gain = 3.0);
                  node t = fx.trim.Trim;
                  connection { x -> t.in; t.out -> g.in; g.out -> y; } }
    )YDSP";

    // Without a base path the import resolves against the CWD and must fail.
    {
        YdspCompiler compiler;
        auto result = compiler.compile (patch);
        EXPECT_FALSE (result.wasOk());
    }

    // With the base path (given as a file path inside the folder) the import
    // and its nested import resolve and the graph runs.
    {
        YdspCompiler compiler;
        auto result = compiler.compile (patch, tempDir.getChildFile ("Patch.ydsp").getFullPathName());
        ASSERT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();

        auto graphOwner = std::move (result).getValue();
        auto& graph = *graphOwner;
        graph.prepare (44100.0, 32);

        // The imported node's parameter is exposed on the graph.
        EXPECT_TRUE (graph.hasParameter ("g.gain"));
        EXPECT_NEAR (3.0, graph.getParameter ("g.gain"), 1e-6f);

        // x -> Trim (0.5x) -> Gain (3x) -> y, so y = 1.5x.
        auto input = makeRamp (32);
        std::vector<float> output (32, 0.0f);
        const float* inPtrs[] = { input.data() };
        float* outPtrs[] = { output.data() };

        runProcess32 (graph, inPtrs, outPtrs, 32);

        for (int i = 0; i < 32; ++i)
            EXPECT_NEAR (input[static_cast<size_t> (i)] * 1.5f, output[static_cast<size_t> (i)], 1e-4f);

        dumpAsmOnFailure (graph);
    }

    tempDir.deleteRecursively();
}

TEST (YdspJitGraphTests, SpecializesProcessorSizesWithoutExposingRuntimeControls)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        let Long = 5;
        processor Echo (N: int = 2) {
            input stream in;
            output stream out;
            input parameter float gain = 1.0;
            state float history[N];
            state int cursor;
            process {
                out = gain * (history[cursor] + (in @ N));
                history[cursor] = in;
                cursor = (cursor + 1) % N;
            }
        }
        graph G {
            input stream x;
            output stream shortOut, longOut;
            node a = Echo;
            node b = Echo (N = Long, gain = 0.5);
            connection { x -> a.in; x -> b.in; a.out -> shortOut; b.out -> longOut; }
        }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph) << compiler.getDiagnostics().toString();
    EXPECT_EQ (2, graph->getParameterCount());
    ASSERT_TRUE (graph->prepare (48000.0, 9).wasOk());
    for (int pass = 0; pass < 2; ++pass)
    {
        graph->reset();
        const float input[] { 1, 2, 3, 4, 5, 6, 7, 8, 9 };
        float a[9] {}, b[9] {};
        for (const int start : { 0, 3 })
        {
            const float* inputs[] { input + start };
            float* outputs[] { a + start, b + start };
            runProcess32 (*graph, inputs, outputs, start == 0 ? 3 : 6);
        }
        for (int i = 0; i < 9; ++i)
        {
            EXPECT_EQ (i < 2 ? 0.0f : 2.0f * input[i - 2], a[i]);
            EXPECT_EQ (i < 5 ? 0.0f : input[i - 5], b[i]);
        }
    }
}

TEST (YdspJitGraphTests, ResolvesNestedOverloadsBeforeBindingParameters)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        func bias (x: float) : float { return x + 0.5; }
        func bias (x: int) : int { return x + 3; }
        func wide (x: float) : float { return 0.0; }
        func wide (x: int64) : float { return 4.0; }
        processor P {
            input stream in;
            output stream out;
            func scale (x: float, y: float) : float { return x * y; }
            func scale (x: float) : float { return scale (x, 2.0); }
            process {
                let x = wide (1);
                out = scale (bias (bias (in)), x) + scale (float (bias (1)));
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph) << compiler.getDiagnostics().toString();
    ASSERT_TRUE (graph->prepare (44100.0, 32).wasOk());
    auto input = makeRamp (32);
    std::vector<float> output (32);
    const float* inputs[] { input.data() };
    float* outputs[] { output.data() };
    runProcess32 (*graph, inputs, outputs, 32);
    for (size_t i = 0; i < input.size(); ++i)
        EXPECT_FLOAT_EQ ((input[i] + 1.0f) * 4.0f + 8.0f, output[i]);
}

TEST (YdspJitGraphTests, CallsTopLevelFunctionFromProcessorBody)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        func scale (x: float) : float { return x * 2.0; }
        func addOne (x: float) : float { return scale (x) + 1.0; }
        processor P { input stream in; output stream out; process { out = addOne (in); } }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 32);

    auto input = makeRamp (32);
    std::vector<float> output (32, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 32);

    for (int i = 0; i < 32; ++i)
        EXPECT_NEAR (input[static_cast<size_t> (i)] * 2.0f + 1.0f, output[static_cast<size_t> (i)], 1e-4f);

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, InlinedFunctionParameterReassignedInAnIfStaysDefined)
{
    YdspCompiler compiler;

    // The same shape the fold-state-write-back pass used to corrupt: a
    // function parameter reassigned inside an `if`, whose value the join block
    // after the inlined call reads. Compiles and runs only when every such
    // read still resolves to a definition (the <Reg-0>?255 failure).
    auto graphOwner = compilePatch (R"YDSP(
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
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr) << compiler.getDiagnostics().toString();
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 32);

    auto input = makeRamp (32);
    std::vector<float> output (32, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 32);

    for (int i = 0; i < 32; ++i)
    {
        const float x = input[static_cast<size_t> (i)] * 0.5f;
        const float r = x < 0.5f ? x * 2.0f : 0.0f;

        EXPECT_NEAR (x - r, output[static_cast<size_t> (i)], 1e-4f);
    }

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, FusedAdjacentLoopsComputeTheUnfusedResult)
{
    // Two adjacent same-bound loops writing disjoint arrays. The host tier
    // fuses (and vectorizes/unrolls) them; a scalar baseline tier leaves them
    // apart. The fused kernel must compute the same samples - the exit block
    // bug used to aim the fused loop at the block before its own header.
    const auto source = R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[8];
            state float w[8];
            process block {
                for i in 0..8 { z[i] = z[i] * 0.5 + in[i]; }
                for j in 0..8 { w[j] = w[j] * 0.5 + 0.02; }
                out[0] = z[0] + w[0];
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP";

    YdspCompileOptions strict;
    strict.fastMath = false; // keep contraction off so both builds round identically

    YdspCompiler fusedCompiler;
    auto fusedOwner = compilePatch (source, fusedCompiler, strict);
    ASSERT_TRUE (fusedOwner != nullptr) << fusedCompiler.getDiagnostics().toString();
    auto& fused = *fusedOwner;

    YdspCompileOptions scalar;
    scalar.optimizationTier = YdspOptimizationTier::baseline;
    scalar.targetPolicy = YdspTargetPolicy::baseline;
    scalar.baselineTarget = YdspNativeTarget::scalar;
    scalar.fastMath = false;

    YdspCompiler scalarCompiler;
    auto unfusedOwner = compilePatch (source, scalarCompiler, scalar);
    ASSERT_TRUE (unfusedOwner != nullptr) << scalarCompiler.getDiagnostics().toString();
    auto& unfused = *unfusedOwner;

    fused.prepare (44100.0, 32);
    unfused.prepare (44100.0, 32);

    const auto input = makeRamp (32);

    std::vector<float> fusedOutput (32, 0.0f);
    std::vector<float> unfusedOutput (32, 0.0f);

    const float* inPtrs[] = { input.data() };
    float* fusedPtrs[] = { fusedOutput.data() };
    float* unfusedPtrs[] = { unfusedOutput.data() };

    runProcess32 (fused, inPtrs, fusedPtrs, 32);
    runProcess32 (unfused, inPtrs, unfusedPtrs, 32);

    for (int i = 0; i < 32; ++i)
        EXPECT_NEAR (unfusedOutput[static_cast<size_t> (i)], fusedOutput[static_cast<size_t> (i)], 1e-4f)
            << "sample " << i;

    dumpAsmOnFailure (fused);
    dumpAsmOnFailure (unfused);
}

TEST (YdspJitGraphTests, FusedProducerKeepsHistoryAcrossBlocks)
{
    constexpr auto source = R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float history[16], result[16];
            process block {
                let x = in[0];
                for i in 0..16 { history[i] = history[i] * 0.5 + x; }
                for j in 0..16 { result[j] = history[j] * 2.0; }
                out[0] = result[15];
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP";
    for (const auto schedule : { YdspLoopSchedule::automatic, YdspLoopSchedule::separate })
    {
        YdspCompiler compiler;
        YdspCompileOptions options;
        options.loopSchedule = schedule;
        options.fastMath = false;
        options.emitOptimizationReport = true;
        auto graph = compilePatch (source, compiler, options);
        ASSERT_NE (nullptr, graph) << compiler.getDiagnostics().toString();
        ASSERT_TRUE (graph->prepare (48000.0, 16).wasOk());
        const auto& report = compiler.getOptimizationReport();
        if (report.unrollingEnabled)
        {
            const auto& kernels = graph->getExecutionReport().getKernels();
            ASSERT_FALSE (kernels.empty());
            EXPECT_EQ (schedule == YdspLoopSchedule::separate ? 2 : 1, kernels.front().loopBounds.size());
        }
        float input[16] {}, output[16] {};
        const float* inputs[] { input };
        float* outputs[] { output };
        input[0] = 0.5f;
        runProcess32 (*graph, inputs, outputs, 16);
        EXPECT_EQ (1.0f, output[0]);
        input[0] = 0.0f;
        runProcess32 (*graph, inputs, outputs, 16);
        EXPECT_EQ (0.5f, output[0]);
    }
}

TEST (YdspJitGraphTests, FusedLaggedReadUsesEarlierIterations)
{
    YdspCompiler compiler;
    YdspCompileOptions options;
    options.emitOptimizationReport = true;
    auto graph = compilePatch (R"YDSP(
        processor P {
            output stream out;
            state float history[64], result[16];
            process block {
                for i in 0..16 { history[4 * i + 3] = float (i) + 1.0; }
                for j in 0..16 { result[j] = history[2 * j + 1]; }
                out[0] = result[0];
                out[1] = result[1];
                out[2] = result[15];
                out[3] = result[2];
            }
        }
        graph G { node p = P; output p.out; }
    )YDSP", compiler, options);
    ASSERT_NE (nullptr, graph) << compiler.getDiagnostics().toString();
    ASSERT_TRUE (graph->prepare (48000.0, 16).wasOk());
    if (compiler.getOptimizationReport().unrollingEnabled)
    {
        const auto& kernels = graph->getExecutionReport().getKernels();
        ASSERT_FALSE (kernels.empty());
        EXPECT_EQ (1u, kernels.front().loopBounds.size());
    }

    float output[16] {};
    float* outputs[] { output };
    runProcess32 (*graph, nullptr, outputs, 16);
    EXPECT_EQ (0.0f, output[0]);
    EXPECT_EQ (1.0f, output[1]);
    EXPECT_EQ (8.0f, output[2]);
    EXPECT_EQ (0.0f, output[3]);
}

TEST (YdspJitGraphTests, AdjacentLoopsRespectARuntimeStart)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor P {
            output stream out;
            state int start = 2;
            state float hits[4], bank[4];
            process block {
                for i in start..4 { hits[wrapIndex (i, 4)] += 1.0; }
                for j in 0..4 { bank[j] += 1.0; }
                for k in 0..4 { out[k] = hits[k] + 10.0 * bank[k]; }
                start -= 4;
            }
        }
        graph G { node p = P; output p.out; }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph) << compiler.getDiagnostics().toString();
    ASSERT_TRUE (graph->prepare (48000.0, 4).wasOk());

    // The second block starts at -2.
    const float expected[2][4] { { 10, 10, 11, 11 }, { 21, 21, 23, 23 } };
    for (const auto& block : expected)
    {
        float output[4] {};
        float* outputs[] { output };
        runProcess32 (*graph, nullptr, outputs, 4);
        for (int i = 0; i < 4; ++i)
            EXPECT_EQ (block[i], output[i]) << i;
    }
}

TEST (YdspJitGraphTests, CopySignPreservesPayloadAndReadsTheSignOfNaNsAndZeros)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor P {
            input stream a, b;
            input stream float64 x, y;
            output stream s;
            output stream float64 d;
            process { s = copysign (a, b); d = copysign (x, y); }
        }
        graph G { node p = P; input p.a; input p.b; input p.x; input p.y; output p.s; output p.d; }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph) << compiler.getDiagnostics().toString();
    ASSERT_TRUE (graph->prepare (48000.0, 5).wasOk());
    const float a[] { 1.0f, -2.0f, 0.0f, std::bit_cast<float> (0xffc01234u), -0.0f };
    const float b[] { -0.0f, 0.0f, -1.0f, 1.0f, std::bit_cast<float> (0xffc05678u) };
    const double x[] { -1.0, 0.0, 3.0, -0.0, std::bit_cast<double> (uint64 (0xfff8000000001234)) };
    const double y[] { 0.0, -0.0, std::bit_cast<double> (uint64 (0xfff8000000005678)), -1.0, 1.0 };
    float s[5] {};
    double d[5] {};
    const YdspInputBuffer inputs[] { Span<const float> (a), Span<const float> (b), Span<const double> (x), Span<const double> (y) };
    YdspOutputBuffer outputs[] { Span<float> (s), Span<double> (d) };
    ASSERT_EQ (YdspProcessResult::ok, graph->process ({ inputs, outputs, 5 }));
    for (int i = 0; i < 5; ++i)
    {
        EXPECT_EQ (std::bit_cast<uint32> (std::copysign (a[i], b[i])), std::bit_cast<uint32> (s[i]));
        EXPECT_EQ (std::bit_cast<uint64> (std::copysign (x[i], y[i])), std::bit_cast<uint64> (d[i]));
    }
}

TEST (YdspJitGraphTests, FloatingRemainderMatchesFoldedAndLiveOperands)
{
    for (bool fastMath : { false, true })
    {
        YdspCompileOptions options;
        options.fastMath = fastMath;
        YdspCompiler compiler;
        auto graph = compilePatch (R"YDSP(
            processor P {
                input stream x;
                input stream float64 d;
                output stream live, positive, negative;
                output stream float64 wide;
                process {
                    live = x % 3.0;
                    positive = 67108864.0 % 3.0;
                    negative = -67108864.0 % 3.0;
                    wide = d % 3.0;
                }
            }
            graph G { node p = P; input p.x; input p.d; output p.live; output p.positive; output p.negative; output p.wide; }
        )YDSP", compiler, options);
        ASSERT_NE (nullptr, graph) << compiler.getDiagnostics().toString();
        ASSERT_TRUE (graph->prepare (48000.0, 4).wasOk());
        const float x[] { 67108864.0f, -67108864.0f, -6.0f, 0.0f };
        const double d[] { 0x1p56, -0x1p56, -6.0, 0.0 };
        float live[4] {}, positive[4] {}, negative[4] {};
        double wide[4] {};
        const YdspInputBuffer inputs[] { Span<const float> (x), Span<const double> (d) };
        YdspOutputBuffer outputs[] { Span<float> (live), Span<float> (positive), Span<float> (negative), Span<double> (wide) };
        ASSERT_EQ (YdspProcessResult::ok, graph->process ({ inputs, outputs, 4 }));
        EXPECT_EQ (1.0f, positive[0]);
        EXPECT_EQ (-1.0f, negative[0]);
        for (int i = 0; i < 4; ++i)
        {
            EXPECT_EQ (std::fmod (x[i], 3.0f), live[i]);
            EXPECT_EQ (std::fmod (d[i], 3.0), wide[i]);
        }
        EXPECT_TRUE (std::signbit (live[2]));
        EXPECT_TRUE (std::signbit (wide[2]));
    }
}

TEST (YdspJitGraphTests, ScalarFloatRemainderMatchesEveryOperandPair)
{
    constexpr auto infinity = std::numeric_limits<float>::infinity();
    const float values[] { 0.0f, -0.0f, std::numeric_limits<float>::denorm_min(), 1.5f, -1.5f, 3.0f, -3.0f, 4.5f, -4.5f, 9.75f, -9.75f, infinity, -infinity, std::numeric_limits<float>::quiet_NaN() };

    for (bool fastMath : { false, true })
    {
        YdspCompileOptions options;
        options.fastMath = fastMath;
        YdspCompiler compiler;
        auto graph = compilePatch (R"YDSP(
            processor P { input stream x, y; output stream out; process { out = fmod (x, y); } }
            graph G { node p = P; input p.x; input p.y; output p.out; }
        )YDSP", compiler, options);
        ASSERT_NE (nullptr, graph) << compiler.getDiagnostics().toString();
        ASSERT_TRUE (graph->prepare (48000.0, 1).wasOk());

        // One sample per block never enters the vector loop.
        for (const auto x : values)
            for (const auto y : values)
            {
                float out = 0.0f;
                const YdspInputBuffer inputs[] { Span<const float> (&x, 1), Span<const float> (&y, 1) };
                YdspOutputBuffer outputs[] { Span<float> (&out, 1) };
                ASSERT_EQ (YdspProcessResult::ok, graph->process ({ inputs, outputs, 1 }));

                const auto expected = std::fmod (x, y);
                if (std::isnan (expected))
                    EXPECT_TRUE (std::isnan (out)) << x << " % " << y;
                else
                    EXPECT_EQ (std::bit_cast<uint32> (expected), std::bit_cast<uint32> (out)) << x << " % " << y;
            }
    }
}

TEST (YdspJitGraphTests, RoundDistinguishesHalfFromItsFloat64Neighbor)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor P { input stream float64 x; output stream float64 y; process { y = round (x); } }
        graph G { node p = P; input p.x; output p.y; }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph) << compiler.getDiagnostics().toString();
    ASSERT_TRUE (graph->prepare (48000.0, 5).wasOk());
    const auto below = std::nextafter (0.5, 0.0);
    const double x[] { below, -below, 0.5, -0.5, 0x1p52 + 1.0 };
    double y[5] {};
    const YdspInputBuffer inputs[] { Span<const double> (x) };
    YdspOutputBuffer outputs[] { Span<double> (y) };
    ASSERT_EQ (YdspProcessResult::ok, graph->process ({ inputs, outputs, 5 }));
    for (int i = 0; i < 5; ++i)
        EXPECT_EQ (std::bit_cast<uint64> (std::round (x[i])), std::bit_cast<uint64> (y[i]));
}

TEST (YdspJitGraphTests, StrictMulByZeroPreservesTheProductsSignedZero)
{
    // x * 0.0 is -0.0 for a negative x and NaN for inf/NaN inputs. Under strict
    // math the multiply must survive, not be folded to a +0.0 constant.
    YdspCompileOptions options;
    options.fastMath = false;

    YdspCompiler compiler;
    auto graphOwner = compilePatch (R"YDSP(
        processor P { input stream in; output stream out; process { out = in * 0.0; } }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                               compiler, options);

    ASSERT_TRUE (graphOwner != nullptr) << compiler.getDiagnostics().toString();
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 32);

    std::vector<float> input (32, -1.0f);
    std::vector<float> output (32, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 32);

    EXPECT_TRUE (std::signbit (output[0])) << "-1.0 * 0.0 must be -0.0, not the folded +0.0";

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, StrictAddZeroDoesNotEraseASignedZeroOperand)
{
    // x + 0.0 is +0.0 for x = -0.0, so folding the add away under strict math
    // would change the sign of the result; the add must survive and round.
    YdspCompileOptions options;
    options.fastMath = false;

    YdspCompiler compiler;
    auto graphOwner = compilePatch (R"YDSP(
        processor P { input stream in; output stream out; process { out = in + 0.0; } }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                               compiler, options);

    ASSERT_TRUE (graphOwner != nullptr) << compiler.getDiagnostics().toString();
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 32);

    std::vector<float> input (32, -0.0f);
    std::vector<float> output (32, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 32);

    EXPECT_FALSE (std::signbit (output[0])) << "-0.0 + 0.0 must round to +0.0, not fold to -0.0";

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, StrictSumsLeaveOutProductsWithAConstantZeroFactor)
{
    // The unused entries of a gain matrix cost nothing, so an infinity or a NaN
    // on the input they multiply must not reach the sum either.
    YdspCompileOptions options;
    options.fastMath = false;

    YdspCompiler compiler;
    auto graphOwner = compilePatch (R"YDSP(
        processor P {
            input stream in, muted;
            output stream first, middle, last, subtracted, negated, nested;
            input parameter float gain = 2.0;
            state float m[4] = { 0.5, 0.0, -0.25, -0.0 };
            process {
                first = m[1] * muted + m[0] * in;
                middle = m[0] * in + muted * m[1] + m[3] * muted + m[2] * in;
                last = m[0] * in + m[2] * in + m[1] * muted;
                subtracted = m[0] * in - muted * m[1];
                negated = m[1] * muted - m[0] * in;
                nested = m[0] * in + m[1] * gain * muted;
            }
        }
        graph G {
            node p = P;
            input p.in; input p.muted;
            output p.first; output p.middle; output p.last;
            output p.subtracted; output p.negated; output p.nested;
        }
    )YDSP",
                               compiler, options);

    ASSERT_TRUE (graphOwner != nullptr) << compiler.getDiagnostics().toString();
    auto& graph = *graphOwner;

    constexpr int numSamples = 37;
    ASSERT_TRUE (graph.prepare (44100.0, numSamples).wasOk());

    const float specials[] { 1.0f, std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN() };
    const auto input = makeRamp (numSamples);
    std::vector<float> muted (numSamples);
    for (int i = 0; i < numSamples; ++i)
        muted[static_cast<size_t> (i)] = specials[i % 4];

    std::vector<std::vector<float>> outputs (6, std::vector<float> (numSamples));
    const float* inPtrs[] = { input.data(), muted.data() };
    float* outPtrs[] = { outputs[0].data(), outputs[1].data(), outputs[2].data(), outputs[3].data(), outputs[4].data(), outputs[5].data() };

    runProcess32 (graph, inPtrs, outPtrs, numSamples);

    const float expected[] { 0.5f, 0.25f, 0.25f, 0.5f, -0.5f, 0.5f };
    for (size_t output = 0; output < outputs.size(); ++output)
        for (size_t i = 0; i < input.size(); ++i)
            EXPECT_EQ (expected[output] * input[i], outputs[output][i]) << "output " << output << ", sample " << i;

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, CallsImportedLibraryFunctions)
{
    const auto tempDir = File::getSpecialLocation (File::tempDirectory)
                             .getChildFile ("yup_ydsp_libfunc_test");

    tempDir.deleteRecursively();
    tempDir.getChildFile ("lib").createDirectory();

    tempDir.getChildFile ("lib/Util.ydsp").replaceWithText (R"YDSP(
        enum Mode { normal, boost }
        func scale (v: int) : int { return v * 3; }
        func scale (v: float) : float { return v * 2.0; }
        func pair (v: float<2>): float<2> { return v * float<2>(2, 1); }
        func wrap (v: float, mode: int) : float { return mode == Mode.boost ? scale (v) + 1.0 : v; }
    )YDSP");

    const auto patch = R"YDSP(
        import lib.Util as u;
        enum Mode { boost = 8 }
        processor P { input stream in; output stream out; process { out = u.wrap (u.pair (float<2>(0, in))[1], u.Mode.boost); } }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP";

    YdspCompiler compiler;
    auto result = compiler.compile (patch, tempDir.getFullPathName());
    ASSERT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();

    auto graphOwner = std::move (result).getValue();
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 32);

    auto input = makeRamp (32);
    std::vector<float> output (32, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 32);

    for (int i = 0; i < 32; ++i)
        EXPECT_NEAR (input[static_cast<size_t> (i)] * 2.0f + 1.0f, output[static_cast<size_t> (i)], 1e-4f);

    dumpAsmOnFailure (graph);

    tempDir.deleteRecursively();
}

TEST (YdspJitGraphTests, ImportedProcessorCallsItsLibraryFunctions)
{
    const auto tempDir = File::getSpecialLocation (File::tempDirectory)
                             .getChildFile ("yup_ydsp_libproc_test");

    tempDir.deleteRecursively();
    tempDir.getChildFile ("lib").createDirectory();

    tempDir.getChildFile ("lib/Osc.ydsp")
        .replaceWithText (R"YDSP(
            func scale (v: float) : float { return v * 2.0; }
            processor P { input stream in; output stream out; process { out = scale (in); } }
        )YDSP");

    const auto patch = R"YDSP(
        import lib.Osc as u;
        graph G { input stream x; output stream y; node p = u.P; connection { x -> p.in; p.out -> y; } }
    )YDSP";

    YdspCompiler compiler;
    auto result = compiler.compile (patch, tempDir.getFullPathName());
    ASSERT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();

    auto graphOwner = std::move (result).getValue();
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 32);

    auto input = makeRamp (32);
    std::vector<float> output (32, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 32);

    for (int i = 0; i < 32; ++i)
        EXPECT_NEAR (input[static_cast<size_t> (i)] * 2.0f, output[static_cast<size_t> (i)], 1e-4f);

    tempDir.deleteRecursively();
}

TEST (YdspJitGraphTests, ImportedProcessorLocalFunctionCallsItsLibraryFunctions)
{
    const auto tempDir = File::getSpecialLocation (File::tempDirectory)
                             .getChildFile ("yup_ydsp_libproclocal_test");

    tempDir.deleteRecursively();
    tempDir.getChildFile ("lib").createDirectory();

    tempDir.getChildFile ("lib/Osc.ydsp")
        .replaceWithText (R"YDSP(
            func scale (v: float) : float { return v * 2.0; }
            processor P {
                input stream in;
                output stream out;
                func local (v: float) : float { return scale (v) + 1.0; }
                process { out = local (in); }
            }
        )YDSP");

    const auto patch = R"YDSP(
        import lib.Osc as u;
        graph G { input stream x; output stream y; node p = u.P; connection { x -> p.in; p.out -> y; } }
    )YDSP";

    YdspCompiler compiler;
    auto result = compiler.compile (patch, tempDir.getFullPathName());
    ASSERT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();

    auto graphOwner = std::move (result).getValue();
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 32);

    auto input = makeRamp (32);
    std::vector<float> output (32, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 32);

    for (int i = 0; i < 32; ++i)
        EXPECT_NEAR (input[static_cast<size_t> (i)] * 2.0f + 1.0f, output[static_cast<size_t> (i)], 1e-4f);

    tempDir.deleteRecursively();
}

TEST (YdspJitGraphTests, ProcessorFunctionShadowsTopLevelFunction)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        func scale (x: float) : float { return x * 2.0; }
        processor P {
            input stream in;
            output stream out;
            func scale (x: float) : float { return x * 3.0; }
            process { out = scale (in); }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 32);

    auto input = makeRamp (32);
    std::vector<float> output (32, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 32);

    for (int i = 0; i < 32; ++i)
        EXPECT_NEAR (input[static_cast<size_t> (i)] * 3.0f, output[static_cast<size_t> (i)], 1e-4f);

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, ReportsUnknownNamespacedFunctionCall)
{
    YdspCompiler compiler;

    auto result = compiler.compile (R"YDSP(
        processor P { input stream in; output stream out; process { out = fx.missing (in); } }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP");

    EXPECT_FALSE (result.wasOk());

    bool found = false;
    for (int i = 0; i < compiler.getDiagnostics().getCount(); ++i)
        if (compiler.getDiagnostics().getItem (i).message.contains ("Unknown function 'fx.missing'"))
            found = true;

    EXPECT_TRUE (found);
}

TEST (YdspJitGraphTests, ReportsRecursiveTopLevelFunction)
{
    YdspCompiler compiler;

    auto result = compiler.compile (R"YDSP(
        func loop (x: float) : float { return loop (x); }
        processor P { input stream in; output stream out; process { out = loop (in); } }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP");

    EXPECT_FALSE (result.wasOk());

    bool found = false;
    for (int i = 0; i < compiler.getDiagnostics().getCount(); ++i)
        if (compiler.getDiagnostics().getItem (i).message.contains ("Recursive call detected in function 'loop'"))
            found = true;

    EXPECT_TRUE (found);
}

TEST (YdspJitGraphTests, ReportsRecursiveFunctionHiddenInAConditionalBody)
{
    YdspCompiler compiler;

    auto result = compiler.compile (R"YDSP(
        func loop (x: float) : float {
            if (x > 0.0) { return loop (x - 1.0); }
            return x;
        }
        processor P { input stream in; output stream out; process { out = loop (in); } }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP");

    EXPECT_FALSE (result.wasOk());

    bool found = false;
    for (int i = 0; i < compiler.getDiagnostics().getCount(); ++i)
        if (compiler.getDiagnostics().getItem (i).message.contains ("Recursive call detected in function 'loop'"))
            found = true;

    EXPECT_TRUE (found);
}

TEST (YdspJitGraphTests, ReportsRecursiveFunctionHiddenInANestedExpression)
{
    YdspCompiler compiler;

    auto result = compiler.compile (R"YDSP(
        func loop (x: float) : float { return loop (x) + 1.0; }
        processor P { input stream in; output stream out; process { out = loop (in); } }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP");

    EXPECT_FALSE (result.wasOk());

    bool found = false;
    for (int i = 0; i < compiler.getDiagnostics().getCount(); ++i)
        if (compiler.getDiagnostics().getItem (i).message.contains ("Recursive call detected in function 'loop'"))
            found = true;

    EXPECT_TRUE (found);
}

TEST (YdspJitGraphTests, ImportDottedPathMapsToFileAndLastSegmentNamespace)
{
    const auto tempDir = File::getSpecialLocation (File::tempDirectory)
                             .getChildFile ("yup_ydsp_dotted_import");

    tempDir.deleteRecursively();
    tempDir.getChildFile ("fx").createDirectory();

    tempDir.getChildFile ("fx/Delay.ydsp")
        .replaceWithText ("processor Delay { input stream in; output stream out; process { out = in * 0.5; } }");

    const auto patch = R"YDSP(
        import fx.Delay;
        graph G { input stream x; output stream y; node d = Delay.Delay; connection { x -> d.in; d.out -> y; } }
    )YDSP";

    YdspCompiler compiler;
    auto result = compiler.compile (patch, tempDir.getFullPathName());
    ASSERT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();

    auto graphOwner = std::move (result).getValue();
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 32);

    auto input = makeRamp (32);
    std::vector<float> output (32, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 32);

    for (int i = 0; i < 32; ++i)
        EXPECT_NEAR (input[static_cast<size_t> (i)] * 0.5f, output[static_cast<size_t> (i)], 1e-4f);

    tempDir.deleteRecursively();
}

TEST (YdspJitGraphTests, ImportAliasOverridesDefaultNamespace)
{
    const auto tempDir = File::getSpecialLocation (File::tempDirectory)
                             .getChildFile ("yup_ydsp_alias_import");

    tempDir.deleteRecursively();
    tempDir.getChildFile ("fx").createDirectory();

    tempDir.getChildFile ("fx/Delay.ydsp")
        .replaceWithText ("processor Delay { input stream in; output stream out; process { out = in * 0.25; } }");

    const auto patch = R"YDSP(
        import fx.Delay as w;
        graph G { input stream x; output stream y; node d = w.Delay; connection { x -> d.in; d.out -> y; } }
    )YDSP";

    YdspCompiler compiler;
    auto result = compiler.compile (patch, tempDir.getFullPathName());
    ASSERT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();

    auto graphOwner = std::move (result).getValue();
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 32);

    auto input = makeRamp (32);
    std::vector<float> output (32, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 32);

    for (int i = 0; i < 32; ++i)
        EXPECT_NEAR (input[static_cast<size_t> (i)] * 0.25f, output[static_cast<size_t> (i)], 1e-4f);

    tempDir.deleteRecursively();
}

TEST (YdspJitGraphTests, ReportsImportNamespaceCollision)
{
    const auto tempDir = File::getSpecialLocation (File::tempDirectory)
                             .getChildFile ("yup_ydsp_collision_import");

    tempDir.deleteRecursively();
    tempDir.getChildFile ("a").createDirectory();
    tempDir.getChildFile ("b").createDirectory();

    tempDir.getChildFile ("a/A.ydsp")
        .replaceWithText ("processor A { input stream in; output stream out; process { out = in; } }\n");

    tempDir.getChildFile ("b/A.ydsp")
        .replaceWithText ("processor B { input stream in; output stream out; process { out = in; } }\n");

    const auto patch = R"YDSP(
        import a.A;
        import b.A;
        graph G { input stream x; output stream y; node a = A.A; connection { x -> a.in; a.out -> y; } }
    )YDSP";

    YdspCompiler compiler;
    auto result = compiler.compile (patch, tempDir.getFullPathName());
    EXPECT_FALSE (result.wasOk());

    bool found = false;
    for (int i = 0; i < compiler.getDiagnostics().getCount(); ++i)
        if (compiler.getDiagnostics().getItem (i).message.contains ("would share the namespace 'A'")
            && compiler.getDiagnostics().getItem (i).message.contains ("use 'as' to disambiguate"))
            found = true;

    EXPECT_TRUE (found);

    tempDir.deleteRecursively();
}

TEST (YdspJitGraphTests, SameFileImportedTwiceIsNotAnError)
{
    const auto tempDir = File::getSpecialLocation (File::tempDirectory)
                             .getChildFile ("yup_ydsp_dup_import");

    tempDir.deleteRecursively();
    tempDir.getChildFile ("fx").createDirectory();

    tempDir.getChildFile ("fx/Gain.ydsp")
        .replaceWithText ("processor Gain { input stream in; output stream out; process { out = in * 2.0; } }");

    const auto patch = R"YDSP(
        import fx.Gain;
        import fx.Gain;
        graph G { input stream x; output stream y; node g = Gain.Gain; connection { x -> g.in; g.out -> y; } }
    )YDSP";

    YdspCompiler compiler;
    auto result = compiler.compile (patch, tempDir.getFullPathName());
    ASSERT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();

    tempDir.deleteRecursively();
}

TEST (YdspJitGraphTests, ReportsCircularImport)
{
    const auto tempDir = File::getSpecialLocation (File::tempDirectory)
                             .getChildFile ("yup_ydsp_circular_import");

    tempDir.deleteRecursively();
    tempDir.createDirectory();

    tempDir.getChildFile ("a.ydsp")
        .replaceWithText ("import b; processor A { input stream in; output stream out; process { out = in; } }");

    tempDir.getChildFile ("b.ydsp")
        .replaceWithText ("import a; processor B { input stream in; output stream out; process { out = in; } }");

    const auto patch = R"YDSP(
        import a;
        graph G { input stream x; output stream y; node a = A.A; connection { x -> a.in; a.out -> y; } }
    )YDSP";

    YdspCompiler compiler;
    auto result = compiler.compile (patch, tempDir.getFullPathName());
    EXPECT_FALSE (result.wasOk());

    bool found = false;
    for (int i = 0; i < compiler.getDiagnostics().getCount(); ++i)
        if (compiler.getDiagnostics().getItem (i).message.contains ("Circular import detected for 'a'"))
            found = true;

    EXPECT_TRUE (found);

    tempDir.deleteRecursively();
}

TEST (YdspJitGraphTests, RootDiagnosticsUseSuppliedFilePath)
{
    const auto path = File::getSpecialLocation (File::tempDirectory).getChildFile ("diagnostic-root.ydsp").getFullPathName();
    YdspCompiler compiler;
    auto result = compiler.compile ("processor P { output stream out; process { out = missing; } }\n"
                                    "graph G { output stream y; node p = P; connection { p.out -> y; } }",
                                    path);
    ASSERT_FALSE (result.wasOk());
    ASSERT_GT (compiler.getDiagnostics().getCount(), 0);
    EXPECT_EQ (path, compiler.getDiagnostics().getItem (0).range.sourceId);
    EXPECT_TRUE (compiler.getDiagnostics().toString().startsWith (path + ":1:"));
    EXPECT_TRUE (compiler.getDiagnostics().toString().contains ("^~~~~~~"));
}

TEST (YdspJitGraphTests, ReportsSyntaxErrorsInImportedFiles)
{
    const auto tempDir = File::getSpecialLocation (File::tempDirectory)
                             .getChildFile ("yup_ydsp_badimport_test");

    tempDir.deleteRecursively();
    tempDir.getChildFile ("lib").createDirectory();

    tempDir.getChildFile ("lib/Broken.ydsp")
        .replaceWithText ("processor Broken { input stream in; output stream out; process { out = ; } }\n");

    const auto patch = R"YDSP(
        import lib.Broken as b;
        graph G { input stream x; output stream y; node p = b.Broken; connection { x -> p.in; p.out -> y; } }
    )YDSP";

    YdspCompiler compiler;
    auto result = compiler.compile (patch, tempDir.getFullPathName());
    EXPECT_FALSE (result.wasOk());

    bool found = false;
    for (int i = 0; i < compiler.getDiagnostics().getCount(); ++i)
        if (compiler.getDiagnostics().getItem (i).message.contains ("Expected an expression"))
        {
            found = true;
            const auto& diagnostic = compiler.getDiagnostics().getItem (i);
            EXPECT_EQ (tempDir.getChildFile ("lib/Broken.ydsp").getFullPathName(), diagnostic.range.sourceId);
            EXPECT_GT (diagnostic.range.startColumn, 1);
            EXPECT_GT (diagnostic.range.endColumn, diagnostic.range.startColumn);
        }

    EXPECT_TRUE (found);
    const auto rendered = compiler.getDiagnostics().toString();
    EXPECT_TRUE (rendered.contains (tempDir.getChildFile ("lib/Broken.ydsp").getFullPathName() + ":1:"));
    EXPECT_TRUE (rendered.contains ("out = ;"));
    EXPECT_TRUE (rendered.contains ("^"));

    tempDir.getChildFile ("lib/Broken.ydsp")
        .replaceWithText ("processor Broken { input stream in; output stream out; process { out = missing; } }\n");
    result = compiler.compile (patch, tempDir.getFullPathName());
    EXPECT_FALSE (result.wasOk());
    EXPECT_TRUE (compiler.getDiagnostics().toString().contains (
        tempDir.getChildFile ("lib/Broken.ydsp").getFullPathName() + ":1:"));
    EXPECT_TRUE (compiler.getDiagnostics().toString().contains ("out = missing;"));
    EXPECT_TRUE (compiler.getDiagnostics().toString().contains ("^~~~~~~"));

    tempDir.deleteRecursively();
}

TEST (YdspJitGraphTests, ParallelImportCompilationMatchesSequential)
{
    const auto tempDir = File::getSpecialLocation (File::tempDirectory)
                             .getChildFile ("yup_ydsp_parallel_import");

    tempDir.deleteRecursively();
    tempDir.getChildFile ("fx").createDirectory();
    tempDir.getChildFile ("lib").createDirectory();

    tempDir.getChildFile ("fx/Trim.ydsp")
        .replaceWithText ("processor Trim { input stream in; output stream out; process { out = in * 0.5; } }\n");

    tempDir.getChildFile ("fx/Gain.ydsp")
        .replaceWithText ("import Trim as trim;\nprocessor Gain { input stream in; output stream out; input parameter float g = 2.0; process { out = in * g; } }\n");

    tempDir.getChildFile ("lib/Math.ydsp")
        .replaceWithText ("func scale (v: float) : float { return v * 2.0; }\n");

    const auto patch = R"YDSP(
        import fx.Gain as fx;
        import lib.Math as m;
        processor P { input stream in; output stream out; process { out = m.scale (in); } }
        graph G {
            input stream x; output stream y;
            node p = P;
            node t = fx.trim.Trim;
            node g = fx.Gain (g = 3.0);
            connection { x -> p.in; p.out -> t.in; t.out -> g.in; g.out -> y; }
        }
    )YDSP";

    const auto input = makeRamp (32);

    const auto runPatch = [&] (ThreadPool* pool) -> std::vector<float>
    {
        YdspCompiler compiler;
        auto result = compiler.compile (patch, tempDir.getFullPathName(), pool);
        EXPECT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();

        if (! result.wasOk())
            return {};

        auto graphOwner = std::move (result).getValue();
        auto& graph = *graphOwner;
        graph.prepare (44100.0, 32);

        std::vector<float> output (32, 0.0f);
        const float* inPtrs[] = { input.data() };
        float* outPtrs[] = { output.data() };

        runProcess32 (graph, inPtrs, outPtrs, 32);

        return output;
    };

    const auto sequential = runPatch (nullptr);
    ThreadPool pool;
    const auto parallel = runPatch (&pool);

    ASSERT_EQ (32u, sequential.size());
    ASSERT_EQ (32u, parallel.size());

    for (int i = 0; i < 32; ++i)
    {
        EXPECT_NEAR (input[static_cast<size_t> (i)] * 3.0f, sequential[static_cast<size_t> (i)], 1e-4f);
        EXPECT_EQ (sequential[static_cast<size_t> (i)], parallel[static_cast<size_t> (i)]);
    }

    tempDir.deleteRecursively();
}

TEST (YdspJitGraphTests, CallerOwnedPoolStillRunsUnrelatedJobs)
{
    struct MarkerJob : public ThreadPoolJob
    {
        MarkerJob()
            : ThreadPoolJob ("parallel-import-marker")
        {
        }

        JobStatus runJob() override
        {
            ran = true;
            return jobHasFinished;
        }

        std::atomic<bool> ran { false };
    };

    const auto tempDir = File::getSpecialLocation (File::tempDirectory)
                             .getChildFile ("yup_ydsp_pool_marker");

    tempDir.deleteRecursively();
    tempDir.createDirectory();

    tempDir.getChildFile ("Gain.ydsp")
        .replaceWithText ("processor Gain { input stream in; output stream out; process { out = in * 2.0; } }\n");

    const auto patch = R"YDSP(
        import Gain;
        graph G { input stream x; output stream y; node g = Gain.Gain; connection { x -> g.in; g.out -> y; } }
    )YDSP";

    ThreadPool pool;
    MarkerJob marker;
    pool.addJob (&marker, false);

    YdspCompiler compiler;
    auto result = compiler.compile (patch, tempDir.getFullPathName(), &pool);
    ASSERT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();

    EXPECT_TRUE (pool.waitForJobToFinish (&marker, 1000));
    EXPECT_TRUE (marker.ran.load());

    tempDir.deleteRecursively();
}

TEST (YdspJitGraphTests, ImportsTheSameLibraryFromTwoFilesUnderDifferentNamespaces)
{
    const auto tempDir = File::getSpecialLocation (File::tempDirectory)
                             .getChildFile ("yup_ydsp_diamond_import");

    tempDir.deleteRecursively();
    tempDir.createDirectory();

    tempDir.getChildFile ("z.ydsp")
        .replaceWithText ("processor Z { input stream in; output stream out; process { out = in * 2.0; } }\n");

    tempDir.getChildFile ("x.ydsp")
        .replaceWithText ("import z;\ngraph XGraph { input stream in; output stream out; node zz = z.Z; connection { in -> zz.in; zz.out -> out; } }\n");

    tempDir.getChildFile ("y.ydsp")
        .replaceWithText ("import z as zz;\ngraph YGraph { input stream in; output stream out; node zz = zz.Z; connection { in -> zz.in; zz.out -> out; } }\n");

    const auto patch = R"YDSP(
        import x;
        import y;
        graph G {
            input stream x;
            output stream y;
            node a = x.XGraph;
            node b = y.YGraph;
            connection { x -> a.in; a.out -> b.in; b.out -> y; }
        }
    )YDSP";

    YdspCompiler compiler;
    auto result = compiler.compile (patch, tempDir.getFullPathName());
    ASSERT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();

    auto graphOwner = std::move (result).getValue();
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 32);

    auto input = makeRamp (32);
    std::vector<float> output (32, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 32);

    for (int i = 0; i < 32; ++i)
        EXPECT_NEAR (input[static_cast<size_t> (i)] * 4.0f, output[static_cast<size_t> (i)], 1e-4f);

    tempDir.deleteRecursively();
}

TEST (YdspJitGraphTests, ParallelImportsMatchSequentialForDiamondsAndFailures)
{
    const auto tempDir = File::getSpecialLocation (File::tempDirectory)
                             .getChildFile ("yup_ydsp_parallel_import_edges");

    tempDir.deleteRecursively();
    tempDir.createDirectory();

    tempDir.getChildFile ("z.ydsp")
        .replaceWithText ("processor Z { input stream in; output stream out; process { out = in * 2.0; } }\n");

    tempDir.getChildFile ("x.ydsp")
        .replaceWithText ("import z;\ngraph XGraph { input stream in; output stream out; node zz = z.Z; connection { in -> zz.in; zz.out -> out; } }\n");

    tempDir.getChildFile ("y.ydsp")
        .replaceWithText ("import z as zz;\ngraph YGraph { input stream in; output stream out; node zz = zz.Z; connection { in -> zz.in; zz.out -> out; } }\n");

    tempDir.getChildFile ("broken.ydsp")
        .replaceWithText ("processor Broken { input stream in; output stream out; process { out = ; } }\n");

    const auto diamondPatch = R"YDSP(
        import x;
        import y;
        graph G { input stream x; output stream y; node a = x.XGraph; node b = y.YGraph;
                  connection { x -> a.in; a.out -> b.in; b.out -> y; } }
    )YDSP";

    const auto missingPatch = R"YDSP(
        import Missing;
        graph G { input stream x; output stream y; node m = Missing.Missing; connection { x -> m.in; m.out -> y; } }
    )YDSP";

    const auto brokenPatch = R"YDSP(
        import broken as b;
        graph G { input stream x; output stream y; node p = b.Broken; connection { x -> p.in; p.out -> y; } }
    )YDSP";

    for (const auto& patch : { diamondPatch, missingPatch, brokenPatch })
    {
        String sequentialMessages;
        bool sequentialOk = false;

        {
            YdspCompiler compiler;
            auto sequential = compiler.compile (patch, tempDir.getFullPathName());
            sequentialOk = sequential.wasOk();

            for (int i = 0; i < compiler.getDiagnostics().getCount(); ++i)
                sequentialMessages += compiler.getDiagnostics().getItem (i).message + "\n";

            if (patch == diamondPatch)
                ASSERT_TRUE (sequentialOk) << sequentialMessages;
            else
                ASSERT_FALSE (sequentialOk);
        }

        ThreadPool pool;
        YdspCompiler compiler;
        auto parallel = compiler.compile (patch, tempDir.getFullPathName(), &pool);

        String parallelMessages;

        for (int i = 0; i < compiler.getDiagnostics().getCount(); ++i)
            parallelMessages += compiler.getDiagnostics().getItem (i).message + "\n";

        EXPECT_EQ (sequentialOk, parallel.wasOk());
        EXPECT_EQ (sequentialMessages, parallelMessages);

        if (patch == diamondPatch && parallel.wasOk())
        {
            auto graphOwner = std::move (parallel).getValue();
            auto& graph = *graphOwner;
            graph.prepare (44100.0, 32);

            auto input = makeRamp (32);
            std::vector<float> output (32, 0.0f);
            const float* inPtrs[] = { input.data() };
            float* outPtrs[] = { output.data() };

            runProcess32 (graph, inPtrs, outPtrs, 32);

            for (int i = 0; i < 32; ++i)
                EXPECT_NEAR (input[static_cast<size_t> (i)] * 4.0f, output[static_cast<size_t> (i)], 1e-4f);
        }
    }

    tempDir.deleteRecursively();
}

TEST (YdspJitGraphTests, RoutesSeparateEventInputsByName)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor A {
            input event midi1;
            output stream out;
            state float f;
            event midi1 (e: noteOn) { f = e.pitch; }
            process { out = f; }
        }
        processor B {
            input event midi2;
            output stream out;
            state float g;
            event midi2 (e: noteOn) { g = e.pitch * 2.0; }
            process { out = g; }
        }
        graph G {
            input event midi1;
            input event midi2;
            output stream y1;
            output stream y2;
            node a = A;
            node b = B;
            connection { midi1 -> a.midi1; midi2 -> b.midi2; a.out -> y1; b.out -> y2; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 32);

    EXPECT_EQ (2, graph.getEventInputCount());
    EXPECT_EQ ("midi1", graph.getEventInputName (0));
    EXPECT_EQ ("midi2", graph.getEventInputName (1));

    yup::MidiBuffer midi1;
    midi1.addEvent (yup::MidiMessage::noteOn (1, 60, static_cast<uint8> (100)), 0);

    yup::MidiBuffer midi2;
    midi2.addEvent (yup::MidiMessage::noteOn (1, 72, static_cast<uint8> (100)), 0);

    const auto run = [&] (const yup::MidiBuffer* in1, const yup::MidiBuffer* in2, std::vector<float>& out1, std::vector<float>& out2)
    {
        std::vector<yup::YdspOutputBuffer> outputBuffers;
        outputBuffers.emplace_back (yup::Span<float> (out1.data(), static_cast<size_t> (32)));
        outputBuffers.emplace_back (yup::Span<float> (out2.data(), static_cast<size_t> (32)));

        const yup::MidiBuffer* buffers[] = { in1, in2 };

        const auto result = graph.process (yup::YdspProcessRequest {
            yup::Span<const yup::YdspInputBuffer>(),
            yup::Span<yup::YdspOutputBuffer> (outputBuffers.data(), outputBuffers.size()),
            32,
            yup::Span<const yup::MidiBuffer*> (buffers, 2),
            {}
        });

        EXPECT_EQ (yup::YdspProcessResult::ok, result);
    };

    {
        std::vector<float> y1 (32, 0.0f), y2 (32, 0.0f);
        run (&midi1, &midi2, y1, y2);

        for (int i = 0; i < 32; ++i)
        {
            EXPECT_NEAR (60.0f, y1[static_cast<size_t> (i)], 1e-4f);
            EXPECT_NEAR (144.0f, y2[static_cast<size_t> (i)], 1e-4f);
        }
    }

    graph.reset();

    {
        std::vector<float> y1 (32, 0.0f), y2 (32, 0.0f);
        run (nullptr, &midi2, y1, y2);

        for (int i = 0; i < 32; ++i)
        {
            EXPECT_NEAR (0.0f, y1[static_cast<size_t> (i)], 1e-4f);
            EXPECT_NEAR (144.0f, y2[static_cast<size_t> (i)], 1e-4f);
        }
    }
}

TEST (YdspJitGraphTests, SharedMidiUsesPortOrderAfterScheduledEventsAtTheSameSample)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor Listener {
            input event a;
            input event b;
            output stream out;
            state float digits;
            event a (e: noteOn) { digits = digits * 10.0 + e.pitch; }
            event b (e: noteOn) { digits = digits * 10.0 + e.pitch + 2.0; }
            process { out = digits; }
        }
        graph G {
            input event a;
            input event b;
            output stream out;
            node listener = Listener;
            connection { a -> listener.a; b -> listener.b; listener.out -> out; }
        }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph);
    ASSERT_TRUE (graph->prepare (48000.0, 8).wasOk());
    ASSERT_NE (0u, graph->scheduleEvent (0, MidiMessage::noteOn (1, 9, 1.0f), 2));

    MidiBuffer midi;
    midi.addEvent (MidiMessage::noteOn (1, 1, 1.0f), 2);
    midi.addEvent (MidiMessage::noteOn (1, 2, 1.0f), 2);
    const MidiBuffer* events[] { &midi, &midi };
    std::array<float, 8> audio {};
    YdspOutputBuffer outputs[] { Span<float> (audio) };
    YdspProcessRequest request { {}, outputs, 8, events, {}, &midi };
    EXPECT_EQ (YdspProcessResult::invalidArgument, graph->process (request));

    request.midiOut = nullptr;
    ASSERT_EQ (YdspProcessResult::ok, graph->process (request));
    EXPECT_FLOAT_EQ (0.0f, audio[1]);
    EXPECT_FLOAT_EQ (91234.0f, audio[2]);
}

TEST (YdspJitGraphTests, NoteOffOnOneEventInputDoesNotReleaseTheOtherInputsVoice)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Voice {
            output stream out;
            input event inA;
            input event inB;
            state float pitch;
            event inA (e: noteOn) { pitch = e.pitch; }
            event inA (e: noteOff) { pitch = 0.0; }
            event inB (e: noteOn) { pitch = e.pitch + 100.0; }
            event inB (e: noteOff) { pitch = 0.0; }
            process { out = pitch; }
        }
        graph G {
            input event inA;
            input event inB;
            output stream y;
            node v = Voice[4];
            connection { inA -> v.inA; inB -> v.inB; v.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 512);

    std::vector<float> output (512, 0.0f);

    yup::MidiBuffer inA;
    inA.addEvent (yup::MidiMessage::noteOn (1, 60, static_cast<uint8> (100)), 0);
    inA.addEvent (yup::MidiMessage::noteOff (1, 60), 10);

    yup::MidiBuffer inB;
    inB.addEvent (yup::MidiMessage::noteOn (1, 60, static_cast<uint8> (100)), 20);

    inA.addEvent (yup::MidiMessage::noteOff (1, 60), 30);

    const yup::MidiBuffer* buffers[] = { &inA, &inB };

    std::vector<yup::YdspOutputBuffer> outputBuffers;
    outputBuffers.emplace_back (yup::Span<float> (output.data(), static_cast<size_t> (512)));

    EXPECT_EQ (yup::YdspProcessResult::ok,
               graph.process (yup::YdspProcessRequest {
                   yup::Span<const yup::YdspInputBuffer>(),
                   yup::Span<yup::YdspOutputBuffer> (outputBuffers.data(), outputBuffers.size()),
                   512,
                   yup::Span<const yup::MidiBuffer*> (buffers, 2),
                   {}
               }));

    for (int i = 0; i < 10; ++i)
        EXPECT_FLOAT_EQ (60.0f, output[static_cast<size_t> (i)]) << "before the inA note-off at " << i;

    for (int i = 20; i < 512; ++i)
        EXPECT_FLOAT_EQ (160.0f, output[static_cast<size_t> (i)]) << "after the inB note-on at " << i;

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, MonoNoteOffOnOneEventInputDoesNotRemoveTheOtherInputsHeldNote)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Voice {
            output stream out;
            input event inA;
            input event inB;
            state float pitch;
            state float onsets;
            event inA (e: noteOn) { pitch = e.pitch + onsets; onsets = onsets + 1.0; }
            event inA (e: noteOff) { pitch = 0.0; }
            event inB (e: noteOn) { pitch = e.pitch + 100.0; }
            event inB (e: noteOff) { pitch = 0.0; }
            process { out = pitch; }
        }
        graph G {
            input event inA;
            input event inB;
            output stream y;
            node v = Voice [[ mode: mono ]];
            connection { inA -> v.inA; inB -> v.inB; v.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 512);

    std::vector<float> output (512, 0.0f);

    const auto runBlock = [&] (const yup::MidiBuffer* a, const yup::MidiBuffer* b)
    {
        output.assign (512, 0.0f);

        const yup::MidiBuffer* buffers[] = { a, b };

        std::vector<yup::YdspOutputBuffer> outputBuffers;
        outputBuffers.emplace_back (yup::Span<float> (output.data(), static_cast<size_t> (512)));

        return graph.process (yup::YdspProcessRequest {
            yup::Span<const yup::YdspInputBuffer>(),
            yup::Span<yup::YdspOutputBuffer> (outputBuffers.data(), outputBuffers.size()),
            512,
            yup::Span<const yup::MidiBuffer*> (buffers, 2),
            {}
        });
    };

    {
        yup::MidiBuffer inB;
        inB.addEvent (yup::MidiMessage::noteOn (1, 60, static_cast<uint8> (100)), 0);

        EXPECT_EQ (yup::YdspProcessResult::ok, runBlock (nullptr, &inB));

        for (int i = 0; i < 512; ++i)
            EXPECT_FLOAT_EQ (160.0f, output[static_cast<size_t> (i)]) << "B's note sounding at " << i;
    }

    {
        yup::MidiBuffer inA;
        inA.addEvent (yup::MidiMessage::noteOn (1, 60, static_cast<uint8> (100)), 0);
        inA.addEvent (yup::MidiMessage::noteOff (1, 60), 10);

        EXPECT_EQ (yup::YdspProcessResult::ok, runBlock (&inA, nullptr));

        for (int i = 0; i < 10; ++i)
            EXPECT_FLOAT_EQ (60.0f, output[static_cast<size_t> (i)]) << "A takes priority at " << i;

        for (int i = 10; i < 512; ++i)
            EXPECT_FLOAT_EQ (160.0f, output[static_cast<size_t> (i)]) << "B's note survives A's release at " << i;
    }

    {
        MidiBuffer inA, inB;
        inA.addEvent (MidiMessage::noteOn (1, 60, static_cast<uint8> (100)), 0);
        inB.addEvent (MidiMessage::noteOff (1, 60), 10);
        EXPECT_EQ (YdspProcessResult::ok, runBlock (&inA, &inB));
        EXPECT_FLOAT_EQ (61.0f, output[0]);
        EXPECT_FLOAT_EQ (61.0f, output[10]) << "Releasing B must not retrigger A";
    }

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, AllSoundOffOnEachInputSilencesAtItsOwnOffset)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Voice {
            output stream out;
            input event inA;
            input event inB;
            state float active;
            event inA (e: noteOn) { active = 1.0; }
            process { out = active; }
        }
        graph G {
            input event inA;
            input event inB;
            output stream y;
            node v = Voice;
            connection { inA -> v.inA; inB -> v.inB; v.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 512);

    std::vector<float> output (512, 0.0f);

    yup::MidiBuffer inA;
    inA.addEvent (yup::MidiMessage::noteOn (1, 60, static_cast<uint8> (100)), 0);
    inA.addEvent (yup::MidiMessage::controllerEvent (1, 120, 0), 100);

    yup::MidiBuffer inB;
    inB.addEvent (yup::MidiMessage::controllerEvent (1, 120, 0), 200);

    const yup::MidiBuffer* buffers[] = { &inA, &inB };

    std::vector<yup::YdspOutputBuffer> outputBuffers;
    outputBuffers.emplace_back (yup::Span<float> (output.data(), static_cast<size_t> (512)));

    EXPECT_EQ (yup::YdspProcessResult::ok,
               graph.process (yup::YdspProcessRequest {
                   yup::Span<const yup::YdspInputBuffer>(),
                   yup::Span<yup::YdspOutputBuffer> (outputBuffers.data(), outputBuffers.size()),
                   512,
                   yup::Span<const yup::MidiBuffer*> (buffers, 2),
                   {}
               }));

    for (int i = 0; i < 100; ++i)
        EXPECT_FLOAT_EQ (1.0f, output[static_cast<size_t> (i)]) << "before the first all-sound-off at " << i;

    for (int i = 100; i < 512; ++i)
        EXPECT_FLOAT_EQ (0.0f, output[static_cast<size_t> (i)]) << "after the first all-sound-off at " << i;

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, AllSoundOffSilencesANoteRetriggeredAfterIt)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Voice {
            output stream out;
            input event inA;
            input event inB;
            state float active;
            event inA (e: noteOn) { active = 1.0; }
            process { out = active; }
        }
        graph G {
            input event inA;
            input event inB;
            output stream y;
            node v = Voice;
            connection { inA -> v.inA; inB -> v.inB; v.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 512);

    std::vector<float> output (512, 0.0f);

    yup::MidiBuffer inA;
    inA.addEvent (yup::MidiMessage::noteOn (1, 60, static_cast<uint8> (100)), 0);
    inA.addEvent (yup::MidiMessage::controllerEvent (1, 120, 0), 100);
    inA.addEvent (yup::MidiMessage::noteOn (1, 60, static_cast<uint8> (100)), 150);
    inA.addEvent (yup::MidiMessage::controllerEvent (1, 120, 0), 200);

    yup::MidiBuffer inB;

    const yup::MidiBuffer* buffers[] = { &inA, &inB };

    std::vector<yup::YdspOutputBuffer> outputBuffers;
    outputBuffers.emplace_back (yup::Span<float> (output.data(), static_cast<size_t> (512)));

    EXPECT_EQ (yup::YdspProcessResult::ok,
               graph.process (yup::YdspProcessRequest {
                   yup::Span<const yup::YdspInputBuffer>(),
                   yup::Span<yup::YdspOutputBuffer> (outputBuffers.data(), outputBuffers.size()),
                   512,
                   yup::Span<const yup::MidiBuffer*> (buffers, 2),
                   {}
               }));

    for (int i = 0; i < 100; ++i)
        EXPECT_FLOAT_EQ (1.0f, output[static_cast<size_t> (i)]) << "first sounding segment at " << i;

    for (int i = 100; i < 150; ++i)
        EXPECT_FLOAT_EQ (0.0f, output[static_cast<size_t> (i)]) << "silenced at " << i;

    for (int i = 150; i < 200; ++i)
        EXPECT_FLOAT_EQ (1.0f, output[static_cast<size_t> (i)]) << "re-triggered at " << i;

    for (int i = 200; i < 512; ++i)
        EXPECT_FLOAT_EQ (0.0f, output[static_cast<size_t> (i)]) << "silenced again at " << i;

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, AssemblesKernelsWithLargeStateLayouts)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor DelayLine {
            input stream in;
            output stream out;
            state float buf[5000];
            state int wp;
            process {
                buf[wp] = in;
                out = in + 0.5 * buf[wp];
                wp = wp + 1;
                if (wp >= 5000) { wp = 0; }
            }
        }
        processor Rings {
            input stream in;
            output stream out;
            process {
                let a = in @ 2000;
                let b = in @ 2000;
                let c = in @ 2000;
                out = a + b + c;
            }
        }
        graph G { input stream x; output stream y; node d = DelayLine; node r = Rings; connection { x -> d.in; d.out -> r.in; r.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 32);

    auto input = makeRamp (32);
    std::vector<float> output (32, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 32);

    for (int i = 0; i < 32; ++i)
        EXPECT_NEAR (0.0f, output[static_cast<size_t> (i)], 1e-4f);

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, RunsReverbStyleMultipleDelays)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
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
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 32);

    auto input = makeRamp (32);
    std::vector<float> output (32, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    for (int block = 0; block < 16; ++block)
        runProcess32 (graph, inPtrs, outPtrs, 32);

    for (int i = 0; i < 32; ++i)
    {
        EXPECT_TRUE (std::isfinite (output[static_cast<size_t> (i)]));
        EXPECT_LT (std::fabs (output[static_cast<size_t> (i)]), 100.0f);
    }

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, RunsBlockModeWithLoop)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor BlockGain {
            input stream in;
            output stream out;
            input parameter float drive = 1;
            process block {
                for i in 0..blockSize { out[i] = in[i] * drive; }
            }
        }
        graph G { input stream x; output stream y; node b = BlockGain (drive = 3); connection { x -> b.in; b.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 32);

    auto input = makeRamp (32);
    std::vector<float> output (32, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 32);

    for (int i = 0; i < 32; ++i)
        EXPECT_NEAR (input[static_cast<size_t> (i)] * 3.0f, output[static_cast<size_t> (i)], 1e-5f);

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, SetsAndReadsParameters)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Gain {
            input stream in;
            output stream out;
            input parameter float drive = 1;
            output parameter float level;
            process { out = in * drive; level = abs (out); }
        }
        graph G {
            input stream x;
            output stream y;
            input parameter float master = 0.5;
            node g = Gain;
            connection { x -> g.in; g.out -> y; master -> g.drive; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    EXPECT_TRUE (graph.hasParameter ("master"));
    EXPECT_TRUE (graph.hasParameter ("g.drive"));
    EXPECT_EQ (0.5f, graph.getParameter ("master"));

    graph.prepare (44100.0, 16);

    auto input = makeRamp (16);
    std::vector<float> output (16, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    graph.setParameter ("master", 0.25f);
    runProcess32 (graph, inPtrs, outPtrs, 16);

    for (int i = 0; i < 16; ++i)
        EXPECT_NEAR (input[static_cast<size_t> (i)] * 0.25f, output[static_cast<size_t> (i)], 1e-5f);

    EXPECT_NEAR (fabsf (output[15]), graph.getOutputValue ("g.level"), 1e-6f);

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, RunsMultiNodeGraphWithSidechain)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Saturator {
            input stream in;
            input stream side;
            output stream out;
            process { out = tanh (in * (1 + 0.5 * side)); }
        }
        processor Gain {
            input stream in;
            output stream out;
            process { out = in * 0.5; }
        }
        graph G {
            input stream dry;
            input stream sc;
            output stream wet;
            node sat = Saturator;
            node gain = Gain;
            connection {
                dry -> sat.in;
                sc -> sat.side;
                sat.out -> gain.in;
                gain.out -> wet;
            }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 32);

    auto dry = makeRamp (32);
    auto sc = makeRamp (32, 0.1f);
    std::vector<float> wet (32, 0.0f);
    const float* inPtrs[] = { dry.data(), sc.data() };
    float* outPtrs[] = { wet.data() };

    runProcess32 (graph, inPtrs, outPtrs, 32);

    for (int i = 0; i < 32; ++i)
    {
        const auto x = dry[static_cast<size_t> (i)];
        const auto side = sc[static_cast<size_t> (i)];
        const auto expected = 0.5f * tanhf (x * (1.0f + 0.5f * side));
        EXPECT_NEAR (expected, wet[static_cast<size_t> (i)], 1e-4f);
    }

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, AlgebraAndConnectionsProduceSameResult)
{
    YdspCompiler compilerA;
    YdspCompiler compilerB;

    auto graphAOwner = compilePatch (R"YDSP(
        processor Gain { input stream in; output stream out; input parameter float g = 1; process { out = in * g; } }
        graph G {
            input stream dry;
            output stream wet;
            node g1 = Gain (g = 2);
            node g2 = Gain (g = 3);
            connection { dry -> g1.in; g1.out -> g2.in; g2.out -> wet; }
        }
    )YDSP",
                                compilerA);
    ASSERT_TRUE (graphAOwner != nullptr);
    auto& graphA = *graphAOwner;

    auto graphBOwner = compilePatch (R"YDSP(
        processor Gain { input stream in; output stream out; input parameter float g = 1; process { out = in * g; } }
        graph G {
            input stream dry;
            output stream wet;
            process = dry : Gain (g = 2) : Gain (g = 3) : wet;
        }
    )YDSP",
                                compilerB);
    ASSERT_TRUE (graphBOwner != nullptr);
    auto& graphB = *graphBOwner;


    graphA.prepare (44100.0, 32);
    graphB.prepare (44100.0, 32);

    auto input = makeRamp (32);
    std::vector<float> outA (32), outB (32);
    const float* inPtrs[] = { input.data() };
    float* outAPtrs[] = { outA.data() };
    float* outBPtrs[] = { outB.data() };

    runProcess32 (graphA, inPtrs, outAPtrs, 32);
    runProcess32 (graphB, inPtrs, outBPtrs, 32);

    for (int i = 0; i < 32; ++i)
        EXPECT_NEAR (outA[static_cast<size_t> (i)], outB[static_cast<size_t> (i)], 1e-6f);

    dumpAsmOnFailure (graphA);
    dumpAsmOnFailure (graphB);
}

TEST (YdspJitGraphTests, ReportsCompileErrors)
{
    YdspCompiler compiler;

    auto result = compiler.compile (R"YDSP(processor P { input stream in; output stream out; process { out = missing; } }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP");

    EXPECT_TRUE (result.failed());
    EXPECT_TRUE (compiler.getDiagnostics().hasErrors());
    EXPECT_EQ (1, compiler.getDiagnostics().getItem (0).range.startLine);
}

TEST (YdspJitGraphTests, ExposesExecutionReport)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Taps {
            input stream in;
            output stream out;
            process block {
                for i in 0..8 { out[i] = in[i]; }
            }
        }
        graph G { input stream x; output stream y; node t = Taps; connection { x -> t.in; t.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;

    const auto& report = graph.getExecutionReport();
    ASSERT_EQ (1u, report.getKernels().size());
    EXPECT_EQ ("Taps", report.getKernels()[0].name);
    EXPECT_GT (report.getKernels()[0].instructionCount, 0);
    EXPECT_EQ (8, report.getKernels()[0].boundedIterationCount);
    EXPECT_TRUE (report.isProvenRealtimeSafe());

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, RunsBiquadLowpass)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor BiquadLP {
            input stream in;
            output stream out;
            state float z1;
            state float z2;
            process {
                let b0 = 0.0002414;
                let b1 = 0.0004827;
                let b2 = 0.0002414;
                let a1 = -1.9556;
                let a2 = 0.9565;
                let y = b0 * in + z1;
                z1 = b1 * in - a1 * y + z2;
                z2 = b2 * in - a2 * y;
                out = y;
            }
        }
        graph G { input stream x; output stream y; node f = BiquadLP; connection { x -> f.in; f.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;

    constexpr int kBlockSize = 512;
    constexpr float dcGain = (0.0002414f + 0.0004827f + 0.0002414f) / (1.0f + (-1.9556f) + 0.9565f);

    graph.prepare (44100.0, kBlockSize);

    std::vector<float> input (kBlockSize, 1.0f);
    std::vector<float> output (kBlockSize, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, kBlockSize);

    const auto steady = output[kBlockSize - 1];
    EXPECT_NEAR (dcGain, steady, 0.01f);

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, RunsBiquadHighpass)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor BiquadHP {
            input stream in;
            output stream out;
            state float z1;
            state float z2;
            process {
                let b0 = 0.9780;
                let b1 = -1.9561;
                let b2 = 0.9780;
                let a1 = -1.9556;
                let a2 = 0.9565;
                let y = b0 * in + z1;
                z1 = b1 * in - a1 * y + z2;
                z2 = b2 * in - a2 * y;
                out = y;
            }
        }
        graph G { input stream x; output stream y; node f = BiquadHP; connection { x -> f.in; f.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;

    constexpr int kBlockSize = 512;
    constexpr float dcGain = (0.9780f + (-1.9561f) + 0.9780f) / (1.0f + (-1.9556f) + 0.9565f);

    graph.prepare (44100.0, kBlockSize);

    std::vector<float> input (kBlockSize, 1.0f);
    std::vector<float> output (kBlockSize, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, kBlockSize);

    const auto steady = output[kBlockSize - 1];
    EXPECT_NEAR (dcGain, steady, 0.01f);

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, RunsEnvelopeFollower)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor EnvFollower {
            input stream in;
            output stream out;
            state float env;
            process {
                let attack = 0.01;
                let release = 0.0001;
                let rect = abs (in);
                let coeff = (rect > env) ? attack : release;
                env = env + coeff * (rect - env);
                out = env;
            }
        }
        graph G { input stream x; output stream y; node e = EnvFollower; connection { x -> e.in; e.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    auto input = makeRamp (64);
    std::vector<float> output (64, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 64);

    for (int i = 0; i < 64; ++i)
        EXPECT_GE (output[static_cast<size_t> (i)], 0.0f);

    float previous = -1.0f;
    for (int i = 0; i < 64; ++i)
    {
        EXPECT_GE (output[static_cast<size_t> (i)], previous);
        previous = output[static_cast<size_t> (i)];
    }

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, RunsPeakDetector)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor PeakDet {
            input stream in;
            output stream out;
            state float peak;
            process {
                let rect = abs (in);
                peak = max (peak * 0.9995, rect);
                out = peak;
            }
        }
        graph G { input stream x; output stream y; node p = PeakDet; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 32);

    std::vector<float> input (32, 1.0f);
    std::vector<float> output (32, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 32);

    EXPECT_NEAR (1.0f, output[31], 0.01f);

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, RunsRingModulator)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor RingMod {
            input stream in;
            output stream out;
            state float phase;
            process {
                let carrier = sin (phase);
                out = in * carrier;
                phase = phase + 0.1;
            }
        }
        graph G { input stream x; output stream y; node r = RingMod; connection { x -> r.in; r.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    std::vector<float> input (64, 1.0f);
    std::vector<float> output (64, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 64);

    float phase = 0.0f;
    for (int i = 0; i < 64; ++i)
    {
        const auto expected = sinf (phase);
        EXPECT_NEAR (expected, output[static_cast<size_t> (i)], 1e-4f);
        phase += 0.1f;
    }

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, ParameterModulationFromHost)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor ModGain {
            input stream in;
            output stream out;
            input parameter float g = 1;
            process { out = in * g; }
        }
        graph G {
            input stream x;
            output stream y;
            input parameter float master = 1;
            node m = ModGain;
            connection { x -> m.in; m.out -> y; master -> m.g; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 16);

    auto input = makeRamp (16);
    std::vector<float> output (16, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    for (int block = 0; block < 4; ++block)
    {
        const float gain = 0.5f + static_cast<float> (block) * 0.25f; // 0.5, 0.75, 1.0, 1.25
        graph.setParameter ("master", gain);
        runProcess32 (graph, inPtrs, outPtrs, 16);

        for (int i = 0; i < 16; ++i)
            EXPECT_NEAR (input[static_cast<size_t> (i)] * gain, output[static_cast<size_t> (i)], 1e-5f)
                << "block " << block << " sample " << i;
    }

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, MeterOutputsReflectLastBlock)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor RMS {
            input stream in;
            output stream out;
            output parameter float accum;
            process { out = in; accum = accum + in * in; }
        }
        graph G {
            input stream x;
            output stream y;
            output parameter float meter;
            node r = RMS;
            connection { x -> r.in; r.out -> y; r.accum -> meter; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 16);

    auto input = makeRamp (16, 0.5f);
    std::vector<float> output (16, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 16);

    const auto meterVal = graph.getOutputValue ("meter");
    EXPECT_GT (meterVal, 0.0f);

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, MultiBlockAccumulation)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Acc {
            input stream in;
            output stream out;
            state float sum;
            process { sum = sum + in; out = sum; }
        }
        graph G { input stream x; output stream y; node a = Acc; connection { x -> a.in; a.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 16);

    std::vector<float> input (16, 2.0f);
    std::vector<float> output (16, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 16);

    float runningSum = 32.0f; // block 1: 16 * 2 = 32

    runProcess32 (graph, inPtrs, outPtrs, 16);
    runningSum += 32.0f; // block 2 -> running sum = 64
    runProcess32 (graph, inPtrs, outPtrs, 16);
    runningSum += 32.0f; // block 3 -> running sum = 96

    EXPECT_NEAR (runningSum, output[15], 1e-4f);

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, GraphWithMultipleInputsAndOutputs)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Mixer {
            input stream a;
            input stream b;
            output stream sum;
            output stream diff;
            process { sum = a + b; diff = a - b; }
        }
        graph Mix {
            input stream left, right;
            output stream mix, delta;
            node m = Mixer;
            connection {
                left -> m.a;
                right -> m.b;
                m.sum -> mix;
                m.diff -> delta;
            }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 32);

    auto left = makeRamp (32, 0.1f);
    auto right = makeRamp (32, 0.2f);

    std::vector<float> mixOut (32, 0.0f);
    std::vector<float> deltaOut (32, 0.0f);
    const float* inPtrs[] = { left.data(), right.data() };
    float* outPtrs[] = { mixOut.data(), deltaOut.data() };

    runProcess32 (graph, inPtrs, outPtrs, 32);

    for (int i = 0; i < 32; ++i)
    {
        const auto a = left[static_cast<size_t> (i)];
        const auto b = right[static_cast<size_t> (i)];
        EXPECT_NEAR (a + b, mixOut[static_cast<size_t> (i)], 1e-5f);
        EXPECT_NEAR (a - b, deltaOut[static_cast<size_t> (i)], 1e-5f);
    }

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, BlockModeCircularBufferDelay)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor CircDelay {
            input stream in;
            output stream out;
            state float buf[128];
            state int wp;
            process block {
                for i in 0..blockSize {
                    buf[wp] = in[i];
                    let rp = (wp >= 8) ? (wp - 8) : (wp - 8 + 128);
                    out[i] = buf[rp];
                    wp = (wp + 1) % 128;
                }
            }
        }
        graph G { input stream x; output stream y; node d = CircDelay; connection { x -> d.in; d.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 32);

    auto input = makeRamp (32);
    std::vector<float> output (32, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 32);

    for (int i = 0; i < 8; ++i)
        EXPECT_NEAR (0.0f, output[static_cast<size_t> (i)], 1e-6f) << "sample " << i;

    for (int i = 8; i < 32; ++i)
        EXPECT_NEAR (input[static_cast<size_t> (i - 8)], output[static_cast<size_t> (i)], 1e-6f) << "sample " << i;

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, IdenticalGraphsProduceIdenticalOutput)
{
    YdspCompiler compiler;

    auto source = R"YDSP(
        processor P { input stream in; output stream out; input parameter float g = 1; process { out = tanh (in * g); } }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP";

    auto graphAOwner = compilePatch (source, compiler);
    ASSERT_TRUE (graphAOwner != nullptr);
    auto& graphA = *graphAOwner;
    YdspCompiler compilerB;
    auto graphBOwner = compilePatch (source, compilerB);
    ASSERT_TRUE (graphBOwner != nullptr);
    auto& graphB = *graphBOwner;

    graphA.prepare (44100.0, 128);
    graphB.prepare (44100.0, 128);

    auto input = makeRamp (128, -1.0f);
    std::vector<float> outA (128), outB (128);
    const float* inPtrs[] = { input.data() };
    float* outAPtrs[] = { outA.data() };
    float* outBPtrs[] = { outB.data() };

    runProcess32 (graphA, inPtrs, outAPtrs, 128);
    runProcess32 (graphB, inPtrs, outBPtrs, 128);

    for (int i = 0; i < 128; ++i)
        EXPECT_NEAR (outA[static_cast<size_t> (i)], outB[static_cast<size_t> (i)], 1e-6f);

    dumpAsmOnFailure (graphA);
    dumpAsmOnFailure (graphB);
}

TEST (YdspJitGraphTests, HandlesSmallBlockSize)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor P { input stream in; output stream out; process { out = in * 2; } }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 1);

    std::vector<float> input = { 0.5f };
    std::vector<float> output (1, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 1);

    EXPECT_NEAR (1.0f, output[0], 1e-5f);

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, HandlesLargeBlockSize)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor P { input stream in; output stream out; process { out = in; } }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 512);

    auto input = makeRamp (512);
    std::vector<float> output (512, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 512);

    for (int i = 0; i < 512; ++i)
        EXPECT_NEAR (input[static_cast<size_t> (i)], output[static_cast<size_t> (i)], 1e-6f);

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, HandlesPatchWithoutGraph)
{
    YdspCompiler compiler;

    auto result = compiler.compile (R"YDSP(
        processor P { input stream in; output stream out; process { out = in; } }
    )YDSP");

    EXPECT_TRUE (result.failed());
}

TEST (YdspJitGraphTests, RunsProcessorWithFunctionCall)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            func doubleIt(x: float) : float {
                return x * 2.0;
            }
            process { out = doubleIt(in); }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 32);

    auto input = makeRamp (32);
    std::vector<float> output (32, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 32);

    for (int i = 0; i < 32; ++i)
        EXPECT_NEAR (input[static_cast<size_t> (i)] * 2.0f, output[static_cast<size_t> (i)], 1e-5f);

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, RunsProcessorWithMultiParamFunction)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            func lerp(a: float, b: float, t: float) : float {
                return a + (b - a) * t;
            }
            process { out = lerp(in, out', 0.5); }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 32);

    auto input = makeRamp (32);
    std::vector<float> output (32, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 32);

    float previous = 0.0f;
    for (int i = 0; i < 32; ++i)
    {
        const auto expected = 0.5f * input[static_cast<size_t> (i)] + 0.5f * previous;
        EXPECT_NEAR (expected, output[static_cast<size_t> (i)], 1e-5f);
        previous = output[static_cast<size_t> (i)];
    }

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, FunctionParameterMutationDoesNotClobberCallerLocal)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            func scaleThenZero(t: float) : float {
                t = t * 2.0;
                return t;
            }
            process {
                float x = in;
                out = scaleThenZero(x) - x;
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 32);

    auto input = makeRamp (32);
    std::vector<float> output (32, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 32);

    for (int i = 0; i < 32; ++i)
        EXPECT_NEAR (input[static_cast<size_t> (i)], output[static_cast<size_t> (i)], 1e-5f);

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, FunctionParameterMutationPreservesStateStore)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor P {
            output stream out;
            state float phase;
            func halve(t: float) : float {
                t = t * 0.5;
                return t;
            }
            process {
                phase = phase + 0.25;
                if (phase >= 1.0) { phase = phase - 1.0; }
                out = halve(phase) * 2.0 + phase;
            }
        }
        graph G { output stream y; node p = P; connection { p.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 32);

    std::vector<float> output (32, 0.0f);
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, nullptr, outPtrs, 32);

    float phase = 0.0f;
    for (int i = 0; i < 32; ++i)
    {
        phase = phase + 0.25f;
        if (phase >= 1.0f)
            phase = phase - 1.0f;

        EXPECT_NEAR (2.0f * phase, output[static_cast<size_t> (i)], 1e-5f);
    }

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, CompoundAssignmentOnAnIndexedTargetComputesCorrectly)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float buf[4];
            process {
                let idx = 2;
                buf[idx] += in;
                out = buf[idx];
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 8);

    auto input = makeRamp (8, 1.0f);
    std::vector<float> output (8, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 8);

    float expected = 0.0f;
    for (int i = 0; i < 8; ++i)
    {
        expected += input[static_cast<size_t> (i)];
        EXPECT_NEAR (expected, output[static_cast<size_t> (i)], 1e-5f);
    }

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, RejectsRecursionTheAnalyzerMissesInsteadOfCrashing)
{
    YdspCompiler compiler;

    auto result = compiler.compile (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            func fact(n: float) : float {
                float r = 1.0;
                if (n > 0.0) { r = n * fact(n - 1.0); }
                return r;
            }
            process { out = fact(in); }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP");

    EXPECT_FALSE (result.wasOk());
    EXPECT_TRUE (compiler.getDiagnostics().hasErrors());
}

TEST (YdspJitGraphTests, SpecializesSamplePrecisionAndHistoryTogether)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor History (Sample: type = float, N: int = 1) {
            input stream Sample in;
            output stream Sample out;
            state Sample buf[N];
            state int cursor;
            func scale (v: Sample): Sample { return v * Sample (2); }
            process {
                Sample delayed = buf[cursor];
                buf[cursor] = in;
                cursor = (cursor + 1) % N;
                out = scale (delayed);
            }
        }
        graph G {
            input stream x;
            input stream float64 wide;
            output stream y;
            output stream float64 precise;
            node a = History;
            node b = History (N = 2, Sample = float64);
            connection { x -> a.in; a.out -> y; wide -> b.in; b.out -> precise; }
        }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph) << compiler.getDiagnostics().toString();
    ASSERT_TRUE (graph->prepare (48000.0, 4).wasOk());
    const float x[] { 1, 2, 3, 4 };
    const double wide[] { 1.0000000001, -0.9999999999, 0, 0 };
    float y[4] {};
    double precise[4] {};
    std::vector<YdspInputBuffer> inputs { Span<const float> (x, 4), Span<const double> (wide, 4) };
    std::vector<YdspOutputBuffer> outputs { Span<float> (y, 4), Span<double> (precise, 4) };
    graph->process (YdspProcessRequest { inputs, outputs, 4 });
    for (int i = 0; i < 4; ++i)
    {
        EXPECT_EQ (i < 1 ? 0.0f : 2 * x[i - 1], y[i]);
        EXPECT_EQ (i < 2 ? 0.0 : 2 * wide[i - 2], precise[i]);
    }
}

TEST (YdspJitGraphTests, SpecializesNestedMonoAndStereoFilterBanksAtBothPrecisions)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor Filter (Sample: type = float) {
            input stream Sample x;
            output stream Sample y;
            state Sample previous;
            process { y = (x + previous) * Sample (0.5); previous = x; }
        }
        graph Bank (T: type = float, N: int = 1) {
            input stream T x[N];
            output stream T y[N];
            node f[N] = Filter (Sample = T);
            connection { x -> f.x; f.y -> y; }
        }
        graph Effect (Scalar: type = float, Channels: int = 1) {
            node bank = Bank (T = Scalar, N = Channels);
            input bank.x;
            output bank.y;
        }
        graph Main [[ main ]] {
            input stream x[2]; input stream float64 wide[2];
            output stream mono, stereo[2];
            output stream float64 mono64, stereo64[2];
            node a = Effect;
            node b = Effect (Channels = 2);
            node c = Effect (Scalar = float64);
            node d = Effect (Scalar = float64, Channels = 2);
            connection {
                x[0] -> a.x; a.y -> mono; x -> b.x; b.y -> stereo;
                wide[0] -> c.x; c.y -> mono64; wide -> d.x; d.y -> stereo64;
            }
        }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph) << compiler.getDiagnostics().toString();
    ASSERT_TRUE (graph->prepare (48000.0, 2).wasOk());
    const float left[] { 1, 0 }, right[] { -2, 0 };
    const double wideLeft[] { 1.0000000001, 0 }, wideRight[] { -2.0000000001, 0 };
    float mono[2] {}, l[2] {}, r[2] {};
    double mono64[2] {}, l64[2] {}, r64[2] {};
    YdspInputBuffer inputs[] { Span<const float> (left), Span<const float> (right), Span<const double> (wideLeft), Span<const double> (wideRight) };
    YdspOutputBuffer outputs[] { Span<float> (mono), Span<float> (l), Span<float> (r), Span<double> (mono64), Span<double> (l64), Span<double> (r64) };
    graph->process (YdspProcessRequest { inputs, outputs, 2 });
    for (int i = 0; i < 2; ++i)
    {
        EXPECT_EQ (0.5f, mono[i]);
        EXPECT_EQ (0.5f, l[i]);
        EXPECT_EQ (-1.0f, r[i]);
        EXPECT_EQ (wideLeft[0] * 0.5, mono64[i]);
        EXPECT_EQ (wideLeft[0] * 0.5, l64[i]);
        EXPECT_EQ (wideRight[0] * 0.5, r64[i]);
    }
}

TEST (YdspJitGraphTests, DestructuresStatefulResultsOnceInSourceOrder)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor P (T: type = float) {
            input stream in;
            output stream out;
            state int counter;
            func advance (): int { counter += 1; return counter; }
            func parts (x: T): (int, T, bool) {
                if (x < 0.0) { return (counter, -x, false); }
                return (counter, x + T (advance ()), true);
            }
            process {
                let (before, value, positive) = parts (in);
                out = T (before) * 10.0 + (positive ? value : -value);
            }
        }
        graph G { input stream x; output stream y; process = x : P : y; }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph) << compiler.getDiagnostics().toString();
    ASSERT_TRUE (graph->prepare (48000.0, 4).wasOk());
    const float input[] { 1, -2, 3, 4 };
    float output[4] {};
    const float* inputs[] { input };
    float* outputs[] { output };
    runProcess32 (*graph, inputs, outputs, 4);
    EXPECT_EQ (2.0f, output[0]);
    EXPECT_EQ (8.0f, output[1]);
    EXPECT_EQ (15.0f, output[2]);
    EXPECT_EQ (27.0f, output[3]);
}

TEST (YdspJitGraphTests, SelectsOverloadsAfterTypeSpecialization)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        func pick (v: int): float { return 1.0; }
        func pick (v: float): float { return 2.0; }
        processor Source (T: type = int) {
            output stream out;
            process { out = pick (T (0)); }
        }
        graph G {
            output stream a, b;
            node i = Source;
            node f = Source (T = float);
            connection { i.out -> a; f.out -> b; }
        }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph) << compiler.getDiagnostics().toString();
    ASSERT_TRUE (graph->prepare (48000.0, 1).wasOk());
    float a = 0.0f, b = 0.0f;
    float* outputs[] { &a, &b };
    runProcess32 (*graph, nullptr, outputs, 1);
    EXPECT_EQ (1.0f, a);
    EXPECT_EQ (2.0f, b);
}

TEST (YdspJitGraphTests, RunsFloat64StreamGraph)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor F64Gain {
            input stream float64 in;
            output stream float64 out;
            input parameter float64 gain = 0.5;
            process { out = in * gain; }
        }
        graph G {
            input stream float64 x;
            output stream float64 y;
            input parameter float64 master = 2.0;
            node g = F64Gain;
            connection { x -> g.in; g.out -> y; master -> g.gain; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;

    EXPECT_EQ (YdspElementType::float64, graph.getInputStreamType (0));
    EXPECT_EQ (YdspElementType::float64, graph.getOutputStreamType (0));
    EXPECT_EQ (YdspElementType::float64, graph.getParameterType ("master"));
    EXPECT_EQ (YdspElementType::float64, graph.getParameterType ("g.gain"));

    graph.prepare (44100.0, 32);

    // The graph-level default (2.0) is copied to the node parameter.
    EXPECT_NEAR (2.0, graph.getDoubleParameter ("master"), 1e-12);
    EXPECT_NEAR (2.0, graph.getDoubleParameter ("g.gain"), 1e-12);

    std::vector<double> input (32);
    for (int i = 0; i < 32; ++i)
        input[static_cast<size_t> (i)] = 0.01 * static_cast<double> (i) - 0.15;

    std::vector<double> output (32, 0.0);

    std::vector<yup::YdspInputBuffer> inputBuffers { yup::Span<const double> (input.data(), 32) };
    std::vector<yup::YdspOutputBuffer> outputBuffers { yup::Span<double> (output.data(), 32) };

    graph.process (yup::YdspProcessRequest { inputBuffers, outputBuffers, 32 });

    for (int i = 0; i < 32; ++i)
        EXPECT_NEAR (input[static_cast<size_t> (i)] * 2.0, output[static_cast<size_t> (i)], 1e-9);

    graph.setDoubleParameter ("master", 0.25);
    graph.process (yup::YdspProcessRequest { inputBuffers, outputBuffers, 32 });

    for (int i = 0; i < 32; ++i)
        EXPECT_NEAR (input[static_cast<size_t> (i)] * 0.25, output[static_cast<size_t> (i)], 1e-9);

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, RunsInt64ParamAndState)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Counter {
            input stream in;
            output stream out;
            input parameter int64 start = 0;
            state int64 counter;
            process {
                counter = start + 1;
                out = float32 (float64 (counter));
            }
        }
        graph G {
            input stream x;
            output stream y;
            input parameter int64 seed = 100;
            node c = Counter;
            connection { x -> c.in; c.out -> y; seed -> c.start; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;

    EXPECT_EQ (YdspElementType::int64, graph.getParameterType ("seed"));
    EXPECT_EQ (100, graph.getIntParameter ("seed"));

    graph.prepare (44100.0, 16);

    std::vector<float> input (16, 0.0f);
    std::vector<float> output (16, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 16);

    for (int i = 0; i < 16; ++i)
        EXPECT_NEAR (101.0f, output[static_cast<size_t> (i)], 1e-4f);

    graph.setIntParameter ("seed", 7);
    runProcess32 (graph, inPtrs, outPtrs, 16);

    for (int i = 0; i < 16; ++i)
        EXPECT_NEAR (8.0f, output[static_cast<size_t> (i)], 1e-4f);

    dumpAsmOnFailure (graph);
}

//==============================================================================

TEST (YdspJitGraphTests, RunsBitwiseInt32Ops)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Bit {
            output stream float out;
            process {
                let a = 60;          // 0b111100
                let b = 10;          // 0b001010
                let s = 3;
                let and_ = a & b;
                let or_  = a | b;
                let xor_ = a ^ b;
                let shl_ = a << s;
                let shr_ = a >> s;
                let not_ = ~a & 255; // ~60 = -61 (0xFFFFFFC3), & 0xFF = 195
                out = float (and_ + or_ + xor_ + shl_ + shr_ + not_);
            }
        }
        graph G { output stream y; node b = Bit; connection { b.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    std::vector<float> output (64, 0.0f);
    const float* inPtrs[] = { nullptr };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 64);

    constexpr float expected = 8.0f + 62.0f + 54.0f + 480.0f + 7.0f + 195.0f;

    for (int i = 0; i < 64; ++i)
        EXPECT_NEAR (expected, output[static_cast<size_t> (i)], 1e-5f);

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, RunsHexAndBinaryIntegerLiterals)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Bit {
            output stream float out;
            process {
                let masked = 0x1FF & 0xFF;   // 511 & 255 = 255
                let bits   = 0b1010 << 2;    // 10 << 2 = 40
                let big    = 1_000 + 0x10;   // 1000 + 16 = 1016
                out = float (masked + bits + big);
            }
        }
        graph G { output stream y; node b = Bit; connection { b.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 32);

    std::vector<float> output (32, 0.0f);
    const float* inPtrs[] = { nullptr };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 32);

    constexpr float expected = 255.0f + 40.0f + 1016.0f;

    for (int i = 0; i < 32; ++i)
        EXPECT_NEAR (expected, output[static_cast<size_t> (i)], 1e-5f);

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, RunsBitwiseInt64Ops)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Bit64 {
            output stream float out;
            process {
                let x = int64(-1);
                let y = int64(255);
                let masked = x & y;            // 255
                let hi = (x >> 63) & int64(1); // arithmetic shift: -1 >> 63 = -1, & 1 = 1
                let low = (~int64(0)) & y;     // ~0 = -1, & 255 = 255
                // Regression: `int64(1) << 32` must stay 64-bit; a 32-bit
                // shift wraps to 1 and the mask collapses to 0.
                let mask32 = (int64(1) << 32) - int64(1); // 0xFFFFFFFF
                let maskLsb = mask32 & int64(1);          // 1 (0 if the mask broke)
                let shl32 = (int64(1) << 32) >> 32;       // 1 (0 if the shift wrapped)
                out = float (masked + hi + low + maskLsb + shl32);
            }
        }
        graph G { output stream y; node b = Bit64; connection { b.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    std::vector<float> output (64, 0.0f);
    const float* inPtrs[] = { nullptr };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 64);

    constexpr float expected = 255.0f + 1.0f + 255.0f + 1.0f + 1.0f;

    for (int i = 0; i < 64; ++i)
        EXPECT_NEAR (expected, output[static_cast<size_t> (i)], 1e-5f);

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, BitwisePrecedenceMatchesC)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Pre {
            output stream float out;
            process {
                let a = 1 << 2 + 3; // shift binds looser than additive: 1 << (2 + 3) = 32
                let b = 2 + 3 << 1; // (2 + 3) << 1 = 10
                let c = 1 | 2 & 4;  // 1 | (2 & 4) = 1
                let d = 1 & 2 | 4;  // (1 & 2) | 4 = 4
                let ex = 1 ^ 2 & 3; // 1 ^ (2 & 3) = 3
                let f = 4 | 2 ^ 1;  // 4 | (2 ^ 1) = 7
                out = float (a + b + c + d + ex + f);
            }
        }
        graph G { output stream y; node p = Pre; connection { p.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    std::vector<float> output (64, 0.0f);
    const float* inPtrs[] = { nullptr };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 64);

    constexpr float expected = 32.0f + 10.0f + 1.0f + 4.0f + 3.0f + 7.0f;

    for (int i = 0; i < 64; ++i)
        EXPECT_NEAR (expected, output[static_cast<size_t> (i)], 1e-5f);

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, RunsCompoundBitwiseAssignment)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Acc {
            output stream float out;
            state int acc;
            process {
                acc &= 15;  // 0 -> 0
                acc |= 240; // -> 0xF0
                acc ^= 85;  // ^ 0x55 -> 0xA5 = 165
                out = float (acc);
            }
        }
        graph G { output stream y; node a = Acc; connection { a.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    std::vector<float> output (64, 0.0f);
    const float* inPtrs[] = { nullptr };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 64);

    int acc = 0;

    for (int i = 0; i < 64; ++i)
    {
        acc &= 15;
        acc |= 240;
        acc ^= 85;
        EXPECT_NEAR (static_cast<float> (acc), output[static_cast<size_t> (i)], 1e-5f);
    }

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, RunsLfsrNoiseGenerator)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Lfsr {
            output stream float out;
            state int64 mem;
            process {
                if (mem == 0)
                    mem = int64(1);

                let w = mem;
                let feedback = (w ^ (w >> 5) ^ (w >> 13)) << 31;
                let masked = feedback & ((int64(1) << 32) - int64(1)); // keep low 32 bits
                let next = (w >> 1) | masked;
                out = float ((next & 1) * 2 - 1);
                mem = next;
            }
        }
        graph G { output stream y; node l = Lfsr; connection { l.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    std::vector<float> output (64, 0.0f);
    const float* inPtrs[] = { nullptr };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 64);

    int64_t w = 1;

    for (int i = 0; i < 64; ++i)
    {
        int64_t feedback = static_cast<int64_t> (static_cast<uint64_t> (w ^ (w >> 5) ^ (w >> 13)) << 31);
        feedback &= 0xFFFFFFFFLL;
        w = (w >> 1) | feedback;

        const float expected = (w & 1) != 0 ? 1.0f : -1.0f;
        EXPECT_NEAR (expected, output[static_cast<size_t> (i)], 0.0f);
    }

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, RunsMaskedRingBuffer)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Ring {
            input stream in;
            output stream out;
            state int wp;
            state float buf[8];
            process {
                wp = (wp + 1) & 7;
                buf[wp] = in;
                out = buf[(wp - 3) & 7]; // mask handles negative indices
            }
        }
        graph G { input stream x; output stream y; node r = Ring; connection { x -> r.in; r.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    auto input = makeRamp (64);
    std::vector<float> output (64, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 64);

    std::vector<float> buf (8, 0.0f);
    int wp = 0;

    for (int i = 0; i < 64; ++i)
    {
        wp = (wp + 1) & 7;
        buf[static_cast<size_t> (wp)] = input[static_cast<size_t> (i)];
        const float expected = buf[static_cast<size_t> ((wp - 3) & 7)];
        EXPECT_NEAR (expected, output[static_cast<size_t> (i)], 1e-5f);
    }

    dumpAsmOnFailure (graph);
}

//==============================================================================

TEST (YdspJitGraphTests, DeferredFieldReadsKeepTheirBlockScope)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor P {
            struct Tap { float value; }
            output stream out;
            process {
                { let t = Tap (2.0); out = mem (t.value); }
                let t = Tap (5.0);
                out = out + t.value;
            }
        }
        graph G { output stream y; process = P : y; }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph) << compiler.getDiagnostics().toString();
    ASSERT_TRUE (graph->prepare (48000.0, 2).wasOk());
    float output[2] {};
    float* outputs[] { output };
    runProcess32 (*graph, nullptr, outputs, 2);
    EXPECT_EQ (5.0f, output[0]);
    EXPECT_EQ (7.0f, output[1]);
}

TEST (YdspJitGraphTests, DeferredViewReadsKeepTheCallingStructAndArray)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor P {
            struct Tap { int index; }
            state float a[2] = { 1.0, 2.0 }, b[3] = { 3.0, 4.0, 5.0 };
            output stream out;
            func read (table: float[], t: Tap): float { return mem (table[t.index]); }
            func older (t: Tap): float { return mem (mem (float (t.index))); }
            process { out = read (a, Tap (1)) + read (b, Tap (2)) + older (Tap (3)); }
        }
        graph G { output stream y; process = P : y; }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph) << compiler.getDiagnostics().toString();
    ASSERT_TRUE (graph->prepare (48000.0, 3).wasOk());
    float output[3] {};
    float* outputs[] { output };
    runProcess32 (*graph, nullptr, outputs, 3);
    EXPECT_EQ (0.0f, output[0]);
    EXPECT_EQ (7.0f, output[1]);
    EXPECT_EQ (10.0f, output[2]);
}

TEST (YdspJitGraphTests, VectorHelpersOverloadByWidthAndReturnByValue)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        func pick (x: float): float { return x; }
        func pick (x: float<2>): float { return x[1]; }
        func pick (x: float32<3>): float { return x[2]; }
        processor P {
            output stream out;
            state int calls;
            func flip (v: float<2>): float32<2> {
                calls += 1;
                v[0] += 1.0;
                if (calls == 1) { return float<2>(v[1], v[0]); }
                return -v;
            }
            process {
                let pair = float<2>(2, 5);
                let a = pick (flip (pair));
                let b = flip (flip (pair))[0];
                out = a + b + pick (float<3>(0, 0, 10)) + pick (pair[0]);
            }
        }
        graph G { node p = P; output p.out; }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph) << compiler.getDiagnostics().toString();
    ASSERT_TRUE (graph->prepare (48000.0, 2).wasOk());
    float output[2] {};
    float* outputs[] { output };
    runProcess32 (*graph, nullptr, outputs, 2);
    EXPECT_EQ (17.0f, output[0]);
    EXPECT_EQ (9.0f, output[1]);
}

TEST (YdspJitGraphTests, VectorStatePersistsAcrossBlocksAndResets)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor P {
            output stream out;
            state float32<2> history, step = float<2>(1, 2);
            state float scale = 10.0;
            func advance (step: float<2>): float<2> {
                step[0] += 1.0;
                history += step;
                return history;
            }
            process {
                let next = advance (step);
                history = float<2>(next[1], next[0]);
                history[0] += 1.0;
                out = history[0] * scale + history[1];
            }
        }
        graph G { node p = P; output p.out; }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph) << compiler.getDiagnostics().toString();
    ASSERT_TRUE (graph->prepare (48000.0, 2).wasOk());
    float output[2] {};
    float* outputs[] { output };
    runProcess32 (*graph, nullptr, outputs, 2);
    EXPECT_EQ (32.0f, output[0]);
    EXPECT_EQ (55.0f, output[1]);
    runProcess32 (*graph, nullptr, outputs, 1);
    EXPECT_EQ (87.0f, output[0]);
    graph->reset();
    runProcess32 (*graph, nullptr, outputs, 1);
    EXPECT_EQ (32.0f, output[0]);
}

TEST (YdspJitGraphTests, EvaluatesVectorSplatOnceAndStoresIndependentLanes)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor P {
            output stream out;
            state float count = 0.0;
            func advance (): float { count += 1.0; return count; }
            process {
                float<16> v = float32<16>(advance());
                v[0] += 10.0;
                out = v[0] + v[15];
            }
        }
        graph G { output stream y; process = P : y; }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph) << compiler.getDiagnostics().toString();
    ASSERT_TRUE (graph->prepare (48000.0, 3).wasOk());
    float output[3] {};
    float* outputs[] { output };
    runProcess32 (*graph, nullptr, outputs, 3);
    EXPECT_EQ (12.0f, output[0]);
    EXPECT_EQ (14.0f, output[1]);
    EXPECT_EQ (16.0f, output[2]);
}

TEST (YdspJitGraphTests, DotEvaluatesBothVectorOperandsOnceInOrder)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor P {
            output stream out;
            state float count;
            func advance (offset: float): float<3> {
                count += 1.0;
                return float<3>(count + offset, count, -1.0);
            }
            process { out = dot (advance (0.0), advance (10.0)); }
        }
        graph G { node p = P; output p.out; }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph) << compiler.getDiagnostics().toString();
    ASSERT_TRUE (graph->prepare (48000.0, 2).wasOk());
    float output[2] {};
    float* outputs[] { output };
    runProcess32 (*graph, nullptr, outputs, 2);
    EXPECT_EQ (15.0f, output[0]);
    EXPECT_EQ (55.0f, output[1]);
}

TEST (YdspJitGraphTests, StrictDotAccumulatesFromTheFirstProductInLaneOrder)
{
    YdspCompiler compiler;
    YdspCompileOptions strict;
    strict.fastMath = false;
    auto graph = compilePatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process {
                let weights = float32<4>(2, 1, -2, 3);
                out = dot (float<4>(in, 1, in, 1), weights);
            }
        }
        graph G { input stream x; output stream y; process = x : P : y; }
    )YDSP", compiler, strict);
    ASSERT_NE (nullptr, graph) << compiler.getDiagnostics().toString();
    ASSERT_TRUE (graph->prepare (48000.0, 2).wasOk());
    const float input[] { 1.0f, 8388608.0f };
    const float* inputs[] { input };
    float output[2] {};
    float* outputs[] { output };
    runProcess32 (*graph, inputs, outputs, 2);
    EXPECT_EQ (4.0f, output[0]);
    EXPECT_EQ (3.0f, output[1]); // 2^24 + 1 rounds back to 2^24 before cancellation.
}

TEST (YdspJitGraphTests, RendersFixedVectorArithmeticAndCopies)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process {
                float32<3> v;
                v[0] = in;
                v[1] = 2;
                let original = v;
                v = float<3>(v[1], v[0], v[2]);
                v += float<3>(1);
                let scaled = (v - original) * float<3>(2, 3, 4) / float<3>(2);
                out = scaled[0] + scaled[1] + scaled[2] - (-original)[0];
            }
        }
        graph G { input stream x; output stream y; process = x : P : y; }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph) << compiler.getDiagnostics().toString();
    ASSERT_TRUE (graph->prepare (48000.0, 32).wasOk());
    auto input = makeRamp (32);
    std::vector<float> output (32);
    const float* inputs[] { input.data() };
    float* outputs[] { output.data() };
    runProcess32 (*graph, inputs, outputs, 32);
    for (size_t i = 0; i < input.size(); ++i)
        EXPECT_NEAR (3.5f + 1.5f * input[i], output[i], 1.0e-5f);
}

TEST (YdspJitGraphTests, CopiesScalarStructsIntoLocalsAndOverloadedFunctions)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            struct Pair { float x; float y; }
            struct Offset { float x; float y; }
            Pair history[2];
            func read (p: Pair, scale: int): float {
                p.x = p.x * float (scale);
                return p.x + p.y;
            }
            func read (p: Offset, scale: int): float { return p.x - p.y; }
            process {
                Pair p;
                p.x = in;
                let copy = p;
                p = Pair (p.y + 1.0, p.x);
                history[1].x = p.x;
                history[1].y = p.y;
                let a = read (p, 2);
                let b = read (history[1], 3);
                out = a + b + read (Offset (copy.x, 1.0), 1) + p.x + history[1].x;
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph);
    ASSERT_TRUE (graph->prepare (44100.0, 32).wasOk());
    auto input = makeRamp (32);
    std::vector<float> output (32);
    const float* inputs[] { input.data() };
    float* outputs[] { output.data() };
    runProcess32 (*graph, inputs, outputs, 32);
    for (size_t i = 0; i < input.size(); ++i)
        EXPECT_FLOAT_EQ (6.0f + 3.0f * input[i], output[i]);
}

TEST (YdspJitGraphTests, ReturnsScalarStructsThroughNestedCallsAndEarlyReturns)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            struct Pair { float x; int n; }
            func make (x: float): Pair { return Pair (x, 2); }
            func adjust (p: Pair): Pair {
                if (p.x < 0.0) { return make (-p.x); }
                p.n = p.n + 1;
                return p;
            }
            func read (p: Pair): float { return p.x + float (p.n); }
            process {
                let original = make (in);
                Pair p = adjust (original);
                p = make (p.x + float (p.n));
                out = read (adjust (p)) + float (original.n) + make (in).x;
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph);
    ASSERT_TRUE (graph->prepare (44100.0, 32).wasOk());
    auto input = makeRamp (32, -0.15f);
    std::vector<float> output (32);
    const float* inputs[] { input.data() };
    float* outputs[] { output.data() };
    runProcess32 (*graph, inputs, outputs, 32);
    for (size_t i = 0; i < input.size(); ++i)
        EXPECT_FLOAT_EQ (input[i] < 0.0f ? 7.0f : 8.0f + 2.0f * input[i], output[i]);
}

TEST (YdspJitGraphTests, ScalarReturnsConvertToTheDeclaredType)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor P {
            output stream out;
            func one (): float { return 1; }
            func pick (x: float): float { if (x > 0.5) { return 3; } return 1; }
            process { out = one() / 2 + pick (1.0) / 2; }
        }
        graph G { node p = P; output p.out; }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph) << compiler.getDiagnostics().toString();
    ASSERT_TRUE (graph->prepare (48000.0, 1).wasOk());
    float output[1] {};
    float* outputs[] { output };
    runProcess32 (*graph, nullptr, outputs, 1);
    EXPECT_EQ (2.0f, output[0]);
}

TEST (YdspJitGraphTests, EarlyReturnsRunOnlyTheTakenSideEffects)
{
    for (const auto* returnType : { "", ": float" })
    {
        SCOPED_TRACE (returnType);
        YdspCompiler compiler;
        auto graph = compilePatch (String (R"YDSP(
            processor P {
                output stream out;
                state int n, low, high;
                func countLow (): float { low += 1; out = 5.0; return 1.0; }
                func countHigh (): float { high += 1; out = 7.0; return 2.0; }
                func pick (x: int) RETURN_TYPE { if (x < 3) { return countLow(); } return countHigh(); }
                process {
                    let value = pick (n);
                    n += 1;
                    out = 1000.0 * out + value + 10.0 * float (low) + 100.0 * float (high);
                }
            }
            graph G { node p = P; output p.out; }
        )YDSP").replace ("RETURN_TYPE", returnType), compiler);
        ASSERT_NE (nullptr, graph) << compiler.getDiagnostics().toString();
        ASSERT_TRUE (graph->prepare (48000.0, 4).wasOk());
        float output[4] {};
        float* outputs[] { output };
        runProcess32 (*graph, nullptr, outputs, 4);
        EXPECT_EQ (5011.0f, output[0]);
        EXPECT_EQ (5021.0f, output[1]);
        EXPECT_EQ (5031.0f, output[2]);
        EXPECT_EQ (7132.0f, output[3]);
    }
}

TEST (YdspJitGraphTests, CopiesNestedStructFieldsAndProjectsHelperResults)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            struct Window { Position head; Position tail; float gain; }
            struct Position { float x; int index; }
            func make (x: float): Window { return Window (Position (x, 3), Position (2.0, 1), 4.0); }
            func swap (w: Window): Window {
                w = Window (w.tail, w.head, w.gain);
                w.head.index = wrapIndex (w.head.index - 2, 4);
                return w;
            }
            func read (p: Position): float { return p.x + float (p.index); }
            func first (w: Window): Position { return w.head; }
            process {
                let original = make (in);
                Window w;
                w.tail = first (swap (original));
                let copy = w.tail;
                w.tail.x = original.head.x;
                out = read (copy) + read (w.tail) + w.head.x + make (in).tail.x + swap (original).gain;
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph);
    ASSERT_TRUE (graph->prepare (44100.0, 32).wasOk());
    auto input = makeRamp (32);
    std::vector<float> output (32);
    const float* inputs[] { input.data() };
    float* outputs[] { output.data() };
    runProcess32 (*graph, inputs, outputs, 32);
    for (size_t i = 0; i < input.size(); ++i)
        EXPECT_NEAR (14.0f + input[i], output[i], 0.000002f);
}

TEST (YdspJitGraphTests, RejectsInvalidStructValues)
{
    const auto reject = [] (const String& body, const String& message, const String& helper = {})
    {
        YdspCompiler compiler;
        const auto result = compiler.compile (String (R"YDSP(
            processor P {
                output stream out;
                struct A { float x; }
                struct B { float x; }
                struct Box { A item; }
                struct Buffer { float data[4]; }
                func read (p: A): float { return p.x; }
                func make (): A { return A (1.0); }
            )YDSP") + helper + " process { " + body + R"YDSP( }
            }
            graph G { output stream y; node p = P; connection { p.out -> y; } }
        )YDSP");
        EXPECT_FALSE (result.wasOk());
        EXPECT_TRUE (compiler.getDiagnostics().toString().contains (message)) << compiler.getDiagnostics().toString();
    };
    reject ("B p; out = read (p);", "expected 'A', got 'B'");
    reject ("let p = A (1.0); p.x = 2.0; out = p.x;", "immutable local");
    reject ("Buffer p; out = 0.0;", "scalar fields only");
    reject ("A p = A (1.0, 2.0); out = p.x;", "one argument per field");
    reject ("A p; out = p;", "must be accessed via a member");
    reject ("B p = make (); out = p.x;", "initializer of struct type 'B'");
    reject ("out = make () + 1.0;", "scalar expression");
    reject ("out = make ().y;", "has no field 'y'");
    reject ("out = 0.0;", "return value of struct type 'B'", "func bad (): B { return make (); }");
    reject ("out = 0.0;", "every path", "func bad (x: bool): A { if (x) { return make (); } }");
    reject ("out = 0.0;", "scalar fields only", "func bad (): Buffer { return; }");
    reject ("let box = Box (B (0.0)); out = 0.0;", "expected 'A'");
    reject ("Box box; box.item = B (0.0); out = 0.0;", "struct type 'A'");
    reject ("Box box; out = box.item;", "scalar expression");
    reject ("Box box; out = box.item.bad;", "has no field 'bad'");
    reject ("let box = Box (make ()); box.item.x = 1.0; out = 0.0;", "immutable local");
    reject ("out = 0.0;", "Unknown struct type", "struct Bad { Missing value; }");
    reject ("out = 0.0;", "Recursive struct", "struct C { D d; } struct D { C c; }");
    reject ("out = 0.0;", "scalar fields only", "struct Bad { Buffer buf; }");
    reject ("out = 0.0;", "by-value only", "Box saved;");

    String types;
    String previous = "A";
    for (int i = 0; i < 9; ++i)
    {
        const auto name = "Pair" + String (i);
        types += "struct " + name + " { " + previous + " left; " + previous + " right; } ";
        previous = name;
    }
    reject ("out = 0.0;", "256 scalar fields", types);

    types.clear();
    previous = "A";
    for (int i = 0; i < 16; ++i)
    {
        const auto name = "Level" + String (i);
        types += "struct " + name + " { " + previous + " item; } ";
        previous = name;
    }
    reject ("out = 0.0;", "16 levels", types);
}

TEST (YdspJitGraphTests, RunsStructState)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor S {
            input stream in;
            output stream out;
            struct Voice { float phase; float buf[8]; int idx; }
            Voice mono;
            process {
                mono.idx = (mono.idx + 1) & 7;
                mono.buf[mono.idx] = in;
                out = mono.phase + mono.buf[(mono.idx - 3) & 7];
                mono.phase = mono.phase + 0.25;
            }
        }
        graph G { input stream x; output stream y; node s = S; connection { x -> s.in; s.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    auto input = makeRamp (64);
    std::vector<float> output (64, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 64);

    float phase = 0.0f;
    std::vector<float> refBuf (8, 0.0f);
    int idx = 0;

    for (int i = 0; i < 64; ++i)
    {
        idx = (idx + 1) & 7;
        refBuf[static_cast<size_t> (idx)] = input[static_cast<size_t> (i)];
        const float expected = phase + refBuf[static_cast<size_t> ((idx - 3) & 7)];
        EXPECT_NEAR (expected, output[static_cast<size_t> (i)], 1e-5f);
        phase += 0.25f;
    }

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, RunsStructArray)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor SA {
            output stream float out;
            struct Voice { float freq; float phase; }
            Voice voices[8];
            process {
                voices[3].freq = 440;
                out = voices[3].freq + voices[7].phase;
                voices[7].phase = voices[7].phase + 1;
            }
        }
        graph G { output stream y; node s = SA; connection { s.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    std::vector<float> output (64, 0.0f);
    const float* inPtrs[] = { nullptr };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 64);

    for (int i = 0; i < 64; ++i)
        EXPECT_NEAR (440.0f + static_cast<float> (i), output[static_cast<size_t> (i)], 1e-5f);

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, RunsInitBlock)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor I {
            input stream in;
            output stream out;
            state float gain;
            init { gain = 2.5; }
            process { out = in * gain; }
        }
        graph G { input stream x; output stream y; node i = I; connection { x -> i.in; i.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    auto input = makeRamp (64);
    std::vector<float> output (64, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 64);

    for (int i = 0; i < 64; ++i)
        EXPECT_NEAR (input[static_cast<size_t> (i)] * 2.5f, output[static_cast<size_t> (i)], 1e-5f);

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, RunsInitWithStructFieldsAndReset)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor R {
            output stream float out;
            struct C { float acc; }
            C c;
            init { c.acc = 10; }
            process { out = c.acc; c.acc = c.acc + 1; }
        }
        graph G { output stream y; node r = R; connection { r.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    std::vector<float> output (64, 0.0f);
    const float* inPtrs[] = { nullptr };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 64);

    for (int i = 0; i < 64; ++i)
        EXPECT_NEAR (10.0f + static_cast<float> (i), output[static_cast<size_t> (i)], 1e-5f);

    graph.reset();

    std::vector<float> output2 (64, 0.0f);
    float* outPtrs2[] = { output2.data() };

    runProcess32 (graph, inPtrs, outPtrs2, 64);

    for (int i = 0; i < 64; ++i)
        EXPECT_NEAR (10.0f + static_cast<float> (i), output2[static_cast<size_t> (i)], 1e-5f);

    dumpAsmOnFailure (graph);
}

//==============================================================================
// MIDI-driven events, voice banks and sample-accurate automation

namespace
{

constexpr const char* activeVoiceSource = R"YDSP(
    processor ActiveVoice {
        output stream out;
        input event midi;
        state float active;
        event midi (e: noteOn) {
            active = active + 1.0;
        }
        event midi (e: noteOff) {
            active = active - 1.0;
        }
        process { out = active; }
    }
)YDSP";

constexpr const char* activeVoiceGraph = R"YDSP(
    graph G {
        input event midi;
        output stream y;
        node v = ActiveVoice[4];
        connection { midi -> v.midi; v.out -> y; }
    }
)YDSP";

yup::MidiBuffer makeNoteBuffer (const std::vector<std::tuple<int, int, float>>& events)
{
    yup::MidiBuffer buffer;

    for (const auto& [offset, pitch, velocity] : events)
    {
        const auto velocityByte = static_cast<uint8> (std::clamp (velocity, 0.0f, 1.0f) * 127.0f);

        if (velocity > 0.0f)
            buffer.addEvent (yup::MidiMessage::noteOn (1, pitch, velocityByte), offset);
        else
            buffer.addEvent (yup::MidiMessage::noteOff (1, pitch), offset);
    }

    return buffer;
}

} // namespace

TEST (YdspJitGraphTests, MonosynthReceivesMidiNoteOn)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (std::string (activeVoiceSource) + R"YDSP(
        graph G {
            input event midi;
            output stream y;
            node v = ActiveVoice[1];
            connection { midi -> v.midi; v.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    std::vector<float> output (64, 0.0f);
    float* outPtrs[] = { output.data() };

    const auto midi = makeNoteBuffer ({ { 0, 60, 1.0f } });

    runProcess (graph, nullptr, 0, outPtrs, 1, 64, &midi);

    for (int i = 0; i < 64; ++i)
        EXPECT_FLOAT_EQ (1.0f, output[static_cast<size_t> (i)]);

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, FourNoteOnsLandInFourDistinctVoices)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (std::string (activeVoiceSource) + activeVoiceGraph, compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    std::vector<float> output (64, 0.0f);
    float* outPtrs[] = { output.data() };

    const auto midi = makeNoteBuffer ({ { 0, 60, 1.0f }, { 0, 64, 1.0f }, { 0, 67, 1.0f }, { 0, 71, 1.0f } });

    runProcess (graph, nullptr, 0, outPtrs, 1, 64, &midi);

    for (int i = 0; i < 64; ++i)
        EXPECT_FLOAT_EQ (4.0f, output[static_cast<size_t> (i)]);

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, VoiceIndexFollowsTheSlotThroughRetriggerStealReleaseAndReset)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor Voice {
            input event midi;
            output stream out;
            state float initial, level;
            init { initial = float (voiceIndex); }
            event midi (e: noteOn) { level = e.pitch + initial + float (voiceIndex); }
            event midi (e: noteOff) { level = -float (voiceIndex + 1); }
            process { out = level * float (voiceIndex + 1); }
        }
        graph G {
            input event midi;
            output stream y;
            node v = Voice[4] [[ stealing: newest ]];
            connection { midi -> v.midi; v.out -> y; }
        }
    )YDSP", compiler);
    ASSERT_NE (graph, nullptr);
    ASSERT_TRUE (graph->prepare (44100.0, 64).wasOk());

    float output[64] {};
    float* outputs[] = { output };
    const auto chord = makeNoteBuffer ({ { 0, 60, 1.0f }, { 0, 64, 1.0f }, { 0, 67, 1.0f }, { 0, 71, 1.0f } });
    constexpr float held = 60 + 66 * 2 + 71 * 3 + 77 * 4;
    runProcess (*graph, nullptr, 0, outputs, 1, 64, &chord);
    EXPECT_FLOAT_EQ (held, output[0]);

    runProcess (*graph, nullptr, 0, outputs, 1, 64);
    EXPECT_FLOAT_EQ (held, output[63]);

    // Only slot one has events. A batch of the other slots must gather 0, 2, 3.
    const auto events = makeNoteBuffer ({ { 4, 64, 1.0f }, { 8, 72, 1.0f }, { 12, 72, 0.0f } });
    runProcess (*graph, nullptr, 0, outputs, 1, 64, &events);
    EXPECT_FLOAT_EQ (held, output[4]);
    EXPECT_FLOAT_EQ (held + (72 - 64) * 2, output[8]);
    EXPECT_FLOAT_EQ (held - 66 * 2 - 2 * 2, output[12]);

    for (int block = 0; block < 2; ++block)
    {
        runProcess (*graph, nullptr, 0, outputs, 1, 64);
        EXPECT_FLOAT_EQ (held - 66 * 2 - 2 * 2, output[63]);
    }

    graph->reset();
    const auto pair = makeNoteBuffer ({ { 0, 60, 1.0f }, { 0, 64, 1.0f } });
    runProcess (*graph, nullptr, 0, outputs, 1, 64, &pair);
    EXPECT_FLOAT_EQ (60 + 66 * 2, output[0]);
}

TEST (YdspJitGraphTests, HeldNotesSurviveEventFreeBlocks)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (std::string (activeVoiceSource) + activeVoiceGraph, compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    std::vector<float> output (64, 0.0f);
    float* outPtrs[] = { output.data() };

    const auto midi = makeNoteBuffer ({ { 0, 60, 1.0f }, { 0, 64, 1.0f } });

    runProcess (graph, nullptr, 0, outPtrs, 1, 64, &midi);

    for (int b = 0; b < 4; ++b)
    {
        runProcess (graph, nullptr, 0, outPtrs, 1, 64);

        for (int i = 0; i < 64; ++i)
            EXPECT_FLOAT_EQ (2.0f, output[static_cast<size_t> (i)]) << "block " << b << " sample " << i;
    }

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, FifthNoteOnStealsOldestTriggeredVoice)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (std::string (activeVoiceSource) + activeVoiceGraph, compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    std::vector<float> output (64, 0.0f);
    float* outPtrs[] = { output.data() };

    const auto midi = makeNoteBuffer ({ { 0, 60, 1.0f }, { 0, 64, 1.0f }, { 0, 67, 1.0f }, { 0, 71, 1.0f }, { 0, 74, 1.0f } });

    runProcess (graph, nullptr, 0, outPtrs, 1, 64, &midi);

    for (int i = 0; i < 64; ++i)
        EXPECT_FLOAT_EQ (4.0f, output[static_cast<size_t> (i)]);

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, SecondNoteOnAtSamePitchAndChannelRetriggers)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (std::string (activeVoiceSource) + activeVoiceGraph, compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    std::vector<float> output (64, 0.0f);
    float* outPtrs[] = { output.data() };

    const auto midi = makeNoteBuffer ({ { 0, 60, 1.0f }, { 0, 60, 1.0f }, { 10, 60, 0.0f } });

    runProcess (graph, nullptr, 0, outPtrs, 1, 64, &midi);

    for (int i = 0; i < 10; ++i)
        EXPECT_FLOAT_EQ (1.0f, output[static_cast<size_t> (i)]) << "held at " << i;

    for (int i = 10; i < 64; ++i)
        EXPECT_FLOAT_EQ (0.0f, output[static_cast<size_t> (i)]) << "released at " << i;

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, SamePitchOnTwoMpeMemberChannelsStaysIndependent)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (std::string (activeVoiceSource) + activeVoiceGraph, compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;

    yup::MPEZoneLayout layout;
    layout.setLowerZone (15);
    graph.setMpeZoneLayout (layout);

    graph.prepare (44100.0, 64);

    std::vector<float> output (64, 0.0f);
    float* outPtrs[] = { output.data() };

    yup::MidiBuffer midi;
    midi.addEvent (yup::MidiMessage::noteOn (2, 60, static_cast<uint8> (100)), 0);
    midi.addEvent (yup::MidiMessage::noteOn (3, 60, static_cast<uint8> (100)), 0);
    midi.addEvent (yup::MidiMessage::noteOff (3, 60), 10);

    runProcess (graph, nullptr, 0, outPtrs, 1, 64, &midi);

    for (int i = 0; i < 10; ++i)
        EXPECT_FLOAT_EQ (2.0f, output[static_cast<size_t> (i)]) << "both held at " << i;

    for (int i = 10; i < 64; ++i)
        EXPECT_FLOAT_EQ (1.0f, output[static_cast<size_t> (i)]) << "one held at " << i;

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, NoteOnAndNoteOffInSameBlockFireAtExactSampleOffsets)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (std::string (activeVoiceSource) + activeVoiceGraph, compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 512);

    std::vector<float> output (512, 0.0f);
    float* outPtrs[] = { output.data() };

    const auto midi = makeNoteBuffer ({ { 100, 60, 1.0f }, { 300, 60, 0.0f } });

    runProcess (graph, nullptr, 0, outPtrs, 1, 512, &midi);

    for (int i = 0; i < 100; ++i)
        EXPECT_FLOAT_EQ (0.0f, output[static_cast<size_t> (i)]) << "before note-on at " << i;

    for (int i = 100; i < 300; ++i)
        EXPECT_FLOAT_EQ (1.0f, output[static_cast<size_t> (i)]) << "between note-on and note-off at " << i;

    for (int i = 300; i < 512; ++i)
        EXPECT_FLOAT_EQ (0.0f, output[static_cast<size_t> (i)]) << "after note-off at " << i;

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, AutomationEventChangesParamAtExactSampleOffset)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor GainVoice {
            output stream out;
            input event midi;
            input parameter float gain = 0.5;
            state float env;
            event midi (e: noteOn) {
                env = e.velocity;
            }
            process { out = env * gain; }
        }
        graph G {
            input event midi;
            output stream y;
            node v = GainVoice;
            connection { midi -> v.midi; v.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 512);

    std::vector<float> output (512, 0.0f);
    float* outPtrs[] = { output.data() };

    const auto midi = makeNoteBuffer ({ { 0, 60, 1.0f } });

    const auto gainSlot = graph.getParameterSlot ("v.gain");
    ASSERT_GE (gainSlot, 0);

    YdspAutomationEvent automation { gainSlot, 100, 1.0f };

    runProcess (graph, nullptr, 0, outPtrs, 1, 512, &midi, &automation, 1);

    for (int i = 0; i < 100; ++i)
        EXPECT_FLOAT_EQ (0.5f, output[static_cast<size_t> (i)]) << "before automation at " << i;

    for (int i = 100; i < 512; ++i)
        EXPECT_FLOAT_EQ (1.0f, output[static_cast<size_t> (i)]) << "after automation at " << i;

    graph.setParameterBySlot (gainSlot, 0.25f);
    for (int block = 0; block < 2; ++block)
    {
        runProcess32 (graph, nullptr, outPtrs, 512);
        for (const auto sample : output)
            EXPECT_FLOAT_EQ (0.25f, sample);
    }

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, PolyphonicAutomationAppliesTheSameTimelineToEveryVoice)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor GainVoice {
            output stream out;
            input event midi;
            input parameter float gain = 0.5;
            state float env;
            event midi (e: noteOn) { env = e.velocity; }
            process { out = env * gain; }
        }
        graph G {
            input event midi;
            output stream y;
            node v = GainVoice[4];
            connection { midi -> v.midi; v.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 512);

    std::vector<float> output (512, 0.0f);
    float* outPtrs[] = { output.data() };

    const auto midi = makeNoteBuffer ({ { 0, 60, 1.0f }, { 0, 64, 1.0f } });

    const auto gainSlot = graph.getParameterSlot ("v.gain");
    ASSERT_GE (gainSlot, 0);

    const YdspAutomationEvent automation { gainSlot, 100, 1.0f };

    runProcess (graph, nullptr, 0, outPtrs, 1, 512, &midi, &automation, 1);

    for (int i = 0; i < 100; ++i)
        EXPECT_FLOAT_EQ (1.0f, output[static_cast<size_t> (i)]) << "before automation at " << i;

    for (int i = 100; i < 512; ++i)
        EXPECT_FLOAT_EQ (2.0f, output[static_cast<size_t> (i)]) << "after automation at " << i;

    EXPECT_FLOAT_EQ (1.0f, graph.getParameter ("v.gain"));

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, SparseVoicesKeepMixedStateAcrossHandlersAndRepeatedAutomation)
{
    for (const bool fastMath : { false, true })
    {
        YdspCompiler compiler;
        YdspCompileOptions options;
        options.fastMath = fastMath;
        auto graph = compilePatch (R"YDSP(
            processor Voice {
                input event midi;
                input parameter float gain = 0.5;
                output stream out;
                state float level;
                state int active [[ role: voiceActivity ]], age;
                event midi (e: noteOn) { active = 1; level = float (voiceIndex + 1); }
                event midi (e: noteOff) { active = 0; level = 0.0; }
                process {
                    out = level * gain * float (age + 1);
                    age = age + 1;
                    level = level + float (active);
                }
            }
            graph G {
                input event midi;
                output stream y;
                node v = Voice[16];
                connection { midi -> v.midi; v.out -> y; }
            }
        )YDSP", compiler, options);
        ASSERT_NE (graph, nullptr);
        ASSERT_TRUE (graph->prepare (44100.0, 8).wasOk());
        float output[8] {};
        float* outputs[] = { output };
        const auto slot = graph->getParameterSlot ("v.gain");
        ASSERT_GE (slot, 0);
        const auto notes = makeNoteBuffer ({ { 0, 60, 1.0f }, { 0, 62, 1.0f }, { 0, 64, 1.0f }, { 0, 65, 1.0f } });
        runProcess (*graph, nullptr, 0, outputs, 1, 8, &notes);

        const auto release = makeNoteBuffer ({ { 3, 62, 0.0f } });
        const YdspAutomationEvent steps[] { { slot, 7, 0.25f }, { slot, 3, 0.0f }, { slot, 3, 1.0f } };
        runProcess (*graph, nullptr, 0, outputs, 1, 8, &release, steps, 3);
        for (int i = 0; i < 8; ++i)
        {
            const auto levels = i < 3 ? 10 + 4 * (8 + i) : 8 + 3 * (8 + i);
            EXPECT_FLOAT_EQ (levels * (9 + i) * (i < 3 ? 0.5f : i < 7 ? 1.0f : 0.25f), output[i]);
        }

        runProcess (*graph, nullptr, 0, outputs, 1, 8);
        EXPECT_FLOAT_EQ ((8 + 3 * 16) * 17 * 0.25f, output[0]);
        graph->reset();
        graph->setParameterBySlot (slot, 0.5f);
        runProcess (*graph, nullptr, 0, outputs, 1, 8, nullptr, steps, 3);
        EXPECT_FLOAT_EQ (0.0f, output[7]);
        EXPECT_FLOAT_EQ (0.25f, graph->getParameter ("v.gain"));
    }
}

TEST (YdspJitGraphTests, SmoothedAutomationRampsInsteadOfStepping)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Gain {
            input stream in;
            output stream out;
            input parameter float gain = 0.5 [[ name: "Gain", min: 0.0, max: 1.0, smoothing: 0.0005 ]];
            process { out = in * gain; }
        }
        graph G { input stream x; output stream y; node p = Gain; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 512);

    const std::vector<float> input (512, 1.0f);
    const float* inPtrs[] = { input.data() };

    std::vector<float> output (512, 0.0f);
    float* outPtrs[] = { output.data() };

    runProcess (graph, inPtrs, 1, outPtrs, 1, 512);

    for (int i = 0; i < 512; ++i)
        EXPECT_FLOAT_EQ (0.5f, output[static_cast<size_t> (i)]) << "primed block at " << i;

    const auto gainSlot = graph.getParameterSlot ("p.gain");
    ASSERT_GE (gainSlot, 0);

    YdspAutomationEvent automation { gainSlot, 100, 1.0f };

    std::fill (output.begin(), output.end(), 0.0f);
    runProcess (graph, inPtrs, 1, outPtrs, 1, 512, nullptr, &automation, 1);

    for (int i = 0; i < 100; ++i)
        EXPECT_FLOAT_EQ (0.5f, output[static_cast<size_t> (i)]) << "before automation at " << i;

    EXPECT_GT (output[100], 0.5f);
    EXPECT_LT (output[100], 0.6f);

    for (int i = 101; i < 512; ++i)
    {
        const auto previous = output[static_cast<size_t> (i - 1)];
        const auto current = output[static_cast<size_t> (i)];

        EXPECT_GE (current, previous) << "not monotone at " << i;

        if (previous < 1.0f)
            EXPECT_GT (current, previous) << "stalled short of the target at " << i;
    }

    EXPECT_FLOAT_EQ (1.0f, output[500]);

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, ResetRePrimesSmoothedParameter)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Gain {
            input stream in;
            output stream out;
            input parameter float gain = 0.5 [[ smoothing: 0.0005 ]];
            process { out = in * gain; }
        }
        graph G { input stream x; output stream y; node p = Gain; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 512);

    const std::vector<float> input (512, 1.0f);
    const float* inPtrs[] = { input.data() };

    std::vector<float> output (512, 0.0f);
    float* outPtrs[] = { output.data() };

    graph.setParameter ("p.gain", 0.25f);

    graph.reset();

    runProcess (graph, inPtrs, 1, outPtrs, 1, 512);

    EXPECT_FLOAT_EQ (0.25f, output[0]);
    EXPECT_FLOAT_EQ (0.25f, output[511]);

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, SmoothsAProcessorParameterDrivenByAGraphEndpoint)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Gain {
            input stream in;
            output stream out;
            input parameter float gain = 0.5 [[ smoothing: 0.0005 ]];
            process { out = in * gain; }
        }
        graph G {
            input stream x;
            output stream y;
            input parameter float level = 0.5 [[ name: "Level", min: 0.0, max: 1.0 ]];
            node p = Gain;
            connection { x -> p.in; p.out -> y; level -> p.gain; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 512);

    const std::vector<float> input (512, 1.0f);
    const float* inPtrs[] = { input.data() };

    std::vector<float> output (512, 0.0f);
    float* outPtrs[] = { output.data() };

    runProcess (graph, inPtrs, 1, outPtrs, 1, 512);

    for (int i = 0; i < 512; ++i)
        EXPECT_FLOAT_EQ (0.5f, output[static_cast<size_t> (i)]) << "primed block at " << i;

    const auto levelSlot = graph.getParameterSlot ("level");
    ASSERT_GE (levelSlot, 0);

    YdspAutomationEvent automation { levelSlot, 100, 1.0f };

    std::fill (output.begin(), output.end(), 0.0f);
    runProcess (graph, inPtrs, 1, outPtrs, 1, 512, nullptr, &automation, 1);

    for (int i = 0; i < 100; ++i)
        EXPECT_FLOAT_EQ (0.5f, output[static_cast<size_t> (i)]) << "before automation at " << i;

    EXPECT_GT (output[100], 0.5f);
    EXPECT_LT (output[100], 0.6f);
    EXPECT_FLOAT_EQ (1.0f, output[500]);

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, ConstantSmoothedParameterMatchesUnsmoothedOutput)
{
    YdspCompiler smoothedCompiler;

    auto smoothedOwner = compilePatch (R"YDSP(
        processor Gain {
            input stream in;
            output stream out;
            input parameter float gain = 0.375 [[ smoothing: 0.02 ]];
            process { out = in * gain; }
        }
        graph G { input stream x; output stream y; node p = Gain; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                                  smoothedCompiler);
    ASSERT_TRUE (smoothedOwner != nullptr);
    auto& smoothed = *smoothedOwner;

    YdspCompiler steppedCompiler;

    auto steppedOwner = compilePatch (R"YDSP(
        processor Gain {
            input stream in;
            output stream out;
            input parameter float gain = 0.375;
            process { out = in * gain; }
        }
        graph G { input stream x; output stream y; node p = Gain; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                                 steppedCompiler);
    ASSERT_TRUE (steppedOwner != nullptr);
    auto& stepped = *steppedOwner;


    smoothed.prepare (44100.0, 256);
    stepped.prepare (44100.0, 256);

    const auto input = makeRamp (256, -1.0f);
    const float* inPtrs[] = { input.data() };

    std::vector<float> smoothedOut (256, 0.0f);
    std::vector<float> steppedOut (256, 0.0f);
    float* smoothedPtrs[] = { smoothedOut.data() };
    float* steppedPtrs[] = { steppedOut.data() };

    runProcess (smoothed, inPtrs, 1, smoothedPtrs, 1, 256);
    runProcess (stepped, inPtrs, 1, steppedPtrs, 1, 256);

    for (int i = 0; i < 256; ++i)
        EXPECT_EQ (steppedOut[static_cast<size_t> (i)], smoothedOut[static_cast<size_t> (i)]) << "at " << i;

    dumpAsmOnFailure (smoothed);
}

TEST (YdspJitGraphTests, SmoothIntrinsicMatchesSmoothingAnnotation)
{
    YdspCompiler sugarCompiler;

    auto sugarOwner = compilePatch (R"YDSP(
        processor Gain {
            input stream in;
            output stream out;
            input parameter float gain = 0.5 [[ smoothing: 0.001 ]];
            process { out = in * gain; }
        }
        graph G { input stream x; output stream y; node p = Gain; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                               sugarCompiler);
    ASSERT_TRUE (sugarOwner != nullptr);
    auto& sugar = *sugarOwner;

    YdspCompiler intrinsicCompiler;

    auto intrinsicOwner = compilePatch (R"YDSP(
        processor Gain {
            input stream in;
            output stream out;
            input parameter float gain = 0.5;
            process {
                float gainSmoothed = smooth (gain, 0.001);
                out = in * gainSmoothed;
            }
        }
        graph G { input stream x; output stream y; node p = Gain; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                                   intrinsicCompiler);
    ASSERT_TRUE (intrinsicOwner != nullptr);
    auto& intrinsic = *intrinsicOwner;


    sugar.prepare (44100.0, 512);
    intrinsic.prepare (44100.0, 512);

    const std::vector<float> input (512, 1.0f);
    const float* inPtrs[] = { input.data() };

    std::vector<float> sugarOut (512, 0.0f);
    std::vector<float> intrinsicOut (512, 0.0f);
    float* sugarPtrs[] = { sugarOut.data() };
    float* intrinsicPtrs[] = { intrinsicOut.data() };

    const auto sugarSlot = sugar.getParameterSlot ("p.gain");
    const auto intrinsicSlot = intrinsic.getParameterSlot ("p.gain");
    ASSERT_GE (sugarSlot, 0);
    ASSERT_GE (intrinsicSlot, 0);

    const YdspAutomationEvent sugarAutomation { sugarSlot, 64, 1.0f };
    const YdspAutomationEvent intrinsicAutomation { intrinsicSlot, 64, 1.0f };

    runProcess (sugar, inPtrs, 1, sugarPtrs, 1, 512, nullptr, &sugarAutomation, 1);
    runProcess (intrinsic, inPtrs, 1, intrinsicPtrs, 1, 512, nullptr, &intrinsicAutomation, 1);

    for (int i = 0; i < 512; ++i)
        EXPECT_EQ (intrinsicOut[static_cast<size_t> (i)], sugarOut[static_cast<size_t> (i)]) << "at " << i;

    dumpAsmOnFailure (sugar);
}

TEST (YdspJitGraphTests, BlockWithNoSplitPointsTakesSingleKernelCall)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Counter {
            output stream out;
            input event midi;
            state float calls;
            event midi (e: noteOn) { }
            process block {
                calls = calls + 1.0;
                out[0] = calls;
            }
        }
        graph G {
            input event midi;
            output stream y;
            node c = Counter;
            connection { midi -> c.midi; c.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    {
        std::vector<float> output (64, 0.0f);
        float* outPtrs[] = { output.data() };

        runProcess (graph, nullptr, 0, outPtrs, 1, 64);

        EXPECT_FLOAT_EQ (1.0f, output[0]);
        for (int i = 1; i < 64; ++i)
            EXPECT_FLOAT_EQ (0.0f, output[static_cast<size_t> (i)]);
    }

    graph.reset();

    {
        std::vector<float> output (64, 0.0f);
        float* outPtrs[] = { output.data() };

        const auto midi = makeNoteBuffer ({ { 20, 60, 1.0f } });

        runProcess (graph, nullptr, 0, outPtrs, 1, 64, &midi);

        EXPECT_FLOAT_EQ (1.0f, output[0]);
        EXPECT_FLOAT_EQ (2.0f, output[20]);
    }

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, DefaultRequestMatchesExplicitEmptyEvents)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor OnePole {
            input stream in;
            output stream out;
            input parameter float a = 0.5;
            process { out = (1 - a) * in + a * out'; }
        }
        graph G { input stream x; output stream y; node p = OnePole; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    auto input = makeRamp (64);

    std::vector<float> outA (64, 0.0f);
    std::vector<float> outB (64, 0.0f);

    std::vector<yup::YdspInputBuffer> inputBuffers { yup::Span<const float> (input.data(), 64) };
    std::vector<yup::YdspOutputBuffer> outBuffersA { yup::Span<float> (outA.data(), 64) };
    std::vector<yup::YdspOutputBuffer> outBuffersB { yup::Span<float> (outB.data(), 64) };

    for (int b = 0; b < 4; ++b)
    {
        graph.process (yup::YdspProcessRequest { inputBuffers, outBuffersA, 64 });
        graph.reset();

        graph.process (yup::YdspProcessRequest { inputBuffers, outBuffersB, 64, {}, {} });
        graph.reset();

        for (int i = 0; i < 64; ++i)
            EXPECT_FLOAT_EQ (outA[static_cast<size_t> (i)], outB[static_cast<size_t> (i)]);
    }

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, RequestMidiOutputRemainsEmptyWithoutOutputEvents)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor OnePole {
            input stream in;
            output stream out;
            input parameter float a = 0.5;
            process { out = (1 - a) * in + a * out'; }
        }
        graph G { input stream x; output stream y; node p = OnePole; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    auto input = makeRamp (64);

    std::vector<float> outA (64, 0.0f);
    std::vector<float> outB (64, 0.0f);

    std::vector<yup::YdspInputBuffer> inputBuffers { yup::Span<const float> (input.data(), 64) };
    std::vector<yup::YdspOutputBuffer> outBuffersA { yup::Span<float> (outA.data(), 64) };
    std::vector<yup::YdspOutputBuffer> outBuffersB { yup::Span<float> (outB.data(), 64) };

    yup::MidiBuffer midiOut;

    EXPECT_EQ (yup::YdspProcessResult::ok, graph.process (yup::YdspProcessRequest { inputBuffers, outBuffersA, 64 }));
    graph.reset();

    EXPECT_EQ (yup::YdspProcessResult::ok, graph.process (yup::YdspProcessRequest { inputBuffers, outBuffersB, 64, {}, {}, &midiOut }));

    for (int i = 0; i < 64; ++i)
        EXPECT_FLOAT_EQ (outA[static_cast<size_t> (i)], outB[static_cast<size_t> (i)]);

    EXPECT_TRUE (midiOut.isEmpty());

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, IgnoresMismatchedStreamBuffers)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Gain { input stream in; output stream out; process { out = in * 2; } }
        graph G { input stream x; output stream y; node g = Gain; connection { x -> g.in; g.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    std::vector<float> input (64, 0.5f);
    std::vector<float> output (64, 0.0f);

    std::vector<yup::YdspOutputBuffer> outBuf { yup::Span<float> (output.data(), 64) };

    std::vector<double> wrongInput (64, 0.5);
    std::vector<yup::YdspInputBuffer> wrongIn { yup::Span<const double> (wrongInput.data(), 64) };

    EXPECT_EQ (yup::YdspProcessResult::bufferTypeMismatch, graph.process (yup::YdspProcessRequest { wrongIn, outBuf, 64 }));

    for (int i = 0; i < 64; ++i)
        EXPECT_FLOAT_EQ (0.0f, output[static_cast<size_t> (i)]);

    std::vector<float> shortInput (32, 0.5f);
    std::vector<yup::YdspInputBuffer> shortIn { yup::Span<const float> (shortInput.data(), 32) };

    EXPECT_EQ (yup::YdspProcessResult::bufferTooShort, graph.process (yup::YdspProcessRequest { shortIn, outBuf, 64 }));

    for (int i = 0; i < 64; ++i)
        EXPECT_FLOAT_EQ (0.0f, output[static_cast<size_t> (i)]);

    std::vector<yup::YdspInputBuffer> extraIn {
        yup::Span<const float> (input.data(), 64),
        yup::Span<const float> (input.data(), 64)
    };

    EXPECT_EQ (yup::YdspProcessResult::invalidBufferCount, graph.process (yup::YdspProcessRequest { extraIn, outBuf, 64 }));

    std::vector<yup::YdspInputBuffer> okIn { yup::Span<const float> (input.data(), 64) };

    EXPECT_EQ (yup::YdspProcessResult::ok, graph.process (yup::YdspProcessRequest { okIn, outBuf, 64 }));

    for (int i = 0; i < 64; ++i)
        EXPECT_FLOAT_EQ (1.0f, output[static_cast<size_t> (i)]);

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, ExposesParamMetadataForUi)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Voice {
            output stream out;
            input parameter float cutoff = 1500.0 [[ name: "Cutoff", min: 60.0, max: 12000.0 ]];
            input parameter float decay = 0.25;
            process { out = cutoff * decay; }
        }
        graph G {
            output stream y;
            input parameter float master = 0.8 [[ name: "Master Volume", min: 0.0, max: 1.0 ]];
            node v = Voice;
            connection { v.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    ASSERT_EQ (0, graph.getInputStreamCount());
    ASSERT_EQ (1, graph.getOutputStreamCount());
    ASSERT_EQ (3, graph.getParameterCount());

    const auto master = graph.getParameterInfo (0);
    EXPECT_EQ ("master", master.name);
    EXPECT_EQ ("Master Volume", master.displayName);
    EXPECT_EQ (YdspElementType::float32, master.type);
    EXPECT_NEAR (0.8, master.defaultValue, 1e-6);
    EXPECT_NEAR (0.0, master.minValue, 1e-6);
    EXPECT_NEAR (1.0, master.maxValue, 1e-6);

    EXPECT_EQ (1, graph.getParameterSlot ("v.cutoff"));

    const auto cutoff = graph.getParameterInfo (1);
    EXPECT_EQ ("v.cutoff", cutoff.name);
    EXPECT_EQ ("Cutoff", cutoff.displayName);
    EXPECT_NEAR (1500.0, cutoff.defaultValue, 1e-6);
    EXPECT_NEAR (60.0, cutoff.minValue, 1e-6);
    EXPECT_NEAR (12000.0, cutoff.maxValue, 1e-6);

    const auto decay = graph.getParameterInfo (2);
    EXPECT_EQ ("v.decay", decay.name);
    EXPECT_EQ ("decay", decay.displayName);
    EXPECT_NEAR (0.25, decay.defaultValue, 1e-6);
    EXPECT_NEAR (0.0, decay.minValue, 1e-6);
    EXPECT_NEAR (1.0, decay.maxValue, 1e-6);

    EXPECT_TRUE (graph.getParameterInfo (99).name.isEmpty());

    auto aliasedOwner = compilePatch (R"YDSP(
        processor Voice {
            output stream out;
            input parameter float drive = 1.0;
            process { out = drive; }
        }
        graph G {
            output stream y;
            input parameter float master = 0.5;
            node v = Voice;
            connection { v.out -> y; master -> v.drive; }
        }
    )YDSP",
                                 compiler);

    ASSERT_TRUE (aliasedOwner != nullptr);
    auto& aliased = *aliasedOwner;
    ASSERT_EQ (1, aliased.getParameterCount());
    EXPECT_EQ ("master", aliased.getParameterInfo (0).name);
    EXPECT_EQ (aliased.getParameterSlot ("master"), aliased.getParameterSlot ("v.drive"));

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, ParameterInfoIsIndexedBySlotAfterDrivenParameters)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Scale {
            input stream in;
            output stream out;
            input parameter float drive = 1.0;
            input parameter float amount = 2.0;
            process { out = in * drive * amount; }
        }
        graph G {
            input stream x;
            output stream y;
            input parameter float master = 1.0;
            node a = Scale;
            node b = Scale;
            connection { x -> a.in; a.out -> b.in; b.out -> y; master -> a.drive; master -> b.drive; }
        }
    )YDSP",
                                    compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    ASSERT_TRUE (graph.prepare (44100.0, 16).wasOk());

    ASSERT_EQ (3, graph.getParameterCount());

    for (int slot = 0; slot < graph.getParameterCount(); ++slot)
        EXPECT_EQ (slot, graph.getParameterSlot (graph.getParameterInfo (slot).name));

    graph.setParameterBySlot (1, 3.0f);
    graph.setParameterBySlot (2, 5.0f);

    std::vector<float> input (16, 1.0f);
    std::vector<float> output (16, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    runProcess32 (graph, inPtrs, outPtrs, 16);

    for (const auto sample : output)
        EXPECT_FLOAT_EQ (15.0f, sample);

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, ExposesUnitStepAndStyleForUi)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Voice {
            output stream out;
            input parameter float cutoff = 1500.0 [[ name: "Cutoff", min: 60.0, max: 12000.0, unit: "Hz", step: 10.0, style: "knob" ]];
            input parameter float decay = 0.25;
            process { out = cutoff * decay; }
        }
        graph G { output stream y; node v = Voice; connection { v.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;

    const auto cutoff = graph.getParameterInfo (graph.getParameterSlot ("v.cutoff"));
    EXPECT_EQ ("Hz", cutoff.unit);
    EXPECT_NEAR (10.0, cutoff.stepSize, 1e-6);
    EXPECT_EQ ("knob", cutoff.style);

    const auto decay = graph.getParameterInfo (graph.getParameterSlot ("v.decay"));
    EXPECT_TRUE (decay.unit.isEmpty());
    EXPECT_NEAR (0.0, decay.stepSize, 1e-6);
    EXPECT_TRUE (decay.style.isEmpty());

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, ExposesMidAndBipolarForUi)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Voice {
            output stream out;
            input parameter float cutoff = 1500.0 [[ name: "Cutoff", min: 60.0, max: 12000.0, mid: 632.46, bipolar: true ]];
            input parameter float decay = 0.25;
            process { out = cutoff * decay; }
        }
        graph G {
            output stream y;
            input parameter float master = 0.5 [[ mid: 0.25, bipolar: true ]];
            node v = Voice;
            connection { v.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    ASSERT_EQ (3, graph.getParameterCount());

    const auto master = graph.getParameterInfo (0);
    ASSERT_TRUE (master.midValue.has_value());
    EXPECT_NEAR (0.25, *master.midValue, 1e-6);
    EXPECT_TRUE (master.bipolar);

    const auto cutoff = graph.getParameterInfo (graph.getParameterSlot ("v.cutoff"));
    ASSERT_TRUE (cutoff.midValue.has_value());
    EXPECT_NEAR (632.46, *cutoff.midValue, 1e-6);
    EXPECT_TRUE (cutoff.bipolar);

    const auto decay = graph.getParameterInfo (graph.getParameterSlot ("v.decay"));
    EXPECT_FALSE (decay.midValue.has_value());
    EXPECT_FALSE (decay.bipolar);

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, ExposesDiscreteValuesForUi)

{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Voice {
            output stream out;
            input parameter float wave = 0.0 [[ name: "Waveform", min: 0.0, max: 3.0, values: { "Saw", "Square", "Triangle", "Pulse" } ]];
            process { out = wave; }
        }
        graph G {
            output stream y;
            node v = Voice;
            connection { v.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    ASSERT_EQ (1, graph.getParameterCount());

    const auto info = graph.getParameterInfo (0);
    ASSERT_EQ (4, info.discreteValues.size());
    EXPECT_EQ ("Saw", info.discreteValues[0]);
    EXPECT_EQ ("Square", info.discreteValues[1]);
    EXPECT_EQ ("Triangle", info.discreteValues[2]);
    EXPECT_EQ ("Pulse", info.discreteValues[3]);
    EXPECT_TRUE (info.isDiscrete());

    EXPECT_NEAR (0.75, (info.maxValue - info.minValue) / 4.0, 1e-9);
    EXPECT_EQ ("Saw", info.labelForValue (0.0));
    EXPECT_EQ ("Triangle", info.labelForValue (2.1));
    EXPECT_EQ ("Pulse", info.labelForValue (3.0));
    EXPECT_EQ ("Saw", info.labelForValue (-5.0));   // clamps below the range
    EXPECT_EQ ("Pulse", info.labelForValue (99.0)); // clamps above the range

    auto continuousOwner = compilePatch (R"YDSP(
        processor Voice {
            output stream out;
            input parameter float cutoff = 1500.0 [[ name: "Cutoff", min: 60.0, max: 12000.0 ]];
            process { out = cutoff; }
        }
        graph G {
            output stream y;
            node v = Voice;
            connection { v.out -> y; }
        }
    )YDSP",
                                    compiler);

    ASSERT_TRUE (continuousOwner != nullptr);
    auto& continuous = *continuousOwner;

    const auto plain = continuous.getParameterInfo (0);
    EXPECT_TRUE (plain.discreteValues.isEmpty());
    EXPECT_FALSE (plain.isDiscrete());
    EXPECT_TRUE (plain.labelForValue (100.0).isEmpty());

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, RejectsMalformedDiscreteValuesAnnotation)
{
    YdspCompiler compiler;

    auto tooFew = compiler.compile (R"YDSP(
        processor Voice {
            output stream out;
            input parameter float wave = 0.0 [[ values: { "Only" } ]];
            process { out = wave; }
        }
        graph G {
            output stream y;
            node v = Voice;
            connection { v.out -> y; }
        }
    )YDSP");

    EXPECT_TRUE (tooFew.failed());
    EXPECT_TRUE (compiler.getDiagnostics().hasErrors());
    EXPECT_TRUE (compiler.getDiagnostics().toString().contains ("[[ values ]]"));

    auto tooFewOnGraph = compiler.compile (R"YDSP(
        processor Voice {
            output stream out;
            input parameter float wave = 0.0;
            process { out = wave; }
        }
        graph G {
            output stream y;
            input parameter float w = 0.0 [[ values: { "Only" } ]];
            node v = Voice;
            connection { v.out -> y; w -> v.wave; }
        }
    )YDSP");

    EXPECT_TRUE (tooFewOnGraph.failed());
    EXPECT_TRUE (compiler.getDiagnostics().toString().contains ("[[ values ]]"));
}

TEST (YdspJitGraphTests, ExposesDiscreteValuesOnAGraphParameterAliasedOntoNodes)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Band {
            input stream in;
            output stream out;
            input parameter float vowel = 0.0 [[ name: "Vowel", min: 0.0, max: 2.0,
                                             values: { "A", "E", "I" } ]];
            process { out = in * vowel; }
        }
        graph G {
            input stream x;
            output stream y;

            input parameter float vowel = 0.0 [[ name: "Vowel", min: 0.0, max: 2.0,
                                             values: { "A", "E", "I" } ]];

            node a = Band;
            node b = Band;

            connection {
                x -> a.in;
                a.out -> b.in;
                b.out -> y;

                vowel -> a.vowel;
                vowel -> b.vowel;
            }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;

    ASSERT_EQ (1, graph.getParameterCount());

    const auto& info = graph.getParameterInfo (0);

    EXPECT_EQ ("vowel", info.name);
    EXPECT_TRUE (info.isDiscrete());
    ASSERT_EQ (3, info.discreteValues.size());
    EXPECT_EQ ("A", info.discreteValues[0]);
    EXPECT_EQ ("E", info.discreteValues[1]);
    EXPECT_EQ ("I", info.discreteValues[2]);

    EXPECT_EQ ("A", info.labelForValue (0.0));
    EXPECT_EQ ("I", info.labelForValue (2.0));

    graph.setParameter ("vowel", 2.0f);
    EXPECT_FLOAT_EQ (0.0f, graph.getParameter ("a.vowel"));
    graph.prepare (44100.0, 1);
    float input = 0.0f, output = 0.0f;
    const float* inputPointers[] = { &input };
    float* outputPointers[] = { &output };
    runProcess32 (graph, inputPointers, outputPointers, 1);
    EXPECT_FLOAT_EQ (2.0f, graph.getParameter ("a.vowel"));
    EXPECT_FLOAT_EQ (2.0f, graph.getParameter ("b.vowel"));

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, DroppedEventsAreCountedNotAllocated)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (std::string (activeVoiceSource) + activeVoiceGraph, compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;

    graph.prepare (44100.0, 64, 1, 1);

    std::vector<float> output (64, 0.0f);
    float* outPtrs[] = { output.data() };

    const auto midi = makeNoteBuffer ({ { 0, 60, 1.0f }, { 0, 64, 1.0f }, { 0, 67, 1.0f }, { 0, 71, 1.0f }, { 0, 74, 1.0f }, { 0, 76, 1.0f }, { 0, 79, 1.0f }, { 0, 81, 1.0f } });

    const auto droppedBefore = graph.getDroppedEventCount();

    runProcess (graph, nullptr, 0, outPtrs, 1, 64, &midi);

    EXPECT_GT (graph.getDroppedEventCount(), droppedBefore);
}

TEST (YdspJitGraphTests, AutomatingANonFloat32ParameterRejectsTheRequest)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter int mode = 0;
            process { out = in; }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 32);

    const auto slot = graph.getParameterSlot ("p.mode");
    ASSERT_GE (slot, 0);

    std::vector<float> input (32, 0.0f);
    std::vector<float> output (32, 0.0f);
    const float* inPtrs[] = { input.data() };
    float* outPtrs[] = { output.data() };

    const YdspAutomationEvent automation[] = { { slot, 0, 1.0f } };

    const auto droppedBefore = graph.getDroppedEventCount();

    const YdspInputBuffer inputBuffers[] { Span<const float> (inPtrs[0], 32) };
    YdspOutputBuffer outputBuffers[] { Span<float> (outPtrs[0], 32) };
    EXPECT_EQ (YdspProcessResult::invalidAutomation,
               graph.process (yup::YdspProcessRequest { inputBuffers, outputBuffers, 32, {}, yup::Span<const yup::YdspAutomationEvent> (automation, static_cast<size_t> (1)) }));

    EXPECT_EQ (graph.getDroppedEventCount(), droppedBefore);

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, OutputEventQueueAcceptsUpToReservedCapacityThenDrops)
{
    yup::YdspOutputEventQueue queue;
    queue.entries.reserve (4);

    const auto capacity = queue.entries.capacity();

    for (size_t i = 0; i < capacity; ++i)
    {
        queue.staging.pitch = 60.0f + static_cast<float> (i);
        ydspCommitOutputEvent (&queue, 1, static_cast<int32_t> (i) * 8, 0);
    }

    ASSERT_EQ (capacity, queue.entries.size());
    EXPECT_EQ (capacity, queue.entries.capacity());
    EXPECT_EQ (0u, queue.droppedCount.load (std::memory_order_relaxed));

    EXPECT_EQ (0, queue.entries[0].sampleOffset);
    EXPECT_EQ (int64_t (1), queue.entries[0].shapeTag);
    EXPECT_FLOAT_EQ (60.0f, queue.entries[0].fields.pitch);

    const auto lastIndex = capacity - 1;
    EXPECT_EQ (static_cast<int32_t> (lastIndex) * 8, queue.entries[lastIndex].sampleOffset);
    EXPECT_FLOAT_EQ (60.0f + static_cast<float> (lastIndex), queue.entries[lastIndex].fields.pitch);

    queue.staging.pitch = 99.0f;
    ydspCommitOutputEvent (&queue, 1, static_cast<int32_t> (capacity) * 8, 0);

    EXPECT_EQ (capacity, queue.entries.size());
    EXPECT_EQ (capacity, queue.entries.capacity());
    EXPECT_EQ (1u, queue.droppedCount.load (std::memory_order_relaxed));
    EXPECT_FLOAT_EQ (60.0f + static_cast<float> (lastIndex), queue.entries[lastIndex].fields.pitch);
}

//==============================================================================
// MIDI expression, MPE, voice modes and channel-mode messages

namespace
{

constexpr const char* expressiveVoiceSource = R"YDSP(
    processor ExpressiveVoice {
        output stream out;
        input event midi;
        state float active;
        state float bend;
        state float press;
        state float timbre;
        event midi (e: noteOn) { active = 1.0; }
        event midi (e: noteOff) { active = 0.0; }
        event midi (e: pitchBend) { bend = e.bendSemitones; }
        event midi (e: pressure) { press = e.pressure; }
        event midi (e: slide) { timbre = e.slide; }
        process { out = active * (bend + press + timbre); }
    }
)YDSP";

constexpr const char* controlVoiceSource = R"YDSP(
    processor ControlVoice {
        output stream out;
        input event midi;
        state float active;
        state float cc;
        state float ccValue;
        state float program;
        event midi (e: noteOn) { active = 1.0; }
        event midi (e: noteOff) { active = 0.0; }
        event midi (e: controlChange) { cc = float (e.control); ccValue = e.value; }
        event midi (e: programChange) { program = float (e.program); }
        process { out = active * (cc + ccValue + program); }
    }
)YDSP";

constexpr const char* monoVoiceSource = R"YDSP(
    processor MonoVoice {
        output stream out;
        input event midi;
        state float sounding;
        event midi (e: noteOn) {
            sounding = e.pitch;
            if (e.isLegato) { sounding = sounding + 1000.0; }
        }
        event midi (e: noteOff) { sounding = 0.0; }
        process { out = sounding; }
    }
)YDSP";

} // namespace

TEST (YdspJitGraphTests, FutureEventsMergeBeforeVoiceStealingAcrossUnevenBlocks)
{
    YdspCompiler compiler;
    auto graph = compilePatch (std::string (monoVoiceSource) + R"YDSP(
        graph G {
            input event midi;
            output stream y;
            node v = MonoVoice;
            connection { midi -> v.midi; v.out -> y; }
        }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph);
    ASSERT_TRUE (graph->prepare (48000.0, 8).wasOk());

    const auto on = [] (int pitch) { return MidiMessage::noteOn (1, pitch, static_cast<uint8> (100)); };
    YdspNoteEvent release { YdspEventShape::noteOff, 0, 99, 42 };
    ASSERT_NE (0u, graph->scheduleEvent (release, 6));
    ASSERT_NE (0u, graph->scheduleEvent (0, on (62), 7));
    ASSERT_NE (0u, graph->scheduleEvent (0, on (60), 3));

    float audio[8] {};
    YdspOutputBuffer outputs[] { Span<float> (audio, 8) };
    YdspProcessRequest request { {}, outputs, 9 };
    EXPECT_EQ (YdspProcessResult::blockTooLarge, graph->process (request));
    request.numSamples = 0;
    EXPECT_EQ (YdspProcessResult::ok, graph->process (request));
    request.numSamples = 3;
    ASSERT_EQ (YdspProcessResult::ok, graph->process (request));
    EXPECT_EQ (0.0f, audio[2]);

    MidiBuffer midi;
    midi.addEvent (MidiMessage::noteOff (1, 60), 2);
    midi.addEvent (on (65), 5);
    midi.addEvent (on (68), 6);
    const MidiBuffer* inputs[] { &midi };
    const YdspNoteEvent notes[] {
        { YdspEventShape::noteOn, 0, 1, 42, 0, 63.0f, 1.0f },
        { YdspEventShape::noteOn, 0, 6, 43, 0, 69.0f, 1.0f },
        { YdspEventShape::noteOff, 0, 7, 43 }
    };
    request.numSamples = 8;
    request.eventInputs = inputs;
    request.noteEvents = notes;
#if YUP_ENABLE_ALLOCATION_HOOKS
    YdspAllocationCounter allocations;
    allocations.start();
#endif
    const auto id = graph->scheduleEvent (0, on (64), 4);
    const auto other = graph->scheduleEvent (0, on (67), 5);
    const auto cancelled = graph->scheduleEvent (0, on (70), 0);
    const auto removed = graph->cancelScheduledEvent (cancelled);
    const auto result = graph->process (request);
#if YUP_ENABLE_ALLOCATION_HOOKS
    EXPECT_EQ (0u, allocations.stop());
#endif
    ASSERT_TRUE (removed);
    ASSERT_NE (0u, other);
    ASSERT_NE (0u, id);
    ASSERT_EQ (YdspProcessResult::ok, result);
    EXPECT_FALSE (graph->cancelScheduledEvent (id));
    const float expected[] { 60, 63, 63, 0, 64, 65, 69, 0 };
    for (int i = 0; i < 8; ++i)
        EXPECT_FLOAT_EQ (expected[i], audio[i]) << i;
}

TEST (YdspJitGraphTests, ScheduleRejectsInvalidInputsAndDropsNewestWhenFull)
{
    YdspCompiler compiler;
    auto graph = compilePatch (std::string (activeVoiceSource) + activeVoiceGraph, compiler);
    ASSERT_NE (nullptr, graph);
    const auto on = MidiMessage::noteOn (1, 60, static_cast<uint8> (100));
    EXPECT_EQ (0u, graph->scheduleEvent (0, on, 0));
    ASSERT_TRUE (graph->prepare (48000.0, 8).wasOk());
    const auto previous = graph->scheduleEvent (0, on, 0);
    ASSERT_TRUE (graph->prepare (48000.0, 8, 8, 8, 8, 1).wasOk());
    EXPECT_FALSE (graph->cancelScheduledEvent (previous));
    EXPECT_EQ (0u, graph->scheduleEvent (1, on, 0));
    EXPECT_EQ (0u, graph->scheduleEvent (0, on, -1));
    EXPECT_EQ (0u, graph->scheduleEvent (0, MidiMessage::midiClock(), 0));
    EXPECT_EQ (0u, graph->scheduleEvent (YdspNoteEvent {}, 0));
    EXPECT_EQ (0u, graph->getDroppedEventCount());

    const auto first = graph->scheduleEvent (0, on, std::numeric_limits<int64>::max());
    ASSERT_NE (0u, first);
    EXPECT_TRUE (graph->prepare (48000.0, 8, 8, 8, 8, 0).failed());
    EXPECT_EQ (0u, graph->scheduleEvent (0, on, 0));
    EXPECT_EQ (1u, graph->getDroppedEventCount());
    EXPECT_TRUE (graph->cancelScheduledEvent (first));
    EXPECT_FALSE (graph->cancelScheduledEvent (first));
    const auto second = graph->scheduleEvent (0, on, 2);
    ASSERT_NE (0u, second);
    graph->reset();
    EXPECT_EQ (0u, graph->getDroppedEventCount());
    const auto third = graph->scheduleEvent (0, on, 1);
    ASSERT_NE (0u, third);
    EXPECT_FALSE (graph->cancelScheduledEvent (second));
    graph->clearScheduledEvents();
    EXPECT_FALSE (graph->cancelScheduledEvent (third));
}

#if YUP_ENABLE_ALLOCATION_HOOKS
TEST (YdspJitGraphTests, ScheduledAndLiveMidiSharePreparedNoteStorageAcrossChannels)
{
    YdspCompiler compiler;
    auto graph = compilePatch (std::string (activeVoiceSource) + activeVoiceGraph, compiler);
    ASSERT_NE (nullptr, graph);
    ASSERT_TRUE (graph->prepare (48000.0, 1, 256).wasOk());
    MidiBuffer midi;
    for (int pitch = 0; pitch < 128; ++pitch)
    {
        midi.addEvent (MidiMessage::noteOn (1, pitch, static_cast<uint8> (100)), 0);
        ASSERT_NE (0u, graph->scheduleEvent (0, MidiMessage::noteOn (2, pitch, static_cast<uint8> (100)), 0));
    }

    float audio = 0.0f;
    YdspOutputBuffer outputs[] { Span<float> (&audio, 1) };
    const MidiBuffer* inputs[] { &midi };
    const YdspProcessRequest request { {}, outputs, 1, inputs };
    YdspAllocationCounter allocations;
    allocations.start();
    const auto result = graph->process (request);
    EXPECT_EQ (0u, allocations.stop());
    EXPECT_EQ (YdspProcessResult::ok, result);
    EXPECT_EQ (0u, graph->getDroppedEventCount());
}
#endif

TEST (YdspJitGraphTests, ControlChangeReachesEveryVoiceAtItsSampleOffset)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (std::string (controlVoiceSource) + R"YDSP(
        graph G {
            input event midi;
            output stream y;
            node v = ControlVoice;
            connection { midi -> v.midi; v.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 256);

    std::vector<float> output (256, 0.0f);
    float* outPtrs[] = { output.data() };

    yup::MidiBuffer midi;
    midi.addEvent (yup::MidiMessage::noteOn (1, 60, static_cast<uint8> (100)), 0);
    midi.addEvent (yup::MidiMessage::controllerEvent (1, 1, 127), 100);

    runProcess (graph, nullptr, 0, outPtrs, 1, 256, &midi);

    for (int i = 0; i < 100; ++i)
        EXPECT_FLOAT_EQ (0.0f, output[static_cast<size_t> (i)]) << "before CC at " << i;

    for (int i = 100; i < 256; ++i)
        EXPECT_FLOAT_EQ (2.0f, output[static_cast<size_t> (i)]) << "after CC at " << i;

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, ProgramChangeReachesTheHandler)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (std::string (controlVoiceSource) + R"YDSP(
        graph G {
            input event midi;
            output stream y;
            node v = ControlVoice;
            connection { midi -> v.midi; v.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    std::vector<float> output (64, 0.0f);
    float* outPtrs[] = { output.data() };

    yup::MidiBuffer midi;
    midi.addEvent (yup::MidiMessage::programChange (1, 7), 0);
    midi.addEvent (yup::MidiMessage::noteOn (1, 60, static_cast<uint8> (100)), 0);

    runProcess (graph, nullptr, 0, outPtrs, 1, 64, &midi);

    for (int i = 0; i < 64; ++i)
        EXPECT_FLOAT_EQ (7.0f, output[static_cast<size_t> (i)]) << "at " << i;

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, ChannelPitchBendAndPressureBroadcastInLegacyMode)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (std::string (expressiveVoiceSource) + R"YDSP(
        graph G {
            input event midi;
            output stream y;
            node v = ExpressiveVoice[2];
            connection { midi -> v.midi; v.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.setLegacyMidiMode (12); // a full-octave bend range makes the maths exact
    graph.prepare (44100.0, 256);

    std::vector<float> output (256, 0.0f);
    float* outPtrs[] = { output.data() };

    yup::MidiBuffer midi;
    midi.addEvent (yup::MidiMessage::noteOn (1, 60, static_cast<uint8> (100)), 0);
    midi.addEvent (yup::MidiMessage::noteOn (1, 64, static_cast<uint8> (100)), 0);
    midi.addEvent (yup::MidiMessage::pitchWheel (1, 16383), 100);
    midi.addEvent (yup::MidiMessage::channelPressureChange (1, 127), 150);

    runProcess (graph, nullptr, 0, outPtrs, 1, 256, &midi);

    for (int i = 0; i < 100; ++i)
        EXPECT_FLOAT_EQ (0.0f, output[static_cast<size_t> (i)]) << "before bend at " << i;

    for (int i = 100; i < 150; ++i)
        EXPECT_NEAR (24.0f, output[static_cast<size_t> (i)], 1e-3f) << "bend at " << i;

    for (int i = 150; i < 256; ++i)
        EXPECT_NEAR (26.0f, output[static_cast<size_t> (i)], 1e-3f) << "pressure at " << i;

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, PolyAftertouchFoldsIntoTheAffectedNotesPressure)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (std::string (expressiveVoiceSource) + R"YDSP(
        graph G {
            input event midi;
            output stream y;
            node v = ExpressiveVoice[2];
            connection { midi -> v.midi; v.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 256);

    std::vector<float> output (256, 0.0f);
    float* outPtrs[] = { output.data() };

    yup::MidiBuffer midi;
    midi.addEvent (yup::MidiMessage::noteOn (1, 60, static_cast<uint8> (100)), 0);
    midi.addEvent (yup::MidiMessage::noteOn (1, 64, static_cast<uint8> (100)), 0);
    midi.addEvent (yup::MidiMessage::aftertouchChange (1, 60, 127), 100);

    runProcess (graph, nullptr, 0, outPtrs, 1, 256, &midi);

    for (int i = 0; i < 100; ++i)
        EXPECT_FLOAT_EQ (0.0f, output[static_cast<size_t> (i)]) << "before aftertouch at " << i;

    for (int i = 100; i < 256; ++i)
        EXPECT_NEAR (1.0f, output[static_cast<size_t> (i)], 1e-3f) << "after aftertouch at " << i;

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, PreparingAgainDiscardsMidiAndIdentifiedNoteOwnership)
{
    YdspCompiler compiler;
    auto graph = compilePatch (std::string (expressiveVoiceSource) + R"YDSP(
        graph G {
            input event midi;
            output stream y;
            node v = ExpressiveVoice[2] [[ stealing: none ]];
            connection { midi -> v.midi; v.out -> y; }
        }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph);
    ASSERT_TRUE (graph->prepare (44100.0, 4, 1).wasOk());

    auto midi = makeNoteBuffer ({ { 0, 60, 1.0f } });
    const MidiBuffer* inputs[] { &midi };
    const YdspNoteEvent held[] { { YdspEventShape::noteOn, 0, 1, 42, 0, 64.0f, 1.0f } };
    std::array<float, 4> samples {};
    YdspOutputBuffer outputs[] { Span<float> (samples) };
    YdspProcessRequest request { {}, outputs, 4, inputs };
    request.noteEvents = held;
    ASSERT_EQ (YdspProcessResult::ok, graph->process (request));

    ASSERT_TRUE (graph->prepare (48000.0, 8).wasOk());
    midi.clear();
    midi.addEvent (MidiMessage::aftertouchChange (1, 60, 127), 0);
    midi.addEvent (MidiMessage::noteOn (1, 65, static_cast<uint8> (127)), 1);
    midi.addEvent (MidiMessage::aftertouchChange (1, 65, 127), 2);
    const YdspNoteEvent fresh[] {
        { YdspEventShape::noteOn, 0, 1, 43, 0, 67.0f, 1.0f },
        { YdspEventShape::pressure, 0, 3, 43, 0, 0, 0, 0, 0.5f }
    };
    request.noteEvents = fresh;
    ASSERT_EQ (YdspProcessResult::ok, graph->process (request));
    EXPECT_EQ ((std::array<float, 4> { 0.0f, 0.0f, 1.0f, 1.5f }), samples);
    EXPECT_EQ (0u, graph->getDroppedEventCount());
}

TEST (YdspJitGraphTests, PerNoteMpeExpressionReachesOnlyTheOwningVoice)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (std::string (expressiveVoiceSource) + R"YDSP(
        graph G {
            input event midi;
            output stream y;
            node v = ExpressiveVoice[4];
            connection { midi -> v.midi; v.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;

    yup::MPEZoneLayout layout;
    layout.setLowerZone (15, 12, 2); // 12-semitone per-note bend range
    graph.setMpeZoneLayout (layout);

    graph.prepare (44100.0, 256);

    std::vector<float> output (256, 0.0f);
    float* outPtrs[] = { output.data() };

    yup::MidiBuffer midi;
    midi.addEvent (yup::MidiMessage::noteOn (2, 60, static_cast<uint8> (100)), 0);
    midi.addEvent (yup::MidiMessage::noteOn (3, 64, static_cast<uint8> (100)), 0);
    midi.addEvent (yup::MidiMessage::pitchWheel (2, 16383), 100);        // member channel 2 only
    midi.addEvent (yup::MidiMessage::controllerEvent (3, 74, 127), 150); // slide on channel 3 only

    runProcess (graph, nullptr, 0, outPtrs, 1, 256, &midi);

    for (int i = 0; i < 100; ++i)
        EXPECT_FLOAT_EQ (0.0f, output[static_cast<size_t> (i)]) << "before expression at " << i;

    for (int i = 100; i < 150; ++i)
        EXPECT_NEAR (12.0f, output[static_cast<size_t> (i)], 1e-3f) << "per-note bend at " << i;

    for (int i = 150; i < 256; ++i)
        EXPECT_NEAR (13.0f, output[static_cast<size_t> (i)], 1e-3f) << "per-note slide at " << i;

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, ExpressionForAnUnownedNoteIsDiscardedAndCounted)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (std::string (expressiveVoiceSource) + R"YDSP(
        graph G {
            input event midi;
            output stream y;
            node v = ExpressiveVoice[1] [[ stealing: none ]];
            connection { midi -> v.midi; v.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;

    yup::MPEZoneLayout layout;
    layout.setLowerZone (15, 12, 2);
    graph.setMpeZoneLayout (layout);

    graph.prepare (44100.0, 256);

    std::vector<float> output (256, 0.0f);
    float* outPtrs[] = { output.data() };

    yup::MidiBuffer midi;
    midi.addEvent (yup::MidiMessage::noteOn (2, 60, static_cast<uint8> (100)), 0);
    midi.addEvent (yup::MidiMessage::noteOn (3, 64, static_cast<uint8> (100)), 0);
    midi.addEvent (yup::MidiMessage::pitchWheel (3, 16383), 100);

    const auto droppedBefore = graph.getDroppedEventCount();

    runProcess (graph, nullptr, 0, outPtrs, 1, 256, &midi);

    for (int i = 0; i < 256; ++i)
        EXPECT_FLOAT_EQ (0.0f, output[static_cast<size_t> (i)]) << "at " << i;

    EXPECT_GT (graph.getDroppedEventCount(), droppedBefore);

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, StealingPolicySelectsWhichVoiceIsReused)
{
    struct Policy
    {
        const char* annotation;
        float afterFirstNoteOff;
        float afterSecondNoteOff;
    };

    for (const auto& policy : { Policy { "stealing: oldest", 2.0f, 1.0f },
                                Policy { "stealing: newest", 1.0f, 1.0f },
                                Policy { "stealing: none", 1.0f, 0.0f } })
    {
        YdspCompiler compiler;

        auto graphOwner = compilePatch (std::string (activeVoiceSource) + "graph G { input event midi; output stream y; node v = ActiveVoice[2] [[ " + policy.annotation + " ]]; connection { midi -> v.midi; v.out -> y; } }", compiler);

        ASSERT_TRUE (graphOwner != nullptr) << policy.annotation;
        auto& graph = *graphOwner;
        graph.prepare (44100.0, 64);

        std::vector<float> output (64, 0.0f);
        float* outPtrs[] = { output.data() };

        const auto midi = makeNoteBuffer ({ { 0, 60, 1.0f }, { 0, 64, 1.0f }, { 10, 67, 1.0f }, { 20, 60, 0.0f }, { 40, 64, 0.0f } });

        runProcess (graph, nullptr, 0, outPtrs, 1, 64, &midi);

        for (int i = 10; i < 20; ++i)
            EXPECT_FLOAT_EQ (2.0f, output[static_cast<size_t> (i)]) << policy.annotation << " after the third note-on at " << i;

        for (int i = 20; i < 40; ++i)
            EXPECT_FLOAT_EQ (policy.afterFirstNoteOff, output[static_cast<size_t> (i)]) << policy.annotation << " after note-off 60 at " << i;

        for (int i = 40; i < 64; ++i)
            EXPECT_FLOAT_EQ (policy.afterSecondNoteOff, output[static_cast<size_t> (i)]) << policy.annotation << " after note-off 64 at " << i;
    }
}

//==============================================================================

namespace
{

// A graph whose two members (a per-voice pitch source and a gain) must stay
// together under a voice bank: instantiating it with [N] makes the runtime
// replicate the *chain* per voice, not just the source.
constexpr const char* pitchChainGraph = R"YDSP(
    processor PitchVoice {
        output stream out;
        input event midi;
        state float s;
        event midi (e: noteOn) { s = e.pitch; }
        process { out = s; }
    }
    processor Amp {
        input stream in;
        output stream out;
        input parameter float g = 1.0;
        process { out = in * g; }
    }
    graph PitchChain {
        input event midi;
        output stream out;
        node osc = PitchVoice;
        node amp = Amp (g = 2.0);
        connection { midi -> osc.midi; osc.out -> amp.in; amp.out -> out; }
    }
)YDSP";

constexpr const char* delayedPitchChainGraph = R"YDSP(
    processor PitchVoice {
        output stream out;
        input event midi;
        state float s;
        event midi (e: noteOn) { s = e.pitch; }
        process { out = s; }
    }
    processor Amp {
        input stream in;
        output stream out;
        input parameter float g = 1.0;
        process { out = in * g; }
    }
    graph DelayedPitchChain {
        input event midi;
        output stream out;
        node osc = PitchVoice;
        node amp = Amp (g = 2.0);
        connection { midi -> osc.midi; osc.out -> [10] -> amp.in; amp.out -> out; }
    }
)YDSP";

std::vector<float> renderOneBlock (YdspAudioGraph& graph, const yup::MidiBuffer* midi, int blockSize)
{
    std::vector<float> output (static_cast<size_t> (blockSize), 0.0f);
    float* outPtrs[] = { output.data() };

    runProcess (graph, nullptr, 0, outPtrs, 1, blockSize, midi);

    return output;
}

} // namespace

TEST (YdspJitGraphTests, VoiceMetersReduceOnlyOptedInSlotsOncePerRenderedVoice)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor Voice {
            input event midi;
            output stream out;
            output parameter float level [[ aggregate: peak ]];
            output parameter float64 total [[ aggregate: sum ]];
            output parameter float conventional;
            state int active [[ role: voiceActivity ]];
            state float value;
            event midi (e: noteOn) { active = 1; value = e.pitch - 64.0; }
            event midi (e: noteOff) { active = 0; }
            process {
                out = value;
                level = value;
                total = total + float64 (value);
                conventional = value;
            }
        }
        graph G {
            input event midi;
            output stream y;
            output parameter float peakLevel;
            node v = Voice[4];
            connection { midi -> v.midi; v.out -> y; v.level -> peakLevel; }
        }
    )YDSP", compiler);
    ASSERT_NE (graph, nullptr);
    ASSERT_TRUE (graph->prepare (44100.0, 16).wasOk());

    const auto notes = makeNoteBuffer ({ { 0, 60, 1.0f }, { 0, 65, 1.0f }, { 8, 60, 0.0f }, { 12, 65, 0.0f } });
    renderOneBlock (*graph, &notes, 16);
    EXPECT_FLOAT_EQ (4.0f, graph->getOutputValue ("peakLevel"));
    EXPECT_DOUBLE_EQ (-48.0, graph->getDoubleOutputValue ("v.total"));
    EXPECT_FLOAT_EQ (1.0f, graph->getOutputValue ("v.conventional"));

    renderOneBlock (*graph, nullptr, 16);
    EXPECT_FLOAT_EQ (0.0f, graph->getOutputValue ("peakLevel"));
    EXPECT_DOUBLE_EQ (0.0, graph->getDoubleOutputValue ("v.total"));
    EXPECT_FLOAT_EQ (1.0f, graph->getOutputValue ("v.conventional"));
}

TEST (YdspJitGraphTests, VoiceMeterAggregationRejectsInvalidPoliciesAndEndpoints)
{
    for (const auto* declaration : { "output parameter float level [[ aggregate: average ]];",
                                     "input parameter float level [[ aggregate: sum ]];",
                                     "output parameter int level [[ aggregate: peak ]];" })
    {
        YdspCompiler compiler;
        const auto source = String ("processor P { output stream out; ") + declaration
                          + " process { out = 0.0; } } graph G { node p = P; output p.out; }";
        EXPECT_TRUE (compiler.compile (source).failed());
        EXPECT_TRUE (compiler.getDiagnostics().toString().contains ("aggregate"));
    }
}

TEST (YdspJitGraphTests, VoiceIndexIsLocalToTheBankAndSharedByItsMembers)
{
    YdspCompiler compiler;
    auto graph = compilePatch (std::string (activeVoiceSource) + R"YDSP(
        processor Weight {
            input stream in;
            output stream out;
            output parameter float weight [[ aggregate: sum ]];
            process { weight = float (voiceIndex + 1); out = in * weight; }
        }
        graph Chain {
            input event midi;
            output stream y;
            node v = ActiveVoice;
            node w = Weight;
            output w.weight;
            connection { midi -> v.midi; v.out -> w.in; w.out -> y; }
        }
        graph G [[ main ]] {
            input event midi;
            output stream y;
            node bank = Chain[2];
            node post = Weight;
            output bank.weight;
            connection { midi -> bank.midi; bank.y -> post.in; post.out -> y; }
        }
    )YDSP", compiler);
    ASSERT_NE (graph, nullptr);
    ASSERT_TRUE (graph->prepare (44100.0, 64).wasOk());

    const auto midi = makeNoteBuffer ({ { 0, 60, 1.0f }, { 4, 64, 1.0f }, { 8, 60, 0.0f } });
    const auto output = renderOneBlock (*graph, &midi, 64);
    EXPECT_FLOAT_EQ (1.0f, output[0]);
    EXPECT_FLOAT_EQ (3.0f, output[4]);
    EXPECT_FLOAT_EQ (2.0f, output[8]);
    EXPECT_FLOAT_EQ (3.0f, graph->getOutputValue ("weight"));
    EXPECT_FLOAT_EQ (1.0f, graph->getOutputValue ("post.weight"));
}

TEST (YdspJitGraphTests, VoiceBankedSubgraphRunsEachVoiceThroughTheWholeChain)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (std::string (pitchChainGraph) + R"YDSP(
        graph G [[ main ]] {
            input event midi;
            output stream y;
            node v = PitchChain[2];
            connection { midi -> v.midi; v.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    // Two notes held across the whole block: each voice carries its own pitch
    // through the chain, so the output is 2 * (60 + 64) at every sample, and
    // it is bit-identical to the sum of two single-note renders. Each render
    // must start from a clean voice state (notes never get released here), so
    // the graph is reset between blocks.
    const auto bothMidi = makeNoteBuffer ({ { 0, 60, 1.0f }, { 0, 64, 1.0f } });
    const auto both = renderOneBlock (graph, &bothMidi, 64);

    for (int i = 0; i < 64; ++i)
        EXPECT_FLOAT_EQ (248.0f, both[static_cast<size_t> (i)]) << "at " << i;

    graph.reset();

    const auto firstMidi = makeNoteBuffer ({ { 0, 60, 1.0f } });
    const auto firstOnly = renderOneBlock (graph, &firstMidi, 64);

    for (int i = 0; i < 64; ++i)
        EXPECT_FLOAT_EQ (120.0f, firstOnly[static_cast<size_t> (i)]) << "single note 60 at " << i;

    graph.reset();

    const auto secondMidi = makeNoteBuffer ({ { 0, 64, 1.0f } });
    const auto secondOnly = renderOneBlock (graph, &secondMidi, 64);

    for (int i = 0; i < 64; ++i)
        EXPECT_FLOAT_EQ (128.0f, secondOnly[static_cast<size_t> (i)]) << "single note 64 at " << i;

    for (int i = 0; i < 64; ++i)
        EXPECT_FLOAT_EQ (firstOnly[static_cast<size_t> (i)] + secondOnly[static_cast<size_t> (i)], both[static_cast<size_t> (i)]) << "at " << i;
}

TEST (YdspJitGraphTests, VoiceBankedSubgraphKeepsEachVoiceDelayRingIndependent)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (std::string (delayedPitchChainGraph) + R"YDSP(
        graph G [[ main ]] {
            input event midi;
            output stream y;
            node v = DelayedPitchChain[2];
            connection { midi -> v.midi; v.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    // The intra-chain `-> [10] ->` delay is per voice: the first voice starts
    // its pitch at sample 0 (delayed output from sample 10) and the second
    // voice starts its own pitch at sample 10 (delayed output from sample 20).
    // A shared ring would leak the first voice's 60 into the second, so the
    // exact 64, not 60, from sample 20 onward is the proof.
    const auto staggeredMidi = makeNoteBuffer ({ { 0, 60, 1.0f }, { 10, 64, 1.0f } });
    const auto output = renderOneBlock (graph, &staggeredMidi, 64);

    for (int i = 0; i < 10; ++i)
        EXPECT_FLOAT_EQ (0.0f, output[static_cast<size_t> (i)]) << "before the first delayed voice at " << i;

    for (int i = 10; i < 20; ++i)
        EXPECT_FLOAT_EQ (120.0f, output[static_cast<size_t> (i)]) << "first delayed voice only at " << i;

    for (int i = 20; i < 64; ++i)
        EXPECT_FLOAT_EQ (248.0f, output[static_cast<size_t> (i)]) << "both delayed voices at " << i;
}

TEST (YdspJitGraphTests, VoiceBankedSubgraphAtOneVoiceMatchesTheInlineChain)
{
    YdspCompiler compiler;

    auto bankedOwner = compilePatch (R"YDSP(
        processor Amp {
            input stream in;
            output stream out;
            input parameter float g = 1.0;
            process { out = in * g; }
        }
        graph Chain {
            input stream x;
            output stream y;
            node a = Amp (g = 2.0);
            node b = Amp (g = 3.0);
            connection { x -> a.in; a.out -> b.in; b.out -> y; }
        }
        graph G [[ main ]] {
            input stream x;
            output stream y;
            node c = Chain[1];
            connection { x -> c.x; c.y -> y; }
        }
    )YDSP",
                                      compiler);
    ASSERT_TRUE (bankedOwner != nullptr);
    auto& banked = *bankedOwner;

    auto flatOwner = compilePatch (R"YDSP(
        processor Amp {
            input stream in;
            output stream out;
            input parameter float g = 1.0;
            process { out = in * g; }
        }
        graph G {
            input stream x;
            output stream y;
            node a = Amp (g = 2.0);
            node b = Amp (g = 3.0);
            connection { x -> a.in; a.out -> b.in; b.out -> y; }
        }
    )YDSP",
                                    compiler);
    ASSERT_TRUE (flatOwner != nullptr);
    auto& flat = *flatOwner;


    banked.prepare (44100.0, 8);
    flat.prepare (44100.0, 8);

    const float inputSamples[] = { 1.0f, -0.5f, 0.25f, 0.0f, 2.0f, -3.0f, 4.0f, 1.5f };
    const float* inPtrs[] = { inputSamples };

    // The banked-at-one-voice graph is the same pipeline as the inline chain
    // and must produce bit-identical output.
    std::vector<float> bankedWithInput (8), flatWithInput (8);
    float* bankedPtrs[] = { bankedWithInput.data() };
    float* flatPtrs[] = { flatWithInput.data() };

    runProcess (banked, inPtrs, 1, bankedPtrs, 1, 8, nullptr);
    runProcess (flat, inPtrs, 1, flatPtrs, 1, 8, nullptr);

    for (int i = 0; i < 8; ++i)
        EXPECT_FLOAT_EQ (flatWithInput[static_cast<size_t> (i)], bankedWithInput[static_cast<size_t> (i)]) << "at " << i;
}

TEST (YdspJitGraphTests, VoiceBankSumsItsVoicesIntoEachOutputStream)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor StereoVoice {
            output stream outL, outR;
            input event midi;
            state float gate;
            state float note;
            event midi (e: noteOn) { gate = 1.0; note = e.pitch; }
            event midi (e: noteOff) { gate = 0.0; }
            process { outL = gate; outR = note * gate; }
        }
        graph G {
            input event midi;
            output stream l, r;
            node v = StereoVoice[4];
            connection { midi -> v.midi; v.outL -> l; v.outR -> r; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    std::vector<float> left (64, 0.0f);
    std::vector<float> right (64, 0.0f);
    float* outPtrs[] = { left.data(), right.data() };

    // Each note starts at its own sample, on both streams
    const auto noteOns = makeNoteBuffer ({ { 0, 60, 1.0f }, { 16, 64, 1.0f }, { 32, 67, 1.0f } });
    runProcess (graph, nullptr, 0, outPtrs, 2, 64, &noteOns);

    for (int i = 0; i < 64; ++i)
    {
        EXPECT_FLOAT_EQ (i < 16 ? 1.0f : (i < 32 ? 2.0f : 3.0f), left[static_cast<size_t> (i)]) << "at " << i;
        EXPECT_FLOAT_EQ (i < 16 ? 60.0f : (i < 32 ? 124.0f : 191.0f), right[static_cast<size_t> (i)]) << "at " << i;
    }

    // A block without events sums the held voices at once, where the target batches them
    runProcess (graph, nullptr, 0, outPtrs, 2, 64);

    for (int i = 0; i < 64; ++i)
    {
        EXPECT_FLOAT_EQ (3.0f, left[static_cast<size_t> (i)]) << "at " << i;
        EXPECT_FLOAT_EQ (191.0f, right[static_cast<size_t> (i)]) << "at " << i;
    }

    const auto noteOff = makeNoteBuffer ({ { 8, 64, 0.0f } });
    runProcess (graph, nullptr, 0, outPtrs, 2, 64, &noteOff);

    for (int i = 0; i < 64; ++i)
    {
        EXPECT_FLOAT_EQ (i < 8 ? 3.0f : 2.0f, left[static_cast<size_t> (i)]) << "at " << i;
        EXPECT_FLOAT_EQ (i < 8 ? 191.0f : 127.0f, right[static_cast<size_t> (i)]) << "at " << i;
    }

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, VoiceBankedSubgraphSumsItsVoicesIntoEachOutputStream)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor PitchVoice {
            output stream out;
            input event midi;
            state float s;
            event midi (e: noteOn) { s = e.pitch; }
            process { out = s; }
        }
        processor Split {
            input stream in;
            output stream half, twice;
            process { half = in * 0.5; twice = in * 2.0; }
        }
        graph StereoChain {
            input event midi;
            output stream outL, outR;
            node osc = PitchVoice;
            node split = Split;
            connection { midi -> osc.midi; osc.out -> split.in; split.half -> outL; split.twice -> outR; }
        }
        graph G [[ main ]] {
            input event midi;
            output stream l, r;
            node v = StereoChain[2];
            connection { midi -> v.midi; v.outL -> l; v.outR -> r; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    std::vector<float> left (64, 0.0f);
    std::vector<float> right (64, 0.0f);
    float* outPtrs[] = { left.data(), right.data() };

    const auto midi = makeNoteBuffer ({ { 0, 60, 1.0f }, { 0, 64, 1.0f } });
    runProcess (graph, nullptr, 0, outPtrs, 2, 64, &midi);

    for (int i = 0; i < 64; ++i)
    {
        EXPECT_FLOAT_EQ (62.0f, left[static_cast<size_t> (i)]) << "at " << i;
        EXPECT_FLOAT_EQ (248.0f, right[static_cast<size_t> (i)]) << "at " << i;
    }

    dumpAsmOnFailure (graph);
}

//==============================================================================

namespace
{

// Two pitch followers (same processor type, independent state) plus a product
// node. When the graph is banked, each host note must drive BOTH followers on
// the SAME voice: the per-voice contribution is pitch * pitch, so any voice
// mis-pairing between the two subscribers shows up as a different total.
constexpr const char* voicePairFixture = R"YDSP(
    processor PitchVoice {
        output stream out;
        input event midi;
        state float s;
        event midi (e: noteOn) { s = e.pitch; }
        process { out = s; }
    }
    processor Mul {
        input stream a;
        input stream b;
        output stream out;
        process { out = a * b; }
    }
    graph VoicePair {
        input event midi;
        output stream out;
        node p = PitchVoice;
        node l = PitchVoice;
        node m = Mul;
        connection { midi -> p.midi; midi -> l.midi; p.out -> m.a; l.out -> m.b; m.out -> out; }
    }
)YDSP";

} // namespace

TEST (YdspJitGraphTests, VoiceBankedSubgraphDeliversEachNoteToEveryMemberOnTheSameVoice)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (std::string (voicePairFixture) + R"YDSP(
        graph G [[ main ]] {
            input event midi;
            output stream y;
            node v = VoicePair[4] [[ stealing: oldest ]];
            connection { midi -> v.midi; v.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    // Four notes fill the bank, the fifth steals voice 0. With one group-level
    // allocation per note, voice 0 ends on pitch 64 and voices 1-3 keep 61-63,
    // so every sample equals 64^2 + 61^2 + 62^2 + 63^2 = 15630.
    const auto midi = makeNoteBuffer ({ { 0, 60, 1.0f }, { 0, 61, 1.0f }, { 0, 62, 1.0f }, { 0, 63, 1.0f }, { 0, 64, 1.0f } });
    const auto output = renderOneBlock (graph, &midi, 64);

    for (int i = 0; i < 64; ++i)
        EXPECT_FLOAT_EQ (15630.0f, output[static_cast<size_t> (i)]) << "at " << i;

    // Both members of the bank agree on how many voices are held.
    EXPECT_EQ (4, graph.getActiveVoiceCount ("v"));
}

TEST (YdspJitGraphTests, VoiceBankedSubgraphAllSoundOffSilencesEveryMember)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (std::string (voicePairFixture) + R"YDSP(
        graph G [[ main ]] {
            input event midi;
            output stream y;
            node v = VoicePair[2];
            connection { midi -> v.midi; v.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    EXPECT_EQ (0, graph.getActiveVoiceCount ("v"));

    yup::MidiBuffer midi;
    midi.addEvent (yup::MidiMessage::noteOn (1, 60, static_cast<uint8> (127)), 0);
    midi.addEvent (yup::MidiMessage::controllerEvent (1, 120, 0), 10);

    const auto output = renderOneBlock (graph, &midi, 64);

    for (int i = 0; i < 10; ++i)
        EXPECT_FLOAT_EQ (3600.0f, output[static_cast<size_t> (i)]) << "before the all-sound-off at " << i;

    for (int i = 10; i < 64; ++i)
        EXPECT_FLOAT_EQ (0.0f, output[static_cast<size_t> (i)]) << "after the all-sound-off at " << i;

    // The shared slot table was cleared, so no voice reports active.
    EXPECT_EQ (0, graph.getActiveVoiceCount ("v"));

    // The delays between the members are emptied too, whether they are mixed or feed an input alone.
    auto delayedOwner = compilePatch (std::string (voicePairFixture) + R"YDSP(
        graph DelayedPair {
            input event midi;
            output stream out;
            node p = PitchVoice;
            node l = PitchVoice;
            node m = Mul;
            connection {
                midi -> p.midi; midi -> l.midi;
                p.out -> [20] -> m.a; l.out -> [20] -> m.a;
                l.out -> [20] -> m.b;
                m.out -> out;
            }
        }
        graph G [[ main ]] {
            input event midi;
            output stream y;
            node v = DelayedPair[2];
            connection { midi -> v.midi; v.out -> y; }
        }
    )YDSP",
                                      compiler);

    ASSERT_TRUE (delayedOwner != nullptr);
    delayedOwner->prepare (44100.0, 64);

    midi.clear();
    midi.addEvent (yup::MidiMessage::noteOn (1, 60, static_cast<uint8> (127)), 0);
    midi.addEvent (yup::MidiMessage::noteOn (1, 62, static_cast<uint8> (127)), 0);
    midi.addEvent (yup::MidiMessage::controllerEvent (1, 120, 0), 60);

    // Each voice gives twice its pitch times its pitch.
    const auto silenced = renderOneBlock (*delayedOwner, &midi, 64);

    for (int i = 0; i < 64; ++i)
        EXPECT_FLOAT_EQ (i >= 20 && i < 60 ? 14888.0f : 0.0f, silenced[static_cast<size_t> (i)]) << "with delays at " << i;

    // Only the new note is left to hear.
    const auto newNote = makeNoteBuffer ({ { 10, 60, 1.0f } });
    const auto restarted = renderOneBlock (*delayedOwner, &newNote, 64);

    for (int i = 0; i < 64; ++i)
        EXPECT_FLOAT_EQ (i >= 30 ? 7200.0f : 0.0f, restarted[static_cast<size_t> (i)]) << "in the next block at " << i;
}

TEST (YdspJitGraphTests, PerVoiceChainEffectDiffersFromThePostMixEffect)
{
    YdspCompiler compiler;

    // Two simultaneous notes through a chain whose effect is per voice: each
    // note goes through its own SoftClip, so the output is clip(60)+clip(64)
    // and equals the sum of two single-note renders. The same notes through
    // the post-mix layout (one clip after the summed bank) produce
    // clip(60+64), which is numerically different - that difference is the
    // whole point of per-voice effect chains.
    auto perVoiceOwner = compilePatch (std::string (patches::voiceChainPV) + R"YDSP(
        graph G [[ main ]] {
            input event midi;
            output stream y;
            node v = VoiceChain[2];
            connection { midi -> v.midi; v.out -> y; }
        }
    )YDSP",
                                  compiler);
    ASSERT_TRUE (perVoiceOwner != nullptr);
    auto& perVoice = *perVoiceOwner;

    auto postMixOwner = compilePatch (std::string (patches::voiceChainPV) + R"YDSP(
        graph G [[ main ]] {
            input event midi;
            output stream y;
            node voices = PitchVoice[2];
            node clip = SoftClip;
            connection { midi -> voices.midi; voices.out -> clip.in; clip.out -> y; }
        }
    )YDSP",
                                 compiler);
    ASSERT_TRUE (postMixOwner != nullptr);
    auto& postMix = *postMixOwner;


    perVoice.prepare (44100.0, 64);
    postMix.prepare (44100.0, 64);

    const auto chordMidi = makeNoteBuffer ({ { 0, 60, 1.0f }, { 0, 64, 1.0f } });
    const auto chordMidiA = makeNoteBuffer ({ { 0, 60, 1.0f } });
    const auto chordMidiB = makeNoteBuffer ({ { 0, 64, 1.0f } });

    const auto perVoiceOut = renderOneBlock (perVoice, &chordMidi, 64);
    const auto postMixOut = renderOneBlock (postMix, &chordMidi, 64);

    perVoice.reset();
    const auto perVoiceA = renderOneBlock (perVoice, &chordMidiA, 64);
    perVoice.reset();
    const auto perVoiceB = renderOneBlock (perVoice, &chordMidiB, 64);

    // clip(x) = x + 0.01 * x^2: clip(60) + clip(64) = 96 + 104.96 = 200.96.
    for (int i = 0; i < 64; ++i)
    {
        EXPECT_NEAR (200.96f, perVoiceOut[static_cast<size_t> (i)], 1e-3f) << "per-voice chain at " << i;
        EXPECT_FLOAT_EQ (perVoiceA[static_cast<size_t> (i)] + perVoiceB[static_cast<size_t> (i)], perVoiceOut[static_cast<size_t> (i)]) << "independence at " << i;
        EXPECT_NEAR (277.76f, postMixOut[static_cast<size_t> (i)], 1e-3f) << "post-mix effect at " << i;
        EXPECT_GT (postMixOut[static_cast<size_t> (i)], perVoiceOut[static_cast<size_t> (i)]) << "numerically different at " << i;
    }
}

TEST (YdspJitGraphTests, VoiceBankedSubgraphFusesAdjacentEffectMembers)
{
    YdspCompiler compiler;

    // Two adjacent plain members of one banked chain (gain 2 -> gain 3) are
    // eligible for same-group fusion: the analyzer merges them into a single
    // kernel that still runs once per voice. Output must be identical to the
    // unfused chain - per voice the pitch is scaled by 2 then 3.
    auto graphOwner = compilePatch (R"YDSP(
        processor PitchVoice {
            output stream out;
            input event midi;
            state float s;
            event midi (e: noteOn) { s = e.pitch; }
            process { out = s; }
        }
        processor Amp {
            input stream in;
            output stream out;
            input parameter float g = 1.0;
            process { out = in * g; }
        }
        graph AmpChain {
            input event midi;
            output stream out;
            node osc = PitchVoice;
            node a = Amp (g = 2.0);
            node b = Amp (g = 3.0);
            connection { midi -> osc.midi; osc.out -> a.in; a.out -> b.in; b.out -> out; }
        }
        graph G [[ main ]] {
            input event midi;
            output stream y;
            node v = AmpChain[2];
            connection { midi -> v.midi; v.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    const auto bothMidi = makeNoteBuffer ({ { 0, 60, 1.0f }, { 0, 64, 1.0f } });
    const auto both = renderOneBlock (graph, &bothMidi, 64);

    for (int i = 0; i < 64; ++i)
        EXPECT_FLOAT_EQ (744.0f, both[static_cast<size_t> (i)]) << "60*6 + 64*6 at " << i;

    graph.reset();

    const auto firstMidi = makeNoteBuffer ({ { 0, 60, 1.0f } });
    const auto firstOnly = renderOneBlock (graph, &firstMidi, 64);

    for (int i = 0; i < 64; ++i)
        EXPECT_FLOAT_EQ (360.0f, firstOnly[static_cast<size_t> (i)]) << "single note 60 at " << i;

    graph.reset();

    const auto secondMidi = makeNoteBuffer ({ { 0, 64, 1.0f } });
    const auto secondOnly = renderOneBlock (graph, &secondMidi, 64);

    for (int i = 0; i < 64; ++i)
        EXPECT_FLOAT_EQ (384.0f, secondOnly[static_cast<size_t> (i)]) << "single note 64 at " << i;

    for (int i = 0; i < 64; ++i)
        EXPECT_FLOAT_EQ (firstOnly[static_cast<size_t> (i)] + secondOnly[static_cast<size_t> (i)], both[static_cast<size_t> (i)]) << "at " << i;
}

TEST (YdspJitGraphTests, VoiceBankedSubgraphSkipsVoicesWhoseWholeChainIsAsleep)
{
    YdspCompiler compiler;

    // Both members of the chain carry a voiceActivity flag - the oscillator
    // (event-driven, as always) and a pure pass-through effect, which is now
    // allowed to declare the flag too. A voice runs only while any member is
    // awake or held, so after release and tail silence the whole voice is
    // skipped instead of the effect running every block for every voice.
    auto graphOwner = compilePatch (R"YDSP(
        processor FlagVoice {
            output stream out;
            input event midi;
            state float s;
            state int active [[ role: voiceActivity ]];
            event midi (e: noteOn) { s = e.pitch; active = 1; }
            event midi (e: noteOff) { s = 0.0; active = 0; }
            process { out = s; }
        }
        processor PassFlag {
            input stream in;
            output stream out;
            state int active [[ role: voiceActivity ]];
            process {
                out = in;
                active = select (in * in < 0.000001, 0, 1);
            }
        }
        graph FlagChain {
            input event midi;
            output stream out;
            node osc = FlagVoice;
            node pass = PassFlag;
            connection { midi -> osc.midi; osc.out -> pass.in; pass.out -> out; }
        }
        graph G [[ main ]] {
            input event midi;
            output stream y;
            node v = FlagChain[2];
            connection { midi -> v.midi; v.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    EXPECT_EQ (0, graph.getActiveVoiceCount ("v"));

    const auto noteOnMidi = makeNoteBuffer ({ { 0, 60, 1.0f } });
    const auto held = renderOneBlock (graph, &noteOnMidi, 64);

    for (int i = 0; i < 64; ++i)
        EXPECT_FLOAT_EQ (60.0f, held[static_cast<size_t> (i)]) << "held note at " << i;

    EXPECT_EQ (1, graph.getActiveVoiceCount ("v"));

    // A held voice must keep running even though no event arrives this block.
    const auto stillHeld = renderOneBlock (graph, nullptr, 64);

    for (int i = 0; i < 64; ++i)
        EXPECT_FLOAT_EQ (60.0f, stillHeld[static_cast<size_t> (i)]) << "still held at " << i;

    yup::MidiBuffer noteOff;
    noteOff.addEvent (yup::MidiMessage::noteOff (1, 60), 0);

    const auto released = renderOneBlock (graph, &noteOff, 64);

    for (int i = 0; i < 64; ++i)
        EXPECT_FLOAT_EQ (0.0f, released[static_cast<size_t> (i)]) << "after release at " << i;

    EXPECT_EQ (0, graph.getActiveVoiceCount ("v"));

    // The whole chain is now asleep, so the voice is skipped entirely; output
    // stays silent.
    const auto asleep = renderOneBlock (graph, nullptr, 64);

    for (int i = 0; i < 64; ++i)
        EXPECT_FLOAT_EQ (0.0f, asleep[static_cast<size_t> (i)]) << "asleep at " << i;
}

TEST (YdspJitGraphTests, VoiceBankedSubgraphIdleVoicesDoNotLeakScratchAcrossWakeSleepCycles)
{
    // Upstream oscillator goes idle via voiceActivity while downstream effect
    // stays awake (no voiceActivity): idle voices skip the oscillator while
    // the effect still reads upstream scratch, which must stay zeroed rather
    // than leaking an earlier active voice's pitch.
    {
        YdspCompiler compiler;

        auto graphOwner = compilePatch (R"YDSP(
            processor FlagOsc {
                output stream out;
                input event midi;
                state float s;
                state int active [[ role: voiceActivity ]];
                event midi (e: noteOn) { s = e.pitch; active = 1; }
                event midi (e: noteOff) { s = 0.0; active = 0; }
                process { out = s; }
            }
            processor AlwaysOnGain {
                input stream in;
                output stream out;
                process { out = in * 2.0; }
            }
            graph MixedChain {
                input event midi;
                output stream out;
                node osc = FlagOsc;
                node fx = AlwaysOnGain;
                connection { midi -> osc.midi; osc.out -> fx.in; fx.out -> out; }
            }
            graph G [[ main ]] {
                input event midi;
                output stream y;
                node v = MixedChain[4];
                connection { midi -> v.midi; v.out -> y; }
            }
        )YDSP",
                                   compiler);

        ASSERT_TRUE (graphOwner != nullptr);
        auto& graph = *graphOwner;
        graph.prepare (44100.0, 64);

        const auto noteOn = makeNoteBuffer ({ { 0, 60, 1.0f }, { 0, 64, 1.0f } });
        const auto block1 = renderOneBlock (graph, &noteOn, 64);

        for (int i = 0; i < 64; ++i)
            EXPECT_FLOAT_EQ (248.0f, block1[static_cast<size_t> (i)]) << "block1 at " << i;

        yup::MidiBuffer noteOffBoth;
        noteOffBoth.addEvent (yup::MidiMessage::noteOff (1, 60), 0);
        noteOffBoth.addEvent (yup::MidiMessage::noteOff (1, 64), 0);
        const auto block2 = renderOneBlock (graph, &noteOffBoth, 64);

        for (int i = 0; i < 64; ++i)
            EXPECT_FLOAT_EQ (0.0f, block2[static_cast<size_t> (i)]) << "block2 idle at " << i;

        // Re-wake one voice mid-block; the pre-noteOn span and all other idle
        // voices must remain silent.
        const auto wakeMidBlock = makeNoteBuffer ({ { 16, 72, 1.0f } });
        const auto block3 = renderOneBlock (graph, &wakeMidBlock, 64);

        for (int i = 0; i < 16; ++i)
            EXPECT_FLOAT_EQ (0.0f, block3[static_cast<size_t> (i)]) << "block3 pre-note at " << i;

        for (int i = 16; i < 64; ++i)
            EXPECT_FLOAT_EQ (144.0f, block3[static_cast<size_t> (i)]) << "block3 awake at " << i;
    }

    // Partial-overwrite processor (!overwritesOutputs) in a polyphonic chain:
    // unwritten samples on a newly woken voice must be zero, not stale scratch
    // left behind by another voice in the same block.
    {
        YdspCompiler compiler;

        auto graphOwner = compilePatch (R"YDSP(
            processor ConditionalOsc {
                output stream out;
                input event midi;
                state float s;
                state int active [[ role: voiceActivity ]];
                event midi (e: noteOn) { s = e.pitch; active = 1; }
                event midi (e: noteOff) { s = 0.0; active = 0; }
                process block {
                    for i in 0..blockSize {
                        if (active != 0) { out[i] = s; }
                    }
                }
            }
            processor Pass {
                input stream in;
                output stream out;
                state int active [[ role: voiceActivity ]];
                process {
                    out = in;
                    active = select (in * in < 0.000001, 0, 1);
                }
            }
            graph ConditionalChain {
                input event midi;
                output stream out;
                node osc = ConditionalOsc;
                node pass = Pass;
                connection { midi -> osc.midi; osc.out -> pass.in; pass.out -> out; }
            }
            graph G [[ main ]] {
                input event midi;
                output stream y;
                node v = ConditionalChain[2];
                connection { midi -> v.midi; v.out -> y; }
            }
        )YDSP",
                                   compiler);

        ASSERT_TRUE (graphOwner != nullptr);
        auto& graph = *graphOwner;
        graph.prepare (44100.0, 64);

        const auto firstVoice = makeNoteBuffer ({ { 0, 60, 1.0f } });
        const auto block1 = renderOneBlock (graph, &firstVoice, 64);

        for (int i = 0; i < 64; ++i)
            EXPECT_FLOAT_EQ (60.0f, block1[static_cast<size_t> (i)]) << "voice 0 at " << i;

        // Release voice 0 at 0 (writes nothing via conditional branch) and
        // trigger voice 1 at 16: neither voice may see 60.0f anywhere.
        yup::MidiBuffer swapNotes;
        swapNotes.addEvent (yup::MidiMessage::noteOff (1, 60), 0);
        swapNotes.addEvent (yup::MidiMessage::noteOn (1, 64, 1.0f), 16);
        const auto block2 = renderOneBlock (graph, &swapNotes, 64);

        for (int i = 0; i < 16; ++i)
            EXPECT_FLOAT_EQ (0.0f, block2[static_cast<size_t> (i)]) << "pre-wake at " << i;

        for (int i = 16; i < 64; ++i)
            EXPECT_FLOAT_EQ (64.0f, block2[static_cast<size_t> (i)]) << "voice 1 at " << i;
    }
}

TEST (YdspJitGraphTests, MonoNodeFollowsTheHeldNoteStackWithLegato)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (std::string (monoVoiceSource) + R"YDSP(
        graph G {
            input event midi;
            output stream y;
            node bass = MonoVoice [[ mode: mono, priority: last ]];
            connection { midi -> bass.midi; bass.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 512);

    std::vector<float> output (512, 0.0f);
    float* outPtrs[] = { output.data() };

    const auto midi = makeNoteBuffer ({ { 0, 40, 1.0f }, { 100, 47, 1.0f }, { 200, 52, 1.0f }, { 300, 52, 0.0f }, { 400, 47, 0.0f } });

    runProcess (graph, nullptr, 0, outPtrs, 1, 512, &midi);

    for (int i = 0; i < 100; ++i)
        EXPECT_FLOAT_EQ (40.0f, output[static_cast<size_t> (i)]) << "first note at " << i;

    for (int i = 100; i < 200; ++i)
        EXPECT_FLOAT_EQ (1047.0f, output[static_cast<size_t> (i)]) << "legato to 47 at " << i;

    for (int i = 200; i < 300; ++i)
        EXPECT_FLOAT_EQ (1052.0f, output[static_cast<size_t> (i)]) << "legato to 52 at " << i;

    for (int i = 300; i < 400; ++i)
        EXPECT_FLOAT_EQ (1047.0f, output[static_cast<size_t> (i)]) << "fall back to 47 at " << i;

    for (int i = 400; i < 512; ++i)
        EXPECT_FLOAT_EQ (1040.0f, output[static_cast<size_t> (i)]) << "fall back to 40 at " << i;

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, MonoNotePriorityChoosesTheSoundingNote)
{
    for (const auto& [priority, expected] : { std::pair<const char*, float> { "low", 40.0f },
                                              std::pair<const char*, float> { "high", 1052.0f } })
    {
        YdspCompiler compiler;

        auto graphOwner = compilePatch (std::string (monoVoiceSource) + "graph G { input event midi; output stream y; node bass = MonoVoice [[ mode: mono, priority: " + priority + " ]]; connection { midi -> bass.midi; bass.out -> y; } }", compiler);

        ASSERT_TRUE (graphOwner != nullptr) << priority;
        auto& graph = *graphOwner;
        graph.prepare (44100.0, 256);

        std::vector<float> output (256, 0.0f);
        float* outPtrs[] = { output.data() };

        const auto midi = makeNoteBuffer ({ { 0, 40, 1.0f }, { 100, 52, 1.0f } });

        runProcess (graph, nullptr, 0, outPtrs, 1, 256, &midi);

        for (int i = 0; i < 100; ++i)
            EXPECT_FLOAT_EQ (40.0f, output[static_cast<size_t> (i)]) << priority << " at " << i;

        for (int i = 100; i < 256; ++i)
            EXPECT_FLOAT_EQ (expected, output[static_cast<size_t> (i)]) << priority << " at " << i;
    }
}

TEST (YdspJitGraphTests, SustainPedalHoldsAReleasedNoteWithoutYdspSustainState)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (std::string (activeVoiceSource) + activeVoiceGraph, compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 512);

    std::vector<float> output (512, 0.0f);
    float* outPtrs[] = { output.data() };

    yup::MidiBuffer midi;
    midi.addEvent (yup::MidiMessage::controllerEvent (1, 64, 127), 0); // sustain down
    midi.addEvent (yup::MidiMessage::noteOn (1, 60, static_cast<uint8> (100)), 10);
    midi.addEvent (yup::MidiMessage::noteOff (1, 60), 100);            // withheld by the pedal
    midi.addEvent (yup::MidiMessage::controllerEvent (1, 64, 0), 300); // sustain up

    runProcess (graph, nullptr, 0, outPtrs, 1, 512, &midi);

    for (int i = 10; i < 300; ++i)
        EXPECT_FLOAT_EQ (1.0f, output[static_cast<size_t> (i)]) << "sustained at " << i;

    for (int i = 300; i < 512; ++i)
        EXPECT_FLOAT_EQ (0.0f, output[static_cast<size_t> (i)]) << "released at " << i;

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, SostenutoPedalHoldsOnlyTheNotesHeldWhenItWentDown)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (std::string (activeVoiceSource) + activeVoiceGraph, compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 512);

    std::vector<float> output (512, 0.0f);
    float* outPtrs[] = { output.data() };

    yup::MidiBuffer midi;
    midi.addEvent (yup::MidiMessage::noteOn (1, 60, static_cast<uint8> (100)), 0);
    midi.addEvent (yup::MidiMessage::controllerEvent (1, 66, 127), 50); // sostenuto captures note 60
    midi.addEvent (yup::MidiMessage::noteOn (1, 64, static_cast<uint8> (100)), 100);
    midi.addEvent (yup::MidiMessage::noteOff (1, 64), 200);            // not captured: released now
    midi.addEvent (yup::MidiMessage::noteOff (1, 60), 250);            // captured: held
    midi.addEvent (yup::MidiMessage::controllerEvent (1, 66, 0), 400); // sostenuto up

    runProcess (graph, nullptr, 0, outPtrs, 1, 512, &midi);

    for (int i = 100; i < 200; ++i)
        EXPECT_FLOAT_EQ (2.0f, output[static_cast<size_t> (i)]) << "both held at " << i;

    for (int i = 250; i < 400; ++i)
        EXPECT_FLOAT_EQ (1.0f, output[static_cast<size_t> (i)]) << "only the captured note at " << i;

    for (int i = 400; i < 512; ++i)
        EXPECT_FLOAT_EQ (0.0f, output[static_cast<size_t> (i)]) << "released at " << i;

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, AllNotesOffAndResetAllControllersReleaseWithoutZeroingState)
{
    for (const int controller : { 123, 121 })
    {
        YdspCompiler compiler;

        auto graphOwner = compilePatch (std::string (activeVoiceSource) + activeVoiceGraph, compiler);

        ASSERT_TRUE (graphOwner != nullptr);
        auto& graph = *graphOwner;
        graph.prepare (44100.0, 512);

        std::vector<float> output (512, 0.0f);
        float* outPtrs[] = { output.data() };

        yup::MidiBuffer midi;
        midi.addEvent (yup::MidiMessage::noteOn (1, 60, static_cast<uint8> (100)), 0);
        midi.addEvent (yup::MidiMessage::noteOn (1, 64, static_cast<uint8> (100)), 0);
        midi.addEvent (yup::MidiMessage::controllerEvent (1, controller, 0), 100);

        runProcess (graph, nullptr, 0, outPtrs, 1, 512, &midi);

        for (int i = 0; i < 100; ++i)
            EXPECT_FLOAT_EQ (2.0f, output[static_cast<size_t> (i)]) << "CC" << controller << " before at " << i;

        for (int i = 100; i < 512; ++i)
            EXPECT_FLOAT_EQ (0.0f, output[static_cast<size_t> (i)]) << "CC" << controller << " after at " << i;
    }
}

TEST (YdspJitGraphTests, AllSoundOffSilencesAndReRunsInit)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor InitVoice {
            output stream out;
            input event midi;
            state float active;
            state float seed;
            init { seed = 0.25; }
            event midi (e: noteOn) { active = 1.0; }
            event midi (e: noteOff) { active = 2.0; }
            process { out = active + seed; }
        }
        graph G {
            input event midi;
            output stream y;
            node v = InitVoice;
            connection { midi -> v.midi; v.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 512);

    std::vector<float> output (512, 0.0f);
    float* outPtrs[] = { output.data() };

    yup::MidiBuffer midi;
    midi.addEvent (yup::MidiMessage::noteOn (1, 60, static_cast<uint8> (100)), 0);
    midi.addEvent (yup::MidiMessage::controllerEvent (1, 120, 0), 200);

    runProcess (graph, nullptr, 0, outPtrs, 1, 512, &midi);

    for (int i = 0; i < 200; ++i)
        EXPECT_FLOAT_EQ (1.25f, output[static_cast<size_t> (i)]) << "before all-sound-off at " << i;

    for (int i = 200; i < 512; ++i)
        EXPECT_FLOAT_EQ (0.25f, output[static_cast<size_t> (i)]) << "after all-sound-off at " << i;

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, DenseMpeTrafficDoesNotAllocateDuringProcess)
{
#if ! YUP_ENABLE_ALLOCATION_HOOKS
    GTEST_SKIP() << "Enable YUP_TEST_ALLOCATION_HOOKS to measure allocations";
#else
    YdspCompiler compiler;

    auto graphOwner = compilePatch (std::string (expressiveVoiceSource) + R"YDSP(
        graph G {
            input event midi;
            output stream y;
            node v = ExpressiveVoice[8];
            connection { midi -> v.midi; v.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;

    yup::MPEZoneLayout layout;
    layout.setLowerZone (15, 12, 2);
    graph.setMpeZoneLayout (layout);

    graph.prepare (44100.0, 512, 128);

    std::vector<float> output (512, 0.0f);
    yup::MidiBuffer midi;

    for (int channel = 2; channel <= 9; ++channel)
        midi.addEvent (yup::MidiMessage::noteOn (channel, 48 + channel, static_cast<uint8> (100)), 0);

    for (int step = 0; step < 32; ++step)
    {
        const auto offset = 16 + step * 8;

        for (int channel = 2; channel <= 9; ++channel)
        {
            midi.addEvent (yup::MidiMessage::pitchWheel (channel, 8192 + step * 100), offset);
            midi.addEvent (yup::MidiMessage::channelPressureChange (channel, step * 4), offset);
            midi.addEvent (yup::MidiMessage::controllerEvent (channel, 74, step * 4), offset);
        }
    }

    YdspOutputBuffer outputs[] { Span<float> (output.data(), output.size()) };
    const MidiBuffer* events[] { &midi };
    const YdspProcessRequest request { {}, outputs, 512, events };

    graph.prewarmKernels();
    ASSERT_EQ (YdspProcessResult::ok, graph.process (request));

    YdspAllocationCounter allocations;
    bool succeeded = true;
    allocations.start();

    for (int block = 0; block < 8; ++block)
        succeeded &= graph.process (request) == YdspProcessResult::ok;

    const auto count = allocations.stop();

    EXPECT_TRUE (succeeded);
    EXPECT_EQ (0u, count);
    EXPECT_NE (0.0f, output[511]);

    dumpAsmOnFailure (graph);
#endif
}

//==============================================================================
// Acceptance: a 4-voice polyphonic sine synth

TEST (YdspJitGraphTests, PolySineCompilesAndRunsSampleAccurately)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        declare name "PolySine";

        processor Voice {
            output stream out;

            input parameter float decay = 0.25 [[ name: "Decay", min: 0.02, max: 4.0 ]];

            input event midi;

            state float phase;
            state float freq;
            state float env;
            state float envCoeff;

            func noteToFreq (pitch: float) : float {
                return 440.0 * pow (2.0, (pitch - 69.0) / 12.0);
            }

            event midi (e: noteOn) {
                freq     = noteToFreq (e.pitch);
                env      = e.velocity;
                envCoeff = pow (0.001, 1.0 / (decay * sampleRate));
            }

            event midi (e: noteOff) {
                envCoeff = pow (0.001, 1.0 / (0.05 * sampleRate));
            }

            process {
                phase = phase + freq / sampleRate;
                if (phase >= 1.0) { phase = phase - 1.0; }
                env = env * envCoeff;
                out = sin (phase * 6.283185307) * env;
            }
        }

        graph PolySine {
            input event midi;
            output stream out;

            node voices = Voice[4];

            connection {
                midi -> voices.midi;
                voices.out -> out;
            }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr) << compiler.getDiagnostics().toString();
    auto& graph = *graphOwner;
    ASSERT_FALSE (compiler.getDiagnostics().hasErrors());

    EXPECT_TRUE (graph.getExecutionReport().isProvenRealtimeSafe());

    constexpr int blockSize = 512;
    graph.prepare (44100.0, blockSize);

    std::vector<float> output (blockSize, 0.0f);
    float* outPtrs[] = { output.data() };

    yup::MidiBuffer midi;
    midi.addEvent (yup::MidiMessage::noteOn (1, 69, static_cast<uint8> (127)), 0);

    runProcess (graph, nullptr, 0, outPtrs, 1, blockSize, &midi);

    std::vector<float> sustained;

    for (int b = 0; b < 20; ++b)
    {
        sustained.insert (sustained.end(), output.begin(), output.end());

        runProcess (graph, nullptr, 0, outPtrs, 1, blockSize);
    }

    int crossings = 0;

    for (size_t i = 1; i < sustained.size(); ++i)
        if (sustained[i - 1] <= 0.0f && sustained[i] > 0.0f)
            ++crossings;

    const auto seconds = static_cast<double> (sustained.size()) / 44100.0;

    const auto measuredHz = static_cast<double> (crossings) / seconds;

    EXPECT_NEAR (440.0, measuredHz, 15.0) << "measured " << measuredHz << " Hz";

    float earlyEnergy = 0.0f;
    float lateEnergy = 0.0f;

    for (int i = 0; i < 256; ++i)
    {
        earlyEnergy += output[static_cast<size_t> (i)] * output[static_cast<size_t> (i)];
        lateEnergy += output[static_cast<size_t> (i + 256)] * output[static_cast<size_t> (i + 256)];
    }

    EXPECT_LT (lateEnergy, earlyEnergy);

    graph.reset();

    std::vector<float> oneOutput (blockSize, 0.0f);
    float* onePtrs[] = { oneOutput.data() };

    yup::MidiBuffer oneMidi;
    oneMidi.addEvent (yup::MidiMessage::noteOn (1, 60, static_cast<uint8> (127)), 0);

    runProcess (graph, nullptr, 0, onePtrs, 1, blockSize, &oneMidi);

    graph.reset();

    std::vector<float> fourOutput (blockSize, 0.0f);
    float* fourPtrs[] = { fourOutput.data() };

    yup::MidiBuffer fourMidi;
    fourMidi.addEvent (yup::MidiMessage::noteOn (1, 60, static_cast<uint8> (127)), 0);
    fourMidi.addEvent (yup::MidiMessage::noteOn (1, 64, static_cast<uint8> (127)), 0);
    fourMidi.addEvent (yup::MidiMessage::noteOn (1, 67, static_cast<uint8> (127)), 0);
    fourMidi.addEvent (yup::MidiMessage::noteOn (1, 71, static_cast<uint8> (127)), 0);

    runProcess (graph, nullptr, 0, fourPtrs, 1, blockSize, &fourMidi);

    float fourEnergy = 0.0f;
    float oneEnergy = 0.0f;

    for (int i = 0; i < blockSize; ++i)
    {
        oneEnergy += oneOutput[static_cast<size_t> (i)] * oneOutput[static_cast<size_t> (i)];
        fourEnergy += fourOutput[static_cast<size_t> (i)] * fourOutput[static_cast<size_t> (i)];
    }

    EXPECT_GT (fourEnergy, oneEnergy);

    graph.reset();

    std::vector<float> timed (blockSize, 0.0f);
    float* timedPtrs[] = { timed.data() };

    yup::MidiBuffer timedMidi;
    timedMidi.addEvent (yup::MidiMessage::noteOn (1, 81, static_cast<uint8> (127)), 100);
    timedMidi.addEvent (yup::MidiMessage::noteOff (1, 81), 300);

    runProcess (graph, nullptr, 0, timedPtrs, 1, blockSize, &timedMidi);

    for (int i = 0; i < 100; ++i)
        EXPECT_NEAR (0.0f, timed[static_cast<size_t> (i)], 1e-6f) << "pre-attack at " << i;

    float attackPeak = 0.0f;
    for (int i = 100; i < 300; ++i)
        attackPeak = std::max (attackPeak, std::fabs (timed[static_cast<size_t> (i)]));

    EXPECT_GT (attackPeak, 1e-3f);

    float attackEnergy = 0.0f;
    float releaseEnergy = 0.0f;

    for (int i = 0; i < 200; ++i)
        attackEnergy += timed[100 + static_cast<size_t> (i)] * timed[100 + static_cast<size_t> (i)];

    for (int i = 0; i < 200; ++i)
        releaseEnergy += timed[300 + static_cast<size_t> (i)] * timed[300 + static_cast<size_t> (i)];

    EXPECT_LT (releaseEnergy, attackEnergy * 0.75f);

    const auto decaySlot = graph.getParameterSlot ("voices.decay");
    ASSERT_GE (decaySlot, 0);

    graph.reset();

    std::vector<float> fastOut (blockSize, 0.0f);
    float* fastPtrs[] = { fastOut.data() };

    yup::MidiBuffer lateMidi;
    lateMidi.addEvent (yup::MidiMessage::noteOn (1, 69, static_cast<uint8> (127)), 200);

    runProcess (graph, nullptr, 0, fastPtrs, 1, blockSize, &lateMidi);

    graph.reset();

    std::vector<float> slowOut (blockSize, 0.0f);
    float* slowPtrs[] = { slowOut.data() };

    YdspAutomationEvent decayAutomation { decaySlot, 100, 4.0f };

    runProcess (graph, nullptr, 0, slowPtrs, 1, blockSize, &lateMidi, &decayAutomation, 1);

    float fastLate = 0.0f;
    float slowLate = 0.0f;

    for (int i = 400; i < blockSize; ++i)
    {
        fastLate += fastOut[static_cast<size_t> (i)] * fastOut[static_cast<size_t> (i)];
        slowLate += slowOut[static_cast<size_t> (i)] * slowOut[static_cast<size_t> (i)];
    }

    EXPECT_GT (slowLate, fastLate * 1.2f);

    dumpAsmOnFailure (graph);
}

//==============================================================================

namespace
{

constexpr const char* expressiveSynthSource = R"YDSP(
    declare name "ExpressiveSynth";

    processor Lead {
        output stream out;

        input event midi;

        state float phase;
        state float pitch;
        state float bend;
        state float press;
        state float timbre;
        state float modWheel;
        state float env;
        state float envCoeff;
        state float lp;

        func noteToFreq (p: float) : float {
            return 440.0 * pow (2.0, (p - 69.0) / 12.0);
        }

        init {
            envCoeff = 0.9999;
        }

        event midi (e: noteOn) {
            pitch    = e.pitch;
            env      = e.velocity;
            envCoeff = pow (0.001, 1.0 / (0.6 * sampleRate));
        }

        event midi (e: noteOff) {
            envCoeff = pow (0.001, 1.0 / (0.05 * sampleRate));
        }

        event midi (e: pitchBend)     { bend = e.bendSemitones; }
        event midi (e: pressure)      { press = e.pressure; }
        event midi (e: slide)         { timbre = e.slide; }
        event midi (e: controlChange) { if (e.control == 1) { modWheel = e.value; } }

        process {
            phase = phase + noteToFreq (pitch + bend) / sampleRate;
            if (phase >= 1.0) { phase = phase - 1.0; }

            env = env * envCoeff;

            lp = lp + (0.02 + 0.9 * (modWheel + timbre)) * (sin (phase * 6.283185307) - lp);

            out = lp * env * (0.25 + 0.75 * press);
        }
    }

    processor Bass {
        output stream out;

        input event midi;

        state float phase;
        state float pitch;
        state float env;
        state float envCoeff;

        func noteToFreq (p: float) : float {
            return 440.0 * pow (2.0, (p - 69.0) / 12.0);
        }

        init {
            envCoeff = 0.9999;
        }

        event midi (e: noteOn) {
            pitch = e.pitch;

            if (! e.isLegato) { env = e.velocity; }

            envCoeff = pow (0.001, 1.0 / (1.5 * sampleRate));
        }

        event midi (e: noteOff) {
            envCoeff = pow (0.001, 1.0 / (0.05 * sampleRate));
        }

        process {
            phase = phase + noteToFreq (pitch) / sampleRate;
            if (phase >= 1.0) { phase = phase - 1.0; }

            env = env * envCoeff;

            out = sin (phase * 6.283185307) * env * 0.5;
        }
    }

    graph ExpressiveSynth {
        input event midi;

        output stream leadOut;
        output stream bassOut;

        node lead = Lead[8] [[ mode: poly, stealing: oldest ]];
        node bass = Bass    [[ mode: mono, priority: last ]];

        connection {
            midi -> lead.midi;
            midi -> bass.midi;
            lead.out -> leadOut;
            bass.out -> bassOut;
        }
    }
)YDSP";

float blockEnergy (const std::vector<float>& block, int from, int to)
{
    float energy = 0.0f;

    for (int i = from; i < to; ++i)
        energy += block[static_cast<size_t> (i)] * block[static_cast<size_t> (i)];

    return energy;
}

} // namespace

TEST (YdspJitGraphTests, ExpressiveMpeSynthRespondsToEveryEventClass)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (expressiveSynthSource, compiler);

    ASSERT_TRUE (graphOwner != nullptr) << compiler.getDiagnostics().toString();
    auto& graph = *graphOwner;
    ASSERT_FALSE (compiler.getDiagnostics().hasErrors());

    yup::MPEZoneLayout layout;
    layout.setLowerZone (15, 12, 2);
    graph.setMpeZoneLayout (layout);

    constexpr int blockSize = 512;
    graph.prepare (44100.0, blockSize);

    std::vector<float> lead (blockSize, 0.0f);
    std::vector<float> bass (blockSize, 0.0f);
    float* outPtrs[] = { lead.data(), bass.data() };

    const auto runBlock = [&] (const yup::MidiBuffer& midi)
    {
        runProcess (graph, nullptr, 0, outPtrs, 2, blockSize, &midi);
    };

    yup::MidiBuffer noteMidi;
    noteMidi.addEvent (yup::MidiMessage::noteOn (2, 69, static_cast<uint8> (100)), 0);

    runBlock (noteMidi);

    const auto plainEnergy = blockEnergy (lead, 256, blockSize);
    EXPECT_GT (plainEnergy, 1e-6f);

    graph.reset();

    yup::MidiBuffer pressureMidi;
    pressureMidi.addEvent (yup::MidiMessage::noteOn (2, 69, static_cast<uint8> (100)), 0);
    pressureMidi.addEvent (yup::MidiMessage::channelPressureChange (2, 127), 1);

    runBlock (pressureMidi);

    EXPECT_GT (blockEnergy (lead, 256, blockSize), plainEnergy);

    graph.reset();

    yup::MidiBuffer slideMidi;
    slideMidi.addEvent (yup::MidiMessage::noteOn (2, 69, static_cast<uint8> (100)), 0);
    slideMidi.addEvent (yup::MidiMessage::controllerEvent (2, 74, 127), 1);

    runBlock (slideMidi);

    EXPECT_GT (blockEnergy (lead, 256, blockSize), plainEnergy);

    graph.reset();

    yup::MidiBuffer modMidi;
    modMidi.addEvent (yup::MidiMessage::noteOn (2, 69, static_cast<uint8> (100)), 0);
    modMidi.addEvent (yup::MidiMessage::controllerEvent (1, 1, 127), 1);

    runBlock (modMidi);

    EXPECT_GT (blockEnergy (lead, 256, blockSize), plainEnergy);

    const auto countRisingCrossings = [] (const std::vector<float>& block)
    {
        int crossings = 0;

        for (size_t i = 1; i < block.size(); ++i)
            if (block[i - 1] <= 0.0f && block[i] > 0.0f)
                ++crossings;

        return crossings;
    };

    graph.reset();
    runBlock (noteMidi);
    const auto plainCrossings = countRisingCrossings (lead);

    graph.reset();

    yup::MidiBuffer bendMidi;
    bendMidi.addEvent (yup::MidiMessage::noteOn (2, 69, static_cast<uint8> (100)), 0);
    bendMidi.addEvent (yup::MidiMessage::pitchWheel (2, 16383), 1); // +12 semitones

    runBlock (bendMidi);

    EXPECT_GT (countRisingCrossings (lead), plainCrossings);

    graph.reset();

    yup::MidiBuffer quietMidi;
    quietMidi.addEvent (yup::MidiMessage::noteOn (2, 43, static_cast<uint8> (20)), 200);

    runBlock (quietMidi);
    const auto freshEnergy = blockEnergy (bass, 400, blockSize);

    graph.reset();

    yup::MidiBuffer legatoMidi;
    legatoMidi.addEvent (yup::MidiMessage::noteOn (2, 36, static_cast<uint8> (127)), 0);
    legatoMidi.addEvent (yup::MidiMessage::noteOn (3, 43, static_cast<uint8> (20)), 200);

    runBlock (legatoMidi);

    EXPECT_GT (blockEnergy (bass, 400, blockSize), freshEnergy * 2.0f);

    yup::MidiBuffer panicMidi;
    panicMidi.addEvent (yup::MidiMessage::controllerEvent (1, 120, 0), 0);

    runBlock (panicMidi);

    for (int i = 0; i < blockSize; ++i)
    {
        EXPECT_NEAR (0.0f, lead[static_cast<size_t> (i)], 1e-6f) << "lead after all-sound-off at " << i;
        EXPECT_NEAR (0.0f, bass[static_cast<size_t> (i)], 1e-6f) << "bass after all-sound-off at " << i;
    }

    dumpAsmOnFailure (graph);
}

//==============================================================================

TEST (YdspJitGraphTests, NoteOnCarriesCurrentPitchBend)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor BendVoice {
            output stream out;
            input event midi;
            state float bend;
            event midi (e: noteOn) { bend = e.bendSemitones; }
            process { out = bend; }
        }
        graph G {
            input event midi;
            output stream y;
            node v = BendVoice[4] [[ mode: poly, stealing: oldest ]];
            connection { midi -> v.midi; v.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr) << compiler.getDiagnostics().toString();
    auto& graph = *graphOwner;

    constexpr int blockSize = 128;
    graph.prepare (44100.0, blockSize);

    std::vector<float> output (blockSize, 0.0f);
    float* outPtrs[] = { output.data() };

    // A note pressed while the wheel is already bent must start at the current bend
    // (legacy mode: 16383 = +2 semitones with the default 2-semitone range).
    yup::MidiBuffer bentMidi;
    bentMidi.addEvent (yup::MidiMessage::pitchWheel (1, 16383), 0);
    bentMidi.addEvent (yup::MidiMessage::noteOn (1, 60, static_cast<uint8> (100)), 1);

    runProcess (graph, nullptr, 0, outPtrs, 1, blockSize, &bentMidi);

    for (int i = 1; i < blockSize; ++i)
        EXPECT_FLOAT_EQ (2.0f, output[static_cast<size_t> (i)]) << "bent noteOn at " << i;

    // A note pressed with the wheel at center starts un-bent.
    graph.reset();
    std::fill (output.begin(), output.end(), 0.0f);

    yup::MidiBuffer centerMidi;
    centerMidi.addEvent (yup::MidiMessage::pitchWheel (1, 8192), 0); // center
    centerMidi.addEvent (yup::MidiMessage::noteOn (1, 60, static_cast<uint8> (100)), 1);

    runProcess (graph, nullptr, 0, outPtrs, 1, blockSize, &centerMidi);

    for (int i = 1; i < blockSize; ++i)
        EXPECT_FLOAT_EQ (0.0f, output[static_cast<size_t> (i)]) << "center noteOn at " << i;

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, MonoFallbackRestoresOnlyTheHeldNotesBend)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor Voice {
            input event notes;
            output stream out;
            state float bend;
            event notes (e: noteOn) { bend = e.bendSemitones; }
            event notes (e: pitchBend) { bend = e.bendSemitones; }
            process { out = bend; }
        }
        graph G { node v = Voice [[ mode: mono ]]; input v.notes; output v.out; }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph) << compiler.getDiagnostics().toString();
    ASSERT_TRUE (graph->prepare (48000.0, 5).wasOk());
    const YdspNoteEvent notes[] {
        { YdspEventShape::noteOn, 0, 0, 1, 0, 60.0f, 1.0f },
        { YdspEventShape::noteOn, 0, 1, 2, 0, 62.0f, 1.0f },
        { YdspEventShape::pitchBend, 0, 2, 1, 0, 0, 0, -1.0f },
        { YdspEventShape::pitchBend, 0, 3, 2, 0, 0, 0, 2.0f },
        { YdspEventShape::noteOff, 0, 4, 2, 0, 62.0f }
    };
    std::array<float, 5> samples {};
    YdspOutputBuffer outputs[] { Span<float> (samples) };
    YdspProcessRequest request { {}, outputs, 5 };
    request.noteEvents = notes;
    ASSERT_EQ (YdspProcessResult::ok, graph->process (request));
    EXPECT_EQ ((std::array<float, 5> { 0.0f, 0.0f, 0.0f, 2.0f, -1.0f }), samples);
    EXPECT_EQ (0u, graph->getDroppedEventCount());
}

TEST (YdspJitGraphTests, MonoNoteOnCarriesCurrentPitchBend)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor BendVoice {
            output stream out;
            input event midi;
            state float bend;
            event midi (e: noteOn) { bend = e.bendSemitones; }
            process { out = bend; }
        }
        graph G {
            input event midi;
            output stream y;
            node v = BendVoice [[ mode: mono, priority: last ]];
            connection { midi -> v.midi; v.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr) << compiler.getDiagnostics().toString();
    auto& graph = *graphOwner;

    constexpr int blockSize = 128;
    graph.prepare (44100.0, blockSize);

    std::vector<float> output (blockSize, 0.0f);
    float* outPtrs[] = { output.data() };

    yup::MidiBuffer bentMidi;
    bentMidi.addEvent (yup::MidiMessage::pitchWheel (1, 16383), 0);
    bentMidi.addEvent (yup::MidiMessage::noteOn (1, 60, static_cast<uint8> (100)), 1);
    bentMidi.addEvent (yup::MidiMessage::noteOn (1, 62, static_cast<uint8> (100)), 50); // legato retrigger
    bentMidi.addEvent (yup::MidiMessage::pitchWheel (1, 8192), 60);
    bentMidi.addEvent (yup::MidiMessage::noteOff (1, 62, static_cast<uint8> (64)), 80); // falls back to the held 60

    runProcess (graph, nullptr, 0, outPtrs, 1, blockSize, &bentMidi);

    for (int i = 1; i < blockSize; ++i)
        EXPECT_FLOAT_EQ (i < 80 ? 2.0f : 0.0f, output[static_cast<size_t> (i)]) << "mono bent noteOn at " << i;

    dumpAsmOnFailure (graph);
}

//==============================================================================

TEST (YdspJitGraphTests, LoopNestedInsideAnIfRunsExactlyOnce)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;

            state float acc[4];

            process {
                if (in > 0.5) {
                    for i in 0..4 { acc[i] = acc[i] + 1.0; }
                } else {
                    for i in 0..4 { acc[i] = acc[i] - 2.0; }
                }

                float sum = 0.0;

                for i in 0..4 { sum = sum + acc[i]; }

                out = sum;
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr) << compiler.getDiagnostics().toString();
    auto& graph = *graphOwner;

    constexpr int blockSize = 8;
    graph.prepare (44100.0, blockSize);

    std::vector<float> output (blockSize, 0.0f);
    float* outPtrs[] = { output.data() };

    const std::vector<float> ones (blockSize, 1.0f);
    const float* onePtrs[] = { ones.data() };

    runProcess (graph, onePtrs, 1, outPtrs, 1, blockSize);

    for (int i = 0; i < blockSize; ++i)
        EXPECT_FLOAT_EQ (4.0f * static_cast<float> (i + 1), output[static_cast<size_t> (i)]) << "then-branch at " << i;

    graph.reset();

    const std::vector<float> zeros (blockSize, 0.0f);
    const float* zeroPtrs[] = { zeros.data() };

    runProcess (graph, zeroPtrs, 1, outPtrs, 1, blockSize);

    for (int i = 0; i < blockSize; ++i)
        EXPECT_FLOAT_EQ (-8.0f * static_cast<float> (i + 1), output[static_cast<size_t> (i)]) << "else-branch at " << i;

    dumpAsmOnFailure (graph);
}

//==============================================================================
// Acceptance: the 16-voice additive electric piano

class YdspElectricPianoTests : public ::testing::Test
{
protected:
    static constexpr int blockSize = 256;
    static constexpr double sampleRate = 44100.0;

    YdspElectricPianoTests()
        : cachedGraph (patches::cachedPatch (patches::electricPiano))
        , graph (*cachedGraph)
    {
    }

    void SetUp() override
    {
        ASSERT_TRUE (cachedGraph != nullptr) << patches::cachedPatchDiagnostics (patches::electricPiano);

        patches::restoreFreshState (graph, sampleRate, blockSize);
    }

    void TearDown() override
    {
        if (cachedGraph != nullptr)
            dumpAsmOnFailure (graph);
    }

    float runBlock (const yup::MidiBuffer* midi = nullptr)
    {
        float* outPtrs[] = { left.data(), right.data() };
        runProcess (graph, nullptr, 0, outPtrs, 2, static_cast<int> (left.size()), midi);

        float energy = 0.0f;

        for (const auto sample : left)
            energy += sample * sample;

        return energy;
    }

    YdspAudioGraph* const cachedGraph;
    YdspAudioGraph& graph;

    std::vector<float> left = std::vector<float> (blockSize, 0.0f);
    std::vector<float> right = std::vector<float> (blockSize, 0.0f);
};

TEST_F (YdspElectricPianoTests, ExposesTheGraphEndpointsAndAliasedParameters)
{
    EXPECT_EQ (0, graph.getInputStreamCount());
    EXPECT_EQ (2, graph.getOutputStreamCount());

    EXPECT_EQ (8, graph.getParameterCount());

    ASSERT_TRUE (graph.hasParameter ("vibratoRate"));
    EXPECT_FLOAT_EQ (4.0f, graph.getParameter ("vibratoRate"));

    EXPECT_EQ (graph.getParameterSlot ("vibratoRate"), graph.getParameterSlot ("trem.vibratoRate"));
}

TEST_F (YdspElectricPianoTests, PlaysDecaysAndReleasesANote)
{
    yup::MidiBuffer midi;
    midi.addEvent (yup::MidiMessage::noteOn (1, 60, static_cast<uint8> (110)), 0);

    const auto attackEnergy = runBlock (&midi);
    EXPECT_GT (attackEnergy, 0.0f);

    float heldEnergy = 0.0f;
    for (int block = 0; block < 8; ++block)
        heldEnergy = runBlock();

    EXPECT_GT (heldEnergy, 0.0f);
    EXPECT_LT (heldEnergy, attackEnergy);

    yup::MidiBuffer offMidi;
    offMidi.addEvent (yup::MidiMessage::noteOff (1, 60), 0);

    runBlock (&offMidi);

    float releasedEnergy = 0.0f;

    for (int block = 0; block < 16; ++block)
        releasedEnergy = runBlock();

    EXPECT_LT (releasedEnergy, heldEnergy);
}

TEST_F (YdspElectricPianoTests, TremoloPansTheTwoOutputChannels)
{
    yup::MidiBuffer midi;
    midi.addEvent (yup::MidiMessage::noteOn (1, 60, static_cast<uint8> (110)), 0);

    EXPECT_GT (runBlock (&midi), 0.0f);

    bool channelsDiffer = false;

    for (size_t i = 0; i < left.size(); ++i)
        if (left[i] != right[i])
            channelsDiffer = true;

    EXPECT_TRUE (channelsDiffer);
}

TEST_F (YdspElectricPianoTests, SustainsPastTheAttackClick)
{
    // Long-horizon twin of the shipped-file sustain test in
    // yup_YdspExamplePatchTests.cpp, run against the EMBEDDED patch copy, whose
    // only content difference from the shipped file is the missing
    // `[[ smoothing: 0.02 ]]` on trem.vibratoDepth. If the embedded copy
    // sustains while the shipped file dies, smoothing is the trigger; if both
    // die, the defect is in shared voice-parameter handling.

    yup::MidiBuffer midi;
    midi.addEvent (yup::MidiMessage::noteOn (1, 60, static_cast<uint8> (110)), 0);

    constexpr int numBlocks = 96; // 0.56 s of held note at 44100 / 256
    std::vector<float> energy (static_cast<size_t> (numBlocks), 0.0f);

    energy[0] = runBlock (&midi);
    for (int block = 1; block < numBlocks; ++block)
        energy[static_cast<size_t> (block)] = runBlock();

    const auto attackEnergy = energy[0];
    EXPECT_GT (attackEnergy, 0.0f) << "The note's attack is silent";

    // Block 24 sits at t ~0.14 s, far past where a 0.15 s click has died.
    EXPECT_GT (energy[24], attackEnergy * 0.1f) << "The note died within its attack";

    float sustainedEnergy = 0.0f;
    for (int block = 48; block < numBlocks; ++block)
        sustainedEnergy += energy[static_cast<size_t> (block)];

    sustainedEnergy /= static_cast<float> (numBlocks - 48);

    // Same tail-window rationale as the shipped-file twin: the per-partial
    // envelope leaves the fundamental-only body at roughly a tenth of the
    // full-attack energy by 0.3-0.56 s, far above the ~1e-12 a collapsed
    // click leaves behind.
    EXPECT_GT (sustainedEnergy, attackEnergy * 0.05f) << "The held note died instead of sustaining";
}

TEST_F (YdspElectricPianoTests, DoesNotAllocateDuringProcess)
{
#if ! YUP_ENABLE_ALLOCATION_HOOKS
    GTEST_SKIP() << "Enable YUP_TEST_ALLOCATION_HOOKS to measure allocations";
#else
    graph.prepare (44100.0, blockSize, 128);

    yup::MidiBuffer midi;

    for (int note = 0; note < 16; ++note)
    {
        midi.addEvent (yup::MidiMessage::noteOn (1, 48 + note, static_cast<uint8> (100)), note * 4);
        midi.addEvent (yup::MidiMessage::noteOff (1, 48 + note), 128 + note * 4);
    }

    YdspOutputBuffer outputs[] { Span<float> (left.data(), left.size()), Span<float> (right.data(), right.size()) };
    const MidiBuffer* events[] { &midi };
    const YdspProcessRequest request { {}, outputs, blockSize, events };

    graph.prewarmKernels();
    ASSERT_EQ (YdspProcessResult::ok, graph.process (request));

    YdspAllocationCounter allocations;
    bool succeeded = true;
    allocations.start();

    for (int block = 0; block < 8; ++block)
        succeeded &= graph.process (request) == YdspProcessResult::ok;

    const auto count = allocations.stop();

    EXPECT_TRUE (succeeded);
    EXPECT_EQ (0u, count);
    EXPECT_TRUE (std::any_of (left.begin(), left.end(), [] (float sample) { return sample != 0.0f; }));
#endif
}

//==============================================================================
// Idle-voice skipping: `state int x [[ role: voiceActivity ]]`

namespace
{

constexpr const char* sleepProbeSource = R"YDSP(
    processor SleepProbe {
        output stream out;
        input event midi;
        state int active [[ role: voiceActivity ]];
        state int ccCount;
        event midi (e: noteOn) { active = 1; }
        event midi (e: noteOff) { active = 0; }
        event midi (e: controlChange) { ccCount = ccCount + 1; }
        process { out = select (active > 0, 0.5, 0.25); }
    }
)YDSP";

float sumOf (const std::vector<float>& block, int from, int to)
{
    float total = 0.0f;

    for (int i = from; i < to; ++i)
        total += block[static_cast<size_t> (i)];

    return total;
}

} // namespace

TEST (YdspJitGraphTests, IdleVoiceBankProducesExactSilence)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (String (sleepProbeSource) + R"YDSP(
        graph G {
            input event midi;
            output stream y;
            node voices = SleepProbe[16];
            connection { midi -> voices.midi; voices.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 512);

    std::vector<float> output (512, 0.0f);
    float* outPtrs[] = { output.data() };

    runProcess (graph, nullptr, 0, outPtrs, 1, 512, nullptr);

    for (int i = 0; i < 512; ++i)
        EXPECT_FLOAT_EQ (0.0f, output[static_cast<size_t> (i)]) << "at " << i;

    EXPECT_EQ (0, graph.getActiveVoiceCount ("voices"));

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, GetActiveVoiceCountIsSafeBeforePrepare)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (String (sleepProbeSource) + R"YDSP(
        graph G {
            input event midi;
            output stream y;
            node voices = SleepProbe[16];
            connection { midi -> voices.midi; voices.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;

    EXPECT_EQ (16, graph.getActiveVoiceCount ("voices"));

    graph.prepare (44100.0, 512);
}

TEST (YdspJitGraphTests, OnlySoundingVoicesContributeToTheMix)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (String (sleepProbeSource) + R"YDSP(
        graph G {
            input event midi;
            output stream y;
            node voices = SleepProbe[16];
            connection { midi -> voices.midi; voices.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 512);

    std::vector<float> output (512, 0.0f);
    float* outPtrs[] = { output.data() };

    const auto midi = makeNoteBuffer ({ { 0, 60, 1.0f }, { 0, 64, 1.0f } });

    runProcess (graph, nullptr, 0, outPtrs, 1, 512, &midi);

    for (int i = 0; i < 512; ++i)
        EXPECT_FLOAT_EQ (1.0f, output[static_cast<size_t> (i)]) << "at " << i;

    EXPECT_EQ (2, graph.getActiveVoiceCount ("voices"));

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, VoiceRunsToTheBlockBoundaryThenSleeps)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (String (sleepProbeSource) + R"YDSP(
        graph G {
            input event midi;
            output stream y;
            node voices = SleepProbe[16];
            connection { midi -> voices.midi; voices.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 512);

    std::vector<float> output (512, 0.0f);
    float* outPtrs[] = { output.data() };

    const auto midi1 = makeNoteBuffer ({ { 0, 60, 1.0f } });
    runProcess (graph, nullptr, 0, outPtrs, 1, 512, &midi1);

    for (int i = 0; i < 512; ++i)
        ASSERT_FLOAT_EQ (0.5f, output[static_cast<size_t> (i)]) << "held at " << i;

    const auto noteOff = makeNoteBuffer ({ { 60, 60, 0.0f } });
    runProcess (graph, nullptr, 0, outPtrs, 1, 512, &noteOff);

    for (int i = 0; i < 60; ++i)
        EXPECT_FLOAT_EQ (0.5f, output[static_cast<size_t> (i)]) << "before note-off at " << i;

    for (int i = 60; i < 512; ++i)
        EXPECT_FLOAT_EQ (0.25f, output[static_cast<size_t> (i)]) << "after note-off at " << i;

    EXPECT_EQ (0, graph.getActiveVoiceCount ("voices"));

    runProcess (graph, nullptr, 0, outPtrs, 1, 512, nullptr);

    for (int i = 0; i < 512; ++i)
        EXPECT_FLOAT_EQ (0.0f, output[static_cast<size_t> (i)]) << "asleep at " << i;

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, NoteOnMidBlockRendersTheWholeBlock)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (String (sleepProbeSource) + R"YDSP(
        graph G {
            input event midi;
            output stream y;
            node voices = SleepProbe[16];
            connection { midi -> voices.midi; voices.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 256);

    std::vector<float> output (256, 0.0f);
    float* outPtrs[] = { output.data() };

    const auto midi = makeNoteBuffer ({ { 100, 60, 1.0f } });

    runProcess (graph, nullptr, 0, outPtrs, 1, 256, &midi);

    for (int i = 0; i < 100; ++i)
        EXPECT_FLOAT_EQ (0.25f, output[static_cast<size_t> (i)]) << "prefix at " << i;

    for (int i = 100; i < 256; ++i)
        EXPECT_FLOAT_EQ (0.5f, output[static_cast<size_t> (i)]) << "after note-on at " << i;

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, WokenIdleVoiceLeavesNoStaleScratchBehind)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (String (sleepProbeSource) + R"YDSP(
        graph G {
            input event midi;
            output stream y;
            node voices = SleepProbe[16];
            connection { midi -> voices.midi; voices.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 256);

    std::vector<float> output (256, 0.0f);
    float* outPtrs[] = { output.data() };

    const auto midi2 = makeNoteBuffer ({ { 0, 60, 1.0f }, { 0, 64, 1.0f } });
    runProcess (graph, nullptr, 0, outPtrs, 1, 256, &midi2);
    const auto midi3 = makeNoteBuffer ({ { 0, 64, 0.0f } });
    runProcess (graph, nullptr, 0, outPtrs, 1, 256, &midi3);
    runProcess (graph, nullptr, 0, outPtrs, 1, 256, nullptr);

    for (int i = 0; i < 256; ++i)
        ASSERT_FLOAT_EQ (0.5f, output[static_cast<size_t> (i)]) << "one voice sounding at " << i;

    ASSERT_EQ (1, graph.getActiveVoiceCount ("voices"));

    yup::MidiBuffer cc;
    cc.addEvent (yup::MidiMessage::controllerEvent (1, 1, 127), 128);

    runProcess (graph, nullptr, 0, outPtrs, 1, 256, &cc);

    for (int i = 0; i < 256; ++i)
        EXPECT_FLOAT_EQ (0.5f, output[static_cast<size_t> (i)]) << "after CC at " << i;

    EXPECT_FLOAT_EQ (128.0f, sumOf (output, 0, 256));

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, AutomationStillAppliesToAFullyIdleVoiceBank)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor LevelProbe {
            output stream out;
            input parameter float level = 0.5;
            input event midi;
            state int active [[ role: voiceActivity ]];
            event midi (e: noteOn) { active = 1; }
            event midi (e: noteOff) { active = 0; }
            process { out = select (active > 0, level, 0.0); }
        }
        graph G {
            input event midi;
            output stream y;
            node voices = LevelProbe[16];
            connection { midi -> voices.midi; voices.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 256);

    std::vector<float> output (256, 0.0f);
    float* outPtrs[] = { output.data() };

    const auto levelSlot = graph.getParameterSlot ("voices.level");
    ASSERT_GE (levelSlot, 0);

    const YdspAutomationEvent automation { levelSlot, 100, 2.0f };

    ASSERT_EQ (0, graph.getActiveVoiceCount ("voices"));

    runProcess (graph, nullptr, 0, outPtrs, 1, 256, nullptr, &automation, 1);

    for (int i = 0; i < 256; ++i)
        EXPECT_FLOAT_EQ (0.0f, output[static_cast<size_t> (i)]) << "idle at " << i;

    EXPECT_FLOAT_EQ (2.0f, graph.getParameter ("voices.level"));

    const auto midi4 = makeNoteBuffer ({ { 0, 60, 1.0f } });
    runProcess (graph, nullptr, 0, outPtrs, 1, 256, &midi4);

    for (int i = 0; i < 256; ++i)
        EXPECT_FLOAT_EQ (2.0f, output[static_cast<size_t> (i)]) << "after wake at " << i;

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, MonoVoiceSleepsWhenIdle)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (String (sleepProbeSource) + R"YDSP(
        graph G {
            input event midi;
            output stream y;
            node voices = SleepProbe [[ mode: mono ]];
            connection { midi -> voices.midi; voices.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 256);

    std::vector<float> output (256, 0.0f);
    float* outPtrs[] = { output.data() };

    runProcess (graph, nullptr, 0, outPtrs, 1, 256, nullptr);

    for (int i = 0; i < 256; ++i)
        EXPECT_FLOAT_EQ (0.0f, output[static_cast<size_t> (i)]) << "idle at " << i;

    EXPECT_EQ (0, graph.getActiveVoiceCount ("voices"));

    const auto midi5 = makeNoteBuffer ({ { 0, 60, 1.0f } });
    runProcess (graph, nullptr, 0, outPtrs, 1, 256, &midi5);

    for (int i = 0; i < 256; ++i)
        EXPECT_FLOAT_EQ (0.5f, output[static_cast<size_t> (i)]) << "held at " << i;

    EXPECT_EQ (1, graph.getActiveVoiceCount ("voices"));

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, HeldVoiceRunsEvenWithItsFlagCleared)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor LyingProbe {
            output stream out;
            input event midi;
            state int active [[ role: voiceActivity ]];
            event midi (e: noteOn) { active = 0; }
            event midi (e: noteOff) { active = 0; }
            process { out = 0.25; }
        }
        graph G {
            input event midi;
            output stream y;
            node voices = LyingProbe[8];
            connection { midi -> voices.midi; voices.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 256);

    std::vector<float> output (256, 0.0f);
    float* outPtrs[] = { output.data() };

    const auto midi6 = makeNoteBuffer ({ { 0, 60, 1.0f } });
    runProcess (graph, nullptr, 0, outPtrs, 1, 256, &midi6);

    for (int i = 0; i < 256; ++i)
        EXPECT_FLOAT_EQ (0.25f, output[static_cast<size_t> (i)]) << "held at " << i;

    EXPECT_EQ (1, graph.getActiveVoiceCount ("voices"));

    const auto midi7 = makeNoteBuffer ({ { 0, 60, 0.0f } });
    runProcess (graph, nullptr, 0, outPtrs, 1, 256, &midi7);
    runProcess (graph, nullptr, 0, outPtrs, 1, 256, nullptr);

    for (int i = 0; i < 256; ++i)
        EXPECT_FLOAT_EQ (0.0f, output[static_cast<size_t> (i)]) << "released at " << i;

    EXPECT_EQ (0, graph.getActiveVoiceCount ("voices"));

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, WriteOnlyActivityFlagStillPutsTheVoiceToSleep)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor DecayProbe {
            output stream out;
            input event midi;
            state float env;
            state int active [[ role: voiceActivity ]];
            event midi (e: noteOn) { env = 1.0; active = 1; }
            event midi (e: noteOff) { env = 0.0; }
            process {
                env = env * 0.5;
                active = select (env < 0.01, 0, 1);
                out = env;
            }
        }
        graph G {
            input event midi;
            output stream y;
            node voices = DecayProbe[8];
            connection { midi -> voices.midi; voices.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    std::vector<float> output (64, 0.0f);
    float* outPtrs[] = { output.data() };

    const auto midi8 = makeNoteBuffer ({ { 0, 60, 1.0f }, { 1, 60, 0.0f } });
    runProcess (graph, nullptr, 0, outPtrs, 1, 64, &midi8);

    EXPECT_FLOAT_EQ (0.5f, output[0]);
    EXPECT_EQ (0, graph.getActiveVoiceCount ("voices"));

    runProcess (graph, nullptr, 0, outPtrs, 1, 64, nullptr);

    for (int i = 0; i < 64; ++i)
        EXPECT_FLOAT_EQ (0.0f, output[static_cast<size_t> (i)]) << "asleep at " << i;

    const auto midi9 = makeNoteBuffer ({ { 0, 60, 1.0f } });
    runProcess (graph, nullptr, 0, outPtrs, 1, 64, &midi9);

    EXPECT_FLOAT_EQ (0.5f, output[0]);
    EXPECT_EQ (1, graph.getActiveVoiceCount ("voices"));

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, VoiceBankWithoutTheAnnotationRunsEveryVoice)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor PlainProbe {
            output stream out;
            input event midi;
            state int touched;
            event midi (e: noteOn) { touched = 1; }
            event midi (e: noteOff) { touched = 0; }
            process { out = 0.25; }
        }
        graph G {
            input event midi;
            output stream y;
            node voices = PlainProbe[16];
            connection { midi -> voices.midi; voices.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 256);

    std::vector<float> output (256, 0.0f);
    float* outPtrs[] = { output.data() };

    runProcess (graph, nullptr, 0, outPtrs, 1, 256, nullptr);

    for (int i = 0; i < 256; ++i)
        EXPECT_FLOAT_EQ (4.0f, output[static_cast<size_t> (i)]) << "at " << i;

    EXPECT_EQ (16, graph.getActiveVoiceCount ("voices"));

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, AllSoundOffSilencesAndSleepsTheVoices)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (String (sleepProbeSource) + R"YDSP(
        graph G {
            input event midi;
            output stream y;
            node voices = SleepProbe[16];
            connection { midi -> voices.midi; voices.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 512);

    std::vector<float> output (512, 0.0f);
    float* outPtrs[] = { output.data() };

    yup::MidiBuffer midi;
    midi.addEvent (yup::MidiMessage::noteOn (1, 60, static_cast<uint8> (100)), 0);
    midi.addEvent (yup::MidiMessage::controllerEvent (1, 120, 0), 200);

    runProcess (graph, nullptr, 0, outPtrs, 1, 512, &midi);

    for (int i = 0; i < 200; ++i)
        EXPECT_FLOAT_EQ (0.5f, output[static_cast<size_t> (i)]) << "before all-sound-off at " << i;

    for (int i = 200; i < 512; ++i)
        EXPECT_FLOAT_EQ (0.25f, output[static_cast<size_t> (i)]) << "after all-sound-off at " << i;

    EXPECT_EQ (0, graph.getActiveVoiceCount ("voices"));

    runProcess (graph, nullptr, 0, outPtrs, 1, 512, nullptr);

    for (int i = 0; i < 512; ++i)
        EXPECT_FLOAT_EQ (0.0f, output[static_cast<size_t> (i)]) << "asleep at " << i;

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, ActiveVoiceCountIsZeroForAnUnknownNode)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (String (sleepProbeSource) + R"YDSP(
        graph G {
            input event midi;
            output stream y;
            node voices = SleepProbe[4];
            connection { midi -> voices.midi; voices.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    EXPECT_EQ (0, graph.getActiveVoiceCount ("nope"));
}

//==============================================================================
// Fan-out and summing fan-in
//==============================================================================

namespace
{

constexpr const char* fanProcessors =
    "processor Gain { input stream in; output stream out; input parameter float g = 1.0; process { out = in * g; } }\n"
    "processor Sub { input stream a; input stream b; output stream out; process { out = a - b; } }\n";

std::unique_ptr<YdspAudioGraph> fanCompile (StringRef body, YdspCompiler& compiler)
{
    return compilePatch (String (fanProcessors) + body, compiler);
}

const std::vector<float> fanInput { 1.0f, 2.0f, -0.5f, 0.25f, 4.0f, 0.0f, -3.0f, 1.5f };

std::vector<std::vector<float>> fanRun (YdspAudioGraph& graph,
                                        const std::vector<std::vector<float>>& inputs,
                                        int numOutputs)
{
    const auto blockSize = static_cast<int> (inputs.empty() ? fanInput.size() : inputs[0].size());

    std::vector<const float*> inPtrs;
    for (const auto& channel : inputs)
        inPtrs.push_back (channel.data());

    std::vector<std::vector<float>> outputs (static_cast<size_t> (numOutputs),
                                             std::vector<float> (static_cast<size_t> (blockSize), 0.0f));

    std::vector<float*> outPtrs;
    for (auto& channel : outputs)
        outPtrs.push_back (channel.data());

    runProcess (graph,
                inPtrs.empty() ? nullptr : inPtrs.data(),
                static_cast<int> (inPtrs.size()),
                outPtrs.data(),
                numOutputs,
                blockSize);

    return outputs;
}

} // namespace

TEST (YdspJitGraphTests, FansOutAGraphInputToTwoNodes)
{
    YdspCompiler compiler;

    auto graphOwner = fanCompile (R"YDSP(
        graph G {
            input stream x;
            output stream doubled;
            output stream tripled;
            node a = Gain (g = 2.0);
            node b = Gain (g = 3.0);
            connection { x -> a.in; x -> b.in; a.out -> doubled; b.out -> tripled; }
        }
    )YDSP",
                             compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 8);

    const auto out = fanRun (graph, { fanInput }, 2);

    for (size_t i = 0; i < fanInput.size(); ++i)
    {
        EXPECT_NEAR (fanInput[i] * 2.0f, out[0][i], 1e-6f) << "sample " << i;
        EXPECT_NEAR (fanInput[i] * 3.0f, out[1][i], 1e-6f) << "sample " << i;
    }

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, SumsTwoSourcesIntoANodeInput)
{
    YdspCompiler compiler;

    auto graphOwner = fanCompile (R"YDSP(
        graph G {
            input stream x;
            output stream y;
            node a = Gain (g = 2.0);
            node b = Gain (g = 3.0);
            node s = Gain (g = 1.0);
            connection { x -> a.in; x -> b.in; a.out -> s.in; b.out -> s.in; s.out -> y; }
        }
    )YDSP",
                             compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 8);

    const auto out = fanRun (graph, { fanInput }, 1);

    for (size_t i = 0; i < fanInput.size(); ++i)
        EXPECT_NEAR (fanInput[i] * 5.0f, out[0][i], 1e-6f) << "sample " << i;

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, SumsTwoSourcesIntoAGraphOutput)
{
    YdspCompiler compiler;

    auto graphOwner = fanCompile (R"YDSP(
        graph G {
            input stream x;
            output stream y;
            node a = Gain (g = 2.0);
            node b = Gain (g = 3.0);
            connection { x -> a.in; x -> b.in; a.out -> y; b.out -> y; }
        }
    )YDSP",
                             compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 8);

    const auto out = fanRun (graph, { fanInput }, 1);

    for (size_t i = 0; i < fanInput.size(); ++i)
        EXPECT_NEAR (fanInput[i] * 5.0f, out[0][i], 1e-6f) << "sample " << i;

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, SumsThreeSourcesIntoOneSlot)
{
    YdspCompiler compiler;

    auto graphOwner = fanCompile (R"YDSP(
        graph G {
            input stream x;
            output stream y;
            node a = Gain (g = 1.0);
            node b = Gain (g = 16777216.0);
            node c = Gain (g = -16777216.0);
            connection { x -> a.in; x -> b.in; x -> c.in; a.out -> y; b.out -> y; c.out -> y; }
        }
    )YDSP",
                             compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 8);

    const std::vector<float> ones (8, 1.0f);
    const auto out = fanRun (graph, { ones }, 1);

    for (size_t i = 0; i < ones.size(); ++i)
        EXPECT_FLOAT_EQ (0.0f, out[0][i]) << "sample " << i;

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, NodeOutputFeedsAGraphOutputAndANode)
{
    YdspCompiler compiler;

    auto graphOwner = fanCompile (R"YDSP(
        graph G {
            input stream x;
            output stream tap;
            output stream y;
            node a = Gain (g = 2.0);
            node b = Gain (g = 5.0);
            connection { x -> a.in; a.out -> tap; a.out -> b.in; b.out -> y; }
        }
    )YDSP",
                             compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 8);

    const auto out = fanRun (graph, { fanInput }, 2);

    for (size_t i = 0; i < fanInput.size(); ++i)
    {
        EXPECT_NEAR (fanInput[i] * 2.0f, out[0][i], 1e-6f) << "tap sample " << i;
        EXPECT_NEAR (fanInput[i] * 10.0f, out[1][i], 1e-5f) << "y sample " << i;
    }

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, NodeOutputFeedsANodeAndAGraphOutputInTheOtherOrder)
{
    YdspCompiler compiler;

    auto graphOwner = fanCompile (R"YDSP(
        graph G {
            input stream x;
            output stream tap;
            output stream y;
            node a = Gain (g = 2.0);
            node b = Gain (g = 5.0);
            connection { x -> a.in; a.out -> b.in; a.out -> tap; b.out -> y; }
        }
    )YDSP",
                             compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 8);

    const auto out = fanRun (graph, { fanInput }, 2);

    for (size_t i = 0; i < fanInput.size(); ++i)
    {
        EXPECT_NEAR (fanInput[i] * 2.0f, out[0][i], 1e-6f) << "tap sample " << i;
        EXPECT_NEAR (fanInput[i] * 10.0f, out[1][i], 1e-5f) << "y sample " << i;
    }

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, NodeOutputDrivesTwoGraphOutputs)
{
    YdspCompiler compiler;

    auto graphOwner = fanCompile (R"YDSP(
        graph G {
            input stream x;
            output stream left;
            output stream right;
            node a = Gain (g = 2.0);
            connection { x -> a.in; a.out -> left; a.out -> right; }
        }
    )YDSP",
                             compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 8);

    const auto out = fanRun (graph, { fanInput }, 2);

    for (size_t i = 0; i < fanInput.size(); ++i)
    {
        EXPECT_NEAR (fanInput[i] * 2.0f, out[0][i], 1e-6f) << "left sample " << i;
        EXPECT_NEAR (fanInput[i] * 2.0f, out[1][i], 1e-6f) << "right sample " << i;
    }

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, AppliesPerEdgeDelayBeforeSumming)
{
    YdspCompiler compiler;

    auto graphOwner = fanCompile (R"YDSP(
        graph G {
            input stream x;
            output stream y;
            node a = Gain (g = 1.0);
            connection { x -> a.in; x -> [4] -> a.in; a.out -> y; }
        }
    )YDSP",
                             compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 8);

    const auto out = fanRun (graph, { fanInput }, 1);

    for (size_t i = 0; i < fanInput.size(); ++i)
    {
        const auto delayed = i >= 4 ? fanInput[i - 4] : 0.0f;
        EXPECT_NEAR (fanInput[i] + delayed, out[0][i], 1e-6f) << "sample " << i;
    }

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, SumsIntoOneSlotWithoutDisturbingTheOther)
{
    YdspCompiler compiler;

    auto graphOwner = fanCompile (R"YDSP(
        graph G {
            input stream x;
            input stream w;
            output stream y;
            node s = Sub;
            connection { x -> s.a; w -> s.a; x -> s.b; s.out -> y; }
        }
    )YDSP",
                             compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 8);

    const std::vector<float> w { 10.0f, 20.0f, 30.0f, 40.0f, 50.0f, 60.0f, 70.0f, 80.0f };
    const auto out = fanRun (graph, { fanInput, w }, 1);

    for (size_t i = 0; i < w.size(); ++i)
        EXPECT_NEAR (w[i], out[0][i], 1e-5f) << "sample " << i;

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, AppliesADelayOnAnEdgeIntoAGraphOutput)
{
    YdspCompiler compiler;

    auto graphOwner = fanCompile (R"YDSP(
        graph G {
            input stream x;
            output stream y;
            node a = Gain (g = 1.0);
            connection { x -> a.in; a.out -> [3] -> y; }
        }
    )YDSP",
                             compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 8);

    const auto out = fanRun (graph, { fanInput }, 1);

    for (size_t i = 0; i < fanInput.size(); ++i)
        EXPECT_NEAR (i >= 3 ? fanInput[i - 3] : 0.0f, out[0][i], 1e-6f) << "sample " << i;

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, WiresAGraphInputStraightToAGraphOutput)
{
    YdspCompiler compiler;

    auto graphOwner = fanCompile (R"YDSP(
        graph G {
            input stream x;
            output stream y;
            output stream z;
            node a = Gain (g = 4.0);
            connection { x -> y; x -> a.in; a.out -> z; }
        }
    )YDSP",
                             compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 8);

    const auto out = fanRun (graph, { fanInput }, 2);

    for (size_t i = 0; i < fanInput.size(); ++i)
    {
        EXPECT_NEAR (fanInput[i], out[0][i], 1e-6f) << "passthrough sample " << i;
        EXPECT_NEAR (fanInput[i] * 4.0f, out[1][i], 1e-6f) << "gained sample " << i;
    }

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, SumsAGraphInputAndANodeOutputIntoOneGraphOutput)
{
    YdspCompiler compiler;

    auto graphOwner = fanCompile (R"YDSP(
        graph G {
            input stream x;
            output stream y;
            node a = Gain (g = 2.0);
            connection { x -> a.in; x -> y; a.out -> y; }
        }
    )YDSP",
                             compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 8);

    const auto out = fanRun (graph, { fanInput }, 1);

    for (size_t i = 0; i < fanInput.size(); ++i)
        EXPECT_NEAR (fanInput[i] * 3.0f, out[0][i], 1e-6f) << "sample " << i;

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, SumsFanInOnAFloat64Stream)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor WideGain { input stream float64 in; output stream float64 out; input parameter float64 g = 1.0; process { out = in * g; } }
        graph G {
            input stream float64 x;
            output stream float64 y;
            node a = WideGain (g = 2.0);
            node b = WideGain (g = 3.0);
            connection { x -> a.in; x -> b.in; a.out -> y; b.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 8);

    std::vector<double> input (fanInput.begin(), fanInput.end());
    std::vector<double> output (input.size(), 0.0);

    std::vector<YdspInputBuffer> inputs { YdspInputBuffer (Span<const double> (input.data(), input.size())) };
    std::vector<YdspOutputBuffer> outputs { YdspOutputBuffer (Span<double> (output.data(), output.size())) };

    ASSERT_EQ (YdspProcessResult::ok, graph.process (yup::YdspProcessRequest { inputs, outputs, static_cast<int> (input.size()) }));

    for (size_t i = 0; i < input.size(); ++i)
        EXPECT_NEAR (input[i] * 5.0, output[i], 1e-12) << "sample " << i;
}

TEST (YdspJitGraphTests, FanInSurvivesASecondPrepareAtADifferentBlockSize)
{
    YdspCompiler compiler;

    auto graphOwner = fanCompile (R"YDSP(
        graph G {
            input stream x;
            output stream y;
            node a = Gain (g = 2.0);
            node b = Gain (g = 3.0);
            node s = Gain (g = 1.0);
            connection { x -> a.in; x -> b.in; a.out -> s.in; b.out -> s.in; s.out -> y; }
        }
    )YDSP",
                             compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;

    for (const int blockSize : { 8, 64, 16 })
    {
        graph.prepare (44100.0, blockSize);

        const std::vector<float> input (static_cast<size_t> (blockSize), 2.0f);
        const auto out = fanRun (graph, { input }, 1);

        for (int i = 0; i < blockSize; ++i)
            EXPECT_NEAR (10.0f, out[0][static_cast<size_t> (i)], 1e-6f) << "block " << blockSize << " sample " << i;
    }
}

TEST (YdspJitGraphTests, AccumulatesMultipleFloat32AndFloat64SourcesCorrectly)
{
    // Float32: 4 sources summed at a node input and 3 sources summed at a
    // graph output (plus duplicate same-buffer connections) over an odd block size.
    {
        YdspCompiler compiler;

        auto graphOwner = fanCompile (R"YDSP(
            graph G {
                input stream x;
                output stream y;
                node a = Gain (g = 1.5);
                node b = Gain (g = 2.5);
                node c = Gain (g = 3.0);
                node s = Gain (g = 2.0);
                connection {
                    x -> a.in;
                    x -> b.in;
                    x -> c.in;
                    a.out -> s.in;
                    b.out -> s.in;
                    c.out -> s.in;
                    x -> s.in;
                    s.out -> y;
                    x -> y;
                    x -> y;
                }
            }
        )YDSP",
                                 compiler);

        ASSERT_TRUE (graphOwner != nullptr);
        auto& graph = *graphOwner;
        constexpr int blockSize = 37;
        graph.prepare (44100.0, blockSize);

        std::vector<float> input (blockSize);
        for (int i = 0; i < blockSize; ++i)
            input[static_cast<size_t> (i)] = 0.25f * static_cast<float> (i - 10);

        const auto out = fanRun (graph, { input }, 1);

        // s.in = (1.5 + 2.5 + 3.0 + 1.0) * x = 8 * x; s.out = 16 * x;
        // y = s.out + x + x = 18 * x.
        for (int i = 0; i < blockSize; ++i)
            EXPECT_NEAR (input[static_cast<size_t> (i)] * 18.0f, out[0][static_cast<size_t> (i)], 1e-5f) << "f32 sample " << i;
    }

    // Float64: 3 sources summed at a node input and 3 sources summed at a graph output.
    {
        YdspCompiler compiler;

        auto graphOwner = compilePatch (R"YDSP(
            processor WideGain { input stream float64 in; output stream float64 out; input parameter float64 g = 1.0; process { out = in * g; } }
            graph G {
                input stream float64 x;
                output stream float64 y;
                node a = WideGain (g = 1.25);
                node b = WideGain (g = 2.5);
                node c = WideGain (g = 4.25);
                node s = WideGain (g = 0.5);
                connection {
                    x -> a.in;
                    x -> b.in;
                    x -> c.in;
                    a.out -> s.in;
                    b.out -> s.in;
                    c.out -> s.in;
                    s.out -> y;
                    a.out -> y;
                    x -> y;
                }
            }
        )YDSP",
                                   compiler);

        ASSERT_TRUE (graphOwner != nullptr);
        auto& graph = *graphOwner;
        constexpr int blockSize = 19;
        graph.prepare (44100.0, blockSize);

        std::vector<double> input (blockSize);
        for (int i = 0; i < blockSize; ++i)
            input[static_cast<size_t> (i)] = 0.1 * static_cast<double> (i + 1);

        std::vector<double> output (blockSize, 0.0);
        std::vector<YdspInputBuffer> inputs { YdspInputBuffer (Span<const double> (input.data(), input.size())) };
        std::vector<YdspOutputBuffer> outputs { YdspOutputBuffer (Span<double> (output.data(), output.size())) };

        ASSERT_EQ (YdspProcessResult::ok, graph.process (yup::YdspProcessRequest { inputs, outputs, blockSize }));

        // s.in = (1.25 + 2.5 + 4.25) * x = 8.0 * x; s.out = 4.0 * x;
        // y = s.out + a.out + x = (4.0 + 1.25 + 1.0) * x = 6.25 * x.
        for (int i = 0; i < blockSize; ++i)
            EXPECT_NEAR (input[static_cast<size_t> (i)] * 6.25, output[static_cast<size_t> (i)], 1e-12) << "f64 sample " << i;
    }
}

TEST (YdspJitGraphTests, ExposedNodeArrayStreamsKeepChannelOrderAcrossSubgraphs)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor Gain {
            input stream x; output stream y;
            input parameter float g = 1.0;
            process { y = x * g; }
        }
        graph Pair {
            node channels[2] = Gain;
            input channels.x;
            input channels[1].g as right;
            output channels.y;
        }
        graph Main [[ main ]] {
            node pair = Pair (right = 3.0);
            input pair.x as stereo;
            output pair.y[1] as first;
            output pair.y[0] as second;
        }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph) << compiler.getDiagnostics().toString();
    ASSERT_TRUE (graph->prepare (44100.0, 2).wasOk());
    const auto out = fanRun (*graph, { { 1, 2 }, { -3, 4 } }, 2);
    EXPECT_EQ ((std::vector<float> { -9, 12 }), out[0]);
    EXPECT_EQ ((std::vector<float> { 1, 2 }), out[1]);
}

TEST (YdspJitGraphTests, AlgebraRoutesWholeBusesAndIndexedArrayElementsInOrder)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor Gain {
            input stream x; output stream y;
            input parameter float g = 1.0;
            process { y = x * g; }
        }
        graph G {
            input stream x[2]; output stream y[2], mix;
            node gain[2] = Gain;
            node sum[2] = Gain;
            process = (x[1], x[0]) : gain : y, x : (sum[1], sum[0]) :> mix;
        }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph) << compiler.getDiagnostics().toString();
    ASSERT_TRUE (graph->prepare (44100.0, 2).wasOk());
    graph->setParameter ("gain[0].g", 2.0f);
    graph->setParameter ("sum[1].g", 3.0f);
    const auto out = fanRun (*graph, { { 1, 2 }, { -3, 4 } }, 3);
    EXPECT_EQ ((std::vector<float> { -6, 8 }), out[0]);
    EXPECT_EQ ((std::vector<float> { 1, 2 }), out[1]);
    EXPECT_EQ ((std::vector<float> { 0, 10 }), out[2]);
}

TEST (YdspJitGraphTests, AlgebraRejectsMismatchedBusesAndInvalidIndices)
{
    for (const auto* expr : { "x : p[0] : y", "x : (p[0], p[2]) : y", "(x[0], x[2]) : p : y" })
    {
        YdspCompiler compiler;
        auto result = compiler.compile (String (R"YDSP(
            processor P { input stream in; output stream out; process { out = in; } }
            graph G { input stream x[2]; output stream y[2]; node p[2] = P; process =
        )YDSP") + expr + "; }");
        EXPECT_FALSE (result.wasOk()) << expr;
    }
}

TEST (YdspJitGraphTests, AlgebraLimitsExpandedBusConnections)
{
    YdspCompiler compiler;
    auto result = compiler.compile (R"YDSP(
        processor P { input stream in; output stream out; process { out = in; } }
        graph G {
            input stream x[256]; output stream y[256];
            node p[256] = P;
            process = (x :> _) : (_ <: p) : y;
        }
    )YDSP");
    EXPECT_FALSE (result.wasOk());
    EXPECT_TRUE (compiler.getDiagnostics().toString().contains ("expanded connection limit")) << compiler.getDiagnostics().toString();
}

TEST (YdspJitGraphTests, SplitMergeAlgebraMatchesTheHandWrittenConnectionBlock)
{
    YdspCompiler algebraCompiler;
    YdspCompiler wiredCompiler;

    auto algebraOwner = fanCompile (R"YDSP(
        graph G {
            input stream dry;
            output stream wet;
            process = dry <: (Gain (g = 2.0) , Gain (g = 3.0)) :> wet;
        }
    )YDSP",
                               algebraCompiler);
    ASSERT_TRUE (algebraOwner != nullptr);
    auto& algebra = *algebraOwner;

    auto wiredOwner = fanCompile (R"YDSP(
        graph G {
            input stream dry;
            output stream wet;
            node a = Gain (g = 2.0);
            node b = Gain (g = 3.0);
            connection { dry -> a.in; dry -> b.in; a.out -> wet; b.out -> wet; }
        }
    )YDSP",
                             wiredCompiler);
    ASSERT_TRUE (wiredOwner != nullptr);
    auto& wired = *wiredOwner;


    algebra.prepare (44100.0, 8);
    wired.prepare (44100.0, 8);

    const auto fromAlgebra = fanRun (algebra, { fanInput }, 1);
    const auto fromWiring = fanRun (wired, { fanInput }, 1);

    for (size_t i = 0; i < fanInput.size(); ++i)
    {
        EXPECT_FLOAT_EQ (fromWiring[0][i], fromAlgebra[0][i]) << "sample " << i;
        EXPECT_NEAR (fanInput[i] * 5.0f, fromAlgebra[0][i], 1e-6f) << "sample " << i;
    }
}

TEST (YdspJitGraphTests, MixedIdentityPreservesDryAndWetPathsAcrossSplitAndMerge)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor Double { input stream x; output stream y; process { y = x * 2.0; } }
        graph G {
            input stream x; output stream y;
            process = x <: (_, Double, _) : (Double, _, _) :> y;
        }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph) << compiler.getDiagnostics().toString();
    ASSERT_TRUE (graph->prepare (44100.0, 3).wasOk());
    const auto out = fanRun (*graph, { { -2, 0, 3 } }, 1);
    EXPECT_EQ ((std::vector<float> { -10, 0, 15 }), out[0]);
}

TEST (YdspJitGraphTests, MixedIdentitySumsEveryPathThroughASplitAndMerge)
{
    YdspCompiler compiler;
    auto graph = fanCompile (R"YDSP(
        graph G {
            input stream x; output stream y;
            process = x <: ((_ <: (_, _)) : ((_, _) :> _), Gain (g = 3.0)) :> y;
        }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph) << compiler.getDiagnostics().toString();
    ASSERT_TRUE (graph->prepare (44100.0, 3).wasOk());
    const auto out = fanRun (*graph, { { -2, 0, 3 } }, 1);
    EXPECT_EQ ((std::vector<float> { -10, 0, 15 }), out[0]);
}

TEST (YdspJitGraphTests, MixedIdentityKeepsIndependentParallelChannelGroups)
{
    YdspCompiler compiler;
    auto graph = fanCompile (R"YDSP(
        graph G {
            input stream x[4]; output stream y[4];
            process = x : (Gain (g = 2.0), ((_ <: (_, _)), ((_, _) :> _))) : y;
        }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph) << compiler.getDiagnostics().toString();
    ASSERT_TRUE (graph->prepare (44100.0, 2).wasOk());
    const auto out = fanRun (*graph, { { 1, 2 }, { 3, 4 }, { 5, 6 }, { 7, -8 } }, 4);
    EXPECT_EQ ((std::vector<float> { 2, 4 }), out[0]);
    EXPECT_EQ ((std::vector<float> { 3, 4 }), out[1]);
    EXPECT_EQ ((std::vector<float> { 3, 4 }), out[2]);
    EXPECT_EQ ((std::vector<float> { 12, -2 }), out[3]);
}

TEST (YdspJitGraphTests, MixedIdentityLimitsExpandedRoutes)
{
    String path = "_";
    for (int i = 0; i < 17; ++i)
        path += " <: (_, _) :> _";

    YdspCompiler compiler;
    auto result = compiler.compile (String (fanProcessors) + "graph G { input stream x; output stream y; process = x <: ((" + path + "), Gain) :> y; }");
    EXPECT_FALSE (result.wasOk());
    EXPECT_TRUE (compiler.getDiagnostics().toString().contains ("expanded connection limit")) << compiler.getDiagnostics().toString();
}

TEST (YdspJitGraphTests, SplitMergeCarriesTheIdentityFanThroughToRealEdges)
{
    YdspCompiler compiler;

    auto graphOwner = fanCompile (R"YDSP(
        graph G {
            input stream dry;
            output stream wet;
            process = dry : _ <: (Gain (g = 2.0) , Gain (g = 3.0)) :> _ : wet;
        }
    )YDSP",
                             compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 8);

    const auto out = fanRun (graph, { fanInput }, 1);

    for (size_t i = 0; i < fanInput.size(); ++i)
        EXPECT_NEAR (fanInput[i] * 5.0f, out[0][i], 1e-6f) << "sample " << i;

    dumpAsmOnFailure (graph);
}

//==============================================================================
// Node-to-node event routing: mid-loop drain, carry queue, midiOut delivery

TEST (YdspJitGraphTests, ForwardsBoundedPacketsAndChannelMidiThroughTwoHandlers)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor Relay {
            input event bus;
            output event next;
            event bus (e: sysEx) {
                if ((e.word0 >> 24) == 125) {
                    emit sysEx (size: e.size, word0: e.word0, word1: e.word1, word2: e.word2, word3: e.word3) -> next;
                }
            }
            event bus (e: ump) {
                emit ump (word0: e.word0, word1: e.word1, word2: e.word2, word3: e.word3) -> next;
            }
            event bus (e: programChange) { emit programChange (channel: e.channel, program: e.program) -> next; }
            process {}
        }
        graph G {
            input event midi;
            output event packets;
            node a = Relay;
            node b = Relay;
            connection { midi -> a.bus; a.next -> b.bus; b.next -> packets; }
        }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph);
    ASSERT_TRUE (graph->prepare (48000.0, 8).wasOk());

    const uint8 full[] { 0xf0, 0x7d, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 127, 0xf7 };
    const uint8 small[] { 0xf0, 0x7d, 0xf7 };
    const uint8 invalid[] { 0xf0, 0x80, 0xf7 };
    uint8 oversized[19] { 0xf0 };
    oversized[18] = 0xf7;
    MidiBuffer midi, output;
    midi.addEvent (full, sizeof (full), 1);
    midi.addEvent (invalid, sizeof (invalid), 2);
    midi.addEvent (oversized, sizeof (oversized), 3);
    midi.addEvent (MidiMessage::programChange (2, 11), 4);
    midi.addEvent (small, sizeof (small), 7);
    output.ensureSize (graph->getMidiOutputBufferSizeBytes());
    const MidiBuffer* inputs[] { &midi };
    const YdspUmpEvent packets[] {
        { 0, 0, { 0x40903c00, 0xffff0000 } },
        { 0, 5, { 0x50100000, 0x7f800001, 0x80000000, 0xffffffff } }
    };
    YdspUmpEvent storage[2];
    YdspUmpOutput result { storage };
    YdspProcessRequest request { {}, {}, 8, inputs, {}, &output };
    request.umpEvents = packets;
    request.umpOut = &result;
#if YUP_ENABLE_ALLOCATION_HOOKS
    YdspAllocationCounter allocations;
    allocations.start();
#endif
    const auto status = graph->process (request);
#if YUP_ENABLE_ALLOCATION_HOOKS
    EXPECT_EQ (0u, allocations.stop());
#endif
    ASSERT_EQ (YdspProcessResult::ok, status);
    EXPECT_EQ (2u, graph->getDroppedEventCount());
    ASSERT_EQ (2u, result.count);
    for (size_t i = 0; i < result.count; ++i)
    {
        EXPECT_EQ (0, storage[i].eventIndex);
        EXPECT_EQ (packets[i].sampleOffset, storage[i].sampleOffset);
        EXPECT_EQ (packets[i].words, storage[i].words);
    }
    ASSERT_EQ (3, output.getNumEvents());
    auto it = output.begin();
    const auto first = *it++;
    EXPECT_EQ (1, first.samplePosition);
    ASSERT_EQ (sizeof (full), static_cast<size_t> (first.numBytes));
    EXPECT_TRUE (std::equal (std::begin (full), std::end (full), first.data));
    const auto program = *it++;
    EXPECT_EQ (4, program.samplePosition);
    EXPECT_EQ (2, program.getMessage().getChannel());
    EXPECT_EQ (11, program.getMessage().getProgramChangeNumber());
    const auto last = *it;
    EXPECT_EQ (7, last.samplePosition);
    ASSERT_EQ (sizeof (small), static_cast<size_t> (last.numBytes));
    EXPECT_TRUE (std::equal (std::begin (small), std::end (small), last.data));
}

TEST (YdspJitGraphTests, ValidatesUmpBeforeDispatchAndBoundsPacketOutput)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor Relay {
            input event bus;
            output event next;
            event bus (e: ump) {
                emit ump (word0: e.word0, word1: e.word1) -> next;
                emit sysEx (size: 17) -> next;
            }
            process {}
        }
        graph G {
            input event midi;
            output event packets;
            node a = Relay;
            connection { midi -> a.bus; a.next -> packets; }
        }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph);
    ASSERT_TRUE (graph->prepare (48000.0, 8).wasOk());

    YdspUmpEvent packets[] { { 0, 2, { 0x2090407f, 123 } }, { 0, 1, { 0x20804000 } } };
    YdspUmpEvent storage[1];
    YdspUmpOutput result { storage };
    YdspProcessRequest request { {}, {}, 8 };
    request.umpEvents = packets;
    request.umpOut = &result;
    EXPECT_EQ (YdspProcessResult::invalidArgument, graph->process (request));
    packets[1].sampleOffset = 8;
    EXPECT_EQ (YdspProcessResult::invalidArgument, graph->process (request));
    packets[1].sampleOffset = 2;
    packets[1].eventIndex = 1;
    EXPECT_EQ (YdspProcessResult::invalidArgument, graph->process (request));
    packets[1].eventIndex = 0;
    ASSERT_EQ (YdspProcessResult::ok, graph->process (request));
    ASSERT_EQ (1u, result.count);
    EXPECT_EQ ((std::array<uint32_t, 4> { 0x2090407f, 0, 0, 0 }), storage[0].words);
    EXPECT_EQ (3u, graph->getDroppedOutputEventCount());
    request.umpEvents = {};
    ASSERT_EQ (YdspProcessResult::ok, graph->process (request));
    EXPECT_EQ (0u, result.count);
}

TEST (YdspJitGraphTests, RoutesTypedEventsAtTheTriggerSampleAcrossHandlerAndProcessEmits)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        event Pulse { float level; int step; bool gate; }
        event Change { int delta; }
        processor Source {
            input stream trig;
            output event bus;
            process {
                if (trig != 0.0) { emit Pulse (gate: trig > 0.0, step: 7, level: trig) -> bus; }
            }
        }
        processor Relay {
            input event bus;
            output event next;
            state bool pending;
            event bus (e: Pulse) {
                emit Pulse (level: e.level, step: e.step, gate: e.gate) -> next;
                pending = true;
            }
            process {
                if (pending) { emit Change (delta: -2) -> next; pending = false; }
            }
        }
        processor Receiver {
            input event bus;
            output stream out;
            state float held;
            event bus (e: Pulse) {
                held = e.level;
                if (e.gate) { held = held + float (e.step); }
            }
            event bus (e: Change) { held = held + float (e.delta); }
            process { out = held; }
        }
        graph G {
            input stream trig;
            output stream y;
            node src = Source;
            node relay = Relay;
            node dst = Receiver;
            connection { trig -> src.trig; src.bus -> relay.bus; relay.next -> dst.bus; dst.out -> y; }
        }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph);
    graph->prepare (44100.0, 8);

    const auto out = fanRun (*graph, { { 0, 0, 0.5f, 0, 0, -3, 0, 0 } }, 1);
    EXPECT_EQ ((std::vector<float> { 0, 0, 5.5f, 5.5f, 5.5f, -5, -5, -5 }), out[0]);
}

TEST (YdspJitGraphTests, RoutedNoteOnSoundsTheDestinationVoiceAtTheRoutedPitch)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Arp {
            input stream trig;
            output event noteOn;
            process { if (trig > 0.5) { emit noteOn (pitch: 72, velocity: 0.8) -> noteOn; } }
        }
        processor Voice {
            input event midi;
            output stream out;
            state float sounding;
            event midi (e: noteOn) { sounding = e.pitch; }
            event midi (e: noteOff) { sounding = 0.0; }
            process { out = sounding; }
        }
        graph G {
            input stream trig;
            output stream y;
            node arp = Arp;
            node voice = Voice;
            connection { trig -> arp.trig; arp.noteOn -> voice.midi; voice.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    std::vector<float> trig (64, 0.0f);
    trig[0] = 1.0f;

    std::vector<float> output (64, 0.0f);

    std::vector<yup::YdspInputBuffer> inputBuffers { yup::Span<const float> (trig.data(), 64) };
    std::vector<yup::YdspOutputBuffer> outputBuffers { yup::Span<float> (output.data(), 64) };

    EXPECT_EQ (yup::YdspProcessResult::ok, graph.process (yup::YdspProcessRequest { inputBuffers, outputBuffers, 64 }));

    for (int i = 0; i < 64; ++i)
        EXPECT_FLOAT_EQ (72.0f, output[static_cast<size_t> (i)]) << "at " << i;

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, EmitFieldsCanCallFunctionsThatEmit)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor Source {
            input stream trig;
            output event inner;
            output event outer;
            state float level = 0.5;
            func echo (): float { level += 0.25; emit noteOn (pitch: 72, velocity: 0.125) -> inner; return 2.0; }
            process { if (trig > 0.5) { emit noteOn (pitch: 60, velocity: level, bendSemitones: echo()) -> outer; } }
        }
        processor Sink {
            input event notes;
            output stream out;
            state float sum;
            event notes (e: noteOn) { sum = e.pitch + e.velocity + 100.0 * e.bendSemitones; }
            process { out = sum; }
        }
        graph G {
            input stream trig;
            output stream innerNote;
            output stream outerNote;
            node source = Source;
            node a = Sink;
            node b = Sink;
            connection { trig -> source.trig; source.inner -> a.notes; source.outer -> b.notes; a.out -> innerNote; b.out -> outerNote; }
        }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph) << compiler.getDiagnostics().toString();
    ASSERT_TRUE (graph->prepare (48000.0, 1).wasOk());

    const float trig[] { 1.0f };
    float innerNote[1] {};
    float outerNote[1] {};
    const float* inputs[] { trig };
    float* outputs[] { innerNote, outerNote };
    runProcess32 (*graph, inputs, outputs, 1);
    EXPECT_FLOAT_EQ (72.125f, innerNote[0]);
    EXPECT_FLOAT_EQ (260.5f, outerNote[0]);
}

TEST (YdspJitGraphTests, AnImportedProcessorsEmitStatementSurvivesTheImportClone)
{
    const auto tempDir = File::getSpecialLocation (File::tempDirectory)
                             .getChildFile ("yup_ydsp_import_emit_test");

    tempDir.deleteRecursively();
    tempDir.createDirectory();

    tempDir.getChildFile ("Arp.ydsp")
        .replaceWithText (R"YDSP(
            processor Arp {
                input stream trig;
                output event noteOn;
                process { if (trig > 0.5) { emit noteOn (pitch: 72, velocity: 0.8) -> noteOn; } }
            }
        )YDSP");

    const auto patch = R"YDSP(
        import Arp as arpLib;
        processor Voice {
            input event midi;
            output stream out;
            state float sounding;
            event midi (e: noteOn) { sounding = e.pitch; }
            process { out = sounding; }
        }
        graph G {
            input stream trig;
            output stream y;
            node arp = arpLib.Arp;
            node voice = Voice;
            connection { trig -> arp.trig; arp.noteOn -> voice.midi; voice.out -> y; }
        }
    )YDSP";

    YdspCompiler compiler;
    auto result = compiler.compile (patch, tempDir.getChildFile ("Patch.ydsp").getFullPathName());
    ASSERT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();

    auto graphOwner = std::move (result).getValue();
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    std::vector<float> trig (64, 0.0f);
    trig[0] = 1.0f;

    std::vector<float> output (64, 0.0f);

    std::vector<yup::YdspInputBuffer> inputBuffers { yup::Span<const float> (trig.data(), 64) };
    std::vector<yup::YdspOutputBuffer> outputBuffers { yup::Span<float> (output.data(), 64) };

    EXPECT_EQ (yup::YdspProcessResult::ok, graph.process (yup::YdspProcessRequest { inputBuffers, outputBuffers, 64 }));

    for (int i = 0; i < 64; ++i)
        EXPECT_FLOAT_EQ (72.0f, output[static_cast<size_t> (i)]) << "at " << i;

    dumpAsmOnFailure (graph);

    tempDir.deleteRecursively();
}

TEST (YdspJitGraphTests, MidiOnlyNodeReceivesEveryHeldNoteWithoutSyntheticStealingReleases)
{
    // Before dispatchEventToNode()'s isMidiOnly bypass, a zero-stream
    // event-driven node still went through the ordinary voiceCount=1 slot
    // allocator: holding a second note while a first was still down stole
    // slot 0 and synthesized a noteOff for the still-held first note. A node
    // that manages its own polyphony (an arpeggiator's held-note table) must
    // see every noteOn/noteOff exactly once, verbatim, with no synthetic
    // releases injected by voice stealing.
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Collector {
            input event midi;
            output parameter float noteOffs;
            state float count;
            event midi (e: noteOn) { }
            event midi (e: noteOff) { count = count + 1.0; }
            process { noteOffs = count; }
        }
        graph G {
            input event midi;
            node c = Collector;
            connection { midi -> c.midi; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    yup::MidiBuffer midiA;
    midiA.addEvent (yup::MidiMessage::noteOn (1, 60, static_cast<uint8> (100)), 0);
    runProcess (graph, nullptr, 0, nullptr, 0, 64, &midiA);

    EXPECT_NEAR (0.0f, graph.getOutputValue ("c.noteOffs"), 1e-6f);

    // Note 60 is still held: a second note-on must not evict it.
    yup::MidiBuffer midiB;
    midiB.addEvent (yup::MidiMessage::noteOn (1, 64, static_cast<uint8> (100)), 0);
    runProcess (graph, nullptr, 0, nullptr, 0, 64, &midiB);

    EXPECT_NEAR (0.0f, graph.getOutputValue ("c.noteOffs"), 1e-6f);

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, ForwardedNoteIdsSeparateUnisonsAndAnonymousExpressionStillBroadcasts)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor Relay {
            input event notes;
            output event bus;
            event notes (e: noteOn) { emit noteOn (pitch: e.pitch, velocity: e.velocity, noteId: e.noteId) -> bus; }
            event notes (e: noteOff) { emit noteOff (noteId: e.noteId) -> bus; }
            event notes (e: pressure) { emit pressure (pressure: e.pressure, noteId: e.noteId) -> bus; }
            event notes (e: pitchBend) { emit pitchBend (bendSemitones: e.bendSemitones, noteId: e.noteId) -> bus; }
            event notes (e: slide) { emit slide (slide: e.slide) -> bus; }
            process {}
        }
        processor Voice {
            input event notes;
            output stream out;
            state float level;
            state int owner;
            event notes (e: noteOn) { owner = e.noteId; level = e.velocity; }
            event notes (e: noteOff) { if (owner == e.noteId) { level = 0.0; } }
            event notes (e: pressure) { level = level + e.pressure; }
            event notes (e: pitchBend) { level = level + e.bendSemitones; }
            event notes (e: slide) { level = level + e.slide; }
            process { out = level; }
        }
        graph G {
            input event notes;
            output stream y;
            node relay = Relay;
            node v = Voice[2];
            connection { notes -> relay.notes; relay.bus -> v.notes; v.out -> y; }
        }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph);
    ASSERT_TRUE (graph->prepare (44100.0, 8).wasOk());

    const YdspNoteEvent notes[] {
        { YdspEventShape::noteOn, 0, 0, 1, 0, 60.0f, 0.25f },
        { YdspEventShape::noteOn, 0, 1, 65537, 0, 60.0f, 0.5f },
        { YdspEventShape::pressure, 0, 2, 65537, 0, 0, 0, 0, 0.5f },
        { YdspEventShape::pitchBend, 0, 3, 1, 0, 0, 0, 2.0f },
        { YdspEventShape::slide, 0, 4, 1, 0, 0, 0, 0, 0, 0.25f },
        { YdspEventShape::noteOff, 0, 5, 65537 },
        { YdspEventShape::pressure, 0, 6, 65537, 0, 0, 0, 0, 1.0f },
        { YdspEventShape::noteOff, 0, 7, 1 }
    };
    std::array<float, 8> samples {};
    YdspOutputBuffer outputs[] { Span<float> (samples) };
    YdspProcessRequest request { {}, outputs, 8 };
    request.noteEvents = notes;
    ASSERT_EQ (YdspProcessResult::ok, graph->process (request));
    EXPECT_EQ ((std::array<float, 8> { 0.25f, 0.75f, 1.25f, 3.25f, 3.75f, 2.5f, 2.5f, 0.0f }), samples);
    EXPECT_EQ (1u, graph->getDroppedEventCount());
}

TEST (YdspJitGraphTests, IdentifiedNotesValidateBeforeAllocationAndPreserveTheStolenIdentity)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor Voice {
            input event notes;
            output stream out;
            state float level;
            event notes (e: noteOn) { level = level + 1.0; }
            event notes (e: noteOff) {
                if (e.noteId == 42 && e.channel == 3) { level = e.pitch; }
                else { level = 0.0; }
            }
            process { out = level; }
        }
        graph G { node v = Voice; input v.notes; output v.out; }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph);
    ASSERT_TRUE (graph->prepare (44100.0, 5).wasOk());
    YdspNoteEvent notes[] {
        { YdspEventShape::noteOn, 0, 1, 42, 3, 60.5f },
        { YdspEventShape::noteOn, 0, 2, 43, 0, 60.5f },
        { YdspEventShape::noteOff, 0, 3, 42 },
        { YdspEventShape::noteOff, 0, 4, 43 }
    };
    std::array<float, 5> samples {};
    YdspOutputBuffer outputs[] { Span<float> (samples) };
    YdspProcessRequest request { {}, outputs, 5 };
    request.noteEvents = notes;
    for (int invalid : { -1, 0, 5 })
    {
        notes[1].sampleOffset = invalid;
        EXPECT_EQ (YdspProcessResult::invalidArgument, graph->process (request));
    }
    notes[1].sampleOffset = 2;
    notes[1].noteId = 0;
    EXPECT_EQ (YdspProcessResult::invalidArgument, graph->process (request));
    notes[1].noteId = 43;
    ASSERT_EQ (YdspProcessResult::ok, graph->process (request));
    EXPECT_EQ ((std::array<float, 5> { 0.0f, 1.0f, 61.5f, 61.5f, 0.0f }), samples);
}

TEST (YdspJitGraphTests, TwoSourceNodesRoutingTheSamePitchDoNotCollideOnOneVoiceBank)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor ArpA {
            input stream trig;
            output event noteOn;
            output event noteOff;
            process {
                if (trig > 0.5) { emit noteOn (pitch: 60, velocity: 0.1) -> noteOn; }
                if (trig < -0.5) { emit noteOff (pitch: 60, velocity: 0.1) -> noteOff; }
            }
        }
        processor ArpB {
            input stream trig;
            output event noteOn;
            output event noteOff;
            process {
                if (trig > 0.5) { emit noteOn (pitch: 60, velocity: 0.2) -> noteOn; }
                if (trig < -0.5) { emit noteOff (pitch: 60, velocity: 0.2) -> noteOff; }
            }
        }
        processor Voice {
            input event midi;
            output stream out;
            state float sounding;
            event midi (e: noteOn) { sounding = e.pitch + e.velocity; }
            event midi (e: noteOff) { sounding = 0.0; }
            process { out = sounding; }
        }
        graph G {
            input stream trigA;
            input stream trigB;
            output stream y;
            node arpA = ArpA;
            node arpB = ArpB;
            node voice = Voice[4] [[ mode: poly, stealing: oldest ]];
            connection {
                trigA -> arpA.trig;
                trigB -> arpB.trig;
                arpA.noteOn -> voice.midi;
                arpA.noteOff -> voice.midi;
                arpB.noteOn -> voice.midi;
                arpB.noteOff -> voice.midi;
                voice.out -> y;
            }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    std::vector<float> trigAOn (64, 0.0f);
    trigAOn[0] = 1.0f;
    std::vector<float> trigBOn (64, 0.0f);
    trigBOn[0] = 1.0f;

    std::vector<float> outputBlock1 (64, 0.0f);

    std::vector<yup::YdspInputBuffer> inBuf1 {
        yup::Span<const float> (trigAOn.data(), 64),
        yup::Span<const float> (trigBOn.data(), 64)
    };
    std::vector<yup::YdspOutputBuffer> outBuf1 { yup::Span<float> (outputBlock1.data(), 64) };

    EXPECT_EQ (yup::YdspProcessResult::ok, graph.process (yup::YdspProcessRequest { inBuf1, outBuf1, 64 }));

    for (int i = 0; i < 64; ++i)
        EXPECT_NEAR (120.3f, outputBlock1[static_cast<size_t> (i)], 1e-3f) << "block 1 at " << i;

    std::vector<float> trigAOff (64, 0.0f);
    std::vector<float> trigBOff (64, 0.0f);
    trigBOff[0] = -1.0f;

    std::vector<float> outputBlock2 (64, 0.0f);

    std::vector<yup::YdspInputBuffer> inBuf2 {
        yup::Span<const float> (trigAOff.data(), 64),
        yup::Span<const float> (trigBOff.data(), 64)
    };
    std::vector<yup::YdspOutputBuffer> outBuf2 { yup::Span<float> (outputBlock2.data(), 64) };

    EXPECT_EQ (yup::YdspProcessResult::ok, graph.process (yup::YdspProcessRequest { inBuf2, outBuf2, 64 }));

    for (int i = 0; i < 64; ++i)
        EXPECT_NEAR (60.1f, outputBlock2[static_cast<size_t> (i)], 1e-3f) << "block 2 at " << i;

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, LatencyAnnotatedEmitterDelaysTheRoutedEventByItsDeclaredLatency)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Source [[ latency: 8 ]] {
            input stream trig;
            output event noteOn;
            process { if (trig > 0.5) { emit noteOn (pitch: 72, velocity: 0.8) -> noteOn; } }
        }
        processor Voice {
            input event midi;
            output stream out;
            state float sounding;
            event midi (e: noteOn) { sounding = e.pitch; }
            process { out = sounding; }
        }
        graph G {
            input stream trig;
            output stream y;
            node src = Source;
            node voice = Voice;
            connection { trig -> src.trig; src.noteOn -> voice.midi; voice.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    std::vector<float> trig (64, 0.0f);
    trig[0] = 1.0f;

    std::vector<float> output (64, 0.0f);

    std::vector<yup::YdspInputBuffer> inputBuffers { yup::Span<const float> (trig.data(), 64) };
    std::vector<yup::YdspOutputBuffer> outputBuffers { yup::Span<float> (output.data(), 64) };

    EXPECT_EQ (yup::YdspProcessResult::ok, graph.process (yup::YdspProcessRequest { inputBuffers, outputBuffers, 64 }));

    for (int i = 0; i < 8; ++i)
        EXPECT_FLOAT_EQ (0.0f, output[static_cast<size_t> (i)]) << "before compensated onset at " << i;

    for (int i = 8; i < 64; ++i)
        EXPECT_FLOAT_EQ (72.0f, output[static_cast<size_t> (i)]) << "after compensated onset at " << i;

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, ACompensatedEventStraddlingTheBlockBoundaryCarriesToTheNextBlock)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Source [[ latency: 100 ]] {
            input stream trig;
            output event noteOn;
            process { if (trig > 0.5) { emit noteOn (pitch: 72, velocity: 0.8) -> noteOn; } }
        }
        processor Voice {
            input event midi;
            output stream out;
            state float sounding;
            event midi (e: noteOn) { sounding = e.pitch; }
            process { out = sounding; }
        }
        graph G {
            input stream trig;
            output stream y;
            node src = Source;
            node voice = Voice;
            connection { trig -> src.trig; src.noteOn -> voice.midi; voice.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    std::vector<float> trigOn (64, 0.0f);
    trigOn[0] = 1.0f;
    std::vector<float> trigOff (64, 0.0f);

    std::vector<float> outputBlock1 (64, 0.0f);
    std::vector<float> outputBlock2 (64, 0.0f);

    std::vector<yup::YdspInputBuffer> inBuf1 { yup::Span<const float> (trigOn.data(), 64) };
    std::vector<yup::YdspOutputBuffer> outBuf1 { yup::Span<float> (outputBlock1.data(), 64) };

    EXPECT_EQ (yup::YdspProcessResult::ok, graph.process (yup::YdspProcessRequest { inBuf1, outBuf1, 64 }));

    for (int i = 0; i < 64; ++i)
        EXPECT_FLOAT_EQ (0.0f, outputBlock1[static_cast<size_t> (i)]) << "block 1 at " << i;

    std::vector<yup::YdspInputBuffer> inBuf2 { yup::Span<const float> (trigOff.data(), 64) };
    std::vector<yup::YdspOutputBuffer> outBuf2 { yup::Span<float> (outputBlock2.data(), 64) };

    EXPECT_EQ (yup::YdspProcessResult::ok, graph.process (yup::YdspProcessRequest { inBuf2, outBuf2, 64 }));

    for (int i = 0; i < 36; ++i)
        EXPECT_FLOAT_EQ (0.0f, outputBlock2[static_cast<size_t> (i)]) << "block 2 before carried onset at " << i;

    for (int i = 36; i < 64; ++i)
        EXPECT_FLOAT_EQ (72.0f, outputBlock2[static_cast<size_t> (i)]) << "block 2 after carried onset at " << i;

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, ACompensatedCarriedEventSurvivesASmallerNextBlock)
{
    // The carried record is unwound against the *next* block's start when it
    // is stored, not against the current block's size when it is delivered -
    // so a 64-sample block followed by a 32-sample block still lands the event
    // at its exact sample. A latency-80 emission at sample 0 is due at global
    // sample 80 = 64 (end of block 1) + 16 into block 2.
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Source [[ latency: 80 ]] {
            input stream trig;
            output event noteOn;
            process { if (trig > 0.5) { emit noteOn (pitch: 72, velocity: 0.8) -> noteOn; } }
        }
        processor Voice {
            input event midi;
            output stream out;
            state float sounding;
            event midi (e: noteOn) { sounding = e.pitch; }
            process { out = sounding; }
        }
        graph G {
            input stream trig;
            output stream y;
            node src = Source;
            node voice = Voice;
            connection { trig -> src.trig; src.noteOn -> voice.midi; voice.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    std::vector<float> trigOn (64, 0.0f);
    trigOn[0] = 1.0f;
    std::vector<float> trigOff (32, 0.0f);

    std::vector<float> outputBlock1 (64, 0.0f);
    std::vector<float> outputBlock2 (32, 0.0f);

    std::vector<yup::YdspInputBuffer> inBuf1 { yup::Span<const float> (trigOn.data(), 64) };
    std::vector<yup::YdspOutputBuffer> outBuf1 { yup::Span<float> (outputBlock1.data(), 64) };

    EXPECT_EQ (yup::YdspProcessResult::ok, graph.process (yup::YdspProcessRequest { inBuf1, outBuf1, 64 }));

    for (int i = 0; i < 64; ++i)
        EXPECT_FLOAT_EQ (0.0f, outputBlock1[static_cast<size_t> (i)]) << "block 1 at " << i;

    std::vector<yup::YdspInputBuffer> inBuf2 { yup::Span<const float> (trigOff.data(), 32) };
    std::vector<yup::YdspOutputBuffer> outBuf2 { yup::Span<float> (outputBlock2.data(), 32) };

    EXPECT_EQ (yup::YdspProcessResult::ok, graph.process (yup::YdspProcessRequest { inBuf2, outBuf2, 32 }));

    for (int i = 0; i < 16; ++i)
        EXPECT_FLOAT_EQ (0.0f, outputBlock2[static_cast<size_t> (i)]) << "block 2 before carried onset at " << i;

    for (int i = 16; i < 32; ++i)
        EXPECT_FLOAT_EQ (72.0f, outputBlock2[static_cast<size_t> (i)]) << "block 2 after carried onset at " << i;

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, FeedbackVoicesEachStartFromTheirOwnScratch)
{
    // Each awake voice renders into the shared scratch and sums into the mix;
    // a voice whose process reads its own output (`out = out + 1.0`) must start
    // from its own zeroed scratch, not from the previous voice's samples. With
    // two held notes the mix is exactly 2.0 per sample - the previous voice's
    // leftover would make the second voice count 2.0 and the mix 3.0.
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Tick {
            output stream out;
            input event midi;
            state int active [[ role: voiceActivity ]];
            event midi (e: noteOn) { active = 1; }
            event midi (e: noteOff) { active = 0; }
            process { out = out + 1.0; }
        }
        graph G {
            input event midi;
            output stream y;
            node voices = Tick[2];
            connection { midi -> voices.midi; voices.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    std::vector<float> output (64, 0.0f);
    float* outPtrs[] = { output.data() };

    // Two held notes: two awake voices, each contributing 1.0 per sample.
    const auto midi = makeNoteBuffer ({ { 0, 60, 1.0f }, { 0, 64, 1.0f } });
    runProcess (graph, nullptr, 0, outPtrs, 1, 64, &midi);

    for (int i = 0; i < 64; ++i)
        EXPECT_FLOAT_EQ (2.0f, output[static_cast<size_t> (i)]) << "two held notes at " << i;

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, CarryQueueOverflowIncrementsTheDroppedOutputEventCounter)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Source [[ latency: 2000 ]] {
            input stream trig;
            output event noteOn;
            process { if (trig > 0.5) { emit noteOn (pitch: 60, velocity: 0.8) -> noteOn; } }
        }
        processor Sink { input event midi; output stream out; process { out = 0.0; } }
        graph G {
            input stream trig;
            output stream y;
            node src = Source;
            node s1 = Sink;
            node s2 = Sink;
            connection { trig -> src.trig; src.noteOn -> s1.midi; src.noteOn -> s2.midi; s1.out -> y; s2.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64, 64, 32, 1);

    const auto before = graph.getDroppedOutputEventCount();

    std::vector<float> trig (64, 0.0f);
    trig[0] = 1.0f;

    std::vector<float> output (64, 0.0f);

    std::vector<yup::YdspInputBuffer> inputBuffers { yup::Span<const float> (trig.data(), 64) };
    std::vector<yup::YdspOutputBuffer> outputBuffers { yup::Span<float> (output.data(), 64) };

    EXPECT_EQ (yup::YdspProcessResult::ok, graph.process (yup::YdspProcessRequest { inputBuffers, outputBuffers, 64 }));

    EXPECT_EQ (before + 1, graph.getDroppedOutputEventCount());

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, RoutedNoteOnReachesTheHostMidiOutBuffer)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Arp {
            input stream trig;
            output event noteOn;
            process { if (trig > 0.5) { emit noteOn (pitch: 64, velocity: 0.5, channel: 3) -> noteOn; } }
        }
        processor Silence {
            output stream out;
            process { out = 0.0; }
        }
        graph G {
            input stream trig;
            output stream y;
            output event noteOn;
            node arp = Arp;
            node sil = Silence;
            connection { trig -> arp.trig; arp.noteOn -> noteOn; sil.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    std::vector<float> trig (64, 0.0f);
    trig[0] = 1.0f;

    std::vector<float> output (64, 0.0f);

    std::vector<yup::YdspInputBuffer> inputBuffers { yup::Span<const float> (trig.data(), 64) };
    std::vector<yup::YdspOutputBuffer> outputBuffers { yup::Span<float> (output.data(), 64) };

    yup::MidiBuffer midiOut;

    EXPECT_EQ (yup::YdspProcessResult::ok, graph.process (yup::YdspProcessRequest { inputBuffers, outputBuffers, 64, {}, {}, &midiOut }));

    ASSERT_FALSE (midiOut.isEmpty());

    int numEvents = 0;

    for (const yup::MidiMessageMetadata metadata : midiOut)
    {
        const auto message = metadata.getMessage();

        EXPECT_EQ (0, metadata.samplePosition);
        EXPECT_TRUE (message.isNoteOn());
        EXPECT_EQ (64, message.getNoteNumber());
        EXPECT_EQ (4, message.getChannel());
        EXPECT_NEAR (0.5f, message.getFloatVelocity(), 1.0f / 127.0f);

        ++numEvents;
    }

    EXPECT_EQ (1, numEvents);

    dumpAsmOnFailure (graph);
}


TEST (YdspJitGraphTests, ProcessOverMaxBlockSizeReportsBlockTooLarge)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor P { input stream in; output stream out; process { out = in * 0.5; } }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    // A 65-sample request must be reported, not silently truncated to 64.
    std::vector<float> input (65, 0.5f);
    std::vector<float> output (65, 0.0f);

    std::vector<yup::YdspInputBuffer> inBuf { yup::Span<const float> (input.data(), 65) };
    std::vector<yup::YdspOutputBuffer> outBuf { yup::Span<float> (output.data(), 65) };

    EXPECT_EQ (yup::YdspProcessResult::blockTooLarge, graph.process (yup::YdspProcessRequest { inBuf, outBuf, 65 }));

    // The graph is untouched: a legal block still processes.
    std::vector<float> smallOut (64, 0.0f);
    std::vector<yup::YdspOutputBuffer> smallBuf { yup::Span<float> (smallOut.data(), 64) };

    EXPECT_EQ (yup::YdspProcessResult::ok, graph.process (yup::YdspProcessRequest { inBuf, outBuf, 64 }));

    dumpAsmOnFailure (graph);
}

TEST (YdspJitGraphTests, ResetClearsTheDroppedEventCounters)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Source [[ latency: 2000 ]] {
            input stream trig;
            output event noteOn;
            process { if (trig > 0.5) { emit noteOn (pitch: 60, velocity: 0.8) -> noteOn; } }
        }
        processor Sink { input event midi; output stream out; process { out = 0.0; } }
        graph G {
            input stream trig;
            output stream y;
            node src = Source;
            node s1 = Sink;
            node s2 = Sink;
            connection { trig -> src.trig; src.noteOn -> s1.midi; src.noteOn -> s2.midi; s1.out -> y; s2.out -> y; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64, 64, 32, 1);

    std::vector<float> trig (64, 0.0f);
    trig[0] = 1.0f;

    std::vector<float> output (64, 0.0f);

    std::vector<yup::YdspInputBuffer> inputBuffers { yup::Span<const float> (trig.data(), 64) };
    std::vector<yup::YdspOutputBuffer> outputBuffers { yup::Span<float> (output.data(), 64) };

    EXPECT_EQ (yup::YdspProcessResult::ok, graph.process (yup::YdspProcessRequest { inputBuffers, outputBuffers, 64 }));
    EXPECT_GT (graph.getDroppedOutputEventCount(), 0u);

    // reset() must clear the counters, not leave them monotonically growing.
    graph.reset();
    EXPECT_EQ (0u, graph.getDroppedEventCount());
    EXPECT_EQ (0u, graph.getDroppedOutputEventCount());

    dumpAsmOnFailure (graph);
}

class YdspRuntimeSchedulingTests : public ::testing::Test
{
protected:
    YdspCompiler compiler;
    std::array<float, 64> input {};
    std::array<float, 64> output {};

    std::unique_ptr<YdspAudioGraph> makeSnapshotGraph()
    {
        return compilePatch (R"YDSP(
            processor Values {
                input parameter float gain = 1.0;
                input parameter float64 precise = 2.0;
                input parameter int64 counter = 3;
                output parameter float meter;
                output parameter float64 preciseMeter;
                output parameter int64 counterMeter;
                output stream out;
                process {
                    out = gain;
                    meter = gain;
                    preciseMeter = precise;
                    counterMeter = counter;
                }
            }
            graph G {
                output stream y;
                node v = Values;
                connection { v.out -> y; }
            }
        )YDSP", compiler);
    }

    std::unique_ptr<YdspAudioGraph> makeDelayedGraph (int latency, bool toHost = false)
    {
        auto source = String ("processor Source [[ latency: ") + String (latency) + R"YDSP( ]] {
            input stream trig;
            output event notes;
        )YDSP";
        if (toHost)
            source += "output stream silent;";
        source += "process {";
        if (toHost)
            source += "silent = 0.0;";
        source += R"YDSP(
            if (trig > 0.5) { emit noteOn (pitch: 72, velocity: 0.8) -> notes; }
            if (trig > 1.5) { emit noteOn (pitch: 73, velocity: 0.8) -> notes; }
        } }
        )YDSP";
        if (toHost)
        {
            source += R"YDSP(
                graph G {
                    input stream trig; output stream y; output event notes;
                    node src = Source;
                    connection { trig -> src.trig; src.notes -> notes; src.silent -> y; }
                }
            )YDSP";
        }
        else
        {
            source += R"YDSP(
                processor Voice {
                    input event midi; output stream out; state float sounding;
                    event midi (e: noteOn) { sounding = sounding + 1.0; }
                    process { out = sounding; }
                }
                graph G {
                    input stream trig; output stream y;
                    node src = Source; node voice = Voice;
                    connection { trig -> src.trig; src.notes -> voice.midi; voice.out -> y; }
                }
            )YDSP";
        }
        return compilePatch (source, compiler);
    }

    YdspProcessResult process (YdspAudioGraph& graph, int size = 64, MidiBuffer* midiOut = nullptr)
    {
        const YdspInputBuffer in[] { Span<const float> (input.data(), static_cast<size_t> (size)) };
        YdspOutputBuffer out[] { Span<float> (output.data(), static_cast<size_t> (size)) };
        return graph.process (yup::YdspProcessRequest {
            Span<const YdspInputBuffer> (in, static_cast<size_t> (graph.getInputStreamCount())),
            Span<YdspOutputBuffer> (out, static_cast<size_t> (graph.getOutputStreamCount())),
            size,
            {},
            {},
            midiOut
        });
    }
};

TEST_F (YdspRuntimeSchedulingTests, GettersDoNotConsumeUpdatesAndSnapshotsPreserveAllTypes)
{
    auto graphOwner = makeSnapshotGraph();
    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;

    graph.prepare (48000.0, 64);

    const auto gain = graph.getParameterSlot ("v.gain");
    const auto precise = graph.getParameterSlot ("v.precise");
    const auto counter = graph.getParameterSlot ("v.counter");
    const auto meter = graph.getOutputValueSlot ("v.meter");
    EXPECT_FLOAT_EQ (1.0f, graph.getParameterBySlot (gain));
    EXPECT_FLOAT_EQ (0.0f, graph.getOutputValueBySlot (meter));
    graph.setParameterBySlot (gain, 4.0f);
    graph.setDoubleParameterBySlot (precise, 1.00000000000001);
    graph.setIntParameterBySlot (counter, 9007199254740993LL);
    EXPECT_FLOAT_EQ (1.0f, graph.getParameter ("v.gain"));
    EXPECT_DOUBLE_EQ (2.0, graph.getDoubleParameterBySlot (precise));
    EXPECT_EQ (3, graph.getIntParameterBySlot (counter));
    ASSERT_EQ (YdspProcessResult::ok, process (graph, 0));
    EXPECT_FLOAT_EQ (1.0f, graph.getParameterBySlot (gain));
    ASSERT_EQ (YdspProcessResult::ok, process (graph));
    EXPECT_FLOAT_EQ (4.0f, graph.getParameterBySlot (gain));
    EXPECT_FLOAT_EQ (4.0f, graph.getOutputValueBySlot (meter));
    EXPECT_DOUBLE_EQ (1.00000000000001, graph.getDoubleParameter ("v.precise"));
    EXPECT_DOUBLE_EQ (1.00000000000001, graph.getDoubleOutputValueBySlot (graph.getOutputValueSlot ("v.preciseMeter")));
    EXPECT_EQ (9007199254740993LL, graph.getIntOutputValueBySlot (graph.getOutputValueSlot ("v.counterMeter")));
    EXPECT_EQ (-1, graph.getOutputValueSlot ("missing"));
    EXPECT_FLOAT_EQ (0.0f, graph.getParameterBySlot (-1));
    EXPECT_FLOAT_EQ (0.0f, graph.getParameterBySlot (precise));
    EXPECT_DOUBLE_EQ (0.0, graph.getDoubleOutputValueBySlot (meter));
    EXPECT_EQ (0, graph.getIntOutputValueBySlot (999));
}

TEST_F (YdspRuntimeSchedulingTests, ReadingSnapshotsDoesNotCreateASecondQueueConsumer)
{
    auto graphOwner = makeSnapshotGraph();
    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;

    graph.prepare (48000.0, 64);

    const auto gain = graph.getParameterSlot ("v.gain");
    for (int i = 0; i < 256; ++i)
    {
        graph.setParameterBySlot (gain, static_cast<float> (i));
        EXPECT_FLOAT_EQ (1.0f, graph.getParameterBySlot (gain));
    }
    EXPECT_EQ (128u, graph.getDroppedEventCount());
    ASSERT_EQ (YdspProcessResult::ok, process (graph));
    EXPECT_FLOAT_EQ (127.0f, graph.getParameterBySlot (gain));
    graph.setParameterBySlot (gain, 512.0f);
    ASSERT_EQ (YdspProcessResult::ok, process (graph));
    EXPECT_FLOAT_EQ (512.0f, graph.getOutputValue ("v.meter"));
}

#if ! YUP_WASM
TEST_F (YdspRuntimeSchedulingTests, ConcurrentControlReadsAndWritesWithAudioProcessing)
{
    auto graphOwner = makeSnapshotGraph();
    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;

    graph.prepare (48000.0, 64);

    const auto gain = graph.getParameterSlot ("v.gain");
    const auto meter = graph.getOutputValueSlot ("v.meter");
    std::atomic<bool> start { false };
    std::thread control ([&]
    {
        while (! start.load (std::memory_order_acquire))
            std::this_thread::yield();
        for (int i = 0; i < 4096; ++i)
        {
            graph.setParameterBySlot (gain, static_cast<float> (i));
            const auto parameter = graph.getParameterBySlot (gain);
            const auto level = graph.getOutputValueBySlot (meter);
            EXPECT_GE (parameter, 0.0f);
            EXPECT_LE (parameter, 4095.0f);
            EXPECT_GE (level, 0.0f);
            EXPECT_LE (level, 4095.0f);
        }
    });
    start.store (true, std::memory_order_release);
    for (int i = 0; i < 1024; ++i)
        EXPECT_EQ (YdspProcessResult::ok, process (graph));
    control.join();
    EXPECT_EQ (YdspProcessResult::ok, process (graph));
}
#endif

TEST_F (YdspRuntimeSchedulingTests, DelayedEventsSurviveSeveralVariableSizedBlocks)
{
    auto graphOwner = makeDelayedGraph (200);
    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    auto hostGraphOwner = makeDelayedGraph (200, true);
    ASSERT_TRUE (hostGraphOwner != nullptr);
    auto& hostGraph = *hostGraphOwner;
    graph.prepare (48000.0, 64);
    hostGraph.prepare (48000.0, 64);
    input[0] = 2.0f;
    input[1] = 1.0f;
    int start = 0;
    for (const int size : { 64, 32, 64, 32, 16, 64 })
    {
        MidiBuffer midi;
        ASSERT_EQ (YdspProcessResult::ok, process (graph, size));
        for (int i = 0; i < size; ++i)
            EXPECT_FLOAT_EQ (start + i < 200 ? 0.0f : (start + i == 200 ? 2.0f : 3.0f), output[static_cast<size_t> (i)]);
        ASSERT_EQ (YdspProcessResult::ok, process (hostGraph, size, &midi));
        EXPECT_EQ (start == 192 ? 3 : 0, midi.getNumEvents());
        int eventIndex = 0;
        for (const auto metadata : midi)
        {
            EXPECT_EQ ((eventIndex < 2 ? 200 : 201) - start, metadata.samplePosition);
            EXPECT_EQ (eventIndex == 1 ? 73 : 72, metadata.getMessage().getNoteNumber());
            ++eventIndex;
        }
        input.fill (0.0f);
        start += size;
    }
}

TEST_F (YdspRuntimeSchedulingTests, PatchDelaysFollowHostFramesAndPreserveOrderAcrossBlocks)
{
    auto graph = compilePatch (R"YDSP(
        processor Source {
            input stream trig; output event notes;
            process {
                if (trig > 0.0) {
                    emit noteOn (pitch: 60, velocity: 0.8) -> notes after int32 (trig);
                    emit noteOn (pitch: 61, velocity: 0.8) -> notes after 2;
                    emit noteOn (pitch: 62, velocity: 0.8) -> notes;
                }
            }
        }
        processor Echo {
            input event notes; output event bus; output stream out;
            state float last;
            event notes (e: noteOn) {
                last = e.pitch;
                emit noteOn (pitch: e.pitch, velocity: e.velocity) -> bus after 1;
            }
            process { out = last; }
        }
        graph G {
            input stream x; output stream y; output event bus;
            node s = Source; node e = Echo;
            connection { x -> s.trig; s.notes -> e.notes; e.out -> y; e.bus -> bus; }
        }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph);
    ASSERT_TRUE (graph->prepare (48000.0, 64).wasOk());
    MidiBuffer midi;
    input[1] = 7.0f;
    ASSERT_EQ (YdspProcessResult::ok, process (*graph, 4, &midi));
    EXPECT_FLOAT_EQ (0.0f, output[0]);
    EXPECT_FLOAT_EQ (62.0f, output[1]);
    EXPECT_FLOAT_EQ (61.0f, output[3]);
    ASSERT_EQ (1, midi.getNumEvents());
    EXPECT_EQ (2, (*midi.begin()).samplePosition);
    input.fill (0.0f);
    midi.clear();
    ASSERT_EQ (YdspProcessResult::ok, process (*graph, 4, &midi));
    ASSERT_EQ (1, midi.getNumEvents());
    EXPECT_EQ (0, (*midi.begin()).samplePosition);
    EXPECT_EQ (61, (*midi.begin()).getMessage().getNoteNumber());
    input[0] = 2.0f;
    midi.clear();
    ASSERT_EQ (YdspProcessResult::ok, process (*graph, 5, &midi));
    ASSERT_EQ (4, midi.getNumEvents());
    const int notes[] { 60, 62, 60, 61 };
    int i = 0;
    for (const auto event : midi)
    {
        EXPECT_EQ (i < 2 ? 1 : 3, event.samplePosition);
        EXPECT_EQ (notes[i++], event.getMessage().getNoteNumber());
    }
}

TEST_F (YdspRuntimeSchedulingTests, PatchCancellationFreesPendingSlotsAndResetDiscardsDelays)
{
    auto graph = compilePatch (R"YDSP(
        processor Source {
            input stream trig; output event notes; output stream out;
            process {
                out = 0.0;
                if (trig == -1.0) { cancel notes; }
                if (trig != 0.0 && trig != -1.0) {
                    emit noteOn (pitch: 60, velocity: 0.8) -> notes after int32 (trig);
                }
            }
        }
        graph G {
            input stream x; output stream y; output event notes;
            node s = Source;
            connection { x -> s.trig; s.notes -> notes; s.out -> y; }
        }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph);
    ASSERT_TRUE (graph->prepare (48000.0, 64, 64, 32, 2).wasOk());
    MidiBuffer midi;
    input[0] = input[1] = 10.0f;
    ASSERT_EQ (YdspProcessResult::ok, process (*graph, 3, &midi));
    input[0] = 1.0f;
    input[1] = -1.0f;
    ASSERT_EQ (YdspProcessResult::ok, process (*graph, 3, &midi));
    EXPECT_EQ (1u, graph->getDroppedOutputEventCount());
    input[0] = -2.0f;
    input[1] = 7.0f;
    ASSERT_EQ (YdspProcessResult::ok, process (*graph, 6, &midi));
    EXPECT_TRUE (midi.isEmpty());
    EXPECT_EQ (2u, graph->getDroppedOutputEventCount());
    graph->reset();
    input.fill (0.0f);
    ASSERT_EQ (YdspProcessResult::ok, process (*graph, 6, &midi));
    EXPECT_TRUE (midi.isEmpty());
    EXPECT_EQ (0u, graph->getDroppedOutputEventCount());

    input[0] = 2.0f;
    input[1] = -1.0f;
    ASSERT_EQ (YdspProcessResult::ok, process (*graph, 3, &midi));
    EXPECT_TRUE (midi.isEmpty());
    input[0] = 1.0f;
    ASSERT_EQ (YdspProcessResult::ok, process (*graph, 3, &midi));
    ASSERT_EQ (1, midi.getNumEvents());
    EXPECT_EQ (1, (*midi.begin()).samplePosition);

    midi.clear();
    input.fill (0.0f);
    input[0] = 4.0f;
    ASSERT_EQ (YdspProcessResult::ok, process (*graph, 3, &midi));
    ASSERT_TRUE (graph->prepare (48000.0, 64, 64, 32, 2).wasOk());
    input.fill (0.0f);
    ASSERT_EQ (YdspProcessResult::ok, process (*graph, 3, &midi));
    EXPECT_TRUE (midi.isEmpty());
}

TEST_F (YdspRuntimeSchedulingTests, ExactBoundaryEventsUseOffsetZeroOfTheFollowingBlock)
{
    auto graphOwner = makeDelayedGraph (128);
    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    auto hostGraphOwner = makeDelayedGraph (128, true);
    ASSERT_TRUE (hostGraphOwner != nullptr);
    auto& hostGraph = *hostGraphOwner;
    graph.prepare (48000.0, 64);
    hostGraph.prepare (48000.0, 64);
    input[0] = 1.0f;
    for (int block = 0; block < 3; ++block)
    {
        MidiBuffer midi;
        ASSERT_EQ (YdspProcessResult::ok, process (graph, 64));
        for (const float sample : output)
            EXPECT_FLOAT_EQ (block == 2 ? 1.0f : 0.0f, sample);
        ASSERT_EQ (YdspProcessResult::ok, process (hostGraph, 64, &midi));
        EXPECT_EQ (block == 2 ? 1 : 0, midi.getNumEvents());
        for (const auto metadata : midi)
            EXPECT_EQ (0, metadata.samplePosition);
        input.fill (0.0f);
    }
}

TEST_F (YdspRuntimeSchedulingTests, ResetDiscardsLongDelayedEvents)
{
    auto graphOwner = makeDelayedGraph (200);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (48000.0, 64);
    input[0] = 1.0f;
    ASSERT_EQ (YdspProcessResult::ok, process (graph));
    graph.reset();
    input.fill (0.0f);
    for (int block = 0; block < 5; ++block)
    {
        MidiBuffer midi;
        ASSERT_EQ (YdspProcessResult::ok, process (graph, 64, &midi));
        EXPECT_TRUE (midi.isEmpty());
        for (const float sample : output)
            EXPECT_FLOAT_EQ (0.0f, sample);
    }
}

TEST_F (YdspRuntimeSchedulingTests, RetainedEventsConsumeCarryCapacityUntilDelivery)
{
    auto graphOwner = makeDelayedGraph (200);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (48000.0, 64, 8, 8, 1);
    input[0] = 1.0f;
    ASSERT_EQ (YdspProcessResult::ok, process (graph));
    EXPECT_EQ (0u, graph.getDroppedOutputEventCount());
    ASSERT_EQ (YdspProcessResult::ok, process (graph));
    EXPECT_EQ (1u, graph.getDroppedOutputEventCount());
    input.fill (0.0f);

    ASSERT_EQ (YdspProcessResult::ok, process (graph));
    for (const float sample : output)
        EXPECT_FLOAT_EQ (0.0f, sample);
    ASSERT_EQ (YdspProcessResult::ok, process (graph));
    for (int i = 0; i < 64; ++i)
        EXPECT_FLOAT_EQ (i < 8 ? 0.0f : 1.0f, output[static_cast<size_t> (i)]);
    EXPECT_EQ (1u, graph.getDroppedOutputEventCount());
}

TEST_F (YdspRuntimeSchedulingTests, DenseUnsortedAutomationHasTheSameStableTimelineForEveryVoice)
{
    auto graphOwner = compilePatch (R"YDSP(
        processor Voice {
            input event midi;
            input parameter float gain = 0.0;
            output stream out;
            state float velocity;
            event midi (e: noteOn) { velocity = e.velocity; }
            process { out = gain * velocity; }
        }
        graph G {
            input event midi;
            output stream y;
            node v = Voice[2];
            connection { midi -> v.midi; v.out -> y; }
        }
    )YDSP", compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (48000.0, 64, 8, 128);
    const auto slot = graph.getParameterSlot ("v.gain");
    std::vector<YdspAutomationEvent> automation;
    for (int i = 63; i >= 0; --i)
    {
        automation.push_back ({ slot, i, static_cast<float> (i) });
        automation.push_back ({ slot, i, static_cast<float> (i) + 0.5f });
    }
    MidiBuffer midi;
    midi.addEvent (MidiMessage::noteOn (1, 60, 1.0f), 0);
    midi.addEvent (MidiMessage::noteOn (1, 64, 1.0f), 0);

    YdspOutputBuffer out[] { Span<float> (output.data(), output.size()) };
    const yup::MidiBuffer* processEventInputs[] { &midi };

    ASSERT_EQ (YdspProcessResult::ok, graph.process (yup::YdspProcessRequest {
        {},
        out,
        64,
        yup::Span<const yup::MidiBuffer*> (processEventInputs, graph.getEventInputCount() > 0 ? 1 : 0),
        yup::Span<const yup::YdspAutomationEvent> (automation.data(), static_cast<size_t> (static_cast<int> (automation.size())))
    }));

    for (int i = 0; i < 64; ++i)
        EXPECT_FLOAT_EQ (2.0f * (static_cast<float> (i) + 0.5f), output[static_cast<size_t> (i)]);
    EXPECT_FLOAT_EQ (63.5f, graph.getParameterBySlot (slot));

    // Reuse the same index storage with an already ordered block and equal-offset updates.
    std::stable_sort (automation.begin(), automation.end(), [] (const auto& a, const auto& b)
    {
        return a.sampleOffset < b.sampleOffset;
    });
    midi.clear();
    ASSERT_EQ (YdspProcessResult::ok, graph.process (yup::YdspProcessRequest {
        {},
        out,
        64,
        processEventInputs,
        yup::Span<const yup::YdspAutomationEvent> (automation.data(), automation.size())
    }));

    for (int i = 0; i < 64; ++i)
        EXPECT_FLOAT_EQ (2.0f * (static_cast<float> (i) + 0.5f), output[static_cast<size_t> (i)]);
}

TEST_F (YdspRuntimeSchedulingTests, EqualOffsetsApplyAutomationThenSilenceThenHandlersInArrivalOrder)
{
    auto graphOwner = compilePatch (R"YDSP(
        processor Voice {
            input event midi;
            input parameter float gain = 1.0;
            output stream out;
            state float sounding;
            init { sounding = gain; }
            event midi (e: noteOn) { sounding = sounding * 10.0 + e.pitch; }
            process { out = sounding; }
        }
        graph G {
            input event midi;
            output stream y;
            node v = Voice;
            connection { midi -> v.midi; v.out -> y; }
        }
    )YDSP", compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (48000.0, 64);

    const auto slot = graph.getParameterSlot ("v.gain");
    const YdspAutomationEvent automation[] { { slot, 4, 2.0f }, { slot, 4, 3.0f } };

    MidiBuffer midi;
    midi.addEvent (MidiMessage::noteOn (1, 5, 1.0f), 0);
    midi.addEvent (MidiMessage::allSoundOff (1), 4);
    midi.addEvent (MidiMessage::noteOn (1, 1, 1.0f), 4);
    midi.addEvent (MidiMessage::noteOn (1, 2, 1.0f), 4);

    YdspOutputBuffer out[] { Span<float> (output.data(), output.size()) };
    const yup::MidiBuffer* processEventInputs[] { &midi };

    ASSERT_EQ (YdspProcessResult::ok, graph.process (yup::YdspProcessRequest {
        {},
        out,
        64,
        yup::Span<const yup::MidiBuffer*> (processEventInputs, graph.getEventInputCount() > 0 ? 1 : 0),
        yup::Span<const yup::YdspAutomationEvent> (automation, static_cast<size_t> (2))
    }));

    for (int i = 0; i < 64; ++i)
        EXPECT_FLOAT_EQ (i < 4 ? 15.0f : 312.0f, output[static_cast<size_t> (i)]);
}

TEST_F (YdspRuntimeSchedulingTests, NamedParameterCallsAcceptYupStringsWithoutAmbiguity)
{
    auto graphOwner = makeSnapshotGraph();
    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;

    const String gain ("v.gain"), precise ("v.precise"), counter ("v.counter");
    graph.setParameter (gain, 4.0f);
    graph.setDoubleParameter (precise, 5.0);
    graph.setIntParameter (counter, 6);

    EXPECT_FLOAT_EQ (1.0f, graph.getParameter (gain));
    EXPECT_DOUBLE_EQ (2.0, graph.getDoubleParameter (precise));
    EXPECT_EQ (3, graph.getIntParameter (counter));

    ASSERT_TRUE (graph.prepare (48000.0, 64).wasOk());
    ASSERT_EQ (YdspProcessResult::ok, process (graph));

    EXPECT_FLOAT_EQ (4.0f, graph.getParameter (gain));
    EXPECT_DOUBLE_EQ (5.0, graph.getDoubleParameter (precise));
    EXPECT_EQ (6, graph.getIntParameter (counter));
}

TEST_F (YdspRuntimeSchedulingTests, IntegerControlsPublishSignedAndBooleanSnapshots)
{
    auto graph = compilePatch (R"YDSP(
        processor P {
            input parameter int offset = -2;
            input parameter bool enabled = true;
            output stream out;
            process { out = enabled ? float (offset) : 0.0; }
        }
        graph G { node p = P; output p.out; }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph);
    ASSERT_TRUE (graph->prepare (48000.0, 64).wasOk());
    EXPECT_EQ (YdspElementType::boolean, graph->getParameterType ("p.enabled"));
    EXPECT_EQ (1.0, graph->getParameterInfo (1).defaultValue);
    EXPECT_EQ (1, graph->getIntParameter ("p.enabled"));
    graph->setIntParameter ("p.offset", -7);
    graph->setIntParameter ("p.enabled", -1);
    EXPECT_EQ (-2, graph->getIntParameter ("p.offset"));
    ASSERT_EQ (YdspProcessResult::ok, process (*graph));
    EXPECT_EQ (-7.0f, output[0]);
    EXPECT_EQ (-7, graph->getIntParameter ("p.offset"));
    EXPECT_EQ (1, graph->getIntParameter ("p.enabled"));
    graph->setIntParameter ("p.offset", std::numeric_limits<int64>::max());
    graph->setIntParameter ("p.enabled", 0);
    ASSERT_EQ (YdspProcessResult::ok, process (*graph));
    EXPECT_EQ (0.0f, output[0]);
    EXPECT_EQ (std::numeric_limits<int32>::max(), graph->getIntParameter ("p.offset"));
}

TEST_F (YdspRuntimeSchedulingTests, PreparationRejectsInvalidSettingsWithoutReplacingThePreviousConfiguration)
{
    auto graphOwner = makeSnapshotGraph();
    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;

    EXPECT_EQ (YdspProcessResult::notPrepared, process (graph));

    for (const double rate : { 0.0, -1.0, std::numeric_limits<double>::infinity(),
                               std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::max() })
        EXPECT_TRUE (graph.prepare (rate, 64).failed());

    EXPECT_TRUE (graph.prepare (48000.0, 0).failed());
    EXPECT_TRUE (graph.prepare (48000.0, -1).failed());
    EXPECT_TRUE (graph.prepare (48000.0, std::numeric_limits<int>::max()).failed());
    EXPECT_TRUE (graph.prepare (48000.0, 64, -1).failed());
    EXPECT_TRUE (graph.prepare (48000.0, 64, 64, 0).failed());
    EXPECT_TRUE (graph.prepare (48000.0, 64, 64, 32, -1).failed());

    EXPECT_EQ (YdspProcessResult::notPrepared, process (graph));
    ASSERT_TRUE (graph.prepare (48000.0, 64).wasOk());

    graph.setParameter ("v.gain", 4.0f);

    EXPECT_TRUE (graph.prepare (0.0, 16).failed());
    ASSERT_EQ (YdspProcessResult::ok, process (graph));
    EXPECT_FLOAT_EQ (4.0f, output[63]);
}

TEST_F (YdspRuntimeSchedulingTests, InvalidRequestsDoNotConsumeParametersOrChangeOutputsAndCounters)
{
    auto graphOwner = makeSnapshotGraph();
    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    ASSERT_TRUE (graph.prepare (48000.0, 64).wasOk());

    const int slot = graph.getParameterSlot ("v.gain");
    graph.setParameterBySlot (slot, 9.0f);
    output.fill (-99.0f);

    YdspOutputBuffer buffers[] { Span<float> (output.data(), output.size()) };
    YdspProcessRequest request { {}, buffers, 64 };
    request.numSamples = -1;
    EXPECT_EQ (YdspProcessResult::invalidArgument, graph.process (request));

    request.numSamples = 65;
    EXPECT_EQ (YdspProcessResult::blockTooLarge, graph.process (request));

    request.numSamples = 64;
    request.outputs = {};
    EXPECT_EQ (YdspProcessResult::invalidBufferCount, graph.process (request));

    request.outputs = buffers;
    YdspOutputBuffer shortBuffer[] { Span<float> (output.data(), 1) };
    request.outputs = shortBuffer;
    EXPECT_EQ (YdspProcessResult::bufferTooShort, graph.process (request));

    std::array<double, 64> wrongType {};
    YdspOutputBuffer wrongBuffer[] { Span<double> (wrongType.data(), wrongType.size()) };
    request.outputs = wrongBuffer;
    EXPECT_EQ (YdspProcessResult::bufferTypeMismatch, graph.process (request));

    YdspOutputBuffer nullBuffer[] { Span<float> (static_cast<float*> (nullptr), 64) };
    request.outputs = nullBuffer;
    EXPECT_EQ (YdspProcessResult::invalidArgument, graph.process (request));

    request.outputs = buffers;
    const MidiBuffer* events[] { nullptr };
    request.eventInputs = events;
    EXPECT_EQ (YdspProcessResult::invalidBufferCount, graph.process (request));

    request.eventInputs = {};
    YdspAutomationEvent automation { slot, 64, 2.0f };
    request.automation = Span<const YdspAutomationEvent> (&automation, 1);
    EXPECT_EQ (YdspProcessResult::invalidAutomation, graph.process (request));

    automation.sampleOffset = -1;
    EXPECT_EQ (YdspProcessResult::invalidAutomation, graph.process (request));

    automation.sampleOffset = 0;
    automation.parameterSlot = -1;
    EXPECT_EQ (YdspProcessResult::invalidAutomation, graph.process (request));

    request.automation = Span<const YdspAutomationEvent> (static_cast<const YdspAutomationEvent*> (nullptr), 1);
    EXPECT_EQ (YdspProcessResult::invalidArgument, graph.process (request));

    EXPECT_EQ (0u, graph.getDroppedEventCount());

    EXPECT_FLOAT_EQ (1.0f, graph.getParameterBySlot (slot));
    for (const float sample : output)
        EXPECT_FLOAT_EQ (-99.0f, sample);

    for (int i = 0; i < 128; ++i)
        graph.setParameterBySlot (slot, 2.0f);

    EXPECT_EQ (1u, graph.getDroppedEventCount()) << "Rejected requests must not free queue slots";

    request.automation = {};
    ASSERT_EQ (YdspProcessResult::ok, graph.process (request));
    EXPECT_FLOAT_EQ (2.0f, graph.getParameterBySlot (slot));
}

TEST_F (YdspRuntimeSchedulingTests, ReloadTransfersNamedHistoryWithoutCopyingUnmarkedState)
{
    const String source = R"YDSP(
        processor Echo {
            input stream in;
            output stream out;
            state float tail[3] [[ role: persistent ]];
            state int cursor [[ role: persistent ]];
            state int scratch;
            process {
                out = tail[cursor] + float (scratch);
                tail[cursor] = in;
                cursor = wrapIndex (cursor + 1, 3);
                scratch += 1;
            }
        }
        graph G { node echo = Echo; input echo.in; output echo.out; }
    )YDSP";
    auto original = compilePatch (source, compiler);
    auto edited = compilePatch (source.replace ("state int scratch;", "").replace ("state int cursor", "state int scratch; state int cursor"), compiler);
    auto incompatible = compilePatch (source.replace ("tail[3]", "tail[4]"), compiler);
    ASSERT_NE (original, nullptr);
    ASSERT_NE (edited, nullptr);
    ASSERT_NE (incompatible, nullptr);
    ASSERT_TRUE (original->prepare (48000.0, 64).wasOk());
    ASSERT_TRUE (incompatible->prepare (48000.0, 64).wasOk());
    input = { 2, 3, 5, 7 };
    const YdspInputBuffer in[] { Span<const float> (input.data(), input.size()) };
    YdspOutputBuffer out[] { Span<float> (output.data(), output.size()) };
    ASSERT_EQ (YdspProcessResult::ok, original->process ({ in, out, 4 }));
    EXPECT_FALSE (edited->transferPersistentStateFrom (*original));
    ASSERT_TRUE (edited->prepare (44100.0, 64).wasOk());
    EXPECT_FALSE (edited->transferPersistentStateFrom (*original));
    ASSERT_TRUE (edited->prepare (48000.0, 64).wasOk());
    EXPECT_FALSE (incompatible->transferPersistentStateFrom (*original));
    ASSERT_EQ (YdspProcessResult::ok, incompatible->process ({ in, out, 1 }));
    EXPECT_EQ (0.0f, output[0]);
#if YUP_ENABLE_ALLOCATION_HOOKS
    yup::test::YdspAllocationCounter allocations;
    allocations.start();
#endif
    const bool transferred = edited->transferPersistentStateFrom (*original);
#if YUP_ENABLE_ALLOCATION_HOOKS
    EXPECT_EQ (0u, allocations.stop());
#endif
    ASSERT_TRUE (transferred);
    ASSERT_EQ (YdspProcessResult::ok, edited->process ({ in, out, 3 }));
    EXPECT_EQ (3.0f, output[0]);
    EXPECT_EQ (6.0f, output[1]);
    EXPECT_EQ (9.0f, output[2]);
    edited->reset();
    ASSERT_EQ (YdspProcessResult::ok, edited->process ({ in, out, 1 }));
    EXPECT_EQ (0.0f, output[0]);
}

TEST_F (YdspRuntimeSchedulingTests, LowRateBankKeepsItsTickAcrossBlocksAndAllSoundOff)
{
    auto graph = compilePatch (R"YDSP(
        processor Voice {
            input event midi;
            output stream out;
            output parameter float total [[ aggregate: sum ]];
            state float level;
            state float rate;
            init { rate = sampleRate; }
            event midi (e: noteOn) { level = e.velocity * sampleRate / 12000.0; }
            process { out = level; total = level * rate / 12000.0 * sampleRate / 12000.0; }
        }
        graph G {
            input event midi; output stream out;
            node v = Voice[2] / 4;
            connection { midi -> v.midi; v.out -> out; }
        }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph);
    ASSERT_TRUE (graph->prepare (48000.0, 64).wasOk());
    const auto notes = makeNoteBuffer ({ { 1, 60, 1.0f }, { 3, 64, 1.0f } });
    renderOneBlock (*graph, &notes, 61);
    EXPECT_FLOAT_EQ (2.0f, graph->getOutputValue ("v.total"));

    MidiBuffer silence;
    silence.addEvent (MidiMessage::allSoundOff (1), 1);
    const auto tail = renderOneBlock (*graph, &silence, 2);
    EXPECT_GT (tail[0], 1.0f);
    EXPECT_FLOAT_EQ (0.0f, tail[1]);

    const auto restart = makeNoteBuffer ({ { 0, 72, 1.0f } });
    renderOneBlock (*graph, &restart, 1);
    EXPECT_FLOAT_EQ (1.0f, graph->getOutputValue ("v.total"));
}

TEST_F (YdspRuntimeSchedulingTests, MixedRateBankMatchesIndependentVoicesThroughStealingAndReset)
{
    const String chain = R"YDSP(
        processor Voice {
            input event midi;
            output stream out;
            state float level;
            state int active [[ role: voiceActivity ]];
            event midi (e: noteOn) { level += e.velocity; active = 1; }
            event midi (e: noteOff) { level = 0.0; active = 0; }
            process { out = level; }
        }
        processor Gain {
            input stream in; output stream out; input parameter float gain = 1.0;
            process { out = in * gain; }
        }
        graph Chain {
            input event midi; output stream out;
            node osc = Voice * 2;
            node filter = Gain / 4;
            connection { midi -> osc.midi; osc.out -> filter.in; filter.out -> out; }
        }
    )YDSP";
    auto bank = compilePatch (chain + R"YDSP(
        graph Main [[ main ]] {
            input event midi; output stream out;
            node voices = Chain[2];
            connection { midi -> voices.midi; voices.out -> out; }
        }
    )YDSP", compiler);
    auto first = compilePatch (chain, compiler);
    auto second = compilePatch (chain, compiler);
    for (auto* graph : { bank.get(), first.get(), second.get() })
    {
        ASSERT_NE (nullptr, graph);
        ASSERT_TRUE (graph->prepare (48000.0, 256).wasOk());
    }

    const YdspNoteEvent notes[] {
        { YdspEventShape::noteOn, 0, 1, 1, 0, 60.0f, 0.25f },
        { YdspEventShape::noteOn, 0, 6, 2, 0, 62.0f, 0.5f },
        { YdspEventShape::noteOn, 0, 85, 3, 0, 64.0f, 1.0f }
    };
    const YdspNoteEvent stolen[] { notes[0], notes[2] };
    std::array<float, 253> mixed {}, a {}, b {};
    EXPECT_EQ (2, bank->getActiveVoiceCount ("voices"));
    const auto render = [&] (YdspAudioGraph& graph, Span<const YdspNoteEvent> events, auto& samples)
    {
        const int slot = graph.getParameterSlot (&graph == bank.get() ? "voices.filter.gain" : "filter.gain");
        ASSERT_GE (slot, 0);
        EXPECT_FALSE (graph.supportsSampleAccurateAutomation (slot));
        const YdspAutomationEvent steps[] { { slot, 0, 1.0f }, { slot, 38, 2.0f } };
        YdspOutputBuffer buffers[] { Span<float> (samples) };
        YdspProcessRequest request { {}, buffers, static_cast<int> (samples.size()), {}, steps };
        request.noteEvents = events;
        EXPECT_EQ (YdspProcessResult::unsupportedAutomation, graph.process (request));
        request.allowQuantizedAutomation = true;
#if YUP_ENABLE_ALLOCATION_HOOKS
        yup::test::YdspAllocationCounter allocations;
        allocations.start();
#endif
        const auto result = graph.process (request);
#if YUP_ENABLE_ALLOCATION_HOOKS
        EXPECT_EQ (0u, allocations.stop());
#endif
        ASSERT_EQ (YdspProcessResult::ok, result);
    };

    render (*first, stolen, a);
    render (*second, { notes + 1, 1 }, b);
    for (int pass = 0; pass < 2; ++pass)
    {
        render (*bank, notes, mixed);
        EXPECT_NEAR (3.0f, mixed.back(), 0.001f);
        for (size_t i = 0; i < mixed.size(); ++i)
            EXPECT_NEAR (a[i] + b[i], mixed[i], 0.00001f) << i;

        bank->reset();
    }
}

TEST_F (YdspRuntimeSchedulingTests, OversampledStepsMatchBlockBoundaryChangesAndPreserveFilterHistory)
{
    input.fill (0.5f);
    for (const int factor : { 2, 4, 8 })
    {
        SCOPED_TRACE (factor);
        const auto source = String (R"YDSP(
            processor Gain {
                input stream in; output stream out; input parameter float gain = 1.0;
                process { out = in * gain; }
            }
            graph G { input stream x; output stream y; node p = Gain *
        )YDSP") + String (factor) + "; connection { x -> p.in; p.out -> y; } }";
        auto graph = compilePatch (source, compiler);
        auto reference = compilePatch (source, compiler);
        ASSERT_NE (graph, nullptr);
        ASSERT_NE (reference, nullptr);
        ASSERT_TRUE (graph->prepare (48000.0, 64).wasOk());
        ASSERT_TRUE (reference->prepare (48000.0, 64).wasOk());
        const int slot = graph->getParameterSlot ("p.gain");
        ASSERT_TRUE (graph->supportsSampleAccurateAutomation (slot));
        const YdspAutomationEvent steps[] { { slot, 19, 9.0f }, { slot, 0, 2.0f }, { slot, 19, -1.0f }, { slot, 63, 3.0f } };
        const YdspInputBuffer in[] { Span<const float> (input.data(), input.size()) };
        YdspOutputBuffer out[] { Span<float> (output.data(), output.size()) };
#if YUP_ENABLE_ALLOCATION_HOOKS
        yup::test::YdspAllocationCounter allocations;
        allocations.start();
#endif
        const auto result = graph->process ({ in, out, 64, {}, steps });
#if YUP_ENABLE_ALLOCATION_HOOKS
        EXPECT_EQ (0u, allocations.stop());
#endif
        ASSERT_EQ (YdspProcessResult::ok, result);
        EXPECT_FLOAT_EQ (3.0f, graph->getParameterBySlot (slot));

        std::array<float, 64> expected {};
        const auto render = [&] (size_t offset, size_t count)
        {
            const YdspInputBuffer src[] { Span<const float> (input.data() + offset, count) };
            YdspOutputBuffer dst[] { Span<float> (expected.data() + offset, count) };
            ASSERT_EQ (YdspProcessResult::ok, reference->process ({ src, dst, static_cast<int> (count) }));
        };
        reference->setParameterBySlot (slot, 2.0f);
        render (0, 19);
        reference->setParameterBySlot (slot, -1.0f);
        render (19, 44);
        reference->setParameterBySlot (slot, 3.0f);
        render (63, 1);
        EXPECT_EQ (expected, output);
        ASSERT_EQ (YdspProcessResult::ok, graph->process ({ in, out, 64 }));
        render (0, 64);
        EXPECT_EQ (expected, output);
    }
}

TEST_F (YdspRuntimeSchedulingTests, SharedAutomationStartsAtTheSameFrameInSeparateKernels)
{
    auto graph = compilePatch (R"YDSP(
        processor Gain {
            input stream in; output stream out; input parameter float gain = 1.0;
            process { out = in * gain; }
        }
        graph G {
            input stream x; output stream left, right; input parameter float master = 1.0;
            node a = Gain * 2; node b = Gain * 2;
            connection {
                x -> a.in; x -> b.in; master -> a.gain; master -> b.gain;
                a.out -> left; b.out -> right;
            }
        }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph);
    ASSERT_TRUE (graph->prepare (48000.0, 64).wasOk());
    input.fill (1.0f);
    std::array<float, 64> right {};
    const YdspInputBuffer in[] { Span<const float> (input.data(), input.size()) };
    YdspOutputBuffer out[] { Span<float> (output.data(), output.size()), Span<float> (right.data(), right.size()) };
    const int slot = graph->getParameterSlot ("master");
    const YdspAutomationEvent steps[] { { slot, 32, 0.0f } };
    ASSERT_EQ (YdspProcessResult::ok, graph->process ({ in, out, 64, {}, steps }));
    EXPECT_EQ (output, right);
    EXPECT_NEAR (1.0f, output[31], 0.001f);
    EXPECT_NEAR (0.0f, output.back(), 0.001f);
    EXPECT_FLOAT_EQ (0.0f, graph->getParameterBySlot (slot));
}

TEST_F (YdspRuntimeSchedulingTests, QuantizedAutomationSamplesTheLastStepWhenEachGroupCompletes)
{
    for (const int factor : { 2, 4, 8 })
    {
        SCOPED_TRACE (factor);
        auto graph = compilePatch (String (R"YDSP(
            processor Control {
                input parameter float value = 0.0;
                output parameter float history;
                output stream out;
                state float sequence;
                process {
                    sequence = sequence * 10.0 + value;
                    history = sequence;
                    out = value;
                }
            }
            graph Main { output stream y; node c = Control /
        )YDSP") + String (factor) + "; connection { c.out -> y; } }", compiler);
        ASSERT_NE (graph, nullptr);
        ASSERT_TRUE (graph->prepare (48000.0, 64).wasOk());
        const int slot = graph->getParameterSlot ("c.value");
        ASSERT_GE (slot, 0);
        YdspOutputBuffer out[] { Span<float> (output.data(), output.size()) };
        const YdspAutomationEvent first[] { { slot, 0, 1.0f } };
        YdspProcessRequest request { {}, out, factor - 1, {}, first };
        request.allowQuantizedAutomation = true;
        ASSERT_EQ (YdspProcessResult::ok, graph->process (request));
        EXPECT_EQ (0.0f, graph->getOutputValue ("c.history"));

        const YdspAutomationEvent next[] { { slot, factor, 3.0f }, { slot, 0, 2.0f },
                                           { slot, factor, 4.0f }, { slot, factor + 1, 5.0f } };
        request.numSamples = 2 * factor + 1;
        request.automation = next;
        ASSERT_EQ (YdspProcessResult::ok, graph->process (request));
        EXPECT_EQ (245.0f, graph->getOutputValue ("c.history"));
    }
}

TEST_F (YdspRuntimeSchedulingTests, UndersampledAutomationIsRejectedBeforeAnyProcessing)
{
    for (const String rate : { String ("/ 2"), String ("/ 4"), String ("/ 8") })
    {
        const auto source = String (R"YDSP(
            processor Gain {
                input stream in; output stream out; input parameter float gain = 1.0;
                process { out = in * gain; }
            }
            graph G { input stream x; output stream y; node p = Gain
        )YDSP") + rate + "; connection { x -> p.in; p.out -> y; } }";

        auto graphOwner = compilePatch (source, compiler);

        ASSERT_TRUE (graphOwner != nullptr);
        auto& graph = *graphOwner;
        ASSERT_TRUE (graph.prepare (48000.0, 64).wasOk());

        const auto slot = graph.getParameterSlot ("p.gain");
        EXPECT_FALSE (graph.supportsSampleAccurateAutomation (slot));

        const YdspInputBuffer in[] { Span<const float> (input.data(), input.size()) };
        YdspOutputBuffer out[] { Span<float> (output.data(), output.size()) };

        graph.setParameterBySlot (slot, 2.0f);

        for (const int offset : { 0, 16 })
        {
            const YdspAutomationEvent event { slot, offset, 3.0f };
            output.fill (-99.0f);

            EXPECT_EQ (YdspProcessResult::unsupportedAutomation,
                       graph.process (YdspProcessRequest { in, out, 64, {}, Span<const YdspAutomationEvent> (&event, 1) }));

            EXPECT_FLOAT_EQ (1.0f, graph.getParameterBySlot (slot));
            for (const float sample : output)
                EXPECT_FLOAT_EQ (-99.0f, sample);
        }

        EXPECT_EQ (YdspProcessResult::ok, graph.process (yup::YdspProcessRequest { in, out, 64 }));
        EXPECT_FLOAT_EQ (2.0f, graph.getParameterBySlot (slot));
    }
}

TEST_F (YdspRuntimeSchedulingTests, InvalidMidiDoesNotChangeVoiceStateOrOutputMidi)
{
    auto graphOwner = compilePatch (R"YDSP(
        processor Voice {
            input event midi; output stream out; state float sounding;
            event midi (e: noteOn) { sounding = e.pitch; }
            process { out = sounding; }
        }
        graph G { input event midi; output stream y; node v = Voice;
                  connection { midi -> v.midi; v.out -> y; } }
    )YDSP", compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    ASSERT_TRUE (graph.prepare (48000.0, 64).wasOk());

    MidiBuffer midi, midiOut;
    midi.addEvent (MidiMessage::noteOn (1, 60, 1.0f), 0);

    const MidiBuffer* events[] { &midi };
    YdspOutputBuffer buffers[] { Span<float> (output.data(), output.size()) };
    YdspProcessRequest request { {}, buffers, 64, events, {}, &midiOut };

    ASSERT_EQ (YdspProcessResult::ok, graph.process (request));
    EXPECT_FLOAT_EQ (60.0f, output[63]);

    midiOut.addEvent (MidiMessage::noteOn (1, 42, 1.0f), 3);
    for (const int offset : { -1, 64 })
    {
        midi.clear();
        midi.addEvent (MidiMessage::allSoundOff (1), 0);
        midi.addEvent (MidiMessage::noteOn (1, 72, 1.0f), offset);
        output.fill (-99.0f);

        EXPECT_EQ (YdspProcessResult::invalidArgument, graph.process (request));
        EXPECT_EQ (1, midiOut.getNumEvents());
        for (const float sample : output)
            EXPECT_FLOAT_EQ (-99.0f, sample);

        midi.clear();
        ASSERT_EQ (YdspProcessResult::ok, graph.process (request));
        EXPECT_FLOAT_EQ (60.0f, output[63]);
    }

    request.midiOut = &midi;
    EXPECT_EQ (YdspProcessResult::invalidArgument, graph.process (request));
}

TEST_F (YdspRuntimeSchedulingTests, RejectedBlockDoesNotAdvanceCarriedEvents)
{
    auto graphOwner = makeDelayedGraph (128);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    ASSERT_TRUE (graph.prepare (48000.0, 64).wasOk());

    input[0] = 1.0f;
    ASSERT_EQ (YdspProcessResult::ok, process (graph));

    input.fill (0.0f);
    EXPECT_EQ (YdspProcessResult::invalidBufferCount, graph.process (yup::YdspProcessRequest { {}, {}, 64 }));

    ASSERT_EQ (YdspProcessResult::ok, process (graph));
    for (const float sample : output)
        EXPECT_FLOAT_EQ (0.0f, sample);

        ASSERT_EQ (YdspProcessResult::ok, process (graph));
    for (const float sample : output)
        EXPECT_FLOAT_EQ (1.0f, sample);
}

TEST (YdspJitGraphTests, ReservedHostMidiOutputCapacityCoversDenseOutputWithoutAllocation)
{
    YdspCompiler compiler;
    auto graphOwner = compilePatch (R"YDSP(
        processor P {
            output stream out;
            output event noteOn;
            process { out = 0.0; emit noteOn (pitch: 60, velocity: 0.5) -> noteOn; }
        }
        graph G {
            output stream out;
            output event noteOn;
            node p = P;
            connection { p.out -> out; p.noteOn -> noteOn; }
        }
    )YDSP", compiler);
    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    ASSERT_TRUE (graph.prepare (48000.0, 64, 64, 32, 64).wasOk());
    const auto bytes = graph.getMidiOutputBufferSizeBytes();
    EXPECT_GE (bytes, 2u * 64u * 24u);
    EXPECT_FALSE (graph.prepare (48000.0, 64, 64, 32, std::numeric_limits<int>::max()).wasOk());
    EXPECT_EQ (bytes, graph.getMidiOutputBufferSizeBytes());
    graph.prewarmKernels();
    MidiBuffer midi;
    midi.ensureSize (graph.getMidiOutputBufferSizeBytes());
    std::array<float, 64> audio {};
    YdspOutputBuffer outputs[] { Span<float> (audio) };
    const YdspProcessRequest request { {}, outputs, 64, {}, {}, &midi };
#if YUP_ENABLE_ALLOCATION_HOOKS
    YdspAllocationCounter allocations;
    allocations.start();
#endif
    bool succeeded = true;
    for (int i = 0; i < 4; ++i)
    {
        midi.clear();
        succeeded &= graph.process (request) == YdspProcessResult::ok;
    }
#if YUP_ENABLE_ALLOCATION_HOOKS
    const auto count = allocations.stop();
    EXPECT_EQ (0u, count);
#endif
    EXPECT_TRUE (succeeded);
    EXPECT_EQ (64, midi.getNumEvents());
}

//==============================================================================
// Host buffers shared between inputs and outputs: every node must still read
// the input the host supplied, whatever another node wrote in the meantime.

TEST (YdspJitGraphTests, StereoStreamsRebindAfterRejectedRequest)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor P {
            input stream a, b;
            output stream x, y;
            process { x = a + b; y = a - b; }
        }
        graph G {
            input stream a, b;
            output stream x, y;
            node p = P;
            connection { a -> p.a; b -> p.b; p.x -> x; p.y -> y; }
        }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph);
    ASSERT_TRUE (graph->prepare (48000.0, 2).wasOk());

    float a[] { 4, 7 }, b[] { 2, 1 }, x[2] {}, y[2] {};
    for (int i = 0; i < 2; ++i)
    {
        const YdspInputBuffer inputs[] { Span<const float> (a + i, 1), Span<const float> (b + i, 1) };
        YdspOutputBuffer outputs[] { Span<float> (x + i, 1), Span<float> (y + i, 1) };
        ASSERT_EQ (YdspProcessResult::ok, graph->process ({ inputs, outputs, 1 }));
        outputs[1] = Span<float> (y, 0);
        EXPECT_EQ (YdspProcessResult::bufferTooShort, graph->process ({ inputs, outputs, 1 }));
    }
    EXPECT_EQ (6, x[0]);
    EXPECT_EQ (2, y[0]);
    EXPECT_EQ (8, x[1]);
    EXPECT_EQ (6, y[1]);
}

TEST (YdspJitGraphTests, InPlaceBuffersKeepInputsIntactAcrossNodes)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor Gain { input stream in; output stream out; process { out = in * 0.5; } }
        graph G {
            input stream l; input stream r; output stream outL; output stream outR;
            node a = Gain; node b = Gain;
            connection { l -> a.in; a.out -> outR; r -> b.in; b.out -> outL; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    std::vector<float> left (37), right (37);

    for (size_t i = 0; i < left.size(); ++i)
    {
        left[i] = 1.0f + static_cast<float> (i);
        right[i] = -2.0f * static_cast<float> (i);
    }

    const auto originalLeft = left;
    const auto originalRight = right;

    const yup::YdspInputBuffer inputs[] { yup::Span<const float> (left), yup::Span<const float> (right) };
    yup::YdspOutputBuffer outputs[] { yup::Span<float> (left), yup::Span<float> (right) };

#if YUP_ENABLE_ALLOCATION_HOOKS
    YdspAllocationCounter allocations;
    allocations.start();
#endif
    const auto result = graph.process ({ inputs, outputs, 37 });
#if YUP_ENABLE_ALLOCATION_HOOKS
    EXPECT_EQ (0u, allocations.stop());
#endif
    ASSERT_EQ (yup::YdspProcessResult::ok, result);

    for (size_t i = 0; i < left.size(); ++i)
    {
        EXPECT_EQ (originalRight[i] * 0.5f, left[i]) << i;
        EXPECT_EQ (originalLeft[i] * 0.5f, right[i]) << i;
    }
}

TEST (YdspJitGraphTests, OverlappingBuffersKeepInputsIntactAcrossNodes)
{
    YdspCompiler compiler;

    auto graph = compilePatch (R"YDSP(
        processor Gain { input stream in; output stream out; process { out = in * 0.5; } }
        graph G {
            input stream l; input stream r; output stream outL; output stream outR;
            node a = Gain; node b = Gain;
            connection { l -> a.in; a.out -> outR; r -> b.in; b.out -> outL; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graph != nullptr);
    graph->prepare (44100.0, 64);

    constexpr int frames = 37;

    // The two outputs move over both inputs, from below them to above them
    for (int start = 0; start <= 4 * frames; ++start)
    {
        std::vector<float> storage (6 * frames);
        std::iota (storage.begin(), storage.end(), 1.0f);
        const auto original = storage;

        const float* inputs[] = { storage.data() + 2 * frames, storage.data() + 3 * frames };
        float* outputs[] = { storage.data() + start, storage.data() + start + frames };
        runProcess32 (*graph, inputs, outputs, frames);

        for (int i = 0; i < frames; ++i)
        {
            ASSERT_EQ (original[static_cast<size_t> (3 * frames + i)] * 0.5f, storage[static_cast<size_t> (start + i)]) << start << " " << i;
            ASSERT_EQ (original[static_cast<size_t> (2 * frames + i)] * 0.5f, storage[static_cast<size_t> (start + frames + i)]) << start << " " << i;
        }
    }
}

TEST (YdspJitGraphTests, InPlaceBuffersKeepInputsIntactForPassThroughConnections)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        graph G {
            input stream l; input stream r; output stream outL; output stream outR;
            connection { l -> outR; r -> outL; }
        }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    std::vector<float> left (37), right (37);

    for (size_t i = 0; i < left.size(); ++i)
    {
        left[i] = 1.0f + static_cast<float> (i);
        right[i] = -2.0f * static_cast<float> (i);
    }

    const auto originalLeft = left;
    const auto originalRight = right;

    const float* inputs[] = { left.data(), right.data() };
    float* outputs[] = { left.data(), right.data() };
    runProcess32 (graph, inputs, outputs, 37);

    EXPECT_EQ (originalRight, left);
    EXPECT_EQ (originalLeft, right);
}

TEST (YdspJitGraphTests, InPlaceBufferSeesItsOwnWritesAtAFixedIndex)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process block {
                for i in 0..blockSize { out[i] = in[i] + in[0]; }
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    graph.prepare (44100.0, 64);

    std::vector<float> buffer (37);

    for (size_t i = 0; i < buffer.size(); ++i)
        buffer[i] = 1.0f + static_cast<float> (i);

    auto expected = buffer;

    for (size_t i = 0; i < expected.size(); ++i)
        expected[i] = expected[i] + expected[0];

    const float* inputs[] = { buffer.data() };
    float* outputs[] = { buffer.data() };
    runProcess32 (graph, inputs, outputs, 37);

    EXPECT_EQ (expected, buffer);
}

TEST (YdspJitGraphTests, InPlaceBuffersMatchSeparateBuffersForOneKernel)
{
    // Each of these writes an output before it is done with the inputs.
    const char* patches[] {
        "import std.math.FFT as fft;"
        "graph G { node p = fft.STFT64; input p.in; output p.out; }",

        "import std.math.FFT as fft;"
        "graph G { node p = fft.FFT64; input p.in; output p.re; output p.im; }",

        "processor P { input stream l; input stream r; output stream outL; output stream outR; process { outL = r; outR = l; } }"
        "graph G { node p = P; input p.l; input p.r; output p.outL; output p.outR; }",

        "processor P { input stream in; output stream out; state float held; process { out = held; if (held < 0.5) { held = in; } else { held = in * 0.5; } } }"
        "graph G { node p = P; input p.in; output p.out; }",

        // Only the second turn of the inner loop reads after a write.
        "processor P { input stream in; output stream out; process { float y = 0.0; for i in 0..3 { y = y * 0.5 + in; out = y; } } }"
        "graph G { node p = P; input p.in; output p.out; }",

        // Split into a filter loop and an output loop, which loads the input again.
        "processor P { input stream in; output stream outL; output stream outR; state float s;"
        " process { let x = in; s = s * 0.9 + x * 0.1; outL = tanh (s * 2.0); outR = tanh (s + x); } }"
        "graph G { node p = P; input p.in; output p.outL; output p.outR; }"
    };

    std::vector<std::vector<float>> input (2, std::vector<float> (230));
    for (size_t channel = 0; channel < input.size(); ++channel)
        for (size_t i = 0; i < input[channel].size(); ++i)
            input[channel][i] = std::sin (0.37f * static_cast<float> (i) + static_cast<float> (channel));

    for (const auto* patch : patches)
    {
        SCOPED_TRACE (patch);

        YdspCompiler compiler;
        auto graph = compilePatch (patch, compiler);
        ASSERT_NE (nullptr, graph);
        ASSERT_TRUE (graph->prepare (44100.0, 128).wasOk());

        const auto render = [&] (const std::vector<std::vector<float>>& from, std::vector<std::vector<float>>& to)
        {
            graph->reset();
            size_t start = 0;

            for (const int frames : { 1, 37, 128, 64 })
            {
                const float* inputs[] { from[0].data() + start, from[1].data() + start };
                float* outputs[] { to[0].data() + start, to[1].data() + start };
                runProcess32 (*graph, inputs, outputs, frames);
                start += static_cast<size_t> (frames);
            }
        };

        auto separate = input;
        auto shared = input;
        render (input, separate);
        render (shared, shared);

        for (int o = 0; o < graph->getOutputStreamCount(); ++o)
            for (size_t i = 0; i < input[0].size(); ++i)
                EXPECT_NEAR (separate[static_cast<size_t> (o)][i], shared[static_cast<size_t> (o)][i], 1.0e-5f) << o << " " << i;
    }
}

//==============================================================================

TEST (YdspJitGraphTests, CounterWrapIdiomMatchesTheSourceForEveryOperatorAndStart)
{
    // `n = n + k; if (n cmp K) n = 0;` in the shape the optimizer turns into one
    // increment-and-wrap, and in the shapes it must leave alone: other steps
    // and operators, and a start value where the increment saturates.
    const char* operators[] { ">=", ">", "<", "<=" };

    for (const auto* op : operators)
    {
        for (const int step : { 1, 3 })
        {
            for (const int64_t start : { int64_t (0), int64_t (2147483645) })
            {
                SCOPED_TRACE (String (op) + " step " + String (step) + " start " + String (start));

                YdspCompiler compiler;
                auto graphOwner = compilePatch (String ("processor P { output stream out; state int n; init { n = ") + String (start)
                                           + "; } process { n = n + " + String (step) + "; if (n " + op
                                           + " 12) { n = 0; } out = float (n) * 0.001; } }"
                                             " graph G { output stream y; node p = P; connection { p.out -> y; } }",
                                           compiler);

                ASSERT_TRUE (graphOwner != nullptr);
                auto& graph = *graphOwner;
                ASSERT_TRUE (graph.prepare (44100.0, 64).wasOk());

                std::vector<float> output (40);
                yup::YdspOutputBuffer outputs[] { yup::Span<float> (output) };
                ASSERT_EQ (yup::YdspProcessResult::ok, graph.process ({ {}, outputs, 40 }));

                int64_t n = start;

                for (size_t i = 0; i < output.size(); ++i)
                {
                    n = jmin (n + step, int64_t (2147483647));

                    const bool hit = String (op) == ">=" ? n >= 12
                                   : String (op) == ">"  ? n > 12
                                   : String (op) == "<"  ? n < 12
                                                         : n <= 12;
                    if (hit)
                        n = 0;

                    EXPECT_EQ (static_cast<float> (n) * 0.001f, output[i]) << i;
                }
            }
        }
    }
}

TEST (YdspJitGraphTests, StateRotationReadsTheValuesOfThePreviousSample)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float x1;
            state float x2;
            state float y1;
            state float y2;
            process {
                let y = 0.5 * in + 0.25 * x1 + 0.125 * x2 + 0.5 * y1 - 0.25 * y2;
                x2 = x1;
                x1 = in;
                y2 = y1;
                y1 = y;
                out = y;
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    ASSERT_TRUE (graph.prepare (44100.0, 64).wasOk());

    std::vector<float> input (64), output (64);

    for (size_t i = 0; i < input.size(); ++i)
        input[i] = std::sin (0.37f * static_cast<float> (i));

    const float* inputs[] = { input.data() };
    float* outputs[] = { output.data() };
    runProcess32 (graph, inputs, outputs, 64);

    double x1 = 0.0, x2 = 0.0, y1 = 0.0, y2 = 0.0;

    for (size_t i = 0; i < input.size(); ++i)
    {
        const double x = input[i];
        const double y = 0.5 * x + 0.25 * x1 + 0.125 * x2 + 0.5 * y1 - 0.25 * y2;
        x2 = x1;
        x1 = x;
        y2 = y1;
        y1 = y;

        EXPECT_NEAR (y, output[i], 1.0e-5) << i;
    }
}

TEST (YdspJitGraphTests, ConstantIndexedStateArrayPersistsAcrossBlocksAndResets)
{
    YdspCompiler compiler;

    auto graphOwner = compilePatch (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float xm[2];
            state float ym[2];
            process {
                let o1 = 0.5 * in + xm[0] - 0.5 * ym[0];
                xm[0] = in;
                ym[0] = o1;

                let o2 = 0.25 * o1 + xm[1] - 0.25 * ym[1];
                xm[1] = o1;
                ym[1] = o2;

                out = o2;
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                               compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    ASSERT_TRUE (graph.prepare (44100.0, 64).wasOk());

    std::vector<float> input (96), output (96);

    for (size_t i = 0; i < input.size(); ++i)
        input[i] = std::sin (0.41f * static_cast<float> (i));

    const auto expectMatchesReference = [&]
    {
        double xm[2] {}, ym[2] {};

        for (size_t i = 0; i < input.size(); ++i)
        {
            const double x = input[i];
            const double o1 = 0.5 * x + xm[0] - 0.5 * ym[0];
            xm[0] = x;
            ym[0] = o1;
            const double o2 = 0.25 * o1 + xm[1] - 0.25 * ym[1];
            xm[1] = o1;
            ym[1] = o2;

            EXPECT_NEAR (o2, output[i], 1.0e-5) << i;
        }
    };

    // Three blocks of uneven size: the elements must come back from memory at
    // the start of each one exactly as the previous block left them.
    const auto render = [&]
    {
        size_t position = 0;

        for (const size_t blockSize : { size_t (64), size_t (1), size_t (31) })
        {
            const float* inputs[] = { input.data() + position };
            float* outputs[] = { output.data() + position };
            runProcess32 (graph, inputs, outputs, static_cast<int> (blockSize));
            position += blockSize;
        }
    };

    render();
    expectMatchesReference();

    graph.reset();
    render();
    expectMatchesReference();
}

TEST (YdspJitGraphTests, ResetInitializesEveryInstanceOnlyAfterSuccessfulPreparation)
{
    YdspCompiler compiler;
    auto graph = compilePatch (R"YDSP(
        processor Counter {
            output stream out;
            state float value;
            init { value = sampleRate; }
            process { out = value; value += 1.0; }
        }
        graph G {
            node counters[2] = Counter;
            output stream out[2];
            connection { counters.out -> out; }
        }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph) << compiler.getDiagnostics().toString();

    graph->reset();
    EXPECT_EQ (YdspProcessResult::notPrepared, graph->process ({}));
    ASSERT_TRUE (graph->prepare (0.0, 2).failed());
    graph->reset();
    EXPECT_EQ (YdspProcessResult::notPrepared, graph->process ({}));

    ASSERT_TRUE (graph->prepare (48000.0, 2).wasOk());
    const auto checkCounters = [&]
    {
        float left[2] {}, right[2] {};
        float* outputs[] { left, right };
        runProcess32 (*graph, nullptr, outputs, 2);
        for (auto* output : outputs)
        {
            EXPECT_FLOAT_EQ (48000.0f, output[0]);
            EXPECT_FLOAT_EQ (48001.0f, output[1]);
        }
    };
    checkCounters();
    ASSERT_TRUE (graph->prepare (0.0, 2).failed());
    graph->reset();
    checkCounters();
}

} // namespace yup::test
