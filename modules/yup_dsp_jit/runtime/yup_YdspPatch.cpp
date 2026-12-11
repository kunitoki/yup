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

namespace yup
{

//==============================================================================

ResultValue<YdspAudioGraph> YdspPatch::instantiate() const
{
    std::vector<YdspCompiledKernel> compiledKernels;
    compiledKernels.reserve (kernels.size());

    for (const auto& kernel : kernels)
        compiledKernels.push_back (kernel.isEventHandler ? YdspCompiledKernel (ydspFnPtrCast<YdspEventHandlerFn> (kernel.function))
                                                         : YdspCompiledKernel (ydspFnPtrCast<YdspKernelFn> (kernel.function)));

    auto graphPimpl = std::make_unique<YdspAudioGraph::Pimpl>();

    if (const auto built = graphPimpl->build (description, compiledKernels); built.failed())
        return ResultValue<YdspAudioGraph>::fail (built.getErrorMessage());

    YdspAudioGraph graph;
    graph.pimpl = std::move (graphPimpl);

    return ResultValue<YdspAudioGraph>::ok (std::move (graph));
}

} // namespace yup
