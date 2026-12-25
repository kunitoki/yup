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

#include <yup_dsp_jit/yup_dsp_jit.h>

struct YdspScheduleChoice
{
    const char* name;
    yup::YdspLoopSchedule schedule;
};

inline constexpr YdspScheduleChoice ydspSchedules[] {
    { "automatic", yup::YdspLoopSchedule::automatic },
    { "natural", yup::YdspLoopSchedule::natural },
    { "latency", yup::YdspLoopSchedule::latency },
    { "pressure", yup::YdspLoopSchedule::pressure }
};

/** Serializes the optimized kernels for graph inspection and C11 generation. */
yup::var describeYdspExecution (const yup::YdspExecutionReport& report);

/** Writes the input, source and sample dependencies of the last compilation. */
bool writeYdspDependencyFile (const yup::File& dependencyFile, const yup::File& target, const yup::File& input, const yup::YdspCompiler& compiler);

int runYdspCompilerCommand (int argc, char** argv);
int runYdspGenerateCommand (int argc, char** argv);
int runYdspInspectorCommand (int argc, char** argv);
int runYdspGraphCommand (int argc, char** argv);
int runYdspRenderCommand (int argc, char** argv);
int runYdspDevicesCommand (int argc, char** argv);
int runYdspPlayerCommand (int argc, char** argv);
int runYdspLspCommand();
