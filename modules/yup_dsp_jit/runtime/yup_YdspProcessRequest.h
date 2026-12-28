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
/** The element type of a compiled endpoint buffer (streams, params, meters).

    Mirrors the YDSP primitive types on the host side; kernels address their
    buffers with the matching element size.
*/
enum class YdspElementType
{
    float32, // 4-byte IEEE float (the default for streams and params)
    float64, // 8-byte IEEE double
    int32,   // 4-byte signed integer
    int64,   // 8-byte signed integer
    boolean  // 4-byte integer boolean (0 or 1)
};

//==============================================================================
/** The outcome of a YdspAudioGraph::process() call.

    process() never asserts, throws or allocates: caller-side problems with the
    supplied stream buffers are reported through this value and the call is
    otherwise ignored (the graph is left untouched), so hosts may validate and
    log at their leisure.
*/
enum class YdspProcessResult
{
    ok,                 // the block was processed
    invalidBufferCount, // inputs/outputs span size != declared stream counts
    bufferTypeMismatch, // a buffer's variant alternative != declared stream type
    bufferTooShort,     // a buffer holds fewer than numSamples elements
    blockTooLarge,      // numSamples exceeds the block size prepared for
    notPrepared,        // prepare() has not succeeded or this realm lacks kernels
    invalidArgument,    // negative size/count, invalid transport, null storage or invalid MIDI timestamp
    invalidAutomation, // invalid slot, type or offset
    unsupportedAutomation, // target includes an undersampled node
    kernelFailed // a wasm kernel trapped; discard the block and reset the graph
};

//==============================================================================
/** A typed, non-owning view of one input stream buffer.

    The buffer is a variant of fixed-element spans: the *active alternative*
    is the buffer's type, so there is no `void*` reinterpretation at the call
    site and no way to silently pass a buffer of the wrong element type.

    The active alternative must match the graph's declared stream type (see
    YdspAudioGraph::getInputStreamType()) and hold at least `numSamples`
    elements; mismatches are silently ignored rather than touching the buffer. Boolean streams (stored as
    int32 0/1) use the int32 alternative.
*/
using YdspInputBuffer = std::variant<
    yup::Span<const float>,
    yup::Span<const double>,
    yup::Span<const int32_t>,
    yup::Span<const int64_t>>;

/** A typed, non-owning view of one output stream buffer (the mutable
    counterpart of YdspInputBuffer). */
using YdspOutputBuffer = std::variant<
    yup::Span<float>,
    yup::Span<double>,
    yup::Span<int32_t>,
    yup::Span<int64_t>>;

//==============================================================================
/** A sample-accurate, stepped parameter change for the audio thread.

    Resolve the target slot once, on the control thread, via
    YdspAudioGraph::getParameterSlot() and then deliver the (slot, sampleOffset,
    value) triple to YdspAudioGraph::process(). The runtime applies the value as
    an exact-sample step change: every sub-block after `sampleOffset` sees the
    new value. Automation is deliberately *not* interpolated: de-zippering is
    the patch's job, via the `smooth (param, tau)` intrinsic or the
    `[[ smoothing: tau ]]` endpoint annotation.
*/
struct YdspAutomationEvent
{
    int parameterSlot = -1; // resolved via YdspAudioGraph::getParameterSlot()
    int sampleOffset = 0;   // sample index within the block (0 <= offset < numSamples)
    float value = 0.0f;     // the new float32 value
};

/** A host note or per-note expression, independent of MIDI channel tracking.

    Use a distinct positive noteId for each live note on an event input. Keep
    that ID for expression and release, even when several notes share a pitch.
    The host owns sustain and sends noteOff when the note should release.
*/
struct YdspNoteEvent
{
    YdspEventShape shape = YdspEventShape::noteOn; /**< noteOn, noteOff, pitchBend, pressure or slide. */
    int eventInputIndex = 0; /**< Zero-based graph event input. */
    int sampleOffset = 0; /**< Host frame in the current block. */
    int32 noteId = 0; /**< Positive, unique within this input's active notes. */
    int channel = 0; /**< Zero-based MIDI channel, not part of the key. */
    float pitch = 0.0f; /**< MIDI note scale, including fractional pitches. */
    float velocity = 0.0f; /**< Attack or release velocity, 0 to 1. */
    float bendSemitones = 0.0f; /**< Initial or updated pitch bend. */
    float pressure = 0.0f; /**< Pressure, 0 to 1. */
    float slide = 0.0f; /**< Slide, 0 to 1. */

    /** Checks the destination and payload, independently of delivery time. */
    bool isValid (int numEventInputs) const noexcept
    {
        return shape >= YdspEventShape::noteOn && shape <= YdspEventShape::slide
            && eventInputIndex >= 0 && eventInputIndex < numEventInputs && noteId > 0
            && channel >= 0 && channel < 16 && pitch >= 0.0f && pitch <= 127.0f
            && velocity >= 0.0f && velocity <= 1.0f && std::isfinite (bendSemitones)
            && pressure >= 0.0f && pressure <= 1.0f && slide >= 0.0f && slide <= 1.0f;
    }
};

/** A Universal MIDI Packet on a graph event endpoint. No protocol conversion
    or note tracking is applied. Unused words are ignored on input, zero on output.
*/
struct YdspUmpEvent
{
    int eventIndex = 0; /**< Zero-based event input or output index. */
    int sampleOffset = 0; /**< Host frame in the current block. */
    std::array<uint32_t, 4> words {}; /**< Native integers in packet order. */

    /** Number of words (1 through 4) indicated by the packet's message type. */
    size_t numWords() const noexcept { return ump::Utils::getNumWordsForMessageType (words[0]); }
};

/** Caller-owned, fixed-capacity UMP destination. Each successful process()
    replaces the contents in sample order. Overflow drops new arrivals and
    increments the graph's dropped output event count.
*/
struct YdspUmpOutput
{
    Span<YdspUmpEvent> storage; /**< Writable packets, borrowed during process(). */
    size_t count = 0; /**< Number of packets written to storage. */
};

/** Replaces the entire host position before handlers and audio at sampleOffset.

    The position describes that sample, not the start of the block. Missing
    fields take their defaults rather than inheriting the previous snapshot.
*/
struct YdspTransportChange
{
    int sampleOffset = 0; /**< Host samples from the start of this call. */
    const AudioPlayHead::PositionInfo* position = nullptr; /**< Non-null, borrowed until processing returns. */
};

/** Non-owning arguments for one synchronous processing call.

    All storage must remain valid for the duration of process(). Stream spans
    follow declaration order. Event inputs may be shorter than the declared
    count; missing or null entries carry no events. Automation may be unsorted.
    MIDI timestamps and automation offsets must lie in [0, numSamples).
    Output spans may be, or overlap, input spans: every node still reads the
    input the host supplied.
    midiOut must not alias an input MIDI buffer and is appended to, not cleared.
*/
struct YdspProcessRequest
{
    yup::Span<const YdspInputBuffer> inputs; /**< One view per input stream. */
    yup::Span<YdspOutputBuffer> outputs; /**< One view per output stream. */
    int numSamples = 0; /**< Non-negative block size, bounded by prepare(). */
    yup::Span<const yup::MidiBuffer*> eventInputs; /**< Optional per-input MIDI. */
    yup::Span<const YdspAutomationEvent> automation; /**< Float32 automation. */
    yup::MidiBuffer* midiOut = nullptr; /**< Optional output-event destination. */
    const AudioPlayHead::PositionInfo* transport = nullptr; /**< Optional snapshot at the start of the host block. */
    int transportSampleOffset = 0; /**< Non-negative start of this chunk relative to that snapshot, in host samples. */
    /** Allow undersampled processors to latch the latest step on the last host
        frame of each rate group. Base and oversampled timing is unchanged. */
    bool allowQuantizedAutomation = false;
    /** Full replacements in strictly increasing order in [0, numSamples).
        transportSampleOffset applies only to the initial transport snapshot. */
    yup::Span<const YdspTransportChange> transportChanges;
    /** Identified notes sorted by nondecreasing sampleOffset in [0, numSamples). */
    yup::Span<const YdspNoteEvent> noteEvents;
    /** Raw packets sorted by nondecreasing offset in [0, numSamples). */
    Span<const YdspUmpEvent> umpEvents;
    YdspUmpOutput* umpOut = nullptr; /**< Optional bounded packet destination. */
};

} // namespace yup
