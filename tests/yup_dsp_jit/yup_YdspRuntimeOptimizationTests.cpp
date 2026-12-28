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
#include <thread>

#include "yup_YdspTestPatches.h"
#include "yup_YdspAllocationCounter.h"

using namespace yup;

class YdspRuntimeOptimizationTests : public ::testing::Test
{
protected:
    YdspCompiler compiler;

    YdspCompileOptions strictOptions()
    {
        YdspCompileOptions options;
        options.optimizationTier = YdspOptimizationTier::baseline;
        options.targetPolicy = YdspTargetPolicy::baseline;
        options.fastMath = false;
        return options;
    }

    std::unique_ptr<YdspAudioGraph> chain (bool doublePrecision, bool readsOutput = false)
    {
        const String type = doublePrecision ? "float64" : "float";
        const auto expression = readsOutput ? "in + out" : "in + 1.0";

        // Connected output events prevent chain fusion while keeping sample-mode overwritesOutputs intact.
        const auto source = String ("processor Step { input stream ") + type
            + " in; output stream " + type + " out; output event ev; process { out = " + expression + "; } } "
            + "graph G { input stream " + type + " x; output stream " + type + " y; "
              "output event ev0; output event ev1; output event ev2; output event ev3; "
              "node a = Step; node b = Step; node c = Step; node d = Step; "
              "connection { x -> a.in; a.out -> b.in; b.out -> c.in; c.out -> d.in; d.out -> y; "
              "a.ev -> ev0; b.ev -> ev1; c.ev -> ev2; d.ev -> ev3; } }";

        return yup::test::patches::compilePatch (source, compiler, strictOptions());
    }
};

TEST_F (YdspRuntimeOptimizationTests, SampleLoopPlaysPrefixAndWrapsInterpolationTapsInsideRegion)
{
    auto compiled = compiler.compile (R"YDSP(
        import std.math.SamplePlayback as player;
        processor Probe {
            output stream line, curve, single, invalid;
            state float64 position, once;
            process {
                line = player.linearLoop (0, 0, position, 1, 4);
                curve = player.cubicLoop (0, 0, position, 1, 4);
                single = player.cubicLoop (0, 0, float64 (2.5), 2, 3);
                invalid = player.linearLoop (0, 0, once, 2, 2);
                position = player.advanceLoop (0, position, position < 1.0 ? 1.0 : 13.0, 1, 4);
                once = player.advanceLoop (0, once, 2.0, 1, 6);
            }
        }
        graph G {
            node p = Probe;
            output p.line;
            output p.curve;
            output p.single;
            output p.invalid;
        }
    )YDSP");
    ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();
    auto& graph = *compiled.getReference();
    ASSERT_TRUE (graph.prepare (48000.0, 10).wasOk());
    AudioBuffer<float> source (1, 5);
    for (int i = 0; i < 5; ++i)
        source.setSample (0, i, static_cast<float> (i * i));

    ASSERT_TRUE (graph.bindSample (source, 24000.0).wasOk());
    std::array<float, 10> line {}, curve {}, single {}, invalid {};
    YdspOutputBuffer outputs[] { Span<float> (line), Span<float> (curve), Span<float> (single), Span<float> (invalid) };
    ASSERT_EQ (YdspProcessResult::ok, graph.process ({ {}, outputs, 10 }));

    // After the prefix, each step skips two loops plus half a frame.
    // Half-frame Hermite weights are (-1, 9, 9, -1) / 16.
    EXPECT_EQ ((std::array<float, 10> { 0, 0.5f, 1, 2.5f, 4, 6.5f, 9, 5, 1, 2.5f }), line);
    EXPECT_EQ ((std::array<float, 10> { 0, 0.3125f, 1, 1.6875f, 4, 7.1875f, 9, 5.125f, 1, 1.6875f }), curve);
    for (const auto sample : single)
        EXPECT_EQ (4.0f, sample);
    EXPECT_EQ ((std::array<float, 10> { 0, 1, 4, 9, 16 }), invalid);
}

TEST_F (YdspRuntimeOptimizationTests, ConvolutionTruncatesAndPadsBoundImpulsesAndResetsHistory)
{
    auto compiled = compiler.compile (R"YDSP(
        import std.fx.Convolution as fx;
        graph G {
            input stream x;
            output stream y;
            node fir = fx.Convolution (Taps = 3, slot = 1, channel = 1);
            connection { x -> fir.in; fir.out -> y; }
        }
    )YDSP");
    ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();
    auto& graph = *compiled.getReference();
    ASSERT_TRUE (graph.prepare (48000.0, 2).wasOk());

    using Block = std::array<float, 2>;
    const auto check = [&] (Block input, Block expected)
    {
        Block output {};
        const YdspInputBuffer inputs[] { Span<const float> (input) };
        YdspOutputBuffer outputs[] { Span<float> (output) };
        ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, 2 }));
        EXPECT_EQ (expected, output);
    };

    const float left[] { 2, 2, 2, 2 };
    const float right[] { 1, -0.5f, 0.25f, 8 };
    const float* channels[] { left, right };
    ASSERT_TRUE (graph.bindSample (0, channels, 2, 48000.0).wasOk());
    check ({ 1, 0 }, { 0, 0 });

    ASSERT_TRUE (graph.bindSample (1, channels, 4, 48000.0).wasOk());
    graph.reset();
    check ({ 1, 0 }, { 1, -0.5f });
    check ({ 0, 0 }, { 0.25f, 0 });
    check ({ 1, 2 }, { 1, 1.5f });
    graph.reset();
    check ({ 0, 1 }, { 0, 1 });

    ASSERT_TRUE (graph.bindSample (1, channels, 2, 48000.0).wasOk());
    graph.reset();
    check ({ 1, 0 }, { 1, -0.5f });
    check ({ 0, 0 }, { 0, 0 });
}

TEST_F (YdspRuntimeOptimizationTests, SaturationMatchesHardAndCubicCurvesAtBothWidths)
{
    auto compiled = compiler.compile (R"YDSP(
        import std.math.Saturation as sat;
        processor Probe {
            input stream float64 x;
            output stream float32 hard, soft;
            output stream float64 hard64, soft64;
            process {
                hard = sat.hardClip (float32 (x));
                soft = sat.softClip (float32 (x));
                hard64 = sat.hardClip (x);
                soft64 = sat.softClip (x);
            }
        }
        graph G {
            node p = Probe;
            input p.x;
            output p.hard;
            output p.soft;
            output p.hard64;
            output p.soft64;
        }
    )YDSP");
    ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();
    auto& graph = *compiled.getReference();
    constexpr std::array<double, 10> x { -8, -1, -0.999, -0.5, 0, 0.123456789, 0.5, 0.999, 1, 8 };
    ASSERT_TRUE (graph.prepare (48000.0, x.size()).wasOk());
    std::array<float, x.size()> hard {}, soft {};
    std::array<double, x.size()> hard64 {}, soft64 {};
    const YdspInputBuffer inputs[] { Span<const double> (x) };
    YdspOutputBuffer outputs[] { Span<float> (hard), Span<float> (soft), Span<double> (hard64), Span<double> (soft64) };
    ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, x.size() }));

    for (size_t i = 0; i < x.size(); ++i)
    {
        const auto v = x[i];
        const auto clipped = std::clamp (v, -1.0, 1.0);
        const auto cubic = std::abs (v) >= 1.0 ? clipped : (3 * v - v * v * v) / 2;
        EXPECT_EQ (static_cast<float> (clipped), hard[i]);
        EXPECT_FLOAT_EQ (static_cast<float> (cubic), soft[i]);
        EXPECT_EQ (clipped, hard64[i]);
        EXPECT_DOUBLE_EQ (cubic, soft64[i]);
    }
}

TEST_F (YdspRuntimeOptimizationTests, HorizontalAmbisonicsMatchesCardinalAxesAndStereoCardioids)
{
    auto compiled = compiler.compile (R"YDSP(
        import std.math.Ambisonics as ambi;
        processor Probe {
            input stream mono, azimuth;
            output stream omni, lateral, forward, left, right;
            process {
                let (w, y, x) = ambi.encodeHorizontal (mono, azimuth);
                let (l, r) = ambi.decodeStereo (w, y, x);
                omni = w;
                lateral = y;
                forward = x;
                left = l;
                right = r;
            }
        }
        graph G {
            node p = Probe;
            input p.mono;
            input p.azimuth;
            output p.omni;
            output p.lateral;
            output p.forward;
            output p.left;
            output p.right;
        }
    )YDSP", strictOptions());
    ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();
    auto& graph = *compiled.getReference();
    constexpr auto q = MathConstants<float>::pi / 4;
    constexpr std::array<float, 8> angles { 0, 2 * q, -2 * q, 4 * q, q, -q, 3 * q, -3 * q };
    constexpr std::array<float, 8> mono { 1, 1, 1, 1, -0.5f, -0.5f, 1, 1 };
    ASSERT_TRUE (graph.prepare (48000.0, angles.size()).wasOk());
    std::array<float, angles.size()> w {}, y {}, x {}, left {}, right {};
    const YdspInputBuffer inputs[] { Span<const float> (mono), Span<const float> (angles) };
    YdspOutputBuffer outputs[] { Span<float> (w), Span<float> (y), Span<float> (x), Span<float> (left), Span<float> (right) };
    ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, angles.size() }));

    EXPECT_EQ (mono, w);
    constexpr std::array<float, 4> lateral { 0, 1, -1, 0 };
    constexpr std::array<float, 4> forward { 1, 0, 0, -1 };
    for (size_t i = 0; i < lateral.size(); ++i)
    {
        EXPECT_NEAR (lateral[i], y[i], 1e-6f);
        EXPECT_NEAR (forward[i], x[i], 1e-6f);
    }

    // On axis, perpendicular and opposite each virtual microphone.
    constexpr std::array<float, 4> expectedLeft { -0.5f, -0.25f, 0.5f, 0 };
    constexpr std::array<float, 4> expectedRight { -0.25f, -0.5f, 0, 0.5f };
    for (size_t i = 0; i < expectedLeft.size(); ++i)
    {
        EXPECT_NEAR (expectedLeft[i], left[i + 4], 1e-6f);
        EXPECT_NEAR (expectedRight[i], right[i + 4], 1e-6f);
    }
}

TEST_F (YdspRuntimeOptimizationTests, LargeScalarBankPreservesUpdatesAcrossSamplesAndReset)
{
    String source = "processor Bank { output stream out; state int count = 0; ";
    for (int i = 0; i < 128; ++i)
        source << "state float s" << i << " = " << i << ".0; ";

    source << "process { count = count + 1; s0 = s0 + 1.0; ";
    for (int i = 1; i < 128; ++i)
        source << "s" << i << " = 0.25 * (s" << i << " + s" << i << ") + 0.5 * s" << (i - 1) << " + 1.0; ";

    source << "out = s127 + float(count); } } graph G { output stream y; node p = Bank; connection { p.out -> y; } }";
    for (const bool fastMath : { false, true })
    {
        YdspCompileOptions options;
        options.fastMath = fastMath;
        auto graph = yup::test::patches::compilePatch (source, compiler, options);
        ASSERT_NE (graph, nullptr);
        ASSERT_TRUE (graph->prepare (48000.0, 9).wasOk());
        std::array<float, 9> output {};
        YdspOutputBuffer outputs[] { Span<float> (output) };
        for (int pass = 0; pass < 2; ++pass)
        {
            graph->reset();
            int sample = 0;
            for (const int frames : { 3, 9, 1 })
            {
                ASSERT_EQ (YdspProcessResult::ok, graph->process ({ {}, outputs, frames }));
                for (int i = 0; i < frames; ++i)
                    EXPECT_EQ (127 + 2 * ++sample, output[static_cast<size_t> (i)]);
            }
        }
    }
}

TEST_F (YdspRuntimeOptimizationTests, IntegerLiteralsRemainExactThroughDefaultsStateAndConstantSubstitution)
{
    const auto source = R"YDSP(
        let exact = 9007199254740993;
        processor P {
            input parameter int64 defaultValue = 9223372036854775807;
            input parameter int64 forwarded = 0;
            output stream out;
            output parameter int64 literal, constant, storedValue, minimum, defaultMeter, forwardedMeter;
            state int64 stored = 9007199254740993;
            process {
                int64 value = 9007199254740993;
                literal = value;
                constant = exact;
                storedValue = stored;
                minimum = -9223372036854775808;
                defaultMeter = defaultValue;
                forwardedMeter = forwarded;
                out = 0.0;
            }
        }
        graph G {
            input parameter int64 forwarded = 9007199254740993;
            output stream y;
            node p = P;
            connection { p.out -> y; forwarded -> p.forwarded; }
        }
    )YDSP";
    for (const auto tier : { YdspOptimizationTier::baseline, YdspOptimizationTier::automatic, YdspOptimizationTier::aggressive })
    {
        YdspCompileOptions options;
        options.optimizationTier = tier;
        auto graphOwner = yup::test::patches::compilePatch (source, compiler, options);
        ASSERT_TRUE (graphOwner != nullptr);
        auto& graph = *graphOwner;
        ASSERT_TRUE (graph.prepare (48000.0, 1).wasOk());
        std::array<float, 1> output {};
        YdspOutputBuffer outputs[] { Span<float> (output) };
        ASSERT_EQ (YdspProcessResult::ok, graph.process ({ {}, outputs, 1 }));
        for (const auto* meter : { "p.literal", "p.constant", "p.storedValue", "p.forwardedMeter" })
            EXPECT_EQ (9007199254740993LL, graph.getIntOutputValue (meter)) << meter;
        EXPECT_EQ (std::numeric_limits<int64_t>::min(), graph.getIntOutputValue ("p.minimum"));
        EXPECT_EQ (std::numeric_limits<int64_t>::max(), graph.getIntOutputValue ("p.defaultMeter"));
    }
}

TEST_F (YdspRuntimeOptimizationTests, IntegerNegationAbsoluteValueAndDivisionSaturateAtBothWidths)
{
    for (const bool wide : { false, true })
    {
        const int64_t minimum = wide ? std::numeric_limits<int64_t>::min() : std::numeric_limits<int32_t>::min();
        const int64_t maximum = wide ? std::numeric_limits<int64_t>::max() : std::numeric_limits<int32_t>::max();
        const auto source = String (R"YDSP(
            processor P {
                input parameter int64 inputA = 0, inputB = 0;
                input parameter int64 negativeMinimum = -(-9223372036854775808);
                output parameter int64 defaultNeg;
                output parameter int64 negative, magnitude, quotient, remainder, aliased;
                output parameter int64 foldedNeg, foldedAbs, foldedDiv, foldedRem, foldedZero;
                output stream out;
                process {
                    defaultNeg = negativeMinimum;
                    TYPE a = TYPE (inputA);
                    TYPE b = TYPE (inputB);
                    negative = int64 (-a);
                    magnitude = int64 (abs (a));
                    quotient = int64 (a / b);
                    remainder = int64 (a % b);
                    TYPE copy = a;
                    copy = -copy;
                    aliased = int64 (copy);
                    TYPE low = MINIMUM;
                    TYPE minusOne = -1;
                    TYPE zero = 0;
                    foldedNeg = int64 (-low);
                    foldedAbs = int64 (abs (low));
                    foldedDiv = int64 (low / minusOne);
                    foldedRem = int64 (low % minusOne);
                    foldedZero = int64 (low / zero);
                    out = 0.0;
                }
            }
            graph G { output stream y; node p = P; connection { p.out -> y; } }
        )YDSP").replace ("TYPE", wide ? "int64" : "int32")
                   .replace ("MINIMUM", wide ? "-9223372036854775808" : "-2147483648");

        for (const auto tier : { YdspOptimizationTier::baseline, YdspOptimizationTier::automatic, YdspOptimizationTier::aggressive })
        {
            for (const bool fastMath : { false, true })
            {
                auto options = strictOptions();
                SCOPED_TRACE (::testing::Message() << "wide=" << wide << ", tier=" << static_cast<int> (tier) << ", fastMath=" << fastMath);
                options.optimizationTier = tier;
                options.fastMath = fastMath;
                auto graphOwner = yup::test::patches::compilePatch (source, compiler, options);
                ASSERT_TRUE (graphOwner != nullptr);
                auto& graph = *graphOwner;
                ASSERT_TRUE (graph.prepare (48000.0, 1).wasOk());
                float output = 0.0f;
                YdspOutputBuffer outputs[] { Span<float> (&output, 1) };
                for (const int64_t a : { minimum, minimum + 1, int64_t { -7 }, int64_t { 0 }, int64_t { 7 }, maximum })
                {
                    for (const int64_t b : { int64_t { -1 }, int64_t { 0 }, int64_t { 1 }, int64_t { 3 } })
                    {
                        SCOPED_TRACE (::testing::Message() << "a=" << a << ", b=" << b);
                        graph.setIntParameter ("p.inputA", a);
                        graph.setIntParameter ("p.inputB", b);
                        ASSERT_EQ (YdspProcessResult::ok, graph.process ({ {}, outputs, 1 }));
                        EXPECT_EQ (std::numeric_limits<int64_t>::max(), graph.getIntOutputValue ("p.defaultNeg"));
                        const auto negated = a == minimum ? maximum : -a;
                        const auto quotient = b == 0 ? 0 : (a == minimum && b == -1 ? maximum : a / b);
                        const auto remainder = b == 0 || (a == minimum && b == -1) ? 0 : a % b;
                        EXPECT_EQ (negated, graph.getIntOutputValue ("p.negative"));
                        EXPECT_EQ (negated, graph.getIntOutputValue ("p.aliased"));
                        EXPECT_EQ (a < 0 ? negated : a, graph.getIntOutputValue ("p.magnitude"));
                        EXPECT_EQ (quotient, graph.getIntOutputValue ("p.quotient"));
                        EXPECT_EQ (remainder, graph.getIntOutputValue ("p.remainder"));
                        for (const auto* meter : { "p.foldedNeg", "p.foldedAbs", "p.foldedDiv" })
                            EXPECT_EQ (maximum, graph.getIntOutputValue (meter));
                        EXPECT_EQ (0, graph.getIntOutputValue ("p.foldedRem"));
                        EXPECT_EQ (0, graph.getIntOutputValue ("p.foldedZero"));
                    }
                }
            }
        }
    }
}

TEST_F (YdspRuntimeOptimizationTests, IntegerBinaryArithmeticSaturatesAtBothWidths)
{
    for (const bool wide : { false, true })
    {
        const int64_t lo = wide ? std::numeric_limits<int64_t>::min() : std::numeric_limits<int32_t>::min();
        const int64_t hi = wide ? std::numeric_limits<int64_t>::max() : std::numeric_limits<int32_t>::max();
        struct Case { int64_t a, b, sum, difference, product; };
        const Case cases[] {
            { hi, 1, hi, hi - 1, hi }, { lo, -1, lo, lo + 1, hi },
            { lo, 1, lo + 1, lo, lo }, { hi, -1, hi - 1, hi, -hi },
            { hi, hi, hi, 0, hi }, { lo, lo, lo, 0, hi },
            { hi, lo, -1, hi, lo }, { lo, hi, -1, lo, lo },
            { lo, 0, lo, lo, 0 }, { 0, lo, lo, hi, 0 },
            { 7, -3, 4, 10, -21 }, { -7, -3, -10, -4, 21 },
            { hi / 2, 2, hi / 2 + 2, hi / 2 - 2, hi - 1 },
            { lo / 2, 2, lo / 2 + 2, lo / 2 - 2, lo },
        };
        const auto source = String (R"YDSP(
            processor P {
                input parameter int64 inputA = 0, inputB = 0;
                output parameter int64 sum, difference, product, aliased;
                output parameter int64 foldedSum, foldedDifference, foldedProduct;
                output stream out;
                process {
                    TYPE a = TYPE (inputA);
                    TYPE b = TYPE (inputB);
                    sum = int64 (a + b); difference = int64 (a - b); product = int64 (a * b);
                    TYPE copy = a; copy = copy * b; aliased = int64 (copy);
                    TYPE high = HIGH; TYPE low = LOW; TYPE one = 1; TYPE minusOne = -1;
                    foldedSum = int64 (high + one);
                    foldedDifference = int64 (low - one);
                    foldedProduct = int64 (low * minusOne);
                    out = 0.0;
                }
            }
            graph G { output stream y; node p = P; connection { p.out -> y; } }
        )YDSP").replace ("TYPE", wide ? "int64" : "int32")
                   .replace ("HIGH", String (hi)).replace ("LOW", String (lo));
        for (const auto tier : { YdspOptimizationTier::baseline, YdspOptimizationTier::automatic, YdspOptimizationTier::aggressive })
            for (const bool fastMath : { false, true })
            {
                SCOPED_TRACE (::testing::Message() << "wide=" << wide << ", tier=" << static_cast<int> (tier) << ", fastMath=" << fastMath);
                auto options = strictOptions();
                options.optimizationTier = tier;
                options.fastMath = fastMath;
                auto graphOwner = yup::test::patches::compilePatch (source, compiler, options);
                ASSERT_TRUE (graphOwner != nullptr);
                auto& graph = *graphOwner;
                ASSERT_TRUE (graph.prepare (48000.0, 1).wasOk());
                float output = 0.0f;
                YdspOutputBuffer outputs[] { Span<float> (&output, 1) };
                for (const auto& item : cases)
                {
                    SCOPED_TRACE (::testing::Message() << "a=" << item.a << ", b=" << item.b);
                    graph.setIntParameter ("p.inputA", item.a);
                    graph.setIntParameter ("p.inputB", item.b);
                    ASSERT_EQ (YdspProcessResult::ok, graph.process ({ {}, outputs, 1 }));
                    EXPECT_EQ (item.sum, graph.getIntOutputValue ("p.sum"));
                    EXPECT_EQ (item.difference, graph.getIntOutputValue ("p.difference"));
                    EXPECT_EQ (item.product, graph.getIntOutputValue ("p.product"));
                    EXPECT_EQ (item.product, graph.getIntOutputValue ("p.aliased"));
                    EXPECT_EQ (hi, graph.getIntOutputValue ("p.foldedSum"));
                    EXPECT_EQ (lo, graph.getIntOutputValue ("p.foldedDifference"));
                    EXPECT_EQ (hi, graph.getIntOutputValue ("p.foldedProduct"));
                }
            }
    }
}

TEST_F (YdspRuntimeOptimizationTests, FloatToIntegerConversionsSaturateAndMapNaNToZero)
{
    struct Case { double value; int64_t narrow, wide; };
    const Case cases[] {
        { 0.0, 0, 0 }, { -0.0, 0, 0 }, { 7.75, 7, 7 }, { -7.75, -7, -7 },
        { 2147483648.0, 2147483647, 2147483648 },
        { -2147483648.0, -2147483648, -2147483648 },
        { 9223372036854775808.0, 2147483647, std::numeric_limits<int64_t>::max() },
        { -9223372036854775808.0, -2147483648, std::numeric_limits<int64_t>::min() },
        { std::numeric_limits<double>::infinity(), 2147483647, std::numeric_limits<int64_t>::max() },
        { -std::numeric_limits<double>::infinity(), -2147483648, std::numeric_limits<int64_t>::min() },
        { std::numeric_limits<double>::quiet_NaN(), 0, 0 },
    };
    for (const bool doublePrecision : { false, true })
        for (const auto tier : { YdspOptimizationTier::baseline, YdspOptimizationTier::automatic, YdspOptimizationTier::aggressive })
            for (const bool fastMath : { false, true })
            {
                const auto source = String (R"YDSP(
                    processor P {
                        input parameter TYPE value = 0.0;
                        output parameter int64 narrow, wide;
                        output stream out;
                        process { narrow = int64 (int32 (value)); wide = int64 (value); out = 0.0; }
                    }
                    graph G { output stream y; node p = P; connection { p.out -> y; } }
                )YDSP").replace ("TYPE", doublePrecision ? "float64" : "float32");
                auto options = strictOptions();
                options.optimizationTier = tier;
                options.fastMath = fastMath;
                auto graphOwner = yup::test::patches::compilePatch (source, compiler, options);
                ASSERT_TRUE (graphOwner != nullptr);
                auto& graph = *graphOwner;
                ASSERT_TRUE (graph.prepare (48000.0, 1).wasOk());
                float output = 0.0f;
                YdspOutputBuffer outputs[] { Span<float> (&output, 1) };
                for (const auto& item : cases)
                {
                    SCOPED_TRACE (::testing::Message() << "value=" << item.value << ", double=" << doublePrecision << ", tier=" << static_cast<int> (tier) << ", fastMath=" << fastMath);
                    if (doublePrecision) graph.setDoubleParameter ("p.value", item.value);
                    else graph.setParameter ("p.value", static_cast<float> (item.value));
                    ASSERT_EQ (YdspProcessResult::ok, graph.process ({ {}, outputs, 1 }));
                    EXPECT_EQ (item.narrow, graph.getIntOutputValue ("p.narrow"));
                    EXPECT_EQ (item.wide, graph.getIntOutputValue ("p.wide"));
                }
            }
}

TEST_F (YdspRuntimeOptimizationTests, FoldedAndRuntimeIntegerOverflowComparisonsAgree)
{
    const auto source = R"YDSP(
        processor P {
            input parameter int32 largest = 2147483647;
            input parameter int32 smallest = -2147483648;
            input parameter int32 factor = 65536;
            output parameter int64 live, folded;
            output stream out;
            process {
                int32 a = 2147483647;
                int32 b = -2147483648;
                int32 c = 65536;
                live = ((largest + 1) < 0 ? 1 : 0)
                     + ((smallest - 1) > 0 ? 2 : 0)
                     + ((factor * factor) == 0 ? 4 : 0);
                folded = ((a + 1) < 0 ? 1 : 0)
                       + ((b - 1) > 0 ? 2 : 0)
                       + ((c * c) == 0 ? 4 : 0);
                out = 0.0;
            }
        }
        graph G { output stream y; node p = P; connection { p.out -> y; } }
    )YDSP";
    for (const auto tier : { YdspOptimizationTier::baseline, YdspOptimizationTier::automatic, YdspOptimizationTier::aggressive })
        for (const bool fastMath : { false, true })
        {
            SCOPED_TRACE (::testing::Message() << "tier=" << static_cast<int> (tier) << ", fastMath=" << fastMath);
            auto options = strictOptions();
            options.optimizationTier = tier;
            options.fastMath = fastMath;
            auto graphOwner = yup::test::patches::compilePatch (source, compiler, options);
            ASSERT_TRUE (graphOwner != nullptr);
            auto& graph = *graphOwner;
            ASSERT_TRUE (graph.prepare (48000.0, 1).wasOk());
            float output = 0.0f;
            YdspOutputBuffer outputs[] { Span<float> (&output, 1) };
            ASSERT_EQ (YdspProcessResult::ok, graph.process ({ {}, outputs, 1 }));
            EXPECT_EQ (0, graph.getIntOutputValue ("p.live"));
            EXPECT_EQ (0, graph.getIntOutputValue ("p.folded"));
        }
}

TEST_F (YdspRuntimeOptimizationTests, FoldedAndRuntimeShiftsAgreeAtBothWidths)
{
    for (const bool wide : { false, true })
        for (const int count : { -1, 0, 1, 31, 32, 33, 63, 64, 65 })
        {
            const auto source = String (R"YDSP(
                processor P {
                    input parameter TYPE inputA = -7;
                    input parameter TYPE inputB = COUNT;
                    output parameter int64 liveLeft, liveRight, foldedLeft, foldedRight;
                    output stream out;
                    process {
                        TYPE a = -7;
                        TYPE b = COUNT;
                        liveLeft = int64 (inputA << inputB);
                        liveRight = int64 (inputA >> inputB);
                        foldedLeft = int64 (a << b);
                        foldedRight = int64 (a >> b);
                        out = 0.0;
                    }
                }
                graph G { output stream y; node p = P; connection { p.out -> y; } }
            )YDSP").replace ("TYPE", wide ? "int64" : "int32").replace ("COUNT", String (count));
            for (const auto tier : { YdspOptimizationTier::baseline, YdspOptimizationTier::automatic, YdspOptimizationTier::aggressive })
                for (const bool fastMath : { false, true })
                {
                    SCOPED_TRACE (::testing::Message() << "wide=" << wide << ", count=" << count << ", tier=" << static_cast<int> (tier) << ", fastMath=" << fastMath);
                    auto options = strictOptions();
                    options.optimizationTier = tier;
                    options.fastMath = fastMath;
                    auto graphOwner = yup::test::patches::compilePatch (source, compiler, options);
                    ASSERT_TRUE (graphOwner != nullptr);
                    auto& graph = *graphOwner;
                    ASSERT_TRUE (graph.prepare (48000.0, 1).wasOk());
                    float output = 0.0f;
                    YdspOutputBuffer outputs[] { Span<float> (&output, 1) };
                    ASSERT_EQ (YdspProcessResult::ok, graph.process ({ {}, outputs, 1 }));
                    EXPECT_EQ (graph.getIntOutputValue ("p.liveLeft"), graph.getIntOutputValue ("p.foldedLeft"));
                    EXPECT_EQ (graph.getIntOutputValue ("p.liveRight"), graph.getIntOutputValue ("p.foldedRight"));
                }
        }
}

TEST_F (YdspRuntimeOptimizationTests, ValueIdentifierAndOutputParameterPreserveMeterBehavior)
{
    const auto source = R"YDSP(
        processor P {
            input stream in;
            input parameter float gain = 2.0;
            output stream out;
            output parameter float level;
            process {
                float value = in * gain;
                out = value;
                level = value;
            }
        }
        graph G {
            input stream x; output stream y;
            input parameter float gain = 3.0;
            output parameter float level;
            node p = P;
            connection { x -> p.in; p.out -> y; gain -> p.gain; p.level -> level; }
        }
    )YDSP";
    auto graphOwner = yup::test::patches::compilePatch (source, compiler);
    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    ASSERT_TRUE (graph.prepare (48000.0, 1).wasOk());
    const std::array<float, 1> input { 0.25f };
    std::array<float, 1> output {};
    const YdspInputBuffer inputs[] { Span<const float> (input) };
    YdspOutputBuffer outputs[] { Span<float> (output) };
    ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, 1 }));
    EXPECT_FLOAT_EQ (0.75f, output[0]);
    EXPECT_FLOAT_EQ (0.75f, graph.getOutputValue ("level"));
}

TEST_F (YdspRuntimeOptimizationTests, ConditionalExpressionsEvaluateOnlyTheSelectedBranch)
{
    const auto source = R"YDSP(
        processor P {
            input stream in; output stream out;
            state int calls;
            func touch (result: bool): bool { calls = calls + 1; return result; }
            func number (value: float): float { calls = calls + 1; return value; }
            process {
                calls = 0;
                let positive = in > 0.0;
                let a = positive && touch (true);
                let b = positive || touch (false);
                let c = positive ? number (2.0) : number (3.0);
                let d = positive ? (a ? 4.0 : number (100.0)) : (b ? number (100.0) : 5.0);
                let eager = select (positive, number (6.0), number (7.0));
                out = float (calls) * 1000.0 + c * 100.0 + d * 10.0 + eager;
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP";
    for (const auto tier : { YdspOptimizationTier::baseline, YdspOptimizationTier::automatic, YdspOptimizationTier::aggressive })
    {
        for (const bool fastMath : { false, true })
        {
            YdspCompileOptions options;
            options.optimizationTier = tier;
            options.fastMath = fastMath;
            auto graphOwner = yup::test::patches::compilePatch (source, compiler, options);
            ASSERT_TRUE (graphOwner != nullptr);
            auto& graph = *graphOwner;
            ASSERT_TRUE (graph.prepare (48000.0, 5).wasOk());
            const std::array<float, 5> input { 1.0f, -1.0f, 1.0f, 0.0f, -1.0f };
            std::array<float, 5> output {};
            const YdspInputBuffer inputs[] { Span<const float> (input) };
            YdspOutputBuffer outputs[] { Span<float> (output) };
            ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, 5 }));
            for (size_t i = 0; i < input.size(); ++i)
                EXPECT_FLOAT_EQ (input[i] > 0.0f ? 4246.0f : 4357.0f, output[i]);
        }
    }
}

TEST_F (YdspRuntimeOptimizationTests, InitializationPreservesShortCircuitSideEffects)
{
    const auto source = R"YDSP(
        processor P {
            output stream out;
            state int calls;
            state float result;
            func touch (): bool { calls = calls + 1; return true; }
            func number (value: float64): float64 { calls = calls + 1; return value; }
            init {
                let a = false && touch();
                let b = true || touch();
                let c = b ? number (2.0) : 0;
                let d = a ? 0 : number (3.0);
                result = float (calls) * 100.0 + float (c + d);
            }
            process { out = result; }
        }
        graph G { output stream y; node p = P; connection { p.out -> y; } }
    )YDSP";
    auto graphOwner = yup::test::patches::compilePatch (source, compiler);
    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    ASSERT_TRUE (graph.prepare (48000.0, 1).wasOk());
    std::array<float, 1> output {};
    YdspOutputBuffer outputs[] { Span<float> (output) };
    ASSERT_EQ (YdspProcessResult::ok, graph.process ({ {}, outputs, 1 }));
    EXPECT_FLOAT_EQ (205.0f, output[0]);
}

TEST_F (YdspRuntimeOptimizationTests, InvalidArrayAndStructIndicesReadZeroAndDiscardWrites)
{
    const auto source = R"YDSP(
        processor P {
            input stream in; output stream out;
            output parameter float sentinel;
            state float table[2] = { 10.0, 20.0 };
            struct Voice { float taps[2]; float level; }
            state Voice voices[2];
            init {
                voices[0].taps[0] = 1.0; voices[0].taps[1] = 2.0;
                voices[1].taps[0] = 30.0; voices[1].taps[1] = 40.0;
                voices[0].level = 100.0; voices[1].level = 200.0;
            }
            process {
                let index = int (in);
                out = table[index] + voices[0].taps[index] + voices[index].level;
                if (index < 0 || index >= 2) {
                    table[index] = 999.0;
                    voices[0].taps[index] = 999.0;
                    voices[index].level = 999.0;
                    voices[index].taps[0] = 999.0;
                }
                sentinel = voices[1].taps[0];
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP";
    for (const auto tier : { YdspOptimizationTier::baseline, YdspOptimizationTier::automatic, YdspOptimizationTier::aggressive })
    {
        YdspCompileOptions options;
        options.optimizationTier = tier;
        auto graphOwner = yup::test::patches::compilePatch (source, compiler, options);
        ASSERT_TRUE (graphOwner != nullptr);
        auto& graph = *graphOwner;
        ASSERT_TRUE (graph.prepare (48000.0, 7).wasOk());
        const std::array<float, 7> input { -1.0f, 2.0f, -2147483648.0f, 2147483520.0f, 3.0f, 0.0f, 1.0f };
        std::array<float, 7> output {};
        const YdspInputBuffer inputs[] { Span<const float> (input) };
        YdspOutputBuffer outputs[] { Span<float> (output) };
        ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, 7 }));
        for (size_t i = 0; i < 5; ++i)
            EXPECT_FLOAT_EQ (0.0f, output[i]);
        EXPECT_FLOAT_EQ (111.0f, output[5]);
        EXPECT_FLOAT_EQ (222.0f, output[6]);
        EXPECT_FLOAT_EQ (30.0f, graph.getOutputValue ("p.sentinel"));
    }
}

TEST_F (YdspRuntimeOptimizationTests, BranchlessArrayReadsHandleExtremeIndicesAtEveryNumericWidth)
{
    for (const auto* type : { "float32", "float64", "int32", "int64" })
    {
        const auto source = String (R"YDSP(
            processor P {
                input parameter int64 index;
                output stream out;
                state TYPE data[2] = { 10, 20 };
                process { out = float (data[int32 (index)]); }
            }
            graph G { output stream out; node p = P; connection { p.out -> out; } }
        )YDSP").replace ("TYPE", type);
        for (const auto tier : { YdspOptimizationTier::baseline, YdspOptimizationTier::automatic, YdspOptimizationTier::aggressive })
        {
            YdspCompileOptions options;
            options.optimizationTier = tier;
            auto graphOwner = yup::test::patches::compilePatch (source, compiler, options);
            ASSERT_TRUE (graphOwner != nullptr);
            auto& graph = *graphOwner;
            ASSERT_TRUE (graph.prepare (48000.0, 1).wasOk());
            std::array<float, 1> output {};
            YdspOutputBuffer outputs[] { Span<float> (output) };
            for (const int index : { std::numeric_limits<int32_t>::min(), -1, 0, 1, 2, std::numeric_limits<int32_t>::max() })
            {
                graph.setIntParameter ("p.index", index);
                ASSERT_EQ (YdspProcessResult::ok, graph.process ({ {}, outputs, 1 }));
                EXPECT_FLOAT_EQ (index == 0 ? 10.0f : index == 1 ? 20.0f : 0.0f, output[0]) << type << " index=" << index;
            }
        }
    }
}

TEST_F (YdspRuntimeOptimizationTests, ProvenMaskedAndClampedIndicesPreserveReadsAndWrites)
{
    for (const bool masked : { false, true })
        for (const auto tier : { YdspOptimizationTier::baseline, YdspOptimizationTier::automatic, YdspOptimizationTier::aggressive })
        {
            const auto source = String (R"YDSP(
                processor P {
                    input parameter int64 index;
                    output stream out;
                    state float data[8];
                    process {
                        let raw = int32 (index);
                        let bounded = EXPRESSION;
                        out = data[bounded];
                        data[bounded] = float (bounded + 1);
                    }
                }
                graph G { output stream out; node p = P; connection { p.out -> out; } }
            )YDSP").replace ("EXPRESSION", masked ? "raw & 7" : "clamp (raw, 0, 7)");
            YdspCompileOptions options;
            options.optimizationTier = tier;
            auto graphOwner = yup::test::patches::compilePatch (source, compiler, options);
            ASSERT_TRUE (graphOwner != nullptr);
            auto& graph = *graphOwner;
            ASSERT_TRUE (graph.prepare (48000.0, 1).wasOk());
            std::array<float, 8> expectedState {};
            std::array<float, 1> output {};
            YdspOutputBuffer outputs[] { Span<float> (output) };
            for (const int index : { std::numeric_limits<int32_t>::min(), -1, 0, 7, 8, std::numeric_limits<int32_t>::max() })
            {
                graph.setIntParameter ("p.index", index);
                ASSERT_EQ (YdspProcessResult::ok, graph.process ({ {}, outputs, 1 }));
                const auto bounded = static_cast<size_t> (masked ? index & 7 : std::clamp (index, 0, 7));
                EXPECT_FLOAT_EQ (expectedState[bounded], output[0]);
                expectedState[bounded] = static_cast<float> (bounded + 1);
            }
        }
}

TEST_F (YdspRuntimeOptimizationTests, ProvenStridedArrayAccessMatchesReferenceAcrossReset)
{
    const auto source = R"YDSP(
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
    )YDSP";
    for (const auto tier : { YdspOptimizationTier::baseline, YdspOptimizationTier::automatic, YdspOptimizationTier::aggressive })
        for (const bool fastMath : { false, true })
        {
            SCOPED_TRACE (::testing::Message() << "tier=" << static_cast<int> (tier) << ", fastMath=" << fastMath);
            auto options = strictOptions();
            options.optimizationTier = tier;
            options.fastMath = fastMath;
            auto graphOwner = yup::test::patches::compilePatch (source, compiler, options);
            ASSERT_TRUE (graphOwner != nullptr);
            auto& graph = *graphOwner;
            ASSERT_TRUE (graph.prepare (48000.0, 8).wasOk());
            const float input[] { -1, 0, 1, 2, 3, -5, 1000000, -1000000 };
            float output[8] {};
            const YdspInputBuffer inputs[] { Span<const float> (input) };
            YdspOutputBuffer outputs[] { Span<float> (output) };
            for (int reset = 0; reset < 2; ++reset)
            {
                graph.reset();
                float reference[16] {};
                for (int block = 0; block < 2; ++block)
                {
                    ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, 8 }));
                    for (size_t i = 0; i < 8; ++i)
                    {
                        const auto index = (static_cast<int32_t> (input[i]) & 3) * 4 + 3;
                        EXPECT_FLOAT_EQ (reference[index], output[i]);
                        reference[index] = input[i];
                    }
                }
            }
        }
}

TEST_F (YdspRuntimeOptimizationTests, InvalidConstantRingUpdateReadsZeroAndDiscardsWrites)
{
    const auto source = R"YDSP(
        processor P {
            input stream in; output stream out;
            state float data[8]; state int wp;
            init { data[0] = 37.0; }
            process {
                wp = -1;
                float invalid = data[wp];
                data[wp] = in;
                out = invalid + data[0];
                wp = wp + 1; if (wp >= 8) { wp = 0; }
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP";
    for (const auto tier : { YdspOptimizationTier::baseline, YdspOptimizationTier::automatic, YdspOptimizationTier::aggressive })
        for (const bool fastMath : { false, true })
        {
            YdspCompileOptions options;
            options.optimizationTier = tier;
            options.fastMath = fastMath;
            auto graphOwner = yup::test::patches::compilePatch (source, compiler, options);
            ASSERT_TRUE (graphOwner != nullptr);
            auto& graph = *graphOwner;
            ASSERT_TRUE (graph.prepare (48000.0, 4).wasOk());
            const std::array<float, 4> input { 11, 22, 33, 44 };
            std::array<float, 4> output {};
            const YdspInputBuffer inputs[] { Span<const float> (input) };
            YdspOutputBuffer outputs[] { Span<float> (output) };
            for (int block = 0; block < 3; ++block)
            {
                ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, 4 }));
                for (const auto value : output)
                    EXPECT_FLOAT_EQ (37.0f, value);
            }
        }
}

TEST_F (YdspRuntimeOptimizationTests, RoundedIncrementsRespectMaskChangesAndNonFiniteInputs)
{
    const auto source = R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state int position, mask;
            process {
                let x = in * 0.5;
                let step = int ((x - rint (x)) * 16.0);
                position = (position + step) & mask;
                mask = select (in < 0.0, 7, 31);
                out = float (position);
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP";

    const auto inf = std::numeric_limits<float>::infinity();
    const std::array input { 0.5f, -1.0f, 3.0f, 1.5f, inf, -inf, std::numeric_limits<float>::quiet_NaN(), 0.25f, -0.75f };
    for (const bool fastMath : { false, true })
    {
        YdspCompileOptions options;
        options.fastMath = fastMath;
        auto graph = yup::test::patches::compilePatch (source, compiler, options);
        ASSERT_NE (nullptr, graph);
        ASSERT_TRUE (graph->prepare (48000.0, 9).wasOk());
        std::array<float, input.size()> output {};
        const YdspInputBuffer inputs[] { Span<const float> (input) };
        YdspOutputBuffer outputs[] { Span<float> (output) };
        int position = 0, mask = 0;
        for (int block = 0; block < 2; ++block)
        {
            ASSERT_EQ (YdspProcessResult::ok, graph->process ({ inputs, outputs, 9 }));
            for (size_t i = 0; i < input.size(); ++i)
            {
                const auto x = input[i] * 0.5f;
                const int step = std::isfinite (x) ? static_cast<int> ((x - std::rint (x)) * 16.0f) : 0;
                position = (position + step) & mask;
                mask = x < 0.0f ? 7 : 31;
                EXPECT_EQ (position, output[i]) << i;
            }
        }
    }
}

TEST_F (YdspRuntimeOptimizationTests, ProvenRingTapsSurviveWrapsParameterChangesAndReset)
{
    const auto source = R"YDSP(
        processor P {
            input stream in; output stream out;
            input parameter float delay = 1.0;
            state float data[8]; state int wp;
            process {
                float d = delay;
                if (d > 8.0) { d = 8.0; }
                if (d < 1.0) { d = 1.0; }
                int a = wp - int (d);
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
    )YDSP";
    for (const auto tier : { YdspOptimizationTier::baseline, YdspOptimizationTier::automatic, YdspOptimizationTier::aggressive })
        for (const bool fastMath : { false, true })
        {
            YdspCompileOptions options;
            options.optimizationTier = tier;
            options.fastMath = fastMath;
            auto graphOwner = yup::test::patches::compilePatch (source, compiler, options);
            ASSERT_TRUE (graphOwner != nullptr);
            auto& graph = *graphOwner;
            ASSERT_TRUE (graph.prepare (48000.0, 17).wasOk());
            for (int reset = 0; reset < 2; ++reset)
            {
                graph.reset();
                std::array<float, 8> ring {};
                int wp = 0;
                for (const float delay : { 1.0f, 8.0f, 3.5f, -100.0f, 100.0f,
                                          std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity(),
                                          std::numeric_limits<float>::quiet_NaN() })
                {
                    graph.setParameter ("p.delay", delay);
                    for (const int length : { 1, 3, 17 })
                    {
                        std::vector<float> input (static_cast<size_t> (length)), output (input.size());
                        for (int i = 0; i < length; ++i) input[static_cast<size_t> (i)] = static_cast<float> (i + 1);
                        const YdspInputBuffer inputs[] { Span<const float> (input) };
                        YdspOutputBuffer outputs[] { Span<float> (output) };
                        ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, length }));
                        for (int i = 0; i < length; ++i)
                        {
                            const int d = std::isnan (delay) ? 0 : static_cast<int> (std::clamp (delay, 1.0f, 8.0f));
                            const int a = (wp - d + 8) % 8;
                            const float expected = ring[static_cast<size_t> (a)] + ring[static_cast<size_t> ((a + 7) % 8)];
                            if (std::isnan (delay))
                            {
                                // Existing native float comparisons may clamp NaN to
                                // the lower endpoint before it reaches the conversion.
                                const float lowerClamped = ring[static_cast<size_t> ((wp + 7) % 8)] + ring[static_cast<size_t> ((wp + 6) % 8)];
                                EXPECT_TRUE (output[static_cast<size_t> (i)] == expected || output[static_cast<size_t> (i)] == lowerClamped);
                            }
                            else
                                EXPECT_FLOAT_EQ (expected, output[static_cast<size_t> (i)]);
                            ring[static_cast<size_t> (wp)] = input[static_cast<size_t> (i)];
                            wp = (wp + 1) % 8;
                        }
                    }
                }
            }
        }
}

TEST_F (YdspRuntimeOptimizationTests, IndexedStreamsCheckTheActualBlockLength)
{
    const auto source = R"YDSP(
        processor P {
            input stream in; output stream out;
            process block {
                for i in 0..blockSize { out[i] = in[i + 1]; }
                out[blockSize] = 999.0;
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP";
    auto graphOwner = yup::test::patches::compilePatch (source, compiler);
    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    ASSERT_TRUE (graph.prepare (48000.0, 7).wasOk());
    const std::array<float, 7> input { 1, 2, 3, 4, 5, 6, 7 };
    std::array<float, 7> output {};
    const YdspInputBuffer inputs[] { Span<const float> (input) };
    YdspOutputBuffer outputs[] { Span<float> (output) };
    for (const int length : { 1, 3, 7 })
    {
        ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, length }));
        for (int i = 0; i + 1 < length; ++i)
            EXPECT_FLOAT_EQ (input[static_cast<size_t> (i + 1)], output[static_cast<size_t> (i)]);
        EXPECT_FLOAT_EQ (0.0f, output[static_cast<size_t> (length - 1)]);
    }
}

TEST_F (YdspRuntimeOptimizationTests, MismatchedLoopAndBufferLengthsRetainBoundsGuards)
{
    for (const bool fixedStreamLoop : { false, true })
    {
        const auto source = String (R"YDSP(
            processor P {
                input stream in; output stream out;
                state float z[8] = { 2.0, 2.0, 2.0, 2.0, 2.0, 2.0, 2.0, 2.0 };
                process block {
        )YDSP") + (fixedStreamLoop
                       ? "for i in 0..blockSize { out[i] = 0.0; } for i in 0..10 { out[i] = in[i] * 2.0; }"
                       : "for i in 0..blockSize { out[i] = in[i] + z[i]; }")
            + "} } graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }";

        for (const auto tier : { YdspOptimizationTier::baseline, YdspOptimizationTier::automatic, YdspOptimizationTier::aggressive })
        {
            YdspCompileOptions options;
            options.optimizationTier = tier;
            auto graphOwner = yup::test::patches::compilePatch (source, compiler, options);
            ASSERT_TRUE (graphOwner != nullptr);
            auto& graph = *graphOwner;
            ASSERT_TRUE (graph.prepare (48000.0, 13).wasOk());
            std::array<float, 13> input;
            std::array<float, 14> output;
            for (size_t i = 0; i < input.size(); ++i)
                input[i] = static_cast<float> (i + 1);

            for (const int length : { 1, 3, 7, 8, 9, 10, 13 })
            {
                output.fill (-999.0f);
                const YdspInputBuffer inputs[] { Span<const float> (input.data(), static_cast<size_t> (length)) };
                YdspOutputBuffer outputs[] { Span<float> (output.data(), static_cast<size_t> (length)) };
                ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, length }));
                for (int i = 0; i < length; ++i)
                {
                    const auto expected = fixedStreamLoop ? (i < 10 ? input[static_cast<size_t> (i)] * 2.0f : 0.0f)
                                                          : input[static_cast<size_t> (i)] + (i < 8 ? 2.0f : 0.0f);
                    EXPECT_FLOAT_EQ (expected, output[static_cast<size_t> (i)]);
                }
                for (size_t i = static_cast<size_t> (length); i < output.size(); ++i)
                    EXPECT_FLOAT_EQ (-999.0f, output[i]);
            }
        }
    }
}

TEST_F (YdspRuntimeOptimizationTests, RejectsOverflowingStructStateLayouts)
{
    const auto source = R"YDSP(
        processor P {
            struct Voice { float samples[65536]; }
            state Voice voices[65536];
            output stream out;
            process { out = 0.0; }
        }
        graph G { output stream y; node p = P; connection { p.out -> y; } }
    )YDSP";
    auto result = compiler.compile (source);
    ASSERT_TRUE (result.failed());
    EXPECT_TRUE (compiler.getDiagnostics().toString().contains ("State layout exceeds"));
}

TEST_F (YdspRuntimeOptimizationTests, VectorFmaPreservesSharedAddendsAcrossBlocks)
{
    for (const bool shared : { false, true })
    {
        const auto source = String (R"YDSP(
            processor P {
                input stream in; output stream out;
                state float z[16];
                process {
                    float sum = 0.0;
                    for i in 0..16 {
                        let product = z[i] * 0.25;
                        z[i] = fma (in, 0.5, product);
                        sum = sum + z[i];
        )YDSP") + (shared ? "sum = sum + product;" : "") + R"YDSP(
                    }
                    out = sum;
                }
            }
            graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
        )YDSP";
        auto graphOwner = yup::test::patches::compilePatch (source, compiler);
        ASSERT_TRUE (graphOwner != nullptr);
        auto& graph = *graphOwner;
        ASSERT_TRUE (graph.prepare (48000.0, 17).wasOk());
        std::vector<float> input (17), output (17);
        const YdspInputBuffer inputs[] { Span<const float> (input) };
        YdspOutputBuffer outputs[] { Span<float> (output) };
        float state = 0.0f;
        for (const int size : { 1, 17, 3 })
        {
            for (int i = 0; i < size; ++i)
                input[static_cast<size_t> (i)] = (i - 8) * 0.0625f;
            ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, size }));
            for (int i = 0; i < size; ++i)
            {
                const float product = state * 0.25f;
                state = std::fma (input[static_cast<size_t> (i)], 0.5f, product);
                EXPECT_NEAR (16.0f * (state + (shared ? product : 0.0f)), output[static_cast<size_t> (i)], 0.00001f);
            }
        }
    }
}

TEST_F (YdspRuntimeOptimizationTests, UnrolledVectorBankPreservesEveryElementAcrossBlocks)
{
    const auto source = R"YDSP(
        processor P {
            input stream in; output stream out;
            state float z[16];
            process {
                float sum = 0.0;
                for i in 0..16 {
                    z[i] = z[i] * 0.5 + in;
                    sum = sum + z[i];
                }
                out = sum;
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP";
    for (const bool fast : { false, true })
    {
        YdspCompileOptions options;
        options.fastMath = fast;
        auto graphOwner = yup::test::patches::compilePatch (source, compiler, options);
        ASSERT_TRUE (graphOwner != nullptr);
        auto& graph = *graphOwner;
        ASSERT_TRUE (graph.prepare (48000.0, 17).wasOk());
        std::vector<float> input (17, 0.125f), output (17);
        const YdspInputBuffer inputs[] { Span<const float> (input) };
        YdspOutputBuffer outputs[] { Span<float> (output) };
        float state = 0.0f;
        for (const int size : { 1, 17, 3, 16 })
        {
            ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, size }));
            for (int i = 0; i < size; ++i)
            {
                state = state * 0.5f + 0.125f;
                EXPECT_NEAR (16.0f * state, output[static_cast<size_t> (i)], 0.00001f);
            }
        }
    }
}

TEST_F (YdspRuntimeOptimizationTests, UnrolledLoopsPreserveCarriedValuesAndArrayStateAcrossBlocks)
{
    const auto source = R"YDSP(
        processor P {
            input stream in; output stream out;
            state float z[8];
            state float carry = 0.0;
            process {
                float sum = 0.0;
                for i in 1..8 {
                    let previous = carry;
                    carry = carry * 0.5 + in;
                    z[i] = z[i] * 0.25 + previous;
                    sum = sum + z[i];
                }
                out = sum + carry;
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP";
    for (const bool fast : { false, true })
    {
        YdspCompileOptions options;
        options.fastMath = fast;
        auto graphOwner = yup::test::patches::compilePatch (source, compiler, options);
        ASSERT_TRUE (graphOwner != nullptr);
        auto& graph = *graphOwner;
        ASSERT_TRUE (graph.prepare (48000.0, 17).wasOk());
        std::vector<float> input (17), output (17);
        float state[8] {};
        float carry = 0.0f;
        const YdspInputBuffer inputs[] { Span<const float> (input) };
        YdspOutputBuffer outputs[] { Span<float> (output) };
        for (const int size : { 1, 17, 3, 16 })
        {
            for (int i = 0; i < size; ++i)
                input[static_cast<size_t> (i)] = (i - 8) * 0.0625f;
            ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, size }));
            for (int i = 0; i < size; ++i)
            {
                float sum = 0.0f;
                for (int j = 1; j < 8; ++j)
                {
                    const float previous = carry;
                    carry = carry * 0.5f + input[static_cast<size_t> (i)];
                    state[j] = state[j] * 0.25f + previous;
                    sum += state[j];
                }
                EXPECT_NEAR (sum + carry, output[static_cast<size_t> (i)], 0.00001f);
            }
        }
    }
}

TEST_F (YdspRuntimeOptimizationTests, RematerializedDryWetAndConstantProductsMatchReference)
{
    const auto source = R"YDSP(
        processor P {
            input stream in; output stream out;
            input parameter float wet = 0.25;
            process {
                let shaped = sin (in);
                out = ((1.0 - wet) * in + wet * shaped) * 0.05 * 2.302585092994046;
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP";
    for (const bool fast : { false, true })
    {
        auto options = strictOptions();
        options.fastMath = fast;
        auto graphOwner = yup::test::patches::compilePatch (source, compiler, options);
        ASSERT_TRUE (graphOwner != nullptr);
        auto& graph = *graphOwner;
        ASSERT_TRUE (graph.prepare (48000.0, 65).wasOk());
        std::vector<float> input (65), output (65);
        for (size_t i = 0; i < input.size(); ++i)
            input[i] = (static_cast<float> (i) - 32.0f) * 0.125f;
        const YdspInputBuffer inputs[] { Span<const float> (input) };
        YdspOutputBuffer outputs[] { Span<float> (output) };
        for (int block = 0; block < 2; ++block)
        {
            ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, 65 }));
            for (size_t i = 0; i < input.size(); ++i)
                EXPECT_NEAR ((0.75f * input[i] + 0.25f * std::sin (input[i])) * 0.05f * 2.302585092994046f,
                             output[i], 0.000001f);
        }
    }
}

TEST_F (YdspRuntimeOptimizationTests, HoistedLocalClampsPreserveOutputAcrossBlocks)
{
    for (const auto* delay : { "-2.0", "3.5", "20.0" })
    {
        const auto source = String (R"YDSP(
            processor P {
                input stream in;
                output stream out;
                input parameter float delay = )YDSP") + delay + R"YDSP(;
                process {
                    float d = delay;
                    if (d > 8.0) d = 8.0;
                    if (d < 1.0) d = 1.0;
                    out = in * (d - float (int32 (d)));
                }
            }
            graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
        )YDSP";
        auto graphOwner = yup::test::patches::compilePatch (source, compiler, strictOptions());
        ASSERT_TRUE (graphOwner != nullptr);
        auto& graph = *graphOwner;
        ASSERT_TRUE (graph.prepare (48000.0, 17).wasOk());
        std::vector<float> input (17, 3.0f), output (17);
        const YdspInputBuffer inputs[] { Span<const float> (input) };
        YdspOutputBuffer outputs[] { Span<float> (output) };
        for (int block = 0; block < 2; ++block)
        {
            ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, 17 }));
            for (const auto sample : output)
                EXPECT_FLOAT_EQ (String (delay) == "3.5" ? 1.5f : 0.0f, sample);
        }
    }
}

TEST_F (YdspRuntimeOptimizationTests, GuardedClampHoistingTracksParameterChangesAcrossBlocks)
{
    const auto source = R"YDSP(
        processor P {
            input stream in; output stream out;
            input parameter float delay = 3.5;
            state float data[2] = { 10.0, 20.0 };
            process {
                float d = delay;
                if (d > 8.0) d = 8.0;
                if (d < 1.0) d = 1.0;
                let whole = int32 (d);
                out = data[int32 (in)] + d - float (whole);
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP";
    for (const bool fastMath : { false, true })
    {
        auto options = strictOptions();
        options.fastMath = fastMath;
        auto graphOwner = yup::test::patches::compilePatch (source, compiler, options);
        ASSERT_TRUE (graphOwner != nullptr);
        auto& graph = *graphOwner;
        ASSERT_TRUE (graph.prepare (48000.0, 4).wasOk());
        const std::array<float, 4> input { -1.0f, 0.0f, 1.0f, 2.0f };
        std::array<float, 4> output {};
        const YdspInputBuffer inputs[] { Span<const float> (input) };
        YdspOutputBuffer outputs[] { Span<float> (output) };
        for (const float delay : { 3.5f, -2.0f, 20.0f, 2.25f })
        {
            graph.setParameter ("p.delay", delay);
            ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, 4 }));
            const float clamped = std::clamp (delay, 1.0f, 8.0f);
            const float fraction = clamped - std::floor (clamped);
            for (size_t i = 0; i < input.size(); ++i)
                EXPECT_FLOAT_EQ ((i == 1 ? 10.0f : i == 2 ? 20.0f : 0.0f) + fraction, output[i]);
        }
    }
}

TEST_F (YdspRuntimeOptimizationTests, ConstantBasePowerMatchesReferenceAcrossGainRange)
{
    for (const auto* base : { "10.0", "0.5" })
    {
        const auto source = String ("processor P { input stream in; output stream out; process { out = pow (")
            + base + ", in); } } graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }";
        for (const bool fastMath : { false, true })
        {
            auto options = strictOptions();
            options.fastMath = fastMath;
            auto graphOwner = yup::test::patches::compilePatch (source, compiler, options);
            ASSERT_TRUE (graphOwner != nullptr);
            auto& graph = *graphOwner;
            std::vector<float> input (97), output (97);
            for (size_t i = 0; i < input.size(); ++i)
                input[i] = -12.0f + static_cast<float> (i) * 0.25f;
            ASSERT_TRUE (graph.prepare (48000.0, static_cast<int> (input.size())).wasOk());
            const YdspInputBuffer inputs[] { Span<const float> (input) };
            YdspOutputBuffer outputs[] { Span<float> (output) };
            ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, static_cast<int> (input.size()) }));
            for (size_t i = 0; i < input.size(); ++i)
            {
                const float expected = std::pow (String (base).getFloatValue(), input[i]);
                EXPECT_NEAR (expected, output[i], std::abs (expected) * 0.00002f) << "exponent " << input[i];
            }
        }
    }
}

TEST_F (YdspRuntimeOptimizationTests, SharedDelayTapsPreserveSamplesAcrossWrapsBlocksAndReset)
{
    const auto source = R"YDSP(
        processor Taps {
            input stream in; output stream a; output stream b; output stream c;
            process { a = in @ 509; b = in @ 1; c = in @ 251; }
        }
        graph G {
            input stream x; output stream a; output stream b; output stream c;
            node p = Taps;
            connection { x -> p.in; p.a -> a; p.b -> b; p.c -> c; }
        }
    )YDSP";

    for (const bool fastMath : { false, true })
    {
        auto options = strictOptions();
        options.fastMath = fastMath;
        auto graphOwner = yup::test::patches::compilePatch (source, compiler, options);
        ASSERT_TRUE (graphOwner != nullptr);
        auto& graph = *graphOwner;
        ASSERT_TRUE (graph.prepare (48000.0, 257).wasOk());

        for (int pass = 0; pass < 2; ++pass)
        {
            graph.reset();
            int position = 0;

            for (const int size : { 1, 17, 257, 3, 251, 257, 257, 17 })
            {
                std::vector<float> input (static_cast<size_t> (size));
                std::vector<float> a (input.size()), b (input.size()), c (input.size());
                for (int i = 0; i < size; ++i)
                    input[static_cast<size_t> (i)] = static_cast<float> (position + i + 1);

                const YdspInputBuffer inputs[] { Span<const float> (input.data(), input.size()) };
                YdspOutputBuffer outputs[] {
                    Span<float> (a.data(), a.size()),
                    Span<float> (b.data(), b.size()),
                    Span<float> (c.data(), c.size())
                };
                ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, size }));

                for (int i = 0; i < size; ++i)
                {
                    const auto expected = [position, i] (int delay)
                    {
                        return position + i < delay ? 0.0f : static_cast<float> (position + i - delay + 1);
                    };
                    EXPECT_FLOAT_EQ (expected (509), a[static_cast<size_t> (i)]);
                    EXPECT_FLOAT_EQ (expected (1), b[static_cast<size_t> (i)]);
                    EXPECT_FLOAT_EQ (expected (251), c[static_cast<size_t> (i)]);
                }
                position += size;
            }
        }
    }
}

TEST_F (YdspRuntimeOptimizationTests, StateCopyChainsPreserveSampleHistoryAcrossBlocks)
{
    const auto source = R"YDSP(
        processor History {
            input stream in; output stream a; output stream b;
            state float x1, x2;
            state int i1, i2;
            process {
                let previous = x2;
                let previousInt = i2;
                x2 = x1;
                x1 = in;
                i2 = i1;
                i1 = int (in);
                a = previous;
                b = float (previousInt);
            }
        }
        graph G {
            input stream x; output stream a; output stream b;
            node p = History;
            connection { x -> p.in; p.a -> a; p.b -> b; }
        }
    )YDSP";

    for (const bool fastMath : { false, true })
    {
        auto options = strictOptions();
        options.fastMath = fastMath;
        auto graphOwner = yup::test::patches::compilePatch (source, compiler, options);
        ASSERT_TRUE (graphOwner != nullptr);
        auto& graph = *graphOwner;
        ASSERT_TRUE (graph.prepare (48000.0, 17).wasOk());
        int position = 0;

        for (const int size : { 1, 1, 17, 3, 9 })
        {
            std::vector<float> input (static_cast<size_t> (size));
            std::vector<float> a (input.size()), b (input.size());
            for (int i = 0; i < size; ++i)
                input[static_cast<size_t> (i)] = static_cast<float> (position + i + 1);

            const YdspInputBuffer inputs[] { Span<const float> (input) };
            YdspOutputBuffer outputs[] { Span<float> (a), Span<float> (b) };
            ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, size }));

            for (int i = 0; i < size; ++i)
            {
                const float expected = position + i < 2 ? 0.0f : static_cast<float> (position + i - 1);
                EXPECT_FLOAT_EQ (expected, a[static_cast<size_t> (i)]);
                EXPECT_FLOAT_EQ (expected, b[static_cast<size_t> (i)]);
            }
            position += size;
        }
    }
}

TEST_F (YdspRuntimeOptimizationTests, LocalInitializersRemainIndependentOfLaterAssignments)
{
    const auto source = R"YDSP(
        processor Copies {
            input stream in; output stream a; output stream b;
            process {
                float original = in;
                let saved = original;
                float copy = original;
                copy = copy + 1.0;
                original = original + 2.0;
                a = saved;
                b = copy + original;
            }
        }
        graph G {
            input stream x; output stream a; output stream b;
            node p = Copies;
            connection { x -> p.in; p.a -> a; p.b -> b; }
        }
    )YDSP";

    for (const bool fastMath : { false, true })
    {
        auto options = strictOptions();
        options.fastMath = fastMath;
        auto graphOwner = yup::test::patches::compilePatch (source, compiler, options);
        ASSERT_TRUE (graphOwner != nullptr);
        auto& graph = *graphOwner;
        ASSERT_TRUE (graph.prepare (48000.0, 4).wasOk());
        const std::vector<float> input { -2.0f, 0.0f, 3.0f, 7.0f };
        std::vector<float> a (input.size()), b (input.size());
        const YdspInputBuffer inputs[] { Span<const float> (input) };
        YdspOutputBuffer outputs[] { Span<float> (a), Span<float> (b) };
        ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, 4 }));

        for (size_t i = 0; i < input.size(); ++i)
        {
            EXPECT_FLOAT_EQ (input[i], a[i]);
            EXPECT_FLOAT_EQ (2.0f * input[i] + 3.0f, b[i]);
        }
    }
}

TEST_F (YdspRuntimeOptimizationTests, ReusesIntermediateBuffersAndSupportsRepeatedPreparation)
{
    auto graphOwner = chain (false);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    EXPECT_EQ (0u, graph.getScratchMemorySizeBytes());

    for (const int size : { 17, 64, 9 })
    {
        ASSERT_TRUE (graph.prepare (48000.0, size).wasOk());

        const auto regionBytes = ydspAlignStateBytes (static_cast<size_t> (size) * sizeof (float));
        EXPECT_EQ (regionBytes, graph.getScratchMemorySizeBytes());
        const auto& costs = graph.getExecutionReport().getPrepared();
        ASSERT_TRUE (costs);
        EXPECT_EQ (static_cast<int64> (regionBytes), costs->streamScratchBytes);
        EXPECT_EQ (static_cast<int64> (regionBytes), costs->isolationBytes);
        EXPECT_EQ (0, costs->feedbackVoiceFrames);

        std::vector<float> input (static_cast<size_t> (size));
        std::vector<float> output (static_cast<size_t> (size));
        const YdspInputBuffer inputs[] { Span<const float> (input) };
        YdspOutputBuffer outputs[] { Span<float> (output) };

        for (int block = 0; block < 3; ++block)
        {
            for (size_t i = 0; i < input.size(); ++i)
                input[i] = static_cast<float> (i) + static_cast<float> (block);

            const auto original = input;
            ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, size }));
            EXPECT_EQ (original, input);

            YdspOutputBuffer shared[] { Span<float> (input) };
            ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, shared, size }));
            EXPECT_EQ (output, input);
            for (size_t i = 0; i < output.size(); ++i)
                EXPECT_FLOAT_EQ (original[i] + 4.0f, output[i]);
        }
    }
}

TEST_F (YdspRuntimeOptimizationTests, ReusesFloat64RegionsAtOddBlockSizes)
{
    auto graphOwner = chain (true);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    ASSERT_TRUE (graph.prepare (48000.0, 17).wasOk());
    EXPECT_EQ (ydspAlignStateBytes (17u * sizeof (double)), graph.getScratchMemorySizeBytes());

    std::array<double, 17> input {}, output {};
    input.fill (0.25);
    const YdspInputBuffer inputs[] { Span<const double> (input) };
    YdspOutputBuffer outputs[] { Span<double> (output) };

    ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, 17 }));

    for (const auto sample : output)
        EXPECT_DOUBLE_EQ (4.25, sample);
}

TEST_F (YdspRuntimeOptimizationTests, PinsOutputStorageWhenKernelsReadItsPreviousContents)
{
    auto graphOwner = chain (false, true);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    ASSERT_TRUE (graph.prepare (48000.0, 16).wasOk());
    EXPECT_EQ (3u * 16u * sizeof (float), graph.getScratchMemorySizeBytes());
}

TEST_F (YdspRuntimeOptimizationTests, KeepsScratchSeparateWhenInputIsReadAfterOutput)
{
    auto graph = yup::test::patches::compilePatch (R"YDSP(
        processor Step {
            input stream in; output stream out; output event ev;
            process { out = in + 1.0; }
        }
        processor Hold {
            input stream in; output stream out; state float held;
            process { out = held; held = in; }
        }
        graph G {
            input stream x; output stream y; output event ev0; output event ev1;
            node a = Step; node b = Hold; node c = Step;
            connection {
                x -> a.in; a.out -> b.in; b.out -> c.in; c.out -> y;
                a.ev -> ev0; c.ev -> ev1;
            }
        }
    )YDSP", compiler, strictOptions());

    ASSERT_TRUE (graph != nullptr);
    ASSERT_TRUE (graph->prepare (48000.0, 17).wasOk());
    EXPECT_EQ (2u * ydspAlignStateBytes (17u * sizeof (float)), graph->getScratchMemorySizeBytes());

    std::array<float, 17> input {}, output {};
    const YdspInputBuffer inputs[] { Span<const float> (input) };
    YdspOutputBuffer outputs[] { Span<float> (output) };
    float held = 0.0f;
    for (const int frames : { 17, 1, 9 })
    {
        for (size_t i = 0; i < input.size(); ++i)
            input[i] = static_cast<float> (i) + static_cast<float> (frames);

        ASSERT_EQ (YdspProcessResult::ok, graph->process ({ inputs, outputs, frames }));
        for (size_t i = 0; i < static_cast<size_t> (frames); ++i)
        {
            EXPECT_FLOAT_EQ (held + 1.0f, output[i]);
            held = input[i] + 1.0f;
        }
    }
}

TEST_F (YdspRuntimeOptimizationTests, FanOutKeepsSourcesAliveUntilTheirFinalConsumer)
{
    auto graphOwner = yup::test::patches::compilePatch (R"YDSP(
        processor Step {
            input stream in; output stream out; output event ev;
            process { out = in + 1.0; }
        }
        processor Sum {
            input stream l; input stream r; output stream out;
            process { out = l + r + 1.0; }
        }
        graph G {
            input stream x; output stream y;
            output event ev0; output event ev1; output event ev2;
            node a = Step; node b = Step; node c = Step; node d = Sum;
            connection {
                x -> a.in; a.out -> b.in; a.out -> c.in;
                b.out -> d.l; c.out -> d.r; d.out -> y;
                a.ev -> ev0; b.ev -> ev1; c.ev -> ev2;
            }
        }
    )YDSP", compiler, strictOptions());

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    ASSERT_TRUE (graph.prepare (48000.0, 17).wasOk());
    EXPECT_EQ (3u * ydspAlignStateBytes (17u * sizeof (float)), graph.getScratchMemorySizeBytes());

    std::array<float, 17> input {}, output {};
    input.fill (2.0f);
    const YdspInputBuffer inputs[] { Span<const float> (input) };
    YdspOutputBuffer outputs[] { Span<float> (output) };

    ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, 17 }));

    for (const auto sample : output)
        EXPECT_FLOAT_EQ (9.0f, sample);
}

TEST_F (YdspRuntimeOptimizationTests, DelayWrappingMatchesTheGlobalTimelineAcrossVariableBlocks)
{
    auto graphOwner = yup::test::patches::compilePatch (R"YDSP(
        processor Pass { input stream in; output stream out; process { out = in; } }
        graph G {
            input stream x; output stream y; node p = Pass;
            connection { x -> [5] -> p.in; p.out -> y; }
        }
    )YDSP", compiler, strictOptions());

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    ASSERT_TRUE (graph.prepare (48000.0, 17).wasOk());

    int position = 0;

    for (const int size : { 1, 17, 3, 9, 17, 2, 17 })
    {
        std::vector<float> input (static_cast<size_t> (size)), output (static_cast<size_t> (size));
        for (int i = 0; i < size; ++i)
            input[static_cast<size_t> (i)] = static_cast<float> (position + i + 1);

        const YdspInputBuffer inputs[] { Span<const float> (input) };
        YdspOutputBuffer outputs[] { Span<float> (output) };

        ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, size }));

        for (int i = 0; i < size; ++i)
            EXPECT_FLOAT_EQ (position + i < 5 ? 0.0f : static_cast<float> (position + i - 4), output[static_cast<size_t> (i)]);

        position += size;
    }
}

TEST_F (YdspRuntimeOptimizationTests, StrictSubtractionPreservesSignedZeroAndSpecialValues)
{
    for (const bool useDouble : { false, true })
    {
        const String type = useDouble ? "float64" : "float";
        const auto source = String ("processor Sub { input stream ") + type + " in; output stream " + type
            + " out; process { out = in - (-0.0); } } graph G { input stream " + type
            + " x; output stream " + type + " y; node p = Sub; connection { x -> p.in; p.out -> y; } }";
        auto graphOwner = yup::test::patches::compilePatch (source, compiler, strictOptions());

        ASSERT_TRUE (graphOwner != nullptr);
        auto& graph = *graphOwner;
        ASSERT_TRUE (graph.prepare (48000.0, 6).wasOk());

        const auto verify = [&]<typename Float>()
        {
            const std::array<Float, 6> input { Float (-0.0), Float (0.0),
                std::numeric_limits<Float>::infinity(), -std::numeric_limits<Float>::infinity(),
                std::numeric_limits<Float>::quiet_NaN(), std::numeric_limits<Float>::denorm_min() };
            std::array<Float, 6> output {};
            const YdspInputBuffer inputs[] { Span<const Float> (input) };
            YdspOutputBuffer outputs[] { Span<Float> (output) };

            ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, 6 }));

            EXPECT_FALSE (std::signbit (output[0]));
            EXPECT_FALSE (std::signbit (output[1]));
            EXPECT_EQ (input[2], output[2]);
            EXPECT_EQ (input[3], output[3]);
            EXPECT_TRUE (std::isnan (output[4]));

            // Match the calling thread's current flush-to-zero policy.
            volatile Float tiny = input[5];
            EXPECT_EQ (tiny - Float (-0.0), output[5]);
        };

        if (useDouble)
            verify.template operator()<double>();
        else
            verify.template operator()<float>();
    }
}

TEST_F (YdspRuntimeOptimizationTests, AllocationInstrumentationDetectsCppAndHeapBlockGrowth)
{
#if ! YUP_ENABLE_ALLOCATION_HOOKS
    GTEST_SKIP() << "Enable YUP_TEST_ALLOCATION_HOOKS to measure allocations";
#else
    yup::test::YdspAllocationCounter allocations;
    std::vector<int> values;
    // An opaque call keeps Release builds from eliding allocation or its hook side effects.
    void (*volatile grow) (std::vector<int>&) = [] (std::vector<int>& v) { v.resize (256); };

    allocations.start();
    grow (values);
    const auto cppCount = allocations.stop();

    EXPECT_GT (cppCount, 0u);

    HeapBlock<int> memory;

    allocations.start();
    memory.malloc (256);
    const auto heapCount = allocations.stop();

    EXPECT_GT (heapCount, 0u);
#endif
}

TEST_F (YdspRuntimeOptimizationTests, TraceCapturesScalarsInOrderAndCanBeDisabled)
{
    const auto source = R"YDSP(
        processor P {
            output stream out;
            state int count;
            init { trace("ready {{noise}}"); }
            process {
                int x = count;
                int64 exact = 9007199254740993;
                float value = 0.5;
                float64 precise = 0.25;
                bool odd = (x & 1) == 1;
                trace("x={x}, exact={exact}, value={value}, precise={precise}, odd={odd}, again={x}");
                count = count + 1;
                if (odd) { trace("odd {x}"); }
                out = float (count);
            }
        }
        graph G { output stream y; node p = P; connection { p.out -> y; } }
    )YDSP";
    for (const auto tier : { YdspOptimizationTier::baseline, YdspOptimizationTier::automatic, YdspOptimizationTier::aggressive })
        for (const bool enabled : { false, true })
        {
            SCOPED_TRACE (::testing::Message() << "tier=" << static_cast<int> (tier) << ", enabled=" << enabled);
            YdspCompileOptions options;
            options.optimizationTier = tier;
            options.enableTracing = enabled;
            auto graphOwner = yup::test::patches::compilePatch (source, compiler, options);
            ASSERT_TRUE (graphOwner != nullptr);
            auto& graph = *graphOwner;
            ASSERT_TRUE (graph.prepare (48000.0, 2).wasOk());
            auto messages = graph.drainTraceMessages();
            ASSERT_EQ (enabled ? 1 : 0, messages.size());
            if (enabled)
                EXPECT_EQ (String ("ready {noise}"), messages[0]);
            float samples[2] {};
            YdspOutputBuffer outputs[] { Span<float> (samples, 2) };
            ASSERT_EQ (YdspProcessResult::ok, graph.process ({ {}, outputs, 2 }));
            EXPECT_EQ (1.0f, samples[0]);
            EXPECT_EQ (2.0f, samples[1]);
            messages = graph.drainTraceMessages();
            ASSERT_EQ (enabled ? 3 : 0, messages.size());
            if (enabled)
            {
                EXPECT_EQ (String ("x=0, exact=9007199254740993, value=") + String (0.5) + ", precise=" + String (0.25) + ", odd=0, again=0", messages[0]);
                EXPECT_EQ (String ("x=1, exact=9007199254740993, value=") + String (0.5) + ", precise=" + String (0.25) + ", odd=1, again=1", messages[1]);
                EXPECT_EQ (String ("odd 1"), messages[2]);
            }
            EXPECT_TRUE (graph.drainTraceMessages().isEmpty());
            graph.setTracingEnabled (false);
            ASSERT_EQ (YdspProcessResult::ok, graph.process ({ {}, outputs, 2 }));
            EXPECT_TRUE (graph.drainTraceMessages().isEmpty());
            graph.setTracingEnabled (true);
            ASSERT_EQ (YdspProcessResult::ok, graph.process ({ {}, outputs, 2 }));
            EXPECT_EQ (enabled ? 3 : 0, graph.drainTraceMessages().size());
        }
}

TEST_F (YdspRuntimeOptimizationTests, VoiceAutomationKeepsPerVoiceTraceOrder)
{
    YdspCompileOptions options;
    options.enableTracing = true;
    auto graph = yup::test::patches::compilePatch (R"YDSP(
        processor Voice {
            input event notes;
            input parameter float gain = 1.0;
            output stream out;
            state int key;
            event notes (e: noteOn) { key = int (e.pitch); }
            process { trace("{key}"); out = gain * float (key); }
        }
        graph G {
            node v = Voice[4];
            input event notes;
            output stream y;
            connection { notes -> v.notes; v.out -> y; }
        }
    )YDSP", compiler, options);
    ASSERT_NE (graph, nullptr);
    ASSERT_TRUE (graph->prepare (48000.0, 2).wasOk());
    MidiBuffer notes;
    for (int i = 0; i < 4; ++i)
        notes.addEvent (MidiMessage::noteOn (1, 60 + i, 1.0f), 0);
    const MidiBuffer* ports[] { &notes };
    float samples[2] {};
    YdspOutputBuffer outputs[] { Span<float> (samples) };
    ASSERT_EQ (YdspProcessResult::ok, graph->process ({ {}, outputs, 1, ports }));
    ASSERT_EQ (4, graph->drainTraceMessages().size());
    const YdspAutomationEvent steps[] { { graph->getParameterSlot ("v.gain"), 1, 2.0f } };
    ASSERT_EQ (YdspProcessResult::ok, graph->process ({ {}, outputs, 2, {}, steps }));
    const auto records = graph->drainTraceMessages();
    ASSERT_EQ (8, records.size());
    for (int i = 0; i < 8; ++i)
        EXPECT_EQ (String (60 + i / 2), records[i]);
}

TEST_F (YdspRuntimeOptimizationTests, TraceQueueDropsWholeMessagesAndReusesDrainedSlots)
{
    YdspCompileOptions options;
    options.enableTracing = true;
    auto graphOwner = yup::test::patches::compilePatch (R"YDSP(
        processor P {
            output stream out; state int count;
            process { trace("{count}"); count = count + 1; out = 0.0; }
        }
        graph G { output stream y; node p = P; connection { p.out -> y; } }
    )YDSP", compiler, options);
    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    ASSERT_TRUE (graph.prepare (48000.0, 300).wasOk());
    float samples[300] {};
    YdspOutputBuffer outputs[] { Span<float> (samples, 300) };
#if YUP_ENABLE_ALLOCATION_HOOKS
    yup::test::YdspAllocationCounter allocations;
    allocations.start();
#endif
    const auto result = graph.process ({ {}, outputs, 300 });
#if YUP_ENABLE_ALLOCATION_HOOKS
    const auto count = allocations.stop();
    EXPECT_EQ (0u, count);
#endif
    ASSERT_EQ (YdspProcessResult::ok, result);
    EXPECT_EQ (44u, graph.getDroppedTraceCount());
    auto messages = graph.drainTraceMessages();
    ASSERT_EQ (256, messages.size());
    for (int i = 0; i < messages.size(); ++i)
        EXPECT_EQ (String (i), messages[i]);
    ASSERT_EQ (YdspProcessResult::ok, graph.process ({ {}, outputs, 2 }));
    messages = graph.drainTraceMessages();
    ASSERT_EQ (2, messages.size());
    EXPECT_EQ (String ("300"), messages[0]);
    EXPECT_EQ (String ("301"), messages[1]);
}

TEST_F (YdspRuntimeOptimizationTests, TraceRejectsMalformedAndOutOfScopePlaceholdersEvenWhenDisabled)
{
    struct Case { const char* statement; const char* diagnostic; };
    const Case cases[] {
        { "trace(1);", "string literal" },
        { "trace(\"{x\");", "Invalid trace placeholder" },
        { "trace(\"}\");", "Unmatched '}'" },
        { "trace(\"{}\");", "Invalid trace placeholder" },
        { "trace(\"{x + 1}\");", "Invalid trace placeholder" },
        { "trace(\"{missing}\");", "Unknown symbol 'missing'" },
        { "trace(\"{x}{x}{x}{x}{x}{x}{x}{x}{x}\");", "at most 8" },
        { "{ int hidden = 1; } trace(\"{hidden}\");", "Unknown symbol 'hidden'" },
        { "trace(\"text\", x);", "')' after the trace string" },
    };
    for (const auto& item : cases)
        for (const bool enabled : { false, true })
        {
            SCOPED_TRACE (item.statement);
            YdspCompileOptions options;
            options.enableTracing = enabled;
            const auto source = String ("processor P { output stream out; process { int x = 1; ") + item.statement
                              + " out = 0.0; } } graph G { output stream y; node p = P; connection { p.out -> y; } }";
            const auto result = compiler.compile (source, options);
            EXPECT_FALSE (result.wasOk());
            EXPECT_TRUE (compiler.getDiagnostics().toString().contains (item.diagnostic)) << compiler.getDiagnostics().toString();
        }
}

TEST_F (YdspRuntimeOptimizationTests, TraceCapturesEventAndFunctionLocals)
{
    YdspCompileOptions options;
    options.enableTracing = true;
    auto graphOwner = yup::test::patches::compilePatch (R"YDSP(
        processor P {
            input event midi; output stream out;
            func twice (x: float) : float { trace("function {x}"); return x * 2.0; }
            event midi (e: noteOn) { int note = int (e.pitch); trace("note {note}"); }
            process { out = twice (0.5); }
        }
        graph G { input event midi; output stream y; node p = P;
            connection { midi -> p.midi; p.out -> y; } }
    )YDSP", compiler, options);
    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    ASSERT_TRUE (graph.prepare (48000.0, 1).wasOk());
    float sample = 0.0f;
    YdspOutputBuffer outputs[] { Span<float> (&sample, 1) };
    MidiBuffer midi;
    midi.addEvent (MidiMessage::noteOn (1, 60, 1.0f), 0);
    const MidiBuffer* events[] { &midi };
    ASSERT_EQ (YdspProcessResult::ok, graph.process ({ {}, outputs, 1, Span<const MidiBuffer*> (events, 1), {} }));
    const auto messages = graph.drainTraceMessages();
    ASSERT_EQ (2, messages.size());
    EXPECT_EQ (String ("note 60"), messages[0]);
    EXPECT_EQ (String ("function ") + String (0.5), messages[1]);
    EXPECT_EQ (1.0f, sample);
}

TEST_F (YdspRuntimeOptimizationTests, TraceOnlyCapturesTakenFunctionReturnBranches)
{
    YdspCompileOptions options;
    options.enableTracing = true;
    auto graphOwner = yup::test::patches::compilePatch (R"YDSP(
        processor P {
            output stream out;
            func record (x: int) : int { trace("chosen {x}"); return x; }
            func choose (x: int) : int {
                if (x > 0) { return record (1); }
                return record (2);
            }
            func fallback (x: int) : int {
                if (x > 0) { return record (3); }
                trace("fallback");
                return record (4);
            }
            process { out = float (choose (1) + choose (0) + fallback (0)); }
        }
        graph G { output stream y; node p = P; connection { p.out -> y; } }
    )YDSP", compiler, options);
    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    ASSERT_TRUE (graph.prepare (48000.0, 1).wasOk());
    float sample = 0.0f;
    YdspOutputBuffer outputs[] { Span<float> (&sample, 1) };
    ASSERT_EQ (YdspProcessResult::ok, graph.process ({ {}, outputs, 1 }));
    const auto messages = graph.drainTraceMessages();
    ASSERT_EQ (4, messages.size());
    EXPECT_EQ (String ("chosen 1"), messages[0]);
    EXPECT_EQ (String ("chosen 2"), messages[1]);
    EXPECT_EQ (String ("fallback"), messages[2]);
    EXPECT_EQ (String ("chosen 4"), messages[3]);
    EXPECT_EQ (7.0f, sample);
}

TEST_F (YdspRuntimeOptimizationTests, TraceFormatsBooleansAndIntegerCastsAsIntegers)
{
    YdspCompileOptions options;
    options.enableTracing = true;
    auto graphOwner = yup::test::patches::compilePatch (R"YDSP(
        processor P {
            output stream out; state bool flag;
            process {
                let alias = flag;
                int numeric = int (flag);
                bool local = true;
                trace("{flag} {alias} {numeric} {local}");
                int narrow = int (true);
                int64 wide = int64 (true);
                float single = float (true);
                float64 precise = float64 (true);
                trace("{narrow} {wide} {single} {precise}");
                out = 0.0;
            }
        }
        graph G { output stream y; node p = P; connection { p.out -> y; } }
    )YDSP", compiler, options);
    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    ASSERT_TRUE (graph.prepare (48000.0, 1).wasOk());
    float sample = 0.0f;
    YdspOutputBuffer outputs[] { Span<float> (&sample, 1) };
    ASSERT_EQ (YdspProcessResult::ok, graph.process ({ {}, outputs, 1 }));
    const auto messages = graph.drainTraceMessages();
    ASSERT_EQ (2, messages.size());
    EXPECT_EQ (String ("0 0 0 1"), messages[0]);
    EXPECT_EQ (String ("1 1 ") + String (1.0) + " " + String (1.0), messages[1]);
}

#if ! YUP_WASM
TEST_F (YdspRuntimeOptimizationTests, TraceCanBeDrainedConcurrentlyWithProcessing)
{
    YdspCompileOptions options;
    options.enableTracing = true;
    auto graphOwner = yup::test::patches::compilePatch (R"YDSP(
        processor P {
            output stream out; state int count;
            process { trace("{count}"); count = count + 1; out = 0.0; }
        }
        graph G { output stream y; node p = P; connection { p.out -> y; } }
    )YDSP", compiler, options);
    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    ASSERT_TRUE (graph.prepare (48000.0, 64).wasOk());
    std::atomic<bool> done { false };
    bool success = true;
    std::thread producer ([&]
    {
        float samples[64] {};
        YdspOutputBuffer outputs[] { Span<float> (samples, 64) };
        for (int block = 0; block < 64; ++block)
            if (graph.process ({ {}, outputs, 64 }) != YdspProcessResult::ok)
                success = false;
        done.store (true, std::memory_order_release);
    });
    StringArray captured;
    while (! done.load (std::memory_order_acquire))
    {
        captured.addArray (graph.drainTraceMessages());
        std::this_thread::yield();
    }
    producer.join();
    captured.addArray (graph.drainTraceMessages());
    EXPECT_TRUE (success);
    EXPECT_EQ (4096u, static_cast<uint64_t> (captured.size()) + graph.getDroppedTraceCount());
    int previous = -1;
    for (const auto& message : captured)
    {
        const int current = message.getIntValue();
        EXPECT_GT (current, previous);
        EXPECT_LT (current, 4096);
        EXPECT_EQ (String (current), message);
        previous = current;
    }
}
#endif

TEST_F (YdspRuntimeOptimizationTests, MatchEvaluatesSelectorOnceAndScopesSelectedArms)
{
    const auto source = R"YDSP(
        processor P {
            output stream out;
            state int count = -1;
            func next () : int { int previous = count; count = count + 1; return previous; }
            process {
                int result = 7;
                int outer = 5;
                match (next()) {
                    -1 => { int local = 10; result = local; },
                    0 => { int local = 20; result = local; },
                    1 => {
                        match (true) { false => { result = 99; }, true => { result = 30; } }
                    },
                    _ => { result = 40; },
                }
                match (count) { -100 => { result = 99; } }
                out = float (result * 10 + count + outer);
            }
        }
        graph G { output stream y; node p = P; connection { p.out -> y; } }
    )YDSP";
    for (const auto tier : { YdspOptimizationTier::baseline, YdspOptimizationTier::automatic, YdspOptimizationTier::aggressive })
        for (const bool fastMath : { false, true })
        {
            SCOPED_TRACE (::testing::Message() << "tier=" << static_cast<int> (tier) << ", fastMath=" << fastMath);
            YdspCompileOptions options;
            options.optimizationTier = tier;
            options.fastMath = fastMath;
            auto graphOwner = yup::test::patches::compilePatch (source, compiler, options);
            ASSERT_TRUE (graphOwner != nullptr) << compiler.getDiagnostics().toString();
            auto& graph = *graphOwner;
            ASSERT_TRUE (graph.prepare (48000.0, 5).wasOk());
            float samples[5] {};
            YdspOutputBuffer outputs[] { Span<float> (samples, 5) };
            ASSERT_EQ (YdspProcessResult::ok, graph.process ({ {}, outputs, 5 }));
            const float expected[] { 105.0f, 206.0f, 307.0f, 408.0f, 409.0f };
            for (int i = 0; i < 5; ++i)
                EXPECT_EQ (expected[i], samples[i]);
        }
}

TEST_F (YdspRuntimeOptimizationTests, MatchPreservesWidePatternsAndFunctionReturns)
{
    auto graphOwner = yup::test::patches::compilePatch (R"YDSP(
        processor P {
            output stream out; state int64 value = 9007199254740992;
            func classify (x: int64) : float {
                match (x) {
                    -9223372036854775808 => { return -1.0; },
                    9007199254740992 => { return 1.0; },
                    9007199254740993 => { return 2.0; },
                    _ => { return 3.0; }
                }
            }
            process { out = classify (value); value = value + 1; }
        }
        graph G { output stream y; node p = P; connection { p.out -> y; } }
    )YDSP", compiler);
    ASSERT_TRUE (graphOwner != nullptr) << compiler.getDiagnostics().toString();
    auto& graph = *graphOwner;
    ASSERT_TRUE (graph.prepare (48000.0, 3).wasOk());
    float samples[3] {};
    YdspOutputBuffer outputs[] { Span<float> (samples, 3) };
    ASSERT_EQ (YdspProcessResult::ok, graph.process ({ {}, outputs, 3 }));
    EXPECT_EQ (1.0f, samples[0]);
    EXPECT_EQ (2.0f, samples[1]);
    EXPECT_EQ (3.0f, samples[2]);
}

TEST_F (YdspRuntimeOptimizationTests, ScopedEnumValuesDriveDefaultsComparisonsAndMatchArms)
{
    auto graph = yup::test::patches::compilePatch (R"YDSP(
        enum Mode { mute, invert = -2, bypass, boost = 7 }
        enum Other { bypass }
        let start = Mode.invert;
        processor P {
            output stream out;
            state int mode = start;
            process {
                match (mode) {
                    Mode.invert => { out = -1.0; },
                    Mode.bypass => { out = 1.0; },
                    Mode.mute => { out = float (Other.bypass); },
                    _ => { out = float (Mode.boost); }
                }
                mode = mode + 1;
            }
        }
        graph G { node p = P; output p.out; }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph) << compiler.getDiagnostics().toString();
    ASSERT_TRUE (graph->prepare (48000.0, 4).wasOk());
    float samples[4] {};
    YdspOutputBuffer outputs[] { Span<float> (samples, 4) };
    ASSERT_EQ (YdspProcessResult::ok, graph->process ({ {}, outputs, 4 }));
    EXPECT_EQ (-1.0f, samples[0]);
    EXPECT_EQ (1.0f, samples[1]);
    EXPECT_EQ (0.0f, samples[2]);
    EXPECT_EQ (7.0f, samples[3]);
}

TEST_F (YdspRuntimeOptimizationTests, RejectsInvalidEnumsAndDuplicateResolvedPatterns)
{
    for (const auto* declaration : { "enum Mode {}", "enum Mode { a, a }", "enum Mode { a, b = 0 }",
                                     "enum Mode { a } enum Mode { b }", "enum Mode { a = 2147483647, b }",
                                     "enum Mode { a = -2147483649 }", "enum Mode { a } let Mode = 1;" })
    {
        SCOPED_TRACE (declaration);
        EXPECT_FALSE (compiler.compile (String (declaration) + " graph G { input stream x; output stream y; process = x : y; }").wasOk());
    }
    const auto result = compiler.compile (R"YDSP(
        enum Mode { a, b }
        processor P {
            output stream out;
            process { out = 0.0; match (1) { Mode.b => {}, 1 => {} } }
        }
        graph G { node p = P; output p.out; }
    )YDSP");
    EXPECT_FALSE (result.wasOk());
    EXPECT_TRUE (compiler.getDiagnostics().toString().contains ("Duplicate match pattern"));
}

TEST_F (YdspRuntimeOptimizationTests, MatchRejectsInvalidPatternsSelectorsAndArmSyntax)
{
    const struct { const char* statement; const char* diagnostic; } cases[] {
        { "match (1) {}", "at least one arm" },
        { "match (1) { 1 => {}, 1 => {} }", "Duplicate match pattern" },
        { "match (1) { 0 => {}, -0 => {} }", "Duplicate match pattern" },
        { "match (1) { _ => {}, 1 => {} }", "must be last" },
        { "match (1) { _ => {}, _ => {} }", "must be last" },
        { "match (1) { 1.0 => {} }", "integer or boolean literal" },
        { "match (1) { x => {} }", "integer or boolean literal" },
        { "match (1) { -x => {} }", "integer literal after '-'" },
        { "match (1) { --9223372036854775808 => {} }", "integer literal after '-'" },
        { "match (true) { false => {}, false => {} }", "Duplicate match pattern" },
        { "match (1) { 1 -> {} }", "'=>'" },
        { "match (1) { 1 => out = 1.0; }", "match arm body" },
        { "match (1) { 1 => {} 2 => {} }", "separate arms" },
        { "match (0.5) { _ => {} }", "selector must be an integer or bool" },
        { "match (1) { 1 => { int hidden = 2; } } out = float (hidden);", "hidden" },
    };
    for (const auto& item : cases)
    {
        SCOPED_TRACE (item.statement);
        const auto source = String ("processor P { output stream out; process { out = 0.0; ")
                          + item.statement + " } } graph G { output stream y; node p = P; connection { p.out -> y; } }";
        const auto result = compiler.compile (source);
        EXPECT_FALSE (result.wasOk());
        EXPECT_TRUE (compiler.getDiagnostics().toString().contains (item.diagnostic)) << compiler.getDiagnostics().toString();
    }
}

TEST_F (YdspRuntimeOptimizationTests, MatchWorksInInitAndEventsAndWithDynamicBooleans)
{
    auto graphOwner = yup::test::patches::compilePatch (R"YDSP(
        processor P {
            input event midi; output stream out; state int note; state int count;
            init { match (1) { _ => { note = 5; } } }
            event midi (e: noteOn) {
                match (int (e.pitch)) { 60 => { note = 60; }, _ => { note = 1; } }
            }
            process {
                match ((count & 1) == 0) {
                    true => { out = float (note); }, false => { out = -float (note); }
                }
                count = count + 1;
            }
        }
        graph G { input event midi; output stream y; node p = P;
            connection { midi -> p.midi; p.out -> y; } }
    )YDSP", compiler);
    ASSERT_TRUE (graphOwner != nullptr) << compiler.getDiagnostics().toString();
    auto& graph = *graphOwner;
    ASSERT_TRUE (graph.prepare (48000.0, 2).wasOk());
    float samples[2] {};
    YdspOutputBuffer outputs[] { Span<float> (samples, 2) };
    ASSERT_EQ (YdspProcessResult::ok, graph.process ({ {}, outputs, 2 }));
    EXPECT_EQ (5.0f, samples[0]);
    EXPECT_EQ (-5.0f, samples[1]);
    MidiBuffer midi;
    midi.addEvent (MidiMessage::noteOn (1, 60, 1.0f), 0);
    const MidiBuffer* events[] { &midi };
    ASSERT_EQ (YdspProcessResult::ok, graph.process ({ {}, outputs, 2, Span<const MidiBuffer*> (events, 1), {} }));
    EXPECT_EQ (60.0f, samples[0]);
    EXPECT_EQ (-60.0f, samples[1]);
}

TEST_F (YdspRuntimeOptimizationTests, ConstantMatchRemovesUnselectedArmsAndTheirLoops)
{
    for (const auto* selector : { "2", "1 + 1", "9" })
    {
        SCOPED_TRACE (selector);
        const auto source = String (R"YDSP(
            processor P {
                output stream out; state float result;
                init {
                    match ()YDSP") + selector + R"YDSP() {
                        1 => { for i in 0..4 { result = float (i); trace("discarded {i}"); } },
                        2 => { result = 0.5; },
                        _ => { result = 0.75; }
                    }
                }
                process { out = result; }
            }
            graph G { output stream y; node p = P; connection { p.out -> y; } }
        )YDSP";
        YdspDiagnostics diagnostics;
        YdspLexer lexer (source, diagnostics);
        YdspParser parser (lexer.tokenize(), diagnostics);
        auto program = parser.parseProgram();
        ASSERT_NE (nullptr, program);
        YdspSemanticAnalyzer analyzer (diagnostics);
        auto analyzed = analyzer.analyze (std::move (program));
        ASSERT_NE (nullptr, analyzed);
        YdspOptimizer optimizer (diagnostics);
        optimizer.setTracingEnabled (true);
        auto ir = optimizer.build (*analyzed);
        ASSERT_NE (nullptr, ir);
        ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
        bool foundInit = false;
        for (const auto& kernel : ir->kernels)
        {
            if (! kernel->isInit)
                continue;
            foundInit = true;
            EXPECT_TRUE (kernel->loops.empty());
            int stores = 0;
            for (size_t index = 0; index < kernel->blocks.size(); ++index)
            {
                const auto& block = kernel->blocks[index];
                EXPECT_NE (YdspIrTerm::branchIf, block.term);
                if (block.term == YdspIrTerm::branch)
                    EXPECT_EQ (static_cast<int> (index + 1), block.termTarget);
                for (const auto& inst : block.insts)
                {
                    EXPECT_NE (YdspIrOp::traceCommit, inst.op);
                    if (inst.op == YdspIrOp::storeStateF)
                        ++stores;
                }
            }
            EXPECT_EQ (1, stores);
        }
        EXPECT_TRUE (foundInit);
    }
}

TEST_F (YdspRuntimeOptimizationTests, StateArrayPromotionScalesWithTargetRegisterBudgetsAndScalarPressure)
{
    const auto compileIr = [] (StringRef source, bool hasFma, int width, bool unroll = false)
    {
        YdspDiagnostics diagnostics;
        YdspLexer lexer (source, diagnostics);
        YdspParser parser (lexer.tokenize(), diagnostics);
        auto program = parser.parseProgram();
        EXPECT_NE (nullptr, program) << diagnostics.toString();

        YdspSemanticAnalyzer analyzer (diagnostics);
        auto analyzed = analyzer.analyze (std::move (program));
        EXPECT_NE (nullptr, analyzed) << diagnostics.toString();

        YdspOptimizer optimizer (diagnostics);
        optimizer.setTargetHasFusedMultiplyAdd (hasFma);
        optimizer.setVectorWidth (width);
        optimizer.setUnrollingEnabled (unroll);

        auto ir = optimizer.build (*analyzed);
        EXPECT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
        EXPECT_NE (nullptr, ir);
        return ir;
    };

    const auto countArrayOps = [] (const YdspIrFunction& fn, size_t firstBlock, size_t lastBlock, int base, bool stores)
    {
        int count = 0;

        for (size_t b = firstBlock; b < lastBlock; ++b)
            for (const auto& inst : fn.blocks[b].insts)
                if (inst.memIndex == base && inst.op == (stores ? YdspIrOp::storeStateArrayF : YdspIrOp::loadStateArrayF))
                    ++count;

        return count;
    };

    // 12-stage phaser / filter bank promotes on both AArch64 and x86-64.
    const auto phaser12 = R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[12];
            process {
                float x = in;
                z[0] = z[0] * 0.5 + x;   z[1] = z[1] * 0.5 + z[0];
                z[2] = z[2] * 0.5 + z[1]; z[3] = z[3] * 0.5 + z[2];
                z[4] = z[4] * 0.5 + z[3]; z[5] = z[5] * 0.5 + z[4];
                z[6] = z[6] * 0.5 + z[5]; z[7] = z[7] * 0.5 + z[6];
                z[8] = z[8] * 0.5 + z[7]; z[9] = z[9] * 0.5 + z[8];
                z[10] = z[10] * 0.5 + z[9]; z[11] = z[11] * 0.5 + z[10];
                out = z[11];
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP";

    for (const auto& cfg : std::vector<std::pair<bool, int>> { { true, 4 }, { false, 4 }, { true, 8 } })
    {
        SCOPED_TRACE (::testing::Message() << "fma=" << cfg.first << ", width=" << cfg.second);
        auto ir = compileIr (phaser12, cfg.first, cfg.second);
        ASSERT_NE (nullptr, ir);
        const auto& fn = *ir->kernels[0];
        ASSERT_EQ (1u, fn.stateArrays.size());
        const auto base = fn.stateArrays[0].base;
        const auto header = static_cast<size_t> (fn.loops[0].headerBlock);
        const auto exitBlock = static_cast<size_t> (fn.loops[0].exitBlock);

        EXPECT_EQ (12, countArrayOps (fn, 0, header, base, false));
        EXPECT_EQ (0, countArrayOps (fn, header, exitBlock, base, false) + countArrayOps (fn, header, exitBlock, base, true));
        EXPECT_EQ (12, countArrayOps (fn, exitBlock, exitBlock + 1, base, true));
    }

    // 16-element bank promotes on AArch64 (32 FP regs) but stays in memory on x86-64 (16 XMM regs).
    const auto bank16 = R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[16];
            process {
                float x = in;
                z[0] = z[0] * 0.5 + x;    z[1] = z[1] * 0.5 + z[0];
                z[2] = z[2] * 0.5 + z[1]; z[3] = z[3] * 0.5 + z[2];
                z[4] = z[4] * 0.5 + z[3]; z[5] = z[5] * 0.5 + z[4];
                z[6] = z[6] * 0.5 + z[5]; z[7] = z[7] * 0.5 + z[6];
                z[8] = z[8] * 0.5 + z[7]; z[9] = z[9] * 0.5 + z[8];
                z[10] = z[10] * 0.5 + z[9]; z[11] = z[11] * 0.5 + z[10];
                z[12] = z[12] * 0.5 + z[11]; z[13] = z[13] * 0.5 + z[12];
                z[14] = z[14] * 0.5 + z[13]; z[15] = z[15] * 0.5 + z[14];
                out = z[15];
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP";

    {
        auto armIr = compileIr (bank16, true, 4);
        ASSERT_NE (nullptr, armIr);
        const auto& fn = *armIr->kernels[0];
        const auto base = fn.stateArrays[0].base;
        const auto header = static_cast<size_t> (fn.loops[0].headerBlock);
        const auto exitBlock = static_cast<size_t> (fn.loops[0].exitBlock);
        EXPECT_EQ (16, countArrayOps (fn, 0, header, base, false));
        EXPECT_EQ (0, countArrayOps (fn, header, exitBlock, base, false) + countArrayOps (fn, header, exitBlock, base, true));
        EXPECT_EQ (16, countArrayOps (fn, exitBlock, exitBlock + 1, base, true));
    }

    for (const auto& cfg : std::vector<std::pair<bool, int>> { { false, 4 }, { true, 8 } })
    {
        SCOPED_TRACE (::testing::Message() << "fma=" << cfg.first << ", width=" << cfg.second);
        auto x64Ir = compileIr (bank16, cfg.first, cfg.second);
        ASSERT_NE (nullptr, x64Ir);
        const auto& fn = *x64Ir->kernels[0];
        const auto base = fn.stateArrays[0].base;
        const auto header = static_cast<size_t> (fn.loops[0].headerBlock);
        const auto exitBlock = static_cast<size_t> (fn.loops[0].exitBlock);
        EXPECT_EQ (0, countArrayOps (fn, 0, header, base, false));
        EXPECT_GT (countArrayOps (fn, header, exitBlock, base, true), 0);
    }

    // Two 12-element arrays (24 total) both promote on AArch64, while x86-64 promotes only the first.
    const auto dualBank12 = R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float a[12];
            state float b[12];
            process {
                a[0] = a[0] * 0.5 + in;   a[1] = a[1] * 0.5 + a[0];
                a[2] = a[2] * 0.5 + a[1]; a[3] = a[3] * 0.5 + a[2];
                a[4] = a[4] * 0.5 + a[3]; a[5] = a[5] * 0.5 + a[4];
                a[6] = a[6] * 0.5 + a[5]; a[7] = a[7] * 0.5 + a[6];
                a[8] = a[8] * 0.5 + a[7]; a[9] = a[9] * 0.5 + a[8];
                a[10] = a[10] * 0.5 + a[9]; a[11] = a[11] * 0.5 + a[10];
                b[0] = b[0] * 0.5 + a[11]; b[1] = b[1] * 0.5 + b[0];
                b[2] = b[2] * 0.5 + b[1];  b[3] = b[3] * 0.5 + b[2];
                b[4] = b[4] * 0.5 + b[3];  b[5] = b[5] * 0.5 + b[4];
                b[6] = b[6] * 0.5 + b[5];  b[7] = b[7] * 0.5 + b[6];
                b[8] = b[8] * 0.5 + b[7];  b[9] = b[9] * 0.5 + b[8];
                b[10] = b[10] * 0.5 + b[9]; b[11] = b[11] * 0.5 + b[10];
                out = b[11];
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP";

    {
        auto armIr = compileIr (dualBank12, true, 4);
        ASSERT_NE (nullptr, armIr);
        const auto& fn = *armIr->kernels[0];
        ASSERT_EQ (2u, fn.stateArrays.size());
        const auto header = static_cast<size_t> (fn.loops[0].headerBlock);
        const auto exitBlock = static_cast<size_t> (fn.loops[0].exitBlock);
        EXPECT_EQ (12, countArrayOps (fn, 0, header, fn.stateArrays[0].base, false));
        EXPECT_EQ (12, countArrayOps (fn, 0, header, fn.stateArrays[1].base, false));
        EXPECT_EQ (0, countArrayOps (fn, header, exitBlock, fn.stateArrays[0].base, true));
        EXPECT_EQ (0, countArrayOps (fn, header, exitBlock, fn.stateArrays[1].base, true));
    }

    {
        auto x64Ir = compileIr (dualBank12, false, 4);
        ASSERT_NE (nullptr, x64Ir);
        const auto& fn = *x64Ir->kernels[0];
        ASSERT_EQ (2u, fn.stateArrays.size());
        const auto header = static_cast<size_t> (fn.loops[0].headerBlock);
        const auto exitBlock = static_cast<size_t> (fn.loops[0].exitBlock);
        EXPECT_EQ (12, countArrayOps (fn, 0, header, fn.stateArrays[0].base, false));
        EXPECT_EQ (0, countArrayOps (fn, header, exitBlock, fn.stateArrays[0].base, true));
        EXPECT_EQ (0, countArrayOps (fn, 0, header, fn.stateArrays[1].base, false));
        EXPECT_GT (countArrayOps (fn, header, exitBlock, fn.stateArrays[1].base, true), 0);
    }

    // Existing live scalar state slots subtract from the promotion budget on x86-64.
    const auto scalarPlusPhaser12 = R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float s0; state float s1; state float s2; state float s3;
            state float z[12];
            process {
                s0 = s0 * 0.5 + in; s1 = s1 * 0.5 + s0; s2 = s2 * 0.5 + s1; s3 = s3 * 0.5 + s2;
                z[0] = z[0] * 0.5 + s3;   z[1] = z[1] * 0.5 + z[0];
                z[2] = z[2] * 0.5 + z[1]; z[3] = z[3] * 0.5 + z[2];
                z[4] = z[4] * 0.5 + z[3]; z[5] = z[5] * 0.5 + z[4];
                z[6] = z[6] * 0.5 + z[5]; z[7] = z[7] * 0.5 + z[6];
                z[8] = z[8] * 0.5 + z[7]; z[9] = z[9] * 0.5 + z[8];
                z[10] = z[10] * 0.5 + z[9]; z[11] = z[11] * 0.5 + z[10];
                out = z[11];
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP";

    {
        auto x64Ir = compileIr (scalarPlusPhaser12, false, 4);
        ASSERT_NE (nullptr, x64Ir);
        const auto& fn = *x64Ir->kernels[0];
        const auto header = static_cast<size_t> (fn.loops[0].headerBlock);
        const auto exitBlock = static_cast<size_t> (fn.loops[0].exitBlock);
        EXPECT_EQ (0, countArrayOps (fn, 0, header, fn.stateArrays[0].base, false));
        EXPECT_GT (countArrayOps (fn, header, exitBlock, fn.stateArrays[0].base, true), 0);
    }

    {
        auto armIr = compileIr (scalarPlusPhaser12, true, 4);
        ASSERT_NE (nullptr, armIr);
        const auto& fn = *armIr->kernels[0];
        const auto header = static_cast<size_t> (fn.loops[0].headerBlock);
        const auto exitBlock = static_cast<size_t> (fn.loops[0].exitBlock);
        EXPECT_EQ (12, countArrayOps (fn, 0, header, fn.stateArrays[0].base, false));
        EXPECT_EQ (0, countArrayOps (fn, header, exitBlock, fn.stateArrays[0].base, true));
    }
}

TEST_F (YdspRuntimeOptimizationTests, StateArrayPromotionStaysConservativeAroundSampleLoopCalls)
{
    const auto compileIr = [] (StringRef source, bool hasFma, int width, bool fastMath)
    {
        YdspDiagnostics diagnostics;
        YdspLexer lexer (source, diagnostics);
        YdspParser parser (lexer.tokenize(), diagnostics);
        auto program = parser.parseProgram();
        EXPECT_NE (nullptr, program) << diagnostics.toString();

        YdspSemanticAnalyzer analyzer (diagnostics);
        auto analyzed = analyzer.analyze (std::move (program));
        EXPECT_NE (nullptr, analyzed) << diagnostics.toString();

        YdspOptimizer optimizer (diagnostics);
        optimizer.setTargetHasFusedMultiplyAdd (hasFma);
        optimizer.setVectorWidth (width);
        optimizer.setFastMath (fastMath);

        auto ir = optimizer.build (*analyzed);
        EXPECT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();
        EXPECT_NE (nullptr, ir);
        return ir;
    };

    const auto countArrayOps = [] (const YdspIrFunction& fn, size_t firstBlock, size_t lastBlock, int base, bool stores)
    {
        int count = 0;

        for (size_t b = firstBlock; b < lastBlock; ++b)
            for (const auto& inst : fn.blocks[b].insts)
                if (inst.memIndex == base && inst.op == (stores ? YdspIrOp::storeStateArrayF : YdspIrOp::loadStateArrayF))
                    ++count;

        return count;
    };

    const auto callWithBank8 = R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[8];
            process {
                let s = sin (in);
                z[0] = z[0] * 0.5 + s;    z[1] = z[1] * 0.5 + z[0];
                z[2] = z[2] * 0.5 + z[1]; z[3] = z[3] * 0.5 + z[2];
                z[4] = z[4] * 0.5 + z[3]; z[5] = z[5] * 0.5 + z[4];
                z[6] = z[6] * 0.5 + z[5]; z[7] = z[7] * 0.5 + z[6];
                out = z[7];
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP";

    for (const bool fastMath : { false, true })
    {
        // On x86-64 (0 callee-saved XMM registers on SysV), an 8-element array stays in memory around calls.
        auto x64Ir = compileIr (callWithBank8, false, 4, fastMath);
        ASSERT_NE (nullptr, x64Ir);
        const auto& x64Fn = *x64Ir->kernels[0];
        const auto x64Header = static_cast<size_t> (x64Fn.loops[0].headerBlock);
        const auto x64Exit = static_cast<size_t> (x64Fn.loops[0].exitBlock);
        EXPECT_EQ (0, countArrayOps (x64Fn, 0, x64Header, x64Fn.stateArrays[0].base, false));
        EXPECT_GT (countArrayOps (x64Fn, x64Header, x64Exit, x64Fn.stateArrays[0].base, true), 0);

        // On AArch64 (8 callee-saved FP registers), 8 elements fit without call spills.
        auto armIr = compileIr (callWithBank8, true, 4, fastMath);
        ASSERT_NE (nullptr, armIr);
        const auto& armFn = *armIr->kernels[0];
        const auto armHeader = static_cast<size_t> (armFn.loops[0].headerBlock);
        const auto armExit = static_cast<size_t> (armFn.loops[0].exitBlock);
        EXPECT_EQ (8, countArrayOps (armFn, 0, armHeader, armFn.stateArrays[0].base, false));
        EXPECT_EQ (0, countArrayOps (armFn, armHeader, armExit, armFn.stateArrays[0].base, true));
    }

    // A 12-element bank exceeds AArch64's 8 callee-saved FP registers around a libm call.
    const auto callWithBank12 = R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[12];
            process {
                let s = sin (in);
                z[0] = z[0] * 0.5 + s;    z[1] = z[1] * 0.5 + z[0];
                z[2] = z[2] * 0.5 + z[1]; z[3] = z[3] * 0.5 + z[2];
                z[4] = z[4] * 0.5 + z[3]; z[5] = z[5] * 0.5 + z[4];
                z[6] = z[6] * 0.5 + z[5]; z[7] = z[7] * 0.5 + z[6];
                z[8] = z[8] * 0.5 + z[7]; z[9] = z[9] * 0.5 + z[8];
                z[10] = z[10] * 0.5 + z[9]; z[11] = z[11] * 0.5 + z[10];
                out = z[11];
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP";

    auto arm12Ir = compileIr (callWithBank12, true, 4, false);
    ASSERT_NE (nullptr, arm12Ir);
    const auto& arm12Fn = *arm12Ir->kernels[0];
    const auto arm12Header = static_cast<size_t> (arm12Fn.loops[0].headerBlock);
    const auto arm12Exit = static_cast<size_t> (arm12Fn.loops[0].exitBlock);
    EXPECT_EQ (0, countArrayOps (arm12Fn, 0, arm12Header, arm12Fn.stateArrays[0].base, false));
    EXPECT_GT (countArrayOps (arm12Fn, arm12Header, arm12Exit, arm12Fn.stateArrays[0].base, true), 0);
}

TEST_F (YdspRuntimeOptimizationTests, PromotesSubsetAndUnrolledConstantIndexedStateArraysAcrossBranches)
{
    const auto countArrayOps = [] (const YdspIrFunction& fn, size_t firstBlock, size_t lastBlock, int base, bool stores)
    {
        int count = 0;

        for (size_t b = firstBlock; b < lastBlock; ++b)
            for (const auto& inst : fn.blocks[b].insts)
                if (inst.memIndex == base && inst.op == (stores ? YdspIrOp::storeStateArrayF : YdspIrOp::loadStateArrayF))
                    ++count;

        return count;
    };

    // 1. Subset of constant indices inside an array larger than maxArrayLength.
    {
        const auto source = R"YDSP(
            processor P {
                input stream in;
                output stream out;
                state float z[20];
                process {
                    let v = in + z[15] * 0.25;
                    z[1] = z[1] * 0.5 + v;
                    z[7] = z[7] * 0.5 + z[1];
                    out = z[7];
                }
            }
            graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
        )YDSP";

        for (const bool hasFma : { false, true })
        {
            YdspDiagnostics diagnostics;
            YdspLexer lexer (source, diagnostics);
            YdspParser parser (lexer.tokenize(), diagnostics);
            auto program = parser.parseProgram();
            ASSERT_NE (nullptr, program);
            YdspSemanticAnalyzer analyzer (diagnostics);
            auto analyzed = analyzer.analyze (std::move (program));
            ASSERT_NE (nullptr, analyzed);
            YdspOptimizer optimizer (diagnostics);
            optimizer.setTargetHasFusedMultiplyAdd (hasFma);
            optimizer.setVectorWidth (4);
            auto ir = optimizer.build (*analyzed);
            ASSERT_NE (nullptr, ir);
            ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();

            const auto& fn = *ir->kernels[0];
            const auto base = fn.stateArrays[0].base;
            const auto header = static_cast<size_t> (fn.loops[0].headerBlock);
            const auto exitBlock = static_cast<size_t> (fn.loops[0].exitBlock);

            EXPECT_EQ (3, countArrayOps (fn, 0, header, base, false));
            EXPECT_EQ (0, countArrayOps (fn, header, exitBlock, base, false) + countArrayOps (fn, header, exitBlock, base, true));
            EXPECT_EQ (2, countArrayOps (fn, exitBlock, exitBlock + 1, base, true));
        }
    }

    // 2. Constant-indexed array accesses across inner branches inside the sample loop.
    {
        const auto source = R"YDSP(
            processor P {
                input stream in;
                output stream out;
                state float z[6];
                process {
                    if (in > 0.0) {
                        z[0] = z[0] * 0.5 + in;
                        z[1] = z[1] * 0.25 + z[0];
                    } else {
                        z[2] = z[2] * 0.5 - in;
                    }
                    out = z[0] + z[1] + z[2];
                }
            }
            graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
        )YDSP";

        YdspDiagnostics diagnostics;
        YdspLexer lexer (source, diagnostics);
        YdspParser parser (lexer.tokenize(), diagnostics);
        auto program = parser.parseProgram();
        ASSERT_NE (nullptr, program);
        YdspSemanticAnalyzer analyzer (diagnostics);
        auto analyzed = analyzer.analyze (std::move (program));
        ASSERT_NE (nullptr, analyzed);
        YdspOptimizer optimizer (diagnostics);
        auto ir = optimizer.build (*analyzed);
        ASSERT_NE (nullptr, ir);
        ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();

        const auto& fn = *ir->kernels[0];
        const auto base = fn.stateArrays[0].base;
        const auto header = static_cast<size_t> (fn.loops[0].headerBlock);
        const auto exitBlock = static_cast<size_t> (fn.loops[0].exitBlock);

        EXPECT_EQ (3, countArrayOps (fn, 0, header, base, false));
        EXPECT_EQ (0, countArrayOps (fn, header, exitBlock, base, false) + countArrayOps (fn, header, exitBlock, base, true));
        EXPECT_EQ (3, countArrayOps (fn, exitBlock, exitBlock + 1, base, true));
    }

    // 3. Inner constant-bound loop unrolled into constant-indexed accesses.
    {
        const auto source = R"YDSP(
            processor P {
                input stream in;
                output stream out;
                state float z[12];
                process {
                    float x = in;
                    for i in 0..12 {
                        let y = z[i] * 0.5 + x;
                        z[i] = y;
                        x = y;
                    }
                    out = x;
                }
            }
            graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
        )YDSP";

        YdspDiagnostics diagnostics;
        YdspLexer lexer (source, diagnostics);
        YdspParser parser (lexer.tokenize(), diagnostics);
        auto program = parser.parseProgram();
        ASSERT_NE (nullptr, program);
        YdspSemanticAnalyzer analyzer (diagnostics);
        auto analyzed = analyzer.analyze (std::move (program));
        ASSERT_NE (nullptr, analyzed);
        YdspOptimizer optimizer (diagnostics);
        optimizer.setTargetHasFusedMultiplyAdd (false);
        optimizer.setVectorWidth (4);
        optimizer.setUnrollingEnabled (true);
        auto ir = optimizer.build (*analyzed);
        ASSERT_NE (nullptr, ir);
        ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();

        auto& fn = *ir->kernels[0];
        ASSERT_EQ (2u, fn.loops.size());
        const auto* sampleLoop = fn.loops[0].bound.kind == YdspLoopBoundKind::blockSize ? &fn.loops[0] : &fn.loops[1];
        const auto* innerLoop = sampleLoop == &fn.loops[0] ? &fn.loops[1] : &fn.loops[0];
        ASSERT_EQ (YdspLoopBoundKind::blockSize, sampleLoop->bound.kind);
        ASSERT_EQ (YdspLoopBoundKind::constant, innerLoop->bound.kind);
        ASSERT_TRUE (innerLoop->unrolled);

        const auto base = fn.stateArrays[0].base;
        const auto header = static_cast<size_t> (sampleLoop->headerBlock);
        const auto exitBlock = static_cast<size_t> (sampleLoop->exitBlock);

        EXPECT_EQ (12, countArrayOps (fn, 0, header, base, false));
        EXPECT_EQ (0, countArrayOps (fn, header, exitBlock, base, false) + countArrayOps (fn, header, exitBlock, base, true));
        EXPECT_EQ (12, countArrayOps (fn, exitBlock, exitBlock + 1, base, true));
    }

    // 4. Sample loop whose headerBlock != 1 (multi-block entry/preheader).
    {
        YdspDiagnostics diagnostics;
        YdspOptimizer optimizer (diagnostics);

        YdspIrFunction fn;
        fn.isSampleMode = true;
        fn.stateArrays.push_back ({ YdspValueType::float32Type, 0, 4, {} });
        fn.valueTypes = {
            YdspValueType::int32Type,   // 0: idx0
            YdspValueType::int32Type,   // 1: one
            YdspValueType::int32Type,   // 2: blockSize
            YdspValueType::int32Type,   // 3: sampleIndex
            YdspValueType::boolType,    // 4: cond
            YdspValueType::float32Type, // 5: loaded
            YdspValueType::float32Type, // 6: sum
            YdspValueType::int32Type    // 7: next
        };

        fn.blocks.resize (5);
        fn.blocks[0].insts = {
            { YdspIrOp::constI, 0, -1, -1, -1, -1, 0.0, 2 },
            { YdspIrOp::constI, 1, -1, -1, -1, -1, 0.0, 1 },
            { YdspIrOp::loadBlockSize, 2 }
        };
        fn.blocks[0].term = YdspIrTerm::fallthrough;

        fn.blocks[1].insts = {
            { YdspIrOp::constI, 3, -1, -1, -1, -1, 0.0, 0 }
        };
        fn.blocks[1].term = YdspIrTerm::fallthrough;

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

        EXPECT_TRUE (optimizer.promoteStateArrays (fn));
        EXPECT_EQ (1, countArrayOps (fn, 0, 1, 0, false));
        EXPECT_EQ (0, countArrayOps (fn, 2, 4, 0, false) + countArrayOps (fn, 2, 4, 0, true));
        EXPECT_EQ (1, countArrayOps (fn, 4, 5, 0, true));
    }
}

TEST_F (YdspRuntimeOptimizationTests, PromotedStateArraysPreserveRoundTripSemanticsAcrossBlocksBranchesAndReset)
{
    const auto phaserSource = R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[12] = { 0.1, 0.2, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8, 0.9, 1.0, 1.1, 1.2 };
            process {
                float x = in;
                z[0] = z[0] * 0.5 + x;    z[1] = z[1] * 0.5 + z[0];
                z[2] = z[2] * 0.5 + z[1]; z[3] = z[3] * 0.5 + z[2];
                z[4] = z[4] * 0.5 + z[3]; z[5] = z[5] * 0.5 + z[4];
                z[6] = z[6] * 0.5 + z[5]; z[7] = z[7] * 0.5 + z[6];
                z[8] = z[8] * 0.5 + z[7]; z[9] = z[9] * 0.5 + z[8];
                z[10] = z[10] * 0.5 + z[9]; z[11] = z[11] * 0.5 + z[10];
                out = z[11];
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP";

    const auto branchSource = R"YDSP(
        processor P {
            input stream in;
            output stream out;
            state float z[12] = { 5.0, 2.0 };
            process {
                if (in > 0.0) {
                    z[0] = z[0] + in;
                } else {
                    z[1] = z[1] * 0.5 - in;
                }
                out = z[0] + z[1];
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP";

    for (const auto* source : { phaserSource, branchSource })
    {
        auto baselineOptions = strictOptions();
        auto autoOptions = strictOptions();
        autoOptions.optimizationTier = YdspOptimizationTier::automatic;
        autoOptions.targetPolicy = YdspTargetPolicy::host;

        auto baseGraphOwner = yup::test::patches::compilePatch (source, compiler, baselineOptions);
        ASSERT_TRUE (baseGraphOwner != nullptr);
        auto& baseGraph = *baseGraphOwner;
        auto autoGraphOwner = yup::test::patches::compilePatch (source, compiler, autoOptions);
        ASSERT_TRUE (autoGraphOwner != nullptr);
        auto& autoGraph = *autoGraphOwner;
        ASSERT_TRUE (baseGraph.prepare (48000.0, 16).wasOk());
        ASSERT_TRUE (autoGraph.prepare (48000.0, 16).wasOk());

        const std::array<float, 16> blockA { 1.0f, -0.5f, 0.25f, -0.75f, 0.5f, 0.0f, -1.0f, 0.125f,
                                             0.3f, -0.2f, 0.4f, -0.6f, 0.7f, -0.8f, 0.9f, -0.1f };
        const std::array<float, 7> blockB { -0.5f, -0.25f, -0.125f, 0.0f, 2.0f, -1.5f, 0.5f };

        for (int pass = 0; pass < 2; ++pass)
        {
            baseGraph.reset();
            autoGraph.reset();

            std::array<float, 16> baseOutA {}, autoOutA {};
            const YdspInputBuffer inA[] { Span<const float> (blockA) };
            YdspOutputBuffer baseBufA[] { Span<float> (baseOutA) };
            YdspOutputBuffer autoBufA[] { Span<float> (autoOutA) };

            ASSERT_EQ (YdspProcessResult::ok, baseGraph.process ({ inA, baseBufA, 16 }));
            ASSERT_EQ (YdspProcessResult::ok, autoGraph.process ({ inA, autoBufA, 16 }));

            for (size_t i = 0; i < 16; ++i)
                EXPECT_FLOAT_EQ (baseOutA[i], autoOutA[i]) << "pass=" << pass << " i=" << i;

            std::array<float, 7> baseOutB {}, autoOutB {};
            const YdspInputBuffer inB[] { Span<const float> (blockB) };
            YdspOutputBuffer baseBufB[] { Span<float> (baseOutB) };
            YdspOutputBuffer autoBufB[] { Span<float> (autoOutB) };

            ASSERT_EQ (YdspProcessResult::ok, baseGraph.process ({ inB, baseBufB, 7 }));
            ASSERT_EQ (YdspProcessResult::ok, autoGraph.process ({ inB, autoBufB, 7 }));

            for (size_t i = 0; i < 7; ++i)
                EXPECT_FLOAT_EQ (baseOutB[i], autoOutB[i]) << "pass=" << pass << " i=" << i;

            if (source == branchSource)
            {
                float z0 = 5.0f;
                float z1 = 2.0f;

                for (size_t i = 0; i < 16; ++i)
                {
                    if (blockA[i] > 0.0f)
                        z0 = z0 + blockA[i];
                    else
                        z1 = z1 * 0.5f - blockA[i];

                    EXPECT_NEAR (z0 + z1, autoOutA[i], 1e-5f) << "pass=" << pass << " i=" << i;
                }

                for (size_t i = 0; i < 7; ++i)
                {
                    if (blockB[i] > 0.0f)
                        z0 = z0 + blockB[i];
                    else
                        z1 = z1 * 0.5f - blockB[i];

                    EXPECT_NEAR (z0 + z1, autoOutB[i], 1e-5f) << "pass=" << pass << " i=" << i;
                }
            }
            else
            {
                std::array<float, 12> z { 0.1f, 0.2f, 0.3f, 0.4f, 0.5f, 0.6f, 0.7f, 0.8f, 0.9f, 1.0f, 1.1f, 1.2f };

                const auto step = [&z] (float sample)
                {
                    z[0] = z[0] * 0.5f + sample;
                    for (size_t s = 1; s < z.size(); ++s)
                        z[s] = z[s] * 0.5f + z[s - 1];
                    return z[11];
                };

                for (size_t i = 0; i < 16; ++i)
                    EXPECT_NEAR (step (blockA[i]), autoOutA[i], 1e-5f) << "pass=" << pass << " i=" << i;

                for (size_t i = 0; i < 7; ++i)
                    EXPECT_NEAR (step (blockB[i]), autoOutB[i], 1e-5f) << "pass=" << pass << " i=" << i;
            }
        }
    }
}

TEST_F (YdspRuntimeOptimizationTests, WideInt64LcgAndReassignedLocalsStepInInt32AndMatchReference)
{
    const auto singleExprSource = R"YDSP(
        processor P {
            output stream out;
            output parameter int64 meter;
            state int seed = 1;
            process {
                seed = int32 (int64 (seed) * 1103515245 + 12345);
                meter = int64 (seed);
                out = float (seed) * (1.0 / 2147483648.0);
            }
        }
        graph G { output stream y; node p = P; connection { p.out -> y; } }
    )YDSP";

    const auto splitLocalSource = R"YDSP(
        processor P {
            output stream out;
            output parameter int64 meter;
            state int seed = 1;
            process {
                int64 wide = int64 (seed) * 1103515245;
                wide = wide + 12345;
                seed = int32 (wide);
                meter = int64 (seed);
                out = float (seed) * (1.0 / 2147483648.0);
            }
        }
        graph G { output stream y; node p = P; connection { p.out -> y; } }
    )YDSP";

    for (const auto* source : { singleExprSource, splitLocalSource })
    {
        YdspDiagnostics diagnostics;
        YdspLexer lexer (source, diagnostics);
        YdspParser parser (lexer.tokenize(), diagnostics);
        auto program = parser.parseProgram();
        ASSERT_NE (nullptr, program);
        YdspSemanticAnalyzer analyzer (diagnostics);
        auto analyzed = analyzer.analyze (std::move (program));
        ASSERT_NE (nullptr, analyzed);
        YdspOptimizer optimizer (diagnostics);
        auto ir = optimizer.build (*analyzed);
        ASSERT_NE (nullptr, ir);
        ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();

        const auto& fn = *ir->kernels[0];
        int mulCount = 0;
        for (const auto& block : fn.blocks)
            for (const auto& inst : block.insts)
                if (inst.op == YdspIrOp::mulI || inst.op == YdspIrOp::addI)
                {
                    // Only the low 32 bits are kept, so the step wraps in int32.
                    mulCount += inst.op == YdspIrOp::mulI ? 1 : 0;
                    EXPECT_EQ (YdspValueType::int32Type, fn.valueTypes[static_cast<size_t> (inst.result)]);
                    EXPECT_FALSE (inst.saturatingIntegerArithmetic);
                }
        EXPECT_EQ (1, mulCount);

        for (const auto tier : { YdspOptimizationTier::baseline, YdspOptimizationTier::automatic, YdspOptimizationTier::aggressive })
            for (const bool fastMath : { false, true })
            {
                auto options = strictOptions();
                options.optimizationTier = tier;
                options.fastMath = fastMath;
                auto graphOwner = yup::test::patches::compilePatch (source, compiler, options);
                ASSERT_TRUE (graphOwner != nullptr);
                auto& graph = *graphOwner;
                ASSERT_TRUE (graph.prepare (48000.0, 1).wasOk());
                float output = 0.0f;
                YdspOutputBuffer outputs[] { Span<float> (&output, 1) };
                int32_t expected = 1;
                for (int step = 0; step < 32; ++step)
                {
                    ASSERT_EQ (YdspProcessResult::ok, graph.process ({ {}, outputs, 1 }));
                    expected = static_cast<int32_t> (static_cast<int64_t> (expected) * 1103515245LL + 12345LL);
                    EXPECT_EQ (expected, graph.getIntOutputValue ("p.meter")) << "step=" << step;
                }
            }
    }

    const auto overflowingInt64Source = R"YDSP(
        processor P {
            input parameter int seed = 1;
            output stream out;
            state int64 big = 1;
            process {
                int64 tooBig = int64 (seed) * 2147483647 * 3;
                big = big * 1103515245 + 12345;
                out = float (int32 (big ^ tooBig)) * 0.0;
            }
        }
        graph G { output stream y; node p = P; connection { p.out -> y; } }
    )YDSP";

    YdspDiagnostics diagnostics;
    YdspLexer lexer (overflowingInt64Source, diagnostics);
    YdspParser parser (lexer.tokenize(), diagnostics);
    auto program = parser.parseProgram();
    ASSERT_NE (nullptr, program);
    YdspSemanticAnalyzer analyzer (diagnostics);
    auto analyzed = analyzer.analyze (std::move (program));
    ASSERT_NE (nullptr, analyzed);
    YdspOptimizer optimizer (diagnostics);
    auto ir = optimizer.build (*analyzed);
    ASSERT_NE (nullptr, ir);
    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();

    const auto& fn = *ir->kernels[0];
    int overflowFree = 0;
    int saturating = 0;
    for (const auto& block : fn.blocks)
        for (const auto& inst : block.insts)
            if ((inst.op == YdspIrOp::mulI || inst.op == YdspIrOp::addI)
                && fn.valueTypes[static_cast<size_t> (inst.result)] == YdspValueType::int64Type)
            {
                overflowFree += inst.overflowFreeIntegerArithmetic ? 1 : 0;
                saturating += inst.saturatingIntegerArithmetic ? 1 : 0;
            }
    EXPECT_EQ (1, overflowFree); // int64 (seed) * 2147483647 only
    EXPECT_EQ (3, saturating);   // * 3, big * 1103515245, and + 12345
}

TEST_F (YdspRuntimeOptimizationTests, BoundedFloatToIntCoversMinMaxClampFloorAndPreservesNegativeAndNaN)
{
    const auto buildFn = [] (const String& body) -> std::unique_ptr<YdspIrProgram>
    {
        const auto source = String (R"YDSP(
            processor P {
                input stream in;
                output stream out;
                state int idx;
                state float table[440];
                process {
                    BODY
                }
            }
            graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
        )YDSP").replace ("BODY", body);

        YdspDiagnostics diagnostics;
        YdspLexer lexer (source, diagnostics);
        YdspParser parser (lexer.tokenize(), diagnostics);
        auto program = parser.parseProgram();
        if (program == nullptr)
            return nullptr;
        YdspSemanticAnalyzer analyzer (diagnostics);
        auto analyzed = analyzer.analyze (std::move (program));
        if (analyzed == nullptr)
            return nullptr;
        YdspOptimizer optimizer (diagnostics);
        return optimizer.build (*analyzed);
    };

    for (const auto* expr : {
             "out = float (int32 (min (427.0, max (0.0, in))));",
             "out = float (int32 (clamp (in, 0.0, 4000.0)));",
             "out = float (int32 (floor (clamp (in, 0.0, 4000.0))));",
             "out = float (int32 (floor (min (427.0, max (0.0, in)))));",
             "out = float (int32 (floor (float (idx & 7) * 2.5 + 1.0)));",
             "out = float (int32 (min (427.0, max (-4.0, in)) + 4.0));" })
    {
        auto ir = buildFn (expr);
        ASSERT_NE (nullptr, ir) << expr;
        const auto& fn = *ir->kernels[0];
        int ftoiCount = 0;
        for (const auto& block : fn.blocks)
            for (const auto& inst : block.insts)
                if (inst.op == YdspIrOp::ftoi)
                {
                    ++ftoiCount;
                    EXPECT_TRUE (inst.boundedFloatToInt) << expr;
                }
        EXPECT_EQ (1, ftoiCount) << expr;
    }

    for (const auto* expr : {
             "out = float (int32 (floor (in)));",
             "out = float (int32 (clamp (in, 0.0, 2147483648.0)));" })
    {
        auto ir = buildFn (expr);
        ASSERT_NE (nullptr, ir) << expr;
        const auto& fn = *ir->kernels[0];
        int ftoiCount = 0;
        for (const auto& block : fn.blocks)
            for (const auto& inst : block.insts)
                if (inst.op == YdspIrOp::ftoi)
                {
                    ++ftoiCount;
                    EXPECT_FALSE (inst.boundedFloatToInt) << expr;
                }
        EXPECT_EQ (1, ftoiCount) << expr;
    }

    // Signed [-4, 427] ranges still prove array bounds checks after shifting into [0, 431].
    {
        auto ir = buildFn ("out = table[int32 (min (427.0, max (-4.0, in))) + 4];");
        ASSERT_NE (nullptr, ir);
        const auto& fn = *ir->kernels[0];
        for (const auto& block : fn.blocks)
            for (const auto& inst : block.insts)
                EXPECT_NE (YdspIrOp::ltUI, inst.op);
    }

    const auto runtimeSource = R"YDSP(
        processor P {
            input parameter float value = 0.0;
            output parameter int64 outMinMax, outClamp, outFloorClamp, outFloorMinMax, outSignedMinMax, outSignedClamp;
            output stream out;
            process {
                outMinMax = int64 (int32 (min (427.0, max (0.0, value))));
                outClamp = int64 (int32 (clamp (value, 0.0, 4000.0)));
                outFloorClamp = int64 (int32 (floor (clamp (value, 0.0, 4000.0))));
                outFloorMinMax = int64 (int32 (floor (min (427.0, max (0.0, value)))));
                outSignedMinMax = int64 (int32 (min (427.0, max (-4.0, value))));
                outSignedClamp = int64 (int32 (clamp (value, -4.0, 427.0)));
                out = 0.0;
            }
        }
        graph G { output stream y; node p = P; connection { p.out -> y; } }
    )YDSP";

    struct Case
    {
        float input;
        int64_t minMax;
        int64_t clampVal;
        int64_t floorClamp;
        int64_t floorMinMax;
        int64_t signedMinMax;
        int64_t signedClamp;
    };

    const Case cases[] {
        { -100.0f, 0, 0, 0, 0, -4, -4 },
        { -4.0f, 0, 0, 0, 0, -4, -4 },
        { -2.5f, 0, 0, 0, 0, -2, -2 },
        { -0.0f, 0, 0, 0, 0, 0, 0 },
        { 0.0f, 0, 0, 0, 0, 0, 0 },
        { 3.75f, 3, 3, 3, 3, 3, 3 },
        { 427.0f, 427, 427, 427, 427, 427, 427 },
        { 5000.0f, 427, 4000, 4000, 427, 427, 427 },
        { std::numeric_limits<float>::infinity(), 427, 4000, 4000, 427, 427, 427 },
        { -std::numeric_limits<float>::infinity(), 0, 0, 0, 0, -4, -4 },
        { std::numeric_limits<float>::quiet_NaN(), 0, 0, 0, 0, 0, 0 },
    };

    for (const auto tier : { YdspOptimizationTier::baseline, YdspOptimizationTier::automatic, YdspOptimizationTier::aggressive })
        for (const bool fastMath : { false, true })
        {
            SCOPED_TRACE (::testing::Message() << "tier=" << static_cast<int> (tier) << ", fastMath=" << fastMath);
            auto options = strictOptions();
            options.optimizationTier = tier;
            options.fastMath = fastMath;
            auto graphOwner = yup::test::patches::compilePatch (runtimeSource, compiler, options);
            ASSERT_TRUE (graphOwner != nullptr);
            auto& graph = *graphOwner;
            ASSERT_TRUE (graph.prepare (48000.0, 1).wasOk());
            float output = 0.0f;
            YdspOutputBuffer outputs[] { Span<float> (&output, 1) };
            for (const auto& c : cases)
            {
                SCOPED_TRACE (::testing::Message() << "input=" << c.input);
                graph.setParameter ("p.value", c.input);
                ASSERT_EQ (YdspProcessResult::ok, graph.process ({ {}, outputs, 1 }));
                EXPECT_EQ (c.minMax, graph.getIntOutputValue ("p.outMinMax"));
                EXPECT_EQ (c.clampVal, graph.getIntOutputValue ("p.outClamp"));
                EXPECT_EQ (c.floorClamp, graph.getIntOutputValue ("p.outFloorClamp"));
                EXPECT_EQ (c.floorMinMax, graph.getIntOutputValue ("p.outFloorMinMax"));
                EXPECT_EQ (c.signedMinMax, graph.getIntOutputValue ("p.outSignedMinMax"));
                EXPECT_EQ (c.signedClamp, graph.getIntOutputValue ("p.outSignedClamp"));
            }
        }
}

TEST_F (YdspRuntimeOptimizationTests, PromotesBlockModeUnrolledBiquadCascadeStateArraysAndMatchesReference)
{
    const auto source = R"YDSP(
        processor P {
            input stream in1;
            output stream out1;
            input parameter float cutoff = 1000.0;
            input parameter float q = 0.707;
            state float w1[8];
            state float w2[8];
            process block {
                let w0 = 2.0 * pi * cutoff / sampleRate;
                let alpha = sin (w0) / (2.0 * q);
                let cw = cos (w0);
                let a0 = 1.0 + alpha;
                let b0 = (1.0 - cw) * 0.5 / a0;
                let b1 = (1.0 - cw) / a0;
                let a1 = -2.0 * cw / a0;
                let a2 = (1.0 - alpha) / a0;
                for n in 0..blockSize {
                    float x = in1[n];
                    for i in 0..8 {
                        let w = x + (-a1 * w1[i] - a2 * w2[i]);
                        x = b0 * w + b1 * w1[i] + b0 * w2[i];
                        w2[i] = w1[i];
                        w1[i] = w;
                    }
                    out1[n] = x;
                }
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in1; p.out1 -> y; } }
    )YDSP";

    YdspDiagnostics diagnostics;
    YdspLexer lexer (source, diagnostics);
    YdspParser parser (lexer.tokenize(), diagnostics);
    auto program = parser.parseProgram();
    ASSERT_NE (nullptr, program);
    YdspSemanticAnalyzer analyzer (diagnostics);
    auto analyzed = analyzer.analyze (std::move (program));
    ASSERT_NE (nullptr, analyzed);
    YdspOptimizer optimizer (diagnostics);
    optimizer.setTargetHasFusedMultiplyAdd (true);
    optimizer.setVectorWidth (4);
    optimizer.setVectorizationEnabled (true);
    optimizer.setUnrollingEnabled (true);
    optimizer.setFastMath (true);
    optimizer.setContractionEnabled (true);
    auto ir = optimizer.build (*analyzed);
    ASSERT_NE (nullptr, ir);
    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();

    const auto& fn = *ir->kernels[0];
    const auto sampleLoop = std::find_if (fn.loops.begin(), fn.loops.end(), [] (const YdspIrLoop& loop)
    {
        return loop.bound.kind == YdspLoopBoundKind::blockSize && ! loop.unrolled;
    });
    ASSERT_NE (fn.loops.end(), sampleLoop);

    const auto header = static_cast<size_t> (sampleLoop->headerBlock);
    const auto exitBlock = static_cast<size_t> (sampleLoop->exitBlock);

    int inLoopArrayOps = 0;
    for (size_t b = header; b < exitBlock; ++b)
        for (const auto& inst : fn.blocks[b].insts)
            if (inst.op == YdspIrOp::loadStateArrayF || inst.op == YdspIrOp::storeStateArrayF)
                ++inLoopArrayOps;

    EXPECT_EQ (0, inLoopArrayOps);

    // Numerical equivalence against baseline scalar execution across odd block sizes.
    auto baselineOpts = strictOptions();
    baselineOpts.optimizationTier = YdspOptimizationTier::baseline;
    auto baselineGraphOwner = yup::test::patches::compilePatch (source, compiler, baselineOpts);
    ASSERT_TRUE (baselineGraphOwner != nullptr);
    auto& baselineGraph = *baselineGraphOwner;

    auto hostOpts = YdspCompileOptions {};
    hostOpts.fastMath = true;
    auto hostGraphOwner = yup::test::patches::compilePatch (source, compiler, hostOpts);
    ASSERT_TRUE (hostGraphOwner != nullptr);
    auto& hostGraph = *hostGraphOwner;

    ASSERT_TRUE (baselineGraph.prepare (48000.0, 64).wasOk());
    ASSERT_TRUE (hostGraph.prepare (48000.0, 64).wasOk());

    std::vector<float> input (128);
    for (size_t i = 0; i < input.size(); ++i)
        input[i] = std::sin (static_cast<float> (i) * 0.13f) * 0.5f;

    std::vector<float> refOut (128), optOut (128);
    size_t pos = 0;
    for (const int bs : { 17, 31, 64, 16 })
    {
        YdspInputBuffer inBuf[] { Span<const float> (input.data() + pos, static_cast<size_t> (bs)) };
        YdspOutputBuffer refBuf[] { Span<float> (refOut.data() + pos, static_cast<size_t> (bs)) };
        YdspOutputBuffer optBuf[] { Span<float> (optOut.data() + pos, static_cast<size_t> (bs)) };
        ASSERT_EQ (YdspProcessResult::ok, baselineGraph.process ({ inBuf, refBuf, bs }));
        ASSERT_EQ (YdspProcessResult::ok, hostGraph.process ({ inBuf, optBuf, bs }));
        pos += static_cast<size_t> (bs);
    }

    for (size_t i = 0; i < input.size(); ++i)
        EXPECT_NEAR (refOut[i], optOut[i], 1.0e-5f) << "sample=" << i;
}

TEST_F (YdspRuntimeOptimizationTests, FoldsUnrolledConstantTableTranscendentalsOutOfSampleLoop)
{
    const auto source = R"YDSP(
        processor P {
            input stream in0, in1, in2, in3;
            output stream outL, outR;
            state int gain[4] = { -6, -3, -9, 0 };
            state float pan[4] = { 0.0, 0.25, 0.75, 1.0 };
            state float xs[4];
            process {
                xs[0] = in0; xs[1] = in1; xs[2] = in2; xs[3] = in3;
                float l = 0.0;
                float r = 0.0;
                for i in 0..4 {
                    let x = xs[i] * pow (10.0, float (gain[i]) / 20.0);
                    l = l + x * cos (pan[i] * pi * 0.5);
                    r = r + x * sin (pan[i] * pi * 0.5);
                }
                outL = l;
                outR = r;
            }
        }
        graph G {
            input stream a, b, c, d;
            output stream l, r;
            node p = P;
            connection { a -> p.in0; b -> p.in1; c -> p.in2; d -> p.in3; p.outL -> l; p.outR -> r; }
        }
    )YDSP";

    for (const bool fastMath : { false, true })
    {
        SCOPED_TRACE (fastMath);
        YdspDiagnostics diagnostics;
        YdspLexer lexer (source, diagnostics);
        YdspParser parser (lexer.tokenize(), diagnostics);
        auto program = parser.parseProgram();
        ASSERT_NE (nullptr, program);
        YdspSemanticAnalyzer analyzer (diagnostics);
        auto analyzed = analyzer.analyze (std::move (program));
        ASSERT_NE (nullptr, analyzed);
        YdspOptimizer optimizer (diagnostics);
        optimizer.setVectorWidth (4);
        optimizer.setVectorizationEnabled (true);
        optimizer.setUnrollingEnabled (true);
        optimizer.setFastMath (fastMath);
        optimizer.setContractionEnabled (fastMath);
        auto ir = optimizer.build (*analyzed);
        ASSERT_NE (nullptr, ir);
        ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();

        const auto& fn = *ir->kernels[0];
        for (const auto& block : fn.blocks)
            for (const auto& inst : block.insts)
            {
                EXPECT_NE (YdspIrOp::loadStateArrayI, inst.op);
                EXPECT_NE (YdspIrOp::powF, inst.op) << "unrolled=" << (int) fn.loops[0].unrolled << " ctc0=" << (int) fn.stateArrays[0].compileTimeConstant << " ctc1=" << (int) fn.stateArrays[1].compileTimeConstant;
                EXPECT_NE (YdspIrOp::cosF, inst.op);
                EXPECT_NE (YdspIrOp::sinF, inst.op);
            }
    }

    auto baselineOpts = strictOptions();
    baselineOpts.optimizationTier = YdspOptimizationTier::baseline;
    auto baselineGraphOwner = yup::test::patches::compilePatch (source, compiler, baselineOpts);
    ASSERT_TRUE (baselineGraphOwner != nullptr);
    auto& baselineGraph = *baselineGraphOwner;

    auto hostOpts = YdspCompileOptions {};
    hostOpts.fastMath = true;
    auto hostGraphOwner = yup::test::patches::compilePatch (source, compiler, hostOpts);
    ASSERT_TRUE (hostGraphOwner != nullptr);
    auto& hostGraph = *hostGraphOwner;

    ASSERT_TRUE (baselineGraph.prepare (48000.0, 32).wasOk());
    ASSERT_TRUE (hostGraph.prepare (48000.0, 32).wasOk());

    std::vector<float> a (32, 0.5f), b (32, -0.25f), c (32, 0.75f), d (32, -0.1f);
    std::vector<float> refL (32), refR (32), optL (32), optR (32);
    YdspInputBuffer ins[] { Span<const float> (a), Span<const float> (b), Span<const float> (c), Span<const float> (d) };
    YdspOutputBuffer refOuts[] { Span<float> (refL), Span<float> (refR) };
    YdspOutputBuffer optOuts[] { Span<float> (optL), Span<float> (optR) };
    ASSERT_EQ (YdspProcessResult::ok, baselineGraph.process ({ ins, refOuts, 32 }));
    ASSERT_EQ (YdspProcessResult::ok, hostGraph.process ({ ins, optOuts, 32 }));

    for (size_t i = 0; i < 32; ++i)
    {
        EXPECT_NEAR (refL[i], optL[i], 1.0e-5f);
        EXPECT_NEAR (refR[i], optR[i], 1.0e-5f);
    }
}

TEST_F (YdspRuntimeOptimizationTests, UnrollsTenBandCascadeAndPromotesFilterStateInBlockMode)
{
    const auto source = R"YDSP(
        processor P {
            input stream in1;
            output stream out1;
            state float gains[10] = { 3.0, -2.0, 4.0, -3.0, 2.0, -4.0, 3.0, -2.0, 1.0, -1.0 };
            state float x1[10], x2[10], y1[10], y2[10];
            state float b0[10], b1[10], b2[10], a1[10], a2[10];
            process block {
                for k in 0..10 {
                    let A = pow (10.0, gains[k] / 40.0);
                    let w0 = 2.0 * pi * 31.25 * pow (2.0, float (k)) / sampleRate;
                    let al = sin (w0) / (2.0 * 1.41);
                    let cw = cos (w0);
                    let a0 = 1.0 + al / A;
                    b0[k] = (1.0 + al * A) / a0;
                    b1[k] = -2.0 * cw / a0;
                    b2[k] = (1.0 - al * A) / a0;
                    a1[k] = -2.0 * cw / a0;
                    a2[k] = (1.0 - al / A) / a0;
                }
                for n in 0..blockSize {
                    float x = in1[n];
                    for k in 0..10 {
                        let y = b0[k] * x + b1[k] * x1[k] + b2[k] * x2[k] + (-a1[k] * y1[k] - a2[k] * y2[k]);
                        x2[k] = x1[k];
                        x1[k] = x;
                        y2[k] = y1[k];
                        y1[k] = y;
                        x = y;
                    }
                    out1[n] = x;
                }
            }
        }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in1; p.out1 -> y; } }
    )YDSP";

    YdspDiagnostics diagnostics;
    YdspLexer lexer (source, diagnostics);
    YdspParser parser (lexer.tokenize(), diagnostics);
    auto program = parser.parseProgram();
    ASSERT_NE (nullptr, program);
    YdspSemanticAnalyzer analyzer (diagnostics);
    auto analyzed = analyzer.analyze (std::move (program));
    ASSERT_NE (nullptr, analyzed);
    YdspOptimizer optimizer (diagnostics);
    optimizer.setTargetHasFusedMultiplyAdd (true);
    optimizer.setVectorWidth (4);
    optimizer.setVectorizationEnabled (true);
    optimizer.setUnrollingEnabled (true);
    optimizer.setFastMath (true);
    optimizer.setContractionEnabled (true);
    auto ir = optimizer.build (*analyzed);
    ASSERT_NE (nullptr, ir);
    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();

    const auto& fn = *ir->kernels[0];
    int unrolledConstantLoops = 0;
    for (const auto& loop : fn.loops)
        if (loop.bound.kind == YdspLoopBoundKind::constant && loop.unrolled)
            ++unrolledConstantLoops;
    EXPECT_EQ (1, unrolledConstantLoops);

    auto baselineOpts = strictOptions();
    baselineOpts.optimizationTier = YdspOptimizationTier::baseline;
    auto baselineGraphOwner = yup::test::patches::compilePatch (source, compiler, baselineOpts);
    ASSERT_TRUE (baselineGraphOwner != nullptr);
    auto& baselineGraph = *baselineGraphOwner;

    auto hostOpts = YdspCompileOptions {};
    hostOpts.fastMath = true;
    auto hostGraphOwner = yup::test::patches::compilePatch (source, compiler, hostOpts);
    ASSERT_TRUE (hostGraphOwner != nullptr);
    auto& hostGraph = *hostGraphOwner;

    ASSERT_TRUE (baselineGraph.prepare (48000.0, 64).wasOk());
    ASSERT_TRUE (hostGraph.prepare (48000.0, 64).wasOk());

    std::vector<float> input (64);
    for (size_t i = 0; i < input.size(); ++i)
        input[i] = std::sin (static_cast<float> (i) * 0.21f) * 0.4f;

    std::vector<float> refOut (64), optOut (64);
    YdspInputBuffer inBuf[] { Span<const float> (input) };
    YdspOutputBuffer refBuf[] { Span<float> (refOut) };
    YdspOutputBuffer optBuf[] { Span<float> (optOut) };
    ASSERT_EQ (YdspProcessResult::ok, baselineGraph.process ({ inBuf, refBuf, 64 }));
    ASSERT_EQ (YdspProcessResult::ok, hostGraph.process ({ inBuf, optBuf, 64 }));

    for (size_t i = 0; i < 64; ++i)
        EXPECT_NEAR (refOut[i], optOut[i], 2.0e-5f) << "sample=" << i;
}

TEST_F (YdspRuntimeOptimizationTests, EliminatesDeadWriteOnlyPrivateStateArrayStoresAfterForwarding)
{
    const auto source = R"YDSP(
        processor P {
            input stream in0, in1, in2, in3;
            output stream outL, outR;
            state float gain[4] = { -6.0, -3.0, -9.0, 0.0 };
            state float pan[4] = { 0.0, 0.25, 0.75, 1.0 };
            state float xs[4];
            process {
                xs[0] = in0; xs[1] = in1; xs[2] = in2; xs[3] = in3;
                float l = 0.0;
                float r = 0.0;
                for i in 0..4 {
                    let x = xs[i] * pow (10.0, gain[i] / 20.0);
                    l = l + x * cos (pan[i] * pi * 0.5);
                    r = r + x * sin (pan[i] * pi * 0.5);
                }
                outL = l;
                outR = r;
            }
        }
        graph G {
            input stream a, b, c, d;
            output stream l, r;
            node p = P;
            connection { a -> p.in0; b -> p.in1; c -> p.in2; d -> p.in3; p.outL -> l; p.outR -> r; }
        }
    )YDSP";

    YdspDiagnostics diagnostics;
    YdspLexer lexer (source, diagnostics);
    YdspParser parser (lexer.tokenize(), diagnostics);
    auto program = parser.parseProgram();
    ASSERT_NE (nullptr, program);
    YdspSemanticAnalyzer analyzer (diagnostics);
    auto analyzed = analyzer.analyze (std::move (program));
    ASSERT_NE (nullptr, analyzed);
    YdspOptimizer optimizer (diagnostics);
    optimizer.setVectorWidth (4);
    optimizer.setVectorizationEnabled (true);
    optimizer.setUnrollingEnabled (true);
    optimizer.setFastMath (true);
    optimizer.setContractionEnabled (true);
    auto ir = optimizer.build (*analyzed);
    ASSERT_NE (nullptr, ir);
    ASSERT_FALSE (diagnostics.hasErrors()) << diagnostics.toString();

    const auto& fn = *ir->kernels[0];
    for (const auto& block : fn.blocks)
        for (const auto& inst : block.insts)
        {
            EXPECT_NE (YdspIrOp::storeStateArrayF, inst.op);
            EXPECT_NE (YdspIrOp::loadStateArrayF, inst.op);
        }
}

