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

TEST (YdspSampleBankTests, RebindsFromCurrentChannelsWithoutChangingAnotherInstance)
{
    YdspPatch patch;
    auto& d = patch.description;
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

    static thread_local const float* current = nullptr;
    patch.kernels.emplace_back().function = [] (void* context)
    {
        auto& ctx = *static_cast<YdspKernelContext*> (context);
        ASSERT_EQ (1, ctx.sampleCount);
        const auto& sample = ctx.samples[0];
        ASSERT_EQ (2, sample.channels);
        ASSERT_EQ (1, sample.frames);
        current = sample.data;
        *static_cast<float*> (ctx.outputs[0]) = (current[0] - current[1]) * sample.sourceRate / ctx.sampleRate;
    };

    auto first = patch.instantiate();
    auto second = patch.instantiate();
    ASSERT_TRUE (first.wasOk()) << first.getErrorMessage();
    ASSERT_TRUE (second.wasOk()) << second.getErrorMessage();
    auto& a = *first.getReference();
    auto& b = *second.getReference();
    {
        AudioBuffer<float> source (2, 1);
        source.setSample (0, 0, 1.0f);
        source.setSample (1, 0, 3.0f);
        for (auto* graph : { &a, &b })
        {
            ASSERT_TRUE (graph->bindSample (source, 48000.0).wasOk());
            ASSERT_TRUE (graph->prepare (48000.0, 1).wasOk());
        }
    }

    float output[1] {};
    YdspOutputBuffer outputs[] { Span<float> (output) };
    ASSERT_EQ (YdspProcessResult::ok, a.process ({ {}, outputs, 1 }));
    ASSERT_EQ (-2.0f, output[0]);
    const float* swapped[] { current + 1, current };
    ASSERT_TRUE (a.bindSample (0, swapped, 1, 24000.0).wasOk());
    const float replacement = 5.0f;
    const float* invalid[] { &replacement, nullptr };
    EXPECT_TRUE (a.bindSample (0, invalid, 1, 96000.0).failed());
    ASSERT_EQ (YdspProcessResult::ok, a.process ({ {}, outputs, 1 }));
    EXPECT_EQ (1.0f, output[0]);
    ASSERT_EQ (YdspProcessResult::ok, b.process ({ {}, outputs, 1 }));
    EXPECT_EQ (-2.0f, output[0]);
}
