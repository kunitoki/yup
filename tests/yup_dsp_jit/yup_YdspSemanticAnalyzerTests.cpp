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

using namespace yup;

namespace
{

std::unique_ptr<YdspAnalyzedProgram> analyze (StringRef source, YdspDiagnostics& diagnostics, bool fuseGraph = true)
{
    YdspLexer lexer (source, diagnostics);
    auto tokens = lexer.tokenize();

    YdspParser parser (std::move (tokens), diagnostics);
    auto program = parser.parseProgram();

    if (program == nullptr)
        return nullptr;

    YdspSemanticAnalyzer analyzer (diagnostics);
    return analyzer.analyze (std::move (program), true, fuseGraph);
}

} // namespace

//==============================================================================

TEST (YdspSemanticAnalyzerTests, AcceptsTransformsInSampleAndBlockProcesses)
{
    YdspDiagnostics diagnostics;
    auto program = analyze (R"YDSP(
        processor Small {
            output stream out;
            state float samples[64], bins[128];
            process { fft (samples, bins); ifft (bins, samples); out = samples[0]; }
        }
        processor Large {
            output stream out;
            state float samples[65536], bins[131072];
            process block { fft (samples, bins); ifft (bins, samples); out[0] = samples[0]; }
        }
        graph G { output stream a, b; node p = Small; node q = Large; connection { p.out -> a; q.out -> b; } }
    )YDSP", diagnostics);
    ASSERT_NE (nullptr, program) << diagnostics.toString();
}

TEST (YdspSemanticAnalyzerTests, RejectsInvalidTransformBuffers)
{
    for (const auto* statement : { "fft (samples);", "fft (samples, bins, samples);",
                                   "fft (samples[0], bins);", "fft (ints, bins);", "ifft (bins, doubles);",
                                   "fft (samples, samples);", "ifft (samples, bins);",
                                   "fft (shorter, samples);", "ifft (longer, odd);", "fft (huge, twiceHuge);" })
    {
        YdspDiagnostics diagnostics;
        analyze (String (R"YDSP(
            processor P {
                output stream out;
                state float samples[64], bins[128], shorter[32], odd[96], longer[192], huge[131072], twiceHuge[262144];
                state int ints[64];
                state float64 doubles[64];
                process {
        )YDSP") + statement + " out = 0; } } graph G { node p = P; output p.out; }", diagnostics);
        EXPECT_TRUE (diagnostics.hasErrors()) << statement;
    }
}

TEST (YdspSemanticAnalyzerTests, RejectsTransformsOutsideProcess)
{
    for (const auto* body : { "init { fft (samples, bins); }",
                              "event midi (e: noteOn) { ifft (bins, samples); }",
                              "func f (): float { fft (samples, bins); return 0; }" })
    {
        YdspDiagnostics diagnostics;
        analyze (String ("processor P { input event midi; output stream out; state float samples[64], bins[128]; ")
                     + body + " process { out = 0; } } graph G { node p = P; output p.out; }", diagnostics);
        EXPECT_TRUE (diagnostics.toString().contains ("only allowed in process")) << diagnostics.toString();
    }
}

TEST (YdspSemanticAnalyzerTests, MandatoryFeedbackLoweringRespectsDisabledChainFusion)
{
    YdspDiagnostics diagnostics;
    auto program = analyze (R"YDSP(
        processor Sum { input stream dry, previous; output stream wet; process { wet = dry + previous; } }
        processor Pass { input stream in; output stream out; process { out = in; } }
        graph G { input stream x; output stream y; process = x : Pass : Pass : (Sum ~ _) : y; }
    )YDSP", diagnostics, false);
    ASSERT_NE (nullptr, program) << diagnostics.toString();
    EXPECT_EQ (3u, program->graph.nodes.size());
}

TEST (YdspSemanticAnalyzerTests, RejectsMismatchedVectorSignatures)
{
    YdspDiagnostics scalarDiagnostics;
    analyze ("func pair (): float<2> { return float<2>(0); } processor P { output stream out; process { out = pair(); } }"
             " graph G { node p = P; output p.out; }", scalarDiagnostics);
    EXPECT_TRUE (scalarDiagnostics.toString().contains ("scalar expression"));

    for (const auto* helper : { "func f (x: float<3>): float<2> { return float<2>(0); }",
                                "func f (x: float): float<2> { return float<2>(x); }",
                                "func f (x: float<2>): float<2> { return x[0]; }",
                                "func f (x: float<2>): float<3> { return x; }",
                                "func f (x: float<2>): float<2> { if (x[0] > 0) { return x; } }" })
    {
        YdspDiagnostics diagnostics;
        analyze (String (helper) + " processor P { output stream out; process { out = f (float<2>(1))[0]; } }"
                                   " graph G { node p = P; output p.out; }", diagnostics);
        EXPECT_TRUE (diagnostics.hasErrors()) << helper;
    }
}

TEST (YdspSemanticAnalyzerTests, RejectsInvalidVectorState)
{
    for (const auto* declaration : { "state float<2> v[2];",
                                     "state int<2> v;",
                                     "state float<2> v = {};",
                                     "state float<2> v = float<3>(0);",
                                     "state float<2> v; init { v = 0; }",
                                     "state float<2> v; init { v[2] = 1; }" })
    {
        YdspDiagnostics diagnostics;
        analyze (String ("processor P { output stream out; ") + declaration
                     + " process { out = 0; } } graph G { node p = P; output p.out; }",
                 diagnostics);
        EXPECT_TRUE (diagnostics.hasErrors()) << declaration;
    }
}

TEST (YdspSemanticAnalyzerTests, RejectsInvalidFixedVectors)
{
    const auto reject = [] (const String& body, const String& message)
    {
        YdspDiagnostics diagnostics;
        analyze ("processor P { output stream out; process { " + body
                     + " } } graph G { output stream y; process = P : y; }",
                 diagnostics);
        EXPECT_TRUE (diagnostics.hasErrors()) << body;
        EXPECT_TRUE (diagnostics.toString().contains (message)) << body << ": " << diagnostics.toString();
    };
    reject ("float<1> v; out = 0;", "Vector width");
    reject ("let v = float<17>(0); out = 0;", "Vector width");
    reject ("let v = int<2>(1); out = 0;", "Only float32 vectors");
    reject ("let v = float<3>(1, 2); out = 0;", "one argument per lane");
    reject ("let v = float<2>(true, 2); out = 0;", "float32 lane");
    reject ("float<3> v = float<2>(0); out = 0;", "vector width");
    reject ("float<2> v; v = float<3>(0); out = 0;", "vector width");
    reject ("let v = float<2>(0) + float<3>(0); out = 0;", "equal widths");
    reject ("let v = float<2>(0) * 2; out = 0;", "equal widths");
    reject ("let v = float<2>(0); let same = v == v; out = 0;", "Vector arithmetic");
    reject ("out = dot (float<2>(1));", "expects 2 arguments");
    reject ("out = dot (1.0, 2.0);", "two float vectors");
    reject ("out = dot (float<2>(1), 2.0);", "two float vectors");
    reject ("out = dot (float<2>(1), float<3>(2));", "equal widths");
    reject ("float<2> v; out = v;", "scalar expression");
    reject ("float<2> v; out = v[2];", "out of bounds");
    reject ("float<2> v; v[-1] = 1; out = 0;", "out of bounds");
    reject ("float<2> v; int i = 1; out = v[i];", "integer literal");
    reject ("let v = float<2>(0); v[0] = 1; out = 0;", "immutable local");
}

TEST (YdspSemanticAnalyzerTests, RejectsConstantOutOfBoundsIndices)
{
    for (const auto* expression : { "table[-1]", "table[2]", "voices[2].level", "voices[0].taps[2]" })
    {
        for (const bool write : { false, true })
        {
            YdspDiagnostics diagnostics;
            const auto source = String (R"YDSP(
                processor P {
                    output stream out;
                    state float table[2];
                    struct Voice { float taps[2]; float level; }
                    state Voice voices[2];
                    process {
            )YDSP") + (write ? String (expression) + " = 1.0; out = 0.0;" : "out = " + String (expression) + ";")
                + "} } graph G { output stream y; node p = P; connection { p.out -> y; } }";
            analyze (source, diagnostics);
            ASSERT_TRUE (diagnostics.hasErrors()) << expression;
            EXPECT_TRUE (diagnostics.toString().contains ("out of bounds")) << diagnostics.toString();
        }
    }
}

TEST (YdspSemanticAnalyzerTests, AnalyzesPassThroughGraph)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P { input stream in; output stream out; process { out = in; } }
        graph G { input stream a; output stream b; node p = P; connection { a -> p.in; p.out -> b; } }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors());
    ASSERT_NE (nullptr, analyzed);

    EXPECT_EQ (1u, analyzed->processors.size());
    EXPECT_EQ (1u, analyzed->graph.inputStreams.size());
    EXPECT_EQ (1u, analyzed->graph.outputStreams.size());
    ASSERT_EQ (1u, analyzed->graph.nodes.size());
    EXPECT_EQ ("p", analyzed->graph.nodes[0].instanceName);

    ASSERT_EQ (2u, analyzed->graph.edges.size());
    EXPECT_EQ (-1, analyzed->graph.edges[0].srcNode);
    EXPECT_EQ (0, analyzed->graph.edges[0].srcStream);
    EXPECT_EQ (0, analyzed->graph.edges[0].dstNode);
    EXPECT_EQ (-1, analyzed->graph.edges[1].dstNode);

    ASSERT_EQ (1u, analyzed->graph.topoOrder.size());
    EXPECT_EQ (0, analyzed->graph.topoOrder[0]);
}

TEST (YdspSemanticAnalyzerTests, AnalyzesSampleProcessorWithPrevAndParams)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor OnePole {
            input stream in;
            output stream out;
            input parameter float a = 0.5;
            output parameter float level;
            state float z;
            process {
                out = (1 - a) * in + a * out';
                z = 0.999 * z + in;
                level = abs (z);
            }
        }
        graph G { input stream x; output stream y; node f = OnePole; connection { x -> f.in; f.out -> y; } }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors());
    ASSERT_NE (nullptr, analyzed);

    const auto& processor = analyzed->processors[0];
    EXPECT_EQ (YdspProcessMode::sample, processor.mode);
    EXPECT_EQ (1u, processor.inputValues.size());
    EXPECT_EQ (1u, processor.outputValues.size());
    EXPECT_EQ (1u, processor.states.size());
}

TEST (YdspSemanticAnalyzerTests, AnalyzesBlockProcessorWithLoop)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor Delay {
            input stream in;
            output stream out;
            state float mem[256];
            state int wp;
            process block {
                for i in 0..blockSize {
                    mem[wp] = in[i];
                    out[i] = mem[wp];
                    wp = wp + 1;
                }
            }
        }
        graph G { input stream x; output stream y; node d = Delay; connection { x -> d.in; d.out -> y; } }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors());
    ASSERT_NE (nullptr, analyzed);

    const auto& processor = analyzed->processors[0];
    EXPECT_EQ (YdspProcessMode::block, processor.mode);
}

TEST (YdspSemanticAnalyzerTests, CompilesIndexedStreamAccessInBlockHelpers)
{
    YdspCompiler compiler;
    auto result = compiler.compile (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float last;
            func copyAt (i: int): float { out[i] = in[i]; return out[i]; }
            process block { for i in 0..blockSize { last = copyAt (i); } }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP");
    EXPECT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();
}

TEST (YdspSemanticAnalyzerTests, RejectsBareStreamsInBlockHelpers)
{
    YdspDiagnostics diagnostics;
    analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            func copy (): float { out = in; return 0.0; }
            process block { out[0] = copy(); }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP", diagnostics);
    EXPECT_TRUE (diagnostics.toString().contains ("Array 'in' must be indexed")) << diagnostics.toString();
    EXPECT_TRUE (diagnostics.toString().contains ("Output stream 'out' must be indexed")) << diagnostics.toString();
}

TEST (YdspSemanticAnalyzerTests, AnalyzesConstantLoopBound)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor Taps {
            input stream in;
            output stream out;
            state float mem[16];
            process block {
                for i in 0..4 { out[i] = mem[i]; }
            }
        }
        graph G { input stream x; output stream y; node t = Taps; connection { x -> t.in; t.out -> y; } }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors());
    ASSERT_NE (nullptr, analyzed);
}

TEST (YdspSemanticAnalyzerTests, AllowsSameLocalNameInProcessAndInit)
{
    YdspDiagnostics diagnostics;

    // Each top-level body is its own scope: a `float x` in `process` must not
    // collide with (or shadow for) a same-named local in `init`.
    auto analyzed = analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process { float x = in; out = x; }
            init { float x = 2.0; }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);
}

TEST (YdspSemanticAnalyzerTests, BoundsALiteralStateArraySize)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[2000000];
            process { out = in; }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                             diagnostics);

    ASSERT_TRUE (diagnostics.hasErrors());

    bool sawBound = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("must not exceed 1000000"))
            sawBound = true;

    EXPECT_TRUE (sawBound) << diagnostics.toString();
}

TEST (YdspSemanticAnalyzerTests, BoundsAnExcessiveVoiceCount)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process { out = in; }
        }
        graph G { input stream x; output stream y; node p = P [9999]; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                             diagnostics);

    ASSERT_TRUE (diagnostics.hasErrors());

    bool sawBound = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("must not exceed 256"))
            sawBound = true;

    EXPECT_TRUE (sawBound) << diagnostics.toString();
}

TEST (YdspSemanticAnalyzerTests, RejectsAZeroRateFactor)
{
    YdspDiagnostics diagnostics;

    // A *0 / /0 node used to reach `declaredLatencySamples % rateMultiplier`
    // with a zero divisor (UB, and a crash in the analyzer); it must be a
    // diagnostics error instead.
    auto analyzed = analyze (R"YDSP(
        processor P { input stream in; output stream out; process { out = in; } }
        graph G { input stream x; output stream y; node p = P * 0; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                             diagnostics);

    ASSERT_TRUE (diagnostics.hasErrors());

    bool sawPositiveInteger = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("must be a positive integer"))
            sawPositiveInteger = true;

    EXPECT_TRUE (sawPositiveInteger) << diagnostics.toString();
}

TEST (YdspSemanticAnalyzerTests, AnalyzesGraphWithAlgebra)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor Gain { input stream in; output stream out; input parameter float g = 1; process { out = in * g; } }
        graph Chain {
            input stream dry;
            output stream wet;
            process = dry : Gain (g = 0.5) : wet;
        }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors());
    ASSERT_NE (nullptr, analyzed);

    const auto& graph = analyzed->graph;
    ASSERT_EQ (1u, graph.nodes.size());
    ASSERT_EQ (1u, graph.nodes[0].paramDefaults.size());
    EXPECT_EQ (YdspValueType::float32Type, graph.nodes[0].paramDefaults[0].type);
    EXPECT_EQ (0.5, graph.nodes[0].paramDefaults[0].asDouble);

    // dry -> gain.in, gain.out -> wet
    ASSERT_EQ (2u, graph.edges.size());
    EXPECT_EQ (-1, graph.edges[0].srcNode);
    EXPECT_EQ (0, graph.edges[0].srcStream);
    EXPECT_EQ (0, graph.edges[0].dstNode);
    EXPECT_EQ (0, graph.edges[0].dstStream);
    EXPECT_EQ (0, graph.edges[1].srcNode);
    EXPECT_EQ (-1, graph.edges[1].dstNode);
}

TEST (YdspSemanticAnalyzerTests, AnalyzesValueAndMeterEdges)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor Sat {
            input stream in;
            output stream out;
            input parameter float drive = 1;
            output parameter float level;
            process { out = tanh (in * drive); level = abs (out); }
        }
        graph G {
            input stream x;
            output stream y;
            output parameter float meter;
            input parameter float master = 0.8;
            node sat = Sat;
            connection {
                x -> sat.in;
                sat.out -> y;
                master -> sat.drive;
                sat.level -> meter;
            }
        }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors());
    ASSERT_NE (nullptr, analyzed);

    const auto& graph = analyzed->graph;
    ASSERT_EQ (1u, graph.valueEdges.size());
    EXPECT_EQ (0, graph.valueEdges[0].srcParam);
    EXPECT_EQ (0, graph.valueEdges[0].dstNode);
    EXPECT_EQ (0, graph.valueEdges[0].dstParam);

    ASSERT_EQ (1u, graph.meterEdges.size());
    EXPECT_EQ (0, graph.meterEdges[0].srcNode);
    EXPECT_EQ (0, graph.meterEdges[0].srcMeter);
    EXPECT_EQ (0, graph.meterEdges[0].dstMeter);
}

TEST (YdspSemanticAnalyzerTests, AnalyzesIdentityAlgebra)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        graph G {
            input stream x;
            output stream y;
            process = _;
        }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors());
    ASSERT_NE (nullptr, analyzed);

    ASSERT_EQ (1u, analyzed->graph.edges.size());
    EXPECT_EQ (-1, analyzed->graph.edges[0].srcNode);
    EXPECT_EQ (0, analyzed->graph.edges[0].srcStream);
    EXPECT_EQ (-1, analyzed->graph.edges[0].dstNode);
    EXPECT_EQ (0, analyzed->graph.edges[0].dstStream);
}

//==============================================================================

TEST (YdspSemanticAnalyzerTests, RejectsUnknownSymbol)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P { input stream in; output stream out; process { out = missing; } }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
    EXPECT_EQ (nullptr, analyzed);
}

TEST (YdspSemanticAnalyzerTests, RejectsTypeMismatch)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P { input stream in; output stream out; process { int x = 1.5; out = x; } }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
}

TEST (YdspSemanticAnalyzerTests, RejectsUnboundedLoop)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process block {
                let n = 4;
                for i in 0..(n * 2) { out[i] = in[i]; }
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
}

TEST (YdspSemanticAnalyzerTests, RejectsParamWriteInSampleMode)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float drive = 1;
            process { drive = drive + 1; out = in; }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
}

TEST (YdspSemanticAnalyzerTests, AllowsParamWriteInBlockMode)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float drive = 1;
            process block { drive = drive + 1; for i in 0..blockSize { out[i] = in[i] * drive; } }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors());
}

TEST (YdspSemanticAnalyzerTests, RejectsDelayPrimitiveInBlockMode)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process block {
                for i in 0..blockSize { out[i] = in[i]'; }
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
}

TEST (YdspSemanticAnalyzerTests, RejectsStreamIndexInSampleMode)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P { input stream in; output stream out; process { out[0] = in; } }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
}

TEST (YdspSemanticAnalyzerTests, RejectsArityMismatchInAlgebra)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor Mix { input stream a; input stream b; output stream out; process { out = a + b; } }
        graph G {
            input stream dry;
            output stream wet;
            process = dry : Mix : wet;
        }
    )YDSP",
                             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
}

TEST (YdspSemanticAnalyzerTests, RejectsUnconnectedGraphInput)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P { input stream in; output stream out; process { out = in; } }
        graph G {
            input stream a;
            input stream b;
            output stream y;
            node p = P;
            connection { a -> p.in; p.out -> y; }
        }
    )YDSP",
                             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
}

TEST (YdspSemanticAnalyzerTests, RejectsDuplicateSymbol)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z;
            state int z;
            process { out = in; }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
}

TEST (YdspSemanticAnalyzerTests, RejectsUnknownProcessorInGraph)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        graph G {
            input stream x;
            output stream y;
            node p = Nope;
            connection { x -> p.in; p.out -> y; }
        }
    )YDSP",
                             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
}

TEST (YdspSemanticAnalyzerTests, RejectsMultiChannelStream)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            input stream in[2];
            output stream out;
            process { out = in; }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
}

TEST (YdspSemanticAnalyzerTests, AcceptsSingleChannelStream)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            input stream in[1];
            output stream out;
            process { out = in; }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                             diagnostics);

    EXPECT_FALSE (diagnostics.hasErrors());
    ASSERT_NE (nullptr, analyzed);
}

TEST (YdspSemanticAnalyzerTests, AcceptsIntegerArgumentsToMinMaxClampAbsSign)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            output stream out;
            state int n;
            process {
                let mn = min (n, 3);
                let mx = max (n, -3);
                let cl = clamp (n, -10, 10);
                let ab = abs (n);
                let sg = sign (n);
                out = float32 (mn + mx + cl + ab + sg);
            }
        }
        graph G { output stream y; node p = P; connection { p.out -> y; } }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);
}

TEST (YdspSemanticAnalyzerTests, RejectsMixedIntAndFloatArgumentsToMin)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            output stream out;
            state int n;
            state float f;
            process { out = min (n, f); }
        }
        graph G { input event midi; output stream y; node p = P; connection { p.out -> y; } }
    )YDSP",
                             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
}

TEST (YdspSemanticAnalyzerTests, RejectsMixedIntAndFloatArgumentsToClamp)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            output stream out;
            state int n;
            state float f;
            process { out = clamp (n, 0, f); }
        }
        graph G { input event midi; output stream y; node p = P; connection { p.out -> y; } }
    )YDSP",
                             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
}

TEST (YdspSemanticAnalyzerTests, IntegerLiteralArgumentAloneStaysFloat)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            output stream out;
            process { out = min (3, 5); }
        }
        graph G { output stream y; node p = P; connection { p.out -> y; } }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);
}

TEST (YdspSemanticAnalyzerTests, WarnsOnUnknownEndpointAnnotationKey)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            output stream out;
            input parameter float cutoff = 100.0 [[ mim: 0.5 ]];
            process { out = cutoff; }
        }
        graph G { output stream y; node v = P; connection { v.out -> y; } }
    )YDSP",
                             diagnostics);

    ASSERT_NE (nullptr, analyzed);
    EXPECT_FALSE (diagnostics.hasErrors());

    bool foundExpectedWarning = false;

    for (int i = 0; i < diagnostics.getCount(); ++i)
    {
        const auto& item = diagnostics.getItem (i);

        if (item.severity == YdspSeverity::warning
            && item.message.contains ("mim")
            && item.message.contains ("name")
            && item.message.contains ("style"))
        {
            foundExpectedWarning = true;
        }
    }

    EXPECT_TRUE (foundExpectedWarning);
}

TEST (YdspSemanticAnalyzerTests, DoesNotWarnOnKnownEndpointAnnotationKeys)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            output stream out;
            input parameter float cutoff = 100.0 [[ name: "Cutoff", min: 0.0, max: 1000.0, unit: "Hz", step: 1.0, style: "knob", mid: 100.0, bipolar: true ]];
            process { out = cutoff; }
        }
        graph G { output stream y; node v = P; connection { v.out -> y; } }
    )YDSP",
                             diagnostics);

    ASSERT_NE (nullptr, analyzed);
    EXPECT_FALSE (diagnostics.hasErrors());

    for (int i = 0; i < diagnostics.getCount(); ++i)
        EXPECT_FALSE (diagnostics.getItem (i).message.contains ("Unknown endpoint annotation"))
            << diagnostics.getItem (i).message;
}

TEST (YdspSemanticAnalyzerTests, RejectsRecursionWithTwoReturnPathInputs)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor F { input stream a; input stream b; output stream out; process { out = a + b; } }
        graph G {
            input stream x;
            output stream y;
            process = x : F ~ F : y;
        }
    )YDSP",
                             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
}

TEST (YdspSemanticAnalyzerTests, RejectsAssignmentToLet)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process {
                let t = in;
                t = 0;
                out = t;
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
}

TEST (YdspSemanticAnalyzerTests, AnalyzesProcessorWithFunctionCall)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            func scale(x: float) : float {
                return x * 2.0;
            }
            process { out = scale(in); }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors());
    ASSERT_NE (nullptr, analyzed);
}

TEST (YdspSemanticAnalyzerTests, AnalyzesProcessorWithMultiParamFunction)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            func mix(a: float, b: float, t: float) : float {
                return a + (b - a) * t;
            }
            process { out = mix(in, out', 0.5); }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors());
    ASSERT_NE (nullptr, analyzed);
}

TEST (YdspSemanticAnalyzerTests, StaticIfSelectsOnlyTheLiveBlockPerSpecialization)
{
    YdspDiagnostics diagnostics;
    auto program = analyze (R"YDSP(
        let Limit = 1;
        processor P (N: int = 1) {
            input stream in; output stream out;
            state float buf[N];
            process {
                static if (N > Limit && size (buf) >= 2) { out = buf[1]; }
                else { out = in; }
            }
        }
        graph G { input stream x; output stream y; process = x : P : P (N = 2) : y; }
    )YDSP", diagnostics, false);
    ASSERT_NE (nullptr, program) << diagnostics.toString();
    ASSERT_EQ (2u, program->processors.size());
    for (const auto& processor : program->processors)
    {
        const auto& body = processor.decl->process->body;
        ASSERT_EQ (1u, body.size());
        ASSERT_EQ (YdspStmtKind::block, body[0]->kind);
        ASSERT_EQ (1u, body[0]->children.size());
        const auto& assignment = *body[0]->children[0];
        ASSERT_EQ (YdspStmtKind::assign, assignment.kind);
        EXPECT_EQ (processor.states[0]->arraySize == 1 ? YdspExprKind::identifier : YdspExprKind::index, assignment.value->kind);
    }
}

TEST (YdspSemanticAnalyzerTests, StaticIfSkipsDeadNamesAndNestedConditions)
{
    YdspDiagnostics diagnostics;
    auto program = analyze (R"YDSP(
        let K = 2;
        func next (x: float): float {
            static if (9007199254740993 == 9007199254740992) { return missing; }
            static if (false) { let K = missing; static if (x > 0) { return unknown; } }
            static if (K == 2) { return x; } else { return missing; }
        }
        processor P { output stream out; process { out = next (1.0); } }
        graph G { node p = P; output p.out; }
    )YDSP", diagnostics);
    ASSERT_NE (nullptr, program) << diagnostics.toString();
}

TEST (YdspSemanticAnalyzerTests, StaticIfRejectsRuntimeConditionsAndChecksLiveStatements)
{
    for (const auto* condition : { "sampleRate > 0", "in > 0", "true" })
    {
        YdspDiagnostics diagnostics;
        const auto source = String ("processor P { input stream in; output stream out; process { static if (") + condition
                          + ") { out = missing; } else { out = in; } } } graph G { input stream x; output stream y; process = x : P : y; }";
        EXPECT_EQ (nullptr, analyze (source, diagnostics));
        EXPECT_TRUE (diagnostics.toString().contains (String (condition) == "true" ? "missing" : "compile-time constant")) << diagnostics.toString();
    }
}

TEST (YdspSemanticAnalyzerTests, StaticForSubstitutesScopedIndicesBeforeNestedExpansion)
{
    YdspDiagnostics diagnostics;
    auto program = analyze (R"YDSP(
        processor P (N: int = 2) {
            output stream out;
            state float buf[N];
            process {
                static for i in 0..size (buf) {
                    let sample = buf[i];
                    static for j in 0..i + 1 {
                        static if (j <= i) { buf[j] = sample; }
                        else { missing = 1; }
                    }
                }
                static for i in 0..0 { missing = i; }
                static for i in 0..N let local = i;
                out = buf[0];
            }
        }
        graph G { node p = P; output p.out; }
    )YDSP", diagnostics, false);
    ASSERT_NE (nullptr, program) << diagnostics.toString();
    const auto& body = program->processors.front().decl->process->body;
    ASSERT_EQ (4u, body.size());
    ASSERT_EQ (2u, body[0]->children.size());
    for (size_t i = 0; i < 2; ++i)
    {
        const auto& iteration = body[0]->children[i]->children;
        ASSERT_EQ (2u, iteration.size());
        ASSERT_EQ (YdspExprKind::index, iteration[0]->value->kind);
        const auto& index = *iteration[0]->value->children.back();
        EXPECT_EQ (YdspExprKind::intLiteral, index.kind);
        EXPECT_EQ (static_cast<int> (i), index.integer);
        EXPECT_EQ (i + 1, iteration[1]->children.size());
    }
    EXPECT_TRUE (body[1]->children.empty());
    ASSERT_EQ (2u, body[2]->children.size());
    EXPECT_EQ (YdspStmtKind::block, body[2]->children.front()->kind);
}

TEST (YdspSemanticAnalyzerTests, RendersNestedStaticForWithDependentBounds)
{
    YdspCompiler compiler;
    auto result = compiler.compile (R"YDSP(
        processor P {
            output stream out;
            process {
                int sum = 0;
                static for i in 0..3 {
                    static for j in 0..i + 1 {
                        sum = sum + i * 10 + j;
                    }
                }
                out = float (sum);
            }
        }
        graph G { node p = P; output p.out; }
    )YDSP");
    ASSERT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();
    auto graph = std::move (result).getValue();
    ASSERT_TRUE (graph->prepare (48000.0, 1).wasOk());
    float sample = 0.0f;
    YdspOutputBuffer outputs[] { Span<float> (&sample, 1) };
    ASSERT_EQ (YdspProcessResult::ok, graph->process ({ {}, outputs, 1 }));
    EXPECT_FLOAT_EQ (84.0f, sample);
}

TEST (YdspSemanticAnalyzerTests, StaticForRejectsInvalidBoundsAndExcessiveExpansion)
{
    for (const auto* loop : { "1..3 {}", "0..-1 {}", "0..2.5 {}", "0..blockSize {}", "0..257 {}", "0..256 { static for j in 0..256 {} }" })
    {
        YdspDiagnostics diagnostics;
        const auto source = String ("processor P { output stream out; process { static for i in ") + loop
                          + " out = 0.0; } } graph G { node p = P; output p.out; }";
        EXPECT_EQ (nullptr, analyze (source, diagnostics)) << loop;
        EXPECT_TRUE (diagnostics.toString().contains ("static for")) << loop << diagnostics.toString();
    }
}

TEST (YdspSemanticAnalyzerTests, SharesProcessorSpecializationsByValue)
{
    YdspDiagnostics diagnostics;
    auto program = analyze (R"YDSP(
        let Taps = 4;
        processor Delay (N: int = 1, M: int = 2) {
            input stream in; output stream out;
            process { out = (in @ N) + (in @ M); }
        }
        graph G {
            input stream x; output stream y;
            process = x <: (Delay (N = Taps), Delay (M = 2, N = 4), Delay (N = 3)) :> y;
        }
    )YDSP", diagnostics, false);
    ASSERT_NE (nullptr, program) << diagnostics.toString();
    ASSERT_EQ (2u, program->processors.size());
    ASSERT_EQ (3u, program->graph.nodes.size());
    EXPECT_EQ ("Delay#0", program->graph.nodes[0].instanceName);
    EXPECT_EQ (program->graph.nodes[0].processor, program->graph.nodes[1].processor);
    EXPECT_NE (program->graph.nodes[0].processor, program->graph.nodes[2].processor);
}

TEST (YdspSemanticAnalyzerTests, ForwardsGraphConstantsAndSharesEquivalentVariants)
{
    YdspDiagnostics diagnostics;
    auto program = analyze (R"YDSP(
        let Long = 8;
        processor Value (Size: int = 1) { output stream y; process { y = float (Size); } }
        graph Patch (N: int = 4) [[ main ]] {
            node a = Wrap (Count = N);
            node b = Wrap (Count = Long);
            node c = Wrap (Count = 8);
            output a.y as first; output b.y as second; output c.y as third;
        }
        graph Wrap (Count: int = 2) { node child = Inner (N = Count); output child.y; }
        graph Inner (N: int = 3) { output stream y; process = Value (Size = N) : y; }
    )YDSP", diagnostics, false);
    ASSERT_NE (nullptr, program) << diagnostics.toString();
    ASSERT_EQ (5u, program->ast->graphs.size());
    ASSERT_EQ (2u, program->processors.size());
    ASSERT_EQ (3u, program->graph.nodes.size());
    const auto& nodes = program->graph.nodes;
    EXPECT_EQ (4, nodes[0].processor->constants.front().second);
    EXPECT_EQ (8, nodes[1].processor->constants.front().second);
    EXPECT_EQ (nodes[1].processor, nodes[2].processor);
}

TEST (YdspSemanticAnalyzerTests, ForwardsGraphTypesToInlineProcessorsAndSharesEquivalentVariants)
{
    YdspDiagnostics diagnostics;
    auto program = analyze (R"YDSP(
        processor Source (T: type = float) { output stream T y; process { y = T (1); } }
        graph Stage (Sample: type = float64) {
            output stream Sample y;
            process = Source (T = Sample) : y;
        }
        graph Main [[ main ]] {
            node a = Stage;
            node b = Stage (Sample = float);
            node c = Stage (Sample = float32);
            output a.y as wide; output b.y as left; output c.y as right;
        }
    )YDSP", diagnostics, false);
    ASSERT_NE (nullptr, program) << diagnostics.toString();
    EXPECT_EQ (3u, program->ast->graphs.size());
    ASSERT_EQ (3u, program->graph.outputStreams.size());
    EXPECT_EQ (YdspPrimitiveType::float64Type, program->graph.outputStreams[0]->type);
    EXPECT_EQ (YdspPrimitiveType::float32Type, program->graph.outputStreams[1]->type);
}

TEST (YdspSemanticAnalyzerTests, KeepsGraphDefaultsSeparateFromRuntimeOverrides)
{
    YdspDiagnostics diagnostics;
    auto program = analyze (R"YDSP(
        processor Scale (N: int = 1) {
            input parameter float gain = 1.0;
            output stream y;
            process { y = gain * float (N); }
        }
        graph Stage (N: int32 = 4) {
            node s = Scale (N = N);
            input s.gain; output s.y;
        }
        graph G [[ main ]] {
            node a = Stage;
            node b = Stage (N = 4, gain = 0.5);
            output a.y as left; output b.y as right;
        }
    )YDSP", diagnostics, false);
    ASSERT_NE (nullptr, program) << diagnostics.toString();
    ASSERT_EQ (2u, program->ast->graphs.size());
    ASSERT_EQ (2u, program->graph.nodes.size());
    const auto& nodes = program->graph.nodes;
    EXPECT_EQ (4, nodes[0].processor->constants.front().second);
    EXPECT_EQ (nodes[0].processor, nodes[1].processor);
    ASSERT_EQ (1u, nodes[1].paramDefaults.size());
    EXPECT_EQ (0.5, nodes[1].paramDefaults[0].asDouble);
}

TEST (YdspSemanticAnalyzerTests, SpecializesStreamAndNodeWidthsBeforeExpansion)
{
    YdspDiagnostics diagnostics;
    auto program = analyze (R"YDSP(
        let Width = 1 + 1;
        processor Pass { input stream x; output stream y; process { y = x; } }
        graph Bank (N: int = 0) {
            input stream x[N]; output stream y[N];
            node p[N] = Pass;
            connection { x -> p.x; p.y -> y; }
        }
        graph Main [[ main ]] {
            input stream x[Width]; output stream y[Width], z[3];
            node a = Bank (N = Width);
            node b = Bank (N = 3);
            connection { x -> a.x; a.y -> y; a.y[0] -> b.x; b.y -> z; }
        }
    )YDSP", diagnostics, false);
    ASSERT_NE (nullptr, program) << diagnostics.toString();
    EXPECT_EQ (5u, program->graph.nodes.size());
}

TEST (YdspSemanticAnalyzerTests, RejectsInvalidGraphWidthsAfterSpecialization)
{
    const auto reject = [] (String source, String diagnostic)
    {
        YdspDiagnostics diagnostics;
        EXPECT_EQ (nullptr, analyze (source, diagnostics));
        EXPECT_TRUE (diagnostics.toString().contains (diagnostic)) << diagnostics.toString();
    };
    reject ("graph G { input stream x[Missing]; }", "Unknown program constant or graph parameter 'Missing'");
    reject ("let K = 2.0; graph G { node p[K] = P; }", "integer program constant");
    reject ("let K = 4294967298; graph G { input stream x[K]; }", "channel count");
    reject ("let K = 2; processor P { input stream x[K]; output stream y; process { y = x; } } graph G { node p = P; input p.x; output p.y; }", "mono-only");
    reject ("graph Bank (N: int = 2) { node p[N] = P; } graph G [[ main ]] { node b = Bank (N = 0); }", "node array size");
    reject ("graph Bank (N: int = 2) { output stream y[N]; } graph G [[ main ]] { node b = Bank (N = 257); }", "channel count");
}

TEST (YdspSemanticAnalyzerTests, RejectsInvalidGraphRoutingIndices)
{
    const auto reject = [] (String source, String diagnostic)
    {
        YdspDiagnostics diagnostics;
        EXPECT_EQ (nullptr, analyze (source, diagnostics));
        EXPECT_TRUE (diagnostics.toString().contains (diagnostic)) << diagnostics.toString();
    };
    reject ("graph G { input stream x[2]; output stream y; process = x[Missing] : y; }", "Unknown program constant or graph parameter 'Missing'");
    reject ("graph G { input parameter int n; output p[n + 1].y; }", "Unknown program constant or graph parameter 'n'");
    reject ("graph G { connection { x[1 + 0.0] -> y; } }", "integer");
    reject ("graph G { connection { x -> p[1 == 1].y; } }", "integer");
    reject ("graph G (I: int = 0) { connection { x[I - 1] -> y; } }", "between 0 and 255");
    reject ("graph G (N: int = 2) { input stream x[1 / (N - 2)]; }", "division by zero");
    reject ("graph G { node p[2 % 0] = P; }", "division by zero");
    reject ("graph G { output p[(65536 * 65536) % 2].y; }", "overflow");
    reject ("graph G { node p[128 * 2 + 1] = P; }", "between 1 and 256");
    reject ("graph G (N: int = 2) { input stream x[N]; output stream y; process = x[N + 1] : y; }", "Stream channel index out of range");
    reject ("let K = 1.0; graph G { output p[K].y; }", "integer program constant");
    reject ("let K = -1; graph G { connection { x[K] -> y; } }", "between 0 and 255");
    reject ("let K = 4294967296; graph G { connection { x -> p[K].y; } }", "between 0 and 255");
    reject ("graph G (I: int = 2) { input stream x; output stream y[2]; connection { x -> y[I]; } }", "Stream channel index out of range");
    reject ("let K = 2; graph G { input stream x[2]; output stream y; process = x[K] : y; }", "Stream channel index out of range");
    reject ("processor P { output stream y; process { y = 1.0; } } "
            "graph Bank (I: int = 0) { node p[2] = P; output p[I].y; output p[1].y as z; } "
            "graph Main [[ main ]] { node a = Bank; node b = Bank (I = 2); }", "Node array index out of range");
}

TEST (YdspSemanticAnalyzerTests, RejectsInvalidGraphConstants)
{
    for (const auto* declaration : { "N: float = 1", "N: type = Unknown", "N: int", "N: int = -1",
                                     "T: type = float, U: type = float", "T: type = float, T: int = 1",
                                     "float: type = int", "K: type = float", "T: type",
                                     "N: int = 1, N: int = 2", "blockSize: int = 1", "y: int = 1", "K: int = 1" })
    {
        SCOPED_TRACE (declaration);
        YdspDiagnostics diagnostics;
        const auto source = String ("let K = 4; graph G (") + declaration
                          + ") { input stream x; output stream y; connection { x -> y; } }";
        EXPECT_EQ (nullptr, analyze (source, diagnostics));
        EXPECT_TRUE (diagnostics.hasErrors());
    }

    for (const auto* argument : { "N = 2.5", "N = -1", "N = blockSize", "N = 2147483648", "N = 2, N = 3", "M = 1",
                                  "T = 2", "T = Unknown", "T = float, T = float64", "T = N", "N = T" })
    {
        SCOPED_TRACE (argument);
        YdspDiagnostics diagnostics;
        const auto source = String ("graph Pass (N: int = 4, T: type = float) { input stream x; output stream y; connection { x -> y; } } "
                                    "graph G (N: int = 1, T: type = float) [[ main ]] { node p = Pass (")
                          + argument + "); input p.x; output p.y; }";
        EXPECT_EQ (nullptr, analyze (source, diagnostics));
        EXPECT_TRUE (diagnostics.hasErrors());
    }
}

TEST (YdspSemanticAnalyzerTests, ChecksGraphStreamTypesAfterSpecialization)
{
    YdspDiagnostics diagnostics;
    EXPECT_EQ (nullptr, analyze (R"YDSP(
        graph Pass (T: type = float) {
            input stream T x; output stream T y;
            connection { x -> y; }
        }
        graph Main [[ main ]] {
            input stream x;
            node p = Pass (T = float64);
            output p.y;
            connection { x -> p.x; }
        }
    )YDSP", diagnostics));
    EXPECT_TRUE (diagnostics.toString().contains ("types must match")) << diagnostics.toString();
}

TEST (YdspSemanticAnalyzerTests, ChecksGraphCyclesBeforeSpecializing)
{
    YdspDiagnostics diagnostics;
    EXPECT_EQ (nullptr, analyze ("graph A (N: int = 1) [[ main ]] { node b = B; } "
                                 "graph B { node a = A (N = 2); }", diagnostics));
    EXPECT_TRUE (diagnostics.toString().contains ("A -> B -> A")) << diagnostics.toString();
}

TEST (YdspSemanticAnalyzerTests, BoundsDistinctGraphSpecializations)
{
    String source = "graph Pass (N: int = 0) { input stream x; output stream y; connection { x -> y; } } graph G [[ main ]] { ";
    for (int i = 0; i < 66; ++i)
        source += "node p" + String (i) + " = Pass (N = " + String (i) + "); ";
    source += "input p0.x; output p0.y; }";
    YdspDiagnostics diagnostics;
    EXPECT_EQ (nullptr, analyze (source, diagnostics));
    EXPECT_TRUE (diagnostics.toString().contains ("64 additional graph specializations")) << diagnostics.toString();
}

TEST (YdspSemanticAnalyzerTests, SharesEquivalentTypeArgumentsAndResolvesStructFields)
{
    YdspDiagnostics diagnostics;
    auto program = analyze (R"YDSP(
        processor Hold (T: type = float) {
            struct Cell { T value; }
            state Cell cell;
            input stream T in;
            output stream T out;
            process { out = cell.value; cell.value = in; }
        }
        graph G {
            input stream x; output stream y;
            process = x : Hold : Hold (T = float32) : Hold (T = float) : y;
        }
    )YDSP", diagnostics, false);
    ASSERT_NE (nullptr, program) << diagnostics.toString();
    ASSERT_EQ (1u, program->processors.size());
    EXPECT_EQ (3u, program->graph.nodes.size());
}

TEST (YdspSemanticAnalyzerTests, RejectsInvalidTypeParameters)
{
    for (const auto* declaration : { "T: type = unknown", "T: type = float, U: type = float", "T: type = float, T: int = 1",
                                     "float: type = float", "sin: type = float", "out: type = float" })
    {
        SCOPED_TRACE (declaration);
        YdspDiagnostics diagnostics;
        const auto source = String ("processor P (") + declaration
                          + ") { output stream out; process { out = 1.0; } } graph G { output stream y; process = P : y; }";
        EXPECT_EQ (nullptr, analyze (source, diagnostics));
        EXPECT_TRUE (diagnostics.hasErrors());
    }

    for (const auto* argument : { "T = 1", "T = unknown", "T = float, T = float64", "T = float64" })
    {
        SCOPED_TRACE (argument);
        YdspDiagnostics diagnostics;
        const auto source = String ("processor P (T: type = float) { output stream T out; process { out = 1.0; } } "
                                    "graph G { output stream y; node p = P (")
                          + argument + "); connection { p.out -> y; } }";
        EXPECT_EQ (nullptr, analyze (source, diagnostics));
        EXPECT_TRUE (diagnostics.hasErrors());
    }
}

TEST (YdspSemanticAnalyzerTests, RejectsInvalidMultipleReturnsAndBindings)
{
    const auto check = [] (String body, String call)
    {
        SCOPED_TRACE ((body + call).toStdString());
        YdspDiagnostics diagnostics;
        const auto source = "func pair (x: float): (float, int) { " + body
                          + " } processor P { output stream out; process { " + call
                          + " } } graph G { output stream y; process = P : y; }";
        EXPECT_EQ (nullptr, analyze (source, diagnostics));
        EXPECT_TRUE (diagnostics.hasErrors());
    };
    for (const auto* body : { "return (x, 1, 2);", "return (x, x);", "if (x > 0.0) { return (x, 1); }", "return x;" })
        check (body, "let (a, b) = pair (1.0); out = a;");
    for (const auto* call : { "out = pair (1.0);", "let (a, b) = sin (1.0); out = a;",
                              "let (a, b, c) = pair (1.0); out = a;", "let (a, a) = pair (1.0); out = a;",
                              "let (a, b) = pair (1.0); b = 1; out = a;" })
        check ("return (x, 1);", call);
}

TEST (YdspSemanticAnalyzerTests, ChecksScalarReturnsAgainstTheDeclaredType)
{
    const auto check = [] (String function, StringRef expected)
    {
        SCOPED_TRACE (function.toStdString());
        YdspDiagnostics diagnostics;
        const auto source = function + " processor P { output stream out; process { out = 0.0; } } graph G { node p = P; output p.out; }";
        EXPECT_EQ (nullptr, analyze (source, diagnostics));
        EXPECT_TRUE (diagnostics.toString().contains (expected)) << diagnostics.toString();
    };
    check ("func f (x: float): int { return x; }", "Cannot return a 'float32' value from a function of type 'int32'");
    check ("func f (x: float): int { return 1.5; }", "Cannot return a 'float32' value from a function of type 'int32'");
    check ("func f (x: float): bool { return 1; }", "Cannot return a 'int32' value from a function of type 'bool'");
    check ("func f (x: float): float { if (x > 0.5) { return; } return x; }", "Expected a return value of type 'float32'");
    check ("func f (x: float): float { if (x > 0.5) { return x; } }", "must return a value on every path");
    check ("func f (x: float): float { let y = x; }", "must return a value on every path");
}

TEST (YdspSemanticAnalyzerTests, ABooleanMatchWithBothArmsReturnsOnEveryPath)
{
    for (const auto* arms : { "true => { return 1.0; }, false => { return 2.0; }",
                              "false => { return 2.0; }, true => { return 1.0; }" })
    {
        SCOPED_TRACE (arms);
        YdspDiagnostics diagnostics;
        EXPECT_NE (nullptr, analyze (String (R"YDSP(
            func pick (x: float): float { match (x > 0.5) { ARMS } }
            processor P { output stream out; process { out = pick (0.0); } }
            graph G { node p = P; output p.out; }
        )YDSP").replace ("ARMS", arms), diagnostics)) << diagnostics.toString();
    }
}

TEST (YdspSemanticAnalyzerTests, RejectsReturnOutsideFunctions)
{
    for (const auto* body : { "process { out = 0.0; return; }",
                              "process { if (level > 0.5) { return; } out = 0.0; }",
                              "init { return; } process { out = 0.0; }",
                              "event midi (e: noteOn) { return; } process { out = 0.0; }" })
    {
        SCOPED_TRACE (body);
        YdspDiagnostics diagnostics;
        analyze (String (R"YDSP(
            processor P { input event midi; output stream out; state float level; BODY }
            graph G { node p = P; output p.out; }
        )YDSP").replace ("BODY", body), diagnostics);
        EXPECT_TRUE (diagnostics.toString().contains ("return is only allowed inside a function")) << diagnostics.toString();
    }
}

TEST (YdspSemanticAnalyzerTests, RejectsInvalidProcessorSizes)
{
    for (const auto* argument : { "N = 2.5", "N = true", "N = blockSize", "N = 0", "N = -1", "N = 2, N = 3", "N = 1000001", "N = 2147483648", "K = 4" })
    {
        SCOPED_TRACE (argument);
        YdspDiagnostics diagnostics;
        const auto source = String ("processor P (N: int = 1) { state float a[N]; output stream out; process { out = a[0]; } } "
                                    "graph G { output stream y; node p = P (")
                          + argument + "); connection { p.out -> y; } }";
        EXPECT_EQ (nullptr, analyze (source, diagnostics));
        EXPECT_TRUE (diagnostics.hasErrors());
    }

}

TEST (YdspSemanticAnalyzerTests, BoundsDistinctProcessorSpecializations)
{
    String source = "processor P (N: int = 1) { output stream y; process { y = float (N); } } graph G { output stream y; ";
    for (int i = 0; i < 66; ++i)
        source += "node p" + String (i) + " = P (N = " + String (i) + "); ";
    source += "connection { p0.y -> y; } }";
    YdspDiagnostics diagnostics;
    EXPECT_EQ (nullptr, analyze (source, diagnostics));
    EXPECT_TRUE (diagnostics.toString().contains ("64 additional processor specializations")) << diagnostics.toString();
}

TEST (YdspSemanticAnalyzerTests, RejectsInvalidProcessorConstantDeclarations)
{
    for (const auto* declaration : { "N: float = 1", "N: int", "N: int = 1, N: int = 2", "blockSize: int = 1",
                                     "out: int = 1", "level: int = 1", "K: int = 1" })
    {
        SCOPED_TRACE (declaration);
        YdspDiagnostics diagnostics;
        const auto source = String ("let K = 4; processor P (") + declaration
                          + ") { output stream out; process { float level = 1.0; out = level; } } "
                            "graph G { output stream y; node p = P; connection { p.out -> y; } }";
        EXPECT_EQ (nullptr, analyze (source, diagnostics));
        EXPECT_TRUE (diagnostics.hasErrors());
    }

    YdspDiagnostics diagnostics;
    EXPECT_EQ (nullptr, analyze ("processor P (N: int = 1) { input stream x; output stream y; process { y = x @ N; } } "
                                 "graph G { input stream x; output stream y; process = x : P (N = 65537) : y; }", diagnostics));
    EXPECT_TRUE (diagnostics.toString().contains ("65536")) << diagnostics.toString();
}

TEST (YdspSemanticAnalyzerTests, InfersGenericHelpersAtBothPrecisions)
{
    YdspDiagnostics diagnostics;
    auto program = analyze (R"YDSP(
        func twice<T> (x: T): T { T scale = T (2); return x * scale; }
        func twice (x: int): int { return x + x; }
        processor P {
            input stream x;
            output stream y;
            func pair<Sample> (a: Sample, b: Sample): (Sample, Sample) { return (twice (a), a + b); }
            process {
                let (a, b) = pair (x, x);
                let (c, d) = pair (float64 (x), float64 (a));
                y = a + b + float (c + d) + float (twice (1));
            }
        }
        graph G { input stream x; output stream y; process = x : P : y; }
    )YDSP", diagnostics);
    ASSERT_NE (nullptr, program) << diagnostics.toString();
}

TEST (YdspSemanticAnalyzerTests, RejectsInvalidOverloadsAndCyclesBySignature)
{
    const auto check = [] (String functions, String call, String expected)
    {
        YdspDiagnostics diagnostics;
        auto program = analyze (functions + " processor P { output stream out; process { out = " + call
                                    + "; } } graph G { output stream y; node p = P; connection { p.out -> y; } }",
                                diagnostics);
        EXPECT_TRUE (diagnostics.hasErrors());
        EXPECT_TRUE (diagnostics.toString().contains (expected)) << diagnostics.toString();
    };
    check ("func f (x: float): float { return x; } func f (y: float): int { return 1; }", "f (1.0)", "Duplicate function");
    check ("func f<T> (x: T): T { return x; } func f (x: float): float { return x; }", "f (1.0)", "Duplicate function");
    check ("func f<T> (x: float): T { return T (x); }", "f (1.0)", "Cannot infer");
    check ("func f<float> (x: float): float { return x; }", "f (1.0)", "cannot shadow");
    check ("func f<T> (x: T, y: T): T { return x + y; }", "f (float (1), float64 (2))", "No matching overload");
    check ("func f<T> (x: T): T { return x; }", "f (1)", "No matching overload");
    check ("func f (x: int, y: float): float { return y; } func f (x: float, y: int): float { return x; }",
           "f (1, 2)", "Ambiguous");
    check ("func f (x: int): float { return 1.0; } func f (x: float): float { return x; }", "f (true)", "No matching overload");
    check ("func f (x: int): float { return f (float (x)); } func f (x: float): float { return f (int (x)); }",
           "f (1)", "Mutual recursion");
}

TEST (YdspSemanticAnalyzerTests, RejectsMutuallyRecursiveTopLevelFunctions)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        func even (n: int) : int { return odd (n - 1); }
        func odd (n: int) : int { return even (n - 1); }
        processor P {
            input stream in;
            output stream out;
            process { out = even (1); }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                             diagnostics);

    ASSERT_TRUE (diagnostics.hasErrors());

    bool sawMutual = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("Mutual recursion detected"))
            sawMutual = true;

    EXPECT_TRUE (sawMutual) << diagnostics.toString();
}

TEST (YdspSemanticAnalyzerTests, BoundsTheInstructionsOfAnInlinedKernel)
{
    // Each function calls the one before it twice.
    String source = "func f0 (x: float): float { return x * 0.5; } ";
    for (int i = 1; i < 16; ++i)
    {
        const auto callee = "f" + String (i - 1);
        source += "func f" + String (i) + " (x: float): float { return " + callee + " (x) + " + callee + " (x * 0.5); } ";
    }
    source += "processor P { input stream in; output stream out; process { out = f15 (in); } } "
              "graph G { node p = P; input p.in; output p.out; }";

    YdspCompiler compiler;
    EXPECT_FALSE (compiler.compile (source).wasOk());
    const auto& diagnostics = compiler.getDiagnostics();
    EXPECT_EQ (1, diagnostics.getCount()) << diagnostics.toString();
    EXPECT_TRUE (diagnostics.toString().contains ("maximum of 65536 instructions")) << diagnostics.toString();
}

TEST (YdspSemanticAnalyzerTests, RejectsAFunctionArgumentWhoseTypeDoesNotFit)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            func id (x: int) : int { return x; }
            process {
                float w = in;
                out = id (w);
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                             diagnostics);

    ASSERT_TRUE (diagnostics.hasErrors());

    bool sawMismatch = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("parameter 1") && diagnostics.getItem (i).message.contains ("incompatible type"))
        {
            sawMismatch = true;
            EXPECT_TRUE (diagnostics.getItem (i).message.contains ("expected 'int32', got 'float32'"));
            EXPECT_EQ (8, diagnostics.getItem (i).range.startLine);
            EXPECT_EQ (diagnostics.getItem (i).range.startColumn + 1, diagnostics.getItem (i).range.endColumn);
        }

    EXPECT_TRUE (sawMismatch) << diagnostics.toString();
}

TEST (YdspSemanticAnalyzerTests, AcceptsAnImplicitlyConvertibleFunctionArgument)
{
    YdspDiagnostics diagnostics;

    // int32 -> float32 is an implicit widening, so passing an int local to a
    // float parameter must not be an error.
    auto analyzed = analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            func scale (x: float) : float { return x * 0.5; }
            process {
                int n = 1;
                out = scale (n);
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);
}

TEST (YdspSemanticAnalyzerTests, AnalyzesProcessorWithMultipleFunctions)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            output stream out;
            input event midi;
            state float freq;
            state float phase;
            func noteToFreq(pitch: float) : float {
                return 440.0 * pow(2.0, (pitch - 69.0) / 12.0);
            }
            func polyBlep(t: float, dt: float) : float {
                float r = 0.0;
                if (t < dt) {
                    r = -1.0;
                } else if (t > 1.0 - dt) {
                    r = 1.0;
                }
                return r;
            }
            event midi (e: noteOn) {
                freq = noteToFreq(e.pitch);
            }
            process {
                phase = phase + freq / sampleRate;
                out = polyBlep(phase, freq / sampleRate);
            }
        }
        graph G { input event midi; output stream y; node p = P[1]; connection { midi -> p.midi; p.out -> y; } }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors());
    ASSERT_NE (nullptr, analyzed);
}

TEST (YdspSemanticAnalyzerTests, RejectsRecursiveFunction)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            func recurse(x: float) : float {
                return recurse(x);
            }
            process { out = in; }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
}

TEST (YdspSemanticAnalyzerTests, AnalyzesFloat64AndInt64Program)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float64 acc = 0.0;
            input parameter int64   counter = 0;
            output parameter float64 level;
            state  float64 z;
            process {
                float64 d = 0.25;
                int64   j = 2;
                acc = acc + d;
                counter = counter + j;
                z = z * 0.999 + float64 (in);
                level = abs (z);
                out = in;
            }
        }
        graph G {
            input stream x;
            output stream y;
            input parameter float64 gacc = 1.0;
            input parameter int64 gcnt = 7;
            node p = P;
            connection { x -> p.in; p.out -> y; gacc -> p.acc; gcnt -> p.counter; }
        }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors());
    ASSERT_NE (nullptr, analyzed);

    const auto& processor = analyzed->processors[0];
    ASSERT_EQ (2u, processor.inputValues.size());
    EXPECT_EQ (YdspPrimitiveType::float64Type, processor.inputValues[0]->type);
    EXPECT_EQ (YdspPrimitiveType::int64Type, processor.inputValues[1]->type);
    EXPECT_EQ (YdspPrimitiveType::float64Type, processor.outputValues[0]->type);
    EXPECT_EQ (YdspPrimitiveType::float64Type, processor.states[0]->type);

    const auto& graph = analyzed->graph;
    ASSERT_EQ (2u, graph.inputValueDefaults.size());
    EXPECT_EQ (YdspValueType::float64Type, graph.inputValueDefaults[0].type);
    EXPECT_EQ (1.0, graph.inputValueDefaults[0].asDouble);
    EXPECT_EQ (YdspValueType::int64Type, graph.inputValueDefaults[1].type);
    EXPECT_EQ (7, graph.inputValueDefaults[1].asInt);

    ASSERT_EQ (1u, graph.nodes.size());
    ASSERT_EQ (2u, graph.nodes[0].paramDefaults.size());
    EXPECT_EQ (YdspValueType::float64Type, graph.nodes[0].paramDefaults[0].type);
    EXPECT_EQ (0.0, graph.nodes[0].paramDefaults[0].asDouble);
    EXPECT_EQ (YdspValueType::int64Type, graph.nodes[0].paramDefaults[1].type);
    EXPECT_EQ (0, graph.nodes[0].paramDefaults[1].asInt);
}

TEST (YdspSemanticAnalyzerTests, AllowsLiteralAdaptationAcrossWidths)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process {
                float64 d = 0.9 * 2.0;   // float literals adapt to float64
                int64   j = 2 * 3;       // int literals adapt to int64
                out = in * (1 - 0.5);    // int literal adapts to float32
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors());
    ASSERT_NE (nullptr, analyzed);
}

TEST (YdspSemanticAnalyzerTests, RejectsMixedWidthBinary)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process {
                float64 d = 0.5;
                out = in * d;   // float32 * float64 requires an explicit cast
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("Cannot mix 'float32' and 'float64'"))
            found = true;

    EXPECT_TRUE (found);
}

TEST (YdspSemanticAnalyzerTests, RejectsImplicitIntFloatMix)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process {
                int   i = 2;
                out = in * i;   // int32 * float32 requires an explicit cast
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
}

TEST (YdspSemanticAnalyzerTests, RejectsIntCondition)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process {
                int i = 1;
                if (i) { out = in; } else { out = 0; }
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
}

TEST (YdspSemanticAnalyzerTests, RejectsInt64Index)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float buf[16];
            process block {
                int64 j = 0;
                for i in 0..blockSize { buf[int32(j)] = in[i]; out[i] = buf[int32(j)]; }
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors());

    YdspDiagnostics diagnostics2;
    auto analyzed2 = analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float buf[16];
            process block {
                int64 j = 0;
                for i in 0..blockSize { buf[j] = in[i]; out[i] = buf[j]; }
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                              diagnostics2);

    EXPECT_TRUE (diagnostics2.hasErrors());
}

TEST (YdspSemanticAnalyzerTests, RejectsNarrowingAssignment)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process {
                float64 d = 0.5;
                float32 f = d;   // float64 -> float32 requires an explicit cast
                out = f;
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
}

TEST (YdspSemanticAnalyzerTests, CastsFixStrictViolations)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process {
                int     i = 2;
                float64 d = 0.5;
                float32 f = float32 (d);            // explicit narrowing
                out = in * float32 (i);             // explicit int -> float32
                float64 acc = float64 (out) + float64 (f);  // both float64
                acc = acc + float64 (in);
                out = float32 (acc);
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors());
    ASSERT_NE (nullptr, analyzed);
}

TEST (YdspSemanticAnalyzerTests, RejectsStreamTypeMismatchInGraph)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P { input stream float64 in; output stream out; process { out = float32(in); } }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
}

TEST (YdspSemanticAnalyzerTests, AnalyzesStructStateAndInit)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            struct Voice { float phase; float buf[8]; int idx; }
            Voice mono;
            Voice voices[4];
            init {
                mono.phase = 0.5;
                mono.buf[2] = 1.0;
                voices[1].idx = 3;
                voices[0].buf[0] = 0.25;
            }
            process {
                mono.idx = (mono.idx + 1) & 7;
                mono.buf[mono.idx] = in;
                out = mono.phase + mono.buf[(mono.idx - 3) & 7] + float (voices[1].idx);
                mono.phase = mono.phase + 0.25;
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                             diagnostics);

    EXPECT_FALSE (diagnostics.hasErrors());
    ASSERT_NE (nullptr, analyzed);
}

TEST (YdspSemanticAnalyzerTests, RejectsUnknownStructType)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            output stream out;
            Voice mono; // no struct named Voice
            process { out = mono.phase; }
        }
        graph G { input event midi; output stream y; node p = P; connection { p.out -> y; } }
    )YDSP",
                             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("Unknown struct type 'Voice'"))
            found = true;

    EXPECT_TRUE (found);
}

TEST (YdspSemanticAnalyzerTests, RejectsUnknownStructField)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            output stream out;
            struct Voice { float phase; }
            Voice mono;
            process { out = mono.volume; } // no such field
        }
        graph G { input event midi; output stream y; node p = P; connection { p.out -> y; } }
    )YDSP",
                             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("has no field 'volume'"))
            found = true;

    EXPECT_TRUE (found);
}

TEST (YdspSemanticAnalyzerTests, ResetsStateIndexAcrossProcessors)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor A {
            output stream out;
            struct Voice { float phase; }
            state Voice v;
            process { out = v.phase; }
        }
        processor B {
            output stream out;
            state int x;
            process { out = float (x.bogus); } // x is a plain int state, not struct-typed
        }
        graph G { output stream y; output stream z; node a = A; node b = B; connection { a.out -> y; b.out -> z; } }
    )YDSP",
                             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("'x' is not a struct-typed state"))
            found = true;

    EXPECT_TRUE (found) << diagnostics.toString();
}

TEST (YdspSemanticAnalyzerTests, RejectsStreamAccessInInit)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float gain;
            init { gain = in; } // streams are not accessible during init
            process { out = in * gain; }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("Streams are not accessible during init"))
            found = true;

    EXPECT_TRUE (found);
}

TEST (YdspSemanticAnalyzerTests, RejectsIndexedStreamAccessInBlockInit)
{
    for (const auto* access : { "gain = in[0];", "gain = out[0];", "out[0] = gain;" })
    {
        YdspDiagnostics diagnostics;
        const auto source = String (R"YDSP(
            processor P {
                input stream in;
                output stream out;
                state float gain;
                init { ACCESS }
                process block { out[0] = in[0]; }
            }
            graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
        )YDSP").replace ("ACCESS", access);
        analyze (source, diagnostics);
        EXPECT_TRUE (diagnostics.toString().contains ("during init")) << access << diagnostics.toString();
    }
}

TEST (YdspSemanticAnalyzerTests, RejectsTransitiveStreamAccessDuringInit)
{
    for (const auto* access : { "gain = in;", "out = gain;" })
    {
        YdspDiagnostics diagnostics;
        const auto source = String (R"YDSP(
            processor P {
                input stream in;
                output stream out;
                state float gain;
                func outer (): float { return inner(); }
                func inner (): float { ACCESS return gain; }
                init { gain = outer(); }
                process { out = in; }
            }
            graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
        )YDSP").replace ("ACCESS", access);
        analyze (source, diagnostics);
        EXPECT_TRUE (diagnostics.toString().contains ("during init")) << access << diagnostics.toString();
    }
}

TEST (YdspSemanticAnalyzerTests, RejectsIndexedStreamHelpersInInitAndEventHandlers)
{
    for (const auto* access : { "gain = in[0];", "gain = out[0];", "out[0] = gain;" })
    {
        YdspDiagnostics diagnostics;
        const auto source = String (R"YDSP(
            processor P {
                input stream in;
                output stream out;
                input event midi;
                state float gain;
                func outer (): float { return inner(); }
                func inner (): float { ACCESS return gain; }
                init { gain = outer(); }
                event midi (e: noteOn) { gain = outer(); }
                process block { out[0] = in[0]; }
            }
            graph G { input event midi; input stream x; output stream y; node p = P; connection { midi -> p.midi; x -> p.in; p.out -> y; } }
        )YDSP").replace ("ACCESS", access);
        analyze (source, diagnostics);
        EXPECT_TRUE (diagnostics.toString().contains ("during init")) << access << diagnostics.toString();
        EXPECT_TRUE (diagnostics.toString().contains ("inside event handlers")) << access << diagnostics.toString();
    }
}

TEST (YdspSemanticAnalyzerTests, AllowsStreamHelpersOutsideInitAndShadowedParametersInInit)
{
    YdspDiagnostics diagnostics;
    auto analyzed = analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float gain;
            func f (in: float): float { return in; }
            func f (i: int): float { return in; }
            init { gain = f (1.0); }
            process { out = f (0) * gain; }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP", diagnostics);
    ASSERT_NE (nullptr, analyzed) << diagnostics.toString();
}

TEST (YdspSemanticAnalyzerTests, SampleIntrinsicsRequireInt32Indices)
{
    for (const auto* call : { "readSample (0.5, 0)", "readSample (0, 0.5)", "readSample (0, 0, 0.5)",
                              "sampleFrames (true)", "sampleChannels (true)", "sampleSourceRate (2147483648)" })
    {
        YdspDiagnostics diagnostics;
        analyze (String ("processor P { output stream out; process { let x = ") + call
                     + "; out = 0; } } graph G { node p = P; output p.out; }",
                 diagnostics);
        EXPECT_TRUE (diagnostics.toString().contains ("requires int32 indices")) << call << diagnostics.toString();
    }
}

TEST (YdspSemanticAnalyzerTests, RejectsDelayPrimitiveInInit)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            output stream out;
            state float mem;
            init { mem = mem'; } // ' is only allowed in the per-sample body
            process { out = mem; }
        }
        graph G { input event midi; output stream y; node p = P; connection { p.out -> y; } }
    )YDSP",
                             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
}

TEST (YdspSemanticAnalyzerTests, RejectsBareStructStateAccess)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            output stream out;
            struct Voice { float phase; }
            Voice mono;
            process { out = mono; } // must use state.field
        }
        graph G { input event midi; output stream y; node p = P; connection { p.out -> y; } }
    )YDSP",
                             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
}

TEST (YdspSemanticAnalyzerTests, RejectsIndexingScalarStructField)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            output stream out;
            struct Voice { float phase; }
            Voice mono;
            process { out = mono.phase[1]; } // scalar field cannot be indexed
        }
        graph G { input event midi; output stream y; node p = P; connection { p.out -> y; } }
    )YDSP",
                             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
}

TEST (YdspSemanticAnalyzerTests, RejectsIntrinsicOnNonFloat)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process {
                int i = 2;
                out = sin (i);   // sin requires float operands
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
}

TEST (YdspSemanticAnalyzerTests, AcceptsBitwiseOpsOnInts)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process {
                int a = 60;
                int64 b = int64(-1);
                let c = a & 15;
                let d = a | 240;
                let ex = a ^ 85;
                let f = a << 3;
                let g = a >> 2;
                let h = ~a;
                let i = b & int64(a);
                let j = b >> 63;
                out = float (int64(c + d + ex + f + g + h) + i + j);
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                             diagnostics);

    EXPECT_FALSE (diagnostics.hasErrors());
    ASSERT_NE (nullptr, analyzed);
}

TEST (YdspSemanticAnalyzerTests, RejectsBitwiseOpsOnFloats)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process {
                out = in & 3;   // float32 & int32 is not allowed
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("Bitwise operators require integer operands"))
            found = true;

    EXPECT_TRUE (found);
}

TEST (YdspSemanticAnalyzerTests, RejectsBitwiseNotOnFloats)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process {
                out = ~in;   // float32 has no bitwise complement
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("'~' requires an integer operand"))
            found = true;

    EXPECT_TRUE (found);
}

TEST (YdspSemanticAnalyzerTests, RejectsMixedWidthBitwiseOps)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process {
                int64 x = int64(7);
                out = float (x ^ in);   // int64 ^ float32 is not allowed
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
}

//==============================================================================
// Event endpoints, handlers and voice banks

TEST (YdspSemanticAnalyzerTests, AnalyzesStreamFreeParameterProcessor)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor Voice {
            output stream out;
            input parameter float decay = 0.25;
            process { out = decay; }
        }
        graph G { output stream y; node v = Voice; connection { v.out -> y; } }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);
    ASSERT_EQ (1u, analyzed->graph.nodes.size());
    EXPECT_EQ (1u, analyzed->graph.nodes[0].paramDefaults.size());
}

TEST (YdspSemanticAnalyzerTests, AnalyzesEventDrivenProcessor)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor Voice {
            output stream out;
            input parameter float decay = 0.25;
            input event midi;
            state float freq;
            state float env;
            event midi (e: noteOn) {
                freq = e.pitch;
                env = e.velocity * decay;
            }
            event midi (e: noteOff) {
                env = 0.0;
            }
            process { out = env; }
        }
        graph G {
            input event midi;
            output stream y;
            node v = Voice[4];
            connection { midi -> v.midi; v.out -> y; }
        }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);
    ASSERT_EQ (1u, analyzed->processors.size());

    const auto& processor = analyzed->processors[0];
    EXPECT_EQ (1u, processor.inputEvents.size());
    ASSERT_EQ (2u, processor.eventHandlers.size());
    EXPECT_EQ (YdspEventShape::noteOn, processor.eventHandlers[0].shape);
    EXPECT_EQ (YdspEventShape::noteOff, processor.eventHandlers[1].shape);

    ASSERT_EQ (1u, analyzed->graph.nodes.size());
    EXPECT_EQ (4, analyzed->graph.nodes[0].voiceCount);
    EXPECT_TRUE (analyzed->graph.nodes[0].isEventDriven);
}

TEST (YdspSemanticAnalyzerTests, CompilesStructStateAccessInEventHandlers)
{
    YdspCompiler compiler;
    auto result = compiler.compile (R"YDSP(
        processor P {
            input event midi;
            output stream out;
            struct Voice { float level; float history[2]; }
            state Voice current;
            state Voice voices[2];
            event midi (e: noteOn) {
                current.level = e.velocity;
                voices[1].history[0] = current.level;
            }
            event midi (e: noteOff) { current.level = voices[1].history[0]; }
            process { out = current.level; }
        }
        graph G { input event midi; output stream y; node p = P; connection { midi -> p.midi; p.out -> y; } }
    )YDSP");
    EXPECT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();
}

TEST (YdspSemanticAnalyzerTests, ResolvesEventFieldsToFloat32)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor Voice {
            output stream out;
            input event midi;
            state float f;
            event midi (e: noteOn) {
                f = e.pitch + e.velocity;
            }
            process { out = f; }
        }
        graph G { input event midi; output stream y; node v = Voice; connection { midi -> v.midi; v.out -> y; } }
    )YDSP",
                             diagnostics);

    EXPECT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    EXPECT_NE (nullptr, analyzed);
}

TEST (YdspSemanticAnalyzerTests, AcceptsNamedEventInputsAtProcessorScope)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            input event midi1;
            input event midi2;
            process { }
        }
        graph G { input stream x; output stream y; connection { x -> y; } }
    )YDSP",
             diagnostics);

    EXPECT_FALSE (diagnostics.hasErrors());
}

TEST (YdspSemanticAnalyzerTests, AcceptsSingleMidiInputAtProcessorScope)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            input event midi;
            process { }
        }
        graph G { input stream x; output stream y; connection { x -> y; } }
    )YDSP",
             diagnostics);

    EXPECT_FALSE (diagnostics.hasErrors());
}

TEST (YdspSemanticAnalyzerTests, RejectsDuplicateEventEndpoint)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            input event midi;
            input event midi;
            process { }
        }
        graph G { output stream y; connection { } }
    )YDSP",
             diagnostics);

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("Duplicate event input 'midi'"))
            found = true;

    EXPECT_TRUE (found);
}

TEST (YdspSemanticAnalyzerTests, RejectsAnUnconnectedNodeEventInput)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            input event midi;
            output stream out;
            event midi (e: noteOn) { }
            process { out = 0; }
        }
        graph G {
            input event other;
            output stream y;
            node p = P;
            connection { p.out -> y; }
        }
    )YDSP",
             diagnostics);

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("Node 'p' input event 'midi' is not connected: it must be driven by at least one source"))
            found = true;

    EXPECT_TRUE (found);
}

TEST (YdspSemanticAnalyzerTests, RejectsDuplicateMidiEndpoint)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P { process { } }
        graph G {
            input event midi;
            input event midi;
            output stream y;
            node p = P;
        }
    )YDSP",
             diagnostics);

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("Duplicate event input 'midi'"))
            found = true;

    EXPECT_TRUE (found);
}

TEST (YdspSemanticAnalyzerTests, AcceptsSameShapeOnDifferentEventInputs)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            input event midi1;
            input event midi2;
            output stream out;
            state float f;
            event midi1 (e: noteOn) { f = e.pitch; }
            event midi2 (e: noteOn) { f = 0.0; }
            process { out = f; }
        }
        graph G {
            input event midi1;
            input event midi2;
            output stream y;
            node p = P;
            connection { midi1 -> p.midi1; midi2 -> p.midi2; p.out -> y; }
        }
    )YDSP",
             diagnostics);

    EXPECT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
}

TEST (YdspSemanticAnalyzerTests, RejectsHandlerForUnknownEndpoint)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            input event midi;
            event other (e: noteOn) { }
            process { }
        }
        graph G { output stream y; connection { } }
    )YDSP",
             diagnostics);

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("unknown event endpoint 'other'"))
            found = true;

    EXPECT_TRUE (found);
}

TEST (YdspSemanticAnalyzerTests, RejectsUnknownShapeInEventHandler)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            input event midi;
            event midi (e: foo) { }
            process { }
        }
        graph G { output stream y; connection { } }
    )YDSP",
             diagnostics);

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("Unknown event shape 'foo'"))
            found = true;

    EXPECT_TRUE (found);
}

TEST (YdspSemanticAnalyzerTests, RejectsDuplicateShapeHandlerOnSameInput)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            input event midi;
            event midi (e: noteOn) { }
            event midi (f: noteOn) { }
            process { }
        }
        graph G { output stream y; connection { } }
    )YDSP",
             diagnostics);

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("Duplicate event handler for shape 'noteOn' on input 'midi'"))
            found = true;

    EXPECT_TRUE (found);
}

TEST (YdspSemanticAnalyzerTests, RejectsEventFieldAccess)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            input event midi;
            state float f;
            event midi (e: noteOn) {
                f = e.bogus;
            }
            process { }
        }
        graph G { output stream y; connection { } }
    )YDSP",
             diagnostics);

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("Event 'noteOn' has no field 'bogus'")
            && diagnostics.getItem (i).message.contains ("'pitch', 'velocity', 'bendSemitones'"))
            found = true;

    EXPECT_TRUE (found);
}

TEST (YdspSemanticAnalyzerTests, AcceptsEveryProcessorScopeEventShape)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor Voice {
            output stream out;
            input event midi;
            state float f;
            state int i;
            event midi (e: noteOn)        { f = e.pitch + e.velocity + e.bendSemitones; if (e.isLegato) { f = 0.0; } }
            event midi (e: noteOff)       { f = e.pitch + e.velocity; }
            event midi (e: pitchBend)     { f = e.bendSemitones; }
            event midi (e: pressure)      { f = e.pressure; }
            event midi (e: slide)         { f = e.slide; }
            event midi (e: controlChange) { i = e.control; f = e.value; }
            event midi (e: programChange) { i = e.program; }
            process { out = f; }
        }
        graph G { input event midi; output stream y; node v = Voice; connection { midi -> v.midi; v.out -> y; } }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);
    ASSERT_EQ (1u, analyzed->processors.size());

    const auto& processor = analyzed->processors[0];
    ASSERT_EQ (7u, processor.eventHandlers.size());

    EXPECT_EQ (YdspEventShape::noteOn, processor.eventHandlers[0].shape);
    EXPECT_EQ (YdspEventShape::noteOff, processor.eventHandlers[1].shape);
    EXPECT_EQ (YdspEventShape::pitchBend, processor.eventHandlers[2].shape);
    EXPECT_EQ (YdspEventShape::pressure, processor.eventHandlers[3].shape);
    EXPECT_EQ (YdspEventShape::slide, processor.eventHandlers[4].shape);
    EXPECT_EQ (YdspEventShape::controlChange, processor.eventHandlers[5].shape);
    EXPECT_EQ (YdspEventShape::programChange, processor.eventHandlers[6].shape);
}

TEST (YdspSemanticAnalyzerTests, RejectsFieldBelongingToAnotherShape)
{
    struct Case
    {
        const char* shape;
        const char* field;
        const char* expectedFields;
    };

    for (const auto& testCase : { Case { "noteOff", "isLegato", "'pitch', 'velocity'" },
                                  Case { "pitchBend", "pitch", "'bendSemitones'" },
                                  Case { "controlChange", "pressure", "'control', 'value'" } })
    {
        YdspDiagnostics diagnostics;

        analyze ("processor P { output stream out; input event midi; state float f; event midi (e: " + String (testCase.shape) + ") { f = e." + String (testCase.field) + "; } process { out = f; } } graph G { input event midi; output stream y; node p = P; connection { p.out -> y; } }",
                 diagnostics);

        bool found = false;
        for (int i = 0; i < diagnostics.getCount(); ++i)
            if (diagnostics.getItem (i).message.contains (String ("Event '") + testCase.shape + "' has no field '" + testCase.field + "'")
                && diagnostics.getItem (i).message.contains (testCase.expectedFields))
                found = true;

        EXPECT_TRUE (found) << testCase.shape << "." << testCase.field << ": " << diagnostics.toString();
    }
}

TEST (YdspSemanticAnalyzerTests, ParsesVoiceModeAnnotationsOnNodes)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor Voice {
            output stream out;
            input event midi;
            state float f;
            event midi (e: noteOn) { f = e.pitch; }
            process { out = f; }
        }
        graph G {
            input event midi;
            output stream leadOut;
            output stream bassOut;
            node lead = Voice[4] [[ mode: poly, stealing: newest ]];
            node bass = Voice    [[ mode: mono, priority: low ]];
            connection { midi -> lead.midi; midi -> bass.midi; lead.out -> leadOut; bass.out -> bassOut; }
        }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);
    ASSERT_EQ (2u, analyzed->graph.nodes.size());

    EXPECT_EQ (YdspVoiceMode::poly, analyzed->graph.nodes[0].voiceMode);
    EXPECT_EQ (YdspVoiceStealing::newest, analyzed->graph.nodes[0].stealing);

    EXPECT_EQ (YdspVoiceMode::mono, analyzed->graph.nodes[1].voiceMode);
    EXPECT_EQ (YdspMonoPriority::low, analyzed->graph.nodes[1].monoPriority);

    // Unannotated defaults must reproduce the previous behavior exactly.
    EXPECT_EQ (YdspVoiceStealing::oldest, analyzed->graph.nodes[1].stealing);
    EXPECT_EQ (YdspMonoPriority::last, analyzed->graph.nodes[0].monoPriority);
}

TEST (YdspSemanticAnalyzerTests, RejectsMonoModeWithAVoiceBank)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor Voice {
            output stream out;
            input event midi;
            state float f;
            event midi (e: noteOn) { f = e.pitch; }
            process { out = f; }
        }
        graph G {
            input event midi;
            output stream y;
            node v = Voice[4] [[ mode: mono ]];
            connection { v.out -> y; }
        }
    )YDSP",
             diagnostics);

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("'mode: mono' and must declare exactly one voice"))
            found = true;

    EXPECT_TRUE (found) << diagnostics.toString();
}

TEST (YdspSemanticAnalyzerTests, RejectsUnknownNodeAnnotations)
{
    struct Case
    {
        const char* annotation;
        const char* expected;
    };

    for (const auto& testCase : { Case { "mode: duo", "Unknown voice mode 'duo'" },
                                  Case { "stealing: quietest", "Unknown stealing policy 'quietest'" },
                                  Case { "priority: middle", "Unknown note priority 'middle'" },
                                  Case { "glide: 5", "Unknown node annotation 'glide'" } })
    {
        YdspDiagnostics diagnostics;

        analyze ("processor Voice { output stream out; input event midi; state float f; event midi (e: noteOn) { f = e.pitch; } process { out = f; } } graph G { input event midi; output stream y; node v = Voice [[ " + String (testCase.annotation) + " ]]; connection { v.out -> y; } }",
                 diagnostics);

        bool found = false;
        for (int i = 0; i < diagnostics.getCount(); ++i)
            if (diagnostics.getItem (i).message.contains (testCase.expected))
                found = true;

        EXPECT_TRUE (found) << testCase.annotation << ": " << diagnostics.toString();
    }
}

TEST (YdspSemanticAnalyzerTests, RejectsBareEventValue)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            input event midi;
            state float f;
            event midi (e: noteOn) {
                f = e;
            }
            process { }
        }
        graph G { output stream y; connection { } }
    )YDSP",
             diagnostics);

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("must be accessed via a member"))
            found = true;

    EXPECT_TRUE (found);
}

TEST (YdspSemanticAnalyzerTests, RejectsAssignmentToEventValue)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            input event midi;
            event midi (e: noteOn) {
                e.pitch = 3.0;
            }
            process { }
        }
        graph G { output stream y; connection { } }
    )YDSP",
             diagnostics);

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("Cannot assign to the event value"))
            found = true;

    EXPECT_TRUE (found);
}

TEST (YdspSemanticAnalyzerTests, RejectsDelayPrimitiveInEventHandler)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            input event midi;
            state float f;
            event midi (e: noteOn) {
                f = e.pitch' ;
            }
            process { }
        }
        graph G { output stream y; connection { } }
    )YDSP",
             diagnostics);

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("Delay primitives are not available inside event handlers"))
            found = true;

    EXPECT_TRUE (found);
}

TEST (YdspSemanticAnalyzerTests, RejectsSmoothInEventHandler)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            input event midi;
            input parameter float gain = 0.5;
            state float f;
            event midi (e: noteOn) {
                f = smooth (gain, 0.02);
            }
            process { }
        }
        graph G { output stream y; connection { } }
    )YDSP",
             diagnostics);

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("smooth() is not available inside event handlers"))
            found = true;

    EXPECT_TRUE (found) << diagnostics.toString();
}

TEST (YdspSemanticAnalyzerTests, RejectsSmoothInsideLoop)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            output stream out;
            input parameter float gain = 0.5;
            process {
                float acc = 0.0;
                for i in 0..4 { acc = acc + smooth (gain, 0.02); }
                out = acc;
            }
        }
        graph G { input event midi; output stream y; node p = P; connection { p.out -> y; } }
    )YDSP",
             diagnostics);

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("smooth() is only allowed in the per-sample body, outside loops"))
            found = true;

    EXPECT_TRUE (found) << diagnostics.toString();
}

TEST (YdspSemanticAnalyzerTests, RejectsSmoothInBlockModeBody)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            output stream out;
            input parameter float gain = 0.5;
            process block {
                out[0] = smooth (gain, 0.02);
            }
        }
        graph G { input event midi; output stream y; node p = P; connection { p.out -> y; } }
    )YDSP",
             diagnostics);

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("smooth() is only allowed in the per-sample body, outside loops"))
            found = true;

    EXPECT_TRUE (found) << diagnostics.toString();
}

TEST (YdspSemanticAnalyzerTests, RejectsHiddenStateThroughFunctionsWhereDirectUseIsRejected)
{
    const auto analyzeWith = [] (StringRef primitive, StringRef body, YdspDiagnostics& diagnostics)
    {
        return analyze (String (R"YDSP(
            func inner (x: float): float { return PRIMITIVE; }
            processor P {
                output stream out;
                state float level;
                func outer (x: float): float { return inner (x); }
                BODY
            }
            graph G { node p = P; output p.out; }
        )YDSP").replace ("PRIMITIVE", primitive).replace ("BODY", body), diagnostics);
    };

    for (const auto* primitive : { "x'", "x @ 4", "mem (x)", "smooth (x, 0.01)" })
    {
        SCOPED_TRACE (primitive);
        YdspDiagnostics accepted;
        EXPECT_NE (nullptr, analyzeWith (primitive, "process { out = outer (0.5); }", accepted)) << accepted.toString();

        for (const auto* body : { "init { level = outer (0.5); } process { out = level; }",
                                  "input event midi; event midi (e: noteOn) { level = outer (e.velocity); } process { out = level; }",
                                  "process { for i in 0..4 { level = outer (0.5); } out = level; }",
                                  "func looped (): float { for i in 0..4 { level = outer (0.5); } return level; } process { out = looped(); }",
                                  "process block { out[0] = outer (0.5); }" })
        {
            SCOPED_TRACE (body);
            YdspDiagnostics rejected;
            EXPECT_EQ (nullptr, analyzeWith (primitive, body, rejected));
            EXPECT_TRUE (rejected.toString().contains ("uses hidden state")) << rejected.toString();
        }
    }
}

TEST (YdspSemanticAnalyzerTests, FixedArityDiagnosticNamesSingleArgumentOnce)
{
    YdspDiagnostics diagnostics;
    analyze ("processor P { output stream out; process { out = sin (); } } "
             "graph G { output stream y; node p = P; connection { p.out -> y; } }",
             diagnostics);
    ASSERT_TRUE (diagnostics.hasErrors());
    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message == "Function 'sin' expects 1 argument, got 0")
            found = true;
    EXPECT_TRUE (found) << diagnostics.toString();
}

TEST (YdspSemanticAnalyzerTests, RejectsSmoothWithWrongArity)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            output stream out;
            input parameter float gain = 0.5;
            process { out = smooth (gain); }
        }
        graph G { input event midi; output stream y; node p = P; connection { p.out -> y; } }
    )YDSP",
             diagnostics);

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("Function 'smooth' expects")
            && diagnostics.getItem (i).message.contains ("got 1"))
            found = true;

    EXPECT_TRUE (found) << diagnostics.toString();
}

TEST (YdspSemanticAnalyzerTests, RejectsSmoothWithNonFloatOperand)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            output stream out;
            input parameter int steps = 4;
            process { out = smooth (steps, 0.02); }
        }
        graph G { input event midi; output stream y; node p = P; connection { p.out -> y; } }
    )YDSP",
             diagnostics);

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("smooth() requires float32 operands"))
            found = true;

    EXPECT_TRUE (found) << diagnostics.toString();
}

TEST (YdspSemanticAnalyzerTests, AcceptsSmoothingAnnotationOnFloatParameter)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float gain = 0.5 [[ smoothing: 0.02 ]];
            process { out = in * gain; }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                             diagnostics);

    EXPECT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);

    ASSERT_FALSE (analyzed->processors.empty());
}

TEST (YdspSemanticAnalyzerTests, RejectsSmoothingAnnotationOnOutputValue)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            output parameter float meter [[ smoothing: 0.02 ]];
            process { out = in; meter = in; }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
             diagnostics);

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("[[ smoothing ]] is only valid on an 'input parameter' parameter"))
            found = true;

    EXPECT_TRUE (found) << diagnostics.toString();
}

TEST (YdspSemanticAnalyzerTests, RejectsSmoothingAnnotationOnInputStream)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            input stream in [[ smoothing: 0.02 ]];
            output stream out;
            process { out = in; }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
             diagnostics);

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("[[ smoothing ]] is only valid on an 'input parameter' parameter"))
            found = true;

    EXPECT_TRUE (found) << diagnostics.toString();
}

TEST (YdspSemanticAnalyzerTests, RejectsSmoothingAnnotationOnNonFloat32Parameter)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter int steps = 4 [[ smoothing: 0.02 ]];
            process { out = in * float (steps); }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
             diagnostics);

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("[[ smoothing ]] requires a float32 parameter"))
            found = true;

    EXPECT_TRUE (found) << diagnostics.toString();
}

TEST (YdspSemanticAnalyzerTests, RejectsSmoothingAnnotationWithNonPositiveTimeConstant)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float gain = 0.5 [[ smoothing: 0.0 ]];
            process { out = in * gain; }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
             diagnostics);

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("[[ smoothing ]] requires a positive time constant"))
            found = true;

    EXPECT_TRUE (found) << diagnostics.toString();
}

TEST (YdspSemanticAnalyzerTests, RejectsSmoothingAnnotationInBlockModeProcessor)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float gain = 0.5 [[ smoothing: 0.02 ]];
            process block {
                for i in 0..blockSize { out[i] = in[i] * gain; }
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
             diagnostics);

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("[[ smoothing ]] requires a per-sample 'process { }' body"))
            found = true;

    EXPECT_TRUE (found) << diagnostics.toString();
}

TEST (YdspSemanticAnalyzerTests, RejectsSmoothingAnnotationOnGraphEndpoint)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input parameter float gain = 0.5;
            process { out = in * gain; }
        }
        graph G {
            input stream x;
            output stream y;
            input parameter float level = 0.5 [[ smoothing: 0.02 ]];
            node p = P;
            connection { x -> p.in; p.out -> y; }
        }
    )YDSP",
             diagnostics);

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("[[ smoothing ]] is not available on a graph endpoint"))
            found = true;

    EXPECT_TRUE (found) << diagnostics.toString();
}

TEST (YdspSemanticAnalyzerTests, SmoothingAnnotationLeavesEventHandlersReadingTheRawTarget)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            output stream out;
            input event midi;
            input parameter float decay = 0.5 [[ smoothing: 0.02 ]];
            state float env;
            event midi (e: noteOn) { env = e.velocity * decay; }
            process { out = env * decay; }
        }
        graph G { input event midi; output stream y; node p = P; connection { midi -> p.midi; p.out -> y; } }
    )YDSP",
                             diagnostics);

    EXPECT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    EXPECT_NE (nullptr, analyzed);
}

TEST (YdspSemanticAnalyzerTests, RejectsStreamAccessInEventHandler)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            input event midi;
            event midi (e: noteOn) {
                out = in;
            }
            process { out = in; }
        }
    )YDSP",
             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
}

TEST (YdspSemanticAnalyzerTests, RejectsBlockSizeInEventHandler)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            input event midi;
            state float f;
            event midi (e: noteOn) {
                f = blockSize;
            }
            process { }
        }
        graph G { output stream y; connection { } }
    )YDSP",
             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
}

TEST (YdspSemanticAnalyzerTests, RejectsNonConstantLoopBoundInEventHandler)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            input event midi;
            state float f;
            event midi (e: noteOn) {
                for i in 0 .. blockSize {
                    f = f + 1;
                }
            }
            process { }
        }
        graph G { output stream y; connection { } }
    )YDSP",
             diagnostics);

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("Loop bounds in an event handler must be compile-time constants"))
            found = true;

    EXPECT_TRUE (found);
}

TEST (YdspSemanticAnalyzerTests, RejectsBlockSizeLoopsThroughFunctionsInEventHandlers)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            input event midi;
            output stream out;
            state float table[64];
            func clear (): float {
                for i in 0..blockSize { table[wrapIndex (i, 64)] = 0.0; }
                return 0.0;
            }
            func restart (): float { return clear(); }
            event midi (e: noteOn) { table[0] = restart(); }
            process { out = table[0]; }
        }
        graph G { input event midi; output stream y; node p = P; connection { midi -> p.midi; p.out -> y; } }
    )YDSP",
             diagnostics);

    EXPECT_TRUE (diagnostics.toString().contains ("Function 'restart' loops over blockSize")) << diagnostics.toString();
}

TEST (YdspSemanticAnalyzerTests, AcceptsConstantLoopInEventHandler)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            output stream out;
            input event midi;
            state float f;
            event midi (e: noteOn) {
                for i in 0 .. 16 {
                    f = f + 1;
                }
            }
            process { out = 0; }
        }
        graph G {
            input event midi;
            output stream y;
            node p = P;
            connection { midi -> p.midi; p.out -> y; }
        }
    )YDSP",
                             diagnostics);

    EXPECT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    EXPECT_NE (nullptr, analyzed);
}

TEST (YdspSemanticAnalyzerTests, RejectsVoiceBankOnNonEventProcessor)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            output stream out;
            process { out = 0; }
        }
        graph G {
            output stream y;
            node v = P[8];
            connection { v.out -> y; }
        }
    )YDSP",
             diagnostics);

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("declares a voice bank ([N]) but processor 'P' has no event input"))
            found = true;

    EXPECT_TRUE (found);
}

TEST (YdspSemanticAnalyzerTests, OversampledVoiceBankHasOneConverterLatencyOnThePath)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor Voice {
            output stream out;
            input event midi;
            event midi (e: noteOn) { }
            process { out = 0; }
        }
        graph G {
            input event midi;
            output stream y;
            node v = Voice[4] * 2;
            connection { midi -> v.midi; v.out -> y; }
        }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);
    EXPECT_EQ (ydspOversamplerSincRadius, analyzed->graph.latencySamples);
}

TEST (YdspSemanticAnalyzerTests, RejectsZeroVoiceCount)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor Voice {
            output stream out;
            input event midi;
            process { out = 0; }
        }
        graph G {
            output stream y;
            node v = Voice[0];
            connection { v.out -> y; }
        }
    )YDSP",
             diagnostics);

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("must be a positive integer"))
            found = true;

    EXPECT_TRUE (found);
}

TEST (YdspSemanticAnalyzerTests, RejectsEventParamShadowing)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            input event midi;
            state float freq;
            event midi (freq: noteOn) {
                freq = 1.0;
            }
            process { }
        }
        graph G { output stream y; connection { } }
    )YDSP",
             diagnostics);

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("shadows an existing symbol"))
            found = true;

    EXPECT_TRUE (found);
}

TEST (YdspSemanticAnalyzerTests, RejectsEventDrivenProcessorWithInputStreamButNoOutputStream)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            input stream in;
            input event midi;
            event midi (e: noteOn) { }
            process { }
        }
        graph G {
            input stream x;
            output stream y;
            node p = P;
            connection { x -> p.in; x -> y; }
        }
    )YDSP",
             diagnostics);

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("must declare an output stream"))
            found = true;

    EXPECT_TRUE (found);
}

TEST (YdspSemanticAnalyzerTests, AcceptsEventDrivenProcessorWithSeveralOutputStreams)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            input event midi;
            output stream outL, outR;
            event midi (e: noteOn) { }
            process { outL = 0.0; outR = 0.0; }
        }
        graph G {
            input event midi;
            output stream l, r;
            node p = P[4];
            connection { midi -> p.midi; p.outL -> l; p.outR -> r; }
        }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);
    EXPECT_TRUE (analyzed->graph.nodes[0].isEventDriven);
    EXPECT_FALSE (analyzed->graph.nodes[0].isMidiOnly);
}

TEST (YdspSemanticAnalyzerTests, RejectsEventDrivenProcessorWithAnOutputStreamThatIsNotFloat32)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            input event midi;
            output stream float64 wide;
            output stream narrow;
            event midi (e: noteOn) { }
            process { wide = 0.0; narrow = 0.0; }
        }
        graph G {
            input event midi;
            output stream float64 x;
            output stream y;
            node p = P;
            connection { midi -> p.midi; p.wide -> x; p.narrow -> y; }
        }
    )YDSP",
             diagnostics);

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("must declare float32 output streams"))
            found = true;

    EXPECT_TRUE (found);
}

TEST (YdspSemanticAnalyzerTests, AcceptsEventDrivenProcessorWithNoStreamsAtAll)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            input event midi;
            output event noteOn;
            event midi (e: noteOn) {
                emit noteOn (pitch: e.pitch, velocity: e.velocity) -> noteOn;
            }
            process { }
        }
        graph G {
            input event midi;
            output event noteOn;
            node p = P;
            connection { midi -> p.midi; p.noteOn -> noteOn; }
        }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);
    EXPECT_TRUE (analyzed->graph.nodes[0].isEventDriven);
}

//==============================================================================
// Program-scope `let` constants

TEST (YdspSemanticAnalyzerTests, AcceptsTopLevelLetAsArraySizeLoopBoundAndValue)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        let taps = 8;
        let gain = 0.5;

        processor P {
            input stream in;
            output stream out;
            state float buf[taps];
            process {
                float sum = 0.0;
                for i in 0..taps { sum = sum + buf[i]; }
                buf[0] = in;
                out = sum * gain;
            }
        }
        graph G { input stream a; output stream b; node p = P; connection { a -> p.in; p.out -> b; } }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);

    ASSERT_EQ (1u, analyzed->processors.size());
    ASSERT_EQ (1u, analyzed->processors[0].states.size());
    EXPECT_EQ (8, analyzed->processors[0].states[0]->arraySize);
}

TEST (YdspSemanticAnalyzerTests, FoldsLetDefinedFromEarlierConstants)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        let base = 4;
        let taps = base * 2 + 1;

        processor P {
            input stream in;
            output stream out;
            state float buf[taps];
            process { buf[0] = in; out = buf[0]; }
        }
        graph G { input stream a; output stream b; node p = P; connection { a -> p.in; p.out -> b; } }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);
    EXPECT_EQ (9, analyzed->processors[0].states[0]->arraySize);
}

TEST (YdspSemanticAnalyzerTests, RejectsNonConstantLet)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        let bad = sampleRate;
        processor P { input stream in; output stream out; process { out = in; } }
        graph G { input stream a; output stream b; node p = P; connection { a -> p.in; p.out -> b; } }
    )YDSP",
             diagnostics);

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("not a compile-time constant"))
            found = true;

    EXPECT_TRUE (found);
}

TEST (YdspSemanticAnalyzerTests, RejectsDeclarationShadowingAProgramConstant)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        let taps = 8;
        processor P {
            input stream in;
            output stream out;
            state float taps;
            process { out = in; }
        }
        graph G { input stream a; output stream b; node p = P; connection { a -> p.in; p.out -> b; } }
    )YDSP",
             diagnostics);

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("redeclares the program constant"))
            found = true;

    EXPECT_TRUE (found);
}

TEST (YdspSemanticAnalyzerTests, RejectsUnknownConstantAsArraySize)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float buf[nope];
            process { out = in; }
        }
        graph G { input stream a; output stream b; node p = P; connection { a -> p.in; p.out -> b; } }
    )YDSP",
             diagnostics);

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("Unknown program constant"))
            found = true;

    EXPECT_TRUE (found);
}

//==============================================================================
// State initializers

TEST (YdspSemanticAnalyzerTests, LowersStateInitializersIntoTheInitBlock)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float feedback = 0.5;
            state float table[4] = { 1.0, 2.0 };
            process { out = in * feedback + table[0]; }
        }
        graph G { input stream a; output stream b; node p = P; connection { a -> p.in; p.out -> b; } }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);

    const auto* decl = analyzed->processors[0].decl;
    ASSERT_NE (nullptr, decl->init);
    EXPECT_EQ (3u, decl->init->body.size());
}

TEST (YdspSemanticAnalyzerTests, StateInitializersRunBeforeAnExplicitInitBlock)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float feedback = 0.5;
            init { feedback = feedback * 2.0; }
            process { out = in * feedback; }
        }
        graph G { input stream a; output stream b; node p = P; connection { a -> p.in; p.out -> b; } }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);

    const auto* decl = analyzed->processors[0].decl;
    ASSERT_NE (nullptr, decl->init);
    ASSERT_EQ (2u, decl->init->body.size());

    ASSERT_NE (nullptr, decl->init->body[0]->value);
    EXPECT_EQ (YdspExprKind::floatLiteral, decl->init->body[0]->value->kind);
}

TEST (YdspSemanticAnalyzerTests, RejectsTooManyStateInitializers)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float table[2] = { 1.0, 2.0, 3.0 };
            process { out = in + table[0]; }
        }
        graph G { input stream a; output stream b; node p = P; connection { a -> p.in; p.out -> b; } }
    )YDSP",
             diagnostics);

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("but holds only"))
            found = true;

    EXPECT_TRUE (found);
}

//==============================================================================
// State array size inference (`[]`) and the compile-time `size ()` intrinsic

TEST (YdspSemanticAnalyzerTests, InfersStateArraySizeFromTheInitializerListAndExposesItViaSize)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float melodyPitch[] = { 440.0, 554.37, 659.25, 880.0 };
            process {
                float sum = 0.0;
                for i in 0..size (melodyPitch) { sum = sum + melodyPitch[i]; }
                out = in + sum;
            }
        }
        graph G { input stream a; output stream b; node p = P; connection { a -> p.in; p.out -> b; } }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);

    ASSERT_EQ (1u, analyzed->processors.size());
    ASSERT_EQ (1u, analyzed->processors[0].states.size());
    EXPECT_EQ (4, analyzed->processors[0].states[0]->arraySize);

    // The four values become four `melodyPitch[i] = ...` statements in the
    // synthesized init kernel.
    ASSERT_NE (nullptr, analyzed->processors[0].decl->init);
    EXPECT_EQ (4u, analyzed->processors[0].decl->init->body.size());
}

TEST (YdspSemanticAnalyzerTests, SizeIntrinsicWorksOnExplicitlySizedAndConstantSizedArrays)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        let taps = 3;
        processor P {
            input stream in;
            output stream out;
            state float direct[8];
            state float named[taps];
            process {
                float acc = 0.0;
                for i in 0..size (direct) { acc = acc + direct[i]; }
                for j in 0..size (named)  { acc = acc + named[j]; }
                out = in + acc;
            }
        }
        graph G { input stream a; output stream b; node p = P; connection { a -> p.in; p.out -> b; } }
    )YDSP",
                             diagnostics);

    EXPECT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    EXPECT_NE (nullptr, analyzed);
}

TEST (YdspSemanticAnalyzerTests, SizeIntrinsicIsAConstantUsableInAnEventHandler)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            output stream out;
            input event midi;
            state float table[] = { 1.0, 0.5, 0.25 };
            event midi (e: noteOn) {
                for i in 0..size (table) { table[i] = table[i] * e.velocity; }
            }
            process { out = table[0]; }
        }
        graph G { input event midi; output stream b; node p = P; connection { midi -> p.midi; p.out -> b; } }
    )YDSP",
                             diagnostics);

    EXPECT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    EXPECT_NE (nullptr, analyzed);
}

TEST (YdspSemanticAnalyzerTests, SizeIntrinsicWorksOnStructArrayFields)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            struct Comb { float buf[64]; int wp; }
            input stream in;
            output stream out;
            state Comb comb;
            state Comb combs[4];
            process {
                float acc = 0.0;
                for i in 0..size (comb.buf)     { acc = acc + comb.buf[i]; }
                for j in 0..size (combs[0].buf) { acc = acc + combs[0].buf[j]; }
                comb.wp = size (comb.buf);
                out = in + acc;
            }
        }
        graph G { input stream a; output stream b; node p = P; connection { a -> p.in; p.out -> b; } }
    )YDSP",
                             diagnostics);

    EXPECT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    EXPECT_NE (nullptr, analyzed);
}

TEST (YdspSemanticAnalyzerTests, SizeIntrinsicOnABlockModeStreamResolvesToBlockSize)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process block {
                for i in 0..size (in) { out[i] = in[i]; }
            }
        }
        graph G { input stream a; output stream b; node p = P; connection { a -> p.in; p.out -> b; } }
    )YDSP",
                             diagnostics);

    EXPECT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    EXPECT_NE (nullptr, analyzed);
}

TEST (YdspSemanticAnalyzerTests, RejectsUnsizedArrayStateWithNoInitializerList)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float a[];
            process { out = in; }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
             diagnostics);

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("declares an array without a size"))
            found = true;

    EXPECT_TRUE (found);
}

TEST (YdspSemanticAnalyzerTests, RejectsUnsizedArrayStateWithAScalarInitializer)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float a[] = 5.0;
            process { out = in; }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
             diagnostics);

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("declares an array without a size"))
            found = true;

    EXPECT_TRUE (found);
}

TEST (YdspSemanticAnalyzerTests, RejectsEmptyInitializerListForAnUnsizedArrayState)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float a[] = {};
            process { out = in; }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
             diagnostics);

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("declares an array without a size"))
            found = true;

    EXPECT_TRUE (found);
}

TEST (YdspSemanticAnalyzerTests, RejectsUnsizedStructArrayState)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            struct Comb { float buf[2]; int wp; }
            input stream in;
            output stream out;
            state Comb combs[];
            process { out = in; }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
             diagnostics);

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("must state its size explicitly"))
            found = true;

    EXPECT_TRUE (found);
}

//==============================================================================
// samplePeriod and [[ init: ... ]]

TEST (YdspSemanticAnalyzerTests, AcceptsSamplePeriodBuiltin)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float phase;
            input event midi;
            event midi (e: noteOn) { phase = samplePeriod; }
            process { phase = phase + 100.0 * samplePeriod; out = in * phase; }
        }
        graph G { input event midi; input stream a; output stream b; node p = P; connection { midi -> p.midi; a -> p.in; p.out -> b; } }
    )YDSP",
                             diagnostics);

    EXPECT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    EXPECT_NE (nullptr, analyzed);
}

TEST (YdspSemanticAnalyzerTests, InitAnnotationSuppliesTheParameterDefault)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P { input stream in; output stream out; process { out = in; } }
        graph G {
            input stream a;
            output stream b;
            input parameter float rate [[ name: "Rate", min: 0.5, max: 12.0, init: 4 ]];
            input parameter float depth = 0.25 [[ init: 9 ]];
            node p = P;
            connection { a -> p.in; p.out -> b; }
        }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);
    ASSERT_EQ (2u, analyzed->graph.inputValueDefaults.size());

    EXPECT_DOUBLE_EQ (4.0, analyzed->graph.inputValueDefaults[0].asDouble);
    EXPECT_DOUBLE_EQ (0.25, analyzed->graph.inputValueDefaults[1].asDouble);
}

//==============================================================================
// Loop-variable scoping

TEST (YdspSemanticAnalyzerTests, SiblingLoopsMayReuseTheSameVariableName)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float a[4];
            state float b[4];
            process {
                for i in 0..4 { a[i] = in; }
                for i in 0..4 { b[i] = a[i]; }
                out = b[0];
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                             diagnostics);

    EXPECT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    EXPECT_NE (nullptr, analyzed);
}

TEST (YdspSemanticAnalyzerTests, RejectsLoopVariableUseAfterTheLoop)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float a[4];
            process {
                for i in 0..4 { a[i] = in; }
                out = a[i];
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
             diagnostics);

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("Unknown symbol 'i'"))
            found = true;

    EXPECT_TRUE (found);
}

//==============================================================================

TEST (YdspSemanticAnalyzerTests, RejectsANestedBlockRedeclaringAnOuterLocal)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process {
                let x = 1.0;
                { let x = 2.0; }
                out = in * x;
            }
        }
        graph G { input stream a; output stream b; node p = P; connection { a -> p.in; p.out -> b; } }
    )YDSP",
             diagnostics);

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("Duplicate symbol 'x'"))
            found = true;

    EXPECT_TRUE (found);
}

TEST (YdspSemanticAnalyzerTests, SiblingIfElseBranchesMayReuseTheSameLocalName)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process {
                if (in > 0.0) { let x = 1.0; out = in + x; }
                else { let x = -1.0; out = in + x; }
            }
        }
        graph G { input stream a; output stream b; node p = P; connection { a -> p.in; p.out -> b; } }
    )YDSP",
                             diagnostics);

    EXPECT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    EXPECT_NE (nullptr, analyzed);
}

TEST (YdspSemanticAnalyzerTests, SiblingIfElseBranchesMayDeclareDifferentTypesForTheSameName)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process {
                if (in > 0.0) { let x = 1.0; out = in + x; }
                else { let x = 1; out = in + float (x); }
            }
        }
        graph G { input stream a; output stream b; node p = P; connection { a -> p.in; p.out -> b; } }
    )YDSP",
                             diagnostics);

    EXPECT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    EXPECT_NE (nullptr, analyzed);
}

TEST (YdspSemanticAnalyzerTests, SiblingPlainBlocksMayReuseTheSameLocalName)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process {
                { let x = 1.0; out = in + x; }
                { let x = 2.0; out = in - x; }
            }
        }
        graph G { input stream a; output stream b; node p = P; connection { a -> p.in; p.out -> b; } }
    )YDSP",
                             diagnostics);

    EXPECT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    EXPECT_NE (nullptr, analyzed);
}

TEST (YdspSemanticAnalyzerTests, RejectsUseOfABlockScopedLocalAfterItsBlockEnds)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            process {
                if (in > 0.0) { let x = 1.0; out = x; }
                out = x;
            }
        }
        graph G { input stream a; output stream b; node p = P; connection { a -> p.in; p.out -> b; } }
    )YDSP",
             diagnostics);

    bool found = false;
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains ("Unknown symbol 'x'"))
            found = true;

    EXPECT_TRUE (found);
}

//==============================================================================
// The [[ role: voiceActivity ]] state annotation.

namespace
{

/** A voice processor with `activityDecl` spliced in as its only extra state. */
String voiceActivitySource (StringRef activityDecl)
{
    return String (R"YDSP(
        processor V {
            output stream out;
            input event midi;
            state float env;
            )YDSP")
         + activityDecl
         + R"YDSP(
            event midi (e: noteOn) { env = e.velocity; }
            event midi (e: noteOff) { env = 0.0; }
            process { out = env; }
        }
        graph G { input event midi; output stream y; node v = V[4]; connection { midi -> v.midi; v.out -> y; } }
    )YDSP";
}

/** Returns true if any diagnostic message contains `fragment`. */
bool anyDiagnosticContains (const YdspDiagnostics& diagnostics, StringRef fragment)
{
    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).message.contains (fragment))
            return true;

    return false;
}

} // namespace

TEST (YdspSemanticAnalyzerTests, RecordsVoiceActivityState)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (voiceActivitySource ("state int active [[ role: voiceActivity ]];"), diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);
    ASSERT_EQ (1u, analyzed->processors.size());

    const auto* activityState = analyzed->processors[0].activityState;
    ASSERT_NE (nullptr, activityState);
    EXPECT_EQ ("active", activityState->name);
    EXPECT_EQ (YdspPrimitiveType::int32Type, activityState->type);
}

TEST (YdspSemanticAnalyzerTests, LeavesVoiceActivityUnsetWithoutTheAnnotation)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (voiceActivitySource ("state int active;"), diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);
    ASSERT_EQ (1u, analyzed->processors.size());

    EXPECT_EQ (nullptr, analyzed->processors[0].activityState);
}

TEST (YdspSemanticAnalyzerTests, RejectsPersistentVoiceActivity)
{
    YdspDiagnostics diagnostics;
    analyze (voiceActivitySource ("state int active [[ role: voiceActivity, role: persistent ]];"), diagnostics);
    EXPECT_TRUE (anyDiagnosticContains (diagnostics, "no other role"));
}

TEST (YdspSemanticAnalyzerTests, RejectsUnknownStateRole)
{
    YdspDiagnostics diagnostics;

    analyze (voiceActivitySource ("state int active [[ role: whatever ]];"), diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
    EXPECT_TRUE (anyDiagnosticContains (diagnostics, "Unknown state role"));
}

TEST (YdspSemanticAnalyzerTests, RejectsUnknownStateAnnotationKey)
{
    YdspDiagnostics diagnostics;

    analyze (voiceActivitySource ("state int active [[ rol: voiceActivity ]];"), diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
    EXPECT_TRUE (anyDiagnosticContains (diagnostics, "Unknown state annotation"));
}

TEST (YdspSemanticAnalyzerTests, RejectsTwoVoiceActivityStates)
{
    YdspDiagnostics diagnostics;

    analyze (voiceActivitySource ("state int active [[ role: voiceActivity ]];\n"
                                  "            state int alsoActive [[ role: voiceActivity ]];"),
             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
    EXPECT_TRUE (anyDiagnosticContains (diagnostics, "more than one 'voiceActivity' state"));
}

TEST (YdspSemanticAnalyzerTests, RejectsNonIntVoiceActivityState)
{
    YdspDiagnostics diagnostics;

    analyze (voiceActivitySource ("state float active [[ role: voiceActivity ]];"), diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
    EXPECT_TRUE (anyDiagnosticContains (diagnostics, "must be a scalar 'int'"));
}

TEST (YdspSemanticAnalyzerTests, RejectsBoolVoiceActivityState)
{
    YdspDiagnostics diagnostics;

    analyze (voiceActivitySource ("state bool active [[ role: voiceActivity ]];"), diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
    EXPECT_TRUE (anyDiagnosticContains (diagnostics, "must be a scalar 'int'"));
}

TEST (YdspSemanticAnalyzerTests, RejectsArrayVoiceActivityState)
{
    YdspDiagnostics diagnostics;

    analyze (voiceActivitySource ("state int active[4] [[ role: voiceActivity ]];"), diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
    EXPECT_TRUE (anyDiagnosticContains (diagnostics, "must be a scalar 'int'"));
}

TEST (YdspSemanticAnalyzerTests, RejectsInitializedVoiceActivityState)
{
    YdspDiagnostics diagnostics;

    analyze (voiceActivitySource ("state int active = 1 [[ role: voiceActivity ]];"), diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
    EXPECT_TRUE (anyDiagnosticContains (diagnostics, "must not have an initializer"));
}

TEST (YdspSemanticAnalyzerTests, AcceptsVoiceActivityStateWithoutEventHandlers)
{
    YdspDiagnostics diagnostics;

    // The flag is not restricted to event-driven processors: a pure effect
    // (filter, delay, reverb) may declare it too, so a banked voice chain can
    // sleep a voice only once every member reports silence.
    auto analyzed = analyze (R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state int active [[ role: voiceActivity ]];
            process { out = in; }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);
    ASSERT_EQ (1u, analyzed->processors.size());

    const auto* activityState = analyzed->processors[0].activityState;
    ASSERT_NE (nullptr, activityState);
    EXPECT_EQ ("active", activityState->name);
}

//==============================================================================
// Rate changes

TEST (YdspSemanticAnalyzerTests, AcceptsUndersamplingOnANode)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor Sat { input stream in; output stream out; process { out = in * 0.5; } }
        graph G { input stream x; output stream y; node s = Sat / 2; connection { x -> s.in; s.out -> y; } }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);
    ASSERT_EQ (1u, analyzed->graph.nodes.size());
    EXPECT_EQ (2, analyzed->graph.nodes[0].rateDivider);
    EXPECT_EQ (ydspOversamplerLatencySamples * 2 + 1, analyzed->graph.latencySamples);
}

TEST (YdspSemanticAnalyzerTests, InputOnlyRateChangesCountOnlyTheInputFilter)
{
    YdspDiagnostics diagnostics;
    auto analyzed = analyze (R"YDSP(
        processor Meter { input stream in; output parameter float level; process { level = in; } }
        graph G {
            input stream x;
            output stream y;
            node fast = Meter * 4;
            node slow = Meter / 4;
            connection { x -> fast.in; x -> slow.in; x -> y; }
        }
    )YDSP", diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);
    ASSERT_EQ (2u, analyzed->graph.nodes.size());
    EXPECT_EQ (ydspOversamplerSincRadius, analyzed->graph.nodes[0].latencySamples);
    EXPECT_EQ (ydspOversamplerSincRadius * 4 + 3, analyzed->graph.nodes[1].latencySamples);
    EXPECT_EQ (0, analyzed->graph.latencySamples);
}

TEST (YdspSemanticAnalyzerTests, RejectsUndersamplingOnANonFloat32Stream)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor Sat { input stream float64 in; output stream float64 out; process { out = in * 0.5; } }
        graph G { input stream float64 x; output stream float64 y; node s = Sat / 4; connection { x -> s.in; s.out -> y; } }
    )YDSP",
             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
    EXPECT_TRUE (anyDiagnosticContains (diagnostics, "a rate change (*N or /N) is only supported on float32 streams"));
}

TEST (YdspSemanticAnalyzerTests, RejectsOversamplingOnANonFloat32Stream)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor Sat { input stream float64 in; output stream float64 out; process { out = in * 0.5; } }
        graph G { input stream float64 x; output stream float64 y; node s = Sat * 4; connection { x -> s.in; s.out -> y; } }
    )YDSP",
             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
    EXPECT_TRUE (anyDiagnosticContains (diagnostics, "a rate change (*N or /N) is only supported on float32 streams"));
    EXPECT_TRUE (anyDiagnosticContains (diagnostics, "declares stream 'in' as float64"));
}

TEST (YdspSemanticAnalyzerTests, AcceptsOversamplingOnFloat32Streams)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor Sat { input stream in; output stream out; process { out = in * 0.5; } }
        graph G { input stream x; output stream y; node s = Sat * 4; connection { x -> s.in; s.out -> y; } }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);
    ASSERT_EQ (1u, analyzed->graph.nodes.size());
    EXPECT_EQ (4, analyzed->graph.nodes[0].rateMultiplier);
}

//==============================================================================
// Feedback cycles

TEST (YdspSemanticAnalyzerTests, RejectsZeroDelayFeedback)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor Fork { input stream a; input stream b; output stream c; output stream d; process { c = a + b; d = a - b; } }
        processor Pass { input stream in; output stream out; process { out = in; } }
        graph G {
            input stream x;
            output stream y;
            node f = Fork;
            node p = Pass;
            connection { x -> f.a; p.out -> f.b; f.c -> p.in; f.d -> y; }
        }
    )YDSP",
             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
    EXPECT_TRUE (anyDiagnosticContains (diagnostics, "zero-delay feedback cycle"));
}

//==============================================================================
// Algebra-form shapes that used to read past the end of a port vector

TEST (YdspSemanticAnalyzerTests, RejectsSequencingPastAGraphOutputStream)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor Gain { input stream in; output stream out; process { out = in * 2; } }
        graph G { input stream dry; output stream wet; process = dry : wet : Gain; }
    )YDSP",
             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
    EXPECT_TRUE (anyDiagnosticContains (diagnostics, "left side of ':' has no output to connect from"));
}

TEST (YdspSemanticAnalyzerTests, RejectsSequencingIntoAGraphInputStream)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor Gain { input stream in; output stream out; process { out = in * 2; } }
        graph G { input stream dry; output stream wet; process = Gain : dry; }
    )YDSP",
             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
    EXPECT_TRUE (anyDiagnosticContains (diagnostics, "right side of ':' has no input to connect to"));
}

TEST (YdspSemanticAnalyzerTests, ParallelIdentityBecomesADirectWire)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor Gain { input stream in; output stream out; process { out = in * 2; } }
        graph G {
            input stream a;
            input stream b;
            output stream c;
            output stream d;
            process = (a , b) : (_ , Gain) : (c , d);
        }
    )YDSP",
                             diagnostics);

    ASSERT_NE (nullptr, analyzed) << diagnostics.toString();
    EXPECT_EQ (1u, analyzed->graph.nodes.size());
    EXPECT_EQ (3u, analyzed->graph.edges.size());
}

TEST (YdspSemanticAnalyzerTests, RejectsDanglingParallelIdentity)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor Gain { input stream in; output stream out; process { out = in * 2; } }
        graph G {
            input stream a;
            output stream c;
            process = (a : Gain : c) , _;
        }
    )YDSP",
             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
    EXPECT_TRUE (anyDiagnosticContains (diagnostics, "Unconnected identity"));
}

TEST (YdspSemanticAnalyzerTests, StillAcceptsIdentityOnBothSidesOfParallel)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor Gain { input stream in; output stream out; process { out = in * 2; } }
        graph G {
            input stream a;
            input stream b;
            output stream c;
            output stream d;
            process = (a , b) : (_ , _) : (Gain , Gain) : (c , d);
        }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);
    EXPECT_EQ (4u, analyzed->graph.edges.size());
}

//==============================================================================
// Fan-out, summing fan-in, and the zero-use rejections that replaced "connected exactly once"

namespace
{

constexpr const char* fanGainProcessor =
    "processor Gain { input stream in; output stream out; input parameter float g = 1.0; process { out = in * g; } }\n"
    "processor Mix { input stream a; input stream b; output stream out; process { out = a + b; } }\n";

std::unique_ptr<YdspAnalyzedProgram> analyzeFan (StringRef source, YdspDiagnostics& diagnostics)
{
    return analyze (String (fanGainProcessor) + source, diagnostics, false);
}

} // namespace

TEST (YdspSemanticAnalyzerTests, AcceptsFanOutFromAGraphInput)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyzeFan (R"YDSP(
        graph G {
            input stream x;
            output stream y;
            node a = Gain (g = 2.0);
            node b = Gain (g = 3.0);
            node m = Mix;
            connection { x -> a.in; x -> b.in; a.out -> m.a; b.out -> m.b; m.out -> y; }
        }
    )YDSP",
                                diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);

    int fromInput = 0;

    for (const auto& edge : analyzed->graph.edges)
        if (edge.srcNode == -1 && edge.srcStream == 0)
            ++fromInput;

    EXPECT_EQ (2, fromInput);
}

TEST (YdspSemanticAnalyzerTests, AcceptsFanOutFromANodeOutput)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyzeFan (R"YDSP(
        graph G {
            input stream x;
            output stream y;
            output stream tap;
            node a = Gain (g = 2.0);
            node b = Gain (g = 3.0);
            connection { x -> a.in; a.out -> b.in; a.out -> tap; b.out -> y; }
        }
    )YDSP",
                                diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);

    int fromA = 0;

    for (const auto& edge : analyzed->graph.edges)
        if (edge.srcNode == 0 && edge.srcStream == 0)
            ++fromA;

    EXPECT_EQ (2, fromA);
}

TEST (YdspSemanticAnalyzerTests, AcceptsSummingFanInIntoANodeInput)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyzeFan (R"YDSP(
        graph G {
            input stream x;
            input stream w;
            output stream y;
            node a = Gain (g = 1.0);
            connection { x -> a.in; w -> a.in; a.out -> y; }
        }
    )YDSP",
                                diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);

    int intoA = 0;

    for (const auto& edge : analyzed->graph.edges)
        if (edge.dstNode == 0 && edge.dstStream == 0)
            ++intoA;

    EXPECT_EQ (2, intoA);
}

TEST (YdspSemanticAnalyzerTests, AcceptsSummingFanInIntoAGraphOutput)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyzeFan (R"YDSP(
        graph G {
            input stream x;
            output stream y;
            node a = Gain (g = 2.0);
            node b = Gain (g = 3.0);
            connection { x -> a.in; x -> b.in; a.out -> y; b.out -> y; }
        }
    )YDSP",
                                diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);

    int intoY = 0;

    for (const auto& edge : analyzed->graph.edges)
        if (edge.dstNode == -1 && edge.dstStream == 0)
            ++intoY;

    EXPECT_EQ (2, intoY);
}

TEST (YdspSemanticAnalyzerTests, RejectsAnUnconnectedGraphInput)
{
    YdspDiagnostics diagnostics;

    analyzeFan (R"YDSP(
        graph G {
            input stream x;
            input stream unused;
            output stream y;
            node a = Gain (g = 1.0);
            connection { x -> a.in; a.out -> y; }
        }
    )YDSP",
                diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
    EXPECT_TRUE (anyDiagnosticContains (diagnostics, "Graph input 'unused' is not connected: it must feed at least one destination"));
}

TEST (YdspSemanticAnalyzerTests, RejectsAnUnconnectedGraphOutput)
{
    YdspDiagnostics diagnostics;

    analyzeFan (R"YDSP(
        graph G {
            input stream x;
            output stream y;
            output stream silent;
            node a = Gain (g = 1.0);
            connection { x -> a.in; a.out -> y; }
        }
    )YDSP",
                diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
    EXPECT_TRUE (anyDiagnosticContains (diagnostics, "Graph output 'silent' is not connected: it must be driven by at least one source"));
}

TEST (YdspSemanticAnalyzerTests, RejectsAnUnconnectedNodeInput)
{
    YdspDiagnostics diagnostics;

    analyzeFan (R"YDSP(
        graph G {
            input stream x;
            output stream y;
            node m = Mix;
            connection { x -> m.a; m.out -> y; }
        }
    )YDSP",
                diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
    EXPECT_TRUE (anyDiagnosticContains (diagnostics, "Node 'm' input 'b' is not connected: it must be driven by at least one source"));
}

TEST (YdspSemanticAnalyzerTests, RejectsAnUnconnectedNodeOutput)
{
    YdspDiagnostics diagnostics;

    analyzeFan (R"YDSP(
        graph G {
            input stream x;
            output stream y;
            node a = Gain (g = 1.0);
            node dangling = Gain (g = 1.0);
            connection { x -> a.in; a.out -> y; x -> dangling.in; }
        }
    )YDSP",
                diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
    EXPECT_TRUE (anyDiagnosticContains (diagnostics, "Node 'dangling' output 'out' is not connected: it must feed at least one destination"));
}

TEST (YdspSemanticAnalyzerTests, RejectsSummingFanInOnANonFloatStream)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor Bump { input stream int32 in; output stream int32 out; process { out = in + 1; } }
        graph G {
            input stream int32 x;
            input stream int32 w;
            output stream int32 y;
            node a = Bump;
            connection { x -> a.in; w -> a.in; a.out -> y; }
        }
    )YDSP",
             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
    EXPECT_TRUE (anyDiagnosticContains (diagnostics, "is driven by 2 sources, but implicit summing is only supported on float32 and float64 streams (this one is int32)"));
}

TEST (YdspSemanticAnalyzerTests, AcceptsFanOutOnANonFloatStream)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor Bump { input stream int32 in; output stream int32 out; process { out = in + 1; } }
        graph G {
            input stream int32 x;
            output stream int32 y;
            output stream int32 z;
            node a = Bump;
            node b = Bump;
            connection { x -> a.in; x -> b.in; a.out -> y; b.out -> z; }
        }
    )YDSP",
                             diagnostics,
                             false);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);
    EXPECT_EQ (4u, analyzed->graph.edges.size());
}

TEST (YdspSemanticAnalyzerTests, AcceptsSummingFanInOnAFloat64Stream)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor Wide { input stream float64 in; output stream float64 out; process { out = in * 2.0; } }
        graph G {
            input stream float64 x;
            output stream float64 y;
            node a = Wide;
            node b = Wide;
            connection { x -> a.in; x -> b.in; a.out -> y; b.out -> y; }
        }
    )YDSP",
                             diagnostics,
                             false);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);
    EXPECT_EQ (4u, analyzed->graph.edges.size());
}

//==============================================================================
// The split and merge algebra operators

namespace
{

constexpr const char* splitMergeProcessors =
    "processor Gain { input stream in; output stream out; input parameter float g = 1.0; process { out = in * g; } }\n"
    "processor Fork { input stream in; output stream a; output stream b; process { a = in; b = in * 0.5; } }\n"
    "processor Pair { input stream a; input stream b; output stream out; process { out = a + b; } }\n";

std::unique_ptr<YdspAnalyzedProgram> analyzeSplitMerge (StringRef source, YdspDiagnostics& diagnostics)
{
    return analyze (String (splitMergeProcessors) + source, diagnostics, false);
}

int countEdgesFromGraphInput (const YdspAnalyzedGraph& graph, int index)
{
    int count = 0;

    for (const auto& edge : graph.edges)
        if (edge.srcNode == -1 && edge.srcStream == index)
            ++count;

    return count;
}

int countEdgesIntoGraphOutput (const YdspAnalyzedGraph& graph, int index)
{
    int count = 0;

    for (const auto& edge : graph.edges)
        if (edge.dstNode == -1 && edge.dstStream == index)
            ++count;

    return count;
}

} // namespace

TEST (YdspSemanticAnalyzerTests, SplitsAndMergesAroundAParallelPair)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyzeSplitMerge (R"YDSP(
        graph G {
            input stream dry;
            output stream wet;
            process = dry <: (Gain (g = 2.0) , Gain (g = 3.0)) :> wet;
        }
    )YDSP",
                                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);

    EXPECT_EQ (4u, analyzed->graph.edges.size());
    EXPECT_EQ (2, countEdgesFromGraphInput (analyzed->graph, 0));
    EXPECT_EQ (2, countEdgesIntoGraphOutput (analyzed->graph, 0));
}

TEST (YdspSemanticAnalyzerTests, SplitRepeatsTheSourceChannelsCyclically)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyzeSplitMerge (R"YDSP(
        graph G {
            input stream x;
            output stream y;
            process = x : Fork <: (Pair , Pair) :> y;
        }
    )YDSP",
                                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);

    EXPECT_EQ (7u, analyzed->graph.edges.size());
    EXPECT_EQ (2, countEdgesIntoGraphOutput (analyzed->graph, 0));

    int fromForkA = 0;
    int fromForkB = 0;

    for (const auto& edge : analyzed->graph.edges)
    {
        if (edge.srcNode < 0)
            continue;

        if (analyzed->graph.nodes[static_cast<size_t> (edge.srcNode)].targetName() != "Fork")
            continue;

        if (edge.srcStream == 0)
            ++fromForkA;
        else
            ++fromForkB;
    }

    EXPECT_EQ (2, fromForkA);
    EXPECT_EQ (2, fromForkB);
}

TEST (YdspSemanticAnalyzerTests, RejectsANonDividingSplitArity)
{
    YdspDiagnostics diagnostics;

    analyzeSplitMerge (R"YDSP(
        graph G {
            input stream x;
            output stream y;
            process = x : Fork <: (Gain , Gain , Gain) :> y;
        }
    )YDSP",
                       diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
    EXPECT_TRUE (anyDiagnosticContains (diagnostics, "Arity mismatch in '<:' : the left side has 2 outputs, which does not divide the right side's 3 inputs"));
}

TEST (YdspSemanticAnalyzerTests, RejectsANonDividingMergeArity)
{
    YdspDiagnostics diagnostics;

    analyzeSplitMerge (R"YDSP(
        graph G {
            input stream x;
            output stream y;
            process = x <: (Gain , Gain , Gain) :> Pair : y;
        }
    )YDSP",
                       diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
    EXPECT_TRUE (anyDiagnosticContains (diagnostics, "Arity mismatch in ':>' : the right side has 2 inputs, which does not divide the left side's 3 outputs"));
}

TEST (YdspSemanticAnalyzerTests, IdentityDefaultsToArityOneOnTheSplitSide)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyzeSplitMerge (R"YDSP(
        graph G {
            input stream dry;
            output stream wet;
            process = dry : _ <: (Gain (g = 2.0) , Gain (g = 3.0)) :> wet;
        }
    )YDSP",
                                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);

    EXPECT_EQ (4u, analyzed->graph.edges.size());
    EXPECT_EQ (2, countEdgesFromGraphInput (analyzed->graph, 0));
    EXPECT_EQ (2, countEdgesIntoGraphOutput (analyzed->graph, 0));
}

TEST (YdspSemanticAnalyzerTests, IdentityDefaultsToArityOneOnTheMergeSide)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyzeSplitMerge (R"YDSP(
        graph G {
            input stream dry;
            output stream wet;
            process = dry <: (Gain (g = 2.0) , Gain (g = 3.0)) :> _ : wet;
        }
    )YDSP",
                                       diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);

    EXPECT_EQ (4u, analyzed->graph.edges.size());
    EXPECT_EQ (2, countEdgesFromGraphInput (analyzed->graph, 0));
    EXPECT_EQ (2, countEdgesIntoGraphOutput (analyzed->graph, 0));
}

TEST (YdspSemanticAnalyzerTests, SequentialCompositionStillRequiresEqualArities)
{
    YdspDiagnostics diagnostics;

    analyzeSplitMerge (R"YDSP(
        graph G {
            input stream x;
            output stream y;
            process = x : Pair : y;
        }
    )YDSP",
                       diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
    EXPECT_TRUE (anyDiagnosticContains (diagnostics, "Arity mismatch in ':' : the left side has 1 outputs but the right side has 2 inputs"));
}

//==============================================================================
// output event endpoints and the emit statement

TEST (YdspSemanticAnalyzerTests, RejectsInvalidCustomEventLayouts)
{
    for (const auto* declaration : { "event Pulse {}",
                                     "event Pulse { int n; bool n; }",
                                     "event Pulse { int n[2]; }",
                                     "event Pulse { float64 n; }",
                                     "event Pulse { int a; int b; int c; int d; }",
                                     "event noteOn { int n; }",
                                     "event A { int n; } event A { int n; }",
                                     "event A { int n; } event B { int n; } event C { int n; } event D { int n; } event E { int n; }" })
    {
        YdspDiagnostics diagnostics;
        analyze (String (declaration) + " graph G { input stream x; output stream y; connection { x -> y; } }", diagnostics);
        EXPECT_TRUE (diagnostics.hasErrors()) << declaration;
    }
}

TEST (YdspSemanticAnalyzerTests, ChecksCustomEventFieldsAtBothEnds)
{
    YdspDiagnostics diagnostics;
    analyze (R"YDSP(
        event Pulse { int step; bool gate; }
        processor P {
            input event bus;
            output event next;
            state int count;
            event bus (e: Pulse) { count = e.pitch; }
            process {
                emit Pulse (step: 3, step: 4) -> next;
                emit Pulse (step: true, gate: false, other: 0) -> next;
            }
        }
        graph G { input stream x; output stream y; connection { x -> y; } }
    )YDSP", diagnostics);
    EXPECT_TRUE (anyDiagnosticContains (diagnostics, "requires field 'gate' exactly once"));
    EXPECT_TRUE (anyDiagnosticContains (diagnostics, "requires field 'step' exactly once"));
    EXPECT_TRUE (anyDiagnosticContains (diagnostics, "for emit field 'step'"));
    EXPECT_TRUE (anyDiagnosticContains (diagnostics, "has no field 'other'"));
    EXPECT_TRUE (anyDiagnosticContains (diagnostics, "has no field 'pitch'"));
}

TEST (YdspSemanticAnalyzerTests, AcceptsOutputEventDeclarationMatchingShapeName)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            output event noteOn;
            process { }
        }
        graph G { input stream x; output stream y; connection { x -> y; } }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);
    ASSERT_EQ (1u, analyzed->processors[0].outputEvents.size());
    EXPECT_EQ ("noteOn", analyzed->processors[0].outputEvents[0]->name);
}

TEST (YdspSemanticAnalyzerTests, AcceptsOutputEventDeclarationWithAnArbitraryChannelName)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            output event notAShapeName;
            process { emit noteOn (pitch: 60, velocity: 0.8) -> notAShapeName; }
        }
        graph G { input stream x; output stream y; connection { x -> y; } }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);
    ASSERT_EQ (1u, analyzed->processors[0].outputEvents.size());
    EXPECT_EQ ("notAShapeName", analyzed->processors[0].outputEvents[0]->name);
}

TEST (YdspSemanticAnalyzerTests, RegistersOutputEventAtGraphScope)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P { output event noteOn; process { emit noteOn (pitch: 60, velocity: 0.8) -> noteOn; } }
        graph G {
            input stream x;
            output stream y;
            output event noteOn;
            node p = P;
            connection { x -> y; p.noteOn -> noteOn; }
        }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);
    ASSERT_EQ (1u, analyzed->graph.outputEvents.size());
    EXPECT_EQ ("noteOn", analyzed->graph.outputEvents[0]->name);
}

TEST (YdspSemanticAnalyzerTests, RejectsDuplicateOutputEventAtGraphScope)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        graph G {
            input stream x;
            output stream y;
            output event noteOn;
            output event noteOn;
            connection { x -> y; }
        }
    )YDSP",
             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
    EXPECT_TRUE (anyDiagnosticContains (diagnostics, "Duplicate event output 'noteOn'"));
}

TEST (YdspSemanticAnalyzerTests, RejectsEmitWithUnknownShape)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            output event noteOn;
            process { emit bogus () -> noteOn; }
        }
        graph G { input stream x; output stream y; connection { x -> y; } }
    )YDSP",
             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
    EXPECT_TRUE (anyDiagnosticContains (diagnostics, "Unknown event shape 'bogus'"));
}

TEST (YdspSemanticAnalyzerTests, RejectsEmitWithUnknownField)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            output event noteOn;
            process { emit noteOn (bogus: 1.0) -> noteOn; }
        }
        graph G { input stream x; output stream y; connection { x -> y; } }
    )YDSP",
             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
    EXPECT_TRUE (anyDiagnosticContains (diagnostics, "has no field 'bogus'"));
}

TEST (YdspSemanticAnalyzerTests, RejectsInvalidDelayAndUnknownCancellationTarget)
{
    YdspDiagnostics diagnostics;
    analyze (R"YDSP(
        processor P {
            output event notes;
            process {
                emit noteOn (pitch: 60, velocity: 0.8) -> notes after true;
                cancel nope;
            }
        }
        graph G { input stream x; output stream y; connection { x -> y; } }
    )YDSP", diagnostics);
    EXPECT_TRUE (anyDiagnosticContains (diagnostics, "Emit delay must be int32"));
    EXPECT_TRUE (anyDiagnosticContains (diagnostics, "Unknown emit target 'nope'"));
}

TEST (YdspSemanticAnalyzerTests, RejectsEmitToUnknownTarget)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            output event noteOn;
            process { emit noteOn (pitch: 60, velocity: 0.8) -> nope; }
        }
        graph G { input stream x; output stream y; connection { x -> y; } }
    )YDSP",
             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
    EXPECT_TRUE (anyDiagnosticContains (diagnostics, "Unknown emit target 'nope'"));
}

TEST (YdspSemanticAnalyzerTests, AcceptsEmitOfAnyShapeToAnEventChannelNamedAfterADifferentShape)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            output event noteOn;
            output event noteOff;
            process { emit noteOn (pitch: 60, velocity: 0.8) -> noteOff; }
        }
        graph G { input stream x; output stream y; connection { x -> y; } }
    )YDSP",
                             diagnostics);

    EXPECT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);
}

TEST (YdspSemanticAnalyzerTests, RejectsEmitInInit)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            output event noteOn;
            init { emit noteOn (pitch: 60, velocity: 0.8) -> noteOn; }
            process { }
        }
        graph G { input stream x; output stream y; connection { x -> y; } }
    )YDSP",
             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
    EXPECT_TRUE (anyDiagnosticContains (diagnostics, "emit is not allowed in init or block-mode process"));
}

TEST (YdspSemanticAnalyzerTests, RejectsEmitInBlockModeProcess)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor P {
            output event noteOn;
            process block { emit noteOn (pitch: 60, velocity: 0.8) -> noteOn; }
        }
        graph G { input stream x; output stream y; connection { x -> y; } }
    )YDSP",
             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
    EXPECT_TRUE (anyDiagnosticContains (diagnostics, "emit is not allowed in init or block-mode process"));
}

TEST (YdspSemanticAnalyzerTests, AcceptsEmitInsideForLoopInSampleModeProcess)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            output event noteOn;
            process {
                for i in 0..4 {
                    emit noteOn (pitch: 60, velocity: 0.8) -> noteOn;
                }
            }
        }
        graph G { input stream x; output stream y; connection { x -> y; } }
    )YDSP",
                             diagnostics);

    EXPECT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);
}

TEST (YdspSemanticAnalyzerTests, AcceptsEmitInsideEventHandler)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            input event midi;
            output event noteOn;
            event midi (e: noteOn) {
                emit noteOn (pitch: e.pitch, velocity: e.velocity) -> noteOn;
            }
            process { }
        }
        graph G { input stream x; output stream y; connection { x -> y; } }
    )YDSP",
                             diagnostics);

    EXPECT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);
}

TEST (YdspSemanticAnalyzerTests, AcceptsEmitInsideEventHandlerOnBlockModeProcessor)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor P {
            input event midi;
            output event noteOn;
            event midi (e: noteOn) {
                emit noteOn (pitch: e.pitch, velocity: e.velocity) -> noteOn;
            }
            process block { }
        }
        graph G { input stream x; output stream y; connection { x -> y; } }
    )YDSP",
                             diagnostics);

    EXPECT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);
}

//==============================================================================
// event edges: node -> node, node -> graph boundary, and connectivity

TEST (YdspSemanticAnalyzerTests, ResolvesNodeToNodeEventConnectionForASpecificShape)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor Source { output event noteOn; process { emit noteOn (pitch: 60, velocity: 0.8) -> noteOn; } }
        processor Sink { input event noteOn; output stream out; process { out = 0.0; } }
        graph G {
            output stream y;
            node src = Source;
            node snk = Sink;
            connection { src.noteOn -> snk.noteOn; snk.out -> y; }
        }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);

    ASSERT_EQ (1u, analyzed->graph.eventEdges.size());
    const auto& edge = analyzed->graph.eventEdges[0];
    EXPECT_EQ (0, edge.srcNode);
    EXPECT_EQ (0, edge.srcEndpoint);
    EXPECT_EQ (1, edge.dstNode);
    EXPECT_EQ (0, edge.dstEndpoint);
}

TEST (YdspSemanticAnalyzerTests, ResolvesNodeToNodeEventConnectionTargetingTheMidiPolymorphicEndpoint)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor Source { output event pitchBend; process { emit pitchBend (bendSemitones: 2.0) -> pitchBend; } }
        processor Sink { input event midi; output stream out; process { out = 0.0; } }
        graph G {
            output stream y;
            node src = Source;
            node snk = Sink;
            connection { src.pitchBend -> snk.midi; snk.out -> y; }
        }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);

    ASSERT_EQ (1u, analyzed->graph.eventEdges.size());
}

TEST (YdspSemanticAnalyzerTests, ResolvesAnEventConnectionAgainstASpecificInputEventNamedAfterADifferentShape)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor Source { output event noteOn; process { emit noteOn (pitch: 60, velocity: 0.8) -> noteOn; } }
        processor Sink { input event noteOff; output stream out; process { out = 0.0; } }
        graph G {
            output stream y;
            node src = Source;
            node snk = Sink;
            connection { src.noteOn -> snk.noteOff; snk.out -> y; }
        }
    )YDSP",
                             diagnostics);

    EXPECT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);
    ASSERT_EQ (1u, analyzed->graph.eventEdges.size());
}

TEST (YdspSemanticAnalyzerTests, RejectsAnInlineDelayOnAnEventConnection)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor Source { output event noteOn; process { emit noteOn (pitch: 60, velocity: 0.8) -> noteOn; } }
        processor Sink { input event midi; output stream out; process { out = 0.0; } }
        graph G {
            input event midi;
            output stream y;
            node src = Source;
            node snk = Sink;
            connection { src.noteOn -> [4] -> snk.midi; snk.out -> y; }
        }
    )YDSP",
             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
    EXPECT_TRUE (anyDiagnosticContains (diagnostics, "An inline delay is not supported on an event connection"));
}

TEST (YdspSemanticAnalyzerTests, ResolvesNodeToGraphBoundaryOutputEventConnection)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor Source { output event noteOn; process { emit noteOn (pitch: 60, velocity: 0.8) -> noteOn; } }
        graph G {
            output event noteOn;
            node src = Source;
            connection { src.noteOn -> noteOn; }
        }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);

    ASSERT_EQ (1u, analyzed->graph.eventEdges.size());
    const auto& edge = analyzed->graph.eventEdges[0];
    EXPECT_EQ (0, edge.srcNode);
    EXPECT_EQ (0, edge.srcEndpoint);
    EXPECT_EQ (-1, edge.dstNode);
    EXPECT_EQ (0, edge.dstEndpoint);
}

TEST (YdspSemanticAnalyzerTests, RejectsAnUnconnectedNodeOutputEvent)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor Source { output event noteOn; process { emit noteOn (pitch: 60, velocity: 0.8) -> noteOn; } }
        graph G { input stream x; output stream y; node src = Source; connection { x -> y; } }
    )YDSP",
             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
    EXPECT_TRUE (anyDiagnosticContains (diagnostics, "Node 'src' output event 'noteOn' is not connected: it must feed at least one destination"));
}

TEST (YdspSemanticAnalyzerTests, RejectsAnUnconnectedGraphOutputEvent)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        graph G { input stream x; output stream y; output event noteOn; connection { x -> y; } }
    )YDSP",
             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
    EXPECT_TRUE (anyDiagnosticContains (diagnostics, "Graph output event 'noteOn' is not connected: it must be driven by at least one source"));
}

TEST (YdspSemanticAnalyzerTests, RejectsAnUnconnectedInputEventEndpoint)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor Sink { input event midi; output stream out; process { out = 0.0; } }
        graph G { input event midi; output stream y; node snk = Sink; connection { snk.out -> y; } }
    )YDSP",
             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
    EXPECT_TRUE (anyDiagnosticContains (diagnostics, "Graph input event 'midi' is not connected: it must feed at least one destination"));
    EXPECT_TRUE (anyDiagnosticContains (diagnostics, "Node 'snk' input event 'midi' is not connected: it must be driven by at least one source"));
}

//==============================================================================
// event edges feed the same topological sort as audio edges

TEST (YdspSemanticAnalyzerTests, RejectsAPureEventFeedbackCycle)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor A { input event midi; output event noteOn; state float f; event midi (e: noteOn) { f = e.pitch; } process { } }
        processor B { input event midi; output event noteOn; state float f; event midi (e: noteOn) { f = e.pitch; } process { } }
        graph G {
            node a = A;
            node b = B;
            connection { a.noteOn -> b.midi; b.noteOn -> a.midi; }
        }
    )YDSP",
             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
    EXPECT_TRUE (anyDiagnosticContains (diagnostics, "feedback cycle through an event connection"));
}

TEST (YdspSemanticAnalyzerTests, RejectsAMixedAudioAndEventFeedbackCycle)
{
    YdspDiagnostics diagnostics;

    analyze (R"YDSP(
        processor Fork { input stream a; output stream c; output event noteOn; process { c = a; emit noteOn (pitch: 60, velocity: 0.8) -> noteOn; } }
        processor Pass { input event midi; output stream out; state float f; event midi (e: noteOn) { f = e.pitch; } process { out = f; } }
        graph G {
            output stream y;
            node f = Fork;
            node p = Pass;
            connection { p.out -> f.a; f.noteOn -> p.midi; f.c -> y; }
        }
    )YDSP",
             diagnostics);

    EXPECT_TRUE (diagnostics.hasErrors());
    EXPECT_TRUE (anyDiagnosticContains (diagnostics, "feedback cycle through an event connection"));
}

TEST (YdspSemanticAnalyzerTests, TopoSortsAnAcyclicEventOnlyGraphWithNoAudio)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor Arp { output event noteOn; process { emit noteOn (pitch: 60, velocity: 0.8) -> noteOn; } }
        processor Voice { input event midi; process { } }
        graph G {
            node arp = Arp;
            node voice = Voice;
            connection { arp.noteOn -> voice.midi; }
        }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);
    ASSERT_EQ (2u, analyzed->graph.topoOrder.size());
    EXPECT_EQ (0, analyzed->graph.topoOrder[0]);
    EXPECT_EQ (1, analyzed->graph.topoOrder[1]);
}

//==============================================================================
// event edge latency compensation

TEST (YdspSemanticAnalyzerTests, CompensatesANodeToNodeEventEdgeByTheSourcesDeclaredLatency)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor Source [[ latency: 8 ]] { output event noteOn; process { emit noteOn (pitch: 60, velocity: 0.8) -> noteOn; } }
        processor Sink { input event noteOn; output stream out; process { out = 0.0; } }
        graph G {
            output stream y;
            node src = Source;
            node snk = Sink;
            connection { src.noteOn -> snk.noteOn; snk.out -> y; }
        }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);

    ASSERT_EQ (1u, analyzed->graph.eventEdges.size());
    EXPECT_EQ (8, analyzed->graph.eventEdges[0].compensationSamples);
}

TEST (YdspSemanticAnalyzerTests, CompensatesANodeToGraphBoundaryEventEdgeByTheGraphsOverallLatency)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor Source [[ latency: 8 ]] { output event noteOn; process { emit noteOn (pitch: 60, velocity: 0.8) -> noteOn; } }
        processor Slow [[ latency: 64 ]] { input stream in; output stream out; process { out = in; } }
        graph G {
            input stream x;
            output stream y;
            output event noteOn;
            node src = Source;
            node slow = Slow;
            connection { src.noteOn -> noteOn; x -> slow.in; slow.out -> y; }
        }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);
    ASSERT_EQ (64, analyzed->graph.latencySamples);

    ASSERT_EQ (1u, analyzed->graph.eventEdges.size());
    EXPECT_EQ (64, analyzed->graph.eventEdges[0].compensationSamples);
}

TEST (YdspSemanticAnalyzerTests, LeavesAnEventEdgeWithNoLatencyAnywhereUncompensated)
{
    YdspDiagnostics diagnostics;

    auto analyzed = analyze (R"YDSP(
        processor Source { output event noteOn; process { emit noteOn (pitch: 60, velocity: 0.8) -> noteOn; } }
        processor Sink { input event noteOn; output stream out; process { out = 0.0; } }
        graph G {
            output stream y;
            node src = Source;
            node snk = Sink;
            connection { src.noteOn -> snk.noteOn; snk.out -> y; }
        }
    )YDSP",
                             diagnostics);

    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
    ASSERT_NE (nullptr, analyzed);

    ASSERT_EQ (1u, analyzed->graph.eventEdges.size());
    EXPECT_EQ (0, analyzed->graph.eventEdges[0].compensationSamples);
}
