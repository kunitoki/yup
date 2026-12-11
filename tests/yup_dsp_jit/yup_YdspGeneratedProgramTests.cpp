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

// The example patches as generated programs: tests/CMakeLists.txt generates them when building
#if __has_include("YdspGeneratedPatches.h")
#include "YdspGeneratedPatches.h"

using namespace yup;

class YdspGeneratedProgramTests : public ::testing::Test
{
protected:
    static constexpr int blockSize = 128;
    static constexpr int numBlocks = 24;

    using Samples = std::variant<std::vector<float>, std::vector<double>, std::vector<int32_t>, std::vector<int64_t>>;

    void SetUp() override
    {
        // On wasm the tests run against a preloaded virtual filesystem that
        // carries tests/data only, so the patches can't be compiled beside their programs.
        if (! synthsFolder().isDirectory())
            GTEST_SKIP() << "example synth folder not available on this platform";
    }

    static File synthsFolder()
    {
        return File (__FILE__)
            .getParentDirectory()
            .getParentDirectory()
            .getParentDirectory()
            .getChildFile ("examples")
            .getChildFile ("graphics")
            .getChildFile ("data")
            .getChildFile ("synths");
    }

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

    // A generated program fuses multiply-adds wherever it is compiled. The JIT does so at four lanes on ARM
    // only, so that is where a fast math patch gives the same samples: elsewhere it rounds some of them twice.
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

    static bool isFinite (const Samples& samples)
    {
        return std::visit ([] (const auto& values)
        {
            return std::all_of (values.begin(), values.end(), [] (auto value) { return std::isfinite (static_cast<double> (value)); });
        }, samples);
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

        YdspProcessResult render (const MidiBuffer& events)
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
            request.numSamples = blockSize;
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
        const auto patchFile = synthsFolder().getChildFile (patchName);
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
            for (auto& input : reference.inputs)
                fill (input, noise);

            generated.inputs = reference.inputs;

            const auto events = eventsOfBlock (block);
            ASSERT_EQ (YdspProcessResult::ok, reference.render (events));
            ASSERT_EQ (YdspProcessResult::ok, generated.render (events));

            for (size_t stream = 0; stream < reference.outputs.size(); ++stream)
            {
                if (isExact)
                    ASSERT_TRUE (reference.outputs[stream] == generated.outputs[stream])
                        << "output " << stream << " differs in block " << block << ", " << describeDifference (reference.outputs[stream], generated.outputs[stream]);
                else
                    ASSERT_EQ (isFinite (reference.outputs[stream]), isFinite (generated.outputs[stream])) << "output " << stream << " in block " << block;
            }

            if (isExact)
                ASSERT_TRUE (reference.midiOut.data == generated.midiOut.data) << "events differ in block " << block;
        }

        if (! isExact)
            return;

        for (int slot = 0; slot < reference.graph.getOutputValueCount(); ++slot)
        {
            EXPECT_EQ (reference.graph.getOutputValueBySlot (slot), generated.graph.getOutputValueBySlot (slot));
            EXPECT_EQ (reference.graph.getDoubleOutputValueBySlot (slot), generated.graph.getDoubleOutputValueBySlot (slot));
            EXPECT_EQ (reference.graph.getIntOutputValueBySlot (slot), generated.graph.getIntOutputValueBySlot (slot));
        }
    }
};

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
