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
/** The sizes past which the compiler refuses its input, so a file that is not
    what it claims to be fails with an error instead of exhausting memory.

    @see YdspRecursionGuard
*/
struct YdspInputLimits
{
    /** The largest source or project manifest, in bytes of UTF-8. */
    static constexpr int64 maxSourceBytes = 16 * 1024 * 1024;

    /** The largest bundle, in bytes. */
    static constexpr int64 maxBundleBytes = 256 * 1024 * 1024;

    /** Bounds on graph expansion, including subgraph inlining. */
    static constexpr int maxGraphWidth = 256;
    static constexpr size_t maxGraphNodes = 4096;
    static constexpr size_t maxGraphConnections = 65536;

    /** The largest kernel that can still inline a function call, in instructions that produce a value. */
    static constexpr size_t maxKernelInstructions = 65536;

    /** The errors a YdspDiagnostics keeps. One more says that the rest is left out. */
    static constexpr int maxErrors = 256;
};

} // namespace yup
