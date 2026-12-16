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
/** Compiles one YdspIrFunction into a C function.

    The function takes the YdspKernelContext (or the YdspEventContext of an
    event handler) the other backends take, so the graph runs it as it runs a
    JIT-compiled kernel. It is written with getSupportSource(): every
    operation whose result the language pins is a helper of it, and a value
    the vectorizer widened is four lanes of it, or eight for AVX2.

    Value ids become locals and blocks labels, so the function is the IR, one
    statement an instruction: with line directives, a debugger steps through
    the statements of the patch they were lowered from.

    @internal
*/
class YdspCCodegen
{
public:
    /** How a function is written. */
    struct Options
    {
        /** The name of the function. */
        String functionName;

        /** Whether `#line` directives map the statements to the patch. */
        bool lineDirectives = true;

        /** The name of the file the function is written to: what belongs to no
            statement of the patch is mapped back to it. */
        String generatedFileName;

        /** The line of that file the function starts at, from 1. */
        int firstLine = 1;
    };

    /** Compiles the IR function.

        @param fn the IR function to compile.
        @param options how to write it.
        @param diagnostics receives the errors of what can't be lowered.

        @return the source of the function, ending with a new line, or an empty text with a diagnostic.
    */
    static String compile (const YdspIrFunction& fn, const Options& options, YdspDiagnostics& diagnostics);

    /** Returns what the functions are written with, as the C a source holding
        them starts with: `yup_YdspKernelSupport.h`, then `yup_YdspKernelAbi.h`.
        It needs the C library alone, so a generated source needs nothing of YUP. */
    static String getSupportSource();

    /** Returns the files getSupportSource() is made of, as the compiler embeds
        them: the path of each in the module, and its text. */
    static std::vector<std::pair<String, String>> getSupportFiles();
};

} // namespace yup
