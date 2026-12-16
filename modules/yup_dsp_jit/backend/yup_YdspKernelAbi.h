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

// This file is valid C and C++: the kernels yup_dsp_compiler generates as C
// are called by the C++ runtime with these very structures.

/** Bumped whenever the contexts below, or what a generated kernel expects of
    yup_YdspKernelSupport.h, change: a kernel generated for another revision
    then fails to compile instead of misbehaving. */
#define YDSP_KERNEL_ABI_REVISION 7

#if defined(__cplusplus)
#define YDSP_ABI_DEFAULT(value) = value

namespace yup
{
#else
#define YDSP_ABI_DEFAULT(value)
#endif

//==============================================================================
/** Pointer-free layout shared by native, wasm32 and generated C context loads.
    Positions are anchored at the host callback, not the current kernel invocation. */
typedef struct YdspKernelTransport
{
    double hostPpq YDSP_ABI_DEFAULT (0.0);
    double hostBarStart YDSP_ABI_DEFAULT (0.0);
    int64_t hostTimeInSamples YDSP_ABI_DEFAULT (0);
    double sampleOffset YDSP_ABI_DEFAULT (0.0);
    double sampleStride YDSP_ABI_DEFAULT (1.0);
    double ppqPerSample YDSP_ABI_DEFAULT (0.0);
    double barLength YDSP_ABI_DEFAULT (4.0);
    float hostTempo YDSP_ABI_DEFAULT (120.0f);
    int32_t hostPlaying YDSP_ABI_DEFAULT (0);
    int32_t hostNumerator YDSP_ABI_DEFAULT (4);
    int32_t hostDenominator YDSP_ABI_DEFAULT (4);
    int32_t hostHasPosition YDSP_ABI_DEFAULT (0);
    int32_t hostHasTempo YDSP_ABI_DEFAULT (0);
    int32_t hostHasPpq YDSP_ABI_DEFAULT (0);
    int32_t hostHasBarStart YDSP_ABI_DEFAULT (0);
    int32_t hostHasTimeSignature YDSP_ABI_DEFAULT (0);
    int32_t hostHasTimeInSamples YDSP_ABI_DEFAULT (0);
    int32_t advanceBar YDSP_ABI_DEFAULT (0);
    int32_t advanceSamples YDSP_ABI_DEFAULT (0);
    double hostLoopStart YDSP_ABI_DEFAULT (0.0);
    double hostLoopEnd YDSP_ABI_DEFAULT (0.0);
    int32_t hostRecording YDSP_ABI_DEFAULT (0);
    int32_t hostLooping YDSP_ABI_DEFAULT (0);
    int32_t hostHasLoopPoints YDSP_ABI_DEFAULT (0);
    int32_t hostHasBarCount YDSP_ABI_DEFAULT (0);
    int64_t hostBarCount YDSP_ABI_DEFAULT (0);
} YdspKernelTransport;

/** Read-only planar audio owned by the graph. Channel c starts at c * frames. */
typedef struct YdspKernelSample
{
    int32_t frames YDSP_ABI_DEFAULT (0);
    int32_t channels YDSP_ABI_DEFAULT (0);
    float sourceRate YDSP_ABI_DEFAULT (0.0f);
    const float* data YDSP_ABI_DEFAULT (nullptr);
} YdspKernelSample;

//==============================================================================
/** The fixed ABI shared by every generated kernel.

    All buffers and state are preallocated by the host; a kernel performs no
    allocation and touches only the memory reachable from this context. Buffer
    element types are declared per kernel (inputTypes/outputTypes/paramTypes/
    paramOutTypes in YdspIrFunction); pointers are void* so f32, f64, i32 and
    i64 streams/params can share the same ABI.

    This layout is shared by every backend: the asmjit (native) codegen
    addresses it through the host ABI, the C codegen by the names of its
    fields, while the wasm codegen hardcodes the wasm32 field offsets (see
    YdspWasmCodegen, which static-asserts them when compiled for a wasm target).
*/
typedef struct YdspKernelContext
{
    void* const* inputs YDSP_ABI_DEFAULT (nullptr);  // input stream pointers (graph order)
    void* const* outputs YDSP_ABI_DEFAULT (nullptr); // output stream pointers (graph order)
    void* params YDSP_ABI_DEFAULT (nullptr);         // input parameter endpoints (sampled once per block)
    void* paramOut YDSP_ABI_DEFAULT (nullptr);       // output parameter endpoints (meters)
    void* state YDSP_ABI_DEFAULT (nullptr);          // scalar segment: every scalar slot (small offsets)
    void* stateArrays YDSP_ABI_DEFAULT (nullptr);    // array segment: every array (delay lines, rings)
    float sampleRate YDSP_ABI_DEFAULT (0.0f);        // host sample rate
    int32_t numSamples YDSP_ABI_DEFAULT (0);         // samples in this block
    void* outputEvents YDSP_ABI_DEFAULT (nullptr);   // this invocation's output-event staging queue
    void* traceQueue YDSP_ABI_DEFAULT (nullptr);
    YdspKernelTransport transport;
    int32_t voiceIndex YDSP_ABI_DEFAULT (0); // bank-local slot, independent of the current note
    int32_t sampleCount YDSP_ABI_DEFAULT (0);
    const YdspKernelSample* samples YDSP_ABI_DEFAULT (nullptr); // runtime supplies an empty descriptor at sampleCount
    void* transforms YDSP_ABI_DEFAULT (nullptr);
    void (*transform) (void* transforms, void* stateArrays, int32_t planIndex, int32_t inverse) YDSP_ABI_DEFAULT (nullptr);
} YdspKernelContext;

//==============================================================================
/** The fixed ABI of an event handler: one voice's state slice, the owning
    node's shared params, and the dispatching event's payload.

    Every event shape shares this one payload block; which fields carry meaning
    depends on the shape that dispatched the handler (see ydspEventShapes in
    yup_YdspAnalyzedProgram.h, the single source of truth). Fields the shape does not
    carry are zero. The IR addresses the payload by byte offset, so a shape may
    grow a field without a new opcode.
*/
typedef struct YdspEventContext
{
    float* state YDSP_ABI_DEFAULT (nullptr);       // scalar segment (this voice's scalar slice)
    float* stateArrays YDSP_ABI_DEFAULT (nullptr); // array segment (this voice's array slice)
    float* params YDSP_ABI_DEFAULT (nullptr);      // the node's param block (shared across voices)
    float sampleRate YDSP_ABI_DEFAULT (0.0f);      // host sample rate
    float pitch YDSP_ABI_DEFAULT (0.0f);           // MIDI note scale
    float velocity YDSP_ABI_DEFAULT (0.0f);        // 0..1
    float pressure YDSP_ABI_DEFAULT (0.0f);        // 0..1
    float slide YDSP_ABI_DEFAULT (0.0f);           // 0..1
    float bend YDSP_ABI_DEFAULT (0.0f);            // semitones, signed
    float value YDSP_ABI_DEFAULT (0.0f);           // control value, 0..1
    int32_t index YDSP_ABI_DEFAULT (0);            // note ID, CC or program number, or SysEx size
    int32_t flags YDSP_ABI_DEFAULT (0);            // bit flags (see ydspEventFlagLegato)
    int32_t channel YDSP_ABI_DEFAULT (0);          // 0-based channel number
    int32_t sampleOffset YDSP_ABI_DEFAULT (0);     // block-relative sample offset of the dispatching event
    void* outputEvents YDSP_ABI_DEFAULT (nullptr); // this invocation's output-event staging queue
    void* traceQueue YDSP_ABI_DEFAULT (nullptr);
    YdspKernelTransport transport;
    int32_t voiceIndex YDSP_ABI_DEFAULT (0);
    int32_t sampleCount YDSP_ABI_DEFAULT (0);
    const YdspKernelSample* samples YDSP_ABI_DEFAULT (nullptr);
} YdspEventContext;

#if defined(__cplusplus)
} // namespace yup
#endif

#undef YDSP_ABI_DEFAULT
