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

// Generated from patch/YdspTestPatch.ydsp when building, by tests/CMakeLists.txt
#if __has_include("YdspTestPatch.h")
#include "YdspTestPatch.h"

using namespace yup;

//==============================================================================
class YdspGraphDescriptionTests : public ::testing::Test
{
protected:
    struct Corruption
    {
        const char* reason;
        void (*apply) (YdspGraphDescription&);
    };

    const YdspPatch patch = YdspPatch::fromGenerated<YdspTestPatch>();
};

//==============================================================================
TEST_F (YdspGraphDescriptionTests, AcceptsAGeneratedPatch)
{
    const auto validated = patch.description.validate();
    EXPECT_TRUE (validated.wasOk()) << validated.getErrorMessage();
}

TEST_F (YdspGraphDescriptionTests, TransformsRequireDisjointArraysWithinTheArrayRegion)
{
    auto description = patch.description;
    auto& kernel = *std::find_if (description.kernels.begin(), description.kernels.end(), [] (const auto& k) { return ! k.isInit; });
    kernel.batchFunction = -1;
    kernel.stateScalarSize = 64;
    kernel.stateSize = 64 + 3 * 64 * sizeof (float);
    kernel.transforms = { { 64, 0, 256, false }, { 64, 256, 0, true } };
    ASSERT_TRUE (description.validate().wasOk());

    const YdspTransform invalid[] = {
        { 32, 0, 256, false }, { 96, 0, 256, false }, { 131072, 0, 256, false },
        { 64, -4, 256, false }, { 64, 0, 252, false }, { 64, 0, 260, false },
        { 64, 0, 256, true }, { 64, 260, 0, true }
    };

    for (const auto& transform : invalid)
    {
        kernel.transforms = { transform };
        EXPECT_TRUE (description.validate().failed());
    }
}

TEST_F (YdspGraphDescriptionTests, TransformsFillBothHalvesOfTheSpectrumAndNormalizeTheInverse)
{
    YdspPatch program;
    auto& d = program.description;
    d.processors.emplace_back().name = "Transform";
    d.processors.front().endpoints.emplace_back().kind = YdspEndpointKind::outputStream;
    d.nodes.emplace_back().processor = 0;
    d.topoOrder = { 0 };
    d.outputStreamTypes = { YdspValueType::float32Type };
    d.edges.push_back ({ 0, 0, -1, 0 });
    auto& kernel = d.kernels.emplace_back();
    kernel.processorName = "Transform";
    kernel.function = 0;
    kernel.numOutputs = 1;
    kernel.stateScalarSize = 64;
    program.kernels.emplace_back().function = [] (void* context)
    {
        auto& ctx = *static_cast<YdspKernelContext*> (context);
        auto* samples = static_cast<float*> (ctx.stateArrays) + 1;
        auto* bins = samples + ctx.numSamples;
        samples[1] = 1.0f;
        ctx.transform (ctx.transforms, ctx.stateArrays, 0, 0);
        EXPECT_NEAR (1.0f, bins[0], 1.0e-5f);
        EXPECT_NEAR (-1.0f, bins[ctx.numSamples], 1.0e-5f);
        EXPECT_NEAR (-1.0f, bins[ctx.numSamples / 2 + 1], 1.0e-5f);
        EXPECT_NEAR (1.0f, bins[3 * ctx.numSamples / 2 + 1], 1.0e-5f);
        samples[1] = 0.0f;
        ctx.transform (ctx.transforms, ctx.stateArrays, 1, 1);
        std::copy_n (samples, ctx.numSamples, static_cast<float*> (ctx.outputs[0]));
    };

    for (const int n : { 64, 128 })
    {
        kernel.stateSize = 64 + (1 + 3 * n) * sizeof (float);
        kernel.transforms = { { n, 4, 4 + 4 * n, false }, { n, 4 + 4 * n, 4, true } };
        auto instance = program.instantiate();
        ASSERT_TRUE (instance.wasOk()) << instance.getErrorMessage();
        auto& graph = *instance.getReference();
        ASSERT_TRUE (graph.prepare (48000.0, n).wasOk());
        std::vector<float> samples (static_cast<size_t> (n));
        YdspOutputBuffer outputs[] { Span<float> (samples) };
        YdspProcessRequest request;
        request.numSamples = n;
        request.outputs = Span<YdspOutputBuffer> (outputs, 1);
        ASSERT_EQ (YdspProcessResult::ok, graph.process (request));
        for (size_t i = 0; i < samples.size(); ++i)
            EXPECT_NEAR (i == 1 ? 1.0f : 0.0f, samples[i], 1.0e-5f);
    }
}

TEST_F (YdspGraphDescriptionTests, StateThatFitsInAPageNeverCrossesOne)
{
    YdspPatch program;
    auto& d = program.description;
    d.processors.emplace_back().name = "Probe";
    d.processors.front().endpoints.emplace_back().kind = YdspEndpointKind::outputStream;
    d.nodes.emplace_back().processor = 0;
    d.topoOrder = { 0 };
    d.outputStreamTypes = { YdspValueType::float32Type };
    d.edges.push_back ({ 0, 0, -1, 0 });
    auto& kernel = d.kernels.emplace_back();
    kernel.processorName = "Probe";
    kernel.function = 0;
    kernel.numOutputs = 1;
    kernel.stateScalarSize = 64;

    static thread_local pointer_sized_uint state = 0;
    program.kernels.emplace_back().function = [] (void* context)
    {
        state = reinterpret_cast<pointer_sized_uint> (static_cast<YdspKernelContext*> (context)->state);
    };

    constexpr size_t pageBytes = 16384;
    std::vector<std::unique_ptr<YdspAudioGraph>> graphs; // all alive, so that each state has its own address

    for (const size_t stateSize : { size_t (64), size_t (300), size_t (4160), size_t (12352), pageBytes })
    {
        kernel.stateSize = stateSize;
        for (int i = 0; i < 8; ++i)
        {
            auto instance = program.instantiate();
            ASSERT_TRUE (instance.wasOk()) << instance.getErrorMessage();
            auto& graph = *graphs.emplace_back (std::move (instance.getReference()));
            ASSERT_TRUE (graph.prepare (48000.0, 1).wasOk());

            float sample = 0.0f;
            YdspOutputBuffer outputs[] { Span<float> (&sample, 1) };
            ASSERT_EQ (YdspProcessResult::ok, graph.process ({ {}, outputs, 1 }));
            EXPECT_EQ (0u, state % static_cast<size_t> (ydspStateAlignmentBytes));
            EXPECT_EQ (state / pageBytes, (state + stateSize - 1) / pageBytes) << stateSize << " bytes";
        }
    }
}

TEST_F (YdspGraphDescriptionTests, PersistentSlotsMustBeDisjointAndBounded)
{
    auto description = patch.description;
    auto& kernel = description.kernels.front();
    kernel.stateSize = 65536;
    auto& fields = kernel.persistentState;
    fields = { { "history", YdspValueType::float32Type, 16383, 0 },
               { "cursor", YdspValueType::int32Type, 0, 65532 } };
    ASSERT_TRUE (description.validate().wasOk());
    fields.back().byteOffset = 65528;
    EXPECT_TRUE (description.validate().failed());
    fields.back().byteOffset = 65532;
    fields.back().name = "history";
    EXPECT_TRUE (description.validate().failed());
    fields.back().name = String::repeatedString ("x", 256);
    EXPECT_TRUE (description.validate().failed());

    fields.clear();
    for (int i = 0; i < 256; ++i)
        fields.push_back ({ "slot" + String (i), YdspValueType::int32Type, 0, static_cast<size_t> (i) * 4 });
    ASSERT_TRUE (description.validate().wasOk());
    fields.push_back ({ "extra", YdspValueType::int32Type, 0, 1024 });
    EXPECT_TRUE (description.validate().failed());
}

TEST_F (YdspGraphDescriptionTests, RejectsInconsistentDescriptions)
{
    const Corruption corruptions[] = {
        { "persistent state layout", [] (YdspGraphDescription& d) { d.kernels.front().persistentState.push_back ({ "history", YdspValueType::float32Type, 0, d.kernels.front().stateSize }); } },
        { "64 KiB", [] (YdspGraphDescription& d) { d.kernels.front().persistentState.push_back ({ "history", YdspValueType::float64Type, 8193, 0 }); } },
        { "node that does not exist", [] (YdspGraphDescription& d) { d.edges.front().dstNode = 99; } },
        { "stream that does not exist", [] (YdspGraphDescription& d) { d.edges.front().dstStream = 7; } },
        { "different types", [] (YdspGraphDescription& d) { d.inputStreamTypes.front() = YdspValueType::float64Type; } },
        { "is not connected", [] (YdspGraphDescription& d) { d.edges.erase (d.edges.begin()); } },
        { "processing order", [] (YdspGraphDescription& d) { d.topoOrder.pop_back(); } },
        { "processing order", [] (YdspGraphDescription& d) { d.topoOrder.back() = d.topoOrder.front(); } },
        { "voice count", [] (YdspGraphDescription& d) { d.nodes.front().voiceCount = 0; } },
        { "has a default for", [] (YdspGraphDescription& d) { d.nodes.front().paramDefaults.clear(); } },
        { "parameter connection is out of range", [] (YdspGraphDescription& d) { d.valueEdges.front().srcParam = 5; } },
        { "meter connection is out of range", [] (YdspGraphDescription& d) { d.meterEdges.front().dstMeter = 5; } },
        { "endpoint that does not exist", [] (YdspGraphDescription& d) { d.eventEdges.front().srcEndpoint = -1; } },
        { "has no processor", [] (YdspGraphDescription& d) { d.nodes.front().processor = 5; } },
        { "is wider than its parameter", [] (YdspGraphDescription& d) { d.nodes.front().paramDefaults.front().type = YdspValueType::float64Type; } },
        { "trace message", [] (YdspGraphDescription& d) { d.traceSites.emplace_back().types.push_back (0); } },
    };

    for (const auto& corruption : corruptions)
    {
        SCOPED_TRACE (corruption.reason);

        auto broken = patch;
        corruption.apply (broken.description);

        const auto validated = broken.description.validate();
        EXPECT_TRUE (validated.failed());
        EXPECT_TRUE (validated.getErrorMessage().contains (corruption.reason)) << validated.getErrorMessage();
        EXPECT_TRUE (broken.instantiate().failed());
    }
}

#endif
