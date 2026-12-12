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
#include <yup_dsp_jit/yup_dsp_jit.h>

#include <iostream>

using namespace yup;

// The sources the compiler read are what a hot reload watches as well.
bool writeYdspDependencyFile (const File& dependencyFile, const File& target, const File& input, const StringArray& sourceIds)
{
    const auto escaped = [] (const File& file)
    {
        return file.getFullPathName().replace ("\\", "/").replace (" ", "\\ ");
    };

    StringArray dependencies;
    dependencies.add (escaped (input));

    for (const auto& sourceId : sourceIds)
        if (File::isAbsolutePath (sourceId) && File (sourceId).existsAsFile())
            dependencies.addIfNotAlreadyThere (escaped (File (sourceId)));

    return dependencyFile.replaceWithText (escaped (target) + ": \\\n  " + dependencies.joinIntoString (" \\\n  ") + "\n");
}

int runYdspGenerateCommand (int argc, char** argv)
{
    File input;
    File outputDirectory;
    File dependencyFile;
    String mainOverride;
    YdspGenerateOptions options;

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
        || (dependencyFile != File() && ! writeYdspDependencyFile (dependencyFile, sourceFile, input, compiler.getDiagnostics().getSourceIds())))
    {
        std::cerr << "Failed to write the generated files to " << outputDirectory.getFullPathName().toStdString() << "\n";
        return 3;
    }

    return 0;
}
