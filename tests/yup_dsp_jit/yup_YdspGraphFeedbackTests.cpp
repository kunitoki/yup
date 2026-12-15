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

class YdspGraphFeedbackTests : public ::testing::Test
{
protected:
    static String patch (StringRef body)
    {
        return String (R"YDSP(
            processor Sum { input stream x, z; output stream y; process { y = x + z; } }
            processor Half { input stream x; output stream y; process { y = x * 0.5; } }
            graph Stage {
                node s = Sum;
                input s.x;
                input stream z;
                output s.y;
                connection { z -> [2] -> s.z; }
            }
            graph Wrapper { node stage = Stage; input stage.x; input stage.z; output stage.y; }
            graph Scale { node h = Half; input h.x; output h.y; }
            graph Routed {
                node s = Sum;
                input s.x; input s.z;
                output s.y;
                input stream send; output stream back;
                connection { send -> [2] -> back; }
            }
            graph G [[ main ]] { input stream x; output stream y;
        )YDSP") + body + " }";
    }

    void checkEcho (StringRef body, int delay, float gain)
    {
        YdspCompiler compiler;
        auto result = compiler.compile (patch (body));
        ASSERT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();
        auto graph = std::move (result).getValue();
        ASSERT_TRUE (graph->prepare (48000.0, 32).wasOk());

        for (const bool split : { true, false })
        {
            float input[32] { 1.0f };
            float output[32] {};
            int offset = 0;
            for (const int count : split ? std::vector<int> { 1, 5, 17, 9 } : std::vector<int> { 32 })
            {
                const YdspInputBuffer inputs[] { Span<const float> (input + offset, static_cast<size_t> (count)) };
                YdspOutputBuffer outputs[] { Span<float> (output + offset, static_cast<size_t> (count)) };
                ASSERT_EQ (graph->process (YdspProcessRequest { inputs, outputs, count }), YdspProcessResult::ok);
                offset += count;
            }

            float amplitude = 1.0f;
            for (int i = 0; i < 32; ++i)
            {
                EXPECT_EQ (output[i], i % delay == 0 ? amplitude : 0.0f) << i;
                if (i % delay == 0)
                    amplitude *= gain;
            }
            graph->reset();
        }
    }
};

TEST_F (YdspGraphFeedbackTests, RecursionReturnsThePreviousSample)
{
    checkEcho ("process = x : Sum ~ Half : y;", 1, 0.5f);
    checkEcho ("process = x : Sum ~ _ : y;", 1, 1.0f);
}

TEST_F (YdspGraphFeedbackTests, DelayedEdgesReadHistoryBeforeWritingTheCurrentSample)
{
    checkEcho ("node h = Half; node s = Sum; connection { x -> s.x; s.y -> h.x; h.y -> [3] -> s.z; s.y -> y; }", 3, 0.5f);
    checkEcho ("node s = Sum; connection { x -> s.x; s.y -> [5] -> s.z; s.y -> y; }", 5, 1.0f);
    checkEcho ("node h = Half; node s = Sum; connection { x -> s.x; s.y -> [2] -> h.x; h.y -> [3] -> s.z; s.y -> y; }", 5, 0.5f);
}

TEST_F (YdspGraphFeedbackTests, ResolvesFeedbackAfterInliningNestedPorts)
{
    checkEcho ("node s = Wrapper; connection { x -> s.x; s.y -> s.z; s.y -> y; }", 2, 1.0f);
    checkEcho ("node s = Wrapper; connection { x -> s.x; s.y -> [3] -> s.z; s.y -> y; }", 5, 1.0f);
    checkEcho ("node s = Wrapper; node h = Scale; connection { x -> s.x; s.y -> h.x; h.y -> s.z; s.y -> y; }", 2, 0.5f);
    checkEcho ("node s = Wrapper; node h = Scale; process = x : s ~ h : y;", 3, 0.5f);
    checkEcho ("node s = Routed; connection { x -> s.x; s.y -> s.send; s.back -> [1] -> s.z; s.y -> y; }", 3, 1.0f);
}

TEST_F (YdspGraphFeedbackTests, RejectsWireOnlyLoopsAndOverflowingSplicedDelays)
{
    YdspCompiler compiler;
    EXPECT_FALSE (compiler.compile (patch ("node s = Routed; connection { x -> s.x; x -> s.z; s.back -> s.send; s.y -> y; }")).wasOk());
    EXPECT_TRUE (compiler.getDiagnostics().toString().contains ("wire-only")) << compiler.getDiagnostics().toString();
    EXPECT_FALSE (compiler.compile (patch ("node s = Wrapper; connection { x -> s.x; s.y -> [2147483647] -> s.z; s.y -> y; }")).wasOk());
    EXPECT_TRUE (compiler.getDiagnostics().toString().contains ("Combined stream delay")) << compiler.getDiagnostics().toString();
}

TEST_F (YdspGraphFeedbackTests, RejectsInstantaneousCycleAcrossSubgraphPorts)
{
    YdspCompiler compiler;
    EXPECT_FALSE (compiler.compile (patch ("node s = Sum; node h = Scale; connection { x -> s.x; s.y -> h.x; h.y -> s.z; s.y -> y; }")).wasOk());
    EXPECT_TRUE (compiler.getDiagnostics().toString().contains ("zero-delay")) << compiler.getDiagnostics().toString();
}

TEST_F (YdspGraphFeedbackTests, RejectsRateConversionInsideTheCycle)
{
    YdspCompiler compiler;
    EXPECT_FALSE (compiler.compile (patch ("node s = Sum * 2; connection { x -> s.x; s.y -> [1] -> s.z; s.y -> y; }")).wasOk());
    EXPECT_TRUE (compiler.getDiagnostics().toString().contains ("at graph rate")) << compiler.getDiagnostics().toString();
}

TEST_F (YdspGraphFeedbackTests, RejectsAnInstantaneousSubcycleEvenWithAnotherDelayedPath)
{
    YdspCompiler compiler;
    EXPECT_FALSE (compiler.compile (patch ("node h = Half; node s = Sum; connection { x -> s.x; s.y -> h.x; h.y -> s.z; s.y -> [1] -> s.z; s.y -> y; }")).wasOk());
    EXPECT_TRUE (compiler.getDiagnostics().toString().contains ("zero-delay")) << compiler.getDiagnostics().toString();
}
