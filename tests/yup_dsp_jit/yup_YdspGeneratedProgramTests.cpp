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
#include "yup_YdspTestPatches.h"
#include "yup_YdspAllocationCounter.h"
#include <algorithm>
#include <chrono>
#include <iostream>
#include <limits>

// The example patches as generated programs: tests/CMakeLists.txt generates them when building
#if __has_include("YdspGeneratedPatches.h")
#include "YdspGeneratedPatches.h"
#include "YdspConvolutionPatch.h"
#include "YdspDelayBank.h"
#include "YdspDelayBankStrict.h"
#include "YdspFftPatch.h"
#include "YdspInverseFftPatch.h"
#include "YdspNeuralPatch.h"
#include "YdspPowerPatch.h"
#include "YdspRateFeedback.h"
#include "YdspSamplerPatch.h"
#include "YdspTestPatch.h"
#include "YdspTransportPatch.h"
#include "YdspVoiceSteps.h"
#if __has_include("YdspAvx2Voices.h")
#include "YdspAvx2Gain.h"
#include "YdspAvx2Voices.h"
#endif

using namespace yup;

class YdspGeneratedProgramTests : public ::testing::Test
{
protected:
    static constexpr int blockSize = 128;
    static constexpr int numBlocks = 24;

    static void checkGeneratedGain (const YdspPatch& program);

    using Samples = std::variant<std::vector<float>, std::vector<double>, std::vector<int32_t>, std::vector<int64_t>>;

    // What a generated program is optimized for: four lanes, on every target.
    static YdspCompileOptions referenceOptions (bool fastMath)
    {
        YdspCompileOptions options;
        options.fastMath = fastMath;
        options.targetPolicy = YdspTargetPolicy::baseline;
#if YUP_ARM
        options.baselineTarget = YdspNativeTarget::asimd;
#else
        options.baselineTarget = YdspNativeTarget::sse2;
#endif
        return options;
    }

    // A generated program is always optimized for a fused multiply-add. The JIT only has one at four lanes on
    // ARM, so that is where a fast math patch gives the same samples: elsewhere the two round differently.
    static bool fastMathMatchesTheJit()
    {
#if YUP_ARM
        return true;
#else
        return false;
#endif
    }

    static Samples makeSamples (YdspElementType type)
    {
        switch (type)
        {
            case YdspElementType::float64:
                return std::vector<double> (static_cast<size_t> (blockSize));

            case YdspElementType::int64:
                return std::vector<int64_t> (static_cast<size_t> (blockSize));

            case YdspElementType::int32:
            case YdspElementType::boolean:
                return std::vector<int32_t> (static_cast<size_t> (blockSize));

            case YdspElementType::float32:
                break;
        }

        return std::vector<float> (static_cast<size_t> (blockSize));
    }

    struct Noise
    {
        float next() noexcept
        {
            state = state * 1664525u + 1013904223u;
            return static_cast<float> ((state >> 8) & 0xffffu) / 32768.0f - 1.0f;
        }

        uint32_t state = 0x12345678u;
    };

    static void fill (Samples& samples, Noise& noise)
    {
        std::visit ([&] (auto& values)
        {
            using Value = typename std::decay_t<decltype (values)>::value_type;

            for (auto& value : values)
                value = std::is_floating_point_v<Value> ? static_cast<Value> (noise.next() * 0.5f) : static_cast<Value> (noise.next() * 100.0f);
        }, samples);
    }

    static void expectFastSamples (const Samples& expected, const Samples& actual)
    {
        ASSERT_EQ (expected.index(), actual.index());
        std::visit ([&] (const auto& values)
        {
            const auto& others = std::get<std::decay_t<decltype (values)>> (actual);
            ASSERT_EQ (values.size(), others.size());

            if constexpr (std::is_integral_v<typename std::decay_t<decltype (values)>::value_type>)
            {
                EXPECT_EQ (values, others);
            }
            else
            {
                double energy = 0.0;
                double error = 0.0;
                double peak = 0.0;
                double peakError = 0.0;

                for (size_t i = 0; i < values.size(); ++i)
                {
                    const double sample = values[i];
                    const double delta = sample - others[i];
                    ASSERT_TRUE (std::isfinite (delta)) << "sample " << i;
                    energy += sample * sample;
                    error += delta * delta;
                    peak = std::max (peak, std::abs (sample));
                    peakError = std::max (peakError, std::abs (delta));
                }

                // Bound both sustained drift and isolated spikes, with an absolute floor near silence.
                EXPECT_LE (std::sqrt (error), 1.0e-3 * std::sqrt (energy) + 1.0e-5 * std::sqrt (static_cast<double> (values.size())));
                EXPECT_LE (peakError, 1.0e-2 * peak + 1.0e-5);
            }
        }, expected);
    }

    // Names the first sample two renderings disagree on, for the message of a failure
    static std::string describeDifference (const Samples& expected, const Samples& actual)
    {
        return std::visit ([&] (const auto& values) -> std::string
        {
            const auto& others = std::get<std::decay_t<decltype (values)>> (actual);

            for (size_t i = 0; i < values.size(); ++i)
                if (! (values[i] == others[i]))
                    return ("sample " + String (static_cast<int> (i)) + ": the JIT has " + String (static_cast<double> (values[i]), 9)
                            + ", the program " + String (static_cast<double> (others[i]), 9))
                        .toStdString();

            return "no sample";
        }, expected);
    }

    struct Rendering
    {
        explicit Rendering (std::unique_ptr<YdspAudioGraph> graphToRender)
            : owner (std::move (graphToRender))
            , graph (*owner)
        {
            for (int stream = 0; stream < graph.getInputStreamCount(); ++stream)
                inputs.push_back (makeSamples (graph.getInputStreamType (stream)));

            for (int stream = 0; stream < graph.getOutputStreamCount(); ++stream)
                outputs.push_back (makeSamples (graph.getOutputStreamType (stream)));
        }

        YdspProcessResult render (const MidiBuffer& events, int frames = blockSize)
        {
            std::vector<YdspInputBuffer> inputViews;
            std::vector<YdspOutputBuffer> outputViews;

            for (const auto& input : inputs)
                inputViews.push_back (std::visit ([] (const auto& values) -> YdspInputBuffer
                {
                    return Span<const typename std::decay_t<decltype (values)>::value_type> (values.data(), values.size());
                }, input));

            for (auto& output : outputs)
                outputViews.push_back (std::visit ([] (auto& values) -> YdspOutputBuffer
                {
                    return Span<typename std::decay_t<decltype (values)>::value_type> (values.data(), values.size());
                }, output));

            std::vector<const MidiBuffer*> eventInputs (static_cast<size_t> (graph.getEventInputCount()), &events);
            midiOut.clear();

            YdspProcessRequest request;
            request.numSamples = frames;
            request.midiOut = &midiOut;

            if (! inputViews.empty())
                request.inputs = Span<const YdspInputBuffer> (inputViews.data(), inputViews.size());

            if (! outputViews.empty())
                request.outputs = Span<YdspOutputBuffer> (outputViews.data(), outputViews.size());

            if (! eventInputs.empty())
                request.eventInputs = Span<const MidiBuffer*> (eventInputs.data(), eventInputs.size());

            return graph.process (request);
        }

        std::unique_ptr<YdspAudioGraph> owner;
        YdspAudioGraph& graph;
        std::vector<Samples> inputs;
        std::vector<Samples> outputs;
        MidiBuffer midiOut;
    };

    static MidiBuffer eventsOfBlock (int block)
    {
        MidiBuffer events;

        if (block == 0)
        {
            events.addEvent (MidiMessage::noteOn (1, 60, static_cast<uint8> (100)), 0);
            events.addEvent (MidiMessage::noteOn (1, 64, static_cast<uint8> (90)), 17);
            events.addEvent (MidiMessage::noteOn (1, 67, static_cast<uint8> (80)), 63);
        }
        else if (block == numBlocks / 2)
        {
            events.addEvent (MidiMessage::noteOff (1, 60), 5);
        }

        return events;
    }

    // Returns false when the two have not the same endpoints, which is what rendering them side by side needs
    static bool expectSameInterface (const YdspAudioGraph& generated, const YdspAudioGraph& reference)
    {
        EXPECT_EQ (reference.getInputStreamCount(), generated.getInputStreamCount());
        EXPECT_EQ (reference.getOutputStreamCount(), generated.getOutputStreamCount());
        EXPECT_EQ (reference.getEventInputCount(), generated.getEventInputCount());
        EXPECT_EQ (reference.getParameterCount(), generated.getParameterCount());
        EXPECT_EQ (reference.getOutputValueCount(), generated.getOutputValueCount());
        EXPECT_EQ (reference.getLatencySamples(), generated.getLatencySamples());

        if (reference.getInputStreamCount() != generated.getInputStreamCount()
            || reference.getOutputStreamCount() != generated.getOutputStreamCount()
            || reference.getEventInputCount() != generated.getEventInputCount()
            || reference.getParameterCount() != generated.getParameterCount()
            || reference.getOutputValueCount() != generated.getOutputValueCount())
            return false;

        for (int stream = 0; stream < reference.getInputStreamCount(); ++stream)
            EXPECT_EQ (reference.getInputStreamType (stream), generated.getInputStreamType (stream));

        for (int stream = 0; stream < reference.getOutputStreamCount(); ++stream)
            EXPECT_EQ (reference.getOutputStreamType (stream), generated.getOutputStreamType (stream));

        for (int input = 0; input < reference.getEventInputCount(); ++input)
            EXPECT_EQ (reference.getEventInputName (input), generated.getEventInputName (input));

        for (int slot = 0; slot < reference.getParameterCount(); ++slot)
        {
            const auto& expected = reference.getParameterInfo (slot);
            const auto& actual = generated.getParameterInfo (slot);

            EXPECT_EQ (expected.name, actual.name);
            EXPECT_EQ (expected.displayName, actual.displayName);
            EXPECT_EQ (expected.type, actual.type);
            EXPECT_EQ (expected.defaultValue, actual.defaultValue);
            EXPECT_EQ (expected.minValue, actual.minValue);
            EXPECT_EQ (expected.maxValue, actual.maxValue);
            EXPECT_EQ (expected.discreteValues, actual.discreteValues);
            EXPECT_EQ (expected.unit, actual.unit);
            EXPECT_EQ (reference.getParameterSlot (expected.name), generated.getParameterSlot (expected.name));
            EXPECT_EQ (reference.getParameterBySlot (slot), generated.getParameterBySlot (slot));
        }

        for (int slot = 0; slot < reference.getOutputValueCount(); ++slot)
            EXPECT_EQ (reference.getOutputValueName (slot), generated.getOutputValueName (slot));

        return true;
    }

    // Renders a program beside the JIT compilation of the patch it was generated from.
    static void expectSameAsJit (const YdspPatch& program, const char* patchName, bool fastMath)
    {
        const auto patchFile = yup::test::patches::exampleSynthsFolder().getChildFile (patchName);
        ASSERT_TRUE (patchFile.existsAsFile());

        YdspCompiler compiler;
        auto compiled = compiler.compile (patchFile.loadFileAsString(), referenceOptions (fastMath), patchFile.getFullPathName());
        ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();

        auto instantiated = program.instantiate();
        ASSERT_TRUE (instantiated.wasOk()) << instantiated.getErrorMessage();

        Rendering reference (std::move (compiled).getValue());
        Rendering generated (std::move (instantiated).getValue());

        if (! expectSameInterface (generated.graph, reference.graph))
            return;

        ASSERT_TRUE (reference.graph.prepare (48000.0, blockSize).wasOk());
        ASSERT_TRUE (generated.graph.prepare (48000.0, blockSize).wasOk());

        const bool isExact = ! fastMath || fastMathMatchesTheJit();
        Noise noise;

        for (int block = 0; block < numBlocks; ++block)
        {
            SCOPED_TRACE (block);
            for (auto& input : reference.inputs)
                fill (input, noise);

            generated.inputs = reference.inputs;

            const auto events = eventsOfBlock (block);
            ASSERT_EQ (YdspProcessResult::ok, reference.render (events));
            ASSERT_EQ (YdspProcessResult::ok, generated.render (events));

            for (size_t stream = 0; stream < reference.outputs.size(); ++stream)
            {
                SCOPED_TRACE (stream);
                if (isExact)
                    ASSERT_TRUE (reference.outputs[stream] == generated.outputs[stream])
                        << "output " << stream << " differs in block " << block << ", " << describeDifference (reference.outputs[stream], generated.outputs[stream]);
                else
                    expectFastSamples (reference.outputs[stream], generated.outputs[stream]);
            }

            ASSERT_TRUE (reference.midiOut.data == generated.midiOut.data) << "events differ in block " << block;

            for (int slot = 0; slot < reference.graph.getOutputValueCount(); ++slot)
            {
                SCOPED_TRACE (slot);
                const auto meter = reference.graph.getOutputValueBySlot (slot);
                EXPECT_NEAR (meter, generated.graph.getOutputValueBySlot (slot), isExact ? 0.0f : 1.0e-5f + 1.0e-3f * std::abs (meter));
                EXPECT_EQ (reference.graph.getDoubleOutputValueBySlot (slot), generated.graph.getDoubleOutputValueBySlot (slot));
                EXPECT_EQ (reference.graph.getIntOutputValueBySlot (slot), generated.graph.getIntOutputValueBySlot (slot));
            }
        }
    }
};

TEST_F (YdspGeneratedProgramTests, CallbackStatsUseNearestRankAndCountOnlyLateBlocks)
{
    std::vector<double> times;
    for (int i = 1000; i > 0; --i)
        times.push_back (i);

    const auto stats = yup::test::patches::callbackStats (times, 998.0);
    EXPECT_EQ (500.0, stats.median);
    EXPECT_EQ (500.0, stats.interquartileRange);
    EXPECT_EQ (990.0, stats.p99);
    EXPECT_EQ (999.0, stats.p999);
    EXPECT_EQ (1000.0, stats.maximum);
    EXPECT_EQ (2u, stats.misses);
}

TEST_F (YdspGeneratedProgramTests, DISABLED_StereoDelayCallbackLatency)
{
    constexpr double sampleRate = 48000.0;
    constexpr int callbacks = 1000;
#if YUP_WASM
    constexpr auto runtime = "wasm";
#else
    constexpr auto runtime = "jit";
#endif
    const auto file = yup::test::patches::exampleSynthsFolder().getChildFile ("StereoDelay.ydsp");
    ASSERT_TRUE (file.existsAsFile());

    for (const bool fastMath : { false, true })
    {
        YdspCompiler compiler;
        auto compiled = compiler.compile (file.loadFileAsString(), referenceOptions (fastMath), file.getFullPathName());
        ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();
        const auto patch = fastMath ? YdspPatch::fromGenerated<YdspGeneratedStereoDelay>()
                                    : YdspPatch::fromGenerated<YdspGeneratedStereoDelayStrict>();
        auto generated = patch.instantiate();
        ASSERT_TRUE (generated.wasOk()) << generated.getErrorMessage();
        auto& jit = *compiled.getReference();
        auto& c11 = *generated.getReference();
        ASSERT_TRUE (expectSameInterface (c11, jit));
        const auto slot = jit.getParameterSlot ("fx.damping");
        ASSERT_GE (slot, 0);

        for (const int frames : { 32, 128, 512 })
        {
            std::vector<float> left (frames), right (frames);
            Noise noise;
            for (int i = 0; i < frames; ++i)
            {
                left[i] = noise.next();
                right[i] = noise.next();
            }

            const YdspInputBuffer inputs[] { Span<const float> (left), Span<const float> (right) };
            const YdspAutomationEvent changes[] { { slot, 0, 3200.0f }, { slot, frames / 2, 6800.0f } };
            for (const bool automated : { false, true })
            {
                Samples output[2][2];
                YdspOutputBuffer outputs[2][2];
                std::vector<double> times[2];
                YdspAudioGraph* graphs[] { &jit, &c11 };
                for (int i = 0; i < 2; ++i)
                {
                    for (int channel = 0; channel < 2; ++channel)
                    {
                        auto& samples = std::get<std::vector<float>> (output[i][channel]);
                        samples.resize (frames);
                        outputs[i][channel] = Span<float> (samples);
                    }
                    times[i].resize (callbacks);
                    ASSERT_TRUE (graphs[i]->prepare (sampleRate, frames).wasOk());
                    graphs[i]->reset();
                    graphs[i]->prewarmKernels();
                }

                // Fill the default 375 ms delay before measuring either backend.
                for (int block = -24000 / frames; block < callbacks; ++block)
                {
                    for (int turn = 0; turn < 2; ++turn)
                    {
                        const int i = (block & 1) ^ turn;
                        YdspProcessRequest request { inputs, outputs[i], frames };
                        if (automated)
                            request.automation = changes;

                        const auto start = std::chrono::steady_clock::now();
                        const auto result = graphs[i]->process (request);
                        const auto end = std::chrono::steady_clock::now();
                        ASSERT_EQ (YdspProcessResult::ok, result);
                        if (block >= 0)
                            times[i][block] = std::chrono::duration<double> (end - start).count();
                    }

                    for (int channel = 0; channel < 2; ++channel)
                    {
                        if (! fastMath || fastMathMatchesTheJit())
                            ASSERT_EQ (output[0][channel], output[1][channel]);
                        else
                            expectFastSamples (output[0][channel], output[1][channel]);
                    }
                }

                for (int i = 0; i < 2; ++i)
                {
                    ASSERT_EQ (0u, graphs[i]->getDroppedEventCount());
                    const auto stats = yup::test::patches::callbackStats (times[i], frames / sampleRate);
                    std::cout << "StereoDelay " << (i == 0 ? runtime : "c11")
                              << (fastMath ? " fast" : " strict") << (automated ? " automated" : " steady")
                              << ", " << frames << " frames: median " << stats.median * 1.0e6
                              << " us, IQR " << stats.interquartileRange * 1.0e6 << " us, p99 " << stats.p99 * 1.0e6
                              << " us, p99.9 " << stats.p999 * 1.0e6 << " us, max " << stats.maximum * 1.0e6
                              << " us, misses " << stats.misses << "/" << callbacks << '\n';
                }
            }
        }
    }
}

void YdspGeneratedProgramTests::checkGeneratedGain (const YdspPatch& program)
{
    auto instance = program.instantiate();
    ASSERT_TRUE (instance.wasOk()) << instance.getErrorMessage();
    Rendering patch (std::move (instance).getValue());
    ASSERT_TRUE (patch.graph.prepare (48000.0, 129).wasOk());
    ASSERT_EQ (2u, patch.inputs.size());
    ASSERT_EQ (2u, patch.outputs.size());

    for (const int frames : { 1, 3, 4, 7, 8, 9, 31, 127, 128, 129 })
    {
        SCOPED_TRACE (frames);
        patch.graph.reset();
        const int offset = frames / 2;
        const auto note = MidiMessage::noteOn (1, 60, static_cast<uint8> (64));
        MidiBuffer events;
        events.addEvent (note, offset);

        for (auto& input : patch.inputs)
            std::get<std::vector<float>> (input).assign (static_cast<size_t> (frames), 0.5f);

        for (auto& output : patch.outputs)
            std::get<std::vector<float>> (output).assign (static_cast<size_t> (frames), -1.0f);

        for (const float gain : { 0.5f, 1.5f })
        {
            patch.graph.setParameter ("gain", gain);
            ASSERT_EQ (YdspProcessResult::ok, patch.render (events, frames));
            EXPECT_FLOAT_EQ (0.5f * gain, patch.graph.getOutputValue ("level"));
            ASSERT_EQ (events.getNumEvents(), patch.midiOut.getNumEvents());
            if (! events.isEmpty())
            {
                const auto emitted = *patch.midiOut.begin();
                EXPECT_EQ (offset, emitted.samplePosition);
                EXPECT_EQ (72, emitted.getMessage().getNoteNumber());
            }

            for (size_t i = 0; i < static_cast<size_t> (frames); ++i)
            {
                const float scale = events.isEmpty() || i >= static_cast<size_t> (offset) ? MPEValue::from7BitInt (64).asUnsignedFloat() : 1.0f;
                EXPECT_FLOAT_EQ (0.5f * gain * scale, std::get<std::vector<float>> (patch.outputs[0])[i]);
                EXPECT_FLOAT_EQ (0.5f * gain, std::get<std::vector<float>> (patch.outputs[1])[i]);
            }
            events.clear();
        }
    }
}

TEST_F (YdspGeneratedProgramTests, KeepsGainEventsAndMetersAlignedAcrossIrregularBlocksAndReset)
{
    checkGeneratedGain (YdspPatch::fromGenerated<YdspTestPatch>());
#if __has_include("YdspAvx2Gain.h")
    if (const auto& features = asmjit::CpuInfo::host().features().x86(); features.has_avx2() && features.has_fma())
        checkGeneratedGain (YdspPatch::fromGenerated<YdspAvx2Gain>());
#endif
}

TEST_F (YdspGeneratedProgramTests, DelayBanksWrapAtTheFirstBoundaryWithoutReorderingSamples)
{
#if YUP_EMSCRIPTEN
    const File file ("/data/ydsp/YdspDelayBank.ydsp");
#else
    const auto file = File (__FILE__).getSiblingFile ("patch").getChildFile ("YdspDelayBank.ydsp");
#endif
    const auto source = file.loadFileAsString();
    YdspCompiler compiler;
    for (const bool fastMath : { false, true })
    {
        SCOPED_TRACE (fastMath);
        YdspGenerateOptions options;
        options.className = "Bank";
        options.fastMath = fastMath;
        options.emitOptimizationReport = true;
        const auto generated = compiler.generateSource (source, options);
        ASSERT_TRUE (generated.wasOk()) << generated.getErrorMessage();
        EXPECT_TRUE (generated.getReference().kernelSource.contains (" = ydsp_wrap_i32 ("));
        const auto& kernels = compiler.getOptimizationReport().executionReport.getKernels();
        ASSERT_FALSE (kernels.empty());
        EXPECT_EQ ("blockSize", kernels.front().iterationExpression);

        for (const auto& fallback : { source.replace ("out = y;", "out = y + float (i);"),
                                     source.replace ("l = 127;", "l = -2147483648;"),
                                     source.replace ("l = 127;", "l = 2147483647;") })
        {
            const auto scalar = compiler.generateSource (fallback, options);
            ASSERT_TRUE (scalar.wasOk()) << scalar.getErrorMessage();
            EXPECT_FALSE (scalar.getReference().kernelSource.contains (" = ydsp_wrap_i32 ("));
        }

        auto optimized = compiler.compile (source, referenceOptions (fastMath));
        ASSERT_TRUE (optimized.wasOk()) << compiler.getDiagnostics().toString();
        Rendering jit (std::move (optimized).getValue());
        ASSERT_TRUE (jit.graph.prepare (48000.0, blockSize).wasOk());

        auto baseline = referenceOptions (fastMath);
        baseline.optimizationTier = YdspOptimizationTier::baseline;
        auto reference = compiler.compile (source, baseline);
        ASSERT_TRUE (reference.wasOk()) << compiler.getDiagnostics().toString();
        const auto patch = fastMath ? YdspPatch::fromGenerated<YdspDelayBank>() : YdspPatch::fromGenerated<YdspDelayBankStrict>();
        EXPECT_TRUE (patch.description.kernels.front().overwritesOutputs);
        auto bank = patch.instantiate();
        ASSERT_TRUE (bank.wasOk()) << bank.getErrorMessage();
        Rendering actual (std::move (bank).getValue()), expected (std::move (reference).getValue());
        ASSERT_TRUE (actual.graph.prepare (48000.0, blockSize).wasOk());
        ASSERT_TRUE (expected.graph.prepare (48000.0, blockSize).wasOk());
        Noise noise;
        for (const int frames : { 1, 63, 0, 2, 127, 128, 67, 128 })
        {
            fill (actual.inputs.front(), noise);
            expected.inputs = actual.inputs;
            jit.inputs = actual.inputs;
            ASSERT_EQ (YdspProcessResult::ok, expected.render ({}, frames));
            ASSERT_EQ (YdspProcessResult::ok, actual.render ({}, frames));
            ASSERT_EQ (YdspProcessResult::ok, jit.render ({}, frames));
            EXPECT_EQ (expected.outputs, actual.outputs) << frames;
            EXPECT_EQ (expected.outputs, jit.outputs) << frames;
        }

        const auto renderShifted = [] (YdspAudioGraph& graph, std::vector<float>& samples)
        {
            YdspInputBuffer input[] { Span<const float> (samples.data(), blockSize) };
            YdspOutputBuffer output[] { Span<float> (samples.data() + 1, blockSize) };
            ASSERT_EQ (YdspProcessResult::ok, graph.process ({ input, output, blockSize }));
        };
        auto shifted = test::patches::makeRamp (blockSize + 1);
        auto scalar = shifted;
        auto native = shifted;
        renderShifted (expected.graph, scalar);
        renderShifted (actual.graph, shifted);
        renderShifted (jit.graph, native);
        EXPECT_EQ (scalar, shifted);
        EXPECT_EQ (scalar, native);
    }
}

TEST_F (YdspGeneratedProgramTests, RendersPowersAndFeedbackAcrossBlockBoundaries)
{
    auto instance = YdspPatch::fromGenerated<YdspPowerPatch>().instantiate();
    ASSERT_TRUE (instance.wasOk()) << instance.getErrorMessage();
    Rendering patch (std::move (instance).getValue());
    ASSERT_TRUE (patch.graph.prepare (48000.0, blockSize).wasOk());
    ASSERT_EQ (2u, patch.inputs.size());
    ASSERT_EQ (9u, patch.outputs.size());

    const std::vector<float> bases { -1, -0.5f, 0.25f, 0.5f, -0.25f, 1, -0.5f, -1, 0 };
    const std::vector<float> exponents { 5, 2, -2, 3, 3, 0, -1, 4, 2 };
    patch.inputs[0] = bases;
    patch.inputs[1] = exponents;

    float previous = 0.0f;
    for (const int frames : { 9, 3, 8, 1 })
    {
        SCOPED_TRACE (frames);
        ASSERT_EQ (YdspProcessResult::ok, patch.render ({}, frames));
        for (size_t i = 0; i < static_cast<size_t> (frames); ++i)
        {
            previous = std::pow (bases[i], 7.0f) + 0.5f * previous;
            EXPECT_NEAR (std::pow (bases[i], exponents[i]), std::get<std::vector<float>> (patch.outputs[0])[i], 1.0e-5f);
            EXPECT_FLOAT_EQ (previous, std::get<std::vector<float>> (patch.outputs[1])[i]);
            EXPECT_NEAR (std::exp (bases[i]), std::get<std::vector<float>> (patch.outputs[2])[i], 1.0e-6f);
            const auto logarithm = std::get<std::vector<float>> (patch.outputs[3])[i];
            if (bases[i] < 0.0f)
                EXPECT_TRUE (std::isnan (logarithm));
            else
                EXPECT_FLOAT_EQ (std::log (bases[i]), logarithm);
        }
    }
}

TEST_F (YdspGeneratedProgramTests, DynamicPowerHandlesSpecialValues)
{
    auto instance = YdspPatch::fromGenerated<YdspPowerPatch>().instantiate();
    ASSERT_TRUE (instance.wasOk()) << instance.getErrorMessage();
    Rendering patch (std::move (instance).getValue());
    ASSERT_TRUE (patch.graph.prepare (48000.0, blockSize).wasOk());
    const auto inf = std::numeric_limits<float>::infinity();
    const auto nan = std::numeric_limits<float>::quiet_NaN();
    const std::vector<float> bases { -inf, inf, -inf, -inf, nan, 1, -1, -0.0f, nan };
    const std::vector<float> exponents { 0.5f, -0.5f, -3, 3, 0, nan, inf, -3, 2 };
    patch.inputs[0] = bases;
    patch.inputs[1] = exponents;
    ASSERT_EQ (YdspProcessResult::ok, patch.render ({}, 9));
    const auto& result = std::get<std::vector<float>> (patch.outputs[0]);
    for (size_t i = 0; i < bases.size(); ++i)
    {
        const auto expected = std::pow (bases[i], exponents[i]);
        if (std::isnan (expected))
            EXPECT_TRUE (std::isnan (result[i]));
        else
        {
            EXPECT_EQ (expected, result[i]);
            EXPECT_EQ (std::signbit (expected), std::signbit (result[i]));
        }
    }
}

TEST_F (YdspGeneratedProgramTests, VoiceFeedbackContinuesAcrossStaggeredNotes)
{
    const auto check = [] (auto instance)
    {
        ASSERT_TRUE (instance.wasOk()) << instance.getErrorMessage();
        Rendering patch (std::move (instance).getValue());
        AudioBuffer<float> gains (1, 1);
        gains.setSample (0, 0, 1.0f);
        ASSERT_TRUE (patch.graph.bindSample (gains, 48000.0).wasOk());
        gains.setSample (0, 0, 1.5f);
        ASSERT_TRUE (patch.graph.bindSample (1, gains, 48000.0).wasOk());
        ASSERT_TRUE (patch.graph.prepare (48000.0, 4).wasOk());
        ASSERT_EQ (9u, patch.outputs.size());
        MidiBuffer notes;
        notes.addEvent (MidiMessage::noteOn (1, 60, 0.8f), 0);
        notes.addEvent (MidiMessage::noteOn (1, 61, 0.8f), 2);
        ASSERT_EQ (YdspProcessResult::ok, patch.render (notes, 4));
        const auto& wet = std::get<std::vector<float>> (patch.outputs.back());
        EXPECT_EQ (1.0f, wet[0]);
        EXPECT_EQ (1.5f, wet[1]);
        EXPECT_EQ (7.75f, wet[2]);
        EXPECT_EQ (10.875f, wet[3]);
        ASSERT_EQ (1, patch.graph.getOutputValueCount());
        EXPECT_EQ (4.0f, patch.graph.getOutputValueBySlot (0));
        notes.clear();
        ASSERT_EQ (YdspProcessResult::ok, patch.render (notes, 1));
        EXPECT_EQ (12.4375f, wet[0]);
        EXPECT_EQ (4.0f, patch.graph.getOutputValueBySlot (0));
    };

    check (YdspPatch::fromGenerated<YdspPowerPatch>().instantiate());
#if YUP_EMSCRIPTEN
    const File file ("/data/ydsp/YdspPowerPatch.ydsp");
#else
    const auto file = File (__FILE__).getSiblingFile ("patch").getChildFile ("YdspPowerPatch.ydsp");
#endif
    ASSERT_TRUE (file.existsAsFile());
    YdspCompiler compiler;
    check (compiler.compile (file.loadFileAsString()));
}

TEST_F (YdspGeneratedProgramTests, MixedRateFeedbackReturnsTheBankSumAcrossUnevenBlocks)
{
    auto instance = YdspPatch::fromGenerated<YdspRateFeedback>().instantiate();
    ASSERT_TRUE (instance.wasOk()) << instance.getErrorMessage();
    auto& graph = *instance.getReference();
    ASSERT_TRUE (graph.prepare (48000.0, 127).wasOk());
    const auto& report = graph.getExecutionReport();
    EXPECT_FALSE (report.isProvenRealtimeSafe());
    EXPECT_TRUE (report.getUnknownCosts().contains ("optimizerIR"));
    ASSERT_TRUE (report.getPrepared());
    EXPECT_EQ (2 * 127 * 2 + 64, report.getPrepared()->maxVoiceFrames);
    EXPECT_EQ (3 * 127, report.getPrepared()->feedbackVoiceFrames);
    const YdspNoteEvent notes[] {
        { YdspEventShape::noteOn, 0, 0, 1, 0, 60.0f, 1.0f },
        { YdspEventShape::noteOn, 0, 2, 2, 0, 60.0f, 0.5f }
    };
    float samples[127] {};
    YdspOutputBuffer outputs[] { Span<float> (samples) };
    YdspProcessRequest request { {}, outputs, 3 };
    request.noteEvents = notes;
    ASSERT_EQ (YdspProcessResult::ok, graph.process (request));
    for (int i = 0; i < 24; ++i)
        ASSERT_EQ (YdspProcessResult::ok, graph.process ({ {}, outputs, 127 }));

    // At DC the return is shared by both voices: y = 1.5 + 2 * 0.25 * y.
    EXPECT_NEAR (3.0f, samples[126], 0.005f);
    graph.reset();
    ASSERT_EQ (YdspProcessResult::ok, graph.process ({ {}, outputs, 127 }));
    for (const auto sample : samples)
        EXPECT_EQ (0.0f, sample);
}

TEST_F (YdspGeneratedProgramTests, DelayedPacketsPreserveBitsAndOffsetsAcrossBlocks)
{
    auto instance = YdspPatch::fromGenerated<YdspTransportPatch>().instantiate();
    ASSERT_TRUE (instance.wasOk()) << instance.getErrorMessage();
    auto& graph = *instance.getReference();
    ASSERT_TRUE (graph.prepare (48000.0, 5).wasOk());

    float audio[6][5] {};
    YdspOutputBuffer outputs[6];
    for (int i = 0; i < 6; ++i)
        outputs[i] = Span<float> (audio[i]);
    const uint8 bytes[] { 0xf0, 0x7d, 1, 2, 3, 4, 0xf7 };
    MidiBuffer midi, out;
    midi.addEvent (bytes, sizeof (bytes), 4);
    out.ensureSize (graph.getMidiOutputBufferSizeBytes());
    const MidiBuffer* inputs[] { &midi };
    const YdspUmpEvent packets[] { { 0, 4, { 0x50100000, 0x7f800001, 0x80000000, 0xffffffff } } };
    YdspUmpEvent storage[1];
    YdspUmpOutput result { storage };
    YdspProcessRequest request { {}, outputs, 5, inputs, {}, &out };
    request.umpEvents = packets;
    request.umpOut = &result;
    ASSERT_EQ (YdspProcessResult::ok, graph.process (request));
    EXPECT_EQ (0u, result.count);
    EXPECT_TRUE (out.isEmpty());

    request.eventInputs = {};
    request.umpEvents = {};
    request.numSamples = 3;
    ASSERT_EQ (YdspProcessResult::ok, graph.process (request));
    ASSERT_EQ (1u, result.count);
    EXPECT_EQ (2, storage[0].sampleOffset);
    EXPECT_EQ (packets[0].words, storage[0].words);
    ASSERT_EQ (1, out.getNumEvents());
    const auto event = *out.begin();
    EXPECT_EQ (1, event.samplePosition);
    ASSERT_EQ (sizeof (bytes), event.numBytes);
    EXPECT_TRUE (std::equal (std::begin (bytes), std::end (bytes), event.data));
}

TEST_F (YdspGeneratedProgramTests, ScheduledNoteCapturesSameFrameTransportChangeAcrossBlocks)
{
    auto instance = YdspPatch::fromGenerated<YdspTransportPatch>().instantiate();
    ASSERT_TRUE (instance.wasOk()) << instance.getErrorMessage();
    auto& graph = *instance.getReference();
    ASSERT_TRUE (graph.prepare (48000.0, 7).wasOk());

    YdspNoteEvent note;
    note.noteId = 42;
    note.pitch = 60.0f;
    note.velocity = 1.0f;
    ASSERT_NE (0u, graph.scheduleEvent (note, 8));

    float audio[6][7] {};
    YdspOutputBuffer outputs[6];
    for (int i = 0; i < 6; ++i)
        outputs[i] = Span<float> (audio[i]);
    ASSERT_EQ (YdspProcessResult::ok, graph.process ({ {}, outputs, 5 }));

    AudioPlayHead::PositionInfo seek;
    seek.setIsPlaying (true);
    seek.setBpm (90.0);
    seek.setTimeInSamples (500);
    const YdspTransportChange changes[] { { 3, &seek } };
    YdspProcessRequest request { {}, outputs, 7 };
    request.transportChanges = changes;
#if YUP_ENABLE_ALLOCATION_HOOKS
    yup::test::YdspAllocationCounter allocations;
    allocations.start();
#endif
    const auto result = graph.process (request);
#if YUP_ENABLE_ALLOCATION_HOOKS
    EXPECT_EQ (0u, allocations.stop());
#endif
    ASSERT_EQ (YdspProcessResult::ok, result);
    for (int i = 0; i < 7; ++i)
    {
        EXPECT_EQ (i < 3 ? -120.0f : 180.0f, audio[0][i]);
        if (i >= 3)
            EXPECT_EQ (i - 3, audio[3][i]);
    }
}

TEST_F (YdspGeneratedProgramTests, PackedVoiceStepsRespectSharedInputReleaseAndContinuation)
{
    const auto check = [] (auto instance)
    {
        ASSERT_TRUE (instance.wasOk()) << instance.getErrorMessage();
        auto& graph = *instance.getReference();
        ASSERT_TRUE (graph.prepare (48000.0, 31).wasOk());
        const int gain = graph.getParameterSlot ("v.gain");
        ASSERT_GE (gain, 0);
        float input[31] {}, signal[31] {}, history[31] {};
        const YdspInputBuffer in[] { Span<const float> (input) };
        YdspOutputBuffer out[] { Span<float> (signal), Span<float> (history) };
        MidiBuffer notes;
        const MidiBuffer* ports[] { &notes };
        const YdspAutomationEvent steps[] { { gain, 30, -1 }, { gain, 7, 3 }, { gain, 0, 2 }, { gain, 7, 4 } };
        for (const int count : { 3, 4, 5, 7, 8, 9 })
        {
            SCOPED_TRACE (count);
            graph.reset();
            notes.clear();
            input[0] = 0;
            for (int v = 0; v < count; ++v)
                notes.addEvent (MidiMessage::noteOn (1, 60 + v, 1.0f), 0);
            ASSERT_EQ (YdspProcessResult::ok, graph.process ({ in, out, 1, ports }));
            notes.clear();
            notes.addEvent (MidiMessage::noteOff (1, 61), 12);
            for (int i = 0; i < 31; ++i)
                input[i] = static_cast<float> (i + 1);
#if YUP_ENABLE_ALLOCATION_HOOKS
            yup::test::YdspAllocationCounter allocations;
            allocations.start();
#endif
            const auto result = graph.process ({ in, out, 31, ports, steps });
#if YUP_ENABLE_ALLOCATION_HOOKS
            EXPECT_EQ (0u, allocations.stop());
#endif
            ASSERT_EQ (YdspProcessResult::ok, result);
            const int total = count * (count + 1) / 2;
            float sum = 0;
            for (int i = 0; i < 31; ++i)
            {
                const auto value = input[i] * (i < 7 ? 2 : i < 30 ? 4 : -1);
                sum += value;
                const auto weight = i < 12 ? total : total - 2;
                EXPECT_EQ (value * weight, signal[i]) << i;
                EXPECT_EQ (sum * weight, history[i]) << i;
            }
            ASSERT_EQ (YdspProcessResult::ok, graph.process ({ in, out, 1 }));
            EXPECT_EQ ((sum - 1) * (total - 2), history[0]);
        }
    };
    const auto patch = YdspPatch::fromGenerated<YdspVoiceSteps>();
    ASSERT_TRUE (patch.description.kernels.front().batchAutomation);
    check (patch.instantiate());
#if __has_include("YdspAvx2Voices.h")
    const auto wide = YdspPatch::fromGenerated<YdspAvx2Voices>();
    ASSERT_EQ (8, wide.description.kernels.front().batchVoiceWidth);
    if (const auto& features = asmjit::CpuInfo::host().features().x86(); features.has_avx2() && features.has_fma())
        check (wide.instantiate());
#endif
#if YUP_EMSCRIPTEN
    const File file ("/data/ydsp/YdspVoiceSteps.ydsp");
#else
    const auto file = File (__FILE__).getSiblingFile ("patch").getChildFile ("YdspVoiceSteps.ydsp");
#endif
    ASSERT_TRUE (file.existsAsFile());
    YdspCompiler compiler;
    check (compiler.compile (file.loadFileAsString()));
}

TEST_F (YdspGeneratedProgramTests, FourierTransformOfAnImpulseStartsAfterOneFrameOfBins)
{
    auto instance = YdspPatch::fromGenerated<YdspFftPatch>().instantiate();
    ASSERT_TRUE (instance.wasOk()) << instance.getErrorMessage();
    auto& graph = *instance.getReference();
    ASSERT_TRUE (graph.prepare (48000.0, 128).wasOk());
    float input[128] { 1.0f }, real[128] {}, imaginary[128] {};
    const YdspInputBuffer in[] { Span<const float> (input) };
    YdspOutputBuffer out[] { Span<float> (real), Span<float> (imaginary) };
    ASSERT_EQ (YdspProcessResult::ok, graph.process ({ in, out, 128 }));
    for (int i = 0; i < 128; ++i)
    {
        EXPECT_EQ (i < 64 ? 0.0f : 1.0f, real[i]) << i;
        EXPECT_EQ (0.0f, imaginary[i]) << i;
    }

    // The bins are written before the input is read, also in its own buffer.
    graph.reset();
    YdspOutputBuffer shared[] { Span<float> (input), Span<float> (imaginary) };
    ASSERT_EQ (YdspProcessResult::ok, graph.process ({ in, shared, 128 }));
    for (int i = 0; i < 128; ++i)
        EXPECT_EQ (i < 64 ? 0.0f : 1.0f, input[i]) << i;
}

TEST_F (YdspGeneratedProgramTests, InverseFftRemovesFrameMeanAcrossIrregularBlocksAndReset)
{
    auto instance = YdspPatch::fromGenerated<YdspInverseFftPatch>().instantiate();
    ASSERT_TRUE (instance.wasOk()) << instance.getErrorMessage();
    Rendering patch (std::move (instance).getValue());
    ASSERT_TRUE (patch.graph.prepare (48000.0, 64).wasOk());
    ASSERT_EQ (1u, patch.inputs.size());
    ASSERT_EQ (2u, patch.outputs.size());

    // An impulse a quarter frame in rotates each successive bin by -pi/2.
    constexpr float amplitudes[] { 0.0f, 1.0f, 0.0f, -0.5f, 2.0f };
    constexpr float imaginary[] { 0.0f, -1.0f, 0.0f, 1.0f };
    for (int pass = 0; pass < 2; ++pass)
    {
        patch.graph.reset();
        int offset = 0;
        for (int frames : { 1, 60, 7, 63, 64, 21 })
        {
            auto& input = std::get<std::vector<float>> (patch.inputs[0]);
            for (int i = 0; i < frames; ++i)
            {
                const int sample = offset + i;
                input[i] = sample % 64 == 16 ? amplitudes[sample / 64 + 1] : 0.0f;
            }
            ASSERT_EQ (YdspProcessResult::ok, patch.render ({}, frames));
            for (int i = 0; i < frames; ++i)
            {
                const int sample = offset + i;
                const float amplitude = amplitudes[sample / 64];
                const float expected = (sample % 64 == 16 ? amplitude : 0.0f) - amplitude / 64.0f;
                EXPECT_NEAR (expected, std::get<std::vector<float>> (patch.outputs[0])[i], 1.0e-5f) << sample;
                EXPECT_NEAR (amplitude * imaginary[sample % 4], std::get<std::vector<float>> (patch.outputs[1])[i], 1.0e-5f) << sample;
            }
            offset += frames;
        }
    }
}

TEST_F (YdspGeneratedProgramTests, DenseModelUsesBoundWeightsAndBypassesMissingModel)
{
    auto instance = YdspPatch::fromGenerated<YdspNeuralPatch>().instantiate();
    ASSERT_TRUE (instance.wasOk()) << instance.getErrorMessage();
    auto& graph = *instance.getReference();
    ASSERT_TRUE (graph.prepare (48000.0, 3).wasOk());
    float input[] { -1.0f, 0.0f, 0.75f }, output[3] {};
    const YdspInputBuffer in[] { Span<const float> (input) };
    YdspOutputBuffer out[] { Span<float> (output) };
    ASSERT_EQ (YdspProcessResult::ok, graph.process ({ in, out, 3 }));
    for (int i = 0; i < 3; ++i)
        EXPECT_EQ (input[i], output[i]);
    const float weights[] { 1, 0, 0, 0, 0.25f, 0, 0, 0, -2, 0, 0, 0, 0.5f };
    const float* channels[] { weights };
    ASSERT_TRUE (graph.bindSample (0, channels, 13, 48000.0).wasOk());
    ASSERT_EQ (YdspProcessResult::ok, graph.process ({ in, out, 3 }));
    for (int i = 0; i < 3; ++i)
        EXPECT_NEAR (std::tanh (0.5 - 2.0 * std::tanh (input[i] + 0.25)), output[i], 1.0e-6);
}

TEST_F (YdspGeneratedProgramTests, StereoConvolutionTruncatesTheImpulseAndWrapsHistoryAcrossBlocks)
{
    auto instance = YdspPatch::fromGenerated<YdspConvolutionPatch>().instantiate();
    ASSERT_TRUE (instance.wasOk()) << instance.getErrorMessage();
    Rendering patch (std::move (instance).getValue());
    std::array<float, 65> left {}, right {};
    left[0] = 1.0f;
    left[63] = -0.25f;
    right[1] = 0.5f;
    right[64] = 10.0f;
    const float* channels[] { left.data(), right.data() };
    ASSERT_TRUE (patch.graph.bindSample (0, channels, 65, 48000.0).wasOk());
    ASSERT_TRUE (patch.graph.prepare (48000.0, 64).wasOk());
    ASSERT_EQ (1u, patch.inputs.size());
    ASSERT_EQ (2u, patch.outputs.size());

    const auto sample = [] (int frame) { return frame < 0 ? 0.0f : static_cast<float> (frame + 1); };
    int offset = 0;
    for (int frames : { 1, 61, 5, 64 })
    {
        auto& input = std::get<std::vector<float>> (patch.inputs[0]);
        for (int i = 0; i < frames; ++i)
            input[i] = sample (offset + i);
        ASSERT_EQ (YdspProcessResult::ok, patch.render ({}, frames));
        for (int i = 0; i < frames; ++i)
        {
            const int frame = offset + i;
            EXPECT_EQ (sample (frame) - 0.25f * sample (frame - 63), std::get<std::vector<float>> (patch.outputs[0])[i]);
            EXPECT_EQ (0.5f * sample (frame - 1), std::get<std::vector<float>> (patch.outputs[1])[i]);
        }
        offset += frames;
    }
}

TEST_F (YdspGeneratedProgramTests, PlaysBoundStereoSampleAtSourceRateAcrossBlocks)
{
    auto instance = YdspPatch::fromGenerated<YdspSamplerPatch>().instantiate();
    ASSERT_TRUE (instance.wasOk()) << instance.getErrorMessage();
    Rendering patch (std::move (instance).getValue());
    ASSERT_TRUE (patch.graph.prepare (48000.0, 4).wasOk());
    ASSERT_EQ (2u, patch.outputs.size());
    ASSERT_EQ (YdspProcessResult::ok, patch.render ({}, 1));
    for (const auto& channel : patch.outputs)
        EXPECT_EQ (0.0f, std::get<std::vector<float>> (channel)[0]);

    AudioBuffer<float> source (2, 3);
    for (int i = 0; i < 3; ++i)
    {
        source.setSample (0, i, static_cast<float> (2 + i * 2));
        source.setSample (1, i, static_cast<float> (-1 - i));
    }
    ASSERT_TRUE (patch.graph.bindSample (source, 24000.0).wasOk());
    source.clear();
    constexpr float expected[] { 2, 3, 4, 5, 6, 3, 0 };
    for (int pass = 0; pass < 2; ++pass)
    {
        patch.graph.reset();
        int frame = 0;
        for (int frames : { 3, 4 })
        {
            ASSERT_EQ (YdspProcessResult::ok, patch.render ({}, frames));
            for (size_t i = 0; i < static_cast<size_t> (frames); ++i, ++frame)
            {
                EXPECT_EQ (expected[frame], std::get<std::vector<float>> (patch.outputs[0])[i]);
                EXPECT_EQ (-0.5f * expected[frame], std::get<std::vector<float>> (patch.outputs[1])[i]);
            }
        }
    }
}

TEST_F (YdspGeneratedProgramTests, OversampledDrumDriveFollowsHostFrameOffsets)
{
    const auto patch = YdspPatch::fromGenerated<YdspGeneratedDigitalDrumsStrict>();
    auto instance = patch.instantiate();
    ASSERT_TRUE (instance.wasOk()) << instance.getErrorMessage();
    auto& graph = *instance.getReference();
    ASSERT_TRUE (graph.prepare (48000.0, 256).wasOk());
    const int slot = graph.getParameterSlot ("drive.drive");
    ASSERT_TRUE (graph.supportsSampleAccurateAutomation (slot));
    MidiBuffer notes;
    notes.addEvent (MidiMessage::noteOn (1, 36, static_cast<uint8> (127)), 0);
    const MidiBuffer* ports[] { &notes };
    const YdspAutomationEvent step[] { { slot, 37, 12.0f } };
    float actual[256] {}, expected[256] {};
    YdspOutputBuffer out[] { Span<float> (actual, 256) };
    ASSERT_EQ (YdspProcessResult::ok, graph.process ({ {}, out, 256, ports, step }));

    auto split = patch.instantiate();
    ASSERT_TRUE (split.wasOk());
    auto& reference = *split.getReference();
    ASSERT_TRUE (reference.prepare (48000.0, 256).wasOk());
    out[0] = Span<float> (expected, 37);
    ASSERT_EQ (YdspProcessResult::ok, reference.process ({ {}, out, 37, ports }));
    reference.setParameterBySlot (slot, 12.0f);
    out[0] = Span<float> (expected + 37, 219);
    ASSERT_EQ (YdspProcessResult::ok, reference.process ({ {}, out, 219 }));
    for (int i = 0; i < 256; ++i)
        EXPECT_FLOAT_EQ (expected[i], actual[i]) << i;
}

TEST_F (YdspGeneratedProgramTests, ShakerStartsOnTheNoteAndReplaysAfterReset)
{
    auto instance = YdspPatch::fromGenerated<YdspGeneratedShaker>().instantiate();
    ASSERT_TRUE (instance.wasOk()) << instance.getErrorMessage();
    Rendering patch (std::move (instance).getValue());
    ASSERT_TRUE (patch.graph.prepare (48000.0, 8).wasOk());
    ASSERT_EQ (2u, patch.outputs.size());

    for (int side : { 0, 1 })
    {
        patch.graph.reset();
        patch.graph.setParameter ("pan", side == 0 ? -1.0f : 1.0f);
        MidiBuffer events;
        events.addEvent (MidiMessage::noteOn (1, 60, static_cast<uint8> (127)), 2);
        uint32 seed = 0;
        double previous = 0.0;
        int frame = -2;
        for (int frames : { 3, 8 })
        {
            ASSERT_EQ (YdspProcessResult::ok, patch.render (events, frames));
            events.clear();
            for (int i = 0; i < frames; ++i, ++frame)
            {
                double expected = 0.0;
                if (frame >= 0)
                {
                    seed = seed * 1664525u + 1013904223u;
                    const auto noise = (static_cast<int32> (seed) >> 8) / 8388608.0;
                    const auto x = std::clamp (noise - previous, -1.0, 1.0);
                    expected = 0.125 * (1.0 - frame / 4000.0) * (3.0 * x - x * x * x);
                    previous = noise;
                }
                EXPECT_NEAR (expected, std::get<std::vector<float>> (patch.outputs[side])[i], 1.0e-6);
                EXPECT_EQ (0.0f, std::get<std::vector<float>> (patch.outputs[1 - side])[i]);
            }
        }
    }
}

TEST_F (YdspGeneratedProgramTests, SamplerChangesPitchAndWrapsOnlyTheSelectedRegion)
{
    auto instance = YdspPatch::fromGenerated<YdspSamplerPatch>().instantiate();
    ASSERT_TRUE (instance.wasOk()) << instance.getErrorMessage();
    Rendering patch (std::move (instance).getValue());
    const float mono[] { -100, 4, 6, 100 };
    const float* channels[] { mono };
    ASSERT_TRUE (patch.graph.bindSample (0, channels, 4, 24000.0).wasOk());
    ASSERT_TRUE (patch.graph.prepare (48000.0, 4).wasOk());
    patch.graph.setIntParameter ("loopStart", 1);
    patch.graph.setIntParameter ("loopEnd", 3);
    patch.graph.setParameter ("speed", 3.0f);

    // Play the prefix once, then wrap at frame 3 in steps of 1.5 source frames.
    constexpr float expected[] { -100, 5, 4, 5, 6, 5, 4 };
    int frame = 0;
    for (int frames : { 3, 4 })
    {
        ASSERT_EQ (YdspProcessResult::ok, patch.render ({}, frames));
        for (const auto& channel : patch.outputs)
            for (int i = 0; i < frames; ++i)
                EXPECT_EQ (expected[frame + i], std::get<std::vector<float>> (channel)[static_cast<size_t> (i)]);
        frame += frames;
    }
}

TEST_F (YdspGeneratedProgramTests, CustomEventFieldsArriveAtTheEmittingSample)
{
    auto instance = YdspPatch::fromGenerated<YdspPowerPatch>().instantiate();
    ASSERT_TRUE (instance.wasOk()) << instance.getErrorMessage();
    Rendering patch (std::move (instance).getValue());
    ASSERT_TRUE (patch.graph.prepare (48000.0, 4).wasOk());
    ASSERT_EQ (9u, patch.outputs.size());
    const auto& held = std::get<std::vector<float>> (patch.outputs[7]);
    for (int pass = 0; pass < 2; ++pass)
    {
        patch.graph.reset();
        patch.inputs[1] = std::vector<float> { 0.0f, 2.5f, 0.0f, 1.0f };
        ASSERT_EQ (YdspProcessResult::ok, patch.render ({}, 4));
        EXPECT_EQ (0.0f, held[0]);
        EXPECT_EQ (-7.5f, held[1]);
        EXPECT_EQ (-7.5f, held[2]);
        EXPECT_EQ (-3.0f, held[3]);
        patch.inputs[1] = std::vector<float> { 0.0f, -1.0f, 4.0f };
        ASSERT_EQ (YdspProcessResult::ok, patch.render ({}, 3));
        EXPECT_EQ (-3.0f, held[0]);
        EXPECT_EQ (0.0f, held[1]);
        EXPECT_EQ (-12.0f, held[2]);
    }
}

TEST_F (YdspGeneratedProgramTests, ReloadPreservesIndependentGeneratedFilterHistories)
{
    const auto patch = YdspPatch::fromGenerated<YdspPowerPatch>();
    auto first = patch.instantiate();
    auto second = patch.instantiate();
    ASSERT_TRUE (first.wasOk()) << first.getErrorMessage();
    ASSERT_TRUE (second.wasOk()) << second.getErrorMessage();
    Rendering before (std::move (first).getValue());
    Rendering after (std::move (second).getValue());
    ASSERT_TRUE (before.graph.prepare (48000.0, 16).wasOk());
    ASSERT_TRUE (after.graph.prepare (48000.0, 16).wasOk());
    before.inputs[0] = std::vector<float> { 1, 0, 0 };
    before.inputs[1] = std::vector<float> { 0, -2, 0 };
    ASSERT_EQ (YdspProcessResult::ok, before.render ({}, 3));
    ASSERT_TRUE (after.graph.transferPersistentStateFrom (before.graph));
    after.inputs[0] = after.inputs[1] = std::vector<float> (16);
    ASSERT_EQ (YdspProcessResult::ok, after.render ({}, 16));
    for (int i = 0; i < 16; ++i)
    {
        EXPECT_EQ (i < 13 ? i + 4 : 0, std::get<std::vector<float>> (after.outputs[5])[i]);
        EXPECT_EQ (i < 14 ? -2 * (i + 3) : 0, std::get<std::vector<float>> (after.outputs[6])[i]);
    }
}

TEST_F (YdspGeneratedProgramTests, FilterArrayKeepsIndependentHistoriesAcrossBlocksAndReset)
{
    auto instance = YdspPatch::fromGenerated<YdspPowerPatch>().instantiate();
    ASSERT_TRUE (instance.wasOk()) << instance.getErrorMessage();
    Rendering patch (std::move (instance).getValue());
    patch.graph.reset();
    EXPECT_EQ (YdspProcessResult::notPrepared, patch.render ({}, 1));
    ASSERT_TRUE (patch.graph.prepare (48000.0, 0).failed());
    patch.graph.reset();
    EXPECT_EQ (YdspProcessResult::notPrepared, patch.render ({}, 1));
    ASSERT_TRUE (patch.graph.prepare (48000.0, 33).wasOk());
    ASSERT_EQ (2u, patch.inputs.size());
    ASSERT_EQ (9u, patch.outputs.size());
    auto& input = std::get<std::vector<float>> (patch.inputs[0]);
    auto& impulse = std::get<std::vector<float>> (patch.inputs[1]);
    const auto& output = std::get<std::vector<float>> (patch.outputs[5]);
    const auto& response = std::get<std::vector<float>> (patch.outputs[6]);
    for (int pass = 0; pass < 2; ++pass)
    {
        if (pass != 0)
            patch.graph.reset();

        int time = 0;
        float echo[3] {};
        for (const int frames : { 3, 14, 33, 1 })
        {
            for (int i = 0; i < frames; ++i)
            {
                input[static_cast<size_t> (i)] = static_cast<float> (time + i + 1);
                impulse[static_cast<size_t> (i)] = time + i == 2 ? -1.0f : 0.0f;
            }
            ASSERT_EQ (YdspProcessResult::ok, patch.render ({}, frames));
            for (int i = 0; i < frames; ++i, ++time)
            {
                echo[time % 3] = static_cast<float> (time + 1) + 0.5f * echo[time % 3];
                EXPECT_EQ (echo[time % 3], std::get<std::vector<float>> (patch.outputs[4])[static_cast<size_t> (i)]);
                int expected = 0;
                for (int tap = 0; tap < 16 && tap <= time; ++tap)
                    expected += (tap + 1) * (time - tap + 1);
                EXPECT_EQ (static_cast<float> (expected), output[static_cast<size_t> (i)]);
                const auto tap = time - 2;
                EXPECT_EQ (tap >= 0 && tap < 16 ? -static_cast<float> (tap + 1) : 0.0f, response[static_cast<size_t> (i)]);
            }
        }
    }
}

TEST_F (YdspGeneratedProgramTests, RendersTheSamplesOfTheJit)
{
    for (const auto& patch : ydspGeneratedPatches)
    {
        SCOPED_TRACE (patch.file);
        expectSameAsJit (patch.strictProgram(), patch.file, false);
    }
}

TEST_F (YdspGeneratedProgramTests, RendersTheSamplesOfTheJitWithFastMath)
{
    for (const auto& patch : ydspGeneratedPatches)
    {
        SCOPED_TRACE (patch.file);
        expectSameAsJit (patch.program(), patch.file, true);
    }
}

TEST_F (YdspGeneratedProgramTests, GraphsOfAProgramKeepTheirOwnState)
{
    const auto program = std::begin (ydspGeneratedPatches)->strictProgram();

    auto first = program.instantiate();
    auto second = program.instantiate();
    ASSERT_TRUE (first.wasOk()) << first.getErrorMessage();
    ASSERT_TRUE (second.wasOk()) << second.getErrorMessage();

    Rendering played (std::move (first).getValue());
    Rendering idle (std::move (second).getValue());
    ASSERT_TRUE (played.graph.prepare (48000.0, blockSize).wasOk());
    ASSERT_TRUE (idle.graph.prepare (48000.0, blockSize).wasOk());

    // Whatever the first renders, the second starts from the state a new graph has
    Noise noise;

    for (int block = 0; block < 4; ++block)
    {
        for (auto& input : played.inputs)
            fill (input, noise);

        ASSERT_EQ (YdspProcessResult::ok, played.render (eventsOfBlock (block)));
    }

    auto third = program.instantiate();
    ASSERT_TRUE (third.wasOk()) << third.getErrorMessage();

    Rendering fresh (std::move (third).getValue());
    ASSERT_TRUE (fresh.graph.prepare (48000.0, blockSize).wasOk());

    for (int block = 0; block < 4; ++block)
    {
        for (auto& input : idle.inputs)
            fill (input, noise);

        fresh.inputs = idle.inputs;

        const auto events = eventsOfBlock (block);
        ASSERT_EQ (YdspProcessResult::ok, idle.render (events));
        ASSERT_EQ (YdspProcessResult::ok, fresh.render (events));
        EXPECT_TRUE (idle.outputs == fresh.outputs) << "block " << block;
    }
}

TEST_F (YdspGeneratedProgramTests, FailsToInstantiateWithoutItsKernels)
{
    auto program = std::begin (ydspGeneratedPatches)->strictProgram();
    program.kernels.clear();

    const auto graph = program.instantiate();
    EXPECT_FALSE (graph.wasOk());
    EXPECT_TRUE (graph.getErrorMessage().contains ("kernel"));
}

#endif
