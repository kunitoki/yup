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
#include "yup_YdspAllocationCounter.h"

using namespace yup;

class YdspGraphFeedbackTests : public ::testing::Test
{
protected:
    static String patch (StringRef body)
    {
        return String (R"YDSP(
            processor Sum { input stream x, z; output stream y; process { y = x + z; } }
            processor Half { input stream x; output stream y; process { y = x * 0.5; } }
            processor Damp {
                input stream x, z; output stream y;
                func damped (gain: float) : float { return x + z * gain; }
                process { y = damped (0.5); }
            }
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
    checkEcho ("process = x : Sum ~ ((_ <: (_, _)) :> _) : y;", 1, 2.0f);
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

TEST_F (YdspGraphFeedbackTests, CyclesThatCannotFuseStillRun)
{
    // A helper that reads the returned stream itself keeps the cycle out of a single kernel.
    checkEcho ("node d = Damp; connection { x -> d.x; d.y -> [1] -> d.z; d.y -> y; }", 1, 0.5f);
    checkEcho ("node d = Damp; node h = Half; connection { x -> d.x; d.y -> h.x; h.y -> [3] -> d.z; d.y -> y; }", 3, 0.25f);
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

TEST_F (YdspGraphFeedbackTests, RateConvertedReturnMatchesAnExplicitHostSampleHistory)
{
    YdspCompiler compiler;
    auto closed = compiler.compile (patch ("node s = Sum * 2; node h = Half / 2; connection { x -> s.x; s.y -> h.x; h.y -> [3] -> s.z; h.y -> y; }"));
    ASSERT_TRUE (closed.wasOk()) << compiler.getDiagnostics().toString();
    auto graph = std::move (closed).getValue();
    auto open = compiler.compile (patch ("input stream previous; node s = Sum * 2; node h = Half / 2; connection { x -> s.x; previous -> s.z; s.y -> h.x; h.y -> y; }"));
    ASSERT_TRUE (open.wasOk()) << compiler.getDiagnostics().toString();
    auto reference = std::move (open).getValue();
    ASSERT_TRUE (graph->prepare (48000.0, 256).wasOk());
    ASSERT_TRUE (reference->prepare (48000.0, 1).wasOk());
    EXPECT_EQ (reference->getLatencySamples(), graph->getLatencySamples());

    float input[256] { 1.0f };
    float expected[256] {};
    for (int i = 0; i < 256; ++i)
    {
        const float previous = i < 3 ? 0.0f : expected[i - 3];
        const YdspInputBuffer inputs[] { Span<const float> (input + i, 1), Span<const float> (&previous, 1) };
        YdspOutputBuffer outputs[] { Span<float> (expected + i, 1) };
        ASSERT_EQ (reference->process ({ inputs, outputs, 1 }), YdspProcessResult::ok);
    }
    EXPECT_GT (*std::max_element (expected, expected + 256), 0.1f);

    for (const auto& blocks : { std::vector<int> { 1, 13, 95, 147 }, std::vector<int> { 256 } })
    {
        float output[256] {};
        int offset = 0;
        for (const int count : blocks)
        {
            const YdspInputBuffer inputs[] { Span<const float> (input + offset, static_cast<size_t> (count)) };
            YdspOutputBuffer outputs[] { Span<float> (output + offset, static_cast<size_t> (count)) };
#if YUP_ENABLE_ALLOCATION_HOOKS
            yup::test::YdspAllocationCounter counter;
            counter.start();
#endif
            const auto result = graph->process ({ inputs, outputs, count });
#if YUP_ENABLE_ALLOCATION_HOOKS
            const auto allocations = counter.stop();
            EXPECT_EQ (0u, allocations);
#endif
            ASSERT_EQ (result, YdspProcessResult::ok);
            offset += count;
        }
        for (int i = 0; i < 256; ++i)
            EXPECT_NEAR (expected[i], output[i], 1.0e-6f) << i;
        graph->reset();
    }
}

TEST_F (YdspGraphFeedbackTests, MixedRateBanksKeepPrivateHistoryAndExchangeOnlyTheirSums)
{
    YdspCompiler compiler;
    auto result = compiler.compile (R"YDSP(
        processor Voice {
            input event midi;
            input stream previous, shared;
            output stream out;
            input parameter float gain = 0.0;
            state float level;
            event midi (e: noteOn) { level = 1.0; }
            process { out = level + previous * 0.125 + shared * gain; }
        }
        graph Bank {
            node v = Voice * 2;
            input v.midi; input v.shared; output v.out;
            connection { v.out -> [1] -> v.previous; }
        }
        graph Main [[ main ]] {
            node a = Bank[2]; node b = Bank[3];
            input event midi; output b.out;
            connection { midi -> a.midi; midi -> b.midi; a.out -> b.shared; b.out -> [3] -> a.shared; }
        }
    )YDSP");
    ASSERT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();
    auto graph = std::move (result).getValue();
    ASSERT_TRUE (graph->prepare (48000.0, 127).wasOk());
    const YdspAutomationEvent steps[] { { graph->getParameterSlot ("a.v.gain"), 17, 0.25f },
                                        { graph->getParameterSlot ("b.v.gain"), 19, 0.25f } };
    MidiBuffer notes;
    notes.addEvent (MidiMessage::noteOn (1, 60, 0.8f), 4);
    const MidiBuffer* events[] { &notes };
    float samples[127] {};
    YdspOutputBuffer outputs[] { Span<float> (samples) };
    ASSERT_EQ (YdspProcessResult::ok, graph->process ({ {}, outputs, 127, events, steps }));
    for (int i = 0; i < 4; ++i)
        EXPECT_EQ (0.0f, samples[i]);
    for (int block = 0; block < 15; ++block)
        ASSERT_EQ (YdspProcessResult::ok, graph->process ({ {}, outputs, 127 }));

    // At DC: 0.875 a = 1 + 2 * 0.25 b; 0.875 b = 1 + 3 * 0.25 a.
    EXPECT_NEAR (4.16f, samples[126], 0.005f);
}

TEST_F (YdspGraphFeedbackTests, CompensationStaysAtTheJoinInsideAFeedbackLoop)
{
    YdspCompiler compiler;
    auto result = compiler.compile (R"YDSP(
        processor Slow [[ latency: 1 ]] {
            input stream x; output stream y;
            state float previous;
            process { y = previous; previous = x; }
        }
        processor Sum { input stream x, z; output stream y; process { y = x + z; } }
        graph G {
            input stream x; output stream y;
            node slow = Slow; node a = Sum; node b = Sum;
            connection {
                x -> a.x; b.y -> [1] -> a.z;
                x -> slow.x; slow.y -> b.z; a.y -> b.x;
                b.y -> y;
            }
        }
    )YDSP");
    ASSERT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();
    auto graph = std::move (result).getValue();
    ASSERT_TRUE (graph->prepare (48000.0, 6).wasOk());
    EXPECT_EQ (1, graph->getLatencySamples());
    float impulse[6] { 1.0f };
    float samples[6] {};
    const YdspInputBuffer inputs[] { Span<const float> (impulse) };
    YdspOutputBuffer outputs[] { Span<float> (samples) };
    ASSERT_EQ (YdspProcessResult::ok, graph->process ({ inputs, outputs, 6 }));
    for (int i = 0; i < 6; ++i)
        EXPECT_EQ (i % 2 == 0 ? 0.0f : 2.0f, samples[i]) << i;
}

TEST_F (YdspGraphFeedbackTests, ConversionLatencyNeverSubstitutesForAnExplicitDelay)
{
    YdspCompiler compiler;
    EXPECT_FALSE (compiler.compile (patch ("node s = Sum * 2; connection { x -> s.x; s.y -> s.z; s.y -> y; }")).wasOk());
    EXPECT_TRUE (compiler.getDiagnostics().toString().contains ("zero-delay")) << compiler.getDiagnostics().toString();
}

TEST_F (YdspGraphFeedbackTests, ReleasedVoicesRenderAndAccumulateMetersUntilTheBlockBoundary)
{
    YdspCompiler compiler;
    auto result = compiler.compile (R"YDSP(
        processor Voice {
            input event midi;
            input stream previous;
            output stream out;
            output parameter float level [[ aggregate: peak ]];
            output parameter float64 total [[ aggregate: sum ]];
            output parameter float last;
            state int active [[ role: voiceActivity ]];
            state float value;
            event midi (e: noteOn) { active = 1; value = e.pitch - 64.0; }
            event midi (e: noteOff) { active = 0; }
            process { out = value; level = level + value; total = total + float64 (value); last = previous; }
        }
        graph Main {
            node v = Voice[2];
            input v.midi; output v.out;
            connection { v.out -> [1] -> v.previous; }
        }
    )YDSP");
    ASSERT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();
    auto graph = std::move (result).getValue();
    ASSERT_TRUE (graph->prepare (48000.0, 8).wasOk());
    MidiBuffer notes;
    notes.addEvent (MidiMessage::noteOn (1, 60, 0.8f), 1);
    notes.addEvent (MidiMessage::noteOn (1, 65, 0.8f), 3);
    notes.addEvent (MidiMessage::noteOff (1, 60), 4);
    notes.addEvent (MidiMessage::noteOff (1, 65), 5);
    const MidiBuffer* events[] { &notes };
    float samples[8] {};
    YdspOutputBuffer outputs[] { Span<float> (samples) };
    ASSERT_EQ (YdspProcessResult::ok, graph->process ({ {}, outputs, 8, events }));
    for (int i = 0; i < 8; ++i)
        EXPECT_EQ (i < 1 ? 0.0f : i < 3 ? -4.0f : -3.0f, samples[i]) << i;
    EXPECT_FLOAT_EQ (28.0f, graph->getOutputValue ("v.level"));
    EXPECT_DOUBLE_EQ (-23.0, graph->getDoubleOutputValue ("v.total"));
    EXPECT_FLOAT_EQ (-3.0f, graph->getOutputValue ("v.last"));

    ASSERT_EQ (YdspProcessResult::ok, graph->process ({ {}, outputs, 8 }));
    for (const auto sample : samples)
        EXPECT_EQ (0.0f, sample);
    EXPECT_FLOAT_EQ (0.0f, graph->getOutputValue ("v.level"));
    EXPECT_DOUBLE_EQ (0.0, graph->getDoubleOutputValue ("v.total"));
    EXPECT_FLOAT_EQ (-3.0f, graph->getOutputValue ("v.last"));
}

TEST_F (YdspGraphFeedbackTests, AcyclicBankReturnBroadcastsTheCompleteSumAlongsidePrivateSamples)
{
    YdspCompiler compiler;
    auto result = compiler.compile (R"YDSP(
        processor Voice {
            input event midi; output stream out;
            state float value;
            event midi (e: noteOn) { value = e.pitch - 59.0; }
            process { out = value; }
        }
        processor Send { input stream x; output stream send; process { send = x; } }
        processor Gain { input stream dry, shared; output stream wet; process { wet = dry * shared; } }
        graph Bank {
            node v = Voice; node s = Send; node g = Gain;
            input v.midi; input g.shared; output s.send; output g.wet;
            connection { v.out -> s.x; s.send -> g.dry; }
        }
        graph Main [[ main ]] {
            node bank = Bank[2];
            input bank.midi; output bank.wet;
            connection { bank.send -> bank.shared; }
        }
    )YDSP");
    ASSERT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();
    auto graph = std::move (result).getValue();
    ASSERT_TRUE (graph->prepare (48000.0, 4).wasOk());
    MidiBuffer notes;
    notes.addEvent (MidiMessage::noteOn (1, 60, 0.8f), 0);
    notes.addEvent (MidiMessage::noteOn (1, 61, 0.8f), 2);
    const MidiBuffer* events[] { &notes };
    float samples[4] {};
    YdspOutputBuffer outputs[] { Span<float> (samples) };
    ASSERT_EQ (YdspProcessResult::ok, graph->process ({ {}, outputs, 4, events }));
    for (int i = 0; i < 4; ++i)
        EXPECT_EQ (i < 2 ? 1.0f : 9.0f, samples[i]) << i;
}

TEST_F (YdspGraphFeedbackTests, LowRateFeedbackLatchesNotesAndMetersOnTheHostFrameCompletingEachTick)
{
    YdspCompiler compiler;
    auto result = compiler.compile (R"YDSP(
        processor Voice {
            input event midi;
            input stream previous;
            output stream out;
            output parameter float total [[ aggregate: sum ]];
            output parameter float accumulated [[ aggregate: sum ]];
            state float level;
            event midi (e: noteOn) { level = e.pitch - 59.0; }
            process {
                out = level + previous * 0.25;
                total = level * float (hostTimeInSamples);
                accumulated = accumulated + level;
            }
        }
        graph Main {
            node v = Voice[2] / 4;
            input v.midi; output v.out;
            connection { v.out -> [1] -> v.previous; }
        }
    )YDSP");
    ASSERT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();
    auto graph = std::move (result).getValue();
    const auto& report = graph->getExecutionReport();
    EXPECT_FALSE (report.getPrepared());
    ASSERT_EQ (1u, report.getEventHandlers().size());
    EXPECT_EQ ("midi", report.getEventHandlers().front().eventInput);
    ASSERT_TRUE (graph->prepare (44100.0, 16, 12, 7, 4, 9).wasOk());
    ASSERT_TRUE (report.getPrepared());
    EXPECT_EQ (8, report.getPrepared()->maxVoiceFrames);
    EXPECT_EQ (32, report.getPrepared()->feedbackVoiceFrames);
    EXPECT_EQ (9, report.getPrepared()->scheduledSlots);
    EXPECT_EQ (7, report.getPrepared()->maxAutomationPerNodePerBlock);
    EXPECT_GE (report.getPrepared()->handlerSlots, 24);
    EXPECT_GE (report.getPrepared()->outputEventSlots, 4);
    EXPECT_EQ (8, report.getPrepared()->voiceScratchBytes);
    EXPECT_GT (report.getPrepared()->rateBufferBytes, 0);
    EXPECT_GT (report.getPrepared()->delayBytes, 0);
    EXPECT_FALSE (graph->prepare (48000.0, 0).wasOk());
    EXPECT_EQ (16, report.getPrepared()->maxBlockSize);
    ASSERT_TRUE (graph->prepare (48000.0, 5).wasOk());
    EXPECT_EQ (4, report.getPrepared()->maxVoiceFrames);
    EXPECT_EQ (10, report.getPrepared()->feedbackVoiceFrames);
    MidiBuffer notes;
    notes.addEvent (MidiMessage::noteOn (1, 60, 0.8f), 3);
    notes.addEvent (MidiMessage::noteOn (1, 61, 0.8f), 4);
    const MidiBuffer* events[] { &notes };
    float samples[5] {};
    YdspOutputBuffer outputs[] { Span<float> (samples) };
    AudioPlayHead::PositionInfo seek;
    seek.setIsPlaying (true);
    seek.setTimeInSamples (100);
    const YdspTransportChange changes[] { { 2, &seek } };
    YdspProcessRequest first { {}, outputs, 5, events };
    first.transportChanges = changes;
    ASSERT_EQ (YdspProcessResult::ok, graph->process (first));
    EXPECT_FLOAT_EQ (101.0f, graph->getOutputValue ("v.total"));
    YdspProcessRequest second { {}, outputs, 3 };
    second.transport = &seek;
    second.transportSampleOffset = 3;
    ASSERT_EQ (YdspProcessResult::ok, graph->process (second));
    EXPECT_FLOAT_EQ (3.0f * 105.0f, graph->getOutputValue ("v.total"));
    EXPECT_FLOAT_EQ (3.0f, graph->getOutputValue ("v.accumulated"));

    ASSERT_EQ (YdspProcessResult::ok, graph->process ({ {}, outputs, 3 }));
    EXPECT_FLOAT_EQ (3.0f, graph->getOutputValue ("v.accumulated")); // no tick
    ASSERT_EQ (YdspProcessResult::ok, graph->process ({ {}, outputs, 5 }));
    EXPECT_FLOAT_EQ (6.0f, graph->getOutputValue ("v.accumulated")); // two ticks
}

TEST_F (YdspGraphFeedbackTests, RejectsAnInstantaneousSubcycleEvenWithAnotherDelayedPath)
{
    YdspCompiler compiler;
    EXPECT_FALSE (compiler.compile (patch ("node h = Half; node s = Sum; connection { x -> s.x; s.y -> h.x; h.y -> s.z; s.y -> [1] -> s.z; s.y -> y; }")).wasOk());
    EXPECT_TRUE (compiler.getDiagnostics().toString().contains ("zero-delay")) << compiler.getDiagnostics().toString();
}
