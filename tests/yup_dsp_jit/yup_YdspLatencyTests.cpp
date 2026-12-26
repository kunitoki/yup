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
#include <vector>

namespace yup::test
{

namespace
{

constexpr int latencyOversamplerDelay = 16;

constexpr const char* latencyProcessors =
    "processor Ident { input stream in; output stream out; process { out = in; } }\n"
    "processor Diff { input stream a; input stream b; output stream out; process { out = a - b; } }\n";

std::unique_ptr<YdspAudioGraph> latencyCompile (StringRef body, YdspCompiler& compiler)
{
    auto result = compiler.compile (String (latencyProcessors) + body);
    EXPECT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();

    if (! result.wasOk())
        return {};

    return std::move (result).getValue();
}

String latencyCompileError (StringRef body)
{
    YdspCompiler compiler;
    auto result = compiler.compile (String (latencyProcessors) + body);

    EXPECT_FALSE (result.wasOk());

    return compiler.getDiagnostics().toString();
}

std::vector<float> latencySine (int size, double frequency, double sampleRate)
{
    std::vector<float> data (static_cast<size_t> (size));

    for (int i = 0; i < size; ++i)
        data[static_cast<size_t> (i)] = static_cast<float> (std::sin (2.0 * 3.14159265358979323846 * frequency * static_cast<double> (i) / sampleRate));

    return data;
}

double latencyRms (const float* data, int count)
{
    double sum = 0.0;

    for (int i = 0; i < count; ++i)
        sum += static_cast<double> (data[i]) * static_cast<double> (data[i]);

    return std::sqrt (sum / static_cast<double> (count));
}

std::vector<std::vector<float>> latencyRunBlocks (YdspAudioGraph& graph,
                                                  const std::vector<float>& input,
                                                  int blockSize,
                                                  int blockCount,
                                                  int numOutputs)
{
    std::vector<std::vector<float>> outputs (static_cast<size_t> (numOutputs),
                                             std::vector<float> (static_cast<size_t> (blockSize), 0.0f));

    for (int block = 0; block < blockCount; ++block)
    {
        const auto offset = static_cast<size_t> (block * blockSize);

        std::vector<YdspInputBuffer> inputs {
            YdspInputBuffer (Span<const float> (input.data() + offset, static_cast<size_t> (blockSize)))
        };

        std::vector<YdspOutputBuffer> outputBuffers;
        for (auto& channel : outputs)
            outputBuffers.emplace_back (Span<float> (channel.data(), channel.size()));

        graph.process (yup::YdspProcessRequest { inputs, outputBuffers, blockSize });
    }

    return outputs;
}

std::vector<std::vector<float>> latencyRunOnce (YdspAudioGraph& graph, const std::vector<float>& input, int numOutputs)
{
    return latencyRunBlocks (graph, input, static_cast<int> (input.size()), 1, numOutputs);
}

bool latencyGraphHasFusedKernel (const YdspAudioGraph& graph)
{
    for (const auto& kernel : graph.getExecutionReport().getKernels())
        if (kernel.name.startsWith ("fused("))
            return true;

    return false;
}

} // namespace

//==============================================================================

TEST (YdspLatencyTests, CancelsAnOversampledBranchAgainstADryOne)
{
    YdspCompiler compiler;

    auto graphOwner = latencyCompile (R"YDSP(
        graph G {
            input stream x;
            output stream y;
            node os = Ident * 4;
            node mix = Diff;
            connection { x -> mix.a; x -> os.in; os.out -> mix.b; mix.out -> y; }
        }
    )YDSP",
                                 compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    EXPECT_EQ (latencyOversamplerDelay, graph.getLatencySamples());

    constexpr int blockSize = 256;
    constexpr int blockCount = 8;
    constexpr double sampleRate = 48000.0;

    graph.prepare (sampleRate, blockSize);

    const auto input = latencySine (blockSize * blockCount, 200.0, sampleRate);
    const auto out = latencyRunBlocks (graph, input, blockSize, blockCount, 1);

    const auto residual = latencyRms (out[0].data(), blockSize);
    const auto reference = latencyRms (input.data() + blockSize * (blockCount - 1), blockSize);

    ASSERT_GT (reference, 0.5); // the test would pass vacuously on silence
    EXPECT_LT (residual, reference * 0.05) << "residual RMS " << residual << " against input RMS " << reference;
}

TEST (YdspLatencyTests, AlignsAnImpulseAcrossTwoGraphOutputs)
{
    YdspCompiler compiler;

    auto graphOwner = latencyCompile (R"YDSP(
        graph G {
            input stream x;
            output stream left;
            output stream right;
            node os = Ident * 4;
            connection { x -> left; x -> os.in; os.out -> right; }
        }
    )YDSP",
                                 compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    EXPECT_EQ (latencyOversamplerDelay, graph.getLatencySamples());

    constexpr int blockSize = 64;
    graph.prepare (48000.0, blockSize);

    std::vector<float> impulse (static_cast<size_t> (blockSize), 0.0f);
    impulse[0] = 1.0f;

    const auto out = latencyRunOnce (graph, impulse, 2);

    const auto peakIndex = [] (const std::vector<float>& data)
    {
        int best = 0;

        for (size_t i = 1; i < data.size(); ++i)
            if (std::fabs (data[i]) > std::fabs (data[static_cast<size_t> (best)]))
                best = static_cast<int> (i);

        return best;
    };

    EXPECT_EQ (latencyOversamplerDelay, peakIndex (out[0]));
    EXPECT_EQ (latencyOversamplerDelay, peakIndex (out[1]));
}

TEST (YdspLatencyTests, AlignsGeneratedImpulsesWithADryInputAtBothRates)
{
    YdspCompiler compiler;
    auto graph = latencyCompile (R"YDSP(
        processor Pulse {
            output stream out;
            state float value;
            init { value = 1.0; }
            process { out = value; value = 0.0; }
        }
        graph G {
            input stream x;
            output stream dry, fast, slow;
            node up = Pulse * 4;
            node down = Pulse / 4;
            connection { x -> dry; up.out -> fast; down.out -> slow; }
        }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph);
    constexpr int latency = ydspOversamplerSincRadius * 4 + 3;
    EXPECT_EQ (latency, graph->getLatencySamples());
    ASSERT_TRUE (graph->prepare (48000.0, 128).wasOk());

    std::vector<float> impulse (128, 0.0f);
    impulse[0] = 1.0f;
    for (const auto& channel : latencyRunOnce (*graph, impulse, 3))
    {
        const auto peak = std::max_element (channel.begin(), channel.end());
        EXPECT_GT (*peak, 0.0f);
        EXPECT_EQ (latency, peak - channel.begin());
    }
}

//==============================================================================

TEST (YdspLatencyTests, PreservesAHaasSkewAndReportsNoLatency)
{
    YdspCompiler compiler;

    auto graphOwner = latencyCompile (R"YDSP(
        graph G {
            input stream x;
            output stream left;
            output stream right;
            node g = Ident;
            connection { x -> g.in; g.out -> left; g.out -> [400] -> right; }
        }
    )YDSP",
                                 compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    EXPECT_EQ (0, graph.getLatencySamples());

    constexpr int blockSize = 512;
    graph.prepare (48000.0, blockSize);

    std::vector<float> ramp (static_cast<size_t> (blockSize));
    for (int i = 0; i < blockSize; ++i)
        ramp[static_cast<size_t> (i)] = static_cast<float> (i + 1) * 0.001f;

    const auto out = latencyRunOnce (graph, ramp, 2);

    for (int i = 0; i < blockSize; ++i)
    {
        EXPECT_NEAR (ramp[static_cast<size_t> (i)], out[0][static_cast<size_t> (i)], 1e-6f) << "left sample " << i;

        const auto expected = i >= 400 ? ramp[static_cast<size_t> (i - 400)] : 0.0f;
        EXPECT_NEAR (expected, out[1][static_cast<size_t> (i)], 1e-6f) << "right sample " << i;
    }
}

TEST (YdspLatencyTests, ADelayEffectReportsNoLatency)
{
    YdspCompiler compiler;

    auto graphOwner = latencyCompile (R"YDSP(
        processor Echo {
            input stream in;
            output stream out;
            process { out = in + 0.5 * (in @ 400); }
        }
        graph G {
            input stream x;
            output stream y;
            node e = Echo;
            connection { x -> e.in; e.out -> y; }
        }
    )YDSP",
                                 compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    EXPECT_EQ (0, graph.getLatencySamples());
}

TEST (YdspLatencyTests, APlainChainReportsNoLatency)
{
    YdspCompiler compiler;

    auto graphOwner = latencyCompile (R"YDSP(
        graph G {
            input stream x;
            output stream y;
            node a = Ident;
            node b = Ident;
            connection { x -> a.in; a.out -> b.in; b.out -> y; }
        }
    )YDSP",
                                 compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    EXPECT_EQ (0, graph.getLatencySamples());
}

//==============================================================================

TEST (YdspLatencyTests, ReportsADeclaredProcessorLatency)
{
    YdspCompiler compiler;

    auto graphOwner = latencyCompile (R"YDSP(
        processor Slow [[ latency: 64 ]] {
            input stream in;
            output stream out;
            process { out = in; }
        }
        graph G {
            input stream x;
            output stream y;
            node s = Slow;
            connection { x -> s.in; s.out -> y; }
        }
    )YDSP",
                                 compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    EXPECT_EQ (64, graph.getLatencySamples());
}

TEST (YdspLatencyTests, CompensatesAnInlineProcessorInTheAlgebraForm)
{
    YdspCompiler compiler;

    auto graphOwner = latencyCompile (R"YDSP(
        processor Look [[ latency: 8 ]] {
            input stream in;
            output stream out;
            process { out = in @ 8; }
        }
        graph G {
            input stream x;
            output stream y;
            process = x <: (Look, _) :> y;
        }
    )YDSP",
                                 compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    EXPECT_EQ (8, graph.getLatencySamples());

    graph.prepare (48000.0, 16);

    std::vector<float> impulse (16, 0.0f);
    impulse[0] = 1.0f;

    const auto out = latencyRunOnce (graph, impulse, 1);

    for (size_t i = 0; i < impulse.size(); ++i)
        EXPECT_EQ (i == 8 ? 2.0f : 0.0f, out[0][i]) << "sample " << i;
}

TEST (YdspLatencyTests, DividesADeclaredLatencyByTheOversamplingFactor)
{
    YdspCompiler compiler;

    auto graphOwner = latencyCompile (R"YDSP(
        processor Slow [[ latency: 64 ]] {
            input stream in;
            output stream out;
            process { out = in; }
        }
        graph G {
            input stream x;
            output stream y;
            node s = Slow * 4;
            connection { x -> s.in; s.out -> y; }
        }
    )YDSP",
                                 compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    EXPECT_EQ (latencyOversamplerDelay + 64 / 4, graph.getLatencySamples());
}

TEST (YdspLatencyTests, RejectsADeclaredLatencyThatTheFactorDoesNotDivide)
{
    const auto errors = latencyCompileError (R"YDSP(
        processor Slow [[ latency: 65 ]] {
            input stream in;
            output stream out;
            process { out = in; }
        }
        graph G {
            input stream x;
            output stream y;
            node s = Slow * 4;
            connection { x -> s.in; s.out -> y; }
        }
    )YDSP");

    EXPECT_TRUE (errors.contains ("[[ latency: 65 ]]"));
    EXPECT_TRUE (errors.contains ("not divisible by this instance's oversampling factor of 4"));
}

TEST (YdspLatencyTests, RejectsAnUnknownProcessorAnnotation)
{
    const auto errors = latencyCompileError (R"YDSP(
        processor Slow [[ lateness: 64 ]] {
            input stream in;
            output stream out;
            process { out = in; }
        }
        graph G {
            input stream x;
            output stream y;
            node s = Slow;
            connection { x -> s.in; s.out -> y; }
        }
    )YDSP");

    EXPECT_TRUE (errors.contains ("Unknown processor annotation 'lateness'"));
}

TEST (YdspLatencyTests, RejectsANonIntegerDeclaredLatency)
{
    const auto errors = latencyCompileError (R"YDSP(
        processor Slow [[ latency: "soon" ]] {
            input stream in;
            output stream out;
            process { out = in; }
        }
        graph G {
            input stream x;
            output stream y;
            node s = Slow;
            connection { x -> s.in; s.out -> y; }
        }
    )YDSP");

    EXPECT_TRUE (errors.contains ("must be a non-negative integer number of samples"));
}

//==============================================================================

TEST (YdspLatencyTests, SumsDeclaredLatencyAcrossAFusedChainAndStillFuses)
{
    YdspCompiler compiler;

    auto graphOwner = latencyCompile (R"YDSP(
        processor Stage [[ latency: 8 ]] {
            input stream in;
            output stream out;
            input parameter float g = 1.0;
            process { out = in * g; }
        }
        graph G {
            input stream x;
            output stream y;
            node a = Stage (g = 1.0);
            node b = Stage (g = 1.0);
            node c = Stage (g = 1.0);
            connection { x -> a.in; a.out -> b.in; b.out -> c.in; c.out -> y; }
        }
    )YDSP",
                                 compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    EXPECT_EQ (24, graph.getLatencySamples());
    EXPECT_TRUE (latencyGraphHasFusedKernel (graph)) << "the chain stopped fusing";
}

//==============================================================================

TEST (YdspLatencyTests, CompensatesEachBranchOfAThreeWaySplitToTheLongest)
{
    YdspCompiler compiler;

    auto graphOwner = latencyCompile (R"YDSP(
        graph G {
            input stream x;
            output stream y;
            node one = Ident * 4;
            node two = Ident * 4;
            connection { x -> y; x -> one.in; one.out -> y; one.out -> two.in; two.out -> y; }
        }
    )YDSP",
                                 compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    EXPECT_EQ (2 * latencyOversamplerDelay, graph.getLatencySamples());

    constexpr int blockSize = 256;
    graph.prepare (48000.0, blockSize);

    std::vector<float> impulse (static_cast<size_t> (blockSize), 0.0f);
    impulse[0] = 1.0f;

    const auto out = latencyRunOnce (graph, impulse, 1);

    int peak = 0;

    for (int i = 1; i < blockSize; ++i)
        if (std::fabs (out[0][static_cast<size_t> (i)]) > std::fabs (out[0][static_cast<size_t> (peak)]))
            peak = i;

    EXPECT_EQ (2 * latencyOversamplerDelay, peak);
    EXPECT_GT (out[0][static_cast<size_t> (peak)], 2.0f);
}

TEST (YdspLatencyTests, AccumulatesOversamplingAndDeclaredLatencyInSeries)
{
    YdspCompiler compiler;

    auto graphOwner = latencyCompile (R"YDSP(
        processor Look [[ latency: 32 ]] {
            input stream in;
            output stream out;
            process { out = in @ 32; }
        }
        graph G {
            input stream x;
            output stream y;
            node os = Ident * 4;
            node look = Look;
            connection { x -> y; x -> os.in; os.out -> look.in; look.out -> y; }
        }
    )YDSP",
                                 compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    EXPECT_EQ (latencyOversamplerDelay + 32, graph.getLatencySamples());

    constexpr int blockSize = 256;
    graph.prepare (48000.0, blockSize);

    std::vector<float> impulse (static_cast<size_t> (blockSize), 0.0f);
    impulse[0] = 1.0f;

    const auto out = latencyRunOnce (graph, impulse, 1);

    int peak = 0;

    for (int i = 1; i < blockSize; ++i)
        if (std::fabs (out[0][static_cast<size_t> (i)]) > std::fabs (out[0][static_cast<size_t> (peak)]))
            peak = i;

    EXPECT_EQ (latencyOversamplerDelay + 32, peak);
    EXPECT_GT (out[0][static_cast<size_t> (peak)], 1.5f);
}

//==============================================================================

TEST (YdspLatencyTests, UndersampledNodePassesLowFrequencyContentThrough)
{
    YdspCompiler compiler;

    auto graphOwner = latencyCompile (R"YDSP(
        graph G {
            input stream x;
            output stream y;
            node slow = Ident / 4;
            connection { x -> slow.in; slow.out -> y; }
        }
    )YDSP",
                                 compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;

    const auto expectedLatency = latencyOversamplerDelay * 4 + 3;
    EXPECT_EQ (expectedLatency, graph.getLatencySamples());

    constexpr int blockSize = 256;
    constexpr int blockCount = 8;
    constexpr double sampleRate = 48000.0;

    graph.prepare (sampleRate, blockSize);

    const auto input = latencySine (blockSize * blockCount, 300.0, sampleRate);
    const auto out = latencyRunBlocks (graph, input, blockSize, blockCount, 1);

    const auto* expected = input.data() + blockSize * (blockCount - 1) - expectedLatency;

    double error = 0.0;
    double reference = 0.0;

    for (int i = 0; i < blockSize; ++i)
    {
        const auto diff = static_cast<double> (out[0][static_cast<size_t> (i)]) - static_cast<double> (expected[i]);
        error += diff * diff;
        reference += static_cast<double> (expected[i]) * static_cast<double> (expected[i]);
    }

    ASSERT_GT (reference, 1.0); // not vacuously passing on silence
    EXPECT_LT (std::sqrt (error / reference), 0.1) << "decimated round trip did not reproduce the input";
}

TEST (YdspLatencyTests, UndersampledNodeSurvivesABlockSizeThatIsNotAMultipleOfTheFactor)
{
    YdspCompiler compiler;

    auto graphOwner = latencyCompile (R"YDSP(
        graph G {
            input stream x;
            output stream y;
            node slow = Ident / 4;
            connection { x -> slow.in; slow.out -> y; }
        }
    )YDSP",
                                 compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;

    constexpr int blockSize = 100; // deliberately not a multiple of 4
    constexpr int blockCount = 16;
    constexpr double sampleRate = 48000.0;

    graph.prepare (sampleRate, blockSize);

    const auto input = latencySine (blockSize * blockCount, 200.0, sampleRate);
    const auto out = latencyRunBlocks (graph, input, blockSize, blockCount, 1);

    for (int i = 1; i < blockSize; ++i)
    {
        const auto sample = out[0][static_cast<size_t> (i)];
        ASSERT_TRUE (std::isfinite (sample)) << "sample " << i;
        EXPECT_LT (std::fabs (sample - out[0][static_cast<size_t> (i - 1)]), 0.2f) << "discontinuity at sample " << i;
    }
}

TEST (YdspLatencyTests, CompensatesAnUndersampledBranchAgainstADryOne)
{
    YdspCompiler compiler;

    auto graphOwner = latencyCompile (R"YDSP(
        graph G {
            input stream x;
            output stream y;
            node slow = Ident / 2;
            node mix = Diff;
            connection { x -> mix.a; x -> slow.in; slow.out -> mix.b; mix.out -> y; }
        }
    )YDSP",
                                 compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    EXPECT_EQ (latencyOversamplerDelay * 2 + 1, graph.getLatencySamples());

    constexpr int blockSize = 256;
    constexpr int blockCount = 8;
    constexpr double sampleRate = 48000.0;

    graph.prepare (sampleRate, blockSize);

    const auto input = latencySine (blockSize * blockCount, 200.0, sampleRate);
    const auto out = latencyRunBlocks (graph, input, blockSize, blockCount, 1);

    const auto residual = latencyRms (out[0].data(), blockSize);
    const auto reference = latencyRms (input.data() + blockSize * (blockCount - 1), blockSize);

    ASSERT_GT (reference, 0.5);
    EXPECT_LT (residual, reference * 0.15) << "residual RMS " << residual << " against input RMS " << reference;
}

TEST (YdspLatencyTests, UndersampledStereoNodeKeepsEachChannelOnItsOwnSignal)
{
    YdspCompiler compiler;

    auto graphOwner = latencyCompile (R"YDSP(
        processor Pair { input stream a; input stream b; output stream c; output stream d; process { c = a; d = b; } }
        graph G {
            input stream l;
            input stream r;
            output stream yl;
            output stream yr;
            node slow = Pair / 4;
            connection { l -> slow.a; r -> slow.b; slow.c -> yl; slow.d -> yr; }
        }
    )YDSP",
                                 compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;

    const auto expectedLatency = latencyOversamplerDelay * 4 + 3;
    ASSERT_EQ (expectedLatency, graph.getLatencySamples());

    constexpr int blockSize = 250; // not a multiple of 4, so the decimated block size varies
    constexpr int blockCount = 8;
    constexpr double sampleRate = 48000.0;

    graph.prepare (sampleRate, blockSize);

    const std::vector<std::vector<float>> inputs {
        latencySine (blockSize * blockCount, 300.0, sampleRate),
        latencySine (blockSize * blockCount, 700.0, sampleRate)
    };

    std::vector<std::vector<float>> outputs (2, std::vector<float> (static_cast<size_t> (blockSize), 0.0f));

    for (int block = 0; block < blockCount; ++block)
    {
        const auto offset = static_cast<size_t> (block * blockSize);

        std::vector<YdspInputBuffer> inputBuffers;
        for (const auto& channel : inputs)
            inputBuffers.emplace_back (Span<const float> (channel.data() + offset, static_cast<size_t> (blockSize)));

        std::vector<YdspOutputBuffer> outputBuffers;
        for (auto& channel : outputs)
            outputBuffers.emplace_back (Span<float> (channel.data(), channel.size()));

        graph.process (YdspProcessRequest { inputBuffers, outputBuffers, blockSize });
    }

    for (size_t ch = 0; ch < inputs.size(); ++ch)
    {
        const auto* expected = inputs[ch].data() + blockSize * (blockCount - 1) - expectedLatency;

        double error = 0.0;
        double reference = 0.0;

        for (int i = 0; i < blockSize; ++i)
        {
            const auto diff = static_cast<double> (outputs[ch][static_cast<size_t> (i)]) - static_cast<double> (expected[i]);
            error += diff * diff;
            reference += static_cast<double> (expected[i]) * static_cast<double> (expected[i]);
        }

        ASSERT_GT (reference, 1.0) << "channel " << ch;
        EXPECT_LT (std::sqrt (error / reference), 0.1) << "channel " << ch << " did not reproduce its own input";
    }
}

TEST (YdspLatencyTests, ARateChangedKernelReportsItsOwnSampleRate)
{
    YdspCompiler compiler;

    auto graphOwner = latencyCompile (R"YDSP(
        processor Report { input stream in; output stream out; process { out = sampleRate; } }
        graph G {
            input stream x;
            output stream fast;
            output stream slow;
            node up = Report * 4;
            node down = Report / 4;
            connection { x -> up.in; x -> down.in; up.out -> fast; down.out -> slow; }
        }
    )YDSP",
                                 compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;

    constexpr int blockSize = 128;
    constexpr double sampleRate = 48000.0;

    graph.prepare (sampleRate, blockSize);

    const std::vector<float> input (static_cast<size_t> (blockSize), 0.0f);

    const auto out = latencyRunBlocks (graph, std::vector<float> (static_cast<size_t> (blockSize * 6), 0.0f), blockSize, 6, 2);

    EXPECT_NEAR (sampleRate * 4.0, out[0][static_cast<size_t> (blockSize - 1)], sampleRate * 0.02)
        << "an oversampled kernel should see 4x the graph rate";

    EXPECT_NEAR (sampleRate / 4.0, out[1][static_cast<size_t> (blockSize - 1)], sampleRate * 0.02)
        << "an undersampled kernel should see a quarter of the graph rate";
}

TEST (YdspLatencyTests, RateChangedEventsUseHostFramesAndKeepEmissionOrderAcrossSplits)
{
    for (const int factor : { 2, 4, 8 })
    {
        for (const bool fast : { false, true })
        {
            YdspCompiler compiler;
            const auto source = String (R"YDSP(
                processor Clock {
                    input event midi;
                    output event notes;
                    state float rate;
                    state float pitch;
                    state int tick;
                    init { rate = sampleRate; }
                    event midi (e: programChange) {
                        pitch = float (e.program);
                        emit noteOn (pitch: rate == sampleRate ? pitch : 0.0, velocity: 1.0) -> notes;
                    }
                    process {
                        emit noteOn (pitch: pitch + float (hostTimeInSamples) + float (tick), velocity: 1.0) -> notes;
                        tick = tick + 1;
                    }
                }
                graph G {
                    input event midi;
                    output event notes;
                    node clock = Clock
            )YDSP") + (fast ? "* " : "/ ") + String (factor) + "; connection { midi -> clock.midi; clock.notes -> notes; } }";
            auto graph = latencyCompile (source, compiler);
            ASSERT_NE (nullptr, graph);
            ASSERT_TRUE (graph->prepare (48000.0, 12, 32, 32, 128).wasOk());

            using Event = std::pair<int, int>;
            const Event changes[] { { 1, 10 }, { 1, 11 }, { 3, 12 }, { 8, 13 } };
            std::vector<Event> expected;
            int pitch = 0, tick = 0;
            for (int frame = 0; frame < 12; ++frame)
            {
                for (const auto& change : changes)
                    if (change.first == frame)
                    {
                        expected.push_back (change);
                        pitch = change.second;
                    }

                const auto count = fast ? factor : (frame + 1) % factor == 0 ? 1 : 0;
                for (int i = 0; i < count; ++i)
                    expected.emplace_back (frame, pitch + frame + tick++);
            }

            for (const int blockSize : { 12, 5, 1 })
            {
                graph->reset();
                std::vector<Event> actual;
                for (int start = 0; start < 12; start += blockSize)
                {
                    const auto length = std::min (blockSize, 12 - start);
                    MidiBuffer input, output;
                    for (const auto& [frame, value] : changes)
                        if (frame >= start && frame < start + length)
                            input.addEvent (MidiMessage::programChange (1, value), frame - start);

                    const MidiBuffer* events[] { &input };
                    AudioPlayHead::PositionInfo position;
                    position.setTimeInSamples (start);
                    position.setIsPlaying (true);
                    YdspProcessRequest request { {}, {}, length, events, {}, &output };
                    request.transport = &position;
                    ASSERT_EQ (YdspProcessResult::ok, graph->process (request));
                    for (const auto metadata : output)
                        actual.emplace_back (start + metadata.samplePosition, metadata.getMessage().getNoteNumber());
                }
                EXPECT_EQ (expected, actual) << "factor " << factor << ", fast " << fast << ", block " << blockSize;
            }
        }
    }
}

TEST (YdspLatencyTests, RateChangedAudioRetainsPartialGroupsAcrossHandlerAndHostSplits)
{
    YdspCompiler compiler;
    auto graph = latencyCompile (R"YDSP(
        processor Gain {
            input event midi;
            input stream in;
            output stream out;
            state float gain;
            event midi (e: programChange) { gain = float (e.program) * sampleRate / 6000.0; }
            process { out = gain * in; }
        }
        graph G {
            input event midi;
            input stream x;
            output stream y;
            node g = Gain / 8;
            connection { midi -> g.midi; x -> g.in; g.out -> y; }
        }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph);
    constexpr int size = 512;
    ASSERT_TRUE (graph->prepare (48000.0, size).wasOk());
    constexpr int silence = 403;
    const std::vector<float> input (size, 1.0f);
    std::vector<float> reference (size), split (size);
    for (const int blockSize : { size, 1 })
    {
        graph->reset();
        auto& output = blockSize == size ? reference : split;
        for (int start = 0; start < size; start += blockSize)
        {
            MidiBuffer midi;
            for (const int frame : { 1, 2, 4, 7 })
                if (frame >= start && frame < start + blockSize)
                    midi.addEvent (MidiMessage::programChange (1, frame), frame - start);

            if (silence >= start && silence < start + blockSize)
                midi.addEvent (MidiMessage::allSoundOff (1), silence - start);

            const MidiBuffer* events[] { &midi };
            const YdspInputBuffer in[] { Span<const float> (input.data(), static_cast<size_t> (blockSize)) };
            YdspOutputBuffer out[] { Span<float> (output.data() + start, static_cast<size_t> (blockSize)) };
            ASSERT_EQ (YdspProcessResult::ok, graph->process ({ in, out, blockSize, events }));
        }
    }
    EXPECT_NEAR (7.0f, reference[silence - 1], 0.02f);
    EXPECT_EQ (0.0f, reference[silence]);
    EXPECT_EQ (reference, split);
}

TEST (YdspLatencyTests, RateChangedOutputReadsStartFromSilenceOnEveryBlock)
{
    YdspCompiler compiler;
    auto graph = latencyCompile (R"YDSP(
        processor Add { input stream in; output stream out; process { out = out + in; } }
        graph G {
            input stream x;
            output stream fast, slow;
            node up = Add * 2;
            node down = Add / 2;
            connection { x -> up.in; x -> down.in; up.out -> fast; down.out -> slow; }
        }
    )YDSP", compiler);
    ASSERT_NE (nullptr, graph);
    ASSERT_TRUE (graph->prepare (48000.0, 128).wasOk());
    const std::vector<float> input (3 * 128, 1.0f);
    for (const auto& channel : latencyRunBlocks (*graph, input, 128, 3, 2))
        EXPECT_NEAR (1.0f, channel.back(), 0.01f);
}

TEST (YdspLatencyTests, RateChangedVoicesSilenceUnwrittenSamplesAfterReleaseAndAllSoundOff)
{
    const String source = R"YDSP(
        processor Voice {
            input event midi;
            input stream in;
            output stream out;
            state int active;
            event midi (e: noteOn) { active = 1; }
            event midi (e: noteOff) { active = 0; }
            process block {
                for i in 0..blockSize {
                    if (active != 0) { out[i] = in[i]; }
                }
            }
        }
        graph G {
            input event midi;
            input stream x;
            output stream y;
            node v = Voice[2] / 4;
            connection { midi -> v.midi; x -> v.in; v.out -> y; }
        }
    )YDSP";

    for (const auto* rate : { "/ 4", "* 4" })
    {
        SCOPED_TRACE (rate);
        YdspCompiler compiler;
        auto graph = latencyCompile (source.replace ("/ 4", rate), compiler);
        ASSERT_NE (nullptr, graph);
        constexpr int size = 512;
        ASSERT_TRUE (graph->prepare (48000.0, size).wasOk());
        MidiBuffer midi;
        midi.addEvent (MidiMessage::noteOn (1, 60, 1.0f), 0);
        midi.addEvent (MidiMessage::noteOff (1, 60), 128);
        midi.addEvent (MidiMessage::noteOn (1, 64, 1.0f), 256);
        midi.addEvent (MidiMessage::allSoundOff (1), 387);

        const MidiBuffer* events[] { &midi };
        const std::vector<float> input (size, 1.0f);
        float output[size] {};
        const YdspInputBuffer in[] { Span<const float> (input.data(), input.size()) };
        YdspOutputBuffer out[] { Span<float> (output) };
        ASSERT_EQ (YdspProcessResult::ok, graph->process ({ in, out, size, events }));
        EXPECT_NEAR (1.0f, output[127], 0.01f);
        EXPECT_EQ (0.0f, output[255]);
        EXPECT_NEAR (1.0f, output[386], 0.01f);
        for (int i = 387; i < size; ++i)
            ASSERT_EQ (0.0f, output[i]) << "frame " << i;
    }
}

TEST (YdspLatencyTests, RejectsAnUnsupportedOversamplingFactor)
{
    const auto errors = latencyCompileError (R"YDSP(
        graph G {
            input stream x;
            output stream y;
            node fast = Ident * 3;
            connection { x -> fast.in; fast.out -> y; }
        }
    )YDSP");

    EXPECT_TRUE (errors.contains ("oversampling (*N) supports a factor of 2, 4 or 8"));
}

TEST (YdspLatencyTests, RejectsLatencyThatOverflowsAfterRateConversion)
{
    const auto errors = latencyCompileError (R"YDSP(
        processor Control [[ latency: 300000000 ]] {
            output stream out;
            process { out = 0.0; }
        }
        graph G {
            output stream y;
            node slow = Control / 8;
            connection { slow.out -> y; }
        }
    )YDSP");

    EXPECT_TRUE (errors.contains ("exceeds the graph-rate latency range"));
}

TEST (YdspLatencyTests, RejectsAnUnsupportedUndersamplingFactor)
{
    const auto errors = latencyCompileError (R"YDSP(
        graph G {
            input stream x;
            output stream y;
            node slow = Ident / 3;
            connection { x -> slow.in; slow.out -> y; }
        }
    )YDSP");

    EXPECT_TRUE (errors.contains ("undersampling (/N) supports a factor of 2, 4 or 8"));
}

TEST (YdspLatencyTests, LeavesAPlainFanInUncompensated)
{
    YdspCompiler compiler;

    auto graphOwner = latencyCompile (R"YDSP(
        graph G {
            input stream x;
            output stream y;
            node a = Ident;
            node b = Ident;
            connection { x -> a.in; x -> b.in; a.out -> y; b.out -> y; }
        }
    )YDSP",
                                 compiler);

    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    EXPECT_EQ (0, graph.getLatencySamples());

    constexpr int blockSize = 8;
    graph.prepare (48000.0, blockSize);

    std::vector<float> input { 1.0f, 2.0f, -0.5f, 0.25f, 4.0f, 0.0f, -3.0f, 1.5f };
    const auto out = latencyRunOnce (graph, input, 1);

    for (size_t i = 0; i < input.size(); ++i)
        EXPECT_NEAR (input[i] * 2.0f, out[0][i], 1e-6f) << "sample " << i;
}

} // namespace yup::test
