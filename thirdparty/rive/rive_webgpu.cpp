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

#include "rive.h"

// A translation unit of its own: the WebGPU and GL renderers share file local names
#if defined (__EMSCRIPTEN__) && RIVE_WEBGPU

#if __clang__
 #pragma clang diagnostic push
 #pragma clang diagnostic ignored "-Wshorten-64-to-32"
 #pragma clang diagnostic ignored "-Wattributes"
#endif

#include "source/renderer/webgpu/render_context_webgpu_impl.cpp"

#include "source/renderer/ore/wgpu/ore_bind_group_wgpu.cpp"
#include "source/renderer/ore/wgpu/ore_buffer_wgpu.cpp"
#include "source/renderer/ore/wgpu/ore_context_wgpu.cpp"
#include "source/renderer/ore/wgpu/ore_pipeline_wgpu.cpp"
#include "source/renderer/ore/wgpu/ore_render_pass_wgpu.cpp"
#include "source/renderer/ore/wgpu/ore_sampler_wgpu.cpp"
#include "source/renderer/ore/wgpu/ore_shader_module_wgpu.cpp"
#include "source/renderer/ore/wgpu/ore_texture_wgpu.cpp"

#if __clang__
 #pragma clang diagnostic pop
#endif

#endif // __EMSCRIPTEN__ && RIVE_WEBGPU
