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

#include <yup_dsp_jit/yup_dsp_jit.h>
#include <gtest/gtest.h>

using namespace yup;

class YdspProjectTests : public ::testing::Test
{
protected:
    File directory;
    File manifest;

    void SetUp() override
    {
        directory = File::getSpecialLocation (File::tempDirectory).getChildFile ("yup-project-" + Uuid().toString());
        ASSERT_TRUE (directory.createDirectory().wasOk());
        manifest = directory.getChildFile ("test.ydsp-project");
    }

    void TearDown() override
    {
        directory.deleteRecursively();
    }

    void write (StringRef path, StringRef source)
    {
        const auto file = directory.getChildFile (String (path));
        ASSERT_TRUE (file.getParentDirectory().createDirectory().wasOk());
        ASSERT_TRUE (file.replaceWithText (String (source)));
    }

    void project (StringRef main, StringRef sources)
    {
        write ("test.ydsp-project", "formatVersion: 1\nname: Test patch\nversion: \"1.0\"\nmain: "
                                      + String (main) + "\nsources: " + String (sources) + "\n");
    }

    static void expectOutput (YdspAudioGraph& graph, float expected)
    {
        graph.prepare (48000.0, 8);
        std::array<float, 8> input;
        input.fill (0.25f);
        std::array<float, 8> output {};
        const YdspInputBuffer inputs[] { Span<const float> (input.data(), input.size()) };
        YdspOutputBuffer outputs[] { Span<float> (output.data(), output.size()) };
        ASSERT_EQ (YdspProcessResult::ok, graph.process (YdspProcessRequest { inputs, outputs, 8 }));
        for (const auto value : output)
            EXPECT_FLOAT_EQ (expected, value);
    }
};

TEST_F (YdspProjectTests, ParsesYamlMetadataAndSourceList)
{
    YdspDiagnostics diagnostics;
    auto parsed = YdspProject::parse (
        "formatVersion: 1\nmain: Main\nsources:\n  - Main.ydsp\n  - lib/Math.ydsp\n"
        "id: audio.yup.test\nname: 'Patch: test'\nversion: \"1.0\"\nisInstrument: false\n"
        "description: |\n  A reusable patch.\n  With explicit imports.\n",
        manifest, diagnostics);
    ASSERT_TRUE (parsed.wasOk()) << diagnostics.toString();
    EXPECT_EQ ("Main", parsed.getReference().getMain());
    EXPECT_EQ (2, parsed.getReference().getSources().size());
    EXPECT_EQ ("lib/Math.ydsp", parsed.getReference().getSources()[1]);
    EXPECT_TRUE (parsed.getReference().getSamples().empty());
    EXPECT_EQ ("Patch: test", parsed.getReference().getMetadata()["name"].toString());
    EXPECT_TRUE (parsed.getReference().getMetadata()["description"].toString().contains ("explicit imports"));
    EXPECT_EQ (manifest, parsed.getReference().getFile());
}

TEST_F (YdspProjectTests, ResolvesSamplesInBindingOrderWithoutReadingThem)
{
    write ("test.ydsp-project", "formatVersion: 1\nmain: P\nsources: [P.ydsp]\nsamples:\n"
                                "  - slot: 1\n    path: audio/Kick Drum.wav\n"
                                "  - slot: 0\n    path: table.raw\n");
    YdspDiagnostics diagnostics;
    auto loaded = YdspProject::load (manifest, diagnostics);
    ASSERT_TRUE (loaded.wasOk()) << diagnostics.toString();
    const auto& samples = loaded.getReference().getSamples();
    ASSERT_EQ (2u, samples.size());
    EXPECT_EQ (0, samples[0].slot);
    EXPECT_EQ (directory.getChildFile ("table.raw"), samples[0].file);
    EXPECT_EQ (1, samples[1].slot);
    EXPECT_EQ ("audio/Kick Drum.wav", samples[1].path);
    EXPECT_EQ (directory.getChildFile (samples[1].path), samples[1].file);
    EXPECT_EQ (samples[1].path, loaded.getReference().getMetadata()["samples"][0]["path"].toString());
}

TEST_F (YdspProjectTests, CompilerExposesOnlyTheCurrentProjectsSampleBindings)
{
    write ("test.ydsp-project", "formatVersion: 1\nmain: P\nsources: [P.ydsp]\nsamples: [{slot: 0, path: room.raw}]\n");
    write ("P.ydsp", "processor P { output stream out; process { out = readSample (0, 0, 1); } }");
    YdspCompiler compiler;
    auto result = compiler.compileProject (manifest);
    ASSERT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();
    ASSERT_EQ (1u, compiler.getProjectSamples().size());
    EXPECT_EQ (directory.getChildFile ("room.raw"), compiler.getProjectSamples().front().file);
    EXPECT_FALSE (compiler.getDiagnostics().getSourceIds().contains (directory.getChildFile ("room.raw").getFullPathName()));
    write ("test.ydsp-project", "formatVersion: 1\n");
    EXPECT_TRUE (compiler.compileProject (manifest).failed());
    EXPECT_TRUE (compiler.getProjectSamples().empty());
}

TEST_F (YdspProjectTests, RejectsInvalidSampleDeclarations)
{
    for (const auto* samples : {
             "null", "{}", "[kick.wav]", "[{slot: 0}]", "[{path: kick.wav}]",
             "[{slot: 0, path: kick.wav, typo: 1}]",
             "[{slot: -1, path: a}]", "[{slot: 1, path: a}]", "[{slot: 4294967296, path: a}]",
             "[{slot: false, path: a}]", "[{slot: '0', path: a}]", "[{slot: 0.5, path: a}]",
             "[{slot: 0, path: a}, {slot: 0, path: b}]",
             "[{slot: 0, path: 1}]", "[{slot: 0, path: ' '}]",
             "[{slot: 0, path: /a}]", "[{slot: 0, path: '~/a'}]", "[{slot: 0, path: 'C:/a'}]",
             "[{slot: 0, path: '..\\a'}]", "[{slot: 0, path: audio/../a}]",
             "[{slot: 0, path: audio/}]", "[{slot: 0, path: audio//a}]", "[{slot: 0, path: ./a}]" })
    {
        SCOPED_TRACE (samples);
        YdspDiagnostics diagnostics;
        EXPECT_FALSE (YdspProject::parse (String ("formatVersion: 1\nmain: P\nsources: [P.ydsp]\nsamples: ") + samples,
                                          manifest, diagnostics).wasOk());
        EXPECT_TRUE (diagnostics.hasErrors());
    }
}

TEST_F (YdspProjectTests, RejectsInvalidManifestFields)
{
    for (const auto* text : {
             "formatVersion: 2\nmain: P\nsources: [P.ydsp]",
             "formatVersion: true\nmain: P\nsources: [P.ydsp]",
             "formatVersion: 1\nsources: [P.ydsp]",
             "formatVersion: 1\nmain: P\nsources: []",
             "formatVersion: 1\nmain: P\nsources: P.ydsp",
             "formatVersion: 1\nmain: P\nsources: [3]",
             "formatVersion: 1\nmain: P\nsources: [P.txt]",
             "formatVersion: 1\nmain: P\nsources: [P.ydsp, ./P.ydsp]",
             "formatVersion: 1\nmain: P\nsources: [P.ydsp]\nversion: 1.0",
             "formatVersion: 1\nmain: P\nsources: [P.ydsp]\nisInstrument: \"yes\"",
             "formatVersion: 1\nmain: P\nsources: [P.ydsp]\nmisspelled: value",
             "- P.ydsp" })
    {
        SCOPED_TRACE (text);
        YdspDiagnostics diagnostics;
        EXPECT_FALSE (YdspProject::parse (text, manifest, diagnostics).wasOk());
        EXPECT_TRUE (diagnostics.hasErrors());
        EXPECT_TRUE (diagnostics.toString().contains (manifest.getFullPathName() + ":"));
        EXPECT_TRUE (diagnostics.toString().contains ("^"));
    }
}

TEST_F (YdspProjectTests, AcceptsYamlBooleanSpellings)
{
    for (const auto* value : { "true", "yes", "false", "no" })
    {
        SCOPED_TRACE (value);
        YdspDiagnostics diagnostics;
        auto parsed = YdspProject::parse (
            String ("formatVersion: 1\nmain: P\nsources: [P.ydsp]\nisInstrument: ") + value,
            manifest, diagnostics);
        ASSERT_TRUE (parsed.wasOk()) << diagnostics.toString();
        EXPECT_EQ (String (value) == "true" || String (value) == "yes",
                   static_cast<bool> (parsed.getReference().getMetadata()["isInstrument"]));
    }
}

TEST_F (YdspProjectTests, ReportsYamlSyntaxErrorWithSourceExcerpt)
{
    YdspDiagnostics diagnostics;
    EXPECT_FALSE (YdspProject::parse ("formatVersion: 1\nmain: P\nsources: [P.ydsp", manifest, diagnostics).wasOk());
    EXPECT_TRUE (diagnostics.toString().contains ("sources: [P.ydsp"));
    EXPECT_TRUE (diagnostics.toString().contains ("^"));
}

TEST_F (YdspProjectTests, CompilesProcessorEntryWithExplicitFunctionImport)
{
    project ("Main", "[lib/Math.ydsp, Main.ydsp]");
    write ("lib/Math.ydsp", "func twice (x: float) : float { return x * 2.0; }");
    write ("Main.ydsp", "import lib.Math as math; processor Main { input stream in; output stream out; process { out = math.twice (in); } }");

    for (const auto tier : { YdspOptimizationTier::baseline, YdspOptimizationTier::automatic })
    {
        YdspCompileOptions options;
        options.optimizationTier = tier;
        YdspCompiler compiler;
        auto compiled = compiler.compileProject (manifest, options);
        ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();
        expectOutput (*compiled.getReference(), 0.5f);
    }
}

TEST_F (YdspProjectTests, WavetableInterpolatesPeriodicPhaseAcrossTheSeam)
{
    project ("Main", "[Main.ydsp]");

    write ("Main.ydsp", R"YDSP(
        import std.math.Wavetable as wave;
        processor Main {
            input stream phase;
            output stream line, curve;
            process {
                line = wave.linear (1, 1, phase);
                curve = wave.cubic (1, 1, float64 (phase));
            }
        }
    )YDSP");
    YdspCompiler compiler;
    auto compiled = compiler.compileProject (manifest);
    ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();
    auto& graph = *compiled.getReference();
    ASSERT_TRUE (graph.prepare (48000.0, 8).wasOk());

    const std::array<float, 8> phases { -0.125f, -1.0e-20f, 0.125f, 0.25f, 0.375f, 0.875f, 1, 2.125f };
    std::array<float, 8> line {}, curve {};
    const YdspInputBuffer inputs[] { Span<const float> (phases) };
    YdspOutputBuffer outputs[] { Span<float> (line), Span<float> (curve) };
    ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, 8 }));
    EXPECT_EQ ((std::array<float, 8> {}), line);
    EXPECT_EQ ((std::array<float, 8> {}), curve);

    AudioBuffer<float> table (2, 4);
    table.clear();
    ASSERT_TRUE (graph.bindSample (0, table, 48000.0).wasOk());
    table.setSample (1, 0, 1.0f);
    ASSERT_TRUE (graph.bindSample (1, table, 24000.0).wasOk());
    ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, 8 }));
    EXPECT_EQ ((std::array<float, 8> { 0.5f, 1, 0.5f, 0, 0, 0.5f, 1, 0.5f }), line);
    // A unit impulse reveals the Hermite half-frame weights directly.
    EXPECT_EQ ((std::array<float, 8> { 0.5625f, 1, 0.5625f, 0, -0.0625f, 0.5625f, 1, 0.5625f }), curve);
}

TEST_F (YdspProjectTests, MixingUsesEqualPowerAndClampsToExactEndpoints)
{
    project ("Main", "[Main.ydsp]");

    auto check = [&]<typename T> (const char* type, T tolerance)
    {
        SCOPED_TRACE (type);
        write ("Main.ydsp", String (R"YDSP(
            import std.math.Mixing as mixing;
            processor Main {
                input stream Scalar position;
                output stream Scalar left, right, blend;
                process {
                    Scalar pan = position * Scalar (2) - Scalar (1);
                    left = mixing.panLeft (pan);
                    right = mixing.panRight (pan);
                    blend = mixing.crossfade (Scalar (-2), Scalar (3), position);
                }
            }
        )YDSP").replace ("Scalar", type));

        YdspCompiler compiler;
        YdspCompileOptions options;
        options.fastMath = false;
        auto compiled = compiler.compileProject (manifest, options);
        ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();
        auto& graph = *compiled.getReference();
        ASSERT_TRUE (graph.prepare (48000.0, 8).wasOk());

        const std::array<T, 7> positions { -1, 0, 0.25, 0.5, 0.75, 1, 2 };
        std::array<T, 7> left {}, right {}, blend {};
        const YdspInputBuffer inputs[] { Span<const T> (positions) };
        YdspOutputBuffer outputs[] { Span<T> (left), Span<T> (right), Span<T> (blend) };
        ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, 7 }));
        for (size_t i = 0; i < positions.size(); ++i)
        {
            SCOPED_TRACE (i);
            const auto x = positions[i];
            if (x <= 0 || x >= 1)
            {
                EXPECT_EQ (x <= 0 ? 1 : 0, left[i]);
                EXPECT_EQ (x <= 0 ? 0 : 1, right[i]);
                EXPECT_EQ (x <= 0 ? -2 : 3, blend[i]);
                continue;
            }

            const auto angle = x * MathConstants<double>::pi / 2;
            EXPECT_NEAR (std::cos (angle), left[i], tolerance);
            EXPECT_NEAR (std::sin (angle), right[i], tolerance);
            EXPECT_NEAR (1, left[i] * left[i] + right[i] * right[i], tolerance);
            EXPECT_NEAR (-2 * std::cos (angle) + 3 * std::sin (angle), blend[i], tolerance);
        }
    };

    check ("float32", 1.0e-6f);
    check ("float64", 1.0e-12);
}

TEST_F (YdspProjectTests, ListedFilesDoNotShareDefinitionsWithoutImports)
{
    project ("Main", "[Main.ydsp, Library.ydsp]");
    write ("Library.ydsp", "func twice (x: float) : float { return x * 2.0; }");
    write ("Main.ydsp", "processor Main { input stream in; output stream out; process { out = twice (in); } }");
    YdspCompiler compiler;
    EXPECT_FALSE (compiler.compileProject (manifest).wasOk());
    EXPECT_TRUE (compiler.getDiagnostics().toString().contains ("Unknown function 'twice'"));
    EXPECT_TRUE (compiler.getDiagnostics().toString().contains (directory.getChildFile ("Main.ydsp").getFullPathName()));
}

TEST_F (YdspProjectTests, HostOverrideSelectsAnotherProcessorWithoutChangingManifest)
{
    project ("First", "[First.ydsp, Second.ydsp]");
    write ("First.ydsp", "processor First { input stream in; output stream out; process { out = in; } }");
    write ("Second.ydsp", "processor Second { input stream in; output stream out; process { out = in * 3.0; } }");
    YdspCompiler compiler;
    auto first = compiler.compileProject (manifest);
    ASSERT_TRUE (first.wasOk()) << compiler.getDiagnostics().toString();
    expectOutput (*first.getReference(), 0.25f);
    auto second = compiler.compileProject (manifest, {}, "Second");
    ASSERT_TRUE (second.wasOk()) << compiler.getDiagnostics().toString();
    expectOutput (*second.getReference(), 0.75f);
    EXPECT_TRUE (manifest.loadFileAsString().contains ("main: First"));
    EXPECT_FALSE (compiler.compileProject (manifest, {}, "Missing").wasOk());
    EXPECT_TRUE (compiler.getDiagnostics().toString().contains ("Unknown project main"));
}

TEST_F (YdspProjectTests, GraphSelectionOverridesMainAnnotationAndResolvesNestedImports)
{
    project ("Chosen", "[src/Main.ydsp, src/lib/Gain.ydsp, src/lib/Math.ydsp]");
    write ("src/lib/Math.ydsp", "func twice (x: float) : float { return x * 2.0; }");
    write ("src/lib/Gain.ydsp", "import Math as math; processor Gain { input stream in; output stream out; process { out = math.twice (in); } }");
    write ("src/Main.ydsp",
           "import lib.Gain as lib; "
           "graph Other [[ main ]] { input stream in; output stream out; node p = lib.Gain; connection { in -> p.in; p.out -> out; } } "
           "graph Chosen { input stream in; output stream out; node p = lib.Gain; connection { in -> p.in; p.out -> out; } }");
    ThreadPool pool (2);
    YdspCompiler compiler;
    auto compiled = compiler.compileProject (manifest, {}, {}, &pool);
    ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();
    expectOutput (*compiled.getReference(), 0.5f);
}

TEST_F (YdspProjectTests, RejectsAmbiguousEntryNamesAcrossIndependentFiles)
{
    project ("Main", "[A.ydsp, B.ydsp]");
    for (const auto* path : { "A.ydsp", "B.ydsp" })
        write (path, "processor Main { input stream in; output stream out; process { out = in; } }");
    YdspCompiler compiler;
    EXPECT_FALSE (compiler.compileProject (manifest).wasOk());
    EXPECT_TRUE (compiler.getDiagnostics().toString().contains ("Ambiguous project main"));
}

TEST_F (YdspProjectTests, ReportsMissingManifestSourceAndUnlistedImport)
{
    YdspCompiler compiler;
    EXPECT_FALSE (compiler.compileProject (manifest).wasOk());
    EXPECT_TRUE (compiler.getDiagnostics().toString().contains ("Cannot read project manifest"));
    project ("Main", "[Main.ydsp]");
    EXPECT_FALSE (compiler.compileProject (manifest).wasOk());
    EXPECT_TRUE (compiler.getDiagnostics().toString().contains ("Cannot read project source"));
    write ("Main.ydsp", "import Library; processor Main { input stream in; output stream out; process { out = in; } }");
    write ("Library.ydsp", "func twice (x: float) : float { return x * 2.0; }");
    EXPECT_FALSE (compiler.compileProject (manifest).wasOk());
    EXPECT_TRUE (compiler.getDiagnostics().toString().contains ("not listed in project 'sources'"));
}

TEST_F (YdspProjectTests, ImportedSemanticErrorsRetainFileAndRange)
{
    project ("Main", "[Main.ydsp, Library.ydsp]");
    write ("Main.ydsp", "import Library; graph Main { input stream in; output stream out; node p = Library.P; connection { in -> p.in; p.out -> out; } }");
    write ("Library.ydsp", "processor P { input stream in; output stream out; process { out = missing; } }");
    YdspCompiler compiler;
    EXPECT_FALSE (compiler.compileProject (manifest).wasOk());
    EXPECT_TRUE (compiler.getDiagnostics().toString().contains (directory.getChildFile ("Library.ydsp").getFullPathName() + ":1:"));
    EXPECT_TRUE (compiler.getDiagnostics().toString().contains ("^~~~~~~"));
}

TEST_F (YdspProjectTests, ProcessorEntryExposesParameterDefaults)
{
    project ("Main", "[Main.ydsp]");
    write ("Main.ydsp", "processor Main (Scale: int = 2, T: type = float) { input stream T in; output stream T out; input parameter T gain = Scale; process { out = in * gain; } }");
    YdspCompiler compiler;
    auto compiled = compiler.compileProject (manifest);
    ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();
    expectOutput (*compiled.getReference(), 0.5f);
}


TEST_F (YdspProjectTests, ProcessorEntryExposesMetersAndEventInputs)
{
    project ("Main", "[Main.ydsp]");
    write ("Main.ydsp", "processor Main { input stream in; output stream out; input event midi; "
                       "output parameter float level; process { out = in; level = in; } }");
    YdspCompiler compiler;
    auto compiled = compiler.compileProject (manifest);
    ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();
    auto& graph = *compiled.getReference();
    EXPECT_EQ (1, graph.getEventInputCount());
    EXPECT_EQ ("midi", graph.getEventInputName (0));
    expectOutput (graph, 0.25f);
    EXPECT_FLOAT_EQ (0.25f, graph.getOutputValue ("level"));
}


TEST_F (YdspProjectTests, DestructuresImportedResultsAcrossRepeatedProcessors)
{
    project ("Main", "[Main.ydsp, Math.ydsp]");
    write ("Math.ydsp", R"YDSP(
        func twice (x: float): float { return x * 2.0; }
        func split (x: float): (float, float) { return (twice (x), x); }
        func split (x: int): (int, int) { return (x, x); }
    )YDSP");
    write ("Main.ydsp", R"YDSP(
        import Math as math;
        processor Stage {
            input stream in;
            output stream out;
            func combine (x: float): (float, float) {
                let (a, b) = math.split (x);
                return (a + b, a - b);
            }
            process {
                let (sum, difference) = combine (in);
                out = sum + difference;
            }
        }
        graph Main { input stream x; output stream y; process = x : Stage : Stage : y; }
    )YDSP");
    YdspCompiler compiler;
    auto compiled = compiler.compileProject (manifest);
    ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();
    expectOutput (*compiled.getReference(), 4.0f);
}

TEST_F (YdspProjectTests, ImportedGraphWidthsFollowConstantsAndSpecializations)
{
    project ("Main", "[Main.ydsp, lib/Banks.ydsp, lib/Sizes.ydsp]");
    write ("lib/Sizes.ydsp", "let Pair = 2;");
    write ("lib/Banks.ydsp", R"YDSP(
        import Sizes as sizes;
        processor Pass { input stream x; output stream y; process { y = x; } }
        graph Bank (N: int = 1) {
            input stream x[N]; output stream y[N];
            node p[N] = Pass;
            connection { x -> p.x; p.y -> y; }
        }
        graph PairBank {
            input stream x[sizes.Pair]; output stream y[sizes.Pair];
            node p[sizes.Pair] = Pass;
            connection { x -> p.x; p.y -> y; }
        }
    )YDSP");
    write ("Main.ydsp", R"YDSP(
        import lib.Banks as lib;
        graph Main {
            input stream x; output stream y;
            node mono = lib.Bank;
            node wide = lib.Bank (N = lib.sizes.Pair);
            node pair = lib.PairBank;
            connection { x -> mono.x; mono.y -> wide.x; wide.y -> pair.x; pair.y -> y; }
        }
    )YDSP");
    YdspCompiler compiler;
    auto compiled = compiler.compileProject (manifest);
    ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();
    expectOutput (*compiled.getReference(), 0.5f);
}

TEST_F (YdspProjectTests, ImportedRoutingIndicesBindPerGraphSpecialization)
{
    project ("Main", "[Main.ydsp, lib/Routes.ydsp, lib/Channels.ydsp]");
    write ("lib/Channels.ydsp", "let Right = 1;");
    write ("lib/Routes.ydsp", R"YDSP(
        import Channels as ch;
        let Left = 0;
        processor Pass { input stream x; output stream y; process { y = x; } }
        graph Swap (I: int = 0, J: int = 1) {
            input stream x[ch.Right + 1]; output stream y[(I + J) * 2];
            node p[2 * (1 + Left)] = Pass;
            process = (x[ch.Right + Left], x[Left]) : (p[I], p[1 - I]) : y;
        }
        graph Route (I: int = 0, J: int = 1) {
            node s[1 + ch.Right] = Swap (I = I, J = J);
            input s[1 - J].x[ch.Right - 1] as x;
            output s[(I + 1) % 2].y[ch.Right] as y;
            connection {
                x -> s[I].x[3 / 2];
                s[I].y -> s[1 - I].x;
                s[1 - I].y[Left + 0] -> y;
            }
        }
    )YDSP");
    write ("Main.ydsp", R"YDSP(
        import lib.Routes as fx;
        graph Main {
            input stream x; output stream y;
            node a = fx.Route;
            node b = fx.Route (I = fx.ch.Right, J = fx.Left);
            connection { x -> a.x; x -> b.x; a.y -> y; b.y -> y; }
        }
    )YDSP");
    YdspCompiler compiler;
    auto compiled = compiler.compileProject (manifest);
    ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();
    expectOutput (*compiled.getReference(), 1.0f);
}

TEST_F (YdspProjectTests, ImportedAlgebraQualifiesInlineProcessorsButNotLocalNodesOrStreams)
{
    project ("Main", "[Main.ydsp, lib/Outer.ydsp, lib/Inner.ydsp]");
    write ("lib/Inner.ydsp", R"YDSP(
        processor Gain (N: int = 2) { input stream x; output stream y; process { y = x * float (N); } }
        graph Double { input stream x; output stream y; process = x : Gain : y; }
    )YDSP");
    write ("lib/Outer.ydsp", R"YDSP(
        import Inner as inner;
        processor Gain { input stream x; output stream y; process { y = x * 5.0; } }
        processor Pass { input stream x; output stream y; process { y = x; } }
        graph Chain {
            input stream Pass; output stream y;
            node Gain = inner.Double;
            process = Pass : Gain : inner.Gain (N = 3) : y;
        }
    )YDSP");
    write ("Main.ydsp", R"YDSP(
        import lib.Outer as fx;
        graph Main { input stream x; output stream y; node p = fx.Chain; connection { x -> p.Pass; p.y -> y; } }
    )YDSP");
    YdspCompiler compiler;
    auto compiled = compiler.compileProject (manifest);
    ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();
    expectOutput (*compiled.getReference(), 1.5f);
}

TEST_F (YdspProjectTests, NestedLibraryFunctionsGainOuterPrefixWithoutCapturingLocalFunctions)
{
    project ("Main", "[Main.ydsp, lib/Outer.ydsp, lib/Inner.ydsp]");
    write ("lib/Inner.ydsp", "func twice (x: float) : float { return x * 2.0; } "
                           "func wrap (x: float) : float { return twice (x); }");
    write ("lib/Outer.ydsp", "import Inner as inner; "
                           "func wrap (x: float) : float { return inner.wrap (x); } "
                           "processor Gain (Scale: int = 1, T: type = float64) { input stream T in; output stream T out; "
                           "func wrap (x: T) : T { return x * T (Scale); } "
                           "process { out = inner.wrap (in) + wrap (in); } }");
    const auto source = String ("import lib.Outer as outer; "
                                "processor Main { input stream in; output stream out; "
                                "process { out = outer.wrap (in); } } "
                                "graph Alternative { input stream in; output stream out; node p = outer.Gain (Scale = 3, T = float); "
                                "connection { in -> p.in; p.out -> out; } }");
    write ("Main.ydsp", source);
    YdspCompiler compiler;
    auto compiled = compiler.compileProject (manifest);
    ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();
    expectOutput (*compiled.getReference(), 0.5f);
    auto alternate = compiler.compileProject (manifest, {}, "Alternative");
    ASSERT_TRUE (alternate.wasOk()) << compiler.getDiagnostics().toString();
    expectOutput (*alternate.getReference(), 1.25f);
    auto direct = compiler.compile (source, directory.getChildFile ("Main.ydsp").getFullPathName());
    ASSERT_TRUE (direct.wasOk()) << compiler.getDiagnostics().toString();
    expectOutput (*direct.getReference(), 1.25f);
}

TEST_F (YdspProjectTests, FunctionsNamedLikeIntrinsicsReplaceThemInTheirOwnFile)
{
    project ("Main", "[Main.ydsp, lib/Math.ydsp]");
    write ("lib/Math.ydsp", "func clamp (x: float, lo: float, hi: float) : float { return x + lo + hi; } "
                          "func apply (x: float) : float { return clamp (x, 1.0, 2.0); } "
                          "func mid (x: float) : float { return lerp (0.0, x, 0.5); }");
    write ("Main.ydsp", R"YDSP(
        import lib.Math as math;
        func lerp (a: float, b: float, t: float) : float { return b; }
        processor Main {
            input stream in; output stream out;
            func floor (x: float) : float { return x * 3.0; }
            process { out = math.apply (in) + clamp (in, 1.0, 2.0) + lerp (0.0, 4.0, 0.5) + math.mid (in) + floor (in); }
        }
    )YDSP");
    YdspCompiler compiler;
    auto compiled = compiler.compileProject (manifest);
    ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();
    expectOutput (*compiled.getReference(), 3.25f + 1.0f + 4.0f + 0.125f + 0.75f);
}

TEST_F (YdspProjectTests, ConstantsMayUseThoseOfAnImport)
{
    project ("Main", "[Main.ydsp, lib/Outer.ydsp, lib/Inner.ydsp]");
    write ("lib/Inner.ydsp", "let size = 4;");
    write ("lib/Outer.ydsp", R"YDSP(
        import Inner as inner;
        let half = inner.size / 2;
        let quarter = half / 2;
        processor Gain { input stream x; output stream y; process { y = x * float (half * quarter); } }
    )YDSP");
    write ("Main.ydsp", R"YDSP(
        import lib.Outer as lib;
        let scale = lib.half + lib.inner.size;
        processor Scale { input stream x; output stream y; process { y = x * float (scale); } }
        graph Main {
            input stream x; output stream y;
            node a = lib.Gain;
            node b = Scale;
            connection { x -> a.x; a.y -> b.x; b.y -> y; }
        }
    )YDSP");
    YdspCompiler compiler;
    auto compiled = compiler.compileProject (manifest);
    ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();
    expectOutput (*compiled.getReference(), 0.25f * 2.0f * 6.0f);
}

TEST_F (YdspProjectTests, ConstantsOfAFileDoNotReachItsImports)
{
    project ("Main", "[Main.ydsp, lib/Outer.ydsp, lib/Inner.ydsp]");
    write ("lib/Inner.ydsp", R"YDSP(
        processor Voice (count: int = 2) {
            input stream x; output stream y;
            input parameter float level = 0.5;
            state float size = 3.0;
            process {
                float step = 0.0;
                static for i in 0..count { step += float (i + 1); }
                y = x * level * size + step;
            }
        }
    )YDSP");
    write ("lib/Outer.ydsp", R"YDSP(
        import Inner as inner;
        let size = 100; let level = 101; let step = 102; let count = 103; let i = 104;
        processor Add { input stream x; output stream y; process { y = x + float (size); } }
        graph Chain {
            input stream x; output stream y;
            node a = inner.Voice;
            node b = Add;
            connection { x -> a.x; a.y -> b.x; b.y -> y; }
        }
    )YDSP");
    write ("Main.ydsp", R"YDSP(
        import lib.Outer as lib;
        let size = 4; let step = 5; let count = 6; let i = 7;
        enum level { low, high }
        processor Scale { input stream x; output stream y; process { y = x * float (size + level.high); } }
        graph Main {
            input stream x; output stream y;
            node a = lib.Chain;
            node b = Scale;
            connection { x -> a.x; a.y -> b.x; b.y -> y; }
        }
    )YDSP");
    YdspCompiler compiler;
    auto compiled = compiler.compileProject (manifest);
    ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();
    expectOutput (*compiled.getReference(), (0.25f * 0.5f * 3.0f + 3.0f + 100.0f) * 5.0f);
}

TEST_F (YdspProjectTests, ImportedConstantsDoNotReplaceTheFieldsOfOtherImports)
{
    project ("Main", "[Main.ydsp, lib/Note.ydsp, lib/Voice.ydsp, lib/Outer.ydsp]");
    write ("lib/Note.ydsp", "let velocity = 100.0; enum level { low, high }");
    write ("lib/Voice.ydsp", R"YDSP(
        enum Shape { flat, steep }
        processor Voice {
            input stream x; output stream y;
            struct Level { float high; }
            struct Note { float velocity; Level level; }
            func loudness (note: Note): float { return note.velocity + note.level.high; }
            process { y = loudness (Note (x, Level (x * 2.0))) + float (Shape.steep); }
        }
    )YDSP");
    write ("lib/Outer.ydsp", R"YDSP(
        import Note as note;
        import Voice as voice;
        processor Add { input stream x; output stream y; process { y = x * float (note.level.high) + note.velocity; } }
        graph Chain {
            input stream x; output stream y;
            node a = voice.Voice;
            node b = Add;
            connection { x -> a.x; a.y -> b.x; b.y -> y; }
        }
    )YDSP");
    write ("Main.ydsp", R"YDSP(
        import lib.Note as note;
        import lib.Outer as lib;
        processor Scale { input stream x; output stream y; process { y = x * note.velocity; } }
        graph Main {
            input stream x; output stream y;
            node a = lib.Chain;
            node b = Scale;
            connection { x -> a.x; a.y -> b.x; b.y -> y; }
        }
    )YDSP");
    YdspCompiler compiler;
    auto compiled = compiler.compileProject (manifest);
    ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();
    expectOutput (*compiled.getReference(), (0.25f + 0.25f * 2.0f + 1.0f + 100.0f) * 100.0f);
}

TEST_F (YdspProjectTests, EventShapesMayArriveByTwoImports)
{
    const String receiver = R"YDSP(
        processor Receiver {
            input event bus; output stream y;
            state float held;
            event bus (e: Pulse) { held = e.level; }
            process { y = held; }
        }
    )YDSP";
    project ("Main", "[Main.ydsp, lib/Shapes.ydsp, lib/Sender.ydsp, lib/Receiver.ydsp]");
    write ("lib/Shapes.ydsp", "event Pulse { float level; }");
    write ("lib/Sender.ydsp", "import Shapes; processor Sender { input stream x; output event bus; process { emit Pulse (level: x) -> bus; } }");
    write ("lib/Receiver.ydsp", "import Shapes; " + receiver);
    write ("Main.ydsp", R"YDSP(
        import lib.Sender as from;
        import lib.Receiver as to;
        graph Main {
            input stream x; output stream y;
            node a = from.Sender;
            node b = to.Receiver;
            connection { x -> a.x; a.bus -> b.bus; b.y -> y; }
        }
    )YDSP");
    YdspCompiler compiler;
    auto compiled = compiler.compileProject (manifest);
    ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();
    expectOutput (*compiled.getReference(), 0.25f);

    // Another shape of that name, at the same place of its own file.
    write ("lib/Receiver.ydsp", "event Pulse { float level; } " + receiver);
    EXPECT_TRUE (compiler.compileProject (manifest).failed());
    EXPECT_TRUE (compiler.getDiagnostics().toString().contains ("Duplicate or reserved event shape 'Pulse'"));
}

TEST_F (YdspProjectTests, BundlesCarryVerifiedSampleBytesInSlotOrder)
{
    write ("test.ydsp-project", "formatVersion: 1\nmain: P\nsources: [P.ydsp]\nsamples:\n"
                                "  - slot: 1\n    path: room.raw\n  - slot: 0\n    path: source.bin\n");
    write ("P.ydsp", "processor P { output stream out; process { out = readSample (0, 0, 0); } }");
    YdspCompiler compiler;
    EXPECT_TRUE (compiler.compileProjectBundle (manifest, {}).failed());
    const std::vector<uint8> payload { 0xff, 0x80, 0, 0x2a, 0x44 };
    ASSERT_TRUE (directory.getChildFile ("source.bin").replaceWithData (payload.data(), payload.size()));
    write ("room.raw", "impulse");
    auto compiled = compiler.compileProjectBundle (manifest, {});
    ASSERT_TRUE (compiled.wasOk()) << compiled.getErrorMessage();
    MemoryBlock bytes;
    ASSERT_TRUE (compiled.getReference().saveToMemoryBlock (bytes).wasOk());
    ASSERT_TRUE (directory.deleteRecursively());
    auto loaded = YdspBundle::loadFromMemoryBlock (bytes);
    ASSERT_TRUE (loaded.wasOk()) << loaded.getErrorMessage();
    const auto& samples = loaded.getReference().getSamples();
    ASSERT_EQ (2u, samples.size());
    EXPECT_EQ ("source.bin", samples[0].path);
    EXPECT_EQ (payload, samples[0].bytes);
    EXPECT_EQ ("room.raw", samples[1].path);
    EXPECT_EQ (7u, samples[1].bytes.size());

    auto* begin = static_cast<uint8*> (bytes.getData());
    auto* end = begin + bytes.getSize();
    auto* data = std::search (begin, end, payload.begin(), payload.end());
    ASSERT_NE (end, data);
    *data ^= 1;
    auto corrupted = YdspBundle::loadFromMemoryBlock (bytes);
    ASSERT_TRUE (corrupted.failed());
    EXPECT_TRUE (corrupted.getErrorMessage().contains ("sample digest"));
}

TEST_F (YdspProjectTests, BundlesPreserveMainOverrideAndNestedImportsWithoutSourceFiles)
{
    project ("Main", "[Main.ydsp, lib/Gain.ydsp, lib/Math.ydsp]");
    write ("lib/Math.ydsp", "func twice (x: float) : float { return x * 2.0; }");
    write ("lib/Gain.ydsp", "import Math as math; processor Gain { input stream in; output stream out; process { out = math.twice (in); } }");
    write ("Main.ydsp", "import lib.Gain as lib; processor Main { input stream in; output stream out; process { out = in; } } "
                       "graph Alternative [[ main ]] { input stream in; output stream out; node p = lib.Gain; connection { in -> p.in; p.out -> out; } }");
    YdspBundleCompileOptions options;
    for (const auto os : { YdspTargetOperatingSystem::macosTarget, YdspTargetOperatingSystem::linuxTarget, YdspTargetOperatingSystem::windowsTarget })
        for (const auto arch : { YdspTargetArchitecture::arm64, YdspTargetArchitecture::x64 })
            options.nativeTargets.push_back ({ os, arch });
    std::array<MemoryBlock, 2> bytes;
    for (int i = 0; i < 2; ++i)
    {
        YdspCompiler compiler;
        auto bundle = compiler.compileProjectBundle (manifest, options, i == 0 ? "" : "Alternative");
        ASSERT_TRUE (bundle.wasOk()) << compiler.getDiagnostics().toString();
        ASSERT_EQ (3u, bundle.getReference().getSources().size());
        ASSERT_TRUE (bundle.getReference().saveToMemoryBlock (bytes[static_cast<size_t> (i)]).wasOk());
    }
    ASSERT_TRUE (directory.deleteRecursively());
    for (int i = 0; i < 2; ++i)
    {
        auto loaded = YdspBundle::loadFromMemoryBlock (bytes[static_cast<size_t> (i)]);
        ASSERT_TRUE (loaded.wasOk()) << loaded.getErrorMessage();
        auto graph = loaded.getReference().instantiate();
        ASSERT_TRUE (graph.wasOk()) << graph.getErrorMessage();
        expectOutput (*graph.getReference(), i == 0 ? 0.25f : 0.5f);
    }
}

TEST_F (YdspProjectTests, EditorOverridesIncludeManifestAndImportedSources)
{
    project ("WrongMain", "[Main.ydsp, lib/Gain.ydsp]");
    write ("Main.ydsp", "import lib.Gain as lib; graph Main { input stream in; output stream out; node p = lib.Gain; connection { in -> p.in; p.out -> out; } }");
    write ("lib/Gain.ydsp", "invalid on disk");
    YdspCompileOptions options;
    options.sourceOverrides[manifest.getFullPathName()] = "formatVersion: 1\nmain: Main\nsources: [Main.ydsp, lib/Gain.ydsp]\n";
    const auto importedPath = directory.getChildFile ("lib/Gain.ydsp").getFullPathName();
    options.sourceOverrides[importedPath] = "processor Gain { input stream in; output stream out; process { out = in * 2.0; } }";
    YdspCompiler compiler;
    auto graph = compiler.compileProject (manifest, options);
    ASSERT_TRUE (graph.wasOk()) << compiler.getDiagnostics().toString();
    expectOutput (*graph.getReference(), 0.5f);
    options.sourceOverrides[importedPath] = "processor Gain { input stream in; output stream out; process { out = missing; } }";
    EXPECT_FALSE (compiler.compileProject (manifest, options).wasOk());
    EXPECT_TRUE (compiler.getDiagnostics().toString().contains (importedPath + ":"));
}

TEST_F (YdspProjectTests, ProjectBundlesRequireTheirEntryPointChunkAndVersion)
{
    project ("Main", "[Main.ydsp]");
    write ("Main.ydsp", "processor Main { output stream out; process { out = 0.0; } }");
    YdspCompiler compiler;
    auto bundle = compiler.compileProjectBundle (manifest, {});
    ASSERT_TRUE (bundle.wasOk()) << compiler.getDiagnostics().toString();
    MemoryBlock bytes;
    ASSERT_TRUE (bundle.getReference().saveToMemoryBlock (bytes).wasOk());
    // RIFF header (12 bytes), VERS header (8 bytes), then the version word.
    ASSERT_GT (bytes.getSize(), 28u);
    auto* data = static_cast<uint8_t*> (bytes.getData());
    ASSERT_EQ (3, data[20]);
    data[20] = 2;
    EXPECT_FALSE (YdspBundle::loadFromMemoryBlock (bytes).wasOk());
    data[20] = 3;
    // Hide PROJ as an unknown chunk: a version 3 reader must still reject it.
    ASSERT_EQ ('P', data[24]);
    data[24] = 'X';
    EXPECT_FALSE (YdspBundle::loadFromMemoryBlock (bytes).wasOk());
}

TEST_F (YdspProjectTests, LibraryValidationResolvesImportsWithoutChoosingAnImportedGraph)
{
    write ("lib/Math.ydsp", "func twice (x: float) : float { return x * 2.0; }");
    write ("lib/Graph.ydsp", "processor P { output stream out; process { out = 0.0; } } graph G { output stream out; node p = P; connection { p.out -> out; } }");
    const auto source = String ("import lib.Math as math; import lib.Graph as graphs; processor Gain { input stream in; output stream out; process { out = math.twice (in); } }");
    YdspCompiler compiler;
    const auto path = directory.getChildFile ("Library.ydsp").getFullPathName();
    EXPECT_TRUE (compiler.validate (source, {}, path).wasOk()) << compiler.getDiagnostics().toString();
    YdspCompileOptions options;
    options.sourceOverrides[directory.getChildFile ("lib/Math.ydsp").getFullPathName()] = "func twice (x: float) : float { return missing; }";
    EXPECT_FALSE (compiler.validate (source, options, path).wasOk());
    EXPECT_TRUE (compiler.getDiagnostics().toString().contains ("Math.ydsp:"));
}
