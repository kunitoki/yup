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

using namespace yup;

namespace
{

constexpr auto compilerOptionsSource = R"YDSP(
    processor P {
        input stream in;
        output stream out;
        state float bank[8];

        process {
            float sum = 0.0;

            for i in 0..8 {
                bank[i] = bank[i] * 0.5 + in;
                sum = sum + bank[i];
            }

            out = sum;
        }
    }

    graph G {
        input stream x;
        output stream y;
        node p = P;
        connection { x -> p.in; p.out -> y; }
    }
)YDSP";

} // namespace

//==============================================================================

TEST (YdspCompilerOptionsTests, DiagnosticsReceiveTheAssemblyOnlyWhenAskedFor)
{
    const auto countInfos = [] (const YdspDiagnostics& diagnostics)
    {
        int count = 0;

        for (int i = 0; i < diagnostics.getCount(); ++i)
            if (diagnostics.getItem (i).severity == YdspSeverity::info)
                ++count;

        return count;
    };

    YdspCompiler quietCompiler;
    ASSERT_TRUE (quietCompiler.compile (compilerOptionsSource).wasOk());
    EXPECT_EQ (0, countInfos (quietCompiler.getDiagnostics()));

    YdspCompileOptions options;
    options.emitAssemblyListing = true;

    YdspCompiler listingCompiler;
    ASSERT_TRUE (listingCompiler.compile (compilerOptionsSource, options).wasOk());
    EXPECT_GT (countInfos (listingCompiler.getDiagnostics()), 0);

    YdspBundleCompileOptions bundleOptions;
    bundleOptions.includeWasm = true;

    YdspCompiler bundleCompiler;
    const auto quietBundle = bundleCompiler.compileBundle (compilerOptionsSource, bundleOptions);
    ASSERT_TRUE (quietBundle.wasOk());
    EXPECT_EQ (0, countInfos (quietBundle.getReference().getDiagnostics()));

    bundleOptions.emitAssemblyListing = true;
    const auto listingBundle = bundleCompiler.compileBundle (compilerOptionsSource, bundleOptions);
    ASSERT_TRUE (listingBundle.wasOk());
    EXPECT_GT (countInfos (listingBundle.getReference().getDiagnostics()), 0);
}

TEST (YdspCompilerOptionsTests, BaselineScalarTierLeavesTheKernelScalar)
{
    YdspCompileOptions options;
    options.optimizationTier = YdspOptimizationTier::baseline;
    options.targetPolicy = YdspTargetPolicy::baseline;
    options.baselineTarget = YdspNativeTarget::scalar;
    options.fastMath = false; // fastMath now defaults on natively; keep this tier strict
    options.emitOptimizationReport = true;

    YdspCompiler compiler;
    auto result = compiler.compile (compilerOptionsSource, options);

    ASSERT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();

    const auto& optimizationReport = compiler.getOptimizationReport();
    EXPECT_EQ (YdspOptimizationTier::baseline, optimizationReport.optimizationTier);
    EXPECT_EQ (YdspNativeTarget::scalar, optimizationReport.selectedIsa);
    EXPECT_EQ (1, optimizationReport.vectorWidth);
    EXPECT_FALSE (optimizationReport.vectorizationEnabled);
    EXPECT_FALSE (optimizationReport.unrollingEnabled);
    EXPECT_FALSE (optimizationReport.reductionSplittingEnabled);
    EXPECT_FALSE (optimizationReport.contractionEnabled);
    EXPECT_GT (optimizationReport.generatedCodeSize, 0u);
    EXPECT_GE (optimizationReport.compileTimeMilliseconds, 0.0);
    EXPECT_FALSE (optimizationReport.cacheHit);
    EXPECT_TRUE (optimizationReport.cacheDecision.contains ("No persistent"));

    auto graphOwner = std::move (result).getValue();
    const auto& graph = *graphOwner;
    ASSERT_FALSE (graph.getExecutionReport().getKernels().empty());
    EXPECT_FALSE (graph.getExecutionReport().getKernels().front().vectorized);
    EXPECT_FALSE (graph.getExecutionReport().getKernels().front().unrolled);
}

TEST (YdspCompilerOptionsTests, FastMathIsExplicitAndReported)
{
    YdspCompileOptions options;
    options.fastMath = true;
    options.emitOptimizationReport = true;

    YdspCompiler compiler;
    const auto result = compiler.compile (compilerOptionsSource, options);

    ASSERT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();

    const auto& optimizationReport = compiler.getOptimizationReport();
    EXPECT_TRUE (optimizationReport.fastMath);

    const auto isa = optimizationReport.selectedIsa;
    const bool hasFusedMultiplyAdd = isa == YdspNativeTarget::avx2 || isa == YdspNativeTarget::asimd;
    EXPECT_EQ (hasFusedMultiplyAdd, optimizationReport.contractionEnabled);
    EXPECT_GT (optimizationReport.generatedCodeSize, 0u);
}

TEST (YdspCompilerOptionsTests, PinningASchedulePreservesVectorizationAndMathPolicy)
{
    YdspGenerateOptions options;
    options.className = "Bank";
    options.fastMath = false;
    options.emitOptimizationReport = true;
    YdspCompiler compiler;
    const auto combined = YdspLoopSchedule::mix2 | YdspLoopSchedule::rolled | YdspLoopSchedule::separate;
    for (const auto schedule : { YdspLoopSchedule::natural, YdspLoopSchedule::automatic, YdspLoopSchedule::rolled, combined })
    {
        options.loopSchedule = schedule;
        ASSERT_TRUE (compiler.generateSource (compilerOptionsSource, options).wasOk()) << compiler.getDiagnostics().toString();
        const auto& report = compiler.getOptimizationReport();
        EXPECT_EQ (schedule, report.loopSchedule);
        EXPECT_FALSE (report.contractionEnabled);
        ASSERT_FALSE (report.executionReport.getKernels().empty());
        const auto& kernel = report.executionReport.getKernels().front();
        EXPECT_TRUE (kernel.vectorized);
        EXPECT_EQ (! hasBitValueSet (schedule, YdspLoopSchedule::rolled), kernel.unrolled);
    }
}

TEST (YdspCompilerOptionsTests, SchedulesPreserveOrderedSumsAndPhaseAcrossParameterSteps)
{
    constexpr auto source = R"YDSP(
        processor Bank {
            input parameter float frequency = 110.0;
            output stream out;
            state float phase[64];
            process {
                let increment = frequency / sampleRate;
                float sum = 0.0;
                for k in 0..64 {
                    float p = phase[k] + increment * float (k + 1);
                    p -= floor (p);
                    phase[k] = p;
                    sum += sin (2.0 * pi * p);
                }
                out = sum;
            }
        }
        graph G { node bank = Bank; output bank.out; }
    )YDSP";
    YdspCompiler compiler;
    YdspCompileOptions options;
    options.fastMath = false;
    auto reference = compiler.compile (source, options);
    ASSERT_TRUE (reference.wasOk()) << compiler.getDiagnostics().toString();
    ASSERT_TRUE (reference.getReference()->prepare (48000.0, 257).wasOk());
    for (const auto schedule : { YdspLoopSchedule::natural, YdspLoopSchedule::latency, YdspLoopSchedule::pressure,
                                 YdspLoopSchedule::separate, YdspLoopSchedule::rolled, YdspLoopSchedule::samples,
                                 YdspLoopSchedule::mix4 | YdspLoopSchedule::rolled | YdspLoopSchedule::samples })
    {
        reference.getReference()->reset();
        options.loopSchedule = schedule;
        auto candidate = compiler.compile (source, options);
        ASSERT_TRUE (candidate.wasOk()) << compiler.getDiagnostics().toString();
        ASSERT_TRUE (candidate.getReference()->prepare (48000.0, 257).wasOk());
        std::array<float, 257> expected {}, actual {};
        YdspOutputBuffer a[] { Span<float> (expected) }, b[] { Span<float> (actual) };
        for (int frames : { 1, 3, 256, 17, 257 })
        {
            for (auto* graph : { reference.getReference().get(), candidate.getReference().get() })
                graph->setParameter ("bank.frequency", 90.0f + frames);
            ASSERT_EQ (YdspProcessResult::ok, reference.getReference()->process ({ {}, a, frames }));
            ASSERT_EQ (YdspProcessResult::ok, candidate.getReference()->process ({ {}, b, frames }));
            EXPECT_EQ (0, std::memcmp (expected.data(), actual.data(), static_cast<size_t> (frames) * sizeof (float)));
        }
    }
}

TEST (YdspCompilerOptionsTests, DisablingTheReportAvoidsReportCollection)
{
    YdspCompileOptions options;

    YdspCompiler compiler;
    const auto result = compiler.compile (compilerOptionsSource, options);

    ASSERT_TRUE (result.wasOk()) << compiler.getDiagnostics().toString();

    const auto& optimizationReport = compiler.getOptimizationReport();
    EXPECT_EQ (0u, optimizationReport.generatedCodeSize);
    EXPECT_EQ (0.0, optimizationReport.compileTimeMilliseconds);
    EXPECT_TRUE (optimizationReport.cacheDecision.isEmpty());
}

TEST (YdspCompilerOptionsTests, C11GenerationReportsTransformSitesOnlyWhenRequested)
{
    const auto source = R"YDSP(
        processor Spectrum {
            output stream out;
            state float samples[64], bins[128];
            process block {
                fft (samples, bins);
                for n in 0..blockSize {
                    ifft (bins, samples);
                    out[n] = samples[0];
                }
            }
        }
        graph G { output stream y; node s = Spectrum; connection { s.out -> y; } }
    )YDSP";

    YdspCompiler compiler;
    YdspGenerateOptions options;
    options.className = "SpectrumProgram";
    options.emitOptimizationReport = true;
    ASSERT_TRUE (compiler.generateSource (source, options).wasOk()) << compiler.getDiagnostics().toString();

    const auto& kernels = compiler.getOptimizationReport().executionReport.getKernels();
    ASSERT_EQ (1u, kernels.size());
    EXPECT_EQ ("blockSize", kernels[0].iterationExpression);
    const auto& transforms = kernels[0].transforms;
    ASSERT_EQ (2u, transforms.size());
    EXPECT_EQ (64, transforms[0].size);
    EXPECT_FALSE (transforms[0].inverse);
    EXPECT_EQ ("1", transforms[0].iterationExpression);
    EXPECT_EQ (64, transforms[1].size);
    EXPECT_TRUE (transforms[1].inverse);
    EXPECT_EQ ("blockSize", transforms[1].iterationExpression);

    options.emitOptimizationReport = false;
    ASSERT_TRUE (compiler.generateSource (source, options).wasOk()) << compiler.getDiagnostics().toString();
    EXPECT_TRUE (compiler.getOptimizationReport().executionReport.getKernels().empty());
}

TEST (YdspCompilerOptionsTests, ScalarFloat32ExpInlinePathIsUsedUnderFastMathOnAArch64)
{
#if ASMJIT_ARCH_ARM
    const auto source = R"YDSP(
        processor P { input stream in; output stream out; process { out = exp (in); } }
        graph G { input stream x; output stream y; node p = P; connection { x -> p.in; p.out -> y; } }
    )YDSP";

    // Under fastMath on scalar baseline (no FMA), exp() lowers to an inline
    // float64-expanded polynomial with no libm blr call. Under host targetPolicy
    // with scalar baseline optimizationTier, hardware fmadd is emitted directly.
    YdspCompileOptions options;
    options.optimizationTier = YdspOptimizationTier::baseline;
    options.targetPolicy = YdspTargetPolicy::baseline;
    options.baselineTarget = YdspNativeTarget::scalar;
    options.emitAssemblyListing = true;

    options.fastMath = false;
    YdspCompiler strictCompiler;
    auto strictResult = strictCompiler.compile (source, options);
    ASSERT_TRUE (strictResult.wasOk()) << strictCompiler.getDiagnostics().toString();

    auto strictGraphOwner = std::move (strictResult).getValue();
    const auto& strictGraph = *strictGraphOwner;
    const auto strictListing = strictGraph.getDiagnostics().toString();
    EXPECT_TRUE (strictListing.contains ("blr"));
    EXPECT_FALSE (strictListing.contains ("fmadd"));

    options.fastMath = true;
    YdspCompiler fastCompiler;
    auto fastResult = fastCompiler.compile (source, options);
    ASSERT_TRUE (fastResult.wasOk()) << fastCompiler.getDiagnostics().toString();

    auto fastGraphOwner = std::move (fastResult).getValue();
    const auto& fastGraph = *fastGraphOwner;
    const auto fastListing = fastGraph.getDiagnostics().toString();
    EXPECT_FALSE (fastListing.contains ("blr")) << "inline fastMath exp must eliminate the libm call";

    options.targetPolicy = YdspTargetPolicy::host;
    YdspCompiler hostScalarCompiler;
    auto hostScalarResult = hostScalarCompiler.compile (source, options);
    ASSERT_TRUE (hostScalarResult.wasOk()) << hostScalarCompiler.getDiagnostics().toString();

    auto hostScalarGraphOwner = std::move (hostScalarResult).getValue();
    const auto& hostScalarGraph = *hostScalarGraphOwner;
    const auto hostScalarListing = hostScalarGraph.getDiagnostics().toString();
    EXPECT_FALSE (hostScalarListing.contains ("blr"));
    EXPECT_TRUE (hostScalarListing.contains ("fmadd")) << "the inline fastMath exp polynomial must use fmadd on AArch64";
#endif
}

TEST (YdspCompilerOptionsTests, RejectsSourcesPastTheSizeLimit)
{
    YdspCompiler compiler;
    const auto source = String::repeatedString (" ", static_cast<int> (YdspInputLimits::maxSourceBytes) + 1);

    EXPECT_FALSE (compiler.compile (source).wasOk());
    EXPECT_TRUE (compiler.getDiagnostics().toString().contains ("Source is too large"));
}

TEST (YdspCompilerOptionsTests, ValidationAcceptsLibrariesWithoutAnExecutableGraph)
{
    for (const auto* source : {
             "func twice (x: float) : float { return x * 2.0; }",
             "processor Gain { input stream in; output stream out; process { out = in * 2.0; } }",
             "let scale = 2; func twice (x: float) : float { return x * float (scale); }" })
    {
        SCOPED_TRACE (source);
        YdspCompiler compiler;
        EXPECT_TRUE (compiler.validate (source).wasOk()) << compiler.getDiagnostics().toString();
        EXPECT_FALSE (compiler.getDiagnostics().hasErrors());
        EXPECT_FALSE (compiler.compile (source).wasOk());
        EXPECT_TRUE (compiler.getDiagnostics().toString().contains ("at least one graph"));
    }
}

TEST (YdspCompilerOptionsTests, ValidationStillChecksProcessorAndLibraryBodies)
{
    for (const auto* source : {
             "func twice (x: float) : float { return missing; }",
             "func twice (x: float) : float { if (x > 0.0) { return missing; } return x; }",
             "func twice (x: float) : float { let value = missing; return value; }",
             "processor Gain { output stream out; func unused (x: float) : float { return missing; } process { out = 0.0; } }",
             "processor Gain { output stream out; process { out = missing; } }" })
    {
        SCOPED_TRACE (source);
        YdspCompiler compiler;
        ASSERT_FALSE (compiler.validate (source).wasOk());
        ASSERT_TRUE (compiler.getDiagnostics().hasErrors());
        EXPECT_TRUE (compiler.getDiagnostics().toString().contains ("missing"));
        EXPECT_FALSE (compiler.getDiagnostics().toString().contains ("at least one graph"));
        EXPECT_GT (compiler.getDiagnostics().getItem (0).range.startColumn, 0);
    }
}

TEST (YdspCompilerOptionsTests, ValidationScopesFunctionParametersAndLocals)
{
    const auto* source = R"(
        func twice (x: float) : float { let value = x * 2.0; return value; }
        func half (x: float) : float { let value = x * 0.5; return twice (value); }
        processor Gain {
            output stream out;
            state float x = 1.0;
            func local (x: float) : float { let value = half (x); return value; }
            process { let value = x; out = local (value); }
        }
    )";
    YdspCompiler compiler;
    EXPECT_TRUE (compiler.validate (source).wasOk()) << compiler.getDiagnostics().toString();
}
