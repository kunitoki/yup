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

class YdspSourceGenerationTests : public ::testing::Test
{
protected:
    // `out = in * gain;` is on line 8, and the statement of the handler on line 12
    static constexpr const char* patch =
        "processor Voice\n"
        "{\n"
        "    input stream in;\n"
        "    output stream out;\n"
        "    input parameter float gain = 0.5 [[ name: \"Gain \\\"A\\\"\", min: 0, max: 2 ]];\n"
        "    input event notes;\n"
        "    state float level = 1.0;\n"
        "    process { out = in * gain * level; }\n"
        "\n"
        "    event notes (e: noteOn)\n"
        "    {\n"
        "        level = e.velocity;\n"
        "    }\n"
        "}\n"
        "\n"
        "graph Main\n"
        "{\n"
        "    input stream in;\n"
        "    output stream out;\n"
        "    input event notes;\n"
        "    node voice = Voice;\n"
        "    connection\n"
        "    {\n"
        "        in -> voice.in;\n"
        "        notes -> voice.notes;\n"
        "        voice.out -> out;\n"
        "    }\n"
        "}\n";

    static File patchFile()
    {
        return File::getCurrentWorkingDirectory().getChildFile ("patches").getChildFile ("Voice Patch.ydsp");
    }

    static YdspGenerateOptions options()
    {
        YdspGenerateOptions result;
        result.className = "VoicePatch";
        result.kernelSourcePath = "/generated/VoicePatch.c";
        return result;
    }

    static YdspGeneratedSource generate (const YdspGenerateOptions& generateOptions)
    {
        YdspCompiler compiler;
        auto generated = compiler.generateSource (patch, generateOptions, patchFile().getFullPathName());
        EXPECT_TRUE (generated.wasOk()) << generated.getErrorMessage();

        return generated.wasOk() ? generated.getReference() : YdspGeneratedSource {};
    }

    static StringArray linesStartingWith (const String& text, const String& prefix)
    {
        StringArray lines;

        for (const auto& line : StringArray::fromLines (text))
            if (line.startsWith (prefix))
                lines.add (line);

        return lines;
    }

    static String quotedPath (const String& path)
    {
        return "\"" + path.replaceCharacter ('\\', '/') + "\"";
    }
};

TEST_F (YdspSourceGenerationTests, KernelsAreCFunctionsNamedAfterTheClass)
{
    const auto generated = generate (options());

    EXPECT_TRUE (generated.kernelSource.contains ("void VoicePatch_kernel0 (void* context)\n{"));
    EXPECT_TRUE (generated.kernelSource.contains ("YdspKernelContext* const ctx = (YdspKernelContext*) context;"));
    EXPECT_TRUE (generated.kernelSource.contains ("YdspEventContext* const ctx = (YdspEventContext*) context;"));
    EXPECT_TRUE (generated.programHeader.contains ("class VoicePatch\n{"));
    EXPECT_TRUE (generated.programHeader.contains ("void VoicePatch_kernel0 (void* context);"));
    EXPECT_TRUE (generated.programHeader.contains ("program.kernels.push_back ({ &VoicePatch_kernel0, false });"));
    EXPECT_TRUE (generated.programHeader.contains (", true });"));
}

TEST_F (YdspSourceGenerationTests, GeneratedFilesIncludeNothingOfYup)
{
    const auto generated = generate (options());

    for (const auto& include : linesStartingWith (generated.kernelSource, "#include"))
        EXPECT_TRUE (include.contains ("<") && ! include.containsIgnoreCase ("yup")) << include;

    EXPECT_TRUE (linesStartingWith (generated.programHeader, "#include").isEmpty());
    EXPECT_FALSE (generated.programHeader.fromFirstOccurrenceOf ("#pragma once", false, false).contains ("yup::"));
}

TEST_F (YdspSourceGenerationTests, TextsOfThePatchAreEscaped)
{
    const auto generated = generate (options());

    EXPECT_TRUE (generated.programHeader.contains ("Description::text (\"Gain \\\"A\\\"\")"));
}

TEST_F (YdspSourceGenerationTests, LineDirectivesMapKernelsToTheStatementsOfThePatch)
{
    const auto generated = generate (options());
    const auto path = quotedPath (patchFile().getFullPathName());

    EXPECT_TRUE (generated.kernelSource.contains ("#line 8 " + path + "\n"));
    EXPECT_TRUE (generated.kernelSource.contains ("#line 12 " + path + "\n"));

    // What belongs to no statement is mapped back to the generated file, at the line it is on
    const auto lines = StringArray::fromLines (generated.kernelSource);
    int numResets = 0;

    for (int index = 0; index < lines.size(); ++index)
    {
        if (! lines[index].endsWith ("\"/generated/VoicePatch.c\""))
            continue;

        EXPECT_EQ ("#line " + String (index + 2) + " \"/generated/VoicePatch.c\"", lines[index]);
        ++numResets;
    }

    EXPECT_GT (numResets, 0);
}

TEST_F (YdspSourceGenerationTests, LineDirectivesCanBeLeftOut)
{
    auto plain = options();
    plain.lineDirectives = false;

    EXPECT_TRUE (linesStartingWith (generate (plain).kernelSource, "#line").isEmpty());
}

TEST_F (YdspSourceGenerationTests, GenerationIsDeterministic)
{
    const auto first = generate (options());
    const auto second = generate (options());

    EXPECT_EQ (first.kernelSource, second.kernelSource);
    EXPECT_EQ (first.programHeader, second.programHeader);
}

TEST_F (YdspSourceGenerationTests, ReportsPortableKernelBytesWithoutChangingGeneratedSource)
{
    YdspCompiler compiler;
    auto settings = options();
    settings.emitOptimizationReport = true;
    const auto generated = compiler.generateSource (patch, settings);
    ASSERT_TRUE (generated.wasOk()) << generated.getErrorMessage();
    const auto& report = compiler.getOptimizationReport();
    EXPECT_EQ ("Portable C11", report.selectedMicroarchitecture);
    EXPECT_TRUE (report.vectorizationEnabled);
    EXPECT_EQ (generated.getReference().kernelSource.getNumBytesAsUTF8(), report.generatedCodeSize);

    settings.emitOptimizationReport = false;
    const auto plain = compiler.generateSource (patch, settings);
    ASSERT_TRUE (plain.wasOk()) << plain.getErrorMessage();
    EXPECT_EQ (generated.getReference().kernelSource, plain.getReference().kernelSource);
    EXPECT_EQ (generated.getReference().programHeader, plain.getReference().programHeader);
    EXPECT_EQ (0u, compiler.getOptimizationReport().generatedCodeSize);
}

TEST_F (YdspSourceGenerationTests, Avx2GenerationUsesDeploymentWidthForVoiceBatchesAndReports)
{
    const auto voices = String (patch).replace ("node voice = Voice;", "node voice = Voice[8];")
                                      .replace ("in * gain * level", "fma (level, in, gain)");
    auto settings = options();
    settings.fastMath = false;
    settings.emitOptimizationReport = true;
    settings.target = YdspGenerateTarget::avx2;

    YdspCompiler compiler;
    const auto generated = compiler.generateSource (voices, settings);
    ASSERT_TRUE (generated.wasOk()) << generated.getErrorMessage();
    EXPECT_TRUE (generated.getReference().programHeader.contains ("kernel.batchVoiceWidth = 8;"));
    EXPECT_TRUE (generated.getReference().kernelSource.contains ("#error \"This YDSP patch requires AVX2"));
    const auto& report = compiler.getOptimizationReport();
    EXPECT_EQ (YdspNativeTarget::avx2, report.selectedIsa);
    EXPECT_EQ (8, report.vectorWidth);
    EXPECT_FALSE (report.contractionEnabled);
}

TEST_F (YdspSourceGenerationTests, VoiceBatchesUseGeneratedTargetCapabilities)
{
    const auto voices = String (patch).replace ("node voice = Voice;", "node voice = Voice[4];");
    const auto checkBatch = [&] (const String& expression, bool vectorMath, bool expectBatch)
    {
        auto settings = options();
        settings.fastMath = false;
        settings.vectorMath = vectorMath;

        YdspCompiler compiler;
        const auto generated = compiler.generateSource (voices.replace ("in * gain * level", expression), settings);
        ASSERT_TRUE (generated.wasOk()) << generated.getErrorMessage();
        EXPECT_EQ (expectBatch, generated.getReference().programHeader.contains ("kernel.batchVoiceWidth = 4;")) << expression;
    };

    checkBatch ("fma (level, in, gain)", false, true);
    checkBatch ("sin (level * in)", true, true);
    checkBatch ("sin (level * in)", false, false);
}

TEST_F (YdspSourceGenerationTests, SampleScheduleKeepsVoiceBatchingForRecursiveVoices)
{
    const auto voices = String (patch).replace ("node voice = Voice;", "node voice = Voice[4];");
    auto settings = options();
    settings.loopSchedule = YdspLoopSchedule::samples;
    YdspCompiler compiler;
    const auto independent = compiler.generateSource (voices, settings);
    ASSERT_TRUE (independent.wasOk()) << independent.getErrorMessage();
    EXPECT_FALSE (independent.getReference().programHeader.contains ("kernel.batchVoiceWidth = 4;"));

    const auto recursive = compiler.generateSource (voices.replace ("out = in * gain * level;", "level = level * gain + in; out = level;"), settings);
    ASSERT_TRUE (recursive.wasOk()) << recursive.getErrorMessage();
    EXPECT_TRUE (recursive.getReference().programHeader.contains ("kernel.batchVoiceWidth = 4;"));
}

TEST_F (YdspSourceGenerationTests, RejectsAClassNameThatIsNoIdentifier)
{
    for (const auto* name : { "", "1Patch", "Voice-Patch", "Voice Patch" })
    {
        auto invalid = options();
        invalid.className = name;

        YdspCompiler compiler;
        const auto generated = compiler.generateSource (patch, invalid, patchFile().getFullPathName());

        EXPECT_FALSE (generated.wasOk()) << name;
        EXPECT_TRUE (generated.getErrorMessage().contains ("C identifier")) << generated.getErrorMessage();
    }
}

TEST_F (YdspSourceGenerationTests, ReportsTheErrorsOfThePatch)
{
    YdspCompiler compiler;
    const auto generated = compiler.generateSource ("processor Broken { process { out = 1.0; } }", options());

    EXPECT_FALSE (generated.wasOk());
    EXPECT_TRUE (compiler.getDiagnostics().hasErrors());
}

TEST_F (YdspSourceGenerationTests, EmbeddedSupportIsTheOneOfTheModule)
{
    const auto moduleFolder = File (__FILE__)
                                  .getParentDirectory()
                                  .getParentDirectory()
                                  .getParentDirectory()
                                  .getChildFile ("modules")
                                  .getChildFile ("yup_dsp_jit");

    if (! moduleFolder.isDirectory())
        GTEST_SKIP() << "module sources not available on this platform";

    const auto files = YdspCCodegen::getSupportFiles();
    ASSERT_FALSE (files.empty());

    for (const auto& [name, text] : files)
        EXPECT_EQ (moduleFolder.getChildFile (name).loadFileAsString().replace ("\r\n", "\n"), text)
            << name;

    const auto support = YdspCCodegen::getSupportSource();
    EXPECT_TRUE (support.contains ("typedef struct YdspKernelContext"));
    EXPECT_TRUE (support.contains ("ydsp_add_sat_i32"));
    EXPECT_FALSE (support.contains ("#pragma once"));
    EXPECT_FALSE (support.contains ("#include \""));
}
