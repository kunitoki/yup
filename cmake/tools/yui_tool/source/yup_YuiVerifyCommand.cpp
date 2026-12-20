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

#include "yup_YuiCommands.h"
#include "yup_YuiToolCheck.h"
#include "yup_YuiToolModels.h"

#include <iostream>
#include <iterator>
#include <optional>
#include <string>

using namespace yup;

namespace
{

struct EmbeddedOptions
{
    String base;
    String list;

    bool readOption (int argc, char** argv, int& i)
    {
        if (const auto* folder = readYuiToolOption (argc, argv, i, "--embedded-base"))
            base = folder;
        else if (const auto* file = readYuiToolOption (argc, argv, i, "--embedded"))
            list = file;
        else
            return false;

        return true;
    }

    Result load (YuiToolEmbedded& embedded) const
    {
        if (base.isEmpty() || list.isEmpty())
            return Result::fail ("--embedded-base <dir> and --embedded <list file> go together");

        const auto workingDirectory = File::getCurrentWorkingDirectory();
        embedded.manifest = workingDirectory.getChildFile (list);
        embedded.base = workingDirectory.getChildFile (base);
        if (! embedded.manifest.existsAsFile() || ! embedded.base.isDirectory())
            return Result::fail ("can't read '" + (embedded.manifest.existsAsFile() ? base : list) + "'");

        embedded.paths = StringArray::fromLines (embedded.manifest.loadFileAsString());
        embedded.paths.trim();
        embedded.paths.removeEmptyStrings();
        return Result::ok();
    }
};

struct CheckOptions
{
    StringArray paths;
    YuiToolModels models;
    std::optional<YuiToolEmbedded> embedded;
    std::optional<String> unsavedText;
    bool hasModels = false;
    bool json = false;
    bool includeWarnings = false;
    bool strict = false;

    Result readOption (int argc, char** argv, int& i)
    {
        const String argument (argv[i]);
        if (argument == "--json")
        {
            json = true;
        }
        else if (const auto* given = readYuiToolOption (argc, argv, i, "--models"))
        {
            if (const auto loaded = models.load (given); loaded.failed())
                return loaded;

            hasModels = true;
        }
        else if (argument.startsWithChar ('-'))
        {
            return Result::fail ("invalid argument: " + argument);
        }
        else
        {
            paths.add (argument);
        }

        return Result::ok();
    }
};

int checkFiles (const CheckOptions& options)
{
    if (options.paths.isEmpty())
        return refuseYuiToolCommand (Result::fail ("Checking requires .yui files, or --stdin with --path <file.yui>"));

    const auto workingDirectory = File::getCurrentWorkingDirectory();
    if (! options.unsavedText.has_value())
    {
        for (const auto& path : options.paths)
            if (! workingDirectory.getChildFile (path).existsAsFile())
                return refuseYuiToolCommand (Result::fail ("can't read '" + path + "'"));
    }

    const auto* embedded = options.embedded ? &*options.embedded : nullptr;
    Array<var> records;
    int numErrors = 0;
    int numWarnings = 0;

    for (const auto& path : options.paths)
    {
        const auto file = workingDirectory.getChildFile (path);

        // Without models given, each file is checked with those next to it
        YuiToolModels beside;

        if (! options.hasModels)
            if (const auto loaded = beside.loadBeside (file); loaded.failed())
                return refuseYuiToolCommand (loaded);

        for (const auto& problem : findYuiToolFileProblems (file, options.unsavedText, options.hasModels ? options.models : beside, embedded))
        {
            if (! problem.isError && ! options.includeWarnings)
                continue;

            ++(problem.isError ? numErrors : numWarnings);

            if (options.json)
                records.add (problem.toJson());
            else
                problem.print();
        }
    }

    if (options.json)
        std::cout << JSON::toString (var::object ({ { "diagnostics", var (records) } })).toStdString() << "\n";

    return numErrors > 0 || (options.strict && numWarnings > 0) ? 1 : 0;
}

} // namespace

int runYuiVerifyCommand (int argc, char** argv)
{
    CheckOptions options;
    EmbeddedOptions source;

    for (int i = 2; i < argc; ++i)
    {
        if (source.readOption (argc, argv, i))
            continue;

        if (const auto result = options.readOption (argc, argv, i); result.failed())
            return refuseYuiToolCommand (result);
    }

    if (source.base.isNotEmpty() || source.list.isNotEmpty())
        if (const auto result = source.load (options.embedded.emplace()); result.failed())
            return refuseYuiToolCommand (result);

    return checkFiles (options);
}

int runYuiLintCommand (int argc, char** argv)
{
    CheckOptions options;
    options.includeWarnings = true;
    String unsavedPath;
    bool readStdin = false;

    for (int i = 2; i < argc; ++i)
    {
        const String argument (argv[i]);
        if (argument == "--strict")
            options.strict = true;
        else if (argument == "--stdin")
            readStdin = true;
        else if (const auto* path = readYuiToolOption (argc, argv, i, "--path"))
            unsavedPath = path;
        else if (const auto result = options.readOption (argc, argv, i); result.failed())
            return refuseYuiToolCommand (result);
    }

    if (readStdin != unsavedPath.isNotEmpty() || (readStdin && ! options.paths.isEmpty()))
        return refuseYuiToolCommand (Result::fail ("Checking requires .yui files, or --stdin with --path <file.yui>"));

    if (readStdin)
    {
        const std::string input { std::istreambuf_iterator<char> (std::cin), std::istreambuf_iterator<char>() };
        options.unsavedText = String::fromUTF8 (input.data(), static_cast<int> (input.size()));
        options.paths.add (unsavedPath);
    }

    return checkFiles (options);
}

int runYuiPrecompileCommand (int argc, char** argv)
{
    EmbeddedOptions source;
    String input, output;

    for (int i = 2; i < argc; ++i)
    {
        if (source.readOption (argc, argv, i))
            continue;

        if (const auto* target = readYuiToolOption (argc, argv, i, "--output"))
            output = target;
        else if (input.isEmpty() && argv[i][0] != '-')
            input = argv[i];
        else
            return refuseYuiToolCommand (Result::fail ("invalid argument: " + String (argv[i])));
    }

    if (input.isEmpty() || output.isEmpty() || source.list.isEmpty() || source.base.isEmpty())
        return refuseYuiToolCommand (Result::fail ("precompile requires one .yui file, --embedded-base, --embedded and --output"));

    YuiToolEmbedded embedded;
    if (const auto result = source.load (embedded); result.failed())
        return refuseYuiToolCommand (result);

    const auto workingDirectory = File::getCurrentWorkingDirectory();
    const auto file = workingDirectory.getChildFile (input);
    if (const auto result = precompileYuiToolFile (file, embedded, workingDirectory.getChildFile (output)); result.failed())
    {
        std::cerr << file.getFullPathName() << ": error: " << result.getErrorMessage() << "\n";
        return 1;
    }

    return 0;
}
