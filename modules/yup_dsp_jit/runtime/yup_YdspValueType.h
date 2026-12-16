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
/** The value types of the YDSP type system (float/int default to 32-bit). */
enum class YdspValueType
{
    float32Type,
    float64Type,
    int32Type,
    int64Type,
    boolType
};

//==============================================================================
/** One reloadable slot. A zero array length denotes a scalar. */
struct YdspPersistentState
{
    String name;
    YdspValueType type = YdspValueType::float32Type;
    int arraySize = 0;
    size_t byteOffset = 0;
};

/** A compile-time constant value with its resolved type (param/state defaults). */
struct YdspConstValue
{
    YdspValueType type = YdspValueType::float32Type;
    double asDouble = 0.0; // float32/float64 payload
    int64_t asInt = 0;     // int32/int64 payload
    bool asBool = false;   // bool payload
};

/** Returns true if the value type is a floating-point type. */
inline bool isFloatValueType (YdspValueType type) noexcept
{
    return type == YdspValueType::float32Type || type == YdspValueType::float64Type;
}

/** Returns true if the value type is an integer type. */
inline bool isIntValueType (YdspValueType type) noexcept
{
    return type == YdspValueType::int32Type || type == YdspValueType::int64Type;
}

/** Returns true if the value type is 64 bits wide. */
inline bool is64BitValueType (YdspValueType type) noexcept
{
    return type == YdspValueType::float64Type || type == YdspValueType::int64Type;
}

/** Returns the storage size in bytes of the value type (4 or 8). */
inline int elementSizeBytes (YdspValueType type) noexcept
{
    return is64BitValueType (type) ? 8 : 4;
}

//==============================================================================
/** The endpoint kinds of processors and graphs. */
enum class YdspEndpointKind
{
    inputStream,
    outputStream,
    inputParameter,  // parameter (read by kernels, written by the host)
    outputParameter, // meter (written by kernels, read by the host)
    inputEvent,  // a MIDI-style event input (noteOn/noteOff at processor scope, midi at graph scope)
    outputEvent   // a MIDI-style event output (noteOn/noteOff at processor scope, midi at graph scope)
};

//==============================================================================
/** The built-in event shapes of the YDSP language.

    Note that `midi` is the graph-scope shape ("there is MIDI coming in") and
    carries no payload. The seven channel shapes carry .channel, and noteOn
    through slide also carry .noteId.
*/
enum class YdspEventShape
{
    midi,          // graph-scope only
    noteOn,        // .pitch, .velocity, .bendSemitones, .isLegato
    noteOff,       // .pitch, .velocity
    pitchBend,     // .bendSemitones
    pressure,      // .pressure
    slide,         // .slide
    controlChange, // .control, .value
    programChange, // .program
    sysEx,         // .size, .word0 through .word3
    ump            // .word0 through .word3
};

/** Program-local shape tags follow the stable built-in MIDI tags. */
inline constexpr int numBuiltinEventShapes = static_cast<int> (YdspEventShape::ump);
inline constexpr int maxCustomEventShapes = 4;
inline constexpr int numProcessorEventShapes = numBuiltinEventShapes + maxCustomEventShapes;

/** The dense 0-based index of a processor-scope shape, or -1 for `midi`.

    Used to size and address the per-shape handler tables of the runtime.
*/
inline constexpr int eventShapeIndex (YdspEventShape shape) noexcept
{
    const auto tag = static_cast<int> (shape);
    return tag > 0 && tag <= numProcessorEventShapes ? tag - 1 : -1;
}

//==============================================================================
/** How a node's voice bank responds to note events (`[[ mode: ... ]]`). */
enum class YdspVoiceMode
{
    poly, // every note takes its own voice slot
    mono  // one voice, driven by a held-note stack with legato continuations
};

/** What a poly node does with a note-on when every voice is held
    (`[[ stealing: ... ]]`). */
enum class YdspVoiceStealing
{
    oldest, // release and reuse the oldest-triggered voice
    newest, // release and reuse the newest-triggered voice
    none    // ignore the note-on
};

/** Which of a mono node's held notes actually sounds (`[[ priority: ... ]]`). */
enum class YdspMonoPriority
{
    last, // the most recently pressed key
    low,  // the lowest held pitch
    high  // the highest held pitch
};

//==============================================================================
/** The sinc half-width every oversampled node's resampler is built with.

    Named so the latency figure below is *derived* from the same constant the
    runtime instantiates its `yup::Oversampler` with, rather than restated. */
inline constexpr int ydspOversamplerSincRadius = 8;

/** The group delay of an oversampled node, in input-rate samples.

    `yup::Oversampler::getLatencyInSamples()` is `2 * SincRadius`: the resampler
    contributes SincRadius going up and SincRadius coming back down. It does not
    depend on the oversampling factor, so this is the same integer for `* 2`,
    `* 4` and `* 8` - and it is linear phase and exactly integral, which is what
    lets a plain integer delay compensate it perfectly. */
inline constexpr int ydspOversamplerLatencySamples = 2 * ydspOversamplerSincRadius;

//==============================================================================
/** The boundary, in bytes, that the array segment of a kernel's state and each
    of its typed regions start on - one cache line, which is also the widest
    vector any target loads - so every element sits at a multiple of its own
    size. Arrays inside a region stay packed: aligning each one measured no
    faster. The host must hand the kernel a state block aligned to it for
    these offsets to be real addresses. */
inline constexpr int ydspStateAlignmentBytes = 64;

/** Rounds a byte count up to the next ydspStateAlignmentBytes boundary. */
template <typename Integer>
constexpr Integer ydspAlignStateBytes (Integer bytes) noexcept
{
    return static_cast<Integer> ((bytes + (ydspStateAlignmentBytes - 1)) / ydspStateAlignmentBytes * ydspStateAlignmentBytes);
}

} // namespace yup
