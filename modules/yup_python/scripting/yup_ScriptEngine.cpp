/*
  ==============================================================================

   This file is part of the YUP library.
   Copyright (c) 2025 - kunitoki@gmail.com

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

#include "yup_ScriptEngine.h"
#include "yup_ScriptBindings.h"
#include "yup_ScriptException.h"
#include "yup_ScriptUtilities.h"

#include <charconv>
#include <string_view>

namespace yup
{

namespace py = pybind11;

namespace
{

//==============================================================================

[[maybe_unused]] String replaceBrokenLineNumbers (std::string_view input, const String& code)
{
    constexpr std::string_view marker = "\n  <string>(";
    auto pos = input.rfind ("\n\nAt:\n");
    if (pos == std::string_view::npos)
        return String::fromUTF8 (input.data());

    const auto codeLines = StringArray::fromLines (code);
    std::string output;
    while ((pos = input.find (marker, pos)) != std::string_view::npos)
    {
        pos += marker.size();
        int line = 0;
        const auto [end, error] = std::from_chars (input.data() + pos, input.data() + input.size(), line);
        // pybind11 prefixes the script with a UTF-8 encoding declaration.
        if (error != std::errc() || line < 2 || line - 2 >= codeLines.size() || ! input.substr (end - input.data()).starts_with ("): "))
            continue;

        output += input.substr (0, pos);
        output += std::to_string (line - 1) + "): '" + codeLines[line - 2].toStdString() + "'";
        input.remove_prefix (end - input.data() + 1);
        pos = 0;
    }

    output += input;
    return String (output);
}

bool hasPythonLibrary (const File& home, const String& libraryPath)
{
    const auto marker = home.getChildFile (libraryPath + "encodings/__init__.py");
    return marker.existsAsFile() && marker.getSize() > 0;
}

bool installScriptingHome (const File& home, const String& libraryPath, const MemoryBlock& archive, bool forceInstall)
{
    if (archive.getSize() == 0 || home.createDirectory().failed())
        return false;

    MemoryInputStream stream (archive, false);
    ZipFile zip (stream);
    for (int i = 0; i < zip.getNumEntries(); ++i)
        if (zip.getEntry (i)->isSymbolicLink)
            return false;

    const auto staging = home.getChildFile (".python-" + Uuid().toString());
    const auto unpacked = staging.getChildFile ("new");
    const auto backup = staging.getChildFile ("old");
    bool keepBackup = false;
    const ScopeGuard cleanup { [&]
    {
        if (! keepBackup && ! staging.deleteRecursively())
            YUP_DBG ("Failed to remove Python staging directory: " << staging.getFullPathName());
    } };

    if (zip.uncompressTo (unpacked).failed() || ! hasPythonLibrary (unpacked, libraryPath))
        return false;

    // The home may be shared. Replace the versioned library as a unit, but merge bin, include and other shared directories.
    const auto replaceDirectory = forceInstall && libraryPath.isNotEmpty() ? home.getChildFile (libraryPath) : File();
    std::vector<std::pair<File, File>> moves;
    const auto move = [&] (const File& from, const File& to)
    {
        if (to.getParentDirectory().createDirectory().failed() || ! from.moveFileTo (to))
            return false;
        moves.emplace_back (from, to);
        return true;
    };

    const auto install = [&] (auto& self, const File& directory) -> bool
    {
        for (const auto& item : directory.findChildFiles (File::findFilesAndDirectories, false))
        {
            const auto path = item.getRelativePathFrom (unpacked);
            const auto target = home.getChildFile (path);
            if (target.isSymbolicLink() || target == staging)
                return false;

            if (target.exists())
            {
                if (target.isDirectory() != item.isDirectory())
                    return false;

                if (target.isDirectory() && target != replaceDirectory)
                {
                    if (! self (self, item))
                        return false;
                    continue;
                }

                if (! move (target, backup.getChildFile (path)))
                    return false;
            }

            if (! move (item, target))
                return false;
        }
        return true;
    };

    if (install (install, unpacked) && hasPythonLibrary (home, libraryPath))
        return true;

    for (auto it = moves.rbegin(); it != moves.rend(); ++it)
        if (! it->second.moveFileTo (it->first))
            keepBackup = true;

    if (keepBackup)
        Logger::writeToLog ("Failed to restore Python home, retained backup at " + staging.getFullPathName());
    return false;
}

} // namespace

//==============================================================================

std::unique_ptr<PyConfig> ScriptEngine::prepareScriptingHome (
    const File& destinationFolder,
    std::function<MemoryBlock (const char*)> standardLibraryCallback,
    bool forceInstall)
{
    String libraryPath;
#if ! YUP_WINDOWS
    libraryPath << "lib/python" << PY_MAJOR_VERSION << "." << PY_MINOR_VERSION << "/";
#endif

    if (forceInstall || ! hasPythonLibrary (destinationFolder, libraryPath))
    {
        String archiveName;
        archiveName << "python" << PY_MAJOR_VERSION << PY_MINOR_VERSION << "_zip";
        if (! standardLibraryCallback || ! installScriptingHome (destinationFolder, libraryPath, standardLibraryCallback (archiveName.toRawUTF8()), forceInstall))
            return nullptr;
    }

    PyPreConfig preconfig;
    PyPreConfig_InitIsolatedConfig (&preconfig);
    preconfig.utf8_mode = 1;

    if (PyStatus status = Py_PreInitialize (&preconfig); PyStatus_IsError (status))
    {
        YUP_DBG ("Failed Py_PreInitialize");
        return nullptr;
    }

    auto config = std::make_unique<PyConfig>();

    PyConfig_InitIsolatedConfig (config.get());
    const auto applicationFile = File::getSpecialLocation (File::currentApplicationFile);

    if (auto status = PyConfig_Read (config.get()); PyStatus_Exception (status))
    {
        YUP_DBG ("Failed PyConfig_Read");
        PyConfig_Clear (config.get());
        return nullptr;
    }

    if (auto status = PyConfig_SetBytesString (config.get(), &config->program_name, applicationFile.getFullPathName().toRawUTF8()); PyStatus_Exception (status))
    {
        YUP_DBG ("Failed config->program_name");
        PyConfig_Clear (config.get());
        return nullptr;
    }

    if (auto status = PyConfig_SetBytesString (config.get(), &config->home, destinationFolder.getFullPathName().toRawUTF8()); PyStatus_Exception (status))
    {
        YUP_DBG ("Failed config->home");
        PyConfig_Clear (config.get());
        return nullptr;
    }

    return config;
}

//==============================================================================

ScriptEngine::ScriptEngine()
    : ScriptEngine (StringArray {})
{
}

ScriptEngine::ScriptEngine (std::unique_ptr<PyConfig> config)
    : ScriptEngine (StringArray {}, std::move (config))
{
}

ScriptEngine::ScriptEngine (StringArray modules, std::unique_ptr<PyConfig> config)
    : customModules (std::move (modules))
{
    if (config != nullptr)
    {
        scriptingHome = String (config->home);
        pybind11::initialize_interpreter (config.get(), 0, nullptr, true);
    }
    else
    {
        pybind11::initialize_interpreter();
    }

    py::set_shared_data ("_YUP_ENGINE", this);
}

ScriptEngine::~ScriptEngine()
{
    py::set_shared_data ("_YUP_ENGINE", nullptr);

    pybind11::finalize_interpreter();
}

//==============================================================================

String ScriptEngine::getScriptingVersion() const
{
    String version;
    version << PY_MAJOR_VERSION << "." << PY_MINOR_VERSION << "." << PY_MICRO_VERSION;
    return version;
}

File ScriptEngine::getScriptingHome() const
{
    return scriptingHome;
}

//==============================================================================

Result ScriptEngine::runScript (const File& script, py::dict locals, py::dict globals)
{
    auto is = script.createInputStream();
    if (is == nullptr)
        return Result::fail ("Unable to open the requested script file");

    auto code = is->readEntireStreamAsString();
    is.reset();
    return runScript (code, std::move (locals), std::move (globals));
}

//==============================================================================

Result ScriptEngine::runScript (const String& code, py::dict locals, py::dict globals)
{
    py::gil_scoped_acquire acquire;

#if YUP_PYTHON_SCRIPT_CATCH_EXCEPTION
    try
#endif

    {
        [[maybe_unused]] const auto redirectStreamsUntilExit = ScriptStreamRedirection();

        for (const auto& m : customModules)
            globals[m.toRawUTF8()] = py::module_::import (m.toRawUTF8());

        py::str pythonCode { code.toRawUTF8(), code.getNumBytesAsUTF8() };

        py::exec (std::move (pythonCode), std::move (globals), std::move (locals));

        return Result::ok();
    }

#if YUP_PYTHON_SCRIPT_CATCH_EXCEPTION
    catch (const py::error_already_set& e)
    {
        return Result::fail (replaceBrokenLineNumbers (e.what(), code));
    }
    catch (...)
    {
        return Result::fail ("Unhandled exception while processing script");
    }
#endif
}

} // namespace yup
