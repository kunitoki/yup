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
#include "yup_YdspTestPatches.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <iostream>
#include <limits>
#include <vector>

namespace yup::test
{

using patches::exampleSynthsFolder;

namespace
{

struct ElectricPianoDefaultParam
{
    const char* name;
    double value;
};

} // namespace

//==============================================================================

class YdspExamplePatchTests : public ::testing::Test
{
protected:
    void SetUp() override
    {
        if (! exampleSynthsFolder().isDirectory())
            GTEST_SKIP() << "example synth folder not available on this platform";
    }

    // Compiles one patch with its own path as the import base, which is what the
    // demo app does, so a patch's relative `import fx.Delay` resolves.
    std::unique_ptr<YdspAudioGraph> compilePatch (const File& patchFile, YdspCompiler& compiler, YdspCompileOptions options = {})
    {
        auto result = compiler.compile (patchFile.loadFileAsString(), options, patchFile.getFullPathName());

        EXPECT_TRUE (result.wasOk())
            << patchFile.getFileName() << ":\n"
            << compiler.getDiagnostics().toString();

        if (! result.wasOk())
            return {};

        return std::move (result).getValue();
    }

    void testPatch (const char* patchName)
    {
        const auto patchFile = exampleSynthsFolder().getChildFile (patchName);
        ASSERT_TRUE (patchFile.existsAsFile()) << patchName;

        for (const bool fastMath : { false, true })
        {
            SCOPED_TRACE (::testing::Message() << patchName << ", fastMath=" << fastMath);
            YdspCompileOptions options;
            options.fastMath = fastMath;
            YdspCompiler compiler;
            auto graph = compilePatch (patchFile, compiler, options);
            ASSERT_NE (nullptr, graph);
            EXPECT_GT (graph->getParameterCount(), 0);
            ASSERT_EQ (graph->getInputStreamCount(), 0);
            ASSERT_EQ (graph->getEventInputCount(), 1);
            const auto channels = graph->getOutputStreamCount();
            ASSERT_GE (channels, 1);
            ASSERT_LE (channels, 2);

            constexpr int blockSize = 256;
            ASSERT_TRUE (graph->prepare (48000.0, blockSize).wasOk());
            float audio[2][blockSize] {};
            YdspOutputBuffer outputs[] { Span<float> (audio[0]), Span<float> (audio[1]) };
            MidiBuffer midi;
            const MidiBuffer* events[] { &midi };
            midi.addEvent (MidiMessage::noteOn (1, 60, 0.8f), 0);

            constexpr int releaseBlock = 64;
            constexpr int tailBlock = releaseBlock + 192; // Just over a second after note-off.
            float peak = 0.0f, latePeak = 0.0f;
            for (int block = 0; block < tailBlock + 32; ++block)
            {
                if (block == releaseBlock)
                    midi.addEvent (MidiMessage::noteOff (1, 60), 0);

                ASSERT_EQ (YdspProcessResult::ok, graph->process ({ {}, Span<YdspOutputBuffer> (outputs, channels), blockSize, events, {} }));
                midi.clear();

                for (int channel = 0; channel < channels; ++channel)
                    for (const auto sample : audio[channel])
                    {
                        ASSERT_TRUE (std::isfinite (sample));
                        peak = std::max (peak, std::abs (sample));
                        if (block >= tailBlock)
                            latePeak = std::max (latePeak, std::abs (sample));
                    }
            }

            EXPECT_GT (peak, 0.01f);
            EXPECT_LT (peak, 1.0f);
            EXPECT_LT (latePeak, peak * 0.1f) << "Still loud a second after note-off";
        }
    }

    static float measureHeldNote (YdspAudioGraph& graph, std::vector<float>& energy)
    {
        constexpr double sampleRate = 44100.0;
        constexpr int blockSize = 256;
        constexpr int numBlocks = 96; // 0.56 s of held note at 44100 / 256

        graph.prepare (sampleRate, blockSize);

        std::vector<float> left (blockSize, 0.0f);
        std::vector<float> right (blockSize, 0.0f);

        YdspOutputBuffer outputs[] = {
            Span<float> (left.data(), left.size()),
            Span<float> (right.data(), right.size())
        };

        MidiBuffer midi;
        midi.addEvent (MidiMessage::noteOn (1, 60, 0.8f), 0);

        energy.assign (static_cast<size_t> (numBlocks), 0.0f);

        for (int block = 0; block < numBlocks; ++block)
        {
            const yup::MidiBuffer* processEventInputs[] { &midi };

            graph.process (yup::YdspProcessRequest {
                {},
                Span<YdspOutputBuffer> (outputs, 2),
                blockSize,
                yup::Span<const yup::MidiBuffer*> (processEventInputs, graph.getEventInputCount() > 0 ? 1 : 0),
                {}
            });

            midi.clear();

            for (int i = 0; i < blockSize; ++i)
            {
                const auto l = left[static_cast<size_t> (i)];
                const auto r = right[static_cast<size_t> (i)];
                energy[static_cast<size_t> (block)] += l * l + r * r;
            }
        }

        return energy[0];
    }

    template <typename Sample>
    void checkUnitsLibrary (const char* type)
    {
        const auto source = String (R"YDSP(
            import std.math.Units as units;
            processor Probe {
                input stream Scalar pitch;
                input stream Scalar frequency;
                input stream Scalar level;
                input stream Scalar amplitude;
                input stream Scalar seconds;
                input stream Scalar samples;
                output stream Scalar hzOut;
                output stream Scalar midiOut;
                output stream Scalar amplitudeOut;
                output stream Scalar dbOut;
                output stream Scalar samplesOut;
                output stream Scalar secondsOut;
                process {
                    hzOut = units.midiToHz (pitch);
                    midiOut = units.hzToMidi (frequency);
                    amplitudeOut = units.dbToAmplitude (level);
                    dbOut = units.amplitudeToDb (amplitude);
                    samplesOut = units.secondsToSamples (seconds, Scalar (sampleRate));
                    secondsOut = units.samplesToSeconds (samples, Scalar (sampleRate));
                }
            }
            graph Main {
                node p = Probe;
                input p.pitch;
                input p.frequency;
                input p.level;
                input p.amplitude;
                input p.seconds;
                input p.samples;
                output p.hzOut;
                output p.midiOut;
                output p.amplitudeOut;
                output p.dbOut;
                output p.samplesOut;
                output p.secondsOut;
            }
        )YDSP").replace ("Scalar", type);

        YdspCompiler compiler;
        YdspCompileOptions options;
        options.fastMath = false;
        auto compiled = compiler.compile (source, options);
        ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();
        auto& graph = *compiled.getReference();

        constexpr int frames = 4;
        const Sample pitch[] { 57, 69, 81, 69.5 };
        const Sample frequency[] { 220, 440, 880, Sample (440 * std::exp2 (1.0 / 24)) };
        const Sample level[] { -20, 0, 20, -40 };
        const Sample amplitude[] { Sample (0.1), 1, 10, Sample (0.01) };
        const Sample seconds[] { -0.125, 0, 0.125, 1 };
        const Sample samples[] { -5512.5, 0, 5512.5, 44100 };
        const YdspInputBuffer inputs[] { Span<const Sample> (pitch), Span<const Sample> (frequency),
                                         Span<const Sample> (level), Span<const Sample> (amplitude),
                                         Span<const Sample> (seconds), Span<const Sample> (samples) };
        Sample rendered[6][frames] {};
        std::vector<YdspOutputBuffer> outputs;
        for (auto& channel : rendered)
            outputs.emplace_back (Span<Sample> (channel, frames));

        ASSERT_TRUE (graph.prepare (44100.0, frames).wasOk());
        ASSERT_EQ (YdspProcessResult::ok, graph.process (YdspProcessRequest { inputs, outputs, frames }));

        const Sample* expected[] { frequency, pitch, amplitude, level, samples, seconds };
        for (int channel = 0; channel < 6; ++channel)
            for (int i = 0; i < frames; ++i)
            {
                SCOPED_TRACE (::testing::Message() << "channel=" << channel << ", frame=" << i);
                const auto value = expected[channel][i];
                EXPECT_NEAR (value, rendered[channel][i], 8 * std::numeric_limits<Sample>::epsilon() * std::abs (value));
            }
    }

    template <typename Sample>
    void checkDynamicsLibrary (const char* type)
    {
        const auto source = String (R"YDSP(
            import std.synth.Dynamics as dyn;
            import std.math.Units as units;
            processor Probe {
                input stream Scalar x, db;
                output stream Scalar peak, instant, soft, hard, bypass;
                state Scalar level;
                process {
                    level = dyn.envelopeFollower (level, x, Scalar (2), Scalar (4));
                    peak = level;
                    instant = dyn.envelopeFollower (level, x, Scalar (0), Scalar (-1));
                    soft = units.dbToAmplitude (dyn.compressorGainDb (db, Scalar (-12), Scalar (4), Scalar (8)));
                    hard = dyn.compressorGainDb (db, Scalar (-12), Scalar (4), Scalar (0));
                    bypass = dyn.compressorGainDb (db, Scalar (-12), Scalar (1), Scalar (8));
                }
            }
            graph Main {
                node p = Probe;
                input p.x;
                input p.db;
                output p.peak;
                output p.instant;
                output p.soft;
                output p.hard;
                output p.bypass;
            }
        )YDSP").replace ("Scalar", type);

        YdspCompiler compiler;
        YdspCompileOptions options;
        options.fastMath = false;
        auto compiled = compiler.compile (source, options);
        ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();
        auto& graph = *compiled.getReference();

        constexpr int frames = 8;
        const Sample x[] { -1, 1, -1, 1, 0, 0, 0, 0 };
        const Sample db[] { -20, -16, -14, -12, -10, -8, -4, 0 };
        const YdspInputBuffer inputs[] { Span<const Sample> (x), Span<const Sample> (db) };
        Sample peak[frames] {}, instant[frames] {}, soft[frames] {}, hard[frames] {}, bypass[frames] {};
        YdspOutputBuffer outputs[] { Span<Sample> (peak), Span<Sample> (instant), Span<Sample> (soft), Span<Sample> (hard), Span<Sample> (bypass) };
        ASSERT_TRUE (graph.prepare (48000.0, frames).wasOk());
        ASSERT_EQ (YdspProcessResult::ok, graph.process (YdspProcessRequest { inputs, outputs, frames }));

        const double softDb[] { 0, 0, -0.1875, -0.75, -1.6875, -3, -6, -9 };
        const double hardDb[] { 0, 0, 0, 0, -1.5, -3, -6, -9 };
        const auto tolerance = 16 * std::numeric_limits<Sample>::epsilon();
        for (int i = 0; i < frames; ++i)
        {
            SCOPED_TRACE (i);
            const auto expected = i < 4 ? 1 - std::exp (-(i + 1) / 2.0) : (1 - std::exp (-2.0)) * std::exp (-(i - 3) / 4.0);
            EXPECT_NEAR (expected, peak[i], tolerance);
            EXPECT_EQ (std::abs (x[i]), instant[i]);
            EXPECT_NEAR (std::pow (10.0, softDb[i] / 20), soft[i], tolerance);
            EXPECT_NEAR (hardDb[i], hard[i], tolerance);
            EXPECT_EQ (0, bypass[i]);
        }
    }

    template <typename Sample>
    void checkInterpolationLibrary (const char* type)
    {
        const auto source = String (R"YDSP(
            import std.math.Interpolation as interp;
            processor Probe {
                input stream Scalar t;
                output stream Scalar hermiteOut;
                output stream Scalar lagrangeOut;
                process {
                    hermiteOut = interp.hermite (Scalar (3), Scalar (4), Scalar (9), Scalar (24), t);
                    lagrangeOut = interp.lagrange (Scalar (3), Scalar (4), Scalar (9), Scalar (24), t);
                }
            }
            graph Main {
                node p = Probe;
                input p.t;
                output p.hermiteOut;
                output p.lagrangeOut;
            }
        )YDSP").replace ("Scalar", type);

        YdspCompiler compiler;
        auto compiled = compiler.compile (source);
        ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();
        auto& graph = *compiled.getReference();

        constexpr int frames = 5;
        const Sample offsets[] { 0, Sample (0.3), 0.5, 0.75, 1 };
        const YdspInputBuffer inputs[] { Span<const Sample> (offsets) };
        Sample hermite[frames] {}, lagrange[frames] {};
        YdspOutputBuffer outputs[] { Span<Sample> (hermite), Span<Sample> (lagrange) };
        ASSERT_TRUE (graph.prepare (44100.0, frames).wasOk());
        ASSERT_EQ (YdspProcessResult::ok, graph.process (YdspProcessRequest { inputs, outputs, frames }));

        // For x^3 + 2x^2 + 2x + 4, both centered slopes exceed the exact derivative by one.
        for (int i = 0; i < frames; ++i)
        {
            const double t = offsets[i];
            const auto cubic = t * t * t + 2 * t * t + 2 * t + 4;
            const auto tolerance = 16 * std::numeric_limits<Sample>::epsilon();
            EXPECT_NEAR (cubic + t * (1 - t) * (1 - 2 * t), hermite[i], tolerance) << t;
            EXPECT_NEAR (cubic, lagrange[i], tolerance) << t;
        }
    }

    template <typename Sample>
    void checkAnalysisLibrary (const char* type)
    {
        const auto source = String (R"YDSP(
            import std.synth.Analysis as analysis;
            graph Meter {
                input stream Scalar x;
                node level = analysis.RunningPower (Window = 5, Sample = Scalar);
                node hold = analysis.PeakHold (HoldSamples = 2, Sample = Scalar);
                output level.power;
                output level.rms;
                output hold.peak;
                connection { x -> level.in; x -> hold.in; }
            }
        )YDSP").replace ("Scalar", type);

        YdspCompiler compiler;
        auto compiled = compiler.compile (source);
        ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();
        auto& graph = *compiled.getReference();
        ASSERT_TRUE (graph.prepare (48000.0, 7).wasOk());

        const Sample signal[] { -1, 0.5, 1, 0, 0.25, -0.5, -1, 0.1f, 0, 0, 0, 0, 0, 0.75 };
        const Sample peaks[] { 1, 1, 1, 1, 1, 0.5, 1, 1, 1, 0, 0, 0, 0, 0.75 };
        const Sample silence[7] {};
        Sample power[7] {}, rms[7] {}, peak[7] {};
        YdspOutputBuffer outputs[] { Span<Sample> (power), Span<Sample> (rms), Span<Sample> (peak) };
        int offset = 0;
        for (const int frames : { 1, 3, 2, 7, 1 })
        {
            const YdspInputBuffer inputs[] { Span<const Sample> (signal + offset, frames) };
            ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, frames }));
            for (int i = 0; i < frames; ++i, ++offset)
            {
                SCOPED_TRACE (offset);
                double energy = 0;
                for (int j = std::max (0, offset - 4); j <= offset; ++j)
                    energy += static_cast<double> (signal[j]) * signal[j];

                constexpr auto tolerance = 8 * std::numeric_limits<Sample>::epsilon();
                EXPECT_NEAR (power[i], energy / 5, tolerance);
                EXPECT_NEAR (rms[i], std::sqrt (energy / 5), tolerance);
                EXPECT_EQ (peak[i], peaks[offset]);
            }
        }

        graph.reset();
        const YdspInputBuffer inputs[] { Span<const Sample> (silence) };
        ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, 7 }));
        for (int i = 0; i < 7; ++i)
        {
            EXPECT_EQ (power[i], 0);
            EXPECT_EQ (rms[i], 0);
            EXPECT_EQ (peak[i], 0);
        }
    }

    template <typename Sample>
    void checkFilterLibrary (const char* type)
    {
        const auto source = String (R"YDSP(
            import std.synth.Filters as filters;
            processor Probe {
                input stream Sample x;
                input parameter float hz = 12000.0;
                input parameter float high = 0.0;
                input parameter float q = 1.0;
                output stream Sample first, second;
                state Sample z, z1, z2;
                process {
                    let (b0, b1, a1) = filters.onePoleCoefficients (Sample (hz), high > 0.0);
                    let (c0, c1, c2, d1, d2) = filters.biquadCoefficients (Sample (hz), Sample (q), high > 0.0);
                    let (y, next) = filters.onePole (x, z, b0, b1, a1);
                    let (v, next1, next2) = filters.biquad (x, z1, z2, c0, c1, c2, d1, d2);
                    first = y;
                    second = v;
                    z = next;
                    z1 = next1;
                    z2 = next2;
                }
            }
            graph Main {
                node p = Probe;
                input p.x;
                output p.first;
                output p.second;
            }
        )YDSP").replace ("Sample", type);

        YdspCompiler compiler;
        auto compiled = compiler.compile (source);
        ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();
        auto& graph = *compiled.getReference();

        constexpr int32 frames = 256;
        Sample x[frames] {}, first[frames] {}, second[frames] {};
        const YdspInputBuffer inputs[] { Span<const Sample> (x, frames) };
        YdspOutputBuffer outputs[] { Span<Sample> (first, frames), Span<Sample> (second, frames) };
        ASSERT_TRUE (graph.prepare (48000.0, frames).wasOk());

        constexpr auto tolerance = 64 * std::numeric_limits<Sample>::epsilon();
        for (const bool high : { false, true })
        {
            SCOPED_TRACE (high);
            for (const float hz : { 12000.0f, 6000.0f, 0.0f, 24000.0f })
            {
                SCOPED_TRACE (hz);
                graph.reset();
                graph.setParameter ("p.hz", hz);
                graph.setParameter ("p.high", high ? 1.0f : 0.0f);
                graph.setParameter ("p.q", hz == 6000.0f ? 2.0f : 1.0f);
                x[0] = 1;
                ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, frames }));

                if (hz == 12000.0f)
                {
                    // At a quarter of the rate, k = 1 and the biquad denominator is 1 + z^-2 / 3.
                    const auto sign = high ? -1.0 : 1.0;
                    EXPECT_NEAR (first[0], 0.5, tolerance);
                    EXPECT_NEAR (first[1], sign * 0.5, tolerance);
                    EXPECT_NEAR (first[2], 0.0, tolerance);
                    EXPECT_NEAR (second[0], 1.0 / 3.0, tolerance);
                    EXPECT_NEAR (second[1], sign * 2.0 / 3.0, tolerance);
                    EXPECT_NEAR (second[2], 2.0 / 9.0, tolerance);
                    EXPECT_NEAR (second[3], -sign * 2.0 / 9.0, tolerance);
                }
                else if (hz == 6000.0f)
                {
                    const auto gain = [] (const Sample* impulse, double cycles)
                    {
                        double re = 0, im = 0;
                        for (int32 i = 0; i < frames; ++i)
                        {
                            const auto angle = MathConstants<double>::twoPi * cycles * i;
                            re += impulse[i] * std::cos (angle);
                            im -= impulse[i] * std::sin (angle);
                        }
                        return std::hypot (re, im);
                    };
                    for (const auto* impulse : { first, second })
                    {
                        EXPECT_NEAR (gain (impulse, 0.0), high ? 0.0 : 1.0, tolerance);
                        EXPECT_NEAR (gain (impulse, 0.5), high ? 1.0 : 0.0, tolerance);
                    }
                    EXPECT_NEAR (gain (first, 0.125), std::sqrt (0.5), tolerance);
                    EXPECT_NEAR (gain (second, 0.125), 2.0, tolerance);
                }
                else
                {
                    // At both cutoff limits the impulse must decay across blocks.
                    EXPECT_GT (std::abs (first[1]), 1.0e-5);
                    EXPECT_GT (std::abs (second[1]), 1.0e-8);
                    x[0] = 0;
                    for (int32 block = 0; block < 256; ++block)
                        ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, frames }));

                    for (const auto* tail : { first, second })
                        for (int32 i = 0; i < frames; ++i)
                            ASSERT_LT (std::abs (tail[i]), 1.0e-8);
                }
            }
        }
    }

    template <typename Sample>
    void checkSpatialLibrary (const char* type)
    {
        const auto source = String (R"YDSP(
            import std.math.Spatial as spatial;
            processor Probe {
                input stream Sample left;
                input stream Sample right;
                input stream Sample amount;
                output stream Sample mid;
                output stream Sample side;
                output stream Sample decodedL;
                output stream Sample decodedR;
                output stream Sample wideL;
                output stream Sample wideR;
                process {
                    let (m, s) = spatial.encodeMidSide (left, right);
                    let (l, r) = spatial.decodeMidSide (m, s);
                    let (wl, wr) = spatial.width (left, right, amount);
                    mid = m;
                    side = s;
                    decodedL = l;
                    decodedR = r;
                    wideL = wl;
                    wideR = wr;
                }
            }
            graph Main {
                node p = Probe;
                input p.left;
                input p.right;
                input p.amount;
                output p.mid;
                output p.side;
                output p.decodedL;
                output p.decodedR;
                output p.wideL;
                output p.wideR;
            }
        )YDSP").replace ("Sample", type);

        YdspCompiler compiler;
        auto compiled = compiler.compile (source);
        ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();
        auto& graph = *compiled.getReference();

        constexpr int frames = 5;
        const Sample left[] { 1, -1, 1, 0.5, 0.5 };
        const Sample right[] { 0, 1, 0, 0.5, -1 };
        const Sample amount[] { 0, 1, 2, 2, -1 };
        const YdspInputBuffer inputs[] { Span<const Sample> (left, frames), Span<const Sample> (right, frames),
                                         Span<const Sample> (amount, frames) };
        Sample rendered[6][frames] {};
        std::vector<YdspOutputBuffer> outputs;
        for (auto& channel : rendered)
            outputs.emplace_back (Span<Sample> (channel, frames));

        ASSERT_TRUE (graph.prepare (48000.0, frames).wasOk());
        ASSERT_EQ (YdspProcessResult::ok, graph.process (YdspProcessRequest { inputs, outputs, frames }));

        const Sample wideL[] { 0.5, -1, 1.5, 0.5, -1 };
        const Sample wideR[] { 0.5, 1, -0.5, 0.5, 0.5 };
        for (int i = 0; i < frames; ++i)
        {
            SCOPED_TRACE (i);
            EXPECT_EQ ((left[i] + right[i]) / 2, rendered[0][i]);
            EXPECT_EQ ((left[i] - right[i]) / 2, rendered[1][i]);
            EXPECT_EQ (left[i], rendered[2][i]);
            EXPECT_EQ (right[i], rendered[3][i]);
            EXPECT_EQ (wideL[i], rendered[4][i]);
            EXPECT_EQ (wideR[i], rendered[5][i]);
        }
    }

    template <typename Sample>
    void checkComplexLibrary (const char* type)
    {
        const auto source = String (R"YDSP(
            import std.math.Complex as cx;
            processor Probe {
                input stream Sample a;
                input stream Sample b;
                input stream Sample c;
                input stream Sample d;
                output stream Sample productR;
                output stream Sample productI;
                output stream Sample conjugateR;
                output stream Sample conjugateI;
                output stream Sample power;
                output stream Sample quotientR;
                output stream Sample quotientI;
                process {
                    let (pr, imaginary) = cx.multiply (a, b, c, d);
                    let (cr, ci) = cx.conjugate (a, b);
                    let (qr, qi) = cx.divide (a, b, c, d);
                    productR = pr;
                    productI = imaginary;
                    conjugateR = cr;
                    conjugateI = ci;
                    power = cx.magnitudeSquared (a, b);
                    quotientR = qr;
                    quotientI = qi;
                }
            }
            graph Main {
                node p = Probe;
                input p.a;
                input p.b;
                input p.c;
                input p.d;
                output p.productR;
                output p.productI;
                output p.conjugateR;
                output p.conjugateI;
                output p.power;
                output p.quotientR;
                output p.quotientI;
            }
        )YDSP").replace ("Sample", type);

        YdspCompiler compiler;
        auto compiled = compiler.compile (source);
        ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();
        auto& graph = *compiled.getReference();

        constexpr auto large = std::numeric_limits<Sample>::max();
        constexpr auto small = std::numeric_limits<Sample>::min();
        constexpr int frames = 5;
        const Sample a[] { 3, 3, 3, large, small };
        const Sample b[] { 4, 4, 4, large, -small };
        const Sample c[] { 1, 0, 0, large, small };
        const Sample d[] { -2, 2, 0, large, small };
        const YdspInputBuffer inputs[] { Span<const Sample> (a, frames), Span<const Sample> (b, frames),
                                         Span<const Sample> (c, frames), Span<const Sample> (d, frames) };
        Sample rendered[7][frames] {};
        std::vector<YdspOutputBuffer> outputs;
        for (auto& channel : rendered)
            outputs.emplace_back (Span<Sample> (channel, frames));

        ASSERT_TRUE (graph.prepare (48000.0, frames).wasOk());
        ASSERT_EQ (YdspProcessResult::ok, graph.process (YdspProcessRequest { inputs, outputs, frames }));

        const Sample expected[] { 11, -2, 3, -4, 25 };
        for (int i = 0; i < 5; ++i)
            EXPECT_EQ (expected[i], rendered[i][0]);

        const Sample real[] { -1, 2, 0, 1, 0 };
        const Sample imaginary[] { 2, -1.5, 0, 0, -1 };
        for (int i = 0; i < frames; ++i)
        {
            SCOPED_TRACE (i);
            EXPECT_NEAR (real[i], rendered[5][i], 4 * std::numeric_limits<Sample>::epsilon());
            EXPECT_NEAR (imaginary[i], rendered[6][i], 4 * std::numeric_limits<Sample>::epsilon());
        }
    }
};

//==============================================================================

TEST_F (YdspExamplePatchTests, ImportsAndRendersUnitsFloat32)
{
    checkUnitsLibrary<float> ("float32");
}

TEST_F (YdspExamplePatchTests, ImportsAndRendersUnitsFloat64)
{
    checkUnitsLibrary<double> ("float64");
}

TEST_F (YdspExamplePatchTests, RunningPowerRmsAndPeakHoldAcrossBlocksAndReset)
{
    checkAnalysisLibrary<float> ("float32");
    checkAnalysisLibrary<double> ("float64");
}

TEST_F (YdspExamplePatchTests, DynamicsEnvelopeAndGainFloat32)
{
    checkDynamicsLibrary<float> ("float32");
}

TEST_F (YdspExamplePatchTests, DynamicsEnvelopeAndGainFloat64)
{
    checkDynamicsLibrary<double> ("float64");
}

TEST_F (YdspExamplePatchTests, ImportsAndRendersInterpolationFloat32)
{
    checkInterpolationLibrary<float> ("float32");
}

TEST_F (YdspExamplePatchTests, ImportsAndRendersInterpolationFloat64)
{
    checkInterpolationLibrary<double> ("float64");
}

TEST_F (YdspExamplePatchTests, ImportsAndRendersSpatialFloat32)
{
    checkSpatialLibrary<float> ("float32");
}

TEST_F (YdspExamplePatchTests, ImportsAndRendersSpatialFloat64)
{
    checkSpatialLibrary<double> ("float64");
}

TEST_F (YdspExamplePatchTests, ImportsAndRendersComplexFloat32)
{
    checkComplexLibrary<float> ("float32");
}

TEST_F (YdspExamplePatchTests, ImportsAndRendersComplexFloat64)
{
    checkComplexLibrary<double> ("float64");
}

TEST_F (YdspExamplePatchTests, FFTInverseObservesSpectrumEditsAndOverwritesPreviousFrame)
{
    YdspCompiler compiler;
    auto compiled = compiler.compile (R"YDSP(
        processor RoundTrip {
            input stream in;
            output stream out;
            state float frame[128], bins[256];
            process {
                frame[0] = in;
                fft (frame, bins);
                bins[0] = 0.0;
                ifft (bins, frame);
                out = frame[0];
                for i in 1..128 { frame[i] = 0.0; }
            }
        }
        graph Main {
            node analysis = RoundTrip;
            input analysis.in;
            output analysis.out;
        }
    )YDSP");
    ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();
    auto& graph = *compiled.getReference();
    ASSERT_TRUE (graph.prepare (48000.0, 4).wasOk());
    const float signal[] { 1.0f, -0.5f, 0.0f, 2.0f };
    float result[4] {};
    const YdspInputBuffer inputs[] { Span<const float> (signal) };
    YdspOutputBuffer outputs[] { Span<float> (result) };
    ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, 4 }));
    for (int i = 0; i < 4; ++i)
        EXPECT_NEAR (result[i], signal[i] * (127.0f / 128.0f), 1.0e-5f);
}

TEST_F (YdspExamplePatchTests, PartitionedConvolutionMatchesDirectFirAcrossIrregularBlocksAndReset)
{
    YdspCompiler compiler;
    auto compiled = compiler.compile (R"YDSP(
        import std.fx.PartitionedConvolution as fx;
        graph Cabinet {
            node filter = fx.PartitionedConvolution (Slot = 1, Channel = 1);
            input filter.in;
            output filter.out;
        }
    )YDSP");
    ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();
    auto& graph = *compiled.getReference();
    constexpr int latency = 128;
    constexpr int taps = 1024;
    constexpr int maxBlock = 257;
    ASSERT_TRUE (graph.prepare (48000.0, maxBlock).wasOk());
    EXPECT_EQ (latency, graph.getLatencySamples());

    constexpr int length = 1379;
    float signal[length + latency + taps] {};
    for (int i = 0; i < length; ++i)
        signal[i] = static_cast<float> ((i * 17) % 31 - 13) / 16.0f;

    float ir[taps + 1] {};
    for (int i = 0; i < taps; ++i)
        ir[i] = static_cast<float> ((i * 13) % 23 - 11) / 512.0f;
    ir[taps] = 1.0f;
    const float* channels[] { signal, ir };
    ASSERT_TRUE (graph.bindSample (0, channels, 1, 48000.0).wasOk());
    float result[maxBlock] {};
    YdspOutputBuffer outputs[] { Span<float> (result) };

    for (const int frames : { taps + 1, 301 })
    {
        ASSERT_TRUE (graph.bindSample (1, channels, frames, 48000.0).wasOk());
        graph.reset();
        int offset = 0;
        constexpr int total = length + latency + taps;
        for (int n = 0; offset < total; ++n)
        {
            const int block = std::min (1 + (n * 73) % maxBlock, total - offset);
            const YdspInputBuffer inputs[] { Span<const float> (signal + offset, block) };
            ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, block }));
            for (int i = 0; i < block; ++i, ++offset)
            {
                double expected = 0.0;
                for (int j = 0; j < std::min (frames, taps) && j <= offset - latency; ++j)
                    expected += signal[offset - latency - j] * ir[j];

                EXPECT_NEAR (result[i], expected, 1.0e-5) << frames << " frames at sample " << offset;
            }
        }

        // Leave a partial hop and nonzero overlap for the next reset.
        const YdspInputBuffer inputs[] { Span<const float> (signal, maxBlock) };
        ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, maxBlock }));
    }
}

TEST_F (YdspExamplePatchTests, STFT64ReconstructsAcrossIrregularBlocksAndReset)
{
    YdspCompiler compiler;
    auto compiled = compiler.compile (R"YDSP(
        import std.math.FFT as fft;
        graph Identity {
            node transform = fft.STFT64;
            input transform.in;
            output transform.out;
        }
    )YDSP");
    ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();
    auto& graph = *compiled.getReference();
    constexpr int latency = 64;
    constexpr int maxBlock = 91;
    ASSERT_TRUE (graph.prepare (48000.0, maxBlock).wasOk());
    EXPECT_EQ (latency, graph.getLatencySamples());

    constexpr int length = 195;
    float signal[length + latency] {};
    for (int i = 0; i < length; ++i)
        signal[i] = static_cast<float> ((i * 17) % 31 - 13) / 16.0f;

    float result[maxBlock] {};
    YdspOutputBuffer outputs[] { Span<float> (result) };
    const YdspInputBuffer initial[] { Span<const float> (signal, maxBlock) };
    ASSERT_EQ (YdspProcessResult::ok, graph.process ({ initial, outputs, maxBlock }));
    EXPECT_NEAR (result[latency], signal[0], 1.0e-5f);
    graph.reset(); // Discard a partial hop and pending overlap.

    int offset = 0;
    for (const int frames : { 1, 61, 7, 91, 35, latency })
    {
        const YdspInputBuffer inputs[] { Span<const float> (signal + offset, frames) };
        ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, frames }));
        for (int i = 0; i < frames; ++i, ++offset)
            EXPECT_NEAR (result[i], offset < latency ? 0.0f : signal[offset - latency], 1.0e-5f) << offset;
    }
}

TEST_F (YdspExamplePatchTests, FFT64MatchesDirectDftAcrossIrregularBlocks)
{
    const auto source = R"YDSP(
        import std.math.FFT as fft;
        graph Spectrum {
            node analysis = fft.FFT64;
            input analysis.in;
            output analysis.re;
            output analysis.im;
        }
    )YDSP";

    YdspCompiler compiler;
    auto compiled = compiler.compile (source);
    ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();
    auto& graph = *compiled.getReference();
    constexpr int size = 64;
    constexpr int maxBlock = 91;
    ASSERT_TRUE (graph.prepare (48000.0, maxBlock).wasOk());

    float signal[4 * size + 3] {};
    signal[5] = 1.0f;
    for (int i = 0; i < size; ++i)
        signal[size + i] = static_cast<float> ((i * 17) % 31 - 13) / 16.0f;
    signal[3 * size] = 1.0f;

    float re[maxBlock] {}, im[maxBlock] {};
    YdspOutputBuffer outputs[] { Span<float> (re), Span<float> (im) };
    int offset = 0;
    for (const int frames : { 1, 61, 7, 91, 35, 64 })
    {
        const YdspInputBuffer inputs[] { Span<const float> (signal + offset, frames) };
        ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, frames }));
        for (int i = 0; i < frames; ++i, ++offset)
        {
            const int bin = offset % size;
            const int start = offset - bin - size;
            double real = 0.0, imaginary = 0.0;
            if (start >= 0)
            {
                for (int n = 0; n < size; ++n)
                {
                    const auto angle = -MathConstants<double>::twoPi * bin * n / size;
                    real += signal[start + n] * std::cos (angle);
                    imaginary += signal[start + n] * std::sin (angle);
                }
            }

            SCOPED_TRACE (offset);
            EXPECT_NEAR (re[i], real, 2.0e-5);
            EXPECT_NEAR (im[i], imaginary, 2.0e-5);
        }
    }

    graph.reset();
    const YdspInputBuffer inputs[] { Span<const float> (signal, size) };
    ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, size }));
    for (int i = 0; i < size; ++i)
    {
        EXPECT_EQ (re[i], 0.0f);
        EXPECT_EQ (im[i], 0.0f);
    }
}

TEST_F (YdspExamplePatchTests, FilterImpulseResponseAndStabilityFloat32)
{
    checkFilterLibrary<float> ("float32");
}

TEST_F (YdspExamplePatchTests, FilterImpulseResponseAndStabilityFloat64)
{
    checkFilterLibrary<double> ("float64");
}

TEST_F (YdspExamplePatchTests, BlendCompilesAndRenders)
{
    testPatch ("Blend.ydsp");
}

TEST_F (YdspExamplePatchTests, OscillatorsStayInTuneAndSuppressFoldedThirdHarmonic)
{
    const auto source = R"YDSP(
        import std.synth.Oscillators as osc;
        processor Probe {
            output stream tone, saw, pulse;
            state float phase;
            process {
                let increment = 9000.0 / sampleRate;
                tone = osc.sine (phase);
                saw = osc.saw (phase, increment);
                pulse = osc.pulse (phase, increment, 0.5);
                phase = osc.advance (phase, increment);
            }
        }
        graph Main {
            node p = Probe;
            output p.tone;
            output p.saw;
            output p.pulse;
        }
    )YDSP";

    YdspCompiler compiler;
    YdspCompileOptions options;
    options.fastMath = false;
    auto compiled = compiler.compile (source, options);
    ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();
    auto& graph = *compiled.getReference();

    constexpr int frames = 256;
    float tone[frames] {}, saw[frames] {}, pulse[frames] {};
    YdspOutputBuffer outputs[] { Span<float> (tone), Span<float> (saw), Span<float> (pulse) };
    ASSERT_TRUE (graph.prepare (48000.0, frames).wasOk());
    ASSERT_EQ (YdspProcessResult::ok, graph.process ({ {}, outputs, frames }));

    for (int i = 0; i < frames; ++i)
        ASSERT_NEAR (tone[i], std::sin (MathConstants<double>::twoPi * 9000.0 * i / 48000.0), 1.0e-5) << i;

    // Coherent capture: 27 kHz folds to 21 kHz. A raw saw or square
    // has roughly one third of its fundamental amplitude in that bin.
    const auto amplitude = [] (const float* samples, double hz)
    {
        double re = 0.0, im = 0.0;
        for (int i = 0; i < frames; ++i)
        {
            const auto angle = MathConstants<double>::twoPi * hz * i / 48000.0;
            re += samples[i] * std::cos (angle);
            im += samples[i] * std::sin (angle);
        }
        return 2.0 * std::hypot (re, im) / frames;
    };

    for (const auto* samples : { saw, pulse })
    {
        const auto fundamental = amplitude (samples, 9000.0);
        EXPECT_GT (fundamental, 0.5);
        EXPECT_LT (amplitude (samples, 21000.0), 0.18 * fundamental);
    }
}

TEST_F (YdspExamplePatchTests, EnvelopesReleaseAndRetriggerContinuouslyAcrossBlocks)
{
    const auto source = R"YDSP(
        import std.synth.Envelopes as env;
        processor Probe {
            input stream trigger;
            output stream arOut, adsrOut;
            state float amp, level;
            state bool decaying;
            process {
                let gate = trigger > 0.0;
                amp = env.ar (amp, gate, 4.0, 4.0);
                let (gain, afterPeak) = env.adsr (level, decaying, gate, 4.0, 2.0, 0.5, 4.0);
                level = gain;
                decaying = afterPeak;
                arOut = amp;
                adsrOut = gain;
            }
        }
        graph Main {
            node p = Probe;
            input p.trigger;
            output p.arOut;
            output p.adsrOut;
        }
    )YDSP";

    YdspCompiler compiler;
    auto compiled = compiler.compile (source);
    ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();
    auto& graph = *compiled.getReference();

    constexpr int frames = 8;
    const float gate[] { 1, 1, 1, 1, 1, 1, 1, 0, 1, 1, 0, 0, 0, 0, 0, 0 };
    const float expectedAr[] { 0.25f, 0.5f, 0.75f, 1, 1, 1, 1, 0.75f, 1, 1, 0.75f, 0.5f, 0.25f, 0, 0, 0 };
    const float expectedAdsr[] { 0.25f, 0.5f, 0.75f, 1, 0.75f, 0.5f, 0.5f, 0.25f, 0.5f, 0.75f, 0.5f, 0.25f, 0, 0, 0, 0 };
    ASSERT_TRUE (graph.prepare (48000.0, frames).wasOk());
    for (int offset : { 0, frames })
    {
        float ar[frames] {}, adsr[frames] {};
        const YdspInputBuffer inputs[] { Span<const float> (gate + offset, frames) };
        YdspOutputBuffer outputs[] { Span<float> (ar), Span<float> (adsr) };
        ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, frames }));
        for (int i = 0; i < frames; ++i)
        {
            EXPECT_FLOAT_EQ (expectedAr[offset + i], ar[i]) << offset + i;
            EXPECT_FLOAT_EQ (expectedAdsr[offset + i], adsr[i]) << offset + i;
        }
    }
}

TEST_F (YdspExamplePatchTests, ZitaReverbProducesStereoTailAcrossBlockBoundaries)
{
    YdspCompiler compiler;
    auto graphOwner = compilePatch (exampleSynthsFolder().getChildFile ("ZitaReverb.ydsp"), compiler);
    ASSERT_TRUE (graphOwner != nullptr);
    auto& graph = *graphOwner;
    ASSERT_EQ (2, graph.getInputStreamCount());
    ASSERT_EQ (2, graph.getOutputStreamCount());
    ASSERT_TRUE (graph.prepare (48000.0, 512).wasOk());

    constexpr int frames = 48000;
    std::vector<float> inputL (frames, 0.0f), inputR (frames, 0.0f);
    inputL[0] = 1.0f;
    std::vector<float> left (frames), right (frames), splitLeft (frames), splitRight (frames);
    const auto render = [&] (int blockSize, float lowDecay, std::vector<float>& outL, std::vector<float>& outR)
    {
        graph.reset();
        graph.setParameter ("fx.mix", 100.0f);
        graph.setParameter ("fx.rtLow", lowDecay);
        graph.setParameter ("fx.eq1Gain", 6.0f);
        graph.setParameter ("fx.eq2Gain", -6.0f);
        for (int offset = 0; offset < frames; offset += blockSize)
        {
            const auto count = std::min (blockSize, frames - offset);
            YdspInputBuffer inputs[] { Span<const float> (inputL.data() + offset, count),
                                       Span<const float> (inputR.data() + offset, count) };
            YdspOutputBuffer outputs[] { Span<float> (outL.data() + offset, count),
                                         Span<float> (outR.data() + offset, count) };
            ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, count }));
        }
    };
    render (512, 3.0f, left, right);
    ASSERT_FALSE (HasFatalFailure());
    render (127, 3.0f, splitLeft, splitRight);
    ASSERT_FALSE (HasFatalFailure());

    double lateLeft = 0.0, lateRight = 0.0, stereoDifference = 0.0;
    for (int i = 0; i < frames; ++i)
    {
        const auto index = static_cast<size_t> (i);
        ASSERT_TRUE (std::isfinite (left[index]));
        ASSERT_TRUE (std::isfinite (right[index]));
        EXPECT_NEAR (left[index], splitLeft[index], 1.0e-5f) << i;
        EXPECT_NEAR (right[index], splitRight[index], 1.0e-5f) << i;
        if (i < 960)
        {
            EXPECT_NEAR (0.0f, left[index], 1.0e-8f) << i;
            EXPECT_NEAR (0.0f, right[index], 1.0e-8f) << i;
        }
        if (i >= 8192)
        {
            lateLeft += static_cast<double> (left[index]) * left[index];
            lateRight += static_cast<double> (right[index]) * right[index];
            const double difference = left[index] - right[index];
            stereoDifference += difference * difference;
        }
    }
    EXPECT_GT (lateLeft, 1.0e-8);
    EXPECT_GT (lateRight, 1.0e-8);
    EXPECT_GT (stereoDifference, 1.0e-8);

    render (512, 1.0f, splitLeft, splitRight);
    ASSERT_FALSE (HasFatalFailure());
    double decayDifference = 0.0;
    for (int i = 8192; i < frames; ++i)
    {
        const auto index = static_cast<size_t> (i);
        const double difference = left[index] - splitLeft[index];
        decayDifference += difference * difference;
    }
    EXPECT_GT (decayDifference, 1.0e-8);
}

TEST_F (YdspExamplePatchTests, ZitaReverbKeepsItsDelaysAtHighSampleRates)
{
    YdspCompiler compiler;
    auto graph = compilePatch (exampleSynthsFolder().getChildFile ("ZitaReverb.ydsp"), compiler);
    ASSERT_NE (nullptr, graph);

    // The shortest feedback delay is 18477 samples at this rate. Until then
    // only the echoes of the four all-pass filters on the left are heard.
    constexpr int frames = 18000;
    ASSERT_TRUE (graph->prepare (192000.0, frames).wasOk());
    graph->setParameter ("fx.predelay", 20.0f);
    graph->setParameter ("fx.mix", 100.0f);

    std::vector<float> impulse (frames, 0.0f), silence (frames, 0.0f), left (frames), right (frames);
    impulse[0] = 1.0f;
    YdspInputBuffer inputs[] { Span<const float> (impulse.data(), impulse.size()), Span<const float> (silence.data(), silence.size()) };
    YdspOutputBuffer outputs[] { Span<float> (left.data(), left.size()), Span<float> (right.data(), right.size()) };
    ASSERT_EQ (YdspProcessResult::ok, graph->process ({ inputs, outputs, frames }));

    EXPECT_GT (std::abs (left[3906]), 0.1f);
    for (int i = 1; i < frames; ++i)
    {
        if (i % 3906 == 0 || i % 4689 == 0 || i % 5248 == 0 || i % 6068 == 0)
            continue;

        const auto index = static_cast<size_t> (i);
        ASSERT_NEAR (0.0f, left[index], 1.0e-6f) << i;
        ASSERT_NEAR (0.0f, right[index], 1.0e-6f) << i;
    }
}

TEST_F (YdspExamplePatchTests, AnalogSawCompilesAndRenders)
{
    testPatch ("AnalogSaw.ydsp");
}

TEST_F (YdspExamplePatchTests, ControlRateWahCompilesAndRenders)
{
    testPatch ("ControlRateWah.ydsp");
}

TEST_F (YdspExamplePatchTests, ControlRateWahResonatesAtItsCutoff)
{
    const auto source = R"YDSP(
        import ControlRateWah as patch;
        graph Main {
            input stream x;
            input stream cv;
            output stream y;
            node wah = patch.Wah (baseCutoff = 500.0, sweep = 8000.0, resonance = 0.95);
            connection { x -> wah.in; cv -> wah.cv; wah.out -> y; }
        }
    )YDSP";
    YdspCompiler compiler;
    auto compiled = compiler.compile (source, exampleSynthsFolder().getChildFile ("Probe.ydsp").getFullPathName());
    ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();
    auto& graph = *compiled.getReference();

    for (const double rate : { 16000.0, 48000.0, 192000.0 })
        for (const float cv : { 0.0f, 1.0f })
        {
            SCOPED_TRACE (::testing::Message() << rate << " Hz, cv=" << cv);
            const auto frames = static_cast<size_t> (rate * 0.2);
            std::vector<float> impulse (frames, 0.0f), control (frames, cv), audio (frames);
            impulse[0] = 1.0f;
            const YdspInputBuffer inputs[] { Span<const float> (impulse.data(), frames), Span<const float> (control.data(), frames) };
            YdspOutputBuffer outputs[] { Span<float> (audio.data(), frames) };
            ASSERT_TRUE (graph.prepare (rate, static_cast<int> (frames)).wasOk());
            ASSERT_EQ (YdspProcessResult::ok, graph.process ({ inputs, outputs, static_cast<int> (frames) }));

            float peak = 0.0f, tail = 0.0f;
            for (size_t i = 0; i < frames; ++i)
            {
                ASSERT_TRUE (std::isfinite (audio[i])) << i;
                auto& loudest = i < frames / 2 ? peak : tail;
                loudest = std::max (loudest, std::abs (audio[i]));
            }
            EXPECT_LT (tail, 1.0e-4f * peak);
            if (cv > 0.0f)
                continue;

            const auto gain = [&] (double hz)
            {
                double re = 0.0, im = 0.0;
                for (size_t i = 0; i < frames; ++i)
                {
                    const auto angle = MathConstants<double>::twoPi * hz * static_cast<double> (i) / rate;
                    re += audio[i] * std::cos (angle);
                    im += audio[i] * std::sin (angle);
                }
                return std::hypot (re, im);
            };
            EXPECT_GT (gain (500.0), 2.0 * gain (62.5));
        }
}

TEST_F (YdspExamplePatchTests, PluckedStringRecirculatesAndResetsAcrossBlocks)
{
    const auto source = R"YDSP(
        import std.synth.PluckedString as strings;
        graph Main {
            node voice = strings.PluckedString (damping = 0.5, decay = 1.0);
            input voice.midi;
            output voice.out;
        }
    )YDSP";
    YdspCompiler compiler;
    auto compiled = compiler.compile (source);
    ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();
    auto& graph = *compiled.getReference();

    // A4 takes exactly 100 samples at this rate. Compare each return
    // with the filtered attack, without duplicating the exciter or ring.
    constexpr int period = 100;
    constexpr int frames = 4096;
    ASSERT_TRUE (graph.prepare (44000.0, frames).wasOk());
    float reference[frames] {};
    for (const int blockSize : { frames, 64 })
    {
        graph.reset();
        float audio[frames] {};
        MidiBuffer midi;
        const MidiBuffer* events[] { &midi };
        midi.addEvent (MidiMessage::noteOn (1, 69, 1.0f), 0);
        for (int start = 0; start < frames; start += blockSize)
        {
            YdspOutputBuffer outputs[] { Span<float> (audio + start, blockSize) };
            ASSERT_EQ (YdspProcessResult::ok, graph.process ({ {}, outputs, blockSize, events, {} }));
            midi.clear();
        }

        if (blockSize == frames)
            std::copy_n (audio, frames, reference);
        else
            for (int i = 0; i < frames; ++i)
                ASSERT_FLOAT_EQ (reference[i], audio[i]) << i;
    }

    // The tap comes early by the delay of the damping filter, so it reads between two filtered samples.
    const auto gain = std::pow (0.001, 1.0 / 440.0);
    const auto omega = MathConstants<double>::twoPi / period;
    const auto filterDelay = std::atan (0.5 * std::sin (omega) / (1.0 - 0.5 * std::cos (omega))) / omega;
    double filtered = 0.5 * reference[0];
    float peak = 0.0f;
    for (int i = 0; i < frames - period; ++i)
    {
        peak = std::max (peak, std::abs (reference[i]));
        const auto next = (filtered + reference[i + 1]) * 0.5;
        ASSERT_NEAR ((filtered + (next - filtered) * filterDelay) * gain, reference[i + period], 1.0e-4) << i;
        filtered = next;
    }
    EXPECT_GT (peak, 0.4f);
    EXPECT_LE (peak, 0.6f);
}

TEST_F (YdspExamplePatchTests, PluckedStringLimitsExtremePeriodsAndMutes)
{
    const auto source = R"YDSP(
        import std.synth.PluckedString as strings;
        graph Main {
            node voice = strings.PluckedString (damping = 0.0, decay = 8.0, mute = 0.02);
            input voice.midi;
            output voice.out;
        }
    )YDSP";
    YdspCompiler compiler;
    auto compiled = compiler.compile (source);
    ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();
    auto& graph = *compiled.getReference();

    constexpr int frames = 4096;
    ASSERT_TRUE (graph.prepare (24000.0, frames).wasOk());
    for (const int pitch : { 0, 127 })
    {
        SCOPED_TRACE (pitch);
        graph.reset();
        float audio[frames] {};
        YdspOutputBuffer outputs[] { Span<float> (audio) };
        MidiBuffer midi;
        const MidiBuffer* events[] { &midi };
        midi.addEvent (MidiMessage::noteOn (1, pitch, 1.0f), 7);
        midi.addEvent (MidiMessage::noteOff (1, pitch), 3000);
        ASSERT_EQ (YdspProcessResult::ok, graph.process ({ {}, outputs, frames, events, {} }));

        const int period = pitch == 0 ? 2040 : 2;
        const double gain = std::min (0.9995, std::pow (0.001, period / (8.0 * 24000.0)));
        float attack = 0.0f;
        for (int i = 0; i < frames; ++i)
        {
            ASSERT_LE (std::abs (audio[i]), 0.6f) << i;
            if (i < 7)
            {
                EXPECT_EQ (0.0f, audio[i]);
            }
            else if (i + period < 3000)
            {
                attack = std::max (attack, std::abs (audio[i]));
                ASSERT_NEAR (audio[i] * gain, audio[i + period], 1.0e-5) << i;
            }
            else if (i >= 3480)
            {
                ASSERT_LT (std::abs (audio[i]), 0.00061f) << i;
            }
        }
        EXPECT_GT (attack, 0.001f);
    }
}

TEST_F (YdspExamplePatchTests, PluckedStringStaysInTuneWhateverTheDamping)
{
    for (const auto* damping : { "0.0", "0.5", "0.9" })
    {
        SCOPED_TRACE (damping);
        const auto source = String (R"YDSP(
            import std.synth.PluckedString as strings;
            graph Main {
                node voice = strings.PluckedString (damping = DAMPING, decay = 8.0);
                input voice.midi;
                output voice.out;
            }
        )YDSP").replace ("DAMPING", damping);
        YdspCompiler compiler;
        auto compiled = compiler.compile (source);
        ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();
        auto& graph = *compiled.getReference();

        // A4 takes exactly 100 samples at this rate, so in tune its phase never drifts.
        constexpr int frames = 3000;
        ASSERT_TRUE (graph.prepare (44000.0, frames).wasOk());
        float audio[frames] {};
        YdspOutputBuffer outputs[] { Span<float> (audio) };
        MidiBuffer midi;
        const MidiBuffer* events[] { &midi };
        midi.addEvent (MidiMessage::noteOn (1, 69, 1.0f), 0);
        ASSERT_EQ (YdspProcessResult::ok, graph.process ({ {}, outputs, frames, events, {} }));

        const auto fundamental = [&] (int start)
        {
            std::complex<double> sum;
            for (int i = start; i < start + 1000; ++i)
                sum += static_cast<double> (audio[i]) * std::polar (1.0, -MathConstants<double>::twoPi * i / 100.0);
            return sum;
        };

        // 0.2 radians over 1000 samples is under 6 cents.
        EXPECT_NEAR (0.0, std::arg (fundamental (2000) * std::conj (fundamental (1000))), 0.2);
    }
}

TEST_F (YdspExamplePatchTests, DigitalDrumsCompilesAndRenders)
{
    testPatch ("DigitalDrums.ydsp");
}

TEST_F (YdspExamplePatchTests, NoiseGeneratorsPreserveModulo32BitSequence)
{
    StringArray seedStatements;
    for (const auto& source : { exampleSynthsFolder().getChildFile ("DigitalDrums.ydsp").loadFileAsString(),
                               YdspCompiler::getStandardLibrarySource ("std.synth.PluckedString") })
    {
        String seedStatement;
        for (const auto& line : StringArray::fromLines (source))
            if (line.contains ("1103515245"))
                seedStatement = line.trim();
        ASSERT_FALSE (seedStatement.isEmpty());
        seedStatements.addIfNotAlreadyThere (seedStatement);
    }

    for (const auto& seedStatement : seedStatements)
    {
        for (const auto tier : { YdspOptimizationTier::baseline, YdspOptimizationTier::automatic, YdspOptimizationTier::aggressive })
            for (const bool fastMath : { false, true })
                for (const int pitch : { 0, 36, 42, 127 })
                {
                    SCOPED_TRACE (::testing::Message() << "tier=" << static_cast<int> (tier) << ", fastMath=" << fastMath << ", pitch=" << pitch);
                    const auto source = String (R"YDSP(
                        import std.synth.Noise as random;
                        processor Probe {
                            state int rng;
                            output stream out;
                            init { SEED }
                            process {
                                let (noise, nextSeed) = random.white (rng);
                                rng = nextSeed;
                                out = noise;
                            }
                        }
                        graph G { node p = Probe; output p.out; }
                    )YDSP").replace ("SEED", seedStatement.replace ("e.pitch", String (pitch)));
                    YdspCompileOptions options;
                    options.optimizationTier = tier;
                    options.fastMath = fastMath;
                    YdspCompiler compiler;
                    auto result = compiler.compile (source, options);
                    ASSERT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();
                    auto& graph = *result.getReference();
                    constexpr int frames = 512;
                    ASSERT_TRUE (graph.prepare (48000.0, frames).wasOk());
                    for (const int blockSize : { frames, 64 })
                    {
                        graph.reset();
                        float samples[frames] {};
                        YdspOutputBuffer outputs[] { Span<float> (samples, blockSize) };
                        uint32_t reference = static_cast<uint32_t> (pitch) * 1103515245u;
                        for (int offset = 0; offset < frames; offset += blockSize)
                        {
                            ASSERT_EQ (YdspProcessResult::ok, graph.process ({ {}, outputs, blockSize }));
                            for (int i = 0; i < blockSize; ++i)
                            {
                                reference = reference * 1664525u + 1013904223u;
                                const auto expected = static_cast<float> (static_cast<int32_t> (reference) >> 8) / 8388608.0f;
                                ASSERT_EQ (expected, samples[i]) << "frame " << offset + i;
                            }
                        }
                    }
                }
    }
}

TEST_F (YdspExamplePatchTests, ElectricPianoCompilesAndRenders)
{
    testPatch ("ElectricPiano.ydsp");
}

TEST_F (YdspExamplePatchTests, ElectricPianoSustainsAtDeclaredDefaults)
{
    // Regression guard for the graphics demo: when every EPVoice envelope
    // parameter (decayRate, brightness, ...) read 0 at noteOn time, each note
    // collapsed to a ~0.15 s click, and the suite's short sweeps (~46 ms) could
    // not tell that from the ~7 s decay the declared defaults should produce.
    // This renders the shipped patch for over half a second at untouched
    // defaults and requires the note body to still be sounding.

    const auto patchFile = exampleSynthsFolder().getChildFile ("ElectricPiano.ydsp");
    ASSERT_TRUE (patchFile.existsAsFile());

    YdspCompiler compiler;
    auto graphOwner = compilePatch (patchFile, compiler);

    ASSERT_TRUE (graphOwner != nullptr) << compiler.getDiagnostics().toString();
    auto& graph = *graphOwner;

    // The graph must already hold its declared defaults - no setParameter call.
    const ElectricPianoDefaultParam declaredDefaults[] = {
        { "brightness", 30.0 },
        { "velocitySensitivity", 60.0 },
        { "decayRate", 50.0 },
        { "harmonicDecayRate", 50.0 },
        { "keyScaling", 50.0 },
        { "releaseRate", 40.0 },
        { "vibratoRate", 4.0 },
        { "vibratoDepth", 0.25 }
    };

    for (const auto& param : declaredDefaults)
        EXPECT_DOUBLE_EQ (param.value, graph.getParameter (param.name)) << param.name;

    std::vector<float> energy;
    const auto attackEnergy = measureHeldNote (graph, energy);

    EXPECT_GT (attackEnergy, 0.0f) << "The note's attack is silent";

    // Block 24 sits at t ~0.14 s, far past where a 0.15 s click has died.
    EXPECT_GT (energy[24], attackEnergy * 0.1f) << "The note died within its attack";

    // The tail window (0.28-0.56 s) must still carry a clearly sounding body.
    // A correct patch is quieter there by design: the per-partial envelope
    // (harmonicDecayRate = 50) sends each partial to -60 dB within ~0.1-0.7 s,
    // so by half a second only the fundamental region is left ringing, at
    // roughly a tenth of the full-attack energy. A zeroed decayRate instead
    // collapses everything to ~1e-12 (and puts the voice to sleep) well before
    // 0.2 s.
    float sustainedEnergy = 0.0f;
    for (int block = 48; block < static_cast<int> (energy.size()); ++block)
        sustainedEnergy += energy[static_cast<size_t> (block)];

    sustainedEnergy /= static_cast<float> (energy.size() - 48);

    EXPECT_GT (sustainedEnergy, attackEnergy * 0.05f) << "The held note died instead of sustaining";
}

TEST_F (YdspExamplePatchTests, ElectricPianoSustainsWhenDefaultsAreExplicitlySet)
{
    // Diagnostic twin of the test above: pushes the declared EPVoice defaults
    // through the host setParameter/ring path before the note. If this one
    // sustains while the untouched-defaults one dies, the compile-time seed
    // never reaches the slot the noteOn kernel reads; if both die, the kernel
    // binds its parameters to a slot that is never written at all.

    const auto patchFile = exampleSynthsFolder().getChildFile ("ElectricPiano.ydsp");

    YdspCompiler compiler;
    auto graphOwner = compilePatch (patchFile, compiler);

    ASSERT_TRUE (graphOwner != nullptr) << compiler.getDiagnostics().toString();
    auto& graph = *graphOwner;

    // Only the EPVoice envelope params shape the note body.
    const ElectricPianoDefaultParam voiceDefaults[] = {
        { "brightness", 30.0 },
        { "velocitySensitivity", 60.0 },
        { "decayRate", 50.0 },
        { "harmonicDecayRate", 50.0 },
        { "keyScaling", 50.0 },
        { "releaseRate", 40.0 }
    };

    for (const auto& param : voiceDefaults)
        graph.setParameter (param.name, static_cast<float> (param.value));

    std::vector<float> energy;
    const auto attackEnergy = measureHeldNote (graph, energy);

    EXPECT_GT (attackEnergy, 0.0f) << "The note's attack is silent";
    EXPECT_GT (energy[24], attackEnergy * 0.1f) << "The note died within its attack";

    // Same tail-window rationale as ElectricPianoSustainsAtDeclaredDefaults:
    // the per-partial decay leaves the fundamental-only body at roughly a
    // tenth of the full-attack energy by 0.3-0.56 s, far above the ~1e-12 a
    // collapsed click leaves behind.
    float sustainedEnergy = 0.0f;
    for (int block = 48; block < static_cast<int> (energy.size()); ++block)
        sustainedEnergy += energy[static_cast<size_t> (block)];

    sustainedEnergy /= static_cast<float> (energy.size() - 48);

    EXPECT_GT (sustainedEnergy, attackEnergy * 0.05f) << "The held note died instead of sustaining";
}

TEST_F (YdspExamplePatchTests, FMBellCompilesAndRenders)
{
    testPatch ("FMBell.ydsp");
}

TEST_F (YdspExamplePatchTests, PolySineArpCompilesAndRenders)
{
    testPatch ("PolySineArp.ydsp");
}

TEST_F (YdspExamplePatchTests, TransposeReleasesHeldNotesWithTheirOwnShift)
{
    const auto source = R"YDSP(
        import midi.Transpose as xposeLib;
        processor BendProbe {
            input event midi;
            output stream out;
            state float bend;
            event midi (e: noteOn) { bend = e.bendSemitones; }
            process { out = bend; }
        }
        graph Main {
            input event midiIn;
            output event midiOut;
            output stream bend;
            node xpose = xposeLib.Transpose;
            node probe = BendProbe;
            connection {
                midiIn -> xpose.xposeIn;
                xpose.midiOut -> midiOut;
                xpose.midiOut -> probe.midi;
                probe.out -> bend;
            }
        }
    )YDSP";
    YdspCompiler compiler;
    auto compiled = compiler.compile (source, exampleSynthsFolder().getChildFile ("Probe.ydsp").getFullPathName());
    ASSERT_TRUE (compiled.wasOk()) << compiler.getDiagnostics().toString();
    auto& graph = *compiled.getReference();

    constexpr int frames = 64;
    ASSERT_TRUE (graph.prepare (48000.0, frames).wasOk());
    float bend[frames] {};
    YdspOutputBuffer outputs[] { Span<float> (bend) };

    // Returns the emitted note numbers, negative for note offs.
    const auto send = [&] (float semitones, std::initializer_list<MidiMessage> messages)
    {
        graph.setParameter ("xpose.semitones", semitones);
        MidiBuffer midi, midiOut;
        for (const auto& message : messages)
            midi.addEvent (message, 0);
        const MidiBuffer* events[] { &midi };
        EXPECT_EQ (YdspProcessResult::ok, graph.process ({ {}, outputs, frames, events, {}, &midiOut }));

        std::vector<int> notes;
        for (const MidiMessageMetadata metadata : midiOut)
        {
            const auto message = metadata.getMessage();
            notes.push_back (message.isNoteOn() ? message.getNoteNumber() : -message.getNoteNumber());
        }
        return notes;
    };

    EXPECT_EQ (std::vector<int> { 63 }, send (3.0f, { MidiMessage::pitchWheel (1, 16383), MidiMessage::noteOn (1, 60, 1.0f) }));
    EXPECT_NEAR (2.0f, bend[frames - 1], 1.0e-3f);
    EXPECT_EQ (std::vector<int> { -63 }, send (7.0f, { MidiMessage::noteOff (1, 60) }));

    EXPECT_EQ (std::vector<int> { 69 }, send (7.0f, { MidiMessage::noteOn (1, 62, 1.0f) }));
    EXPECT_EQ (std::vector<int> { -69 }, send (7.0f, { MidiMessage::allSoundOff (1) }));
}

TEST_F (YdspExamplePatchTests, PulseBassCompilesAndRenders)
{
    testPatch ("PulseBass.ydsp");
}

TEST_F (YdspExamplePatchTests, StereoEffectsKeepTheDryAttackAndProduceAStereoTail)
{
    for (const auto* patch : { "StereoDelay.ydsp", "ZitaReverb.ydsp" })
        for (const bool fastMath : { false, true })
        {
            SCOPED_TRACE (::testing::Message() << patch << ", fastMath=" << fastMath);
            YdspCompiler compiler;
            YdspCompileOptions options;
            options.fastMath = fastMath;
            auto graph = compilePatch (exampleSynthsFolder().getChildFile (patch), compiler, options);
            ASSERT_NE (nullptr, graph);
            EXPECT_GT (graph->getParameterCount(), 0);
            ASSERT_EQ (graph->getInputStreamCount(), 2);
            ASSERT_EQ (graph->getOutputStreamCount(), 2);
            constexpr int blockSize = 256;
            ASSERT_TRUE (graph->prepare (48000.0, blockSize).wasOk());
            float impulse[blockSize] { 0.8f }, silence[blockSize] {};
            float left[blockSize] {}, right[blockSize] {};
            YdspInputBuffer inputs[] { Span<const float> (impulse), Span<const float> (silence) };
            YdspOutputBuffer outputs[] { Span<float> (left), Span<float> (right) };
            float tailL = 0.0f, tailR = 0.0f;
            for (int block = 0; block < 192; ++block)
            {
                ASSERT_EQ (YdspProcessResult::ok, graph->process ({ inputs, outputs, blockSize }));
                impulse[0] = 0.0f;
                if (block == 0)
                    EXPECT_GT (left[0], 0.4f);

                for (int i = 0; i < blockSize; ++i)
                {
                    ASSERT_LT (std::abs (left[i]), 1.0f);
                    ASSERT_LT (std::abs (right[i]), 1.0f);
                    if (block > 0)
                    {
                        tailL = std::max (tailL, std::abs (left[i]));
                        tailR = std::max (tailR, std::abs (right[i]));
                    }
                }
            }
            EXPECT_GT (tailL, 0.0001f);
            EXPECT_GT (tailR, 0.0001f);
            if (String (patch) == "StereoDelay.ydsp")
            {
                EXPECT_GT (tailR, 0.1f);
                EXPECT_LT (tailL, tailR);
            }
        }
}

TEST_F (YdspExamplePatchTests, SubtractOneCompilesAndRenders)
{
    testPatch ("SubtractOne.ydsp");
}

TEST_F (YdspExamplePatchTests, SubtractOneRampsSuppressTheFoldedThirdHarmonic)
{
    YdspCompiler compiler;
    auto graph = compilePatch (exampleSynthsFolder().getChildFile ("SubtractOne.ydsp"), compiler);
    ASSERT_NE (nullptr, graph);

    // The note sits at 3/16 of this rate, so its third harmonic folds to 7/16.
    constexpr int frames = 1024;
    ASSERT_TRUE (graph->prepare (7040.0 * 16.0 / 3.0, frames).wasOk());

    for (const float shape : { 3.0f, 4.0f })
    {
        SCOPED_TRACE (shape);
        graph->reset();
        graph->setParameter ("voice.vco1Level", 0.1f); // too quiet to saturate the filter
        graph->setParameter ("voice.vco1Detune", 0.0f);
        graph->setParameter ("voice.vco1Shape", shape);
        graph->setParameter ("voice.vco2Level", 0.0f);
        graph->setParameter ("voice.vco3Level", 0.0f);
        graph->setParameter ("voice.filterCutoff", 20000.0f);
        graph->setParameter ("voice.filterResonance", 0.0f);
        graph->setParameter ("voice.filterEgInt", 0.0f);
        graph->setParameter ("voice.ampAttack", 0.001f);
        graph->setParameter ("voice.ampSustain", 1.0f);

        float audio[frames] {};
        YdspOutputBuffer outputs[] { Span<float> (audio) };
        MidiBuffer midi;
        midi.addEvent (MidiMessage::noteOn (1, 117, 1.0f), 0);
        const MidiBuffer* events[] { &midi };
        ASSERT_EQ (YdspProcessResult::ok, graph->process ({ {}, outputs, frames, events, {} }));

        const auto amplitude = [&] (double cyclesPerSample)
        {
            double re = 0.0, im = 0.0;
            for (int i = frames - 256; i < frames; ++i)
            {
                const auto angle = MathConstants<double>::twoPi * cyclesPerSample * i;
                re += audio[i] * std::cos (angle);
                im += audio[i] * std::sin (angle);
            }
            return std::hypot (re, im) / 128.0;
        };

        const auto fundamental = amplitude (3.0 / 16.0);
        EXPECT_GT (fundamental, 0.01);
        EXPECT_LT (amplitude (7.0 / 16.0), 0.18 * fundamental);
    }
}

TEST_F (YdspExamplePatchTests, TX81ZCompilesAndRenders)
{
    testPatch ("TX81Z.ydsp");
}

TEST_F (YdspExamplePatchTests, TX81ZRespondsToVelocityAndModulatorLevel)
{
    YdspCompiler compiler;
    auto graph = compilePatch (exampleSynthsFolder().getChildFile ("TX81Z.ydsp"), compiler);
    ASSERT_NE (nullptr, graph);
    constexpr int blockSize = 512;
    ASSERT_TRUE (graph->prepare (48000.0, blockSize).wasOk());

    const auto attack = [&] (float velocity, float level)
    {
        graph->reset();
        graph->setParameter ("voices.osc2Level", level);
        MidiBuffer midi;
        midi.addEvent (MidiMessage::noteOn (1, 60, velocity), 0);
        const MidiBuffer* events[] { &midi };
        std::vector<float> samples (blockSize);
        YdspOutputBuffer outputs[] { Span<float> (samples.data(), samples.size()) };
        EXPECT_EQ (YdspProcessResult::ok, graph->process ({ {}, outputs, blockSize, events, {} }));
        return samples;
    };

    const auto soft = attack (0.2f, 74.0f);
    const auto loud = attack (0.8f, 74.0f);
    const auto unmodulated = attack (0.8f, 0.0f);
    float softPeak = 0.0f, loudPeak = 0.0f, difference = 0.0f;
    for (size_t i = 0; i < loud.size(); ++i)
    {
        softPeak = std::max (softPeak, std::abs (soft[i]));
        loudPeak = std::max (loudPeak, std::abs (loud[i]));
        difference = std::max (difference, std::abs (loud[i] - unmodulated[i]));
    }
    EXPECT_GT (softPeak, 0.001f);
    EXPECT_GT (loudPeak, softPeak * 2.0f);
    EXPECT_GT (difference, 0.01f);
}

TEST_F (YdspExamplePatchTests, TX81ZRoutesItsOperatorsLikeTheAlgorithmChart)
{
    YdspCompiler compiler;
    auto graph = compilePatch (exampleSynthsFolder().getChildFile ("TX81Z.ydsp"), compiler);
    ASSERT_NE (nullptr, graph);
    constexpr int frames = 512;
    ASSERT_TRUE (graph->prepare (48000.0, frames).wasOk());

    // The operators modulating operators 1 to 3, then the carriers, one bit each.
    constexpr int chart[8][4] {
        { 0b0010, 0b0100, 0b1000, 0b0001 },
        { 0b0010, 0b1100, 0b0000, 0b0001 },
        { 0b1010, 0b0100, 0b0000, 0b0001 },
        { 0b0110, 0b0000, 0b1000, 0b0001 },
        { 0b0010, 0b0000, 0b1000, 0b0101 },
        { 0b1000, 0b1000, 0b1000, 0b0111 },
        { 0b0000, 0b0000, 0b1000, 0b0111 },
        { 0b0000, 0b0000, 0b0000, 0b1111 }
    };

    for (int algorithm = 1; algorithm <= 8; ++algorithm)
    {
        SCOPED_TRACE (algorithm);
        graph->reset();
        graph->setParameter ("voices.algorithmParam", static_cast<float> (algorithm));
        graph->setParameter ("voices.pitchOffset", 0.0f);
        graph->setParameter ("voices.volume", 0.0f);
        graph->setParameter ("dc.volume", 0.0f);
        for (int op = 1; op <= 4; ++op)
        {
            const auto prefix = "voices.osc" + String (op);
            graph->setParameter (prefix + "Waveshape", 1.0f);
            graph->setParameter (prefix + "Level", 70.0f);
            graph->setParameter (prefix + "FreqMult", static_cast<float> (op));
            graph->setParameter (prefix + "Feedback", 0.0f);
            graph->setParameter (prefix + "Decay1", 0.0f);
        }

        float audio[frames] {};
        YdspOutputBuffer outputs[] { Span<float> (audio) };
        MidiBuffer midi;
        midi.addEvent (MidiMessage::noteOn (1, 69, 1.0f), 0);
        const MidiBuffer* events[] { &midi };
        ASSERT_EQ (YdspProcessResult::ok, graph->process ({ {}, outputs, frames, events, {} }));

        // Modulators run after the operator they drive, so they arrive one sample late.
        const auto& routing = chart[algorithm - 1];
        const auto gain = std::pow (10.0, (0.74 * 71.0 - 73.26) * 0.05);
        double previous[4] {};
        double dcInput = 0.0, expected = 0.0;
        for (int i = 0; i < frames; ++i)
        {
            const auto envelope = std::min (1.0, (i + 1) * 4096.0 / 48000.0);
            double sum = 0.0;
            for (int op = 0; op < 4; ++op)
            {
                double modulation = 0.0;
                for (int source = 0; op < 3 && source < 4; ++source)
                    if (((routing[op] >> source) & 1) != 0)
                        modulation += previous[source];

                const auto phase = (op + 1) * 440.0 * (i + 1) / 48000.0 + 4.0 * modulation;
                previous[op] = gain * envelope * std::sin (MathConstants<double>::twoPi * phase);
                if (((routing[3] >> op) & 1) != 0)
                    sum += previous[op];
            }

            expected = sum - dcInput + 0.995 * expected;
            dcInput = sum;
            ASSERT_NEAR (expected, audio[i], 1.0e-3) << i;
        }
    }
}

//==============================================================================
// Minimal probe for the ElectricPiano regression: does a voice-bank noteOn
// handler actually read its processor's `input parameter` parameter? EPVoice reads
// all six envelope params (decayRate etc.) only inside noteOn, so a broken
// event-handler param load collapses every note to the same silent click and
// no host setParameter can fix it (both scenarios were bit-identical above).

TEST (YdspParamProbeTests, VoiceBankNoteOnReadsItsValueParam)
{
    YdspCompiler compiler;

    auto result = compiler.compile (R"YDSP(
        processor ParamVoice
        {
            output stream out;
            input parameter float level = 1.0;
            input event midi;
            state float heldLevel;
            event midi (e: noteOn) { heldLevel = level; }
            process { out = heldLevel; }
        }
        graph Probe
        {
            input event midi;
            output stream y;
            node v = ParamVoice[4] [[ mode: poly, stealing: oldest ]];
            connection { midi -> v.midi; v.out -> y; }
        }
    )YDSP");

    ASSERT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();

    auto graphOwner = std::move (result).getValue();
    auto& graph = *graphOwner;

    constexpr int blockSize = 128;
    graph.prepare (44100.0, blockSize);

    std::vector<float> output (blockSize, 0.0f);

    YdspOutputBuffer outputs[] = {
        Span<float> (output.data(), output.size())
    };

    MidiBuffer midi;
    midi.addEvent (MidiMessage::noteOn (1, 60, 0.8f), 0);

    for (int block = 0; block < 4; ++block)
    {
        const yup::MidiBuffer* processEventInputs[] { &midi };

        graph.process (yup::YdspProcessRequest {
            {},
            Span<YdspOutputBuffer> (outputs, 1),
            blockSize,
            yup::Span<const yup::MidiBuffer*> (processEventInputs, graph.getEventInputCount() > 0 ? 1 : 0),
            {}
        });

        midi.clear();

        float energy = 0.0f;
        for (int i = 0; i < blockSize; ++i)
            energy += output[static_cast<size_t> (i)] * output[static_cast<size_t> (i)];

        // heldLevel = level = 1.0 makes out a constant 1.0 -> energy ~= 128.
        EXPECT_GT (energy, 10.0f) << "noteOn handler did not read its level param (block " << block << ")";
    }
}

TEST (YdspParamProbeTests, VoiceBankNoteOnReadsAliasedValueParam)
{
    // Same probe, but with the param driven through a graph `input parameter`
    // endpoint and an explicit `level -> v.level` wire - the shape ElectricPiano
    // uses for all six EPVoice params (brightness -> voices.brightness, etc.).

    YdspCompiler compiler;

    auto result = compiler.compile (R"YDSP(
        processor ParamVoice
        {
            output stream out;
            input parameter float level = 1.0;
            input event midi;
            state float heldLevel;
            event midi (e: noteOn) { heldLevel = level; }
            process { out = heldLevel; }
        }
        graph ProbeAliased
        {
            input event midi;
            input parameter float level = 1.0;
            output stream y;
            node v = ParamVoice[4] [[ mode: poly, stealing: oldest ]];
            connection { midi -> v.midi; level -> v.level; v.out -> y; }
        }
    )YDSP");

    ASSERT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();

    auto graphOwner = std::move (result).getValue();
    auto& graph = *graphOwner;

    constexpr int blockSize = 128;
    graph.prepare (44100.0, blockSize);

    std::vector<float> output (blockSize, 0.0f);

    YdspOutputBuffer outputs[] = {
        Span<float> (output.data(), output.size())
    };

    MidiBuffer midi;
    midi.addEvent (MidiMessage::noteOn (1, 60, 0.8f), 0);

    for (int block = 0; block < 4; ++block)
    {
        const yup::MidiBuffer* processEventInputs[] { &midi };

        graph.process (yup::YdspProcessRequest {
            {},
            Span<YdspOutputBuffer> (outputs, 1),
            blockSize,
            yup::Span<const yup::MidiBuffer*> (processEventInputs, graph.getEventInputCount() > 0 ? 1 : 0),
            {}
        });

        midi.clear();

        float energy = 0.0f;
        for (int i = 0; i < blockSize; ++i)
            energy += output[static_cast<size_t> (i)] * output[static_cast<size_t> (i)];

        // heldLevel = level = 1.0 makes out a constant 1.0 -> energy ~= 128.
        EXPECT_GT (energy, 10.0f) << "noteOn handler did not read its aliased level param (block " << block << ")";
    }
}

TEST (YdspParamProbeTests, VoiceBankNoteOnHonorsUpdatedValueParam)
{
    // Control for the two probes above: they cannot tell a *dynamic* param
    // read from a compile-time fold of the declared default (both yield 1.0).
    // Here the aliased param is rewritten to 0.25 via setParameter before the
    // note: a dynamic read outputs 0.25 (energy ~= 8), while a fold of the
    // declared default keeps outputting 1.0 (energy ~= 128) regardless.

    YdspCompiler compiler;

    auto result = compiler.compile (R"YDSP(
        processor ParamVoice
        {
            output stream out;
            input parameter float level = 1.0;
            input event midi;
            state float heldLevel;
            event midi (e: noteOn) { heldLevel = level; }
            process { out = heldLevel; }
        }
        graph ProbeUpdated
        {
            input event midi;
            input parameter float level = 1.0;
            output stream y;
            node v = ParamVoice[4] [[ mode: poly, stealing: oldest ]];
            connection { midi -> v.midi; level -> v.level; v.out -> y; }
        }
    )YDSP");

    ASSERT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();

    auto graphOwner = std::move (result).getValue();
    auto& graph = *graphOwner;

    constexpr int blockSize = 128;
    graph.prepare (44100.0, blockSize);

    graph.setParameter ("level", 0.25f);

    std::vector<float> output (blockSize, 0.0f);

    YdspOutputBuffer outputs[] = {
        Span<float> (output.data(), output.size())
    };

    MidiBuffer midi;
    midi.addEvent (MidiMessage::noteOn (1, 60, 0.8f), 0);

    for (int block = 0; block < 2; ++block)
    {
        const yup::MidiBuffer* processEventInputs[] { &midi };

        graph.process (yup::YdspProcessRequest {
            {},
            Span<YdspOutputBuffer> (outputs, 1),
            blockSize,
            yup::Span<const yup::MidiBuffer*> (processEventInputs, graph.getEventInputCount() > 0 ? 1 : 0),
            {}
        });

        midi.clear();

        float energy = 0.0f;
        for (int i = 0; i < blockSize; ++i)
            energy += output[static_cast<size_t> (i)] * output[static_cast<size_t> (i)];

        // out = heldLevel = 0.25 constantly -> energy = 128 * 0.0625 = 8.
        EXPECT_NEAR (8.0f, energy, 1.0f)
            << "noteOn ignored the setParameter update; param read is not dynamic (block " << block << ")";
    }
}

TEST (YdspParamProbeTests, VoiceBankNoteOnReadsEventFields)
{
    // The ElectricPiano noteOn reads e.velocity / e.pitch; the probes above
    // never touched an `e.*` field. A noteOn that stores the incoming velocity
    // into the held output pins down whether event-field delivery is intact:
    // velocity 0.8 -> out 0.8 constantly -> energy = 128 * 0.64 ~= 82.

    YdspCompiler compiler;

    auto result = compiler.compile (R"YDSP(
        processor ParamVoice
        {
            output stream out;
            input event midi;
            state float heldValue;
            event midi (e: noteOn) { heldValue = e.velocity; }
            process { out = heldValue; }
        }
        graph ProbeFields
        {
            input event midi;
            output stream y;
            node v = ParamVoice[4] [[ mode: poly, stealing: oldest ]];
            connection { midi -> v.midi; v.out -> y; }
        }
    )YDSP");

    ASSERT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();

    auto graphOwner = std::move (result).getValue();
    auto& graph = *graphOwner;

    constexpr int blockSize = 128;
    graph.prepare (44100.0, blockSize);

    std::vector<float> output (blockSize, 0.0f);

    YdspOutputBuffer outputs[] = {
        Span<float> (output.data(), output.size())
    };

    MidiBuffer midi;
    midi.addEvent (MidiMessage::noteOn (1, 60, 0.8f), 0);

    for (int block = 0; block < 2; ++block)
    {
        const yup::MidiBuffer* processEventInputs[] { &midi };

        graph.process (yup::YdspProcessRequest {
            {},
            Span<YdspOutputBuffer> (outputs, 1),
            blockSize,
            yup::Span<const yup::MidiBuffer*> (processEventInputs, graph.getEventInputCount() > 0 ? 1 : 0),
            {}
        });

        midi.clear();

        float energy = 0.0f;
        for (int i = 0; i < blockSize; ++i)
            energy += output[static_cast<size_t> (i)] * output[static_cast<size_t> (i)];

        // out = e.velocity = 0.8 constantly -> energy = 128 * 0.64 = 81.92.
        EXPECT_NEAR (81.92f, energy, 2.0f)
            << "noteOn misread e.velocity (block " << block << ")";
    }
}

TEST (YdspParamProbeTests, VoiceBankNoteOnReadsEventPitch)
{
    // Same idea for e.pitch: note 60 -> out 60.0 constantly -> energy = 128 * 3600.

    YdspCompiler compiler;

    auto result = compiler.compile (R"YDSP(
        processor ParamVoice
        {
            output stream out;
            input event midi;
            state float heldValue;
            event midi (e: noteOn) { heldValue = e.pitch; }
            process { out = heldValue; }
        }
        graph ProbePitch
        {
            input event midi;
            output stream y;
            node v = ParamVoice[4] [[ mode: poly, stealing: oldest ]];
            connection { midi -> v.midi; v.out -> y; }
        }
    )YDSP");

    ASSERT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();

    auto graphOwner = std::move (result).getValue();
    auto& graph = *graphOwner;

    constexpr int blockSize = 128;
    graph.prepare (44100.0, blockSize);

    std::vector<float> output (blockSize, 0.0f);

    YdspOutputBuffer outputs[] = {
        Span<float> (output.data(), output.size())
    };

    MidiBuffer midi;
    midi.addEvent (MidiMessage::noteOn (1, 60, 0.8f), 0);

    for (int block = 0; block < 2; ++block)
    {
        const yup::MidiBuffer* processEventInputs[] { &midi };

        graph.process (yup::YdspProcessRequest {
            {},
            Span<YdspOutputBuffer> (outputs, 1),
            blockSize,
            yup::Span<const yup::MidiBuffer*> (processEventInputs, graph.getEventInputCount() > 0 ? 1 : 0),
            {}
        });

        midi.clear();

        float energy = 0.0f;
        for (int i = 0; i < blockSize; ++i)
            energy += output[static_cast<size_t> (i)] * output[static_cast<size_t> (i)];

        // out = e.pitch = 60.0 constantly -> energy = 128 * 3600 = 460800.
        EXPECT_NEAR (460800.0f, energy, 1000.0f)
            << "noteOn misread e.pitch (block " << block << ")";
    }
}

//==============================================================================
// Regression: a `return` inside an inlined function used to be lowered as a
// plain value record, so the linear fall-through of later statements/returns
// overwrote the result - every branch returned the last value. This exercises
// a chained `if { return A; } ... return B;` function against four parameter
// values and asserts the chosen branch actually reaches the output.
TEST (YdspFunctionReturnTests, BranchReturnsFollowTheParameter)
{
    const char* patch = R"YDSP(
processor BranchProbe {
    output stream out;

    input parameter float shape = 0.0;

    func branchOut (shapeValue: float) : float {
        if (shapeValue < 0.5) { return 0.2; }
        if (shapeValue < 1.5) { return 0.6; }
        if (shapeValue < 2.5) { return 1.0; }
        return 0.4;
    }

    process {
        out = branchOut (shape);
    }
}

graph BranchProbe {
    output stream out;

    node probe = BranchProbe;

    connection {
        probe.out -> out;
    }
}
)YDSP";

    YdspCompiler compiler;
    auto result = compiler.compile (patch);
    ASSERT_TRUE (result.wasOk())
        << compiler.getDiagnostics().toString();

    auto graphOwner = std::move (result).getValue();
    auto& graph = *graphOwner;

    constexpr int blockSize = 8;
    constexpr double sampleRate = 48000.0;
    graph.prepare (sampleRate, blockSize);

    ASSERT_GE (graph.getParameterCount(), 1);

    const auto& paramInfo = graph.getParameterInfo (0);

    const float shapeValues[] = { 0.0f, 1.0f, 2.0f, 3.0f };
    const float expected[] = { 0.2f, 0.6f, 1.0f, 0.4f };

    for (int i = 0; i < 4; ++i)
    {
        std::vector<float> out (blockSize, 0.0f);
        YdspOutputBuffer outputs[] = { Span<float> (out.data(), out.size()) };

        graph.setParameter (paramInfo.name, shapeValues[i]);

        graph.process (yup::YdspProcessRequest { Span<const YdspInputBuffer> (), Span<YdspOutputBuffer> (outputs, 1), blockSize });

        EXPECT_NEAR (expected[i], out[static_cast<size_t> (blockSize - 1)], 1.0e-5f)
            << "branchOut did not return the branch for shape " << shapeValues[i];
    }
}

// The same chain driven by literal arguments: if literals select correctly but
// the parameter-driven case above does not, the fault is in how a parameter
// value reaches the function argument rather than in the chain lowering.
TEST (YdspFunctionReturnTests, LiteralArgumentsSelectTheirBranch)
{
    auto runWithLiteral = [] (double literal)
    {
        const std::string source = R"YDSP(
processor BranchProbe {
    output stream out;

    func branchOut (shapeValue: float) : float {
        if (shapeValue < 0.5) { return 0.2; }
        if (shapeValue < 1.5) { return 0.6; }
        if (shapeValue < 2.5) { return 1.0; }
        return 0.4;
    }

    process {
        out = branchOut ()YDSP" + std::to_string (literal) + R"YDSP();
    }
}

graph BranchProbe {
    output stream out;

    node probe = BranchProbe;

    connection {
        probe.out -> out;
    }
}
)YDSP";

        YdspCompiler compiler;
        auto result = compiler.compile (source);
        EXPECT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();

        if (! result.wasOk())
            return 0.0;

        auto graphOwner = std::move (result).getValue();
        auto& graph = *graphOwner;

        constexpr int blockSize = 8;
        constexpr double sampleRate = 48000.0;
        graph.prepare (sampleRate, blockSize);

        std::vector<float> out (blockSize, 0.0f);
        YdspOutputBuffer outputs[] = { Span<float> (out.data(), out.size()) };

        graph.process (yup::YdspProcessRequest { Span<const YdspInputBuffer> (), Span<YdspOutputBuffer> (outputs, 1), blockSize });

        return static_cast<double> (out[static_cast<size_t> (blockSize - 1)]);
    };

    EXPECT_NEAR (0.2, runWithLiteral (0.0), 1.0e-5);
    EXPECT_NEAR (0.6, runWithLiteral (1.0), 1.0e-5);
    EXPECT_NEAR (1.0, runWithLiteral (2.0), 1.0e-5);
    EXPECT_NEAR (0.4, runWithLiteral (3.0), 1.0e-5);
}

//==============================================================================
// Nested if/else cascades. An `else if` chain and a two-level if/else go
// through the branch-terminator path when their arms hold early returns, and
// through if-conversion/selectB when they hold local writes in the process
// body. Every branch is driven explicitly so a single mis-lowered arm fails.
//==============================================================================

namespace
{

double compileAndRender (const char* patch, const std::vector<double>& params)
{
    YdspCompiler compiler;
    auto result = compiler.compile (patch);

    if (! result.wasOk())
        return std::numeric_limits<double>::quiet_NaN();

    auto graphOwner = std::move (result).getValue();
    auto& graph = *graphOwner;

    constexpr int blockSize = 8;
    constexpr double sampleRate = 48000.0;
    graph.prepare (sampleRate, blockSize);

    for (size_t i = 0; i < params.size(); ++i)
    {
        if (i >= static_cast<size_t> (graph.getParameterCount()))
            break;

        graph.setParameter (graph.getParameterInfo (static_cast<int> (i)).name, static_cast<float> (params[i]));
    }

    std::vector<float> out (static_cast<size_t> (blockSize), 0.0f);
    YdspOutputBuffer outputs[] = { Span<float> (out.data(), out.size()) };

    graph.process (yup::YdspProcessRequest { Span<const YdspInputBuffer> (), Span<YdspOutputBuffer> (outputs, 1), blockSize });

    return static_cast<double> (out[static_cast<size_t> (blockSize - 1)]);
}

} // namespace

TEST (YdspNestedIfElseTests, ElseIfCascadeInFunctionReturnsCorrectBranch)
{
    const char* patch = R"YDSP(
processor Cascade {
    output stream out;

    input parameter float x = 0.0;

    func cascade (v: float) : float {
        if (v < 0.5) { return 0.2; }
        else if (v < 1.5) { return 0.6; }
        else if (v < 2.5) { return 1.0; }
        else { return 0.4; }
    }

    process {
        out = cascade (x);
    }
}

graph Cascade {
    output stream out;

    node probe = Cascade;

    connection {
        probe.out -> out;
    }
}
)YDSP";

    EXPECT_NEAR (0.2, compileAndRender (patch, { 0.0 }), 1.0e-5);
    EXPECT_NEAR (0.6, compileAndRender (patch, { 1.0 }), 1.0e-5);
    EXPECT_NEAR (1.0, compileAndRender (patch, { 2.0 }), 1.0e-5);
    EXPECT_NEAR (0.4, compileAndRender (patch, { 3.0 }), 1.0e-5);
}

TEST (YdspNestedIfElseTests, ElseIfCascadeWithTrailingReturn)
{
    const char* patch = R"YDSP(
processor Cascade {
    output stream out;

    input parameter float x = 0.0;

    func cascade (v: float) : float {
        if (v < 0.5) { return 0.2; }
        else if (v < 1.5) { return 0.6; }
        return 0.4;
    }

    process {
        out = cascade (x);
    }
}

graph Cascade {
    output stream out;

    node probe = Cascade;

    connection {
        probe.out -> out;
    }
}
)YDSP";

    EXPECT_NEAR (0.2, compileAndRender (patch, { 0.0 }), 1.0e-5);
    EXPECT_NEAR (0.6, compileAndRender (patch, { 1.0 }), 1.0e-5);
    EXPECT_NEAR (0.4, compileAndRender (patch, { 2.0 }), 1.0e-5);
    EXPECT_NEAR (0.4, compileAndRender (patch, { 3.0 }), 1.0e-5);
}

TEST (YdspNestedIfElseTests, TwoLevelNestedIfElseInFunctionReturnsCorrectQuadrant)
{
    const char* patch = R"YDSP(
processor Nest {
    output stream out;

    input parameter float a = 0.0;
    input parameter float b = 0.0;

    func nest (a: float, b: float) : float {
        if (a < 0.5) {
            if (b < 0.5) { return 0.1; }
            else { return 0.2; }
        } else {
            if (b < 0.5) { return 0.3; }
            else { return 0.4; }
        }
    }

    process {
        out = nest (a, b);
    }
}

graph Nest {
    output stream out;

    node probe = Nest;

    connection {
        probe.out -> out;
    }
}
)YDSP";

    EXPECT_NEAR (0.1, compileAndRender (patch, { 0.0, 0.0 }), 1.0e-5);
    EXPECT_NEAR (0.2, compileAndRender (patch, { 0.0, 1.0 }), 1.0e-5);
    EXPECT_NEAR (0.3, compileAndRender (patch, { 1.0, 0.0 }), 1.0e-5);
    EXPECT_NEAR (0.4, compileAndRender (patch, { 1.0, 1.0 }), 1.0e-5);
}

TEST (YdspNestedIfElseTests, TwoLevelNestedIfElseInProcessBodySelectsCorrectly)
{
    const char* patch = R"YDSP(
processor Nest {
    output stream out;

    input parameter float a = 0.0;
    input parameter float b = 0.0;

    process {
        float v = 0.0;
        if (a < 0.5) {
            if (b < 0.5) { v = 0.1; } else { v = 0.2; }
        } else {
            if (b < 0.5) { v = 0.3; } else { v = 0.4; }
        }
        out = v;
    }
}

graph Nest {
    output stream out;

    node probe = Nest;

    connection {
        probe.out -> out;
    }
}
)YDSP";

    EXPECT_NEAR (0.1, compileAndRender (patch, { 0.0, 0.0 }), 1.0e-5);
    EXPECT_NEAR (0.2, compileAndRender (patch, { 0.0, 1.0 }), 1.0e-5);
    EXPECT_NEAR (0.3, compileAndRender (patch, { 1.0, 0.0 }), 1.0e-5);
    EXPECT_NEAR (0.4, compileAndRender (patch, { 1.0, 1.0 }), 1.0e-5);
}

TEST (YdspNestedIfElseTests, DeepElseIfCascadeInFunctionReturnsCorrectBranch)
{
    const char* patch = R"YDSP(
processor Cascade {
    output stream out;

    input parameter float x = 0.0;

    func cascade (v: float) : float {
        if (v < 0.5) { return 0.1; }
        else if (v < 1.5) { return 0.2; }
        else if (v < 2.5) { return 0.3; }
        else if (v < 3.5) { return 0.4; }
        else if (v < 4.5) { return 0.5; }
        else { return 0.9; }
    }

    process {
        out = cascade (x);
    }
}

graph Cascade {
    output stream out;

    node probe = Cascade;

    connection {
        probe.out -> out;
    }
}
)YDSP";

    EXPECT_NEAR (0.1, compileAndRender (patch, { 0.0 }), 1.0e-5);
    EXPECT_NEAR (0.2, compileAndRender (patch, { 1.0 }), 1.0e-5);
    EXPECT_NEAR (0.3, compileAndRender (patch, { 2.0 }), 1.0e-5);
    EXPECT_NEAR (0.4, compileAndRender (patch, { 3.0 }), 1.0e-5);
    EXPECT_NEAR (0.5, compileAndRender (patch, { 4.0 }), 1.0e-5);
    EXPECT_NEAR (0.9, compileAndRender (patch, { 5.0 }), 1.0e-5);
}

} // namespace yup::test
