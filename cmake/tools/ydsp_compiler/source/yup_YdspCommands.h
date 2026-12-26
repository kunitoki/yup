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
#include <vector>

struct YdspScheduleChoice
{
    yup::String name;
    yup::YdspLoopSchedule schedule;
};

inline const YdspScheduleChoice ydspSchedules[] {
    { "automatic", yup::YdspLoopSchedule::automatic },
    { "natural", yup::YdspLoopSchedule::natural },
    { "latency", yup::YdspLoopSchedule::latency },
    { "pressure", yup::YdspLoopSchedule::pressure },
    { "mix2", yup::YdspLoopSchedule::mix2 },
    { "mix4", yup::YdspLoopSchedule::mix4 }
};

/** Enumerates the eight loop transform combinations for one instruction policy. */
inline std::vector<YdspScheduleChoice> ydspLoopChoices (const YdspScheduleChoice& policy)
{
    using Schedule = yup::YdspLoopSchedule;
    const YdspScheduleChoice flags[] { { "separate", Schedule::separate }, { "rolled", Schedule::rolled }, { "samples", Schedule::samples } };
    std::vector<YdspScheduleChoice> choices { policy };
    choices.reserve (1u << std::size (flags));
    for (const auto& flag : flags)
    {
        const auto count = choices.size();
        for (size_t i = 0; i < count; ++i)
        {
            const auto& choice = choices[i];
            const auto name = choice.schedule == Schedule::automatic ? flag.name : choice.name + "+" + flag.name;
            choices.push_back ({ name, choice.schedule | flag.schedule });
        }
    }
    return choices;
}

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
