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
