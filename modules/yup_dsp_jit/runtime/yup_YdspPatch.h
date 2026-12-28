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

//==============================================================================
/** A kernel of a generated patch: the process, init or cross-voice function
    of a processor, or one of its event handlers. It takes its context
    untyped: a YdspEventContext for a handler, a YdspKernelContext otherwise. */
struct YdspKernelFunction
{
    void (*function) (void*) = nullptr;
    bool isEventHandler = false;
};

//==============================================================================
/**
    A YDSP patch compiled into the application, ready to be run as a YdspAudioGraph.

    Build one from the class `yup_dsp_compiler generate` writes for a patch, which the
    `yup_add_ydsp_patch` CMake function generates and compiles when building:

    @code
    #include "MySynth.h" // generated, defines the class MySynth

    auto graph = YdspPatch::fromGenerated<MySynth>().instantiate(); // a ResultValue of a std::unique_ptr<YdspAudioGraph>
    @endcode

    The kernels of the patch are C functions of the application and the graph is built from
    constants: nothing is parsed, analyzed or compiled when the application runs, and the
    graph behaves as the one YdspCompiler makes of the same patch. The generated class and
    its kernels include nothing of YUP.

    @see YdspAudioGraph, YdspCompiler::generateSource, YdspProcessor
*/
class YUP_API YdspPatch
{
public:
    //==============================================================================
    /** Returns the patch of a class written by `yup_dsp_compiler generate`. */
    template <typename GeneratedClass>
    static YdspPatch fromGenerated()
    {
        // Pre-release headers used kernelAbiRevision with overlapping version numbers.
        static_assert (requires { requires GeneratedClass::kernelAbiVersion == YDSP_KERNEL_ABI_REVISION; },
                       "The patch was generated for another revision of yup_dsp_jit: generate it again");

        YdspPatch patch;
        GeneratedClass::describe (patch);
        return patch;
    }

    //==============================================================================
    /** Creates a graph running the patch, on the control thread.

        Call prepare() on it before processing audio. Each graph has its own state:
        a patch can be instantiated any number of times.

        @return The graph, or a failure for a description its kernels don't match.
    */
    ResultValue<std::unique_ptr<YdspAudioGraph>> instantiate() const;

    //==============================================================================
    /** What a generated class fills. */
    using Description = YdspGraphDescription;

    /** The nodes, the wiring, the parameters and the meters of the graph. */
    Description description;

    /** The kernels the description addresses by their index. */
    std::vector<YdspKernelFunction> kernels;
};

} // namespace yup
