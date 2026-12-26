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

#include "yup_YdspCommands.h"

#include <iostream>

using namespace yup;

bool writeYdspDependencyFile (const File& dependencyFile, const File& target, const File& input, const YdspCompiler& compiler)
{
    const auto escaped = [] (const File& file)
    {
        return file.getFullPathName().replaceCharacter (File::getSeparatorChar(), '/').replace (" ", "\\ ").replace ("#", "\\#").replace ("$", "$$");
    };

    StringArray dependencies;
    dependencies.add (escaped (input));

    for (const auto& sourceId : compiler.getDiagnostics().getSourceIds())
        if (File::isAbsolutePath (sourceId) && File (sourceId).existsAsFile())
            dependencies.addIfNotAlreadyThere (escaped (File (sourceId)));

    for (const auto& sample : compiler.getProjectSamples())
        dependencies.addIfNotAlreadyThere (escaped (sample.file));

    return dependencyFile.replaceWithText (escaped (target) + ": \\\n  " + dependencies.joinIntoString (" \\\n  ") + "\n");
}

int runYdspGenerateCommand (int argc, char** argv)
{
    File input;
    File outputDirectory;
    File dependencyFile;
    String mainOverride;
    YdspGenerateOptions options;
    String scheduleName = "automatic";

    for (int i = 2; i < argc; ++i)
    {
        const String argument (argv[i]);
        const bool hasValue = i + 1 < argc;

        if (argument == "--no-fast-math")
            options.fastMath = false;
        else if (argument == "--trace")
            options.enableTracing = true;
        else if (argument == "--no-vector-math")
            options.vectorMath = false;
        else if (argument == "--no-line-directives")
            options.lineDirectives = false;
        else if (argument == "--optimization-report")
            options.emitOptimizationReport = true;
        else if (argument == "--loop-schedule")
        {
            const String name = hasValue ? argv[++i] : "";
            scheduleName.clear();
            for (const auto& policy : ydspSchedules)
                for (const auto& choice : ydspLoopChoices (policy))
                    if (choice.name == name)
                    {
                        scheduleName = choice.name;
                        options.loopSchedule = choice.schedule;
                    }
            if (scheduleName.isEmpty())
            {
                std::cerr << "Unknown --loop-schedule: " << name << "\n";
                return 2;
            }
        }
        else if (argument == "--c11-target")
        {
            const String target = hasValue ? argv[++i] : "";
            if (target == "portable")
                options.target = YdspGenerateTarget::portable;
            else if (target == "avx2")
                options.target = YdspGenerateTarget::avx2;
            else
            {
                std::cerr << "--c11-target requires portable or avx2\n";
                return 2;
            }
        }
        else if (argument == "--output" && hasValue)
            outputDirectory = File::getCurrentWorkingDirectory().getChildFile (argv[++i]);
        else if (argument == "--depfile" && hasValue)
            dependencyFile = File::getCurrentWorkingDirectory().getChildFile (argv[++i]);
        else if (argument == "--name" && hasValue)
            options.className = argv[++i];
        else if (argument == "--main" && hasValue)
            mainOverride = argv[++i];
        else if (input == File() && ! argument.startsWithChar ('-'))
            input = File::getCurrentWorkingDirectory().getChildFile (argument);
        else
        {
            std::cerr << "invalid argument: " << argv[i] << "\n";
            return 2;
        }
    }

    if (input == File() || outputDirectory == File())
    {
        std::cerr << "Generation requires an input file and --output <directory>\n";
        return 2;
    }

    const bool isProject = input.hasFileExtension ("ydsp-project");

    if (! input.existsAsFile() || ! input.hasFileExtension ("ydsp;ydsp-project") || (mainOverride.isNotEmpty() && ! isProject))
    {
        std::cerr << "Expected an existing .ydsp or .ydsp-project file; --main requires a project\n";
        return 2;
    }

    if (options.className.isEmpty())
        options.className = input.getFileNameWithoutExtension();

    const auto sourceFile = outputDirectory.getChildFile (options.className + ".c");
    const auto headerFile = outputDirectory.getChildFile (options.className + ".h");
    options.kernelSourcePath = sourceFile.getFullPathName();

    YdspCompiler compiler;

    const auto generated = isProject
                             ? compiler.generateProjectSource (input, options, mainOverride)
                             : compiler.generateSource (input.loadFileAsString(), options, input.getFullPathName());

    if (! generated)
    {
        std::cerr << (compiler.getDiagnostics().hasErrors() ? compiler.getDiagnostics().toString() : generated.getErrorMessage()).toStdString() << "\n";
        return 1;
    }

    if (! outputDirectory.createDirectory()
        || ! sourceFile.replaceWithText (generated.getReference().kernelSource)
        || ! headerFile.replaceWithText (generated.getReference().programHeader)
        || (dependencyFile != File() && ! writeYdspDependencyFile (dependencyFile, sourceFile, input, compiler)))
    {
        std::cerr << "Failed to write the generated files to " << outputDirectory.getFullPathName().toStdString() << "\n";
        return 3;
    }

    if (options.emitOptimizationReport)
    {
        const auto& report = compiler.getOptimizationReport();
        Array<var> rejected;
        for (const auto& reason : report.rejectedTransforms)
            rejected.add (reason);
        const auto output = var::object ({ { "target", report.selectedMicroarchitecture },
                                          { "loopSchedule", scheduleName },
                                          { "fastMath", report.fastMath },
                                          { "vectorWidth", report.vectorWidth },
                                          { "vectorizationEnabled", report.vectorizationEnabled },
                                          { "unrollingEnabled", report.unrollingEnabled },
                                          { "contractionEnabled", report.contractionEnabled },
                                          { "kernelSourceBytes", static_cast<int64> (report.generatedCodeSize) },
                                          { "executionReport", describeYdspExecution (report.executionReport) },
                                          { "generationMilliseconds", report.compileTimeMilliseconds },
                                          { "rejectedTransforms", std::move (rejected) },
                                          { "diagnostics", compiler.getDiagnostics().toString() } });
        std::cout << JSON::toString (output, true).toStdString() << "\n";
    }

    return 0;
}
