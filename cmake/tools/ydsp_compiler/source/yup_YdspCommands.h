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

#pragma once

namespace yup
{
class File;
class StringArray;
} // namespace yup

/** Writes the rule making `target` depend on `input` and on the sources of a
    compilation that are files, for a build system. Returns false on failure. */
bool writeYdspDependencyFile (const yup::File& dependencyFile, const yup::File& target, const yup::File& input, const yup::StringArray& sourceIds);

int runYdspCompilerCommand (int argc, char** argv);
int runYdspGenerateCommand (int argc, char** argv);
int runYdspInspectorCommand (int argc, char** argv);
int runYdspDevicesCommand (int argc, char** argv);
int runYdspPlayerCommand (int argc, char** argv);
int runYdspLspCommand();
