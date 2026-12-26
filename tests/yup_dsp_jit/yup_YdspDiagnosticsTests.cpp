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

#include <string>

namespace yup::test
{

//==============================================================================
// YdspDiagnosticsTests
//==============================================================================

TEST (YdspJitDiagnosticsTests, ShowsFiveLinesWithIssueThirdAndFullPath)
{
    YdspDiagnostics diagnostics;
    diagnostics.setSource ("outside before\none\ntwo\n  bad token\nfour\nfive\noutside after", "/patches/main.ydsp");
    diagnostics.addError ({ 4, 3, 4, 6 }, "Unknown symbol");

    EXPECT_EQ (String ("/patches/main.ydsp:4:3: error: Unknown symbol\n"
                       "  2 | one\n"
                       "  3 | two\n"
                       "  4 |   bad token\n"
                       "        ^~~\n"
                       "  5 | four\n"
                       "  6 | five"),
               diagnostics.toString());
}

TEST (YdspJitDiagnosticsTests, KeepsABoundedNumberOfErrors)
{
    YdspDiagnostics diagnostics;

    for (int i = 0; i < YdspInputLimits::maxErrors * 4; ++i)
    {
        diagnostics.addError (1, 1, "error");
        diagnostics.addWarning (1, 1, "warning");
    }

    int errors = 0;

    for (int i = 0; i < diagnostics.getCount(); ++i)
        if (diagnostics.getItem (i).severity == YdspSeverity::error)
            ++errors;

    EXPECT_EQ (YdspInputLimits::maxErrors + 1, errors);
    EXPECT_EQ (YdspInputLimits::maxErrors * 4 + errors, diagnostics.getCount());
    EXPECT_TRUE (diagnostics.toString().contains ("Too many errors"));
}

TEST (YdspJitDiagnosticsTests, CountsErrorsAgainAfterARollback)
{
    YdspDiagnostics diagnostics;
    diagnostics.addWarning (1, 1, "kept");

    const auto marker = diagnostics.mark();
    diagnostics.addError (1, 1, "speculative");
    EXPECT_TRUE (diagnostics.hasErrors());

    diagnostics.rollbackTo (marker);
    EXPECT_FALSE (diagnostics.hasErrors());
    EXPECT_EQ (1, diagnostics.getCount());
}

TEST (YdspJitDiagnosticsTests, LeavesLinesTooLongToReadOutOfTheExcerpt)
{
    YdspDiagnostics diagnostics;
    diagnostics.setSource ("short\n" + String::repeatedString ("x", 4096) + "\nlast", "long.ydsp");
    diagnostics.addError ({ 2, 2000, 2, 2001 }, "in the long line");

    EXPECT_EQ (String ("long.ydsp:2:2000: error: in the long line\n"
                       "  1 | short\n"
                       "  3 | last"),
               diagnostics.toString());
}

TEST (YdspJitDiagnosticsTests, KeepsTheTabsOfTheLineBelowTheCaret)
{
    YdspDiagnostics diagnostics;
    diagnostics.setSource ("\ta\tbad", "tabs.ydsp");
    diagnostics.addError ({ 1, 4, 1, 7 }, "issue");

    EXPECT_EQ (String ("tabs.ydsp:1:4: error: issue\n"
                       "  1 | \ta\tbad\n"
                       "      \t \t^~~"),
               diagnostics.toString());
}

TEST (YdspJitDiagnosticsTests, ClampsContextAtBothFileBoundaries)
{
    YdspDiagnostics diagnostics;
    diagnostics.setSource ("first\nsecond\nthird\nfourth", "short.ydsp");
    diagnostics.addError ({ 1, 1, 1, 2 }, "first issue");
    diagnostics.addWarning ({ 4, 7, 4, 7 }, "last issue");

    EXPECT_EQ (String ("short.ydsp:1:1: error: first issue\n"
                       "  1 | first\n      ^\n  2 | second\n  3 | third\n"
                       "short.ydsp:4:7: warning: last issue\n"
                       "  2 | second\n  3 | third\n  4 | fourth\n            ^"),
               diagnostics.toString());
}

TEST (YdspJitDiagnosticsTests, RangeSelectsImportedSourceAndPreservesTabs)
{
    YdspDiagnostics diagnostics;
    diagnostics.setSource ("root source", "main.ydsp");
    diagnostics.registerSource ("lib/filter.ydsp", "\tbad\nnext");
    diagnostics.addError ({ 1, 2, 2, 3, "lib/filter.ydsp" }, "Invalid expression");

    EXPECT_EQ (String ("lib/filter.ydsp:1:2: error: Invalid expression\n"
                       "  1 | \tbad\n      \t^~~\n  2 | next"),
               diagnostics.toString());
    EXPECT_EQ ("lib/filter.ydsp", diagnostics.getItem (0).range.sourceId);
}

TEST (YdspJitDiagnosticsTests, LegacyOverloadPopulatesRange)
{
    YdspDiagnostics diagnostics;
    diagnostics.addError (3, 4, "legacy");
    EXPECT_EQ (3, diagnostics.getItem (0).range.startLine);
    EXPECT_EQ (4, diagnostics.getItem (0).range.startColumn);
    EXPECT_EQ (diagnostics.getItem (0).range.startLine, diagnostics.getItem (0).line);
    EXPECT_EQ (diagnostics.getItem (0).range.startColumn, diagnostics.getItem (0).column);
}

TEST (YdspJitDiagnosticsTests, StartsEmptyWithNoErrors)
{
    YdspDiagnostics diagnostics;

    EXPECT_FALSE (diagnostics.hasErrors());
    EXPECT_EQ (0, diagnostics.getCount());
}

TEST (YdspJitDiagnosticsTests, AddErrorAndQuery)
{
    YdspDiagnostics diagnostics;

    diagnostics.addError ({ 1, 5, 1, 5 }, "syntax error: unexpected token");

    EXPECT_TRUE (diagnostics.hasErrors());
    EXPECT_EQ (1, diagnostics.getCount());

    const auto& item = diagnostics.getItem (0);
    EXPECT_EQ (YdspSeverity::error, item.severity);
    EXPECT_EQ (1, item.range.startLine);
    EXPECT_EQ (5, item.range.startColumn);
    EXPECT_EQ ("syntax error: unexpected token", item.message);
}

TEST (YdspJitDiagnosticsTests, AddWarningDoesNotSetHasErrors)
{
    YdspDiagnostics diagnostics;

    diagnostics.addWarning ({ 3, 10, 3, 10 }, "unused variable 'x'");

    EXPECT_FALSE (diagnostics.hasErrors());
    EXPECT_EQ (1, diagnostics.getCount());

    const auto& item = diagnostics.getItem (0);
    EXPECT_EQ (YdspSeverity::warning, item.severity);
    EXPECT_EQ (3, item.range.startLine);
    EXPECT_EQ (10, item.range.startColumn);
    EXPECT_EQ ("unused variable 'x'", item.message);
}

TEST (YdspJitDiagnosticsTests, AddInfoDoesNotSetHasErrors)
{
    YdspDiagnostics diagnostics;

    diagnostics.addInfo ({ 2, 1, 2, 1 }, "loop bound inferred as blockSize");

    EXPECT_FALSE (diagnostics.hasErrors());
    EXPECT_EQ (1, diagnostics.getCount());

    const auto& item = diagnostics.getItem (0);
    EXPECT_EQ (YdspSeverity::info, item.severity);
}

TEST (YdspJitDiagnosticsTests, ErrorsDetectedAmongMixedSeverities)
{
    YdspDiagnostics diagnostics;

    diagnostics.addInfo ({ 1, 1, 1, 1 }, "parsing program");
    diagnostics.addWarning ({ 2, 1, 2, 1 }, "implicit float conversion");
    diagnostics.addError ({ 3, 1, 3, 1 }, "unknown symbol 'foo'");
    diagnostics.addInfo ({ 4, 1, 4, 1 }, "compilation finished");

    EXPECT_TRUE (diagnostics.hasErrors());
    EXPECT_EQ (4, diagnostics.getCount());

    EXPECT_EQ (YdspSeverity::info, diagnostics.getItem (0).severity);
    EXPECT_EQ (YdspSeverity::warning, diagnostics.getItem (1).severity);
    EXPECT_EQ (YdspSeverity::error, diagnostics.getItem (2).severity);
    EXPECT_EQ (YdspSeverity::info, diagnostics.getItem (3).severity);
}

TEST (YdspJitDiagnosticsTests, ReportsRegisteredSourceIds)
{
    YdspDiagnostics diagnostics;

    EXPECT_TRUE (diagnostics.getSourceIds().isEmpty());

    diagnostics.setSource ("root source", "main.ydsp");
    diagnostics.registerSource ("lib/filter.ydsp", "filter source");
    diagnostics.registerSource ("lib/filter.ydsp", "filter source again");
    diagnostics.setSource ("unnamed source");

    const auto ids = diagnostics.getSourceIds();
    ASSERT_EQ (2, ids.size());
    EXPECT_TRUE (ids.contains ("main.ydsp"));
    EXPECT_TRUE (ids.contains ("lib/filter.ydsp"));
}

TEST (YdspJitDiagnosticsTests, CompileRegistersEntryFileAndImports)
{
    const auto directory = File::getSpecialLocation (File::tempDirectory)
                               .getChildFile ("yup-ydsp-sources-" + Uuid().toString());
    ASSERT_TRUE (directory.createDirectory().wasOk());
    ASSERT_TRUE (directory.getChildFile ("lib").createDirectory().wasOk());

    const auto entry = directory.getChildFile ("Main.ydsp");
    ASSERT_TRUE (entry.replaceWithText (
        "import lib.Gain as lib; graph Main { input stream in; output stream out; node p = lib.Gain; connection { in -> p.in; p.out -> out; } }\n"));

    const auto imported = directory.getChildFile ("lib/Gain.ydsp");
    ASSERT_TRUE (imported.replaceWithText ("processor Gain { input stream in; output stream out; process { out = in * 2.0; } }\n"));

    YdspCompiler compiler;
    // The import base path is the input contract this test rests on: it must be
    // the entry file's own path on disk, otherwise the compiler cannot resolve
    // the entry's imports and the failure says nothing about import resolution.
    const auto entryPath = entry.getFullPathName();
    ASSERT_TRUE (File (entryPath).existsAsFile()) << entryPath;
    const auto result = compiler.compile (entry.loadFileAsString(), entryPath);
    ASSERT_TRUE (result.wasOk()) << entryPath << "\n"
                                 << compiler.getDiagnostics().toString();

    // getSourceIds() returns the closure sorted case-insensitively, so the
    // imported "lib/..." file sorts before "Main.ydsp". Ids are native paths,
    // so compare them as full paths instead of by separator-sensitive suffixes.
    const auto ids = compiler.getDiagnostics().getSourceIds();
    std::string found;

    for (const auto& id : ids)
    {
        if (! found.empty())
            found += " | ";

        found += id.toRawUTF8();
    }

    // ASSERT is fatal, so the indexed reads below only run for the expected count.
    ASSERT_EQ (2, ids.size()) << found;
    EXPECT_EQ (imported.getFullPathName(), ids[0]) << found;
    EXPECT_EQ (entry.getFullPathName(), ids[1]) << found;

    directory.deleteRecursively();
}

TEST (YdspJitDiagnosticsTests, ToStringWithoutSourceRendersMessages)
{
    YdspDiagnostics diagnostics;

    diagnostics.addError ({ 1, 5, 1, 5 }, "syntax error");
    diagnostics.addWarning ({ 2, 8, 2, 8 }, "unused variable");

    const auto str = diagnostics.toString();

    EXPECT_TRUE (str.contains ("error"));
    EXPECT_TRUE (str.contains ("syntax error"));
    EXPECT_TRUE (str.contains ("warning"));
    EXPECT_TRUE (str.contains ("unused variable"));
    // Line numbers should appear
    EXPECT_TRUE (str.contains ("1"));
    EXPECT_TRUE (str.contains ("2"));
}

TEST (YdspJitDiagnosticsTests, ToStringWithSourceRendersCaret)
{
    YdspDiagnostics diagnostics;

    diagnostics.setSource ("processor P {\n  out = in;\n}");
    diagnostics.addError ({ 2, 3, 2, 3 }, "expected ';'");

    const auto str = diagnostics.toString();

    // Should contain a caret (^) marker
    EXPECT_TRUE (str.contains ("^"));
    // Should contain the source line
    EXPECT_TRUE (str.contains ("out = in;"));
    // Should contain the error message
    EXPECT_TRUE (str.contains ("expected ';'"));

    // The caret lands exactly under column 3 of line 2 (the 'o' of "out"):
    // the source line renders as "  2 |   out = in;" and the caret line has
    // eight leading spaces before the '^'.
    EXPECT_TRUE (str.contains ("  2 |   out = in;\n        ^"));
}

TEST (YdspJitDiagnosticsTests, MultipleItemsAtSameLocation)
{
    YdspDiagnostics diagnostics;

    diagnostics.addError ({ 1, 10, 1, 10 }, "type mismatch");
    diagnostics.addError ({ 1, 10, 1, 10 }, "cannot assign to let");

    EXPECT_TRUE (diagnostics.hasErrors());
    EXPECT_EQ (2, diagnostics.getCount());

    EXPECT_EQ (1, diagnostics.getItem (0).range.startLine);
    EXPECT_EQ (10, diagnostics.getItem (0).range.startColumn);
    EXPECT_EQ (1, diagnostics.getItem (1).range.startLine);
    EXPECT_EQ (10, diagnostics.getItem (1).range.startColumn);
}

TEST (YdspJitDiagnosticsTests, ClearingSourceThenToString)
{
    YdspDiagnostics diagnostics;

    diagnostics.setSource ("processor P { }");
    diagnostics.addError ({ 1, 1, 1, 1 }, "error");

    auto s1 = diagnostics.toString();
    EXPECT_TRUE (s1.contains ("^"));

    // Setting empty source should still render (just without carets)
    diagnostics.setSource ("");
    auto s2 = diagnostics.toString();
    EXPECT_FALSE (s2.contains ("^"));
    EXPECT_TRUE (s2.contains ("error"));
}

TEST (YdspJitDiagnosticsTests, ReportsEndpointsAndStatesNamedLikeBuiltInConstants)
{
    YdspCompiler compiler;
    EXPECT_TRUE (compiler.compile (R"YDSP(
        processor P {
            input stream pi; output stream out;
            state float e;
            process { e = pi; out = e; }
        }
        graph G { input stream in; output stream out; node p = P; connection { in -> p.pi; p.out -> out; } }
    )YDSP").failed());

    const auto errors = compiler.getDiagnostics().toString();
    EXPECT_TRUE (errors.contains ("Endpoint 'pi' conflicts with a built-in constant")) << errors;
    EXPECT_TRUE (errors.contains ("State 'e' conflicts with a built-in constant")) << errors;
}

//==============================================================================
// YdspExecutionReportTests
//==============================================================================

TEST (YdspJitExecutionReportTests, EmptyReportIsSafe)
{
    YdspExecutionReport report;

    EXPECT_TRUE (report.getKernels().empty());
    EXPECT_EQ (0, report.getTotalBoundedIterations());
    EXPECT_TRUE (report.isProvenRealtimeSafe());
}

TEST (YdspJitExecutionReportTests, RoundsCarriedTicksPerVoiceAndRejectsFrameOverflow)
{
    YdspNodeReport node;
    node.voiceCount = 2;
    node.rateDivider = 4;
    EXPECT_EQ (4, node.maxVoiceFrames (5));
    EXPECT_EQ (0, node.maxVoiceFrames (0));
    EXPECT_FALSE (node.maxVoiceFrames (-1));

    node.rateDivider = 1;
    node.rateMultiplier = 8;
    node.voiceCount = std::numeric_limits<int>::max();
    EXPECT_FALSE (node.maxVoiceFrames (std::numeric_limits<int>::max()));
}

TEST (YdspJitExecutionReportTests, SingleKernelReportFields)
{
    YdspExecutionReport report;

    auto& kernels = report.getKernels();
    kernels.push_back ({ "MyKernel", 42, 128, true, { "blockSize" } });

    ASSERT_EQ (1u, report.getKernels().size());
    EXPECT_EQ ("MyKernel", report.getKernels()[0].name);
    EXPECT_EQ (42, report.getKernels()[0].instructionCount);
    EXPECT_EQ (128, report.getKernels()[0].boundedIterationCount);
    EXPECT_TRUE (report.getKernels()[0].provenRealtimeSafe);
    ASSERT_EQ (1u, report.getKernels()[0].loopBounds.size());
    EXPECT_EQ ("blockSize", report.getKernels()[0].loopBounds[0]);
    EXPECT_EQ (128, report.getTotalBoundedIterations());
    EXPECT_TRUE (report.isProvenRealtimeSafe());
}

TEST (YdspJitExecutionReportTests, MultipleKernelsAggregateCorrectly)
{
    YdspExecutionReport report;

    auto& kernels = report.getKernels();
    kernels.push_back ({ "A", 10, 32, true, {} });
    kernels.push_back ({ "B", 20, 64, true, {} });

    EXPECT_EQ (32 + 64, report.getTotalBoundedIterations());
    EXPECT_TRUE (report.isProvenRealtimeSafe());
}

TEST (YdspJitExecutionReportTests, OneUnsafeKernelMakesReportUnsafe)
{
    YdspExecutionReport report;

    auto& kernels = report.getKernels();
    kernels.push_back ({ "Safe", 10, 64, true, {} });
    kernels.push_back ({ "Unsafe", 0, 0, false, {} });

    EXPECT_FALSE (report.isProvenRealtimeSafe());
    EXPECT_EQ (64, report.getTotalBoundedIterations());
}

} // namespace yup::test
